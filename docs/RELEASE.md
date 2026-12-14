# Versionen und Releases

Stand 2026-12-14.

## Versionen

App und Bootloader haben **getrennte Versionen** nach Semantic Versioning
(MAJOR.MINOR.PATCH). Die einzige Stelle, an der sie gepflegt werden, ist
[`app/include/dimmer_version.h`](../app/include/dimmer_version.h):

```c
#define DIMMER_APP_VERSION_MAJOR 0
#define DIMMER_APP_VERSION_MINOR 2
#define DIMMER_APP_VERSION_PATCH 2

#define DIMMER_BOOT_VERSION_MAJOR 1
#define DIMMER_BOOT_VERSION_MINOR 2
#define DIMMER_BOOT_VERSION_PATCH 2
```

- **App-Version**: Im Header steht immer die **nächste** Version, die gerade
  entwickelt wird. Direkt nach jedem Release wird sie erhöht (siehe „Nach dem
  Release“), damit jeder Entwicklungsbuild als `<nächste Version>-dev` erscheint
  (nach v0.2.1 also `0.2.2-dev`) und nie wie das schon veröffentlichte Release
  aussieht. Der Git-Tag des Releases ist `v` + App-Version (z. B. `v0.2.1`).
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

**Release- und Testbuilds:** Nur der Release-Workflow baut mit `DIMMER_RELEASE=ON`.
Alle anderen Builds (VS Code, verify.ps1, manueller Workflow-Lauf) hängen `-dev` an
die Versionstexte (`0.2.0-dev`, `boot 1.1.0-dev`) und an die Dateinamen, damit ein
Testbuild nie mit einem Release verwechselt wird. Die Zahlen (Manifest, INFO) sind
in beiden Fällen gleich.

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

1. Versionen in `app/include/dimmer_version.h` prüfen: Die App-Version wurde nach dem
   letzten Release schon erhöht. Nur anpassen, wenn statt PATCH die MINOR- oder
   MAJOR-Stelle steigen soll. Bootloader nur bei Änderungen am Bootloader erhöhen.
2. Falls die NMEA2000-Bibliothek geändert wurde: dort committen und pushen, dann den
   Commit-Hash in [`tools/ci/nmea2000.ref`](../tools/ci/nmea2000.ref) eintragen und
   committen. So baut jedes Release mit einem festen Bibliotheksstand.
3. Tag setzen und pushen:
   ```powershell
   git tag -a v0.2.1 -m "LED Dimmer FW v0.2.1"
   git push origin main v0.2.1
   ```
4. Der Workflow [`.github/workflows/release.yml`](../.github/workflows/release.yml)
   baut und legt das GitHub-Release „LED Dimmer v0.2.1“ mit allen Dateien an.
   Passt der Tag nicht zur App-Version im Header, bricht er vor dem Bauen ab.

### Nach dem Release

5. Sofort danach die App-Version im Header um eins erhöhen (PATCH, z. B. 0.2.1 → 0.2.2)
   und committen und pushen („Start 0.2.2-dev“). Ab dann melden alle Builds
   `0.2.2-dev`. So ist auf dem Gerät immer klar, ob ein Release oder ein
   Entwicklungsstand läuft. Der Bootloader bleibt, bis er sich ändert.

Ein **Testlauf ohne Release** geht über GitHub → Actions → Release → „Run workflow“:
die Dateien (mit `-dev`) liegen danach als Artefakt am Workflow-Lauf.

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
