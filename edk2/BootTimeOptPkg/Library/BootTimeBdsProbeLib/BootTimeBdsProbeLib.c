/** @file
  =====================================================================
  BootTimeBdsProbeLib.c ── 第 4 棒 BDS 的「細分碼表工具書」
  =====================================================================
  對照筆記：BDS＝Boot Device Selection（選誰開機、連哪些裝置）。
  PlatformBm.c 在關鍵點呼叫我們：Begin／End 一段工作 → 我們讀 tick 算差。

  三問怎麼對：
    資源＝碼表 +（稍後）Measurement Protocol／NVRAM
    做什麼＝Connect、Refresh Boot####、ConsolePrep…各段耗時
    交給誰＝資料交給 Protocol／NVRAM，給 Dump／Dashboard 讀

  誰呼叫？
    PlatformBm.c（RPi）→ MarkEndOfDxe／Connect／Refresh／ConsolePrep…
    Profiler → ReadyToBoot 時收斂
    Dump／Export → MarkLoadPathAtAppEntry

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Guid/BootTimeOptPkgVariable.h>
#include <Protocol/BootTimeMeasurement.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeBdsProbeLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

/*
  STATIC = 只在本 .c 看得見（類似「檔案內私有全域變數」）。
  注意：不同 .efi 各自有一份，不會共用記憶體。
  所以跨程式要靠 Protocol 即時副本，或 NVRAM 裡的 *PerfTick 欄位。
*/
STATIC UINT64  mEndOfDxeTick    = 0;
STATIC UINT64  mConnectStart    = 0;
STATIC UINT64  mConnectEnd      = 0;
STATIC UINT64  mRefreshStart    = 0;
STATIC UINT64  mRefreshEnd      = 0;
STATIC UINT64  mReadyToBootTick = 0;
STATIC UINT64  mPreWorkStart    = 0;

/* ConsolePrep 子步驟：先累積在記憶體，MarkConsolePrepDone 才一次寫出 */
STATIC UINT64  mCpStepStart                          = 0;
STATIC UINT64  mCpStepNs[BOOT_TIME_BDS_CP_STEP_COUNT];
STATIC UINT16  mCpStepMask                           = 0;
STATIC UINT32  mCiWhich                              = 0; /* 0=off, 1/2=第幾次 ConsoleInit */
STATIC UINT64  mCiSubStart                           = 0;
STATIC UINT64  mCiSubNs[2][BOOT_TIME_BDS_CI_SUB_COUNT];
STATIC UINT8   mCiSubMask[2];

STATIC
VOID
ResetConsolePrepAccumulators (
  VOID
  )
{
  ZeroMem (mCpStepNs, sizeof (mCpStepNs));
  mCpStepMask  = 0;
  mCpStepStart = 0;
  mCiWhich     = 0;
  mCiSubStart  = 0;
  ZeroMem (mCiSubNs, sizeof (mCiSubNs));
  ZeroMem (mCiSubMask, sizeof (mCiSubMask));
}

STATIC
UINT64
DeltaNsSafe (
  IN UINT64  StartTick,
  IN UINT64  EndTick
  )
{
  if ((StartTick == 0) || (EndTick == 0) || (EndTick < StartTick)) {
    return 0;
  }

  return GetTimeInNanoSecond (EndTick - StartTick);
}

/*
  取得量測 Protocol（找不到回 NULL）。
  這是同開機跨模組「打電話」的入口。
*/
STATIC
EFI_BOOT_TIME_MEASUREMENT_PROTOCOL *
LocateMeasurement (
  VOID
  )
{
  EFI_STATUS                          Status;
  EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *Meas;

  if (gBS == NULL) {
    return NULL;
  }

  Status = gBS->LocateProtocol (
                  &gEfiBootTimeMeasurementProtocolGuid,
                  NULL,
                  (VOID **)&Meas
                  );
  if (EFI_ERROR (Status) || (Meas == NULL)) {
    return NULL;
  }

  return Meas;
}

/*
  把一整包 BOOT_TIME_BDS_BREAKDOWN 交給量測服務（或直接寫 NVRAM）。
*/
STATIC
VOID
PersistBreakdown (
  IN BOOT_TIME_BDS_BREAKDOWN  *Breakdown
  )
{
  EFI_STATUS                          Status;
  EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *Meas;

  if (Breakdown == NULL) {
    return;
  }

  Meas = LocateMeasurement ();
  if ((Meas != NULL) && (Meas->PublishBdsBreakdown != NULL)) {
    Status = Meas->PublishBdsBreakdown (Meas, Breakdown);
    DEBUG ((DEBUG_INFO, "BootTimeBdsProbe: PublishBds -> %r\n", Status));
    if (!EFI_ERROR (Status)) {
      /* Publish 現行內必 WriteBdsNvram；成功則勿再 SetVariable */
      return;
    }
  }

  /* Locate／Publish 失敗才備援直接寫 NVRAM */
  if (gRT == NULL) {
    return;
  }

  Status = gRT->SetVariable (
                  BOOT_TIME_BDS_BREAKDOWN_VAR_NAME,
                  &gBootTimeOptPkgVariableGuid,
                  EFI_VARIABLE_NON_VOLATILE |
                  EFI_VARIABLE_BOOTSERVICE_ACCESS |
                  EFI_VARIABLE_RUNTIME_ACCESS,
                  sizeof (*Breakdown),
                  Breakdown
                  );
  DEBUG ((DEBUG_INFO, "BootTimeBdsProbe: SetVariable(%s) -> %r\n", BOOT_TIME_BDS_BREAKDOWN_VAR_NAME, Status));
}

/*
  讀目前最新 BDS 細分：先問 Protocol，再問 NVRAM。
*/
STATIC
BOOLEAN
LoadExisting (
  OUT BOOT_TIME_BDS_BREAKDOWN  *Breakdown
  )
{
  EFI_STATUS                          Status;
  EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *Meas;
  UINTN                               Size;
  UINT32                              Attr;

  if (Breakdown == NULL) {
    return FALSE;
  }

  Meas = LocateMeasurement ();
  if ((Meas != NULL) && (Meas->GetBdsBreakdown != NULL)) {
    Status = Meas->GetBdsBreakdown (Meas, Breakdown);
    if (!EFI_ERROR (Status) &&
        (Breakdown->Signature == BOOT_TIME_BDS_BREAKDOWN_SIGNATURE) &&
        (Breakdown->Version == BOOT_TIME_BDS_BREAKDOWN_VERSION))
    {
      return TRUE;
    }
  }

  if (gRT == NULL) {
    return FALSE;
  }

  Size   = sizeof (*Breakdown);
  Status = gRT->GetVariable (
                  BOOT_TIME_BDS_BREAKDOWN_VAR_NAME,
                  &gBootTimeOptPkgVariableGuid,
                  &Attr,
                  &Size,
                  Breakdown
                  );
  if (EFI_ERROR (Status) ||
      (Size != sizeof (*Breakdown)) ||
      (Breakdown->Signature != BOOT_TIME_BDS_BREAKDOWN_SIGNATURE) ||
      (Breakdown->Version != BOOT_TIME_BDS_BREAKDOWN_VERSION))
  {
    return FALSE;
  }

  return TRUE;
}

VOID
EFIAPI
BootTimeBdsMarkEndOfDxe (
  VOID
  )
{
  BOOT_TIME_BDS_BREAKDOWN  B;

  mEndOfDxeTick    = GetPerformanceCounter ();
  mConnectStart    = 0;
  mConnectEnd      = 0;
  mRefreshStart    = 0;
  mRefreshEnd      = 0;
  mReadyToBootTick = 0;

  /*
    先刪掉舊的同名變數（DataSize=0）。
    避免上次開機存的「比較小的舊結構」害這次讀取 Buffer Too Small。
  */
  if (gRT != NULL) {
    gRT->SetVariable (
           BOOT_TIME_BDS_BREAKDOWN_VAR_NAME,
           &gBootTimeOptPkgVariableGuid,
           0,
           0,
           NULL
           );
  }

  mPreWorkStart = 0;
  ResetConsolePrepAccumulators ();
  ZeroMem (&B, sizeof (B));
  B.Signature          = BOOT_TIME_BDS_BREAKDOWN_SIGNATURE;
  B.Version            = BOOT_TIME_BDS_BREAKDOWN_VERSION;
  B.Flags              = BOOT_TIME_BDS_FLAG_END_OF_DXE;
  B.EndOfDxePerfTick   = mEndOfDxeTick;
  B.PreConnectStepTick = mEndOfDxeTick;
  PersistBreakdown (&B);
}

VOID
EFIAPI
BootTimeBdsBeginConsolePrepStep (
  VOID
  )
{
  mCpStepStart = GetPerformanceCounter ();
}

VOID
EFIAPI
BootTimeBdsEndConsolePrepStep (
  IN UINT32  Step
  )
{
  UINT64  Now;

  if ((Step >= BOOT_TIME_BDS_CP_STEP_COUNT) || (mCpStepStart == 0)) {
    return;
  }

  Now              = GetPerformanceCounter ();
  mCpStepNs[Step]  = DeltaNsSafe (mCpStepStart, Now);
  mCpStepMask     |= (UINT16)(1U << Step);
  mCpStepStart     = 0;
}

VOID
EFIAPI
BootTimeBdsSkipConsolePrepStep (
  IN UINT32  Step
  )
{
  if (Step >= BOOT_TIME_BDS_CP_STEP_COUNT) {
    return;
  }

  mCpStepNs[Step] = 0;
  mCpStepMask    &= (UINT16) ~(1U << Step);
}

VOID
EFIAPI
BootTimeBdsEnterConsoleInitProbe (
  IN UINT32  Which
  )
{
  if ((Which == 1) || (Which == 2)) {
    mCiWhich    = Which;
    mCiSubStart = 0;
  } else {
    mCiWhich = 0;
  }
}

VOID
EFIAPI
BootTimeBdsLeaveConsoleInitProbe (
  VOID
  )
{
  mCiWhich    = 0;
  mCiSubStart = 0;
}

VOID
EFIAPI
BootTimeBdsBeginConsoleInitSub (
  IN UINT32  Sub
  )
{
  if ((mCiWhich == 0) || (Sub >= BOOT_TIME_BDS_CI_SUB_COUNT)) {
    return;
  }

  mCiSubStart = GetPerformanceCounter ();
}

VOID
EFIAPI
BootTimeBdsEndConsoleInitSub (
  IN UINT32  Sub
  )
{
  UINT64  Now;
  UINT32  Slot;

  if ((mCiWhich == 0) || (Sub >= BOOT_TIME_BDS_CI_SUB_COUNT) || (mCiSubStart == 0)) {
    return;
  }

  Slot                  = mCiWhich - 1;
  Now                   = GetPerformanceCounter ();
  mCiSubNs[Slot][Sub]   = DeltaNsSafe (mCiSubStart, Now);
  mCiSubMask[Slot]     |= (UINT8)(1U << Sub);
  mCiSubStart           = 0;
}

VOID
EFIAPI
BootTimeBdsMarkConsolePrepDone (
  VOID
  )
{
  BOOT_TIME_BDS_BREAKDOWN  B;
  UINT64                   Now;
  UINT64                   NamedSum;

  /* 先取 Now：Persist 成本不計入 ConsolePrepNs */
  Now = GetPerformanceCounter ();
  if (!LoadExisting (&B)) {
    ZeroMem (&B, sizeof (B));
    B.Signature        = BOOT_TIME_BDS_BREAKDOWN_SIGNATURE;
    B.Version          = BOOT_TIME_BDS_BREAKDOWN_VERSION;
    B.EndOfDxePerfTick = mEndOfDxeTick;
  }

  B.ConsolePrepNs = DeltaNsSafe (B.EndOfDxePerfTick, Now);

  B.CpS3BootScriptNs    = mCpStepNs[BOOT_TIME_BDS_CP_S3];
  B.CpConsoleInit1Ns    = mCpStepNs[BOOT_TIME_BDS_CP_CONSOLE1];
  B.CpTpmNs             = mCpStepNs[BOOT_TIME_BDS_CP_TPM];
  B.CpReadyToLockNs     = mCpStepNs[BOOT_TIME_BDS_CP_READY_TO_LOCK];
  B.CpDeferredImagesNs  = mCpStepNs[BOOT_TIME_BDS_CP_DEFERRED];
  B.CpConsoleInit2Ns    = mCpStepNs[BOOT_TIME_BDS_CP_CONSOLE2];
  B.CpTimeoutNs         = mCpStepNs[BOOT_TIME_BDS_CP_TIMEOUT];
  B.CpRegisterNs        = mCpStepNs[BOOT_TIME_BDS_CP_REGISTER];
  B.CpVirtioRngNs       = mCpStepNs[BOOT_TIME_BDS_CP_VIRTIO_RNG];
  B.ConsolePrepStepMask = mCpStepMask;

  NamedSum = B.CpS3BootScriptNs + B.CpConsoleInit1Ns + B.CpTpmNs +
             B.CpReadyToLockNs + B.CpDeferredImagesNs + B.CpConsoleInit2Ns +
             B.CpTimeoutNs + B.CpRegisterNs + B.CpVirtioRngNs;
  if (B.ConsolePrepNs > NamedSum) {
    B.CpConsolePrepOtherNs = B.ConsolePrepNs - NamedSum;
  } else {
    B.CpConsolePrepOtherNs = 0;
  }

  B.CpCon1PciNs        = mCiSubNs[0][BOOT_TIME_BDS_CI_PCI];
  B.CpCon1VirtioNs     = mCiSubNs[0][BOOT_TIME_BDS_CI_VIRTIO];
  B.CpCon1MicrovmNs    = mCiSubNs[0][BOOT_TIME_BDS_CI_MICROVM];
  B.CpCon1UpdateVarsNs = mCiSubNs[0][BOOT_TIME_BDS_CI_UPDATE_VARS];
  B.CpCon2PciNs        = mCiSubNs[1][BOOT_TIME_BDS_CI_PCI];
  B.CpCon2VirtioNs     = mCiSubNs[1][BOOT_TIME_BDS_CI_VIRTIO];
  B.CpCon2MicrovmNs    = mCiSubNs[1][BOOT_TIME_BDS_CI_MICROVM];
  B.CpCon2UpdateVarsNs = mCiSubNs[1][BOOT_TIME_BDS_CI_UPDATE_VARS];
  B.ConsoleInitDetailMask = (UINT16)(
                              ((UINT16)mCiSubMask[0]) |
                              ((UINT16)mCiSubMask[1] << 4)
                              );

  B.Flags              |= BOOT_TIME_BDS_FLAG_PRECONNECT_DETAIL |
                          BOOT_TIME_BDS_FLAG_CONSOLE_PREP_DETAIL;
  B.PreConnectStepTick  = Now;
  PersistBreakdown (&B);
}

VOID
EFIAPI
BootTimeBdsBeginPreConnectWork (
  VOID
  )
{
  mPreWorkStart = GetPerformanceCounter ();
}

VOID
EFIAPI
BootTimeBdsEndPreConnectWork (
  IN UINT32  Step
  )
{
  BOOT_TIME_BDS_BREAKDOWN  B;
  UINT64                   Now;
  UINT64                   Delta;

  Now = GetPerformanceCounter ();
  if ((mPreWorkStart == 0) || !LoadExisting (&B)) {
    return;
  }

  Delta         = DeltaNsSafe (mPreWorkStart, Now);
  mPreWorkStart = 0;

  switch (Step) {
    case BOOT_TIME_BDS_PRE_LOGO:
      B.LogoNs = Delta;
      break;
    case BOOT_TIME_BDS_PRE_PCI_ACPI:
      B.PciAcpiNs = Delta;
      break;
    case BOOT_TIME_BDS_PRE_BOOT_ORDER:
      B.BootOrderNs = Delta;
      break;
    default:
      /* 含 PRE_CONSOLE_PREP：保留常數、勿傳入；ConsolePrep 走另一套 API */
      return;
  }

  B.Flags              |= BOOT_TIME_BDS_FLAG_PRECONNECT_DETAIL;
  B.PreConnectStepTick  = Now;
  PersistBreakdown (&B);
}

VOID
EFIAPI
BootTimeBdsBeginConnect (
  VOID
  )
{
  BOOT_TIME_BDS_BREAKDOWN  B;
  UINT64                   NamedSum;

  mConnectStart = GetPerformanceCounter ();

  if (LoadExisting (&B)) {
    B.PreConnectNs = DeltaNsSafe (
                       (B.EndOfDxePerfTick != 0) ? B.EndOfDxePerfTick : mEndOfDxeTick,
                       mConnectStart
                       );
    NamedSum = B.ConsolePrepNs + B.LogoNs + B.PciAcpiNs + B.BootOrderNs;
    if (B.PreConnectNs > NamedSum) {
      B.PreConnectOtherNs = B.PreConnectNs - NamedSum;
    } else {
      B.PreConnectOtherNs = 0;
    }

    B.Flags |= BOOT_TIME_BDS_FLAG_PRECONNECT_DETAIL;
    PersistBreakdown (&B);
  }
}

VOID
EFIAPI
BootTimeBdsEndConnect (
  VOID
  )
{
  BOOT_TIME_BDS_BREAKDOWN  B;

  mConnectEnd = GetPerformanceCounter ();

  if (!LoadExisting (&B)) {
    ZeroMem (&B, sizeof (B));
    B.Signature = BOOT_TIME_BDS_BREAKDOWN_SIGNATURE;
    B.Version   = BOOT_TIME_BDS_BREAKDOWN_VERSION;
  }

  B.Flags                |= BOOT_TIME_BDS_FLAG_END_OF_DXE | BOOT_TIME_BDS_FLAG_CONNECT;
  B.EndOfDxePerfTick      = (B.EndOfDxePerfTick != 0) ? B.EndOfDxePerfTick : mEndOfDxeTick;
  B.ConnectStartPerfTick  = mConnectStart;
  B.ConnectEndPerfTick    = mConnectEnd;
  if (B.PreConnectNs == 0) {
    B.PreConnectNs = DeltaNsSafe (B.EndOfDxePerfTick, mConnectStart);
  }

  B.ConnectAllNs = DeltaNsSafe (mConnectStart, mConnectEnd);
  PersistBreakdown (&B);
}

VOID
EFIAPI
BootTimeBdsBeginRefresh (
  VOID
  )
{
  mRefreshStart = GetPerformanceCounter ();
}

VOID
EFIAPI
BootTimeBdsEndRefresh (
  VOID
  )
{
  BOOT_TIME_BDS_BREAKDOWN  B;

  mRefreshEnd = GetPerformanceCounter ();

  if (!LoadExisting (&B)) {
    ZeroMem (&B, sizeof (B));
    B.Signature = BOOT_TIME_BDS_BREAKDOWN_SIGNATURE;
    B.Version   = BOOT_TIME_BDS_BREAKDOWN_VERSION;
  }

  B.Flags                |= BOOT_TIME_BDS_FLAG_REFRESH;
  B.RefreshBootOptionsNs  = DeltaNsSafe (mRefreshStart, mRefreshEnd);
  B.RefreshEndPerfTick    = mRefreshEnd;
  PersistBreakdown (&B);
}

VOID
EFIAPI
BootTimeBdsOnReadyToBoot (
  VOID
  )
{
  BOOT_TIME_BDS_BREAKDOWN  B;

  mReadyToBootTick = GetPerformanceCounter ();

  if (!LoadExisting (&B)) {
    ZeroMem (&B, sizeof (B));
    B.Signature = BOOT_TIME_BDS_BREAKDOWN_SIGNATURE;
    B.Version   = BOOT_TIME_BDS_BREAKDOWN_VERSION;
  }

  B.Flags              |= BOOT_TIME_BDS_FLAG_READY_TO_BOOT;
  B.ReadyToBootPerfTick = mReadyToBootTick;
  if (B.RefreshEndPerfTick != 0) {
    B.PostRefreshToReadyToBootNs = DeltaNsSafe (B.RefreshEndPerfTick, mReadyToBootTick);
  } else if (B.ConnectEndPerfTick != 0) {
    B.PostRefreshToReadyToBootNs = DeltaNsSafe (B.ConnectEndPerfTick, mReadyToBootTick);
  } else {
    B.PostRefreshToReadyToBootNs = DeltaNsSafe (B.EndOfDxePerfTick, mReadyToBootTick);
  }

  PersistBreakdown (&B);
}

VOID
EFIAPI
BootTimeBdsMarkLoadPathAtAppEntry (
  VOID
  )
{
  BOOT_TIME_BDS_BREAKDOWN  Existing;
  UINT64                   ReadyTick;
  UINT64                   LoadPathNs;

  if (!LoadExisting (&Existing) ||
      ((Existing.Flags & BOOT_TIME_BDS_FLAG_READY_TO_BOOT) == 0) ||
      (Existing.ReadyToBootPerfTick == 0))
  {
    return;
  }

  ReadyTick  = Existing.ReadyToBootPerfTick;
  LoadPathNs = DeltaNsSafe (ReadyTick, GetPerformanceCounter ());

  Existing.Flags      |= BOOT_TIME_BDS_FLAG_LOAD_PATH;
  Existing.LoadPathNs  = LoadPathNs;
  PersistBreakdown (&Existing);
}
