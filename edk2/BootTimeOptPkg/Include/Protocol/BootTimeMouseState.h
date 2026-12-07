/** @file
  BootTimeMouseState — 由 BootTimeMouseCursorDxe 獨佔 AbsolutePointer GetState，
  再把座標／按鍵狀態公開給 UI 選單（避免兩邊搶 GetState）。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_MOUSE_STATE_H_
#define BOOT_TIME_MOUSE_STATE_H_

#include <Uefi.h>

#define BOOT_TIME_MOUSE_STATE_PROTOCOL_GUID \
  { 0xb1c2d3e4, 0xf5a6, 0x4789, { 0x9a, 0x0b, 0x1c, 0x2d, 0x3e, 0x4f, 0x50, 0x61 } }

typedef struct _BOOT_TIME_MOUSE_STATE_PROTOCOL BOOT_TIME_MOUSE_STATE_PROTOCOL;

struct _BOOT_TIME_MOUSE_STATE_PROTOCOL {
  INT32    CursorX;
  INT32    CursorY;
  UINT32   ScreenW;
  UINT32   ScreenH;
  BOOLEAN  LeftDown;
  BOOLEAN  RightDown;
  UINT32   Seq;         // 每次 Absolute GetState 成功 +1
  BOOLEAN  Present;     // 目前是否有 AbsolutePointer
};

extern EFI_GUID  gBootTimeMouseStateProtocolGuid;

#endif
