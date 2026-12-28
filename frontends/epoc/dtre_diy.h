/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dtre_diy.h - 還沒造字的造字區畫成記號 / a mark for private-use characters without a glyph
 *
 *   寬、高都在 13 點以上    方框裡寫 DIY（3+1+1+1+3 = 9 點寬，左右各留 1 點）
 *   寬、高都在 7 點以上     四個角加「＋」：空位，可以加字
 *   更小                    照一般缺字處理
 *   13 dots or more each way: DIY in a box, 3+1+1+1+3 = 9 dots wide with 1 dot either side;
 *   7 dots or more: four corners and a plus, an empty place to fill; smaller: the usual box.
 *
 * 逐列算，不用表格也不用暫存區：Palm OS 的常駐程式不能有資料段。
 * Rows are computed, without tables or buffers: resident code on Palm OS has no data section.
 * ========================================================================== */
#ifndef DTRE_DIY_H
#define DTRE_DIY_H

#define DTRE_IS_PUA(cp)    ((cp) >= 0xE000u && (cp) < 0xF900u)
#define DTRE_DIY_FITS(w, h) ((w) >= 7 && (w) <= 32 && (h) >= 7)

/* w x h 字格的第 y 列，最左的點在第 31 位元 / row y of a w by h cell, leftmost dot in bit 31 */
static unsigned long dtre_diy_row(int w, int h, int y)
{
    unsigned long v;
    if (w >= 13 && h >= 13) {
        int bh = h > 14 ? 14 : h - 1, left = (w - 13) >> 1;
        y -= (h - bh) >> 1;
        if (y < 0 || y >= bh) return 0;
        if (y == 0 || y == bh - 1) return 0xFFF80000UL >> left;
        v = 0x80080000UL;
        y -= (bh - 8) >> 1;
        /* ##. # #.# / #.# # #.# / #.# # .#. / ##. # .#. */
        if (y >= 0 && y < 8)
            v |= (y == 0 ? 0xCA800000UL : y == 7 ? 0xC9000000UL : y < 3 ? 0xAA800000UL : 0xA9000000UL) >> 2;
        return v >> left;
    } else {
        /* 邊長取奇數才有正中央；右邊盡量留 1 點 / odd, to have a centre; a free dot on the right if possible */
        int n = w > 7 ? w - 1 : 7, c, a, d;
        if (n > h) n = h;
        if (!(n & 1)) n--;
        c = n >> 1;
        a = n > 7 ? 3 : 2;                      /* 角的長度 / length of a corner */
        d = n > 7 ? 2 : 1;                      /* 十字的臂長 / arm of the plus */
        y -= (h - n) >> 1;
        if (y < 0 || y >= n) return 0;
        v = 0;
        if (y == 0 || y == n - 1) v = ~(0xFFFFFFFFUL >> a) & 0xFFFFFFFFUL;
        else if (y < a || y >= n - a) v = 0x80000000UL;
        if (v) v |= y == 0 || y == n - 1 ? v >> (n - a) : v >> (n - 1);
        if (y == c) v |= (0xFFFFFFFFUL << (31 - 2 * d) & 0xFFFFFFFFUL) >> (c - d);
        else if (y >= c - d && y <= c + d) v |= 0x80000000UL >> c;
        return v >> ((w - n) >> 1);
    }
}

#endif
