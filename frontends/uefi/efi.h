/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * efi.h - UEFIME 用到的最小 UEFI 定義（依 UEFI 規格 2.10 自行撰寫，不依賴 EDK2）
 *         the minimal UEFI definitions UEFIME needs, written from the spec
 *
 * 只宣告用得到的服務；表格裡用不到的函式指標以 void * 佔位，順序與規格相同。
 * Only what is used is typed; unused slots are void * in spec order.
 * x64：clang -target x86_64-unknown-windows 預設就是 MS ABI（EFIAPI）。
 * ========================================================================== */
#ifndef EFI_H
#define EFI_H

typedef unsigned char      UINT8;
typedef unsigned short     UINT16;
typedef unsigned int       UINT32;
typedef unsigned long long UINT64;
typedef long long          INT64;
typedef int                INT32;
typedef UINT64             UINTN;
typedef INT64              INTN;
typedef UINT8              BOOLEAN;
typedef UINT16             CHAR16;
typedef UINTN              EFI_STATUS;
typedef void              *EFI_HANDLE;
typedef void              *EFI_EVENT;
typedef UINTN              EFI_TPL;
#define EFIAPI

#define EFIERR(a)            (0x8000000000000000ULL | (a))
#define EFI_SUCCESS          0
#define EFI_INVALID_PARAMETER EFIERR(2)
#define EFI_UNSUPPORTED      EFIERR(3)
#define EFI_NOT_READY        EFIERR(6)
#define EFI_OUT_OF_RESOURCES EFIERR(9)
#define EFI_NOT_FOUND        EFIERR(14)
#define EFI_ERROR(s)         ((INTN)(s) < 0)

#define TPL_APPLICATION 4
#define TPL_CALLBACK    8
#define TPL_NOTIFY      16
#define TPL_HIGH_LEVEL  31

#define EVT_NOTIFY_WAIT 0x00000100
#define EfiBootServicesData 4
#define EfiResetShutdown    2

typedef struct { UINT32 d1; UINT16 d2, d3; UINT8 d4[8]; } EFI_GUID;

typedef struct {
    UINT64 Signature;
    UINT32 Revision, HeaderSize, CRC32, Reserved;
} EFI_TABLE_HEADER;

/* ---- 文字輸入 / text input ---- */
typedef struct { UINT16 ScanCode; CHAR16 UnicodeChar; } EFI_INPUT_KEY;
#define SCAN_UP    0x01
#define SCAN_DOWN  0x02
#define SCAN_RIGHT 0x03
#define SCAN_LEFT  0x04
#define SCAN_HOME  0x05
#define SCAN_END   0x06
#define SCAN_DEL   0x08
#define SCAN_PGUP  0x09
#define SCAN_PGDN  0x0A
#define SCAN_F1    0x0B
#define SCAN_F9    0x13
#define SCAN_F10   0x14
#define SCAN_F11   0x15
#define SCAN_F12   0x16
#define SCAN_ESC   0x17

struct EFI_SIMPLE_TEXT_INPUT;
typedef EFI_STATUS (EFIAPI *EFI_INPUT_RESET)(struct EFI_SIMPLE_TEXT_INPUT *, BOOLEAN);
typedef EFI_STATUS (EFIAPI *EFI_INPUT_READ_KEY)(struct EFI_SIMPLE_TEXT_INPUT *, EFI_INPUT_KEY *);
typedef struct EFI_SIMPLE_TEXT_INPUT {
    EFI_INPUT_RESET    Reset;
    EFI_INPUT_READ_KEY ReadKeyStroke;
    EFI_EVENT          WaitForKey;
} EFI_SIMPLE_TEXT_INPUT_PROTOCOL;

typedef struct { UINT32 KeyShiftState; UINT8 KeyToggleState; } EFI_KEY_STATE;
typedef struct { EFI_INPUT_KEY Key; EFI_KEY_STATE KeyState; } EFI_KEY_DATA;
#define EFI_SHIFT_STATE_VALID 0x80000000
#define EFI_RIGHT_SHIFT_PRESSED   0x00000001
#define EFI_LEFT_SHIFT_PRESSED    0x00000002
#define EFI_RIGHT_CONTROL_PRESSED 0x00000004
#define EFI_LEFT_CONTROL_PRESSED  0x00000008
#define EFI_RIGHT_ALT_PRESSED     0x00000010
#define EFI_LEFT_ALT_PRESSED      0x00000020

struct EFI_SIMPLE_TEXT_INPUT_EX;
typedef struct EFI_SIMPLE_TEXT_INPUT_EX {
    EFI_STATUS (EFIAPI *Reset)(struct EFI_SIMPLE_TEXT_INPUT_EX *, BOOLEAN);
    EFI_STATUS (EFIAPI *ReadKeyStrokeEx)(struct EFI_SIMPLE_TEXT_INPUT_EX *, EFI_KEY_DATA *);
    EFI_EVENT  WaitForKeyEx;
    void *SetState, *RegisterKeyNotify, *UnregisterKeyNotify;
} EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL;

/* ---- 文字輸出 / text output ---- */
typedef struct {
    INT32 MaxMode, Mode, Attribute, CursorColumn, CursorRow;
    BOOLEAN CursorVisible;
} SIMPLE_TEXT_OUTPUT_MODE;

struct EFI_SIMPLE_TEXT_OUTPUT;
typedef struct EFI_SIMPLE_TEXT_OUTPUT {
    void *Reset;
    EFI_STATUS (EFIAPI *OutputString)(struct EFI_SIMPLE_TEXT_OUTPUT *, CHAR16 *);
    void *TestString;
    EFI_STATUS (EFIAPI *QueryMode)(struct EFI_SIMPLE_TEXT_OUTPUT *, UINTN, UINTN *, UINTN *);
    void *SetMode;
    EFI_STATUS (EFIAPI *SetAttribute)(struct EFI_SIMPLE_TEXT_OUTPUT *, UINTN);
    EFI_STATUS (EFIAPI *ClearScreen)(struct EFI_SIMPLE_TEXT_OUTPUT *);
    EFI_STATUS (EFIAPI *SetCursorPosition)(struct EFI_SIMPLE_TEXT_OUTPUT *, UINTN, UINTN);
    EFI_STATUS (EFIAPI *EnableCursor)(struct EFI_SIMPLE_TEXT_OUTPUT *, BOOLEAN);
    SIMPLE_TEXT_OUTPUT_MODE *Mode;
} EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

typedef void *EFI_DEVICE_PATH_PTR;

/* ---- 開機服務 / boot services（順序依規格）---- */
typedef void (EFIAPI *EFI_EVENT_NOTIFY)(EFI_EVENT, void *);
typedef struct {
    EFI_TABLE_HEADER Hdr;
    EFI_TPL    (EFIAPI *RaiseTPL)(EFI_TPL);
    void       (EFIAPI *RestoreTPL)(EFI_TPL);
    void *AllocatePages, *FreePages, *GetMemoryMap;
    EFI_STATUS (EFIAPI *AllocatePool)(UINTN, UINTN, void **);
    EFI_STATUS (EFIAPI *FreePool)(void *);
    EFI_STATUS (EFIAPI *CreateEvent)(UINT32, EFI_TPL, EFI_EVENT_NOTIFY, void *, EFI_EVENT *);
    void *SetTimer;
    EFI_STATUS (EFIAPI *WaitForEvent)(UINTN, EFI_EVENT *, UINTN *);
    EFI_STATUS (EFIAPI *SignalEvent)(EFI_EVENT);
    EFI_STATUS (EFIAPI *CloseEvent)(EFI_EVENT);
    EFI_STATUS (EFIAPI *CheckEvent)(EFI_EVENT);
    EFI_STATUS (EFIAPI *InstallProtocolInterface)(EFI_HANDLE *, EFI_GUID *, UINT32, void *);
    void *ReinstallProtocolInterface;
    EFI_STATUS (EFIAPI *UninstallProtocolInterface)(EFI_HANDLE, EFI_GUID *, void *);
    EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE, EFI_GUID *, void **);
    void *Reserved, *RegisterProtocolNotify, *LocateHandle, *LocateDevicePath, *InstallConfigurationTable;
    EFI_STATUS (EFIAPI *LoadImage)(BOOLEAN, EFI_HANDLE, EFI_DEVICE_PATH_PTR, void *, UINTN, EFI_HANDLE *);
    EFI_STATUS (EFIAPI *StartImage)(EFI_HANDLE, UINTN *, CHAR16 **);
    void *Exit, *UnloadImage, *ExitBootServices, *GetNextMonotonicCount;
    EFI_STATUS (EFIAPI *Stall)(UINTN);
    void *SetWatchdogTimer, *ConnectController, *DisconnectController, *OpenProtocol, *CloseProtocol;
    void *OpenProtocolInformation, *ProtocolsPerHandle, *LocateHandleBuffer;
    EFI_STATUS (EFIAPI *LocateProtocol)(EFI_GUID *, void *, void **);
    void *InstallMultipleProtocolInterfaces, *UninstallMultipleProtocolInterfaces;
    EFI_STATUS (EFIAPI *CalculateCrc32)(void *, UINTN, UINT32 *);
    void *CopyMem, *SetMem, *CreateEventEx;
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *GetTime, *SetTime, *GetWakeupTime, *SetWakeupTime, *SetVirtualAddressMap, *ConvertPointer;
    void *GetVariable, *GetNextVariableName, *SetVariable, *GetNextHighMonotonicCount;
    void (EFIAPI *ResetSystem)(UINT32, EFI_STATUS, UINTN, void *);
} EFI_RUNTIME_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    UINT32 FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE StandardErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
    UINTN NumberOfTableEntries;
    void *ConfigurationTable;
} EFI_SYSTEM_TABLE;

/* ---- 載入的映像、檔案系統 / loaded image, file system ---- */
typedef struct { UINT8 Type, SubType, Length[2]; } EFI_DEVICE_PATH;
typedef struct {
    UINT32 Revision;
    EFI_HANDLE ParentHandle;
    EFI_SYSTEM_TABLE *SystemTable;
    EFI_HANDLE DeviceHandle;
    EFI_DEVICE_PATH *FilePath;
    void *Reserved;
    UINT32 LoadOptionsSize;
    void *LoadOptions;
    void *ImageBase;
    UINT64 ImageSize;
    UINT32 ImageCodeType, ImageDataType;
    EFI_STATUS (EFIAPI *Unload)(EFI_HANDLE);
} EFI_LOADED_IMAGE_PROTOCOL;

struct EFI_FILE;
typedef struct EFI_FILE {
    UINT64 Revision;
    EFI_STATUS (EFIAPI *Open)(struct EFI_FILE *, struct EFI_FILE **, CHAR16 *, UINT64, UINT64);
    EFI_STATUS (EFIAPI *Close)(struct EFI_FILE *);
    void *Delete;
    EFI_STATUS (EFIAPI *Read)(struct EFI_FILE *, UINTN *, void *);
    EFI_STATUS (EFIAPI *Write)(struct EFI_FILE *, UINTN *, void *);
    void *GetPosition;
    EFI_STATUS (EFIAPI *SetPosition)(struct EFI_FILE *, UINT64);
    void *GetInfo, *SetInfo, *Flush;
} EFI_FILE_PROTOCOL;
#define EFI_FILE_MODE_READ   0x0000000000000001ULL
#define EFI_FILE_MODE_WRITE  0x0000000000000002ULL
#define EFI_FILE_MODE_CREATE 0x8000000000000000ULL

typedef struct EFI_SIMPLE_FILE_SYSTEM {
    UINT64 Revision;
    EFI_STATUS (EFIAPI *OpenVolume)(struct EFI_SIMPLE_FILE_SYSTEM *, EFI_FILE_PROTOCOL **);
} EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

/* ---- HII 資料庫：只用 NewPackageList（登錄字型）/ HII database ---- */
struct EFI_HII_DATABASE;
typedef struct EFI_HII_DATABASE {
    EFI_STATUS (EFIAPI *NewPackageList)(struct EFI_HII_DATABASE *, void *, EFI_HANDLE, void **);
    EFI_STATUS (EFIAPI *RemovePackageList)(struct EFI_HII_DATABASE *, void *);
} EFI_HII_DATABASE_PROTOCOL;

#define EFI_SIMPLE_TEXT_INPUT_EX_GUID {0xdd9e7534,0x7762,0x4698,{0x8c,0x14,0xf5,0x85,0x17,0xa6,0x25,0xaa}}
#define EFI_LOADED_IMAGE_GUID         {0x5b1b31a1,0x9562,0x11d2,{0x8e,0x3f,0x00,0xa0,0xc9,0x69,0x72,0x3b}}
#define EFI_SIMPLE_FILE_SYSTEM_GUID   {0x964e5b22,0x6459,0x11d2,{0x8e,0x39,0x00,0xa0,0xc9,0x69,0x72,0x3b}}
#define EFI_HII_DATABASE_GUID         {0xef9fc172,0xa1b2,0x4693,{0xb3,0x27,0x6d,0x32,0xfc,0x41,0x60,0x42}}

#endif
