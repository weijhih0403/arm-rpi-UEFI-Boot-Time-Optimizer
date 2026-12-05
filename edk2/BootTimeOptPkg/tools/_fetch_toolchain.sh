#!/usr/bin/env bash
set -euo pipefail
mkdir -p /home/weijhih0403/opt
cd /home/weijhih0403/opt
if [[ ! -x aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-gcc ]]; then
  echo "Downloading Arm GNU toolchain (user-local, no sudo)..."
  URL="https://developer.arm.com/-/media/Files/downloads/gnu/13.2.Rel1/binrel/arm-gnu-toolchain-13.2.Rel1-x86_64-aarch64-none-linux-gnu.tar.xz"
  if command -v curl >/dev/null; then
    curl -L --fail -o toolchain.tar.xz "$URL"
  else
    wget -O toolchain.tar.xz "$URL"
  fi
  tar -xf toolchain.tar.xz
  DIR=$(ls -d arm-gnu-toolchain-*-aarch64-none-linux-gnu | head -1)
  ln -sfn "$DIR" aarch64-none-linux-gnu
  rm -f toolchain.tar.xz
fi
/home/weijhih0403/opt/aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-gcc --version | head -1
