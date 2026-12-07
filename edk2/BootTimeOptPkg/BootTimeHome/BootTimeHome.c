/** @file
  BootTimeHome ── 開機後第一個可操作介面（TSL 首頁選單）。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeBdsProbeLib.h>
#include <Library/BootTimeTraceLib.h>
#include <Library/BootTimeUiInputLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>

#define HOME_MAX_ITEM  6

STATIC
EFI_STATUS
FindBootVolumeHandle (
  OUT EFI_HANDLE  *VolHandle
  )
{
  EFI_STATUS                       Status;
  EFI_HANDLE                       *Handles;
  UINTN                            HandleCount;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Vol;
  EFI_FILE_PROTOCOL                *Probe;

  *VolHandle = NULL;
  Status     = gBS->LocateHandleBuffer (
                     ByProtocol,
                     &gEfiSimpleFileSystemProtocolGuid,
                     NULL,
                     &HandleCount,
                     &Handles
                     );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiSimpleFileSystemProtocolGuid,
                    (VOID **)&Fs
                    );
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = Fs->OpenVolume (Fs, &Vol);
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = Vol->Open (Vol, &Probe, L"RPI_EFI.fd", EFI_FILE_MODE_READ, 0);
    if (!EFI_ERROR (Status)) {
      Probe->Close (Probe);
      Vol->Close (Vol);
      *VolHandle = Handles[Index];
      FreePool (Handles);
      return EFI_SUCCESS;
    }

    Vol->Close (Vol);
  }

  if (HandleCount > 0) {
    *VolHandle = Handles[0];
    FreePool (Handles);
    return EFI_SUCCESS;
  }

  FreePool (Handles);
  return EFI_NOT_FOUND;
}

/**
  只在檔案存在並 LoadImage 成功時回 TRUE（StartImage 後不論成敗）。
**/
STATIC
BOOLEAN
TryLaunchPaths (
  IN EFI_HANDLE  ParentImage,
  IN EFI_HANDLE  VolHandle,
  IN CHAR16      **Paths
  )
{
  UINTN                     Index;
  EFI_STATUS                Status;
  EFI_DEVICE_PATH_PROTOCOL  *DevicePath;
  EFI_HANDLE                NewImage;
  UINTN                     ExitDataSize;
  CHAR16                    *ExitData;

  for (Index = 0; Paths[Index] != NULL; Index++) {
    CHAR8                     Note[BOOT_TIME_TRACE_NOTE_CHARS];
    EFI_LOADED_IMAGE_PROTOCOL *Loaded;

    UnicodeStrToAsciiStrS (Paths[Index], Note, sizeof (Note));
    BootTimeTraceRecord (
      BootTimeTraceStageTsl,
      "APP_LOAD_TRY",
      0,
      0,
      Note
      );

    DevicePath = FileDevicePath (VolHandle, Paths[Index]);
    if (DevicePath == NULL) {
      continue;
    }

    NewImage = NULL;
    Status   = gBS->LoadImage (FALSE, ParentImage, DevicePath, NULL, 0, &NewImage);
    FreePool (DevicePath);
    if (EFI_ERROR (Status)) {
      BootTimeTraceRecord (
        BootTimeTraceStageTsl,
        "APP_LOAD_FAIL",
        (UINT64)(UINTN)Status,
        0,
        Note
        );
      Print (L"  skip %s (%r)\n", Paths[Index], Status);
      continue;
    }

    Loaded = NULL;
    if (!EFI_ERROR (
          gBS->HandleProtocol (
                 NewImage,
                 &gEfiLoadedImageProtocolGuid,
                 (VOID **)&Loaded
                 )
          ) &&
        (Loaded != NULL))
    {
      BootTimeTraceRecord (
        BootTimeTraceStageTsl,
        "APP_LOAD_OK",
        (UINT64)(UINTN)Loaded->ImageBase,
        (UINT64)Loaded->ImageSize,
        Note
        );
    } else {
      BootTimeTraceRecord (
        BootTimeTraceStageTsl,
        "APP_LOAD_OK",
        0,
        0,
        Note
        );
    }

    Print (L"\n>>> START %s\n", Paths[Index]);
    Print (L"    (GRUB/Linux 起來後不會自動回 Home；重開機才回選單)\n\n");
    gBS->Stall (500 * 1000);

    BootTimeTraceRecord (
      BootTimeTraceStageTsl,
      "APP_START",
      0,
      0,
      Note
      );

    ExitDataSize = 0;
    ExitData     = NULL;
    Status       = gBS->StartImage (NewImage, &ExitDataSize, &ExitData);
    if (ExitData != NULL) {
      FreePool (ExitData);
    }

    BootTimeTraceRecord (
      BootTimeTraceStageTsl,
      "APP_START_RET",
      (UINT64)(UINTN)Status,
      0,
      Note
      );

    Print (L"\n<<< %s returned (%r)\n", Paths[Index], Status);
    return TRUE;
  }

  return FALSE;
}

/**
  開啟 FAT 根目錄（有 RPI_EFI.fd 的那一卷）。
**/
STATIC
EFI_STATUS
OpenBootVolume (
  IN  EFI_HANDLE         VolHandle,
  OUT EFI_FILE_PROTOCOL  **Root
  )
{
  EFI_STATUS                       Status;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;

  *Root  = NULL;
  Status = gBS->HandleProtocol (
                  VolHandle,
                  &gEfiSimpleFileSystemProtocolGuid,
                  (VOID **)&Fs
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return Fs->OpenVolume (Fs, Root);
}

/**
  複製 FAT 上的檔案（覆寫 Dest；不用 Delete，避免部分 SD 驅動卡死）。
**/
STATIC
EFI_STATUS
CopyFatFile (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CHAR16             *SrcName,
  IN CHAR16             *DstName
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Src;
  EFI_FILE_PROTOCOL  *Dst;
  UINT8              *Buf;
  UINTN              BufSize;
  UINTN              ReadSize;
  UINTN              WriteSize;
  EFI_FILE_INFO      *Info;
  UINTN              InfoSize;
  UINT64             Pos;

  Src  = NULL;
  Dst  = NULL;
  Buf  = NULL;
  Info = NULL;

  Status = Root->Open (Root, &Src, SrcName, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  InfoSize = SIZE_OF_EFI_FILE_INFO + 512;
  Info     = AllocateZeroPool (InfoSize);
  if (Info == NULL) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Done;
  }

  Status = Src->GetInfo (Src, &gEfiFileInfoGuid, &InfoSize, Info);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  BufSize = (UINTN)Info->FileSize;
  Buf     = AllocatePool (BufSize + 1);
  if (Buf == NULL) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Done;
  }

  ReadSize = BufSize;
  Status   = Src->Read (Src, &ReadSize, Buf);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  Status = Root->Open (
                   Root,
                   &Dst,
                   DstName,
                   EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE,
                   0
                   );
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  /* 截斷到 0 再寫，避開 Delete() 在部分 FAT 驅動上卡住 */
  InfoSize = SIZE_OF_EFI_FILE_INFO + 512;
  ZeroMem (Info, InfoSize);
  Status = Dst->GetInfo (Dst, &gEfiFileInfoGuid, &InfoSize, Info);
  if (!EFI_ERROR (Status)) {
    Info->FileSize     = 0;
    Info->PhysicalSize = 0;
    Status             = Dst->SetInfo (Dst, &gEfiFileInfoGuid, InfoSize, Info);
    if (EFI_ERROR (Status)) {
      /* SetInfo 失敗仍嘗試覆寫開頭 */
      Print (L"  (truncate %s: %r, overwrite anyway)\n", DstName, Status);
    }
  }

  Pos = 0;
  Status = Dst->SetPosition (Dst, Pos);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  WriteSize = ReadSize;
  Status    = Dst->Write (Dst, &WriteSize, Buf);
  if (!EFI_ERROR (Status)) {
    Dst->Flush (Dst);
  }

Done:
  if (Info != NULL) {
    FreePool (Info);
  }

  if (Buf != NULL) {
    FreePool (Buf);
  }

  if (Src != NULL) {
    Src->Close (Src);
  }

  if (Dst != NULL) {
    Dst->Close (Dst);
  }

  return Status;
}

/**
  繼續開機：切換成 Ubuntu 原生 config 並重開（Desktop 走 kernel=vmlinuz，不碰 boot.scr）。
**/
STATIC
VOID
LaunchContinueOs (
  IN EFI_HANDLE  ParentImage,
  IN EFI_HANDLE  VolHandle
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Root;

  (VOID)ParentImage;

  Print (L"\n>>> [1] Enter Ubuntu (native boot)\n");
  Print (L"    1) open volume\n");
  Print (L"    2) write config-ubuntu.txt -> config.txt\n");
  Print (L"    3) reset / power-cycle\n");
  Print (L"    (之後要回 Home：把 config-uefi.txt 覆寫成 config.txt)\n\n");

  Status = OpenBootVolume (VolHandle, &Root);
  if (EFI_ERROR (Status)) {
    Print (L"OpenVolume failed: %r\n", Status);
    gBS->Stall (3 * 1000 * 1000);
    return;
  }

  Print (L"  writing config.txt ...\n");
  Status = CopyFatFile (Root, L"config-ubuntu.txt", L"config.txt");
  if (EFI_ERROR (Status)) {
    Print (L"ERROR: cannot write config.txt (%r)\n", Status);
    Root->Close (Root);
    gBS->Stall (4 * 1000 * 1000);
    return;
  }

  /* 再 flush 根目錄；失敗不中止 */
  Root->Flush (Root);
  Root->Close (Root);

  Print (L"  config.txt OK.\n");
  Print (L"  Calling ResetSystem...\n");
  Print (L"  若畫面停住：請直接斷電再插電，就會進 Ubuntu Desktop。\n");
  gBS->Stall (1500 * 1000);

  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);

  /* ResetSystem 若回來／失敗，改提示手動斷電（不要默默死循環無說明） */
  Print (L"\nResetSystem returned — POWER OFF / ON now to enter Ubuntu.\n");
  CpuDeadLoop ();
}

STATIC
VOID
LaunchBiosSetup (
  VOID
  )
{
  EFI_STATUS                    Status;
  EFI_BOOT_MANAGER_LOAD_OPTION  BootManagerMenu;

  Print (L"\n>>> BIOS Setup (UiApp). Exit/Esc returns here.\n\n");

  Status = EfiBootManagerGetBootManagerMenu (&BootManagerMenu);
  if (EFI_ERROR (Status)) {
    Print (L"BootManagerMenu unavailable (%r)\n", Status);
    gBS->Stall (2 * 1000 * 1000);
    return;
  }

  EfiBootManagerBoot (&BootManagerMenu);
  EfiBootManagerFreeLoadOption (&BootManagerMenu);
  Print (L"\n<<< left BIOS Setup\n");
}

STATIC
VOID
PrintHomeMenu (
  IN UINTN  MenuCursor
  )
{
  UINTN  Index;

  if ((gST != NULL) && (gST->ConOut != NULL)) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }

  Print (L"\r\n");
  Print (L"============================================================\r\n");
  Print (L"  BootTime Home  —  Raspberry Pi UEFI\r\n");
  Print (L"============================================================\r\n");
  Print (L"  Keys: 1-6 / Enter  |  Esc or 0 = Halt  |  R = Reset\r\n");
  Print (L"  Mouse: move=Up/Down, Left=Enter, Right=Esc\r\n");
  Print (L"\r\n");

  for (Index = 1; Index <= HOME_MAX_ITEM; Index++) {
    if (Index == MenuCursor) {
      Print (L" >>");
    } else {
      Print (L"   ");
    }

    switch (Index) {
      case 1:
        Print (L"[1]  Enter Ubuntu (reboot, native)\r\n");
        break;
      case 2:
        Print (L"[2]  Dashboard     (Esc / Exit 可回此選單)\r\n");
        break;
      case 3:
        Print (L"[3]  UEFI Shell\r\n");
        break;
      case 4:
        Print (L"[4]  Trace Export  (write boot-trace.csv)\r\n");
        break;
      case 5:
        Print (L"[5]  Dump CSV + ExitBootServices\r\n");
        break;
      case 6:
        Print (L"[6]  BIOS Setup\r\n");
        break;
      default:
        break;
    }
  }

  Print (L"   [R]  Reset\r\n");
  Print (L"   [0]  Halt\r\n");
  Print (L"============================================================\r\n");
  Print (L"Choice> ");
}

STATIC
VOID
WaitAcknowledgeReturn (
  VOID
  )
{
  EFI_INPUT_KEY  Key;

  Print (L"\n--- back at BootTime Home ---\n");
  Print (L"Press any key (or click) to show menu again...\n");
  BootTimeUiFlushInput ();
  BootTimeUiWaitForKey (&Key);
}

EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS     Status;
  EFI_HANDLE     VolHandle;
  EFI_INPUT_KEY  Key;
  UINTN          MenuCursor;
  CHAR16         *DashPaths[] = {
    L"\\BootTimeDashboard.efi",
    L"\\EFI\\BOOT\\BootTimeDashboard.efi",
    NULL
  };
  CHAR16         *ShellPaths[] = {
    L"\\Shell.efi",
    L"\\EFI\\BOOT\\Shell.efi",
    NULL
  };
  CHAR16         *ExportPaths[] = {
    L"\\BootTimeTraceExport.efi",
    L"\\EFI\\BOOT\\BootTimeTraceExport.efi",
    NULL
  };
  CHAR16         *DumpPaths[] = {
    L"\\BootTimeDump.efi",
    L"\\EFI\\BOOT\\BootTimeDump.efi",
    NULL
  };

  (VOID)SystemTable;

  BootTimeBdsMarkLoadPathAtAppEntry ();

  if ((gST == NULL) || (gST->ConOut == NULL)) {
    return EFI_UNSUPPORTED;
  }

  BootTimeUiInitMouseCursor ();

  Status = FindBootVolumeHandle (&VolHandle);
  if (EFI_ERROR (Status)) {
    Print (L"BootTimeHome: cannot find boot volume (%r)\n", Status);
    CpuDeadLoop ();
  }

  MenuCursor = 1;

  for ( ; ;) {
    PrintHomeMenu (MenuCursor);
    BootTimeUiFlushInput ();

    Status = BootTimeUiWaitForKey (&Key);
    if (EFI_ERROR (Status)) {
      Print (L"Input failed (%r).\n", Status);
      gBS->Stall (2 * 1000 * 1000);
      continue;
    }

    if (Key.ScanCode == SCAN_UP) {
      if (MenuCursor <= 1) {
        MenuCursor = HOME_MAX_ITEM;
      } else {
        MenuCursor--;
      }

      continue;
    }

    if (Key.ScanCode == SCAN_DOWN) {
      MenuCursor++;
      if (MenuCursor > HOME_MAX_ITEM) {
        MenuCursor = 1;
      }

      continue;
    }

    if ((Key.ScanCode == SCAN_ESC) || (Key.UnicodeChar == L'0')) {
      Print (L"Halt. Safe to power off.\n");
      CpuDeadLoop ();
    }

    if ((Key.UnicodeChar == L'r') || (Key.UnicodeChar == L'R')) {
      Print (L"Reset...\n");
      gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
      CpuDeadLoop ();
    }

    if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
      Key.UnicodeChar = (CHAR16)(L'0' + MenuCursor);
    }

    Print (L"%c\r\n", (Key.UnicodeChar != 0) ? Key.UnicodeChar : L'?');

    if (Key.UnicodeChar == L'1') {
      MenuCursor = 1;
      LaunchContinueOs (ImageHandle, VolHandle);
      WaitAcknowledgeReturn ();
      continue;
    }

    if (Key.UnicodeChar == L'2') {
      MenuCursor = 2;
      if (!TryLaunchPaths (ImageHandle, VolHandle, DashPaths)) {
        Print (L"Missing BootTimeDashboard.efi on SD root.\n");
      }

      WaitAcknowledgeReturn ();
      continue;
    }

    if (Key.UnicodeChar == L'3') {
      MenuCursor = 3;
      if (!TryLaunchPaths (ImageHandle, VolHandle, ShellPaths)) {
        Print (L"Missing Shell.efi on SD root.\n");
      }

      WaitAcknowledgeReturn ();
      continue;
    }

    if (Key.UnicodeChar == L'4') {
      MenuCursor = 4;
      if (!TryLaunchPaths (ImageHandle, VolHandle, ExportPaths)) {
        Print (L"Missing BootTimeTraceExport.efi on SD root.\n");
      }

      WaitAcknowledgeReturn ();
      continue;
    }

    if (Key.UnicodeChar == L'5') {
      MenuCursor = 5;
      Print (L"WARNING: Dump calls ExitBootServices.\n");
      if (!TryLaunchPaths (ImageHandle, VolHandle, DumpPaths)) {
        Print (L"Missing BootTimeDump.efi on SD root.\n");
      }

      WaitAcknowledgeReturn ();
      continue;
    }

    if (Key.UnicodeChar == L'6') {
      MenuCursor = 6;
      LaunchBiosSetup ();
      WaitAcknowledgeReturn ();
      continue;
    }

    Print (L"Unknown. Use 1-6 / R / 0.\n");
    gBS->Stall (1 * 1000 * 1000);
  }
}
