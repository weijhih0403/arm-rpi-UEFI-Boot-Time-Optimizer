# flash-trace-v1

本目錄用來在本機暫存「可直接拷到 microSD」的建置產物。

## 完整互動流程（建議）

1. 拷到 SD 開機區：`RPI_EFI.fd`、`config.txt`、以及下方 `.efi`
2. **`EFI/BOOT/BOOTAA64.EFI` ← `BootTimeHome.efi`**（開機直接進操作選單）
3. 同卡再放（根目錄）：
   - `BootTimeHome.efi`、`BootTimeDashboard.efi`
   - `BootTimeTraceExport.efi`、`BootTimeDump.efi`、`Shell.efi`
4. 開機前插好 **有線 USB 鍵盤**＋HDMI
5. 倒數約 **3 秒**後進 Home；或 `F1` Shell／`ESC` Setup
6. Home 選單：
   - `1` Dashboard（互動介面，建議）
   - `2` Shell
   - `3` Export（寫 CSV）
   - `4` Dump（會 EBS）
   - `5` BIOS Setup（UiApp；系統軟游標可見）
   - `R` 重開／`0` 停住拔卡

### 滑鼠／游標（這版）

- 韌體**只**裝 `UsbMouseAbsolutePointerDxe`（已移除會搶綁的 `UsbMouseDxe`）
- `BootTimeMouseCursorDxe` 在 GOP 上畫系統級軟游標（Home／Setup 都看得到）
- Setup 文字 UI 仍以鍵盤為主；游標跟隨滑鼠位置

## 建置產物路徑（WSL）

```text
~/edk2/Build/RPi4/DEBUG_GCC/FV/RPI_EFI.fd
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/BootTimeTraceExport.efi
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/BootTimeDump.efi
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/BootTimeDashboard.efi
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/Shell.efi
```

`RPI_EFI.fd`、`*.efi` 通常被根目錄 `.gitignore` 排除，**不會**推上 GitHub。

實機 CSV 結果在 `sd-results/trace-20261205-115223/`。
