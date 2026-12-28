#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""glycheck.py - 點陣字檔（DIMEGLY1/2）的 C 讀取（epglue.c）vs Python 參考讀取，加上換列。

  python3 tests/glycheck.py build/gly/G9.BIN build/gly/G7.BIN build/gly/G16.BIN
"""
import os, random, struct, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, 'build', 'glytest')


# 獨立的 Python 版解析，當參考答案 / an independent parser as reference
def ref(path):
    d = open(path, 'rb').read()
    n = struct.unpack_from('<I', d, 8)[0]
    pw = None
    if d[:8] == b'DIMEGLY1':
        w, h, rb, nw, io, asc = 16, 16, 2, 8, 16, 0
    else:
        w, h, rb, flags, nw = struct.unpack_from('<BBBBB', d, 12)
        io, asc = 32, 1
        if flags & 2:                                   # ASCII 字寬表 / width table
            pw, io = d[32:128], 128
    codes = struct.unpack_from(f'<{n}H', d, io)
    go, sz = io + 2 * n, rb * h
    return (n, w, h, rb, nw, asc, 1 if pw else 0), {c: d[go + i * sz: go + (i + 1) * sz] for i, c in enumerate(codes)}, pw


# 一格的寬度 / width of a cell
def cellw(c, nw, ww, pw):
    if c >= 0x80:
        return ww
    return pw[c - 0x20] if pw and c >= 0x20 else nw


# 換列的參考實作 / reference implementation of wrapping
def layout(cells, width, nw, ww, pw=None, maxrows=16):
    rows, x = [], 0
    for i, c in enumerate(cells):
        cw = cellw(c, nw, ww, pw)
        if i == 0 or x + cw > width:
            if len(rows) >= maxrows:
                break
            rows.append(i)
            x = 0
        x += cw
    return rows


fails = 0
rng = random.Random(1)
for path in sys.argv[1:]:
    info, g, pw = ref(path)
    codes = sorted(g)
    probe = rng.sample(codes, min(400, len(codes))) + [0x41, 0x4E2D, 0x3105, 0xFFFF, 0x1F600]
    out = subprocess.run([EXE, path] + [f'{c:X}' for c in probe], capture_output=True, text=True).stdout.split('\n')
    if out[0] != 'INFO ' + ' '.join(map(str, info)) + (' ' + pw.hex().upper() if pw else ''):
        print(f'{path}: header {out[0]!r} vs {info}'); fails += 1
    bad = 0
    for c, line in zip(probe, out[1:]):
        want = g[c].hex().upper() if c in g else '-'
        bad += line != f'G {c:X} {want}'
    fails += bad
    over = 0                                          # 比例字寬：墨跡不能超出前進寬度 / ink must fit the advance
    if pw:
        for c in range(0x20, 0x80):
            if c in g:
                rows = [int.from_bytes(g[c][r * info[3]:(r + 1) * info[3]], 'big') for r in range(info[2])]
                mask = (1 << (8 * info[3] - pw[c - 0x20])) - 1
                over += any(r & mask for r in rows)
        fails += over
    extra = f', proportional ASCII {min(pw)}-{max(pw)} px, {over} glyphs wider than their advance' if pw else ''
    print(f'{path}: {info[0]} glyphs {info[1]}x{info[2]}, {len(probe)} lookups, {bad} differ{extra}')
for t in range(300):                                 # 換列 / layout
    cells = [rng.choice([0x20, 0x41, 0x31, 0x69, 0x6D, 0x7F, 0x0A, 0x4E2D, 0x3010]) for _ in range(rng.randrange(1, 80))]
    width, nw, ww = rng.choice([160, 152, 480, 640]), rng.choice([4, 7, 8]), rng.choice([8, 10, 16])
    pw = bytes(rng.randrange(1, nw + 1) for _ in range(96)) if t % 2 else None
    got = subprocess.run([EXE, '--layout', str(width), str(nw), str(ww), pw.hex() if pw else '-'] + [f'{c:X}' for c in cells],
                         capture_output=True, text=True).stdout.split()
    if list(map(int, got)) != layout(cells, width, nw, ww, pw):
        fails += 1
print('layout: 300 cases' + (', all ok' if not fails else ''))
print('all ok' if not fails else f'{fails} differences')
sys.exit(1 if fails else 0)
