# Klärung Strommessung und Mittelwertanzeige

Stand 04.12.2026. Ergänzung zum Anforderungsreview. Hardware und Code unverändert. Untersuchung der PCB-Netze und des Herstellerdatenblatts, noch keine Messung auf der bestückten Platine.

## Verbindliche Anforderung

Angezeigt und über CAN/BLE gemeldet wird der zeitlich gemittelte, tatsächlich gemessene Laststrom jedes Kanals. Beispiel: reale Rechteckstrompulse mit 5 A während EIN und 0 A während AUS bei 50 % ergeben 2,5 A Mittelstrom. Bei anderer Lastkennlinie gilt deren realer Stromverlauf.

Kein Ermitteln des Anzeigestroms aus PWM-Duty, Sollhelligkeit oder einem einmal gemessenen Vollaststrom. Die PWM darf zur Messzeitplanung verwendet werden, aber nicht als Faktor zur Berechnung des Stromwerts. Kein RMS-Wert und kein einzelner Einschaltstrom als Ersatz für den Mittelwert. Stromunabhängiger Sense-Offset und Verstärkungsfehler dürfen anhand einer Kalibrierung korrigiert werden.

## Tatsächlich vorhandene Schaltung

- Q1 IS → R18=180 Ohm nach Modul-GND; R17=4,7 kOhm in Reihe zum PC2-ADC; C1=1 nF von ADC nach GND.
- Q2 IS → R20=180 Ohm nach Modul-GND; R19=4,7 kOhm in Reihe zum PC3-ADC; C2=1 nF von ADC nach GND.
- Keine externe Klemmdiode an diesen beiden ADC-Netzen in der aktuellen PCB-Netzliste gefunden. Die BTS-GND-Widerstände R47/R48 sind je 47 Ohm; sie sind nicht die Sense-Widerstände.
- Q7/Q8 bilden den vorgeschalteten Verpolschutz der Versorgungsschienen. Auch bei zulässiger Anwendung der reduzierten Sense-Untergrenze reicht 180 Ohm nicht.

## Herstellerbefund

Infineon verlangt RSENSE >820 Ohm oder >400 Ohm bei zentralem Verpolschutz; typisch 1,2 kOhm. Der Fehler-Sensestrom reicht bis 10 mA, der Sättigungsstrom bis 15 mA. Das typische Stromübersetzungsverhältnis beträgt 3700. Das Sense-Signal hat lastabhängige Verzögerungen, bis 400 us beim Lastwechsel mit kleinem Strom, und wird zwischen zwei Kanälen umgeschaltet. Quelle: [BTS7020-2EPA Rev. 1.11, Kapitel 9](https://www.infineon.com/assets/row/public/documents/10/49/infineon-bts7020-2epa-datasheet-en.pdf).

**Ergebnis: 180 Ohm ist keine datenblattkonforme Sense-Auslegung.** Die 4,7 kOhm zum ADC addieren sich nicht zum RSENSE: Beim hochohmigen ADC fließt der Sense-Strom hauptsächlich durch 180 Ohm nach GND. Ein Softwarefilter behebt diese Abweichung nicht.

## Warum ein bloßer Widerstandstausch nicht genügt

Eigene Überschlagsrechnung aus obigen Herstellerwerten:

| RSENSE | Spannung bei 5 A und k=3700 | Bei 10 mA Fehlerstrom | Bei 15 mA Sättigungsstrom |
|---|---:|---:|---:|
| 180 Ohm | 0,243 V | 1,8 V | 2,7 V |
| 470 Ohm | 0,635 V | 4,7 V | 7,05 V |
| 1 kOhm | 1,351 V | 10 V | 15 V |

Spannungen sind ideale R*I-Werte; die reale Sense-Compliance begrenzt gegebenenfalls. Schon die Rechnung zeigt: 470 Ohm oder 1 kOhm ohne weitere Schutz-/Skalierungsprüfung ist keine freigegebene Änderung für den 3,3-V-ADC. 4,7 kOhm begrenzen eventuellen Klemmstrom, skalieren aber ohne Gegenwiderstand keine Gleichspannung herunter. Auf interne MCU-Klemmen nicht ohne Prüfung der konkreten Pin-Injection-Grenzen, Versorgungsausfall und Rückspeisung vertrauen.

Vorgeschlagene Richtung: RSENSE datenblattkonform wählen, danach einen definiert dimensionierten ADC-Teiler und/oder geeigneten Klemm-/Pufferpfad vorsehen. Ein zusätzlicher Teiler belastet den Sense-Knoten: effektiven Abschluss RSENSE parallel zum Teiler mitrechnen. Nicht nur normalen Laststrom, sondern Fehlerstrom, Toleranzen, maximale Versorgung und abgeschaltete MCU prüfen. Ohne festgelegten maximalen Kanalstrom und ADC-Schutzkonzept gebe ich noch keine neue Bestückung frei.

## Reicht der vorhandene Tiefpass?

Nein, nicht als PWM-Mittelwertfilter. Für die vorhandene Schaltung liegt die Zeitkonstante näherungsweise bei (4700+180) Ohm * 1 nF = 4,88 us, die Grenzfrequenz bei etwa 32,6 kHz. Bei 1 kHz bleibt die Grundwelle nahezu ungedämpft. Der Filter reduziert schnelle Störungen, bildet aber keinen ruhigen Laststrom-Mittelwert.

Ein größerer analoger Tiefpass könnte PWM glätten. Allerdings teilen sich zwei Kanäle den Sense-Ausgang und den Filter: Nach jeder DSEL-Umschaltung enthält der Kondensator zunächst den vorherigen Kanal. Je träger der Tiefpass, desto länger die notwendige Wartezeit. Ein gemeinsamer Tiefpass liefert nicht automatisch zwei unabhängige Kanalwerte.

## Empfohlener Messansatz zur Erprobung

1. Sense-/ADC-Beschaltung korrigieren bzw. freigeben, bevor Messwerte als belastbar gelten.
2. DEN für Messung stabil halten; DSEL in zusammenhängenden Messblöcken auf einem Kanal lassen. Nach Umschalten Sense- und Filter-Einschwingen abwarten, diese Samples vollständig verwerfen.
3. Gleichmäßig getaktete ADC-Samples über ganze PWM-Perioden erfassen, einschließlich EIN- und AUS-Anteilen. Keine ausschließliche Abtastung der Einschaltmitte. Timer/DMA und eine genügend hohe Abtastrate verwenden; Rate aus minimaler Pulsbreite und ADC-Zeitbudget bestimmen. Aliasfehler durch stets gleiche Einzelphase vermeiden.
4. Mittelwerte pro Kanal getrennt bilden: Summe der kalibrierten gleichabständigen Stromsamples geteilt durch deren Zahl. Bei ungleichen Abständen zeitgewichtet integrieren. Fehlende Messzeiten während DSEL-Wechsel nicht als Nullstrom zählen.
5. Darauf optional einen digitalen Tiefpass pro Kanal setzen. Startvorschlag: ungefähr 200 ms Glättung und 2-Hz-Telemetrie; Reaktionszeit und Fehlergrenze am Prüfstand festlegen. Kanalwerte tragen Zeitstempel und Qualitätsstatus.
6. Diagnose-/Fault-Samples niemals als Laststrom mitteln. Schnellen Diagnosepfad vom langsamen Anzeigefilter trennen; ein weggegätteter Fehler darf keine verzögerte Abschaltung verursachen.

Das Verfahren benutzt den gemessenen Verlauf, nicht Duty*Vollaststrom. Ein nachgeschalteter Tiefpass kann jedoch systematische Verzerrungen des BTS-Sense-Signals nicht rückgängig machen. Deshalb kann eine bestimmte Genauigkeit bei 5 % oder kleinen Lasten nicht allein aus dem Filterkonzept zugesichert werden. Ein ideal linearer Tiefpass erhält den Mittelwert; noch offen ist, wie gut der tatsächliche Sense-Ausgang diesen über den gewünschten Betriebsbereich wiedergibt.

## Nachweis und Konsequenz

Auf jedem Kanal mit Referenz-Shunt/Strommessgerät vergleichen: 0/5/10/25/50/75/100 %, verschiedene Lastströme und beide Versorgungsschienen; auch unterschiedliche Helligkeit beider Kanäle eines BTS. Relevante PWM-Frequenzgrenzen, DSEL-Übersprechen, Temperatur, Lastsprünge und Fault-Zustände testen. Oszilloskopaufnahme von echtem Laststrom und Sense-Spannung zeigt, ob die Pulsflächen proportional bleiben.

Bei 50 % und realen 5-A-Rechteckpulsen müssen ungefähr 2,5 A innerhalb der vereinbarten Toleranz angezeigt werden. Bei unzureichender BTS-Messqualität: UNAVAILABLE/ungültig melden oder einen separaten geeigneten Messpfad (z.B. Shunt plus Verstärker je Kanal) vorsehen. Kein stiller Rückfall auf PWM-basierte Schätzung.

## Noch benötigte Festlegungen

- Maximaler Dauer-/Pulsstrom je Kanal und Summe je Versorgung, kleinster interessierender Strom, Spannungsbereich.
- Gewünschte Anzeigeauflösung, zulässiger Fehler und Reaktionszeit; insbesondere bei 5 % Helligkeit.
- Sind die Platinen schon mit 180 Ohm bestückt und sind Bauteiltausch/Nacharbeit möglich? PCB-Dateiwert und reale Bestückung sind nicht automatisch gleich.
- Grenzwerte und Rücksetzverhalten für Überstrom, Unterspannung und BTS-Sammelfehler.

Bootloader-Konzept wurde vom Nutzer akzeptiert. Für die übrigen offenen Firmwareentscheidungen gelten weiterhin die Taster-/Startpolitik-/Kommunikationsfragen im Hauptreview.

## Konkretisierung für 5 A je Kanal und verriegelte Abschaltung

Nutzerfestlegung: maximal 5 A pro Kanal. Filteränderungen sind möglich. Die Summe je Versorgung und genaue Abschaltschwelle/-zeit sind noch nicht festgelegt. Aus 5 A je Kanal folgt keine Freigabe der Platine für viermal 5 A gleichzeitig.

### Berechneter Bestückungsvorschlag, noch nicht umgesetzt

| Bauteil | Änderung |
|---|---|
| R18, R20 | 180 Ohm auf 1,2 kOhm, 1 % |
| R17, R19 | 4,7 kOhm beibehalten, 1 % für die Rechnung |
| Neu je ADC-Pfad | 1 kOhm, 1 %, vom ADC-Knoten nach GND, parallel zum Filterkondensator |
| C1, C2 | Zunächst 1 nF behalten; Mittelwert digital bilden |

Schaltung je Pfad:

```text
BTS IS ----+---- 4,7 kOhm ----+---- STM32 ADC
           |                 |
         1,2 kOhm          1 kOhm
           |                 |
          GND               GND
                             |
                 1 nF zusätzlich ADC–GND
```

Die letzte Kondensatorzeile bezeichnet eine eigene Parallelschaltung, keine Reihenschaltung zum 1-kOhm-Widerstand.

Eigene Berechnung für hochohmigen ADC:

- Effektiver Sense-Abschluss: 1,2 kOhm parallel (4,7+1) kOhm = 991,3 Ohm; ungünstig bei 1 % jeweils mindestens 981,4 Ohm. Damit auch oberhalb der strengeren 820-Ohm-Untergrenze.
- Übertragungswiderstand IS-Strom → ADC-Spannung: 1200*1000/(1200+4700+1000) = 173,913 Ohm.
- Bei 5 A und typischem Sense-Verhältnis 3700: etwa 0,235 V ADC. Bei realen idealen 5-A-Pulsen mit 50 % wäre der Spannungsmittelwert etwa 0,1175 V, vorbehaltlich Sense-Dynamik.
- Bei 10 mA Sense-Fehlerstrom: etwa 1,739 V; bei 15 mA Sense-Sättigungsstrom: 2,609 V nominal, maximal 2,671 V bei allen 1-%-Widerstandsecken. Diese Betrachtung gilt für den Datenblattbereich der angesetzten Sense-Ströme, nicht beliebige Transienten oder jeden Fehler der Leiterplatte.
- Am 1,2-kOhm-Sense-Widerstand können dabei knapp 0,19 W entstehen. Keine gewöhnliche 0,1-W-Bestückung verwenden. 0,25 W reicht nur mit nachgewiesenem Temperatur-Derating; ein geeignetes 0,5-W-Bauteil ist der robustere Ausgangspunkt und kann eine Footprintänderung benötigen.
- Bei 3,3 V / 12 Bit entspricht ein ADC-LSB ungefähr 17 mA Laststrom. Oversampling verbessert Rauschen, nicht automatisch absolute Genauigkeit. Diese einfache passive Lösung priorisiert Fehlerpegelreserve und korrekten Sense-Abschluss, nicht volle ADC-Aussteuerung bei 5 A.

Die neuen 1-kOhm-Widerstände reduzieren den ADC-Quellwiderstand auf etwa 855 Ohm. Mit 1 nF ergibt das rund 186 kHz Grenzfrequenz. Der RC dient nur der schnellen Entstörung; Sample-Time, Aliasunterdrückung und digitale Mittelung sind passend auszulegen. Ein Wechsel zu 1 uF ergäbe ungefähr 186 Hz und rund 5,9 ms Einschwingzeit bis 0,1 % nach einem Kanalwechsel. Das wäre eine andere Messstrategie, verzögert aber denselben Diagnosepfad. Daher vorerst keinen großen Kondensator als alleinige Lösung einsetzen.

Vor Bauteilfreigabe verbleiben: konkrete Widerstands-MPN und Derating, Versorgung/Toleranzen, zulässige Sense-Ströme außerhalb der tabellierten Bedingungen, Ein-/Ausschaltreihenfolge und ADC-Pegel bei ausgeschalteter MCU, Transienten sowie Messprüfung. Der Spannungsteiler ist keine universelle Überspannungsschutzschaltung. Betriebsspannung und Analoggrenzen des STM32 prüfen: [STM32C55xxx Datenblatt](https://www.st.com/resource/en/datasheet/stm32c552rc.pdf). Normale ADC-Werte müssen zur tatsächlichen Referenz passen; absolute Grenzwerte sind kein Messbereich.

### Überstromschutz getrennt von Anzeige

Der BTS-interne Kurzschlussschutz liegt deutlich oberhalb 5 A und besitzt eigene Retry-Mechanismen. Er ersetzt keinen präzisen 5-A-Kanalschutz. Quelle: [Infineon BTS7020-2EPA, Kap. 8](https://www.infineon.com/assets/row/public/documents/10/49/infineon-bts7020-2epa-datasheet-en.pdf).

Anforderung: schnelle, ungeglättete Mess-/Diagnoseauswertung für Fehler; davon getrennt langsame Mittelwertanzeige. Die Einzelkanal-Abtastung über den Multiplexer begrenzt die Reaktionszeit. Mit Software lässt sich keine verzögerungsfreie harte 5-A-Strombegrenzung garantieren. Einschaltstrom, Sense-Toleranz, Fehlerentprellung und zulässige Abschaltzeit müssen zur tatsächlichen Last passen. Falls eine garantierte harte Stromgrenze verlangt wird, ist ein eigener Hardware-Schutzpfad erforderlich.

Bei Überstrom/Fault: sofort nach Erkennung PWM=0 und zugehörigen BTS-Kanal aus, Fehler verriegeln, ERR setzen, Ereignis mit Kanal und Ursache an CAN/BLE. Keine automatische Wiederfreigabe durch Timeout oder normale SET_ON-/Dimmkommandos. Andere Kanäle bleiben aktiv, sofern kein gemeinsamer Versorgungs-/Treiberfehler betroffen ist.
