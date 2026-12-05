# Bestückungsänderungen: Sense-Pfade

Status: festgehaltener Entwurf für 5 A je Kanal, noch nicht in KiCad/BOM umgesetzt oder auf Hardware freigegeben.

| Referenz | Bisher | Ziel |
|---|---|---|
| R18, R20 | 180 Ohm | 1,2 kOhm, 1 %, geeignete Belastbarkeit; 0,5 W als Ausgangspunkt |
| R17, R19 | 4,7 kOhm | 4,7 kOhm, 1 % bestätigen |
| Zwei neue Widerstände, Referenzen noch vergeben | Nicht vorhanden | Je 1 kOhm, 1 %, von IS_A_ADC bzw. IS_B_ADC nach GND, parallel C1/C2 |
| C1, C2 | 1 nF | Zunächst beibehalten; digital mitteln |

Keine einfachen 180-Ohm-gegen-1,2-kOhm-Tausche ohne die zusätzlichen Spannungsteiler-Widerstände. Footprints und Temperatur-Derating der Sense-Widerstände prüfen. Dimensionierung und Grenzen stehen in ../REVIEW_STROMMESSUNG_2026-12-04.md. Reale Bestückung, Sense-/ADC-Pegel auch bei Fault, Versorgungsausfall und Transienten sowie Messfehler testen. Vorher kein Leistungstest durch die Firmware.

Nach Umsetzung PCB, Schaltplan, BOM, Revision, Review und Fertigungsdaten gemeinsam aktualisieren. Dafür wurde in diesem Schritt keine Änderung vorgenommen.
