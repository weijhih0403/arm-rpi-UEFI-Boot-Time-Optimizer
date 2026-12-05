#!/usr/bin/env bash
set -euo pipefail
export HOME=/home/weijhih0403
export GCC_AARCH64_PREFIX="${HOME}/opt/aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-"
export PYTHON_COMMAND=python3
bash /mnt/c/Users/WEIJHIH0403/Desktop/time-Measurement/arm-rpi-UEFI-Boot-Time-Optimizer/edk2/BootTimeOptPkg/tools/build_rpi4.sh \
  --edk2 "${HOME}/edk2" \
  --platforms "${HOME}/edk2-platforms" \
  --non-osi "${HOME}/edk2-non-osi" \
  --mode baseline \
  --target RELEASE \
  --toolchain GCC \
  --build
