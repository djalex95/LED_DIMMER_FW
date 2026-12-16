# LED-Dimmer Rev. 0.6.1 über SWD programmieren

**Erstmuster, keine Serienfreigabe.** Firmware 0.3.0 und Bootloader 1.3.0. Die Software ist am PC getestet. Programmierung, Start und elektrische Funktion am Board sind noch offen.

## Arbeitsplatz

- Windows mit STM32CubeProgrammer inklusive ST-LINK-Treiber im Standardpfad. Die EXE enthält Python und Tk. Das ZIP vollständig entpacken. Nur Pakete aus vertrauenswürdiger Quelle verwenden. SHA-256 und CRC erkennen Übertragungsfehler, sie ersetzen keine Signatur.
- Platine ohne Last am strombegrenzten Labornetzteil versorgen. ST-LINK über **J105** (TC2030) anschließen. J101 gehört zum Bluetooth-Modul. An J105 sind Pin 1 +3V3 als VTref, 2 SWDIO, 3 NRST, 4 SWCLK, 5 GND und 6 unbeschaltet. Kein CAN, BLE oder UART erforderlich.
- Auch „Ziel lesen“ verwendet Hardware-Reset. Während der ganzen Prüfung das Board angeschlossen lassen und keinen zweiten Programmer starten.

## Ablauf pro Gerät

1. Aufdruck „Rev 0.6.1  12/2026“ am Board prüfen. Bei unklarer Zuordnung stoppen. Der unprogrammierte STM32 enthält keine Leiterplattenrevision. Eine falsche manuelle Bestätigung kann daher auch eine leere ältere Platine falsch zuordnen.
2. Campertronic-Produktion.exe starten. Das einzige .ldprod neben der EXE wird mit SHA256SUMS.txt geladen. Versionen kontrollieren. Über „ST-LINK suchen“ den richtigen Adapter auswählen.
3. „Ziel lesen“ prüft Device-ID 0x44E, 512 KiB, Bankzuordnung, UID und Flashinhalt. Zulässig sind vollständig gelöschter Flash, der exakt hinterlegte Diagnosebuild oder eine gültige Rev.-0.6.1-Kennung mit passender UID und CRC. Eigene Entwicklungsbuilds, fremde Kennungen oder unklare Teilprogrammierungen sperren den Ablauf. In diesem Fall Board separieren und Befund prüfen. Kein automatisches Komplettlöschen.
4. Vom Board die Revision 0.6.1 eingeben oder als reinen Revisionswert scannen. „Programmieren …“ wählen und Seriennummer sowie Versionen im Dialog prüfen. Erst die Bestätigung startet den Vorgang. Auch ein erneuter Durchlauf überschreibt Bootloader und Anwendung.
5. Die Station vergleicht Ziel, UID und bisherigen Flash erneut, schreibt das personalisierte Abbild ab 0x08000000, prüft über CubeProgrammer und liest alle geschriebenen Bytes separat zurück. Anschließend fordert sie einen Reset an. Option Bytes und externes EEPROM werden durch das Tool nicht beschrieben.
6. Im Protokollordner unter %LOCALAPPDATA%\Campertronic\Produktion\flash.jsonl stehen UTC-Zeit, UID, Seriennummer, Adapter, Revision, Versionen, Prüfsummen und Status. START ohne Abschluss oder FEHLER erfordert Nachprüfung. VERIFIZIERT bestätigt die Flashdaten und den Resetbefehl. Der tatsächliche Start und die Ausgangsfunktion müssen separat geprüft werden.

## Erstabnahme und Updates

Am ersten Muster zunächst die [Diagnose ohne Last](REV061_PROBE.md) durchführen. Die Station erkennt den mitgelieferten Diagnosebuild nur bei identischem 512-KiB-Inhalt mit ansonsten gelöschtem Flash. Das Diagnose-ELF überschreibt den Bootloader und gehört ausschließlich auf ein Entwicklungsgerät vor der Personalisierung.

Nach der Programmierung Start, gesperrte Ausgänge, Seriennummer, Firmware, Bootloader und Revision kontrollieren. [Elektrische Tests](REV061_APP.md) separat abschließen. Erst dann Lastversuche freigeben. Ein passendes Update über BLE und CAN sowie einen Wiederanlauf nach Abbruch am Prüfmuster testen.

Das Produktionspaket enthält Bootloader und App. Die Station ergänzt bei 0x0800FFE0 im 32-Byte-Block die 96-Bit-UID und CRC32. Bei ungültiger Bindung hält der Bootloader an. Rohdateien aus dem Build sind keine personalisierten Produktionsbilder. Für spätere App-Updates ausschließlich das passende hw061-Image (.ldimg) verwenden. Der Bootloader bleibt erhalten. Rev. 0.5 wird separat auf nmea-dev betreut.

## Lokal nachbauen

Im Firmwareverzeichnis mit STM32-Buildumgebung, Python, Tk und PyInstaller ausführen.

    cmake --preset rev061_factory
    cmake --build --preset rev061_factory
    python -B tools/production/test_station.py -v
    python -m PyInstaller --onefile --windowed --name Campertronic-Produktion --distpath build/Station061 --workpath build/pyinst061 --specpath build/pyinst061 tools/production/production.py

Aus build/rev061_factory/release das Release-.ldprod und SHA256SUMS.txt neben die EXE kopieren. Der Aufruf mit --check und dem Paketpfad prüft nur das Paket. Debugpakete sind für die Station gesperrt. Bei einem neuen Diagnosebuild den vollständigen Flash-Hash in tools/production/station.py nach separater Prüfung aktualisieren.
