/** @file
  BootTimeMeasurement Protocol ── DXE／BDS 期間的「量測櫃檯」

  對照筆記：DXE 把能力掛成 Protocol；別人用 GUID Locate。
  三問：
    資源＝Boot Services 還活著時的 Handle／Protocol
    做什麼＝Publish／Get Summary、BDS breakdown、Hotspot
    交給誰＝同開機內的 Dump／Dashboard／BdsProbe；NVRAM 另做跨重開備份

  為什麼不只用 Variable？同一次開機內反覆 SetVariable 又慢又難分「即時 vs 殘留」。
  EBS 之後 LocateProtocol 失效 → 自動測試最終輸出仍靠 Variable／序列埠。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOOT_TIME_MEASUREMENT_H_
#define BOOT_TIME_MEASUREMENT_H_

#include <Uefi.h>
#include <Guid/BootTimeOptPkgVariable.h>

#define EFI_BOOT_TIME_MEASUREMENT_PROTOCOL_REVISION  0x00010000

typedef struct _EFI_BOOT_TIME_MEASUREMENT_PROTOCOL EFI_BOOT_TIME_MEASUREMENT_PROTOCOL;

/**
  讀取目前記憶體中的Summary（這次開機即時資料）。
  尚未 Publish 過則回 EFI_NOT_FOUND。
**/
typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_MEASUREMENT_GET_SUMMARY)(
  IN  EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *This,
  OUT BOOT_TIME_SUMMARY                   *Summary
  );

/**
  發布 Summary：更新服務內部記憶體，並寫入 NVRAM 快照。
**/
typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_MEASUREMENT_PUBLISH_SUMMARY)(
  IN EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *This,
  IN BOOT_TIME_SUMMARY                   *Summary
  );

typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_MEASUREMENT_GET_BDS_BREAKDOWN)(
  IN  EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *This,
  OUT BOOT_TIME_BDS_BREAKDOWN             *Breakdown
  );

typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_MEASUREMENT_PUBLISH_BDS_BREAKDOWN)(
  IN EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *This,
  IN BOOT_TIME_BDS_BREAKDOWN             *Breakdown
  );

typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_MEASUREMENT_GET_HOTSPOT_LOG)(
  IN  EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *This,
  OUT BOOT_TIME_HOTSPOT_LOG               *Log
  );

typedef
EFI_STATUS
(EFIAPI *EFI_BOOT_TIME_MEASUREMENT_PUBLISH_HOTSPOT_LOG)(
  IN EFI_BOOT_TIME_MEASUREMENT_PROTOCOL  *This,
  IN BOOT_TIME_HOTSPOT_LOG               *Log
  );

struct _EFI_BOOT_TIME_MEASUREMENT_PROTOCOL {
  UINT64                                          Revision;
  EFI_BOOT_TIME_MEASUREMENT_GET_SUMMARY           GetSummary;
  EFI_BOOT_TIME_MEASUREMENT_PUBLISH_SUMMARY       PublishSummary;
  EFI_BOOT_TIME_MEASUREMENT_GET_BDS_BREAKDOWN     GetBdsBreakdown;
  EFI_BOOT_TIME_MEASUREMENT_PUBLISH_BDS_BREAKDOWN PublishBdsBreakdown;
  EFI_BOOT_TIME_MEASUREMENT_GET_HOTSPOT_LOG       GetHotspotLog;
  EFI_BOOT_TIME_MEASUREMENT_PUBLISH_HOTSPOT_LOG   PublishHotspotLog;
};

/*
  GUID 本體在 BootTimeOptPkg.dec 的 [Protocols] 宣告；
  建置系統會產生 gEfiBootTimeMeasurementProtocolGuid。
*/
extern EFI_GUID  gEfiBootTimeMeasurementProtocolGuid;

#endif
