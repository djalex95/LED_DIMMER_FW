# Review der Firmware-Anforderungen – LED-Dimmer

Stand: 04.12.2026. Ergebnis: grundsätzlich umsetzbar, aber noch nicht vollständig implementierungsreif. Dieses Dokument prüft Anforderungen und schlägt präzise Ergänzungen vor. Es ist keine Freigabe der Strommessung, kein vollständiges Bibliotheksaudit und kein Hardwaretest. Es wurde kein Anwendungscode verändert und integrate_freertos.py nicht ausgeführt.

## 1. Verbindliche Vorgaben und Antworten des Nutzers

- Vier einzeln steuerbare Kanäle über CAN, Proteus-IV-Bluetooth und vier Taster.
- PWM über separate MOSFETs, BTS7020-2EPA nur für Freigabe, Schutz und Messung. PWM zunächst 1 kHz, über Define konfigurierbar.
- CAN: Classic CAN mit 250 kbit/s, NMEA2000-Interoperabilität. Vorerst keine formelle Zertifizierung.
- Bibliothek: djalex95/NMEA2000-STM32, lokal geprüfter Stand 13cd33cf8ec7542585aaf495f9f582a899739f8a, Arbeitsverzeichnis sauber. Nicht automatisch einem zukünftigen main gleichsetzen.
- BLE: Proteus IV 2621011024000, UART 115200 Baud, 8N1, RTS/CTS; dokumentierte Anwendungskommandos für App-Entwicklung.
- Gemeinsamer versionierter Bootloader für CAN und BLE. Ein Anwendungsslot genügt. Ungültiges/unvollständiges Image führt in den Update-Wartezustand.
- Updates zunächst nur mit Prüfsumme gegen Beschädigung, ohne digitale Signatur. Eine Prüfsumme authentifiziert weder Absender noch Firmware.
- Nach Versorgungsausfall Ein/Aus-Zustand und Helligkeit wiederherstellen. Zusätzlich konfigurierbare Helligkeits-Startoption MAX oder LAST gemäß ursprünglicher Vorgabe.
- Helligkeitsänderungen nach 10 Sekunden speichern.
- ERR-LED für Fehler; Heartbeat langsam, CAN-Kommunikation als zusätzliche sichtbare Aktivität.
- Neuaufbau des Anwendungscodes auf dem sauberen CubeMX2-Export; kein Rückgriff auf das bisherige Integrationsskript als dauerhafte Architektur.

## 2. Wichtigste Befunde

| ID | Bewertung | Befund / notwendige Maßnahme |
|---|---|---|
| R01 | Architekturentscheidung | ST OpenBootloader ist als Grundlage verfügbar. CAN/NMEA2000-Transport, Proteus-Ansteuerung und Single-Slot-Validierung sind zusätzlich zu entwickeln. |
| R02 | Vor Umsetzung klären | Die Bibliothek reserviert das gesamte 512-Byte-EEPROM. Helligkeit, Einschaltzustand und Gerätekonfiguration dürfen nicht unabhängig hineingeschrieben werden. Gemeinsamen persistenten Datensatz entwerfen. |
| R03 | Hardware-/Messfreigabe offen | R18 und R20 sind in der aktuellen PCB jeweils 180 Ohm. Vor Übernahme von Mess-/Fehlerschwellen mit der Sense-Auslegung abgleichen, siehe Abschnitt 5. |
| R04 | Anforderung einschränken | Strommessung bei kleiner Helligkeit ist nicht in allen PWM-/Lastzuständen zuverlässig. Qualitätskennzeichen und Messbereich gehören ins Protokoll. |
| R05 | Verhalten präzisieren | Kurz-/Doppeldruck benötigen eine Ereignis-Zustandsmaschine; Dimmrichtung und Verhalten nach Low-Light sind bislang nicht eindeutig. Vorschlag in Abschnitt 7. |
| R06 | Protokoll ergänzen | NMEA-Bibliothek enthält noch keinen Firmware-Update-Transport und keine Startpolitik-/Low-Light-Konfiguration über CAN. |
| R07 | Hardwaregrenze | Kanalanzeige-LEDs folgen PWM; BLE-LEDs werden vom Modul getrieben. Nicht alle LEDs sind frei per STM32 steuerbar. |

## 3. Bootloader: vorhandene ST-Lösung und notwendige Erweiterung

ST liefert OpenBootloader einschließlich eines STM32C5-Beispiels. Das ist die bevorzugte Ausgangsbasis für Flashzugriff und Bootloader-Infrastruktur. Die ST-Protokolle sind jedoch keine fertigen NMEA2000- oder Proteus-App-Protokolle. Quellen: [ST OpenBootloader](https://github.com/STMicroelectronics/stm32-mw-openbl), [STM32CubeC5-Beispiel](https://github.com/STMicroelectronics/STM32CubeC5/tree/main/examples/middleware/open_bootloader), [ST-Dokumentation](https://dev.st.com/stm32cube-docs/mw-open-bootloader/7.1.0/en/release_notes.html).

Der ROM-Bootloader ist für dieses Produkt kein Ersatz: ST nennt für C55x/C56x FDCAN1 auf PB5/PB6; die PCB verwendet PB12/PB13 und belegt PB5/PB6 mit PWM. Ein eigener Flash-Bootloader kann die tatsächlich verdrahteten Pins verwenden. Quelle: [ST AN6308, System bootloader](https://www.st.com/content/st_com/en/technical-documents/an6308-migrating-from-stm32h5-to-stm32c5-mcus-stmicroelectronics_asset/chunk-004-topic-an6308-system-bootloader.html).

Vorgeschlagener Aufbau:

1. Getrennte Build-Ziele für Bootloader und Anwendung. Eigene Linkerbereiche; Bootloader und Image-Metadaten gegen Überschreiben durch Update-Kommandos absichern. Größen und Adressen erst nach Flash-Geometrie- und Größenprüfung festlegen, nicht schätzen.
2. Nur ein Anwendungsslot. Vor Löschen/Schreiben dessen gültigen Zustand dauerhaft aufheben. Erst nach vollständiger Prüfung neuen gültigen Zustand atomar setzen; niemals allein auf einen RAM-Merker vertrauen.
3. Manifest mit Formatversion, Hardware-/Produktkennung, Anwendungs- und minimaler Bootloader-Version, Image-Länge, Zielbereich und CRC. Exakten CRC-Algorithmus und Bytebereich spezifizieren. Header gegen Beschädigung ebenfalls prüfen.
4. Beim Start Grenzen, Stackpointer, Resetvektor/Thumb-Bit, Image-Länge und CRC prüfen. Nur dann zur Anwendung springen; Interrupts, DMA, SysTick und Vektortabelle sauber übergeben.
5. Nach Stromausfall oder fehlerhaftem Image im Bootloader bleiben; CAN und BLE selbst initialisieren. Der Recovery-Pfad darf weder eine funktionsfähige Anwendung noch einen gültigen EEPROM-Inhalt voraussetzen.
6. Update-Protokoll mit BEGIN, DATA(offset,sequence), ACK/NACK, STATUS, FINALIZE und ABORT. Wiederholungen, verlorene Pakete, Zeitüberschreitungen und widersprüchliche Daten definieren. Ein Transport besitzt die aktive Sitzung; CAN und BLE dürfen nicht gleichzeitig Flash schreiben.
7. Während Flash-Lösch-/Schreibpausen Empfangsfenster und Flusssteuerung berücksichtigen; Bankgrenzen, Codeausführung während Flashoperationen und notwendige RAM-Routinen am konkreten C552 prüfen. CAN-Bus nicht mit unlimitiertem Updateverkehr belegen.
8. In Recovery/Update alle Leistungsausgänge aus. BLE-Modus, Reset und UART-Flusssteuerung auch im Bootloader verwalten. Sender-App bzw. CAN-Updater ist eigener Lieferumfang.
9. Zusätzlich einen physischen Recovery-Einstieg vorsehen, z.B. definierte Tastenkombination beim Start, und SWD als Werkstattzugang erhalten. CRC erkennt keine logisch defekte, aber formal intakte Anwendung; Bootfehlerzähler/Watchdog-Recovery ergänzen.
10. Bootloader-Version über beide Transportwege abfragbar machen. Versionierung bedeutet nicht automatisch Selbstupdate: erste Version des Bootloaders per SWD aktualisieren; Bootloader-Selbstupdate wäre eine zusätzliche Anforderung.

Updates auf dem NMEA-Bus benötigen dokumentierte herstellerspezifische Nachrichten einschließlich Address Claim und Flusssteuerung. ST-Raw-CAN-Bootloaderframes nicht einfach als NMEA2000-kompatibel deklarieren. Für die Bibliothek ist ein passender Erweiterungspunkt nötig; ihr Fast-Packet-Limit ist 223 Byte, daher Firmware in bestätigte Blöcke zerlegen.

## 4. Bibliothek und EEPROM

Prüfgrundlage: lokale README.md, docs/INTEGRATION.md, docs/PROTOCOL.md, include/n2k_storage.h, src/n2k_storage.c und HAL2-/FreeRTOS-Port. Die dokumentierten Tests wurden für dieses Anforderungsreview nicht erneut ausgeführt.

Die Bibliothek unterstützt HAL2 des STM32C552, Address Claim, Fast Packet und ein FreeRTOS-Adaptermodell. Sie ist laut eigenem Status ein Entwicklungsstand ohne Hardware-/Zertifizierungsnachweis. Einbinden ist plausibel; Bus-off-Recovery, physische TX-Bestätigung, Transceiversteuerung und Hardwaretests bleiben Aufgaben der Firmware. Quelle: [gewünschtes Repository](https://github.com/djalex95/NMEA2000-STM32).

Vorhandene Zuordnung:

- 127500 / 126208 für Lastzustand und Dimmung; 127501 / 127502 für Schaltbank.
- Strom-/Spannungswerte derzeit über herstellerspezifische PGN 65280, nicht automatisch auf beliebigen NMEA-Anzeigen sichtbar.
- Die Bibliothek nimmt Duty 0..100 an. Feinere interne Rampen sind möglich; CAN-Rundung und BLE-Auflösung müssen konsistent dokumentiert werden.
- Konfiguration von Startmodus, Low-Light, Fehlerrücksetzung und Update braucht zusätzliche dokumentierte CAN-Nachrichten. Keine willkürliche Umdeutung standardisierter Felder.
- Herstellerkennung, eindeutige NAME-/Seriennummern, Geräte-/Bank-/Kanalinstanzen und Zielgeräte für Interoperabilität festlegen. Adresskonfliktlösung allein ersetzt keine eindeutige Geräteidentität.

EEPROM U1: M24C04-FMC6TG, 512 Byte. PCB: E1/E2 an GND, Basisadresse 0x50 (7 Bit), A8 über Bankadressierung, Schreibschutz PC8. Die Bibliothek reserviert zwei Records zu 256 Byte, liest jeweils den gesamten Slot und nutzt Byte 255 als Commit-Marker. Nutzdaten sind aktuell 134 Byte; ein Record belegt einschließlich Header/CRC 150 Byte vor dem separaten Commit-Marker.

Empfehlung: einen versionierten Gesamtdatensatz mit NMEA-Einstellungen und vier Kanalzuständen entwickeln; die zwei wechselnden Records für stromausfallsicheres Speichern beibehalten. Es besteht Platz für zusätzliche kompakte Felder, aber die bisherige Speicher-API kennt sie nicht. Keinen zweiten unabhängigen EEPROM-Treiber auf vermeintlich freien Bytes anlegen. Ein Storage-Owner, Migration vorhandener Versionen, CRC, Readback und definierter Defaultzustand sind erforderlich. Diese zwei Konfigurationsrecords sind keine Firmware-A/B-Slots.

Die 10 Sekunden als Ruhezeit nach der letzten relevanten Änderung auslegen. Weitere Änderungen starten die Frist neu. Empfehlung: Ein/Aus und Helligkeit gemeinsam speichern; Boot-/Low-Light-Konfiguration ebenfalls persistent. NMEA-Adressspeicherung darf eine andere Frist haben, muss aber denselben Speicher-Owner nutzen. Ein bestätigter RAM-Befehl ist nicht gleichbedeutend mit dauerhaft gespeichert. Versorgungsausfall vor Ablauf/Abschluss bewahrt den vorherigen Datensatz; das ist explizit zu dokumentieren.

## 5. Hardware, Strommessung und Diagnose

Aus aktueller PCB CAN_LEDDIMMER/CAN LED Dimmer.kicad_pcb gelesen (nicht aus alten Pinout-Tabellen):

| Kanal | PWM / TIM8 | Freigabe / BTS-Ausgang | Strommessung | Versorgung |
|---|---|---|---|---|
| CH1 | PB3 / CH1 / PWM_0 | Q1 IN1_A, OUT_A1, Q3 | IS_A_ADC / PC2, DSEL_A=1 | V_IN_B, VIN2_ADC / PC1 |
| CH2 | PB4 / CH2 / PWM_1 | Q1 IN0_A, OUT_A0, Q4 | IS_A_ADC / PC2, DSEL_A=0 | V_IN_B, VIN2_ADC / PC1 |
| CH3 | PB5 / CH3 / PWM_2 | Q2 IN1_B, OUT_B1, Q6 | IS_B_ADC / PC3, DSEL_B=1 | V_IN_A, VIN1_ADC / PC0 |
| CH4 | PB6 / CH4 / PWM_3 | Q2 IN0_B, OUT_B0, Q11 | IS_B_ADC / PC3, DSEL_B=0 | V_IN_A, VIN1_ADC / PC0 |

A/B-Namen der Steuerleitungen entsprechen nicht den Versorgungseingängen! VIN1 und VIN2 messen zwei Versorgungsschienen, keine vier Ausgangsspannungen. Teiler jeweils 100 kOhm / 10 kOhm: rechnerischer Faktor 11, mit realer ADC-Referenz und Toleranzen zu kalibrieren. Strommessung bezeichnet Laststrom je Kanal; sie erfasst nicht automatisch den Eigenverbrauch der gesamten Platine.

Datenblattbefund: Infineon fordert RSENSE größer als 820 Ohm bzw. 400 Ohm bei zentralem Verpolschutz; die PCB enthält R18/R20 mit 180 Ohm. Das ist vor Diagnosefreigabe zu klären. Nicht blind vergrößern: ADC-Pegel im Fehlerfall und Schutzbeschaltung neu auslegen. Sense-Einschwingzeiten erreichen bei kleinen Lasten bis 400 us nach Lastwechsel bzw. 60 us nach Kanalwechsel. Bei 1 kHz/5 % stehen nur 50 us Einschaltdauer zur Verfügung. Quelle: [BTS7020-2EPA, Kap. 9, S. 42 und 51–52](https://www.infineon.com/assets/row/public/documents/10/49/infineon-bts7020-2epa-datasheet-en.pdf).

Folgerungen für die Firmware:

- ADC zeitlich mit PWM und DSEL synchronisieren; Filter R17/R19=4,7 kOhm, C1/C2=1 nF und ADC-Erfassungszeit einbeziehen. Freilaufendes Vierkanal-Polling genügt nicht für garantierte Messwerte.
- Einschaltstrom, PWM-Mittelstrom und geschätzte Leistung unterscheiden. Mittelstrom = Einschaltstrom mal Duty nur bei validiertem Lastverhalten. Kein Messpuls mit sichtbarer Helligkeitsänderung ohne festgelegte Strategie.
- Messwerte mit Status VALID/ESTIMATED/UNAVAILABLE/FAULT und Zeitstempel/Alter übertragen. Ungültig niemals als 0 A darstellen. Bei Änderung der PWM-Frequenz Messfenster neu prüfen.
- Kalibrierung pro Pfad, definierter Lastbereich, Grenzwerte und erreichbare Genauigkeit fehlen noch. Bei 180 Ohm und typischem Sense-Verhältnis 3700 wären rechnerisch nur rund 49 mV/A vorhanden; dies ist keine Freigabe dieser Widerstandsauslegung.
- Der IS-Pin liefert keine vollständige digitale Fehlerliste. Sammelfehler nicht sicher als konkrete Übertemperatur oder Kurzschluss ausgeben. Keine Temperaturmessung behaupten.
- Open-Load bei ausgeschaltetem nachgeschaltetem MOSFET nicht als sichere Erkennung einer fehlenden Lampe interpretieren. Mess-/Diagnosezustände und externe Beschaltung bestimmen die Aussagefähigkeit.
- Schutzfehler haben Vorrang vor allen Bedienbefehlen. Betroffenen Kanal sperren, PWM=0, BTS aus; Freigabe erst nach definierter Rücksetzstrategie. Versorgungsausfall einer Schiene pro zugehöriger Kanalgruppe behandeln.

Die Schutzfunktionen des BTS bleiben aktiv, obwohl er nicht die PWM erzeugt. Software-Schwellwerte ersetzen keinen Hardware-Kurzschlussschutz.

## 6. Bluetooth und App-Vertrag

Proteus-IV-Command-Mode beibehalten: Der STM32 spricht das Würth-UART-Protokoll; App-Nutzdaten transportieren unser eigenes versioniertes Protokoll. Die Proteus-FOTA-Funktion aktualisiert das Funkmodul, nicht automatisch den STM32. Quelle: [Proteus-IV-Handbuch, Betriebsarten und FOTA](https://www.we-online.com/components/products/manual/UM_Proteus-IV_2621011024000%20%28rev1.0%29.pdf).

Vor Implementierung BLE_PROTOCOL.md als Vertrag für Firmware und App erstellen:

- Service-/Characteristic-UUIDs des tatsächlichen Modulprofils, Schreibmodus, Notifications, Verbindungs-/Pairingregeln und maximaler Nutzdatenblock aus passender Modul-Firmware dokumentieren.
- Nachrichten: GET_INFO, GET_STATE, SET_CHANNEL, GET_CONFIG, SET_CONFIG, GET_MEASUREMENTS, GET_FAULTS, CLEAR_FAULT und UPDATE_* als Vorschlag.
- Version, Request-ID, Kanalnummer 1..4, Einheiten (mA/mV), Wertebereiche, Fehlercodes und asynchrone Events. Interne Kanalnummer 0..3 nur im Adapter verwenden.
- Grenzen und Reassembly festlegen: UART-/BLE-Paketgrenzen sind nicht automatisch vollständige App-Nachrichten. Framing, CRC, Fragmentierung und maximale Längen definieren.
- SET_CHANNEL als idempotenten SET-Befehl auslegen; wiederholtes TOGGLE nach Timeout darf nicht doppelt schalten. Bestätigung für angewandten Zustand von ACCEPTED/QUEUED unterscheiden.
- Messwerte z.B. 2 Hz, Zustands-/Fehleränderungen sofort mit Rate-Limit; Vorschlagswerte, keine bisherige Nutzerfestlegung.
- Bootloader- und Anwendungsversion separat melden. In Recovery grundlegende Info-/Update-Kommandos auch ohne Anwendung anbieten.

## 7. Taster und gemeinsame Kanalsteuerung

J5 führt vier Taster gegen GND, externe 10-kOhm-Pullups und RC-Filter sind vorhanden; MCU-Eingänge PA4..PA7 sind aktiv LOW. Softwareentprellung bleibt erforderlich.

Vorschlag für eine eindeutige Zustandsmaschine (Werte noch zu bestätigen):

| Ereignis | Verhalten |
|---|---|
| Entprellung | 30 ms stabil |
| Ein kurzer Druck | Erst nach Ablauf des Doppelklickfensters toggeln; gespeicherte Nichtnull-Helligkeit erhalten |
| Doppelter kurzer Druck | Innerhalb 350 ms nach erstem Loslassen; einschalten und auf 100 % setzen; kein vorangehendes Toggle ausführen |
| Halten bei zu Beginn ausgeschaltetem Kanal | Nach 600 ms auf Low-Light (Default 5 %) einschalten; bis Loslassen keine Rampe starten |
| Halten bei zu Beginn eingeschaltetem Kanal | Nach 600 ms in gespeicherter Dimmrichtung rampen; keine zusätzliche Kurz-/Doppelklickaktion beim Loslassen |
| Rampenrichtung | Pro neuem Haltevorgang nach vorheriger Rampe wechseln; bei 100 % abwärts, am Minimum aufwärts; erste Richtung aufwärts |
| Rampenende | Am Minimum/Maximum stehen bleiben, kein automatisches Pendeln |
| Rampengeschwindigkeit | Vorschlag 4 s über gesamten Bereich, regelmäßige Schritte; Minimum 1 %, OFF als eigener Zustand |

„Je nachdem was davor eingestellt war“ kann auch eine andere Richtungslogik bedeuten; die obige Auslegung ist ein Vorschlag. Ebenso festlegen, ob 5 % lineares PWM-Duty oder wahrgenommene Helligkeit bedeutet. Defaultvorschlag: lineares Duty, keine Gamma-Korrektur ohne ausdrückliche Festlegung.

Ein zentraler ChannelController besitzt Sollzustand, angewandten Zustand, Fehler und letzte Nichtnull-Helligkeit. CAN/BLE/Taster liefern Befehle, keine konkurrierenden GPIO-Zugriffe. Vorschlag: zuletzt angenommener Befehl gewinnt; ein externer SET-Befehl beendet eine laufende Tasterrampe und ignoriert dieses Halten bis Loslassen. Schutzsperren bleiben übergeordnet. Fehlerzustände und tatsächliche Abschaltung an beide Kommunikationswege melden.

Startpolitik als zwei getrennte Felder: gespeichertes on/off wiederherstellen; bei einem einzuschaltenden Kanal Helligkeit LAST oder MAX wählen. Bei MAX bleibt der zuvor ausgeschaltete Kanal aus. Bis Versorgung, Datensatz und Diagnose freigegeben sind alle Ausgänge aus. Bei ungültigem EEPROM sicherer Default: alle aus. Ob Reset durch Watchdog/Softwareupdate genauso wie 12-V-Kaltstart behandelt wird, noch festlegen.

## 8. LEDs

| LED | Verdrahtung | Firmware-Verhalten |
|---|---|---|
| D17 DIAG | PB15, aktiv HIGH | Vorschlag kurzer Heartbeat jede Sekunde; zusätzliche begrenzte CAN-Aktivitätspulse, nicht busy-waiten |
| D22 ERR | PB10, aktiv HIGH | Fehleranzeige, z.B. dauerhaft bei aktivem Fehler; CAN/BLE liefern genaue Ursache |
| D18..D21 | Widerstände direkt an PWM_0..3 | Folgen dem PWM-Signal; keine unabhängigen Statusausgänge und keine Bestätigung real fließenden Laststroms |
| D15/D16 BLE | Proteus LED1/LED0; PC7/PC6 lesen mit | Modulstatus anzeigen; STM32-Pins als Eingänge belassen, nicht gegen Modul-Ausgänge treiben |

CAN-Aktivität bei Dauerverkehr begrenzen, damit die LED nicht nur dauerhaft leuchtet. Heartbeat der MCU ist unabhängig vom NMEA-PGN-Heartbeat. Bei Bootloader/Update eigenes erkennbares Blinkmuster vorsehen.

## 9. Umsetzung und Abnahmekriterien

Eigenen Code außerhalb des Exportordners halten, z.B. app/, bootloader/, board/, protocols/, storage/, external/ und tests/ auf FW-Ebene. Cube-Export als generierten Board-Unterbau behandeln. CMake-Integration und einen bewusst kleinen Einstiegspunkt so festlegen, dass Neugenerierung keine Anwendungslogik überschreibt. Kein automatischer Quelltext-Patch mit integrate_freertos.py als Voraussetzung. Konkrete Einbindung mit den tatsächlich exportierten CMake-Targets prüfen.

FreeRTOS in der Anwendung ist sinnvoll: getrennte Zuständigkeiten für Kanalsteuerung, CAN, BLE und Speicher. Nicht blind zusätzlich zu den Bibliothekstasks gleichartige Tasks erzeugen. NMEA-Node hat exakt einen Owner; Storage ebenfalls. ADC/PWM-Trigger und schnelle Schutzreaktionen dürfen nicht vom BLE-Task abhängen. Bootloader möglichst klein, unabhängig und nur mit tatsächlich benötigten Komponenten.

Reihenfolge:

1. Sense-Auslegung und Messvertrag klären; EEPROM-Gesamtformat und Bediensemantik festlegen.
2. Reproduzierbaren leeren Build und stabile Trennung zwischen Cube-Export und eigener Anwendung herstellen.
3. Kanalsteuerung und Taster-Zustandsmaschine mit Hosttests; Hardwaretest zunächst ein Kanal und begrenzte Last.
4. Gemeinsame Speicherung mit Ausfalltests; Kommunikation und dokumentierte Befehle integrieren.
5. Strom/Spannung/Diagnose auf Hardware kalibrieren und validieren.
6. Bootloader/Flash-Layout früh reservieren, anschließend CAN-/BLE-Update implementieren und unterbrochene Updates systematisch testen.

Abnahme muss mindestens abdecken:

- Kurz/Doppel/Halten und Grenzzeiten, gleichzeitig mehrere Taster, Rampenende, externe Befehle während Rampe.
- Jeder Kanal mit korrektem BTS, DSEL, PWM und Versorgung; 0/5/50/100 %, beide Versorgungsgruppen getrennt.
- Verzögertes Speichern, Reset vor/nach 10 Sekunden, Stromverlust während jeder Schreibphase, defekte CRC, I2C-Fehler, Migration und unveränderte Daten ohne unnötiges Schreiben.
- CAN-Adresskonflikte, Neustart/Bus-off/ACK-Verlust, Dauerlast, konkrete Anzeige-/Steuergeräte und BLE-Verbindungsabbruch.
- Fehlerbehandlung ohne Endlosschleifen aus automatischem Wiedereinschalten; Messwertqualität bei Minimalhelligkeit.
- Updateabbruch beim Löschen, Schreiben und Finalisieren; falsche Hardware-ID/Länge/CRC, doppelte/verlorene Blöcke, Neustart mit kaputtem Image, Wechsel zwischen CAN- und BLE-Recovery.
- Getrennte Versionsabfrage und Images mit korrekter CRC aber fehlerhaftem Startverhalten; Recovery per Taster/SWD.

## 10. Offene Entscheidungen vor Implementierung

1. Reale Bestückung R18/R20 und zulässige Änderung der Sense-Auslegung; geforderter Strombereich und Messgenauigkeit.
2. Zustimmung/Abweichung zur vorgeschlagenen Taster-Zustandsmaschine, Dimmrichtung und Zeitwerten.
3. Bedeutung von MAX/LAST bei Neustart sowie Verhalten bei Watchdog-/Software-Reset; vorgeschlagene Trennung in Abschnitt 7.
4. Gemeinsames EEPROM-Schema als Bibliothekserweiterung oder eigener Speicheradapter mit einer einzigen verantwortlichen Komponente.
5. Konkrete CAN-Gegenstellen (z.B. Cerbo GX und Softwareversion), Hersteller-/Geräteidentität und benötigte proprietäre PGNs.
6. BLE-Pairing-/Zugriffsregeln, Protokollformat und Recovery-Tastenkombination. CRC-only-Update gemäß Nutzerentscheidung; keine Signatur als stillschweigende Zusatzanforderung.
7. Zulässige Kanal-/Gesamtströme, Unterspannungsgrenzen, Retry-/Fault-Clear-Regeln und Rampenverhalten bei Fehler.

## Quellen und Nachweisgrenze

Hardwarewerte aus der aktuellen PCB; Bibliothek aus dem oben genannten lokalen Commit. ST-/Infineon-/Würth-Quellen sind an den jeweiligen Befunden verlinkt. Die [NMEA-Organisation](https://www.nmea.org/nmea-2000.html) trennt Implementierung und formelle Produktzertifizierung; hier ist nur Interoperabilität beauftragt. Online-Stand wurde am 04.12.2026 geprüft. Die GitHub-Baumansicht der gewünschten Bibliothek war über den Webzugriff nicht verfügbar; deshalb wurde deren vorhandener lokaler Checkout geprüft. Keine Aussage dieses Reviews ersetzt den noch ausstehenden Test auf der Platine.

## Ergänzung nach Nutzer-Rückmeldung

Bootloader-Konzept akzeptiert. EEPROM gehört künftig einem zentralen anwendungsseitigen FreeRTOS-Storage-Dienst; Bibliothek als Client über logische, versionierte Datensätze. Die konkrete Bibliotheksanforderung steht in ../NMEA2000-STM32/docs/REQUIREMENTS_STORAGE_SERVICE.md.

Anzeigestrom ist verbindlich der zeitliche Mittelwert realer Strommessungen, ohne Multiplikation mit PWM-Duty. Der frühere Hinweis auf Duty-basierte Schätzung in Abschnitt 5 ist damit als Implementierungsoption verworfen. Details und bestätigte Sense-Widerstandsabweichung: REVIEW_STROMMESSUNG_2026-12-04.md. Die bisherige PCB wurde nicht verändert; Freigabe einer konkreten neuen Sense-/ADC-Bestückung steht noch aus.

## Bestätigte Bedienung und Fehlerverriegelung

- Maximalstrom pro Kanal: 5 A. Dies ist zunächst die Kanal-Auslegungsgrenze, keine bereits dimensionierte exakte Abschaltschwelle.
- Die vorgeschlagenen Tasterzeiten und Zustandsübergänge sind vorläufig akzeptiert und werden mit Samples getestet. Als Konfigurationskonstanten führen.
- Überstrom schaltet den betroffenen Kanal ab und verriegelt ihn. Kein automatischer Retry durch Firmware und kein Umgehen durch normales Einschalten/Dimmen.
- Reset ist ausdrücklich über Neustart, App oder CAN möglich. CAN-Reset als Aktion in den Cerbo-GX-Einstellungen bereitstellen; hierfür auch die D-Bus-Bridge/UI-Anbindung ergänzen. Das entsteht nicht allein durch das Senden einer beliebigen PGN.
- RESET_FAULT als explizite, kanalbezogene, idempotente Aktion mit Request-ID und Ergebnis auslegen. Kein dauerhaft gespeicherter boolescher Reset-Schalter, der nach Verbindungsaufbau erneut auslöst.
- Vorschlag: Reset entfernt die Verriegelung, lässt den Kanal aber aus; Wiedereinschalten erfolgt durch einen gesonderten Bedienbefehl. Bei weiterhin bestehendem Fehler erneut verriegeln. Ein abgeschalteter Ausgang erlaubt keine sichere Aussage, dass ein Kurzschluss beseitigt ist.
- Neustart entfernt gemäß Nutzerwunsch die Software-Verriegelung. Boot-Startpolitik gilt anschließend; ein erneuter Fehler muss wieder abschalten. Watchdog-Reset-Schleifen dürfen keinen unbegrenzten Wiedereinschaltzyklus erzeugen; Bootfehlerzähler/Recovery separat vorsehen.
- Der nächste Schritt ist die Festlegung von Schutzschwelle, Verzögerung/Einschaltstromtoleranz und Messgenauigkeit. Anzeige-Mittelstrom und schnelle Schutzauswertung sind strikt getrennt.

Konkreter passiver Sense-Beschaltungsvorschlag für 5 A: siehe Ergänzung in REVIEW_STROMMESSUNG_2026-12-04.md. PCB, BOM und Firmware wurden noch nicht geändert.
