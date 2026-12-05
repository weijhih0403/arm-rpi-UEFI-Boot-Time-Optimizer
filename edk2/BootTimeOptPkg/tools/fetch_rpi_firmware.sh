#!/usr/bin/env bash
# Download raspberrypi/firmware boot/ essentials into ~/raspberrypi-firmware/boot
set -euo pipefail

OUT="${1:-$HOME/raspberrypi-firmware/boot}"
TMP="/tmp/rpi-fw-fetch"
ZIP="$TMP/firmware-master.zip"

mkdir -p "$TMP"
cd "$TMP"

if [[ ! -f "$ZIP" ]]; then
  echo "Downloading raspberrypi/firmware (master)..."
  curl -L --retry 3 -o "$ZIP" \
    "https://github.com/raspberrypi/firmware/archive/refs/heads/master.zip"
fi

python3 - <<'PY'
import zipfile, pathlib, shutil
z = zipfile.ZipFile("/tmp/rpi-fw-fetch/firmware-master.zip")
out = pathlib.Path("/tmp/rpi-fw-fetch/boot")
if out.exists():
    shutil.rmtree(out)
out.mkdir(parents=True)
count = 0
for name in z.namelist():
    if not name.startswith("firmware-master/boot/"):
        continue
    if name.endswith("/"):
        continue
    rel = name[len("firmware-master/boot/") :]
    base = rel.split("/")[0]
    keep = (
        base == "bootcode.bin"
        or base.startswith(("start4", "fixup4", "bcm2711-"))
        or rel.startswith("overlays/")
    )
    if not keep:
        continue
    dest = out / rel
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(z.read(name))
    count += 1
print(f"extracted {count} files")
PY

rm -rf "$OUT"
mkdir -p "$(dirname "$OUT")"
cp -a /tmp/rpi-fw-fetch/boot "$OUT"
echo "Firmware ready at: $OUT"
ls "$OUT"/bootcode.bin "$OUT"/start4.elf "$OUT"/fixup4.dat "$OUT"/bcm2711-rpi-4-b.dtb
