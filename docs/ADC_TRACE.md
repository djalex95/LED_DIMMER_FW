# Messung über BLE auf Rev. 0.5

VIN 1 und VIN 2 unterstützen außerdem die Aufnahme einer PWM-Periode mit bis zu 512 Punkten. Keine Einzelstrommessung pro Ausgang. Messfenster je nach PWM etwa alle 10 bis 60 ms.

Die App fragt im Abstand von mindestens 50 ms die Intervallminima und -maxima ab. BLE-Latenz und Messfenster begrenzen die tatsächliche Rate. Eine zeitgesteuerte Aufnahme stoppt nach 10, 30 oder 60 Sekunden. Live schiebt das Zeitfenster weiter. Die optionale Glättung der Spannungsminima verändert weder die Messwerte noch die angezeigten Extremwerte. Kurze Ereignisse zwischen Messfenstern können fehlen.
