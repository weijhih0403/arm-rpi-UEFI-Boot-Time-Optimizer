# 實機 Boot Trace 擷取摘要（2026-12-07）

來源：Raspberry Pi 4 + 本專案 `RPI_EFI.fd`（含 Boot Trace v2 producer）  
操作：BootTime Home → **[4] Trace Export** → SD 根目錄 `boot-trace.csv`  
原始檔：[boot-trace.csv](boot-trace.csv)

計時器：`freq_hz = 54000000`（ARM Generic Timer）  
時間原點：`SEC/C_ENTRY`（`elapsed_ns_from_origin = 0`）  
本檔筆數：128 筆 Trace + 2 筆 META（未呼叫 ExitBootServices）

---

## 一、韌體／記憶體實體位址（本開機實測）

| 項目 | 實體位址 (data0) | 大小 (data1) | CSV 事件 |
|---|---|---|---|
| FD（`RPI_EFI.fd` 映射） | **`0x0`** | **`0x3E0000`** | `SERIAL_INIT` |
| FV（解壓後韌體卷） | **`0x20000`** | **`0x390000`** | `PLATFORM_PEIM` |
| UEFI 工作區 | **`0x37400000`** | **`0x4000000`**（64 MiB） | `HOB_CONSTRUCTOR` / `C_ENTRY` |
| HOB List | **`0x37400000`** | （同上區域） | `HOB_CONSTRUCTOR` |
| Trace LOG（GUID HOB payload） | **`0x37400050`** | **`0x7820`** | `HOB_PUBLISH` |
| BootTimeTraceDxe ImageBase | **`0x391EE000`** | **`0x11000`** | `TRACE_IMAGE` |
| BOOTAA64（Home）ImageBase | **`0x388DE000`** | **`0x1E000`** | `APP_LOAD` note=`\EFI\BOOT\BOOTAA64.EFI` |
| TraceExport ImageBase | **`0x388CE000`** | **`0x10000`** | `APP_LOAD_OK` / `EXPORT_IMAGE` |
| TransferList | **`0x0`** | — | `C_ENTRY` data1（本輪未帶） |

未觀測：VideoCore／`bootcode` 載入 FD 之前；函式級「入口位址」未單獨插點。

---

## 二、開機時間里程碑（相對 C_ENTRY）

| 事件 | 約略時間 | 意義 |
|---|---|---|
| `C_ENTRY` | 0 ms | 最早可觀測 C 入口 |
| `SERIAL_INIT` | ~62 ms | UART；已記下 FD base/size |
| `LOAD_DXE_CORE` | ~691 ms | 離開 PeilessSec → DXE Core |
| `TRACE_DXE_ENTRY` | ~2.10 s | Trace DXE 已上班 |
| `EOD_SIGNAL` | ~7.50 s | PlatformBm 發出 EndOfDxe |
| `CONNECT_BEGIN`→`END` | ~9.00 → ~11.33 s | 裝置連線約 **2.3 s** |
| `REFRESH_BOOT` / `BOOT_ORDER` | ~11.34 s | 刷新 Boot####；候選 **7** 個 |
| `READY_TO_BOOT` | ~15.09 s | **BootCurrent = Boot0001** |
| `APP_LOAD` BOOTAA64 | ~15.78 s | 載入 Home |
| `EXPORT_ENTRY` | ~22.70 s | Export 開始寫 CSV |

本輪 **無** `EBS_CALLBACK`（Export 路徑不呼叫 ExitBootServices）→ RT／進 OS 未觀測。  
`RT_PENDING`／`AL_NA` 為明示占位列，非實際進入 RT／AL。

---

## 三、Boot 選項（本開機）

- `BOOT_ORDER`：Data0=**7** 個候選  
- `BOOT_CANDIDATE`：Boot0000 … Boot0006（order#0…#6）  
- `READY_TO_BOOT`／`TSL_ENTER`：實際 **Boot0001**  
- 隨後載入 `\EFI\BOOT\BOOTAA64.EFI`（Home），再由 Home `APP_LOAD_TRY` → `\BootTimeTraceExport.efi`

（各 Boot#### 的 Description／完整 Device Path 在 Dashboard「Boot Trace」第二區即時讀 NVRAM；CSV 記的是編號與嘗試載入的 EFI 路徑。）

---

## 四、階段筆數

| Stage | 筆數（約） | 內容概要 |
|---|---|---|
| SEC | 4 | C_ENTRY … SERIAL_INIT |
| PREPI | 6 | HOB／Memory／FV／LoadDxeCore |
| DXE | 93 | Trace 上班 + 大量 `DRIVER_LOAD` |
| BDS | 15 | EOD／Connect／BootOrder／ReadyToBoot |
| TSL | 8 | APP_LOAD／Export |
| RT | 1 | `RT_PENDING`（占位） |
| AL | 1 | `AL_NA`（占位） |

`DRIVER_LOAD` 細節見 CSV 中 DXE 列（ImageBase／Size／FvFile GUID 或路徑）。

---

## 五、與功能對照

| Dashboard／功能 | 本 CSV |
|---|---|
| Boot Trace 時間線 | ✅ 同源整本 LOG |
| FD／FV／HOB 位址 | ✅ 上表 |
| BootOrder／嘗試的 Boot#### | ✅ |
| Home→Export Load／Start | ✅ |
| ExitBootServices | ❌ 尚未觀測 |
| Boot-Time Measurements（Profiler 毫秒細表） | ❌ 不在此 CSV（NVRAM／Dump） |
| EC Status | ❌ 另頁探測，不寫入 Trace CSV |
| Seven Stages 教學文案 | ❌ 教學頁；實測數字同源 Trace |

---

## 六、欄位說明

```text
seq,stage,event,tick,freq_hz,elapsed_ns_from_origin,data0_hex,data1_hex,note,source_hint
```

完整列請直接開啟 [boot-trace.csv](boot-trace.csv)。
