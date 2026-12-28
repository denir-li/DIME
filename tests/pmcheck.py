#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""pmcheck.py - PalmOS 前端（pmcore.c + epglue.c）vs 已驗證的 host 版 / PalmOS glue vs the host build.

字表用大端序（mktables.py --be）轉成 Palm OS 資料庫（dtb2pdb.py，--recsize 可以調小，
讓讀取更常跨過記錄邊界）。同一串隨機按鍵（只留 Palm 上有的鍵）分別送給 build/pmtest
（或用 --qemu 跑 m68k 版）與 build/dimehost（小端序 .DTB）：
  - 底部列逐格相同；送出的文字相同（用該編碼解回來）；
  - 記事本內容 = 送出的字加上沒被用掉的字元，倒退鍵刪掉一個字。

Big-endian tables become Palm OS databases, with a small --recsize to make reads cross records more often.  The same
random keys, limited to those a Palm has, go to build/pmtest (or its m68k build under qemu) and to build/dimehost.
The bar must agree cell by cell, so must the delivered text, and the pad must hold the committed text plus the unused
characters, each Backspace removing one character.

  python3 tests/pmcheck.py [--seeds 20] [--recsize 1024] [--qemu]
"""
import argparse, os, random, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D
from epcheck import units, decode, norm

PALM_EXT = {0x48, 0x50, 0x4B, 0x4D, 0x53, 0x49, 0x51} | set(range(0x78, 0x82))


# Palm 送得出這個鍵嗎 / can a Palm produce this key?
def palm_key(ax):
    al, ah = ax & 0xFF, ax >> 8
    return al not in (0, 0xE0) or ah in PALM_EXT


def prepare(a, recsize):
    """大端序字表 -> PDB；回傳 {名稱: 路徑} / build big-endian tables and PDBs"""
    d = os.path.join(ROOT, 'build', 'palm', str(recsize))
    os.makedirs(d, exist_ok=True)
    tools = os.path.join(ROOT, 'tools')
    newest = max(os.path.getmtime(os.path.join(tools, f)) for f in os.listdir(tools) if f.endswith('.py'))
    old = lambda p: not os.path.exists(p) or os.path.getmtime(p) < newest      # 工具改過就重做 / rebuild after tool changes
    paths = {}
    names = set()
    for s in D.SESSIONS.values():
        names |= {t for t in s[1] if t != 'MOZC' or os.path.exists(D.table_path(t))}
    for n in sorted(names):
        dtb, pdb = os.path.join(d, n + '.DTB'), os.path.join(d, n + '.PDB')
        if old(pdb):
            subprocess.run(['python3', os.path.join(tools, 'mktables.py'), '--be', '--force', '-o', d, n],
                           check=True, capture_output=True)
            subprocess.run(['python3', os.path.join(tools, 'dtb2pdb.py'), dtb, '-o', pdb, '--recsize', str(recsize)],
                           check=True, capture_output=True)
        paths[n] = pdb
    for codec, cp in D.CPFILE.items():
        dtb, pdb = os.path.join(d, cp + '.DTB'), os.path.join(d, cp + '.PDB')
        if old(pdb):
            args = ['python3', os.path.join(tools, 'dimec.py'), '--be', 'codepage', '--charset', codec,
                    '--cpnum', cp[2:], '-o', dtb]
            subprocess.run(args, check=True, capture_output=True)
            subprocess.run(['python3', os.path.join(tools, 'dtb2pdb.py'), dtb, '-o', pdb, '--recsize', str(recsize)],
                           check=True, capture_output=True)
        paths[cp] = pdb
    return paths


# 收到的文字經過倒退鍵之後的樣子 / the text after its backspaces took effect
def pad_of(text):
    p = []
    for ch in text:
        if ch == '\b':
            if p:
                p.pop()
        elif ch == '\r':
            p.append('\n')
        elif ord(ch) >= 0x20 and ch != '\x7f':
            p.append(ch)
    return ''.join(p)


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--seeds', type=int, default=20)
    ap.add_argument('--len', type=int, default=60)
    ap.add_argument('--recsize', type=int, default=32768)
    ap.add_argument('--qemu', action='store_true', help='run build/m68k/pmtest under qemu-m68k')
    a = ap.parse_args()
    phones = D.setup()
    pdb = prepare(a, a.recsize)
    runner = (['qemu-m68k', '-L', '/usr/m68k-linux-gnu', os.path.join(ROOT, 'build', 'm68k', 'pmtest')] if a.qemu
              else [os.path.join(ROOT, 'build', 'pmtest')])
    fails = total = 0
    for name in ('phrase', 'cangjie', 'wubi', 'kana', 'skk', 'mozc', 'hangul', 'hannom'):
        if name == 'mozc' and not os.path.exists(D.table_path('MOZC')):
            print('[mozc] skipped, no MOZC.DTB')
            continue
        sess = D.SESSIONS[name]
        codec = sess[0]
        cp = D.CPFILE[codec]
        flags, skip = [], False
        for f in sess[2]:
            if skip:
                skip = False
            elif f == '--cp':
                skip = True
            else:
                flags.append(f)
        flags += ['--cp', os.path.join(ROOT, 'build', 'cp', cp + '.DTB')]
        tables = [D.table_path(t) for t in sess[1]]
        ptables = [pdb[t] for t in sess[1]]
        bad = 0
        for seed in range(1, a.seeds + 1):
            rng = random.Random(seed)
            seq = D.gen(rng, phones, a.len) if sess[-1] is None else sess[-1](rng, a.len)
            seq = [((ax & 0xFF00) if (ax & 0xFF) == 0xE0 else ax, sh) for ax, sh in seq]
            seq = [(ax, sh) for ax, sh in seq if palm_key(ax)]
            keys = '\n'.join(f'K {ax:04X} {sh:X}' for ax, sh in seq)
            p = subprocess.run(runner + ['--cp', pdb[cp]] + ptables, input=keys.encode(), capture_output=True)
            d = subprocess.run([os.path.join(ROOT, 'build', 'dimehost')] + flags + tables,
                               input='\n'.join(f'K {ax:04X} {sh:X}\nB' for ax, sh in seq).encode(),
                               capture_output=True, check=True)
            pt, dt = p.stdout.decode('utf-8', 'replace'), d.stdout.decode('utf-8', 'replace')
            pl = pt.split('\n')
            pbar = [l[4:] for l in pl if l.startswith('BAR ')]
            dbar = [l[4:] for l in dt.split('\n') if l.startswith('BAR ')]
            try:
                pout = decode(units(next(l[4:] for l in pl if l.startswith('OUT '))), codec)
                ppad = bytes.fromhex(next(l[4:] for l in pl if l.startswith('PAD '))).decode(codec, 'replace')
            except StopIteration:
                pout = ppad = None
            dout = norm(dt[dt.index('OUT ') + 4:].rstrip('\n'), codec)
            ok = p.returncode == 0 and pout == dout and pbar == dbar and ppad == pad_of(dout)
            if not ok:
                print(f'   [{name}] seed {seed}: rc={p.returncode} out={pout == dout} bar={pbar == dbar} '
                      f'pad={ppad == pad_of(dout)} {p.stderr.decode().strip()[:200]}')
            bad += not ok
            total += len(seq)
        fails += bad
        print(f'[{name}] {a.seeds} sequences, {bad} with differences')
    print(f'{total} keys; ' + ('all ok' if not fails else f'{fails} sequences differ'))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
