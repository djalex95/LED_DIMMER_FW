# Versionen und Releases

> Für Rev. 0.6.1 mit Bootloader gilt die [SWD-Produktionsanleitung](PRODUKTION_REV061.md). Die nachfolgende Anleitung dokumentiert den älteren Stand. Für Rev. 0.6.1 keine rohen Flashbilder verwenden.

Stand 16.12.2026.

## Versionen

App und Bootloader haben **getrennte Versionen** nach Semantic Versioning
(MAJOR.MINOR.PATCH). Die einzige Stelle, an der sie gepflegt werden, ist
[`app/include/dimmer_version.h`](../app/include/dimmer_version.h):

```c
#define DIMMER_APP_VERSION_MAJOR 0
#define DIMMER_APP_VERSION_MINOR 2
#define DIMMER_APP_VERSION_PATCH 0

#define DIMMER_BOOT_VERSION_MAJOR 1
#define DIMMER_BOOT_VERSION_MINOR 1
#define DIMMER_BOOT_VERSION_PATCH 0
```

- **App-Version**: bei jedem Release erhöhen. Der Git-Tag des Releases ist
  `v` + App-Version (z. B. `v0.2.0`).
- **Bootloader-Version**: nur erhöhen, wenn sich der Bootloader ändert. Ein
  Release enthält immer auch den Bootloader, mit seiner eigenen Version im Namen.

Wo die Versionen ankommen:

| Ort | App | Bootloader |
|---|---|---|
| NMEA 2000 Product Information (Software-Version) | `0.2.0` | `boot 1.1.0` |
| INFO-Antwort des Update-Protokolls (0x00MMmmpp) | aus dem Manifest | `BOOT_VERSION` |
| Manifest der `.ldimg` / `.factory.bin` | `--version` von `package_image.py` | – |
| Infoblock 0x0800FFE0 (`LDBT`) | – | Version + Komplement |
| Dateinamen der Release-Dateien | `v0.2.0` | `boot-v1.1.0` |

CMake liest die Zahlen über [`version.cmake`](../version.cmake), `review/verify.ps1`
liest sie direkt aus dem Header. Die sechs `#define`-Zeilen deshalb in dieser Form
lassen.

## Release und Debug

GitHub Actions baut bei einem Tag und beim manuellen Start beide Varianten in getrennten Verzeichnissen. Beide tragen im Manifest und in INFO dieselbe Versionsnummer.

| Variante | Update-Datei | J11 | Verzeichnis |
|---|---|---|---|
| Release | `LED_Dimmer_app_v<A>.ldimg` | aus | `build/ci-release` |
| Debug | `LED_Dimmer_app_v<A>-dev.ldimg` | aktiv | `build/ci-debug` |

`DIMMER_RELEASE=ON` hat Vorrang vor der UART-Option. Der Debug-Build verwendet `DIMMER_RELEASE=OFF` und `DIMMER_DEBUG_UART=ON`. Der Bootloader ist in beiden Varianten separat enthalten. Beim App-Update bleibt der installierte Bootloader unverändert.

`python tools/ci/collect_variants.py build` überprüft die beiden Update-Dateien auf Versionskennung und UART-Banner, kontrolliert die Prüfsummen und erzeugt `build/publish` mit einer gemeinsamen `SHA256SUMS.txt`. Das Wort `debug` im Namen der Symbol-ZIP bezeichnet die enthaltenen ELF- und Map-Dateien. Die Build-Variante ist am Versionszusatz `-dev` erkennbar.

Die aktualisierte Fuellstandsensor-App bietet Debug-Images nur im Entwicklermodus an. Release bleibt vorausgewählt und bestimmt den automatischen Versionshinweis. Ältere App-Versionen können beide Dateien anzeigen. Die Kennung dient der Auswahl und ist keine kryptografische Signatur.

## Release-Dateien

Ziel `dimmer_release` (Preset `boot_app`) schreibt nach `build/boot_app/release/`:

| Datei | Inhalt | Verwendung |
|---|---|---|
| `LED_Dimmer_app_v<A>.ldimg` | Manifest + App | CAN-Update: `can_update.py flash …` |
| `LED_Dimmer_app_v<A>_factory.hex` | Manifestseite + App ab 0x08010000 | ST-Link, wenn der Bootloader schon drauf ist |
| `LED_Dimmer_boot_v<B>.hex` | Bootloader 0x08000000–0x0800FFFF | ST-Link, nur Bootloader |
| `LED_Dimmer_full_v<A>_boot-v<B>.hex` | Bootloader + Manifest + App | ST-Link, neues Gerät (alles auf einmal) |
| `LED_Dimmer_full_v<A>_boot-v<B>.bin` | dasselbe als Binärdatei ab 0x08000000 | Programmer ohne HEX-Unterstützung |
| `LED_Dimmer_debug_v<A>_boot-v<B>.zip` | ELF- und Map-Dateien | Debuggen, Absturzanalyse |
| `SHA256SUMS.txt` | Prüfsummen | Kontrolle nach dem Download |

`<A>` = App-Version, `<B>` = Bootloader-Version. Das Skript
[`tools/make_release.py`](../tools/make_release.py) prüft vorher, dass die `.ldimg` die
App-Version und der Bootloader-Infoblock die Bootloader-Version trägt; sonst bricht es ab.
In den HEX-Dateien fehlen Zeilen, die nur aus 0xFF bestehen (gelöschter Flash).

Lokal erzeugen (VS Code: Befehlspalette → „CMake: Build Target“ → `dimmer_release`, oder):

```powershell
cmake --build build/boot_app --target dimmer_release
```

Flashen mit STM32CubeProgrammer (ST-Link): siehe [FLASHING.md](FLASHING.md). Die
`full`-Datei ersetzt dort die Einzelschritte Bootloader + `.factory.bin`.

## Release erstellen

1. Versionen in `app/include/dimmer_version.h` erhöhen (App immer, Bootloader nur bei
   Änderungen), committen.
2. Falls die NMEA2000-Bibliothek geändert wurde: dort committen und pushen, dann den
   Commit-Hash in [`tools/ci/nmea2000.ref`](../tools/ci/nmea2000.ref) eintragen und
   committen. So baut jedes Release mit einem festen Bibliotheksstand.
3. Tag setzen und pushen:
   ```powershell
   git tag v0.2.0
   git push origin main v0.2.0
   ```
4. Der Workflow [`.github/workflows/release.yml`](../.github/workflows/release.yml)
   baut und legt das GitHub-Release „LED Dimmer v0.2.0“ mit allen Dateien an.
   Passt der Tag nicht zur App-Version im Header, bricht er vor dem Bauen ab.

Ein **Testlauf ohne Release** geht über GitHub → Actions → Release → „Run workflow“:
beide Varianten liegen danach als gemeinsames Artefakt am Workflow-Lauf.

## Was der Workflow macht

Die CubeMX2-Dateien verweisen relativ auf die ST-Packs
(`../../../../AppData/Local/stm32cube/packs`). Der Workflow baut deshalb die
Windows-Ordnerstruktur unter `$GITHUB_WORKSPACE/a/` nach:

```
a/Documents/HW_Projects/CAN_Led_Dimmer/LED_DIMMER_FW     dieses Repository
a/Documents/HW_Projects/CAN_Led_Dimmer/NMEA2000-STM32    Stand aus tools/ci/nmea2000.ref
a/AppData/Local/stm32cube/packs/STMicroelectronics/...   ST-Packs aus tools/ci/packs.txt
```

Schritte: Versionen lesen und Tag prüfen → Bibliothek auschecken → Ninja, Arm GNU
Toolchain 14.3.rel1 (wie `GCC.14.3.1.cmake` im Cube-Projekt) und die ST-Packs laden
(zwischengespeichert) → Hosttests → `cmake --preset boot_app` +
`dimmer_release` → Artefakt hochladen → bei Tags GitHub-Release anlegen.

Die Packs kommen vom öffentlichen ST-Pack-Server, dessen Adresse in den `.pdsc`-Dateien
der Packs steht (`tools/ci/fetch_packs.sh`). Neue Pack-Versionen nach einem
Cube-Update in `tools/ci/packs.txt` nachtragen.

Beide Varianten und die Zusammenstellung der Dateien wurden lokal unter Windows geprüft. Ein Lauf der geänderten GitHub Action steht noch aus.
