# LED-Dimmer 2001 · Firmware

Hier gibt es die fertige Firmware für den LED-Dimmer 2001. Der Quellcode ist nicht öffentlich.

- **[Aktuelle Version](https://github.com/djalex95/LED_DIMMER_FW/releases/latest)** mit Änderungen, Hinweisen und Prüfstand

**Nur für Platinen der Rev. 0.6.1.** Erstmuster, keine Serienfreigabe.

## Aktualisieren

Am einfachsten geht es mit der App Campertronic: Dimmer verbinden, dann in den Einstellungen das **Firmware-Update** öffnen. Die App findet die passende Datei selbst und prüft sie vor dem Aufspielen.

**Vorher die Lasten abklemmen.** Ab 0.3.13 kann ein eingeschalteter Kanal direkt nach dem Update wieder angehen.

## Dateien

| Datei | Zweck |
|---|---|
| `LED_Dimmer_hw061_app_v….ldimg` | Firmware für das Update über Bluetooth oder CAN |
| `SHA256SUMS.txt` | Prüfsumme |

Am Cerbo gehört der [Treiber dbus-n2k-dimmer](https://github.com/djalex95/dbus-n2k-dimmer/releases/latest) dazu.

## Datenschutz

Die [Datenschutzerklärung](https://djalex95.github.io/LevelSensor-App/datenschutz/) der App beschreibt auch die Suche nach Updates.
