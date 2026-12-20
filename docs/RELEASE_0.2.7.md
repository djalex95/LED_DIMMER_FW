# LED Dimmer 2001 · Rev. 0.5 · 0.2.7

Nur für die Platinenrevision 0.5 (BTS7020). Für Rev. 0.6.1 gilt die separate 0.3.x-Reihe.

- Gemeinsame NMEA2000-Bibliothek f7cd7b1. Bei blockiertem Sender bleiben aktuelle Kanal- und Messwerte vorgemerkt. Antworten und Updates behalten ihre Reihenfolge.
- Mit der Entwicklungsvariante am gemischten Bus geprüft. Dimmer auf Bank 0, CAN Relay 2002 auf Bank 1 und GX-Treiber 1.15. Die Zuordnung vor dem Schalten prüfen.
- App 0.2.7, Bootloader 1.2.6. Das CAN- oder BLE-Update ersetzt nur die Anwendung. Bei älteren Bootloadern die Hinweise in docs/PIN.md beachten. Nach Migration des EEPROM-Formats kein Downgrade.
- Standarddateien ohne UART, Entwicklungsvarianten mit -dev und UART. Die Freigabesperre der Leistungsausgänge bleibt aktiv. Vor dem Flashen Lasten trennen. Keine Freigabe für unbeaufsichtigten Lastbetrieb.
