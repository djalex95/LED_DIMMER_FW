# Entwicklung in VS Code: Bauen, Flashen, Debuggen

Stand 12.12.2026. VS Code 1.150, STM32Cube for VS Code 3.12 (ST-Link-GDB-Server 7.14, STM32CubeProgrammer 2.24), CMake Tools 1.25, ST-Link-V3SET.

## Einrichtung

- Workspace immer über `LED_DIMMER_FW.code-workspace` öffnen. Ordner und Workspace-Datei sind für VS Code verschiedene Workspaces mit getrennt gespeicherter Preset- und Profilwahl.
- Eigenes VS-Code-Profil „STM32“ (Zahnrad → Profile → Neues Profil, Vorlage leer) und im geöffneten Workspace auswählen; VS Code merkt sich die Zuordnung. Darin nur:
  - STM32Cube for Visual Studio Code (STMicroelectronics, bringt Build, ST-Link-Debug, clangd, Build Analyzer mit)
  - CMake Tools (Microsoft)
  - optional Serial Monitor für den Debug-UART J11, siehe [DEBUG_UART.md](DEBUG_UART.md)
  Erweiterungen anderer Projekte (nRF Connect, Zephyr, PlatformIO) bleiben im Standardprofil. `twxs.cmake` wird nicht mehr gebraucht.

## Bauen

- CMake-Ansicht oder Statusleiste: Configure-Preset **Bootloader + App (Debug)** (`boot_app`, aus `CMakeUserPresets.json`).
- Build-Preset `boot_app` (beides), „Nur Bootloader“ oder „Nur App“; Bauen mit **Build** in der Statusleiste oder F7. Ergebnis in `build/boot_app/`.
- Release-Dateien: Befehlspalette → „CMake: Build Target“ → `dimmer_release`, siehe [RELEASE.md](RELEASE.md).
- Meldung „A configure preset needs to be selected“ beim Öffnen: kommt, bevor CMake Tools die gespeicherte Auswahl geladen hat; „Later“ oder Preset erneut wählen.
- `cl.exe`/Visual Studio im CMake-Log ist harmlos (CMake Tools lädt die MSVC-Umgebung mit); gebaut wird mit `GCC.14.3.1.cmake`.
- Käfer- und Play-Symbol neben „Build“ gehören zu CMake Tools (Start auf dem PC) und sind hier nicht zu benutzen.

## Flashen und Debuggen

Platine mit 12 V aus Labornetzteil mit Strombegrenzung, ST-Link an SWD.

- Ausführen und Debuggen → **Bootloader + App debuggen** → F5: baut, flasht Manifest + App und Bootloader, startet über den Bootloader und hält in `main()` der App (`main.c`).
- **Nur flashen + debuggen (ohne Build)**: wie oben, aber ohne Build-Schritt (`"preBuild": ""`); flasht den vorhandenen Stand aus `build/boot_app/`.
- **Nur flashen, ohne Debugger**: **Strg+Umschalt+B** (Standard-Build-Aufgabe) oder Befehlspalette → „Tasks: Run Task“ → „Flashen ohne Debug (Build + Bootloader + App)“ (`.vscode/tasks.json`). Die STM32Cube-Erweiterungen 3.12/1.6 haben dafür keinen eigenen Befehl (nur Debugstart, Reset Target, Full chip erase); geprüft am 12.12.2026. Baut `boot_app`, schreibt per STM32_Programmer_CLI Manifest + App und Bootloader (mit Verify), dann Reset; die Firmware läuft danach frei. Der Pfad nutzt das Programmer-Bundle der STM32Cube-Erweiterung (`${env:LOCALAPPDATA}/stm32cube/bundles/programmer/2.24.0+st.1`) und muss nach einem Update des Bundles angepasst werden. Strg+F5 ist dafür nicht geeignet: die ST-Debugkonfiguration kennt keinen Start ohne Debugger und hält wie F5.
- **An laufendes Geraet anhaengen (ohne Reset)**: nur Symbole laden, laufende Firmware nicht zurücksetzen.
- Haltepunkte im Bootloader (`bootloader/src/boot_main.c`) vor F5 setzen.
- Live Watch und „STM32Cube Fault Status Registers“ links im Debug-Fenster.

### Aufbau der Startkonfiguration (`.vscode/launch.json`)

| Eintrag | Zweck |
|---|---|
| `LED_Dimmer.factory.elf` (Image, zuerst) | Manifestseite + App ab 0x08010000, ohne Symbole und ohne Einsprungadresse |
| `bootloader/DimmerBoot.elf` (Image, zuletzt) | Bootloader ab 0x08000000; GDB setzt nach `load` den Programmzähler auf die Einsprungadresse des zuletzt geladenen Images, also auf den Reset_Handler des Bootloaders |
| `LED_Dimmer.elf` (nur Symbole) | Quelltext und Variablen der App |
| `runEntry: main.c:main` | Haltepunkt eindeutig auf `main()` der App; `main` allein träfe auch `main()` des Bootloaders. Gilt auch für den Neustart-Knopf |

Die Factory-ELF erzeugt `firmware.cmake` aus `LED_Dimmer.factory.bin` (objcopy + `bootloader/tools/factory_image.ld`) und linkt sie mit `-s`.

### Bekannte Fehlerbilder

| Beobachtung | Ursache |
|---|---|
| HardFault im Bootloader direkt nach F5, IBUSERR/FORCED, Log „Start address 0x00000000“ | Factory-ELF als letztes Image geladen; ohne Einsprungadresse startet der Kern bei 0. Reihenfolge in `imagesAndSymbols` prüfen (Bootloader zuletzt). |
| Halt an `_binary_LED_Dimmer_factory_bin_start` statt in `main.c` | Factory-ELF mit Symbolen gebaut (älterer Build). Neu bauen. |
| „bound doStepLoadSymbols Failed: No such file or directory“ | leerer `symbolFileName` in `launch.json`; die ST-Erweiterung verträgt keinen leeren Eintrag. |

Ohne Debugger (12 V aus/an) startet die Firmware unabhängig davon normal über den Bootloader.
