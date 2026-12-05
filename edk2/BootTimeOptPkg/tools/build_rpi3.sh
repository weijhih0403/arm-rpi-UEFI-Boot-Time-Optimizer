#!/usr/bin/env bash
# build_rpi3.sh — Linux/WSL 建置 Raspberry Pi 3 AARCH64 UEFI（含 BootTimeOptPkg）
set -euo pipefail

EDK2_ROOT=""
PLATFORMS_ROOT=""
NONOSI_ROOT=""
MODE="baseline"
TARGET="RELEASE"
TOOLCHAIN="GCC"
DO_BUILD=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --edk2) EDK2_ROOT="$2"; shift 2 ;;
    --platforms) PLATFORMS_ROOT="$2"; shift 2 ;;
    --non-osi) NONOSI_ROOT="$2"; shift 2 ;;
    --mode) MODE="$2"; shift 2 ;;
    --target) TARGET="$2"; shift 2 ;;
    --toolchain) TOOLCHAIN="$2"; shift 2 ;;
    --build) DO_BUILD=1; shift ;;
    *) echo "Usage: $0 --edk2 <p> --platforms <p> [--non-osi <p>] [--mode baseline|optimized] [--build]"; exit 1 ;;
  esac
done

[[ -d "$EDK2_ROOT" && -d "$PLATFORMS_ROOT" ]] || { echo "Need --edk2 and --platforms"; exit 1; }

if [[ "$MODE" == "optimized" ]]; then POLICY=TRUE; else POLICY=FALSE; fi
DSC="Platform/RaspberryPi/RPi3/RPi3.dsc"

export WORKSPACE="$EDK2_ROOT"
ln -sfn "$PLATFORMS_ROOT" "${EDK2_ROOT}/edk2-platforms"
export PACKAGES_PATH="${EDK2_ROOT}:${EDK2_ROOT}/edk2-platforms"
if [[ -n "$NONOSI_ROOT" && -d "$NONOSI_ROOT" ]]; then
  ln -sfn "$NONOSI_ROOT" "${EDK2_ROOT}/edk2-non-osi"
  export PACKAGES_PATH="${PACKAGES_PATH}:${EDK2_ROOT}/edk2-non-osi"
fi
export PYTHON_COMMAND="${PYTHON_COMMAND:-python3}"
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
export GCC5_AARCH64_PREFIX="${GCC5_AARCH64_PREFIX:-$GCC_AARCH64_PREFIX}"

cd "$EDK2_ROOT"
set +u
# shellcheck disable=SC1091
source ./edksetup.sh
set -u

if [[ "$DO_BUILD" -eq 1 ]]; then
  build -a AARCH64 -t "$TOOLCHAIN" -p "$DSC" -b "$TARGET" \
    --pcd "gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnablePolicy=${POLICY}" \
    --pcd "gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnableHotspot=${POLICY}" \
    -n "$(nproc)"
fi

echo "FD: ${EDK2_ROOT}/Build/RPi3/${TARGET}_${TOOLCHAIN}/FV/RPI_EFI.fd"
