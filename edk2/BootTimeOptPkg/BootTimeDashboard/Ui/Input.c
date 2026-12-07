/** @file
  Input.c ── Dashboard 輸入轉呼叫 BootTimeUiInputLib（鍵盤＋USB 滑鼠）。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Input.h"

#include <Library/BootTimeUiInputLib.h>

EFI_STATUS
EFIAPI
BdWaitForKey (
  OUT EFI_INPUT_KEY  *Key
  )
{
  return BootTimeUiWaitForKey (Key);
}

VOID
EFIAPI
BdFlushKeys (
  VOID
  )
{
  BootTimeUiFlushInput ();
}
