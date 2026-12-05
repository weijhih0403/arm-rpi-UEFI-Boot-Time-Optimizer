/** @file
  Protocol exposing the live BootTimeTrace log to Export app / Dashboard.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_TRACE_PROTOCOL_H_
#define BOOT_TIME_TRACE_PROTOCOL_H_

#include <Guid/BootTimeTrace.h>

#define EFI_BOOT_TIME_TRACE_PROTOCOL_GUID \
  { 0x91c0e2aa, 0x44b7, 0x4a18, { 0x8f, 0x3d, 0x1c, 0x9e, 0x55, 0x70, 0x22, 0x6b } }

typedef struct _EFI_BOOT_TIME_TRACE_PROTOCOL EFI_BOOT_TIME_TRACE_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_TRACE_GET_LOG)(
  IN  EFI_BOOT_TIME_TRACE_PROTOCOL  *This,
  OUT BOOT_TIME_TRACE_LOG           **Log
  );

struct _EFI_BOOT_TIME_TRACE_PROTOCOL {
  UINT64                       Revision;
  EFI_BOOT_TIME_TRACE_GET_LOG  GetLog;
};

extern EFI_GUID  gEfiBootTimeTraceProtocolGuid;

#endif
