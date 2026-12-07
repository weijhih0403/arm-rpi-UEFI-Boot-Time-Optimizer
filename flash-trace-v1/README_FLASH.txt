flash-trace-v1 — copy onto the FAT boot partition of the microSD

Default interactive entry (NEW):
  EFI/BOOT/BOOTAA64.EFI  = BootTimeHome.efi
  -> boots into an operable menu (not stuck at BIOS / Export halt)

Also copy to SD root:
  RPI_EFI.fd
  config.txt
  BootTimeHome.efi
  BootTimeDashboard.efi
  BootTimeTraceExport.efi
  BootTimeDump.efi
  Shell.efi

Home menu keys / USB mouse:
  [1] Continue boot / Enter OS
  [2] Dashboard   (Esc / 4 / Q returns to Home)
  [3] UEFI Shell
  [4] Trace Export (write boot-trace.csv)
  [5] Dump (ExitBootServices)
  [6] BIOS Setup (UiApp / Boot Manager Menu)
  [R] Reset
  [0] Halt
  After leaving an app: press any key to redraw Home.
  Mouse: move up/down, Left-click = select, Right-click = Esc

Firmware mouse stack (IMPORTANT):
  - UsbMouseDxe REMOVED (Version 0xA would steal HID and block AbsolutePointer)
  - UsbMouseAbsolutePointerDxe ONLY
  - BootTimeMouseCursorDxe = system-wide GOP soft cursor (visible in Home AND Setup)

Boot prompt timeout is ~3 seconds (ENTER still starts Home).
F1=Shell, ESC=Setup still work during countdown.
