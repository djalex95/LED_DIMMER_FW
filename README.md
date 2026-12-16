# LED-Dimmer · Rev. 0.6.1

[Projektübergreifende Produktionsstation und Boardcodes](docs/PRODUKTION.md) für LevelSense (1000/1001/1003), CAN LED-Dimmer (2001) und Relaiskarte (2002, nur Etikett).

[SWD-Produktion für Rev. 0.6.1](docs/PRODUKTION_REV061.md) mit Bootloader 1.3.0 und Firmware 0.3.0 ist für Erstmuster vorbereitet. Reale Prüfung offen.

Der [Diagnosebuild](docs/REV061_PROBE.md) (rev061_probe) hält die Ausgänge aus. Die [Entwicklungsfirmware](docs/REV061_APP.md) (rev061_app) kann nach BLE-Freigabe reale Ausgänge schalten. Beide Programme sind eigenständige SWD-Builds für die neue [CubeMX2-Konfiguration](LED_Dimmer.ioc2). Für Rev. 0.5 den Branch nmea-dev verwenden.

## Referenzstand Rev. 0.5

Stand 16.12.2026. Firmware 0.2.1 und Bootloader 1.2.2 auf `nmea-dev`. TIM8, BTS, ADC, CAN und BLE sind integriert. Die reale Ausgangsstufe muss noch geprüft werden. Der Prototyp startet mit gesperrten Ausgängen. Eine Freigabe kann einen gespeicherten Einschaltwunsch ausführen.

**Diese Images nicht auf Rev. 0.6.1 einsetzen.** Für Rev. 0.6.1 ist noch kein Update-Image verfügbar.

- [Arbeitsstand und offene Punkte](STATUS.md)
- [Prüfprotokoll für Rev. 0.5 und Campertronic](docs/TESTPLAN_REV05.md)
- [Debug-UART](docs/DEBUG_UART.md) und [Flashen](docs/FLASHING.md)
- [Builds und Releases](docs/RELEASE.md) und [BLE-Protokoll](docs/BLE_APP_PROTOCOL.md)

## Archiv vom 05.12.2026

Die folgenden Abschnitte beschreiben einen früheren Entwicklungsstand. Für Inbetriebnahme und Funktionsumfang gelten die oben verlinkten Dokumente.

## Implementiert

- Gemeinsamer C11-Kanalcontroller für vier Kanäle: Ein/Aus, letzte Nichtnull-Helligkeit, validierte Werte und Hardware-Rückmeldung. Einheit intern 0,01 %, zulässiger Einschaltbereich zunächst 1..100 %.
- Entprellte Taster mit Einzel-/Doppeldruck, Low-Light aus AUS, Halterampe aus EIN, Richtungswechsel, Grenzen und Unterdrückung konkurrierender Halteaktionen nach externem SET.
- Fehlerverriegelung: OFF wird auch bei bereits ausgeschaltetem Sollzustand erneut versucht. Normales ON umgeht die Verriegelung nicht. Expliziter Reset bleibt ausgeschaltet. Hardwarefehler verriegeln, NOT_READY ist keine vorgetäuschte erfolgreiche Schaltung.
- Persistenz-Vorbereitung: 10-s-Ruhefrist, unveränderlicher Snapshot und Revisionsbestätigung. Veraltete Speicherbestätigung löscht neuere Änderungen nicht. Gemeinsamer EEPROM-Dienst und Boot-Wiederherstellung sind jetzt angebunden; Details in [STORAGE_AND_STARTUP.md](docs/STORAGE_AND_STARTUP.md).
- Reine Messwert-Mittelung: getrennte Blockinstanzen je Kanal, gleichabständige Stromsamples, erwartete Samplezahl und Qualitätsstatus. Keine Duty- oder Vollaststrom-Eingabe. Fehlende/zusätzliche/fehlerhafte Samples machen den Block ungültig; Fault wird nicht in Strom umgedeutet.
- Statischer FreeRTOS-Control-Task (5 ms), begrenzte Command-/Reply-Queues, getrennte Fault-Meldung, Zustandskopie, Tasterabtastung PA4..7, Heartbeat PB15 und ERR PB10.
- CAN/NMEA-Owner-Task mit 250 kbit/s, bestätigten Kanalbefehlen, Zustandsrückmeldung, gemeinsamem EEPROM-Dienst und Cerbo-D-Bus-Fehlerreset. Details: [CAN_INTEGRATION.md](docs/CAN_INTEGRATION.md).
- Scheduler-Start aus main.c; generierte ungenutzte Task-Platzhalter werden in CMake ausgenommen. Eigener Stacküberlauf-Hook schaltet aus und hält an.
- Debug-UART auf J11 (USART2, 115200 8N1) nur in Debug-Builds: Startzeilen im Bootloader, in der App Startmeldung mit Reset-Grund, Ereignisse (Taster, Kanäle, Speicher, CAN) und Befehle (`stat`, `adc`, `bts`, `ch`, `pwm`, `diag`, `mon`, `log`, `reset`). Details: [DEBUG_UART.md](docs/DEBUG_UART.md).

## Bewusste Grenzen dieses Standes

Die STM32-Ausgabeanbindung akzeptiert ausschließlich OFF. ON liefert DIMMER_NOT_READY. TIM8 bleibt gestoppt; BTS-Eingänge/DEN bleiben aus. CAN wird nach erfolgreicher Initialisierung aktiv; BLE bleibt im Reset. Ein Tastendruck schaltet mit diesem Stand keine Lampe ein. Die vollständige Bedienlogik ist mit einem Fake-Hardwareadapter auf dem PC geprüft.

Es gibt noch keinen ADC-/PWM-Leistungstreiber, keine automatische Überstromerkennung und keinen kalibrierten realen Messwert. Die Mittelwertfunktion ist ein geprüfter Baustein, noch nicht an ADC/DMA angebunden; ungenutzte Funktionen können vom Linker entfernt werden. Der Aufrufer muss Einschwingphasen ausschließen und Blöcke über ganze PWM-Perioden mit gleichmäßigem Sampling bereitstellen.

CAN ist jetzt angebunden; BLE-Router und vollständiger Update-Bootloader fehlen weiterhin. Eine getrennt baubare Bootloader-Grundlage mit Imageprüfung und Host-getestetem Single-Slot-Updatekern ist vorhanden; reale Flash-/CAN-/BLE-Updateadapter fehlen. Details: [Bootloader](bootloader/README.md). Der CAN-Task ist derzeit der einzige Empfänger der Runtime-Antworten. Vor BLE sind getrennte Antwortkanäle oder ein gemeinsamer Router einzubauen. Der Cerbo-Reset existiert als bestätigte D-Bus-Aktion; seine Darstellung in der tatsächlichen GX-Oberfläche ist noch offen. NMEA-Persistenzadapter, gemeinsamer EEPROM-Dienst und Boot-Wiederherstellung sind implementiert; reale Hardwaretests stehen noch aus. Erfolgreiches Einreihen bedeutet nicht erfolgreiche Ausführung.

Pending-Faults werden vom Control-Task bearbeitet. Das ist keine garantierte sofortige Hardwareabschaltung und keine 5-A-Hardwarebegrenzung. Vor Leistungsfreigabe sind direkter Schutzpfad, Reaktionszeiten, Fault-Reset gegen aktive Fehler und Watchdog-Konzept auszuarbeiten. Der Cube-Standard-configASSERT hält lediglich an; auch dieser Fehlerpfad muss vor Leistungsfreigabe abschalten können.

Die vorhandene IOC2 erlaubt derzeit dynamische FreeRTOS-Allokation; unsere Tasks/Queues verwenden statische Allokation. Diese Nutzereinstellung wurde nicht still geändert. Die reine statische Konfiguration samt Cube-Heap-Exportproblem bleibt eine spätere gezielte Build-/Konfigurationsaufgabe.

## Dateistruktur und Neugenerierung

- app/include und app/src: eigener Anwendungscode, außerhalb des Cube-Exports.
- firmware.cmake: eigene Build-Einbindung.
- tests: Hosttests ohne HAL und FreeRTOS.
- CMakeLists.txt, CMakePresets.json, cmake/, generated/, user_modifiable/, main.c, main.h, .settings/: CubeMX2-Export aus LED_Dimmer.ioc2 direkt im Wurzelordner. In VS Code LED_DIMMER_FW öffnen.
- docs/BESTUECKUNGSAENDERUNGEN_2026-12-04.md: Bauteiländerungen als Entwurf, nicht umgesetzt.

Zwei bewusst kleine Integrationsstellen liegen in Anwenderdateien des Exports:

1. main.c bindet dimmer_runtime.h ein und ruft nach erfolgreichem mx_system_init() dimmer_runtime_start() auf.
2. Am Ende von CMakeLists.txt steht include("${CMAKE_CURRENT_LIST_DIR}/firmware.cmake").

Neu generieren nur mit `tools\cube_generate.ps1` (CubeMX2-GUI vorher speichern und schließen): Das Skript sichert die eigenen Dateien im Export (main.c, CMakeLists.txt, Linkerskript, Presets, .vscode, .settings/bundles*), exportiert per CLI mit --force, stellt sie wieder her und meldet, wo Cube sie ändern wollte (Cube-Fassung unter build/cube-generate/). Danach `git diff` prüfen. Cube-generierte Peripheriedateien nicht manuell ändern. firmware.cmake nimmt die bekannte mx_freertos_app.c aus dem Build; nach Generatorupdates Pfad und FreeRTOS-Integration prüfen.

## Build und Prüfung

In VS Code LED_DIMMER_FW öffnen, Preset „Bootloader + App (Debug)“ (boot_app) wählen und Build starten; F5 flasht und debuggt Bootloader + App und hält in `main()` der App. Einrichtung, Debugkonfiguration und bekannte Fehlerbilder: [docs/VSCODE.md](docs/VSCODE.md). Für den geprüften separaten Build (GCC/Ninja im PATH):

```powershell
cmake -S . -B build-target -G Ninja '-DCMAKE_BUILD_TYPE=debug_GCC_STM32C552RET6' '-DTOOLCHAIN_FILE=GCC.14.3.1.cmake'
cmake --build build-target
```

Hosttests mit installiertem Visual Studio Build Tools:

```powershell
cmake -S tests -B build-host -G 'Visual Studio 18 2026' -A x64
cmake --build build-host --config Debug
ctest --test-dir build-host -C Debug --output-on-failure
```

Am 05.12.2026 bestanden:

- MSVC 19.51 /W4 /WX, Assertions auch bei anderen Buildtypen aktiviert: vier Testprogramme bestanden; zusätzlich vier Bibliothek-/Cerbo-Tests einschließlich neuer Reset-Prüfungen.
- Controller: Ein-/Ausschalten, Helligkeitserhalt, Einzel-/Doppeldruck einschließlich Grenzfall während Entprellung, Low-Light, Rampen/Richtungswechsel, externer Abbruch, Fault/Reset, mehrere Taster, Prellen, Timerüberlauf und veraltete Speicherbestätigungen.
- Messwertmittelung: 5-A-Pulse ergeben bei 50/5 % Sampleanteil 2,5/0,25 A; außerdem nichtrechteckige Samples, Kanaltrennung, ungültige/fehlende/zu viele Samples, Fault und Integer-Grenzen.
- ARM GCC 14.3.1: CMake/Ninja kompiliert und linkt LED_Dimmer.elf erfolgreich.
- ELF: SVC_Handler, PendSV_Handler, SysTick_Handler, TIM6_IRQHandler und eigener Stacküberlauf-Hook vorhanden; kein app_synctasks_init eingebunden. Text 40808 Byte, data 96 Byte, bss 44096 Byte. Kein Laufzeit-RAM-Maximalnachweis.

Kein Flashen, kein Boardtest. RTOS-Scheduling, Tasterpegel, LED-Verhalten, Queue-Last und Stackreserve müssen noch auf Hardware geprüft werden.

## Versionen und Releases

App und Bootloader haben getrennte Versionen, gepflegt nur in `app/include/dimmer_version.h` (aktuell App 0.2.1, Bootloader 1.2.2). Ein Git-Tag `v<App-Version>` startet auf GitHub den Release-Workflow, der App, Bootloader und beides zusammen baut; die Versionen stehen in den Dateinamen. Lokal: Ziel `dimmer_release` im Preset boot_app. Details: [docs/RELEASE.md](docs/RELEASE.md).

## Nächste Schritte

1. Gemeinsamen EEPROM-Dienst auf der Platine prüfen: Versorgungsausfälle, WP, I2C-Fehler und Stackreserve. Format/Migration und Startpolitik sind bereits implementiert.
2. CAN und Cerbo auf Hardware prüfen; anschließend BLE mit sauberem Reply-Routing anbinden. GX-Reset-Oberfläche ergänzen.
3. PWM-/ADC-Treiber und schnelle Schutzlogik anhand der korrigierten Bestückung und vereinbarten Schutzparameter freigeben. Messqualität besonders bei kleiner Helligkeit prüfen.
4. Bootloader-Grundlage reviewen; ST-Flashadapter und unabhängige CAN-/Proteus-Recovery implementieren. Optionale Slot-App ist bereits separat baubar, der normale Debugbuild bleibt Standalone.


## Unabhängiges Review

Einstieg: [Review-Auftrag](review/REVIEW_AUFTRAG.md). Enthält Umfang, bekannte Grenzen,
Prüfschwerpunkte, reproduzierbares Prüfskript und Source-/Artefakt-Manifeste.
Der Bootloader ist ein Review-Zwischenstand, kein fertiger Update-Dienst.
