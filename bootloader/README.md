# Bootloader 1.2.0 – Update über CAN und BLE

Stand 2026-12-05. Getrennt baubarer Bootloader mit realem Flashadapter (ST HAL2 FLASH)
und Firmware-Update über NMEA 2000 und ab 1.2.0 auch über BLE (Proteus IV, `src/boot_ble.c`,
Werkzeug `tools/ble_update.py`; Protokoll: ../docs/CAN_UPDATE_PROTOCOL.md, ../docs/BLE_APP_PROTOCOL.md 4.12).
Host- und ARM-Build-geprüft, **noch nicht auf Hardware ausgeführt** (M0/M4).
BLE-Update folgt mit Roadmap Punkt 3 auf demselben Updatekern.

## Speicheraufteilung

| Bereich | Anfang | Ende exklusiv | Größe |
|---|---|---|---|
| Bootloader, reserviert | 0x08000000 | 0x08010000 | 64 KiB |
| Manifest/Commit, eigene Seite | 0x08010000 | 0x08012000 | 8 KiB |
| Ein Anwendungsslot | 0x08012000 | 0x08080000 | 440 KiB |

Die 64 KiB sind eine Reserve für spätere ST-Flash-/Transportintegration, kein
bereits ausgeschöpfter oder endgültig vermessener Gesamtbootloader. Der Linker
begrenzt das aktuelle Boot-Binary auf diesen Bereich. SRAM bleibt 128 KiB.
Der STM32C552RE besitzt 512 KiB Flash; lokale Device-Header 2.1.0 definieren 8-KiB-
Seiten. Quellen: [ST-Produktseite](https://www.st.com/en/microcontrollers-microprocessors/stm32c552re.html),
[RM0522](https://www.st.com/resource/en/reference_manual/rm0522-stm32c5-series-armbased-32bit-mcus-stmicroelectronics.pdf).

Anwendung: DIMMER_BOOT_LAYOUT=ON setzt die Vektortabelle auf 0x08012000. OFF bleibt
für den bestehenden Standalone-Debugbuild bei 0x08000000. Diese beiden Images sind
nicht austauschbar. Das Standalone-Image würde den Bootbereich überschreiben.
Der Packer weist ein Image mit falscher Resetadresse zurück. Es wird nichts geflasht.
Die kleine Änderung am benutzermodifizierbaren Cube-Linkerskript muss bei bewusstem
Überschreiben durch Cube erhalten/erneut übernommen werden.

## Imageformat und Versionierung

48-Byte-Header, little endian, danach exakt `length` App-Bytes im .ldimg-Paket:

| Offset | Inhalt |
|---|---|
| 0 | Magic LDIM (4 Bytes) |
| 4 | Formatversion u32 = 1 |
| 8 | Produktkennung u32 = 0x44494D31 |
| 12 | App-Basis u32 = 0x08012000 |
| 16 | App-Version u32; Major<<16, Minor<<8, Patch |
| 20 | Minimale Bootversion u32 |
| 24 | App-Länge u32, 8..450560 Bytes |
| 28 | App-CRC32 u32 |
| 32 | Header-CRC32 über Bytes 0..31 |
| 36..47 | Reserviert, muss 0 sein |

CRC-32/ISO-HDLC: reflected polynomial 0xEDB88320, Init/XorOut 0xFFFFFFFF;
Prüfvektor 123456789 ergibt 0xCBF43926. App-CRC über genau die Originalbytes,
kein Header, kein Flash-Padding. Dies ist die vereinbarte Übertragungsprüfung,
keine Signatur oder Rollback-Sperre. Ältere App-Versionen sind erlaubt.

Im Flash liegt bei Manifest+48 eine eigene 16-Byte-Commit-Einheit:
`4C 44 4F 4B 01 00 00 00 A5 5A C3 3C 96 69 F0 0F`.
Erst dieser exakte Wert plus gültiger Header, Payload-CRC, MSP und Resetvektor
macht das Image bootfähig. MSP muss 8-Byte-aligned in (0x20000000,0x20020000] liegen,
Resetvektor muss Thumb-Code innerhalb des Images hinter den ersten 8 Bytes zeigen.
Andere IRQ-Vektoren werden nicht semantisch auf jede Handleradresse geprüft.

## Ablauf des Updatekerns

boot_image.c verwendet read/erase/program-Callbacks. Im Gerät liefert sie
`boot_flash.c` (HAL2 `HAL_FLASH_EraseByAddr`/`HAL_FLASH_ProgramByAddr`, Quad-Word,
Fenster hart auf 0x08010000..0x0807FFFF, Operationen an der Bankgrenze 0x08040000
geteilt). Die Hosttests verwenden ein Flashmodell.

1. Header vollständig prüfen, bevor Speicher verändert wird.
2. Manifestseite löschen, gelöschten Commit prüfen, erst danach App-Seiten löschen.
3. Sequenzielle Blöcke bis 128 Bytes, Offsets 16-Byte-aligned. Nur letzter Block darf
   kürzer als ein Vielfaches von 16 sein; Padding ist 0xFF. Block-CRC prüfen.
4. Jede Programmierung zurücklesen. Wiederholte bereits geschriebene Blöcke werden
   nur verglichen, nicht nochmals programmiert (ECC-Programmiereinheiten).
5. Gesamtes Image und Vektoren prüfen, Header schreiben/zurücklesen, Commit zuletzt
   separat schreiben. Ein neues Begin nach Abbruch startet vollständig neu.

Ein I/O-Fehler deaktiviert die laufende Session. CRC-/Sequenzfehler eines Blocks
ändern den Flash nicht. Es gibt keinen Resume nach MCU-Reset. Ein verlorenes ACK
nach dem finalen Commit kann trotz Fehlermeldung ein gültiges neues Image hinterlassen;
bei Neustart entscheidet ausschließlich die vollständige Imageprüfung.

## Bootpfad auf STM32

Separates CMake-Projekt. Ohne Updateanforderung läuft der schnelle Pfad wie bisher
ohne HAL/Takt-Initialisierung: Ausgänge sicher, BTN4 prüfen, Image prüfen, springen.
BTS-Eingänge/DEN aus, CAN Standby, EEPROM WP gesetzt und BLE Reset. Die reale
Flashgrößenkennung muss 512 sein und Bank-Swap deaktiviert. Vor dem Sprung:
SysTick/NVIC aus und pending löschen, VTOR/MSP/PSP/Limits setzen, Threadmodus.

In den Updatemodus geht es bei: ungültigem/fehlendem Image, BTN4 LOW beim Einschalten,
Anforderung der App (`LDUP` in TAMP-BKP0R/BKP1R, einmalig, wird sofort gelöscht) oder
nach einem Flash-ECC-Doppelfehler (NMI → `LECC` → Reset). Dann: HAL_Init, gleicher
Takt wie die App (Cube `mx_rcc_init`, 144 MHz), Cube `mx_fdcan1_init` (250 kbit/s),
NMEA-Knoten ohne Kanäle mit derselben NAME wie die App, Modell
"CAN LED Dimmer Bootloader". Bus-off → FDCAN neu, 1 s Pause, erneuter Claim.
Die App wird nie direkt aus dem laufenden Updatemodus angesprungen, sondern immer
über NVIC_SystemReset und den schnellen Pfad gestartet.

LEDs im Updatemodus: ERR an, solange kein gültiges Image existiert; Heartbeat-LED
Doppelblitz = Bootloader wartet, schnelles Blinken = Übertragung läuft.

Version: `dimmer_bootloader_version` = 0x00010200 (1.2.0) und fester Infoblock bei
0x0800FFE0 (`LDBT`, Version, ~Version), den App und Werkzeug lesen. Gepflegt wird die
Version nur in `app/include/dimmer_version.h`, siehe [docs/RELEASE.md](../docs/RELEASE.md).
Debuggerzustand `dimmer_boot_state`: 1 Prüfung, 2 Updatemodus, 3 Sprung, 4 CPU-Fault,
5 Init-Fehler, 6 ECC-Reset. Größe: ca. 17,8 KiB Code von 64 KiB (1.2.0).

Die HAL-Konfiguration des Bootloaders ist `hal_conf/stm32c5xx_hal_conf.h`: sie bindet die
Cube-generierte Datei ein und schaltet nur Flash-Löschen/-Programmieren zusätzlich frei.
Eine Cube-Neugenerierung bleibt damit gültig; die App selbst kann den Flash nicht löschen.

## Noch offen

- Hardwaretest (M0/M4): Sprung, BTN4, ENTER aus der App, vollständiges Update,
  Stromausfall bei Erase/Write/Finish, Kabel ab, falsches Image, ECC-NMI.
- Erase-/Programmierzeiten am C552 messen; Fremdverkehr während des Löschens
  (FDCAN-RX-FIFO) beobachten.
- Schreibschutz der Bootseiten per Option Bytes (WRP, Review I2) erst nach erfolgreichem
  Hardwaretest und ausdrücklicher Freigabe.
- Proteus-IV/BLE-Transport (Roadmap Punkt 3) auf `boot_proto`/`boot_image` aufsetzen.
- ST OpenBootloader wird nicht verwendet: der Flashzugriff kommt direkt aus der ST-HAL2,
  das Transportprotokoll ist ohnehin projektspezifisch (NMEA 2000).

## Reproduzieren

Vom Firmwareordner, ARM-GCC/Ninja im PATH:

```powershell
cmake -S bootloader -B build-bootloader -G Ninja '-DCMAKE_TOOLCHAIN_FILE=arm-toolchain.cmake'
cmake --build build-bootloader
cmake -S . -B build-app-slot -G Ninja '-DCMAKE_BUILD_TYPE=debug_GCC_STM32C552RET6' '-DTOOLCHAIN_FILE=GCC.14.3.1.cmake' '-DDIMMER_BOOT_LAYOUT=ON'
cmake --build build-app-slot
arm-none-eabi-objcopy -O binary build-app-slot/LED_Dimmer.elf build-app-slot/LED_Dimmer.bin
python bootloader/tools/package_image.py build-app-slot/LED_Dimmer.bin --version 0x000200 --output build-app-slot/LED_Dimmer.ldimg
```

.factory.bin enthält Manifest, Commit, 0xFF bis App-Basis und App. Sein theoretischer
Ladebeginn ist 0x08010000; .ldimg ist ein Dateiformat und **kein direkt flashbares
Abbild**. `build-bootloader/DimmerBoot.hex` und `.factory.bin` sind die Dateien für die
Erstinbetriebnahme per ST-Link (siehe ../docs/FLASHING.md), `.ldimg` für das CAN-Update.
Alle Builds/Tests zusammen: `review/verify.ps1`. Pfade zu Python/Compiler/Ninja
können als Parameter übergeben werden. Installierte ST-Packs sind erforderlich.
