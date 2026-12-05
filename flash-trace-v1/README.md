# flash-trace-v1

本目錄用來在本機暫存「可直接拷到 microSD」的建置產物。

- `RPI_EFI.fd`、`*.efi` 通常被根目錄 `.gitignore` 排除，**不會**推上 GitHub。  
- 請在 WSL 依 README／`docs/BOOT_TRACE.md` 自行建置後複製到此，或使用：

```text
~/edk2/Build/RPi4/DEBUG_GCC/FV/RPI_EFI.fd
~/edk2/Build/RPi4/DEBUG_GCC/AARCH64/BootTimeTraceExport.efi
```

實機 CSV 結果在 `sd-results/trace-20261205-115223/`。
