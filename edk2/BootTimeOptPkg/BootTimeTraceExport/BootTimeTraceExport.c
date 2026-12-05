/** @file
  Export BootTimeTrace log to microSD as \\boot-trace.csv (no UART required).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Guid/FileInfo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootTimeBdsProbeLib.h>
#include <Library/BootTimeTraceLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BootTimeTrace.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>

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

STATIC
EFI_STATUS
OpenRootFs (
  OUT EFI_FILE_PROTOCOL  **Root
  )
{
  EFI_STATUS                       Status;
  EFI_HANDLE                       *Handles;
  UINTN                            HandleCount;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Vol;
  EFI_FILE_PROTOCOL                *Probe;

  *Root = NULL;
  Status = gBS->LocateHandleBuffer (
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

    /* Prefer the volume that holds RPI_EFI.fd (our boot microSD). */
    Status = Vol->Open (Vol, &Probe, L"RPI_EFI.fd", EFI_FILE_MODE_READ, 0);
    if (!EFI_ERROR (Status)) {
      Probe->Close (Probe);
      *Root = Vol;
      FreePool (Handles);
      return EFI_SUCCESS;
    }

    Vol->Close (Vol);
  }

  /* Fallback: first writable volume. */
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
    if (!EFI_ERROR (Status)) {
      *Root = Vol;
      FreePool (Handles);
      return EFI_SUCCESS;
    }
  }

  FreePool (Handles);
  return EFI_NOT_FOUND;
}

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

  Used = 0;
  Used += AsciiSPrint (
            Buf + Used,
            Cap - Used,
            "seq,stage,event,tick,freq_hz,elapsed_ns_from_origin,data0_hex,data1_hex,note,source_hint\r\n"
            );

  for (Index = 0; Index < Log->Count; Index++) {
    Rec = &Log->Records[Index];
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

  /* Footer explaining post-EBS / RT expectations. */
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

  /* Truncate by writing size then rewind pattern: delete+create already new. */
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
    "BootTimeTraceExport started (EBS test path NOT taken)"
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

  Log = NULL;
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
    return Status;
  }

  Status = WriteCsv (Root, Log);
  Root->Close (Root);

  BootTimeTraceRecord (
    BootTimeTraceStageTsl,
    "EXPORT_DONE",
    (UINT64)Status,
    Log->Count,
    "boot-trace.csv write finished; power off and read on Windows"
    );

  /* Do NOT call ExitBootServices — keep SD writes valid; hang so user can pull power. */
  Print (L"BootTimeTraceExport: done. Safe to power off and read boot-trace.csv on Windows.\n");
  CpuDeadLoop ();
  return Status;
}
