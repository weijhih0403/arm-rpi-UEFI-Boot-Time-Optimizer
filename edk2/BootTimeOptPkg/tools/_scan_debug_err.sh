#!/usr/bin/env bash
grep -E "error:|fatal error|undefined reference|error [0-9A-F]{3,4}|Failed to" /tmp/rpi4_debug.log | head -40
echo "===="
tail -40 /tmp/rpi4_debug.log
