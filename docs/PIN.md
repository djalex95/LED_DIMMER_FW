# BLE-PIN des CAN LED-Dimmers (2001)

Gilt ab Station 1.8.0 für Rev. 0.5 mit App 0.2.4 und Boot 1.2.5 sowie Rev. 0.6.1 mit App 0.3.3 und Boot 1.3.3. Lokaler Teststand ohne Hardwarefreigabe.

## Welche PIN gilt?

1. Die gespeicherten BLE-Einstellungen haben Vorrang. Beim ersten Start mit Schlüssel übernimmt die Firmware bisherige Einstellungen und stellt die EEPROM-Kopien auf Verschlüsselung um.
2. Fehlt der BLE-Eintrag, gilt die Werks-PIN aus dem internen Flash. Bei Altgeräten kann sie noch aus dem OTP stammen. Sie bleibt im alten OTP dauerhaft lesbar.
3. Fehlen beide, gilt **123456**. Auch 000000 ist eine ausdrücklich gesetzte PIN. Ein Entschlüsselungsfehler berechtigt nicht zur Verwendung der Standard-PIN.

Die Station zeigt die Werks-PIN. Die aktuelle BLE-PIN kann davon abweichen. Auch der beim ersten Start gespeicherte Standard hat Vorrang vor einer nachträglich eingetragenen Werks-PIN. Eine Änderung der Werks-PIN ersetzt keine vorhandenen BLE-Einstellungen.

## Erstes Update und Service

Last abklemmen, Aufdruck prüfen und einmal das neue Vollpaket über SWD mit der aktuellen Station programmieren. Ein reines App-Update reicht für die Umstellung nicht aus. Auch bei Verzicht auf OTP erzeugt die Station einen individuellen Geräteschlüssel. Bei leerem OTP kann eine optionale Werks-PIN mit der Erstbelegung angegeben werden. Im neuen OTP-Eintrag bleibt das PIN-Feld frei. Ohne Geräteschlüssel können keine geänderten PINs gespeichert werden.

**Kein Massenerase, kein generisches Vollimage und keine ältere Station verwenden.** Der Verlust des Schlüssels macht verschlüsselte Einstellungen unlesbar. Die Station prüft vorhandene Schlüsselseiten und spart sie beim erneuten Flashen aus. Sie führt keine Schlüsselsicherung. Bei unerwartetem Inhalt abbrechen und Ursache prüfen. Die alte Firmware kann das neue EEPROM-Format nicht lesen.

## Speicher und Grenzen

* Bank 1, Seite 6 ab 0x0800C000 enthält CPK1, UID, einen zufälligen 128-Bit-Schlüssel und die verpackte Werks-PIN oder eine Leermarkierung. Seite 5 ab 0x0800A000 erlaubt eine einmalige spätere PIN-Ergänzung. Die öffentlichen Firmwaredateien enthalten hier nur FF.
* Der Bootloader leitet getrennte AES-Schlüssel über FAC1 und BLE1 mit der UID ab. Er übergibt den BLE-Schlüssel und die Werks-PIN im reservierten RAM und aktiviert vor dem App-Start die temporäre HDP-Abdeckung bis Seite 6. Siehe [ST RM0522 Abschnitt 6.5.1](https://www.st.com/resource/en/reference_manual/rm0522-stm32c5xxx-series-advanced-armbased-32bit-mcus-stmicroelectronics.pdf#page=155).
* Der BLE-Eintrag nutzt AES-KWP nach RFC 5649 für acht Bytes inklusive Flags. EEPROM-Format 3 verwendet einen 12-Byte-Kopf und BLE-Schema 2. Die Übernahme alter Klartexte ist für die Migration weiter möglich. Es gibt keinen Schutz vor vollständigem Löschen oder dem Zurückspielen alter Daten.
* SWD bleibt offen. Option Bytes und dauerhafter Ausleseschutz bleiben unverändert. Wer Zugriff auf Debugger, RAM, Produktions-PC oder temporäre CubeProgrammer-Dateien hat, kann Geheimnisse auslesen. Die Station schreibt keine PIN und keinen Schlüssel ins Flashprotokoll. Die Standard-PIN ist öffentlich bekannt und sollte bei der Inbetriebnahme geändert werden.

## Vor Freigabe auf beiden Revisionen prüfen

- [ ] Erststart ohne PIN, BLE-Kopplung mit 123456 und Kaltstart.
- [ ] Separate Erstbelegung mit führender Null und Kopplung mit Werks-PIN.
- [ ] Persönliche PIN setzen, neu starten, erneut flashen und persönliche PIN prüfen.
- [ ] Altgerät mit abweichender persönlicher PIN migrieren und beide EEPROM-Kopien prüfen.
- [ ] HDP nach App-Start und erneuten SWD-Zugriff unter Reset prüfen.
