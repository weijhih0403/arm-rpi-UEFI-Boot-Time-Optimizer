#!/usr/bin/env bash
LOG="/mnt/c/Users/WEIJHIH0403/.cursor/projects/c-Users-WEIJHIH0403-Desktop-time-Measurement/terminals/516179.txt"
grep -E "error:|fatal error|undefined reference|error [0-9]{4}" "$LOG" | head -50
echo "==== tail ===="
tail -60 "$LOG"
