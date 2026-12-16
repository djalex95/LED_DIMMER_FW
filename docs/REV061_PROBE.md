# Rev. 0.6.1 · Erstprüfung über SWD

Dieser Stand dient ausschließlich der Diagnose ohne Last auf der neuen Platine. Keine Hardwareprüfung erfolgt. PB3–PB6 bleiben GPIO-Ausgänge auf Low. TIM8, der BTS-Treiber und der bisherige Bootloader werden nicht aufgerufen. Es gibt keinen Einschaltbefehl.

## Bauen

Im STM32-CMake-Umfeld mit Ninja und ARM-GCC im Suchpfad aus dem Firmwareverzeichnis ausführen.

    cmake --preset rev061_probe
    cmake --build --preset rev061_probe

Nur build/rev061_probe/Rev061_Probe.elf ist für diese Diagnose vorgesehen. Eigenständiges Programm ab 0x08000000. Das Aufspielen würde einen vorhandenen Bootloader überschreiben. Keinen Rev.-0.5-Bootloader vorschalten. Das bisherige BTS-Projekt und der Bootloader für Rev. 0.5 bleiben auf nmea-dev. Die Kombination mit diesem CubeMX2-Export wird von CMake abgewiesen.

## CubeMX2

[LED_Dimmer.ioc2](../LED_Dimmer.ioc2) wurde mit STM32CubeMX2 1.2.0 und HAL-Paket 2.1.0 exportiert. HSE und PSI-Referenz stehen in der Projektdatei auf 16 MHz. Der ADCDAC-Kerneltakt beträgt 36 MHz. ADC1 tastet IN8 bis IN11 ab, ADC2 IN7 und IN8. DAC1_OUT1 ist gepuffert. Die vier LATCH-Leitungen starten als offene Open-Drain-Ausgänge mit externem Pull-up. EXTI8, EXTI9, EXTI13 und EXTI2 reagieren auf fallende Flanken.

Bei Änderungen in eine Projektkopie exportieren. Die generierten HAL-Dateien und die Komponentenliste vergleichen. Relative Paketpfade beziehen sich auf das Exportverzeichnis. Beim Übernehmen den angepassten Linker, die Einbindung von firmware.cmake, die Presets und die eigenen Einstiegspunkte erhalten. Den Diagnosebuild anschließend neu konfigurieren. Er ruft die generierten GPIO-, ADC- und DAC-Initialisierungen einzeln auf und lässt die TIM8-Initialisierung bewusst aus.

## Pinabgleich mit U101, Fertigungsstand hw-v0.6.1

| Funktion | K1 | K2 | K3 | K4 |
|---|---|---|---|---|
| PWM gesperrt | PB3 | PB4 | PB5 | PB6 |
| ALERT aktiv Low | PB8 | PB9 | PC13 | PD2 |
| LATCH, Open Drain | PB0 | PC5 | PA1 | PA0 |
| Messung | PC2 ADC1/10 | PC3 ADC1/11 | PB1 ADC2/7 | PB2 ADC2/8 |
| Taster | PB7 | PA5 | PA6 | PA7 |

PC4 ist der lokale Taster. PA4 steuert DAC1. PC0 und PC1 messen VIN1 und VIN2. HSE 16 MHz, PSI 144 MHz. Der Bootloader für Rev. 0.5 würde mehrere Eingänge treiben.

## Beobachtung im Debugger

Die globale Variable **rev061** zeigt den Zustand. Bei Abbruch ist Bit 7 in stage gesetzt. Der übrige Wert identifiziert den Schritt.

| stage | Prüfschritt |
|---|---|
| 1 | MPU und HAL |
| 2 | GPIO-Ausgänge Low, NVIC, Takt und Versorgung |
| 3 | ADC1 und ADC2 einrichten und kalibrieren |
| 4 | DAC und INA301-Startsequenz |
| 5 | Abfrage der Eingänge und ADC-Sequenzen. cycles muss fortlaufend steigen. |

- raw enthält VIN1, VIN2 und vier Stromkanäle in ADC-Schritten. current_ma ist die unkalibrierte Umrechnung mit 3,3 V und 200 mV/A. Bei Fehlern sind Werte möglicherweise veraltet.
- falling_edges[0..3] zählt die EXTI-Flanken je Kanal. Die ISR setzt keine Latches zurück. Der Hauptablauf liest weiterhin alle ALERT-Pegel.
- buttons zeigt gedrückte Taster in Bit 0 bis 4. alerts zeigt aktuelle Fehler, blocked gespeicherte INA301-Sperren. Bit 0 entspricht K1. Auch bei blocked gleich null bleibt PWM aus.
- ack_channel im Debugger einmalig auf 1 bis 4 setzen, um einen bereits erkannten Fehler dieses Kanals zu quittieren. Danach alerts und blocked vergleichen. Keine automatische Wiedereinschaltung.
- Der Test nutzt die minimale nominelle Schwelle von 2,5 A. Erwarteter DAC-Code 254, entsprechend rund 0,205 V an PA4 und rechnerisch rund 0,50 V an INA_LIMIT. Das DAC-Register bestätigt keine reale Spannung. Einschwingen, Resetpuls, ALERT und PWM-Pegel mit Messgerät prüfen. Die Diagnose wartet 10 ms auf den DAC und hält RESET im Millisekundenbereich. Diese Zeiten sind vorläufig.

## Vor dem Lastbetrieb

ADC-Zuordnung und Nullpunkt bestätigen. Danach TIM8 mit wirksamer Abschaltung, EXTI, Messfenster, Kalibrierung, Laufzeitintegration und Fehlerquittierung unter Last entwickeln und prüfen. Bootloader und Updateformat benötigen eine eindeutige Hardwarekennung. Dieser Prüfstand arbeitet ohne CAN, BLE und App.
