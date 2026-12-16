param(
    [string]$Python = 'C:/Program Files/KiCad/10.0/bin/python.exe',
    [string]$CompilerBin = '',
    [string]$NinjaBin = ''
)
$ErrorActionPreference = 'Stop'
$fwRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$libRoot = (Resolve-Path (Join-Path $fwRoot '../NMEA2000-STM32')).Path
if (-not $CompilerBin) {
    $CompilerBin = (Get-ChildItem 'C:/ST/STM32CubeIDE_2.2.0/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.gnu-tools*/tools/bin/arm-none-eabi-gcc.exe' | Select-Object -First 1).DirectoryName
}
if (-not $NinjaBin) {
    $NinjaBin = (Get-ChildItem 'C:/ST/STM32CubeIDE_2.2.0/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.ninja*/tools/bin/ninja.exe' | Select-Object -First 1).DirectoryName
}
if (-not $CompilerBin -or -not $NinjaBin) { throw 'Set -CompilerBin and -NinjaBin to installed ARM GCC/Ninja directories.' }
$env:PATH = "$CompilerBin;$NinjaBin;$env:PATH"
# Application version for the manifest, from the single source app/include/dimmer_version.h.
$versionHeader = Get-Content (Join-Path $fwRoot 'app/include/dimmer_version.h') -Raw
function Get-VersionPart([string]$Name) {
    if ($versionHeader -match "(?m)^#define $Name +(\d+)\s*$") { return [int]$Matches[1] }
    throw "dimmer_version.h: $Name not found"
}
$appVersionHex = '0x{0:X6}' -f (((Get-VersionPart 'DIMMER_APP_VERSION_MAJOR') -shl 16) -bor ((Get-VersionPart 'DIMMER_APP_VERSION_MINOR') -shl 8) -bor (Get-VersionPart 'DIMMER_APP_VERSION_PATCH'))
Write-Host "Application version $appVersionHex"
$artifactDir = Join-Path $PSScriptRoot 'artifacts'
New-Item -ItemType Directory -Force -Path $artifactDir | Out-Null
function Invoke-Checked([string]$Exe,[string[]]$Arguments) {
    Write-Host ('RUN ' + $Exe + ' ' + ($Arguments -join ' '))
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed with $LASTEXITCODE" }
}
Start-Transcript -Path (Join-Path $artifactDir 'verification.log') -Force | Out-Null
try {
    Invoke-Checked 'cmake' @('-S',"$fwRoot/tests",'-B',"$fwRoot/build-host",'-G','Visual Studio 18 2026','-A','x64')
    Invoke-Checked 'cmake' @('--build',"$fwRoot/build-host",'--config','Debug')
    Invoke-Checked 'ctest' @('--test-dir',"$fwRoot/build-host",'-C','Debug','--output-on-failure')
    Invoke-Checked 'cmake' @('-S',$libRoot,'-B',"$libRoot/build",'-G','Visual Studio 18 2026','-A','x64')
    Invoke-Checked 'cmake' @('--build',"$libRoot/build",'--config','Debug')
    Invoke-Checked 'ctest' @('--test-dir',"$libRoot/build",'-C','Debug','--output-on-failure')
    Invoke-Checked $Python @("$fwRoot/bootloader/tests/test_package.py")
    Invoke-Checked 'cmake' @('-S',"$fwRoot/bootloader",'-B',"$fwRoot/build-bootloader",'-G','Ninja','-DCMAKE_TOOLCHAIN_FILE=arm-toolchain.cmake','-DCMAKE_BUILD_TYPE=Debug')
    Invoke-Checked 'cmake' @('--build',"$fwRoot/build-bootloader",'-j','6')
    foreach ($variant in @(@('build-target','OFF'),@('build-app-slot','ON'))) {
        Invoke-Checked 'cmake' @('-S',"$fwRoot",'-B',"$fwRoot/$($variant[0])",'-G','Ninja','-DCMAKE_BUILD_TYPE=debug_GCC_STM32C552RET6','-DTOOLCHAIN_FILE=GCC.14.3.1.cmake',"-DDIMMER_BOOT_LAYOUT=$($variant[1])")
        Invoke-Checked 'cmake' @('--build',"$fwRoot/$($variant[0])",'-j','6')
    }
    Invoke-Checked "$CompilerBin/arm-none-eabi-objcopy.exe" @('-O','binary',"$fwRoot/build-app-slot/LED_Dimmer.elf","$fwRoot/build-app-slot/LED_Dimmer.bin")
    Invoke-Checked $Python @("$fwRoot/bootloader/tools/package_image.py","$fwRoot/build-app-slot/LED_Dimmer.bin",'--version',$appVersionHex,'--output',"$fwRoot/build-app-slot/LED_Dimmer.ldimg")
    Invoke-Checked "$fwRoot/build-host/Debug/test_boot.exe" @("$fwRoot/build-app-slot/LED_Dimmer.factory.bin")
    Invoke-Checked "$CompilerBin/arm-none-eabi-size.exe" @("$fwRoot/build-bootloader/DimmerBoot.elf","$fwRoot/build-app-slot/LED_Dimmer.elf","$fwRoot/build-target/LED_Dimmer.elf")
    Invoke-Checked "$CompilerBin/arm-none-eabi-objdump.exe" @('-h',"$fwRoot/build-bootloader/DimmerBoot.elf")
    Invoke-Checked "$CompilerBin/arm-none-eabi-objdump.exe" @('-h',"$fwRoot/build-app-slot/LED_Dimmer.elf")
    Write-Host 'PASS: host tests, library tests, packer tests, three ARM layouts and C/Python package interoperability. No flashing or hardware testing.'
} finally { Stop-Transcript | Out-Null }
