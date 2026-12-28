#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""dosmark.py - DOSIME 3 的 /M 右端標記：看第 26 列的文字記憶體.

在模擬器（tests/pcemu）裡載入 DOSIME（有／沒有 /M），打一個讀音讓選字列出現，
檢查 B800:0FA0 那一列：沒有 /M 時沒有 0x1E 屬性的格子；有 /M 時最右邊的 2 格是 0x1E 屬性、
內容解碼（CP950）為「【祐】」（/M2 為「[祐]」），而且和選字列之間至少隔一個空格。
Loads DOSIME with and without /M, types a reading and inspects row 26 in video memory: without /M no cell has
attribute 0x1E; with it the rightmost cells do, they decode to the mark, and a blank separates them.

  python3 tests/dosmark.py
"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D


# 依序檢查各種參數 / check each option in turn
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

    # 載入後打字，傳回選字時的第 26 列 / load, type, and return row 26 while choosing
    def session(tail):
        pc = D.new_pc(dict(files))
        pc.run(pc.load_com(com, 0x2000, env_prog=b'C:\\BPMF\\DOSIME.COM', tail=tail))
        seen = []
        def snap(p):                                   # 選字列還開著的時候抓第 26 列 / grab the row while the list is up
            seen.append(p.rd(0xB8000 + 0xFA0, 160))
            return (0x011B, 0)
        pc.keys = [D.k(c) for c in 'w96j0 '] + [snap]   # 讀音 + 空白：選字列出現 / reading + space
        D.load_tk(pc, 0x5000)
        return seen[0]

    for tail, want, exp, ncell in ((b'', False, '', 0), (b' /M', True, '【祐】', 6), (b' /M2', True, '[祐]', 4)):
        row = session(tail)
        ch, at = row[0::2], row[1::2]
        mk = [i for i in range(80) if at[i] == 0x1E]
        text = bytes(ch[i] for i in mk).decode('cp950', 'replace') if mk else ''
        if not want:
            check('no /M: no mark cells', not mk, f'cells={mk}')
            continue
        check(f'{tail.decode().strip() or "off"}: mark is {exp}', text == exp, repr(text))
        check('mark fills the right end', mk and mk[-1] >= 78 and len(mk) == ncell, f'cells={mk}')
        gap = ch[mk[0] - 1] == 0x20 if mk else False
        check('one blank cell before the mark', gap)
        left = ch[:mk[0]].decode('cp950', 'replace').rstrip()
        check('candidate row still shown', '臺灣' in left or '台灣' in left, repr(left))
    print('all ok' if not fails else f'{fails} failed')
    sys.exit(1 if fails else 0)


main()
