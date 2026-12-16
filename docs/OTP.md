# Campertronic C5 · OTP v1

Für STM32C552. LevelSense auf STM32G0 behält sein eigenes Format.
2001 bezeichnet den LED-Dimmer, 2002 ist für die Relaiskarte reserviert.
Die ersten 256 Byte ab 0x08FFE000 enthalten acht fortlaufende, einmalig
beschreibbare Datensätze zu je 32 Byte. Alle Zahlen sind Little Endian.

| Offset | Inhalt |
|---|---|
| 0 | ASCII CTP1 |
| 4 | Format 1, ein Byte |
| 5 | Slotindex 0 bis 7, ein Byte |
| 6 | Boardcode u16 |
| 8 | HW u32, Major << 16, Minor << 8, Patch. 0.5 = 0x500, 0.6.1 = 0x601, 0.21 = 0x1500 |
| 12 | u32 Tage seit 01.01.2000, bis 31.12.2099. Bei Nachrüstung Datum der Kennzeichnung |
| 16 | Altbestand Werks-PIN u32, ab Station 1.8.0 immer FFFFFFFF |
| 20 | CRC32 der zwölf UID-Bytes in Speicherreihenfolge |
| 24 | Reserviert u32 = 0 |
| 28 | CRC32 der Bytes 0 bis 27, wie zlib.crc32 |

Nur FF bedeutet leer. Die letzte gültige Revision zählt. Lücken, Teilwrites,
falscher Boardcode, UID- oder Prüfsummenfehler sperren das Gerät.
Die CRC schützt vor Verwechslung und Datenfehlern. SWD kann die PIN auslesen.
Ein Flash-Update ändert die Kennung nicht. Bestehende BLE-Einstellungen
haben Vorrang. Nur ohne gespeicherten BLE-Datensatz gilt die Werks-PIN,
sonst bleibt bei fehlender Werks-PIN der bisherige Standard 123456.

Zur PIN und zum ersten Vollupdate siehe [PIN.md](PIN.md).

## Prüfung und Nachrüstung

1. Last abklemmen, Aufdruck prüfen und passende vollständige Firmware inklusive Bootloader verwenden.
2. Im Produktionstool Start prüfen. Neue Builds melden die beim Start geprüfte
   HW-Revision aus dem RAM. Ein leeres OTP bleibt zulässig.
3. Nur bei gewollter dauerhafter Zuordnung im Adminmodus OTP einrichten.
   Die Eingabe muss Seriennummer, Boardcode und die abgelesene Revision enthalten.
   Eine optionale PIN zweimal eingeben und separat sicher verwahren.
4. OTP zurücklesen und Start erneut prüfen. Bei Abbruch niemals blind wiederholen.
   Eine Korrektur verbraucht einen weiteren Slot, übernimmt das Datum und lässt die PIN im Flash und
   verlangt eine zum neuen Aufdruck passende Firmwarekennung. Ein beschädigter
   Eintrag ist kein freier Slot. Das normale Programmieren bleibt gesperrt,
   wenn das gewählte Profil der OTP-Revision widerspricht.

Vor Serienfreigabe auf einem Testgerät separat prüfen, einschließlich
Spannungswechsel, BLE-Kopplung, Ausgängen, Bootloader und SWD-Rücklesen.
