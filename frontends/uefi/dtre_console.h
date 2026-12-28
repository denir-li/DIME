/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dtre_console.h - DTRE 給輸入法用的 UEFI 協定：主控台下方獨立的一列
 *                  the UEFI protocol DTRE offers input methods: a line of its own
 *                  below the console text
 *
 * 用 LocateProtocol(DTRE_CONSOLE_PROTOCOL_GUID) 找；找不到就表示沒有 DTRE，輸入法
 * 照舊用 ConOut 畫。先 include 能提供 EFI 型別的標頭（efi.h 或 EDK2 的 Uefi.h）。
 * Find it with LocateProtocol; if it is missing DTRE is not loaded and the input method
 * draws through ConOut as before.  Include a header with the EFI types first.
 * ========================================================================== */
#ifndef DTRE_CONSOLE_H
#define DTRE_CONSOLE_H

#define DTRE_CONSOLE_PROTOCOL_GUID \
    {0x5a19a392,0x1089,0x4e39,{0xac,0x1a,0xe0,0xc8,0xef,0x5f,0xec,0x1a}}
#define DTRE_CONSOLE_REVISION 0x00010000

struct DTRE_CONSOLE;
typedef struct DTRE_CONSOLE {
    UINT32 Revision;
    UINT32 Reserved;
    /* 畫那一列。Text 是 UTF-32，Attr 每字一個（低 4 位元前景、高 4 位元背景）；Mark 靠右；
     * 其餘填 FillAttr。Count = 0 而且 Text = 0：收起來。字寬由 DTRE 決定。
     * Draw the line: UTF-32 text with one attribute per character (foreground low nibble,
     * background high), Mark right-aligned, the rest in FillAttr.  Count = 0 with Text = 0
     * hides it.  DTRE decides the character widths. */
    EFI_STATUS (EFIAPI *SetBar)(struct DTRE_CONSOLE *This, const UINT32 *Text, const UINT8 *Attr, UINTN Count,
                                const UINT32 *Mark, UINTN MarkCount, UINT8 MarkAttr, UINT8 FillAttr);
} DTRE_CONSOLE_PROTOCOL;

#endif
