# Campertronic-Produktion · SWD und Typenschild

Stand 16.12.2026 · Beide Dimmer-Testetiketten mit und ohne Muster-PIN wurden am XP-370B geprüft und bestätigt. Die reale SWD-Erstprogrammierung und der Gerätestart sind noch zu prüfen.

## Boardcodes

Ein Boardcode kennzeichnet die bestückte Variante. Er bleibt über Revisionen stabil. Die Revision beschreibt den Platinenstand. Seriennummer und vollständige MCU-UID beziehen sich auf das einzelne Gerät. Die kurze Seriennummer ist wegen möglicher Kollisionen kein Datenbankschlüssel. Die Firmwareversion bleibt separat und erscheint nicht auf dem Typenschild.

| Code | Variante | Revision | Unterstützung |
|---|---|---|---|
| 1000 | LevelSense V1, 24 Bit | A | SWD und Druck |
| 1001 | LevelSense V2, ±10 kPa | A | SWD und Druck |
| 1003 | LevelSense V2, ±1 kPa | A | SWD und Druck |
| 2001 | CAN LED-Dimmer | 0.6.1 | SWD und Druck |
| 2002 | CAN-Relaiskarte 4CH | 0.21 | Nur Druck |

1000–1999 sind Sensoren, 2000–2999 Ausgänge. Die vorhandene Lücke 1002 bleibt frei. 1001 und 1003 nutzen dieselbe Leiterplatte mit unterschiedlichen Drucksensoren. Auf gemeinsam genutzten Platinen die Bestückungsvariante nach der Montage kennzeichnen. Beim Dimmer wird 2001 im Profil aus der vorhandenen Produktkennung 0x4C440061 abgeleitet. Das bestehende Updateformat bleibt kompatibel. Am Relaisboard ist noch kein elektronischer Code hinterlegt.

## Programmierung

1. ZIP vollständig entpacken. Windows, installierter STM32CubeProgrammer im Standardpfad und ST-LINK mit SWDIO, SWCLK, NRST, GND und VTref werden benötigt. Ziel separat ohne Last versorgen. „Ziel lesen“ verwendet Reset. Keine weiteren Programmer anschließen.
2. Campertronic-Produktion.exe starten. Boardprofil anhand Platine und Bestückung auswählen. Ein leerer STM32 identifiziert weder Leiterplattenrevision noch Druckbereich. Bei unklarer Zuordnung abbrechen.
3. ST-LINK suchen, Adapter auswählen und Ziel lesen. Code und Revision prüfen. Bei LevelSense die vollständige Kennung wie 1003A eingeben, beim Dimmer die Revision 0.6.1. Die Bestätigung im Dialog startet den Schreibvorgang. Ziel bis zum Abschluss angeschlossen lassen.
4. Flash wird über CubeProgrammer verifiziert und separat zurückgelesen. Anschließend erfolgt beim Sensor die OTP-Prüfung bzw. Erstbelegung und ein Reset. Die Station protokolliert Code, Revision, UID, Kurznummer, Adapter, Versionen, Prüfsummen und Status unter %LOCALAPPDATA%\Campertronic\Produktion\flash.jsonl.
5. VERIFIZIERT bestätigt Flashdaten und Resetanforderung. Start, elektrische Funktion und Funkverbindung am Gerät separat prüfen. Bei Fehler oder Unterbrechung das Gerät zur Nachprüfung aussondern. Keine automatische Löschung oder OTP-Korrektur.

**LevelSense** verwendet die lokalen Git-Tags BootloaderCube v1.1.4 und CAN_FuellstandsensorBLE v2.2.1. Der Bootloader beginnt bei 0x08000000, die Anwendung bei 0x08008000. Die Station erstellt die CRC32-Metadaten bei 0x0801E800. Der Konfigurationsbereich ab 0x0801F000 liegt außerhalb des Schreibbereichs. Die Kurznummer entspricht dem Suffix des BLE-Werksnamens. Der verwendete STM32-Familiencode und die Flashgröße identifizieren nicht jedes einzelne Modell.

**OTP ist unwiderruflich.** Bei leerem Chip setzt die Station nach Flashprüfung den ersten 8-Byte-Slot bei 0x1FFF7000. Bei identischem einzelnem Eintrag wird er nur gelesen. Abweichende, beschädigte oder mehrere Einträge sowie bereits belegter Flash ohne OTP sperren die Programmierung. Das separate LevelSense-Provision bleibt für die fachliche Prüfung von Sonderfällen verfügbar. Ein vorhandener Fremdstand mit passender OTP-Kennung kann beim erneuten Programmieren ersetzt werden.

**Dimmer** verwendet Firmware 0.3.0 mit Bootloader 1.3.0 und UID-Bindung im normalen Flash. Für Anschluss J105, Start und Abnahme gilt die [Dimmer-Anleitung](PRODUKTION_REV061.md). Der freigegebene Diagnose-Hash bezieht sich auf das separate Paket Produktion_Rev061. Bestehende Platinen und bereits exportierte Fertigungsdaten tragen den neuen Aufdruck noch nicht.

## Typenschild

Für den XP-370B wurde der Aufdruck um 8 Druckpunkte (1 mm) nach unten verschoben. Dieser Versatz ist im Druckbild enthalten. Im Treiber keinen zusätzlichen Versatz einstellen. Beide bestätigten Testdrucke verwendeten 20 × 10 mm und eine Lückeneinstellung von 2 mm.

Nach erfolgreichem Flashen übernimmt der Reiter „Typenschild“ die Kurznummer. Für Nachdruck oder Relais die Seriennummer manuell eintragen (5–12 Hexzeichen). Die Musternummer in der leeren Vorschau wird nicht ausgegeben. Ein Profilwechsel löscht Seriennummer und PIN-Feld.

XP-370B als Windows-Drucker installieren und in den TSPL-Etikettenmodus schalten. 20 × 10 mm einlegen, Lückensensor kalibrieren und die gemessene Lücke einstellen (Vorgabe 2 mm). Bei 8 Punkten/mm entstehen 160 × 80 Punkte. „Suchen“ aktualisiert die Warteschlangen. Drucker bewusst auswählen, dann ein Etikett bestätigen. Die Auftragsnummer bestätigt die Übergabe an Windows. Am ersten Muster Ausrichtung, Vorschub, Rand und Lesbarkeit prüfen. PNG und binäre TSPL-Datei (.prn) können auch ohne Drucker exportiert werden. Herstellerangaben unter https://www.xprintertech.com/bluetooth-compact-thermal-label-printer-xp-370b

**PIN** ist optional. Erst aktivieren, wenn die sechsstellige PIN bereits am Gerät gesetzt und überprüft wurde. Die Station setzt oder liest keine PIN und speichert sie nicht im Flashprotokoll. Die PIN ist in der Vorschau, auf dem Etikett und in Export- oder Spooldateien lesbar. Nicht auf ein öffentlich zugängliches Typenschild drucken. Bei LevelSense kann ein Werksreset die PIN wieder ändern.

## Erweiterung und Bau

In boards.json ein neues Profil mit code, rev, name, title und driver ergänzen. Für neue Projekte zunächst driver „label“ verwenden. Für SWD sind gerätespezifische Prüfungen von MCU, Speicherlayout, Paket, Hardwarebindung und Rücklesen im Code erforderlich. Der Profilkatalog allein kann keine fremde Flashroutine freigeben. SHA256SUMS.txt dient der Integritätsprüfung, keine digitale Signatur. Nur kontrollierte Pakete einsetzen.

Quellen unter tools/production im Firmware-Repository. Den Dimmer mit rev061_factory bauen. Die beiden LevelSense-Tags in build/sensor-release/BootloaderCube und build/sensor-release/CAN_FuellstandsensorBLE exportieren. Im ersten Ordner make, im zweiten jeweils make HW_VARIANT=1000, 1001 und 1003 mit ARM-GCC ausführen. Unter Windows mit Python 3.11+, Tk, Pillow und PyInstaller im Firmwareverzeichnis fortfahren.

    python -m PyInstaller --onefile --windowed --name Campertronic-Produktion --distpath build/StationMulti --workpath build/pyinstmulti --specpath build/pyinstmulti tools/production/production.py
    python -B tools/production/bundle.py build/multi
    python -B tools/production/test_station.py
    python -B tools/production/test_multi.py
    build\multi\Campertronic-Produktion.exe --check-all

Die letzte Option prüft Profile, Firmware und Etikettenraster ohne Zielgerät und ohne Druckauftrag. Bei einem neuen Release Treiber und Buildpfade aktualisieren. Vor Serienfreigabe pro Variante ein Erstmuster prüfen.
