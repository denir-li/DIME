#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""hkcheck.py - Haiku 前端（hkglue.c）vs 已驗證的 host 版 / Haiku glue vs the verified host build.

同一串隨機按鍵分別送給 build/hktest（Haiku 的 inline 組字事件）與 build/dimehost（和 DOSIME 2.3
比對過的版本）：送出的文字要相同，每個鍵之後的 inline 組字字串要等於第 26 列的組字內容，
事件格式（順序、UTF-8 邊界）由 hktest 自己檢查。

  python3 tests/hkcheck.py [--seeds 20]
"""
import argparse, os, random, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D

LISTS = {'選字', '聯想', '加詞', '英數', '候補', '漢字', '选字'}


def bar_preedit(bar):
    """第 26 列 -> 組字內容；在清單、訊息、英數模式時回傳 None / composition shown on row 26"""
    if not bar.startswith('【') or '】' not in bar:
        return None if bar.startswith('[EN]') else ''
    label, rest = bar[1:].split('】', 1)
    return None if label in LISTS else rest.lstrip(' ')


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--seeds', type=int, default=20)
    ap.add_argument('--len', type=int, default=60)
    a = ap.parse_args()
    phones = D.setup()
    fails = total = 0
    for name in ('phrase', 'cangjie', 'wubi', 'kana', 'skk', 'mozc', 'hangul', 'hannom'):
        if name == 'mozc' and not os.path.exists(D.table_path('MOZC')):
            print('[mozc] skipped, no MOZC.DTB')
            continue
        sess = D.SESSIONS[name]
        tables = [D.table_path(t) for t in sess[1]]
        flags = [f for f in sess[2] if f not in ('--cp', 'CP950', 'CP949')]
        bad = 0
        for seed in range(1, a.seeds + 1):
            rng = random.Random(seed)
            seq = D.gen(rng, phones, a.len) if sess[-1] is None else sess[-1](rng, a.len)
            seq = [((ax & 0xFF00) if (ax & 0xFF) == 0xE0 else ax, sh) for ax, sh in seq]   # E0 鍵 = 一般鍵 / E0 keys act as plain ones
            lines = '\n'.join(f'K {ax:04X} {sh:X}' for ax, sh in seq)
            h = subprocess.run([os.path.join(ROOT, 'build', 'hktest')] + tables, input=lines.encode(),
                               capture_output=True)
            d = subprocess.run([os.path.join(ROOT, 'build', 'dimehost')] + flags + tables,
                               input='\n'.join(f'K {ax:04X} {sh:X}\nB' for ax, sh in seq).encode(),
                               capture_output=True, check=True)
            ht, dt = h.stdout.decode('utf-8', 'replace'), d.stdout.decode('utf-8', 'replace')
            pre = [l[2:] for l in ht.split('\n') if l.startswith('P ')]
            bars = [l[4:] for l in dt.split('\n') if l.startswith('BAR ')]
            hout, dout = ht[ht.index('OUT ') + 4:].rstrip('\n'), dt[dt.index('OUT ') + 4:].rstrip('\n')
            ok = h.returncode == 0 and hout == dout and len(pre) == len(bars)
            for i, (p, b) in enumerate(zip(pre, bars)):
                e = bar_preedit(b)
                if e is not None and p != e:
                    ok = False
                    print(f'   [{name}] seed {seed} key {i}: inline {p!r} vs row 26 {b!r}')
                    break
            if not ok and h.returncode:
                print('   ' + h.stderr.decode().strip())
            if not ok and hout != dout:
                print(f'   [{name}] seed {seed}: OUT {hout!r} vs {dout!r}')
            bad += not ok
            total += len(seq)
        fails += bad
        print(f'[{name}] {a.seeds} sequences, {bad} with differences')
    print(f'{total} keys; ' + ('all ok' if not fails else f'{fails} sequences differ'))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
