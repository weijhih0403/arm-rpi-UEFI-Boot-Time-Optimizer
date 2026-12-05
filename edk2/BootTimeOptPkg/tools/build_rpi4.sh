#!/usr/bin/env bash
# build_rpi4.sh — Linux/WSL 建置 Raspberry Pi 4 AARCH64 UEFI（含 BootTimeOptPkg）
set -euo pipefail

EDK2_ROOT=""
PLATFORMS_ROOT=""
NONOSI_ROOT=""
MODE="baseline"
TARGET="RELEASE"
TOOLCHAIN="GCC"
DO_BUILD=0

usage() {
  cat <<EOF
Usage: $0 --edk2 <path> --platforms <path> [--non-osi <path>] [--mode baseline|optimized] [--target RELEASE|DEBUG] [--toolchain GCC5] [--build]
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --edk2) EDK2_ROOT="$2"; shift 2 ;;
    --platforms) PLATFORMS_ROOT="$2"; shift 2 ;;
    --non-osi) NONOSI_ROOT="$2"; shift 2 ;;
    --mode) MODE="$2"; shift 2 ;;
    --target) TARGET="$2"; shift 2 ;;
    --toolchain) TOOLCHAIN="$2"; shift 2 ;;
    --build) DO_BUILD=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown arg: $1"; usage; exit 1 ;;
  esac
done

[[ -n "$EDK2_ROOT" && -d "$EDK2_ROOT" ]] || { echo "Need --edk2"; exit 1; }
[[ -n "$PLATFORMS_ROOT" && -d "$PLATFORMS_ROOT" ]] || { echo "Need --platforms"; exit 1; }

if [[ "$MODE" == "optimized" ]]; then
  POLICY=TRUE
else
  POLICY=FALSE
fi
HOTSPOT="$POLICY"
DSC="Platform/RaspberryPi/RPi4/RPi4.dsc"
PCD_POLICY="gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnablePolicy=${POLICY}"
PCD_HOTSPOT="gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnableHotspot=${HOTSPOT}"

export WORKSPACE="$EDK2_ROOT"
# Keep platforms/non-osi reachable under WORKSPACE via symlinks to avoid BaseTools path bugs.
ln -sfn "$PLATFORMS_ROOT" "${EDK2_ROOT}/edk2-platforms"
export PACKAGES_PATH="${EDK2_ROOT}:${EDK2_ROOT}/edk2-platforms"
if [[ -n "$NONOSI_ROOT" && -d "$NONOSI_ROOT" ]]; then
  ln -sfn "$NONOSI_ROOT" "${EDK2_ROOT}/edk2-non-osi"
  export PACKAGES_PATH="${PACKAGES_PATH}:${EDK2_ROOT}/edk2-non-osi"
fi
export PYTHON_COMMAND="${PYTHON_COMMAND:-python3}"
# Prefer system cross gcc; fall back to user-local Arm GNU toolchain if present.
# Modern edk2 uses TOOL_CHAIN_TAG=GCC and ENV(GCC_AARCH64_PREFIX).
if [[ -z "${GCC_AARCH64_PREFIX:-}" ]]; then
  if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
    GCC_AARCH64_PREFIX="aarch64-linux-gnu-"
  elif [[ -x "${HOME}/opt/aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-gcc" ]]; then
    GCC_AARCH64_PREFIX="${HOME}/opt/aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-"
  else
    GCC_AARCH64_PREFIX="aarch64-linux-gnu-"
  fi
fi
export GCC_AARCH64_PREFIX
# Keep legacy alias for older docs/scripts.
export GCC5_AARCH64_PREFIX="${GCC5_AARCH64_PREFIX:-$GCC_AARCH64_PREFIX}"

echo "== RPi4 AARCH64 Boot-Time build =="
echo "WORKSPACE     : $WORKSPACE"
echo "PACKAGES_PATH : $PACKAGES_PATH"
echo "Mode          : $MODE (Policy/Hotspot=$POLICY)"
echo "Target/Tool   : $TARGET / $TOOLCHAIN"
echo "Cross prefix  : $GCC_AARCH64_PREFIX"

cd "$EDK2_ROOT"
# edksetup.sh references optional vars; disable nounset while sourcing.
set +u
# shellcheck disable=SC1091
source ./edksetup.sh
set -u

if [[ "$DO_BUILD" -eq 1 ]]; then
  build -a AARCH64 -t "$TOOLCHAIN" -p "$DSC" -b "$TARGET" \
    --pcd "$PCD_POLICY" --pcd "$PCD_HOTSPOT" -n "$(nproc)"
fi

BUILD_ROOT="${EDK2_ROOT}/Build/RPi4/${TARGET}_${TOOLCHAIN}"
echo "Expected outputs:"
echo "  FD        : ${BUILD_ROOT}/FV/RPI_EFI.fd"
echo "  Dump      : ${BUILD_ROOT}/AARCH64/BootTimeDump.efi"
echo "  Dashboard : ${BUILD_ROOT}/AARCH64/BootTimeDashboard.efi"
