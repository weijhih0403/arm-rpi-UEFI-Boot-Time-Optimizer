<#
  prepare_sd_card.ps1 — 把 RPi4 UEFI + BootTimeDump/Dashboard 準備到 SD 卡 FAT 開機區

  典型樹莓派 UEFI 開機區需要：
    - 原廠韌體：bootcode.bin / start4.elf / fixup4.dat / bcm2711-*.dtb 等
    - 本專案建置產物：RPI_EFI.fd
    - config.txt（見 tools/sd-overlay/config.txt）
    - 自動量測：EFI\BOOT\BOOTAA64.EFI = BootTimeDump.efi
    - 互動查看：可另放 BootTimeDashboard.efi

  用法：
    .\prepare_sd_card.ps1 `
      -BuildRoot D:\edk2\Build\RPi4\RELEASE_GCC `
      -SdDrive E:\ `
      -RaspberryFirmwareDir D:\rpi-firmware\boot `
      -IncludeDumpAsDefaultBoot
#>
Param(
  [Parameter(Mandatory = $true)]
  [string]$BuildRoot,
  [Parameter(Mandatory = $true)]
  [string]$SdDrive,
  [string]$RaspberryFirmwareDir = "",
  [switch]$IncludeDumpAsDefaultBoot,
  [switch]$IncludeDashboard,
  [switch]$SkipFirmwareCopy
)

$ErrorActionPreference = "Stop"

function Ensure-Dir([string]$Path) {
  if (!(Test-Path $Path)) {
    New-Item -ItemType Directory -Path $Path -Force | Out-Null
  }
}

if (!(Test-Path $BuildRoot)) { throw "BuildRoot not found: $BuildRoot" }
if (!(Test-Path $SdDrive)) { throw "SdDrive not found: $SdDrive" }

$fd = Join-Path $BuildRoot "FV\RPI_EFI.fd"
$dump = Join-Path $BuildRoot "AARCH64\BootTimeDump.efi"
$dash = Join-Path $BuildRoot "AARCH64\BootTimeDashboard.efi"
$overlayDir = Join-Path $PSScriptRoot "sd-overlay"

if (!(Test-Path $fd)) { throw "Missing RPI_EFI.fd: $fd" }

Write-Host "== Prepare Raspberry Pi SD (UEFI AARCH64) =="
Write-Host "SD         : $SdDrive"
Write-Host "Firmware FD: $fd"

if (-not $SkipFirmwareCopy) {
  if ([string]::IsNullOrWhiteSpace($RaspberryFirmwareDir) -or !(Test-Path $RaspberryFirmwareDir)) {
    throw "Provide -RaspberryFirmwareDir (Raspberry Pi firmware boot files), or use -SkipFirmwareCopy if already on the card."
  }
  Write-Host "Copying Raspberry Pi firmware from $RaspberryFirmwareDir ..."
  Copy-Item -Path (Join-Path $RaspberryFirmwareDir "*") -Destination $SdDrive -Recurse -Force
}

Copy-Item -Path $fd -Destination (Join-Path $SdDrive "RPI_EFI.fd") -Force

$configSrc = Join-Path $overlayDir "config.txt"
if (Test-Path $configSrc) {
  Copy-Item -Path $configSrc -Destination (Join-Path $SdDrive "config.txt") -Force
  Write-Host "Wrote config.txt"
}

if ($IncludeDumpAsDefaultBoot) {
  if (!(Test-Path $dump)) { throw "Missing BootTimeDump.efi: $dump" }
  $bootDir = Join-Path $SdDrive "EFI\BOOT"
  Ensure-Dir $bootDir
  Copy-Item -Path $dump -Destination (Join-Path $bootDir "BOOTAA64.EFI") -Force
  Copy-Item -Path $dump -Destination (Join-Path $SdDrive "BootTimeDump.efi") -Force
  Write-Host "Installed EFI\BOOT\BOOTAA64.EFI (= BootTimeDump)"
}

if ($IncludeDashboard) {
  if (!(Test-Path $dash)) { throw "Missing BootTimeDashboard.efi: $dash" }
  Copy-Item -Path $dash -Destination (Join-Path $SdDrive "BootTimeDashboard.efi") -Force
  Write-Host "Copied BootTimeDashboard.efi to SD root"
}

Write-Host "Done. Insert the SD into Raspberry Pi 4 / 400 and power on."
Write-Host "For serial CSV: connect UART (GPIO 14/15) at 115200 8N1."
