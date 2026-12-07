# 樹莓派版：UEFI 開機時間量測與路徑追蹤

倉庫：https://github.com/weijhih0403/arm-rpi-UEFI-Boot-Time-Optimizer

如果你已經讀過筆記裡的 **「七棒接力」**（SEC → PEI → DXE → BDS → TSL → RT → AL），  
每一棒只問三件事：**我有什麼資源？我初始化什麼？下一棒交給誰？**  
這個專案就是把同一套問題，搬到 **實體 Raspberry Pi 4** 上，用檔案證明答案。

---

## 〇、先用你熟悉的詞對齊（x86 筆記 → 這台 Pi）

| 你在筆記裡熟悉的 | 在這台樹莓派上大約是 |
|---|---|
| 主機板 SPI Flash 裡的 BIOS／UEFI 映像 | microSD 上的 **`RPI_EFI.fd`**（整包 UEFI 韌體） |
| 上電後 CPU 從 Flash 取指（經 PCH／SPI） | VideoCore 先讀 SD 上的 `bootcode.bin`／`start4.elf`，再依 `config.txt` 把 `RPI_EFI.fd` 載入記憶體 |
| 七棒裡的 SEC／PEI／DXE／BDS… | **一樣是那七棒的名字**；但 RPi4 的 EDK 路徑是 **PeilessSec**（SEC 裡兼做很多以前 PEI 會做的事，沒有獨立 PEI Core 長跑） |
| OVMF + QEMU（x86 量測專案） | 這裡改成 **真機 + microSD**（也可選 UART） |
| `BOOTX64.EFI` | **`BOOTAA64.EFI`**（一樣是「預設要跑的那個 EFI 程式」，只是架構變 AArch64） |
| NVRAM／UEFI Variable（關機後還在的小倉庫） | 同概念；可用 Shell 的 `dmpstore` 或我們的量測變數讀出來 |
| ExitBootServices（EBS） | 同概念：呼叫後 Boot Services 結束，**之後就不能再輕鬆寫 SD** |

一句話：  
**x86 筆記教你「開機接力規則」；這個 repo 在 Pi 上「真的跑一輪接力，並把各棒的打卡條寫進 microSD」。**

---

## 一、這個專案在做什麼（兩個工具，別混）

### 1）開機時間量測（BootTime 套件）

像跑碼表：記下大區間（例如 EndOfDxe → ReadyToBoot 多久），可寫進 NVRAM，再用 Dump／Dashboard／序列埠 CSV 看。

主要角色（先當「人」記，再對檔名）：

| 角色 | 檔案（概念） | 做什麼 |
|---|---|---|
| 計時員 | `BootTimeProfilerDxe` | DXE 裡掛著；EndOfDxe／ReadyToBoot／EBS 時更新摘要 |
| BDS 細分碼表 | `BootTimeBdsProbeLib` + `PlatformBm.c` | 在「選碟／連裝置」那棒把時間切細 |
| 印表機 | `BootTimeDump` | 把結果印成 CSV，並呼叫 **ExitBootServices**（EBS 測試路徑） |
| 螢幕選單 | `BootTimeDashboard` | 互動看結果；**不會**幫你走完 EBS |

### 2）開機路徑追蹤（Boot Trace）— 對你學七階段最有用

回答筆記裡的三件事，並寫成 **`boot-trace.csv`**（插卡回 Windows 就能開）：

- **誰啟動？**（SEC？PlatformBm？哪個 Driver？）
- **讀／做了什麼？**（FD／FV 位址、ImageBase、連裝置…）
- **交給誰？**（例如 `LOAD_DXE_CORE`、載入 `BOOTAA64.EFI`）

詳細對照與實機位址表：[`docs/BOOT_TRACE.md`](docs/BOOT_TRACE.md)  
實機原始檔：[sd-results/trace-20261205-115223/boot-trace.csv](sd-results/trace-20261205-115223/boot-trace.csv)

---

## 二、開機在 Pi 上長怎樣（對照七棒）

```text
通電
  →（還不是七棒）Boot ROM / VideoCore 從 microSD 載入 start4.elf 等
  → 依 config.txt：armstub=RPI_EFI.fd，把韌體放到記憶體
  → 【SEC / PrePi】PeilessSec：最早 C 程式、建 HOB、解壓 FV、載入 DXE Core
  → 【DXE】DXE Core 載入一堆 Driver（含我們的 Trace / Profiler）
  → 【BDS】PlatformBm：發 EndOfDxe、連裝置、整理 Boot####、ReadyToBoot
  → 【TSL】跑 EFI\BOOT\BOOTAA64.EFI
        ├─ 若是 BootTimeTraceExport → 寫 boot-trace.csv（可拔卡；本輪推薦）
        └─ 若是 BootTimeDump       → 印量測 CSV 並 ExitBootServices（之後難寫 SD）
  → 【RT】真正用 UEFI 開 Linux 之後才完整談（本輪 CSV 標 RT_PENDING）
  → 【AL】這條 Pi 路徑一般標「本次不適用」
```

**實機已量到的韌體位置（記住這三個就夠）：**

| 名稱 | 位址 | 白話 |
|---|---|---|
| FD（整包 `RPI_EFI.fd`） | base **`0x0`**，大小 **`0x3E0000`** | 映像被放到記憶體從 0 開始的地方（`0` 是真的，不是沒讀到） |
| FV（解壓後的韌體卷） | base **`0x20000`** | Driver／DXE 模組多半從這裡被載出來 |
| UEFI 工作區 | base **`0x37400000`** | HOB、棧、配置記憶體用的區域 |

計時器約 **54 MHz**；從 SEC 第一筆打點到 ReadyToBoot 大約 **15 秒**（DEBUG 建置、該次環境）。

---

## 三、倉庫裡有什麼（先認目錄）

```text
arm-rpi-UEFI-Boot-Time-Optimizer/
  README.md                 ← 你現在看的
  docs/BOOT_TRACE.md        ← 七階段 × 打點 × 位址詳解
  sd-results/               ← 實機留下的檔（CSV、dmpstore）
  edk2/BootTimeOptPkg/      ← 量測 + 追蹤的程式（要併進完整 edk2 才能編）
  edk2-platforms/.../RPi4/  ← 平台配方（dsc/fdf）與 BDS 打點
```

這份 repo **不是**完整 edk2 原始碼樹，而是「量測／追蹤套件 + 平台補丁」。  
本機要用 WSL 把套件併進 `~/edk2` + `~/edk2-platforms` 再編譯（細節見下方「建置」）。

對照舊的 x86／QEMU 專案：工作區裡的 `x86-UEFI-Boot-Time-Optimizer-upload`。

---

## 四、你現在最該怎麼玩（無 HDMI、無 USB-TTL 也可以）

目標：拔卡回 Windows，打開 **`boot-trace.csv`**，用眼睛走完七棒打卡。

1. 用已建好的追蹤版韌體（或自己編一輪，見下一節）  
2. SD 開機區放好：
   - 原廠：`bootcode.bin`、`start4.elf`、`fixup4.dat`、DTB…  
   - 本專案：`RPI_EFI.fd`、`config.txt`（裡面有 `armstub=RPI_EFI.fd`）  
   - `EFI/BOOT/BOOTAA64.EFI` = **`BootTimeHome.efi`**（開機直接進操作選單）
   - 同卡再放：`BootTimeDashboard.efi`、`BootTimeTraceExport.efi`、`Shell.efi`、`BootTimeDump.efi`
3. 插鍵盤（有線、直插；Pi4 可先試 USB2 黑口）＋ HDMI → 通電  
4. 倒數約 **3 秒**進 **BootTime Home**（或 `F1`＝Shell／`ESC`＝Setup）  
5. Home 選單：
   - `1` → **Dashboard**（互動介面，建議）  
   - `2` → Shell  
   - `3` → Export（寫 `boot-trace.csv`）  
   - `4` → Dump（會 EBS）  
   - `R`／`0` → 重開／停住拔卡  

**無螢幕／無鍵盤：** 在 Home 選 `3` 寫 CSV，或暫時把 `BOOTAA64.EFI` 改回 Export 自動寫檔。

**備份／還原：** 改卡前先把舊的 `RPI_EFI.fd` 和 `EFI/BOOT/BOOTAA64.EFI` 拷走；壞了就蓋回去。

> 若改跑 `BootTimeDump` 當 `BOOTAA64.EFI`：一開機就走 **EBS**，適合量完整碼表，但不要指望再寫 SD／用鍵盤。

---

## 五、建置（WSL／Linux；對應你「會編 EDK」的那一步）

需要：

- 完整 `edk2`、`edk2-platforms`、`edk2-non-osi`（版本請對齊，例如 platforms `202603-before-platform-removals`）
- AArch64 交叉編譯器（`GCC_AARCH64_PREFIX`；EDK 工具鏈名是 **GCC**）
- 建議在 WSL，不要指望純 Windows MSVC 直接編 RPi 平台

```bash
cd "/mnt/c/Users/WEIJHIH0403/Desktop/time-Measurement/arm-rpi-UEFI-Boot-Time-Optimizer/edk2/BootTimeOptPkg/tools"
chmod +x *.sh

export EDK2_ROOT="$HOME/edk2"
export INSTALL_DEPS=1
export DO_BUILD=1
export MODE=baseline
./setup_workspace.sh
```

或分步：`integrate_into_workspace.sh` → `build_rpi4.sh --build`。

常見產物：

```text
~/edk2/Build/RPi4/DEBUG_GCC/FV/RPI_EFI.fd
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/BootTimeTraceExport.efi
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/BootTimeDump.efi
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/BootTimeDashboard.efi
```

燒卡輔助：`prepare_sd_card.sh`／`.ps1`（還要準備 [raspberrypi/firmware](https://github.com/raspberrypi/firmware) 的 `boot/`）。

`MODE=optimized`：多開紀錄開關，**不是**「已經把開機加速好了」。

---

## 六、進階：有 USB-TTL 時

接 GPIO 14/15，**115200 8N1**，可用 `run_benchmark_rpi.ps1` 重複開機抓序列埠 CSV，再用 `compare_ab.ps1` 比兩組。  
這比較像筆記裡用 log／碼表做 A/B；**學七階段交棒仍建議先看 `boot-trace.csv`。**

另一條無 UART、只驗證 NVRAM 的 Shell＋`dmpstore` 流程（要帶套件 GUID）見下方「實機結果 B」與舊步驟說明；GUID：

`8a245d0d-4d47-4f6f-947f-38650ec86a20`

---

## 七、實機結果（2026-12-05，Pi 4B 4GB）

### A）Boot Trace（建議你先打開這個學）

- 檔案：[sd-results/trace-20261205-115223/boot-trace.csv](sd-results/trace-20261205-115223/boot-trace.csv)
- 解讀：[docs/BOOT_TRACE.md](docs/BOOT_TRACE.md)

你可以用 CSV 對筆記練習：

| 筆記問題 | CSV 裡怎麼找 |
|---|---|
| SEC 有沒有起來？ | `stage=SEC`，事件 `C_ENTRY`／`SERIAL_INIT` |
| 韌體放在哪個位址？ | `SERIAL_INIT` 的 data0/data1 = FD base/size |
| 何時交給 DXE？ | `PREPI/LOAD_DXE_CORE` |
| BDS 誰發 EndOfDxe、誰收到？ | `EOD_SIGNAL` vs `EOD_NOTIFY`／`EOD_DRIVER_SEEN` |
| 何時進入 TSL？ | `READY_TO_BOOT` → `TSL_ENTER` → 載入 `BOOTAA64.EFI` |

### B）較早一輪：Shell 把 NVRAM 摘要寫回 SD

- 目錄：[sd-results/20261205-113936/](sd-results/20261205-113936/)
- 有 `BootTimeSummary`／`BootTimeBdsBreakdown`；該輪 Shell 開機，**沒有**完整 EBS 摘要很正常

粗碼表（Shell 當次）：Entry→EndOfDxe ≈ **5.25 s**；EndOfDxe→ReadyToBoot ≈ **8.17 s**；到 ReadyToBoot 合計 ≈ **13.42 s**。

---

## 八、限制（讀筆記時常見陷阱）

1. **Dump ≠ 已開進 Linux**：它會 EBS 然後停住，用來測「交接前最後一棒」，不是完整 RT。  
2. **optimized 模式 ≠ 開機變快**：只是多記東西。  
3. **SD 上仍要原廠 VideoCore 檔**；本專案主要提供 `RPI_EFI.fd` 與量測／追蹤 EFI。  
4. 真機時間會受電源、SD、外接裝置影響；比較時條件要固定。  
5. RT／AL：本輪 Trace 已標「待 Linux」／「本次不適用」，不要硬說已經量完七棒全部。

---

## 九、建議閱讀順序（配合你的 Notion）

1. 筆記：七棒接力 + 每棒三問  
2. 本 README §〇～§二（對齊詞彙與 Pi 路徑）  
3. 打開 `boot-trace.csv`，用 §七表格對答案  
4. [`docs/BOOT_TRACE.md`](docs/BOOT_TRACE.md)（位址圖、打點落點）  
5. 有需要再回頭建置／燒卡／UART 量測

有 UART、要驗證「EBS 回呼 vs EBS 成功返回」、或 Linux `efivarfs` 讀 Runtime 變數，那是下一輪實驗，不是讀這份 README 的門檻。
