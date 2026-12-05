Raspberry Pi 4B Boot Trace v1 — microSD layout
==============================================

COPY TO FAT BOOT PARTITION (keep existing Raspberry firmware files):
  RPI_EFI.fd
  config.txt
  EFI/BOOT/BOOTAA64.EFI   (= BootTimeTraceExport.efi)
  BootTimeTraceExport.efi (optional duplicate at root)

BACKUP FIRST:
  Copy current RPI_EFI.fd and EFI/BOOT/BOOTAA64.EFI off the card.

RESTORE:
  Put the backed-up files back.

TEST:
  Insert SD into Pi 4B, power ~60s, power off, read boot-trace.csv on Windows.

Built: WSL DEBUG_GCC RPi4
