/** @file
  =====================================================================
  BootTimeTraceLib.c ── 打卡簿的實作（怎麼蓋章、怎麼交給下一棒）
  =====================================================================
  寫程式邏輯（請對照筆記「接力賽」＋三問）：
    資源＝碼表＋（後期）HOB／靜態 LOG；做什麼＝蓋章；交給誰＝下一棒同一本簿。

  問題：SEC 很早，還沒有檔案系統，也不能假設 DXE 服務都在。
  作法：
    1) 一開始把打卡寫進模組自己的靜態變數 mLocalLog（像口袋筆記本）。
    2) HobConstructor 之後，PublishHob 把整本複製進 GUID HOB
       （像把筆記本夾進「交接夾」交給 DXE）。
    3) 之後 ActiveLog() 優先用 HOB 那本，DXE／BDS／TSL 繼續往同一本寫。

  為什麼早期不能 GetFirstGuidHob？
    樹莓派 PeilessSec 用 CPU 暫存器記 HOB list 指標；
    在 PrePeiSetHobList 之前，那個指標不可信，乱找會當機。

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

/* 口袋筆記本：HOB 還沒建好時先寫這裡。STATIC＝只在本 .c 看得見。 */
STATIC BOOT_TIME_TRACE_LOG  mLocalLog;
/* 目前真正在用的那本（可能指向 mLocalLog，或 HOB 裡的複本）。 */
STATIC BOOT_TIME_TRACE_LOG  *mActiveLog     = NULL;
STATIC BOOLEAN              mOriginSet      = FALSE;
/* FALSE＝禁止找 HOB（SEC 最早期）；TRUE＝可以安全 GetFirstGuidHob。 */
STATIC BOOLEAN              mAllowHobLookup = FALSE;

STATIC
VOID
EnsureLocalInitialized (
  VOID
  )
{
  /* 簽名不對＝還沒初始化／記憶體是垃圾 → 清零並填版本與碼表頻率。 */
  if (mLocalLog.Signature != BOOT_TIME_TRACE_SIGNATURE) {
    ZeroMem (&mLocalLog, sizeof (mLocalLog));
    mLocalLog.Signature = BOOT_TIME_TRACE_SIGNATURE;
    mLocalLog.Version   = BOOT_TIME_TRACE_VERSION;
    /* 頻率只問一次，整本簿共用，CSV 才能用同一把尺算秒。 */
    mLocalLog.FreqHz    = GetPerformanceCounterProperties (NULL, NULL);
  }
}

/**
  決定「現在該寫哪一本簿」。
  優先順序：已快取的 mActiveLog →（允許時）HOB → 口袋 mLocalLog。
**/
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

  if (mAllowHobLookup) {
    Hob = GetFirstGuidHob (&gBootTimeTraceHobGuid);
    if (Hob != NULL) {
      /* GET_GUID_HOB_DATA：跳過 HOB 表頭，拿到我們塞進去的 LOG 本體。 */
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
  Library 建構函式：模組載入時由 EDK 自動呼叫（像 C++ 建構子）。
  DXE 階段一載入就允許查 HOB，才能接到 SEC 留下的那本簿。
  注意：PeilessSec 的 CEntryPoint 比 ProcessLibraryConstructorList 更早，
  所以最早期打卡時 mAllowHobLookup 仍是 FALSE（這是刻意的）。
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

/**
  蓋章：讀硬體碼表 → 填一筆 RECORD → Count++。
  滿了就安靜返回（寧可少記，也不要寫爆記憶體）。
**/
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

  Rec = &Log->Records[Log->Count];
  ZeroMem (Rec, sizeof (*Rec));
  Rec->Stage  = (UINT16)Stage;
  Rec->Tick   = GetPerformanceCounter ();   /* 現在這一刻的碼表 */
  Rec->FreqHz = Log->FreqHz ? Log->FreqHz : GetPerformanceCounterProperties (NULL, NULL);
  Rec->Data0  = Data0;
  Rec->Data1  = Data1;

  /* 字串手動拷貝：UEFI 早期不一定方便用完整 libc strcpy。 */
  Len = AsciiStrnLenS (Event, sizeof (Rec->Event) - 1);
  CopyMem (Rec->Event, Event, Len);

  if (Note != NULL) {
    Len = AsciiStrnLenS (Note, sizeof (Rec->Note) - 1);
    CopyMem (Rec->Note, Note, Len);
  }

  /* 第一筆成功打卡＝整份開機紀錄的時間原點（CSV 的 elapsed 基準）。 */
  if (!mOriginSet && (Log->Flags & 0x1) == 0) {
    Log->OriginTick = Rec->Tick;
    Log->Flags     |= 0x1;
    mOriginSet      = TRUE;
  }

  Log->Count++;
}

/**
  把口袋筆記本「夾進交接夾（GUID HOB）」。
  之後 mActiveLog 指向 HOB 內複本 → 下一棒 DXE 讀得到同一本。
**/
VOID
EFIAPI
BootTimeTracePublishHob (
  VOID
  )
{
  BOOT_TIME_TRACE_LOG  *HobLog;
  BOOT_TIME_TRACE_LOG  *Src;
  VOID                 *Existing;

  EnsureLocalInitialized ();
  Src             = &mLocalLog;
  mAllowHobLookup = TRUE;   /* 從此可以安全找 HOB */

  Existing = GetFirstGuidHob (&gBootTimeTraceHobGuid);
  if (Existing != NULL) {
    /* 已經發布過就不要重複建，直接沿用。 */
    HobLog     = (BOOT_TIME_TRACE_LOG *)GET_GUID_HOB_DATA (Existing);
    mActiveLog = HobLog;
    return;
  }

  /* BuildGuidDataHob：配置 HOB 空間並把 Src 內容拷進去。 */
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
