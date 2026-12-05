<#
  build_rpi4.ps1 — 建置 Raspberry Pi 4 AARCH64 UEFI（含 BootTimeOptPkg）

  前置：
    - 完整 edk2 + edk2-platforms + edk2-non-osi（或至少 RPi4 TrustedFirmware bl31）
    - 已把本專案的 BootTimeOptPkg 與 Platform/RaspberryPi 覆寫進去
    - Linux/WSL 建議用 TOOLCHAIN=GCC + GCC_AARCH64_PREFIX

  範例：
    .\build_rpi4.ps1 -Edk2Root D:\edk2 -PlatformsRoot D:\edk2-platforms -Mode baseline -BuildFirmware
#>
Param(
  [Parameter(Mandatory = $true)]
  [string]$Edk2Root,
  [Parameter(Mandatory = $true)]
  [string]$PlatformsRoot,
  [string]$NonOsiRoot = "",
  [ValidateSet("baseline", "optimized")]
  [string]$Mode = "baseline",
  [ValidateSet("DEBUG", "RELEASE")]
  [string]$Target = "RELEASE",
  [string]$Toolchain = "GCC",
  [switch]$BuildFirmware
)

$ErrorActionPreference = "Stop"

$policyValue = if ($Mode -eq "optimized") { "TRUE" } else { "FALSE" }
$hotspotValue = $policyValue
$pcdPolicy = "gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnablePolicy=$policyValue"
$pcdHotspot = "gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnableHotspot=$hotspotValue"
$dsc = "Platform/RaspberryPi/RPi4/RPi4.dsc"

if (!(Test-Path -Path $Edk2Root -PathType Container)) { throw "Edk2Root not found: $Edk2Root" }
if (!(Test-Path -Path $PlatformsRoot -PathType Container)) { throw "PlatformsRoot not found: $PlatformsRoot" }

$packagesPath = @($Edk2Root, $PlatformsRoot)
if ($NonOsiRoot -and (Test-Path $NonOsiRoot)) {
  $packagesPath += $NonOsiRoot
}
$env:PACKAGES_PATH = ($packagesPath -join [IO.Path]::PathSeparator)
$env:PYTHON_COMMAND = if ($env:PYTHON_COMMAND) { $env:PYTHON_COMMAND } else { "python" }

Write-Host "== RPi4 AARCH64 Boot-Time build =="
Write-Host "Edk2Root      : $Edk2Root"
Write-Host "PlatformsRoot : $PlatformsRoot"
Write-Host "PACKAGES_PATH : $($env:PACKAGES_PATH)"
Write-Host "Mode          : $Mode (Policy/Hotspot=$policyValue)"
Write-Host "Target/Tool   : $Target / $Toolchain"

Push-Location $Edk2Root
try {
  if ($IsWindows -or $env:OS -match "Windows") {
    $edksetup = Join-Path $Edk2Root "edksetup.bat"
    if (!(Test-Path $edksetup)) { throw "Cannot find edksetup.bat" }
    if ($BuildFirmware) {
      $cmd = @(
        "call `"$edksetup`"",
        "build -a AARCH64 -t $Toolchain -p $dsc -b $Target --pcd $pcdPolicy --pcd $pcdHotspot -n $($env:NUMBER_OF_PROCESSORS)"
      ) -join " && "
      cmd.exe /c $cmd
      if ($LASTEXITCODE -ne 0) { throw "build failed: $LASTEXITCODE" }
    }
  } else {
    # Linux / WSL
    . ./edksetup.sh
    if ($BuildFirmware) {
      build -a AARCH64 -t $Toolchain -p $dsc -b $Target --pcd $pcdPolicy --pcd $pcdHotspot
      if ($LASTEXITCODE -ne 0) { throw "build failed: $LASTEXITCODE" }
    }
  }

  $buildRoot = Join-Path $Edk2Root "Build\RPi4\${Target}_${Toolchain}"
  $fd = Join-Path $buildRoot "FV\RPI_EFI.fd"
  $dump = Join-Path $buildRoot "AARCH64\BootTimeDump.efi"
  $dash = Join-Path $buildRoot "AARCH64\BootTimeDashboard.efi"
  Write-Host "Expected outputs:"
  Write-Host "  FD        : $fd"
  Write-Host "  Dump      : $dump"
  Write-Host "  Dashboard : $dash"
}
finally {
  Pop-Location
}
