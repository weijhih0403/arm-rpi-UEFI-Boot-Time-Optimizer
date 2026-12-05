#!/usr/bin/env bash
set -euo pipefail
export HOME=/home/weijhih0403
export GCC_AARCH64_PREFIX="${HOME}/opt/aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-"
export PYTHON_COMMAND=python3
export WORKSPACE="${HOME}/edk2"
export PACKAGES_PATH="${HOME}/edk2:${HOME}/edk2-platforms:${HOME}/edk2-non-osi"
cd "$WORKSPACE"
set +u
source ./edksetup.sh
set -u
# single thread to avoid races; also capture stderr
build -a AARCH64 -t GCC -p Platform/RaspberryPi/RPi4/RPi4.dsc -b RELEASE -n 1 \
  --pcd gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnablePolicy=FALSE \
  --pcd gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnableHotspot=FALSE \
  2>&1 | tee /tmp/rpi4_rebuild.log | tail -100
