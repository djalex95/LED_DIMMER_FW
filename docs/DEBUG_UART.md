# Debug-UART (J11): Anschluss und Befehlsreferenz

Stand 11.12.2026 (Befehle `ble` und `load` ergänzt), App 0.2.0-dev, Bootloader 1.1.0-dev. Der Debug-UART ist eine Hilfe für die ersten Hardwaretests. Er ist nur in Debug-Builds enthalten; ein Release (`DIMMER_RELEASE=ON`, GitHub-Workflow) enthält den Code nicht.

## 1. Anschluss

| J11-Pin | Signal | MCU | an USB-UART-Adapter |
|---|---|---|---|
| 1 | GND | GND | GND |
| 2 | TX (Dimmer sendet) | PA2, USART2_TX | RX (RXD) |
| 3 | RX (Dimmer empfängt) | PA3, USART2_RX | TX (TXD) |

- Adapter mit **3,3-V-Pegel** verwenden (z. B. FTDI TTL-232R-3V3, CP2102- oder CH340-Modul mit Jumper auf 3,3 V). Kein 5-V-TTL, kein RS-232.
- TX und RX kreuzen (Dimmer-TX an Adapter-RX). GND immer verbinden.
- Den VCC-Pin des Adapters **nicht** anschließen. Die Platine wird über 12 V versorgt.
- Für nur Mitlesen reicht GND + J11-2.

## 2. Terminal einrichten

Einstellungen für jedes Terminalprogramm: **115200 Baud, 8 Datenbits, keine Parität, 1 Stoppbit (8N1), keine Flusssteuerung**. Die Enter-Taste darf CR, LF oder CR+LF senden. Zeichen werden vom Dimmer zurückgeschickt (Echo), daher das lokale Echo im Terminal **ausschalten**.

COM-Port finden (Windows): Geräte-Manager → „Anschlüsse (COM & LPT)“ → Adapter (z. B. „USB Serial Port (COM5)“). Oder in PowerShell: `[System.IO.Ports.SerialPort]::GetPortNames()`.

### PuTTY

1. Session: Connection type **Serial**, Serial line `COM5` (eigener Port), Speed `115200`.
2. Connection → Serial: Data bits 8, Stop bits 1, Parity None, Flow control **None**.
3. Terminal: „Local echo“ und „Local line editing“ auf **Force off**.
4. Optional unter Session „Saved Sessions“ als `LED-Dimmer` speichern, dann **Open**.

### Tera Term

Datei → Neue Verbindung → Seriell, Port wählen. Einstellungen → Serieller Port: 115200, 8 bit, none, 1 bit, Flusssteuerung none. Einstellungen → Terminal: Neue Zeile Empfang „AUTO“ oder „CR“, Senden „CR“, Lokales Echo aus.

### VS Code

Erweiterung „Serial Monitor“ (Microsoft): Port wählen, Baud 115200, Line ending „CRLF“, „Toggle terminal mode“ einschalten, damit Tastendrücke direkt gesendet werden.

### Kurztest

Nach `reset` (oder NRST/12 V aus-an) müssen die Bootloader-Zeilen und die App-Startmeldung erscheinen (Abschnitt 4 und 5). Dann `help` eingeben.

## 3. Ein- und Ausschalten im Build

- CMake-Option `DIMMER_DEBUG_UART`, Standard **ON**, gilt für App und Bootloader.
- Bei `DIMMER_RELEASE=ON` immer aus. Werden beide gesetzt, bricht der Build mit `#error` ab.
- Abschalten im Debug-Build: `-DDIMMER_DEBUG_UART=OFF`.
- Strom-Umrechnung für eine nicht umgebaute Rev-0.5-Platine (R_SENSE 180 Ω): `-DDIMMER_IS_RSENSE_OHM=180` als Compile-Definition (Standard 1800 = Rev 0.6).

## 4. Bootloader: Startzeilen

Direkt nach dem Reset, blockierend, ca. 5–8 ms:

```
LED-Dimmer Bootloader 1.1.0-dev
App 0.2.0 gueltig -> Start
```

Statt der zweiten Zeile kommt eine dieser Meldungen:

| Ausgabe | Bedeutung |
|---|---|
| `Taster BTN4 gedrueckt -> Update-Modus (CAN)` | Recovery per Taster 4 beim Reset |
| `Update-Anforderung der App -> Update-Modus (CAN)` | ENTER per CAN (TAMP „LDUP“) |
| `Flash-ECC-Fehler -> Update-Modus (CAN)` | Doppel-ECC-Fehler im letzten Lauf |
| `kein gueltiges App-Image -> Update-Modus (CAN)` | Manifest oder CRC ungültig, Slot leer |
| `Hardware nicht unterstuetzt (Flashgroesse/SWAP_BANK) -> Halt` | falsches Bauteil oder SWAP_BANK gesetzt |

Danach setzt der Bootloader USART2 zurück. Im Update-Modus gibt es keine weiteren Ausgaben.

## 5. App: Startmeldung

```
=== LED-Dimmer App 0.2.0-dev (Bootloader-Schnittstelle 1.1.0-dev) ===
Reset: POR/BOR PIN (RSR 0x........)
Start: ueber Bootloader (VTOR 0x08012000), R_SENSE 1800 Ohm
Ausgaenge: EIN ist gesperrt (Bring-up), AUS ist echt. 'help' fuer Befehle.
[0.020] CAN: FEHLER
[0.031] Speicher: OK
[0.250] CAN: ok
```

- **Reset**: Ursachen aus RCC_RSR (`POR/BOR`, `PIN`, `SOFTWARE`, `IWDG`, `WWDG`, `LOW-POWER`). Die Flags werden danach gelöscht. Welche Kombination bei welchem Reset kommt, beim ersten Test notieren (Einschalten, NRST/ST-Link, `reset`).
- **Start**: `ueber Bootloader` (VTOR 0x08012000) oder `direkt (ohne Bootloader)` beim Debuggen nur der App.
- `CAN: FEHLER` direkt nach dem Start ist normal, bis der CAN-Task läuft. `Speicher: LEER` oder `NICHT GEFUNDEN` beim allerersten Start mit leerem EEPROM.

## 6. Befehlsreferenz

Allgemein:

- Eine Zeile, Wörter durch Leerzeichen getrennt, Groß-/Kleinschreibung egal, max. 48 Zeichen.
- Kanalnummern **1..4** wie auf der Platine (K1..K4). Prozentwerte ganze Zahlen 0..100.
- Backspace löscht das letzte Zeichen.

### `help` (oder `?`)

Listet alle Befehle.

### `stat`

Gesamtstatus.

```
> stat
App 0.2.0-dev, Laufzeit 12.345 s, Regelzyklen 2469
Speicher: OK
CAN: ok, RX verworfen 0, HW verloren 0, Bus-off 0, Antwortfehler 0
Debug-UART: TX verworfen 0, RX verloren 0
  K1 AUS 100.00 % (LAST 100.00 %, Low-Light 5.00 %) Fehler 0x0
  K2 AUS 100.00 % (LAST 100.00 %, Low-Light 5.00 %) Fehler 0x0
  K3 AUS 100.00 % (LAST 100.00 %, Low-Light 5.00 %) Fehler 0x0
  K4 AUS 100.00 % (LAST 100.00 %, Low-Light 5.00 %) Fehler 0x0
```

| Feld | Bedeutung |
|---|---|
| Regelzyklen | Durchläufe des Control-Tasks (5 ms); muss steigen |
| Speicher | letztes Ergebnis Laden/Speichern EEPROM: OK, LEER, DEFEKT, IO-FEHLER, NICHT GEFUNDEN, NICHT BEREIT … |
| CAN | `ok` oder `FEHLER` (Bus-off, Init), Zähler verworfener/verlorener Frames, Bus-off-Ereignisse, falsch zugeordnete Antworten |
| Debug-UART | wegen vollem Sendepuffer verworfene Zeilen, verlorene Empfangszeichen |
| Kn | EIN/AUS, angesteuerte (bei AUS: zuletzt angesteuerte) Helligkeit, LAST, Low-Light, Fehlerbits (1 Überstrom, 2 Treiber, 4 Ausgang) |

### `adc`

Einmalmessung aller vier ADC-Eingänge.

```
> adc
  VIN1 raw 1360 = 1096 mV am Pin, Versorgung ca. 12.05 V
  VIN2 raw 1357 = 1093 mV am Pin, Versorgung ca. 12.02 V
  IS_A raw    3 =    2 mV, Strom ca. 4 mA
  IS_B raw    2 =    1 mV, Strom ca. 2 mA
```

- VIN1/VIN2 (PC0/PC1): Versorgung = mV × 11 (Teiler 1:11). Mit Multimeter vergleichen.
- IS_A/IS_B (PC2/PC3): Strom = mV × 3700 / R_SENSE (typisches kILIS). Nur gültig, wenn DEN des BTS an ist (`diag`).
- Ab 3,0 V am IS-Pin steht dahinter `SAETTIGUNG (BTS-Fehler/Ueberstrom?)`.
- Fehlermeldung: `ADC: keine Messung (nicht gestartet oder Timeout)`.

### `bts`

Pegel der BTS7020-Steuerpins, welcher Kanal gerade auf IS liegt, PWM-Zustand, danach die `adc`-Ausgabe.

```
> bts
BTS A (Q1): IN0(K2) 0 IN1(K1) 0 DEN 1 DSEL 1 -> IS_A zeigt K1
BTS B (Q2): IN0(K4) 0 IN1(K3) 0 DEN 0 DSEL 0 -> IS_B zeigt K4
PWM TIM8: aus, CCR1..4 0 0 0 0 von 1000
  VIN1 raw 1360 = ...
```

Zuordnung: K1 = IN1_A (PB8), K2 = IN0_A (PB7), K3 = IN1_B (PC13), K4 = IN0_B (PE2); DEN_A PB9, DEN_B PC14, DSEL_A PD2, DSEL_B PC15. Angezeigt werden die gesetzten Ausgangspegel (ODR), nicht die gemessenen.

### `ch <n> <0..100>` und `ch <n> off`

Schaltbefehl über den Dimmer, gleicher Weg wie ein CAN-Befehl (inkl. Speichern nach 10 s). `0` und `off` schalten aus und behalten LAST.

```
> ch 1 50
K1: Befehl gesendet (50 %)
K1: NOT_READY (Ausgaenge gesperrt)
> ch 1 off
K1: Befehl gesendet (0 %)
K1: OK
```

Mögliche Antworten: `OK`, `UNGUELTIG`, `GESPERRT (Fehler)` (Fehlerbit gesetzt), `NOT_READY (Ausgaenge gesperrt)`, `IO-FEHLER`. EIN ist bis zur Freigabe in Phase 4 absichtlich gesperrt. `K1: Warteschlange voll` = mehr als 4 Befehle in Folge.

### `pwm <n> <0..100>` und `pwm off`

Setzt **nur** die PWM (TIM8, 1 kHz, PB3..PB6) eines Kanals. Die BTS7020-Eingänge bleiben LOW, es fließt kein Laststrom. Gedacht für Phase 3: Kanal-LEDs D18–D21 und Oszi an PB3..PB6.

```
> pwm 2 25
PWM K2 = 25 % (CCR 250), BTS bleibt aus
> pwm off
PWM aus
```

`pwm off` setzt alle vier Kanäle auf 0 und schaltet den Timer-Ausgang ab (Zustand nach dem Start). Ein AUS-Befehl für diesen Kanal (Taster, CAN, `ch`, Restore) setzt dessen PWM ebenfalls auf 0.

### `diag <n>` und `diag off`

Schaltet DEN des zugehörigen BTS ein und DSEL so, dass IS den Kanal n zeigt. Die Ausgänge bleiben aus.

```
> diag 1
DEN A an, DSEL A = 1 -> IS_A zeigt K1
> diag 4
DEN B an, DSEL B = 0 -> IS_B zeigt K4
> diag off
DEN A/B aus
```

K1/K3: DSEL = 1, K2/K4: DSEL = 0. Nach dem Umschalten 1 ms warten, bevor gemessen wird (IS-Einschwingzeit bis 400 µs).

### `mon <ms>`

Statuszeile alle 100..10000 ms, `mon 0` schaltet aus.

```
> mon 500
Monitor an
[12.340] VIN1 12.05 V VIN2 12.02 V IS_A 2 mV IS_B 1 mV K:----
[12.840] VIN1 12.05 V VIN2 12.02 V IS_A 3012 mV! IS_B 1 mV K:1---
> mon 0
Monitor aus
```

`!` hinter einem IS-Wert = Sättigung (≥ 3,0 V). `K:` zeigt eingeschaltete Kanäle (`1`..`4`, `-` = aus).

### `log on` / `log off`

Ereignisausgabe an oder aus (Standard: an).

| Ereignis | Beispiel |
|---|---|
| Taster (Rohpegel PA4..PA7, vor der Entprellung, 10-ms-Raster) | `[3.210] Taster 1 gedrueckt`, `[3.420] Taster 1 losgelassen` |
| Kanaländerung (Taster, CAN, `ch`, Restore) | `[3.560] K1 EIN 5.00 % (LAST 5.00 %) Fehler 0x0` |
| Speicher | `[13.570] Speicher: OK` |
| CAN-Zustand | `[20.100] CAN: FEHLER`, `[21.300] CAN: ok` |

Zeitstempel in Sekunden seit Start der App. Damit lassen sich Tasterzeiten (350/600/4000 ms) und die 10-s-Speicherung direkt ablesen.

### `load <n> <0..100> [mA]` und `load off` – Lasttest

Schaltet Kanal n **wirklich ein**, an der Bring-up-Sperre des Dimmers vorbei: BTS-Eingang (IN), DEN und DSEL des Kanals HIGH bzw. passend, PWM (TIM8) mit dem angegebenen Duty. Gedacht für den ersten Lasttest auf dem Labortisch, **nur mit Netzteil-Strombegrenzung**.

```
> load 1 50 800
Lasttest K1: BTS EIN, PWM 50 %, Abschaltung ab 800 mA oder IS >= 3000 mV, max. 60 s. 'load off' beendet.
> load off
Lasttest K1 beendet: load off (nach 12.4 s, IS max. 205 mV = ca. 421 mA)
```

- Stromgrenze 100..6000 mA, ohne Angabe **1000 mA**. Prozent 0 ist erlaubt (BTS ein, PWM-FET aus: Offen-Last-Verhalten).
- Überwachung im 10-ms-Raster der Konsole: Abschaltung bei IS ≥ 3,0 V (Sättigung = BTS-Fehler/Überstrom) oder Strom über der Grenze; Umrechnung mit R_SENSE wie bei `adc`. Gemessen wird der Augenblickswert; bei kleinem Duty trifft die Messung nicht jede Einschaltphase.
- Automatisches Ende nach **60 s**. Ebenso bei `load off`, `pwm off`, `diag off`, `reset`, einem neuen `load` und sobald der Dimmer den Ausgang dieses Kanals auf AUS setzt (z. B. AUS über Taster, CAN oder `ch n off`).
- Am Ende steht der höchste gemessene IS-Wert (Spitzenwert). Während des Tests zeigen `bts` und `mon` die Pegel und Messwerte; die Kanalanzeige `K:` von `mon` bleibt `-`, weil der Dimmer den Kanal weiter als AUS führt.
- Die Software-Abschaltung ersetzt keine Strombegrenzung am Netzteil. Nur im Debug-Build vorhanden.

### `ble`, `ble on`, `ble off`, `ble state` – Proteus IV

Die App hält das Modul bis zum BLE-Treiber im Reset (/RESET = PA15 LOW, UART_ENABLE = PC10 HIGH = aus). Diese Befehle steuern das Modul direkt (USART1 115200 8N1 mit RTS/CTS, Registerzugriff, Protokoll laut Proteus-IV-Handbuch).

| Befehl | Wirkung |
|---|---|
| `ble` | Pegel von /RESET, UART_EN, MODE_0/1, LED_0 (PC6), LED_1 (PC7), CTS/RTS |
| `ble on` | MODE_0/1 LOW (Command-Mode), UART_EN LOW, 10 ms Reset-Puls, dann Reset frei; zeigt 1 s lang empfangene Bytes |
| `ble state` | sendet `CMD_GETSTATE_REQ` (`02 01 00 00 03`) und zeigt die Antwort 300 ms lang |
| `ble off` | Modul wieder in Reset, UART aus |

```
> ble on
BLE: Reset freigegeben, warte 1 s auf Startmeldung
  6 Bytes: 02 81 01 00 01 83
  STARTUP_IND, Modus 0x01
  D16 (LED_0) sollte jetzt blinken (Advertising, 1 s an/aus), Name in nRF Connect z. B. "Proteus-IV"
> ble state
BLE: GETSTATE_REQ gesendet
  8 Bytes: 02 41 03 00 00 01 01 40
  GETSTATE_CNF: Status 0x00, Modus 0x01, Info 0x01
```

Erwartet: `STARTUP_IND` (0x81) nach dem Reset, `GETSTATE_CNF` (0x41) mit Status 0x00, Modus 0x01 (Command-Mode), Info 0x01 (Advertising). D16 (LED_0) blinkt beim Advertising, D15 (LED_1) leuchtet bei bestehender Verbindung. `keine Antwort` bzw. `Senden blockiert (CTS vom Modul fehlt?)`: Versorgung, Lötstellen und RTS/CTS-Leitungen (PA11/PA12 ↔ IC1 Pin 16/17) prüfen. Ein laufender `load`-Test wird auch während des Wartens überwacht.

### `reset`

```
> reset
Neustart...
```

Software-Reset; danach folgen Bootloader-Zeilen und Startmeldung.

### Fehlermeldungen

| Ausgabe | Ursache |
|---|---|
| `Unbekannter Befehl, 'help' zeigt alle` | Befehlswort unbekannt |
| `Falsche Parameter, 'help' zeigt alle` | Kanal nicht 1..4, Wert außerhalb, Parameter fehlt oder zu viele |
| `Zeile zu lang (max. 48 Zeichen)` | Zeile verworfen |

## 7. Fehlersuche

| Problem | Prüfen |
|---|---|
| Keine Ausgabe | TX/RX gekreuzt? GND verbunden? 115200 8N1? Debug-Build geflasht (Release hat keinen UART)? |
| Nur Zeichensalat | Baudrate; 3,3-V-Adapter; bei Bootloader-Zeilen: Resettakt 48 MHz vorausgesetzt |
| Ausgabe ja, Eingabe nein | Adapter-TX an J11-3? Flusssteuerung aus? |
| Doppelte Zeichen | lokales Echo im Terminal ausschalten |
| `TX verworfen` steigt | Terminal zu langsam oder `mon` zu schnell; `mon` langsamer stellen oder `log off` |

## 8. Umrechnung und Grenzen

- ADC 12 bit, Referenz 3,3 V angenommen (VREF+ = 3V3), keine VREFINT-Korrektur.
- Strom: typisches kILIS 3700; Streuung laut Datenblatt ±4 % bei 4 A, ±12 % bei 1 A. Für genaue Werte in Phase 4 je Kanal kalibrieren.
- Sättigung ab 3,0 V ist die geplante Fehlerschwelle aus Phase 4 (BTS-Fehler oder Überstrom ab ca. 6,2 A).

## 9. Technik

- App: `app/src/debug_console.c` (Task „DebugUart“, Priorität 1, 10-ms-Raster), Parser `app/src/debug_cmd.c` mit Hosttest `tests/test_debug_cmd.c`.
- Senden: 2-KiB-Ringpuffer, Übertragung per USART2-Interrupt (HAL_UART_Transmit_IT), Priorität 15 (niedrigste, FDCAN hat 5). Ist der Puffer voll, wird die ganze Zeile verworfen und gezählt; keine Task wartet auf die UART. Kein DMA, weil der Cube-Export UART-DMA nicht aktiviert hat (`USE_HAL_UART_DMA 0`).
- Empfang: 1 Byte per Interrupt in einen 64-Byte-Ringpuffer.
- ADC1 nutzt bisher nur die Konsole (Kalibrierung und Start einmal, dann 4 Wandlungen per Polling bei angehaltenem Scheduler). Mit dem Messtreiber aus Phase 4 liest die Konsole dessen Werte.
- `ch` läuft über eine eigene Queue (`dimmer_runtime_debug_submit()`), damit die CAN-Antwortverwaltung keine fremden Antworten sieht.
- Bootloader: `bootloader/src/boot_main.c`, nur TX, Registerzugriff, Resettakt 48 MHz, danach RCC-Reset von USART2 und PA2 zurück auf analog.
