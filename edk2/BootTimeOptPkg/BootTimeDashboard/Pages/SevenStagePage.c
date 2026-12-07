/** @file
  SevenStagePage.c ── 七階段過程（教學＋本機 Trace 實測）。

  目的：在 Dashboard 用「由上而下」證明理解 BIOS／UEFI 接力賽：
    SEC → PEI(PREPI) → DXE → BDS → TSL → RT → AL
  每棒寫：必做／本機怎麼做／對照 x86／本開機 Trace 打卡。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "SevenStagePage.h"

#include <Guid/BootTimeTrace.h>
#include <Protocol/BootTimeTrace.h>

#include <Library/BaseLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include "Ui/TextUi.h"

STATIC
BOOT_TIME_TRACE_LOG *
BdLocateTraceLog (
  VOID
  )
{
  EFI_STATUS                    Status;
  EFI_BOOT_TIME_TRACE_PROTOCOL  *Trace;
  BOOT_TIME_TRACE_LOG           *Log;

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
  if (EFI_ERROR (Status) || (Log == NULL) || (Log->Signature != BOOT_TIME_TRACE_SIGNATURE)) {
    return NULL;
  }

  return Log;
}

STATIC
UINT64
BdElapsedNs (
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
VOID
BdAddMsLine (
  IN OUT BD_PAGE_BUFFER  *Buf,
  IN     CONST CHAR16    *Label,
  IN     UINT64           Ns,
  IN     BOOLEAN          Have
  )
{
  if (!Have) {
    BdPageBufferAdd (Buf, L"  %-28s (no Trace yet)", Label);
  } else {
    BdPageBufferAdd (
      Buf,
      L"  %-28s %u.%03u ms from C_ENTRY",
      Label,
      (UINT32)(Ns / 1000000ULL),
      (UINT32)((Ns / 1000ULL) % 1000ULL)
      );
  }
}

/**
  找某 stage 的第一筆／最後一筆；可選指定 Event 名稱（ASCII）。
**/
STATIC
BOOLEAN
BdFindStageSpan (
  IN  BOOT_TIME_TRACE_LOG     *Log,
  IN  BOOT_TIME_TRACE_STAGE    Stage,
  IN  CONST CHAR8             *EventOpt OPTIONAL,
  OUT BOOT_TIME_TRACE_RECORD  **FirstOpt OPTIONAL,
  OUT BOOT_TIME_TRACE_RECORD  **LastOpt OPTIONAL
  )
{
  UINTN                   Index;
  BOOT_TIME_TRACE_RECORD  *First;
  BOOT_TIME_TRACE_RECORD  *Last;
  BOOT_TIME_TRACE_RECORD  *Rec;

  First = NULL;
  Last  = NULL;
  if ((Log == NULL) || (Log->Count == 0)) {
    if (FirstOpt != NULL) {
      *FirstOpt = NULL;
    }

    if (LastOpt != NULL) {
      *LastOpt = NULL;
    }

    return FALSE;
  }

  for (Index = 0; Index < Log->Count; Index++) {
    Rec = &Log->Records[Index];
    if ((BOOT_TIME_TRACE_STAGE)Rec->Stage != Stage) {
      continue;
    }

    if ((EventOpt != NULL) && (AsciiStrCmp (Rec->Event, EventOpt) != 0)) {
      continue;
    }

    if (First == NULL) {
      First = Rec;
    }

    Last = Rec;
  }

  if (FirstOpt != NULL) {
    *FirstOpt = First;
  }

  if (LastOpt != NULL) {
    *LastOpt = Last;
  }

  return (BOOLEAN)(First != NULL);
}

STATIC
VOID
BdAddHitEvents (
  IN OUT BD_PAGE_BUFFER      *Buf,
  IN     BOOT_TIME_TRACE_LOG  *Log,
  IN     BOOT_TIME_TRACE_STAGE Stage,
  IN     UINTN                 MaxShow
  )
{
  UINTN                   Index;
  UINTN                   Shown;
  BOOT_TIME_TRACE_RECORD  *Rec;
  UINT64                  Ns;

  if (Log == NULL) {
    BdPageBufferAdd (Buf, L"  Trace hits: (Protocol unavailable)");
    return;
  }

  Shown = 0;
  for (Index = 0; Index < Log->Count; Index++) {
    Rec = &Log->Records[Index];
    if ((BOOT_TIME_TRACE_STAGE)Rec->Stage != Stage) {
      continue;
    }

    Ns = BdElapsedNs (Log, Rec);
    BdPageBufferAdd (
      Buf,
      L"  @%u.%03ums  %a",
      (UINT32)(Ns / 1000000ULL),
      (UINT32)((Ns / 1000ULL) % 1000ULL),
      Rec->Event
      );
    Shown++;
    if (Shown >= MaxShow) {
      break;
    }
  }

  if (Shown == 0) {
    BdPageBufferAdd (Buf, L"  Trace hits: (none this boot)");
  }
}

EFI_STATUS
EFIAPI
BdSevenStagePage (
  VOID
  )
{
  BD_PAGE_BUFFER          *Buf;
  BOOT_TIME_TRACE_LOG     *Log;
  BOOT_TIME_TRACE_RECORD  *Rec;
  BOOLEAN                 Have;
  UINT64                  Ns;
  EFI_STATUS              Status;

  /* 大頁面緩衝放 heap，避免 Synchronous Exception（stack overflow） */
  Buf = AllocateZeroPool (sizeof (*Buf));
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  BdPageBufferReset (Buf);
  Log = BdLocateTraceLog ();

  BdPageBufferAdd (Buf, L"============================================================");
  BdPageBufferAdd (Buf, L" 七階段過程｜證明理解 BIOS／UEFI 接力賽");
  BdPageBufferAdd (Buf, L" SEC → PEI → DXE → BDS → TSL → RT → AL");
  BdPageBufferAdd (Buf, L"============================================================");
  BdPageBufferAdd (Buf, L" 本機：Raspberry Pi + RPI_EFI.fd（PeilessSec，無獨立 PEI Core）");
  BdPageBufferAdd (Buf, L" x86 對照：SPI Flash BIOS 映像 ↔ 此處 VideoCore 載入的 FD");
  BdPageBufferAdd (Buf, L" 時間原點：Trace C_ENTRY（最早可安全讀碼表的 C 瞬間）");
  if (Log == NULL) {
    BdPageBufferAdd (Buf, L" Trace：本開機尚未取得 Protocol／LOG（文字仍可當口述稿）");
  } else {
    BdPageBufferAdd (
      Buf,
      L" Trace：本開機已打 %u 筆（FreqHz=%u Hz）",
      Log->Count,
      (UINT32)Log->FreqHz
      );
  }

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 1) SEC｜上電後第一棒 ────────");
  BdPageBufferAdd (Buf, L" 必做：Reset 入口→可跑環境（棧／暫存）→定位 BFV／映像");
  BdPageBufferAdd (Buf, L"       → hand-off 交下一棒（本機＝PeilessSec 續跑 PREPI）");
  BdPageBufferAdd (Buf, L" 本機怎麼跳：");
  BdPageBufferAdd (Buf, L"  · VideoCore 讀 microSD／EEPROM 韌體，把 RPI_EFI.fd");
  BdPageBufferAdd (Buf, L"    載入 DRAM（PcdFdBaseAddress，常為 0x0）");
  BdPageBufferAdd (Buf, L"  · 組語 ModuleEntryPoint.S 設好棧 → 跳 CEntryPoint");
  BdPageBufferAdd (Buf, L"  · 此時尚無 gBS／Handle DB；只能用 PCD／暫存／序列埠");
  BdPageBufferAdd (Buf, L" 對照 x86：Reset Vector → SEC 找 SPI 上 BFV → 暫存 RAM(CAR)");
  Have = BdFindStageSpan (Log, BootTimeTraceStageSec, "C_ENTRY", &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"C_ENTRY", Ns, Have);
  Have = BdFindStageSpan (Log, BootTimeTraceStageSec, "SERIAL_INIT", &Rec, NULL);
  if (Have && (Rec != NULL)) {
    BdPageBufferAdd (
      Buf,
      L"  SERIAL_INIT Data0=FD base 0x%lx  Data1=FD size 0x%x",
      Rec->Data0,
      (UINT32)Rec->Data1
      );
  }

  BdAddHitEvents (Buf, Log, BootTimeTraceStageSec, 6);

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 2) PEI｜叫醒記憶體並交 DXE（本機=PREPI）────────");
  BdPageBufferAdd (Buf, L" 必做：永久記憶體可用 + HOB list + DXE IPL 載入 DXE Core");
  BdPageBufferAdd (Buf, L" 本機（PeilessSec 內，stage 標 PREPI）：");
  BdPageBufferAdd (Buf, L"  · HobConstructor → 建立交接夾；PublishHob 夾 Trace 簿");
  BdPageBufferAdd (Buf, L"  · MemoryPeim → UEFI region／MMU 類工作");
  BdPageBufferAdd (Buf, L"  · PlatformPeim → FV HOB；Data0=PcdFvBase（常見 0x20000）");
  BdPageBufferAdd (Buf, L"  · DecompressFirstFv → 解壓內嵌 FV（模組倉庫）");
  BdPageBufferAdd (Buf, L"  · LoadDxeCoreFromFv → 跳進 DXE Core（成功不返回）");
  BdPageBufferAdd (Buf, L" 對照 x86 PEI：MRC／DRAM、HOB、DXE IPL；S3 則走 script 短路");
  Have = BdFindStageSpan (Log, BootTimeTraceStagePrePi, "HOB_CONSTRUCTOR", &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"HOB_CONSTRUCTOR", Ns, Have);
  Have = BdFindStageSpan (Log, BootTimeTraceStagePrePi, "PLATFORM_PEIM", &Rec, NULL);
  if (Have && (Rec != NULL)) {
    BdPageBufferAdd (
      Buf,
      L"  PLATFORM_PEIM FV base=0x%lx size=0x%x  (=BFV/FV 交棒位址)",
      Rec->Data0,
      (UINT32)Rec->Data1
      );
  }

  Have = BdFindStageSpan (Log, BootTimeTraceStagePrePi, "LOAD_DXE_CORE", &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"LOAD_DXE_CORE (交棒)", Ns, Have);
  BdAddHitEvents (Buf, Log, BootTimeTraceStagePrePi, 8);

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 3) DXE｜服務表＋驅動 Dispatcher ────────");
  BdPageBufferAdd (Buf, L" 必做：Boot／Runtime Services + Handle／Protocol");
  BdPageBufferAdd (Buf, L"       + 必要驅動就緒 + 適時發 EndOfDxe");
  BdPageBufferAdd (Buf, L" 本機：DXE Core 從 FV 載入；Dispatcher 依 Depex 裝驅動");
  BdPageBufferAdd (Buf, L"  · Protocol＝同次開機記憶體裡的服務櫃檯（GUID 查找）");
  BdPageBufferAdd (Buf, L"  · TraceDxe 掛 BootTimeTrace Protocol，接續同一本 LOG");
  BdPageBufferAdd (Buf, L"  · EndOfDxe＝DXE 能力告一段落，後面安全／BDS 時序依賴它");
  BdPageBufferAdd (Buf, L" 禁止：把「開哪個 Boot####」的政策全塞進隨便驅動（屬 BDS）");
  Have = BdFindStageSpan (Log, BootTimeTraceStageDxe, "TRACE_DXE_ENTRY", &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"TRACE_DXE_ENTRY", Ns, Have);
  Have = BdFindStageSpan (Log, BootTimeTraceStageDxe, "EOD_NOTIFY", &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"EndOfDxe (EOD_NOTIFY)", Ns, Have);
  BdAddHitEvents (Buf, Log, BootTimeTraceStageDxe, 6);

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 4) BDS｜開機政策：Connect→選映像→Start ────────");
  BdPageBufferAdd (Buf, L" 必做：Boot Manager 入口 + Connect 開機路徑裝置");
  BdPageBufferAdd (Buf, L"       + Console + 依 BootOrder／Boot#### LoadImage+StartImage");
  BdPageBufferAdd (Buf, L" 本機：PlatformBm／BdsPlatform；BootTimeHome 當 BOOTAA64");
  BdPageBufferAdd (Buf, L"  · ConnectAll／RefreshBootOptions 常見耗時（見 Boot-Time 頁）");
  BdPageBufferAdd (Buf, L"  · ReadyToBoot 信號後進入 TSL（下一個 .efi）");
  BdPageBufferAdd (Buf, L" 細項碼表：BootTimeBdsProbeLib（PreConnect／ConsolePrep…）");
  Have = BdFindStageSpan (Log, BootTimeTraceStageBds, "READY_TO_BOOT", &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"READY_TO_BOOT", Ns, Have);
  Have = BdFindStageSpan (Log, BootTimeTraceStageBds, "TSL_ENTER", &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"TSL_ENTER", Ns, Have);
  BdAddHitEvents (Buf, Log, BootTimeTraceStageBds, 6);

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 5) TSL｜暫駐：App／OS loader（仍可用 gBS）────────");
  BdPageBufferAdd (Buf, L" 必做（進 OS）：用 Boot Services 備妥核心／參數／最終 MemoryMap");
  BdPageBufferAdd (Buf, L"               → 成功 ExitBootServices（MapKey 正確）");
  BdPageBufferAdd (Buf, L" 本頁／Dashboard／Home／TraceExport＝診斷 App（選做）");
  BdPageBufferAdd (Buf, L"  · 你現在就在 TSL：可 LocateProtocol、讀 NVRAM、寫 SD");
  BdPageBufferAdd (Buf, L"  · 進 Ubuntu：Home[1] 切 config 重開走原生路徑；或 Dump 才打 EBS");
  BdPageBufferAdd (Buf, L" 禁止：EBS 之後還呼叫 gBS");
  Have = BdFindStageSpan (Log, BootTimeTraceStageTsl, NULL, &Rec, NULL);
  Ns   = (Have && (Rec != NULL)) ? BdElapsedNs (Log, Rec) : 0;
  BdAddMsLine (Buf, L"first TSL Trace", Ns, Have);
  BdAddHitEvents (Buf, Log, BootTimeTraceStageTsl, 5);

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 6) RT｜ExitBootServices 之後 ────────");
  BdPageBufferAdd (Buf, L" 必做：只留 Runtime Services；碼／資料在 Runtime 類型記憶體");
  BdPageBufferAdd (Buf, L"       OS 若 SetVirtualAddressMap，runtime 指標必須跟著轉");
  BdPageBufferAdd (Buf, L" 分水嶺：EBS 成功＝正式交控制權給 OS；Boot Services 失效");
  BdPageBufferAdd (Buf, L" 本開機若只開 Dashboard／未 Dump EBS → RT 多半仍 PENDING");
  Have = BdFindStageSpan (Log, BootTimeTraceStageRt, NULL, &Rec, NULL);
  if (Have && (Rec != NULL)) {
    BdPageBufferAdd (Buf, L"  Trace RT event: %a  note=%a", Rec->Event, Rec->Note);
  } else {
    BdPageBufferAdd (Buf, L"  Trace RT: (none / still PENDING — expected in viewer)");
  }

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 7) AL｜離開正常 RT 後再進韌體 ────────");
  BdPageBufferAdd (Buf, L" 不是再跑一段固定 main，而是依進入原因：");
  BdPageBufferAdd (Buf, L"  · Reset／關機 → ResetSystem／電源路徑");
  BdPageBufferAdd (Buf, L"  · S3 resume → 重放 S3BootScript，不是完整重跑 DXE／BDS");
  BdPageBufferAdd (Buf, L"  · Capsule → 重啟後驗證並套用更新");
  BdPageBufferAdd (Buf, L" 本 Pi 冷開路徑：AL 通常 N/A（見 Trace AL_NA）");
  Have = BdFindStageSpan (Log, BootTimeTraceStageAl, NULL, &Rec, NULL);
  if (Have && (Rec != NULL)) {
    BdPageBufferAdd (Buf, L"  Trace AL event: %a  note=%a", Rec->Event, Rec->Note);
  } else {
    BdPageBufferAdd (Buf, L"  Trace AL: (none)");
  }

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"──────── 口述一句（面試用）────────");
  BdPageBufferAdd (Buf, L" SEC 找映像／暫存 → PEI 叫醒記憶體＋HOB＋載 DXE");
  BdPageBufferAdd (Buf, L" → DXE 鋪服務與驅動並 EndOfDxe → BDS Connect＋選 Boot");
  BdPageBufferAdd (Buf, L" → TSL 用 gBS 備妥後 EBS → RT 只留 Runtime；AL 依路徑回來");
  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L" 完整打卡列：Home [4] Trace Export → boot-trace.csv");
  BdPageBufferAdd (Buf, L" 毫秒細項：選單「Boot-Time Measurements」");

  Status = BdShowScrollablePage (L"Seven Stages (SEC..AL)", Buf);
  FreePool (Buf);
  return Status;
}
