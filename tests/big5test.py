#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""big5test.py - Big5 的倚天擴充區 / the ETEN extension of Big5

  python3 tests/big5test.py build/cp/CP950.DTB [B5_16.FNT ...]

對照的是寫死的已知字碼，不靠 tools/big5.py 自己 / checked against fixed, known codes.
"""
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import big5
big5.register()
KNOWN = {'①': 0xC6A1, '⑩': 0xC6AA, '⑴': 0xC6AB, 'ⅰ': 0xC6B5, '丶': 0xC6BF, '癶': 0xC6D5, '々': 0xC6E0, 'ー': 0xC6E3,
         'ぁ': 0xC6E7, 'ん': 0xC77A, 'ァ': 0xC77B, 'ヶ': 0xC7F2, 'А': 0xC7F3, 'я': 0xC875, '℡': 0xC8D3,
         '一': 0xA440, '籲': 0xC67E, '碁': 0xF9D6, '裏': 0xF9D8, '〃': 0xA1B2}   # 後面幾個不該變 / must not move
fails = 0


# 印出一項結果並累計失敗數 / print one result and count failures
def check(what, bad):
    global fails
    fails += bool(bad)
    print('FAIL ' if bad else 'ok   ', what, bad or '')


check('codec', [c for c, n in KNOWN.items() if c.encode('big5eten') != n.to_bytes(2, 'big')])
check('decode duplicates', [hex(n) for n, c in ((0xC6DE, '〃'), (0xC6DF, '仝'), (0xC6CD, '幺')) if n.to_bytes(2, 'big').decode('big5eten') != c])
LEADS, TRAILS = range(0xA1, 0xFF), [*range(0x40, 0x7F), *range(0xA1, 0xFF)]


# 解一個字碼，沒有定義是空字串 / decode one code, empty if undefined
def strict(l, t):
    try: return bytes([l, t]).decode('big5eten')
    except UnicodeDecodeError: return ''


check('no two-byte code decodes to ASCII', [hex(l << 8 | t) for l in LEADS for t in TRAILS if '' < strict(l, t) < '\x80'][:8])
UDA = [l << 8 | t for l in range(0xFA, 0xFF) for t in TRAILS]
check('FA40-FEFE are U+E000-E310 in order, both ways', [hex(c) for i, c in enumerate(UDA) if len(UDA) != 785
      or strict(c >> 8, c & 255) != chr(0xE000 + i) or chr(0xE000 + i).encode('big5eten') != c.to_bytes(2, 'big')][:8])
b = open(sys.argv[1], 'rb').read()
e = '>' if b[6] else '<'
n, off = struct.unpack_from(e + 'II', b, 16)
table = dict(struct.unpack_from(e + 'IH', b, off + 6 * i) for i in range(n))
check(f'{os.path.basename(sys.argv[1])}: {n} characters', [(c, hex(table.get(ord(c), 0))) for c, v in KNOWN.items() if table.get(ord(c)) != v])
check('user-defined characters in the table', [hex(c) for i, c in enumerate(UDA) if table.get(0xE000 + i) != c][:8])
common = [c for c in map(chr, range(0x4E00, 0xA000)) if 0xA440 <= int.from_bytes(c.encode('cp950', 'ignore'), 'big') <= 0xF9FE
          and not 0xC6A1 <= int.from_bytes(c.encode('cp950'), 'big') <= 0xC8FE]
check(f'{len(common)} hanzi keep the code of cp950', [c for c in common if table.get(ord(c)) != int.from_bytes(c.encode('cp950'), 'big')])
sys.exit(1 if fails else 0)
