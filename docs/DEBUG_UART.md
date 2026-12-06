# Debug-UART (J11) – Hilfe für die ersten Hardwaretests

Stand 06.12.2026, App 0.2.0-dev, Bootloader 1.1.0-dev. Nur in Debug-Builds; ein Release (`DIMMER_RELEASE=ON`, GitHub-Workflow) enthält den Code nicht.

## Anschluss

| J11 | Signal | MCU |
|---|---|---|
| 1 | GND | GND |
| 2 | TX (Dimmer sendet) | PA2, USART2_TX |
| 3 | RX (Dimmer empfängt) | PA3, USART2_RX |

- USB-UART-Adapter mit **3,3-V-Pegel** (kein 5 V, kein RS-232): Adapter-RX an J11-2, Adapter-TX an J11-3, GND an J11-1. Den Adapter **nicht** über seinen VCC-Pin versorgen lassen.
- Terminal: **115200 Baud, 8N1**, keine Flusssteuerung, Zeilenende CR oder CR+LF (z. B. PuTTY, Tera Term, VS-Code „Serial Monitor“).
- Zeichen werden zurückgeschickt (Echo), Backspace funktioniert. Max. 48 Zeichen je Zeile.

## Ein- und Ausschalten

- CMake-Option `DIMMER_DEBUG_UART` (Standard **ON**). Bei `DIMMER_RELEASE=ON` immer aus; ein Versuch, beides zu setzen, bricht den Build mit `#error` ab.
- Abschalten im Debug-Build: `-DDIMMER_DEBUG_UART=OFF` (gilt für App und Bootloader).

## Bootloader: Startzeilen

Direkt nach dem Reset, blockierend, ca. 5–8 ms (bei 48 MHz Resettakt):

```
LED-Dimmer Bootloader 1.1.0-dev
App 0.2.0 gueltig -> Start
```

oder statt der zweiten Zeile eine der folgenden:

| Ausgabe | Bedeutung |
|---|---|
| `Taster BTN4 gedrueckt -> Update-Modus (CAN)` | Recovery per Taster 4 |
| `Update-Anforderung der App -> Update-Modus (CAN)` | ENTER per CAN (TAMP "LDUP") |
| `Flash-ECC-Fehler -> Update-Modus (CAN)` | Doppel-ECC beim letzten Lauf |
| `kein gueltiges App-Image -> Update-Modus (CAN)` | Manifest/CRC ungültig oder leer |
| `Hardware nicht unterstuetzt (Flashgroesse/SWAP_BANK) -> Halt` | falsches Bauteil oder SWAP_BANK gesetzt |

Vor dem Sprung in die App bzw. dem Update-Modus wird USART2 wieder in den Resetzustand versetzt. Im Update-Modus gibt es keine weiteren Ausgaben.

## App: Startmeldung

```
=== LED-Dimmer App 0.2.0-dev (Bootloader-Schnittstelle 1.1.0-dev) ===
Reset: POR/BOR PIN (RSR 0x........)
Start: ueber Bootloader (VTOR 0x08012000), R_SENSE 1800 Ohm
Ausgaenge: EIN ist gesperrt (Bring-up), AUS ist echt. 'help' fuer Befehle.
```

- **Reset**: Ursachen aus RCC_RSR (POR/BOR, PIN, SOFTWARE, IWDG, WWDG, LOW-POWER); die Flags werden danach gelöscht. Welche Kombination bei welchem Reset kommt, beim ersten Test notieren (Einschalten, NRST-Taster/ST-Link, `reset`).
- **Start**: über Bootloader (VTOR 0x08012000) oder direkt (Debug ohne Bootloader).
- Danach folgen Ereignisse, z. B. `[0.012] Speicher: OK`, `[0.250] CAN: ok`.

## Befehle

Kanalnummern 1..4 wie auf der Platine (K1..K4). Groß-/Kleinschreibung egal.

| Befehl | Wirkung |
|---|---|
| `help` oder `?` | Befehlsliste |
| `stat` | Version, Laufzeit, Regelzyklen, Speicherstatus, CAN-Status und -Zähler, Debug-UART-Zähler, Zustand aller Kanäle |
| `adc` | Einmalmessung VIN1, VIN2, IS_A, IS_B: Rohwert, mV am Pin, daraus Versorgung (×11) bzw. Strom |
| `bts` | Pegel IN0/IN1/DEN/DSEL beider BTS7020, welchen Kanal IS gerade zeigt, TIM8-Zustand, danach `adc` |
| `ch <n> <0..100>` / `ch <n> off` | Schaltbefehl über den Dimmer (gleicher Weg wie CAN). Antwort z. B. `K1: NOT_READY (Ausgaenge gesperrt)` – EIN ist bis Phase 4 absichtlich gesperrt, AUS ist echt |
| `pwm <n> <0..100>` | **Nur PWM** (TIM8, 1 kHz) für Kanal n, BTS7020 bleiben aus. Für Phase 3: Kanal-LEDs D18–D21 und Oszi an PB3..PB6 |
| `pwm off` | PWM aller Kanäle aus (wie beim Start) |
| `diag <n>` | DEN des zugehörigen BTS an und DSEL so, dass IS Kanal n zeigt (K1/K3: DSEL=1, K2/K4: DSEL=0). Ausgänge bleiben aus |
| `diag off` | DEN A und B aus |
| `mon <ms>` | Statuszeile alle 100..10000 ms (`mon 0` = aus): VIN1, VIN2, IS_A, IS_B, `!` = Sättigung, eingeschaltete Kanäle |
| `log on` / `log off` | Ereignisausgabe an/aus (Standard an) |
| `reset` | Software-Neustart (danach Bootloader-Zeilen) |

### Ereignisse (bei `log on`)

- `[t] Taster n gedrueckt/losgelassen` – Rohpegel PA4..PA7 (vor der Entprellung, 10-ms-Raster).
- `[t] Kn EIN/AUS x.xx % (LAST y.yy %) Fehler 0x..` – jede Änderung des Kanalzustands (Taster, CAN, Debug-Befehl, Restore).
- `[t] Speicher: ...` – Ergebnis Laden/Speichern im EEPROM (z. B. 10 s nach einer Änderung).
- `[t] CAN: ok/FEHLER` – Wechsel des CAN-Fehlerzustands (Bus-off, Init).

## Umrechnung und Grenzen

- ADC: 12 bit, Referenz 3,3 V angenommen (VREF+ = 3V3), keine Kalibrierung auf VREFINT.
- Versorgung: Teiler 1:11 (12 V ≈ 1,09 V am Pin). Genauigkeit hängt von den Teilerwiderständen ab; mit Multimeter vergleichen (Test 0.6).
- Strom: I = U_IS × 3700 / R_SENSE mit typischem kILIS 3700 und R_SENSE = 1,8 kΩ (Rev 0.6). Auf einer **nicht umgebauten** Rev-0.5-Platine (180 Ω) ist der angezeigte Strom um Faktor 10 zu klein; dann mit `-DDIMMER_IS_RSENSE_OHM=180` bauen oder nur die mV-Werte nutzen.
- Sättigung: ab 3,0 V am IS-Pin zeigt die Ausgabe „SAETTIGUNG“. Das ist die geplante Fehlerschwelle aus Phase 4 (BTS-Fehler oder Überstrom ab ca. 6,2 A).
- IS ist nur gültig, wenn DEN des BTS an ist (`diag <n>`) – sonst ist der Pin hochohmig und zeigt ca. 0 V.
- `pwm` und `ch ... off` greifen auf dieselben TIM8-Register zu: Ein AUS-Befehl (Taster, CAN, Restore) setzt die PWM des Kanals wieder auf 0.

## Technik

- App: `app/src/debug_console.c` (Task „DebugUart“, Priorität 1, 10-ms-Raster), Parser `app/src/debug_cmd.c` mit Hosttest `tests/test_debug_cmd.c`.
- Senden: 2-KiB-Ringpuffer, Übertragung per USART2-Interrupt (HAL_UART_Transmit_IT), Priorität 15 (niedrigste). Ist der Puffer voll, wird die ganze Zeile verworfen und gezählt (`stat`); keine Task wartet auf die UART. DMA wurde nicht verwendet, weil der Cube-Export UART-DMA nicht aktiviert hat (`USE_HAL_UART_DMA 0`); bei 115200 Bd sind das ca. 1 Interrupt pro Zeichen, unkritisch für PWM (Hardware-Timer) und CAN (FDCAN-Interrupt mit höherer Priorität).
- Empfang: 1 Byte per Interrupt in einen 64-Byte-Ringpuffer.
- ADC1 wird nur von der Konsole benutzt (Kalibrierung + Start einmal, dann 4 Wandlungen per Polling bei angehaltenem Scheduler). Sobald der Messtreiber aus Phase 4 kommt, liest die Konsole dessen Werte.
- Schaltbefehle der Konsole laufen über eine eigene kleine Queue (`dimmer_runtime_debug_submit()`), damit die CAN-Antwortverwaltung keine fremden Antworten sieht.
- Bootloader: `bootloader/src/boot_main.c`, nur TX, Registerzugriff, Takt 48 MHz (Resettakt), danach RCC-Reset von USART2 und PA2 zurück auf analog.
