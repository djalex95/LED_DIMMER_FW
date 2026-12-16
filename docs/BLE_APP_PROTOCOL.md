# BLE-App-Protokoll LED-Dimmer

> Rev. 0.6.1 verwendet LDIM-Produkt 0x4C440061 und mindestens Bootloader 1.3.0. Schema 2 INFO meldet in Byte 7 (Bits 7–2) den Wert 1 für diese Revision, 0 für ältere Geräte. BLE GET_INFO meldet zusätzlich Capability-Bit 6. Vor dem Löschen die Revision prüfen.

Stand 13.12.2026, Protokollversion 1 (noch in Entwicklung, Datensätze können sich bis zur ersten freigegebenen App ändern), App 0.2.0-dev. Dieses Dokument ist die Grundlage für die App-Entwicklung (Flutter mit `flutter_blue_plus`). Es beschreibt die Funkschnittstelle, das Nachrichtenformat, alle Befehle, Status- und Fehlercodes sowie Beispiele.

Umsetzung in der Firmware: `app/src/ble_runtime.c` (Modultreiber), `app/src/ble_proto.c` (Protokoll), `app/src/proteus.c` (UART-Rahmen zum Modul), `bootloader/src/boot_ble.c` (BLE im Bootloader, Update), Hosttests `tests/test_ble_proto.c` und `bootloader/tests/test_ble_update.py`.

| Stufe | Inhalt | Stand |
|---|---|---|
| 1 | Info, Status, Kanäle lesen, Schalten/Dimmen, Fehler quittieren, Live-Ereignisse | umgesetzt |
| 2 | Strommessung (Mittel- und Spitzenwert) und Überstromschutz in der FW, Versorgungsspannungen, Freigabe der Ausgänge (`UNLOCK`) | umgesetzt |
| 3 | Konfiguration: Name, Auslösestrom, Low-Light, Startoption, "Kanal aktiviert", NMEA 2000 (Adresse, Instanzen) | umgesetzt (Op-Codes 0x20–0x25) |
| 4 | Firmware-Update über BLE (`.ldimg`, Bootloader 1.2.0) | umgesetzt (Op-Code 0x30) |
| 5 | Sichere Kopplung mit PIN (Werks-PIN 123456, änderbar), Werksreset in 3 Stufen | umgesetzt (Op-Codes 0x26–0x28) |

---

## 1. Funkschnittstelle

### 1.1 Gerät finden

- **Name:** Im Auslieferzustand `LED-Dimmer-<SN>`, z. B. `LED-Dimmer-3FA9C21B`. Derselbe Name steht im NMEA 2000 als Installation Description 1 (PGN 126998). Er lässt sich ändern (1–24 ASCII-Zeichen, `SET_NAME`), über BLE und über NMEA 2000.
- **Seriennummer (SN):** 8 Hex-Zeichen, CRC-32 (IEEE) über die 96-Bit-Unique-ID des STM32. Sie bleibt fest und steht in `GET_INFO` (Abschnitt 4.1). Zum Wiedererkennen eines Geräts nimmt die App die SN, nicht den Namen und nicht die BLE-Adresse.
- **Filter beim Scannen:** Service-UUID des Datenkanals (unten). Ob das Modul die UUID im Advertising mitsendet, hängt von der Modulkonfiguration ab. Deshalb filtert die App zusätzlich auf das Namenspräfix `LED-Dimmer-` oder zeigt alle Geräte mit dem Service nach dem Verbinden.

### 1.2 GATT (Würth Proteus-IV, transparenter Datenkanal)

| Element | UUID | Eigenschaft | Richtung |
|---|---|---|---|
| Service | `B70C0001-686C-4036-BB28-B797AE6A8D3A` | | |
| RX-Characteristic | `B70C0002-686C-4036-BB28-B797AE6A8D3A` | Write Without Response | App → Dimmer |
| TX-Characteristic | `B70C0003-686C-4036-BB28-B797AE6A8D3A` | Notify | Dimmer → App |

Diese UUIDs hat das Proteus-IV auf dem Prototyp gemeldet (nRF Connect, 13.12.). Sie sind im Modul einstellbar (Einstellungen `RF_SPPServiceUUID` 0x20, `RF_SPPRXUUID` 0x21, `RF_SPPTXUUID` 0x22). Die Firmware ändert sie nicht. Die App nimmt die Werte oben als Konstanten, sucht aber beim Verbinden nach Eigenschaften (Notify bzw. Write Without Response), falls ein Modul mit anderer Konfiguration auftaucht.

Die RX-Characteristic kann **nur Write Without Response**. Ein Schreiben mit Response schlägt fehl. Nicht schneller als etwa alle 20 ms senden, besser: auf die Antwort warten, dann die nächste Anfrage.

**Kopplung (ab Stufe 5):** Werkszustand RF_SecFlags 5 = statischer Passkey, Mindeststufe L4 (LE Secure Connections mit Authentifizierung). Werks-PIN `123456`. Vor dem ersten Notify bzw. Schreiben verlangt das Modul die Kopplung; das Betriebssystem fragt dabei nach der 6-stelligen PIN (Android/iOS: Systemdialog; die App muss nichts senden). Ohne Kopplung kommt der GATT-Fehler "Insufficient Authentication". Die PIN ist mit `SET_PIN` (0x26) änderbar und wird im EEPROM gespeichert; eine neue PIN löscht alle Kopplungen im Modul, Handys müssen sie dann auch auf ihrer Seite entfernen ("Gerät vergessen") und neu koppeln. Für die Entwicklung lässt sich die Kopplung per Debug-UART abschalten (`ble secflags 0`, gespeichert); `GET_INFO` meldet dann die Fähigkeit `PIN` nicht. Unter Windows schlug das Koppeln mit SecFlags 1 fehl (Status 9); mit PIN klappt es (HW-Test 13.12.2026). Das PC-Werkzeug `ble_update.py` koppelt unter Windows selbst und gibt die PIN ein (`--pin`, Standard 123456, `--no-pair` schaltet das ab), erneuert eine veraltete Windows-Kopplung automatisch (nach Werksreset, `ble unbond` oder PIN-Änderung) und verbindet ein gekoppeltes Gerät direkt über die Adresse, weil Windows es nach einem Neustart selbst verbindet und das Modul dann kein Advertising sendet. BLE-Update mit Kopplung: 78.536 Byte in 57,5 s. Einzelheiten in FLASHING.md Abschnitt 5.

**Kein Header-Byte:** Das Proteus-IV reicht die GATT-Daten unverändert durch. Die App schreibt die Nachricht (Op, Seq, Argumente) direkt auf RX und bekommt auf TX direkt die Antwort bzw. das Ereignis. Am Prototyp am 13.12. geprüft: `01 01 01` ergab `81 01 06` (das erste `01` wurde als Op gelesen, das dritte als Argument, daher `BAD_LENGTH`), `01 01` ist der richtige `GET_INFO`.

### 1.3 Verbindungsablauf

1. Verbinden.
2. **MTU anfragen: 247** (Android: `requestMtu(247)`; iOS handelt die MTU selbst aus, meist 185 oder mehr).
3. Notify auf der TX-Characteristic einschalten. Erst danach gilt der Datenkanal als offen, vorher verwirft die Firmware alle Nachrichten.
4. `GET_INFO` und `GET_CHANNELS` lesen, optional `SUBSCRIBE` für Live-Werte.

Nutzlast pro Paket: MTU − 3 (ATT). Ohne MTU-Anfrage (MTU 23) sind das 20 Byte. `GET_INFO`, `GET_STATUS`, `GET_CHANNEL`, `SET_CHANNEL` und alle Ereignisse passen in 20 Byte. `GET_CHANNELS` (55 Byte) braucht eine größere MTU, sonst kommt Status `TOO_LONG`.

Es gibt eine Verbindung zur Zeit. Nach einem Verbindungsabbruch sind Live-Ereignisse wieder aus.

---

## 2. Nachrichtenformat

Eine Nachricht ist genau ein GATT-Paket. Mehrbyte-Werte sind **little endian**.

| Art | Byte 0 | Byte 1 | Byte 2 | ab Byte 3 |
|---|---|---|---|---|
| Anfrage (App → Dimmer) | Op `0x01..0x3F` | Seq | Argumente … | |
| Antwort (Dimmer → App) | Op \| `0x80` | Seq (Echo) | Status | Daten |
| Ereignis (Dimmer → App) | Ereignis `0x40..0x7F` | Zähler | Daten … | |

- **Seq:** frei wählbar (0–255), die Antwort enthält denselben Wert. Die App zählt hoch und ordnet Antworten darüber zu.
- **Zeitüberschreitung:** Die Antwort kommt normalerweise nach weniger als 50 ms. Nach 1 s ohne Antwort darf die App die Anfrage wiederholen. Lesebefehle sind beliebig wiederholbar. `SET_CHANNEL` und `SET_ALL` sind idempotent, weil sie einen Zielzustand setzen und nicht umschalten.
- **Reihenfolge:** Die App wartet vor der nächsten Anfrage auf die Antwort. Eine neue Anfrage, die eintrifft, bevor die vorige Antwort gesendet wurde, ersetzt diese.
- **Ereignisse:** kommen jederzeit, auch zwischen Anfrage und Antwort. Die App unterscheidet sie am Bit 7 (Antwort) bzw. am Bereich `0x40..0x7F`. Der Zähler läuft von 0 (nach dem Öffnen des Datenkanals) bis 255 und beginnt dann wieder bei 0. Eine Lücke heißt, dass ein Ereignis verloren ging. Die App liest dann mit `GET_CHANNELS` neu.
- Nachrichten mit weniger als 2 Byte und Nachrichten mit gesetztem Bit 7 oder im Ereignisbereich ignoriert die Firmware ohne Antwort.

### 2.1 Einheiten

| Größe | Einheit | Bereich |
|---|---|---|
| Helligkeit (Level, LAST, Low-Light) | 0,01 % (`10000` = 100 %) | 100–10000 (1–100 %), 0 = aus bzw. "LAST verwenden" |
| Strom | mA | `0xFFFF` = nicht verfügbar (dann ist auch `CURRENT_VALID` nicht gesetzt) |
| Spannung | mV | `0xFFFF` = nicht gemessen |
| Kanal | 0–3 | 0 = CH1 … 3 = CH4 (Aufdruck auf der Platine) |
| Version | `0x00MMmmpp` | z. B. `0x00000200` = 0.2.0 |

---

## 3. Status- und Fehlercodes

| Code | Name | Bedeutung | Reaktion der App |
|---|---|---|---|
| 0 | `OK` | ausgeführt | |
| 1 | `INVALID` | Argument außerhalb des Bereichs (Kanal, Level, Intervall) | Eingabe prüfen |
| 2 | `LOCKED` | Kanal hat einen gespeicherten Fehler (z. B. Überstrom) | Fehler anzeigen, `RESET_FAULT` anbieten |
| 3 | `NOT_READY` | Ausgang nicht freigegeben (Bring-up-Sperre) oder noch nicht bereit | Hinweis "Kanal gesperrt", `UNLOCK` anbieten |
| 4 | `IO_ERROR` | Hardware hat den Befehl abgelehnt | Fehler anzeigen |
| 5 | `UNKNOWN_OP` | Op-Code unbekannt | Firmware zu alt, `GET_INFO` prüfen |
| 6 | `BAD_LENGTH` | falsche Nachrichtenlänge | Programmierfehler in der App |
| 7 | `BUSY` | Warteschlange voll, Steuerung beschäftigt | nach 100 ms wiederholen |
| 8 | `NOT_SUPPORTED` | Befehl bekannt, in diesem Build nicht verfügbar | ausblenden |
| 9 | `AUTH_REQUIRED` | reserviert: PIN/Pairing nötig | |
| 10 | `STORAGE_ERROR` | reserviert (Speichern läuft verzögert im Hintergrund, Fehler zeigt `GET_STATUS`) | |
| 11 | `DISABLED` | Kanal per Konfiguration deaktiviert, Einschalten nicht möglich (`SET_CHANNEL`/`SET_ALL`) | Kanal mit `SET_CONFIG` aktivieren |
| 12 | `TOO_LONG` | Antwort passt nicht in die ausgehandelte MTU | MTU 247 anfragen |

Die Codes 0–4 entsprechen `dimmer_result` der Firmware und dem Ergebnisbyte der CAN-Befehle (PGN 61184, `docs/CAN_INTEGRATION.md`).

---

## 4. Befehle

Übersicht:

| Op | Name | Argumente | Antwortdaten |
|---|---|---|---|
| `0x01` | `GET_INFO` | – | 16 Byte Info |
| `0x02` | `GET_STATUS` | – | Statusdatensatz (12 Byte) |
| `0x03` | `GET_CHANNEL` | Kanal (u8) | Kanaldatensatz (13 Byte) |
| `0x04` | `GET_CHANNELS` | – | 4 × Kanaldatensatz (52 Byte) |
| `0x05` | `SUBSCRIBE` | Intervall ms (u16) | – |
| `0x10` | `SET_CHANNEL` | Kanal (u8), ein (u8), Level (u16) | Kanaldatensatz nach Ausführung |
| `0x11` | `SET_ALL` | ein (u8), Level (u16) | Maske fehlgeschlagener Kanäle (u8) |
| `0x12` | `RESET_FAULT` | Kanal (u8) | – |
| `0x13` | `UNLOCK` | Kanal (u8) | – |
| `0x20` | `GET_CONFIG` | Kanal (u8) | Konfigurationsdatensatz (6 Byte) |
| `0x21` | `SET_CONFIG` | Konfigurationsdatensatz (6 Byte) | Konfigurationsdatensatz nach Ausführung |
| `0x22` | `GET_NAME` | – | Name (1–24 Byte ASCII, ohne Endezeichen) |
| `0x23` | `SET_NAME` | Name (1–24 Byte ASCII) | – |
| `0x24` | `GET_N2K` | – | NMEA-2000-Datensatz (19 Byte) |
| `0x25` | `SET_N2K` | Adresse (u8), Geräteinstanz (u8), Systeminstanz (u8) | – |
| `0x26` | `SET_PIN` | PIN (6 Byte ASCII-Ziffern) | – |
| `0x27` | `FACTORY_RESET` | Stufe (u8, 1–3), `"RST"` (3 Byte) | – (Gerät startet neu) |
| `0x28` | `GET_SECURITY` | – | SecFlags (u8), Kopplungen (u8), Flags (u8) |
| `0x29` | `GET_PWM` | – | PWM-Frequenz in Hz (u16) |
| `0x2A` | `SET_PWM` | PWM-Frequenz in Hz (u16, 200–2000), nicht gespeichert | – |
| `0x2B` | `GET_HW_TRIP` | – | Hardware-Auslösestrom in mA (u16), berechnet |
| `0x2C` | `SET_HW_TRIP` | – | immer `NOT_SUPPORTED` (nur noch Anzeige) |
| `0x2D` | `GET_START` | – | Startverhalten (u8: 0 LAST, 1 alle aus) |
| `0x2E` | `SET_START` | Startverhalten (u8: 0 LAST, 1 alle aus) | – |
| `0x30` | `UPDATE` | Schema-2-Anfrage des CAN-Updates (8 Byte Steuerung oder 14+n Byte Daten) | Schema-2-Antwort (8 oder 26 Byte) |
| `0x31` | `GET_CH_NAME` | Kanal (u8) | Kanal (u8), Name (0–10 Byte UTF-8, ohne Endezeichen) |
| `0x32` | `SET_CH_NAME` | Kanal (u8), Name (0–10 Byte, leer = löschen) | – |
| `0x33..0x3F` | frei | | |

### 4.1 `GET_INFO` (0x01)

Anfrage ohne Argumente. Antwortdaten (16 Byte):

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | u8 | Protokollversion (1) |
| 1 | u32 | App-Version `0x00MMmmpp` |
| 5 | u32 | Bootloader-Version, 0 = App läuft ohne Bootloader |
| 9 | u32 | Seriennummer (als 8 Hex-Zeichen anzeigen, z. B. `3FA9C21B`) |
| 13 | u8 | Anzahl Kanäle (4) |
| 14 | u16 | Fähigkeiten (Bits unten) |

| Bit | Fähigkeit |
|---|---|
| 0 | `CURRENT`: Strommessung vorhanden |
| 1 | `BRINGUP_LOCK`: Build mit Bring-up-Sperre, Ausgänge brauchen `UNLOCK` |
| 2 | `CONFIG`: Konfigurationsbefehle 0x20–0x25 vorhanden |
| 3 | `UPDATE`: Firmware-Update über BLE möglich (`UPDATE` 0x30; nur gesetzt, wenn ein Bootloader vorhanden ist) |
| 4 | `PIN`: Verbindung braucht Kopplung mit PIN (RF_SecFlags > 0) |
| 5 | `BOOTLOADER`: Es antwortet der Bootloader, nicht die App (nur `GET_INFO` und `UPDATE` verfügbar) |

Die App blendet Funktionen anhand der Fähigkeiten ein, nicht anhand der Versionsnummer.

### 4.2 `GET_STATUS` (0x02) und Statusdatensatz

Anfrage ohne Argumente. Antwortdaten = Statusdatensatz (12 Byte):

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | u16 | Flags (unten) |
| 2 | u32 | Laufzeit seit Start in s |
| 6 | u16 | Versorgungsspannung VIN1 in mV (`0xFFFF` = noch nicht gemessen) |
| 8 | u16 | Versorgungsspannung VIN2 in mV (`0xFFFF` = noch nicht gemessen) |
| 10 | u8 | Zustand des Einstellungsspeichers: 0 OK, 1 leer, 2 defekt, 3 nicht unterstützt, 4 I/O-Fehler, 5 kein Datensatz, 8 nicht bereit |
| 11 | u8 | NMEA-2000-Adresse (254 = keine) |

| Bit | Flag |
|---|---|
| 0 | `STORAGE_ERROR`: Einstellungsspeicher nicht nutzbar (ERR-LED) |
| 1 | `CAN_ERROR`: CAN-Fehler (ERR-LED) |
| 2 | `N2K_CLAIMED`: NMEA-2000-Adresse belegt |
| 3 | `BRINGUP_LOCK`: Bring-up-Sperre aktiv |
| 4 | `FAULT`: mindestens ein Kanal mit gespeichertem Fehler |

### 4.3 `GET_CHANNEL` (0x03), `GET_CHANNELS` (0x04) und Kanaldatensatz

`GET_CHANNEL`: Argument Kanal (0–3). `GET_CHANNELS`: ohne Argument, liefert die vier Datensätze hintereinander.

Kanaldatensatz (13 Byte):

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | u8 | Kanal 0–3 |
| 1 | u8 | Flags (unten) |
| 2 | u16 | angesteuerte Helligkeit (0 = aus) |
| 4 | u16 | LAST: letzte Helligkeit, auch im ausgeschalteten Zustand |
| 6 | u16 | Low-Light-Wert (langer Tastendruck aus AUS) |
| 8 | u8 | Fehlerbits (unten), 0 = kein Fehler |
| 9 | u16 | Laststrom, Mittelwert in mA (echter Mittelwert über eine PWM-Periode), `0xFFFF` = nicht verfügbar |
| 11 | u16 | Laststrom, Spitzenwert in mA (Strom bei leitendem MOSFET), `0xFFFF` = nicht verfügbar |

| Bit | Flag |
|---|---|
| 0 | `ON`: eingeschaltet |
| 1 | reserviert 0 (früher Startoption MAX) |
| 2 | `RESTORE_PENDING`: gespeicherter EIN-Zustand nach dem Start noch nicht angewendet |
| 3 | `RELEASED`: Ausgang freigegeben (Bring-up-Sperre aufgehoben) |
| 4 | `ENABLED`: Kanal per Konfiguration aktiviert (`SET_CONFIG`) |
| 5 | `CURRENT_VALID`: Stromwert ist ein Messwert |

| Fehlerbit | Bedeutung |
|---|---|
| 0 (0x01) | Überstrom |
| 1 (0x02) | Treiberfehler (BTS7020 meldet Fehler, IS-Sättigung) |
| 2 (0x04) | Ausgang ließ sich nicht schalten |

Angesteuerte Helligkeit und LAST unterscheiden sich nach einem Start mit Option MAX (100 % angesteuert, LAST bleibt erhalten) und während ein Kanal aus ist.

**Strommessung** Die Firmware integriert die ADC-Proben einer vollständigen PWM-Periode anhand ihrer TIM8-Zeitstempel. Sie verwirft Lücken über 65 µs sowie Blöcke mit weniger als acht Proben oder ohne verwertbare Probe im aktiven Puls. Ein ausgeschalteter Kanal meldet 0 mA. Nach jedem Einschalten bleibt der Strom bis zur ersten gültigen Messung unbekannt. Das Höchstalter beträgt 400 ms. Die Messung muss auf Rev. 0.5 noch gegen ein Referenzgerät geprüft werden, insbesondere wegen der Rückwirkung von DEN auf die Lastspannung.

**Überstromschutz** Nach der Ausblendzeit von 30 ms führen zwei aufeinanderfolgende Spitzen über der Kanalgrenze oder eine IS-Sättigung zur Abschaltung. Ein fehlgeschlagener ADC-Burst löst nach der Ausblendzeit einen Treiberfehler aus. Auf Rev. 0.5 bleibt der Kanal bei einer fehlenden Pulsprobe eingeschaltet. Der Strom gilt als unbekannt (0xFFFF). Ohne verwertbare Pulsprobe kann die Software die eingestellte Stromgrenze nicht prüfen. Vor der Auslösung eingereihte EIN- und Reset-Befehle werden verworfen.

### 4.4 `SUBSCRIBE` (0x05)

Argument: Intervall in ms (u16). `0` = keine periodischen Ereignisse, sonst 200–10000. Bei einem Wert ungleich 0 schickt die Firmware sofort und danach in jedem Intervall `EVT_CHANNEL` für alle vier Kanäle (mit aktuellem Strom). Änderungsereignisse kommen unabhängig davon immer. Nach einem Verbindungsabbruch ist das Intervall wieder 0.

Empfehlung: 1000 ms, solange eine Seite mit Stromwerten sichtbar ist, sonst 0.

### 4.5 `SET_CHANNEL` (0x10)

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | u8 | Kanal 0–3 |
| 1 | u8 | 0 = aus, 1 = ein |
| 2 | u16 | Level 100–10000, oder 0 |

- **ein + Level:** einschalten bzw. dimmen auf Level. Das Level wird zum neuen LAST.
- **ein + 0:** einschalten mit LAST.
- **aus:** ausschalten, das Level wird ignoriert, LAST bleibt erhalten.

Antwort: Status und der Kanaldatensatz **nach** der Ausführung (auch bei Fehlern, damit die App den echten Zustand anzeigt). Bei ungültigem Kanal oder Ein-Wert gibt es nur den Status. Typische Fehler: `LOCKED` (Fehler gespeichert), `NOT_READY` (Kanal gesperrt), `INVALID` (Level außerhalb 1–100 %).

Für einen Schieberegler schickt die App höchstens alle 100 ms einen Wert und beim Loslassen den Endwert. Die Firmware speichert LAST 10 s nach der letzten Änderung im EEPROM.

### 4.6 `SET_ALL` (0x11)

Argumente: ein (u8), Level (u16), wirkt wie `SET_CHANNEL` auf alle vier Kanäle. Antwort: Status des ersten fehlgeschlagenen Kanals (oder `OK`) und ein Byte mit der Maske der fehlgeschlagenen Kanäle (Bit 0 = CH1). Die neuen Zustände kommen als `EVT_CHANNEL`.

### 4.7 `RESET_FAULT` (0x12)

Argument: Kanal. Löscht gespeicherte Fehler. Geht nur, wenn der Kanal aus ist (sonst `INVALID`). Ein Fehler schaltet den Kanal immer aus, daher ist das nach einem Auslösen erfüllt. Quittieren schaltet nie ein.

Ein ausgelöster Kanal wird wie ein Sicherungsautomat in zwei Schritten wieder eingeschaltet (Entscheidung Alex 14.12.2026): Der erste Einschaltbefehl (Taster, BLE, CAN 127500/127502, Cerbo, Debug-UART `ch`) löscht nur den Fehler, der Kanal bleibt aus und die Antwort ist `LOCKED`. Erst der nächste Einschaltbefehl schaltet ein. Löst der Kanal wieder aus, beginnt es von vorn.

### 4.8 `UNLOCK` (0x13)

Argument: Kanal. Gibt den Ausgang des Kanals bis zum nächsten Neustart frei (Bring-up-Sperre, Fähigkeit `BRINGUP_LOCK`). Die Strommessung und der Überstromschutz sind immer aktiv. Ein gespeicherter Fehler bleibt bestehen, dafür gibt es `RESET_FAULT`. Ohne Bring-up-Sperre sind alle Kanäle schon frei, `UNLOCK` antwortet dann einfach `OK`. Der Debug-UART-Befehl `unlock <n> [mA]` macht dasselbe (und setzt optional einen Auslösestrom bis zum Neustart).

Die Sperre ist eine Bauoption (CMake `DIMMER_BRINGUP_LOCK`, für die Prototypen an). Die App zeigt bei gesetzter Fähigkeit `BRINGUP_LOCK` an gesperrten Kanälen (Flag `RELEASED` fehlt) einen Knopf "Freigeben".

### 4.9 `GET_CONFIG` (0x20) und `SET_CONFIG` (0x21)

Konfigurationsdatensatz (6 Byte):

| Offset | Feld | Typ | Bedeutung |
|---|---|---|---|
| 0 | Kanal | u8 | 0–3 |
| 1 | Flags | u8 | Bit 0 `ENABLED` (Kanal aktiviert), Bit 1 reserviert 0 (früher `BOOT_MAX`, jetzt `INVALID`), Bit 2 `LINEAR` (lineare Dimmkurve statt CIE 1931), Bit 3 `ON_OFF` (nur Ein/Aus, kein Dimmen), andere Bits 0 |
| 2 | Low-Light | u16 | Level für langen Tastendruck aus AUS, 100–10000 (1–100 %), Werkswert 500 |
| 4 | Auslösestrom | u16 | mA, 500–5000 in 100-mA-Schritten, Werkswert 5000 |

`GET_CONFIG` liest den Datensatz eines Kanals. `SET_CONFIG` schreibt alle Felder eines Kanals auf einmal. Die App liest also zuerst, ändert ein Feld und schreibt den ganzen Datensatz zurück. Ungültige Werte (Kanal, unbekanntes Flag-Bit, Low-Light oder Auslösestrom außerhalb des Bereichs oder nicht in 100-mA-Schritten) ergeben `INVALID` und ändern nichts. Die Antwort enthält den Datensatz nach der Ausführung.

- **Kanal deaktivieren** schaltet den Kanal sofort aus (LAST bleibt erhalten). Ein deaktivierter Kanal lässt sich weder per App, CAN noch Taster einschalten, `SET_CHANNEL` antwortet `DISABLED`. Gedacht für unbelegte Ausgänge.
- **Dimmkurve:** Schaltwerte, LAST, Rampen und Low-Light sind Helligkeitswerte und verwenden die gewählte Kennlinie. Werkseinstellung ist die CIE-1931-Kurve: 1 % ergibt 0,11 % Tastgrad, 5 % 0,55 %, 50 % 18,4 %, 100 % 100 %. Mit `LINEAR` ist der Tastgrad gleich dem Level. Die Kurve gilt sofort, auch für einen eingeschalteten Kanal.
- **Kanalfunktion:** Ohne `ON_OFF` dimmt der Kanal mit der gewählten Kurve. Mit `ON_OFF` kennt er nur Aus und 100 %: Jeder Einschaltbefehl gibt 100 % aus, egal welcher Level gesendet wird (der Kanaldatensatz zeigt dann Level 100 %). Jeder Tastendruck schaltet sofort um; Doppelklick und langes Drücken machen dasselbe, kein Low-Light, kein Dimmen. LAST bleibt gespeichert und gilt wieder, sobald `ON_OFF` gelöscht wird, ein eingeschalteter Kanal folgt sofort. Am NMEA 2000 meldet sich der Kanal dann als nicht dimmbar (der Cerbo zeigt einen Schalter). `LINEAR` bleibt im Ein/Aus-Betrieb gespeichert, wirkt aber nicht.
- **Auslösestrom** gilt sofort, der Hardware-Auslösestrom folgt ihm (4.9b). Ein per Debug-UART `unlock <n> <mA>` gesetzter vorübergehender Wert wird damit überschrieben.
- **Speichern:** Aktiviert, Dimmkurve, Funktion, Auslösestrom, Startverhalten und Kanalnamen werden 2 s nach der letzten Änderung im EEPROM gespeichert (Schlüssel 3), Low-Light mit den übrigen Dimmerwerten nach 10 s. Ein Speicherfehler setzt `STORAGE_ERROR` im Statusdatensatz.

### 4.9a `GET_PWM` (0x29) und `SET_PWM` (0x2A)

PWM-Frequenz aller vier Kanäle (ein Timer) in Hz, 200–2000, Werkswert 1000. Andere Werte: `INVALID`. Die neue Frequenz gilt ab der nächsten PWM-Periode ohne Sprung, eingeschaltete Kanäle behalten ihre Helligkeit. Sie wird nicht gespeichert: Nach jedem Start gilt wieder 1 kHz (Entscheidung Alex 14.12.2026, Platz im EEPROM). Unter 200 Hz würde die Strommessung die Einschaltphase verpassen können (Entscheidung Alex 13.12.2026). Auflösung: 144 MHz / Frequenz Stufen, höchstens 65.536 (1 kHz: 48.000, 2 kHz: 36.000). Höhere Frequenz bedeutet mehr Schaltverluste, niedrigere kann bei Kameras flimmern.

### 4.9b `GET_HW_TRIP` (0x2B) und `SET_HW_TRIP` (0x2C)

Hardware-Auslösestrom aller Kanäle in mA. Die Firmware berechnet ihn: höchster Auslösestrom der vier Kanäle + 1 A, begrenzt auf 2500–9500 (Werk: 5000 + 1000 = 6000). Ab Rev 0.6 setzt sie damit über den DAC die gemeinsame Abschaltschwelle der INA301, Rev 0.5 zeigt ihn nur an. Er wird nicht gespeichert und lässt sich nicht setzen: `SET_HW_TRIP` antwortet `NOT_SUPPORTED`. Mit maximal 5 A pro Kanal ergibt sich höchstens 6 A für die Anzeige.

### 4.9c `GET_START` (0x2D) und `SET_START` (0x2E)

Startverhalten aller Kanäle nach dem Einschalten der Versorgung: 0 = LAST (Werk, zuvor eingeschaltete Kanäle gehen mit ihrer letzten Helligkeit wieder an), 1 = alle bleiben aus. Andere Werte: `INVALID`. Gespeichert wird 2 s nach der Änderung (Schlüssel 3).

### 4.9d `GET_CH_NAME` (0x31) und `SET_CH_NAME` (0x32)

Name eines Kanals, 0–10 Byte UTF-8 (Umlaute zählen 2 Byte), keine Steuerzeichen (unter 0x20, 0x7F), leer = kein Name. Zu lang: `BAD_LENGTH`, ungültiger Kanal oder Steuerzeichen: `INVALID`. Gespeichert wird 2 s nach der Änderung (Schlüssel 3). Derselbe Name ist über CAN (Op 8/9) und am Cerbo (Kanalname) sichtbar. Werksreset Stufe A und B löscht die Namen.

### 4.10 `GET_NAME` (0x22) und `SET_NAME` (0x23)

Der Gerätename ist für BLE und NMEA 2000 derselbe (NMEA: Installation Description 1, PGN 126998). Werkszustand `LED-Dimmer-<SN>`. Erlaubt sind 1–24 druckbare ASCII-Zeichen (0x20–0x7E), nicht mit Leerzeichen am Anfang oder Ende. Sonst `INVALID`, mehr als 24 Zeichen oder leer `BAD_LENGTH`. `GET_NAME` braucht bei langen Namen mehr als 20 Byte Nutzlast (MTU anfragen), sonst `TOO_LONG`.

Nach `SET_NAME` gilt der Name sofort im NMEA 2000 und wird dort nach 10 s gespeichert. Das BLE-Modul übernimmt ihn erst, wenn keine Verbindung besteht: Nach dem Trennen schreibt die FW den Namen ins Modul, das Modul startet neu (etwa 1 s) und wirbt dann mit dem neuen Namen. Die App sollte nach `SET_NAME` den Namen aus der Antwort von `GET_NAME` anzeigen und darauf hinweisen, dass er in der Geräteliste erst nach dem Trennen erscheint. Ein über NMEA 2000 gesetzter Name kommt auf demselben Weg ins Modul. Ist der NMEA-Name länger als 24 Zeichen, zeigt BLE die ersten 24.

### 4.11 `GET_N2K` (0x24) und `SET_N2K` (0x25)

NMEA-2000-Datensatz (19 Byte):

| Offset | Feld | Typ | Bedeutung |
|---|---|---|---|
| 0 | Adresse | u8 | belegte Quelladresse, 254 = keine |
| 1 | Bevorzugte Adresse | u8 | gespeicherte Adresse, mit der der Dimmer den Address Claim beginnt |
| 2 | Geräteinstanz | u8 | NAME Device Instance, 0–255 |
| 3 | Systeminstanz | u8 | NAME System Instance, 0–15 |
| 4 | Zustand | u8 | 0 Claim läuft, 1 Claim wartet, 2 bereit, 3 keine Adresse frei, 4 NAME doppelt |
| 5 | NAME | u64 | 64-Bit-NAME |
| 13 | Hersteller | u16 | Herstellercode |
| 15 | Unique Number | u32 | 21 Bit, aus der Seriennummer |

`SET_N2K` setzt bevorzugte Adresse (0–251), Geräteinstanz und Systeminstanz (0–15), sonst `INVALID`. Eine geänderte Adresse oder Instanz startet den Address Claim neu (die NAME enthält die Instanzen). Im Datensatz steht die neue bevorzugte Adresse erst, wenn der Claim durch ist; der Zustand zeigt den Fortschritt. Gespeichert wird 10 s nach der Änderung. Antwortet die CAN-Seite nicht innerhalb von 100 ms (z. B. CAN-Task gestoppt, Speicher defekt), kommt `NOT_READY`, bei einer noch laufenden Anfrage `BUSY`.

### 4.12 `SET_PIN` (0x26), `GET_SECURITY` (0x28)

`SET_PIN`: genau 6 ASCII-Ziffern (`'0'`–`'9'`, führende Nullen erlaubt), sonst `INVALID` bzw. `BAD_LENGTH`. Die FW bestätigt erst nach erfolgreichem EEPROM-Schreiben von PIN und Löschauftrag (Schlüssel 4) und schreibt sie ins Modul, sobald keine Verbindung mehr besteht (Modul startet neu, etwa 1 s); danach löscht sie alle Kopplungen. Der Löschauftrag bleibt bis zur Modulbestätigung und Speicherung des Abschlusses erhalten. Die laufende Verbindung bleibt bis zum Trennen bestehen. Ist der Speicher nicht nutzbar, kommt `STORAGE_ERROR` und nichts ändert sich. Die App sollte die PIN zweimal eingeben lassen und den Nutzer danach auffordern, die Kopplung im Handy zu entfernen.

`GET_SECURITY` (3 Byte):

| Offset | Feld | Bedeutung |
|---|---|---|
| 0 | SecFlags | eingestellte Proteus RF_SecFlags: 0 ohne Kopplung (Entwicklung), 5 statischer Passkey (Werk) |
| 1 | Kopplungen | Zahl der im Modul gespeicherten Kopplungen, 255 = unbekannt |
| 2 | Flags | Bit 0: Werks-PIN 123456 aktiv (App sollte zum Ändern auffordern) |

Die PIN selbst ist nicht lesbar.

### 4.13 `FACTORY_RESET` (0x27)

Argumente: Stufe (u8) und die drei Zeichen `RST` als Schutz gegen versehentliches Senden. Die FW antwortet mit `OK`, wartet, bis die Antwort gesendet ist, löscht die Datensätze der Stufe im EEPROM und startet neu (Verbindung bricht ab). Danach gelten die Werkswerte.

| Stufe | Name | Zurückgesetzt | Bleibt erhalten |
|---|---|---|---|
| 1 | A | Kanaleinstellungen (letzte Helligkeit, Ein/Aus, Low-Light, Startoption), Name, NMEA 2000 (Adresse, Instanzen), PIN, SecFlags, Kopplungen | Leistungsparameter: Auslösestrom, "Kanal aktiviert" |
| 2 | B | Name, NMEA 2000, PIN, SecFlags, Kopplungen | Kanaleinstellungen, Leistungsparameter |
| 3 | C | alles | – |

Andere Stufen oder fehlendes `RST`: `INVALID`. Speicher nicht nutzbar: `STORAGE_ERROR`. Die Kopplungen werden beim nächsten Start gelöscht, weil dann kein Sicherheitsdatensatz mehr da ist (Werks-PIN, SecFlags 5). Am Gerät: Taster 1 beim Einschalten gedrückt halten, nach 2 s blinkt die ERR-LED, nach 10 s Werksreset Stufe B (vergessene PIN). Über CAN gibt es keinen Werksreset.

### 4.14 `UPDATE` (0x30): Firmware-Update

Das BLE-Update benutzt dieselbe `.ldimg`-Datei und dieselben Nachrichten wie das CAN-Update (Schema 2, `docs/CAN_UPDATE_PROTOCOL.md`). Die App packt jede Schema-2-Anfrage unverändert hinter `op` und `seq`, die Antwortdaten sind die unveränderte Schema-2-Antwort. Die Statusbyte-Ebene (Abschnitt 3) meldet nur Transportfehler; ob ein Update-Schritt geklappt hat, steht im Schema-2-Resultat (Byte 5 der Antwortdaten).

Anfrage: `30 seq` + Schema-2-Nachricht. Kopf der Schema-2-Nachricht: `FA 9F` (Hersteller 2042, Industry 4), `02` (Schema), Operation, Token/Session-ID. 8 Byte = Steuernachricht (INFO, ENTER, FINISH, ABORT, BOOT), länger = BEGIN (54 Byte) bzw. DATA (14+n Byte, n = 1..128).

| Status | Bedeutung |
|---|---|
| `OK` | Antwortdaten = Schema-2-Antwort (INFO 26 Byte, sonst 8 Byte) |
| `BAD_LENGTH` | weniger als 8 Byte |
| `INVALID` | falscher Hersteller/Schema, oder die Nachricht wurde verworfen |
| `TOO_LONG` | Antwort passt nicht in die aktuelle MTU |
| `NOT_SUPPORTED` | App ohne Bootloader (Fähigkeit `UPDATE` fehlt) |

**Voraussetzung:** Nutzlast mindestens 145 Byte, also **MTU ≥ 148** (DATA mit 128-Byte-Block = 2 + 14 + 128 Byte). Mit der empfohlenen MTU 247 passt das.

**Ablauf:**

1. `GET_INFO`: Fähigkeit `UPDATE` gesetzt? Bit `BOOTLOADER` gesetzt heißt: das Gerät ist schon im Bootloader (z. B. nach einem abgebrochenen Update), weiter bei 3.
2. `ENTER` (`FA 9F 02 02 <tok> 55 50 44`). Die App antwortet mit Resultat OK, startet in den Bootloader neu, **die BLE-Verbindung bricht ab**. Die App wartet ca. 1–2 s und verbindet sich neu (gleicher Name, gleiche SN; bei Android ggf. neu scannen). MTU erneut anfragen und Notify erneut einschalten.
3. `GET_INFO` → Bit `BOOTLOADER` gesetzt, Bootloader-Version 1.2.0 oder neuer.
4. Schema-2 `INFO`, `BEGIN` mit dem 48-Byte-Header aus der `.ldimg` (Antwort nach dem Löschen, bis ca. 1 s), dann `DATA`-Blöcke streng nacheinander (auf jede Antwort warten), `FINISH`, `BOOT`. Nach `BOOT` bricht die Verbindung wieder ab, die neue App meldet sich unter demselben Namen.
5. Neu verbinden, `GET_INFO` → neue App-Version, Bit `BOOTLOADER` aus.

Regeln wie beim CAN-Update: Wiederholen eines Blocks nach verlorener Antwort ist erlaubt, `SEQUENCE` nennt den erwarteten Offset (in 16-Byte-Einheiten), 10 s ohne Anfrage beenden die Session. Der Bootloader hört gleichzeitig auf CAN und BLE: wer zuerst `BEGIN` schickt, besitzt die Session, der andere Weg bekommt Resultat `BUSY`. Ohne gültiges Image bleibt der Bootloader unbegrenzt aktiv, ein abgebrochenes Update lässt sich also jederzeit wiederholen. Mit gültigem Image startet er nach 30 s ohne Anfrage die App.

Im Bootloader beantwortet das Gerät nur `GET_INFO` (16 Byte, App-Version 0 wenn kein gültiges Image, Kanäle 0, Fähigkeiten `UPDATE`+`BOOTLOADER`) und `UPDATE`; alle anderen Befehle → `NOT_SUPPORTED`. Es gibt dort keine Ereignisse.

Referenzumsetzung für PC: `bootloader/tools/ble_update.py` (Python, `bleak`).

---

## 5. Ereignisse

| Ereignis | Daten | Wann |
|---|---|---|
| `0x41` `EVT_CHANNEL` | Kanaldatensatz (13 Byte) | Zustand eines Kanals geändert (ein/aus, Level, LAST, Low-Light, Startoption, Fehler, Freigabe), egal ob durch Taster, CAN, BLE oder Fehler; außerdem periodisch nach `SUBSCRIBE` |
| `0x42` `EVT_STATUS` | Statusdatensatz (12 Byte) | Flags, Speicherzustand oder NMEA-Adresse geändert (nicht Laufzeit und Spannungen) |

Eine Strom- oder Spannungsänderung allein erzeugt kein Ereignis, dafür sind `SUBSCRIBE` bzw. `GET_STATUS` da. Auf ein `SET_CHANNEL` folgt nach der Antwort meist noch ein `EVT_CHANNEL` mit demselben Inhalt. Die App übernimmt einfach den neuesten Datensatz.

---

## 6. Beispiele (GATT-Pakete, Hex)

**Info lesen** (Seq 1):

```
App → RX:  01 01
TX → App:  81 01 00 01 00 02 00 00 00 02 01 00 1B C2 A9 3F 04 0F 00
           |  |  |  |  App 0.2.0   Boot 1.2.0  SN 3FA9C21B  |  Fähigkeiten 0x000F (CURRENT, BRINGUP_LOCK, CONFIG, UPDATE)
           |  |  |  Protokoll 1                             4 Kanäle
           |  |  Status OK
           |  Seq
           Antwort auf 0x01
```

**CH1 auf 50 % einschalten** (Level 5000 = `0x1388`, Seq 2), Kanal freigegeben:

```
App → RX:  10 02 00 01 88 13
TX → App:  90 02 00 00 19 88 13 88 13 F4 01 00 FF FF FF FF
                 |  |  |  Level  LAST   Low-L. |  Mittel Spitze (direkt nach dem Einschalten noch nicht gemessen)
                 |  |  Flags 0x19 = ON | RELEASED | ENABLED
                 |  Kanal 0
                 Status OK
```

Derselbe Befehl bei gesperrtem Kanal: `90 02 03 00 30 00 00 10 27 F4 01 00 00 00 00 00` (Status 3 `NOT_READY`, Kanal bleibt aus, LAST 100 %, 0 mA gültig).

**CH1 freigeben** (Bring-up-Sperre): `13 08 00` → `93 08 00`.

**CH1 aus:** `10 03 00 00 00 00`. **CH1 mit LAST ein:** `10 04 00 01 00 00`.

**Alle aus:** `11 05 00 00 00` → `91 05 00 00`.

**Live-Werte jede Sekunde:** `05 06 E8 03` → `85 06 00`, danach z. B. `41 00 00 39 88 13 88 13 F4 01 00 E8 03 D0 07` (Ereignis, Zähler 0, CH1, Mittel 1000 mA, Spitze 2000 mA bei 50 %).

**Fehler quittieren CH2:** `12 07 01` → `92 07 00`.

**Konfiguration CH4 lesen:** `20 09 03` → `A0 09 00 03 01 F4 01 88 13` (aktiviert, Startoption LAST, Low-Light 5 %, Auslösestrom 5,0 A).

**CH4 deaktivieren:** `21 0A 03 00 F4 01 88 13` → `A1 0A 00 03 00 F4 01 88 13`. Danach ergibt `10 0B 03 01 88 13` den Status `0B` (`DISABLED`).

**Firmware-Update** (Werte aus dem Simulator, App 0.1.0 installiert, Bootloader 1.2.0):

```
Update-Info an die App:   30 0C FA 9F 02 01 07 FF FF FF
                       → B0 0C 00 FA 9F 02 81 07 00 00 01 00 02 01 00 00 01 00 00 B8 0B 00 00 FF FF FF FF 80 00
                                  |  Kopf (Antwort INFO)  |  |  |  Boot 1.2.0  App 0.1.0   Länge 3000  kein Offset  Block 128
                                  Status OK               |  |  Flags (Bit0 gültiges Image)
                                                          |  Modus 0 = App
                                                          Resultat 0 = OK
ENTER:                    30 0D FA 9F 02 02 08 55 50 44
                       → B0 0D 00 FA 9F 02 82 08 00 00 FF      (danach Neustart, Verbindung bricht ab)
Nach dem Neuverbinden:    01 02
                       → 81 02 00 01 00 01 00 00 00 02 01 00 1B C2 A9 3F 00 28 00
                                     App 0.1.0   Boot 1.2.0  SN          0 Kanäle, Fähigkeiten 0x0028 (UPDATE, BOOTLOADER)
```

Danach `BEGIN` (`30 seq FA 9F 02 03 <sid> FF` + 48 Byte Header), `DATA` (`30 seq FA 9F 02 04 <sid> n off32 crc32` + n Byte), `FINISH`, `BOOT` wie in `CAN_UPDATE_PROTOCOL.md`.

**CH1: aktiviert, Auslösestrom 2,5 A:** `21 0C 00 01 F4 01 C4 09` → `A1 0C 00 00 01 F4 01 C4 09`. **Alle Kanäle nach dem Einschalten aus:** `2E 0D 01` → `AE 0D 00`. **CH2 heißt „Salon“:** `32 0E 01 53 61 6C 6F 6E` → `B2 0E 00`.

**Name setzen "Salon":** `23 0D 53 61 6C 6F 6E` → `A3 0D 00`. Lesen: `22 0E` → `A2 0E 00 53 61 6C 6F 6E`.

**NMEA 2000 lesen:** `24 0F` → `A4 0F 00` + 19 Byte. **Adresse 50, Geräteinstanz 1, Systeminstanz 0:** `25 10 32 01 00` → `A5 10 00`.

Zum Testen mit nRF Connect: verbinden, MTU 247 anfragen (Android: Menü "Request MTU"), Notify auf `B70C0003…` einschalten (Symbol mit den drei Pfeilen), dann auf `B70C0002…` (Pfeil nach oben) die Bytes oben als "BYTE ARRAY" mit Write Type "Command" (= Write Without Response) schreiben. Die Antwort erscheint als Value unter `B70C0003…`.

---

## 7. Flutter-Beispiel (`flutter_blue_plus`)

```dart
import 'dart:async';
import 'dart:typed_data';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';

final serviceUuid = Guid('b70c0001-686c-4036-bb28-b797ae6a8d3a');
final rxUuid = Guid('b70c0002-686c-4036-bb28-b797ae6a8d3a'); // App -> Dimmer
final txUuid = Guid('b70c0003-686c-4036-bb28-b797ae6a8d3a'); // Dimmer -> App

class DimmerLink {
  DimmerLink(this.device);
  final BluetoothDevice device;
  late BluetoothCharacteristic _rx, _tx;
  int _seq = 0;
  final _pending = <int, Completer<Uint8List>>{};
  final events = StreamController<Uint8List>.broadcast();

  Future<void> connect() async {
    await device.connect(autoConnect: false);
    await device.requestMtu(247); // Android; on iOS a no-op
    final services = await device.discoverServices();
    final s = services.firstWhere((s) => s.uuid == serviceUuid);
    _rx = s.characteristics.firstWhere((c) => c.uuid == rxUuid);
    _tx = s.characteristics.firstWhere((c) => c.uuid == txUuid);
    _tx.onValueReceived.listen(_onNotify);
    await _tx.setNotifyValue(true); // opens the data channel
  }

  void _onNotify(List<int> packet) {
    final m = Uint8List.fromList(packet); // no header byte, payload = message
    if (m.length < 2) return;
    if (m[0] & 0x80 != 0) {
      _pending.remove(m[1])?.complete(m); // response: op|0x80, seq, status, data
    } else if (m[0] >= 0x40) {
      events.add(m); // event: 0x41 channel, 0x42 status
    }
  }

  /// Sends op + args, returns the response (op|0x80, seq, status, data...).
  Future<Uint8List> request(int op, [List<int> args = const []]) async {
    final seq = _seq = (_seq + 1) & 0xFF;
    final c = Completer<Uint8List>();
    _pending[seq] = c;
    await _rx.write([op, seq, ...args], withoutResponse: true); // RX supports Write Without Response only
    return c.future.timeout(const Duration(seconds: 1), onTimeout: () {
      _pending.remove(seq);
      throw TimeoutException('no response to op 0x${op.toRadixString(16)}');
    });
  }

  /// level in 0.01 % (100..10000), 0 = LAST when switching on.
  Future<int> setChannel(int ch, bool on, int level) async {
    final r = await request(0x10, [ch, on ? 1 : 0, level & 0xFF, level >> 8]);
    return r[2]; // status, 0 = OK; r[3..15] = channel record
  }
}

class ChannelRecord {
  ChannelRecord(Uint8List b, [int o = 0])
      : channel = b[o],
        flags = b[o + 1],
        level = b[o + 2] | b[o + 3] << 8,
        last = b[o + 4] | b[o + 5] << 8,
        lowLight = b[o + 6] | b[o + 7] << 8,
        faults = b[o + 8],
        currentMa = b[o + 9] | b[o + 10] << 8,
        peakMa = b[o + 11] | b[o + 12] << 8;
  final int channel, flags, level, last, lowLight, faults, currentMa, peakMa;
  bool get on => flags & 0x01 != 0;
  bool get released => flags & 0x08 != 0;
  bool get currentValid => flags & 0x20 != 0;
  double get percent => level / 100.0;
}
```

Hinweise für die App:
- Android 12+: Berechtigungen `BLUETOOTH_SCAN` und `BLUETOOTH_CONNECT`, iOS: `NSBluetoothAlwaysUsageDescription`.
- Die RX-Characteristic kann nur Write Without Response (`withoutResponse: true`). Anfragen nacheinander senden (auf die Antwort warten) oder mindestens 20 ms Abstand halten.
- Nach dem Wiederverbinden: `GET_INFO`, `GET_CHANNELS`, ggf. `SUBSCRIBE` erneut.

---

## 8. Geplante Erweiterungen (Platzhalter, noch nicht verbindlich)

**Konfiguration 0x2F:** frei für weitere Einstellungen.

**0x33–0x3F:** frei.

**Status `AUTH_REQUIRED`:** bleibt reserviert; die Kopplung erzwingt das Modul selbst (GATT-Fehler), die FW sieht ungekoppelte Anfragen nicht.
