<#
Regenerate the CubeMX2 export (in the LED_DIMMER_FW root) from LED_Dimmer.ioc2 and keep our own files.

Why: CubeMX2 1.2.0 only exports into a non-empty folder with --force, and --force
overwrites/deletes project files we own (CMakeLists.txt hook, main.c hook, linker
script, VS Code/bundle settings, presets). This script backs those up, runs the
CLI export, restores them and reports what Cube wanted to change in them.

Usage (from LED_DIMMER_FW, CubeMX2 GUI closed):
  powershell -ExecutionPolicy Bypass -File tools\cube_generate.ps1
  ... -AllowDirty          run although the repository has uncommitted changes
  ... -CubeArgs @()        drop the default extra CLI arguments
Afterwards: git status / git diff   then build and run review\verify.ps1.
#>
param(
    [string]$Cube = 'cube',
    [string[]]$CubeArgs = @('--diff', 'keep_user'),
    [switch]$AllowDirty
)
$ErrorActionPreference = 'Stop'
$fw = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$cubeDir = $fw
$ioc = Join-Path $fw 'LED_Dimmer.ioc2'
Set-Location $fw

# Files in the export that belong to us, not to the generator.
$owned = @(
    'main.c',
    'CMakeLists.txt',
    'CMakeUserPresets.json',
    'user_modifiable/Device/STM32C552RET6/stm32c552xe_flash.ld',
    '.gitignore',
    '.clangd',
    '.settings/bundles.store.json',
    '.settings/bundles-lock.store.json',
    '.settings/ide.store.json'
)
if (Test-Path (Join-Path $cubeDir '.vscode')) {
    $owned += Get-ChildItem (Join-Path $cubeDir '.vscode') -File | ForEach-Object { ".vscode/$($_.Name)" }
}

# 1. Safety: refuse to run on uncommitted changes unless allowed (everything must be recoverable via git).
$dirty = git status --porcelain
if ($LASTEXITCODE -ne 0) { throw 'git status failed' }
if ($dirty -and -not $AllowDirty) {
    Write-Host $dirty
    throw 'Uncommitted changes. Commit first or use -AllowDirty.'
}

# 2. Backup owned files.
$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$backup = Join-Path $cubeDir "build/cube-generate/$stamp/backup"
$cubeNew = Join-Path $cubeDir "build/cube-generate/$stamp/cube-version"
foreach ($rel in $owned) {
    $src = Join-Path $cubeDir $rel
    if (Test-Path $src) {
        $dst = Join-Path $backup $rel
        New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null
        Copy-Item $src $dst -Force
    }
}
# The backup lives in build/, which --force might clean: keep a second copy outside the project.
$backup2 = Join-Path $env:TEMP "led_dimmer_cube_backup_$stamp"
Copy-Item $backup $backup2 -Recurse -Force
Write-Host "Backup: $backup2"

# 3. Generate.
Write-Host "RUN $Cube mx ide-project generate -p $ioc --force $($CubeArgs -join ' ')"
& $Cube mx ide-project generate -p $ioc --force @CubeArgs
$genExit = $LASTEXITCODE

# 4. Restore owned files, keep Cube's version where it differs.
$changed = @()
foreach ($rel in $owned) {
    $saved = Join-Path $backup2 $rel
    if (-not (Test-Path $saved)) { continue }
    $cur = Join-Path $cubeDir $rel
    if (Test-Path $cur) {
        if ((Get-FileHash $cur).Hash -ne (Get-FileHash $saved).Hash) {
            $keep = Join-Path $cubeNew $rel
            New-Item -ItemType Directory -Force -Path (Split-Path $keep) | Out-Null
            Copy-Item $cur $keep -Force
            $changed += $rel
        }
    } else {
        $changed += "$rel (deleted by Cube)"
    }
    New-Item -ItemType Directory -Force -Path (Split-Path $cur) | Out-Null
    Copy-Item $saved $cur -Force
}

# 5. Checks.
$problems = @()
if (-not (Select-String -Path (Join-Path $cubeDir 'CMakeLists.txt') -Pattern 'firmware.cmake' -Quiet)) { $problems += 'CMakeLists.txt: include of ../firmware.cmake missing' }
if (-not (Select-String -Path (Join-Path $cubeDir 'main.c') -Pattern 'dimmer_runtime_start' -Quiet)) { $problems += 'main.c: dimmer_runtime_start() missing' }
if (-not (Select-String -Path (Join-Path $cubeDir 'user_modifiable/Device/STM32C552RET6/stm32c552xe_flash.ld') -Pattern 'DIMMER_APP_IMAGE' -Quiet)) { $problems += 'linker script: DIMMER_APP_IMAGE layout missing' }
foreach ($d in @('app','bootloader','tests','docs','review','tools')) { if (-not (Test-Path (Join-Path $fw $d))) { $problems += "folder $d/ missing after export: restore with git checkout -- $d" } }
if (Test-Path (Join-Path $fw 'cube')) { $problems += 'a folder cube/ exists: check outputPath in LED_Dimmer.ioc2 (must be ".")' }

Write-Host ''
Write-Host "Cube exit code: $genExit"
if ($changed) {
    Write-Host 'Cube wanted to change these owned files (ours restored, Cube version kept for comparison):'
    $changed | ForEach-Object { Write-Host "  $_" }
    Write-Host "  -> $cubeNew"
}
if ($problems) { $problems | ForEach-Object { Write-Host "PROBLEM: $_" }; exit 1 }
Write-Host ''
git status --short
if ($genExit -ne 0) { exit $genExit }
Write-Host 'OK. Review with: git diff   then build and run review\verify.ps1'
