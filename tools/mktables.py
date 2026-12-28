#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""mktables.py - 依固定的配方產生字表 / build the standard tables from their recipes

  tools/fetch-sources.sh [--mozc]                     先下載原始資料 / get the sources first
  python3 tools/mktables.py [-o build/tables] [--ext build/ext] [--be] [--force] [名稱 / names ...]
  python3 tools/mktables.py --check                   和 tests/golden/tables.sha256 比對 / verify
  python3 tools/mktables.py --record                  更新那個檔案 / update it

不給名稱時產生 Mozc 以外的全部；已經有的檔案不會重做（--force 重做）。
Without names, builds all but the Mozc tables; existing files are kept unless --force.
"""
import argparse, hashlib, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SUMS = os.path.join(ROOT, 'tests', 'golden', 'tables.sha256')

GB, JA = ['--charset', 'gb2312', '--sellbl', '选字'], ['--charset', 'cp932', '--auto', '--sellbl', '候補']
MOZC = ['mozc', '{ext}/mozc/src/data/dictionary_oss', '{data}/mozc-classes.txt', '--charset', 'cp932', '--no-proper']
DATATXT, CIN = '{ext}/McBopomofo/Source/Data/data.txt', '{ext}/cin-tables/'
RECIPES = {                                             # dimec.py 的參數 / arguments of dimec.py
    'PHRASE':   ['phrase', DATATXT, '--charset', 'big5eten'],
    'ASSOC':    ['assoc', DATATXT, '--charset', 'big5eten'],
    'CANGJIE':  ['cin', CIN + 'cangjie.cin', '--charset', 'big5eten'],
    'SIMPCJ':   ['cin', CIN + 'simplecj.cin', '--charset', 'big5eten'],
    'ARRAY30':  ['cin', CIN + 'array30.cin', '--charset', 'big5eten'],
    'WUBI':     ['cin', CIN + 'wbx.cin'] + GB,
    'PINYIN':   ['cin', '{data}/pinyin-sc.cin'] + GB,
    'HIRAGANA': ['cin', '{gen}/hiragana.cin'] + JA,
    'KATAKANA': ['cin', '{gen}/katakana.cin'] + JA,
    'HANNOM':   ['cin', '{data}/hannom.cin', '--charset', 'hannom'],
    'SKKDIC':   ['skk', '{ext}/skk-dict/SKK-JISYO.ML', '--charset', 'cp932'],
    'HANGUL':   ['hangul'],
    'HANJA':    ['hanja', '{data}/hanja.txt', '--charset', 'euc_kr'],
    'MOZC':     MOZC,
    'MOZCS':    MOZC + ['--max-cost', '7000'],
}
DEFAULT = [n for n in RECIPES if not n.startswith('MOZC')]


# 建置還沒有的字表（--force 全部重做）；--check、--record 另外比對或記錄雜湊
# Build missing tables, or all with --force; --check and --record then compare or record checksums
def main():
    ap = argparse.ArgumentParser(description='build the standard DIME tables')
    ap.add_argument('names', nargs='*', metavar='NAME', help=', '.join(RECIPES))
    ap.add_argument('-o', '--out')
    ap.add_argument('--ext', default=os.path.join(ROOT, 'build', 'ext'))
    ap.add_argument('--be', action='store_true', help='big-endian (68k), default directory build/tables-be')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--record', action='store_true')
    a = ap.parse_args()
    a.out = a.out or os.path.join(ROOT, 'build', 'tables-be' if a.be else 'tables')
    for n in a.names:
        if n not in RECIPES:
            ap.error(f'unknown table {n}')
    os.makedirs(a.out, exist_ok=True)
    where = dict(ext=a.ext, data=os.path.join(ROOT, 'data'), gen=a.out)
    names = a.names or DEFAULT
    if (a.check or a.record) and not a.names:           # 有 Mozc 就一起 / include Mozc when present
        names = [n for n in RECIPES if n in DEFAULT or os.path.isdir(os.path.join(a.ext, 'mozc'))]
    for n in names:
        dst = os.path.join(a.out, n + '.DTB')
        if os.path.exists(dst) and not a.force:
            continue
        for w in ('hiragana', 'katakana'):
            if n == w.upper():
                with open(os.path.join(a.out, w + '.cin'), 'wb') as f:
                    subprocess.run([sys.executable, os.path.join(HERE, 'gen_kana_cin.py'), w], stdout=f, check=True)
        args = [x.format(**where) for x in RECIPES[n]]
        for x in args:
            if x.startswith(a.ext) and not os.path.exists(x):
                sys.exit(f'{n}: {x} not found; run tools/fetch-sources.sh' + (' --mozc' if 'mozc' in x else ''))
        subprocess.run([sys.executable, os.path.join(HERE, 'dimec.py')] + args +
                       ['-o', dst + '.tmp'] + (['--be'] if a.be else []), check=True, stdout=subprocess.DEVNULL)
        os.replace(dst + '.tmp', dst)
        print(f'{dst}: {os.path.getsize(dst)} bytes', flush=True)
    if not (a.check or a.record):
        return
    kind = 'be' if a.be else 'le'
    want = {}
    if os.path.exists(SUMS):
        want = {tuple(l.split()[1:]): l.split()[0] for l in open(SUMS) if not l.startswith('#')}
    bad = 0
    for n in names:
        h = hashlib.sha256(open(os.path.join(a.out, n + '.DTB'), 'rb').read()).hexdigest()
        if a.record:
            want[(kind, n)] = h
        else:
            ok = want.get((kind, n)) == h
            bad += not ok
            print(f'{"ok  " if ok else "DIFF"} {kind} {n}')
    if a.record:
        with open(SUMS, 'w', encoding='utf-8') as f:
            f.write('# 用 tools/fetch-sources.sh 的固定版本產生的字表 / tables built from the pinned sources\n'
                    '# SPDX-License-' 'Identifier: Apache-2.0 OR BSD-2-Clause-Patent\n')
            f.writelines(f'{h} {k} {n}\n' for (k, n), h in sorted(want.items()))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
