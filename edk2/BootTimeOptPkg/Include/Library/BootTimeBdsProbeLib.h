/** @file
  BootTimeBdsProbeLib.h ── 第 4 棒 BDS「細分碼表」的函式目錄（只有宣告）。

  對照筆記寫程式：BDS 必做是 Connect＋Boot 政策＋Load／Start；
  本庫是選做量測——在 PlatformBm 關鍵點 Begin／End，把耗時寫進 Protocol／NVRAM。
  實作在 Library/BootTimeBdsProbeLib/BootTimeBdsProbeLib.c。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_BDS_PROBE_LIB_H_
#define BOOT_TIME_BDS_PROBE_LIB_H_

/** EndOfDxe 送出後呼叫：細分測量的起點。 */
VOID
EFIAPI
BootTimeBdsMarkEndOfDxe (
  VOID
  );

/**
  BeforeConsole 結束時呼叫：寫入 ConsolePrepNs，並把記憶體內的
  ConsolePrep 子步驟一次寫出（中間子步驟不寫 NVRAM）。
**/
VOID
EFIAPI
BootTimeBdsMarkConsolePrepDone (
  VOID
  );

/**
  ConsolePrep 子步驟開始（只讀效能計數器，資料先留在本庫記憶體）。
**/
VOID
EFIAPI
BootTimeBdsBeginConsolePrepStep (
  VOID
  );

/**
  ConsolePrep 子步驟結束。
  Step：BOOT_TIME_BDS_CP_*（不含 Other；Other 在 MarkConsolePrepDone 計算）。
**/
VOID
EFIAPI
BootTimeBdsEndConsolePrepStep (
  IN UINT32  Step
  );

/**
  標記某 ConsolePrep 子步驟未執行（條件分支跳過）。
**/
VOID
EFIAPI
BootTimeBdsSkipConsolePrepStep (
  IN UINT32  Step
  );

/**
  進入／離開「第幾次」PlatformInitializeConsole 的內部細項收集。
  Which：1=第一次，2=第二次；0=關閉。
**/
VOID
EFIAPI
BootTimeBdsEnterConsoleInitProbe (
  IN UINT32  Which
  );

VOID
EFIAPI
BootTimeBdsLeaveConsoleInitProbe (
  VOID
  );

VOID
EFIAPI
BootTimeBdsBeginConsoleInitSub (
  IN UINT32  Sub
  );

VOID
EFIAPI
BootTimeBdsEndConsoleInitSub (
  IN UINT32  Sub
  );

/** 包住一段 PreConnect 工作的開始（與 End 成對）。 */
VOID
EFIAPI
BootTimeBdsBeginPreConnectWork (
  VOID
  );

/**
  包住一段 PreConnect 工作的結束。
  Step：BOOT_TIME_BDS_PRE_LOGO／PCI_ACPI／BOOT_ORDER。
**/
VOID
EFIAPI
BootTimeBdsEndPreConnectWork (
  IN UINT32  Step
  );

/** 連線裝置開始前呼叫。 */
VOID
EFIAPI
BootTimeBdsBeginConnect (
  VOID
  );

/** 連線裝置結束後呼叫。 */
VOID
EFIAPI
BootTimeBdsEndConnect (
  VOID
  );

/** 刷新開機選項開始前呼叫。 */
VOID
EFIAPI
BootTimeBdsBeginRefresh (
  VOID
  );

/** 刷新開機選項結束後呼叫。 */
VOID
EFIAPI
BootTimeBdsEndRefresh (
  VOID
  );

/** ReadyToBoot 時呼叫：補「刷新完 → ReadyToBoot」這段。 */
VOID
EFIAPI
BootTimeBdsOnReadyToBoot (
  VOID
  );

/** Dump 程式一進入就呼叫：補「ReadyToBoot → Dump 進入」這段。 */
VOID
EFIAPI
BootTimeBdsMarkLoadPathAtAppEntry (
  VOID
  );

#endif
