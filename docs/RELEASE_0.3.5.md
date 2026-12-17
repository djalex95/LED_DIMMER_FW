# LED-Dimmer 2001 · Rev. 0.6.1 · App 0.3.5 · Bootloader 1.3.4

Lokaler Prüfstand. Elektrische Abnahme der neuen Platine und Freigabe aller vier Ausgänge stehen aus.

- BLE-Messungen und gemeinsame Low-Light-Einstellung. Bestehende unterschiedliche Werte bleiben bis zur Vereinheitlichung erhalten.
- Cerbo-Treiber 1.14 kann Kanäle deaktivieren. Bei CAN-Op 5 lässt 0xFFFF den Low-Light-Wert unverändert.
- Geschützte PIN-Ablage. Bei älteren Bootloadern zuerst das passende Vollpaket nach docs/PIN.md prüfen. Das BLE-Image allein aktualisiert den Bootloader nicht.
- Kein Downgrade nach dem Speichern im neuen EEPROM-Format. Nur Dateien für diese Platinenrevision verwenden. Dateien mit -dev sind Entwicklungsvarianten mit UART.
