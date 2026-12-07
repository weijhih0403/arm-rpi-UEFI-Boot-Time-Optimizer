/** @file
  =====================================================================
  PeilessSec.c ── 樹莓派上的第 1 棒（SEC）＋很多「以前 PEI 會做」的事
  =====================================================================
  對照筆記七棒：
    規格有獨立 PEI；但本平台（RPi4 dsc）用的是 PeilessSec：
    沒有另跑 PEI Core 長鏈，SEC 裡就建 HOB、記憶體、解壓 FV、載入 DXE Core。

  本檔相對上游多做的事：用 BootTimeTraceRecord 蓋章，回答三問：
    1) 資源：碼表、FD/FV PCD、UEFI 記憶體區
    2) 初始化：Arch／Serial／Hob／Memory／Platform／Decompress
    3) 交接：LoadDxeCoreFromFv → 控制權交給 DXE Core（不會再返回）

  流程地圖：
    ModuleEntryPoint.S（組合語言）→ CEntryPoint → SecMain → LoadDxeCoreFromFv

  Copyright (c) 2011-2017, ARM Limited. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "PeilessSec.h"

#include <Library/BootTimeTraceLib.h>
#include <Library/PcdLib.h>

#define IS_XIP()  (((UINT64)FixedPcdGet64 (PcdFdBaseAddress) > mSystemMemoryEnd) ||\
                  ((FixedPcdGet64 (PcdFdBaseAddress) + FixedPcdGet32 (PcdFdSize)) <= FixedPcdGet64 (PcdSystemMemoryBase)))

UINT64  mSystemMemoryEnd = FixedPcdGet64 (PcdSystemMemoryBase) +
                           FixedPcdGet64 (PcdSystemMemorySize) - 1;

/**
  Obtain a PPI from the list of PPIs provided by the platform code.

  @param[in]  PpiGuid   GUID of the PPI to obtain
  @param[out] Ppi       Address of GUID pointer to return the PPI

  @return     Whether the PPI was obtained successfully
**/
STATIC
EFI_STATUS
GetPlatformPpi (
  IN  EFI_GUID  *PpiGuid,
  OUT VOID      **Ppi
  )
{
  UINTN                   PpiListSize;
  UINTN                   PpiListCount;
  EFI_PEI_PPI_DESCRIPTOR  *PpiList;
  UINTN                   Index;

  PpiListSize = 0;
  ArmPlatformGetPlatformPpiList (&PpiListSize, &PpiList);
  PpiListCount = PpiListSize / sizeof (EFI_PEI_PPI_DESCRIPTOR);
  for (Index = 0; Index < PpiListCount; Index++, PpiList++) {
    if (CompareGuid (PpiList->Guid, PpiGuid) == TRUE) {
      *Ppi = PpiList->Ppi;
      return EFI_SUCCESS;
    }
  }

  return EFI_NOT_FOUND;
}

/**
  SecMain：SEC 主流程（多數「PREPI」打卡發生在這裡）。

  @param UefiMemoryBase  UEFI 可用記憶體區起點（實機常見 0x37400000）
  @param StackBase       棧底
  @param StartTimeStamp  稍早記下的碼表（給 Performance HOB）
  @param TransferListBaseAddr  Firmware Handoff 清單（本輪常為 0）
**/
STATIC
VOID
SecMain (
  IN  UINTN   UefiMemoryBase,
  IN  UINTN   StackBase,
  IN  UINT64  StartTimeStamp,
  IN  UINTN   TransferListBaseAddr
  )
{
  EFI_HOB_HANDOFF_INFO_TABLE  *HobList;
  ARM_MP_CORE_INFO_PPI        *ArmMpCoreInfoPpi;
  UINTN                       ArmCoreCount;
  ARM_CORE_INFO               *ArmCoreInfoTable;
  EFI_STATUS                  Status;
  CHAR8                       Buffer[100];
  UINTN                       CharCount;
  UINTN                       StacksSize;
  FIRMWARE_SEC_PERFORMANCE    Performance;
  VOID                        *TransferListBase;
  UINTN                       *TransferListHobData;

  // If ensure the FD is either part of the System Memory or totally outside of the System Memory (XIP)
  ASSERT (
    IS_XIP () ||
    ((FixedPcdGet64 (PcdFdBaseAddress) >= FixedPcdGet64 (PcdSystemMemoryBase)) &&
     ((UINT64)(FixedPcdGet64 (PcdFdBaseAddress) + FixedPcdGet32 (PcdFdSize)) <= (UINT64)mSystemMemoryEnd))
    );

  // 架構相關初始化（快取／例外等，視平台）
  ArchInitialize ();

  /* 打卡：SecMain 已開始；Data0/1＝UEFI 區與棧（資源）。 */
  BootTimeTraceRecord (
    BootTimeTraceStageSec,
    "SEC_MAIN",
    (UINT64)UefiMemoryBase,
    (UINT64)StackBase,
    "PeilessSec.SecMain after ArchInitialize"
    );

  // 序列埠：有 UART 時可看字；無 UART 也不影響後面 Trace→SD
  SerialPortInitialize ();
  CharCount = AsciiSPrint (
                Buffer,
                sizeof (Buffer),
                "UEFI firmware (version %s built at %a on %a)\n\r",
                (CHAR16 *)PcdGetPtr (PcdFirmwareVersionString),
                __TIME__,
                __DATE__
                );
  SerialPortWrite ((UINT8 *)Buffer, CharCount);

  /*
    打卡：記下韌體映像（FD）放在哪。
    對照 x86「SPI Flash 裡的 BIOS」→ 這裡是 VideoCore 載入後的 DRAM 映射。
    RPi4：PcdFdBaseAddress 常為 0x0（真的從 0 開始，不是沒讀到）。
  */
  BootTimeTraceRecord (
    BootTimeTraceStageSec,
    "SERIAL_INIT",
    FixedPcdGet64 (PcdFdBaseAddress),
    FixedPcdGet32 (PcdFdSize),
    "UART ready; Data0=PcdFdBaseAddress Data1=PcdFdSize"
    );

  // Initialize the Debug Agent for Source Level Debugging
  InitializeDebugAgent (DEBUG_AGENT_INIT_POSTMEM_SEC, NULL, NULL);
  SaveAndSetDebugTimerInterrupt (TRUE);

  /*
    建立 HOB list＝開機早期的「交接夾」。
    PrePeiSetHobList：把夾子指標存起來，之後 GetHobList 才可信。
  */
  HobList = HobConstructor (
              (VOID *)UefiMemoryBase,
              FixedPcdGet32 (PcdSystemMemoryUefiRegionSize),
              (VOID *)UefiMemoryBase,
              (VOID *)StackBase // The top of the UEFI Memory is reserved for the stack
              );
  PrePeiSetHobList (HobList);

  BootTimeTraceRecord (
    BootTimeTraceStagePrePi,
    "HOB_CONSTRUCTOR",
    (UINT64)(UINTN)HobList,
    FixedPcdGet32 (PcdSystemMemoryUefiRegionSize),
    "UEFI region HOB list created"
    );
  /* 把打卡簿夾進 GUID HOB，交給後面的 DXE 繼續寫同一本。 */
  BootTimeTracePublishHob ();

  // 記憶體描述 HOB／MMU：對照筆記 PEI「叫醒記憶體」那類工作
  Status = MemoryPeim (UefiMemoryBase, FixedPcdGet32 (PcdSystemMemoryUefiRegionSize));
  ASSERT_EFI_ERROR (Status);
  BootTimeTraceRecord (
    BootTimeTraceStagePrePi,
    "MEMORY_PEIM",
    (UINT64)UefiMemoryBase,
    FixedPcdGet32 (PcdSystemMemoryUefiRegionSize),
    "Memory HOBs / MMU init done"
    );

  // Create the Stacks HOB
  StacksSize = PcdGet32 (PcdCPUCorePrimaryStackSize);
  BuildStackHob (StackBase, StacksSize);

  // TODO: Call CpuPei as a library
  BuildCpuHob (ArmGetPhysicalAddressBits (), PcdGet8 (PcdPrePiCpuIoSize));

  if (ArmIsMpCore ()) {
    // Only MP Core platform need to produce gArmMpCoreInfoPpiGuid
    Status = GetPlatformPpi (&gArmMpCoreInfoPpiGuid, (VOID **)&ArmMpCoreInfoPpi);

    // On MP Core Platform we must implement the ARM MP Core Info PPI (gArmMpCoreInfoPpiGuid)
    ASSERT_EFI_ERROR (Status);

    // Build the MP Core Info Table
    ArmCoreCount = 0;
    Status       = ArmMpCoreInfoPpi->GetMpCoreInfo (&ArmCoreCount, &ArmCoreInfoTable);
    if (!EFI_ERROR (Status) && (ArmCoreCount > 0)) {
      // Build MPCore Info HOB
      BuildGuidDataHob (&gArmMpCoreInfoGuid, ArmCoreInfoTable, sizeof (ARM_CORE_INFO) * ArmCoreCount);
    }
  }

  // Dump the Transfer List
  TransferListBase = (VOID *)TransferListBaseAddr;
  if (TransferListBase != NULL) {
    if (TransferListCheckHeader (TransferListBase) != TRANSFER_LIST_OPS_INVALID) {
      DEBUG_CODE_BEGIN ();
      TransferListDump (TransferListBase);
      DEBUG_CODE_END ();

      TransferListHobData = BuildGuidHob (&gArmTransferListHobGuid, sizeof (*TransferListHobData));
      ASSERT (TransferListHobData != NULL);

      *TransferListHobData = (UINTN)TransferListBase;
    } else {
      DEBUG ((DEBUG_ERROR, "%a: No valid operations possible on TransferList found @ 0x%p\n", __func__, TransferListBase));
    }
  } else {
    DEBUG ((DEBUG_INFO, "%a: No TransferList found, continuing boot\n", __func__));
  }

  // Store timer value logged at the beginning of firmware image execution
  Performance.ResetEnd = GetTimeInNanoSecond (StartTimeStamp);

  // Build SEC Performance Data Hob
  BuildGuidDataHob (&gEfiFirmwarePerformanceGuid, &Performance, sizeof (Performance));

  // Set the Boot Mode
  SetBootMode (ArmPlatformGetBootMode ());

  // 平台 HOB（含 FV 資訊）：Data0＝FV base（實機常見 0x20000）
  Status = PlatformPeim ();
  ASSERT_EFI_ERROR (Status);
  BootTimeTraceRecord (
    BootTimeTraceStagePrePi,
    "PLATFORM_PEIM",
    FixedPcdGet64 (PcdFvBaseAddress),
    FixedPcdGet32 (PcdFvSize),
    "PlatformPeim: Cpu/Fv HOBs; Data0=PcdFvBase"
    );

  // Now, the HOB List has been initialized, we can register performance information
  PERF_START (NULL, "PEI", NULL, StartTimeStamp);

  // SEC 必須手動跑 Library 建構子（DXE 驅動則由 Core 自動跑）
  ProcessLibraryConstructorList ();

  // 解壓內嵌的 FV：之後 DXE 模組從這裡被載出
  Status = DecompressFirstFv ();
  ASSERT_EFI_ERROR (Status);
  BootTimeTraceRecord (
    BootTimeTraceStagePrePi,
    "DECOMPRESS_FV",
    FixedPcdGet64 (PcdFvBaseAddress),
    0,
    "DecompressFirstFv done; handoff FV ready"
    );

  Status = MeasurePeilessSec ();
  ASSERT_EFI_ERROR (Status);

  /* 交棒前最後一章：下一棒＝DXE Core（LoadDxeCoreFromFv 成功後不會回來）。 */
  BootTimeTraceRecord (
    BootTimeTraceStagePrePi,
    "LOAD_DXE_CORE",
    0,
    0,
    "about to LoadDxeCoreFromFv — control leaves PeilessSec"
    );

  Status = LoadDxeCoreFromFv (NULL, 0);
  ASSERT_EFI_ERROR (Status);
}

/**
  C 語言進入點：組合語言 ModuleEntryPoint.S 設好棧之後跳來這裡。
  這是我們能安全讀碼表並打卡的「最早 C 瞬間」（整份 CSV 的時間原點通常在這）。
**/
VOID
CEntryPoint (
  IN  UINTN  UefiMemoryBase,
  IN  UINTN  StackBase,
  IN  UINTN  TransferListBaseAddr
  )
{
  UINT64  StartTimeStamp;

  StartTimeStamp = GetPerformanceCounter ();
  BootTimeTraceRecord (
    BootTimeTraceStageSec,
    "C_ENTRY",
    (UINT64)UefiMemoryBase,
    (UINT64)TransferListBaseAddr,
    "PeilessSec.CEntryPoint; Data1=TransferListBase"
    );

  ArmPlatformInitialize (ArmReadMpidr ());
  BootTimeTraceRecord (
    BootTimeTraceStageSec,
    "PLATFORM_INIT",
    ArmReadMpidr (),
    0,
    "ArmPlatformInitialize done"
    );

  // Data Cache enabled on Primary core when MMU is enabled.
  ArmDisableDataCache ();
  // Invalidate instruction cache
  ArmInvalidateInstructionCache ();
  // Enable Instruction Caches on all cores.
  ArmEnableInstructionCache ();

  InvalidateDataCacheRange (
    (VOID *)UefiMemoryBase,
    FixedPcdGet32 (PcdSystemMemoryUefiRegionSize)
    );

  SecMain (UefiMemoryBase, StackBase, StartTimeStamp, TransferListBaseAddr);

  // DXE Core should always load and never return
  ASSERT (FALSE);
}
