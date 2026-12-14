# CAN-Anbindung und Bootloader-Stand

Stand: 2026-12-05. Implementiert und auf dem Host/mit ARM-Compiler geprüft, noch kein Board- oder Cerbo-Test.

## CAN-Anbindung

- FDCAN1 PB12 RX/PB13 TX; PB14 CAN_STBY wird erst nach erfolgreichem Start LOW.
- Cube-Konfiguration unverändert: Classic CAN, 29-Bit-IDs, 250 kbit/s bei 144 MHz,
  Prescaler 2, Seg1 251, Seg2 36, Samplepunkt 87,5 %. Standard-/Remote-/FD-Frames
  werden nicht an den NMEA-Knoten weitergegeben.
- Ein statischer CAN-Task, Priorität 3, 2048 Stackwörter. RX über FDCAN1_IT0,
  IRQ-Priorität 5 (FreeRTOS API zulässig), statische Queue mit 128 Frames.
  ISR legt nur Frames ab; keine NMEA-Verarbeitung, EEPROM-Zugriffe oder Kanalbefehle in der ISR.
- Einziger Eigentümer von n2k_node ist dieser Task. Er bearbeitet maximal 16 Frames
  je Runde, pollt die Bibliothek und wartet anschließend 1 ms. Der höher priorisierte
  Control-Task bleibt Eigentümer aller Kanäle.
- Adressvergabe, Konflikterkennung, Produktdaten, Heartbeat und Standardbefehle stammen
  aus der bestehenden Bibliothek. Zustandsberichte alle 1 s, Protokollheartbeat 60 s.
- Einstellungen vor Address Claim aus gemeinsamem EEPROM laden. Bei nicht lesbaren,
  beschädigten oder unbekannten Einstellungen bleibt CAN im Standby und ERR aktiv.
  NMEA-Änderungen werden nach 10 s Ruhe über denselben EEPROM-Dienst gespeichert.
- Bus-off: CAN-IRQ sperren, Transceiver in Standby, HAL stoppen, Peripherie komplett
  neu initialisieren (alte TX-Einträge verwerfen), RX-Queue und Reassembly leeren,
  nach 1 s starten und Adresse erneut beanspruchen. Lokale Kanalzustände bleiben erhalten.
  Die tatsächliche Recovery und hohe Buslast müssen auf Hardware geprüft werden.
- Queueüberlauf/HW-FIFO-Verlust werden gezählt und halten ERR bis zum Neustart aktiv.
  Debugger: dimmer_can_rx_dropped, dimmer_can_hw_lost, dimmer_can_bus_offs.
- PB15 (Heartbeat, D17) zeigt den CAN-Zustand (app/include/status_led.h):
  nicht verbunden = kurzer Blitz, lange Pause (100 ms an, 1900 ms aus);
  verbunden = lange an, kurze Pause (800 ms an, 200 ms aus). Verbunden heißt:
  Adresse belegt, kein CAN-Fehler (ERR) und Controller error-active. Ohne
  zweiten Knoten bestätigt niemand unsere Frames, TEC steigt auf 128, der
  Controller wird error-passive und die LED zeigt "nicht verbunden".

## Kanalbefehle und tatsächlicher Zustand

PGN 126208 Command auf 127500: Ein/Aus und Helligkeit. PGN 127502: Bankschalten.
PGN 127500/127501 melden den beobachteten Kanalzustand. Ein Kanal mit verriegeltem Fehler (Überstrom,
Treiber, Ausgang) meldet in 127501 „Error“ (Wert 2) statt Off/On, bis der Fehler
zurückgesetzt ist; die genauen Fehlerbits liefert weiterhin 61184 (Operation 3). Auf dem Draht ist die
Helligkeit ganzzahlig 0..100 %, intern 0,01 %. Beobachtete Werte werden gerundet.
0 % bedeutet AUS und erhält den letzten Nichtnullwert. OFF mit einem Nichtnullwert
setzt die gespeicherte nächste Helligkeit. Ein gesperrtes ON bleibt abgewiesen.

Der synchrone Bibliothekscallback reiht einen Befehl in die Control-Queue ein und
wartet auf die tatsächliche Ausführungsantwort. Queueannahme ist keine positive
Ausführungsbestätigung. Nach Annahme gibt es absichtlich keinen Timeout, der eine
spätere Ausführung fälschlich als abgewiesen melden könnte. Die Control-Schleife
läuft alle 5 ms; RX bleibt währenddessen über die ISR gepuffert. Watchdog und
Laufzeit-/Lastnachweis sind vor Leistungsfreigabe nachzurüsten.

CAN ist derzeit der **einzige Konsument der Runtime-Antwortqueue**. BLE darf später
nicht einfach eine zweite Antwortschleife starten; vorher sind Reply-Routing oder
getrennte Antwortkanäle zu ergänzen. n2k_observe_output aktualisiert nur den
Protokollzustand und löst keine erneute Hardwareausführung aus. Damit kommen auch
Tasteränderungen, Restore und Fault-OFF auf den Bus.

Leistungsausgänge sind nach jedem Reset gesperrt, bis sie entsperrt werden: ON liefert
dann NOT_READY.

PGN 65280 (proprietär, Layout in der NMEA-Bibliothek `docs/PROTOCOL.md`) meldet seit
14.12.2026 je Kanal den gemessenen Mittelwert des Laststroms (mA) und die Spannung der
zugehörigen Versorgung (10 mV). Jeder Kanal kommt einmal je `DIMMER_CAN_MEASURE_MS`
(1 s), die vier Kanäle zeitlich verteilt (alle 250 ms einer). Ein ungültiger Messwert
geht als 0xFFFF (nicht verfügbar) hinaus, nie als 0 mA; ein AUS-Kanal meldet gültig 0 mA.
Versorgung: Rev 0.5 speist CH1/CH2 aus V_IN_B (VIN2_ADC) und CH3/CH4 aus V_IN_A
(VIN1_ADC), umschaltbar über `DIMMER_CAN_VIN_CH12`. Die Kalibrierung der Messung steht
noch aus; die Werte sind so gut wie die ADC-Messung selbst.

## Instanzen und Prüfskript

Geräte- und Systeminstanz lassen sich per PGN 126208 Command auf 60928 setzen (Felder 3/4/8),
so wie es MFDs und die Geräteliste des GX tun. Die Bibliothek sendet erst das ACK, beansprucht
dann mit dem neuen NAME die Adresse neu; die Einstellung wird wie andere NMEA-Einstellungen
nach 10 s Ruhe gespeichert. Die Bank-Instanz von 127501/127502 bleibt über BLE/Firmware gesetzt.

Bus-Prüfung am Gerät mit PCAN-USB (`pip install python-can`, Treiber von PEAK):

```powershell
python ..\NMEA2000-STM32\tools\n2k_check.py --interface pcan --channel PCAN_USBBUS1
python ..\NMEA2000-STM32\tools\n2k_check.py --interface pcan --channel PCAN_USBBUS1 --switch-on --conflict --instance --long
```

Ohne Optionen sendet das Skript nur AUS-Befehle. `--conflict` und `--instance` ändern Adresse
bzw. Instanz und stellen sie wieder her (beides wird im EEPROM gespeichert).

## Private Konfiguration/Fehler-Reset, Schema 1

Dies ist eine projektspezifische Erweiterung, kein standardisierter NMEA-Reset.
PGN 61184 (adressiertes Proprietary A), Classic CAN mit exakt 8 Bytes. Nur an die
aktuell beanspruchte Adresse; keine Broadcast-Befehle, keine Quellen 252..255.
Die Standard-PGN-Liste der Bibliothek enthält diese App-Erweiterung noch nicht;
der zugehörige Cerbo-Treiber erkennt sie anhand Modell/Softwareversion.

| Byte | Anfrage |
|---|---|
| 0..1 | little endian: Hersteller (11 Bit), Reserved=3 (Bits 11..12), Industry (Bits 13..15) |
| 2 | Schema = 1 |
| 3 | Operation 1 ResetFault; 2 Konfiguration; 3 Fault-Abfrage |
| 4 | Kanal 0..3 |
| 5 | Request-Token, in Antwort unverändert |
| 6 | Bei Op2 Low-Light in Prozent 1..100, sonst 0 |
| 7 | Bei Op2: 0 oder 1, wird ignoriert (früher Startoption MAX; das Startverhalten gilt jetzt für alle Kanäle, Op 10/11) |

Antwort an Anfrager: gleicher Header/Kanal/Token, Op mit Bit7 gesetzt;
Byte6 Resultat 0 OK, 1 INVALID, 2 LOCKED, 3 NOT_READY, 4 IO_ERROR;
(Ein ausgelöster Kanal wird wie ein Sicherungsautomat in zwei Schritten wieder eingeschaltet (Entscheidung Alex 14.12.2026): Der erste Einschaltbefehl (Taster, BLE, CAN 127500/127502, Cerbo, Debug-UART `ch`) löscht nur den Fehler, der Kanal bleibt aus und die Antwort ist `LOCKED`. Erst der nächste Einschaltbefehl schaltet ein. Löst der Kanal wieder aus, beginnt es von vorn. 127501 meldet den ausgelösten Kanal als Error (2).)
Byte7 aktuelle Fault-Bits (1 Überstrom, 2 Treiber, 4 Ausgang), 255 bei ungültigem Kanal.
Unpassender Hersteller/Version, falsche Länge/Zieladresse und Antwortframes werden
ignoriert. Reset bleibt AUS. Konfiguration gilt nach OK im RAM; dauerhafte Speicherung
folgt nach 10 s und ist damit nicht schon durch diese Antwort bestätigt.
### Kanalkonfiguration, Schema 1 auf PGN 126720 (Ops 4–11)

Gleicher Kopf (Hersteller, Schema 1, Op, Kanal, Token), aber als adressiertes
Fast Packet auf 126720, weil die Datensätze nicht in 8 Byte passen. Inhalt und
Grenzen wie BLE `GET_CONFIG`/`SET_CONFIG`, `GET_HW_TRIP`, `GET_START`/`SET_START`
und `GET_CH_NAME`/`SET_CH_NAME` (BLE_APP_PROTOCOL.md 4.9–4.9d).

| Op | Anfrage ab Byte 6 | Länge |
|---|---|---|
| 4 GET_CONFIG | – | 6 |
| 5 SET_CONFIG | Flags u8, Low-Light u16 (0,01 %), Auslösestrom u16 (mA) | 11 |
| 6 GET_HW_TRIP | – (Kanal 0) | 6 |
| 7 SET_HW_TRIP | u16, wird immer mit INVALID abgelehnt (nur Anzeige) | 8 |
| 8 GET_NAME | – | 6 |
| 9 SET_NAME | Name 0–10 Byte UTF-8, keine Steuerzeichen | 6–16 |
| 10 GET_START | – (Kanal 0) | 6 |
| 11 SET_START | u8: 0 LAST, 1 alle aus | 7 |

Flags: Bit 0 aktiviert, Bit 1 reserviert 0 (früher Start MAX, jetzt INVALID), Bit 2 linear, Bit 3 Ein/Aus. Antwort auf
126720 an den Anfrager: Kopf mit Op|0x80 und gleichem Token, Byte 6 Resultat
(0 OK, 1 INVALID, 2 LOCKED, 3 NOT_READY, 4 IO_ERROR). Bei Op 4/5 mit gültigem Kanal
folgen Flags, Low-Light, Auslösestrom und Hardware-Auslösestrom (14 Byte), bei
Op 6/7 der Hardware-Auslösestrom (9 Byte), bei Op 8/9 der Name (7+n Byte), bei
Op 10/11 das Startverhalten (8 Byte). Die Antwort zeigt immer den Stand nach
der Ausführung, auch nach einer Ablehnung. Der Hardware-Auslösestrom ist der
höchste Kanalwert + 1 A (2,5–9,5 A) und wird nicht gespeichert. Ein Kanal mit Ein/Aus ist in 127500/127501 nicht dimmbar: Einschalten
nur mit State (Feld 3), ein Duty-Feld lehnt er ab.

126996 meldet LEN = 1 (der Dimmer wird nicht aus dem Bus versorgt).

Firmware-Update: eigenes Schema 2 auf 61184/126720, siehe CAN_UPDATE_PROTOCOL.md
(die App beantwortet INFO und ENTER, die Übertragung macht nur der Bootloader).

## Cerbo

Companion-Treiber dbus_n2k_dimmer.py (seit 14.12.2026 eigenes Repo djalex95/dbus-n2k-dimmer, vorher NMEA2000-STM32/integrations/cerbo) Version 1.7 (auf dem Test-Cerbo
seit 14.12.2026). Der Dimmer führt Name und Kanalkonfiguration, der Treiber zeigt
dessen Werte und schreibt Änderungen in den Dimmer:

- /CustomName = Installation Description 1 (126998), alle 30 s nachgefragt.
- /SwitchableOutput/<n>/Settings/Type: 1 Ein/Aus, 2 Dimmer, aus Flag Bit 3 (Op 4/5).
- /SwitchableOutput/<n>/Settings/DimmingCurve: 0 CIE 1931, 1 linear.
- /SwitchableOutput/<n>/Settings/TripCurrent: Auslösestrom in A.
- /Settings/HardwareTripCurrent: Hardware-Auslösestrom in A.
- Die Konfiguration wird alle 30 s gelesen; eine Ablehnung stellt die Anzeige zurück.

Bis Version 1.5:
Standard-Schalten/Dimmen über bestehende Pfade. Für Modell CAN LED Dimmer und
Software 0.2.* zusätzlich pro Kanal:

- /SwitchableOutput/<0..3>/Settings/ResetFault: 1 schreiben, explizite Reset-Anfrage.
- /SwitchableOutput/<0..3>/ResetFaultResult: None pending/unbekannt, 0..4 bestätigtes
  Firmwareergebnis, -1 bei 3-s-Timeout. Trigger kehrt nach Antwort/Timeout auf 0 zurück.
- /SwitchableOutput/<0..3>/Faults: bestätigte Bits, None unbekannt/Timeout.
- Alle 2 s Fehlerabfrage; kein automatischer Reset und keine automatischen Reset-Retries.

Antworten müssen von dem über Address Claim bekannten Gerät, an die eigene Adresse
und mit passendem Hersteller, Schema, Operation und Token kommen. Bei Timeout wird
kein erfolgreicher Reset behauptet; der Kanal bleibt aus. Ein Bus-ACK ist nicht identisch
mit dieser Anwendungsbestätigung.

Diese zusätzlichen D-Bus-Pfade bedeuten **noch keinen sichtbaren Resetknopf in der
unveränderten GX-Oberfläche**. Vor Ort mit D-Bus/Node-RED testen und den vorgesehenen
Einstellungsdialog der tatsächlich verwendeten GX-Oberfläche gezielt ergänzen.
Kein Treiber wurde auf einem Cerbo installiert und keine externe Nachricht gesendet.

## Identität und Hardware-Inbetriebnahme

app/include/can_config.h enthält Entwicklungswerte. Hersteller 2042 entspricht dem
bisherigen lokalen Treiber-Namensraum; keine Behauptung einer zugeteilten Hersteller-ID.
UniqueNumber=0 verwendet für Laboraufbauten einen 21-Bit-Hash der Chip-UID. Dieser
ist stabil, aber nicht garantiert kollisionsfrei. Serial enthält die vollständige UID.
Für mehrere Geräte sind explizit eindeutige 21-Bit-Nummern und die vorgesehene
Herstellerkennung zu provisionieren. Duplicate NAME führt zur Bus-Sperre.
Wunschadresse 40 ist keine feste Adresse; Address Claim darf sie ändern.

Boardtest: zwei korrekt terminierte Enden, 250-kbit/s-Gegenstelle, CAN-Transceiver-
Standby/IRQ und wirklichen Takt prüfen. Vier OFF-Kanäle, Claim, Produktdaten,
NOT_READY für ON und Fault-Reset zuerst ohne Last prüfen. Dann Konflikt, fehlende
Gegenstelle, Bus-off, hohe Buslast, EEPROM-Fehler, Taskstackreserve und ACK-Latenz.
Die Last darf erst nach fertiger Messung und Schutzabschaltung freigegeben werden.

## Bootloader und CAN-Update

Stand 2026-12-05: Bootloader 1.1.0 mit HAL2-Flashadapter und CAN-Update, siehe
../bootloader/README.md, CAN_UPDATE_PROTOCOL.md und FLASHING.md. Die App meldet
61184/126720 in ihrer PGN-Liste (`identity.proprietary`). Noch nicht auf Hardware getestet.

## Validierung

- Vier Firmware-Hosttests bestanden (MSVC /W4 /WX), darunter echte 126208-Fast-Packets
  durch den Parser bis zum Controller, gesperrtes ON, 0 %, lokale Statussynchronisation,
  Reset ohne Einschalten, Konfiguration, ungültige Hersteller/Version/Ziele/Kanäle,
  sowie Reclaim ohne Verlust noch ungespeicherter Einstellungen.
- Vier Bibliothek-/Cerbo-Tests bestanden, einschließlich neuer D-Bus-Resetprüfungen:
  unbekanntes Gerät abweisen, ausstehende Bestätigung, falsches Token/Broadcast
  ignorieren, bestätigtes Ergebnis und Timeout.
- ARM GCC 14.3.1 Build erfolgreich: text 40808, data 96, bss 44096 Byte.
- Keine Hardwareausführung, kein Flashen. Hosttests prüfen nicht HAL/IRQ-Timing,
  Schedulerverhalten, echte Bus-off-Erholung oder die GX-Oberfläche.
