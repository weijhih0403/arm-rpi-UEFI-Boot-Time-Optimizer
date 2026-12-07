/** @file
  =====================================================================
  BootTimeTraceDxe.c ── 第 3／4／5 棒的「駐場觀察員」（DXE 驅動）
  =====================================================================
  對照筆記七棒：
    DXE＝載入一堆驅動、裝 Protocol、訂閱事件。
    本檔自己就是一顆 DXE_DRIVER：被 DXE Core 載入後，EntryPoint 跑一次，
    之後靠「事件回呼」在 EndOfDxe／ReadyToBoot／EBS／新 LoadedImage 時蓋章。

  寫程式邏輯（為什麼這樣寫）：
    1) 進入點先打 TRACE_DXE_ENTRY，證明「觀察員已上班」。
    2) InstallProtocol：開一間櫃檯，讓 TSL 的 Export 用 GUID 找到打卡簿。
    3) CreateEventEx：只「訂閱」，不會立刻執行；等 PlatformBm／系統發訊號。
    4) RegisterProtocolNotify(LoadedImage)：每多載一個映像就記 ImageBase／Size。
    5) 特別分開打 EOD_SIGNAL（在 PlatformBm）與 EOD_NOTIFY（在這裡），
       對應筆記「誰發出事件」vs「誰收到事件」。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Guid/EventGroup.h>
#include <Guid/GlobalVariable.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeTraceLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BootTimeTrace.h>
#include <Protocol/LoadedImage.h>

STATIC EFI_EVENT                     mEndOfDxeEvent;
STATIC EFI_EVENT                     mReadyToBootEvent;
STATIC EFI_EVENT                     mExitBootServicesEvent;
STATIC EFI_EVENT                     mLoadedImageEvent;
STATIC EFI_HANDLE                    mImageHandle;
STATIC EFI_BOOT_TIME_TRACE_PROTOCOL  mTraceProtocol;
STATIC EFI_HANDLE                    mProtocolHandle;

/* Protocol 櫃檯：Export 來領打卡簿時走這裡。 */
STATIC
EFI_STATUS
EFIAPI
TraceProtocolGetLog (
  IN  EFI_BOOT_TIME_TRACE_PROTOCOL  *This,
  OUT BOOT_TIME_TRACE_LOG           **Log
  )
{
  if ((This == NULL) || (Log == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  *Log = BootTimeTraceGetLog ();
  return (*Log != NULL) ? EFI_SUCCESS : EFI_NOT_FOUND;
}

/**
  EndOfDxe 鈴響：PlatformBm 已經 EfiEventGroupSignal 之後，輪到訂閱者。
  打兩筆：一筆站在 DXE 驅動視角，一筆標 BDS 階段「Driver 已看到」。
**/
STATIC
VOID
EFIAPI
OnEndOfDxeNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  BootTimeTraceRecord (
    BootTimeTraceStageDxe,
    "EOD_NOTIFY",
    0,
    0,
    "Driver received EndOfDxe (after PlatformBm signal)"
    );
  BootTimeTraceRecord (
    BootTimeTraceStageBds,
    "EOD_DRIVER_SEEN",
    0,
    0,
    "BDS stage: EndOfDxe callback in TraceDxe"
    );
}

/**
  ReadyToBoot：BDS 選好 Boot####，即將進入 TSL（載入 OS loader／我們的 App）。
  BootCurrent＝這次要用哪個開機選項編號（像 Boot0001）。
**/
STATIC
VOID
EFIAPI
OnReadyToBootNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;
  UINT16      BootCurrent;
  UINTN       Size;
  UINT32      Attr;

  Size   = sizeof (BootCurrent);
  Status = gRT->GetVariable (
                  L"BootCurrent",
                  &gEfiGlobalVariableGuid,
                  &Attr,
                  &Size,
                  &BootCurrent
                  );
  BootTimeTraceRecord (
    BootTimeTraceStageBds,
    "READY_TO_BOOT",
    EFI_ERROR (Status) ? 0xFFFF : BootCurrent,
    0,
    "ReadyToBoot signal; Data0=BootCurrent"
    );
  BootTimeTraceRecord (
    BootTimeTraceStageTsl,
    "TSL_ENTER",
    EFI_ERROR (Status) ? 0xFFFF : BootCurrent,
    0,
    "Transient System Load about to start Boot####/App"
    );
}

/**
  ExitBootServices 回呼：規格上這裡只能做「預先準備好的最小動作」。
  我們只往已配置的打卡簿蓋一章，不再開檔寫 SD（那時檔案服務已不可靠）。
  這是「EBS 回呼已執行」；「EBS API 成功返回」要看呼叫端（如 Dump）。
**/
STATIC
VOID
EFIAPI
OnExitBootServicesNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  BootTimeTraceRecord (
    BootTimeTraceStageTsl,
    "EBS_CALLBACK",
    0,
    0,
    "ExitBootServices notify ran (callback); SD write no longer safe"
    );
}

/** 把 LoadedImage 的路徑轉成短 ASCII，塞進 note（給人看）。 */
STATIC
VOID
DescribeImage (
  IN  EFI_LOADED_IMAGE_PROTOCOL  *Loaded,
  OUT CHAR8                      *Note,
  IN  UINTN                      NoteSize
  )
{
  CHAR16  *Path;

  Path = NULL;
  if ((Loaded != NULL) && (Loaded->FilePath != NULL)) {
    Path = ConvertDevicePathToText (Loaded->FilePath, FALSE, FALSE);
  }

  if (Path != NULL) {
    UnicodeStrToAsciiStrS (Path, Note, NoteSize);
    FreePool (Path);
  } else {
    AsciiSPrint (Note, NoteSize, "LoadedImage");
  }
}

/**
  有新映像掛上 LoadedImage Protocol → 記 ImageBase／ImageSize。
  mSeen：只處理「上次之後新出現」的 handle，避免整表重打。
  Data0＝映像在記憶體的起始；Data1＝大小；Note＝路徑或 FvFile(GUID)。
**/
STATIC
VOID
EFIAPI
OnLoadedImageNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                 Status;
  EFI_HANDLE                 *Handles;
  UINTN                      HandleCount;
  UINTN                      Index;
  EFI_LOADED_IMAGE_PROTOCOL  *Loaded;
  CHAR8                      Note[BOOT_TIME_TRACE_NOTE_CHARS];
  STATIC UINTN               mSeen;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiLoadedImageProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (EFI_ERROR (Status)) {
    return;
  }

  for (Index = mSeen; Index < HandleCount; Index++) {
    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiLoadedImageProtocolGuid,
                    (VOID **)&Loaded
                    );
    if (EFI_ERROR (Status) || (Loaded == NULL)) {
      continue;
    }

    DescribeImage (Loaded, Note, sizeof (Note));
    /*
      FvFile(...)＝FV 內 DXE Driver；其餘多半是檔案系統上的 .efi（Home／Dashboard／OS loader）。
      後者標 APP_LOAD，避免 Boot Trace 主時間線被 Driver 列表淹沒時仍能區分。
    */
    if ((Note[0] == 'F') && (Note[1] == 'v') && (Note[2] == 'F')) {
      BootTimeTraceRecord (
        BootTimeTraceStageDxe,
        "DRIVER_LOAD",
        (UINT64)(UINTN)Loaded->ImageBase,
        (UINT64)Loaded->ImageSize,
        Note
        );
    } else {
      BootTimeTraceRecord (
        BootTimeTraceStageTsl,
        "APP_LOAD",
        (UINT64)(UINTN)Loaded->ImageBase,
        (UINT64)Loaded->ImageSize,
        Note
        );
    }
  }

  mSeen = HandleCount;
  FreePool (Handles);
}

/**
  本驅動的 main（.inf ENTRY_POINT）。
  流程：打卡上班 → 讀自己 ImageBase → 開 Protocol 櫃檯 → 訂三個階段鈴
       → 訂 LoadedImage 通知並立刻掃一輪已載入的 → 標 RT／AL 狀態列。
**/
EFI_STATUS
EFIAPI
BootTimeTraceDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                 Status;
  EFI_LOADED_IMAGE_PROTOCOL  *Self;
  VOID                       *Registration;

  mImageHandle = ImageHandle;

  BootTimeTraceRecord (
    BootTimeTraceStageDxe,
    "TRACE_DXE_ENTRY",
    (UINT64)(UINTN)ImageHandle,
    0,
    "BootTimeTraceDxe entry (after DXE Core dispatch)"
    );

  Self   = NULL;
  Status = gBS->HandleProtocol (
                  ImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **)&Self
                  );
  if (!EFI_ERROR (Status) && (Self != NULL)) {
    BootTimeTraceRecord (
      BootTimeTraceStageDxe,
      "TRACE_IMAGE",
      (UINT64)(UINTN)Self->ImageBase,
      (UINT64)Self->ImageSize,
      "BootTimeTraceDxe ImageBase/Size"
      );
  }

  ZeroMem (&mTraceProtocol, sizeof (mTraceProtocol));
  mTraceProtocol.Revision = 1;
  mTraceProtocol.GetLog   = TraceProtocolGetLog;
  mProtocolHandle         = ImageHandle;
  Status = gBS->InstallProtocolInterface (
                  &mProtocolHandle,
                  &gEfiBootTimeTraceProtocolGuid,
                  EFI_NATIVE_INTERFACE,
                  &mTraceProtocol
                  );
  if (!EFI_ERROR (Status)) {
    BootTimeTraceRecord (
      BootTimeTraceStageDxe,
      "PROTOCOL_INSTALL",
      (UINT64)(UINTN)&gEfiBootTimeTraceProtocolGuid,
      0,
      "BootTimeTrace protocol installed"
      );
  }

  /* 訂 EndOfDxe：鈴在 PlatformBm Signal 時才響。 */
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  OnEndOfDxeNotify,
                  NULL,
                  &gEfiEndOfDxeEventGroupGuid,
                  &mEndOfDxeEvent
                  );
  if (!EFI_ERROR (Status)) {
    BootTimeTraceRecord (
      BootTimeTraceStageDxe,
      "REG_EOD",
      0,
      0,
      "registered EndOfDxe notify"
      );
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  OnReadyToBootNotify,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &mReadyToBootEvent
                  );

  /* EBS 用較高 TPL_NOTIFY：回呼要短、只動預先準備好的記憶體。 */
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  OnExitBootServicesNotify,
                  NULL,
                  &gEfiEventExitBootServicesGuid,
                  &mExitBootServicesEvent
                  );

  Status = gBS->CreateEvent (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  OnLoadedImageNotify,
                  NULL,
                  &mLoadedImageEvent
                  );
  if (!EFI_ERROR (Status)) {
    Status = gBS->RegisterProtocolNotify (
                    &gEfiLoadedImageProtocolGuid,
                    mLoadedImageEvent,
                    &Registration
                    );
    /* 立刻掃一次：我們自己與先前已載入的驅動也要入簿。 */
    OnLoadedImageNotify (mLoadedImageEvent, NULL);
  }

  /*
    RT／AL：這輪 Export 路徑進不了 Linux，也沒有 After Life 復原實驗。
    仍寫兩列，避免你以為「漏打卡」——明確標 N/A／PENDING。
  */
  BootTimeTraceRecord (
    BootTimeTraceStageRt,
    "RT_PENDING",
    0,
    0,
    "N/A this boot: need Linux+efivarfs round"
    );
  BootTimeTraceRecord (
    BootTimeTraceStageAl,
    "AL_NA",
    0,
    0,
    "N/A: RPi4 path has no AfterLife recovery event"
    );

  return EFI_SUCCESS;
}
