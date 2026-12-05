<#
  integrate_into_workspace.ps1 — 把本 ARM 移植專案覆寫進完整 edk2 / edk2-platforms

  範例：
    .\integrate_into_workspace.ps1 `
      -Edk2Root D:\edk2 `
      -PlatformsRoot D:\edk2-platforms
#>
Param(
  [Parameter(Mandatory = $true)]
  [string]$Edk2Root,
  [Parameter(Mandatory = $true)]
  [string]$PlatformsRoot
)

$ErrorActionPreference = "Stop"

$projRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..\..")
$srcPkg = Join-Path $projRoot "edk2\BootTimeOptPkg"
$srcPlat = Join-Path $projRoot "edk2-platforms\Platform\RaspberryPi"

if (!(Test-Path $srcPkg)) { throw "BootTimeOptPkg not found under project: $srcPkg" }
if (!(Test-Path $srcPlat)) { throw "RaspberryPi platform overlay not found: $srcPlat" }
if (!(Test-Path $Edk2Root)) { throw "Edk2Root not found: $Edk2Root" }
if (!(Test-Path $PlatformsRoot)) { throw "PlatformsRoot not found: $PlatformsRoot" }

$dstPkg = Join-Path $Edk2Root "BootTimeOptPkg"
$dstBm = Join-Path $PlatformsRoot "Platform\RaspberryPi\Library\PlatformBootManagerLib"
$dstRpi4 = Join-Path $PlatformsRoot "Platform\RaspberryPi\RPi4"

Write-Host "Copy BootTimeOptPkg -> $dstPkg"
robocopy $srcPkg $dstPkg /E /XD results /NFL /NDL /NJH /NJS /nc /ns /np | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy BootTimeOptPkg failed: $LASTEXITCODE" }

Write-Host "Copy PlatformBootManagerLib -> $dstBm"
robocopy (Join-Path $srcPlat "Library\PlatformBootManagerLib") $dstBm /E /NFL /NDL /NJH /NJS /nc /ns /np | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy PlatformBootManagerLib failed: $LASTEXITCODE" }

Write-Host "Copy RPi4.dsc / RPi4.fdf -> $dstRpi4"
Copy-Item (Join-Path $srcPlat "RPi4\RPi4.dsc") (Join-Path $dstRpi4 "RPi4.dsc") -Force
Copy-Item (Join-Path $srcPlat "RPi4\RPi4.fdf") (Join-Path $dstRpi4 "RPi4.fdf") -Force

$srcRpi3 = Join-Path $srcPlat "RPi3"
$dstRpi3 = Join-Path $PlatformsRoot "Platform\RaspberryPi\RPi3"
if ((Test-Path $srcRpi3) -and (Test-Path $dstRpi3)) {
  Write-Host "Copy RPi3.dsc / RPi3.fdf -> $dstRpi3"
  Copy-Item (Join-Path $srcRpi3 "RPi3.dsc") (Join-Path $dstRpi3 "RPi3.dsc") -Force
  Copy-Item (Join-Path $srcRpi3 "RPi3.fdf") (Join-Path $dstRpi3 "RPi3.fdf") -Force
}

Write-Host "Integration complete."
Write-Host "Next (Linux/WSL recommended):"
Write-Host "  tools/setup_workspace.sh   # or build_rpi4.sh --build"
