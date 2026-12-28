#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""udatest.py - 造字區：用自己的 .cin 打出造字、把字形放進字型 / user-defined characters end to end

  python3 tests/udatest.py build/dimehost build/cp/CP950.DTB [B5_16.FNT]
"""
import os, struct, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import big5, cjkfont, mkhiifont
big5.register()
host, cp950 = sys.argv[1:3]
font = sys.argv[3] if len(sys.argv) > 3 else ''
glytest = os.path.join(ROOT, 'build', 'glytest')
glytest = glytest if os.path.exists(glytest) else ''
fails = 0


# 印出一項結果並累計失敗數 / print one result and count failures
def check(what, ok, more=''):
    global fails
    fails += not ok
    print(('ok    ' if ok else 'FAIL  ') + what + ('' if ok else f'  {more}'))


# 執行 tools/ 裡的一個工具 / run one of the tools
def tool(name, *args):
    subprocess.run([sys.executable, os.path.join(ROOT, 'tools', name), *args], check=True, stdout=subprocess.DEVNULL)


with tempfile.TemporaryDirectory() as t:
    cin, dtb = t + '/MY.CIN', t + '/MY.DTB'
    with open(cin, 'w', encoding='utf-8') as f:
        f.write('%ename my\n%cname 造字\n%selkey 1234567890\n%keyname begin\na A\nb B\n%keyname end\n'
                '%chardef begin\na \ue000\nb \ue310\nab \ue311\n%chardef end\n')
    for order in ((), ('--be',)):
        tool('dimec.py', *order, 'cin', cin, '--charset', 'big5eten', '-o', dtb)
        for key, want in ((0x1E61, '\ue000'), (0x3062, '\ue310')):
            out = subprocess.run([host, '--cp', cp950, dtb], input=f'K {key:04X} 0\nK 3920 0\n', capture_output=True, text=True).stdout
            check(f'typed U+{ord(want):04X} {" ".join(order)}', f'OUT {want}' in out, ascii(out))
        check('a character outside FA40-FEFE is left out', '\ue311'.encode('utf-16-be' if order else 'utf-16-le') not in open(dtb, 'rb').read())

    if font:
        x = [1 << i | 0x8000 >> i for i in range(16)]
        with open(t + '/my.bdf', 'w') as f:
            f.write('STARTFONT 2.1\nFONT_ASCENT 14\nFONT_DESCENT 2\nSTARTCHAR my\nENCODING 57344\nBBX 16 16 0 -2\nBITMAP\n'
                    + ''.join(f'{r:04X}\n' for r in x) + 'ENDCHAR\nENDFONT\n')
        tool('cjkfont.py', '--patch', font, '--user', t + '/my.bdf', '-o', t + '/MY.FNT')
        a, b = open(font, 'rb').read(), open(t + '/MY.FNT', 'rb').read()
        s = struct.unpack_from('<I', a, 0x14)[0] + (a[0x20 + 0xFA] * struct.unpack_from('<H', a, 0x0E)[0] + a[0x120 + 0x40]) * 32
        check('--patch changes one glyph', len(a) == len(b) and a[:s] == b[:s] and a[s + 32:] == b[s + 32:] and b[s:s + 32] == struct.pack('>16H', *x))
        check('an empty place shows DIY', a[s:s + 32] == struct.pack('>16H', *cjkfont.DIY))
        ga, gb = dict(mkhiifont.glyphs(font)), dict(mkhiifont.glyphs(t + '/MY.FNT'))
        if glytest:
            tool('mkhiifont.py', '--epoc', t + '/MY.FNT', '-o', t + '/G.BIN')
            out = subprocess.run([glytest, t + '/G.BIN', 'e000', 'e001', 'f900'], capture_output=True, text=True).stdout.split('\n')
            check('DIME draws its own glyph, DIY and nothing', out[1:4] == ['G e000 ' + struct.pack('>16H', *x).hex().upper(),
                  'G e001 DIY ' + struct.pack('>16H', *cjkfont.DIY).hex().upper(), 'G f900 -'], out)
        check('UEFI/EPOC/Palm glyph files take only drawn characters', not any(0xE000 <= c < 0xF900 for c in ga) and set(gb) - set(ga) == {0xE000})
sys.exit(1 if fails else 0)
