#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""epcheck.py - EPOC 前端（epglue.c）vs 已驗證的 host 版 / EPOC glue vs the verified host build.

同一串隨機按鍵分別送給 build/eptest 與 build/dimehost（和 DOSIME 2.3 比對過的版本），三種模式：
  unicode  ER5U/ER6：UTF-16、inline 組字
  narrow   ER5：用 CP<n>.DTB 編碼成雙位元組、inline 組字
  bar      ER5：雙位元組、組字和候選字都在底部列
  utf8     ER5 + UniFEP：輸出 UTF-8（只有 BMP）、inline 組字
比對：送出的文字相同（窄字元版用該編碼解回來）；底部列和第 26 列完全相同；
inline 組字等於第 26 列的組字內容。事件格式由 eptest 自己檢查。
The same random keys go to build/eptest and build/dimehost in several modes: unicode (UTF-16, inline), narrow
(double-byte through CP<n>.DTB, inline), bar (double-byte, everything in the bottom bar) and utf8 (BMP only, for
UniFEP).  The delivered text must agree, the bar must equal row 26, and an inline composition must equal the
composition shown in row 26.  eptest checks the event sequence itself.

  python3 tests/epcheck.py [--seeds 20]
"""
import argparse, os, random, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D
from hkcheck import bar_preedit


# 十六進位 -> 單位清單 / hex to a list of units
def units(hexs):
    return [int(hexs[i:i + 4], 16) for i in range(0, len(hexs), 4)]


# 單位解回文字 / units back to text
def decode(u, codec):
    if codec is None:
        return b''.join(x.to_bytes(2, 'little') for x in u).decode('utf-16-le', 'replace')
    return bytes(u).decode(codec, 'replace')


# 這個編碼送不出去的字換成 ? / replace what the encoding cannot carry with ?
def norm(s, codec):
    if codec == 'utf-8':                        # UniFEP 只有 BMP：其他字送 '?' / BMP only, others become '?'
        return ''.join(ch if ord(ch) < 0x10000 else '?' for ch in s)
    return s if codec is None else s.encode(codec, 'replace').decode(codec, 'replace')


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--seeds', type=int, default=20)
    ap.add_argument('--len', type=int, default=60)
    ap.add_argument('--modes', default='unicode,narrow,bar,utf8')
    a = ap.parse_args()
    phones = D.setup()
    fails = total = 0
    for mode in a.modes.split(','):
        for name in ('phrase', 'cangjie', 'wubi', 'kana', 'skk', 'mozc', 'hangul', 'hannom'):
            if name == 'mozc' and not os.path.exists(D.table_path('MOZC')):
                print('[mozc] skipped, no MOZC.DTB')
                continue
            sess = D.SESSIONS[name]
            tables = [D.table_path(t) for t in sess[1]]
            flags, skip = [], False
            for f in sess[2]:
                if skip:
                    skip = False
                elif f == '--cp':
                    skip = True
                else:
                    flags.append(f)
            codec = None if mode == 'unicode' else sess[0]
            epf = []
            if mode == 'utf8':                      # 和只輸出 BMP 的參考比 / compare with a BMP-only reference
                codec, epf = 'utf-8', ['--utf8']
                flags += ['--bmp']
            elif codec:
                cpf = os.path.join(ROOT, 'build', 'cp', D.CPFILE[codec] + '.DTB')
                flags += ['--cp', cpf]
                epf = ['--cp', cpf]
            if mode == 'bar':
                epf.append('--bar')
            bad = 0
            for seed in range(1, a.seeds + 1):
                rng = random.Random(seed)
                seq = D.gen(rng, phones, a.len) if sess[-1] is None else sess[-1](rng, a.len)
                seq = [((ax & 0xFF00) if (ax & 0xFF) == 0xE0 else ax, sh) for ax, sh in seq]
                keys = '\n'.join(f'K {ax:04X} {sh:X}' for ax, sh in seq)
                e = subprocess.run([os.path.join(ROOT, 'build', 'eptest')] + epf + tables, input=keys.encode(),
                                   capture_output=True)
                d = subprocess.run([os.path.join(ROOT, 'build', 'dimehost')] + flags + tables,
                                   input='\n'.join(f'K {ax:04X} {sh:X}\nB' for ax, sh in seq).encode(),
                                   capture_output=True, check=True)
                et, dt = e.stdout.decode('utf-8', 'replace'), d.stdout.decode('utf-8', 'replace')
                el, dl = et.split('\n'), dt.split('\n')
                ebar = [l[4:] for l in el if l.startswith('BAR ')]
                dbar = [l[4:] for l in dl if l.startswith('BAR ')]
                pre = [decode(units(l[2:]), codec) for l in el if l.startswith('P ')]
                eout = decode(units(next(l[4:] for l in el if l.startswith('OUT '))), codec)
                dout = norm(dt[dt.index('OUT ') + 4:].rstrip('\n'), codec)
                ok = e.returncode == 0 and eout == dout and ebar == dbar
                if mode != 'bar':
                    ok = ok and len(pre) == len(dbar)
                    for i, (p, b) in enumerate(zip(pre, dbar)):
                        x = bar_preedit(b)
                        if x is not None and p != norm(x, codec):
                            ok = False
                            print(f'   [{mode}/{name}] seed {seed} key {i}: inline {p!r} vs row 26 {b!r}')
                            break
                if not ok:
                    if e.returncode:
                        print('   ' + e.stderr.decode().strip())
                    if eout != dout:
                        print(f'   [{mode}/{name}] seed {seed}: OUT {eout!r} vs {dout!r}')
                    if ebar != dbar:
                        i = next((i for i, (x, y) in enumerate(zip(ebar, dbar)) if x != y), min(len(ebar), len(dbar)))
                        print(f'   [{mode}/{name}] seed {seed}: bar differs at key {i}')
                bad += not ok
                total += len(seq)
            fails += bad
            print(f'[{mode}/{name}] {a.seeds} sequences, {bad} with differences')
    print(f'{total} keys; ' + ('all ok' if not fails else f'{fails} sequences differ'))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
