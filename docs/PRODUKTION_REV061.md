# LED-Dimmer Rev. 0.6.1 über SWD programmieren

**Erstmuster, keine Serienfreigabe.** Firmware 0.3.6 und Bootloader 1.3.5. Die Software ist am PC getestet. Programmierung, Start und elektrische Funktion am Board sind noch offen.

## Arbeitsplatz

- Windows mit STM32CubeProgrammer inklusive ST-LINK-Treiber im Standardpfad. Die EXE enthält Python und Tk. Das ZIP vollständig entpacken. Nur Pakete aus vertrauenswürdiger Quelle verwenden. SHA-256 und CRC erkennen Übertragungsfehler, sie ersetzen keine Signatur.
- Platine ohne Last am strombegrenzten Labornetzteil versorgen. ST-LINK über **J105** (TC2030) anschließen. J101 gehört zum Bluetooth-Modul. An J105 sind Pin 1 +3V3 als VTref, 2 SWDIO, 3 NRST, 4 SWCLK, 5 GND und 6 unbeschaltet. Kein CAN, BLE oder UART erforderlich.
- Auch „Ziel lesen“ verwendet Hardware-Reset. Während der ganzen Prüfung das Board angeschlossen lassen und keinen zweiten Programmer starten.

## Ablauf pro Gerät

1. Aufdruck „Rev 0.6.1  12/2026“ am Board prüfen. Bei unklarer Zuordnung stoppen. Der unprogrammierte STM32 enthält keine Leiterplattenrevision. Eine falsche manuelle Bestätigung kann daher auch eine leere ältere Platine falsch zuordnen.
2. Campertronic-Produktion.exe starten. Das einzige .ldprod im Unterordner firmware wird mit SHA256SUMS.txt geladen. Versionen kontrollieren. Über „ST-LINK suchen“ den richtigen Adapter auswählen.
3. „Ziel lesen“ prüft Device-ID 0x44E, 512 KiB, Bankzuordnung, UID und Flashinhalt. Zulässig sind vollständig gelöschter Flash, der exakt hinterlegte Diagnosebuild oder eine gültige Rev.-0.6.1-Kennung mit passender UID und CRC. Eigene Entwicklungsbuilds, fremde Kennungen oder unklare Teilprogrammierungen sperren den Ablauf. In diesem Fall Board separieren und Befund prüfen. Kein automatisches Komplettlöschen.
4. Vom Board die Revision 0.6.1 eingeben oder als reinen Revisionswert scannen. „Programmieren …“ wählen und Seriennummer sowie Versionen im Dialog prüfen. Erst die Bestätigung startet den Vorgang. Auch ein erneuter Durchlauf überschreibt Bootloader und Anwendung.
5. Die Station vergleicht Ziel, UID und bisherigen Flash erneut, schreibt das personalisierte Abbild ab 0x08000000, prüft über CubeProgrammer und liest alle geschriebenen Bytes separat zurück. Anschließend fordert sie einen Reset an. Option Bytes und externes EEPROM werden durch das Tool nicht beschrieben.
6. Im Protokollordner unter %LOCALAPPDATA%\Campertronic\Produktion\flash.jsonl stehen UTC-Zeit, UID, Seriennummer, Adapter, Revision, Versionen, Prüfsummen und Status. START ohne Abschluss oder FEHLER erfordert Nachprüfung. VERIFIZIERT bestätigt die Flashdaten und den Resetbefehl. Der tatsächliche Start und die Ausgangsfunktion müssen separat geprüft werden.

## Erstabnahme und Updates

Am ersten Muster zunächst die [Diagnose ohne Last](REV061_PROBE.md) durchführen. Die Station erkennt den Diagnosebuild aus Produktion_Rev061 nur bei identischem 512-KiB-Inhalt mit ansonsten gelöschtem Flash. Das Diagnose-ELF überschreibt den Bootloader und gehört ausschließlich auf ein Entwicklungsgerät vor der Personalisierung.

Nach der Programmierung Start, gesperrte Ausgänge, Seriennummer, Firmware, Bootloader und Revision kontrollieren. [Elektrische Tests](REV061_APP.md) separat abschließen. Erst dann Lastversuche freigeben. Ein passendes Update über BLE und CAN sowie einen Wiederanlauf nach Abbruch am Prüfmuster testen.

Das Produktionspaket enthält Bootloader und App. Die Station ergänzt bei 0x0800FFE0 im 32-Byte-Block die 96-Bit-UID und CRC32. Bei ungültiger Bindung hält der Bootloader an. Rohdateien aus dem Build sind keine personalisierten Produktionsbilder. Für spätere App-Updates ausschließlich das passende hw061-Image (.ldimg) verwenden. Der Bootloader bleibt erhalten. Rev. 0.5 wird separat auf nmea-dev betreut.

## Firmwarepaket bauen

Im Firmwareverzeichnis mit STM32-Buildumgebung und Python ausführen.

    cmake --preset rev061_factory
    cmake --build --preset rev061_factory

Das Release-.ldprod und SHA256SUMS.txt liegen in build/rev061_factory/release. Das Paket wird in der Station über „Paket wählen“ eingelesen. Für den geprüften Offline-Bestand das Paket und die Prüfsumme im eigenständigen Repository Campertronic-Production aktualisieren. Dort liegen auch der Boardkatalog, die Freigabe-Hashes und die Windows-Bauanleitung. Ein neuer Diagnosebuild benötigt nach separater Prüfung einen aktualisierten Hash in src/devices/led_dimmer.py. Der Dimmer-Build benötigt keinen Checkout der Station.
