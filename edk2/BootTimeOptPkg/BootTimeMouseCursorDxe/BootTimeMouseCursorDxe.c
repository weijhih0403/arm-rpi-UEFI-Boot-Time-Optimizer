/** @file
  系統級 GOP 軟游標：獨佔 AbsolutePointer GetState，畫游標並公開 MouseState。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/BootTimeMouseState.h>
#include <Protocol/GraphicsOutput.h>

#define CURSOR_W         12
#define CURSOR_H         18
#define CURSOR_TIMER_MS  16
#define CURSOR_PIXELS    (CURSOR_W * CURSOR_H)

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL     *mGop        = NULL;
STATIC EFI_EVENT                         mTimerEvent  = NULL;
STATIC EFI_HANDLE                        mProtoHandle = NULL;
STATIC BOOT_TIME_MOUSE_STATE_PROTOCOL    mMouseState;
STATIC INT32                             mCursorX     = 40;
STATIC INT32                             mCursorY     = 40;
STATIC INT32                             mSavedX      = -1;
STATIC INT32                             mSavedY      = -1;
STATIC BOOLEAN                           mHaveSave    = FALSE;
STATIC UINTN                             mForceTick   = 0;
STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL     mSaveBuf[CURSOR_PIXELS];
STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL     mDrawBuf[CURSOR_PIXELS];

STATIC CONST UINT8 mCursorMask[CURSOR_H][CURSOR_W] = {
  {1,0,0,0,0,0,0,0,0,0,0,0},
  {1,1,0,0,0,0,0,0,0,0,0,0},
  {1,2,1,0,0,0,0,0,0,0,0,0},
  {1,2,2,1,0,0,0,0,0,0,0,0},
  {1,2,2,2,1,0,0,0,0,0,0,0},
  {1,2,2,2,2,1,0,0,0,0,0,0},
  {1,2,2,2,2,2,1,0,0,0,0,0},
  {1,2,2,2,2,2,2,1,0,0,0,0},
  {1,2,2,2,2,2,2,2,1,0,0,0},
  {1,2,2,2,2,2,2,2,2,1,0,0},
  {1,2,2,2,2,2,1,1,1,1,0,0},
  {1,2,2,1,2,2,1,0,0,0,0,0},
  {1,2,1,0,1,2,2,1,0,0,0,0},
  {1,1,0,0,1,2,2,1,0,0,0,0},
  {1,0,0,0,0,1,2,2,1,0,0,0},
  {0,0,0,0,0,1,2,2,1,0,0,0},
  {0,0,0,0,0,0,1,1,0,0,0,0},
  {0,0,0,0,0,0,0,0,0,0,0,0},
};

STATIC
VOID
RestoreCursorBackground (
  VOID
  )
{
  if (!mHaveSave || (mGop == NULL)) {
    return;
  }

  mGop->Blt (
          mGop,
          mSaveBuf,
          EfiBltBufferToVideo,
          0,
          0,
          (UINTN)mSavedX,
          (UINTN)mSavedY,
          CURSOR_W,
          CURSOR_H,
          0
          );
  mHaveSave = FALSE;
}

STATIC
VOID
DrawCursorAt (
  IN INT32  X,
  IN INT32  Y
  )
{
  UINT32                         MaxX;
  UINT32                         MaxY;
  UINTN                          Index;
  INT32                          Row;
  INT32                          Col;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  White;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Black;

  if (mGop == NULL) {
    return;
  }

  MaxX = mGop->Mode->Info->HorizontalResolution;
  MaxY = mGop->Mode->Info->VerticalResolution;
  if ((MaxX <= CURSOR_W) || (MaxY <= CURSOR_H)) {
    return;
  }

  if (X < 0) {
    X = 0;
  }

  if (Y < 0) {
    Y = 0;
  }

  if ((UINT32)X > MaxX - CURSOR_W) {
    X = (INT32)(MaxX - CURSOR_W);
  }

  if ((UINT32)Y > MaxY - CURSOR_H) {
    Y = (INT32)(MaxY - CURSOR_H);
  }

  RestoreCursorBackground ();

  mGop->Blt (
          mGop,
          mSaveBuf,
          EfiBltVideoToBltBuffer,
          (UINTN)X,
          (UINTN)Y,
          0,
          0,
          CURSOR_W,
          CURSOR_H,
          0
          );
  mSavedX   = X;
  mSavedY   = Y;
  mHaveSave = TRUE;

  CopyMem (mDrawBuf, mSaveBuf, sizeof (mDrawBuf));
  ZeroMem (&White, sizeof (White));
  White.Red   = 0xFF;
  White.Green = 0xFF;
  White.Blue  = 0xFF;
  ZeroMem (&Black, sizeof (Black));

  for (Row = 0; Row < CURSOR_H; Row++) {
    for (Col = 0; Col < CURSOR_W; Col++) {
      Index = (UINTN)Row * CURSOR_W + (UINTN)Col;
      if (mCursorMask[Row][Col] == 1) {
        mDrawBuf[Index] = White;
      } else if (mCursorMask[Row][Col] == 2) {
        mDrawBuf[Index] = Black;
      }
    }
  }

  mGop->Blt (
          mGop,
          mDrawBuf,
          EfiBltBufferToVideo,
          0,
          0,
          (UINTN)X,
          (UINTN)Y,
          CURSOR_W,
          CURSOR_H,
          0
          );

  mCursorX = X;
  mCursorY = Y;
}

STATIC
VOID
PublishMouseState (
  IN BOOLEAN  LeftDown,
  IN BOOLEAN  RightDown,
  IN BOOLEAN  Present,
  IN BOOLEAN  Bumped
  )
{
  mMouseState.CursorX   = mCursorX;
  mMouseState.CursorY   = mCursorY;
  mMouseState.LeftDown  = LeftDown;
  mMouseState.RightDown = RightDown;
  mMouseState.Present   = Present;
  if (mGop != NULL) {
    mMouseState.ScreenW = mGop->Mode->Info->HorizontalResolution;
    mMouseState.ScreenH = mGop->Mode->Info->VerticalResolution;
  }

  if (Bumped) {
    mMouseState.Seq++;
  }
}

STATIC
VOID
PollAbsolutePointer (
  OUT INT32    *X,
  OUT INT32    *Y,
  OUT BOOLEAN  *LeftDown,
  OUT BOOLEAN  *RightDown,
  OUT BOOLEAN  *Moved,
  OUT BOOLEAN  *Present
  )
{
  EFI_STATUS                     Status;
  EFI_HANDLE                     *Handles;
  UINTN                          HandleCount;
  UINTN                          Index;
  EFI_ABSOLUTE_POINTER_PROTOCOL  *Abs;
  EFI_ABSOLUTE_POINTER_STATE     State;
  UINT64                         RangeX;
  UINT64                         RangeY;
  UINT32                         ResX;
  UINT32                         ResY;

  *LeftDown  = FALSE;
  *RightDown = FALSE;
  *Moved     = FALSE;
  *Present   = FALSE;
  *X         = mCursorX;
  *Y         = mCursorY;

  if (mGop == NULL) {
    return;
  }

  Handles     = NULL;
  HandleCount = 0;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiAbsolutePointerProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (EFI_ERROR (Status) || (HandleCount == 0)) {
    return;
  }

  *Present = TRUE;
  ResX     = mGop->Mode->Info->HorizontalResolution;
  ResY     = mGop->Mode->Info->VerticalResolution;

  for (Index = 0; Index < HandleCount; Index++) {
    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiAbsolutePointerProtocolGuid,
                    (VOID **)&Abs
                    );
    if (EFI_ERROR (Status) || (Abs == NULL) || (Abs->Mode == NULL)) {
      continue;
    }

    Status = Abs->GetState (Abs, &State);
    if (Status == EFI_NOT_READY) {
      continue;
    }

    if (EFI_ERROR (Status)) {
      continue;
    }

    RangeX = Abs->Mode->AbsoluteMaxX - Abs->Mode->AbsoluteMinX;
    RangeY = Abs->Mode->AbsoluteMaxY - Abs->Mode->AbsoluteMinY;
    if ((RangeX == 0) || (RangeY == 0)) {
      continue;
    }

    *X = (INT32)(((State.CurrentX - Abs->Mode->AbsoluteMinX) * (ResX - 1)) / RangeX);
    *Y = (INT32)(((State.CurrentY - Abs->Mode->AbsoluteMinY) * (ResY - 1)) / RangeY);
    *Moved = TRUE;

    if ((State.ActiveButtons & EFI_ABSP_TouchActive) != 0) {
      *LeftDown = TRUE;
    }

    if ((State.ActiveButtons & EFI_ABS_AltActive) != 0) {
      *RightDown = TRUE;
    }

    break;
  }

  if (Handles != NULL) {
    FreePool (Handles);
  }
}

STATIC
VOID
EFIAPI
CursorTimerCallback (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  INT32    X;
  INT32    Y;
  BOOLEAN  LeftDown;
  BOOLEAN  RightDown;
  BOOLEAN  Moved;
  BOOLEAN  Present;

  (VOID)Event;
  (VOID)Context;

  if (mGop == NULL) {
    gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&mGop);
    if (mGop == NULL) {
      return;
    }
  }

  PollAbsolutePointer (&X, &Y, &LeftDown, &RightDown, &Moved, &Present);
  PublishMouseState (LeftDown, RightDown, Present, Moved);

  mForceTick++;
  if (Moved || !mHaveSave || (mForceTick >= 15)) {
    mForceTick = 0;
    DrawCursorAt (Moved ? X : mCursorX, Moved ? Y : mCursorY);
    PublishMouseState (LeftDown, RightDown, Present, FALSE);
  }
}

EFI_STATUS
EFIAPI
BootTimeMouseCursorDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  (VOID)SystemTable;

  ZeroMem (&mMouseState, sizeof (mMouseState));
  mMouseState.CursorX = mCursorX;
  mMouseState.CursorY = mCursorY;

  gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&mGop);

  mProtoHandle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &mProtoHandle,
                  &gBootTimeMouseStateProtocolGuid,
                  &mMouseState,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "BootTimeMouseCursor: InstallProtocol %r\n", Status));
    return Status;
  }

  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  CursorTimerCallback,
                  NULL,
                  &mTimerEvent
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->SetTimer (
                  mTimerEvent,
                  TimerPeriodic,
                  (UINT64)CURSOR_TIMER_MS * 10000ULL
                  );
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (mTimerEvent);
    return Status;
  }

  if (mGop != NULL) {
    DrawCursorAt (mCursorX, mCursorY);
  }

  (VOID)ImageHandle;
  DEBUG ((DEBUG_INFO, "BootTimeMouseCursorDxe: soft cursor + MouseState ready\n"));
  return EFI_SUCCESS;
}
