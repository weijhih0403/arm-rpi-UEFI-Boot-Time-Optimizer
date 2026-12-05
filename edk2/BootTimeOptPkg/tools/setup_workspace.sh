#!/usr/bin/env bash
# setup_workspace.sh — 在 Linux/WSL 一次準備 edk2-platforms / edk2-non-osi / 交叉編譯器，並整合本專案
set -euo pipefail

EDK2_ROOT="${EDK2_ROOT:-$HOME/edk2}"
PLATFORMS_ROOT="${PLATFORMS_ROOT:-$HOME/edk2-platforms}"
NONOSI_ROOT="${NONOSI_ROOT:-$HOME/edk2-non-osi}"
INSTALL_DEPS="${INSTALL_DEPS:-1}"
DO_BUILD="${DO_BUILD:-0}"
MODE="${MODE:-baseline}"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

echo "== BootTime ARM workspace setup =="
echo "EDK2_ROOT      : $EDK2_ROOT"
echo "PLATFORMS_ROOT : $PLATFORMS_ROOT"
echo "NONOSI_ROOT    : $NONOSI_ROOT"

if [[ ! -d "$EDK2_ROOT" ]]; then
  echo "ERROR: edk2 not found at $EDK2_ROOT (clone edk2 first)."
  exit 1
fi

if [[ "$INSTALL_DEPS" == "1" ]]; then
  echo "Installing build dependencies (needs sudo)..."
  sudo apt-get update
  sudo DEBIAN_FRONTEND=noninteractive apt-get install -y \
    gcc-aarch64-linux-gnu g++-aarch64-linux-gnu build-essential \
    uuid-dev acpica-tools nasm python3 python3-pip git rsync
fi

if [[ ! -d "$PLATFORMS_ROOT/.git" ]]; then
  echo "Cloning edk2-platforms..."
  git clone --depth 1 https://github.com/tianocore/edk2-platforms.git "$PLATFORMS_ROOT"
else
  echo "edk2-platforms already present."
fi

if [[ ! -d "$NONOSI_ROOT/.git" ]]; then
  echo "Cloning edk2-non-osi (TF-A blobs for RPi)..."
  git clone --depth 1 https://github.com/tianocore/edk2-non-osi.git "$NONOSI_ROOT"
else
  echo "edk2-non-osi already present."
fi

# BaseTools
if [[ ! -f "$EDK2_ROOT/BaseTools/Source/C/bin/GenFw" && ! -f "$EDK2_ROOT/BaseTools/Source/C/bin/GenFw.exe" ]]; then
  echo "Building BaseTools..."
  make -C "$EDK2_ROOT/BaseTools" -j"$(nproc)"
fi

bash "$SCRIPT_DIR/integrate_into_workspace.sh" --edk2 "$EDK2_ROOT" --platforms "$PLATFORMS_ROOT"

export GCC_AARCH64_PREFIX="${GCC_AARCH64_PREFIX:-aarch64-linux-gnu-}"
if ! command -v "${GCC_AARCH64_PREFIX}gcc" >/dev/null 2>&1; then
  echo "ERROR: cross compiler ${GCC_AARCH64_PREFIX}gcc not found."
  exit 1
fi

if [[ "$DO_BUILD" == "1" ]]; then
  bash "$SCRIPT_DIR/build_rpi4.sh" \
    --edk2 "$EDK2_ROOT" \
    --platforms "$PLATFORMS_ROOT" \
    --non-osi "$NONOSI_ROOT" \
    --mode "$MODE" \
    --build
fi

echo "Setup complete."
echo "Next build (if not already):"
echo "  $SCRIPT_DIR/build_rpi4.sh --edk2 $EDK2_ROOT --platforms $PLATFORMS_ROOT --non-osi $NONOSI_ROOT --mode baseline --build"
