# ARM（AARCH64）UEFI Boot-Time Measurement — Raspberry Pi

由 `x86-UEFI-Boot-Time-Optimizer-upload`（OVMF／QEMU／BOOTX64）完整移植而來。  
目標：**edk2-platforms Raspberry Pi UEFI（AARCH64）**，產物寫入 SD 卡即可在樹莓派上量測開機時間。

支援：**Pi 4／400（RPi4，建議）**、**Pi 3B／3B+（RPi3）**。

---

## 專案結構

```text
arm-rpi-UEFI-Boot-Time-Optimizer/
  README.md
  edk2/BootTimeOptPkg/                 # 量測套件（AARCH64／X64 皆可）
    tools/
      setup_workspace.sh               # 一次準備依賴＋clone＋整合（Linux/WSL）
      integrate_into_workspace.sh|.ps1
      build_rpi4.sh|.ps1
      build_rpi3.sh
      prepare_sd_card.sh|.ps1
      run_benchmark_rpi.ps1            # 實體機序列埠自動量測
      compare_ab.ps1
      sd-overlay/
        config.txt                     # Pi 4
        config-rpi3.txt                # Pi 3
        cmdline.txt
        REQUIRED_FIRMWARE.txt
  edk2-platforms/Platform/RaspberryPi/
    Library/PlatformBootManagerLib/    # BDS 打點（Pi3/Pi4 共用）
    RPi4/RPi4.dsc|.fdf                 # 已嵌入 BootTime 模組
    RPi3/RPi3.dsc|.fdf
```

本倉庫是**覆寫套件**；需整合進完整 `edk2` + `edk2-platforms` + `edk2-non-osi`。

---

## 與 x86 版對照

| 項目 | x86 | 本 ARM 版 |
|---|---|---|
| 平台 | OvmfPkg | RaspberryPi RPi4／RPi3 |
| 架構 | X64 | AARCH64 |
| 預設開機應用 | `BOOTX64.EFI` | `BOOTAA64.EFI` |
| 韌體 | OVMF_*.fd | `RPI_EFI.fd` |
| 執行 | QEMU | 實體 Pi + SD + UART |
| Timer | 平台 TimerLib | ARM Generic Timer |

量測 Protocol／CSV 欄位語意與 x86 版相同。

---

## 一次做完（Linux／WSL，建議）

假設本機已有 `~/edk2`（你目前 WSL 即是）：

```bash
# 1) 進入本專案 tools（Windows 路徑在 WSL 下）
cd "/mnt/c/Users/WEIJHIH0403/Desktop/time-Measurement/arm-rpi-UEFI-Boot-Time-Optimizer/edk2/BootTimeOptPkg/tools"
chmod +x *.sh

# 2) 安裝交叉編譯器、clone platforms/non-osi、整合、可選建置
export EDK2_ROOT="$HOME/edk2"
export INSTALL_DEPS=1
export DO_BUILD=1
export MODE=baseline
./setup_workspace.sh
```

成功後產物：

- `~/edk2/Build/RPi4/RELEASE_GCC/FV/RPI_EFI.fd`
- `~/edk2/Build/RPi4/RELEASE_GCC/AARCH64/BootTimeDump.efi`
- `~/edk2/Build/RPi4/RELEASE_GCC/AARCH64/BootTimeDashboard.efi`

Pi 3 改跑：

```bash
./build_rpi3.sh --edk2 "$HOME/edk2" --platforms "$HOME/edk2-platforms" \
  --non-osi "$HOME/edk2-non-osi" --mode baseline --build
```

---

## 分步操作

### A. 整合覆寫

```bash
./integrate_into_workspace.sh --edk2 ~/edk2 --platforms ~/edk2-platforms
```

或 PowerShell：

```powershell
.\integrate_into_workspace.ps1 -Edk2Root \\wsl$\...\edk2 -PlatformsRoot \\wsl$\...\edk2-platforms
```

### B. 建置（Pi 4）

```bash
export PACKAGES_PATH="$HOME/edk2:$HOME/edk2-platforms:$HOME/edk2-non-osi"
export GCC_AARCH64_PREFIX=aarch64-linux-gnu-
# 或使用本專案可下載的 user-local 工具鏈：
# export GCC_AARCH64_PREFIX=$HOME/opt/aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-

./build_rpi4.sh --edk2 ~/edk2 --platforms ~/edk2-platforms --non-osi ~/edk2-non-osi \
  --mode baseline --toolchain GCC --build
```

`--mode optimized`：Policy＋Hotspot=TRUE（多開紀錄，不是「已加速」）。

**版本對齊：** `edk2` 與 `edk2-platforms` 請使用相近時期的 tag（例如 platforms 用 `202603-before-platform-removals`）。整合腳本會對「現有」RPi DSC／FDF 做外科補丁。建置腳本會把 `edk2-platforms`／`edk2-non-osi` **symlink 進 edk2 目錄**，避免 BaseTools 路徑錯誤。

本機 WSL 已成功驗證可產出：`Build/RPi4/DEBUG_GCC/FV/RPI_EFI.fd` 與 `AARCH64/BootTime*.efi`。

### C. 燒入 SD 卡

1. 準備 [raspberrypi/firmware](https://github.com/raspberrypi/firmware) 的 `boot/`（見 `tools/sd-overlay/REQUIRED_FIRMWARE.txt`）。  
2. 將 SD 的 FAT 開機區掛載後：

```bash
./prepare_sd_card.sh \
  --build-root ~/edk2/Build/RPi4/RELEASE_GCC \
  --sd /mnt/sd \
  --firmware-dir ~/raspberrypi-firmware/boot \
  --dump --dashboard
```

Pi 3 請把 `config.txt` 換成 `sd-overlay/config-rpi3.txt`，並確認 DTB 檔名正確。

卡上會有：

- 原廠 `bootcode.bin`／`start4.elf`／`fixup4.dat`／DTB…
- `RPI_EFI.fd` + `config.txt`
- `EFI/BOOT/BOOTAA64.EFI`（= Dump，自動印 CSV 後 ExitBootServices）
- 可選 `BootTimeDashboard.efi`

### D. 自動量測（Windows 主機 + USB-TTL）

```powershell
.\run_benchmark_rpi.ps1 `
  -Edk2Root \\wsl$\Ubuntu\home\<user>\edk2 `
  -PlatformsRoot \\wsl$\Ubuntu\home\<user>\edk2-platforms `
  -SerialPort COM5 `
  -Mode baseline `
  -Runs 5 `
  -PrepareSdDrive E:\ `
  -RaspberryFirmwareDir D:\rpi-firmware\boot
```

每次 run 會提示對樹莓派斷電重開。結果在 `BootTimeOptPkg/results/rpi-<mode>-<時間戳>/`。

比較兩組：

```powershell
.\compare_ab.ps1 -BaselineStatsCsv ...\baseline_stats.csv `
  -OptimizedStatsCsv ...\optimized_stats.csv -OutputDir <out>
```

### E. 無序列埠：用 microSD 留檔驗證（實體 Pi）

不必接 UART 也可確認韌體與 NVRAM 量測有跑起來：

1. **Dump 輪**：`EFI\BOOT\BOOTAA64.EFI` = `BootTimeDump.efi`，通電約 1 分鐘後斷電（會停在 ExitBootServices，屬正常）。  
2. **Shell 輪**：換成建置產物的 `Shell.efi` 為 `BOOTAA64.EFI`，並在同目錄放 `startup.nsh`（檔名不可多 `.txt`）：

```text
map -r
echo UEFI Shell started > fs0:\uefi-check.txt
dmpstore BootTimeSummary -guid 8a245d0d-4d47-4f6f-947f-38650ec86a20 > fs0:\uefi-summary.txt
dmpstore BootTimeBdsBreakdown -guid 8a245d0d-4d47-4f6f-947f-38650ec86a20 > fs0:\uefi-bds.txt
dmpstore BootTimeHotspotLog -guid 8a245d0d-4d47-4f6f-947f-38650ec86a20 > fs0:\uefi-hotspot.txt
dmpstore BootTimeLastCompleteSummary -guid 8a245d0d-4d47-4f6f-947f-38650ec86a20 > fs0:\uefi-last-complete.txt
dmpstore LastSuccessfulBootOption -guid 8a245d0d-4d47-4f6f-947f-38650ec86a20 > fs0:\uefi-last-bootopt.txt
```

> `dmpstore` **必須**帶本套件 GUID（`8a245d0d-…`）。若省略 `-guid`，會查到 EFI Global Variable 而誤報找不到。

3. 再開機約 1 分鐘，取卡回 Windows，看 SD 根目錄的 `uefi-*.txt`。

### F. 互動 Dashboard

不要用 Dump 當預設開機時，進 UEFI Shell 執行 `BootTimeDashboard.efi`。

---

## 實體 Pi 4 驗證結果（2026-12-05）

硬體：**Raspberry Pi 4**；韌體：`RPI_EFI.fd`（WSL `Build/RPi4/DEBUG_GCC`）；驗證方式：上述 **Shell + microSD 留檔**（無 UART）。

原始 `dmpstore` 輸出：[sd-results/20261205-113936/](sd-results/20261205-113936/)

| 檔案 | 結果 |
|---|---|
| `uefi-check.txt` | `UEFI Shell started` → Shell／`startup.nsh` 有執行 |
| `uefi-summary.txt` | 找到 `BootTimeSummary`（簽名 `BTO1`，Version 2） |
| `uefi-bds.txt` | 找到 `BootTimeBdsBreakdown`（簽名 `BTBD`，Version 3） |
| `uefi-last-bootopt.txt` | `LastSuccessfulBootOption = 1` |
| `uefi-hotspot.txt` | 本輪未寫入（baseline／未開完整 Hotspot 收集時正常） |
| `uefi-last-complete.txt` | 本輪無（Shell 開機未走到 ExitBootServices） |

**BootTimeSummary 解讀（Shell 開機當次，階段旗標 = EndOfDxe \| ReadyToBoot）：**

| 區間 | 約略時間 |
|---|---|
| Entry → EndOfDxe | **~5.25 s** |
| EndOfDxe → ReadyToBoot | **~8.17 s** |
| Entry → ReadyToBoot | **~13.42 s** |

結論：實體機上 Profiler／BDS 打點與 NVRAM 寫回正常。含 ExitBootServices 的完整摘要需再跑 Dump 輪後讀 `BootTimeLastCompleteSummary`。

---

## 運作方式

1. `BootTimeProfilerDxe`：安裝 Protocol；EndOfDxe／ReadyToBoot／ExitBootServices 更新 Summary。  
2. `BootTimeBdsProbeLib`：在 RPi `PlatformBm.c` 打 BDS 細分點。  
3. `BootTimeHotspotDxe`：ReadyToBoot 依 PCD 收集較長項目。  
4. `BootTimeDump`：優先 Protocol 印 CSV → `ExitBootServices`。  

| CSV／區間 | RPi `PlatformBm.c` |
|---|---|
| EndOfDxe | `BeforeConsole` 送出後 `MarkEndOfDxe` |
| ConsolePrep | DeferredImages、PCI／USB Connect |
| PreConnect | 序列主控台、Logo |
| ConnectAllNs | `BootDiscoveryPolicyHandler` |
| RefreshBootOptionsNs | `EfiBootManagerRefreshAllBootOption` |

---

## 環境需求

| 項目 | 說明 |
|---|---|
| edk2 | 已能 `edksetup`／`build` |
| edk2-platforms | `Platform/RaspberryPi` |
| edk2-non-osi | RPi TF-A 預建二進位 |
| 工具鏈 | `aarch64-*-gcc`，EDK II tag 為 **GCC**（`GCC_AARCH64_PREFIX`） |
| 硬體 | Pi 4／400 或 Pi 3B／3B+ |
| 序列埠 | USB-TTL ↔ GPIO 14/15，**115200 8N1** |

> 純 Windows MSVC 通常**不能**直接建 RPi 平台；請用 WSL／Linux。

---

## 限制

1. Dump 會 `ExitBootServices` 但不載入 OS；Dashboard 不會。  
2. `optimized` 只開額外紀錄，不代表已加速開機。  
3. SD 仍需 Raspberry Pi **原廠** boot firmware；本專案只提供 `RPI_EFI.fd` 與量測模組。  
4. 實體機量測受供電、SD、USB 裝置影響；請在相同條件下比較。

---

## 原始 x86 專案

同工作區 `x86-UEFI-Boot-Time-Optimizer-upload` 保留 OVMF／QEMU 流程，可對照 Protocol／CSV。
