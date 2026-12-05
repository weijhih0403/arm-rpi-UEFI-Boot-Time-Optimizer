# Real Raspberry Pi capture dumps

## Boot path trace（完整交棒／位址）

- [trace-20261205-115223/boot-trace.csv](trace-20261205-115223/boot-trace.csv)  
  - 解讀與位址表：[docs/BOOT_TRACE.md](../docs/BOOT_TRACE.md)  
  - 含：`PcdFdBaseAddress=0x0`、`PcdFdSize=0x3E0000`、`PcdFvBaseAddress=0x20000`、UEFI region `0x37400000`、各 Driver ImageBase、BDS／TSL 時序

## NVRAM dmpstore（Shell 腳本輪）

- [20261205-113936/](20261205-113936/) — `uefi-check.txt`、`uefi-summary.txt`、`uefi-bds.txt` 等
