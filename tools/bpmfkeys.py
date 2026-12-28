#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""Key-cap bitmaps for the Bopomofo soft keyboard / 注音螢幕鍵盤的鍵面點陣

注音字形由精品點陣體 9x9（SIL OFL 1.1）以 10 px、1 bit 輸出；字型本身不在 repo，只放產生的 bpmfkeys_glyph.h，
檔頭附 OFL 聲明。3x5 的提示字母是專案自己的。

Bopomofo glyphs are rendered 1-bit at 10 px from BoutiqueBitmap9x9 (SIL OFL 1.1;
the font itself is NOT in the repo, only the generated bpmfkeys_glyph.h, which
carries the OFL notice).  The 3x5 hint font is the project's own.

  bpmfkeys.py --font BoutiqueBitmap9x9_1.9.ttf --preview out.png
  bpmfkeys.py --font BoutiqueBitmap9x9_1.9.ttf --header frontends/palmos
"""
import sys

# 依大千排列的 41 個符號 / 41 symbols in standard-layout order: row1 (1..0,-), row2 (q..p), row3 (a..;), row4 (z../)
ROWS = ["ㄅㄉˇˋㄓˊ˙ㄚㄞㄢㄦ", "ㄆㄊㄍㄐㄔㄗㄧㄛㄟㄣ", "ㄇㄋㄎㄑㄕㄘㄨㄜㄠㄤ", "ㄈㄌㄏㄒㄖㄙㄩㄝㄡㄥ"]
HINT_STD = ["1234567890-", "qwertyuiop", "asdfghjkl;", "zxcvbnm,./"]

F = {  # 3x5 提示字型，由上到下，每列 3 bit / 3x5 hint font, rows top to bottom, 3 bits
 '0':"111 101 101 101 111", '1':"010 110 010 010 111", '2':"110 001 010 100 111",
 '3':"110 001 010 001 110", '4':"101 101 111 001 001", '5':"111 100 110 001 110",
 '6':"011 100 111 101 111", '7':"111 001 010 010 010", '8':"111 101 111 101 111",
 '9':"111 101 111 001 110", '-':"000 000 111 000 000", ';':"000 010 000 010 100",
 ',':"000 000 000 010 100", '.':"000 000 000 000 010", '/':"001 001 010 100 100",
 'a':"010 101 111 101 101", 'b':"110 101 110 101 110", 'c':"011 100 100 100 011",
 'd':"110 101 101 101 110", 'e':"111 100 110 100 111", 'f':"111 100 110 100 100",
 'g':"011 100 101 101 011", 'h':"101 101 111 101 101", 'i':"111 010 010 010 111",
 'j':"001 001 001 101 010", 'k':"101 101 110 101 101", 'l':"100 100 100 100 111",
 'm':"101 111 111 101 101", 'n':"110 101 101 101 101", 'o':"010 101 101 101 010",
 'p':"110 101 110 100 100", 'q':"010 101 101 111 011", 'r':"110 101 110 101 101",
 's':"011 100 010 001 110", 't':"111 010 010 010 010", 'u':"101 101 101 101 111",
 'v':"101 101 101 101 010", 'w':"101 101 111 111 101", 'x':"101 101 010 101 101",
 'y':"101 101 010 010 010", 'z':"111 001 010 100 111",
}

FONT_NOTICE = """/* 注音鍵面點陣，由精品點陣體 9x9 產生，維持 OFL 授權。
 * Bopomofo key-cap bitmaps: derived from BoutiqueBitmap9x9 (rendered at 10 px,
 * 1 bit, U+3105..U+3129 and U+02C7 U+02CA U+02CB U+02D9).
 *
 * Copyright (C) 2020-2022 Cen-cyun Liu / Luke Liu, fancy type foundry (BoutiqueBitmap9x9),
 * based on M+ BITMAP FONTS, Copyright (C) 2002-2004 COZ.
 * Licensed under the SIL Open Font License, Version 1.1 (see third_party/OFL-BoutiqueBitmap9x9.txt).
 * This file is a Modified Version of that Font Software and stays under the OFL;
 * the rest of DIME is Apache-2.0 OR BSD-2-Clause-Patent.
 * SPDX-License-Identifier: OFL-1.1
 */"""

_font = None
def glyph(ch, fontpath=None):
    """字型以原生的 10 px 輸出成 10x10 / 10x10 rows (list of lists) rendered from the font at its native 10 px"""
    global _font
    from PIL import Image, ImageDraw, ImageFont
    if _font is None:
        _font = ImageFont.truetype(fontpath, 10)
    im = Image.new('1', (12, 12), 1)
    d = ImageDraw.Draw(im); d.fontmode = '1'
    d.text((0, 0), ch, font=_font, fill=0)
    px = im.load()
    return [[1 if px[x, y+1] == 0 else 0 for x in range(10)] for y in range(10)]

# 提示字母的 3x5 點陣 / 3x5 bitmap of a hint letter
def hint(c):
    return [[int(b) for b in r] for r in F[c].split()]

def cap(ch, hc):
    """一個 13x13 的鍵：字形在左下，提示字母在右上 / 13x13 key: glyph box (10x10) at x 1.., y 3.., hint at x 10..12, y 0..4"""
    k = [[0]*13 for _ in range(13)]
    for y, r in enumerate(glyph(ch)):
        for x, v in enumerate(r):
            if v: k[y+3][x+1] = 1
    for y, r in enumerate(hint(hc)):
        for x, v in enumerate(r):
            if v: k[y][x+10] = 1
    return k

EXTRA = "，。、？！：；"        # 全形標點鍵，沒有提示字母 / full-width punctuation keys, faces only (no hint letter)

# (注音符號, 按鍵字母) 的清單 / list of (Bopomofo symbol, key letter)
def symbols():
    return [(ch, hc) for r, h in zip(ROWS, HINT_STD) for ch, hc in zip(r, h)]

# 畫預覽圖 / draw a preview sheet
def preview(path):
    from PIL import Image, ImageDraw
    z = 8
    syms = symbols()
    # 第一張：只有字形 / sheet 1: glyphs alone, 11 per row
    W = 11*(10*z+16)+16; H = 4*(10*z+16)+16
    im = Image.new('L', (W, H), 235); d = ImageDraw.Draw(im)
    for i, (ch, hc) in enumerate(syms):
        r, c = divmod(i, 11) if False else (0, 0)
    pos = 0
    for ri, row in enumerate(ROWS):
        for ci, ch in enumerate(row):
            ox, oy = 16+ci*(10*z+16), 16+ri*(10*z+16)
            for y, rr in enumerate(glyph(ch)):
                for x, v in enumerate(rr):
                    if v: d.rectangle([ox+x*z, oy+y*z, ox+x*z+z-2, oy+y*z+z-2], fill=0)
    im.save(path)
    # 第二張：整個鍵盤，原尺寸與 5 倍 / sheet 2: 4x11 board at real size and 5x
    board = Image.new('L', (13*11, 13*4), 255)
    px = board.load()
    for ri, (row, hr) in enumerate(zip(ROWS, HINT_STD)):
        for ci, (ch, hc) in enumerate(zip(row, hr)):
            for y, rr in enumerate(cap(ch, hc)):
                for x, v in enumerate(rr):
                    if v: px[ci*13+x, ri*13+y] = 0
            for t in range(13):                      # 格線 / grid lines
                px[ci*13+12, ri*13+t] = min(px[ci*13+12, ri*13+t], 160)
                px[ci*13+t, ri*13+12] = min(px[ci*13+t, ri*13+12], 160)
    board.save(path.replace('.png', '-board1x.png'))
    board.resize((board.width*6, board.height*6), Image.NEAREST).save(path.replace('.png', '-board6x.png'))

# 寫出兩個 C 標頭檔 / write the two C headers
def header(outdir):
    import os
    syms = symbols() + [(c, '') for c in EXTRA]
    g = [FONT_NOTICE, "/* 由 tools/bpmfkeys.py --font ... 產生，不要手改 / generated, do not edit */",
         "#define BPMFK_N %d      /* 41 個注音與聲調鍵，再來 7 個標點 / 41 Bopomofo and tone keys, then 7 punctuation keys */" % len(syms),
         "#define BPMFK_NBPMF 41",
         "/* 每個鍵的 Unicode，依大千排列，後面是 %s / code point of each key, standard layout order, then punctuation */" % EXTRA,
         "static const unsigned short bpmfk_code[BPMFK_N] = {",
         "    " + ", ".join("0x%04X" % ord(c) for c, _ in syms) + "\n};",
         "/* 每字 10 列、每列 16 bit，最高位元在左 / 10 rows of 16 bits, MSB = leftmost pixel */",
         "static const unsigned short bpmfk_glyph[BPMFK_N][10] = {"]
    for ch, _ in syms:
        rows = ["0x%04X" % sum(v << (15-x) for x, v in enumerate(r)) for r in glyph(ch)]
        g.append("    {%s}, /* %s */" % (", ".join(rows), ch))
    g.append("};")
    open(os.path.join(outdir, "bpmfkeys_glyph.h"), "w").write("\n".join(g) + "\n")
    cs = "0123456789-;,./abcdefghijklmnopqrstuvwxyz"
    h = ["/* SPDX-License-" "Identifier: Apache-2.0 OR BSD-2-Clause-Patent */",
         "/* 螢幕鍵盤的 3x5 提示字型，和作者早年手工點的相同 / 3x5 hint font, same shapes as the author's hand-made 2003-era bitmaps */",
         "/* 由 tools/bpmfkeys.py 產生，不要手改 / generated, do not edit */",
         '#define BPMFK_HINT_CHARS "%s"' % cs,
         "/* 每字 5 列、每列 3 bit，最高位元在左，順序同 BPMFK_HINT_CHARS / 5 rows of 3 bits, MSB = left pixel, in that order */",
         "static const unsigned char bpmfk_hint[%d][5] = {" % len(cs)]
    for c in cs:
        h.append("    {%s}," % ", ".join(str(int(r, 2)) for r in F[c].split()))
    h.append("};")
    open(os.path.join(outdir, "bpmfkeys_hint.h"), "w").write("\n".join(h) + "\n")

if __name__ == '__main__':
    a = sys.argv[1:]
    font = None
    if '--font' in a:
        i = a.index('--font'); font = a[i+1]; del a[i:i+2]
    if font:
        glyph('ㄅ', font)
    if len(a) == 2 and a[0] == '--preview': preview(a[1])
    elif len(a) == 2 and a[0] == '--header': header(a[1])
    else: print(__doc__)
