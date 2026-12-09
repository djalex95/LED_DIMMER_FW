# Arbeitsstand LED_DIMMER_FW

Stand: 09.12.2026. Laufender Arbeitsstand; Funktionsumfang und bewusste Grenzen stehen in der `README.md`, Details unter `docs/`.

## Git

- `main` = `80b5508` („Bestückungsänderungen Sense: 1,2k-Variante als durch Rev 0.6 überholt markiert“), gepusht; keine offenen Änderungen.
- Versionen (einzige Quelle `app/include/dimmer_version.h`): App 0.2.0, Bootloader 1.1.0. Release-Workflow: `.github/workflows/release.yml`, Ablauf in `docs/RELEASE.md`.

## Abhängigkeiten

- NMEA2000-STM32 wird als Nachbarordner `../NMEA2000-STM32` eingebunden (`firmware.cmake`), CI-Referenz `tools/ci/nmea2000.ref` = `5572a94`.
- Die Bibliothek steht inzwischen auf `24b249d` (Tag v0.2.0). Lokal baut die Firmware gegen den Arbeitsstand des Nachbarordners, die CI gegen `5572a94` – bei Gelegenheit angleichen.
- Hardware: `../CAN_LEDDIMMER` (STM32C552RET6, Rev 0.6).

## Letzte Prüfung

- Validierung 05.12.2026: `docs/VALIDATION_2026-12-05.json`, `docs/VALIDATION_CAN_2026-12-05.json`. In dieser Sitzung (09.12.) nicht erneut gebaut oder getestet.

## Offene Punkte

1. Leistungsfreigabe: STM32-Ausgabeanbindung akzeptiert nur OFF; ADC/DMA-, PWM- (TIM8) und BTS-Treiber (IN/DEN/DSEL) fehlen.
2. Strommessung an Hardware Rev 0.6 anpassen: R_SENSE 1,8 kΩ, k_ILIS typ. 3700, BAT54S-Klemmung; Fehlerschwelle ADC ≥ ca. 3,0 V; Kalibrierung pro Kanal (siehe Hardware-README „Rev 0.6 – Strommessung“).
3. Schutzkonzept vor Leistungsfreigabe: direkter Abschaltpfad, Reaktionszeiten, Fault-Reset gegen aktive Fehler, Watchdog.
4. BLE-Router (Proteus-IV) und vollständiger Update-Bootloader (Flash-/CAN-/BLE-Adapter).
5. FreeRTOS rein statisch konfigurieren (IOC2 erlaubt derzeit dynamische Allokation).
6. NMEA2000-Referenz auf v0.2.0 (`24b249d`) anheben und testen.
7. Erste Hardwaretests über Debug-UART J11 (115200 8N1), sobald Platine bestückt.
