#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""cjkfont.py - build a CJKFNT16 font (16x16 double-byte + optional 8x16 single-byte
overlay) for DOS display layers and mkhiifont.py.

【中文說明】產生 CJKFNT16 點陣字型檔。
  - 依編碼（--enc）列舉所有「前導位元組 x 第二位元組」組合，解碼成 Unicode，
    再從字型來源取 16x16 點陣，依 leadmap/trailmap 算出的位置存放。
  - 字型來源可以是 16 px 點陣風格的 TTF/OTF（用 Pillow 點陣化）、GNU Unifont
    的 .hex 或 BDF；--fallback 可指定補字來源，主字型缺字（依 cmap 判斷）時
    依序使用。
  - 半形字放在全形碼位時：框線、區塊字元左右拉寬讓線條相連，其他置中。
  - Shift_JIS 另外存一份單位元組「覆蓋字型」（半形片假名，--jisroman 時
    加上 5Ch=¥、7Eh=‾），DOS 顯示層用它取代 VGA ROM 的字形。
  - --check / --preview 檢查現有字型檔並輸出預覽 PNG。

Encodings (--enc):
  big5    CP950  lead A1-FE        trail 40-7E A1-FE   (FA40-FEFE: 造字區 user-defined; C6A1-C8D3 = ETEN)
  gb2312  CP936  lead A1-F7        trail A1-FE          (GB2312 / EUC-CN)
  euckr   CP949  lead A1-FE        trail A1-FE          (KS X 1001 / EUC-KR, precomposed only)
  sjis    CP932  lead 81-9F E0-FC  trail 40-7E 80-FC    (F040-FCFC left blank: 外字)
  hannom  5773   lead A1-A9 B0-ED  trail A1-FE          (越南漢喃，自訂編碼、實驗性；
                                                         對照表 data/hannom.txt，見 tools/mkhannom.py)
The glyph index is leadmap[lead] * cols + trailmap[trail], so a display layer needs no
per-encoding code: Shift_JIS is stored by SJIS bytes, no JIS row/cell maths at run time.

Glyph sources: --ttf/--otf (rasterised at 16 px), --hex (GNU Unifont .hex), --bdf.

File layout (little-endian)
  0000  8   'CJKFNT16'
  0008  1   version 2
  0009  1   cell width 16      000A 1 cell height 16      000B 1 bytes/glyph 32
  000C  2   code page (950/936/949/932)
  000E  2   cols  (number of valid trail bytes)
  0010  2   rows  (number of valid lead bytes)
  0012  2   flags  bit0 = single-byte overlay present
  0014  4   file offset of the double-byte glyphs
  0018  8   reserved
  0020  256 leadmap   (row index, FFh = not a lead byte)
  0120  256 trailmap  (col index, FFh = not a trail byte)
  0220  32  overlay bitmap: bit n set -> single-byte char n is replaced   [flags bit0]
  0240  4096 single-byte glyphs 256 x 16 bytes (only replaced ones used)  [flags bit0]
  ....      rows*cols glyphs, 32 bytes each (16 rows x 2 bytes, MSB = left)
"""
import argparse, os, struct, sys

import big5, hannom

# 還沒造字的造字區：方框裡寫 DIY，和 DTRE 的畫法相同
# user-defined codes without a glyph: a box reading DIY, drawn as DTRE does
DIY = [int(r.replace('.', '0').replace('#', '1'), 2) for r in '''
................
.#############..
.#...........#..
.#...........#..
.#.##..#.#.#.#..
.#.#.#.#.#.#.#..
.#.#.#.#.#.#.#..
.#.#.#.#..#..#..
.#.#.#.#..#..#..
.#.#.#.#..#..#..
.#.#.#.#..#..#..
.#.##..#..#..#..
.#...........#..
.#...........#..
.#############..
................'''.split()]

ENC = {
    'big5':   dict(cp=950, codec='big5eten', leads=[(0xA1, 0xFE)], trails=[(0x40, 0x7E), (0xA1, 0xFE)],
                   blank=lambda l, t: False),
    'gb2312': dict(cp=936, codec='gb2312', leads=[(0xA1, 0xF7)], trails=[(0xA1, 0xFE)],
                   blank=lambda l, t: False),
    'euckr':  dict(cp=949, codec='euc_kr', leads=[(0xA1, 0xFE)], trails=[(0xA1, 0xFE)],
                   blank=lambda l, t: False),
    'sjis':   dict(cp=932, codec='cp932', leads=[(0x81, 0x9F), (0xE0, 0xFC)],
                   trails=[(0x40, 0x7E), (0x80, 0xFC)], blank=lambda l, t: l >= 0xF0),
    'hannom': dict(cp=5773, codec='hannom', leads=[(0xA1, 0xA9), (0xB0, 0xED)], trails=[(0xA1, 0xFE)],
                   blank=lambda l, t: False),
}


def expand(ranges):
    """[(a, z), ...] -> 所有位元組值 / every byte value in the ranges"""
    return [b for a, z in ranges for b in range(a, z + 1)]


# ---------------------------------------------- 讀取字形 / glyph loaders
def widen(b8):
    """8 點寬 -> 16 點寬，每點變兩點（框線字元用）/ double every pixel"""
    v = 0
    for x in range(8):
        if b8 & (0x80 >> x):
            v |= 0xC000 >> (2 * x)
    return v


def half_to_full(cp, b8):
    """半形字形放進全形碼：框線和方塊拉寬以便相連，其他置中
    half-width glyph in a full-width code: box drawing/blocks are stretched so
    lines connect, everything else is centred"""
    return widen(b8) if 0x2500 <= cp <= 0x259F else b8 << 4


class _FlatPen:
    """把輪廓（含二次、三次曲線）攤平成折線 / flatten outlines into polygons"""
    def __new__(cls, gs):
        from fontTools.pens.basePen import BasePen

        class P(BasePen):
            def __init__(self, gs):
                super().__init__(gs)
                self.contours, self.cur = [], []

            def _moveTo(self, p):
                self.cur = [p]

            def _lineTo(self, p):
                self.cur.append(p)

            def _curveToOne(self, a, b, c):
                p0 = self.cur[-1]
                for i in range(1, 9):
                    t = i / 8; u = 1 - t
                    self.cur.append(tuple(u**3 * p0[k] + 3*u*u*t * a[k] + 3*u*t*t * b[k] + t**3 * c[k] for k in (0, 1)))

            def _qCurveToOne(self, a, b):
                p0 = self.cur[-1]
                for i in range(1, 9):
                    t = i / 8; u = 1 - t
                    self.cur.append(tuple(u*u * p0[k] + 2*u*t * a[k] + t*t * b[k] for k in (0, 1)))

            def _closePath(self):
                if len(self.cur) > 1:
                    self.contours.append(self.cur)
                self.cur = []
            _endPath = _closePath
        return P(gs)


class TTF:
    """TTF/OTF 來源：直接讀輪廓，在每個像素中心做「非零環繞」判斷（不經過 FreeType）。
    TrueType/OpenType source, rasterised exactly: every pixel centre is tested
    against the outline with the non-zero winding rule.

    為什麼不用 FreeType / Pillow：點陣風格的 TTF（每個點是一個正方形）邊緣剛好落在
    整數像素上，只要描繪原點有一點點小數位移，像素中心就會壓在邊緣上，FreeType 的
    單色模式會隨機取捨，造成筆畫粗細不一（夜照飛點陣字型16 就是這樣被轉壞的）。
    自己取樣就沒有這個問題，結果也完全可重現。
    Why not FreeType/Pillow: in pixel-square fonts the edges lie exactly on
    pixel boundaries; any sub-pixel origin shift puts pixel centres on the
    edges and mono rendering then drops or doubles strokes at random.

    baseline：基線在第幾列（預設 14）。sample=(dx,dy)：取樣點從像素中心再移
    (dx,dy) 像素，給點陣格線沒有對齊整數像素的字型用（如 DotGothic16）。
    cmap 用來判斷有沒有這個字，讓補字字型接手。
    baseline: row of the baseline, 14 by default.  sample=(dx,dy) moves the sampling point from the pixel centre,
    for dot fonts whose grid is not aligned to whole pixels, such as DotGothic16.  The cmap tells whether a character
    exists, so that a fallback font can step in."""
    def __init__(self, path, baseline=14, sample=None):
        from fontTools.ttLib import TTFont
        self.f = TTFont(path, fontNumber=0)
        self.gs = self.f.getGlyphSet()
        self.cmap = self.f.getBestCmap()
        self.upem = self.f['head'].unitsPerEm
        self.hmtx = self.f['hmtx']
        self.baseline = baseline
        self.dx, self.dy = sample or (0.0, 0.0)

    def has(self, ch):
        # 格式字元（如軟連字號 U+00AD）不畫：Unifont 對它們放的是「SHY」方框示意圖
        # format characters (e.g. soft hyphen) stay blank, as FreeType drew them
        import unicodedata
        return ord(ch) in self.cmap and unicodedata.category(ch) != 'Cf'

    # 把輪廓以 16 px 填成 16 列、寬 w 的點陣 / fill the outline at 16 px into 16 rows of width w
    def raster(self, ch, w):
        pen = _FlatPen(self.gs)
        self.gs[self.cmap[ord(ch)]].draw(pen)
        k = self.upem / 16.0
        edges = [(c[i][0], c[i][1], c[(i + 1) % len(c)][0], c[(i + 1) % len(c)][1])
                 for c in pen.contours for i in range(len(c))]
        edges = [e for e in edges if e[1] != e[3]]
        rows = []
        for py in range(16):
            Y = (self.baseline - (py + 0.5 + self.dy)) * k
            xs = sorted((x0 + (Y - y0) * (x1 - x0) / (y1 - y0), 1 if y1 > y0 else -1)
                        for x0, y0, x1, y1 in edges if (y0 <= Y < y1) or (y1 <= Y < y0))
            v = wind = i = 0
            for px in range(16):
                X = (px + 0.5 + self.dx) * k
                while i < len(xs) and xs[i][0] <= X:
                    wind += xs[i][1]; i += 1
                if wind:
                    v |= 0x8000 >> px
            rows.append(v)
        return rows

    # 字寬是不是半形 / is the advance half width?
    def half(self, ch):
        return self.hmtx[self.cmap[ord(ch)]][0] * 16.0 / self.upem <= 8.5

    def full(self, ch):                       # 16 列、每列 16 bit / 16 rows of 16 bits
        if not self.has(ch):
            return None
        rows = self.raster(ch, 16)
        if self.half(ch):
            rows = [half_to_full(ord(ch), v >> 8) for v in rows]
        return rows

    def narrow(self, ch):                     # 16 列、每列 8 bit / 16 rows of 8 bits
        return [v >> 8 for v in self.raster(ch, 8)] if self.has(ch) else None


class Chain:
    """主字型 + 補字字型：取第一個有字形的來源，並統計各來源用了幾個字。
    Main font + fallbacks: the first source with a glyph wins (counts kept)."""
    """依序找，第一個有這個字的字型就用它 / first source that has the glyph wins (e.g. a style font + Unifont fallback)"""
    def __init__(self, *srcs, skip=()):
        self.srcs = srcs
        self.used = [0] * len(srcs)
        self.skip = skip                      # [(lo, hi)]: code points taken from the fallbacks
                                              # 這些碼位不用主字型（例如框線要能相連）

    def _get(self, m, ch):
        first = 1 if any(lo <= ord(ch) <= hi for lo, hi in self.skip) else 0
        for i, s in enumerate(self.srcs[first:], first):
            g = getattr(s, m)(ch)
            if g and any(g):
                self.used[i] += 1
                return g
        return None

    def full(self, ch):
        return self._get('full', ch)

    def narrow(self, ch):
        return self._get('narrow', ch)


class HexFont:
    """GNU Unifont .hex：每行「碼位:十六進位點陣」，32 位數 = 8x16、64 位數 = 16x16。
    GNU Unifont .hex: 'codepoint:hex', 32 digits = 8x16, 64 digits = 16x16."""
    def __init__(self, path):
        self.g = {}
        for line in open(path, encoding='ascii', errors='ignore'):
            if ':' in line:
                cp, h = line.strip().split(':', 1)
                self.g[int(cp, 16)] = h

    def full(self, ch):
        h = self.g.get(ord(ch))
        if not h:
            return None
        if len(h) == 64:
            return [int(h[i:i + 4], 16) for i in range(0, 64, 4)]
        return [half_to_full(ord(ch), int(h[i:i + 2], 16)) for i in range(0, 32, 2)]

    def narrow(self, ch):
        h = self.g.get(ord(ch))
        if not h:
            return None
        if len(h) == 32:
            return [int(h[i:i + 2], 16) for i in range(0, 32, 2)]
        return [int(h[i:i + 4], 16) >> 8 for i in range(0, 64, 4)]


class BDF:
    """BDF 點陣字型：依 BBX 位移把字形放進 16x16 格子（基線第 14 列）。
    BDF bitmap font, glyphs placed in the 16x16 cell by their BBX offsets."""
    def __init__(self, path):
        self.g, asc, cur, rows = {}, 14, None, None
        for line in open(path, encoding='latin-1'):
            w = line.split()
            if not w:
                continue
            if w[0] == 'FONT_ASCENT':
                asc = int(w[1])
            elif w[0] == 'ENCODING':
                cur = {'cp': int(w[1])}
            elif w[0] == 'BBX' and cur is not None:
                cur['bbx'] = tuple(int(x) for x in w[1:5])
            elif w[0] == 'BITMAP' and cur is not None:
                rows = []
            elif w[0] == 'ENDCHAR' and cur is not None:
                bw, bh, bx, by = cur.get('bbx', (16, 16, 0, -2))
                cell, top = [0] * 16, asc - (by + bh)
                ink = [r for r, hx in enumerate(rows or []) if int(hx, 16)]
                if ink and (top + ink[0] < 0 or top + ink[-1] > 15) and ink[-1] - ink[0] < 16:
                    # ink outside the 16-row cell (e.g. tall brackets in WenQuanYi Unibit):
                    # shift the glyph just enough to keep every row of ink
                    # 墨跡超出 16 列（例如文泉驛 Unibit 的長括號）：最小幅度上下平移，不裁掉筆畫
                    top = -ink[0] if top + ink[0] < 0 else 15 - ink[-1]
                for r, hx in enumerate(rows or []):
                    y = top + r
                    if 0 <= y < 16:
                        nb = len(hx) * 4
                        v = int(hx, 16)
                        v = v << (16 - nb) if nb <= 16 else v >> (nb - 16)
                        cell[y] = ((v >> bx) if bx >= 0 else (v << -bx)) & 0xFFFF
                self.g[cur['cp']] = (cell, bw + max(bx, 0) <= 8)
                cur, rows = None, None
            elif rows is not None:
                rows.append(w[0])

    def full(self, ch):
        e = self.g.get(ord(ch))
        if not e:
            return None
        cell, half = e
        return [half_to_full(ord(ch), v >> 8) for v in cell] if half else cell

    def narrow(self, ch):
        e = self.g.get(ord(ch))
        return [v >> 8 for v in e[0]] if e else None


# ------------------------------------------------------------ build
def build(enc, src, out, jisroman=False, user=None):
    """寫出字型檔：表頭、leadmap/trailmap、（Shift_JIS）覆蓋字型、全部字形。
    造字區／外字區（blank）與解碼失敗的碼位留白，顯示層可畫成空心方框。
    Write header, maps, (Shift_JIS) overlay and all glyphs; user-defined
    areas and undecodable codes stay blank (a display layer may show a hollow box)."""
    e = ENC[enc]
    leads, trails = expand(e['leads']), expand(e['trails'])
    leadmap = bytearray([0xFF] * 256)
    trailmap = bytearray([0xFF] * 256)
    for i, b in enumerate(leads):
        leadmap[b] = i
    for i, b in enumerate(trails):
        trailmap[b] = i
    rows, cols = len(leads), len(trails)

    # 單位元組區：Shift_JIS 半形片假名 / single-byte overlay: Shift_JIS half-width katakana (+ JIS-Roman yen/overline)
    overlay = None
    if enc == 'sjis':
        bitmap = bytearray(32)
        glyphs = bytearray(4096)
        chars = {b: bytes([b]).decode('cp932') for b in range(0xA1, 0xE0)}
        if jisroman:
            chars[0x5C] = '¥'
            chars[0x7E] = '‾'
        for b, ch in chars.items():
            g = src.narrow(ch)
            if g and any(g):
                bitmap[b >> 3] |= 1 << (b & 7)
                glyphs[b * 16:b * 16 + 16] = bytes(g)
        overlay = bytes(bitmap) + bytes(glyphs)

    goff = 0x220 + (len(overlay) if overlay else 0)
    data = bytearray(rows * cols * 32)
    have = miss = mine = 0
    for lead in leads:
        for trail in trails:
            if e['blank'](lead, trail):
                continue
            try:
                ch = bytes([lead, trail]).decode(e['codec'])
            except UnicodeDecodeError:
                continue
            if len(ch) != 1:
                continue
            if e['cp'] == 950 and 0xE000 <= ord(ch) < 0xF900:          # 造字區：只用 --user 的字形 / user-defined
                g = user.full(ch) if user else None
                mine += bool(g and any(g))
                g = g if g and any(g) else DIY
            else:
                g = src.full(ch)
            if not g or not any(g):
                miss += 1
                continue
            o = (leadmap[lead] * cols + trailmap[trail]) * 32
            for y, v in enumerate(g):
                data[o + 2 * y] = v >> 8
                data[o + 2 * y + 1] = v & 0xFF
            have += 1
    hdr = b'CJKFNT16' + bytes([2, 16, 16, 32]) + struct.pack(
        '<HHHHI', e['cp'], cols, rows, 1 if overlay else 0, goff) + bytes(8)
    assert len(hdr) == 0x20
    with open(out, 'wb') as f:
        f.write(hdr + leadmap + trailmap + (overlay or b'') + data)
    print(f'{out}: {enc} cp{e["cp"]}  {rows}x{cols} slots, {have} glyphs, {miss} codes without glyph, '
          f'{goff + len(data)} bytes' + (f', {mine} user-defined' if user else ''))


def patch(font, user, out):
    """把自己造的字放進現有的 Big5 字型，其他字不動。
    Put user-defined characters into an existing Big5 font; the rest is unchanged."""
    d = bytearray(open(font, 'rb').read())
    if d[:8] != b'CJKFNT16' or struct.unpack_from('<H', d, 0x0C)[0] != 950:
        sys.exit(f'{font}: not a Big5 CJKFNT16 font')
    cols, = struct.unpack_from('<H', d, 0x0E)
    goff, = struct.unpack_from('<I', d, 0x14)
    n = 0
    for i, c in enumerate(big5.UDA):
        g = user.full(chr(0xE000 + i))
        if g and any(g):
            struct.pack_into('>16H', d, goff + (d[0x20 + (c >> 8)] * cols + d[0x120 + (c & 255)]) * 32, *g)
            n += 1
    if not n:
        sys.exit('no glyph at U+E000-E310 in the user file')
    open(out, 'wb').write(d)
    print(f'{out}: {n} user-defined characters')


# ------------------------------------------------------------ preview
def preview(path, png, text):
    """用字型檔本身（不是原始字型）畫出 text，檢查轉換結果；單位元組用簡單的
    8x16 替代字形（灰色方塊）。
    Draw text from the converted file, not the original font, to check the result; single bytes appear as grey
    8x16 boxes."""
    from PIL import Image
    b = open(path, 'rb').read()
    assert b[:8] == b'CJKFNT16', 'not a CJKFNT16 file'
    cp, cols, rows, flags, goff = struct.unpack('<HHHHI', b[12:24])
    leadmap, trailmap = b[0x20:0x120], b[0x120:0x220]
    codec = {950: 'big5eten', 936: 'gb2312', 949: 'euc_kr', 932: 'cp932', 5773: 'hannom'}[cp]
    raw = text.encode(codec, errors='replace')
    lines, cur, i = [], [], 0
    while i < len(raw):
        c = raw[i]
        if c == 0x0A:
            lines.append(cur); cur = []; i += 1; continue
        if i + 1 < len(raw) and leadmap[c] != 0xFF and trailmap[raw[i + 1]] != 0xFF:
            o = goff + (leadmap[c] * cols + trailmap[raw[i + 1]]) * 32
            g = [(b[o + 2 * y] << 8) | b[o + 2 * y + 1] for y in range(16)]
            cur.append((16, g)); i += 2
        else:
            g = None
            if flags & 1 and b[0x220 + (c >> 3)] & (1 << (c & 7)):
                g = [b[0x240 + c * 16 + y] << 8 for y in range(16)]
            cur.append((8, g)); i += 1
    lines.append(cur)
    W = max(sum(w for w, _ in l) for l in lines)
    im = Image.new('L', (W, 18 * len(lines)), 255)
    px = im.load()
    for ly, l in enumerate(lines):
        x0 = 0
        for w, g in l:
            if g is None:
                for y in range(4, 12):            # 單位元組用 VGA ROM 的字：畫灰框 / single byte from VGA ROM: grey box
                    for x in range(1, 7):
                        px[x0 + x, ly * 18 + y] = 200
            else:
                for y, v in enumerate(g):
                    for x in range(w):
                        if v & (0x8000 >> x):
                            px[x0 + x, ly * 18 + y] = 0
            x0 += w
    im.resize((im.width * 3, im.height * 3), Image.NEAREST).save(png)
    print('preview ->', png)


SAMPLES = {
    'big5': '正體中文顯示測試：倉頡注音　┌─┬─┐\n齊鬱龜鑿碁銹裏　【英數】【全形】',
    'gb2312': '简体中文显示测试：拼音五笔　┌─┬─┐\n国际标准汉字编码　【英文】【全角】',
    'euckr': '한국어 표시 시험：가나다라마바사　┌─┬─┐\n韓國語 漢字 混用　【영문】【전각】',
    'sjis': '日本語表示テスト：ひらがな・カタカナ　┌─┬─┐\n半角ｶﾀｶﾅ ﾃｽﾄ　漢字変換　【英数】【全角】',
    'hannom': '𠄩 hai  𠄳 kep  仉 ke　┌─┬─┐\n南國山河南帝居　【漢喃】【喃字】',
}


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--enc', choices=ENC, default='big5')
    g = ap.add_mutually_exclusive_group()
    g.add_argument('--ttf', '--otf', dest='ttf')
    g.add_argument('--hex')
    g.add_argument('--bdf')
    g.add_argument('--patch', metavar='FONT', help='add the --user characters to an existing Big5 .FNT')
    g.add_argument('--check', help='only preview an existing font')
    ap.add_argument('--baseline', type=int, default=14)
    ap.add_argument('--sample', help='DX,DY: grid-sample a dot font (see TTF)')
    ap.add_argument('--fallback-range', action='append', default=[],
                    help='LO-HI (hex): take these code points from the fallback, e.g. 2500-257F box drawing')
    ap.add_argument('--fallback', action='append', default=[],
                    help='TTF/OTF/.hex/.bdf used for glyphs the main font lacks (repeatable)')
    ap.add_argument('--user', metavar='BDF', help='Big5 user-defined characters: BDF or .hex, U+E000 = FA40 ... U+E310 = FEFE')
    ap.add_argument('--jisroman', action='store_true', help='sjis: show 5Ch as yen, 7Eh as overline')
    ap.add_argument('-o', '--out')
    ap.add_argument('--preview')
    ap.add_argument('--text')
    a = ap.parse_args()
    hannom.register()
    big5.register()
    out = a.check or a.out or {'big5': 'B5_16.FNT', 'gb2312': 'GB_16.FNT',
                               'euckr': 'KS_16.FNT', 'sjis': 'JIS_16.FNT', 'hannom': 'VN_16.FNT'}[a.enc]
    user = None
    if a.user:
        user = HexFont(a.user) if a.user.lower().endswith('.hex') else BDF(a.user)
    if a.patch:
        if not user:
            ap.error('--patch needs --user')
        out = a.out or a.patch
        patch(a.patch, user, out)
    elif not a.check:
        src = TTF(a.ttf, a.baseline, tuple(map(float, a.sample.split(','))) if a.sample else None) if a.ttf else HexFont(a.hex) if a.hex else BDF(a.bdf) if a.bdf else None
        if src is None:
            ap.error('need --ttf, --hex, --bdf or --check')
        if a.fallback:
            def load(p):
                q = p.lower()
                return HexFont(p) if q.endswith('.hex') else BDF(p) if q.endswith('.bdf') else TTF(p, a.baseline)
            skip = [tuple(int(v, 16) for v in r.split('-')) for r in a.fallback_range]
            src = Chain(src, *[load(p) for p in a.fallback], skip=skip)
        build(a.enc, src, out, a.jisroman, user)
        if a.fallback:
            print('glyphs per source:', src.used)
    if a.preview:
        preview(out, a.preview, (a.text or SAMPLES[a.enc]).replace('\\n', '\n'))


if __name__ == '__main__':
    main()
