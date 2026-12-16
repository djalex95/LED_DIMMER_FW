# CAN-Firmware-Update – Protokoll Schema 2

> Rev. 0.6.1 verwendet LDIM-Produkt 0x4C440061 und mindestens Bootloader 1.3.0. Schema 2 INFO meldet in Byte 7 (Bits 7–2) den Wert 1 für diese Revision, 0 für ältere Geräte. BLE GET_INFO meldet zusätzlich Capability-Bit 6. Vor dem Löschen die Revision prüfen.

Stand 2026-12-13, Bootloader 1.2.0 (1.1.0: nur CAN). Entscheidung Alex 05.12.: eigene adressierte
Proprietary-PGNs statt ISO-TP. Implementiert in `bootloader/src/boot_proto.c` (Gerät),
`app/src/can_bridge.c` (INFO/ENTER in der App) und `bootloader/tools/can_update.py`
(PC/Cerbo). Gemeinsame Konstanten: `bootloader/include/boot_shared.h`.

Projektspezifische Erweiterung, kein NMEA-Standard. Hersteller 2042 ist ein
Entwicklungswert (siehe CAN_INTEGRATION.md). Nur Prüfsumme, keine Signatur
(Anforderung: Schutz gegen Beschädigung, nicht gegen Angreifer).

## Nachrichten

Alle Anfragen sind an die aktuelle Geräteadresse gerichtet (nie Broadcast), Quelle
0..251. Alle Zahlen little endian. Gemeinsamer Kopf:

| Byte | Inhalt |
|---|---|
| 0..1 | Hersteller (11 Bit) \| 3<<11 \| Industry<<13 – wie Schema 1 |
| 2 | Schema = 2 |
| 3 | Operation; Antwort = Operation \| 0x80 |
| 4 | Token (INFO) bzw. Session-ID 1..255 (Update) |

| Op | Anfrage | PGN | Bytes ab 5 |
|---|---|---|---|
| 1 INFO | App + Bootloader | 61184 (8 B) | FF FF FF |
| 2 ENTER | App (Bootloader: OK) | 61184 (8 B) | 'U' 'P' 'D' |
| 3 BEGIN | Bootloader | 126720 (54 B) | FF, 48-Byte-Imageheader |
| 4 DATA | Bootloader | 126720 (14+n B) | n (1..128), Offset u32, CRC32 der n Bytes u32, Daten |
| 5 FINISH | Bootloader | 61184 (8 B) | FF FF FF |
| 6 ABORT | Bootloader | 61184 (8 B) | FF FF FF |
| 7 BOOT | Bootloader | 61184 (8 B) | 'R' 'U' 'N' |

Antwort auf INFO (126720, 26 Byte): 5 Resultat, 6 Modus, 7 Flags (Bit0 gültiges Image,
Bit1 ECC-Fehler gesehen), 8..11 Bootversion, 12..15 App-Version (FFFFFFFF/0 = keine),
16..19 App-Länge, 20..23 nächster erwarteter Offset (FFFFFFFF ohne Session),
24..25 maximale Blockgröße (128).

Alle anderen Antworten (61184, 8 Byte): 5 Resultat, 6..7 nächster erwarteter Offset
in 16-Byte-Einheiten (aufgerundet); bei ENTER/BOOT 6 = Modus, 7 = FF.

Resultate: 0 OK, 1 INVALID, 2 BUSY, 3 SEQUENCE, 4 CRC, 5 IO_ERROR, 6 NOT_ACTIVE,
7 NOT_SUPPORTED, 8 NO_IMAGE. Modi: 0 APP, 1 Bootloader ohne gültiges Image,
2 Bootloader mit gültigem Image (Standby), 3 Übertragung läuft, 4 Image übernommen.

## Ablauf und Regeln

1. INFO an die App. ENTER → App antwortet OK, schreibt `LDUP` in TAMP-BKP0R/1R und
   macht einen Reset (spätestens 200 ms nach der Antwort). Nur ein Image im Bootslot
   hinter einem Bootloader mit Infoblock (0x0800FFE0) nimmt ENTER an, sonst NOT_SUPPORTED.
2. Bootloader beansprucht dieselbe NAME (UID-Hash) mit Wunschadresse 40. Der Sender
   findet das Gerät über den Address Claim derselben NAME wieder.
3. BEGIN prüft den Header vollständig, löscht dann zuerst die Manifestseite und danach
   nur die benötigten App-Seiten; die Antwort kommt nach dem Löschen (bis ~1 s).
   Ab hier ist das alte Image ungültig.
4. DATA streng sequenziell, Stop-and-Wait (ein Block unterwegs). Wiederholter, bereits
   geschriebener Block → nur Vergleich, OK (verlorenes ACK). Lücke → SEQUENCE mit dem
   erwarteten Offset. CRC-Fehler → Flash unverändert, Block wiederholen.
5. FINISH prüft die gesamte Payload-CRC und die Vektoren, schreibt Header und zuletzt die
   Commit-Einheit. Wiederholtes FINISH derselben Session nach Erfolg → OK.
6. BOOT → Antwort, Reset (kein direkter Sprung aus laufender HAL/CAN), App startet.

- Eine Session gehört einer Quelladresse; andere Sender erhalten BUSY.
- 10 s ohne Anfrage des Eigentümers → Session verfällt, Gerät bleibt im Bootloader.
- Bootloader mit gültigem Image startet die App nach 30 s ohne jede Schema-2-Anfrage
  neu (ENTER ohne folgendes Update, BTN4-Recovery). INFO-Abfragen halten ihn wach.
  Ohne gültiges Image wartet er unbegrenzt.
- Flash-ECC-Doppelfehler (z. B. nach Stromausfall beim Programmieren) → NMI, Marker
  `LECC` in TAMP, Reset; das Image wird dann bis zum nächsten BEGIN nicht mehr gelesen.

## Transport über BLE (ab Bootloader 1.2.0)

Dieselben Schema-2-Nachrichten laufen unverändert über BLE, verpackt im App-Protokoll-Befehl
`UPDATE` (0x30): `30 seq` + Schema-2-Nachricht, Antwort `B0 seq status` + Schema-2-Antwort
(Details `BLE_APP_PROTOCOL.md`, Abschnitt 4.12). Der Bootloader schaltet im Update-Modus das
Proteus-Modul ein und hört gleichzeitig auf CAN und BLE. BLE-Anfragen tragen intern die
Quelladresse 0xFD (`BOOT_BLE_SOURCE`), damit gilt dieselbe Session-Regel: Wer zuerst BEGIN
schickt, besitzt die Session, der andere Weg bekommt BUSY. Bei ENTER und BOOT bricht die
BLE-Verbindung ab (Neustart), das Werkzeug verbindet sich neu. Mindest-MTU 148
(128-Byte-Blöcke). Werkzeug: `bootloader/tools/ble_update.py` (bleak).

## Buslast und Dauer

Ein 128-Byte-Block sind 142 Byte Fast Packet = 21 Frames (~11 ms bei 250 kbit/s).
Der Sender wartet auf jede Antwort und pausiert danach `--gap-ms` (Standard 10 ms),
damit bleibt die Buslast etwa bei 50 %. Aktuelle App (~44 KiB): ca. 10–15 s.

## Werkzeug

```powershell
py -m pip install python-can          # einmalig; PEAK-Treiber (PCAN-Basic) muss installiert sein
py bootloader\tools\can_update.py info
py bootloader\tools\can_update.py flash build-app-slot\LED_Dimmer.ldimg
py bootloader\tools\can_update.py --address 40 abort
```

Cerbo (Venus OS, ohne python-can): `python3 can_update.py --interface socketcan-raw --channel can0 info`.
Bei mehreren Dimmern `--address` angeben. Abbruch mit Strg+C sendet ABORT.

## Tests

- `bootloader/tests/test_proto.c`: Zustandsmaschine, Konkurrenz, Timeouts, ECC-Marker,
  1.424 Stromausfall-Szenarien über den kompletten Protokollablauf.
- `tests/test_can_bridge.c`: INFO/ENTER in der App, Ablehnung ohne Bootloader.
- `bootloader/tests/test_can_update.py` + `sim_device.c` (nur Linux/macOS): echtes
  Python-Werkzeug gegen simuliertes Gerät mit `n2k.c` + `boot_proto.c`, inkl. ENTER aus
  der App, leerem Gerät und Frameverlust.
- Nicht geprüft: echte Flashzeiten, ECC-NMI-Verhalten, FDCAN-RX-FIFO-Überlauf durch
  Fremdverkehr während des Löschens, PCAN-Treiber, Cerbo. Das ist M0/M4 auf Hardware.
