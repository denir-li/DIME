/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * tk.c - UEFIME 的測試程式（當成 \EFI\BOOT\BOOTX64.EFI 開機）
 *        test application for UEFIME, booted as \EFI\BOOT\BOOTX64.EFI
 *
 * 1. UEFIME.EFI（測試版，帶紀錄協定）通常已由 Shell 的 load 載入；沒有的話自己從同一個目錄載入；
 * 2. 印出 TK READY，然後經由 gST->ConIn（已被 UEFIME 包住）讀鍵，直到 F10；
 * 3. 把 UEFIME 的紀錄（原始按鍵與每次的組字列）和收到的字以十六進位印到主控台
 *    （QEMU 的序列埠），最後關機。
 * Loads UEFIME, reads keys through the wrapped ConIn until F10, dumps the
 * driver's log and the received text in hex to the console, then powers off.
 * ========================================================================== */
#include "efi.h"

static EFI_SYSTEM_TABLE *ST;
static EFI_BOOT_SERVICES *BS;
/* 編譯器會呼叫的函式 / functions the compiler may call */
void *memcpy(void *d, const void *s, UINTN n) { UINT8 *a = d; const UINT8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int v, UINTN n) { UINT8 *a = d; while (n--) *a++ = (UINT8)v; return d; }

/* 印一個字串 / print a string */
static void puts16(CHAR16 *s) { ST->ConOut->OutputString(ST->ConOut, s); }

/* 十六進位輸出，每行 32 個字 / hex dump, 32 chars per line */
/* 以十六進位印出 n 個 UCS-2 單位，每列 32 個，前面加 tag / print n UCS-2 units in hex, 32 to a line after tag */
static void dump(CHAR16 *tag, CHAR16 *p, UINTN n)
{
    CHAR16 line[8 + 32 * 4 + 4];
    UINTN i = 0, k;
    while (i < n || i == 0) {
        UINTN m = 0;
        for (k = 0; tag[k]; k++) line[m++] = tag[k];
        line[m++] = ' ';
        for (k = 0; k < 32 && i < n; k++, i++) {
            UINTN d;
            for (d = 4; d--; ) line[m++] = (CHAR16)"0123456789ABCDEF"[(p[i] >> (4 * d)) & 15];
        }
        line[m++] = '\r'; line[m++] = '\n'; line[m] = 0;
        puts16(line);
        if (!n) break;
    }
}

typedef struct { EFI_STATUS (EFIAPI *GetLog)(CHAR16 **, UINTN *); } UEFIME_TEST_PROTOCOL;

/* 必要時載入 UEFIME，從 ConIn 讀按鍵直到 F10，再以十六進位印出收到的字和 UEFIME 的測試紀錄
   Load UEFIME if necessary, read keys from ConIn until F10, then print what arrived and UEFIME's test log in hex */
EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st)
{
    static EFI_GUID lig = EFI_LOADED_IMAGE_GUID, fsg = EFI_SIMPLE_FILE_SYSTEM_GUID;
    static EFI_GUID tg = {0x8d0c9a3b,0x51e2,0x4c7a,{0x9b,0x4e,0x6d,0x69,0x6d,0x65,0x74,0x31}};
    static CHAR16 recv[8192];
    UINTN nrecv = 0, size = 1 << 20, got, idx;
    EFI_LOADED_IMAGE_PROTOCOL *li, *dli;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs;
    EFI_FILE_PROTOCOL *root, *f;
    EFI_HANDLE drv;
    UEFIME_TEST_PROTOCOL *tp;
    UINT8 *buf;
    CHAR16 *log;
    UINTN logn;
    ST = st; BS = st->BootServices;

    BS->HandleProtocol(image, &lig, (void **)&li);
    if (!EFI_ERROR(BS->LocateProtocol(&tg, 0, (void **)&tp))) goto ready;   /* Shell 已經 load 過 / already loaded from the Shell */
    BS->HandleProtocol(li->DeviceHandle, &fsg, (void **)&fs);
    fs->OpenVolume(fs, &root);
    if (EFI_ERROR(root->Open(root, &f, u"\\EFI\\BOOT\\UEFIME.EFI", EFI_FILE_MODE_READ, 0))) {
        puts16(u"TK: no UEFIME.EFI\r\n"); return EFI_NOT_FOUND;
    }
    BS->AllocatePool(EfiBootServicesData, size, (void **)&buf);
    got = size; f->Read(f, &got, buf); f->Close(f);
    if (EFI_ERROR(BS->LoadImage(0, image, 0, buf, got, &drv))) { puts16(u"TK: LoadImage failed\r\n"); return 1; }
    BS->HandleProtocol(drv, &lig, (void **)&dli);
    dli->DeviceHandle = li->DeviceHandle;     /* 讓驅動程式找得到自己的目錄 / so it finds its directory */
    dli->FilePath = li->FilePath;
    if (EFI_ERROR(BS->StartImage(drv, 0, 0))) { puts16(u"TK: UEFIME failed to start\r\n"); return 1; }

ready:
    puts16(u"TK READY\r\n");
    for (;;) {
        EFI_INPUT_KEY k;
        BS->WaitForEvent(1, &ST->ConIn->WaitForKey, &idx);
        if (EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn, &k))) continue;
        if (k.ScanCode == SCAN_F10) break;
        if (k.UnicodeChar && nrecv < 8192) recv[nrecv++] = k.UnicodeChar;
    }
    puts16(u"RESULT-BEGIN\r\n");
    if (!EFI_ERROR(BS->LocateProtocol(&tg, 0, (void **)&tp)) && !EFI_ERROR(tp->GetLog(&log, &logn)))
        dump(u"LOG", log, logn);
    dump(u"RECV", recv, nrecv);
    puts16(u"RESULT-END\r\n");
    ST->RuntimeServices->ResetSystem(EfiResetShutdown, 0, 0, 0);
    return EFI_SUCCESS;
}
