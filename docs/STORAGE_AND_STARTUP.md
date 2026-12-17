# Gemeinsamer EEPROM-Dienst und Startverhalten

Implementierungsstand 05.12.2026. Ziel: ein physischer EEPROM-Owner für Dimmer und NMEA-Einstellungen, ohne pauschale Speicherreservierung durch den Protokollkern.

## Zuständigkeiten

- `settings_store.c`: portabler Gesamtrecord, CRC32, Generation, Commit und zwei alternierende 256-Byte-Slots.
- `storage_service.c`: einziger EEPROM-Task, statische Queues, HAL2-I2C und Schreibschutz PC8. Der wiederverwendete M24C04-Byte-Treiber übernimmt 16-Byte-Seiten, Bankwechsel und begrenztes ACK-Polling.
- `dimmer_storage.c`: explizites 24-Byte-Format für vier Kanalzustände, Helligkeiten, Low-Light und Startoption LAST/MAX.
- Bibliothek `n2k_persistence.c`: versionierter 134-Byte-Datenexport und -import ohne EEPROM-Adresse, Slot oder RTOS-Abhängigkeit.
- Firmware-NMEA-Adapter `storage_n2k_load/submit/poll`: Übergang vom einzigen NMEA-Owner zum gemeinsamen Dienst. Die eigentliche CAN-Node-Task ist noch nicht integriert; dieser Adapter wird im nächsten Schritt dort aufgerufen.

Die Firmware kompiliert keinen alten `n2k_store_*`-Speicher-Owner und keinen `n2k_freertos_storage_task`. Das alte Standalone-Backend bleibt in der Bibliothek aus Kompatibilitätsgründen verfügbar, darf aber nicht parallel auf demselben EEPROM laufen. Die vollständige Umstellung aller bestehenden Bibliotheksbeispiele ist nicht Teil dieses Firmware-Schritts.

## Format

M24C04: 512 Byte, Basisadresse 0x50 (7 Bit), Bankbit A8 über die Geräteadresse, 8-Bit-Unteradresse. Slots 0..255 und 256..511.

| Offset im Slot | Inhalt |
|---|---|
| 0..3 | Magic LDS1 |
| 4 | Formatversion 1 oder 3 |
| 5 | Reserviert 0 |
| 6..7 | Länge des TLV-Payloads, Little Endian |
| 8..11 | Commit-Generation, Little Endian |
| 12..15 | Nur bei Format 1 reserviert, bei Format 3 bereits TLV-Daten |
| 16..247 | Ab Byte 12 bei Format 3. TLVs: key u8, schema u8, length u16 LE, payload |
| 248..251 | CRC32/ISO-HDLC über Bytes 0..247, Little Endian |
| 252..254 | Reserviert 0 |
| 255 | Commit-Marker A5 |

Maximal vier Namespaces, pro Wert höchstens 192 Byte, insgesamt 236 Byte TLV-Daten bei Format 3, 232 bei Format 1 (4 Byte TLV-Kopf je Datensatz).

| Key | Inhalt | Schema | Payload | mit Kopf |
|---|---|---|---|---|
| 1 | Dimmer: Ein-Maske u8 (Bit 0..3 = CH1..CH4), dann 4 × LAST u16 und einmal Low-Light u16 | 3 | 11 | 15 |
| 2 | NMEA 2000 (Adresse, Instanzen, Beschreibungstexte 2×65 Byte) | 1 | 134 | 138 |
| 3 | Ausgänge: Auslösestrom u16 ×4, Byte 8 Maske aktiviert (Bit 0..3) + Maske linear (Bit 4..7), Byte 9 Maske Ein/Aus (Bit 0..3) + Start AUS (Bit 7, Bit 4..6 = 0), dann 4 Kanalnamen à 10 Byte (UTF-8, ohne Steuerzeichen, mit 0 aufgefüllt) | 4 | 50 | 54 |
| 4 | BLE-Einstellungen mit AES-KWP (Format 3) | 2 | 16 | 20 |
| | **Summe** | | | **227 von 236, 9 Byte frei** |

Ab 0.2.6 bzw. 0.3.5 gilt Low-Light gemeinsam für alle vier Ausgänge, auch für deaktivierte Kanäle. Die App liest die bisherigen Werte und schlägt bei Unterschieden Kanal 1 vor. Erst „Für alle übernehmen“ vereinheitlicht die Werte. Solange die Altwerte abweichen, schreibt die Firmware weiterhin Schema 2 (17 Byte, je Kanal LAST und Low-Light, 3 Byte frei bei Format 3). Bei gleichen Werten wird Schema 3 beim nächsten Speichern von Key 1 verwendet. Die physischen EEPROM-Slots bleiben unverändert.

Frühere Firmware kann Schema 3 nicht laden. Kein Downgrade auf diese Stände nach der Umstellung. Bei CAN-Op 5 bedeutet Low-Light 0xFFFF ab diesen Versionen „unverändert“, damit Änderungen am Cerbo den gemeinsamen Wert nicht überschreiben.

Nicht gespeichert: PWM-Frequenz (nach jedem Start 1 kHz) und Hardware-Auslösestrom (wird aus den Kanalwerten berechnet: höchster Auslösestrom + 1 A, auf 2,5–9,5 A begrenzt). Ältere Schemata werden gelesen: Key 1 Schema 1 (24 Byte, je Kanal on, LAST, Low-Light, boot_max; MAX wird zu LAST), Key 3 Schema 1–3 (PWM und HW-Schwelle werden ignoriert, Namen leer, Start LAST). Gespeichert wird danach im neuen Schema. Gültige ältere Auslöseströme über 5000 mA werden beim Laden auf 5000 mA begrenzt. Bei einem Speicherfehler bleibt das BLE-Modul im Reset. Nur bei bestätigtem leerem Speicher oder fehlendem Key 4 gelten PIN 123456 und SecFlags 5; die BLE-Task speichert diese dann und löscht alle Kopplungen im Modul. Unbekannte Namespaces werden beim Speichern anderer Keys erhalten; unbekannte Gesamtformatversionen sperren Schreibzugriffe. Ein Test (`test_settings`) prüft, dass alle vier Datensätze in einen Slot passen und genau 7 Byte frei bleiben.

Ein Dimmerkanal belegt vier Byte (brightness u16 LE, low_light u16 LE), der Ein-Zustand aller Kanäle steht zusammen in Byte 0. Helligkeitseinheit 0,01 %, zulässig 100..10000. Nicht benutzte Bits sind 0. Laufzeitrevisionen und Fehlerverriegelungen gehören nicht ins Payload.

## Commit und Fehler

1. Ziel ist immer der andere Slot. Alten gültigen Slot nicht verändern.
2. Ziel-Marker ungültig schreiben und zurücklesen.
3. Gesamtrecord ohne Marker schreiben und vollständig zurücklesen/vergleichen.
4. Commit-Marker zuletzt schreiben und zurücklesen.
5. Erst danach COMMITTED/STORE_OK für die erfasste Revision melden.

Nach unsicherem Schreibfehler wird vor dem nächsten Versuch neu geladen: Ein verlorenes ACK kann trotz Fehlermeldung bereits ein gültiges neues Image hinterlassen haben. Gleiche Daten verursachen keinen erneuten Schreibzyklus. CRC/Commit liefern Integrität, keine kryptografische Authentizität.

Leer bedeutet: kein Slot hat das Commit-Byte 0xA5 (frisch = vollständig FF). Beschädigt, nicht unterstützte Version und I/O-Fehler sind unterschiedliche Statuswerte. Bei Fehler beim Start bleiben Defaults im RAM, Ausgänge aus und ERR aktiv; Schreibzugriffe werden nicht automatisch freigegeben. Ein Werksreset (BLE `FACTORY_RESET`, Debug-UART `factory reset a|b|c`, Taster 1 beim Einschalten 10 s = Stufe B) entfernt die Datensätze der Stufe mit einem normalen Commit (`settings_remove`, andere Datensätze bleiben) und startet die MCU neu: Stufe A Keys 1, 2, 4; Stufe B Keys 2, 4; Stufe C alle. Stufe A und B löschen außerdem die Kanalnamen in Key 3 (Auslösestrom, Funktion und Startverhalten bleiben). Er setzt einen nutzbaren Speicher voraus (OK oder leer); einen defekten Speicher überschreibt er nicht. Ab der Anforderung nimmt der Speicherdienst keine weiteren Schreibaufträge an. Ein unterbrochener allererster Commit (kein Slot mit Commit-Byte) gilt als leer und bleibt beschreibbar, damit ein Stromausfall beim ersten Speichern den Speicher nicht dauerhaft sperrt. Ein Slot mit Commit-Byte, aber ungültigem Inhalt bleibt beschädigt.

Bei Lesefehler während Start kein automatisches späteres Wiedereinschalten; nach Fehlerbehebung neu starten. Laufende Schreibfehler werden bei weiterhin dirty Daten begrenzt erneut versucht. Physische I2C- und Stromausfalltests sind noch ausstehend.

## Migration

Gültige bisherige N2KS-Records (Version 1, 134 Byte Payload, CRC, Marker) werden gelesen, ohne den alten Slot sofort zu verändern. Die erste spätere Änderung erzeugt LDS1 im jeweils anderen Slot. Fehlen Dimmerdaten, starten dessen Kanäle aus mit Defaultwerten. Vor Benutzung prüft der Dienst die Semantik bekannter Payloads. Keine automatische Löschung fremder oder unverständlicher Formate.

## Zeitplanung und Nebenläufigkeit

Alle APIs sind für Task-Kontext, nicht ISR-Kontext. Pro Namespace genau ein Client-Owner und maximal ein ausstehender Auftrag. Payload und Revision werden kopiert, keine Queue-Zeiger auf veränderliche Node-Daten. Clients erhalten die Fertigmeldung in separaten Queues. Ein erfolgreiches Enqueue bedeutet nicht dauerhaft gespeichert.

Der Dimmer reicht seinen Snapshot nach mindestens 10 Sekunden Ruhe ein; der Storage-Task schreibt ihn anschließend. Neue Änderungen starten die Frist neu. Eine ältere Fertigmeldung quittiert keine neuere RAM-Revision. Retrys nach Schreibfehlern höchstens ungefähr einmal pro Sekunde. Eine vorherige NMEA-Speicherung verwendet nur den bereits freigegebenen Dimmerstand und zieht die 10-s-Frist nicht vor.

Der Dienst besitzt den I2C-Bus aktuell allein. Kommen andere I2C-Geräte hinzu, ist eine gemeinsame Bus-Serialisierung zu ergänzen. Stackgrößen: Control 1024 Wörter, Storage 2048 Wörter; auf Hardware unter Last vermessen.

## Startpolitik

Der Control-Task wartet auf das Ladeergebnis. Bei gültigen Daten werden Low-Light, letzte Helligkeit und Ein/Aus-Wunsch geladen. Das Startverhalten gilt für alle Kanäle (Key 3): LAST (Werk) schaltet zuvor eingeschaltete Kanäle mit ihrer letzten Helligkeit wieder ein, AUS lässt nach dem Einschalten der Versorgung alle Kanäle aus. Ein ausgeschalteter Kanal bleibt immer aus. Ein gesondertes `restore_pending` erhält den Einschaltwunsch, solange der Hardwareadapter NOT_READY meldet. Der veröffentlichte Istzustand bleibt dabei aus. Eine andere Konfigurationsspeicherung löscht den Wunsch nicht. Ein ausdrücklicher OFF-Befehl verwirft ihn und wird nach der Ruhefrist gespeichert.

`dimmer_restore_try` wird beim Start aufgerufen. Die spätere Hardwarefreigabe muss einen erneuten Versuch bewusst auslösen; es gibt aktuell kein verstecktes Einschalt-Polling. Überstromverriegelungen werden nicht persistent geladen; ein Neustart entspricht gemäß Anforderung einem Reset, die spätere Schutzlogik muss sofort erneut überwachen.

Konfiguration über `DIMMER_CMD_CONFIGURE` (Low-Light), `DIMMER_CMD_OUTPUT`, `DIMMER_CMD_START` und `DIMMER_CMD_NAME`; BLE, CAN und Debug-UART benutzen dieselben Befehle. Der Hardwareadapter sperrt weiterhin ON. Bootloader und Leistungsfreigabe wurden nicht geändert.

## Tests

- 3 Firmware-Testprogramme bestanden: Controller, Mittelstrom und gemeinsamer Speicher/Startpolitik.
- 516 bytegenaue Schreibabbruch-Szenarien über normalen Commit und Legacy-Migration, inklusive erfolgreicher Endgrenze.
- Verlorenes finales ACK, Read-Fehler, beschädigter neuester Slot, unbekannte Version, Generation-Wraparound, unveränderte Daten ohne Write, Namespace-Erhalt und Kapazitätsgrenze.
- LAST/MAX, zuvor ausgeschaltete Kanäle, Hardware-NOT_READY ohne Verlust gespeicherter Wünsche, explizites OFF, 10-s-Frist und vorgezogener NMEA-Commit.
- NMEA-Codec/Revision sowie tatsächlicher M24C04-Backend-Code mit simulierten Seiten-/Bankgrenzen.
- 4 bestehende NMEA-/Cerbo-Tests bestanden. STM32-Build mit GCC 14.3.1 erfolgreich; letzte geänderte Dateien ohne Compilerwarnung gebaut.

Keine Aussagen über bereits getestete reale EEPROM-Hardware oder RTOS-Queue-Laufzeit. Nicht geflasht.
