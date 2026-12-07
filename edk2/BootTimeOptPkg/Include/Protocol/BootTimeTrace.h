/** @file
  =====================================================================
  BootTimeTrace Protocol ── DXE 裡的「服務櫃檯」
  =====================================================================
  筆記對照：DXE 常把能力掛成 Protocol（別人用 GUID 來找服務）。
  三問：資源＝DXE 已建好的 Handle DB；做什麼＝GetLog 交出打卡簿；
        交給誰＝TSL 的 BootTimeTraceExport（寫 microSD）。

  TraceDxe 安裝這個 Protocol；
  Export 用 LocateProtocol 找到它，再 GetLog 寫 boot-trace.csv。

  為什麼不只用 HOB？
    Export 當 UEFI_APPLICATION 跑時，走 Protocol 最直覺；
    若找不到 Protocol，Export 仍會 fallback 呼叫 BootTimeTraceGetLog()。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_TRACE_PROTOCOL_H_
#define BOOT_TIME_TRACE_PROTOCOL_H_

#include <Guid/BootTimeTrace.h>

#define EFI_BOOT_TIME_TRACE_PROTOCOL_GUID \
  { 0x91c0e2aa, 0x44b7, 0x4a18, { 0x8f, 0x3d, 0x1c, 0x9e, 0x55, 0x70, 0x22, 0x6b } }

typedef struct _EFI_BOOT_TIME_TRACE_PROTOCOL EFI_BOOT_TIME_TRACE_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_TRACE_GET_LOG)(
  IN  EFI_BOOT_TIME_TRACE_PROTOCOL  *This,
  OUT BOOT_TIME_TRACE_LOG           **Log
  );

struct _EFI_BOOT_TIME_TRACE_PROTOCOL {
  UINT64                       Revision;
  EFI_BOOT_TIME_TRACE_GET_LOG  GetLog;   /* 回傳打卡簿指標 */
};

extern EFI_GUID  gEfiBootTimeTraceProtocolGuid;

#endif
