# Rev. 0.6.1 · Entwicklungsfirmware

> Für Rev. 0.6.1 mit Bootloader gilt die [SWD-Produktionsanleitung](PRODUKTION_REV061.md). Die folgenden eigenständigen Builds sind nur für die Entwicklung.

**Noch nicht am Gerät geprüft.** Vor dem ersten Lastversuch den [Diagnoseablauf](REV061_PROBE.md) ohne Last abschließen. Für Rev. 0.5 gilt weiterhin der Branch `nmea-dev`.

## Bauen und zuordnen

Im STM32-CMake-Umfeld mit Ninja und ARM-GCC sowie NMEA2000-STM32 als Nachbarverzeichnis bauen.

    cmake --preset rev061_app
    cmake --build --preset rev061_app

| Preset | ELF | Ausgangsverhalten |
|---|---|---|
| rev061_probe | build/rev061_probe/Rev061_Probe.elf | PB3–PB6 dauerhaft Low |
| rev061_app | build/rev061_app/Rev061_App.elf | TIM8 nach Freigabe über BLE |

Beide Bilder beginnen bei 0x08000000. Ein Flashvorgang würde einen vorhandenen Bootloader überschreiben. Kein Bootloader, kein OTA-Image und keine BTS-Debugkonsole. Zur Identifikation Commit und ELF-Datei protokollieren.

## Betrieb

- Beim Start sind alle vier Kanäle gesperrt. Die App kann einzelne Kanäle über BLE UNLOCK bis zum Neustart freigeben. **Bei LAST kann ein gespeicherter Einschaltwunsch nach der Freigabe wirksam werden.** Vor dem Test den gespeicherten Startzustand kontrollieren.
- Taster 1 liegt auf PB7, Taster 2 bis 4 auf PA5 bis PA7. Die Werksreset-Funktion bleibt auf Taster 1. Für PC4 ist keine Bedienfunktion festgelegt.
- TIM8 arbeitet in PWM1 mit aktiver High-Phase. Die vier Helligkeitswerte verwenden die lineare oder CIE-Kennlinie. Die Frequenz startet mit 1 kHz. Für Änderungen an Frequenz oder gemeinsamer DAC-Schwelle alle Kanäle ausschalten. Andernfalls meldet die Firmware LOCKED.
- Die gemeinsame Schwelle folgt dem größten konfigurierten Kanalwert plus 1 A, begrenzt auf 2,5 bis 9,5 A. Mit den bisherigen Kanalwerten von 0,5 bis 5 A ergibt sich maximal 6 A. Die Schwelle ist ein nominaler Rechenwert. Die Kanalgrenzen werden separat in Software überwacht.
- Eine fallende ALERT-Flanke schaltet den betroffenen PWM-Pin auf GPIO Low. Der Controller löscht anschließend den Vergleichswert, sperrt den Kanal und verwirft wartende Einschaltwünsche. AUS allein quittiert keinen Fehler. Eine Quittierung pulst nur die betroffene LATCH-Leitung und prüft erneut alle ALERT-Pegel. Auch der erste EIN-Befehl bei einem Fehler dient nur der Quittierung. Zum Einschalten ist ein weiterer Befehl erforderlich.
- Ein Fehler beim Einrichten von ADC oder Schutzlogik verhindert den Start der Ausgänge. Bei Ausfall der Messung werden die Ausgänge bis zum Neustart gesperrt.

## Messgrenzen und offene Prüfungen

Der Controller tastet die sechs ADC-Eingänge nacheinander ab. Der Messlauf umfasst bei eingeschalteten Kanälen ungefähr eine PWM-Periode. Die zeitgewichteten Mittelwerte und höchsten erfassten Werte sind unkalibriert. Die Auswertung nutzt das Ende der gemeinsamen ADC-Sequenz als Zeitstempel. Bei zu großen Abtastlücken oder zu kurzen Pulsen wird der Messwert als unbekannt gemeldet. Die Software kann dann Spitzen verpassen. Zwei erfasste Überschreitungen in aufeinanderfolgenden Messläufen nach 30 ms Einschaltzeit lösen aus. Die Hardwareabschaltung bleibt unabhängig davon.

Am Muster für alle vier Kanäle prüfen und protokollieren.

1. Pegel ab Reset, keine ungewollten Pulse vor und nach UNLOCK, erstes Einschalten und AUS mit vorgeladenem Timerwert.
2. PWM bei 200, 1000 und 2000 Hz, besonders kurze CIE-Pulse. Controllerlaufzeit und CAN-/BLE-Reaktionszeiten bei 200 Hz messen.
3. VIN2 für Kanal 1/2, VIN1 für Kanal 3/4, Nullpunkte, ADC-Zeitversatz und Strom gegen Referenz messen. ADC-Überläufe unter Buslast beobachten.
4. DAC-Spannung, INA_LIMIT, ALERT, Abschaltzeit und Einzelquittierung bei parallelen Fehlern prüfen. Anschließend Neustart, EEPROM und LAST prüfen.

Der Hosttest `rev061_controller_and_outputs` simuliert Timer, GPIO, Stromwerte und ALERT. Er prüft logische Zustandswechsel. Reale Umschaltzeiten, Analogverhalten und thermische Grenzen sind offen.
