/** @file
  =====================================================================
  BootTimeTrace.h ── 「開機打卡條」的資料格式（給只會 C 的讀者）
  =====================================================================
  對照筆記《BIOS／UEFI 基礎｜七階段》：
    開機＝接力賽。每一棒只回答三件事：
      1) 我能用什麼資源？
      2) 我要初始化／記錄什麼？
      3) 下一棒交給誰？

  本檔不寫「怎麼計時」，只定義：
    - 一筆打卡（RECORD）長什麼樣
    - 一整本打卡簿（LOG）長什麼樣
    - stage 數字對應七棒哪個名字

  真正「蓋章」的程式在 BootTimeTraceLib／PeilessSec／TraceDxe／Export。
  最後由 BootTimeTraceExport 把 LOG 寫成 microSD 上的 boot-trace.csv。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_TRACE_H_
#define BOOT_TIME_TRACE_H_

#include <Base.h>
#include <Uefi/UefiBaseType.h>

/* 簽名：讀回來先確認「這真的是我們的打卡簿」，避免誤讀垃圾記憶體。 */
#define BOOT_TIME_TRACE_SIGNATURE  SIGNATURE_32('B','T','T','R')
/*
  Version 歷程：
    1 = 初版（SEC→TSL 打卡 + DRIVER_LOAD）
    2 = 同結構；新增 BOOT_ORDER／BOOT_CANDIDATE／APP_LOAD／APP_START_RET
        （Dashboard Boot Trace 頁依 Version 做相容檢查）
*/
#define BOOT_TIME_TRACE_VERSION    2
#define BOOT_TIME_TRACE_MAX_RECORDS  256   /* 一本簿最多幾筆；滿了就不再寫 */
#define BOOT_TIME_TRACE_NOTE_CHARS   48   /* 備註字串長度上限（CSV note 欄） */

#define BOOT_TIME_TRACE_VAR_NAME  L"BootTimeTraceLog"

/*
  ----- stage：對應筆記裡的七棒 -----
  PREPI 不是規格裡獨立的一棒名稱；在樹莓派 PeilessSec 路徑上，
  SEC 裡面會做很多「以前 PEI 會做」的事（建 HOB、記憶體、解壓 FV），
  所以打卡時把這段標成 PREPI，方便你對照筆記的 PEI 心智模型。
*/
typedef enum {
  BootTimeTraceStageSec   = 0,  /* 第 1 棒 SEC */
  BootTimeTraceStagePrePi = 1,  /* PeilessSec 內偏 PEI 的工作 */
  BootTimeTraceStageDxe   = 2,  /* 第 3 棒 DXE */
  BootTimeTraceStageBds   = 3,  /* 第 4 棒 BDS */
  BootTimeTraceStageTsl   = 4,  /* 第 5 棒 TSL（載 OS loader／我們的 Export） */
  BootTimeTraceStageRt    = 5,  /* 第 6 棒 RT（進 OS 之後；本輪多半還是 PENDING） */
  BootTimeTraceStageAl    = 6,  /* 第 7 棒 AL（這條 Pi 路徑通常 N/A） */
  BootTimeTraceStageMax
} BOOT_TIME_TRACE_STAGE;

/*
  ----- 一筆打卡 -----
  Tick／FreqHz：硬體碼表讀數與頻率（同一把尺，才能比先後）。
  Data0／Data1：這步「讀到或交出」的數字，常見是位址、大小。
    例：FD base、FV base、Driver ImageBase、ImageSize。
  Event：短事件名（給 CSV 篩選，如 C_ENTRY、LOAD_DXE_CORE）。
  Note：人話備註（可能被截斷到 48 字元）。
*/
typedef struct {
  UINT16  Stage;
  UINT16  Reserved;
  UINT64  Tick;
  UINT64  FreqHz;
  UINT64  Data0;
  UINT64  Data1;
  CHAR8   Event[32];
  CHAR8   Note[BOOT_TIME_TRACE_NOTE_CHARS];
} BOOT_TIME_TRACE_RECORD;

/*
  ----- 一整本打卡簿 -----
  OriginTick：第一筆成功打卡的碼表（之後 elapsed 都相對它）。
  Flags bit0：OriginTick 是否已設定。
  Records[]：依時間順序追加；SEC 先寫，DXE／BDS／TSL 繼續寫同一本。
*/
typedef struct {
  UINT32                  Signature;
  UINT16                  Version;
  UINT16                  Count;
  UINT64                  OriginTick;
  UINT64                  FreqHz;
  UINT32                  Flags;
  UINT32                  Reserved;
  BOOT_TIME_TRACE_RECORD  Records[BOOT_TIME_TRACE_MAX_RECORDS];
} BOOT_TIME_TRACE_LOG;

/* 消費者核對結構大小（與 HOB_PUBLISH Data1／編譯期 sizeof 對照） */
#define BOOT_TIME_TRACE_LOG_BYTES  (sizeof (BOOT_TIME_TRACE_LOG))

/*
  HOB＝開機早期的「便條本」（Hand-Off Block）。
  SEC 還不能靠複雜檔案系統時，用 GUID 標籤把整本 LOG 塞進 HOB，
  交給下一棒 DXE 繼續往同一本簿寫。GUID 就像便條上的收件人姓名。
*/
#define BOOT_TIME_TRACE_HOB_GUID \
  { 0x5e3c1a90, 0x6b2d, 0x4f11, { 0x9c, 0x44, 0x7a, 0x1e, 0x2b, 0x8d, 0x40, 0x11 } }

extern EFI_GUID  gBootTimeTraceHobGuid;

#endif
