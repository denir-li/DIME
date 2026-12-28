/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
#ifndef EFIKEY_H
#define EFIKEY_H
#include "dime_types.h"

/* EFI_INPUT_KEY（ScanCode, UnicodeChar）＋ KeyShiftState -> BIOS 形式的 ax，*sh = shift 位元
   （01h/02h Shift、04h Ctrl、08h Alt）。回傳 0 = 不是輸入法處理的鍵（例如非 ASCII 字元）。
   EFI key -> BIOS-style ax and shift flags; 0 = not an IME key. */
dime_u16 efi_to_bios(dime_u16 scan, dime_u16 uc, dime_u32 shift, dime_u8 *sh);

#endif
