<#
  此檔在 ARM／樹莓派移植版中已改由 run_benchmark_rpi.ps1 取代。

  x86／QEMU 版本請使用原專案：
    x86-UEFI-Boot-Time-Optimizer-upload\edk2\BootTimeOptPkg\tools\run_benchmark.ps1

  樹莓派請執行：
    .\run_benchmark_rpi.ps1 -Edk2Root ... -PlatformsRoot ... -SerialPort COMx ...
#>
Write-Error "Use run_benchmark_rpi.ps1 for Raspberry Pi AARCH64. See README.md."
exit 1
