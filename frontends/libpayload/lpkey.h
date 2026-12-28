/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
#ifndef LPKEY_H
#define LPKEY_H
#include "dime_types.h"

/* libpayload 的按鍵 -> BIOS 形式（ax = 掃描碼:字元，*sh = 0040:0017 的低 4 位元），0 = 不是輸入法的鍵。
     key   驅動程式 getchar() 的值：ASCII、控制字元或 KEY_*（0x100 以上）
     mod   KB_MOD_*：1 Shift、2 Alt、4 Ctrl、8 CapsLock
     scan  PS/2 的第一組掃描碼；不知道就給 0（USB）
   純 C，payload 與 host 重播測試共用。序列埠的位元組另外由 frontends/uboot/termkey.c 解析。
   libpayload key -> BIOS-style key; 0 = not for the input method.  Pure C, shared
   with the host replay.  Serial bytes go through termkey.c instead. */
dime_u16 lp_to_bios(dime_u32 key, unsigned mod, unsigned scan, dime_u8 *sh);

#endif
