#!/usr/bin/env python3
"""Surgically inject BootTimeOptPkg into stock RPi3/RPi4 dsc+fdf."""
from __future__ import annotations

import argparse
import pathlib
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
  BootTimeOptPkg/BootTimeTraceDxe/BootTimeTraceDxe.inf
  BootTimeOptPkg/BootTimeTraceExport/BootTimeTraceExport.inf
"""

FDF_BLOCK = """
  #
  # Boot time measurement / dump / dashboard (AARCH64)
  #
  INF BootTimeOptPkg/BootTimeProfilerDxe/BootTimeProfilerDxe.inf
  INF BootTimeOptPkg/BootTimeHotspotDxe/BootTimeHotspotDxe.inf
  INF BootTimeOptPkg/BootTimeDump/BootTimeDump.inf
  INF BootTimeOptPkg/BootTimeDashboard/BootTimeDashboard.inf
  INF BootTimeOptPkg/BootTimeTraceDxe/BootTimeTraceDxe.inf
  INF BootTimeOptPkg/BootTimeTraceExport/BootTimeTraceExport.inf

"""

PROBE_LINE = (
    "  BootTimeBdsProbeLib|BootTimeOptPkg/Library/BootTimeBdsProbeLib/BootTimeBdsProbeLib.inf"
)
TRACE_LINE = (
    "  BootTimeTraceLib|BootTimeOptPkg/Library/BootTimeTraceLib/BootTimeTraceLib.inf"
)


def add_lib(section_header: str, line: str, src: str) -> str:
    if section_header not in src:
        return src
    idx = src.find(section_header)
    next_hdr = src.find("\n[", idx + 1)
    block = src[idx:] if next_hdr < 0 else src[idx:next_hdr]
    if line.strip() in block:
        return src
    end = src.find("\n", idx)
    return src[: end + 1] + line + "\n" + src[end + 1 :]


def patch_dsc(path: pathlib.Path) -> None:
    text = path.read_text(encoding="utf-8")

    if "BootTimeOptPkg/BootTimeOptPkg.dec" not in text:
        if "!include MdePkg/MdeLibs.dsc.inc" not in text:
            raise SystemExit(f"Cannot insert Packages block into {path}")
        text = text.replace(
            "!include MdePkg/MdeLibs.dsc.inc",
            PACKAGES_BLOCK + "!include MdePkg/MdeLibs.dsc.inc",
            1,
        )

    text = add_lib("[LibraryClasses.common.DXE_DRIVER]", PROBE_LINE, text)
    text = add_lib("[LibraryClasses.common.UEFI_APPLICATION]", PROBE_LINE, text)

    plat = (
        "  PlatformBootManagerLib|"
        "Platform/RaspberryPi/Library/PlatformBootManagerLib/PlatformBootManagerLib.inf"
    )
    if plat in text:
        idx = text.find(plat)
        hdr = text.rfind("\n[", 0, idx)
        block_end = text.find("\n[", idx)
        block = text[hdr:block_end] if block_end > 0 else text[hdr:]
        if PROBE_LINE.strip() not in block:
            text = text.replace(plat, plat + "\n" + PROBE_LINE, 1)

    if "PcdBootTimeOptEnablePolicy" not in text:
        pcd_lines = (
            "  gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnablePolicy|FALSE\n"
            "  gBootTimeOptPkgTokenSpaceGuid.PcdBootTimeOptEnableHotspot|TRUE\n"
        )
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

    text = add_lib("[LibraryClasses.common.UEFI_APPLICATION]", PROBE_LINE, text)
    text = add_lib("[LibraryClasses.common.DXE_DRIVER]", PROBE_LINE, text)
    text = add_lib("[LibraryClasses.common.UEFI_APPLICATION]", TRACE_LINE, text)
    text = add_lib("[LibraryClasses.common.DXE_DRIVER]", TRACE_LINE, text)
    text = add_lib("[LibraryClasses.common.SEC]", TRACE_LINE, text)

    # Prefer instrumented PeilessSec from BootTimeOptPkg
    text = text.replace(
        "ArmPlatformPkg/PeilessSec/PeilessSec.inf",
        "BootTimeOptPkg/PeilessSec/PeilessSec.inf",
    )

    if "BootTimeTraceDxe" not in text and "BootTimeProfilerDxe" in text:
        text = text.replace(
            "BootTimeOptPkg/BootTimeDashboard/BootTimeDashboard.inf",
            "BootTimeOptPkg/BootTimeDashboard/BootTimeDashboard.inf\n"
            "  BootTimeOptPkg/BootTimeTraceDxe/BootTimeTraceDxe.inf\n"
            "  BootTimeOptPkg/BootTimeTraceExport/BootTimeTraceExport.inf",
            1,
        )

    path.write_text(text, encoding="utf-8", newline="\n")
    print(f"patched dsc: {path}")


def patch_fdf(path: pathlib.Path) -> None:
    text = path.read_text(encoding="utf-8")
    text = text.replace(
        "INF ArmPlatformPkg/PeilessSec/PeilessSec.inf",
        "INF BootTimeOptPkg/PeilessSec/PeilessSec.inf",
    )
    if "BootTimeTraceDxe" not in text and "BootTimeProfilerDxe" in text:
        text = text.replace(
            "INF BootTimeOptPkg/BootTimeDashboard/BootTimeDashboard.inf\n",
            "INF BootTimeOptPkg/BootTimeDashboard/BootTimeDashboard.inf\n"
            "  INF BootTimeOptPkg/BootTimeTraceDxe/BootTimeTraceDxe.inf\n"
            "  INF BootTimeOptPkg/BootTimeTraceExport/BootTimeTraceExport.inf\n",
            1,
        )
        path.write_text(text, encoding="utf-8", newline="\n")
        print(f"patched fdf (trace add): {path}")
        return
    if "BootTimeProfilerDxe" in text:
        path.write_text(text, encoding="utf-8", newline="\n")
        print(f"updated peiless path in fdf: {path}")
        return
    marker = "  INF Platform/RaspberryPi/Drivers/LogoDxe/LogoDxe.inf\n"
    if marker not in text:
        raise SystemExit(f"LogoDxe marker not found in {path}")
    text = text.replace(marker, marker + "\n" + FDF_BLOCK, 1)
    path.write_text(text, encoding="utf-8", newline="\n")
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
