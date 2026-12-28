#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""mkconv.py - 產生轉碼表 .DCT / build the conversion tables（格式 / format: docs/CONV.md）

  python3 tools/mkconv.py [名稱 / names ...] [--ext build/ext] [-o build/conv] [--check | --record]

字碼表 / encodings:  BIG5 GBK GB2312 SJIS EUCJP CP949 EUCKR HANNOM
字形表 / scripts:    S2T T2S T2J J2T

字碼表由 Python 的編碼產生。字形表的原始資料由 tools/fetch-sources.sh 下載：
  OpenCC（Apache-2.0）的字詞對照，小麥注音（MIT）的詞頻。
S2T 收小麥注音和 OpenCC 的詞，只留下「和逐字轉換結果不同、又不能由更短的詞推出」的部分。
Encodings come from Python's codecs, scripts from OpenCC's dictionaries and McBopomofo's word
frequencies.  Only words that the shorter ones do not already convert correctly are kept.
"""
import argparse, collections, hashlib, math, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
SUMS = os.path.join(ROOT, 'tests', 'golden', 'conv.sha256')
MAXWORD, SEG = 8, 96
CHARSETS = {            # 名稱: 解碼用, 編碼用, 字碼頁 / decoder, encoder, code page
    'BIG5': ('big5eten', 'big5eten', 950), 'GBK': ('gbk', 'gbk', 936), 'GB2312': ('gbk', 'gb2312', 936),
    'SJIS': ('cp932', 'cp932', 932), 'EUCJP': ('euc_jp', 'euc_jp', 51932), 'CP949': ('cp949', 'cp949', 949),
    'EUCKR': ('cp949', 'euc_kr', 51949), 'HANNOM': ('hannom', 'hannom', 5773)}
SCRIPTS = ('S2T', 'T2S', 'T2J', 'J2T')
TAIWAN = '臺台'         # OpenCC 的台灣字形不動「臺」，這裡依現在的習慣用「台」/ prefer the everyday form


# ---------------- 二進位 / binary ----------------
def trie(m, width):
    """{鍵: 值} -> 索引, 頁 / two-level table with 64 entries per page"""
    pages, index, seen = [], [0] * (max(m) // 64 + 1), {}
    for p in range(len(index)):
        b = b''.join(m.get(p * 64 + i, 0).to_bytes(width, 'little') for i in range(64))
        if any(b):
            if b not in seen:
                pages.append(b); seen[b] = len(pages)
            index[p] = seen[b]
    return struct.pack(f'<{len(index)}H', *index), b''.join(pages), len(index), len(pages)


# 組成 .DCT 檔：表頭、查詢表、其餘資料 / assemble a .DCT file: header, lookup tables, the rest
def pack(kind, cpnum, tries, tail=b'', extra=lambda base: b''):
    head, body = b'', b''
    for m, width in tries:
        i, p, n, k = trie(m, width)
        head += struct.pack('<IIHHB3x', 56 + len(body), 56 + len(body) + len(i), n, k, width)
        body += i + p
    head += extra(56 + len(body))
    size = 56 + len(body) + len(tail)
    out = b'DIMECNV1' + struct.pack('<BBHI', kind, 0, cpnum, size) + head.ljust(40, b'\0') + body + tail
    assert len(out) == size
    return out


# ---------------- 字碼表 / encodings ----------------
def charset(name):
    dcodec, ecodec, num = CHARSETS[name]
    import big5, hannom
    big5.register(); hannom.register()
    codes = [bytes([b]) for b in range(0x80, 0x100)] + [bytes([a, b]) for a in range(0x81, 0xFF) for b in range(0x40, 0xFF)]
    codes += [bytes([0x8E, b]) for b in range(0xA1, 0xE0)] if name == 'EUCJP' else []

    # 解一個字碼，不是單一字元就是 None / decode one code, None unless it gives one character
    def dec(b, codec):
        try: u = b.decode(codec)
        except UnicodeDecodeError: return None
        return ord(u) if len(u) == 1 and (len(b) == 2 or ord(u) >= 0x80) else None
    d, e = {}, {}
    for b in codes:
        u = dec(b, dcodec)
        if u: d[int.from_bytes(b, 'big')] = u
    for b in codes:
        u = dec(b, ecodec)
        if u:
            c = chr(u).encode(ecodec, 'ignore')
            if c: e[u] = int.from_bytes(c, 'big')
    if name == 'EUCKR': e[0x3164] = 0xA4D4                                          # 諺文填充字元 / Hangul filler
    if name in ('SJIS', 'EUCJP'): e[0xA5], e[0x203E] = 0x5C, 0x7E                              # 半形 ¥、‾ / yen, overline
    return pack(1, num, [(d, 3 if max(d.values()) > 0xFFFF else 2), (e, 2)])


# ---------------- 字形表 / scripts ----------------
def opencc(ext, name):
    d = {}
    for l in open(os.path.join(ext, 'OpenCC', 'data', 'dictionary', name + '.txt'), encoding='utf-8'):
        if '\t' in l and l[0] != '#':
            k, v = l.rstrip('\n').split('\t')[:2]
            d[k] = v.split(' ')
    return d


class Script:
    """char: 預設寫法；cost: 單字的代價；words: 詞 -> (代價, 結果) / defaults, costs, words"""
    def __init__(self, char, cost, words):
        self.char, self.cost = {k: v for k, v in char.items() if k != v}, cost
        self.words = {}
        for k in sorted(words, key=lambda w: (len(w), w)):
            if self.convert(k) != words[k][1]:
                self.words[k] = words[k]

    def convert(self, text):
        """和 core/src/dime_conv.c 相同的切法 / the same procedure as the C core"""
        n = len(text)
        best = [(0, 0, None)] + [(1 << 32, 0, None)] * n
        for i in range(n):
            base = best[i][0]
            for L in range(min(MAXWORD, n - i), 1, -1):
                w = self.words.get(text[i:i + L])
                if w and base + w[0] < best[i + L][0]: best[i + L] = (base + w[0], i, w[1])
            c = text[i]
            if base + self.cost(c) < best[i + 1][0]: best[i + 1] = (base + self.cost(c), i, self.char.get(c, c))
        out, i = [], n
        while i: out.append(best[i][2]); i = best[i][1]
        return ''.join(reversed(out))

    # 紀錄與詞的位元組（格式見 docs/CONV.md） / bytes of records and phrases, see docs/CONV.md
    def pack(self):
        used = set(self.char) | {c for k in self.words for c in k}
        by = collections.defaultdict(list)
        for k, (w, v) in self.words.items(): by[k[0]].append((-len(k), k, w, v))
        rec, phr, num = b'', b'\0', {}
        for i, c in enumerate(sorted(used)):
            num[ord(c)] = i + 1
            off = len(phr) if by[c] else 0
            for _, k, w, v in sorted(by[c]):                                        # 長的在前 / longest first
                phr += struct.pack('<BH', len(k), w) + (k[1:] + v).encode('utf-16-le')
            if off: phr += b'\0'
            rec += ord(self.char.get(c, c)).to_bytes(3, 'little') + struct.pack('<H', self.cost(c)) + off.to_bytes(3, 'little')
        assert len(num) < 0xFFFF and len(phr) < 1 << 24
        return pack(2, 0, [(num, 2)], rec + phr, lambda base: struct.pack('<IIH', base, base + len(rec), len(num)))


# 詞能不能放進表格：長度、字數相同、只有 BMP / does a phrase fit the table: length, equal size, BMP only
def bmp(k, v): return 1 < len(k) <= MAXWORD and len(k) == len(v) and max(k + v) <= '\uffff'


def flat(char, words):
    """沒有詞頻時：詞一定比單字優先 / without frequencies words always win over characters"""
    return Script(char, lambda c: 1000, {k: (900, v) for k, v in words.items() if bmp(k, v)})


# 由 OpenCC 資料算出一張字形轉換表 / work out a script conversion table from OpenCC data
def script(name, ext):
    tw = {k: v[0] for k, v in opencc(ext, 'TWVariants').items()}
    tw[TAIWAN[0]] = TAIWAN[1]
    totw = lambda s: ''.join(tw.get(c, c) for c in s)
    std = {}
    for k, v in tw.items(): std.setdefault(v, k)
    if name == 'T2S':
        c = {k: v[0] for k, v in opencc(ext, 'TSCharacters').items()}
        for t, s in std.items(): c.setdefault(t, c.get(s, t))
        w = {}
        for k, v in opencc(ext, 'TSPhrases').items(): w[k] = v[0]; w.setdefault(totw(k), v[0])
        return flat(c, w)
    if name == 'J2T':
        c = {k: totw(v[0]) for k, v in opencc(ext, 'JPShinjitaiCharacters').items()}
        for k, v in tw.items(): c.setdefault(k, v)
        return flat(c, {k: totw(v[0]) for k, v in opencc(ext, 'JPShinjitaiPhrases').items()})
    if name == 'T2J':
        c = {}
        for k, v in opencc(ext, 'JPShinjitaiCharacters').items():
            for t in v: c.setdefault(t, k)
        for t, s in std.items():
            if s in c: c.setdefault(t, c[s])
        return flat(c, {})
    # S2T
    ts = opencc(ext, 'TSCharacters')
    simp = lambda w: ''.join(ts.get(c, [c])[0] for c in w)
    occ = {}
    for l in open(os.path.join(ext, 'McBopomofo', 'Source', 'Data', 'phrase.occ'), encoding='utf-8'):
        p = l.split()
        if len(p) >= 2 and p[0][0] != '#' and p[1].isdigit(): occ[p[0]] = max(occ.get(p[0], 0), int(p[1]))
    total = float(sum(occ.values()))
    cost = lambda n: min(65535, int(round(-1000 * math.log10((n + .5) / total))))
    uni = collections.Counter()
    for w, n in occ.items():
        for c in w: uni[c] += max(n, 1)
    cands = collections.defaultdict(set)
    for s, v in opencc(ext, 'STCharacters').items(): cands[s] |= {totw(x) for x in v}
    for c in uni: cands[simp(c)].add(c)
    char = {s: max(sorted(v), key=lambda y: (uni[y], y == s)) for s, v in cands.items()}
    words = {}
    for w, n in occ.items():
        k = simp(w)
        if bmp(k, w) and (k not in words or (n, w) > words[k]): words[k] = (n, w)
    words = {k: (cost(n), w) for k, (n, w) in words.items()}
    for k, v in opencc(ext, 'STPhrases').items():
        v = totw(v[0])
        if bmp(k, v) and k not in words: words[k] = (cost(1), v)
    return Script(char, lambda c: cost(occ.get(char.get(c, c), 0)), words)


# 命令列入口；--check 比對雜湊 / command line entry; --check compares checksums
def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('names', nargs='*')
    ap.add_argument('--ext', default=os.path.join(ROOT, 'build', 'ext'))
    ap.add_argument('-o', '--out', default=os.path.join(ROOT, 'build', 'conv'))
    ap.add_argument('--check', action='store_true', help='compare with the recorded checksums')
    ap.add_argument('--record', action='store_true')
    a = ap.parse_args()
    names = [n.upper() for n in a.names] or [*CHARSETS, *SCRIPTS]
    os.makedirs(a.out, exist_ok=True)
    want = {l.split()[1]: l.split()[0] for l in open(SUMS) if l[0] != '#'} if os.path.exists(SUMS) else {}
    bad = 0
    for n in names:
        if n in SCRIPTS:
            if not os.path.isdir(os.path.join(a.ext, 'OpenCC')): sys.exit(f'{n}: OpenCC not found; run tools/fetch-sources.sh')
            s = script(n, a.ext); b = s.pack(); info = f', {len(s.words)} words'
        elif n in CHARSETS: b = charset(n); info = ''
        else: sys.exit(f'unknown table {n}')
        h = hashlib.sha256(b).hexdigest()
        with open(os.path.join(a.out, n + '.DCT'), 'wb') as f: f.write(b)
        if a.record: want[n] = h
        elif a.check: bad += want.get(n) != h
        print(f'{n + ".DCT":12} {len(b):7} bytes{info}' + ('  DIFF' if a.check and want.get(n) != h else ''))
    if a.record:
        with open(SUMS, 'w', encoding='utf-8') as f:
            f.write('# tools/mkconv.py 的結果 / checksums of the conversion tables\n# SPDX-License-' 'Identifier: Apache-2.0 OR BSD-2-Clause-Patent\n')
            f.writelines(f'{h} {n}\n' for n, h in sorted(want.items()))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
