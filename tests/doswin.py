#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""doswin.py - DOSIME 的 Windows 模式：自動偵測、26 列、切換模式後恢復、卸載
               Windows mode of the DOS frontend: detection, 26 rows, recovery after a mode set, unloading

中文版 Windows 9x 的 DOS 視窗自己會顯示 Big5，所以不需要顯示層。這裡只是模擬器，不是真的 Windows。
Chinese Windows 9x shows Big5 in a DOS window by itself, so no display layer is needed.  This runs in
an emulator, not in Windows.
"""
import os, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D

COM = os.path.join(ROOT, 'build', 'dos', 'DOSIME.COM')
FILES = {'C:\\BPMF\\PHRASE.DTB': D.table_path('PHRASE'), 'C:\\BPMF\\ASSOC.DTB': D.table_path('ASSOC'),
         'C:\\BPMF\\CP950.DTB': os.path.join(ROOT, 'build', 'cp', 'CP950.DTB')}
ENTER, ESC, SHIFT_SPACE = (0x1C0D, 0), (0x011B, 0), (0x3920, 2)
ROW26 = 0xB8000 + 0xFA0
fails = 0


# 印出一項結果並累計失敗數 / print one result and count failures
def check(name, ok, info=''):
    global fails
    fails += not ok
    print(f'{"ok  " if ok else "FAIL"} {name} {info}')


# 模擬的 Windows 版本 / an emulated Windows version
def pc_for(win=0, ntvdm=False):
    pc = D.new_pc(dict(FILES), None)
    pc.win, pc.ntvdm = win, ntvdm
    return pc


# 載入 DOSIME，傳回訊息 / load DOSIME and return its messages
def load(pc, seg=0x2000, tail=b''):
    pc.out.clear()
    pc.run(pc.load_com(COM, seg, env_prog=b'C:\\BPMF\\DOSIME.COM', tail=tail))
    return ' '.join(m.strip() for m in pc.out)


# 打字並傳回程式收到的文字 / type and return the text received
def typing(pc, seq, seg=0x5000):
    pc.keys = list(seq)
    return D.load_tk(pc, seg).decode('cp950', 'replace')


crtc = lambda pc: (pc.crtc[0x09], pc.crtc[0x12])
bar = lambda pc: pc.rd(ROW26, 160)[0::2].decode('cp950', 'replace').rstrip()
keys = lambda s: [D.k(c) for c in s]

m = load(pc_for())
check('no display layer, no Windows: refuses', 'Windows mode (' not in m and 'DTRE' in m)

for name, pc in (('Windows 9x', pc_for(win=4)), ('NTVDM', pc_for(ntvdm=True))):
    vec = pc.rd(0x40, 4), pc.rd(0x58, 4)
    m = load(pc)
    check(f'{name}: detected, 26 rows', 'Windows mode' in m and crtc(pc) == (0x4E, 0x85) and bar(pc) == '【注音】', f'{crtc(pc)} {bar(pc)}')
    out = typing(pc, keys('w96j0 bp6') + [ENTER, ESC])
    check(f'{name}: types Big5', out == '台灣人', out)
    with tempfile.NamedTemporaryFile(suffix='.COM', delete=False) as f:
        f.write(bytes.fromhex('b80300cd10b8004ccd21'))                  # 小程式：設定文字模式 / a tiny program: mov ax,3; int 10h
    pc.uc.mem_write(ROW26, b'X\x07' * 80)
    pc.run(pc.load_com(f.name, 0x6000, env_prog=b'C:\\MODE3.COM'))
    os.unlink(f.name)
    check(f'{name}: back after a program sets mode 3', crtc(pc) == (0x4E, 0x85) and bar(pc).startswith('【'))
    load(pc, 0x6800, b' /U')
    check(f'{name}: /U restores the screen and vectors', crtc(pc) == (0x4F, 0x8F) and not bar(pc) and (pc.rd(0x40, 4), pc.rd(0x58, 4)) == vec)

pc = pc_for()
load(pc, tail=b' /W /T')
seen = []
typing(pc, [SHIFT_SPACE, lambda p: (seen.append(bar(p)), None)[1], SHIFT_SPACE, lambda p: (seen.append(bar(p)), None)[1]])
check('/W /T: Shift+Space switches', seen == ['【英數】', '【注音】'], seen)

pc = pc_for(win=4)
load(pc)
pc.uc.mem_write(0x449, b'\x04')                                         # CGA 320x200
pc.uc.mem_write(ROW26, b'\x55' * 160)
typing(pc, keys('w96j0 ') + [ENTER])
check('graphics mode: the screen is not touched', pc.rd(ROW26, 160) == b'\x55' * 160)
print('all ok' if not fails else f'{fails} failures')
sys.exit(1 if fails else 0)
