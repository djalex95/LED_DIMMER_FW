# Arbeitsstand LED_DIMMER_FW

Stand: 12.12.2026. Laufender Arbeitsstand; Funktionsumfang und bewusste Grenzen stehen in der `README.md`, Details unter `docs/`.

## Git

- `origin/main` = `d903122` („VS Code: Debugstart über Bootloader, Factory-ELF ohne Symbole“). Lokal darauf, noch nicht gepusht (Push durch Alex): `3dc588c` (EEPROM Ready-Polling), `188b82d` (Debug-Konsole: englische Meldungen, `unlock`, Befehls-History, Speicher-Log), dann `can_update.py monitor` und VS-Code-Konfiguration (Debugkonfiguration „Nur flashen + debuggen (ohne Build)“, Aufgabe „Flashen ohne Debug“, beide noch nicht auf der Platine getestet) samt dieser Datei.
- Versionen (einzige Quelle `app/include/dimmer_version.h`): App 0.2.0, Bootloader 1.1.0. Release-Workflow: `.github/workflows/release.yml`, Ablauf in `docs/RELEASE.md`.

## Abhängigkeiten

- NMEA2000-STM32 wird als Nachbarordner `../NMEA2000-STM32` eingebunden (`firmware.cmake`), CI-Referenz `tools/ci/nmea2000.ref` = `24b249d` (Tag v0.2.0).
- Lokal baut die Firmware gegen den Arbeitsstand des Nachbarordners; der liegt nur um eine Statusdatei hinter v0.2.0 (kein Codeunterschied zur CI).
- Hardware: `../CAN_LEDDIMMER` (STM32C552RET6, Rev 0.6).

## Entwicklungsumgebung

- VS Code mit STM32Cube for VS Code und CMake Tools in einem eigenen Profil „STM32“; Workspace über `LED_DIMMER_FW.code-workspace` öffnen. Details: `docs/VSCODE.md`.
- Bauen: Preset „Bootloader + App (Debug)“ (`boot_app`), Build in der Statusleiste. Flashen + Debuggen: F5 mit „Bootloader + App debuggen“, Halt in `main()` der App.
- Debugkonfiguration seit 12.12.: Factory-ELF (Manifest + App) wird ohne Symbole gebaut (`-s`) und zuerst geladen, `DimmerBoot.elf` zuletzt, damit der Start über den Reset_Handler des Bootloaders läuft; `runEntry` = `main.c:main` (eindeutig gegenüber `main()` des Bootloaders). Vorher stand der Programmzähler nach dem Laden auf 0 (HardFault IBUSERR) und die App-Symbole waren verdeckt.

## Anforderungen

Verbindliche bzw. vom Nutzer bestätigte Vorgaben, zusammengefasst aus `docs/reviews/REVIEW_ANFORDERUNGEN_2026-12-04.md` und `docs/reviews/REVIEW_STROMMESSUNG_2026-12-04.md` (dort Begründung und Herleitung). In eckigen Klammern der Umsetzungsstand; „Host-getestet“ heißt: auf dem PC mit Fake-Hardware geprüft, nicht auf der Platine.

### Kanäle und Ausgänge

- Vier einzeln steuerbare Kanäle, bedienbar über CAN, Bluetooth (Proteus IV) und vier Taster. [CAN und Taster umgesetzt, BLE offen]
- PWM über separate MOSFETs (TIM8), BTS7020-2EPA nur für Freigabe, Schutz und Messung. PWM zunächst 1 kHz, per Define konfigurierbar. [offen, Ausgabe akzeptiert nur OFF]
- Maximal 5 A pro Kanal als Auslegungsgrenze; keine Freigabe für 4 × 5 A gleichzeitig. Summe je Versorgung, Abschaltschwelle und -zeit noch festzulegen.
- Einsatz nur im 12-V-Bordnetz.
- Bis Versorgung, Datensatz und Diagnose freigegeben sind, bleiben alle Ausgänge aus.

### Bedienung über Taster (vorläufig akzeptiert, als Konfigurationskonstanten)

- Entprellung 30 ms. Kurzer Druck toggelt erst nach Ablauf des Doppelklickfensters, die letzte Nichtnull-Helligkeit bleibt erhalten.
- Doppeldruck innerhalb 350 ms: einschalten auf 100 %, ohne vorheriges Toggle.
- Halten ≥ 600 ms aus AUS: Low-Light (Default 5 % lineares Duty, keine Gamma-Korrektur). Halten aus EIN: Rampe über 4 s Gesamtbereich, Richtung wechselt je Haltevorgang, Stopp an Minimum (1 %) bzw. 100 %.
- Ein zentraler Kanalcontroller besitzt den Zustand; zuletzt angenommener Befehl gewinnt, ein externer SET beendet eine laufende Tasterrampe. Schutzsperren haben Vorrang.
- [umgesetzt, Host-getestet]

### Speicherung und Start

- Nach Versorgungsausfall Ein/Aus und Helligkeit wiederherstellen. Startoption je Kanal LAST oder MAX; bei MAX bleibt ein zuvor ausgeschalteter Kanal aus. [umgesetzt, Host-getestet]
- Speichern nach 10 s Ruhe seit der letzten Änderung; jede weitere Änderung startet die Frist neu. [umgesetzt, Host-getestet]
- Das EEPROM (M24C04) gehört einem zentralen FreeRTOS-Storage-Dienst; die NMEA-Bibliothek ist Client über versionierte Datensätze. Zwei wechselnde Records für stromausfallsicheres Speichern. Ungültiger Datensatz: alle Kanäle aus. [umgesetzt, Hardwaretest offen]
- Ob Watchdog- oder Software-Reset wie ein 12-V-Kaltstart behandelt wird, ist noch festzulegen.

### Strommessung, Schutz und Fehler

- Angezeigt und gemeldet wird der zeitliche Mittelwert des real gemessenen Laststroms je Kanal. Keine Berechnung aus PWM-Duty, Sollhelligkeit oder Vollaststrom, kein RMS. Offset und Verstärkung dürfen kalibriert werden. [Mittelungsbaustein umgesetzt, ADC/DMA-Anbindung offen]
- Messwerte mit Qualitätsstatus; ein ungültiger Wert wird nie als 0 A gemeldet.
- Schnelle Schutzauswertung strikt getrennt vom langsamen Anzeige-Mittelwert.
- Überstrom: betroffenen Kanal sofort abschalten (PWM 0, BTS aus), verriegeln, ERR-LED, Meldung mit Kanal und Ursache an CAN/BLE. Kein automatischer Retry, normales Einschalten/Dimmen hebt die Sperre nicht auf. Andere Kanäle bleiben aktiv. [Verriegelung umgesetzt, Erkennung offen]
- Fault-Reset über Neustart, App oder CAN (Aktion in den Cerbo-GX-Einstellungen über D-Bus-Bridge). Kanalbezogen, idempotent, mit Request-ID; der Kanal bleibt nach dem Reset aus, bei weiter bestehendem Fehler erneut verriegeln. [CAN/D-Bus umgesetzt, GX-Oberfläche und App offen]
- Software ersetzt keinen Hardware-Kurzschlussschutz; Watchdog-Resets dürfen keine endlose Wiedereinschaltschleife erzeugen (Bootfehlerzähler). [offen]

### Kommunikation

- Classic CAN 250 kbit/s mit NMEA2000-Interoperabilität über `djalex95/NMEA2000-STM32`; keine formelle Zertifizierung. [umgesetzt]
- Bluetooth: Proteus IV 2621011024000, UART 115200 8N1 mit RTS/CTS, Command-Mode. Darüber ein eigenes, versioniertes und dokumentiertes App-Protokoll (`BLE_PROTOCOL.md`) als Vertrag für die App-Entwicklung. [offen]

### Bootloader und Update

- Gemeinsamer, versionierter Bootloader für CAN und BLE (Konzept akzeptiert), ein Anwendungsslot. Ungültiges oder unvollständiges Image führt in den Update-Wartezustand, alle Ausgänge aus. [Grundlage mit Imageprüfung vorhanden, Flash-/CAN-/BLE-Adapter offen]
- Updates nur mit Prüfsumme gegen Beschädigung, ohne digitale Signatur.
- Bootloader- und App-Version getrennt geführt und abfragbar. [Versionen getrennt umgesetzt]

### LEDs

- ERR-LED (D22, PB10) für Fehler. DIAG-LED (D17, PB15) mit langsamem Heartbeat, CAN-Aktivität zusätzlich sichtbar. [umgesetzt, Hardwaretest offen]

### Software-Aufbau

- Anwendung auf dem sauberen CubeMX2-Export, eigener Code außerhalb des Exports; kein `integrate_freertos.py` als dauerhafte Architektur. [umgesetzt]
- FreeRTOS mit statischer Allokation (siehe offener Punkt 5).

## Letzte Prüfung

- Validierung 05.12.2026: `docs/VALIDATION_2026-12-05.json`, `docs/VALIDATION_CAN_2026-12-05.json`.
- 12.12.2026, erste Inbetriebnahme Platine Rev 0.6 mit ST-Link-V3SET (Target 3,28 V, STM32C5x Rev Y, 512 KB): Bootloader und Manifest + App über VS Code geflasht. Ohne Debugger startet die Firmware über den Bootloader (Nutzerbeobachtung). Debugstart hielt in `main()` der App, damals noch mit Zwischenlösung (`monitor reset` und `remove-symbol-file` in `preRunCommands`).
- 12.12.2026, endgültige Variante auf der Platine bestätigt: Build + F5 flasht Factory-ELF (nur Sektion `.factory`, keine Symboltabelle) und `DimmerBoot.elf` (Startadresse 0x080015e4), Start über den Bootloader, Halt in `main()` der App (`main.c:38`) ohne HardFault. Hosttests und `verify.ps1` am 12.12. nicht ausgeführt.

## Offene Punkte

1. Leistungsfreigabe: STM32-Ausgabeanbindung akzeptiert nur OFF; ADC/DMA-, PWM- (TIM8) und BTS-Treiber (IN/DEN/DSEL) fehlen.
2. Strommessung an Hardware Rev 0.6 anpassen: R_SENSE 1,8 kΩ, k_ILIS typ. 3700, BAT54S-Klemmung; Fehlerschwelle ADC ≥ ca. 3,0 V; Kalibrierung pro Kanal (siehe Hardware-README „Rev 0.6 – Strommessung“).
3. Schutzkonzept vor Leistungsfreigabe: direkter Abschaltpfad, Reaktionszeiten, Fault-Reset gegen aktive Fehler, Watchdog.
4. BLE-Router (Proteus-IV) und vollständiger Update-Bootloader (Flash-/CAN-/BLE-Adapter).
5. FreeRTOS rein statisch konfigurieren (IOC2 erlaubt derzeit dynamische Allokation).
6. Hardwaretests über Debug-UART J11 (115200 8N1): Platine bestückt, Flashen und Debuggen laufen (12.12.); Funktionstests (Taster, LEDs, EEPROM, CAN, Strommessung) stehen aus.
