/** @file
  =====================================================================
  BootTimeTraceExport.c ── 第 5 棒 TSL：把打卡簿寫進 microSD
  =====================================================================
  對照筆記｜三問：
    TSL＝Transient System Load。這裡不載 Linux，改載本 App。
    資源＝還活著的 gBS（檔案系統）＋Trace Protocol／GetLog
    做什麼＝拿到打卡簿 → 寫 boot-trace.csv → 鍵盤選單給後續行動
    交給誰＝SD 上的 CSV；或再 Load／Start Shell／Dashboard／Dump

  為什麼不呼叫 ExitBootServices（本 App 預設路徑）？
    EBS 之後 Boot Services（含檔案系統／USB 鍵盤）結束。
    匯出 CSV 與互動選單都需要 gBS，所以刻意不走 EBS。
    （要量 EBS 請在選單選 Dump，或改 BOOTAA64＝BootTimeDump。）

  寫程式步驟：
    1) LocateProtocol 找 Trace 櫃檯；找不到再 GetLog fallback
    2) 找帶 RPI_EFI.fd 的那個 FAT 卷（通常就是開機 microSD）
    3) 組 CSV → Open/Write/Flush
    4) 印選單，等 ConIn 按鍵 → LoadImage 下一支 .efi（或停住／重開）

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Guid/FileInfo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeBdsProbeLib.h>
#include <Library/BootTimeTraceLib.h>
#include <Library/BootTimeUiInputLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BootTimeTrace.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>

/**
  把碼表差轉成奈秒，方便 CSV 用「人類可讀的時間」。
  OriginTick＝第一筆打卡；同一 FreqHz 才能比先後。
**/
STATIC
UINT64
ElapsedNs (
  IN BOOT_TIME_TRACE_LOG     *Log,
  IN BOOT_TIME_TRACE_RECORD  *Rec
  )
{
  UINT64  Delta;

  if ((Log == NULL) || (Rec == NULL) || (Rec->FreqHz == 0) || ((Log->Flags & 0x1) == 0)) {
    return 0;
  }

  if (Rec->Tick >= Log->OriginTick) {
    Delta = Rec->Tick - Log->OriginTick;
  } else {
    Delta = Log->OriginTick - Rec->Tick;
  }

  return GetTimeInNanoSecond (Delta);
}

/**
  找出開機 SD 的卷 Handle（根目錄有 RPI_EFI.fd）。
  找不到就退回第一個 SimpleFileSystem。
**/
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
  打開開機卷根目錄（寫 CSV 用）。
**/
STATIC
EFI_STATUS
OpenRootFs (
  OUT EFI_FILE_PROTOCOL  **Root
  )
{
  EFI_STATUS                       Status;
  EFI_HANDLE                       VolHandle;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;

  *Root  = NULL;
  Status = FindBootVolumeHandle (&VolHandle);
  if (EFI_ERROR (Status)) {
    return Status;
  }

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
  把 LOG 編成 CSV 文字再寫入 boot-trace.csv。
**/
STATIC
EFI_STATUS
WriteCsv (
  IN EFI_FILE_PROTOCOL    *Root,
  IN BOOT_TIME_TRACE_LOG  *Log
  )
{
  EFI_STATUS              Status;
  EFI_FILE_PROTOCOL       *File;
  CHAR8                   *Buf;
  UINTN                   Cap;
  UINTN                   Used;
  UINTN                   Index;
  UINTN                   Chunk;
  BOOT_TIME_TRACE_RECORD  *Rec;
  CHAR8                   Line[384];

  Cap = 64 * 1024;
  Buf = AllocateZeroPool (Cap);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Used  = 0;
  Used += AsciiSPrint (
            Buf + Used,
            Cap - Used,
            "seq,stage,event,tick,freq_hz,elapsed_ns_from_origin,data0_hex,data1_hex,note,source_hint\r\n"
            );

  for (Index = 0; Index < Log->Count; Index++) {
    Rec   = &Log->Records[Index];
    Chunk = AsciiSPrint (
              Line,
              sizeof (Line),
              "%u,%a,%a,0x%Lx,%Lu,%Lu,0x%Lx,0x%Lx,\"%a\",\"BootTimeTrace\"\r\n",
              (UINT32)Index,
              BootTimeTraceStageName ((BOOT_TIME_TRACE_STAGE)Rec->Stage),
              Rec->Event,
              Rec->Tick,
              Rec->FreqHz,
              ElapsedNs (Log, Rec),
              Rec->Data0,
              Rec->Data1,
              Rec->Note
              );
    if (Used + Chunk + 1 >= Cap) {
      break;
    }

    CopyMem (Buf + Used, Line, Chunk);
    Used += Chunk;
  }

  Used += AsciiSPrint (
            Buf + Used,
            Cap - Used,
            "%u,META,SD_SAFE_UNTIL_EBS,0,0,0,0,0,\"rows above are SD-writable before ExitBootServices\",\"doc\"\r\n",
            (UINT32)Log->Count
            );
  Used += AsciiSPrint (
            Buf + Used,
            Cap - Used,
            "%u,META,EBS_OR_RT,0,0,0,0,0,\"EBS callback already sampled in log; RT needs Linux efivarfs\",\"doc\"\r\n",
            (UINT32)(Log->Count + 1)
            );

  Status = Root->Open (
                   Root,
                   &File,
                   L"boot-trace.csv",
                   EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE,
                   0
                   );
  if (EFI_ERROR (Status)) {
    FreePool (Buf);
    return Status;
  }

  Chunk  = Used;
  Status = File->Write (File, &Chunk, Buf);
  File->Flush (File);
  File->Close (File);
  FreePool (Buf);

  if (!EFI_ERROR (Status) && (Chunk == Used)) {
    Print (L"BootTimeTraceExport: wrote boot-trace.csv (%u bytes, %u records)\n", (UINT32)Used, Log->Count);
  }

  return Status;
}

/**
  從開機卷 LoadImage＋StartImage 指定路徑的 .efi。
  ParentImage＝本 Export（UEFI 規定要有父映像）。
**/
STATIC
EFI_STATUS
LaunchEfiFromVolume (
  IN EFI_HANDLE  ParentImage,
  IN EFI_HANDLE  VolHandle,
  IN CHAR16      *Path
  )
{
  EFI_STATUS                 Status;
  EFI_DEVICE_PATH_PROTOCOL   *DevicePath;
  EFI_HANDLE                 NewImage;
  UINTN                      ExitDataSize;
  CHAR16                     *ExitData;

  DevicePath = FileDevicePath (VolHandle, Path);
  if (DevicePath == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  NewImage = NULL;
  Status   = gBS->LoadImage (
                    FALSE,
                    ParentImage,
                    DevicePath,
                    NULL,
                    0,
                    &NewImage
                    );
  FreePool (DevicePath);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Print (L"BootTimeTraceExport: starting %s ...\n", Path);
  BootTimeTraceRecord (
    BootTimeTraceStageTsl,
    "EXPORT_LAUNCH",
    0,
    0,
    "LoadImage/StartImage next .efi from post-export menu"
    );

  ExitDataSize = 0;
  ExitData     = NULL;
  Status       = gBS->StartImage (NewImage, &ExitDataSize, &ExitData);
  if (ExitData != NULL) {
    FreePool (ExitData);
  }

  /* StartImage 返回＝對方 App 結束；回到本選單繼續。 */
  Print (L"BootTimeTraceExport: %s exited (%r)\n", Path, Status);
  /* 已成功載入並執行過；用 SUCCESS 告訴選單「不用試下一個路徑」。 */
  return EFI_SUCCESS;
}

/**
  依序嘗試多個常見路徑；有成功 Load／Start 過就回 TRUE。
**/
STATIC
BOOLEAN
TryLaunchPaths (
  IN EFI_HANDLE  ParentImage,
  IN EFI_HANDLE  VolHandle,
  IN CHAR16      **Paths
  )
{
  UINTN       Index;
  EFI_STATUS  Status;

  for (Index = 0; Paths[Index] != NULL; Index++) {
    Status = LaunchEfiFromVolume (ParentImage, VolHandle, Paths[Index]);
    if (!EFI_ERROR (Status)) {
      return TRUE;
    }

    Print (L"  skip %s (%r)\n", Paths[Index], Status);
  }

  return FALSE;
}

STATIC
VOID
PrintPostExportMenu (
  VOID
  )
{
  Print (L"\n");
  Print (L"============================================================\n");
  Print (L" boot-trace.csv ready. USB keyboard or mouse:\n");
  Print (L"   [1] or [S]   UEFI Shell\n");
  Print (L"   [2] or [D]   BootTimeDashboard (view measurements)\n");
  Print (L"   [3]          BootTimeDump (WILL call ExitBootServices)\n");
  Print (L"   [R]          Cold reset\n");
  Print (L"   [0] or ESC   Stay here (safe to power off / unplug SD)\n");
  Print (L" Mouse: move=Up/Down hint, Left-click=Enter, Right=Esc\n");
  Print (L"============================================================\n");
}

/**
  寫完 CSV 後的互動後續：等按鍵 → 載入下一支工具。
  若 ConIn 不可用，印提示後死循環（仍可斷電拔卡）。
**/
STATIC
VOID
RunPostExportMenu (
  IN EFI_HANDLE  ParentImage
  )
{
  EFI_STATUS     Status;
  EFI_HANDLE     VolHandle;
  EFI_INPUT_KEY  Key;
  CHAR16         *ShellPaths[] = {
    L"\\Shell.efi",
    L"\\EFI\\BOOT\\Shell.efi",
    L"\\EFI\\SHELL\\Shell.efi",
    NULL
  };
  CHAR16         *DashPaths[] = {
    L"\\BootTimeDashboard.efi",
    L"\\EFI\\BOOT\\BootTimeDashboard.efi",
    NULL
  };
  CHAR16         *DumpPaths[] = {
    L"\\BootTimeDump.efi",
    L"\\EFI\\BOOT\\BootTimeDump.efi",
    NULL
  };

  Status = FindBootVolumeHandle (&VolHandle);
  if (EFI_ERROR (Status)) {
    Print (L"BootTimeTraceExport: no volume for next app (%r)\n", Status);
    Print (L"Power off and read boot-trace.csv on Windows.\n");
    CpuDeadLoop ();
  }

  for ( ; ;) {
    PrintPostExportMenu ();
    BootTimeUiFlushInput ();

    Status = BootTimeUiWaitForKey (&Key);
    if (EFI_ERROR (Status)) {
      Print (L"Input failed (%r); staying halted. CSV already written.\n", Status);
      CpuDeadLoop ();
    }

    if ((Key.ScanCode == SCAN_UP) || (Key.ScanCode == SCAN_DOWN)) {
      continue;
    }

    /* 滑鼠左鍵合成 Enter → 預設進 Shell */
    if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
      Key.UnicodeChar = L'1';
    }

    if ((Key.ScanCode == SCAN_ESC) || (Key.UnicodeChar == L'0')) {
      Print (L"Staying halted. Safe to power off and read boot-trace.csv.\n");
      BootTimeTraceRecord (
        BootTimeTraceStageTsl,
        "EXPORT_HALT",
        0,
        0,
        "User chose halt after export menu"
        );
      CpuDeadLoop ();
    }

    if ((Key.UnicodeChar == L'r') || (Key.UnicodeChar == L'R')) {
      Print (L"ResetSystem...\n");
      BootTimeTraceRecord (
        BootTimeTraceStageTsl,
        "EXPORT_RESET",
        0,
        0,
        "User chose reset after export menu"
        );
      gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
      CpuDeadLoop ();
    }

    if ((Key.UnicodeChar == L'1') || (Key.UnicodeChar == L's') || (Key.UnicodeChar == L'S')) {
      if (!TryLaunchPaths (ParentImage, VolHandle, ShellPaths)) {
        Print (L"Shell.efi not found on SD. Copy flash-trace-v1\\Shell.efi to card root or EFI\\BOOT\\.\n");
      }

      continue;
    }

    if ((Key.UnicodeChar == L'2') || (Key.UnicodeChar == L'd') || (Key.UnicodeChar == L'D')) {
      if (!TryLaunchPaths (ParentImage, VolHandle, DashPaths)) {
        Print (L"BootTimeDashboard.efi not found. Copy it to SD root or EFI\\BOOT\\.\n");
      }

      continue;
    }

    if (Key.UnicodeChar == L'3') {
      Print (L"WARNING: Dump will ExitBootServices — USB keyboard dies after that.\n");
      if (!TryLaunchPaths (ParentImage, VolHandle, DumpPaths)) {
        Print (L"BootTimeDump.efi not found on SD.\n");
      }

      /* Dump 若 EBS 成功通常不會回到這裡；若返回就繼續選單。 */
      continue;
    }

    Print (L"Unknown key. Use 1/2/3/R/0 or ESC.\n");
  }
}

/**
  應用程式進入點（像 C 的 main）。
**/
EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                    Status;
  BOOT_TIME_TRACE_LOG           *Log;
  EFI_BOOT_TIME_TRACE_PROTOCOL  *TraceProto;
  EFI_FILE_PROTOCOL             *Root;
  EFI_LOADED_IMAGE_PROTOCOL     *Self;

  BootTimeBdsMarkLoadPathAtAppEntry ();

  BootTimeTraceRecord (
    BootTimeTraceStageTsl,
    "EXPORT_ENTRY",
    0,
    0,
    "BootTimeTraceExport started (post-export keyboard menu enabled)"
    );

  Self = NULL;
  if (!EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Self)) &&
      (Self != NULL))
  {
    BootTimeTraceRecord (
      BootTimeTraceStageTsl,
      "EXPORT_IMAGE",
      (UINT64)(UINTN)Self->ImageBase,
      (UINT64)Self->ImageSize,
      "Export app ImageBase/Size"
      );
  }

  Log    = NULL;
  Status = gBS->LocateProtocol (
                  &gEfiBootTimeTraceProtocolGuid,
                  NULL,
                  (VOID **)&TraceProto
                  );
  if (!EFI_ERROR (Status) && (TraceProto != NULL) && (TraceProto->GetLog != NULL)) {
    TraceProto->GetLog (TraceProto, &Log);
  }

  if (Log == NULL) {
    Log = BootTimeTraceGetLog ();
  }

  if ((Log == NULL) || (Log->Signature != BOOT_TIME_TRACE_SIGNATURE)) {
    Print (L"BootTimeTraceExport: no valid trace log\n");
    BootTimeTraceRecord (
      BootTimeTraceStageTsl,
      "EXPORT_FAIL",
      0,
      0,
      "no BootTimeTrace log / HOB"
      );
    RunPostExportMenu (ImageHandle);
    return EFI_NOT_FOUND;
  }

  Status = OpenRootFs (&Root);
  if (EFI_ERROR (Status)) {
    Print (L"BootTimeTraceExport: no filesystem (%r)\n", Status);
    BootTimeTraceRecord (
      BootTimeTraceStageTsl,
      "EXPORT_NO_FS",
      (UINT64)Status,
      0,
      "SimpleFileSystem not found"
      );
    RunPostExportMenu (ImageHandle);
    return Status;
  }

  Status = WriteCsv (Root, Log);
  Root->Close (Root);

  BootTimeTraceRecord (
    BootTimeTraceStageTsl,
    "EXPORT_DONE",
    (UINT64)Status,
    Log->Count,
    "boot-trace.csv write finished; entering keyboard menu"
    );

  if (EFI_ERROR (Status)) {
    Print (L"BootTimeTraceExport: WriteCsv failed (%r)\n", Status);
  } else {
    Print (L"BootTimeTraceExport: done writing CSV.\n");
  }

  /* 完整後續：鍵盤選 Shell／Dashboard／Dump／重開／停住拔卡 */
  RunPostExportMenu (ImageHandle);
  return Status;
}
