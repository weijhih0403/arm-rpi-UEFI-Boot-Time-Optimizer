/** @file
  SevenStagePage.h ── Dashboard「七階段過程」教學頁宣告。

  對照筆記：SEC→PEI→DXE→BDS→TSL→RT→AL。
  本頁用文字證明各棒必做／交棒，並掛上本機 Trace 實測。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BD_SEVEN_STAGE_PAGE_H_
#define BD_SEVEN_STAGE_PAGE_H_

#include <Uefi.h>

EFI_STATUS
EFIAPI
BdSevenStagePage (
  VOID
  );

#endif
