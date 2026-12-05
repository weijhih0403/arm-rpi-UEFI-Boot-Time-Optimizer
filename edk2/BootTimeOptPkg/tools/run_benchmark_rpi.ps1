<#
  run_benchmark_rpi.ps1 — 在實體樹莓派上重複開機擷取序列埠 CSV

  與 x86 版 run_benchmark.ps1 不同：這裡不啟動 QEMU，而是：
    1)（可選）建置 RPi4 韌體
    2)（可選）準備 SD 卡（BOOTAA64 = Dump）
    3) 從主機 COM 埠讀序列輸出，等完整 CSV 後存檔並統計

  硬體：Pi 4 UART → USB-TTL（115200），主機看到的 COM 口填入 -SerialPort。

  範例：
    .\run_benchmark_rpi.ps1 `
      -Edk2Root D:\edk2 `
      -PlatformsRoot D:\edk2-platforms `
      -SerialPort COM5 `
      -Mode baseline `
      -Runs 5 `
      -PrepareSdDrive E:\ `
      -RaspberryFirmwareDir D:\rpi-firmware\boot `
      -BuildFirmware
#>
Param(
  [Parameter(Mandatory = $true)]
  [string]$Edk2Root,
  [Parameter(Mandatory = $true)]
  [string]$PlatformsRoot,
  [Parameter(Mandatory = $true)]
  [string]$SerialPort,
  [ValidateSet("baseline", "optimized")]
  [string]$Mode = "baseline",
  [ValidateSet("DEBUG", "RELEASE")]
  [string]$Target = "RELEASE",
  [string]$Toolchain = "GCC",
  [object]$Runs = 5,
  [object]$BootTimeoutSec = 180,
  [int]$BaudRate = 115200,
  [string]$PrepareSdDrive = "",
  [string]$RaspberryFirmwareDir = "",
  [string]$NonOsiRoot = "",
  [switch]$BuildFirmware,
  [switch]$SkipSdPrepare
)

$ErrorActionPreference = "Stop"
$toolsDir = $PSScriptRoot

function Normalize-IntValue {
  param([object]$Value, [string]$Name, [int]$Min = 1)
  $candidate = $Value
  if ($candidate -is [System.Array]) { $candidate = $candidate[0] }
  $parsed = 0
  if (-not [int]::TryParse([string]$candidate, [ref]$parsed)) {
    throw "$Name must be an integer, got '$candidate'."
  }
  if ($parsed -lt $Min) { throw "$Name must be >= $Min" }
  return $parsed
}

function Clean-Line([string]$line) {
  $clean = $line -replace "`e\[[0-9;?=]*[A-Za-z]", ""
  $clean = $clean -replace "[\u0000-\u001F]", ""
  return $clean.Trim()
}

function Extract-CsvLinesFromText {
  param([string]$Text)
  $csv = New-Object System.Collections.Generic.List[string]
  foreach ($line in ($Text -split "`r?`n")) {
    $clean = Clean-Line $line
    if ([string]::IsNullOrWhiteSpace($clean)) { continue }
    if (
      $clean -match '^section,metric,value$' -or
      $clean -match '^summary,[^,]+,[0-9]+$' -or
      $clean -match '^bds,[^,]+,[0-9]+$' -or
      $clean -match '^bds,error,' -or
      $clean -match '^rank,source,duration_ns,module,token$' -or
      $clean -match '^[0-9]+,(gauge|phase),[0-9]+,[^,]*,.+$' -or
      $clean -match '^hotspot,error,' -or
      $clean -match '^last_successful_bootoption,[0-9]+$'
    ) {
      $csv.Add($clean)
    }
  }
  return $csv
}

function Test-RunCsvComplete {
  param([System.Collections.Generic.List[string]]$Lines)
  $hasSummary = ($Lines | Where-Object { $_ -match '^summary,EntryToEndOfDxeNs,[0-9]+$' }).Count -gt 0
  $hasEbs = ($Lines | Where-Object { $_ -match '^summary,ExitBootServicesReached,1$' }).Count -gt 0
  $hasRank1 = ($Lines | Where-Object { $_ -match '^1,(gauge|phase),[0-9]+,[^,]*,.+$' }).Count -gt 0
  $hasHotspotError = ($Lines | Where-Object { $_ -match '^hotspot,error,' }).Count -gt 0
  $hasLast = ($Lines | Where-Object { $_ -match '^last_successful_bootoption,[0-9]+$' }).Count -gt 0
  return ($hasSummary -and $hasEbs -and $hasLast -and ($hasRank1 -or $hasHotspotError))
}

function Parse-RunCsv {
  param([string]$Path)
  $result = [ordered]@{
    EntryToEndOfDxeNs = 0
    EndOfDxeToReadyToBootNs = 0
    ReadyToBootToExitBootServicesNs = 0
    EntryToExitBootServicesNs = 0
    EndOfDxeReached = 0
    ReadyToBootReached = 0
    ExitBootServicesReached = 0
    PolicyEnabled = 0
    HotspotEnabled = 0
    LastBootCurrent = 0
    HotspotRank1Source = ""
    HotspotRank1DurationNs = 0
    HotspotRank1Module = ""
    HotspotRank1Token = ""
    PreConnectNs = 0
    ConnectAllNs = 0
    RefreshBootOptionsNs = 0
    PostRefreshToReadyToBootNs = 0
    LoadPathNs = 0
    BdsFlags = 0
  }
  foreach ($line in (Get-Content -Path $Path)) {
    if ($line -match '^summary,([^,]+),([0-9]+)$') {
      $k = $matches[1]; $v = [double]$matches[2]
      if ($result.Contains($k)) { $result[$k] = $v }
      continue
    }
    if ($line -match '^bds,([^,]+),([0-9]+)$') {
      $k = $matches[1]; $v = [double]$matches[2]
      if ($k -eq "Flags") { $result.BdsFlags = $v; continue }
      if ($result.Contains($k)) { $result[$k] = $v }
      continue
    }
    if ($line -match '^1,(gauge|phase),([0-9]+),([^,]*),(.*)$') {
      $result.HotspotRank1Source = $matches[1]
      $result.HotspotRank1DurationNs = [double]$matches[2]
      $result.HotspotRank1Module = $matches[3]
      $result.HotspotRank1Token = $matches[4]
    }
  }
  return [pscustomobject]$result
}

function Get-Stat([double[]]$Values) {
  $s = $Values | Sort-Object
  $n = $s.Count
  if ($n -eq 0) { return [pscustomobject]@{ Mean=0; Median=0; P95=0; Min=0; Max=0 } }
  $mean = ($Values | Measure-Object -Average).Average
  $median = if (($n % 2) -eq 0) { ($s[$n/2-1] + $s[$n/2]) / 2.0 } else { $s[[int]($n/2)] }
  $p95Idx = [Math]::Min($n-1, [Math]::Max(0, [Math]::Ceiling($n * 0.95)-1))
  [pscustomobject]@{
    Mean=[Math]::Round($mean,2); Median=[Math]::Round($median,2); P95=[Math]::Round($s[$p95Idx],2)
    Min=[Math]::Round($s[0],2); Max=[Math]::Round($s[$n-1],2)
  }
}

$Runs = Normalize-IntValue -Value $Runs -Name "Runs" -Min 1
$BootTimeoutSec = Normalize-IntValue -Value $BootTimeoutSec -Name "BootTimeoutSec" -Min 5

if ($BuildFirmware) {
  & (Join-Path $toolsDir "build_rpi4.ps1") `
    -Edk2Root $Edk2Root `
    -PlatformsRoot $PlatformsRoot `
    -NonOsiRoot $NonOsiRoot `
    -Mode $Mode `
    -Target $Target `
    -Toolchain $Toolchain `
    -BuildFirmware
}

$buildRoot = Join-Path $Edk2Root "Build\RPi4\${Target}_${Toolchain}"

if (-not $SkipSdPrepare) {
  if ([string]::IsNullOrWhiteSpace($PrepareSdDrive)) {
    throw "Provide -PrepareSdDrive (e.g. E:\) or -SkipSdPrepare if the card is already prepared."
  }
  & (Join-Path $toolsDir "prepare_sd_card.ps1") `
    -BuildRoot $buildRoot `
    -SdDrive $PrepareSdDrive `
    -RaspberryFirmwareDir $RaspberryFirmwareDir `
    -IncludeDumpAsDefaultBoot `
    -IncludeDashboard
  Write-Host "Insert/keep SD in the Pi, then power-cycle for each run when prompted."
}

$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$outRoot = Join-Path $Edk2Root "BootTimeOptPkg\results\rpi-${Mode}-${stamp}"
$rawDir = Join-Path $outRoot "raw"
New-Item -Path $rawDir -ItemType Directory -Force | Out-Null

Write-Host "== RPi serial benchmark =="
Write-Host "Serial : $SerialPort @ $BaudRate"
Write-Host "Runs   : $Runs"
Write-Host "Output : $outRoot"

$runRows = @()
for ($i = 1; $i -le $Runs; $i++) {
  Write-Host ""
  Write-Host "Run $i/$Runs — power-cycle the Raspberry Pi now, then press Enter..."
  [void][Console]::ReadLine()

  $id = "{0:D2}" -f $i
  $runSerial = Join-Path $rawDir "serial_$id.log"
  $runCsv = Join-Path $rawDir "run_$id.csv"
  if (Test-Path $runSerial) { Remove-Item $runSerial -Force }

  $port = New-Object System.IO.Ports.SerialPort $SerialPort, $BaudRate, None, 8, One
  $port.ReadTimeout = 500
  $port.NewLine = "`n"
  $buffer = New-Object System.Text.StringBuilder
  $ok = $false
  try {
    $port.Open()
    $deadline = (Get-Date).AddSeconds($BootTimeoutSec)
    while ((Get-Date) -lt $deadline) {
      try {
        $chunk = $port.ReadExisting()
        if ($chunk) { [void]$buffer.Append($chunk) }
      } catch {
        # timeout / empty
      }
      $csvLines = Extract-CsvLinesFromText -Text $buffer.ToString()
      if (Test-RunCsvComplete -Lines $csvLines) {
        $buffer.ToString() | Set-Content -Path $runSerial -Encoding utf8
        $csvLines | Set-Content -Path $runCsv -Encoding ascii
        $ok = $true
        break
      }
      Start-Sleep -Milliseconds 200
    }
  }
  finally {
    if ($port.IsOpen) { $port.Close() }
    $port.Dispose()
  }

  if (-not $ok) {
    $buffer.ToString() | Set-Content -Path $runSerial -Encoding utf8
    throw "Run $i timed out after ${BootTimeoutSec}s without a complete CSV. See $runSerial"
  }

  $r = Parse-RunCsv -Path $runCsv
  $runRows += [pscustomobject]@{
    Run=$i
    EntryToEndOfDxeNs=$r.EntryToEndOfDxeNs
    EndOfDxeToReadyToBootNs=$r.EndOfDxeToReadyToBootNs
    ReadyToBootToExitBootServicesNs=$r.ReadyToBootToExitBootServicesNs
    EntryToExitBootServicesNs=$r.EntryToExitBootServicesNs
    EndOfDxeReached=$r.EndOfDxeReached
    ReadyToBootReached=$r.ReadyToBootReached
    ExitBootServicesReached=$r.ExitBootServicesReached
    PolicyEnabled=$r.PolicyEnabled
    HotspotEnabled=$r.HotspotEnabled
    LastBootCurrent=$r.LastBootCurrent
    HotspotRank1Source=$r.HotspotRank1Source
    HotspotRank1DurationNs=$r.HotspotRank1DurationNs
    HotspotRank1Module=$r.HotspotRank1Module
    HotspotRank1Token=$r.HotspotRank1Token
    PreConnectNs=$r.PreConnectNs
    ConnectAllNs=$r.ConnectAllNs
    RefreshBootOptionsNs=$r.RefreshBootOptionsNs
    PostRefreshToReadyToBootNs=$r.PostRefreshToReadyToBootNs
    LoadPathNs=$r.LoadPathNs
    BdsFlags=$r.BdsFlags
  }
}

$runsCsv = Join-Path $outRoot "${Mode}_runs.csv"
$runRows | Export-Csv -NoTypeInformation -Encoding utf8 -Path $runsCsv

$stats = @()
foreach ($m in @("EntryToEndOfDxeNs","EndOfDxeToReadyToBootNs","ReadyToBootToExitBootServicesNs","EntryToExitBootServicesNs","HotspotRank1DurationNs","PreConnectNs","ConnectAllNs","RefreshBootOptionsNs","PostRefreshToReadyToBootNs","LoadPathNs")) {
  $vals = $runRows | ForEach-Object { [double]($_.$m) }
  $s = Get-Stat $vals
  $stats += [pscustomobject]@{ Metric=$m; MeanNs=$s.Mean; MedianNs=$s.Median; P95Ns=$s.P95; MinNs=$s.Min; MaxNs=$s.Max }
}
$statsCsv = Join-Path $outRoot "${Mode}_stats.csv"
$stats | Export-Csv -NoTypeInformation -Encoding utf8 -Path $statsCsv
Write-Host "Benchmark complete."
Write-Host $runsCsv
Write-Host $statsCsv
