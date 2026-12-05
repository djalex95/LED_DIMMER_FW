# Bootloader 1.0.0 – erster Review-Stand

Stand 2026-12-05. Dies ist ein getrennt baubares Boot-/Validierungs-Binary und ein
getesteter, transportunabhängiger Single-Slot-Updatekern. **Noch kein vollständiger
CAN-/BLE-Updatebootloader und keine Freigabe zum produktiven Flashen.**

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

boot_image.c verwendet read/erase/program-Callbacks. Der reale STM32-Flashadapter
ist noch nicht angeschlossen. Tests verwenden ein Flashmodell.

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

Separates CMake-Projekt, ST-CMSIS-Startup/Systemdateien, keine FreeRTOS- oder App-
Initialisierung. Eigener schlanker C-Einstieg nach CMSIS-Kopie von .data/.bss.
BTS-Eingänge/DEN aus, CAN Standby, EEPROM WP gesetzt und BLE Reset. BTN4 LOW erzwingt
Recovery. Die reale Flashgrößenkennung muss 512 sein und Bank-Swap deaktiviert.
Vor Sprung: SysTick/NVIC aus und pending löschen, VTOR/MSP/PSP/Limits setzen,
Threadmodus herstellen und per nackter Assemblerfunktion zum Resetvektor springen.
Die App setzt VTOR in SystemInit erneut anhand ihrer gelinkten Vektortabelle.

Version: `dimmer_bootloader_version` = 0x00010000 bleibt im ELF erhalten.
Debuggerzustand dimmer_boot_state: 1 Prüfung, 2 Recovery-Halt, 3 Sprung, 4 CPU-Fault.
Kein RAM-Magic-Flag, kein versteckter Flash-Update-Einstieg aus der Anwendung.

**Recovery ist in diesem Review-Stand noch ein sicherer Halt:** ERR aktiv, keine
CAN-/BLE-Erreichbarkeit, kein Flashschreiben. NMI/ECC/HardFault halten ebenfalls
mit ausgeschalteten Ausgängen. Für echte Updatefähigkeit müssen lesbare
Fehlerantworten und kontrollierte Recovery nach Flash-ECC-Fehlern ergänzt werden.
Der Updatekern wird mangels Aufrufer teilweise aus dem Boot-ELF entfernt; seine
Schreibpfade sind hier Host-getestet, nicht im Gerät ausgeführt.

## Noch offen

- ST OpenBootloader/STM32-HAL2 als realer Flashadapter, mit passender Lizenz/Version
  und begrenzten Adressen einbinden. Bisher nur ST-CMSIS-Startup genutzt;
  [ST-OpenBootloader](https://github.com/STMicroelectronics/STM32CubeC5/tree/main/examples/middleware/open_bootloader)
  ist noch nicht integriert. Keine selbst erfundenen Flash-Registersequenzen.
- Flash-ECC, Cache, Erase-/Programmierzeiten, Schreibschutz und Option Bytes prüfen;
  sichere Flashzugriffe auch bei abgebrochenem Programmieren ermöglichen.
- CAN-Recovery unabhängig von App/EEPROM, NMEA-Address-Claim und bestätigte Blöcke.
- Proteus-IV-Command-Mode und BLE-Transport unabhängig von App; kein roher UART-
  Bytekanal als fertige Proteus-Anbindung ausgeben.
- Sessionbindung, Timeouts, doppelte Begin/Finish-Pakete und konkurrierende Sender
  im Transport definieren; Bootversion über beide Transportwege abfragbar machen.
- Updateanforderung aus App, Senderwerkzeuge und Reset/Jump-Hardwaretest.

## Reproduzieren

Vom Firmwareordner, ARM-GCC/Ninja im PATH:

```powershell
cmake -S bootloader -B build-bootloader -G Ninja '-DCMAKE_TOOLCHAIN_FILE=arm-toolchain.cmake'
cmake --build build-bootloader
cmake -S generated -B build-app-slot -G Ninja '-DCMAKE_BUILD_TYPE=debug_GCC_STM32C552RET6' '-DTOOLCHAIN_FILE=GCC.14.3.1.cmake' '-DDIMMER_BOOT_LAYOUT=ON'
cmake --build build-app-slot
arm-none-eabi-objcopy -O binary build-app-slot/LED_Dimmer.elf build-app-slot/LED_Dimmer.bin
python bootloader/tools/package_image.py build-app-slot/LED_Dimmer.bin --version 0x200 --output build-app-slot/LED_Dimmer.ldimg
```

.factory.bin enthält Manifest, Commit, 0xFF bis App-Basis und App. Sein theoretischer
Ladebeginn ist 0x08010000; .ldimg ist ein Dateiformat und **kein direkt flashbares
Abbild**. Aktuell nur Review-Artefakte, keine Flashbefehle oder automatische Installation.
Alle Builds/Tests zusammen: `review/verify.ps1`. Pfade zu Python/Compiler/Ninja
können als Parameter übergeben werden. Installierte ST-Packs sind erforderlich.
