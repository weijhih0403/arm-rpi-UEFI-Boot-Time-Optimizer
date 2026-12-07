#ifndef BOOT_TIME_OPT_PKG_VARIABLE_H_
#define BOOT_TIME_OPT_PKG_VARIABLE_H_

/*
  =====================================================================
  BootTimeOptPkgVariable.h ── NVRAM「信箱」的檔名與資料長相
  =====================================================================
  對照筆記七棒三問：本檔不回答「怎麼計時」，只定義「交棒後還能讀到什麼」。
    資源＝NVRAM／UEFI Variable（關機後還在）
    做什麼＝定義 Summary／Hotspot／BDS breakdown 的名稱＋struct＋旗標
    交給誰＝跨重開腳本、Dump、Dashboard、EBS 後仍可用的 Runtime GetVariable

  真正寫入／讀取在 BootTimeBdsProbeLib／Profiler／Hotspot／Dump／Dashboard。
  Protocol＝同一次開機的即時櫃檯；Variable＝跨重開／自動測試通道。
  =====================================================================
*/

#include <Uefi.h>
#include <Base.h>

/*
  ----- 資料檔名寬字元字串，前面的 L 表示 Unicode-----
  之後 SetVariable / GetVariable 會用「檔名 + GUID」當成唯一鑰匙。
  類比：開檔要用路徑；這裡用 名稱 + 擁有者 GUID。
*/
#define BOOT_TIME_SUMMARY_VAR_NAME            L"BootTimeSummary"
#define BOOT_TIME_LAST_BOOT_OPTION_VAR_NAME   L"LastSuccessfulBootOption"
#define BOOT_TIME_HOTSPOT_LOG_VAR_NAME        L"BootTimeHotspotLog"
#define BOOT_TIME_BDS_BREAKDOWN_VAR_NAME      L"BootTimeBdsBreakdown"
/* 上次「有走到 ExitBootServices」的完整 Summary；給 Dashboard 互動模式顯示 EBS */
#define BOOT_TIME_LAST_COMPLETE_SUMMARY_VAR_NAME  L"BootTimeLastCompleteSummary"

/*
  ----- 簽名與版本 -----
  Signature：四個字元組成的魔術數字，讀回來先檢查「是不是我們的資料」。
  Version：結構若以後加欄位，可靠版本判斷舊資料要不要丟棄。
  SIGNATURE_32('B','T','B','D') 類似把 "BTBD" 編成一個 UINT32。
*/
#define BOOT_TIME_SUMMARY_SIGNATURE  SIGNATURE_32('B','T','O','1')
#define BOOT_TIME_SUMMARY_VERSION    2
#define BOOT_TIME_HOTSPOT_SIGNATURE  SIGNATURE_32('B','T','H','S')
#define BOOT_TIME_HOTSPOT_VERSION    1
#define BOOT_TIME_HOTSPOT_MAX_RANK   5   /* Hotspot 最多排名前幾名 */
#define BOOT_TIME_BDS_BREAKDOWN_SIGNATURE  SIGNATURE_32('B','T','B','D')
#define BOOT_TIME_BDS_BREAKDOWN_VERSION    3

/*
  ----- 大階段有沒有「發生過」-----
  存在 BOOT_TIME_SUMMARY 的 Reserved0 裡，用「位元旗標」：
    一個 UINT16 的某幾位，每位代表一件事是否發生。

  為什麼需要？因為時間欄位是 0 有兩種意思：
    A) 真的量到 0（幾乎不可能）
    B) 根本還沒走到那個階段（沒量到）
  有設旗標才代表「有走到」。
*/
#define BOOT_TIME_PHASE_END_OF_DXE          0x0001  /* bit0：EndOfDxe 發生了 */
#define BOOT_TIME_PHASE_READY_TO_BOOT       0x0002  /* bit1：ReadyToBoot 發生了 */
#define BOOT_TIME_PHASE_EXIT_BOOT_SERVICES  0x0004  /* bit2：ExitBootServices 發生了 */

/* Hotspot 資料來源：1=只有大階段；2=有較細的效能表 */
#define BOOT_TIME_HOTSPOT_SOURCE_PHASE_FALLBACK  1
#define BOOT_TIME_HOTSPOT_SOURCE_GAUGE           2

/*
  ---------------------------------------------------------------------
  BOOT_TIME_SUMMARY：開機「大區間」時間表
  ---------------------------------------------------------------------
  單位多半是奈秒（ns）。1 毫秒 = 1,000,000 奈秒。

  時間軸（對照七棒交界事件）：
    DXE 末／Profiler 載入 → EndOfDxe → ReadyToBoot（進 TSL 前）
    → ExitBootServices（TSL→RT 分水嶺）
*/
typedef struct {
  UINT32  Signature;   /* 應等於 BOOT_TIME_SUMMARY_SIGNATURE */
  UINT16  Version;     /* 應等於 BOOT_TIME_SUMMARY_VERSION */
  UINT16  Reserved0;   /* 階段旗標：上面的 BOOT_TIME_PHASE_* 用 | 組合 */

  /* 從entry point算到該事件的累積時間（實作細節見 Profiler） */
  UINT64  EntryTimeNs;
  UINT64  EndOfDxeTimeNs;
  UINT64  ReadyToBootTimeNs;
  UINT64  ExitBootServicesTimeNs;

  /* 比較好讀的「兩點之間差多久」 */
  UINT64  DeltaEntryToEndOfDxeNs;                 /* 載入 → EndOfDxe */
  UINT64  DeltaEndOfDxeToReadyToBootNs;           /* EndOfDxe → ReadyToBoot（常是最長的一段） */
  UINT64  DeltaReadyToBootToExitBootServicesNs;   /* ReadyToBoot → ExitBootServices */
  UINT64  DeltaEntryToExitBootServicesNs;         /* 載入 → ExitBootServices（總長） */

  UINT16  LastBootCurrent;  /* 這次用哪個開機選項編號（Boot000x） */
  UINT16  Reserved1;        /* 對齊／保留，暫時沒用 */
} BOOT_TIME_SUMMARY;

/*
  ---------------------------------------------------------------------
  BOOT_TIME_HOTSPOT_*：誰比較「慢」的排行榜（可選）
  ---------------------------------------------------------------------
  一列 = 一個項目：名稱 + 花多久。
*/
typedef struct {
  UINT32  Rank;          /* 名次：1 最久 */
  UINT32  Reserved;
  UINT64  DurationNs;    /* 這個項目花多少奈秒 */
  CHAR8   Module[32];    /* 模組名（窄字元字串，類似 char[]） */
  CHAR8   Token[32];     /* 標記／說明字串 */
} BOOT_TIME_HOTSPOT_ENTRY;

typedef struct {
  UINT32                  Signature;
  UINT16                  Version;
  UINT8                   Source;           /* PHASE_FALLBACK 或 GAUGE */
  UINT8                   Count;            /* Hotspot[] 裡有效幾筆 */
  UINT32                  GaugeEntryCount;  /* 掃到幾筆原始資料（若有） */
  UINT32                  Reserved;
  BOOT_TIME_HOTSPOT_ENTRY Hotspot[BOOT_TIME_HOTSPOT_MAX_RANK];
} BOOT_TIME_HOTSPOT_LOG;

/*
  ---------------------------------------------------------------------
  BOOT_TIME_BDS_BREAKDOWN：把「EndOfDxe → ReadyToBoot」再切細
  ---------------------------------------------------------------------
  為什麼要切？大區間可能七百多毫秒，但不知道是：
    - 連線裝置慢？
    - 刷新開機選項慢？
    - 還是中間其他事慢？

  時間軸：
    EndOfDxe
       |  PreConnectNs
       v
    Connect 開始 ──ConnectAllNs──> Connect 結束
       |  RefreshBootOptionsNs
       v
    Refresh 結束
       |  PostRefreshToReadyToBootNs
       v
    ReadyToBoot
       |  LoadPathNs（這段屬於「之後」載入 Dump，不是上面那四大段）
       v
    Dump 程式開始執行

  Flags：跟 PHASE 一樣是位元旗標，某位有設 = 那段有量到。

  PreConnect 再細分（Version >= 2）：
    EndOfDxe
      | ConsolePrepNs      BeforeConsole：EndOfDxe 打點 → MarkConsolePrepDone
      | PreConnectOtherNs  其餘（含 Before→After 框架縫、NvVars、BootMode 等）
      | LogoNs             BootLogoEnableLogo
      | PciAcpiNs          PciAcpiInitialization
      | BootOrderNs        StoreQemuBootOrder + TryRunningQemuKernel
      v
    BeginConnect

  ConsolePrep 再細分（Version >= 3；同層互不重疊，加 Other 應對上 ConsolePrepNs）：
    S3BootScript / ConsoleInit1 / Tpm / ReadyToLock / DeferredImages /
    ConsoleInit2 / Timeout / Register / VirtioRng / ConsolePrepOther
  ConsoleInit1/2 內部細項（Pci／Virtio／Microvm／UpdateVars）僅說明用，
  不併入 ConsolePrep 加總，避免與 ConsoleInit* 總時間重複計算。
*/
#define BOOT_TIME_BDS_FLAG_END_OF_DXE              0x0001
#define BOOT_TIME_BDS_FLAG_CONNECT                 0x0002
#define BOOT_TIME_BDS_FLAG_REFRESH                 0x0004
#define BOOT_TIME_BDS_FLAG_READY_TO_BOOT           0x0008
#define BOOT_TIME_BDS_FLAG_LOAD_PATH               0x0010
#define BOOT_TIME_BDS_FLAG_PRECONNECT_DETAIL       0x0020
#define BOOT_TIME_BDS_FLAG_CONSOLE_PREP_DETAIL     0x0040

/* PreConnect 細分步驟 */
#define BOOT_TIME_BDS_PRE_CONSOLE_PREP   1
#define BOOT_TIME_BDS_PRE_LOGO           2
#define BOOT_TIME_BDS_PRE_PCI_ACPI       3
#define BOOT_TIME_BDS_PRE_BOOT_ORDER     4

/* ConsolePrep 子步驟索引（對應 ConsolePrepStepMask 位元） */
#define BOOT_TIME_BDS_CP_S3              0
#define BOOT_TIME_BDS_CP_CONSOLE1        1
#define BOOT_TIME_BDS_CP_TPM             2
#define BOOT_TIME_BDS_CP_READY_TO_LOCK   3
#define BOOT_TIME_BDS_CP_DEFERRED        4
#define BOOT_TIME_BDS_CP_CONSOLE2        5
#define BOOT_TIME_BDS_CP_TIMEOUT         6
#define BOOT_TIME_BDS_CP_REGISTER        7
#define BOOT_TIME_BDS_CP_VIRTIO_RNG      8
#define BOOT_TIME_BDS_CP_STEP_COUNT      9

/* PlatformInitializeConsole 內部子步驟（說明用，不併入 ConsolePrep 加總） */
#define BOOT_TIME_BDS_CI_PCI             0
#define BOOT_TIME_BDS_CI_VIRTIO          1
#define BOOT_TIME_BDS_CI_MICROVM         2
#define BOOT_TIME_BDS_CI_UPDATE_VARS    3
#define BOOT_TIME_BDS_CI_SUB_COUNT       4

typedef struct {
  UINT32  Signature;
  UINT16  Version;
  UINT16  Flags;   /* BOOT_TIME_BDS_FLAG_* 的組合 */

  /* ----- 已經換算好的時間（奈秒），給人／CSV 直接看 ----- */
  UINT64  PreConnectNs;                 /* EndOfDxe到開始連線裝置 */
  UINT64  ConnectAllNs;                 /* 連線裝置本身 */
  UINT64  RefreshBootOptionsNs;         /* 刷新開機選項清單 */
  UINT64  PostRefreshToReadyToBootNs;   /* 刷新完到ReadyToBoot */
  UINT64  LoadPathNs;                   /* ReadyToBoot到Dump／Dashboard進入*/

  /*
    ----- 原始計數器讀數（tick）-----
    硬體計時器的目前讀數，還不是秒／奈秒。
    為什麼要存 tick？因為 UEFI 裡「記時間的驅動」和「印 CSV 的 Dump」
    是不同的 .efi 程式，記憶體裡的全域變數互不相通。
    把 tick 存進 NVRAM，另一支程式才能拿出來繼續算差。
  */
  UINT64  EndOfDxePerfTick;
  UINT64  ConnectStartPerfTick;
  UINT64  ConnectEndPerfTick;
  UINT64  RefreshEndPerfTick;
  UINT64  ReadyToBootPerfTick;

  /* ----- PreConnect 細分（Version 2）----- */
  UINT64  ConsolePrepNs;       /* EndOfDxe → BeforeConsole 結束 */
  UINT64  LogoNs;              /* BootLogoEnableLogo */
  UINT64  PciAcpiNs;           /* PciAcpiInitialization */
  UINT64  BootOrderNs;         /* StoreQemuBootOrder + TryRunningQemuKernel */
  UINT64  PreConnectOtherNs;   /* PreConnect 其餘（縫隙／NvVars 等） */
  UINT64  PreConnectStepTick;  /* 上一個細分打點的 tick（內部用） */

  /* ----- ConsolePrep 細分（Version 3）----- */
  UINT64  CpS3BootScriptNs;
  UINT64  CpConsoleInit1Ns;
  UINT64  CpTpmNs;
  UINT64  CpReadyToLockNs;
  UINT64  CpDeferredImagesNs;
  UINT64  CpConsoleInit2Ns;
  UINT64  CpTimeoutNs;
  UINT64  CpRegisterNs;
  UINT64  CpVirtioRngNs;
  UINT64  CpConsolePrepOtherNs;
  UINT16  ConsolePrepStepMask;   /* bit i = 步驟 i 有執行 */
  UINT16  ConsoleInitDetailMask; /* bit0-3=Init1 子項；bit4-7=Init2 子項 */

  /* ConsoleInit 內部細項（不加入 ConsolePrep 同層加總） */
  UINT64  CpCon1PciNs;
  UINT64  CpCon1VirtioNs;
  UINT64  CpCon1MicrovmNs;
  UINT64  CpCon1UpdateVarsNs;
  UINT64  CpCon2PciNs;
  UINT64  CpCon2VirtioNs;
  UINT64  CpCon2MicrovmNs;
  UINT64  CpCon2UpdateVarsNs;
} BOOT_TIME_BDS_BREAKDOWN;

/*
  這個 GUID 的「數值」定義在 BootTimeOptPkg.dec；
  這裡只宣告：別的 .c 會用到這個全域符號。
  類比：extern 告訴編譯器「別處有定義這個變數」。
*/
extern EFI_GUID  gBootTimeOptPkgVariableGuid;

#endif
