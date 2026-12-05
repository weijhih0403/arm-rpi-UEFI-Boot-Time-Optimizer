#!/usr/bin/env python3
"""Surgically inject BootTimeOptPkg into stock RPi3/RPi4 dsc+fdf without replacing whole files."""
from __future__ import annotations

import argparse
import pathlib
import re
import sys


PACKAGES_BLOCK = """
################################################################################
#
# Packages used by this platform (BootTimeOptPkg for measurement PCDs / libs)
#
################################################################################
[Packages]
  MdePkg/MdePkg.dec
  MdeModulePkg/MdeModulePkg.dec
  BootTimeOptPkg/BootTimeOptPkg.dec

"""

COMPONENTS_BLOCK = """
  #
  # Boot time measurement modules (AARCH64 / Raspberry Pi)
  #
  BootTimeOptPkg/BootTimeProfilerDxe/BootTimeProfilerDxe.inf
  BootTimeOptPkg/BootTimeHotspotDxe/BootTimeHotspotDxe.inf {
    <LibraryClasses>
      PcdLib|MdePkg/Library/DxePcdLib/DxePcdLib.inf
  }
  BootTimeOptPkg/BootTimeDump/BootTimeDump.inf {
    <LibraryClasses>
      PcdLib|MdePkg/Library/DxePcdLib/DxePcdLib.inf
  }
  BootTimeOptPkg/BootTimeDashboard/BootTimeDashboard.inf
"""

FDF_BLOCK = """
  #
  # Boot time measurement / dump / dashboard (AARCH64)
  #
  INF BootTimeOptPkg/BootTimeProfilerDxe/BootTimeProfilerDxe.inf
  INF BootTimeOptPkg/BootTimeHotspotDxe/BootTimeHotspotDxe.inf
  INF BootTimeOptPkg/BootTimeDump/BootTimeDump.inf
  INF BootTimeOptPkg/BootTimeDashboard/BootTimeDashboard.inf

"""


def ensure_once(text: str, needle: str) -> bool:
    return needle in text


def patch_dsc(path: pathlib.Path) -> None:
    text = path.read_text(encoding="utf-8")
    if "BootTimeOptPkg/BootTimeProfilerDxe" in text:
        print(f"skip dsc already patched: {path}")
        return

    if "[Packages]" not in text:
        text = re.sub(
            r"(!endif\n\n################################################################################\n#\n# Library Class section)",
            "!endif\n" + PACKAGES_BLOCK + r"\n################################################################################\n#\n# Library Class section",
            text,
            count=1,
            flags=re.M,
        )
        if "[Packages]" not in text:
            # fallback: insert before first LibraryClasses include
            text = text.replace(
                "!include MdePkg/MdeLibs.dsc.inc",
                PACKAGES_BLOCK + "!include MdePkg/MdeLibs.dsc.inc",
                1,
            )

    def add_lib(section_header: str, line: str, src: str) -> str:
        if line in src:
            return src
        pattern = re.compile(re.escape(section_header) + r"\n(?:.*\n)*?")
        # Insert after section header line
        if section_header not in src:
            return src
        idx = src.find(section_header)
        end = src.find("\n", idx)
        return src[: end + 1] + line + "\n" + src[end + 1 :]

    text = add_lib(
        "[LibraryClasses.common.DXE_DRIVER]",
        "  BootTimeBdsProbeLib|BootTimeOptPkg/Library/BootTimeBdsProbeLib/BootTimeBdsProbeLib.inf",
        text,
    )
    text = add_lib(
        "[LibraryClasses.common.UEFI_APPLICATION]",
        "  BootTimeBdsProbeLib|BootTimeOptPkg/Library/BootTimeBdsProbeLib/BootTimeBdsProbeLib.inf",
        text,
    )

    probe = "  BootTimeBdsProbeLib|BootTimeOptPkg/Library/BootTimeBdsProbeLib/BootTimeBdsProbeLib.inf"
    plat = "  PlatformBootManagerLib|Platform/RaspberryPi/Library/PlatformBootManagerLib/PlatformBootManagerLib.inf"
    if probe not in text and plat in text:
        text = text.replace(plat, plat + "\n" + probe, 1)

    pcd_lines = (
        "  gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnablePolicy|FALSE\n"
        "  gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnableHotspot|TRUE\n"
    )
    if "PcdBootTimeOptEnablePolicy" not in text:
        # Prefer the second/common Pi-specific PcdsFixedAtBuild that has PcdCoreCount
        marker = "  gArmPlatformTokenSpaceGuid.PcdCoreCount|"
        if marker in text:
            text = text.replace(marker, pcd_lines + "\n" + marker, 1)
        else:
            text = text.replace(
                "[PcdsFixedAtBuild.common]\n",
                "[PcdsFixedAtBuild.common]\n" + pcd_lines,
                1,
            )

    if "BootTimeProfilerDxe" not in text:
        text = text.rstrip() + "\n" + COMPONENTS_BLOCK + "\n"

    path.write_text(text, encoding="utf-8")
    print(f"patched dsc: {path}")


def patch_fdf(path: pathlib.Path) -> None:
    text = path.read_text(encoding="utf-8")
    if "BootTimeProfilerDxe" in text:
        print(f"skip fdf already patched: {path}")
        return
    marker = "  INF Platform/RaspberryPi/Drivers/LogoDxe/LogoDxe.inf\n"
    if marker not in text:
        raise SystemExit(f"LogoDxe marker not found in {path}")
    text = text.replace(marker, marker + "\n" + FDF_BLOCK, 1)
    path.write_text(text, encoding="utf-8")
    print(f"patched fdf: {path}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--platforms", required=True)
    args = ap.parse_args()
    root = pathlib.Path(args.platforms)
    for model in ("RPi4", "RPi3"):
        dsc = root / "Platform/RaspberryPi" / model / f"{model}.dsc"
        fdf = root / "Platform/RaspberryPi" / model / f"{model}.fdf"
        if dsc.exists():
            patch_dsc(dsc)
        if fdf.exists():
            patch_fdf(fdf)
    return 0


if __name__ == "__main__":
    sys.exit(main())
