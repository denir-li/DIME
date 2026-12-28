#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""mkglyph.py - 點陣風格的 TrueType 字型 -> DIMEGLY2 點陣字（EPOC、PalmOS 前端的底部列與記事本）.

給「外框其實是方塊」的點陣字型用，例如精品點陣體 7×7、9×9（BoutiqueBitmap，SIL OFL 1.1）。
先找出字型的像素格（所有外框座標的最大公因數），在剛好的像素大小用 FreeType 單色點陣化，
再用另一個方法（外框的掃描線填色，非零環繞規則）重算一次，兩者必須逐點相同，
外框座標也必須都在格點上，否則就停下來：轉出來的字和原字型一模一樣，沒有縮放造成的失真。

也可以轉俐方體11號（Cubic 11，OFL 1.1，字身 11×11，格子 13×14）。
寬字左邊共同的空白會去掉，格子大小跟著實際墨跡；窄字左邊超出格子（例如 j）就往右移；
任何字的墨跡超出格子就停下來，不會默默裁掉（舊版會裁掉 9×9 的 21 個字的上緣，例如 ご 的濁音點）。
授權：字型是 OFL。轉出來的檔案若要散布，請附上字型的 OFL.txt，檔名和說明不要使用字型的
保留名稱（精品點陣體有：BoutiqueBitmap、精品點陣體、精品点阵体；俐方體沒有保留名稱）。
DIME 只附這個工具，不附轉好的檔案。

DIMEGLY2 格式（小端序）/ format (little-endian):
  0  "DIMEGLY2"       8  u32 count      12 u8 wide width   13 u8 height
  14 u8 bytes/row     15 u8 flags（bit0 = 以本地雙位元組碼排序，PalmOS；bit1 = 有 ASCII 字寬表）
  16 u8 narrow width  17..31 0
  [flags bit1] 32..127: 96 x u8，20h..7Fh 每個字的前進寬度（1..narrow）
  然後 count x u16 碼位（排序），再來 count x (bytes/row x height) 點陣，每列最左邊是最高位元
ASCII（< 80h）是窄字，格子寬 narrow，畫的時候前進「字寬表」的寬度（沒有表就是 narrow）；其他是寬字。
字型的 ASCII 前進寬度不一樣時（例如俐方體 4～10 像素）就自動加字寬表，--mono 可關掉。
flags bit1: a 96-byte advance table for 20h..7Fh follows the header (proportional ASCII); --mono disables it.

Converts TrueType fonts whose outlines are really pixel squares, such as BoutiqueBitmap 7x7 and 9x9 or Cubic 11, into
DIMEGLY2 files for the EPOC and Palm OS frontends.  The pixel grid is the greatest common divisor of all outline
coordinates.  At exactly that size FreeType renders the glyph in monochrome, a second method (scanline fill with the
non-zero winding rule) does it again, and both must agree on every pixel, so the result is identical to the font.
Blank columns shared by all wide glyphs are removed and the cell follows the actual ink; a narrow glyph that starts
left of its cell, such as j, moves right; ink outside the cell stops the tool instead of being cut off.
The fonts are under the OFL: ship OFL.txt with converted files and avoid the reserved font names.  DIME distributes
only this tool, not converted files.

  python3 mkglyph.py BoutiqueBitmap9x9_1.93.ttf -o GLYPH9.BIN [--charset big5eten] [--native big5eten]
"""
import argparse, math, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import big5, hannom
import freetype
from fontTools.ttLib import TTFont


def grid(tt, names):
    """像素單位：各字外框座標最大公因數中最常見、又能整除 em 的那個（少數不在格點上的字另外略過）
    font units per pixel: the most common per-glyph GCD that divides the em"""
    glyf, upm, count = tt['glyf'], tt['head'].unitsPerEm, {}
    for name in names:
        gl, g = glyf[name], 0
        if gl.numberOfContours > 0:
            coords, _, _ = gl.getCoordinates(glyf)
            for x, y in coords:
                g = math.gcd(g, math.gcd(abs(int(x)), abs(int(y))))
            if g and upm % g == 0:
                count[g] = count.get(g, 0) + 1
    # 大的單位會整除小的：取「整除它的字最多」的最大單位
    # of the candidate units take the one that divides the grid of the most glyphs, the largest if several do
    return max(count, key=lambda u: (sum(n for g, n in count.items() if g % u == 0), u))


def contours(tt, name, unit):
    """外框（像素座標）；只接受直線（點陣字型都是方塊）/ outlines in pixels, straight lines only"""
    gl = tt['glyf'][name]
    if gl.numberOfContours <= 0:
        return []
    coords, ends, flags = gl.getCoordinates(tt['glyf'])
    out, start = [], 0
    for e in ends:
        pts = []
        for i in range(start, e + 1):
            if not flags[i] & 1:
                raise ValueError('off-curve point')
            x, y = coords[i]
            if x % unit or y % unit:
                raise ValueError('point not on the pixel grid')
            pts.append((x // unit, y // unit))
        out.append(pts)
        start = e + 1
    return out


def scanfill(polys, top, h, width, rb):
    """掃描線填色（非零環繞）：點陣字型的邊只有水平和垂直，所以每列只要看垂直邊。
    scanline fill with the nonzero rule; pixel outlines only have axis-aligned edges"""
    edges = []
    for pts in polys:
        for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
            if x0 == x1 and y0 != y1:
                edges.append((x0, min(y0, y1), max(y0, y1), 1 if y1 > y0 else -1))
            elif x0 != x1 and y0 != y1:
                raise ValueError('diagonal edge')
    rows = [0] * h
    for y in range(h):
        py = top - y - 0.5                               # 像素中心 / pixel centre
        cross = sorted((x, d) for x, ya, yb, d in edges if ya <= py < yb)
        w, prev = 0, None
        for x, d in cross:
            if w and prev is not None:
                for px in range(max(prev, 0), min(x, width)):
                    rows[y] |= 1 << (8 * rb - 1 - px)
            w += d
            prev = x
    return rows


# 字型 -> DIMEGLY2 / font to DIMEGLY2
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('font')
    ap.add_argument('-o', '--out', required=True)
    ap.add_argument('--charset', default='big5eten', help='only characters this codec can encode (plus ASCII)')
    ap.add_argument('--native', metavar='CODEC', help='key glyphs by DBCS code in CODEC (PalmOS)')
    ap.add_argument('--mono', action='store_true', help='no ASCII width table even if the font is proportional')
    a = ap.parse_args()
    hannom.register()
    big5.register()
    tt = TTFont(a.font)
    upm = tt['head'].unitsPerEm
    cmap = tt.getBestCmap()
    unit = grid(tt, [cmap[c] for c in [0x4E2D, 0x570B, 0x6CE8, 0x97F3, 0x41, 0x61] if c in cmap])
    em = upm // unit
    if em > 32:
        sys.exit(f'pixel grid not found (unit {unit} of {upm})')
    chars = []
    for cp, name in sorted(cmap.items()):
        if cp < 0x20 or cp == 0x7F or cp > 0xFFFF:
            continue
        if cp >= 0x80:
            try:
                b = chr(cp).encode(a.native or a.charset)
            except UnicodeError:
                continue
            if a.native and len(b) != 2:
                continue
        chars.append((cp, name))

    polys, bad = {}, 0
    for cp, name in chars:
        try:
            polys[cp] = contours(tt, name, unit)
        except ValueError:
            bad += 1
    if bad:
        print(f'{bad} glyphs are not on the {em}-pixel grid; skipped')
    # 寬字的高度 = em；找出讓最少點落在格子外的基線 / choose the baseline that clips least
    ys = [y for ps in polys.values() for pts in ps for x, y in pts]
    top = min(range(em // 2, em + 3), key=lambda t: sum(1 for y in ys if y > t or y < t - em))
    h = em
    if max(ys) - min(ys) > em:                  # 墨跡比 em 高（例如俐方體的下伸部）：格子跟著墨跡 / ink taller than the em
        top, h = max(ys), max(ys) - min(ys)
    # 寬字左邊共同的空白去掉，寬度跟著墨跡（俐方體：前進 13 像素，字身 x=1..12）
    # drop the common left bearing of wide glyphs and size them to the ink (Cubic 11: advance 13, body x=1..12)
    wx = [x for cp, ps in polys.items() if cp >= 0x80 for pts in ps for x, y in pts]
    dx = max(0, min(wx)) if wx else 0
    ww = max(em, max(wx) - dx) if wx else em
    hmtx = tt['hmtx']
    nw = max(math.ceil(hmtx[cmap[c]][0] / unit) for c in range(0x21, 0x7F) if c in cmap)
    rb = (max(ww, nw) + 7) // 8

    # 窄字左邊超出格子（例如俐方體的 j）就整個往右移 / narrow glyphs with a negative left bearing move right
    def shift(cp):
        if cp >= 0x80:
            return dx
        xs = [x for pts in polys[cp] for x, y in pts]
        return min(0, min(xs)) if xs else 0

    # 不能默默裁掉：每個字的墨跡都要在格子裡 / never clip silently: every glyph's ink must fit the cell
    clipped = []
    for cp, ps in polys.items():
        sx, width = shift(cp), (ww if cp >= 0x80 else nw)
        for pts in ps:
            if any(x - sx < 0 or x - sx > width or y > top or y < top - h for x, y in pts):
                clipped.append(cp)
                break
    if clipped:
        sys.exit(f'{len(clipped)} glyphs do not fit the {ww}x{h} cell (e.g. U+{clipped[0]:04X}); not converted')

    face = freetype.Face(a.font)
    face.set_pixel_sizes(0, em)
    glyphs, diff = [], 0
    for cp in sorted(polys):
        width, sx = (nw if cp < 0x80 else ww), shift(cp)
        face.load_char(chr(cp), freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_MONO | freetype.FT_LOAD_NO_HINTING)
        bm, g = face.glyph.bitmap, face.glyph
        rows = [0] * h
        for r in range(bm.rows):                           # FreeType 的結果 / FreeType's bitmap
            y = top - g.bitmap_top + r
            for c in range(bm.width):
                if bm.buffer[r * bm.pitch + c // 8] & (0x80 >> (c % 8)):
                    x = g.bitmap_left + c - sx
                    if 0 <= y < h and 0 <= x < width:
                        rows[y] |= 1 << (8 * rb - 1 - x)
        ref = scanfill([[(x - sx, y) for x, y in pts] for pts in polys[cp]], top, h, width, rb)   # 獨立重算 / independent rasterization
        if rows != ref:
            diff += 1
        key = cp
        if a.native and cp >= 0x80:
            b = chr(cp).encode(a.native)
            key = b[0] << 8 | b[1]
        glyphs.append((key, b''.join(r.to_bytes(rb, 'big') for r in ref)))
    if diff:
        sys.exit(f'{diff} glyphs differ between FreeType and the outline check: not a clean pixel font at {em} px')
    glyphs.sort()
    # ASCII 字寬表：前進寬度（像素），窄字被往右移的部分加回去；墨跡一定在寬度內
    # ASCII advance table: advance in pixels plus any right shift; the ink always fits
    adv = {}
    for c in range(0x20, 0x80):
        if c not in polys:
            adv[c] = nw
            continue
        sx = shift(c)
        xs = [x - sx for pts in polys[c] for x, y in pts]
        w = math.ceil(hmtx[cmap[c]][0] / unit) - sx if c in cmap else nw
        adv[c] = max(1, min(nw, max([w] + xs)))
    prop = not a.mono and len(set(adv[c] for c in range(0x21, 0x7F))) > 1
    table = bytes(adv[c] for c in range(0x20, 0x80)) if prop else b''
    flags = (1 if a.native else 0) | (2 if prop else 0)
    hdr = b'DIMEGLY2' + struct.pack('<IBBBBB', len(glyphs), ww, h, rb, flags, nw) + bytes(15) + table
    out = hdr + b''.join(struct.pack('<H', k) for k, _ in glyphs) + b''.join(g for _, g in glyphs)
    open(a.out, 'wb').write(out)
    print(f'{a.out}: {len(glyphs)} glyphs, {ww}x{h} (ASCII {nw} wide{", proportional " + str(min(table)) + "-" + str(max(table)) if prop else ""}), baseline {top}, left trim {dx}, '
          f'grid {unit}/{upm}, FreeType = outline check for all glyphs, {len(out)} bytes')


if __name__ == '__main__':
    main()
