# LED Dimmer 2001 · Rev. 0.5 · 0.2.7

Nur für die Platinenrevision 0.5 (BTS7020). Für Rev. 0.6.1 gilt die separate 0.3.x-Reihe.

- Gemeinsame NMEA2000-Bibliothek f7cd7b1. Bei blockiertem Sender bleiben aktuelle Kanal- und Messwerte vorgemerkt. Antworten und Updates behalten ihre Reihenfolge.
- Mit der Entwicklungsvariante am gemischten Bus geprüft. Dimmer auf Bank 0, CAN Relay 2002 auf Bank 1 und GX-Treiber 1.15. Die Zuordnung vor dem Schalten prüfen.
- App 0.2.7, Bootloader 1.2.6. Das CAN- oder BLE-Update ersetzt nur die Anwendung. Bei älteren Bootloadern die Hinweise in docs/PIN.md beachten. Nach Migration des EEPROM-Formats kein Downgrade.
- Standarddateien ohne UART, Entwicklungsvarianten mit -dev und UART. Die Freigabesperre der Leistungsausgänge bleibt aktiv. Vor dem Flashen Lasten trennen. Keine Freigabe für unbeaufsichtigten Lastbetrieb.

[GitHub v0.2.7](https://github.com/djalex95/LED_DIMMER_FW/releases/tag/v0.2.7) · Release-Build und Debug-Build über den Tag-Workflow. Bootloader-Version 1.2.6 bleibt für Rev. 0.5 bestehen.

# LED-Dimmer 2001 · Rev. 0.5 · App 0.2.7-dev · Bootloader 1.2.6

- 20.12.2026 · Prüfstand 6497EE9F. NMEA2000-STM32 f7cd7b1 wie Relaiskarte 0.1.6-dev. Separater Rev.-0.5-Arbeitsbaum nmea-dev. Bisherige Buildoptionen mit UART und DIMMER_BRINGUP_LOCK beibehalten. 13 Hosttests bestanden. Für aktive Ausgänge ist nach Reset die bestehende Freigabe über UART oder BLE erforderlich.
- CAN-Update bei allein angeschlossenem Dimmer über PCAN von 0.2.6-dev auf 0.2.7-dev, 94880 Byte in 19,1 s. LDIMG SHA256 55b969b0e7592a9cc74466d8915476a5c8631f7e647b70d7609d20d186feb314. Bootloader 1.2.6 unverändert. Neustart und gültiges Image bestätigt, Adresse 40, Bank 0, alle vier Kanäle aus. Kein Release.

### Cerbo-Trennung und 20 Schaltzyklen · 20.12.2026

- Nur den Cerbo vom CAN getrennt. PCAN und beide Karten blieben am Bus. Dieser Aufbau prüft den Verlust des Cerbo, keinen vollständigen Ausfall der gegenseitigen CAN-Bestätigung. Ein separater SWD-Leseversuch vor dem Test lief in ein Timeout.
- Dimmer CH1 mit Test-LED bei 27 % und Relais K1 ein. Bei abgezogenem Cerbo nur Adressen 40 und 41 sichtbar. Zwölf Abfragen beider Banken bestätigten unverändert je Kanal 1 ein. Dimmer UART 125 mA, TEC/REC 0, kein Bus-off. Anwender meldete beim Trennen und Wiederverbinden keine Auffälligkeiten. Nach Wiederanschluss zeigte D-Bus beide Zustände korrekt. Über CAN ausgeschaltet, Dimmer neu gestartet und Ausgangssperre bestätigt.
- Relais K1 bis K4 gemeinsam 20 Zyklen lastfrei, 1 s ein und 1 s aus, 40,02 s Gesamtdauer. Zweimal pro Phase PGN 127501 auf beiden Banken abgefragt. 80 von 80 Zustandspaaren korrekt, Bank 1 im Wechsel 0x55 und 0x00, Bank 0 blieb 0x00. Keine Auffälligkeiten laut Anwender. Keine elektrische Kontaktmessung. Alle acht Ausgänge anschließend auch laut Cerbo aus.
- Beim ersten Abmelden der Geräte startete der gemeinsame Cerbo-Treiber automatisch neu. Fehler in der Behandlung privater D-Bus-Verbindungen isoliert nachgestellt. Details im STATUS.md von dbus-n2k-dimmer.
- Nach Treiberkorrektur bei ausgeschalteten Ausgängen wiederholt. Beide Karten blieben bei zwölf Prüfungen aus. Der Cerbo meldete beide Geräte ab und nach Wiederanschluss ohne Prozesswechsel wieder an.

### Gemeinsamer CAN-Prüfstand · 20.12.2026 · 250 kbit/s

- PCAN-USB, Dimmer Rev. 0.5 (6497EE9F, App 0.2.7-dev, Adresse 40, Bank 0), Relaiskarte Rev. 0.21 (843A6195, App 0.1.6-dev, Adresse 41, Bank 1) und Venus OS mit dbus-n2k-dimmer 1.15-dev. Beide Apps mit NMEA2000-STM32 f7cd7b1. Getrennte D-Bus-Dienste, je vier Kanäle. Dimmer Typ 2 und Relais Typ 1. In sieben Sekunden pro Karte 28 Kanalberichte, vom Dimmer zusätzlich 28 Messwerte.
- PGN 127502 über PCAN auf Bank 1 nur K1 ein und aus. PGN 127501 beider Geräte und GX-D-Bus zeigten nur das Relais aktiv. Anschließend auf Bank 0 nur CH1 bei bisherigem Wert 27 % ein und aus. Bestätigung über CAN, D-Bus und COM9. Alle Relais blieben aus. Keine elektrische Kontaktmessung. CH1 war über unlock 1 temporär freigegeben. Nach normalem Dimmer-Neustart Sperre erneut aktiv, beide Banken aus. Keine Änderung an Kanalparametern oder Startoptionen.
- An Dimmer CH1 war laut Anwender eine kleine Test-LED angeschlossen. UART meldete bei 27 % 127 mA, Spitze 160 mA, aus wieder 0 mA. Keine externe Strommessung.
- SW4 auf Relaiskarte bestückt. Beim Einschalten gedrückt gehalten und beim HB-Doppelblinken losgelassen. Über PGN 126996 an Adresse 41 erst CAN Relay Bootloader 0.1.0, nach 29 s zwischen den Stichproben wieder CAN Relay 0.1.6-dev. Keine Updatekommandos. Alle 22 Statusabfragen beim Dimmer während des Bootloader-Zeitfensters zeigten Bank 0 aus. Abschluss über CAN und Cerbo bestätigt, beide Geräte verbunden und alle acht Kanäle aus.

# LED-Dimmer 2001 · Rev. 0.5 · App 0.2.6 · Bootloader 1.2.6

Prerelease für den Prüfstand. Elektrischer Test von K1 und K2 sowie abschließender BLE-Updatetest offen.

- BLE-Messungen und gemeinsame Low-Light-Einstellung. Bestehende unterschiedliche Werte bleiben bis zur Vereinheitlichung erhalten.
- Cerbo-Treiber 1.14 kann Kanäle deaktivieren. Bei CAN-Op 5 lässt 0xFFFF den Low-Light-Wert unverändert.
- Geschützte PIN-Ablage. Bei älteren Bootloadern zuerst das passende Vollpaket nach docs/PIN.md prüfen. Das BLE-Image allein aktualisiert den Bootloader nicht.
- Kein Downgrade nach dem Speichern im neuen EEPROM-Format. Nur Dateien für diese Platinenrevision verwenden. Dateien mit -dev sind Entwicklungsvarianten mit UART.

## Vorheriger Projektstand

# Arbeitsstand LED_DIMMER_FW

Stand 15.12.2026. Abgleich mit dem lokalen Quellstand. Die README beschreibt teilweise noch den früheren Stand ohne Leistungstreiber und BLE. Hardwaretests sind nur dort bestätigt, wo ausdrücklich vermerkt.

## Stand 16.12.2026 – Debug-UART und Firmware-Auswahl

- Die [Debug-Konsole](docs/DEBUG_UART.md) benötigt einen Debug-Build. 256 Byte Empfangspuffer, automatischer Neustart bei RX-Fehlern und nach 350 ms ohne TX-Fortschritt. `trace` hat Zeitlimits. `stat` zeigt Fehler und Neustarts. Nach `RX error` einmal Enter drücken.
- Der [Release-Workflow](docs/RELEASE.md) baut Release und Debug für App und Bootloader. Die Debug-Dateien tragen `-dev`. Die Fuellstandsensor-App zeigt diese im Entwicklermodus zusätzlich an. Lokale Dateien werden ebenfalls geprüft. Automatische Updatehinweise beziehen sich auf Release.
- Firmware-Hosttests je 12/12 in Debug und Release. Beide STM32-Varianten lokal gebaut. Flutter 99/99 einschließlich Umschalten des Entwicklermodus bei ausgewähltem Debug-Image und Einlesen beider realer Update-Dateien. Keine neue Versionsnummer, kein Flashen. GitHub-Lauf, UART-Störung am Gerät und BLE-Update am Dimmer sind noch offen.

## Stand 15.12.2026 – Änderungen nach [Firmware-Review](docs/reviews/REVIEW_FW_2026-12-15.md)

Lokaler Stand für Rev. 0.5 nach Commit `eb46f0d`. App-Version unverändert 0.2.1, Bootloader unverändert. Kein Flashen. Die folgenden Änderungen haben Vorrang vor den älteren Einträgen.

- Die Firmware verwirft wartende EIN- und Reset-Befehle nach Auslösung oder Quittierung. Die Zwei-Schritt-Bedienung bleibt erhalten. Deaktivierte Kanäle verlieren ausstehende LAST-Einschaltwünsche auch beim Start.
- BLE bleibt bei unklarem EEPROM-Status im Reset. Nach ausgeschöpften I²C-Startversuchen ist ein Neustart erforderlich. SET_PIN bestätigt erst die erfolgreiche Speicherung. Byte 7 von Schlüssel 4 markiert ausstehende Kopplungslöschungen. Solange es gesetzt ist, akzeptiert die frühere Firmware den Datensatz nicht.
- Rev. 0.5 akzeptiert 0,5–5,0 A je Kanal in 0,1-A-Schritten. Ältere gültige Werte darüber werden beim Laden auf 5 A begrenzt. Die Debugbefehle load und unlock erlauben 100–5000 mA. Low-Light ist eine Helligkeitsangabe. Der Standardwert 5 % entspricht bei CIE rund 0,55 % PWM-Tastgrad und bei linearer Kennlinie 5 % Tastgrad. LAST speichert in beiden Fällen 5 % Helligkeit.
- **Einschränkung auf Rev. 0.5** Bei 1 kHz dauert der Puls für 5 % CIE-Helligkeit nur rund 5,54 µs. Die Stromüberwachung akzeptiert Proben erst ab 15 µs nach Pulsbeginn. Auf Rev. 0.5 bleibt der Kanal bei fehlender Pulsprobe eingeschaltet. CAN und BLE melden den Strom als unbekannt. Die einstellbare Software-Stromgrenze ist ohne Messwert nicht gewährleistet. Die Änderung gilt nur für den BTS-Treiber. Der INA301 für Rev. 0.6 bleibt unverändert.
- TIM8 und ADC1 messen den Mittelwert anhand der Zeitstempel über eine vollständige PWM-Periode. Nach AUS/EIN bleibt der Wert bis zur nächsten gültigen Messung unbekannt. Die Spitzenprüfung arbeitet auch ohne gültigen Mittelwert. Sobald der Puls wieder messbar ist, setzt die Überwachung ohne Quittierung wieder ein. Bei ausgefallenem ADC-Burst, zwei gemessenen Stromspitzen über der Grenze oder IS-Sättigung bleibt die Abschaltung nach der Einschalt-Ausblendung aktiv.
- MSVC-Hosttests Debug und Release je 11/11 bestanden, einschließlich des Ausgangstreibers mit simuliertem TIM8 und ADC. STM32-Build `boot_app` erfolgreich. Die Hardwareprüfung steht aus. Insbesondere DEN während der Ausphase kann die Lastspannung beeinflussen. Bei 200, 1000 und 2000 Hz kurze Pulse, Low-Light, Ausgangsspannung, ADC-Abdeckung, Strommittelwert und Abschaltzeit mit beiden Kanälen je BTS messen. BLE mit EEPROM-Fehler, PIN-Wechsel und unterbrochener Kopplungslöschung am Gerät prüfen.

## Stand 15.12.2026 – INA301 für Rev. 0.6 vorbereitet

`app/include/ina301_guard.h` und `app/src/ina301_guard.c` sind nur in den Hosttests eingebunden. **Der aktive Prototyp Rev. 0.5 auf `nmea-dev` bleibt unverändert.** App und Bootloader wurden weder umgestellt noch geflasht.

- Beim Start wartet `ina301_start()` auf die Bestätigung, dass alle vier PWM-Ausgänge abgeschaltet sind. Dann setzt der Adapter die gemeinsame DAC-Schwelle aus `output_config_hw_trip()` und wartet auf ein stabiles INA_LIMIT. Anschließend pulst das Modul alle vier RESET-Eingänge einmal und liest alle ALERTs. Kanäle mit aktivem ALERT bleiben gesperrt. Auch nach erfolgreichem Start ist `ina301_blocked()` zu prüfen.
- `ina301_poll()` erfasst gleichzeitige Auslösungen und stoppt die betroffenen PWM-Ausgänge. Vor einem Einzelreset verlangt `ina301_ack()` erneut die Bestätigung, dass der Ausgang aus ist, ausstehende Timerwerte verworfen wurden und die Schwelle stabil ist. Das Modul pulst nur die Leitung des ausgewählten, bereits gemeldeten Kanals und prüft erneut alle ALERTs. Parallele Fehler bleiben gespeichert. Keine automatische Wiedereinschaltung. Bei einem I/O-Fehler fordert das Modul die Abschaltung aller PWM-Ausgänge an und sperrt alle Kanäle bis zum Neustart.
- MSVC-Hosttests am 15.12. in Debug und Release jeweils 10/10 bestanden. `tests/test_ina301_guard.c` simuliert alle 16 Fehlermasken für jeden der vier Einzelresets, weitere Auslösungen während des Resets, Dauerfehler sowie Ausfälle der Hardwarezugriffe.
- Offen bleiben der STM32-Adapter, die Einbindung in Start, EXTI und Dimmer sowie die Messung der PWM-Abschaltung, der Einschwingzeiten und der Resetimpulse auf Rev. 0.6. Im aktuellen TIM8-PWM-Modus 2 wird `CCR = ARR + 1` erst mit dem Update-Ereignis als 0 % wirksam. `CCR = 0` entspricht 100 %. Ein gemeinsamer Ausführungskontext muss PWM-Schreibzugriffe und Quittierung koordinieren, gespeicherte Einschaltwünsche bei `dimmer_trip()` verwerfen und `dimmer_reset_fault()` erst nach erfolgreicher Quittierung zulassen. Einschalten erfordert einen neuen Befehl.
- Pinbelegung der Resetleitungen in Kanalreihenfolge gemäß Schaltplan vom 15.12.2026 ist PB0, PC5, PA1, PA0. Bei Nutzung des [STM32-Systembootloaders](https://www.st.com/content/st_com/en/technical-documents/an6274-getting-started-with-stm32c5-mcu-hardware-development-stmicroelectronics_asset/chunk-003-topic-an6274-boot-configuration.html) kann UART4 die Pins PA0 und PA1 belegen. PWM während Boot und Update gesperrt halten und die Pegel am Muster kontrollieren.

## Stand 14.12.2026 – Branch `nmea-dev` (lokal, nicht gepusht)

Prototyp Rev 0.5 (BTS7020, 8-MHz-Quarz) mit Bootloader 1.2.2 und App 0.2.1 (HB-LED nach CAN-Zustand, am 14.12. per SWD bestätigt). Gegenstelle: Cerbo-Testplatz (Raspberry Pi, Venus OS v3.85) mit Treiber 1.13 (Repo `djalex95/dbus-n2k-dimmer`, Installation mit venuspkg) und PCAN-USB.

- NMEA 2000 am echten Bus geprüft (`tools/n2k_check.py` 17/17): Address Claim, Instanzen per 126208, Heartbeat, 126996 (LEN 1), 127500/127501/127502, 65280 mit gemessenen Strömen, ausgelöste Kanäle als Error in 127501.
- CAN-Update funktioniert Ende zu Ende (Bootloader 1.2.1, ENTER-Antwort wird nicht mehr abgeschnitten). Bootloader 1.2.2 (mit LEN-Änderung) ist seit 14.12. geflasht.
- Bootloader-Prüfungen a–h aus `docs/FLASHING.md` §4 am 14.12. alle bestanden. Befund: die ERR-LED D22 (PB10) blieb im Updatemodus aus, weil der Pin dort nicht als Ausgang konfiguriert war. Behoben in Bootloader 1.2.2; ERR-LED mit 1.2.2 auf HW bestätigt (Manifest-Sektor 8 gelöscht: ERR an, Doppelblitz).
- Kanalkonfiguration: Funktion je Kanal CIE, linear oder Ein/Aus; Auslösestrom je Kanal 0,5–9,5 A. Hardware-Auslösestrom = höchster Kanalwert + 1 A (2,5–9,5 A), nur Anzeige. PWM-Frequenz änderbar, nicht gespeichert (1 kHz nach dem Start). Startverhalten für alle Kanäle: LAST oder alle aus. Kanalnamen bis 10 Byte. Zugriff über BLE, CAN (Schema 1 Ops 4–11 auf 126720), Debug-UART und Cerbo.
- EEPROM: 225 von 232 Byte je Slot belegt, 7 Byte frei (Tabelle in `docs/STORAGE_AND_STARTUP.md`). Ältere Datensätze werden übernommen, am Prototyp geprüft.
- Ausgelöster Kanal: der erste Einschaltbefehl löscht nur den Fehler, der zweite schaltet ein (Taster, BLE, CAN, Cerbo, Debug-UART).
- Host-Tests 9/9. Unter Windows öffnen fehlgeschlagene Tests keine Dialoge mehr (`tests/no_crt_dialogs.c`).
- Offen: Werksreset A/B löscht die Kanalnamen (nur Host-getestet), Firmware für Rev 0.6 (INA301, DAC-Schwelle, 16 MHz).

## Git

- Lokal erfasster Git-Stand am 13.12.2026 vor dieser Dokumentation: `main` auf `5dbb897`, neun Commits vor dem lokalen Tracking-Stand `origin/main` (`d903122`). Weitere uncommittete Änderungen u. a. an BLE-Sicherheit, Werksreset und Speicherung. Push durch Alex.
- Versionen (einzige Quelle `app/include/dimmer_version.h`): App 0.2.1, Bootloader 1.2.2 (Releases v0.2.0, v0.2.1). Release-Workflow: `.github/workflows/release.yml`, Ablauf in `docs/RELEASE.md`.

## Abhängigkeiten

- NMEA2000-STM32 wird als Nachbarordner `../NMEA2000-STM32` eingebunden (`firmware.cmake`), CI-Referenz `tools/ci/nmea2000.ref` = `df43632` (Branch `nmea-dev`, seit 14.12.; vorher `24b249d`, Tag v0.2.0).
- Lokaler NMEA-Nachbarordner und CI-Referenz stehen beide auf `df43632`.
- Hardware: `../CAN_LEDDIMMER` (STM32C552RET6, Rev 0.6).

## Hardware Rev. 0.6 – neue Ausgangsstufe, Stand 15.12.2026

Gilt erst für die neue Platine. Prototyp 1 (Rev 0.5, BTS7020, 8 MHz) behält die jetzige Firmware; die alte Firmware darf **nicht** auf Rev 0.6 laufen (PB7/PB8/PB9/PC13 wären Ausgänge gegen OC_ALERT bzw. Taster). Bauteilnummern der Hardware seit 14.12. neu (Tabelle `../CAN_LEDDIMMER/docs/Umnummerierung_Rev06.csv`); diese Datei und `docs/` nennen weiter die alten Nummern.

- HSE 16 MHz statt 8 MHz (PLL anpassen, PWM TIM8 1 kHz bleibt).
- PWM_0..3 weiter TIM8_CH1..4 auf PB3–PB6 (AF13). BTS-Pins (IN0_A, IN1_A, DEN_A usw.) entfallen.
- Strom: I_SENSE_1/2 an PC2/PC3 (ADC1_IN10/11), I_SENSE_3/4 an PB1/PB2 (nur ADC2_IN7/8, ADC2 neu einrichten). 0,2 V/A. VIN1/VIN2 bleiben PC0/PC1.
- Abschaltschwelle: DAC1_OUT1 an PA4, INA_LIMIT = 0,488 × U_DAC + 0,40 V (ca. 2,5–9,5 A).
- Überstrom: OC_ALERT_1..4 an PB8, PB9, PC13, PD2 als Eingänge (aktiv Low, externer Pull-up, EXTI 8/9/13/2 frei). Die Hardware schaltet den Kanal selbst ab.
- Jeder Kanal erhält einen eigenen RESET-Eingang am INA301 mit externem Pull-up. Der geplante Adapter ordnet K1 bis K4 in dieser Reihenfolge PB0, PC5, PA1 und PA0 zu. Low schaltet auf transparent, High auf Latch. Projektvorgabe für den Low-Impuls ≥ 1 µs. Nach der Freigabe auf gültige ALERT-Pegel warten (siehe [INA301-Datenblatt, Abschnitt 7.3.2.2](https://www.ti.com/lit/ds/symlink/ina301.pdf#page=15)). Zählung und Begrenzung wiederholter Auslösungen sind offen.
- BTN1 von PA4 auf PB7 (EXTI 7 teilt sich mit BTN4/PA7, nur relevant bei Interrupt-Tastern).

## Hardware Rev. 0.6 – Nachtrag vom 13.12.2026

- Im Schaltplan `MCU - Bluetooth - CAN.kicad_sch` ist SW1 (C&K RS-282G05A3-SM RT, Schließer) an U3 Pin 24, PC4, Netz `GPIO_BTN_LOCAL` ergänzt. Aktiv LOW, R60 10 kΩ nach +3V3, R61 1 kΩ in Serie zum Taster gegen GND, C33 100 nF nach GND. Die vier externen Taster bleiben auf PA4–PA7.
- Projektlokales Symbol in `CAN_LED_Dimmer-Switches.kicad_sym`, registriert in `sym-lib-table`. Footprint `CAN_LED_Dimmer-layout.pretty/SW_RS-282G05A3-SM_RT.kicad_mod`, Modell `3dmodels/SW_SPST_CK_RS282G05A3.step`. Alle drei neuen Bibliotheksdateien beim Commit mitnehmen. ERC 0, nur PC4 und die vier neuen Bauteile ändern die Netzliste.
- **Offen für Alex** PCB aus dem Schaltplan aktualisieren (F8), SW1/R60/R61/C33 platzieren und routen. Vorschlag SW1 um 90° gedreht zwischen J11 und RJ45, Freiraum und Bedienbarkeit prüfen. Danach Zonen füllen, DRC und Parität prüfen, BOM, Renderings und Fertigungsdaten erneuern. Der bisherige DRC gilt vor SW1.
- **Firmware offen** Funktion von SW1 festlegen, PC4 als Eingang ohne internen Pull-up konfigurieren, entprellen und testen. Der lokale Entwurf für den Werksreset nutzt weiterhin BTN1 beim Einschalten (10 s halten, ERR blinkt ab 2 s, Stufe FACTORY_COMM). SW1 ist dafür bisher nicht angebunden.
- Bestückungsdruck überarbeitet bei C16, C4/R43, R48/R20, R5/R6, C29/C30 und D22/ERR/R49. Vor SW1 ergab die Prüfung 0 DRC-Fehler, 0 offene Verbindungen, 6 bekannte Warnungen und 5 Feldabweichungen (C6, R17–R20). Alle 56 Wärmefallen auf GND ohne Stegfehler. Lötbarkeit insbesondere an C27 mit direkter Massebahn am Muster prüfen.
- Messung mit R18/R20 1,8 kΩ und D23/D24 BAT54S. R17/R19 bleiben 4,7 kΩ und C1/C2 1 nF. 10 kΩ / 560 pF ist nur als Bestückungsalternative auf dem Blatt LED Outputs dokumentiert. Bei 14,8 V und 3,6 V Klemmspannung sinkt die rechnerische Obergrenze für beide Zweige zusammen von 4,77 auf 2,24 mA. +3V3, PC2/PC3 bei geringer Last und Reset, ADC-Abtastzeit, Leckstrom und kurze PWM-Pulse prüfen.
- Siehe [Hardware-Review](../CAN_LEDDIMMER/docs/design/REVIEW_REV06_2026-12-13.md) für den Stand vor der Druckkorrektur. Offen bleiben die Auswahl der 0,2-W-Typen für R18/R20, Transientenschutz und Lasttests. Nur für 12-V-Bordnetz vorgesehen.

## Entwicklungsumgebung

- VS Code mit STM32Cube for VS Code und CMake Tools in einem eigenen Profil „STM32“; Workspace über `LED_DIMMER_FW.code-workspace` öffnen. Details: `docs/VSCODE.md`.
- Bauen: Preset „Bootloader + App (Debug)“ (`boot_app`), Build in der Statusleiste. Flashen + Debuggen: F5 mit „Bootloader + App debuggen“, Halt in `main()` der App.
- Debugkonfiguration seit 12.12.: Factory-ELF (Manifest + App) wird ohne Symbole gebaut (`-s`) und zuerst geladen, `DimmerBoot.elf` zuletzt, damit der Start über den Reset_Handler des Bootloaders läuft; `runEntry` = `main.c:main` (eindeutig gegenüber `main()` des Bootloaders). Vorher stand der Programmzähler nach dem Laden auf 0 (HardFault IBUSERR) und die App-Symbole waren verdeckt.

## Anforderungen

Verbindliche bzw. vom Nutzer bestätigte Vorgaben, zusammengefasst aus `docs/reviews/REVIEW_ANFORDERUNGEN_2026-12-04.md` und `docs/reviews/REVIEW_STROMMESSUNG_2026-12-04.md` (dort Begründung und Herleitung). In eckigen Klammern der Umsetzungsstand; „Host-getestet“ heißt: auf dem PC mit Fake-Hardware geprüft, nicht auf der Platine.

### Kanäle und Ausgänge

- Vier einzeln steuerbare Kanäle, bedienbar über CAN, Bluetooth (Proteus IV) und vier Taster. [CAN, vier Taster und BLE im Code vorhanden]
- PWM über separate MOSFETs (TIM8), BTS7020-2EPA nur für Freigabe, Schutz und Messung. PWM zunächst 1 kHz, per Define konfigurierbar. [Treiber in `output_stage.c`, Freigabesperre DIMMER_BRINGUP_LOCK standardmäßig aktiv]
- Maximal 5 A pro Kanal als Auslegungsgrenze; keine Freigabe für 4 × 5 A gleichzeitig. Summe je Versorgung, Abschaltschwelle und -zeit noch festzulegen.
- Einsatz nur im 12-V-Bordnetz.
- Bis Versorgung, Datensatz und Diagnose freigegeben sind, bleiben alle Ausgänge aus.

### Bedienung über Taster (vorläufig akzeptiert, als Konfigurationskonstanten)

- Entprellung 30 ms. Kurzer Druck toggelt erst nach Ablauf des Doppelklickfensters, die letzte Nichtnull-Helligkeit bleibt erhalten.
- Doppeldruck innerhalb 350 ms: einschalten auf 100 %, ohne vorheriges Toggle.
- Halten ≥ 600 ms aus AUS: Low-Light (Standard 5 % Helligkeit gemäß der gewählten Dimmkennlinie). Halten aus EIN: Rampe über 4 s Gesamtbereich, Richtung wechselt je Haltevorgang, Stopp an Minimum (1 %) bzw. 100 %.
- Ein zentraler Kanalcontroller besitzt den Zustand; zuletzt angenommener Befehl gewinnt, ein externer SET beendet eine laufende Tasterrampe. Schutzsperren haben Vorrang.
- [umgesetzt, Host-getestet]

### Speicherung und Start

- Nach Versorgungsausfall Ein/Aus und Helligkeit wiederherstellen. Startverhalten seit 14.12.2026 für alle Kanäle gemeinsam: LAST oder alle aus (MAX entfallen, Entscheidung Alex). [umgesetzt, am Prototyp geprüft]
- Speichern nach 10 s Ruhe seit der letzten Änderung; jede weitere Änderung startet die Frist neu. [umgesetzt, Host-getestet]
- Das EEPROM (M24C04) gehört einem zentralen FreeRTOS-Storage-Dienst; die NMEA-Bibliothek ist Client über versionierte Datensätze. Zwei wechselnde Records für stromausfallsicheres Speichern. Ungültiger Datensatz: alle Kanäle aus. [umgesetzt, Hardwaretest offen]
- Ob Watchdog- oder Software-Reset wie ein 12-V-Kaltstart behandelt wird, ist noch festzulegen.

### Strommessung, Schutz und Fehler

- Angezeigt und gemeldet wird der zeitliche Mittelwert des real gemessenen Laststroms je Kanal. Keine Berechnung aus PWM-Duty, Sollhelligkeit oder Vollaststrom, kein RMS. Offset und Verstärkung dürfen kalibriert werden. [ADC1-Burstmessung implementiert, Messqualität am Muster prüfen]
- Messwerte mit Qualitätsstatus; ein ungültiger Wert wird nie als 0 A gemeldet.
- Schnelle Schutzauswertung strikt getrennt vom langsamen Anzeige-Mittelwert.
- Überstrom: betroffenen Kanal sofort abschalten (PWM 0, BTS aus), verriegeln, ERR-LED, Meldung mit Kanal und Ursache an CAN/BLE. Kein automatischer Retry, normales Einschalten/Dimmen hebt die Sperre nicht auf. Andere Kanäle bleiben aktiv. [Erkennung und Verriegelung im Code, Abschaltzeit offen]
- Fault-Reset über Neustart, App oder CAN (Aktion in den Cerbo-GX-Einstellungen über D-Bus-Bridge). Kanalbezogen, idempotent, mit Request-ID; der Kanal bleibt nach dem Reset aus, bei weiter bestehendem Fehler erneut verriegeln. [CAN/D-Bus umgesetzt, GX-Oberfläche und App offen]
- Software ersetzt keinen Hardware-Kurzschlussschutz; Watchdog-Resets dürfen keine endlose Wiedereinschaltschleife erzeugen (Bootfehlerzähler). [offen]

### Kommunikation

- Classic CAN 250 kbit/s mit NMEA2000-Interoperabilität über `djalex95/NMEA2000-STM32`; keine formelle Zertifizierung. [umgesetzt]
- Bluetooth über Proteus IV mit UART 115200 8N1, RTS/CTS und Command-Mode. Treiber und App-Protokoll v1 vorhanden, siehe [BLE-Protokoll](docs/BLE_APP_PROTOCOL.md). Pairing und App-Verhalten am Gerät prüfen.

### Bootloader und Update

- Gemeinsamer, versionierter Bootloader für CAN und BLE (Konzept akzeptiert), ein Anwendungsslot. Ungültiges oder unvollständiges Image führt in den Update-Wartezustand, alle Ausgänge aus. [Flash-, CAN- und BLE-Updatecode vorhanden, End-to-End-Tests offen]
- Updates nur mit Prüfsumme gegen Beschädigung, ohne digitale Signatur.
- Bootloader- und App-Version getrennt geführt und abfragbar. [Versionen getrennt umgesetzt]

### LEDs

- ERR-LED (D22, PB10) für Fehler. DIAG-LED (D17, PB15) zeigt den CAN-Zustand: nicht verbunden 100 ms an/1900 ms aus, verbunden 800 ms an/200 ms aus (kein Flackern mehr bei Busverkehr). [umgesetzt, Hardwaretest offen]

### Software-Aufbau

- Anwendung auf dem sauberen CubeMX2-Export, eigener Code außerhalb des Exports; kein `integrate_freertos.py` als dauerhafte Architektur. [umgesetzt]
- FreeRTOS mit statischer Allokation (siehe offener Punkt 5).

## Letzte Prüfung

- Validierung 05.12.2026: `docs/VALIDATION_2026-12-05.json`, `docs/VALIDATION_CAN_2026-12-05.json`.
- 12.12.2026, erste Inbetriebnahme Platine Rev 0.6 mit ST-Link-V3SET (Target 3,28 V, STM32C5x Rev Y, 512 KB): Bootloader und Manifest + App über VS Code geflasht. Ohne Debugger startet die Firmware über den Bootloader (Nutzerbeobachtung). Debugstart hielt in `main()` der App, damals noch mit Zwischenlösung (`monitor reset` und `remove-symbol-file` in `preRunCommands`).
- 12.12.2026, endgültige Variante auf der Platine bestätigt: Build + F5 flasht Factory-ELF (nur Sektion `.factory`, keine Symboltabelle) und `DimmerBoot.elf` (Startadresse 0x080015e4), Start über den Bootloader, Halt in `main()` der App (`main.c:38`) ohne HardFault. Hosttests und `verify.ps1` am 12.12. nicht ausgeführt.

## Offene Punkte

1. Leistungstreiber am Muster prüfen. TIM8, BTS und ADC1 sind implementiert. Die Freigabe erfordert standardmäßig nach jedem Reset ein Unlock. Keine Freigabe für gleichzeitige Volllast.
2. Strommessung mit tatsächlicher Bestückung kalibrieren und die oben genannten Hardwaretests durchführen.
3. Abschaltzeit und Einschalt-Ausblendung von 30 ms überprüfen. Die neue Grenze von 5 A je Kanal ist keine gleichzeitige Volllastfreigabe. Watchdog und Reset bei anstehendem Fehler prüfen.
4. CAN- und BLE-Updates einschließlich Abbruch und Wiederanlauf testen. Lokale Änderungen an Pairing, Speicherung und Werksreset validieren. Funktion des neuen SW1 separat festlegen.
5. FreeRTOS rein statisch konfigurieren (IOC2 erlaubt derzeit dynamische Allokation).
6. Hardwaretests über Debug-UART J11 (115200 8N1): Platine bestückt, Flashen und Debuggen laufen (12.12.); Funktionstests (Taster, LEDs, EEPROM, CAN, Strommessung) stehen aus.
