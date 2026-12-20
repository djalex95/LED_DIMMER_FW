# LED-Dimmer 2001 · Rev. 0.6.1 · App 0.3.6 · Bootloader 1.3.5

Erstmuster ohne Serienfreigabe. Elektrische Abnahme der neuen Platine und Freigabe aller vier Ausgänge stehen aus.

- App und Bootloader verwenden NMEA2000-STM32 f7cd7b12b38dc91de172eaeb9a57a4808cde98af wie Dimmer Rev. 0.5 und Relaiskarte. Bei blockiertem Versand bleibt pro Kanal der aktuelle periodische Messwert vorgemerkt. Explizite Anfragen behalten Platz in der Warteschlange.
- Nur für Rev. 0.6.1. Das App-Image erfordert mindestens Bootloader 1.3.4. CAN und BLE ersetzen nur die App. Für Bootloader 1.3.5 das passende SWD-Vollpaket verwenden.
- Lokal je 14 Hosttests in Debug und Release sowie vier NMEA-Tests bestanden. Beide ARM-Varianten gebaut und sechs Paketdateien geprüft. SWD, Kaltstart, CAN-Ausfall und Wiederanmeldung am Cerbo auf dieser Revision noch prüfen.
- BLE-Messungen und gemeinsame Low-Light-Einstellung. Bestehende unterschiedliche Werte bleiben bis zur Vereinheitlichung erhalten.
- Cerbo-Treiber ab 1.14 kann Kanäle deaktivieren. Bei CAN-Op 5 lässt 0xFFFF den Low-Light-Wert unverändert.
- Geschützte PIN-Ablage. Bei älteren Bootloadern zuerst das passende Vollpaket nach docs/PIN.md prüfen. Das BLE-Image allein aktualisiert den Bootloader nicht.
- Kein Downgrade nach dem Speichern im neuen EEPROM-Format. Nur Dateien für diese Platinenrevision verwenden. Dateien mit -dev sind Entwicklungsvarianten mit UART-Startausgabe des Bootloaders. Die App enthält keine J11-Konsole.
