# Raspberry Pi 4B 實機開機追蹤（Boot Trace）

學習目標：用 `boot-trace.csv` 回答三個問題——**誰啟動？讀／做了什麼？交給誰？**

建置樹版本參考：`edk2-stable202602` + platforms `202603-before-platform-removals`。

**最新實機原始檔：** [sd-results/trace-20261207-094213/boot-trace.csv](../sd-results/trace-20261207-094213/boot-trace.csv)  
（摘要：[SUMMARY.md](../sd-results/trace-20261207-094213/SUMMARY.md)；較早一輪：[trace-20261205-115223](../sd-results/trace-20261205-115223/boot-trace.csv)）

---

## 一、實際上電 → OS 的路徑（本專案 RPi4）

### 1) 無法在本 repo 插入量測的前段（文件／組態可確認）

| 步驟 | 誰 | 做什麼 | 證據類型 |
|---|---|---|---|
| 上電 | SoC Boot ROM | 讀 EEPROM／GPIO 決定開機媒體 | 樹莓派官方文件；**不可**在 `RPI_EFI.fd` 內打點 |
| VideoCore firmware | `bootcode.bin`／`start4.elf`／`fixup4.dat` | 從 microSD 讀設定與 `armstub=RPI_EFI.fd`（見 `config.txt`） | SD 上檔案 + `config.txt`；**不可**在 EDK 內插入 |
| 可選 TF-A | 平台／non-osi 組態 | 部分 ARM 平台會經 ATF；RPi4 edk2-platforms 路徑以 **PeilessSec 直接進 EDK** 為主 | 看 DSC／FDF；本追蹤 **不假設** TF-A 有可插點 |
| 載入 FD | VideoCore → DRAM | 把 `RPI_EFI.fd` 放到 `PcdFdBaseAddress`（RPi4 FDF：`BaseAddress = 0x00000000`） | PCD／FDF + 實機 CSV |

### 2) 本韌體可打點的路徑（檔名／函式）

| 階段 | 模組 | 函式（約略） | 交棒給 |
|---|---|---|---|
| SEC ASM | `BootTimeOptPkg/PeilessSec/AArch64/ModuleEntryPoint.S` | `_ModuleEntryPoint` → `ArmPlatformPeiBootAction` → `CEntryPoint` | C SEC |
| SEC C | `PeilessSec.c` | `CEntryPoint` → `SecMain` | PrePi 風格初始化（**無傳統 PEI 相位**） |
| PrePi | 同上 `SecMain` | `HobConstructor` → `MemoryPeim` → `PlatformPeim` → `DecompressFirstFv` → `LoadDxeCoreFromFv` | DXE Core |
| DXE Core | `MdeModulePkg/Core/Dxe/DxeMain.inf` | `DxeMain`（上游；本輪**未改**核心原始碼） | 排程 DXE Drivers |
| Trace DXE | `BootTimeTraceDxe` | `BootTimeTraceDxeEntryPoint` | 訂閱事件／記錄 LoadedImage |
| BDS | `MdeModulePkg/Universal/BdsDxe` + `PlatformBm.c` | `PlatformBootManagerBeforeConsole` 內 `EfiEventGroupSignal(EndOfDxe)`… | Boot####／App |
| TSL | `BootTimeTraceExport` 或 `BootTimeDump` | Export：**不**呼叫 EBS；Dump：**會** EBS（測試路徑） | Export 停在 deadloop；Dump 進 Runtime 前掛住 |

本平台是 **PeilessSec**（`RPi4.dsc` Components），不是 classic PEI Core／PEIM 鏈。

---

## 二、記憶體／韌體位址圖（實機 CSV 已驗證）

計時器頻率：**54 000 000 Hz**（ARM Generic Timer，`freq_hz` 欄）。  
`elapsed_ns_from_origin` 相對第一筆可觀測 tick（`SEC/C_ENTRY`）。

| 名稱 | 位址／大小（實機） | CSV 來源 | 意義 |
|---|---|---|---|
| **FD base**（`RPI_EFI.fd` 映射） | **`0x00000000`**，size **`0x003E0000`**（≈ 3.875 MiB） | `SEC/SERIAL_INIT` data0/data1 = `PcdFdBaseAddress` / `PcdFdSize` | VideoCore 把整份 FD 放到 DRAM 起點；`0x0` **不是缺值** |
| **FV base**（解壓後韌體卷） | **`0x00020000`**，size **`0x00390000`** | `PREPI/PLATFORM_PEIM`、`DECOMPRESS_FV` | SEC 之後 DXE 模組所在的 FV |
| UEFI 工作記憶體 base | **`0x37400000`**，region size **`0x04000000`**（64 MiB） | `SEC/C_ENTRY`、`HOB_CONSTRUCTOR`、`MEMORY_PEIM` | Hob／棧／DXE 配置用區域 |
| HOB list | **`0x37400000`** | `HOB_CONSTRUCTOR` data0 | `HobConstructor` 回傳 |
| Trace log HOB payload | **`0x37400050`**，struct size **`0x7820`** | `HOB_PUBLISH` | SEC→DXE 共用的追蹤緩衝 |
| BootTimeTraceDxe ImageBase | **`0x39291000`**，size **`0x11000`** | `DXE/TRACE_IMAGE` | Trace 驅動本身 |
| Export／BOOTAA64 ImageBase | **`0x38419000`**，size **`0xE000`** | `TSL/EXPORT_IMAGE`、`DRIVER_LOAD … BOOTAA64.EFI` | 匯出程式 |
| TransferList | **`0x0`**（本輪） | `C_ENTRY` data1 | 本次開機未帶 Firmware Handoff TransferList |

FDF 對應（建置組態）：

```text
RPi4.fdf:
  BaseAddress = 0x00000000|gArmTokenSpaceGuid.PcdFdBaseAddress
  … PcdFvBaseAddress / PcdFvSize …
```

DSC 註解記憶體地圖（與實測一致）：

```text
# 0x00000000 - 0x001F0000  FD (PcdFdBaseAddress, PcdFdSize)  …（註解區段；實際 FdSize 以 PCD/實測為準）
# PcdFvBaseAddress 起為 FV
```

---

## 三、七階段觀察點（實作狀態）

| 階段 | 實作 | CSV 典型事件 | 備註 |
|---|---|---|---|
| SEC | ✅ PeilessSec | `C_ENTRY`, `PLATFORM_INIT`, `SEC_MAIN`, `SERIAL_INIT` | 含 FD base／size |
| PEI／PrePi | ✅ 同檔 `SecMain` | `HOB_*`, `MEMORY_PEIM`, `PLATFORM_PEIM`, `DECOMPRESS_FV`, `LOAD_DXE_CORE` | GUID HOB 交棒 |
| DXE | ✅ TraceDxe | `TRACE_DXE_ENTRY`, `DRIVER_LOAD`（ImageBase/Size + FvFile GUID）, `PROTOCOL_INSTALL`, `EOD_NOTIFY` | DXE Core 本體未插點 |
| BDS | ✅ PlatformBm + TraceDxe | `EOD_SIGNAL`／`EOD_SIGNALLED` vs `EOD_DRIVER_SEEN`；`CONNECT_*`, `REFRESH_BOOT`, `READY_TO_BOOT` | 可對照發出 vs 收到 |
| TSL | ✅ Export | `TSL_ENTER`, `EXPORT_*` | 第一輪驗收路徑（可寫 SD） |
| RT | ⏳ | `RT_PENDING` | 需 Linux + efivarfs |
| AL | N/A | `AL_NA` | 本平台無 After Life 復原事件 |

---

## 四、實機時間線（2026-12-05，Pi 4B 4GB）

條件：無 HDMI、無 UART；`BOOTAA64.EFI` = `BootTimeTraceExport.efi`；DEBUG `RPI_EFI.fd`。

| seq | stage | event | elapsed（約） | 重點 data |
|---|---|---|---|---|
| 0 | SEC | `C_ENTRY` | 0 | UEFI mem `0x37400000` |
| 3 | SEC | `SERIAL_INIT` | ~25 ms | **FD `0x0` / size `0x3E0000`** |
| 4–5 | PREPI | HOB create／publish | ~26 ms | HOB @ `0x37400000`，trace @ `0x37400050` |
| 6 | PREPI | `MEMORY_PEIM` | ~109 ms | MMU／Memory HOB |
| 8–9 | PREPI | `DECOMPRESS_FV` → `LOAD_DXE_CORE` | ~326 ms | **FV `0x20000`**；交棒 DXE Core |
| 10 | DXE | `TRACE_DXE_ENTRY` | ~1.69 s | Core 已開始排程 Drivers |
| 102–105 | BDS | EndOfDxe 發出／Driver 收到／返回 | ~6.80–6.90 s | 平台 vs Driver 時點可分 |
| 106–107 | BDS | Connect | ~7.73–9.32 s | 裝置連線約 **1.6 s** |
| 108 | BDS | Refresh boot options | ~9.33 s | |
| 109–110 | BDS／TSL | ReadyToBoot／TSL_ENTER | ~15.0 s | BootCurrent = **1** |
| 111–113 | TSL | 載入 `BOOTAA64.EFI` → Export | ~15.3–15.9 s | ImageBase `0x38419000`；寫入 `boot-trace.csv` |

完整列（含每個 Driver 的 `ImageBase`／`ImageSize`／`FvFile(GUID)`）：見原始 CSV。

---

## 五、產物與 microSD 放置

### 建置產物（WSL）

- `Build/RPi4/DEBUG_GCC/FV/RPI_EFI.fd`
- `Build/RPi4/DEBUG_GCC/AARCH64/BootTimeTraceExport.efi`
- （可選）`Shell.efi`、`BootTimeDump.efi`

本機打包目錄（二進位通常不進 git）：`flash-trace-v1/`

### 卡上路徑（目前建議：Home 互動）

```text
（FAT 開機區）
  RPI_EFI.fd
  config.txt                 ← armstub=RPI_EFI.fd
  EFI/BOOT/BOOTAA64.EFI      ← BootTimeHome.efi
  BootTimeHome.efi / Dashboard / TraceExport / Dump / Shell.efi
  → Home：[1]Dashboard [2]Shell [3]Export [4]Dump [5]BIOS Setup
```

開機倒數約 **3 秒**：`F1`＝Shell、`ESC`＝Setup、`ENTER`＝Home。  
滑鼠：僅 AbsolutePointer + `BootTimeMouseCursorDxe` 軟游標（勿再裝 UsbMouseDxe）。

### 備份／還原

1. 備份現有 `RPI_EFI.fd`、`EFI/BOOT/BOOTAA64.EFI`。  
2. 失敗時覆寫回備份即可。  

---

## 六、CSV 欄位

```text
seq,stage,event,tick,freq_hz,elapsed_ns_from_origin,data0_hex,data1_hex,note,source_hint
```

- SEC→TSL 使用同一 `GetPerformanceCounter`／同一 `freq_hz`。  
- EBS 之後不可再寫 SD；footer 有 `SD_SAFE_UNTIL_EBS`／`EBS_OR_RT`。  
- `note` 欄有長度上限，長字串可能被截斷；完整語意以 `event` + `data0_hex`/`data1_hex` 為準。

---

## 七、驗收狀態

| 項目 | 狀態 |
|---|---|
| SEC／PrePi／DXE／BDS／TSL Export 建置 | ✅ WSL DEBUG |
| 實體 Pi 產生 `boot-trace.csv` | ✅ 2026-12-05 |
| FD／FV／UEFI region 位址寫入 CSV | ✅ |
| EBS 完整路徑／Linux efivarfs Runtime | ⏳ 下一輪 |
