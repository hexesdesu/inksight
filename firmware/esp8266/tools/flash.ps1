param(
    [Parameter(Mandatory = $true)][string]$Port,
    [int]$Baud = 115200
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$firmware = Join-Path $root 'bin\inksight-esp8266-wft-bwr-0.1.5.bin'
if (-not (Test-Path -LiteralPath $firmware)) { throw "Firmware not found: $firmware" }
$coreDir = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $env:USERPROFILE '.platformio' }
$pioPython = Join-Path $coreDir 'penv\Scripts\python.exe'
$pioEsptool = Join-Path $coreDir 'packages\tool-esptoolpy\esptool.py'
if ((Test-Path -LiteralPath $pioPython) -and (Test-Path -LiteralPath $pioEsptool)) {
    & $pioPython $pioEsptool --chip esp8266 --port $Port --baud $Baud write_flash --flash_mode dio --flash_freq 40m --flash_size 4MB 0x0 $firmware
} else {
    $pythonCommand = Get-Command python -ErrorAction Stop
    & $pythonCommand.Source -m esptool --chip esp8266 --port $Port --baud $Baud write_flash --flash_mode dio --flash_freq 40m --flash_size 4MB 0x0 $firmware
}
if ($LASTEXITCODE -ne 0) { throw 'Flashing failed. Close the serial monitor and check COM port / bootloader mode.' }
