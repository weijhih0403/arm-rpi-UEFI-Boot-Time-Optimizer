/** @file
  EcStatusPage.h ── Dashboard「EC 狀態檢查」頁宣告。

  EC = Embedded Controller（嵌入式控制器）。
  本頁：探測 ACPI／ECDT 是否存在，並對照 x86 標準 EC 狀態位元教學。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BD_EC_STATUS_PAGE_H_
#define BD_EC_STATUS_PAGE_H_

#include <Uefi.h>

EFI_STATUS
EFIAPI
BdEcStatusPage (
  VOID
  );

#endif
