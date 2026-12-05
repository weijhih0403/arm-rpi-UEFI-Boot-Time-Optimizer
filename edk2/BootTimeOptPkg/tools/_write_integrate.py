from pathlib import Path

p = Path(__file__).with_name("integrate_into_workspace.sh")
p.write_text(
    """#!/usr/bin/env bash
# integrate_into_workspace.sh — overlay BootTime into edk2 / edk2-platforms
# dsc/fdf are surgically patched so older platforms tags still build.
set -euo pipefail

EDK2_ROOT=""
PLATFORMS_ROOT=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --edk2) EDK2_ROOT="$2"; shift 2 ;;
    --platforms) PLATFORMS_ROOT="$2"; shift 2 ;;
    *) echo "Usage: $0 --edk2 <path> --platforms <path>"; exit 1 ;;
  esac
done

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJ_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
SRC_PKG="$PROJ_ROOT/edk2/BootTimeOptPkg"
SRC_BM="$PROJ_ROOT/edk2-platforms/Platform/RaspberryPi/Library/PlatformBootManagerLib"

[[ -d "$SRC_PKG" ]] || { echo "Missing $SRC_PKG"; exit 1; }
[[ -d "$SRC_BM" ]] || { echo "Missing $SRC_BM"; exit 1; }
[[ -d "$EDK2_ROOT" ]] || { echo "Missing edk2: $EDK2_ROOT"; exit 1; }
[[ -d "$PLATFORMS_ROOT" ]] || { echo "Missing platforms: $PLATFORMS_ROOT"; exit 1; }

echo "Copy BootTimeOptPkg -> $EDK2_ROOT/BootTimeOptPkg"
rm -rf "$EDK2_ROOT/BootTimeOptPkg"
mkdir -p "$EDK2_ROOT/BootTimeOptPkg"
cp -a "$SRC_PKG"/. "$EDK2_ROOT/BootTimeOptPkg/"

DST_BM="$PLATFORMS_ROOT/Platform/RaspberryPi/Library/PlatformBootManagerLib"
echo "Copy PlatformBootManagerLib -> $DST_BM"
mkdir -p "$DST_BM"
cp -a "$SRC_BM"/. "$DST_BM/"

echo "Surgically patch RPi3/RPi4 dsc+fdf for BootTimeOptPkg"
python3 "$SCRIPT_DIR/apply_boottime_to_rpi_dsc.py" --platforms "$PLATFORMS_ROOT"

echo "Integration complete."
""",
    encoding="utf-8",
    newline="\n",
)
print("wrote", p)
