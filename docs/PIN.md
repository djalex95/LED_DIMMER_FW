# BLE-PIN des CAN LED-Dimmers (2001)

Gilt ab Station 1.8.0 für Rev. 0.5 mit App 0.2.4 und Boot 1.2.5 sowie Rev. 0.6.1 mit App 0.3.3 und Boot 1.3.3. Lokaler Teststand ohne Hardwarefreigabe.

## Werks-PIN ändern mit Station 1.9.0

1. Last abklemmen, ST-LINK mit NRST anschließen, Dimmer und tatsächliche Revision auswählen. Einmal das mitgelieferte **Vollpaket** programmieren. Rev. 0.5 benötigt App 0.2.5 und Boot 1.2.6, Rev. 0.6.1 benötigt App 0.3.4 und Boot 1.3.4. Später reicht bei identischem Paket der PIN-Dialog. Ein App-Update allein aktualisiert den Bootloader nicht.
2. Falls der aktive OTP-Slot noch die alte PIN enthält und die optionale OTP-Umstellung gewünscht ist, diese vor der PIN-Änderung durchführen. Der Abgleich verlangt dieselbe Werks-PIN. Ein bereits umgestellter Slot 2 bleibt unverändert.
3. **Adminmodus → Programmierung → Werks-PIN …** öffnen. Das Lesen über SWD kann das Board zurücksetzen. Seriennummer, Revision und bisherige Werks-PIN prüfen. Zweimal sechs Ziffern eingeben, **Zufällig erzeugen** wählen oder mit **Standard 123456** diesen Wert ausdrücklich setzen. Führende Nullen bleiben erhalten.
4. Optional die Übernahme ins Typenschild aktivieren. Mit **Werks-PIN schreiben und prüfen** bestätigen. Die Station vergleicht Gerät, Paket und OTP, schreibt bei geändertem Wert nur Seite 5 und vergleicht danach den kompletten Flash einschließlich Geräteschlüssel sowie den OTP-Inhalt. Anschließend erfolgt ein Reset. **Start prüfen** separat ausführen.
5. Die Labelvorschau enthält die Werks-PIN nur nach ausdrücklicher Auswahl und erfolgreichem Rücklesen. Es wird kein Druckauftrag erzeugt. Vor einem manuellen Druck prüfen, welche PIN für die Kopplung gilt.

**Die aktive PIN kann unverändert bleiben.** Das gilt auch, wenn beim ersten Start bereits 123456 im EEPROM gespeichert wurde. Für eine sofortige Änderung der Kopplungs-PIN die App verwenden. Ein Werksreset entfernt weitere Einstellungen und ist für die Änderung der Werks-PIN nicht erforderlich.

Die Station verpackt den neuen Wert wie die erste Werks-PIN mit AES-KWP. Die 16 Bytes am Anfang von Seite 5 haben beim Start Vorrang. Die ursprüngliche Werks-PIN bleibt auf Seite 6 erhalten. Ist Seite 5 leer, gilt wieder der ursprüngliche Wert. Bei einem Stromausfall während des Löschens und Schreibens kann die Seite leer oder beschädigt sein. Bei einem ungültigen verschlüsselten Eintrag verweigert der Bootloader den Start. Versorgung stabil halten und bei Fehlern weder Seite 6 löschen noch eine alte Firmware aufspielen.

## Welche PIN gilt?

1. Die gespeicherten BLE-Einstellungen haben Vorrang. Beim ersten Start mit Schlüssel übernimmt die Firmware bisherige Einstellungen und stellt die EEPROM-Kopien auf Verschlüsselung um.
2. Fehlt der BLE-Eintrag, gilt die Werks-PIN aus dem internen Flash. Bei Altgeräten kann sie noch aus dem OTP stammen. Sie bleibt im alten OTP dauerhaft lesbar.
3. Fehlen beide, gilt **123456**. Auch 000000 ist eine ausdrücklich gesetzte PIN. Ein Entschlüsselungsfehler berechtigt nicht zur Verwendung der Standard-PIN.

Die Station zeigt die Werks-PIN. Die aktuelle BLE-PIN kann davon abweichen. Auch der beim ersten Start gespeicherte Standard hat Vorrang vor einer nachträglich eingetragenen Werks-PIN. Eine Änderung der Werks-PIN ersetzt keine vorhandenen BLE-Einstellungen.

## Speicherorte und Anzeige

| Fall | Speicherort und Format | Verhalten |
|---|---|---|
| Keine Werks-PIN und kein BLE-Eintrag | Konstante 123456 im Programmcode. Die Leermarkierung im Werksdatensatz ist FFFFFFFF. | Die Station zeigt „123456 (Standard)“. Mit Geräteschlüssel speichert die Firmware beim ersten Start den verwendeten Wert verschlüsselt als BLE-Einstellung. |
| Werks-PIN bei der Produktion | Interner STM32-Flash, Bank 1, Seite 6. Sechs Stellen als Zahl, beim Anzeigen mit Nullen aufgefüllt. Der Wert und die Kennung PIN1 sind mit AES-KWP verpackt. | „(Flash)“ bedeutet ausdrücklich gesetzt, auch bei 123456. Eingabe zweimal bei der OTP-Erstbelegung. Leer lassen wählt den Standard, sofern keine Werks-PIN vorliegt. |
| Nachträgliche Erstbelegung | Bei bereits vorhandenem Schlüssel ohne Werks-PIN kann die Station bei leerem OTP die verpackte Werks-PIN einmalig auf Seite 5 ergänzen. | Die gespeicherte BLE-Einstellung bleibt vorrangig. Ab Station 1.9.0 kann der Admin die Werks-PIN separat ändern. |
| Alte Werks-PIN | OTP v1, Offset 16 im jeweiligen 32-Byte-Eintrag, unverschlüsselte Zahl. „(Alt-OTP)“ erscheint ohne vorrangigen Flash-Wert. | Beim ersten aktuellen Vollupdate wird die aktive Alt-PIN bei noch fehlendem Schlüssel übernommen. [OTP aktualisieren](OTP.md) legt optional einen neuen Eintrag ohne PIN an. Der alte bleibt auslesbar. |
| Benutzer-PIN | Externes M24C04-EEPROM, Schlüsselnummer 4 im A/B-Speicher mit zwei 256-Byte-Blöcken. Sechs ASCII-Ziffern, Sicherheitsflags und ein Flag zum Löschen alter Kopplungen ergeben acht Bytes. AES-KWP verpackt sie in 16 Bytes. | Die neueste gültige Konfiguration hat Vorrang. Die Station zeigt weiterhin nur die Werks-PIN. Ein vorheriger Stand kann in der zweiten Kopie verbleiben. |
| Altgerät mit eigener PIN | Im bisherigen EEPROM-Schema 1 lag der Wert im Klartext. | Beim Start mit Geräteschlüssel übernimmt die Firmware die Einstellungen und schreibt beide Kopien verschlüsselt. Ein unterbrochener zweiter Schreibvorgang wird beim nächsten Start nachgeholt. |
| Kopplung ohne PIN im Entwicklungsmodus | Die Sicherheitsflags bestimmen die PIN-Pflicht. | Ein gespeicherter Wert allein sagt nichts darüber aus, ob das Funkmodul bei der Kopplung eine PIN verlangt. |

## Ändern, Koppeln und Zurücksetzen

In der App **Dimmer → Einstellungen → Sicherheit (Kopplungs-PIN)** öffnen, die neue PIN zweimal eingeben und **PIN ändern** wählen. Nach dem Trennen gleicht die Firmware die Einstellung RF_StaticPasskey im Proteus-IV-Funkmodul ab und löscht alte Kopplungen. Auch auf dem Telefon die alte Kopplung entfernen und neu verbinden. Die aktive PIN wird dafür im RAM und im Funkmodul benötigt. Die EEPROM-Verschlüsselung schützt diese Stellen nicht.

Alle drei Werksreset-Stufen des Dimmers entfernen die BLE-Einstellung mit den jeweils ausgewählten weiteren Einstellungen. Beim nächsten Start gilt wieder die Werks-PIN oder, falls diese fehlt, 123456. Ein normaler Neustart, ein Firmwareupdate oder die OTP-Umstellung setzen die persönliche PIN nicht zurück. Bei bekannt gewordener Alt-PIN die persönliche PIN ändern und nach einem Werksreset erneut prüfen.

Ein Etikett ändert keine Geräteeinstellung. Die PIN nur nach Prüfung manuell drucken. Vorschau, Ausdruck und Druckwarteschlange können sie offen zeigen. Der automatische Druck enthält keine PIN.

## Erstes Update und Service

Last abklemmen, Aufdruck prüfen und einmal das neue Vollpaket über SWD mit der aktuellen Station programmieren. Ein reines App-Update reicht für die Umstellung nicht aus. Auch bei Verzicht auf OTP erzeugt die Station einen individuellen Geräteschlüssel. Bei leerem OTP kann eine optionale Werks-PIN mit der Erstbelegung angegeben werden. Im neuen OTP-Eintrag bleibt das PIN-Feld frei. Ohne Geräteschlüssel können keine geänderten PINs gespeichert werden.

**Kein Massenerase, kein generisches Vollimage und keine ältere Station verwenden.** Der Verlust des Schlüssels macht verschlüsselte Einstellungen unlesbar. Die Station prüft vorhandene Schlüsselseiten und spart sie beim erneuten Flashen aus. Sie führt keine Schlüsselsicherung. Bei unerwartetem Inhalt abbrechen und Ursache prüfen. Die alte Firmware kann das neue EEPROM-Format nicht lesen.

## Speicher und Grenzen

* Bank 1, Seite 6 ab 0x0800C000 enthält CPK1, UID, einen zufälligen 128-Bit-Schlüssel und die verpackte Werks-PIN oder eine Leermarkierung. Seite 5 ab 0x0800A000 enthält die veränderliche Werks-PIN. Die öffentlichen Firmwaredateien enthalten hier nur FF.
* Der Bootloader leitet getrennte AES-Schlüssel über FAC1 und BLE1 mit der UID ab. Er übergibt den BLE-Schlüssel und die Werks-PIN im reservierten RAM und aktiviert vor dem App-Start die temporäre HDP-Abdeckung bis Seite 6. Siehe [ST RM0522 Abschnitt 6.5.1](https://www.st.com/resource/en/reference_manual/rm0522-stm32c5xxx-series-advanced-armbased-32bit-mcus-stmicroelectronics.pdf#page=155).
* Der BLE-Eintrag nutzt AES-KWP nach RFC 5649 für acht Bytes inklusive Flags. EEPROM-Format 3 verwendet einen 12-Byte-Kopf und BLE-Schema 2. Die Übernahme alter Klartexte ist für die Migration weiter möglich. Es gibt keinen Schutz vor vollständigem Löschen oder dem Zurückspielen alter Daten.
* SWD bleibt offen. Option Bytes und dauerhafter Ausleseschutz bleiben unverändert. Wer Zugriff auf Debugger, RAM, Produktions-PC oder temporäre CubeProgrammer-Dateien hat, kann Geheimnisse auslesen. Die Station schreibt keine PIN und keinen Schlüssel ins Flashprotokoll. Die Standard-PIN ist öffentlich bekannt und sollte bei der Inbetriebnahme geändert werden.

## Vor Freigabe auf beiden Revisionen prüfen

- [ ] Erststart ohne PIN, BLE-Kopplung mit 123456 und Kaltstart.
- [ ] Separate Erstbelegung mit führender Null und Kopplung mit Werks-PIN.
- [ ] Persönliche PIN setzen, neu starten, erneut flashen und persönliche PIN prüfen.
- [ ] Altgerät mit abweichender persönlicher PIN migrieren und beide EEPROM-Kopien prüfen.
- [ ] Werks-PIN zweimal ändern, Kaltstart und persönliche Kopplung prüfen. Auf einem Testgerät nach BLE-Reset die geänderte Werks-PIN testen und anschließend den Standard prüfen.
- [ ] HDP nach App-Start und erneuten SWD-Zugriff unter Reset prüfen.
