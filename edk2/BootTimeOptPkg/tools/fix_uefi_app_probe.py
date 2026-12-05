from pathlib import Path

PROBE = "  BootTimeBdsProbeLib|BootTimeOptPkg/Library/BootTimeBdsProbeLib/BootTimeBdsProbeLib.inf"
SECTION = "[LibraryClasses.common.UEFI_APPLICATION]"

for model in ("RPi4", "RPi3"):
    path = Path(f"/home/weijhih0403/edk2-platforms/Platform/RaspberryPi/{model}/{model}.dsc")
    if not path.exists():
        continue
    text = path.read_text(encoding="utf-8")
    idx = text.find(SECTION)
    if idx < 0:
        print(f"missing section in {path}")
        continue
    next_hdr = text.find("\n[", idx + 1)
    block = text[idx:] if next_hdr < 0 else text[idx:next_hdr]
    if PROBE.strip() in block:
        print(f"already present: {path}")
        continue
    end = text.find("\n", idx)
    text = text[: end + 1] + PROBE + "\n" + text[end + 1 :]
    path.write_text(text, encoding="utf-8", newline="\n")
    print(f"inserted into {path}")
