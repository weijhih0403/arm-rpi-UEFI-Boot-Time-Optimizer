/** @file
  BootTimeTraceLib — SEC-safe static log + HOB publish + DXE continue.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiPei.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeTraceLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>

STATIC BOOT_TIME_TRACE_LOG  mLocalLog;
STATIC BOOT_TIME_TRACE_LOG  *mActiveLog   = NULL;
STATIC BOOLEAN              mOriginSet    = FALSE;
STATIC BOOLEAN              mAllowHobLookup = FALSE;

STATIC
VOID
EnsureLocalInitialized (
  VOID
  )
{
  if (mLocalLog.Signature != BOOT_TIME_TRACE_SIGNATURE) {
    ZeroMem (&mLocalLog, sizeof (mLocalLog));
    mLocalLog.Signature = BOOT_TIME_TRACE_SIGNATURE;
    mLocalLog.Version   = BOOT_TIME_TRACE_VERSION;
    mLocalLog.FreqHz    = GetPerformanceCounterProperties (NULL, NULL);
  }
}

STATIC
BOOT_TIME_TRACE_LOG *
ActiveLog (
  VOID
  )
{
  VOID  *Hob;

  if (mActiveLog != NULL) {
    return mActiveLog;
  }

  /*
    On Raspberry Pi PeilessSec, HobList pointer lives in TPIDR_EL0/URW.
    Before PrePeiSetHobList it is NOT trustworthy — never GetFirstGuidHob yet.
  */
  if (mAllowHobLookup) {
    Hob = GetFirstGuidHob (&gBootTimeTraceHobGuid);
    if (Hob != NULL) {
      mActiveLog = (BOOT_TIME_TRACE_LOG *)GET_GUID_HOB_DATA (Hob);
      if (mActiveLog != NULL) {
        return mActiveLog;
      }
    }
  }

  EnsureLocalInitialized ();
  mActiveLog = &mLocalLog;
  return mActiveLog;
}

/**
  DXE (and late SEC after ProcessLibraryConstructorList): allow HOB lookup.
  Early PeilessSec CEntryPoint runs before constructors — keeps mAllowHobLookup FALSE.
**/
EFI_STATUS
EFIAPI
BootTimeTraceLibConstructor (
  VOID
  )
{
  mAllowHobLookup = TRUE;
  return EFI_SUCCESS;
}

CONST CHAR8 *
EFIAPI
BootTimeTraceStageName (
  IN BOOT_TIME_TRACE_STAGE  Stage
  )
{
  switch (Stage) {
    case BootTimeTraceStageSec:
      return "SEC";
    case BootTimeTraceStagePrePi:
      return "PREPI";
    case BootTimeTraceStageDxe:
      return "DXE";
    case BootTimeTraceStageBds:
      return "BDS";
    case BootTimeTraceStageTsl:
      return "TSL";
    case BootTimeTraceStageRt:
      return "RT";
    case BootTimeTraceStageAl:
      return "AL";
    default:
      return "UNK";
  }
}

VOID
EFIAPI
BootTimeTraceRecord (
  IN BOOT_TIME_TRACE_STAGE  Stage,
  IN CONST CHAR8            *Event,
  IN UINT64                 Data0,
  IN UINT64                 Data1,
  IN CONST CHAR8            *Note  OPTIONAL
  )
{
  BOOT_TIME_TRACE_LOG     *Log;
  BOOT_TIME_TRACE_RECORD  *Rec;
  UINTN                   Len;

  if (Event == NULL) {
    return;
  }

  Log = ActiveLog ();
  if (Log->Count >= BOOT_TIME_TRACE_MAX_RECORDS) {
    return;
  }

  Rec          = &Log->Records[Log->Count];
  ZeroMem (Rec, sizeof (*Rec));
  Rec->Stage   = (UINT16)Stage;
  Rec->Tick    = GetPerformanceCounter ();
  Rec->FreqHz  = Log->FreqHz ? Log->FreqHz : GetPerformanceCounterProperties (NULL, NULL);
  Rec->Data0   = Data0;
  Rec->Data1   = Data1;

  Len = AsciiStrnLenS (Event, sizeof (Rec->Event) - 1);
  CopyMem (Rec->Event, Event, Len);

  if (Note != NULL) {
    Len = AsciiStrnLenS (Note, sizeof (Rec->Note) - 1);
    CopyMem (Rec->Note, Note, Len);
  }

  if (!mOriginSet && (Log->Flags & 0x1) == 0) {
    Log->OriginTick = Rec->Tick;
    Log->Flags     |= 0x1;
    mOriginSet      = TRUE;
  }

  Log->Count++;
}

VOID
EFIAPI
BootTimeTracePublishHob (
  VOID
  )
{
  BOOT_TIME_TRACE_LOG  *HobLog;
  BOOT_TIME_TRACE_LOG  *Src;

  EnsureLocalInitialized ();
  Src = &mLocalLog;
  mAllowHobLookup = TRUE;

  {
    VOID  *Existing;

    Existing = GetFirstGuidHob (&gBootTimeTraceHobGuid);
    if (Existing != NULL) {
      HobLog     = (BOOT_TIME_TRACE_LOG *)GET_GUID_HOB_DATA (Existing);
      mActiveLog = HobLog;
      return;
    }
  }

  HobLog = BuildGuidDataHob (
             &gBootTimeTraceHobGuid,
             Src,
             sizeof (*Src)
             );
  if (HobLog == NULL) {
    DEBUG ((DEBUG_ERROR, "BootTimeTrace: BuildGuidDataHob failed\n"));
    mActiveLog = Src;
    return;
  }

  /* Continue appending into HOB memory from here on (DXE inclusive). */
  mActiveLog = HobLog;
  BootTimeTraceRecord (
    BootTimeTraceStagePrePi,
    "HOB_PUBLISH",
    (UINT64)(UINTN)HobLog,
    sizeof (*HobLog),
    "trace log now in GUID HOB"
    );
}

BOOT_TIME_TRACE_LOG *
EFIAPI
BootTimeTraceGetLog (
  VOID
  )
{
  return ActiveLog ();
}
