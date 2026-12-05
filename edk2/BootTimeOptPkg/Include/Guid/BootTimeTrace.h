/** @file
  Boot-path trace records for Raspberry Pi real-hardware learning.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_TRACE_H_
#define BOOT_TIME_TRACE_H_

#include <Base.h>
#include <Uefi/UefiBaseType.h>

#define BOOT_TIME_TRACE_SIGNATURE  SIGNATURE_32('B','T','T','R')
#define BOOT_TIME_TRACE_VERSION    1
#define BOOT_TIME_TRACE_MAX_RECORDS  256
#define BOOT_TIME_TRACE_NOTE_CHARS   48

#define BOOT_TIME_TRACE_VAR_NAME  L"BootTimeTraceLog"

typedef enum {
  BootTimeTraceStageSec   = 0,
  BootTimeTraceStagePrePi = 1,
  BootTimeTraceStageDxe   = 2,
  BootTimeTraceStageBds   = 3,
  BootTimeTraceStageTsl   = 4,
  BootTimeTraceStageRt    = 5,
  BootTimeTraceStageAl    = 6,
  BootTimeTraceStageMax
} BOOT_TIME_TRACE_STAGE;

typedef struct {
  UINT16  Stage;                         /* BOOT_TIME_TRACE_STAGE */
  UINT16  Reserved;
  UINT64  Tick;                          /* GetPerformanceCounter() */
  UINT64  FreqHz;                        /* GetPerformanceCounterProperties frequency */
  UINT64  Data0;                         /* address / size / handle-ish value */
  UINT64  Data1;
  CHAR8   Event[32];                     /* short event id */
  CHAR8   Note[BOOT_TIME_TRACE_NOTE_CHARS];
} BOOT_TIME_TRACE_RECORD;

typedef struct {
  UINT32                  Signature;
  UINT16                  Version;
  UINT16                  Count;
  UINT64                  OriginTick;    /* first observable tick (= record[0] usually) */
  UINT64                  FreqHz;
  UINT32                  Flags;         /* bit0: origin valid */
  UINT32                  Reserved;
  BOOT_TIME_TRACE_RECORD  Records[BOOT_TIME_TRACE_MAX_RECORDS];
} BOOT_TIME_TRACE_LOG;

/* HOB GUID published by SEC/PeilessSec for DXE consumers */
#define BOOT_TIME_TRACE_HOB_GUID \
  { 0x5e3c1a90, 0x6b2d, 0x4f11, { 0x9c, 0x44, 0x7a, 0x1e, 0x2b, 0x8d, 0x40, 0x11 } }

extern EFI_GUID  gBootTimeTraceHobGuid;

#endif
