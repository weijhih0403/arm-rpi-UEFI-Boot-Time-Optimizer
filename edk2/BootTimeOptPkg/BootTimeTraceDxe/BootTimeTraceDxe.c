/** @file
  DXE/BDS/TSL boot-path tracer. Writes records into the SEC HOB log.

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

STATIC EFI_EVENT                        mEndOfDxeEvent;
STATIC EFI_EVENT                        mReadyToBootEvent;
STATIC EFI_EVENT                        mExitBootServicesEvent;
STATIC EFI_EVENT                        mLoadedImageEvent;
STATIC EFI_HANDLE                       mImageHandle;
STATIC EFI_BOOT_TIME_TRACE_PROTOCOL     mTraceProtocol;
STATIC EFI_HANDLE                       mProtocolHandle;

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

STATIC
VOID
EFIAPI
OnExitBootServicesNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  /* Spec: only minimal sampling in EBS callback — use preallocated log. */
  BootTimeTraceRecord (
    BootTimeTraceStageTsl,
    "EBS_CALLBACK",
    0,
    0,
    "ExitBootServices notify ran (callback); SD write no longer safe"
    );
}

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
    BootTimeTraceRecord (
      BootTimeTraceStageDxe,
      "DRIVER_LOAD",
      (UINT64)(UINTN)Loaded->ImageBase,
      (UINT64)Loaded->ImageSize,
      Note
      );
  }

  mSeen = HandleCount;
  FreePool (Handles);
}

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

  Self = NULL;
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
    OnLoadedImageNotify (mLoadedImageEvent, NULL);
  }

  /* Placeholder rows for stages not observable on this boot path yet. */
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
