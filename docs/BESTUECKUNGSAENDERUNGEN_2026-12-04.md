# Bestückungsänderungen: Sense-Pfade

> **Überholt durch Rev 0.6 (06.12.2026, Variante A):** R18/R20 = 1,8 kOhm 1 % 0603 >= 0,2 W Anti-Surge, R50/R51 entfallen, BAT54S (D23/D24) klemmt IS_A_ADC/IS_B_ADC gegen 3V3/GND. Firmware erkennt Fehler über ADC-Sättigung (>= ca. 3,0 V). Maßgeblich sind CAN_LEDDIMMER/README.md (Abschnitt Rev 0.6) und der Schaltplan Rev 0.6. Die 1,2-kOhm-Variante unten ist nur noch Historie.

Status 2026-12-06: Im KiCad-Schaltplan umgesetzt. PCB, exportierte BOM und Fertigungsdaten noch nicht nachgezogen; keine Hardwarefreigabe.

| Referenz | Bisher | Ziel |
|---|---|---|
| R18, R20 | 180 Ohm | 1,2 kOhm, 1 %, geeignete Belastbarkeit; 0,5 W als Ausgangspunkt |
| R17, R19 | 4,7 kOhm | 4,7 kOhm, 1 % bestätigen |
| R50, R51 (neu) | Nicht vorhanden | Je 1 kOhm, 1 %, von IS_A_ADC bzw. IS_B_ADC nach GND, parallel C1/C2 |
| C1, C2 | 1 nF | Zunächst beibehalten; digital mitteln |

Keine einfachen 180-Ohm-gegen-1,2-kOhm-Tausche ohne die zusätzlichen Spannungsteiler-Widerstände. Footprints und Temperatur-Derating der Sense-Widerstände prüfen. Dimensionierung und Grenzen stehen in ../REVIEW_STROMMESSUNG_2026-12-04.md. Reale Bestückung, Sense-/ADC-Pegel auch bei Fault, Versorgungsausfall und Transienten sowie Messfehler testen. Vorher kein Leistungstest durch die Firmware.

Umgesetzt am 2026-12-06 in `CAN_LEDDIMMER/LED Outputs.kicad_sch`:
- R18/R20: 1.2k, Tolerance=1%, Power=0.5 W, Footprint `Resistor_SMD:R_2010_5025Metric`, PACKAGE_SIZE=2010. Konkrete 0,5-W-Bauteile und Temperatur-Derating noch bei der BOM-Auswahl prüfen.
- R17/R19: Wert 4.7k unverändert, Tolerance=1% ergänzt.
- R50/R51: 1k, Tolerance=1%, Power=0.1 W, Footprint `Resistor_SMD:R_0603_1608Metric`, parallel C1/C2 von IS_A_ADC/IS_B_ADC nach GND.
- C1/C2 unverändert 1nF.

Prüfung: ERC vor/nach Änderung jeweils 0 Verstöße. Vollständiger Netzlistenvergleich: bisherige Pin-Netz-Zuordnungen unverändert; nur R50/R51 an die vorgesehenen Netze ergänzt. Beide Schaltungsausschnitte visuell geprüft.

Offen: PCB muss insbesondere die größeren R18/R20-Footprints und die beiden zusätzlichen Widerstände übernehmen. Danach BOM, Revision, Review und Fertigungsdaten gemeinsam aktualisieren. Bestehende Gerberdaten enthalten diese Änderung nicht.
