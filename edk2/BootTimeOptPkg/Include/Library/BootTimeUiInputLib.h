/** @file
  BootTimeUiInputLib — 選單共用輸入（鍵盤＋USB 滑鼠＋GOP 游標）。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_UI_INPUT_LIB_H_
#define BOOT_TIME_UI_INPUT_LIB_H_

#include <Uefi.h>

/**
  初始化／顯示 GOP 滑鼠游標（畫面正中央）。可重複呼叫。
**/
EFI_STATUS
EFIAPI
BootTimeUiInitMouseCursor (
  VOID
  );

/**
  隱藏游標並還原底下像素。
**/
VOID
EFIAPI
BootTimeUiHideMouseCursor (
  VOID
  );

/**
  等待鍵盤或滑鼠；移動會更新游標，左鍵/右鍵/滾輪合成按鍵。
**/
EFI_STATUS
EFIAPI
BootTimeUiWaitForKey (
  OUT EFI_INPUT_KEY  *Key
  );

/**
  清空鍵盤與滑鼠暫存狀態（不關游標）。
**/
VOID
EFIAPI
BootTimeUiFlushInput (
  VOID
  );

#endif
