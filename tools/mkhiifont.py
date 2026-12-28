#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""mkhiifont.py - CJKFNT16 點陣字型 -> UEFI HII 簡易字型套件（FONT.HPK）.

Two outputs: a UEFI HII simple font package (default), or with --epoc the
DIMEGLY1 file used by the EPOC FEP (frontends/epoc): "DIMEGLY1", u32 count,
u32 0, count x u16 LE code points (sorted), count x 32-byte 16x16 glyphs.

【中文說明】UEFI 韌體的文字主控台只帶 ASCII 等窄字的字形，畫不出中日韓文字。這個工具把
16x16 點陣字型（CJKFNT16，見 tools/cjkfont.py）轉成 HII 的
「簡易字型套件」（EFI_HII_SIMPLE_FONT_PACKAGE，寬字 16x19），UEFIME 載入時會用
HII Database 的 NewPackageList 登錄，主控台就能顯示。
Converts CJKFNT16 bitmap fonts into a UEFI HII simple font package list
(wide 16x19 glyphs) that UEFIME registers at load time, because the text console of UEFI firmware has only
narrow glyphs such as ASCII.  With several fonts the first one that has a character wins.  Glyphs get one blank
row above and two below.
兩種輸出：預設是 UEFI HII 簡易字型套件，加 --epoc 則是 EPOC FEP 用的 DIMEGLY1（格式見上）。

  python3 mkhiifont.py B5_16.FNT GB_16.FNT JIS_16.FNT KS_16.FNT -o FONT.HPK
多個字型時，同一個字以前面的為準。字形上面留 1 列、下面留 2 列空白（16 -> 19）。
字型的授權依來源字型（見 NOTICE）。

套件格式（UEFI 規格 33.3）/ layout:
  EFI_HII_PACKAGE_LIST_HEADER: GUID(16) + u32 總長
  簡易字型套件：u32 標頭（長度 24 位元 | 種類 07h << 24）+ u16 窄字數 + u16 寬字數，
               寬字每個 44 位元組：u16 碼位, u8 屬性（02h = 寬字）, u8 左半[19], u8 右半[19], u8 補齊[3]
  結束套件：u32（長度 4 | 種類 DFh << 24）
"""
import argparse, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import big5, hannom
from cjkfont import DIY as _DIY

DIY = struct.pack('>16H', *_DIY)
CODECS = {950: 'big5eten', 936: 'gb2312', 932: 'cp932', 949: 'euc_kr', 5773: 'hannom'}
GUID = bytes.fromhex('3b9a0c8de2517a4c9b4e6d696d65666e')      # 任意固定值 / arbitrary


# 逐字讀出 CJKFNT16 字型 / yield the glyphs of a CJKFNT16 font
def glyphs(path, native=False):
    b = open(path, 'rb').read()
    if b[:8] != b'CJKFNT16':
        sys.exit(f'{path}: not a CJKFNT16 font')
    cp, cols, rows, flags, goff = struct.unpack_from('<HHHHI', b, 0x0C)
    codec = CODECS[cp]
    lead, trail = b[0x20:0x120], b[0x120:0x220]
    for l in range(256):
        if lead[l] == 0xFF:
            continue
        for t in range(256):
            if trail[t] == 0xFF:
                continue
            try:
                ch = bytes([l, t]).decode(codec)
            except UnicodeError:
                continue
            if len(ch) != 1 or ord(ch) > 0xFFFF or ord(ch) < 0x80:
                continue
            i = lead[l] * cols + trail[t]
            g = b[goff + 32 * i: goff + 32 * i + 32]
            if g == DIY and 0xE000 <= ord(ch) < 0xF900:         # 還沒造的字不收 / skip characters not yet drawn
                continue
            if len(g) == 32 and any(g):
                yield (l << 8 | t) if native else ord(ch), g


# 寫出 HII 套件或 DIMEGLY1 / write HII packages or DIMEGLY1
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('fonts', nargs='+')
    ap.add_argument('-o', '--out', required=True)
    ap.add_argument('--epoc', action='store_true',
                    help='write DIMEGLY1 (EPOC FEP): magic, u32 count, u32 0, u16 LE code points, 32-byte glyphs')
    ap.add_argument('--native', action='store_true',
                    help='with --epoc: key glyphs by the font\'s own DBCS code (lead<<8|trail, PalmOS) instead of Unicode')
    a = ap.parse_args()
    hannom.register()
    big5.register()
    seen = {}
    for f in a.fonts:
        for cp, g in glyphs(f, a.native):
            seen.setdefault(cp, g)
    items = sorted(seen.items())
    if a.epoc:                                          # EPOC 前端用的簡單格式 / for frontends/epoc
        out = b'DIMEGLY1' + struct.pack('<II', len(items), 0)
        out += b''.join(struct.pack('<H', cp) for cp, g in items) + b''.join(g for cp, g in items)
        open(a.out, 'wb').write(out)
        print(f'{a.out}: {len(items)} glyphs, {len(out)} bytes')
        return
    pkgs = []
    for start in range(0, len(items), 65535):           # 每個套件最多 65535 個寬字 / at most 65535 wide glyphs a package
        chunk = items[start:start + 65535]
        body = bytearray(struct.pack('<HH', 0, len(chunk)))
        for cp, g in chunk:
            left = [0] + [g[2 * r] for r in range(16)] + [0, 0]
            right = [0] + [g[2 * r + 1] for r in range(16)] + [0, 0]
            body += struct.pack('<HB', cp, 0x02) + bytes(left) + bytes(right) + bytes(3)
        pkgs.append(struct.pack('<I', (len(body) + 4) | (0x07 << 24)) + body)
    end = struct.pack('<I', 4 | (0xDF << 24))
    data = b''.join(pkgs) + end
    out = GUID + struct.pack('<I', 20 + len(data)) + data
    open(a.out, 'wb').write(out)
    print(f'{a.out}: {len(items)} wide glyphs, {len(out)} bytes')


if __name__ == '__main__':
    main()
