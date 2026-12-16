# Prüfprotokoll · LED-Dimmer Rev. 0.5 und Campertronic

Vorlage vom 16.12.2026. Für jeden Lauf eine Kopie anlegen. Alle Hardwaretests sind offen. Die erste Sitzung umfasst A und die verfügbaren Teile von B. Auch ohne Leistungsteil lassen sich so Kommunikation und Speicherung prüfen.

| Prüfmittel und Ausgangszustand | Eintrag |
|---|---|
| Datum, Prüfer, Board-ID, Foto | |
| Bestückt und geprüft (Versorgung, MCU, J11, EEPROM, BLE, CAN, BTS, K1–K4) | |
| Firmware und Bootloader, Commit, SHA256 der Dateien | 31dcfe0 · 0.2.1 / 1.2.2 · Variante ergänzen |
| App, Commit, Telefon, Betriebssystem | 2.3.0+36 · e3ae251 |
| Labornetzteil, Stromlimit, Last, Messgeräte, CAN-Teilnehmer | |
| Konfiguration vor Test, Ablage für Logs und Messkurven | |

Pro Zeile im letzten Feld OK, Fehler oder blockiert mit Grund, Istwert und Logdatei eintragen. Fehlende Bestückung zählt als blockiert. Bei unerwartetem Einschalten, auffälliger Erwärmung, Versorgungseinbruch oder unklarer Pinbelegung abbrechen und spannungsfrei prüfen. Keine Kurzschlussversuche oder gemeinsame Volllast.

## A · Grundfunktion ohne Last

Nur Rev. 0.5 mit BTS und 8 MHz. Strombegrenztes 12-V-Labornetzteil, SWD und [Debug-UART](DEBUG_UART.md) an J11 mit 3,3-V-Pegeln, ohne Adapter-VCC, 115200 8N1. Für Diagnose die Debug-Variante verwenden. Vor Änderungen vorhandene Einstellungen und Softwarestände sichern.

| ID | Durchführung | Soll | Ergebnis |
|---|---|---|---|
| A1 | Bestückung und Versorgung prüfen, ohne Last starten. Ruhestrom und Versorgungsschienen protokollieren. | Messwerte entsprechen Schaltplan und bestückten Baugruppen. Kein Resetzyklus. | |
| A2 | Startlog, `help`, `stat`, `adc`, `bts` erfassen. Reset wiederholen. | Version stimmt, Konsole reagiert, Ausgänge bleiben bis zur Freigabe gesperrt. | |
| A3 | Überlange Zeile senden, danach Enter und `stat`. Bei RX-Fehler einmal Enter drücken. | Kein unbeabsichtigtes Schalten. Konsole reagiert wieder. Fehlerzähler dokumentieren. | |
| A4 | Bestückte Taster einzeln prüfen, LEDs und Status beobachten. | Richtige Zuordnung, kein Mithalten eines Nachbarkanals. Ausgangssperre bleibt wirksam. | |

## B · Bluetooth und App ohne Last

| ID | Durchführung | Soll | Ergebnis |
|---|---|---|---|
| B1 | Dimmer suchen, koppeln, trennen, App neu starten. | Genau ein Eintrag, vier Kanäle, richtige Versionsanzeige, Wiederverbindung. | |
| B2 | Kanalnamen, Kennlinie, Low-Light, Aktivierung und Startmodus ändern. Speicherung abwarten, Gerät aus- und einschalten und neu auslesen. | Gespeicherte Werte stimmen. Deaktivierter Kanal bleibt auch bei LAST aus. | |
| B3 | PIN mit Testdaten wechseln, alte Kopplung am Telefon entfernen, erneut koppeln. | Neue PIN funktioniert, alte PIN wird abgewiesen. Keine PIN im Prüfprotokoll. | |
| B4 | Füllstandsensor zusätzlich verbinden, zwischen Ansichten wechseln und nur den Dimmer neu starten. | Sensor liefert weiter Daten. Geräte und Einstellungen bleiben getrennt. | |
| B5 | Release und Debug lokal auswählen. Entwicklermodus bei gewählter Debug-Datei ausschalten. | Debug-Auswahl entfällt. Reguläre Hinweise berücksichtigen nur Releases. | |

## C · Ausgangsstufe und CAN

Erst nach A1/A2 und Prüfung des jeweiligen Leistungspfads. Mit einer bekannten kleinen Last an einem Kanal beginnen. Vor Freigabe Startmodus AUS und Sollwert AUS prüfen. **Eine Freigabe kann einen wartenden LAST-Befehl sofort ausführen.** Kanalweise nach [UART-Anleitung](DEBUG_UART.md) freigeben. Messgrenzen vor dem Lauf festlegen. Bei fehlender gültiger Stromprobe schützt die Softwaregrenze nicht zuverlässig.

| ID | Durchführung | Soll | Ergebnis |
|---|---|---|---|
| C1 | Je Kanal AUS, 10 %, 50 %, 100 % Helligkeit und AUS per App. Danach Einzel-, Doppeldruck und Halten testen. | Nur adressierter Ausgang reagiert. Helligkeit folgt der Kennlinie, AUS ist elektrisch aus. | |
| C2 | Bei 200, 1000 und 2000 Hz jeweils 5 %, 50 % und 100 % mit linearer und CIE-Kurve messen. Beide Kanäle jedes BTS einzeln prüfen. | Mittelwert und Spitze getrennt mit Referenz vergleichen. In der Ausphase Spannung und DEN prüfen. | |
| C3 | Bei 1 kHz und 5 % CIE auf kurze Pulse prüfen, dann Helligkeit erhöhen. | Etwa 5,54 µs Puls gegenüber 15 µs Messverzögerung. Ohne gültige Probe Strom unbekannt, kein falscher Nullwert. Bei messbaren Pulsen erholt sich die Anzeige. | |
| C4 | Bei messbarem Puls und kleiner definierter Last eine passende niedrige Testgrenze wählen. Auslösung aufzeichnen. EIN versuchen, Ursache beseitigen, quittieren, separat einschalten. | Nach Startausblendung und zwei gültigen Spitzen über der Grenze Abschaltung. Kein Wiederanlauf durch Quittierung. Andere Kanäle unbeeinflusst. | |
| C5 | Auf terminiertem Testbus über CAN schalten, dann per App und Taster ändern. Fehlerzustand und Rückmeldung am Cerbo vergleichen. | Ausgang, App, CAN und Cerbo stimmen überein. Kein Echo-Schalten. | |
| C6 | Mit aktivem LAST und danach mit deaktiviertem Kanal neu starten. | Vor Freigabe kein Ausgang aktiv. Nach Freigabe nur zulässige Wiederherstellung. | |

Messzeile pro Betriebspunkt kopieren. Toleranz und zulässige Abschaltzeit vor Bewertung eintragen. Ohne festgelegte Grenze bleibt die Messung offen.

| K | Hz / Kurve / % | Puls µs | U aus | I Referenz Ø / Spitze | I FW Ø / Spitze | Grenze / Abschaltzeit | Bewertung |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

## D · Update und Wiederherstellung ohne Last

Erst nach Sicherung der Konfiguration und Prüfung des [SWD-Wiederherstellungswegs](FLASHING.md). Nur passende Rev.-0.5-Dateien verwenden. Vorher und nachher Version und Prüfsumme dokumentieren. Werksreset zuletzt und nur auf dem Testgerät.

| ID | Durchführung | Soll | Ergebnis |
|---|---|---|---|
| D1 | Beschädigte Kopie einer Update-Datei in der App öffnen. | Ablehnung vor dem Löschen. Gerät bleibt bedienbar. | |
| D2 | BLE-Update durchführen, danach CAN-Update separat wiederholen. | Jeweils richtige Version, Einstellungen erhalten, Bootloader unverändert. Release-App ohne Debug-Konsole. | |
| D3 | Je Transport einmal während der Datenübertragung abbrechen. Wieder verbinden und vollständiges Update wiederholen. | Kein Start eines unvollständigen Images. Bootloader erreichbar, regulärer Neustart nach erfolgreicher Wiederholung. | |
| D4 | Testeinstellungen sichern. Werksreset B prüfen, anschließend Testkonfiguration wiederherstellen. | Name, NMEA-Konfiguration und Kopplung zurückgesetzt. Kanalparameter bleiben erhalten. | |

Abschluss: Last abtrennen, Ausgänge AUS, Testfreigaben durch Reset aufheben. Abweichungen mit ID, Reproduktionsschritten und Log verlinken. Nach Korrektur betroffene Gruppe wiederholen. Diese Prüfung gilt ausschließlich für Rev. 0.5.
