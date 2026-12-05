/** @file
  Append boot-path trace records (SEC through TSL).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_TRACE_LIB_H_
#define BOOT_TIME_TRACE_LIB_H_

#include <Guid/BootTimeTrace.h>

VOID
EFIAPI
BootTimeTraceRecord (
  IN BOOT_TIME_TRACE_STAGE  Stage,
  IN CONST CHAR8            *Event,
  IN UINT64                 Data0,
  IN UINT64                 Data1,
  IN CONST CHAR8            *Note  OPTIONAL
  );

/**
  After HobConstructor: publish current in-memory log as a GUID HOB
  so DXE can keep appending to the same buffer.
**/
VOID
EFIAPI
BootTimeTracePublishHob (
  VOID
  );

/**
  DXE: locate HOB (or fall back to module-local log) and return pointer.
**/
BOOT_TIME_TRACE_LOG *
EFIAPI
BootTimeTraceGetLog (
  VOID
  );

CONST CHAR8 *
EFIAPI
BootTimeTraceStageName (
  IN BOOT_TIME_TRACE_STAGE  Stage
  );

#endif
