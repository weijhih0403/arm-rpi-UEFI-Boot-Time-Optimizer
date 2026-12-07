/** @file
  =====================================================================
  BootTimeTraceLib.h ── 「蓋章 API」（誰都能呼叫的打卡函式）
  =====================================================================
  使用情境（對照七棒三問）：
    資源＝同一本 LOG（早期靠 HOB 交棒；DXE 後也可走 Protocol）
    做什麼＝BootTimeTraceRecord 蓋章；PublishHob／GetLog 交接／讀出
    交給誰＝下一棒繼續寫；TSL 的 Export 寫成 boot-trace.csv
    SEC／PrePi：PeilessSec；DXE／BDS：TraceDxe、PlatformBm；TSL：Export

  為什麼做成 Library？
    很多模組都要蓋章，不想複製「讀碼表＋寫陣列」。
    Library＝編譯時鏈進各模組的共用工具箱。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_TRACE_LIB_H_
#define BOOT_TIME_TRACE_LIB_H_

#include <Guid/BootTimeTrace.h>

/**
  蓋一筆打卡。

  @param Stage  七棒對應（SEC／PREPI／DXE／BDS／TSL／RT／AL）
  @param Event  短事件名，例如 "C_ENTRY"；不可為 NULL
  @param Data0  常用：位址、BootCurrent、狀態碼
  @param Data1  常用：大小、第二個位址
  @param Note   可選人話；NULL＝不寫備註
**/
VOID
EFIAPI
BootTimeTraceRecord (
  IN BOOT_TIME_TRACE_STAGE  Stage,
  IN CONST CHAR8            *Event,
  IN UINT64                 Data0,
  IN UINT64                 Data1,
  IN CONST CHAR8            *Note  OPTIONAL
  );

/**
  SEC：HobConstructor 之後呼叫。
  邏輯：把目前寫在「模組靜態緩衝」裡的 LOG，複製進 GUID HOB，
  之後 ActiveLog 改指到 HOB 記憶體 → DXE 才能看到同一本簿。
  （若還沒建 HOB 就亂找，在 PeilessSec 上會踩到不可信的指標。）
**/
VOID
EFIAPI
BootTimeTracePublishHob (
  VOID
  );

/**
  取得目前這本打卡簿指標（給 Export／Protocol 用）。
**/
BOOT_TIME_TRACE_LOG *
EFIAPI
BootTimeTraceGetLog (
  VOID
  );

/**
  stage 數字 → CSV 用的字串 "SEC"／"DXE"…
**/
CONST CHAR8 *
EFIAPI
BootTimeTraceStageName (
  IN BOOT_TIME_TRACE_STAGE  Stage
  );

#endif
