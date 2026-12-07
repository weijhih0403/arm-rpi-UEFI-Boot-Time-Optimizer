/** @file
  EcStatusPage.c ── 檢查 Embedded Controller（EC）相關狀態。

  對照筆記：
    EC＝主機板上另一顆小 MCU（筆電：電源鍵／充電／風扇／鍵盤矩陣）。
    標準 x86 常經 Port I/O 0x66(Status/Cmd)／0x62(Data)；
    OS 路徑常走 ACPI EC／Control Method Battery。
    EC 不跑 UEFI 七階段；電源一來就醒，比 SEC 早。

  本機（RPi UEFI）：通常沒有筆電式 EC → 探測結果多半 Not present。
  本頁仍做「真探測」：ConfigurationTable 找 ACPI → 掃 XSDT／RSDT 有無 ECDT。

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "EcStatusPage.h"

#include <Guid/Acpi.h>
#include <IndustryStandard/Acpi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include "Ui/TextUi.h"

#define BD_ACPI_ECDT_SIG  SIGNATURE_32('E','C','D','T')
#define BD_ACPI_FACP_SIG  SIGNATURE_32('F','A','C','P')

STATIC
BOOLEAN
BdAcpiChecksumOk (
  IN CONST VOID  *Buffer,
  IN UINTN        Length
  )
{
  CONST UINT8  *Bytes;
  UINTN         Index;
  UINT8         Sum;

  if ((Buffer == NULL) || (Length == 0)) {
    return FALSE;
  }

  Bytes = (CONST UINT8 *)Buffer;
  Sum   = 0;
  for (Index = 0; Index < Length; Index++) {
    Sum = (UINT8)(Sum + Bytes[Index]);
  }

  return (BOOLEAN)(Sum == 0);
}

STATIC
EFI_ACPI_DESCRIPTION_HEADER *
BdAcpiHdrOk (
  IN UINT64  Address
  )
{
  EFI_ACPI_DESCRIPTION_HEADER  *Hdr;

  if (Address == 0) {
    return NULL;
  }

  Hdr = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)Address;
  if (Hdr->Length < sizeof (EFI_ACPI_DESCRIPTION_HEADER)) {
    return NULL;
  }

  if (!BdAcpiChecksumOk (Hdr, Hdr->Length)) {
    return NULL;
  }

  return Hdr;
}

/**
  在 ConfigurationTable 找 ACPI RSDP（優先 ACPI 2.0+）。
**/
STATIC
EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER *
BdFindRsdp (
  OUT BOOLEAN  *IsAcpi20
  )
{
  UINTN  Index;

  if (IsAcpi20 != NULL) {
    *IsAcpi20 = FALSE;
  }

  if ((gST == NULL) || (gST->ConfigurationTable == NULL)) {
    return NULL;
  }

  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    if (CompareGuid (
          &gST->ConfigurationTable[Index].VendorGuid,
          &gEfiAcpi20TableGuid
          ))
    {
      if (IsAcpi20 != NULL) {
        *IsAcpi20 = TRUE;
      }

      return (EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER *)
               gST->ConfigurationTable[Index].VendorTable;
    }
  }

  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    if (CompareGuid (
          &gST->ConfigurationTable[Index].VendorGuid,
          &gEfiAcpiTableGuid
          ))
    {
      return (EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER *)
               gST->ConfigurationTable[Index].VendorTable;
    }
  }

  return NULL;
}

STATIC
VOID
BdScanXsdtForEcdt (
  IN OUT BD_PAGE_BUFFER  *Buf,
  IN     UINT64           XsdtAddress,
  OUT    BOOLEAN         *FoundEcdt,
  OUT    BOOLEAN         *FoundFacp
  )
{
  EFI_ACPI_DESCRIPTION_HEADER  *Xsdt;
  EFI_ACPI_DESCRIPTION_HEADER  *Entry;
  UINTN                         EntryCount;
  UINTN                         Index;
  UINT64                       *Entries;

  *FoundEcdt = FALSE;
  *FoundFacp = FALSE;

  Xsdt = BdAcpiHdrOk (XsdtAddress);
  if (Xsdt == NULL) {
    BdPageBufferAdd (Buf, L"  XSDT                   invalid / checksum fail");
    return;
  }

  if (Xsdt->Length < sizeof (EFI_ACPI_DESCRIPTION_HEADER) + sizeof (UINT64)) {
    BdPageBufferAdd (Buf, L"  XSDT                   too small");
    return;
  }

  EntryCount = (Xsdt->Length - sizeof (EFI_ACPI_DESCRIPTION_HEADER)) / sizeof (UINT64);
  Entries    = (UINT64 *)((UINT8 *)Xsdt + sizeof (EFI_ACPI_DESCRIPTION_HEADER));
  BdPageBufferAdd (Buf, L"  XSDT entries           %u", (UINT32)EntryCount);

  for (Index = 0; Index < EntryCount; Index++) {
    Entry = BdAcpiHdrOk (Entries[Index]);
    if (Entry == NULL) {
      continue;
    }

    if (Entry->Signature == BD_ACPI_ECDT_SIG) {
      *FoundEcdt = TRUE;
      BdPageBufferAdd (
        Buf,
        L"  ECDT                   FOUND @ 0x%lx  len=%u",
        Entries[Index],
        Entry->Length
        );
    } else if (Entry->Signature == BD_ACPI_FACP_SIG) {
      *FoundFacp = TRUE;
      BdPageBufferAdd (
        Buf,
        L"  FACP (FADT)            present @ 0x%lx",
        Entries[Index]
        );
    }
  }
}

STATIC
VOID
BdScanRsdtForEcdt (
  IN OUT BD_PAGE_BUFFER  *Buf,
  IN     UINT32           RsdtAddress,
  OUT    BOOLEAN         *FoundEcdt,
  OUT    BOOLEAN         *FoundFacp
  )
{
  EFI_ACPI_DESCRIPTION_HEADER  *Rsdt;
  EFI_ACPI_DESCRIPTION_HEADER  *Entry;
  UINTN                         EntryCount;
  UINTN                         Index;
  UINT32                       *Entries;

  *FoundEcdt = FALSE;
  *FoundFacp = FALSE;

  Rsdt = BdAcpiHdrOk ((UINT64)RsdtAddress);
  if (Rsdt == NULL) {
    BdPageBufferAdd (Buf, L"  RSDT                   invalid / checksum fail");
    return;
  }

  if (Rsdt->Length < sizeof (EFI_ACPI_DESCRIPTION_HEADER) + sizeof (UINT32)) {
    BdPageBufferAdd (Buf, L"  RSDT                   too small");
    return;
  }

  EntryCount = (Rsdt->Length - sizeof (EFI_ACPI_DESCRIPTION_HEADER)) / sizeof (UINT32);
  Entries    = (UINT32 *)((UINT8 *)Rsdt + sizeof (EFI_ACPI_DESCRIPTION_HEADER));
  BdPageBufferAdd (Buf, L"  RSDT entries           %u", (UINT32)EntryCount);

  for (Index = 0; Index < EntryCount; Index++) {
    Entry = BdAcpiHdrOk ((UINT64)Entries[Index]);
    if (Entry == NULL) {
      continue;
    }

    if (Entry->Signature == BD_ACPI_ECDT_SIG) {
      *FoundEcdt = TRUE;
      BdPageBufferAdd (
        Buf,
        L"  ECDT                   FOUND @ 0x%x  len=%u",
        Entries[Index],
        Entry->Length
        );
    } else if (Entry->Signature == BD_ACPI_FACP_SIG) {
      *FoundFacp = TRUE;
      BdPageBufferAdd (
        Buf,
        L"  FACP (FADT)            present @ 0x%x",
        Entries[Index]
        );
    }
  }
}

EFI_STATUS
EFIAPI
BdEcStatusPage (
  VOID
  )
{
  BD_PAGE_BUFFER                                      *Buf;
  EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER        *Rsdp;
  BOOLEAN                                              IsAcpi20;
  BOOLEAN                                              FoundEcdt;
  BOOLEAN                                              FoundFacp;
  EFI_STATUS                                           Status;

  Buf = AllocateZeroPool (sizeof (*Buf));
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  BdPageBufferReset (Buf);
  FoundEcdt = FALSE;
  FoundFacp = FALSE;

  BdPageBufferAdd (Buf, L"============================================================");
  BdPageBufferAdd (Buf, L" EC Status Check｜Embedded Controller");
  BdPageBufferAdd (Buf, L"============================================================");
  BdPageBufferAdd (Buf, L" EC＝主機板另一顆小 MCU（筆電：電源鍵／充電／風扇／鍵盤）");
  BdPageBufferAdd (Buf, L" 不跑 UEFI 七階段；電源一來就醒，比 SEC 更早。");
  BdPageBufferAdd (Buf, L" OS 常用 ACPI EC；標準 Port：0x66=Status/Cmd，0x62=Data");
  BdPageBufferAdd (Buf, L"");

  BdPageBufferAdd (Buf, L"[ Probe on this boot ]");
  Rsdp = BdFindRsdp (&IsAcpi20);
  if (Rsdp == NULL) {
    BdPageBufferAdd (Buf, L"  ACPI RSDP              NOT FOUND");
    BdPageBufferAdd (Buf, L"  ECDT                   NOT FOUND");
    BdPageBufferAdd (Buf, L"  Verdict                No ACPI EC path on this firmware");
  } else if (CompareMem (Rsdp, "RSD PTR ", 8) != 0) {
    BdPageBufferAdd (Buf, L"  ACPI RSDP              bad signature");
  } else {
    BdPageBufferAdd (
      Buf,
      L"  ACPI RSDP              FOUND (%a)",
      IsAcpi20 ? "Acpi20 GUID" : "Acpi10 GUID"
      );
    BdPageBufferAdd (Buf, L"  RSDP Revision          %u", Rsdp->Revision);

    if ((Rsdp->Revision >= 2) && (Rsdp->Length >= sizeof (*Rsdp))) {
      if (BdAcpiChecksumOk (Rsdp, Rsdp->Length)) {
        BdPageBufferAdd (Buf, L"  RSDP checksum          OK");
      } else {
        BdPageBufferAdd (Buf, L"  RSDP checksum          FAIL");
      }

      if (Rsdp->XsdtAddress != 0) {
        BdPageBufferAdd (Buf, L"  XSDT address           0x%lx", Rsdp->XsdtAddress);
        BdScanXsdtForEcdt (Buf, Rsdp->XsdtAddress, &FoundEcdt, &FoundFacp);
      } else if (Rsdp->RsdtAddress != 0) {
        BdPageBufferAdd (Buf, L"  RSDT address           0x%x", Rsdp->RsdtAddress);
        BdScanRsdtForEcdt (Buf, Rsdp->RsdtAddress, &FoundEcdt, &FoundFacp);
      }
    } else if (Rsdp->RsdtAddress != 0) {
      BdPageBufferAdd (Buf, L"  RSDT address           0x%x", Rsdp->RsdtAddress);
      BdScanRsdtForEcdt (Buf, Rsdp->RsdtAddress, &FoundEcdt, &FoundFacp);
    }

    if (!FoundEcdt) {
      BdPageBufferAdd (Buf, L"  ECDT                   NOT FOUND in XSDT/RSDT");
    }

    if (FoundEcdt) {
      BdPageBufferAdd (Buf, L"  Verdict                ECDT present — EC early boot info exists");
    } else {
      BdPageBufferAdd (Buf, L"  Verdict                No ECDT — typical for RPi / no laptop EC");
    }
  }

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"[ Why not IoRead 0x66 here? ]");
  BdPageBufferAdd (Buf, L"  AArch64/RPi 沒有 x86 PC 那種 EC Port I/O decode。");
  BdPageBufferAdd (Buf, L"  硬讀 0x66/0x62 無意義，還可能觸發例外。");
  BdPageBufferAdd (Buf, L"  正確做法：先確認 ACPI／ECDT／平台 EC 驅動再存取。");

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"[ x86 EC Status (0x66) bit map — 面試口述 ]");
  BdPageBufferAdd (Buf, L"  bit0 OBF  Output Buffer Full  （EC→Host 有資料可讀）");
  BdPageBufferAdd (Buf, L"  bit1 IBF  Input Buffer Full   （Host→EC 尚未吃完，勿再寫）");
  BdPageBufferAdd (Buf, L"  bit2 CMD  上一筆是 Command（1）還是 Data（0）");
  BdPageBufferAdd (Buf, L"  bit3 BURST Burst mode");
  BdPageBufferAdd (Buf, L"  bit4 SCI_EVT  SCI 事件待處理");
  BdPageBufferAdd (Buf, L"  bit5 SMI_EVT  SMI 事件待處理");
  BdPageBufferAdd (Buf, L"  讀電量等：多經 ACPI Control Method Battery（_BIF/_BST）");
  BdPageBufferAdd (Buf, L"  而不是在 TSL App 裡直接假設 EC 一定存在。");

  BdPageBufferAdd (Buf, L"");
  BdPageBufferAdd (Buf, L"[ vs 七階段 ]");
  BdPageBufferAdd (Buf, L"  EC 獨立於 SEC→…→RT；冷開時它可能已在跑。");
  BdPageBufferAdd (Buf, L"  BIOS／DXE 可初始化 ACPI 命名空間裡的 EC 裝置；");
  BdPageBufferAdd (Buf, L"  進 OS 後由 ACPI/驅動繼續管電源與電池。");

  (VOID)FoundFacp;
  Status = BdShowScrollablePage (L"EC Status Check", Buf);
  FreePool (Buf);
  return Status;
}
