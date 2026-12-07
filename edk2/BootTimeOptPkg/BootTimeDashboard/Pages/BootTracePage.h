/** @file
  BootTracePage.h ── Dashboard「Boot Trace」頁宣告。

  顯示本開機可觀測的 Trace 時間線、BootOrder／Device Path、
  映像基址與 GetMemoryMap 快照（截至 Dashboard 開啟）。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BD_BOOT_TRACE_PAGE_H_
#define BD_BOOT_TRACE_PAGE_H_

#include <Uefi.h>

EFI_STATUS
EFIAPI
BdBootTracePage (
  VOID
  );

#endif
