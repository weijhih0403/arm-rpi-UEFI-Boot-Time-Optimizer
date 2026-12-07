# Real Raspberry Pi capture dumps

## Boot path trace（完整交棒／位址）

- **最新（2026-12-07，Home [4] Export，含 BootOrder／APP_LOAD）：**  
  [trace-20261207-094213/](trace-20261207-094213/)  
  - 原始：[boot-trace.csv](trace-20261207-094213/boot-trace.csv)  
  - 摘要（時間／FD·FV·HOB／Boot####）：[SUMMARY.md](trace-20261207-094213/SUMMARY.md)  
  - 解讀總表：[docs/BOOT_TRACE.md](../docs/BOOT_TRACE.md)

- [trace-20261205-115223/boot-trace.csv](trace-20261205-115223/boot-trace.csv)（較早一輪）  
  - 含：`PcdFdBaseAddress=0x0`、`PcdFdSize=0x3E0000`、`PcdFvBaseAddress=0x20000`、UEFI region `0x37400000`

## NVRAM dmpstore（Shell 腳本輪）

- [20261205-113936/](20261205-113936/) — `uefi-check.txt`、`uefi-summary.txt`、`uefi-bds.txt` 等
