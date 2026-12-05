#!/usr/bin/env bash
# prepare_sd_card.sh — 準備 Raspberry Pi SD FAT 開機區
set -euo pipefail

BUILD_ROOT=""
SD_MOUNT=""
FW_DIR=""
INCLUDE_DUMP=0
INCLUDE_DASH=0
SKIP_FW=0

usage() {
  cat <<EOF
Usage: $0 --build-root <Build/RPi4/...> --sd <mountpoint> [--firmware-dir <rpi firmware boot>] [--dump] [--dashboard] [--skip-firmware]
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-root) BUILD_ROOT="$2"; shift 2 ;;
    --sd) SD_MOUNT="$2"; shift 2 ;;
    --firmware-dir) FW_DIR="$2"; shift 2 ;;
    --dump) INCLUDE_DUMP=1; shift ;;
    --dashboard) INCLUDE_DASH=1; shift ;;
    --skip-firmware) SKIP_FW=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown arg: $1"; usage; exit 1 ;;
  esac
done

[[ -d "$BUILD_ROOT" ]] || { echo "Missing --build-root"; exit 1; }
[[ -d "$SD_MOUNT" ]] || { echo "Missing --sd mount"; exit 1; }

FD="${BUILD_ROOT}/FV/RPI_EFI.fd"
DUMP="${BUILD_ROOT}/AARCH64/BootTimeDump.efi"
DASH="${BUILD_ROOT}/AARCH64/BootTimeDashboard.efi"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
OVERLAY="${SCRIPT_DIR}/sd-overlay"

[[ -f "$FD" ]] || { echo "Missing RPI_EFI.fd: $FD"; exit 1; }

echo "== Prepare Raspberry Pi SD =="
echo "SD : $SD_MOUNT"
echo "FD : $FD"

if [[ "$SKIP_FW" -eq 0 ]]; then
  [[ -n "$FW_DIR" && -d "$FW_DIR" ]] || {
    echo "Provide --firmware-dir (raspberrypi/firmware boot files) or --skip-firmware"
    exit 1
  }
  echo "Copying firmware from $FW_DIR ..."
  cp -a "$FW_DIR"/. "$SD_MOUNT"/
fi

cp -f "$FD" "$SD_MOUNT/RPI_EFI.fd"
if [[ -f "$OVERLAY/config.txt" ]]; then
  cp -f "$OVERLAY/config.txt" "$SD_MOUNT/config.txt"
fi
if [[ -f "$OVERLAY/cmdline.txt" ]]; then
  cp -f "$OVERLAY/cmdline.txt" "$SD_MOUNT/cmdline.txt"
fi

# Ensure required firmware basenames exist (warn only)
REQUIRED=(bootcode.bin start4.elf fixup4.dat)
for f in "${REQUIRED[@]}"; do
  if [[ ! -f "$SD_MOUNT/$f" ]]; then
    echo "WARNING: missing $f on SD (needed from raspberrypi/firmware)"
  fi
done

if [[ "$INCLUDE_DUMP" -eq 1 ]]; then
  [[ -f "$DUMP" ]] || { echo "Missing BootTimeDump.efi"; exit 1; }
  mkdir -p "$SD_MOUNT/EFI/BOOT"
  cp -f "$DUMP" "$SD_MOUNT/EFI/BOOT/BOOTAA64.EFI"
  cp -f "$DUMP" "$SD_MOUNT/BootTimeDump.efi"
  echo "Installed EFI/BOOT/BOOTAA64.EFI"
fi

if [[ "$INCLUDE_DASH" -eq 1 ]]; then
  [[ -f "$DASH" ]] || { echo "Missing BootTimeDashboard.efi"; exit 1; }
  cp -f "$DASH" "$SD_MOUNT/BootTimeDashboard.efi"
  echo "Copied BootTimeDashboard.efi"
fi

sync
echo "Done. UART CSV: 115200 8N1 on GPIO 14/15."
