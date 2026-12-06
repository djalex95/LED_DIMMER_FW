# Review-Auftrag: LED-Dimmer Firmware, NMEA und Bootloader-Grundlage

Stand 2026-12-05. Für einen unabhängigen KI-/Code-Reviewer. Einstiegspunkt dieses
Reviewpakets; es enthält **keine Produktionsfreigabe**. Bitte zunächst nur prüfen,
keine Hardware flashen, keine Option Bytes ändern und keine Ausgangssperre entfernen.

## Ziel und Abgrenzung

Den vorhandenen Implementierungsstand gegen die vereinbarten Anforderungen prüfen.
Gefundene Fehler mit Priorität, Datei/Zeile, konkretem Auslöser, Auswirkung und
Korrekturvorschlag dokumentieren. Belegte Bugs von bekannten noch offenen Funktionen
und allgemeinen Verbesserungsideen unterscheiden. Bestehende Tests sind Evidenz,
keine Begründung, Code ungeprüft freizugeben. Abschließend separat bewerten:
Codequalität dieses Entwicklungsstands, Eignung für einen unbelasteten Boardtest,
Freigabe für Leistung/Updates im Feld (derzeit ausdrücklich nicht gegeben).

## Basis und Dateien

- Firmware LED_DIMMER_FW ist derzeit **kein Git-Repository**. Deshalb vollständiger
  Source-Snapshot plus SHA-256-Manifest statt eines erfundenen Firmware-Git-Diffs.
- NMEA2000-STM32: Basis-Commit `13cd33cf8ec7542585aaf495f9f582a899739f8a`;
  `nmea-working-tree.patch` enthält Änderungen an getrackten Dateien. Neue Dateien
  stehen im Snapshot und im Manifest; sie sind nicht vollständig durch git diff abgedeckt.
- Keine Commits/Pushes in diesem Schritt. Hardware und Bestückung nicht verändert.
- `review/artifacts/verification.log`: tatsächlich ausgeführte Prüfbefehle.
- `review/source-manifest.json`: Hashes des eingefrorenen Source-Stands.
- `review/artifact-manifest.json`: Hashes der geprüften Binär-/Logartefakte.
- ZIP bewahrt beide Projektordner nebeneinander; lokale ST-Packs und Toolchains
  sind externe Voraussetzungen, nicht als große Toolchainkopien eingebettet.

## Vereinbarte Funktionen

Vier Kanäle, 5 A maximal je Kanal; MOSFET-PWM 1 kHz, BTS nur Enable/Diagnose/Sense.
Gemeinsame Steuerung für Taster, CAN und künftig BLE. Verriegelte Fehler, Reset bleibt
AUS. Speichern nach 10 s Ruhe, Restore von Ein/Aus plus LAST/MAX-Helligkeit.
Mittelung tatsächlicher Stromsamples, keine Stromberechnung aus PWM-Duty.
Classic CAN 250 kbit/s, NMEA-Interoperabilität ohne behauptete Zertifizierung.
Proteus-IV-Command-Mode, 115200 8N1 RTS/CTS. Ein Firmware-Slot, CRC zunächst ohne
Signatur, versionierter Bootloader, bei ungültigem Image auf neues Update warten.
Ausführliche Originalentscheidungen: docs/reviews/REVIEW_ANFORDERUNGEN_2026-12-04.md und
docs/reviews/REVIEW_STROMMESSUNG_2026-12-04.md. Bestückungsänderungen sind weiter nur dokumentiert.

## Prüfbereich 1: Kanalsteuerung und Schutzgrenzen

app/src/dimmer.c, dimmer_runtime.c, current_average.c und zugehörige Tests.
Taster-Timing/Grenzfälle, konkurrierende CAN-/Tasterbefehle, Snapshot-/Revisionslogik,
Restore-Pending und Fault-Latch prüfen. NOT_READY darf nicht als ON erscheinen.
Die STM32-Ausgabeanbindung akzeptiert weiterhin nur OFF. Es fehlen ADC/DMA,
PWM-Leistungstreiber, aktiver Überstrompfad und Watchdog. CurrentAverage ist ein
Host-geprüfter Baustein, kein bereits laufendes Messsystem. Fault-Reset gegen einen
physisch noch aktiven Fehler und Abschaltung in configASSERT bleiben kritisch.

## Prüfbereich 2: Gemeinsamer EEPROM-Dienst

settings_store.c, dimmer_storage.c, storage_service.c, n2k_persistence.c.
Ein physischer Owner, logische Schlüssel, keine konkurrierende Legacy-Storage-Task.
Beide 256-Byte-Slots, CRC, Commit-Reihenfolge, Generation-Wrap, Migration N2KS,
I/O-Fehler, unbekannte Schemas/Keys, verzögerte ACKs, Write-Protect und Queuefüllung.
516 Unterbrechungsszenarien im vorhandenen Test. Bei erster abgebrochener Speicherung
auf leerem EEPROM ohne gültigen Slot ist der Zustand konservativ CORRUPT; explizite
Factory-Recovery fehlt. Nicht als automatisch selbstheilend darstellen.

## Prüfbereich 3: CAN und Cerbo

can_runtime.c, can_bridge.c, n2k.c, Cerbo-Treiber/-Tests.
Synchroner Outputcallback wartet auf Control-Antwort; Queueannahme ist nicht Ausführung.
CAN ist alleiniger Reply-Queue-Konsument; vor BLE muss Reply-Routing ergänzt werden.
Adresskonflikte, Bus-off-Reset mit Verwerfen alter TX-Frames, IRQ-Priorität 5,
Queueüberlauf, Worst-Case-Latenz und Rückmeldung lokaler Änderungen prüfen.
Boot-/App-Identität aktuell Entwicklungskennung und UID-Hash, keine garantierte
Serienprovisionierung. Keine künstlichen Messwerte. Private PGN-61184-Erweiterung
hat Hersteller/Schema/Ziel/Tokenprüfung; sie steht noch nicht in der Standard-PGN-Liste.
Cerbo-Reset existiert als D-Bus-Aktion, nicht als verifizierter GX-GUI-Knopf.
Die direkte Nutzung von n2k_observe_output muss ohne Ausgangscallback bleiben.

## Prüfbereich 4: Bootloader-Grundlage (neuester Schritt)

bootloader/include/boot_image.h, src/boot_image.c, src/boot_main.c,
bootloader.ld, tools/package_image.py, tests sowie der App-Linker/CMake-Schalter.

Besonders prüfen:

1. Bereiche/Überläufe: Boot 64 KiB, Manifest 8 KiB, App 440 KiB, keine Updateadresse
   aus untrusted Headern übernehmen. Alle Bedingungen bis zum letzten gepaddeten Block.
2. Alte Gültigkeitsmarkierung vor jeder App-Veränderung entfernen. Commit als eigene
   16-Byte-Einheit zuletzt. Wiederholung darf keine bereits programmierte ECC-Einheit
   neu schreiben. I/O-Fehler, verlorenes finales ACK und neuer Begin nach Reset.
3. C-/Python-Format identisch, Header-/Payload-CRC vollständig, Längen, Produktkennung,
   Zielbasis, Mindestbootversion, MSP-Bereich/Alignment, Thumb-Resetvektor.
4. Tatsächlicher ARM-Sprung: C-Runtime, MSP/PSP/Limits, CONTROL/VTOR, Pending-IRQs,
   GPIO-Safe-State, BTN4 und ECC/NMI-Verhalten. Keine Hardwareprüfung vortäuschen.
5. DIMMER_BOOT_LAYOUT=OFF bleibt Standalone bei 0x08000000; ON liegt bei 0x08012000.
   Standalone darf später nicht über einen installierten Bootloader geflasht werden.
6. Das Boot-ELF hat derzeit **keinen realen Flash-Schreibadapter und keinen CAN-/BLE-
   Recoverytransport**. Ungültiges Image führt in sicheren Halt, nicht in einen bereits
   erreichbaren Update-Dienst. Diese offene Funktionslücke darf nicht übersehen werden.
   ST OpenBootloader noch nicht integriert; keine Behauptung fertiger ST-Updateunterstützung.

## Prüfungen und Grenzen

Reproduzierbar mit review/verify.ps1. Geprüft: fünf Firmware-Testprogramme,
vier Bibliothek-/Cerbo-Testprogramme, drei Python-Packer-Tests; 16.769 simulierte
Boot-Update-Unterbrechungen an Bytegrenzen. Echtes gelinktes App-Binary mit Python
verpackt und Factory-Abbild vom C-Validator akzeptiert. Drei ARM-Buildvarianten:
Standalone-App, Slot-App und separates Boot-Binary.

Die Simulation bildet keine analoge Flash-/ECC-Fehlerphysik, keine Cache-/Busstalls,
Interruptlast, tatsächliches RTOS-Scheduling oder echte Spannungsunterbrechung ab.
Kein Flashen, kein Boardtest, kein Cerbo-Deployment. Vor Lastfreigabe und Feld-Updates
sind die genannten Hardwareprüfungen und fehlenden Funktionen zwingend umzusetzen.

## Erwartetes Review-Ergebnis

Markdown mit priorisierten Findings, konkreten Dateiverweisen und Belegen, danach
bekannte Funktionslücken, durchgeführte Prüfungen und begrenztes Fazit. Falls keine
zusätzlichen Bugs gefunden werden, ausdrücklich nur auf den geprüften Umfang
beziehen; nicht aus grünem Build eine Freigabe des gesamten Dimmerprodukts ableiten.
