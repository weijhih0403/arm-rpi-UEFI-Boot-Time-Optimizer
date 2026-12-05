#!/usr/bin/env bash
grep -n 'GCC_AARCH64_PREFIX\|TAGNAME.*=.*GCC[^0-9]\|RELEASE_GCC_' /home/weijhih0403/edk2/BaseTools/Conf/tools_def.template | head -50
echo '--- Conf copy ---'
grep -n 'GCC_AARCH64_PREFIX\|^\*_GCC_AARCH64' /home/weijhih0403/edk2/Conf/tools_def.txt | head -30
