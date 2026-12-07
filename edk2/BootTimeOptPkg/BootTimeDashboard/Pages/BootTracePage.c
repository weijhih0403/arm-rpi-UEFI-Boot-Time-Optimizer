/** @file
  BootTracePage.c ── Boot Trace（本開機實際走過的路徑）。

  資料來源：
    1) BootTimeTrace Protocol／LOG（SEC C_ENTRY 起，同 GetPerformanceCounter 時基）
    2) 即時讀 BootOrder／Boot####／BootCurrent（NVRAM 快照）
    3) Dashboard 自身 LoadedImage＋GetMemoryMap（「截至 Dashboard 開啟」）

  畫面：摘要 → Boot Timeline → Boot Device & EFI Path → Images & Memory Map

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "BootTracePage.h"

#include <Guid/BootTimeTrace.h>
#include <Guid/GlobalVariable.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeTraceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BootTimeTrace.h>
#include <Protocol/LoadedImage.h>

#include "Ui/TextUi.h"

/* 主時間線略過大量 DRIVER_LOAD；細節放展開區 */
#define BD_TRACE_DRIVER_EVENT  "DRIVER_LOAD"
#define BD_TRACE_MMAP_MAX_ROWS 48

STATIC
BOOT_TIME_TRACE_LOG *
BdTraceLocateLog (
  OUT BOOLEAN  *VersionOk OPTIONAL
  )
{
  EFI_STATUS                    Status;
  EFI_BOOT_TIME_TRACE_PROTOCOL  *Trace;
  BOOT_TIME_TRACE_LOG           *Log;

  if (VersionOk != NULL) {
    *VersionOk = FALSE;
  }

  Status = gBS->LocateProtocol (
                  &gEfiBootTimeTraceProtocolGuid,
                  NULL,
                  (VOID **)&Trace
                  );
  if (EFI_ERROR (Status) || (Trace == NULL) || (Trace->GetLog == NULL)) {
    return NULL;
  }

  Log = NULL;
  Status = Trace->GetLog (Trace, &Log);
  if (EFI_ERROR (Status) || (Log == NULL)) {
    return NULL;
  }

  if (Log->Signature != BOOT_TIME_TRACE_SIGNATURE) {
    return NULL;
  }

  /* 接受舊版 v1；拒絕未知未來大版本（結構可能不相容） */
  if (Log->Version == 0) {
    return NULL;
  }

  if (VersionOk != NULL) {
    *VersionOk = (Log->Version <= BOOT_TIME_TRACE_VERSION);
  }

  return Log;
}

STATIC
UINT64
BdTraceElapsedNs (
  IN BOOT_TIME_TRACE_LOG     *Log,
  IN BOOT_TIME_TRACE_RECORD  *Rec
  )
{
  UINT64  Delta;

  if ((Log == NULL) || (Rec == NULL) || (Rec->FreqHz == 0) || ((Log->Flags & 0x1) == 0)) {
    return 0;
  }

  if (Rec->Tick >= Log->OriginTick) {
    Delta = Rec->Tick - Log->OriginTick;
  } else {
    Delta = Log->OriginTick - Rec->Tick;
  }

  return GetTimeInNanoSecond (Delta);
}

STATIC
CONST CHAR16 *
BdTraceKindHint (
  IN CONST CHAR8  *Event
  )
{
  if (Event == NULL) {
    return L"?";
  }

  if ((AsciiStrCmp (Event, "EOD_NOTIFY") == 0) ||
      (AsciiStrCmp (Event, "EOD_DRIVER_SEEN") == 0) ||
      (AsciiStrCmp (Event, "READY_TO_BOOT") == 0) ||
      (AsciiStrCmp (Event, "EBS_CALLBACK") == 0))
  {
    return L"notify";
  }

  if ((AsciiStrCmp (Event, "BOOT_ORDER") == 0) ||
      (AsciiStrCmp (Event, "BOOT_CANDIDATE") == 0) ||
      (AsciiStrCmp (Event, "SERIAL_INIT") == 0) ||
      (AsciiStrCmp (Event, "PLATFORM_PEIM") == 0) ||
      (AsciiStrCmp (Event, "TRACE_IMAGE") == 0) ||
      (AsciiStrCmp (Event, "APP_LOAD") == 0) ||
      (AsciiStrCmp (Event, "APP_LOAD_OK") == 0))
  {
    return L"snapshot";
  }

  return L"enter";
}

STATIC
BOOLEAN
BdTraceIsDriverLoad (
  IN BOOT_TIME_TRACE_RECORD  *Rec
  )
{
  return (Rec != NULL) && (AsciiStrCmp (Rec->Event, BD_TRACE_DRIVER_EVENT) == 0);
}

STATIC
BOOT_TIME_TRACE_RECORD *
BdTraceFindEvent (
  IN BOOT_TIME_TRACE_LOG  *Log,
  IN CONST CHAR8          *Event
  )
{
  UINTN  Index;

  if ((Log == NULL) || (Event == NULL)) {
    return NULL;
  }

  for (Index = 0; Index < Log->Count; Index++) {
    if (AsciiStrCmp (Log->Records[Index].Event, Event) == 0) {
      return &Log->Records[Index];
    }
  }

  return NULL;
}

STATIC
CONST CHAR16 *
BdMemTypeName (
  IN UINT32  Type
  )
{
  switch (Type) {
    case EfiReservedMemoryType:
      return L"Reserved";
    case EfiLoaderCode:
      return L"LoaderCode";
    case EfiLoaderData:
      return L"LoaderData";
    case EfiBootServicesCode:
      return L"BS_Code";
    case EfiBootServicesData:
      return L"BS_Data";
    case EfiRuntimeServicesCode:
      return L"RT_Code";
    case EfiRuntimeServicesData:
      return L"RT_Data";
    case EfiConventionalMemory:
      return L"Available";
    case EfiUnusableMemory:
      return L"Unusable";
    case EfiACPIReclaimMemory:
      return L"ACPI_Rec";
    case EfiACPIMemoryNVS:
      return L"ACPI_NVS";
    case EfiMemoryMappedIO:
      return L"MMIO";
    case EfiMemoryMappedIOPortSpace:
      return L"MMIO_Port";
    case EfiPalCode:
      return L"PalCode";
    case EfiPersistentMemory:
      return L"Persist";
    default:
      return L"Other";
  }
}

/**
  解析 EFI_LOAD_OPTION：Attributes + FilePathListLength + Description + DevicePath。
**/
STATIC
VOID
BdTraceParseLoadOption (
  IN  UINT8                     *Raw,
  IN  UINTN                      RawSize,
  OUT CHAR16                   **Description OPTIONAL,
  OUT EFI_DEVICE_PATH_PROTOCOL **FilePath OPTIONAL
  )
{
  UINT32                    Attr;
  UINT16                    FpLen;
  CHAR16                   *Desc;
  UINTN                     DescBytes;
  EFI_DEVICE_PATH_PROTOCOL *Path;

  if (Description != NULL) {
    *Description = NULL;
  }

  if (FilePath != NULL) {
    *FilePath = NULL;
  }

  if ((Raw == NULL) || (RawSize < sizeof (UINT32) + sizeof (UINT16) + sizeof (CHAR16))) {
    return;
  }

  CopyMem (&Attr, Raw, sizeof (Attr));
  CopyMem (&FpLen, Raw + sizeof (Attr), sizeof (FpLen));
  (VOID)Attr;

  Desc = (CHAR16 *)(Raw + sizeof (Attr) + sizeof (FpLen));
  DescBytes = 0;
  while ((sizeof (Attr) + sizeof (FpLen) + DescBytes + sizeof (CHAR16) <= RawSize) &&
         (Desc[DescBytes / sizeof (CHAR16)] != L'\0'))
  {
    DescBytes += sizeof (CHAR16);
  }

  DescBytes += sizeof (CHAR16); /* NUL */

  if (Description != NULL) {
    *Description = AllocateCopyPool (DescBytes, Desc);
  }

  if ((FilePath != NULL) &&
      (sizeof (Attr) + sizeof (FpLen) + DescBytes + FpLen <= RawSize) &&
      (FpLen >= sizeof (EFI_DEVICE_PATH_PROTOCOL)))
  {
    Path = (EFI_DEVICE_PATH_PROTOCOL *)(Raw + sizeof (Attr) + sizeof (FpLen) + DescBytes);
    *FilePath = DuplicateDevicePath (Path);
  }
}

STATIC
VOID
BdTraceAddPathLines (
  IN OUT BD_PAGE_BUFFER           *Buf,
  IN     CONST CHAR16             *Label,
  IN     EFI_DEVICE_PATH_PROTOCOL *Path
  )
{
  CHAR16  *Text;
  CHAR16  *FileOnly;
  UINTN   Len;
  UINTN   Offset;

  if (Path == NULL) {
    BdPageBufferAdd (Buf, L"  %-14s 未取得", Label);
    return;
  }

  Text = ConvertDevicePathToText (Path, FALSE, FALSE);
  if (Text == NULL) {
    BdPageBufferAdd (Buf, L"  %-14s 未取得", Label);
    return;
  }

  Len = StrLen (Text);
  if (Len <= 90) {
    BdPageBufferAdd (Buf, L"  %-14s %s", Label, Text);
  } else {
    BdPageBufferAdd (Buf, L"  %-14s %s", Label, Text);
    Offset = 90;
    while (Offset < Len) {
      BdPageBufferAdd (Buf, L"                %s", Text + Offset);
      Offset += 90;
    }
  }

  FileOnly = NULL;
  /* 常見：路徑尾端含 \EFI\...\.efi */
  {
    CHAR16  *P;

    P = Text;
    while (*P != L'\0') {
      if ((*P == L'\\') &&
          ((P[1] == L'E') || (P[1] == L'e')) &&
          ((P[2] == L'F') || (P[2] == L'f')) &&
          ((P[3] == L'I') || (P[3] == L'i')) &&
          (P[4] == L'\\'))
      {
        FileOnly = P;
      }

      P++;
    }
  }

  if (FileOnly != NULL) {
    BdPageBufferAdd (Buf, L"  %-14s %s", L"EFI file", FileOnly);
  } else {
    BdPageBufferAdd (Buf, L"  %-14s 未取得", L"EFI file");
  }

  FreePool (Text);
}

STATIC
VOID
BdTraceFillSummary (
  IN OUT BD_PAGE_BUFFER       *Buf,
  IN     BOOT_TIME_TRACE_LOG  *Log,
  IN     BOOLEAN               VersionOk,
  IN     UINT16                BootCurrent,
  IN     BOOLEAN               HaveBootCurrent
  )
{
  BOOT_TIME_TRACE_RECORD  *First;
  BOOT_TIME_TRACE_RECORD  *Last;
  BOOT_TIME_TRACE_RECORD  *Rtb;
  UINT64                  Ns;

  BdPageBufferAdd (Buf, L"======== SUMMARY (截至 Dashboard 開啟／本次即時紀錄) ========");
  BdPageBufferAdd (Buf, L"  Platform     Raspberry Pi 4 + RPI_EFI.fd (PeilessSec)");
  BdPageBufferAdd (Buf, L"  Pre-UEFI     UEFI 入口前，未觀測 (VideoCore/bootcode)");
  BdPageBufferAdd (Buf, L"  Time base    ARM Generic Timer (same tick SEC..TSL)");

  if (Log == NULL) {
    BdPageBufferAdd (Buf, L"  Trace LOG    不可用 (Protocol／簽名失敗)");
    BdPageBufferAdd (Buf, L"  Earliest     未觀測");
    BdPageBufferAdd (Buf, L"  Latest       未觀測");
    return;
  }

  BdPageBufferAdd (
    Buf,
    L"  Trace LOG    sig=BTTR ver=%u count=%u sizeof=%u %s",
    Log->Version,
    Log->Count,
    (UINT32)BOOT_TIME_TRACE_LOG_BYTES,
    VersionOk ? L"OK" : L"WARN: version mismatch"
    );

  First = (Log->Count > 0) ? &Log->Records[0] : NULL;
  Last  = (Log->Count > 0) ? &Log->Records[Log->Count - 1] : NULL;

  if (First != NULL) {
    Ns = BdTraceElapsedNs (Log, First);
    BdPageBufferAdd (
      Buf,
      L"  Earliest     [%a] %a @%u.%03ums",
      BootTimeTraceStageName ((BOOT_TIME_TRACE_STAGE)First->Stage),
      First->Event,
      (UINT32)(Ns / 1000000ULL),
      (UINT32)((Ns / 1000ULL) % 1000ULL)
      );
  }

  if (Last != NULL) {
    Ns = BdTraceElapsedNs (Log, Last);
    BdPageBufferAdd (
      Buf,
      L"  Latest       [%a] %a @%u.%03ums",
      BootTimeTraceStageName ((BOOT_TIME_TRACE_STAGE)Last->Stage),
      Last->Event,
      (UINT32)(Ns / 1000000ULL),
      (UINT32)((Ns / 1000ULL) % 1000ULL)
      );
  }

  Rtb = BdTraceFindEvent (Log, "READY_TO_BOOT");
  if (Rtb != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  Tried Boot## Boot%04x (READY_TO_BOOT Data0; notify)",
      (UINT16)Rtb->Data0
      );
  } else if (HaveBootCurrent) {
    BdPageBufferAdd (Buf, L"  BootCurrent  Boot%04x (live NVRAM snapshot)", BootCurrent);
  } else {
    BdPageBufferAdd (Buf, L"  Tried Boot## 未取得");
  }

  if (BdTraceFindEvent (Log, "EBS_CALLBACK") == NULL) {
    BdPageBufferAdd (Buf, L"  ExitBootSvc  尚未觀測 (Dashboard 不會呼叫 EBS)");
  } else {
    BdPageBufferAdd (Buf, L"  ExitBootSvc  已見 EBS_CALLBACK (notify)");
  }
}

STATIC
VOID
BdTraceFillTimeline (
  IN OUT BD_PAGE_BUFFER       *Buf,
  IN     BOOT_TIME_TRACE_LOG  *Log
  )
{
  UINTN                   Index;
  UINTN                   DriverCount;
  UINT64                  Ns;
  BOOT_TIME_TRACE_RECORD  *Rec;
  CONST CHAR16            *Kind;

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"======== 1) Boot Timeline ========");
  BdPageBufferAdd (Buf, L"  # |   +ms.mmm | Stage | Kind     | Event");
  BdPageBufferAdd (Buf, L"  --+----------+-------+----------+----------------");

  if (Log == NULL) {
    BdPageBufferAdd (Buf, L"  (no Trace — serial log / rebuild firmware)");
    return;
  }

  DriverCount = 0;
  for (Index = 0; Index < Log->Count; Index++) {
    Rec = &Log->Records[Index];
    if (BdTraceIsDriverLoad (Rec)) {
      DriverCount++;
      continue;
    }

    Ns   = BdTraceElapsedNs (Log, Rec);
    Kind = BdTraceKindHint (Rec->Event);
    BdPageBufferAdd (
      Buf,
      L"  %03u| %6u.%03u | %-5a | %-8s | %a",
      (UINT32)Index,
      (UINT32)(Ns / 1000000ULL),
      (UINT32)((Ns / 1000ULL) % 1000ULL),
      BootTimeTraceStageName ((BOOT_TIME_TRACE_STAGE)Rec->Stage),
      Kind,
      Rec->Event
      );

    if ((Rec->Data0 != 0) || (Rec->Data1 != 0) || (Rec->Note[0] != '\0')) {
      BdPageBufferAdd (
        Buf,
        L"     |          |       | detail   | d0=0x%lx d1=0x%lx",
        Rec->Data0,
        Rec->Data1
        );
      if (Rec->Note[0] != '\0') {
        BdPageBufferAdd (Buf, L"     |          |       | note     | %a", Rec->Note);
      }
    }
  }

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (
    Buf,
    L"  -- DXE DRIVER_LOAD 展開區：共 %u 筆（ImageBase / Size）--",
    (UINT32)DriverCount
    );
  if (DriverCount == 0) {
    BdPageBufferAdd (Buf, L"  (none)");
  } else {
    for (Index = 0; Index < Log->Count; Index++) {
      Rec = &Log->Records[Index];
      if (!BdTraceIsDriverLoad (Rec)) {
        continue;
      }

      Ns = BdTraceElapsedNs (Log, Rec);
      BdPageBufferAdd (
        Buf,
        L"  %03u| %6u.%03u | base=0x%016lx size=0x%lx",
        (UINT32)Index,
        (UINT32)(Ns / 1000000ULL),
        (UINT32)((Ns / 1000ULL) % 1000ULL),
        Rec->Data0,
        Rec->Data1
        );
      if (Rec->Note[0] != '\0') {
        BdPageBufferAdd (Buf, L"     | %a", Rec->Note);
      }
    }
  }
}

STATIC
VOID
BdTraceFillBootDevices (
  IN OUT BD_PAGE_BUFFER       *Buf,
  IN     BOOT_TIME_TRACE_LOG  *Log
  )
{
  EFI_STATUS                Status;
  UINT16                   *BootOrder;
  UINTN                     Size;
  UINT32                    Attr;
  UINTN                     Count;
  UINTN                     Index;
  UINT16                    BootCurrent;
  BOOLEAN                   HaveCurrent;
  CHAR16                    VarName[16];
  UINT8                    *Option;
  UINTN                     OptionSize;
  CHAR16                   *Desc;
  EFI_DEVICE_PATH_PROTOCOL *FilePath;
  BOOT_TIME_TRACE_RECORD   *Rtb;
  BOOT_TIME_TRACE_RECORD   *Cand;
  UINT64                    Ns;

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"======== 2) Boot Device & EFI Path ========");
  BdPageBufferAdd (Buf, L"  (live NVRAM snapshot @ Dashboard; Trace=本開機紀錄)");

  /* BootCurrent */
  Size        = sizeof (BootCurrent);
  HaveCurrent = FALSE;
  Status      = gRT->GetVariable (
                      L"BootCurrent",
                      &gEfiGlobalVariableGuid,
                      &Attr,
                      &Size,
                      &BootCurrent
                      );
  if (!EFI_ERROR (Status)) {
    HaveCurrent = TRUE;
    BdPageBufferAdd (Buf, L"  BootCurrent   Boot%04x  (live)", BootCurrent);
  } else {
    BdPageBufferAdd (Buf, L"  BootCurrent   未取得");
  }

  Rtb = BdTraceFindEvent (Log, "READY_TO_BOOT");
  if (Rtb != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  Trace tried   Boot%04x  (READY_TO_BOOT notify)",
      (UINT16)Rtb->Data0
      );
  } else {
    BdPageBufferAdd (Buf, L"  Trace tried   尚未觀測 READY_TO_BOOT");
  }

  /* BootOrder */
  Size   = 0;
  Status = gRT->GetVariable (L"BootOrder", &gEfiGlobalVariableGuid, &Attr, &Size, NULL);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    BdPageBufferAdd (Buf, L"  BootOrder     未取得");
  } else {
    BootOrder = AllocateZeroPool (Size);
    if (BootOrder == NULL) {
      BdPageBufferAdd (Buf, L"  BootOrder     OOM");
    } else {
      Status = gRT->GetVariable (
                      L"BootOrder",
                      &gEfiGlobalVariableGuid,
                      &Attr,
                      &Size,
                      BootOrder
                      );
      if (EFI_ERROR (Status)) {
        BdPageBufferAdd (Buf, L"  BootOrder     read fail (%r)", Status);
      } else {
        Count = Size / sizeof (UINT16);
        BdPageBufferAdd (Buf, L"  BootOrder     %u candidates (live order):", (UINT32)Count);
        for (Index = 0; Index < Count; Index++) {
          BdPageBufferAdd (
            Buf,
            L"    [%u] Boot%04x%s",
            (UINT32)Index,
            BootOrder[Index],
            (HaveCurrent && (BootOrder[Index] == BootCurrent)) ? L"  << BootCurrent" : L""
            );
        }

        BdPageBufferAdd (Buf, L"");
        BdPageBufferAdd (Buf, L"  -- each Boot#### --");
        for (Index = 0; Index < Count; Index++) {
          UnicodeSPrint (VarName, sizeof (VarName), L"Boot%04x", BootOrder[Index]);
          OptionSize = 0;
          Status     = gRT->GetVariable (
                              VarName,
                              &gEfiGlobalVariableGuid,
                              &Attr,
                              &OptionSize,
                              NULL
                              );
          BdPageBufferAdd (Buf, L"  %s", VarName);
          if (Status != EFI_BUFFER_TOO_SMALL) {
            BdPageBufferAdd (Buf, L"    Description  未取得");
            BdPageBufferAdd (Buf, L"    Device Path  未取得");
            BdPageBufferAdd (Buf, L"    EFI file     未取得");
            continue;
          }

          Option = AllocateZeroPool (OptionSize);
          if (Option == NULL) {
            BdPageBufferAdd (Buf, L"    Description  OOM");
            continue;
          }

          Status = gRT->GetVariable (
                          VarName,
                          &gEfiGlobalVariableGuid,
                          &Attr,
                          &OptionSize,
                          Option
                          );
          if (EFI_ERROR (Status)) {
            BdPageBufferAdd (Buf, L"    Description  read fail");
            FreePool (Option);
            continue;
          }

          Desc     = NULL;
          FilePath = NULL;
          BdTraceParseLoadOption (Option, OptionSize, &Desc, &FilePath);
          if ((Desc != NULL) && (Desc[0] != L'\0')) {
            BdPageBufferAdd (Buf, L"    Description  %s", Desc);
          } else {
            BdPageBufferAdd (Buf, L"    Description  未取得");
          }

          BdTraceAddPathLines (Buf, L"Device Path", FilePath);

          if (Desc != NULL) {
            FreePool (Desc);
          }

          if (FilePath != NULL) {
            FreePool (FilePath);
          }

          FreePool (Option);
        }
      }

      FreePool (BootOrder);
    }
  }

  /* Trace 裡的 BOOT_CANDIDATE（本開機 Refresh 後快照） */
  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"  -- Trace BOOT_CANDIDATE (本開機 Refresh 後) --");
  Count = 0;
  if (Log != NULL) {
    for (Index = 0; Index < Log->Count; Index++) {
      Cand = &Log->Records[Index];
      if (AsciiStrCmp (Cand->Event, "BOOT_CANDIDATE") != 0) {
        continue;
      }

      BdPageBufferAdd (
        Buf,
        L"    order#%u -> Boot%04x  (%a)",
        (UINT32)Cand->Data1,
        (UINT16)Cand->Data0,
        Cand->Note
        );
      Count++;
    }
  }

  if (Count == 0) {
    BdPageBufferAdd (Buf, L"    (none — need firmware with BootOrder producer / v2)");
  }

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"  Load/Start results (Home → child .efi; Trace TSL):");
  Count = 0;
  if (Log != NULL) {
    for (Index = 0; Index < Log->Count; Index++) {
      Cand = &Log->Records[Index];
      if ((AsciiStrCmp (Cand->Event, "APP_LOAD_TRY") != 0) &&
          (AsciiStrCmp (Cand->Event, "APP_LOAD_OK") != 0) &&
          (AsciiStrCmp (Cand->Event, "APP_LOAD_FAIL") != 0) &&
          (AsciiStrCmp (Cand->Event, "APP_LOAD") != 0) &&
          (AsciiStrCmp (Cand->Event, "APP_START") != 0) &&
          (AsciiStrCmp (Cand->Event, "APP_START_RET") != 0))
      {
        continue;
      }

      Ns = BdTraceElapsedNs (Log, Cand);
      BdPageBufferAdd (
        Buf,
        L"    %a @%u.%03ums d0=0x%lx %a",
        Cand->Event,
        (UINT32)(Ns / 1000000ULL),
        (UINT32)((Ns / 1000ULL) % 1000ULL),
        Cand->Data0,
        Cand->Note
        );
      Count++;
    }
  }

  if (Count == 0) {
    BdPageBufferAdd (Buf, L"    (尚未觀測 Home LoadImage — 或仍用舊 Home.efi)");
  }
}

STATIC
VOID
BdTraceFillImagesAndMap (
  IN OUT BD_PAGE_BUFFER       *Buf,
  IN     BOOT_TIME_TRACE_LOG  *Log,
  IN     EFI_HANDLE            ImageHandle
  )
{
  EFI_STATUS                 Status;
  EFI_LOADED_IMAGE_PROTOCOL  *Self;
  BOOT_TIME_TRACE_RECORD     *Rec;
  EFI_MEMORY_DESCRIPTOR      *Map;
  EFI_MEMORY_DESCRIPTOR      *Desc;
  UINTN                      MapSize;
  UINTN                      MapKey;
  UINTN                      DescSize;
  UINT32                     DescVer;
  UINTN                      Index;
  UINTN                      Count;
  UINTN                      Shown;
  UINTN                      Retry;
  UINT64                     ByteSize;

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"======== 3) Images & Memory Map ========");
  BdPageBufferAdd (Buf, L"  (映像基址=ImageBase；入口未單獨插點則標 未取得)");

  Rec = BdTraceFindEvent (Log, "SERIAL_INIT");
  if (Rec != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  FD image      base=0x%016lx  size=0x%lx  (phys; SERIAL_INIT)",
      Rec->Data0,
      Rec->Data1
      );
  } else {
    BdPageBufferAdd (Buf, L"  FD image      未取得");
  }

  Rec = BdTraceFindEvent (Log, "PLATFORM_PEIM");
  if (Rec != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  FV            base=0x%016lx  size=0x%lx  (phys; PLATFORM_PEIM)",
      Rec->Data0,
      Rec->Data1
      );
  } else {
    BdPageBufferAdd (Buf, L"  FV            未取得");
  }

  Rec = BdTraceFindEvent (Log, "HOB_CONSTRUCTOR");
  if (Rec != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  UEFI region   base=0x%016lx  size=0x%lx  (phys; HOB_CONSTRUCTOR)",
      Rec->Data0,
      Rec->Data1
      );
  }

  Rec = BdTraceFindEvent (Log, "HOB_PUBLISH");
  if (Rec != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  Trace LOG hob base=0x%016lx  size=0x%lx  (phys payload)",
      Rec->Data0,
      Rec->Data1
      );
  }

  Rec = BdTraceFindEvent (Log, "HOB_CONSTRUCTOR");
  if (Rec != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  HOB List      base=0x%016lx  (phys; HOB_CONSTRUCTOR snapshot)",
      Rec->Data0
      );
  } else {
    BdPageBufferAdd (Buf, L"  HOB List      未取得");
  }

  Rec = BdTraceFindEvent (Log, "TRACE_IMAGE");
  if (Rec != NULL) {
    BdPageBufferAdd (
      Buf,
      L"  TraceDxe      base=0x%016lx  size=0x%lx  (ImageBase)",
      Rec->Data0,
      Rec->Data1
      );
  }

  Self = NULL;
  Status = gBS->HandleProtocol (
                  ImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **)&Self
                  );
  if (!EFI_ERROR (Status) && (Self != NULL)) {
    BdPageBufferAdd (
      Buf,
      L"  Dashboard     base=0x%016lx  size=0x%lx  (ImageBase; self)",
      (UINT64)(UINTN)Self->ImageBase,
      (UINT64)Self->ImageSize
      );
    BdPageBufferAdd (Buf, L"  Dashboard EP  未取得 (未單獨記錄入口位址)");
  } else {
    BdPageBufferAdd (Buf, L"  Dashboard     未取得");
  }

  /* APP_LOAD_OK for Home/Dashboard from Trace */
  if (Log != NULL) {
    for (Index = 0; Index < Log->Count; Index++) {
      Rec = &Log->Records[Index];
      if ((AsciiStrCmp (Rec->Event, "APP_LOAD_OK") != 0) &&
          (AsciiStrCmp (Rec->Event, "APP_LOAD") != 0))
      {
        continue;
      }

      BdPageBufferAdd (
        Buf,
        L"  App image     base=0x%016lx  size=0x%lx  (%a)",
        Rec->Data0,
        Rec->Data1,
        Rec->Note
        );
    }
  }

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"  -- GetMemoryMap snapshot @ Dashboard open --");
  BdPageBufferAdd (Buf, L"  VirtualStart=0 表示尚未指派虛擬位址");
  BdPageBufferAdd (Buf, L"  Type       PhysStart           VirtStart           Size");

  Map     = NULL;
  MapSize = 0;
  Status  = gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescSize, &DescVer);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    BdPageBufferAdd (Buf, L"  MemoryMap   未取得 (%r)", Status);
    return;
  }

  for (Retry = 0; Retry < 6; Retry++) {
    MapSize += DescSize * 16;
    if (Map != NULL) {
      FreePool (Map);
      Map = NULL;
    }

    Map = AllocatePool (MapSize);
    if (Map == NULL) {
      BdPageBufferAdd (Buf, L"  MemoryMap   OOM");
      return;
    }

    Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVer);
    if (!EFI_ERROR (Status)) {
      break;
    }

    if (Status != EFI_BUFFER_TOO_SMALL) {
      BdPageBufferAdd (Buf, L"  MemoryMap   未取得 (%r)", Status);
      FreePool (Map);
      return;
    }
  }

  if (EFI_ERROR (Status) || (DescSize == 0)) {
    BdPageBufferAdd (Buf, L"  MemoryMap   未取得 (%r)", Status);
    if (Map != NULL) {
      FreePool (Map);
    }

    return;
  }

  Count = MapSize / DescSize;
  Shown = 0;
  BdPageBufferAdd (Buf, L"  Descriptors %u (showing up to %u)", (UINT32)Count, BD_TRACE_MMAP_MAX_ROWS);

  for (Index = 0; Index < Count; Index++) {
    if (Shown >= BD_TRACE_MMAP_MAX_ROWS) {
      BdPageBufferAdd (Buf, L"  ... truncated %u more", (UINT32)(Count - Shown));
      break;
    }

    Desc     = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Index * DescSize);
    ByteSize = MultU64x32 (Desc->NumberOfPages, EFI_PAGE_SIZE);
    BdPageBufferAdd (
      Buf,
      L"  %-10s %016lx %016lx %lx",
      BdMemTypeName (Desc->Type),
      Desc->PhysicalStart,
      Desc->VirtualStart,
      ByteSize
      );
    BdPageBufferAdd (Buf, L"             Attr=0x%lx", Desc->Attribute);
    Shown++;
  }

  FreePool (Map);
}

EFI_STATUS
EFIAPI
BdBootTracePage (
  VOID
  )
{
  BD_PAGE_BUFFER       *Buf;
  BOOT_TIME_TRACE_LOG  *Log;
  BOOLEAN               VersionOk;
  EFI_STATUS            Status;
  UINT16                BootCurrent;
  UINTN                 Size;
  UINT32                Attr;
  BOOLEAN               HaveBootCurrent;

  Buf = AllocateZeroPool (sizeof (*Buf));
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  BdPageBufferReset (Buf);
  Log = BdTraceLocateLog (&VersionOk);

  Size            = sizeof (BootCurrent);
  HaveBootCurrent = FALSE;
  if ((gRT != NULL) &&
      !EFI_ERROR (
         gRT->GetVariable (
                L"BootCurrent",
                &gEfiGlobalVariableGuid,
                &Attr,
                &Size,
                &BootCurrent
                )
         ))
  {
    HaveBootCurrent = TRUE;
  } else {
    BootCurrent = 0xFFFF;
  }

  BdTraceFillSummary (Buf, Log, VersionOk, BootCurrent, HaveBootCurrent);
  BdTraceFillTimeline (Buf, Log);
  BdTraceFillBootDevices (Buf, Log);
  BdTraceFillImagesAndMap (Buf, Log, gImageHandle);

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"提示：完整打卡列也可 Home[4] Trace Export → boot-trace.csv");
  BdPageBufferAdd (Buf, L"比對：螢幕序號應與 CSV seq／serial 一致（同一本 LOG）。");

  Status = BdShowScrollablePage (L"Boot Trace", Buf);
  FreePool (Buf);
  return Status;
}
