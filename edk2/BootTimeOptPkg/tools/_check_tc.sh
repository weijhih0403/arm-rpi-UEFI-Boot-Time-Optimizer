#!/usr/bin/env bash
set -euo pipefail
echo "=== Conf/tools_def.txt GCC tags ==="
grep -E '^\*_.*_GCC' /home/weijhih0403/edk2/Conf/tools_def.txt | head -20 || true
grep -n 'GCC5\|TOOLCHAIN' /home/weijhih0403/edk2/Conf/tools_def.txt | head -40 || true
echo "=== target.txt ==="
cat /home/weijhih0403/edk2/Conf/target.txt
echo "=== template GCC tags ==="
grep -n 'DEFINE GCC\|TAGNAME.*GCC' /home/weijhih0403/edk2/BaseTools/Conf/tools_def.template | head -40
echo "=== AARCH64 PREFIX lines in Conf ==="
grep -n 'AARCH64.*PREFIX\|GCC5_AARCH64' /home/weijhih0403/edk2/Conf/tools_def.txt | head -20 || true
