/** @file
  ArchPeilessSec.c ── AArch64 在 SEC 極早期要把 CPU 調到「能穩跑 C」的最小狀態。

  對照筆記 SEC 三問／寫程式：資源＝目前 Exception Level；
  初始化＝必要時設 HCR.TGE（把會進 EL1 的例外改到 EL2）；
  交棒＝回到 PeilessSec 主路徑繼續建 stack／HOB。

  Copyright (c) 2011-2017, ARM Limited. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "PeilessSec.h"

#include <AArch64/AArch64.h>

/**
  Architecture specific initialization routine.
**/
VOID
ArchInitialize (
  VOID
  )
{
  if (ArmReadCurrentEL () == AARCH64_EL2) {
    // Trap General Exceptions. All exceptions that would be routed to EL1 are routed to EL2
    ArmWriteHcr (ARM_HCR_TGE);
  }
}
