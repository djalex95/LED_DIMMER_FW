# Debug-UART (J11): Anschluss und Befehlsreferenz

Stand 16.12.2026. Die Konsole auf J11 ist Teil der Debug-Firmware. Der Release-Build enthält weder die Konsole noch die Startausgabe des Bootloaders. Ein BLE- oder CAN-Update ersetzt nur die Anwendung. Ein bereits installierter Debug-Bootloader kann daher auch vor einer Release-App Startzeilen ausgeben.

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
- Die Konsole und die Bootloader-Startzeilen erfordern eine Debug-Konfiguration (`Debug` oder `debug_GCC_…`). `DIMMER_RELEASE=ON` sperrt beides auch bei gesetzter UART-Option.
- Abschalten im Debug-Build: `-DDIMMER_DEBUG_UART=OFF`.
- Strom-Umrechnung bei anderem R_SENSE (R18/R20): CMake-Option `-DDIMMER_IS_RSENSE_OHM=<Ohm>` beim Konfigurieren, z. B. 1500 (Prototyp 1, 1,5 kΩ) oder 180 (unveränderte Rev 0.5). Standard 1800 = Rev 0.6. Die Startmeldung zeigt den eingestellten Wert.

## 4. Bootloader: Startzeilen

Direkt nach dem Reset, blockierend, ca. 5–8 ms:

```
LED-Dimmer Bootloader 1.1.0-dev
App 0.2.0 valid -> start
```

Statt der zweiten Zeile kommt eine dieser Meldungen:

| Ausgabe | Bedeutung |
|---|---|
| `button BTN4 pressed -> update mode (CAN)` | Recovery per Taster 4 beim Reset |
| `update request from app -> update mode (CAN)` | ENTER per CAN (TAMP „LDUP“) |
| `flash ECC error -> update mode (CAN)` | Doppel-ECC-Fehler im letzten Lauf |
| `no valid app image -> update mode (CAN)` | Manifest oder CRC ungültig, Slot leer |
| `Hardware not supported (flash size/SWAP_BANK) -> halt` | falsches Bauteil oder SWAP_BANK gesetzt |

Danach setzt der Bootloader USART2 zurück. Im Update-Modus gibt es keine weiteren Ausgaben.

## 5. App: Startmeldung

```
=== LED-Dimmer App 0.2.0-dev (bootloader interface 1.1.0-dev) ===
Reset: POR/BOR PIN (RSR 0x........)
Start: via bootloader (VTOR 0x08012000), R_SENSE 1800 Ohm
Outputs: bring-up lock, ON needs 'unlock <n>' (or BLE UNLOCK) per channel, OFF is real. 'help' lists commands.
[0.020] CAN: ERROR
[0.031] Storage: OK
[0.250] CAN: ok
```

- **Reset**: Ursachen aus RCC_RSR (`POR/BOR`, `PIN`, `SOFTWARE`, `IWDG`, `WWDG`, `LOW-POWER`). Die Flags werden danach gelöscht. Welche Kombination bei welchem Reset kommt, beim ersten Test notieren (Einschalten, NRST/ST-Link, `reset`).
- **Start**: `via bootloader` (VTOR 0x08012000) oder `direct (no bootloader)` beim Debuggen nur der App.
- `CAN: ERROR` direkt nach dem Start ist normal, bis der CAN-Task läuft. `Storage: EMPTY` oder `NOT FOUND` beim allerersten Start mit leerem EEPROM.

## 6. Befehlsreferenz

Allgemein:

- Eine Zeile, Wörter durch Leerzeichen getrennt, Groß-/Kleinschreibung egal, max. 48 Zeichen.
- Kanalnummern **1..4** wie auf der Platine (K1..K4, in der Ausgabe CH1..CH4). Prozentwerte ganze Zahlen 0..100.
- Backspace löscht das letzte Zeichen.
- Pfeil hoch/runter blättert durch die letzten 8 Befehle (wie in einer Linux-Shell; ANSI `ESC [ A`/`ESC [ B`, die Zeile wird mit `CR ESC [ K` neu gezeichnet). Die geholte Zeile lässt sich mit Backspace ändern und mit Enter ausführen. Leere Zeilen und direkte Wiederholungen werden nicht gespeichert. Pfeil links/rechts und andere Sondertasten werden ignoriert. Das Terminal muss ANSI/VT100 verstehen (PuTTY, Tera Term, VS Code Serial Monitor im Terminal-Modus).

### `help` (oder `?`)

Listet alle Befehle.

### `stat`

Gesamtstatus.

```
> stat
App 0.2.0-dev, uptime 12.345 s, control cycles 2469
Storage: OK
PWM: 1000 Hz, function CH1..CH4: CIE LIN CIE CIE, HW trip 6000 mA, start LAST
Names CH1..CH4: "Salon" "" "" "Kabine ach"
CAN: ok, RX dropped 0, HW lost 0, bus-off 0, reply mismatch 0
CAN controller: error active, TEC 0, REC 0
Debug UART: TX dropped 0, RX lost 0, ADC overruns repeated 0
UART errors TX 0 RX 0, restarts TX 0 RX 0, trace timeouts 0
  CH1 ON 40.00 % (LAST 40.00 %, low light 5.00 %) faults 0x0, 412 mA (peak 1030), trip 5000 mA RELEASED
  CH2 OFF 100.00 % (LAST 100.00 %, low light 5.00 %) faults 0x0, 0 mA (peak 0), trip 5000 mA
  CH3 OFF 100.00 % (LAST 100.00 %, low light 5.00 %) faults 0x0, 0 mA (peak 0), trip 5000 mA
  CH4 OFF 100.00 % (LAST 100.00 %, low light 5.00 %) faults 0x0, 0 mA (peak 0), trip 5000 mA DISABLED
```

`start LAST|OFF` = Startverhalten aller Kanäle, `Names` = Kanalnamen. Kanalzeile: `RELEASED` = freigegeben (Bring-up-Sperre), `DISABLED` = per Konfiguration deaktiviert (BLE `SET_CONFIG`), Einschalten nicht möglich.

| Feld | Bedeutung |
|---|---|
| control cycles | Durchläufe des Control-Tasks (5 ms); muss steigen |
| Storage | letztes Ergebnis Laden/Speichern EEPROM: OK, EMPTY, CORRUPT, IO ERROR, NOT FOUND, NOT READY … |
| CAN | `ok` oder `ERROR` (Bus-off, Init), Zähler verworfener/verlorener Frames, Bus-off-Ereignisse, falsch zugeordnete Antworten |
| CAN controller | Fehlerzustand des FDCAN (error active, error passive, BUS-OFF) mit Sende- (TEC) und Empfangsfehlerzähler (REC). Ist der Dimmer allein am Bus (PCAN geschlossen, kein Cerbo), quittiert niemand: TEC bleibt bei 128 und `error passive (no ACK from other nodes?)` erscheint. Das ist normal und führt nicht zu Bus-off. Sobald ein anderes Gerät quittiert, sinkt TEC mit jedem gesendeten Frame wieder auf 0. |
| Debug UART | Verworfene Ausgaben, Empfangsverluste und ADC-Wiederholungen |
| UART errors | Sende- und Empfangsfehler, Neustarts je Richtung und Zeitüberschreitungen bei trace |
| CHn | ON/OFF, angesteuerte (bei AUS: zuletzt angesteuerte) Helligkeit, LAST, Low-Light, Fehlerbits (1 Überstrom, 2 Treiber, 4 Ausgang), Strom Mittel-/Spitzenwert (`-` = gerade kein Messwert), Auslösestrom, `RELEASED` = freigegeben |

### `adc`

Einmalmessung aller vier ADC-Eingänge.

```
> adc
  VIN1 raw 1360 = 1096 mV at pin, supply approx. 12.05 V
  VIN2 raw 1357 = 1093 mV at pin, supply approx. 12.02 V
  IS_A raw    3 =    2 mV, current approx. 4 mA
  IS_B raw    2 =    1 mV, current approx. 2 mA
```

- VIN1/VIN2 (PC0/PC1): Versorgung = mV × 11 (Teiler 1:11). Mit Multimeter vergleichen.
- IS_A/IS_B (PC2/PC3): Strom = mV × 3700 / R_SENSE (typisches kILIS). Nur gültig, wenn DEN des BTS an ist (`diag`).
- Ab 3,0 V am IS-Pin steht dahinter `SATURATED (BTS fault/overcurrent?)`.
- Fehlermeldung: `ADC: no reading (not started or timeout)`.

### `bts`

Pegel der BTS7020-Steuerpins, welcher Kanal gerade auf IS liegt, PWM-Zustand, danach die `adc`-Ausgabe.

```
> bts
BTS A (Q1): IN0(CH2) 0 IN1(CH1) 0 DEN 1 DSEL 1 -> IS_A shows CH1
BTS B (Q2): IN0(CH4) 0 IN1(CH3) 0 DEN 0 DSEL 0 -> IS_B shows CH4
PWM TIM8: off, CCR1..4 0 0 0 0 of 1000
  VIN1 raw 1360 = ...
```

Zuordnung: K1 = IN1_A (PB8), K2 = IN0_A (PB7), K3 = IN1_B (PC13), K4 = IN0_B (PE2); DEN_A PB9, DEN_B PC14, DSEL_A PD2, DSEL_B PC15. Angezeigt werden die gesetzten Ausgangspegel (ODR), nicht die gemessenen.

### `ch <n> <0..100>` und `ch <n> off`

Schaltbefehl über den Dimmer, gleicher Weg wie ein CAN-Befehl (inkl. Speichern nach 10 s). `0` und `off` schalten aus und behalten LAST.

```
> ch 1 50
CH1: command sent (50 %)
CH1: NOT READY (outputs locked)
> ch 1 off
CH1: command sent (0 %)
CH1: OK
```

Mögliche Antworten: `OK`, `INVALID`, `LOCKED (fault)` (Kanal war ausgelöst; der Fehler ist jetzt gelöscht, `ch` noch einmal schaltet ein), `NOT READY (outputs locked)`, `IO ERROR`. EIN ist bis zur Freigabe in Phase 4 absichtlich gesperrt. `CH1: queue full` = mehr als 4 Befehle in Folge.

### `pwm <n> <0..100>` und `pwm off`

Setzt **nur** die PWM (TIM8, 1 kHz, PB3..PB6) eines Kanals. Die BTS7020-Eingänge bleiben LOW, es fließt kein Laststrom. Gedacht für Phase 3: Kanal-LEDs D18–D21 und Oszi an PB3..PB6.

```
> pwm 2 25
PWM CH2 = 25 % (CCR 250), BTS stays off
> pwm off
PWM off
```

`pwm off` setzt alle vier Kanäle auf 0 und schaltet den Timer-Ausgang ab (Zustand nach dem Start). Ein AUS-Befehl für diesen Kanal (Taster, CAN, `ch`, Restore) setzt dessen PWM ebenfalls auf 0.

### `diag <n>` und `diag off`

Schaltet DEN des zugehörigen BTS ein und DSEL so, dass IS den Kanal n zeigt. Die Ausgänge bleiben aus.

```
> diag 1
DEN A on, DSEL A = 1 -> IS_A shows CH1
> diag 4
DEN B on, DSEL B = 0 -> IS_B shows CH4
> diag off
DEN A/B off
```

K1/K3: DSEL = 1, K2/K4: DSEL = 0. Nach dem Umschalten 1 ms warten, bevor gemessen wird (IS-Einschwingzeit bis 400 µs).

### `mon <ms>`

Statuszeile alle 100..10000 ms, `mon 0` schaltet aus.

```
> mon 500
Monitor on
[12.340] VIN1 12.05 V VIN2 12.02 V IS_A 2 mV IS_B 1 mV CH:----
[12.840] VIN1 12.05 V VIN2 12.02 V IS_A 3012 mV! IS_B 1 mV CH:1---
> mon 0
Monitor off
```

`!` hinter einem IS-Wert = Sättigung (≥ 3,0 V). `CH:` zeigt eingeschaltete Kanäle (`1`..`4`, `-` = aus).

### `log on` / `log off`

Ereignisausgabe an oder aus (Standard: an).

| Ereignis | Beispiel |
|---|---|
| Taster (Rohpegel PA4..PA7, vor der Entprellung, 10-ms-Raster) | `[3.210] Button 1 pressed`, `[3.420] Button 1 released` |
| Kanaländerung (Taster, CAN, `ch`, Restore, Low-Light, Startoption) | `[3.560] CH1 ON 5.00 % (LAST 5.00 %, low light 5.00 %, start LAST) faults 0x0` |
| Speichervorgang abgeschlossen (ca. 10 s nach der letzten Änderung) | `[13.570] Storage: saved (OK)`, bei Fehler `[13.570] Storage: save failed (<Status>)` |
| Speicherstatus ohne neuen Speichervorgang (z. B. Laden beim Start) | `[0.120] Storage: OK` |
| CAN-Zustand | `[20.100] CAN: ERROR`, `[21.300] CAN: ok` |

Zeitstempel in Sekunden seit Start der App. Damit lassen sich Tasterzeiten (350/600/4000 ms) und die 10-s-Speicherung direkt ablesen.

### `load <n> <0..100> [mA]` und `load off` – Lasttest

Schaltet Kanal n **wirklich ein**, an der Bring-up-Sperre des Dimmers vorbei: BTS-Eingang (IN), DEN und DSEL des Kanals HIGH bzw. passend, PWM (TIM8) mit dem angegebenen Duty. Gedacht für den ersten Lasttest auf dem Labortisch, **nur mit Netzteil-Strombegrenzung**.

```
> load 1 50 800
Load test CH1: BTS ON, PWM 50 %, trips above 800 mA or IS >= 3000 mV, max. 60 s. 'load off' ends it.
> load off
Load test CH1 ended: load off (after 12.4 s, IS max. 205 mV = approx. 421 mA)
```

- Stromgrenze 100..5000 mA, ohne Angabe **1000 mA**. Prozent 0 ist erlaubt (BTS ein, PWM-FET aus: Offen-Last-Verhalten).
- Überwachung im 10-ms-Raster der Konsole: Abschaltung bei IS ≥ 3,0 V (Sättigung = BTS-Fehler/Überstrom) oder Strom über der Grenze; Umrechnung mit R_SENSE wie bei `adc`. Gemessen wird der Augenblickswert; bei kleinem Duty trifft die Messung nicht jede Einschaltphase.
- Automatisches Ende nach **60 s**. Ebenso bei `load off`, `pwm off`, `diag off`, `reset`, einem neuen `load` und sobald der Dimmer den Ausgang dieses Kanals auf AUS setzt (z. B. AUS über Taster, CAN oder `ch n off`).
- Am Ende steht der höchste gemessene IS-Wert (Spitzenwert). Während des Tests zeigen `bts` und `mon` die Pegel und Messwerte; die Kanalanzeige `CH:` von `mon` bleibt `-`, weil der Dimmer den Kanal weiter als AUS führt.
- Abgelehnt, solange ein Kanal desselben BTS über den Dimmer EIN ist. Während des Tests misst die FW diesen BTS nicht selbst (DSEL gehört dem Test).
- Die Software-Abschaltung ersetzt keine Strombegrenzung am Netzteil. Nur im Debug-Build vorhanden.

### `unlock <n> [mA]` – Kanal freigeben (Bring-up-Sperre)

Gibt Kanal n bis zum nächsten Reset frei. Danach schaltet der Dimmer den Kanal **wirklich**: Taster, `ch`, CAN, BLE und die Wiederherstellung nach dem Start setzen BTS-Eingang (IN), DEN und den PWM-Duty aus der Helligkeit. Dasselbe geht über BLE mit `UNLOCK` (docs/BLE_APP_PROTOCOL.md).

```
> unlock 1 800
CH1 released until reset: ON via buttons/ch/CAN/BLE is real, trips above 800 mA (peak) or IS >= 3000 mV.
  Fault of CH1 is cleared if it is OFF. A pending restore switches it on within 100 ms.
CH1: OK
> ch 1 40
CH1: command sent (40 %)
CH1: OK
```

- Strommessung und Überstromschutz laufen seit 13.12.2026 in der FW selbst (`app/src/output_stage.c`), nicht mehr in der Konsole, und gelten für jeden eingeschalteten Kanal. Alle 10 ms misst die FW eine Serie über etwa 1,2 ms (Mittel- und Spitzenwert). Liegt der Spitzenwert zweimal nacheinander über dem Auslösestrom oder ist IS ≥ 3,0 V, geht IN sofort auf LOW und der Dimmer verriegelt den Kanal mit Fault (ERR-LED, CAN, BLE). In den ersten 30 ms nach dem Einschalten wird nicht ausgelöst.
- Auslösestrom: Werkswert 5000 mA pro Kanal. `unlock n mA` setzt ihn bis zum Reset (100..5000 mA im Debug-Build), ohne Angabe bleibt er, wie er ist. `stat` zeigt ihn als `trip`.
- Beide Kanäle eines BTS7020 dürfen gleichzeitig freigegeben und eingeschaltet sein. Die FW schaltet DSEL dann abwechselnd um und misst jeden Kanal alle 40 ms.
- Ein erneutes `unlock n` löscht den Fault (nur bei AUS), ebenso `reset`, CAN (Op 1) oder BLE `RESET_FAULT`.
- Die Freigabe liegt nur im RAM. Nach jedem Reset ist wieder alles gesperrt. `stat` markiert freigegebene Kanäle mit `RELEASED`.
- War der Kanal vor dem Start EIN gespeichert, schaltet die Wiederherstellung ihn spätestens 100 ms nach `unlock` ein.
- Die Sperre ist eine Bauoption: CMake `-DDIMMER_BRINGUP_LOCK=OFF` gibt alle Kanäle ab dem Start frei (Schutz bleibt aktiv), Standard ist `ON`.

### `trace <n> [ms] [us]` – Stromverlauf aufzeichnen

Tastet den IS-Wert von Kanal n (IS_A für CH1/CH2, IS_B für CH3/CH4) eine Zeit lang so schnell wie möglich ab und gibt danach alle Messwerte als CSV aus. Die Ausgabe wird ins Terminal kopiert und mit `tools/plot_trace.py` als Stromkurve angezeigt.

- `ms` Dauer 1..1000, ohne Angabe **10 ms** (ca. 10 PWM-Perioden bei 1 kHz).
- `us` Abtastabstand 0..10000 µs, ohne Angabe bzw. 0 = **so schnell wie möglich**.
- Abtastrate „so schnell wie möglich“ (geschätzt aus der Cube-Konfiguration: ADC-Takt 36 MHz, 289,5 + 12,5 Takte je Rang = 8,4 µs; gewandelt wird nur bis zum IS-Rang): **IS_A ca. 35 kHz** (3 Ränge, ca. 28 µs je Messwert), **IS_B ca. 27 kHz** (4 Ränge, ca. 37 µs). Der wirkliche Wert steht als `rate_hz` in der Kopfzeile. Bei 1-kHz-PWM sind das ca. 27..35 Punkte pro Periode.
- Puffer: **1024 Messwerte** (4 KiB RAM). Bei voller Rate reicht er für ca. 29 ms (IS_A) bzw. 38 ms (IS_B); danach endet die Aufnahme früher (`stop=buffer_full`), und die Konsole schlägt einen passenden Abtastabstand vor, z. B. `trace 1 1000 977` (1024 Messwerte über 1 s).
- Zeitstempel in µs aus dem Zykluszähler (DWT CYCCNT, 144 MHz) ab dem ersten Messwert.
- DEN/DSEL werden wie bei `diag` auf den Kanal gestellt und danach zurückgesetzt. Läuft auf dem Kanal ein `load`-Test, bleiben sie, wie sie sind; ist der Kanal über den Dimmer EIN, bleiben sie danach gesetzt. Während der Aufnahme misst die FW diesen BTS nicht selbst, `trace` prüft den Kanal dafür bei jedem Sample gegen Auslösestrom und Sättigung. Abgelehnt wird `trace`, wenn auf dem anderen Kanal desselben BTS ein `load`-Test läuft oder er EIN ist (DSEL zeigt nur einen IS-Wert).
- Schutz während der Aufnahme: Läuft auf dem Kanal `load` oder ist er freigegeben und EIN, wird **jeder Messwert** gegen dieselben Grenzen geprüft wie bei `load`/`unlock` (IS ≥ 3,0 V, Stromgrenze, `load`-Zeitlimit, 30 ms Austastung nach dem Einschalten bei `unlock`) und genauso abgeschaltet. Alle anderen Kanäle werden weiter alle 10 ms überwacht, auch während der CSV-Ausgabe. Nach einer Abschaltung läuft die Aufnahme weiter und zeigt den Stromabfall.
- Der Scheduler wird nur für eine Wandlungssequenz (≤ 37 µs) angehalten; Control-, CAN- und Storage-Task laufen weiter. Verzögert ein Interrupt das Auslesen eines Rangs (ADC-Overrun), wird die Sequenz wiederholt (`adc_overruns` in der Ausgabe, Summe in `stat`).
- Ausgabe: ca. 22 Byte je Zeile, bei 115200 Baud knapp 1 s für die ca. 350 Messwerte der Standarddauer 10 ms, ca. 2 s für einen vollen Puffer. Auf freien Platz wartet die Konsole höchstens 500 ms je Zeile. Nach einem Neustart des Sendepfads bricht sie die laufende Ausgabe ab. Ein zweites Zeitlimit beendet die Aufnahme spätestens 100 ms nach der angeforderten Dauer, falls der Zykluszähler stehen bleibt. **`q` oder Strg+C bricht die Ausgabe ab** (`# aborted`). Während der Ausgabe werden keine Befehle angenommen.
- Umrechnung wie bei `adc`: mV = raw · 3300 / 4095, mA = mV · kILIS / R_SENSE (Werte aus der Kopfzeile). Nur im Debug-Build vorhanden.

```
> unlock 1 2000
> ch 1 30
> trace 1
Trace CH1 (IS_A) 10 ms, as fast as possible ...
# trace CH1 IS_A samples=352 duration_us=10012 rate_hz=35100 rsense=1500 kilis=3700
# stop=duration adc_overruns=0 ('q' aborts the output)
t_us,raw,mv,ma
0,12,9,22
28,618,498,1228
...
# end
Trace CH1: 352 samples in 10.012 ms (35100 Hz), min 22 mA, mean 391 mA, max 1260 mA
```

(Zahlen im Beispiel erfunden, nur zur Form.)

#### Kurve anzeigen: `tools/plot_trace.py`

Nur Python-Standardbibliothek, läuft z. B. mit dem Python von KiCad. Im Terminal alles von `# trace` bis `# end` markieren und kopieren (mehr schadet nicht: Prompt, Echo und Logzeilen werden ignoriert; mehrere Aufnahmen ergeben mehrere Diagramme), dann:

```powershell
$py = 'C:/Program Files/KiCad/10.0/bin/python.exe'
& $py tools\plot_trace.py                # liest die Zwischenablage
& $py tools\plot_trace.py trace.txt      # aus Datei, schreibt trace.html daneben
& $py tools\plot_trace.py --mpl trace.txt  # matplotlib-Fenster, falls installiert
& $py tools\plot_trace.py --selftest     # synthetische PWM-Daten -> Test-HTML
```

Das Skript schreibt eine eigenständige HTML-Seite (SVG: Strom in mA über Zeit in ms, Gitter, Mittelwertlinie, min/mean/max, Kanal und Rate aus der Kopfzeile, Fadenkreuz mit Messwert beim Überfahren, CSV-Download) neben die Eingabedatei bzw. nach `%TEMP%\trace_<Datum>_<Zeit>.html` und öffnet sie im Browser. Optionen: `-o datei.html`, `--no-open`, `--help`. Ohne Datei liest es stdin, wenn etwas hineingeleitet wird (`Get-Content t.txt | & $py tools\plot_trace.py`), sonst die Zwischenablage (`Get-Clipboard`).

### `ble`, `ble reset`, `ble unbond`, `ble secflags`, `ble pin` – BLE-Treiber (Proteus IV)

Seit 13.12.2026 betreibt der BLE-Treiber (`app/src/ble_runtime.c`) das Modul selbst: Start im Command-Mode, Gerätename setzen, App-Protokoll auf dem Datenkanal (siehe [BLE_APP_PROTOCOL.md](BLE_APP_PROTOCOL.md)). Die Konsole greift deshalb nicht mehr direkt auf USART1 zu, sie zeigt nur den Zustand des Treibers.

| Befehl | Wirkung |
|---|---|
| `ble` | Zustand, beworbener Name, Modulstarts, Verbindung (Connection-ID, maximale Nutzlast), Zähler für Nachrichten und Fehler, Pegel von /RESET, UART_EN, MODE_0/1, LED_0, LED_1 |
| `ble reset` | Modul neu starten (Reset-Puls, Namensprüfung) |
| `ble unbond` | alle im Modul gespeicherten Kopplungen löschen (läuft, sobald keine Verbindung offen ist); danach müssen Handy/PC neu koppeln |
| `ble secflags <0..9>` | Sicherheitseinstellung RF_SecFlags setzen: wird im EEPROM gespeichert (Key 4) und ins Modul geschrieben, sobald keine Verbindung offen ist (Modul startet neu). 0 = ohne Pairing (Entwicklung), 1 = Just Works, 5 = statischer Passkey/PIN (Werkseinstellung), weitere Werte siehe Proteus-IV-Handbuch |
| `ble pin <6 Ziffern>` | neue Kopplungs-PIN: gespeichert, ins Modul geschrieben, sobald keine Verbindung offen ist; danach werden alle Kopplungen gelöscht |

```
> ble
BLE: READY (advertising), name "LED-Dimmer-3FA9C21B", starts 1
     messages RX 0 TX 0 dropped 0, frame errors 0, UART errors 0
     security: SecFlags 5, bonds 0, last pairing status 0 level 0 (0 events), passkey requests 0, unbond 0, set 0
     PIN: factory (123456), set PIN 0, record store OK, factory reset -1
     /RESET (PA15) 1, UART_EN (PC10, 0 = on) 0, MODE_0 0, MODE_1 0, LED_0 (PC6) 1, LED_1 (PC7) 0
```

Zustände: `STARTING` (Reset frei, warten auf `CMD_STARTUP_IND`), `CONFIG` (Name lesen/schreiben), `READY (advertising)`, `CONNECTED`, `LINK OPEN` (App hat Notify eingeschaltet, Datenkanal offen), `ERROR (no answer)` (drei Starts ohne Antwort, neuer Versuch alle 10 s). Mit `log on` erscheinen Zustandswechsel als `[t] BLE: advertising` usw.

`PIN`: `factory (123456)` oder `own`, Ergebnis des letzten PIN-Schreibens ins Modul (0 ok, -2 keine Antwort, -1 noch keins), Ergebnis der letzten Speicherung des Sicherheitsdatensatzes, Werksreset über BLE (-1 keiner, 0 angestoßen, -2 abgelehnt).

`security`: RF_SecFlags und Zahl der Kopplungen im Modul (beim Start gelesen, -1 = nicht gelesen), Status/Stufe der letzten Pairing-Meldung (`CMD_SECURITY_IND`: 0 ok, 9 Pairing fehlgeschlagen), Passkey-Anfragen beim Koppeln (bei SecFlags 5 normal: das Modul antwortet selbst mit der gespeicherten PIN, die FW muss nichts tun; Log `[t] BLE: passkey requested by the peer (module answers with the stored PIN)`), Ergebnis des letzten `ble unbond` bzw. `ble secflags` (0 = ok, -2 = keine Antwort). Pairing-Ergebnisse erscheinen im Log als `[t] BLE: pairing/security status 9, level 1`.

**Stand Stufe 5 (Entscheidung Alex 13.12.2026):** Werkseinstellung SecFlags 5 mit PIN 123456. Der erste Start ohne gespeicherten Sicherheitsdatensatz schreibt PIN und SecFlags ins Modul, löscht alle Kopplungen und speichert den Datensatz. Mit SecFlags 1 koppelte Windows nicht (Status 9); mit PIN koppeln Handy und Windows (HW-Test 13.12.2026, Windows über `ble_update.py`, siehe FLASHING.md Abschnitt 5). Für die Entwicklung lässt sich die Kopplung weiterhin mit `ble secflags 0` abschalten (bleibt gespeichert).

Beim ersten Start mit dieser FW schreibt der Treiber den Namen `LED-Dimmer-<SN>` ins Modul (Modul-Flash, das Modul startet dabei einmal neu, `starts 2`). Danach wird nur noch bei einer Namensänderung geschrieben.

### `freq`, `curve`, `hwtrip`, `start`, `name` – PWM-Frequenz, Kanalfunktion, Hardware-Auslösestrom, Startverhalten, Kanalnamen

`freq 500` setzt die PWM-Frequenz aller Kanäle (Hz, 200–2000, Werk 1000); sie wird **nicht** gespeichert, nach jedem Start gilt 1 kHz. `curve 2 lin` stellt CH2 auf die lineare Kurve, `curve 2 cie` zurück auf CIE 1931 (Werk); das wird 2 s später gespeichert. Beides geht über den Control-Task wie die BLE-Befehle `SET_PWM`/`SET_CONFIG`; die Antwort erscheint als `All channels: OK` bzw. `CHn: OK`. `curve 1 switch` macht CH1 zum reinen Ein/Aus-Kanal (100 % beim Einschalten, jeder Tastendruck schaltet um, siehe BLE `ON_OFF`), `curve 1 cie` oder `lin` macht ihn wieder zum Dimmer. `hwtrip` zeigt den Hardware-Auslösestrom (höchster Kanalwert + 1 A, 2500–9500 mA, Rev 0.5 ohne Wirkung) und die Kanalwerte; setzen lässt er sich nicht mehr. `start off` lässt nach dem Einschalten der Versorgung alle Kanäle aus, `start last` (Werk) schaltet zuvor eingeschaltete Kanäle mit ihrer letzten Helligkeit wieder ein. `name 2 Salon` gibt CH2 einen Namen (bis 10 Zeichen, Leerzeichen erlaubt), `name 2` löscht ihn. Beides wird 2 s später gespeichert. `stat` zeigt `PWM: 1000 Hz, function CH1..CH4: CIE ON/OFF LIN CIE, HW trip 6000 mA, start LAST` und die Namen. Mit `bts` sieht man die Vergleichswerte (CCR) gegen ARR+1 (1 kHz: 48000).

### `factory reset a|b|c` – Werksreset

Löscht die gespeicherten Einstellungen der Stufe und startet neu (Ausgabe `Factory reset B: removing settings, then restart...`). A: alles außer Auslösestrom und "Kanal aktiviert"; B: Name, NMEA 2000, PIN/SecFlags/Kopplungen; C: alles. Bei unbrauchbarem Speicher `Factory reset refused (storage not usable or busy)`. Gleiche Wirkung wie BLE `FACTORY_RESET`; am Gerät Taster 1 beim Einschalten 10 s halten (Stufe B, ERR-LED blinkt ab 2 s).

### `reset`

```
> reset
Restarting...
```

Software-Reset; danach folgen Bootloader-Zeilen und Startmeldung.

### Fehlermeldungen

| Ausgabe | Ursache |
|---|---|
| `Unknown command, 'help' lists all` | Befehlswort unbekannt |
| `Bad arguments, 'help' lists all` | Kanal nicht 1..4, Wert außerhalb, Parameter fehlt oder zu viele |
| `Line too long (max. 48 characters)` | Zeile verworfen |

## 7. Fehlersuche

| Problem | Prüfen |
|---|---|
| Keine Ausgabe | TX/RX gekreuzt? GND verbunden? 115200 8N1? Debug-Build geflasht (Release hat keinen UART)? |
| Nur Zeichensalat | Baudrate; 3,3-V-Adapter; bei Bootloader-Zeilen: Resettakt 48 MHz vorausgesetzt |
| Ausgabe ja, Eingabe nein | Adapter-TX an J11-3? Flusssteuerung aus? |
| Doppelte Zeichen | lokales Echo im Terminal ausschalten |
| `TX dropped` steigt | Terminal zu langsam oder `mon` zu schnell; `mon` langsamer stellen oder `log off` |

## 8. Umrechnung und Grenzen

- ADC 12 bit, Referenz 3,3 V angenommen (VREF+ = 3V3), keine VREFINT-Korrektur.
- Strom: typisches kILIS 3700; Streuung laut Datenblatt ±4 % bei 4 A, ±12 % bei 1 A. Für genaue Werte in Phase 4 je Kanal kalibrieren.
- Sättigung ab 3,0 V ist die geplante Fehlerschwelle aus Phase 4 (BTS-Fehler oder Überstrom ab ca. 6,2 A).

## 9. Technik

- App: `app/src/debug_console.c` (Task „DebugUart“, Priorität 1, 10-ms-Raster), Parser `app/src/debug_cmd.c` mit Hosttest `tests/test_debug_cmd.c`.
- Die Übertragung in `app/src/debug_uart.c` arbeitet mit Interrupts ohne DMA. Der 2-KiB-Sendepuffer verwirft bei Platzmangel ganze Ausgaben. Nach 350 ms ohne abgeschlossenen Sendeblock bricht die Konsole die Übertragung ab. Sie verwirft den angefangenen Block und setzt mit der nächsten Ausgabe fort. Der Dimmer läuft weiter.
- Der Test `tests/test_debug_uart.c` simuliert ausbleibende Abschlussinterrupts, Fehler beim Start, Pufferüberlauf, deaktivierte Interrupts und den Überlauf des Zeitzählers.
- Der Empfang nutzt einen 256-Byte-Ringpuffer. Die Konsole prüft den Empfang in jedem Durchlauf und aktiviert ihn bei Fehlern erneut. Nach einem Datenverlust verwirft sie die beschädigte Eingabe. Bei der Meldung `RX error` einmal Enter drücken und den Befehl neu eingeben.
- ADC1 nutzt bisher nur die Konsole (Kalibrierung und Start einmal, dann 4 Wandlungen per Polling bei angehaltenem Scheduler; `trace` wandelt nur bis zum IS-Rang). Vor jedem Start werden EOC/EOS/OVR gelöscht, eine Sequenz mit Overrun wird wiederholt (höchstens 3 Versuche). Mit dem Messtreiber aus Phase 4 liest die Konsole dessen Werte.
- `ch` läuft über eine eigene Queue (`dimmer_runtime_debug_submit()`), damit die CAN-Antwortverwaltung keine fremden Antworten sieht.
- Bootloader: `bootloader/src/boot_main.c`, nur TX, Registerzugriff, Resettakt 48 MHz, danach RCC-Reset von USART2 und PA2 zurück auf analog.
