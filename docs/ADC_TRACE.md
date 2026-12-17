# Messung über BLE auf Rev. 0.6.1

In der Dimmeransicht öffnet das Diagrammsymbol die Messung. Die App zeigt es nur bei GET_INFO mit Capability Bit 7 an. VIN 1 und VIN 2 messen die Eingänge. CH1 bis CH4 zeigen den Momentanstrom einschließlich PWM-Pausen. Die Werte beruhen auf den nominalen Umrechnungen der Firmware.

## Zeitauflösung

Die Einzelaufnahme übernimmt jeden vollständigen ADC1/ADC2-Scan des nächsten Messfensters, auch bei ausgeschalteten Ausgängen. Dauer etwa eine PWM-Periode (0,5 bis 5 ms), maximal 512 Punkte. Die Firmware lässt zwischen den Scans keine zusätzliche Wartezeit. Alle sechs Eingänge bleiben im Scan für die Stromüberwachung. TIM8 liefert die Zeiten am Scanende, gerundet auf ganze µs durch Abschneiden. Der Abtastzeitpunkt der einzelnen ADC-Ränge liegt etwas früher. Die Zeitachse beginnt beim ersten Punkt. Die App berechnet die mittlere Rate aus Punktzahl und Zeitdifferenz. Der BLE-Transfer beginnt nach der Aufnahme.

Die App fragt im Abstand von mindestens 50 ms die Intervallminima und -maxima ab. BLE-Latenz und Messfenster begrenzen die tatsächliche Rate. Eine zeitgesteuerte Aufnahme stoppt nach 10, 30 oder 60 Sekunden. Live schiebt das Zeitfenster weiter. Die optionale Glättung der Spannungsminima verändert weder die Messwerte noch die angezeigten Extremwerte. Kurze Ereignisse zwischen Messfenstern können fehlen. Die Zeitmarke bezeichnet den Beginn des letzten Messfensters im Intervall. Bei laufender PWM wird ungefähr alle 10 ms eine Periode erfasst, sonst ein einzelner Scan. Die Kurven verbinden Extremwerte aufeinanderfolgender Intervalle. Der genaue Zeitpunkt und die Dauer eines Einbruchs innerhalb eines Intervalls sind unbekannt.

Einzelaufnahme für die Form wiederkehrender Signale, Live für längere Beobachtung. Beide können seltene kurze Ereignisse verpassen. Für eine lückenlose Erfassung wäre eine kontinuierliche ADC-Aufnahme mit DMA, Ringpuffer und Schwellwerttrigger zu prüfen.

## Protokoll

Opcode 0x33 im bestehenden BLE-Protokoll. Alle Mehrbytewerte little endian. Die erste Zahl ist der Unterbefehl. Quelle 0/1 ist VIN 1/2, 2 bis 5 sind CH1 bis CH4.

| Argumente | Antwortdaten bei Erfolg |
|---|---|
| 0, Quelle | Sitzungs-ID u8 für Einzelaufnahme |
| 1, Quelle | Sitzungs-ID u8 für Live |
| 2, ID, Punktindex u16 | Gesamtzahl u16, dann Paare aus Zeit µs u16 und mV bzw. mA u16 bis zur Nutzlastgrenze |
| 3, ID | Zeit ms u32, Minimum u16, Maximum u16. Setzt die Extremwerte zurück |
| 4, ID | leer, beendet die Sitzung |

BUSY bis Daten vorliegen. Neue Starts ersetzen die Sitzung. Live endet nach 200 Messfenstern ohne Abruf. Bei verlorener Liveantwort bricht die App ab.

## Prüfung auf der Platine

1. VIN gegen Referenzmessgerät und alle vier Stromkanäle mit bekannter Last vergleichen.
2. Bei 200, 1000 und 2000 Hz mit und ohne eingeschaltete Ausgänge Dauer, Punktzahl, Abstände und Spitzenwerte mit Oszilloskop vergleichen. Unter BLE- und CAN-Last wiederholen.
3. Wiederholte definierte Spannungseinbrüche zeitversetzt zur PWM einspeisen. Erkennungsquote und Einfluss des analogen Eingangsfilters erfassen. Überstromerkennung und Abschaltzeit mit und ohne Messung vergleichen.
4. Kleine BLE-Nutzlast, Abbruch, Trennung, Wiederverbindung und erneute Messung prüfen.
