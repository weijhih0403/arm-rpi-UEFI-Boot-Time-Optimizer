/** @file
  BootTimeUiInputLib — 鍵盤為主；滑鼠經 BootTimeMouseState（Cursor DXE 獨佔 GetState）。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeUiInputLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BootTimeMouseState.h>

#define BT_UI_Y_PIXEL_THRESH  24

STATIC INT32     mLastY         = -1;
STATIC BOOLEAN   mLeftWasDown   = FALSE;
STATIC BOOLEAN   mRightWasDown  = FALSE;
STATIC UINT32    mLastSeq       = 0;
STATIC EFI_EVENT mPollEvent     = NULL;

EFI_STATUS
EFIAPI
BootTimeUiInitMouseCursor (
  VOID
  )
{
  return EFI_SUCCESS;
}

VOID
EFIAPI
BootTimeUiHideMouseCursor (
  VOID
  )
{
}

STATIC
BOOLEAN
MouseStateToKey (
  IN  BOOT_TIME_MOUSE_STATE_PROTOCOL  *Mouse,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  Key->ScanCode    = SCAN_NULL;
  Key->UnicodeChar = CHAR_NULL;

  if ((Mouse == NULL) || !Mouse->Present) {
    return FALSE;
  }

  /* 同一 Seq 不重複處理（Cursor DXE 才會 bump Seq） */
  if (Mouse->Seq == mLastSeq) {
    mLeftWasDown  = Mouse->LeftDown;
    mRightWasDown = Mouse->RightDown;
    return FALSE;
  }

  mLastSeq = Mouse->Seq;

  if (Mouse->LeftDown && !mLeftWasDown) {
    mLeftWasDown  = TRUE;
    mRightWasDown = Mouse->RightDown;
    mLastY        = Mouse->CursorY;
    Key->UnicodeChar = CHAR_CARRIAGE_RETURN;
    return TRUE;
  }

  if (!Mouse->LeftDown) {
    mLeftWasDown = FALSE;
  }

  if (Mouse->RightDown && !mRightWasDown) {
    mRightWasDown = TRUE;
    mLeftWasDown  = Mouse->LeftDown;
    mLastY        = Mouse->CursorY;
    Key->ScanCode = SCAN_ESC;
    return TRUE;
  }

  if (!Mouse->RightDown) {
    mRightWasDown = FALSE;
  }

  if (mLastY >= 0) {
    if (Mouse->CursorY + BT_UI_Y_PIXEL_THRESH < mLastY) {
      Key->ScanCode = SCAN_UP;
      mLastY        = Mouse->CursorY;
      return TRUE;
    }

    if (Mouse->CursorY > mLastY + BT_UI_Y_PIXEL_THRESH) {
      Key->ScanCode = SCAN_DOWN;
      mLastY        = Mouse->CursorY;
      return TRUE;
    }
  }

  mLastY = Mouse->CursorY;
  return FALSE;
}

EFI_STATUS
EFIAPI
BootTimeUiWaitForKey (
  OUT EFI_INPUT_KEY  *Key
  )
{
  EFI_STATUS                       Status;
  UINTN                            Index;
  EFI_EVENT                        Events[2];
  UINTN                            EventCount;
  BOOT_TIME_MOUSE_STATE_PROTOCOL   *Mouse;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if ((gST == NULL) || (gBS == NULL)) {
    return EFI_UNSUPPORTED;
  }

  Key->ScanCode    = SCAN_NULL;
  Key->UnicodeChar = CHAR_NULL;

  if (mPollEvent == NULL) {
    Status = gBS->CreateEvent (EVT_TIMER, 0, NULL, NULL, &mPollEvent);
    if (EFI_ERROR (Status)) {
      mPollEvent = NULL;
    }
  }

  for ( ; ;) {
    /* 先看鍵盤（不阻塞） */
    if ((gST->ConIn != NULL) &&
        !EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, Key)))
    {
      return EFI_SUCCESS;
    }

    /* 再看 MouseState（Cursor DXE 已 GetState） */
    Mouse = NULL;
    if (!EFI_ERROR (gBS->LocateProtocol (
                           &gBootTimeMouseStateProtocolGuid,
                           NULL,
                           (VOID **)&Mouse
                           )) &&
        MouseStateToKey (Mouse, Key))
    {
      return EFI_SUCCESS;
    }

    EventCount = 0;
    if ((gST->ConIn != NULL) && (gST->ConIn->WaitForKey != NULL)) {
      Events[EventCount++] = gST->ConIn->WaitForKey;
    }

    if (mPollEvent != NULL) {
      gBS->SetTimer (mPollEvent, TimerRelative, 20 * 10000ULL);
      Events[EventCount++] = mPollEvent;
    }

    if (EventCount == 0) {
      gBS->Stall (20 * 1000);
      continue;
    }

    Status = gBS->WaitForEvent (EventCount, Events, &Index);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }
}

VOID
EFIAPI
BootTimeUiFlushInput (
  VOID
  )
{
  EFI_INPUT_KEY                     Key;
  BOOT_TIME_MOUSE_STATE_PROTOCOL    *Mouse;

  if ((gST != NULL) && (gST->ConIn != NULL)) {
    while (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
    }
  }

  mLastY        = -1;
  mLeftWasDown  = FALSE;
  mRightWasDown = FALSE;

  if ((gBS != NULL) &&
      !EFI_ERROR (gBS->LocateProtocol (
                         &gBootTimeMouseStateProtocolGuid,
                         NULL,
                         (VOID **)&Mouse
                         )) &&
      (Mouse != NULL))
  {
    mLastSeq      = Mouse->Seq;
    mLeftWasDown  = Mouse->LeftDown;
    mRightWasDown = Mouse->RightDown;
    mLastY        = Mouse->CursorY;
  } else {
    mLastSeq = 0;
  }
}
