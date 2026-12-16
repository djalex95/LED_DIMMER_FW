# Inbetriebnahme Bootloader + CAN-Update (M0/M4)

> **Dimmer mit Geräteschlüssel** — Vor dem ersten Update [PIN.md](PIN.md) lesen. Für das Vollupdate nur Station 1.9.0 oder neuer verwenden. Seite 5 enthält die veränderliche Werks-PIN. Massenerase und Überschreiben der Seite 6 zerstören den Schlüssel.

> Für Rev. 0.6.1 mit Bootloader gilt die [SWD-Produktionsanleitung](PRODUKTION_REV061.md). Die nachfolgende Anleitung dokumentiert den älteren Stand. Für Rev. 0.6.1 keine rohen Flashbilder verwenden.

Stand 2026-12-05. Board **ohne Last**, 12 V aus Labornetzteil mit Strombegrenzung,
ST-Link an SWD, PEAK PCAN-USB am Bus, Bus an beiden Enden terminiert.
Option Bytes werden hier nur **gelesen**, nie geschrieben.

## 0. Bauen

```powershell
cd C:\Users\a_hae\Documents\HW_Projects\CAN_Led_Dimmer\LED_DIMMER_FW
Set-ExecutionPolicy -Scope Process Bypass
.\review\verify.ps1
```

Ergebnis: `build-bootloader\DimmerBoot.hex`, `build-app-slot\LED_Dimmer.factory.bin`
(Manifest + App ab 0x08010000) und `build-app-slot\LED_Dimmer.ldimg` (CAN-Update, Version 0.2.1).

## 1. Werkzeuge einmalig

```powershell
$cli = (Get-ChildItem 'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe',
  'C:\ST\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\*cubeprogrammer*\tools\bin\STM32_Programmer_CLI.exe' -ErrorAction SilentlyContinue |
  Select-Object -First 1).FullName
& $cli --version
$py = 'C:/Program Files/KiCad/10.0/bin/python.exe'   # oder ein anderes Python 3
& $py -m pip install python-can
```

PCAN-USB braucht den PEAK-Treiber mit PCAN-Basic (PEAK „Device Driver Setup“).

## 2. Verbinden und nur lesen

```powershell
& $cli -c port=SWD mode=UR -ob displ
```

Erwartet: RDP Level 0, SWAP_BANK = 0, kein WRP auf Bank 1. Ausgabe bitte an Claude geben.

## 3. Bootloader + App flashen

```powershell
& $cli -c port=SWD mode=UR -e all
& $cli -c port=SWD mode=UR -w build-bootloader\DimmerBoot.hex -v
& $cli -c port=SWD mode=UR -w build-app-slot\LED_Dimmer.factory.bin 0x08010000 -v -rst
```

`-e all` löscht nur den Flash (die Option Bytes bleiben unverändert). Das alte
Standalone-Image ab 0x08000000 ist danach weg und muss nicht mehr verwendet werden.

Erwartet: App läuft wie bisher (Heartbeat-LED 1×/s, ERR aus), CAN-Claim auf Adresse 40.

## 4. Prüfungen

| # | Aktion | Erwartet |
|---|---|---|
| a | `& $py bootloader\tools\can_update.py info` | mode APP, Bootloader 1.2.2, application 0.2.1 |
| b | BTN4 gedrückt halten, 12 V einschalten | Heartbeat-LED Doppelblitz, ERR aus; `info` → BOOT_STANDBY; nach 30 s ohne Anfrage startet die App |
| c | `& $py bootloader\tools\can_update.py enter` | BOOT_STANDBY, nach 30 s wieder App |
| d | Neue Version bauen und flashen (unten) | „Done: application 0.2.1 running“ |
| e | Während „erasing“ bzw. bei 50 % die 12 V trennen, wieder einschalten | ERR an, Doppelblitz, `info` → BOOT_WAIT; `flash` erneut → Erfolg |
| f | USB-CAN während der Übertragung abziehen | nach 10 s Session verworfen, ERR an; `flash` erneut → Erfolg |
| g | Falsches Image (Standalone-.bin umbenannt) flashen | Werkzeug lehnt lokal ab |
| h | Manifestseite löschen: `& $cli -c port=SWD mode=UR -e 8 -rst` | ERR an, BOOT_WAIT, `flash` → Erfolg |

Dauerbetrieb für die Entwicklung: `& $py bootloader\tools\can_update.py monitor` fragt alle 2 s INFO ab (`--interval`), läuft bei Fehlern weiter und zeigt je Zeile Modus, Versionen und die Zahl der Frames vom Dimmer. Ende mit Strg+C.

Neue Version für (d):

```powershell
& $py bootloader\tools\package_image.py build-app-slot\LED_Dimmer.bin --version 0x201 --output build-app-slot\LED_Dimmer_0201.ldimg
& $py bootloader\tools\can_update.py flash build-app-slot\LED_Dimmer_0201.ldimg
```

Debuggerzustand ohne Reset lesen (Adresse aus dem Map-File):

```powershell
Select-String -Path build-bootloader\DimmerBoot.map -Pattern 'dimmer_boot_state' -Context 0,1
& $cli -c port=SWD mode=HOTPLUG -r32 <Adresse> 4
```

1 Prüfung, 2 Updatemodus, 3 Sprung, 4 CPU-Fault, 5 Init-Fehler, 6 ECC-Reset.

## 5. Bootloader 1.2.0 und Update über BLE

Bootloader 1.2.0 hört im Update-Modus zusätzlich auf BLE (Proteus IV). Ein vorhandener
Bootloader ersetzt sich nicht selbst; der Wechsel auf 1.2.0 oder neuer (aktuell 1.2.2) geht einmalig per ST-Link,
**ohne `-e all`, ohne Option Bytes** (der Programmer löscht nur die beschriebenen Seiten).
`LED_Dimmer.factory.elf` enthält nur Manifest + App ab 0x08010000, der Bootloader liegt
getrennt in `bootloader\DimmerBoot.elf` (0x08000000..0x0800FFFF):

```powershell
& $cli -c port=SWD mode=UR -w build\boot_app\bootloader\DimmerBoot.elf -v
& $cli -c port=SWD mode=UR -w build\boot_app\LED_Dimmer.factory.elf -v -rst
& $cli -c port=SWD mode=HOTPLUG -r32 0x0800FFE0 2   # 54424C44 00010202 = Bootloader 1.2.2
```

Debug-UART danach im Update-Modus: `... -> update mode (CAN, BLE)`.

PC-Werkzeug (Bluetooth am PC nötig, Windows 10/11):

```powershell
py -m pip install bleak
py bootloader\tools\ble_update.py scan
py bootloader\tools\ble_update.py info
py bootloader\tools\ble_update.py flash build\boot_app\LED_Dimmer.ldimg
py bootloader\tools\ble_update.py --name LED-Dimmer-6497EE9F abort
py bootloader\tools\ble_update.py --pin 654321 info      # Dimmer mit geänderter PIN
```

Ohne `--name`/`--address` nimmt das Werkzeug den einzigen `LED-Dimmer-*` in Reichweite.
Abbruch mit Strg+C sendet ABORT. Vorher nRF Connect auf dem Handy trennen (eine Verbindung zur Zeit).
Kopplung: Werkszustand ist SecFlags 5 mit PIN 123456 (prüfen mit `ble`). Das Modul nimmt Notify nur
auf einer gekoppelten Verbindung an. `ble_update.py` koppelt unter Windows selbst und gibt die PIN ein
(`--pin`, Standard 123456; bleak kann unter Windows nur ohne PIN koppeln, daher eigene Kopplung über WinRT);
es erscheint kein Windows-Dialog. `--no-pair` schaltet das Koppeln ab. Eine veraltete Windows-Kopplung
(nach Werksreset, `ble unbond` oder PIN-Änderung: Notify scheitert mit "Unreachable" bzw.
"Insufficient Authentication") entfernt das Werkzeug selbst und koppelt einmal neu; scheitert das, kommt
der Hinweis `PIN changed? Use --pin <new PIN>`. Ist der Dimmer unter Windows gekoppelt und die Adresse
bekannt, verbindet das Werkzeug direkt über die Adresse ohne Scan: Windows verbindet ein gekoppeltes Gerät
nach dessen Neustart selbst, das Modul sendet dann kein Advertising mehr. Für die Entwicklung geht weiter
SecFlags 0 (`ble secflags 0`, ohne Kopplung).

Am Prototyp erfolgreich: 13.12. mit SecFlags 0 74.888 Byte in 54,5 s; 13.12. mit Kopplung (PIN 123456)
78.536 Byte in 57,5 s, inkl. Neuverbinden nach ENTER und Neustart. Ebenfalls getestet: Erstkopplung,
falsche PIN abgewiesen, geänderte PIN (`--pin`), veraltete Kopplung nach `ble unbond` und Werksreset B.

| # | Aktion | Erwartet |
|---|---|---|
| i | `ble_update.py info` | mode APP, Bootloader 1.2.2, Fähigkeit UPDATE |
| j | `ble_update.py flash …ldimg` | ENTER, Neuverbinden, Übertragung, „Done: application … running“ |
| k | Während der Übertragung Strg+C, dann `info` und `flash` erneut | BOOT_WAIT, zweiter Versuch erfolgreich |
| l | BLE-Update läuft, gleichzeitig `can_update.py flash` | CAN bekommt BUSY, BLE-Update läuft weiter |
| m | `can_update.py flash` (nur CAN) | wie bisher erfolgreich |

Bitte bei jedem Schritt die Konsolenausgabe und beobachteten LEDs festhalten. Erst
wenn alle Punkte bestanden sind, wird der Schreibschutz der Bootseiten (WRP) geplant.
