#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""dos3life.py - DOSIME 3 的載入、學習、/S 存檔、/U 卸載、重新載入、Windows 模式.

【中文說明】在模擬器（tests/pcemu）裡測試 DOSIME 3（build/dos/DOSIME.COM）整個生命週期：
  1. 載入（顯示層 + 注音 + 聯想），選「臺灣」學起來；
  2. /S 把學習表寫成 DIME.USR，檢查內容；
  3. /U 卸載（再存一次），INT 16h 要還原；
  4. 帶著 DIME.USR 重新載入，打同樣的讀音應該直接出現「臺灣」；
  5. /W Windows 模式（沒有顯示層，80x25 文字畫面，第 26 列）。
The whole life of DOSIME 3 in the emulator: load and learn a word, save it with /S and check the file, unload
with /U and see INT 16h restored, reload and find the word chosen at once, and run in Windows mode with /W.

  python3 tests/dos3life.py
"""
import os, struct, sys, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D


# 依序執行上面五項 / run the five steps above
def main():
    com = os.path.join(ROOT, 'build', 'dos', 'DOSIME.COM')
    files = {'C:\\BPMF\\PHRASE.DTB': D.table_path('PHRASE'), 'C:\\BPMF\\ASSOC.DTB': D.table_path('ASSOC'),
             'C:\\BPMF\\CP950.DTB': os.path.join(ROOT, 'build', 'cp', 'CP950.DTB')}
    fails = 0

    # 印出一項結果並累計失敗數 / print one result and count failures
    def check(name, ok, info=''):
        nonlocal fails
        fails += not ok
        print(f'{"ok  " if ok else "FAIL"} {name} {info}')

    # 第 26 列的文字 / the text of row 26
    def bar(pc):
        return pc.rd(0xB8000 + 0xFA0, 160)[0::2].decode('cp950', 'replace').rstrip()

    # 送按鍵給測試程式，傳回它收到的文字 / type into the test program and return what it received
    def typing(pc, seq, seg=0x5000):
        pc.keys = list(seq)
        return D.load_tk(pc, seg).decode('cp950', 'replace')

    k, keys = D.k, lambda s: [D.k(c) for c in s]
    DOWN, ENTER, ESC = (0x5000, 0), (0x1C0D, 0), (0x011B, 0)

    # 0. 造字：送出 Big5 FA40 / a user-defined character goes out as FA40
    with tempfile.TemporaryDirectory() as t:
        with open(t + '/my.cin', 'w', encoding='utf-8') as f:
            f.write('%ename my\n%cname 造字\n%keyname begin\na A\n%keyname end\n%chardef begin\na \ue000\n%chardef end\n')
        subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'dimec.py'), 'cin', t + '/my.cin', '--charset', 'big5eten', '-o', t + '/MY.DTB'],
                       check=True, stdout=subprocess.DEVNULL)
        pc = D.new_pc({**files, 'C:\\BPMF\\MY.DTB': t + '/MY.DTB'})
        pc.run(pc.load_com(com, 0x2000, env_prog=b'C:\\BPMF\\DOSIME.COM', tail=b' /N C:\\BPMF\\MY.DTB'))
        pc.keys = keys('a ') + [ESC]
        raw = D.load_tk(pc, 0x5000)
        check('user-defined character FA40', raw == b'\xfa\x40\x1b', raw)

    # 1. 載入、學習 / load and learn
    pc = D.new_pc(dict(files))
    pc.run(pc.load_com(com, 0x2000, env_prog=b'C:\\BPMF\\DOSIME.COM'))
    # 「臺灣」前面的選字鍵 / the selection key in front of 臺灣
    def pick(p):
        b = bar(p)
        return k(b[b.index('臺灣') - 1])
    out = typing(pc, keys('w96j0 ') + [DOWN, pick, ENTER, ESC])
    check('learn 臺灣', out == '臺灣', repr(out))

    # 2. /S
    pc.out.clear()
    pc.run(pc.load_com(com, 0x7000, env_prog=b'C:\\BPMF\\DOSIME.COM', tail=b' /S'))
    usr = pc.written.get('C:\\BPMF\\DIME.USR', b'')
    cnt = struct.unpack_from('<H', usr, 8)[0] if len(usr) >= 12 else -1
    val = ''.join(chr(c) for c in struct.unpack_from('<8I', usr, 12 + 20)[:usr[13]]) if cnt > 0 else ''
    check('/S writes DIME.USR', usr[:8] == b'DIMEUSR1' and cnt == 1 and val == '臺灣',
          f'{len(usr)} bytes, {cnt} entries, {val} | {pc.out[-1].strip() if pc.out else ""}')

    # 3. /U
    pc.out.clear()
    pc.run(pc.load_com(com, 0x7800, env_prog=b'C:\\BPMF\\DOSIME.COM', tail=b' /U'))
    restored = struct.unpack('<HH', pc.rd(0x58, 4)) == (0x58, 0xF000)
    check('/U unloads, INT 16h restored', restored and 'unloaded' in pc.out[-1], pc.out[-1].strip())

    # 4. 重新載入 / reload with DIME.USR
    pc2 = D.new_pc(dict(files))
    pc2.files['C:\\BPMF\\DIME.USR'] = usr
    pc2.out.clear()
    pc2.run(pc2.load_com(com, 0x2000, env_prog=b'C:\\BPMF\\DOSIME.COM'))
    msgs = [m.strip() for m in pc2.out]
    shown = []
    out = typing(pc2, keys('w96j0 ') + [lambda p: (shown.append(bar(p)), None)[1], ENTER, ESC])
    check('reload keeps 臺灣', out == '臺灣' and shown and '臺灣' in shown[0],
          f'{shown[0] if shown else ""} | {[m for m in msgs if "learned" in m]}')

    # 5. Windows 模式 / Windows mode
    pc3 = D.new_pc(dict(files), None)
    pc3.out.clear()
    pc3.run(pc3.load_com(com, 0x2000, env_prog=b'C:\\BPMF\\DOSIME.COM', tail=b' /W'))
    msgs = [m.strip() for m in pc3.out]
    out = typing(pc3, keys('ji3g4') + [ENTER])
    check('/W Windows mode', out == '我是' and any('Windows mode' in m for m in msgs), repr(out))
    print('all ok' if not fails else f'{fails} failures')
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
