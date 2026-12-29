#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""dimec.py - DIME 字表編譯器：從原始資料產生字表 / table compiler (from sources).

【中文說明】從原始資料直接產生 DIME 字表格式 1（值存 UTF-16）。依目標平台的
差別只有兩個選項：
  --be              大端序（68k 等）；預設小端序。
  --charset CODEC   只保留目標平台顯示得了的字，例如 DOS 的 Big5 顯示層用 big5eten、
                    GB2312 用 gb2312、日文 cp932、韓文 euc_kr。不給就全部保留。

  python3 dimec.py phrase  data.txt            -o PHRASE.DTB  [--charset big5eten] [--limit 位元組 bytes]
  python3 dimec.py assoc   data.txt            -o ASSOC.DTB   [--charset big5eten] [--top 18]
  python3 dimec.py cin     cangjie.cin         -o CANGJIE.DTB [--charset big5eten] [--auto]
                           [--label 名稱] [--sellbl 選字]
  python3 dimec.py skk     SKK-JISYO.ML ...    -o SKKDIC.DTB  [--charset cp932] [--max-cand 16]
  python3 dimec.py mozc    <mozc>/src/data/dictionary_oss classes.txt -o MOZC.DTB
                           [--charset cp932] [--no-proper] [--max-cost N] [--max-cand 8]
  python3 dimec.py hangul                      -o HANGUL.DTB
  python3 dimec.py hanja   Unihan_Readings.txt -o HANJA.DTB   [--charset euc_kr]

來源與授權：data.txt 是小麥注音（McBopomofo，MIT）的詞庫；SKK 辭書是 GPL-2.0 以上，
轉出的字表也是 GPL；Mozc 辭書（BSD-3／IPAdic）散佈時須附上它的版權與免責聲明；
Unihan 是 Unicode License v3。格式說明見 docs/TABLES.md。

--limit 給空間小的平台用：單字全留，詞依分數由高到低收到這個大小為止；0 = 只留單字。
--limit is for small platforms: every single character is kept, then words from the highest score
down until the file reaches this size; 0 keeps single characters only.

給 --charset 時，字會先經過那個編碼來回一次（例如 big5eten 的 ¥ -> ￥、cp932 的 〜 -> ～），
同分的詞也照那個編碼的碼排序。所有字表的配方在 tools/mktables.py。
With --charset, text takes a round trip through that codec and ties sort by its codes.
All table recipes are in tools/mktables.py.
"""
import argparse, glob, os, struct, sys
from collections import OrderedDict, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dimefmt as F

INITIALS = 'ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙ'
MEDIALS, FINALS, TONES = 'ㄧㄨㄩ', 'ㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ', 'ˊˇˋ˙'


class Charset:
    """--charset 過濾：can(s) = 能不能表示；size(s) = 位元組數（無 charset 時用 UTF-16 單位數）"""
    def __init__(self, name):
        self.name = name

    # 這個編碼有沒有整個字串 / can the charset encode the whole string?
    def can(self, s):
        if not self.name:
            return True
        if self.name == 'big5eten' and max(s, default='') > '\uffff':     # 倚天的 3 個部件，顯示層只有 BMP / DTRE's fonts are BMP only
            return False
        try:
            s.encode(self.name)
            return True
        except UnicodeError:
            return False

    def norm(self, s):
        """來回一次之後的字 / the text after a round trip through the codec"""
        return s.encode(self.name).decode(self.name) if self.name else s

    def key(self, s):
        """同分時的排序：目標編碼的位元組，沒有就用碼位 / order of equal scores: the bytes in the target charset, else the code point"""
        return list(s.encode(self.name)) if self.name else [ord(c) for c in s]

    # 在這個編碼佔幾個單位 / length in units of this charset
    def size(self, s):
        return len(s.encode(self.name)) if self.name else len(F.units(s))


# 注音字串 -> 音節碼（見 docs/TABLES.md） / Bopomofo string to syllable code, see docs/TABLES.md
def phone(syl):
    i = m = f = t = 0
    s = syl
    if s and s[0] in INITIALS: i = INITIALS.index(s[0]) + 1; s = s[1:]
    if s and s[0] in MEDIALS:  m = MEDIALS.index(s[0]) + 1; s = s[1:]
    if s and s[0] in FINALS:   f = FINALS.index(s[0]) + 1; s = s[1:]
    if s and s[0] in TONES:    t = TONES.index(s[0]) + 1; s = s[1:]
    if s or not (i or m or f or t):
        return None
    return (i << 9) | (m << 7) | (f << 3) | t


# 詞庫檔裡有三欄的資料行 / the three-column data lines of a phrase file
def data_lines(path):
    for line in open(path, encoding='utf-8'):
        if line.startswith(('#', '_')):
            continue
        p = line.split()
        if len(p) == 3:
            yield p


# ---------------------------------------------------------------- phrase
def cmd_phrase(a, cs):
    """(讀音, 值) 取最高分；群組依（長度、後續音節、分數高到低、值的編碼）排序。
    Keep the best score of each (reading, value); groups are sorted by length, later syllables, falling
    score, then the value's code."""
    best = {}
    for reading, value, score in data_lines(a.src[0]):
        ph = tuple(phone(s) for s in reading.split('-'))
        if None in ph or not cs.can(value) or len(F.units(value)) > 255 or len(ph) > 255:
            continue
        value = cs.norm(value)
        sc = max(-32767, min(32767, round(float(score) * 1000)))
        if best.get((ph, value), -99999) < sc:
            best[(ph, value)] = sc
    if a.limit is not None:
        best = trim(best, a.limit, cs)
    groups = defaultdict(list)
    for (ph, v), sc in best.items():
        groups[ph[0]].append((len(ph), ph[1:], -sc, cs.key(v), v))
    recs = {p: [(n, rest, -nsc, v) for n, rest, nsc, _, v in sorted(g)] for p, g in groups.items()}
    return F.write_phrase(recs, a.order)


def trim(best, limit, cs):
    """單字全留，詞依分數收到 limit 位元組為止
    Keep every single character, then words by score until the file reaches limit bytes."""
    size = lambda k: 4 + 2 * (len(k[0]) - 1) + 2 * len(F.units(k[1]))
    keep = {k: sc for k, sc in best.items() if len(k[0]) == 1}
    total = 64 + 8 * F.NPHONES + sum(map(size, keep))
    words = sorted((k for k in best if len(k[0]) > 1), key=lambda k: (-best[k], k[0], cs.key(k[1])))
    for k in words:
        total += size(k)
        if total > limit:
            break
        keep[k] = best[k]
    return keep


# ---------------------------------------------------------------- assoc
def cmd_assoc(a, cs):
    """以 X 開頭、2–4 字的詞，取分數最高的前 N 個後續部分。
    給 --charset 時另外要求每個字都是雙位元組（同 DOSIME 的 Big5 規則）。
    For words of 2-4 characters starting with X, keep the N best remainders; with --charset every
    character must also be double-byte."""
    best = defaultdict(dict)
    for _, value, score in data_lines(a.src[0]):
        if not 2 <= len(value) <= 4 or not cs.can(value):
            continue
        if cs.name and (cs.size(value) != 2 * len(value) or not dbcs_lead(value[0], cs)):
            continue
        k, cont, sc = value[0], value[1:], float(score)
        if sc > best[k].get(cont, -1e9):
            best[k][cont] = sc
    ents = [(k, [c for c, _ in sorted(conts.items(), key=lambda kv: -kv[1])])
            for k, conts in best.items()]
    return F.write_assoc(ents, a.order, a.top)


def dbcs_lead(ch, cs):
    """Big5 規則：第一個字要在字型索引範圍內（前導 A1–FE）/ Big5 index range"""
    b = ch.encode(cs.name)
    trails = set(range(0x40, 0x7F)) | set(range(0xA1, 0xFF))
    return len(b) == 2 and 0xA1 <= b[0] <= 0xFE and b[1] in trails if cs.name in ('cp950', 'big5eten') else True


# ---------------------------------------------------------------- cin
def parse_cin(path):
    d, ent, sect = {'keyname': {}}, [], None
    for raw in open(path, encoding='utf-8', errors='replace'):
        line = raw.rstrip('\r\n')
        if not line or line.startswith('#'):
            continue
        if line.startswith('%'):
            w = line.split(None, 2)
            key = w[0][1:]
            if key in ('keyname', 'chardef') and len(w) > 1 and w[1] in ('begin', 'end'):
                sect = key if w[1] == 'begin' else None
                continue
            d[key] = w[1] if len(w) > 1 else ''
            continue
        p = line.split(None, 1)
        if len(p) != 2:
            continue
        if sect == 'keyname':
            d['keyname'][p[0]] = p[1].strip()
        elif sect == 'chardef':
            ent.append((p[0], p[1].strip()))
    return d, ent


def fit(s, cs, limit):
    """s 的最長前綴，編碼後 <= limit 位元組（無 charset：UTF-16 單位）/ longest prefix that fits"""
    out = ''
    for ch in s:
        if cs.size(out + ch) > limit:
            break
        out += ch
    return out


# .cin 表格 -> 種類 3 / .cin table to kind 3
def cmd_cin(a, cs):
    d, ent = parse_cin(a.src[0])
    keep = 'keep_key_case' in d
    rows = []
    for k, v in ent:
        if not keep:
            k = k.lower()
        if not cs.can(v) or not k.isascii():
            continue
        kb = k.encode('ascii')
        if not kb or len(kb) > 12 or cs.size(v) > 16 or any(c < 0x21 or c > 0x7E for c in kb):
            continue
        rows.append((kb, v))
    rows.sort(key=lambda r: r[0])
    seen, uniq = set(), []
    for r in rows:
        if r not in seen:
            seen.add(r); uniq.append(r)
    rows = uniq
    if not rows:
        sys.exit('no usable entries')
    names = {}
    for k, n in d['keyname'].items():
        kk = k if keep else k.lower()
        if len(kk) != 1 or not 0x21 <= ord(kk) <= 0x7E:
            continue
        nm = fit(n, cs, 2) if cs.can(n) else ''
        names[ord(kk)] = nm or kk
    for kb, _ in rows:                              # 沒有名稱的鍵顯示自己 / own char
        for c in kb:
            names.setdefault(c, chr(c))
    sel = (d.get('selkey') or '1234567890')[:10]
    name = a.label or d.get('cname') or d.get('ename', 'TABLE').split(':')[0]
    flags = (F.TF_AUTO if a.auto else 0) | (F.TF_CASE if keep else 0)
    return F.write_table(rows, a.order, flags, F.KEY_ASCII, sel, name[:4], a.sellbl, names)


# ---------------------------------------------------------------- skk
OKURI = {
    'a': 'あ', 'i': 'い', 'u': 'う', 'e': 'え', 'o': 'お',
    'k': 'かきくけこ', 'g': 'がぎぐげご', 's': 'さしすせそ', 'z': 'ざじずぜぞ', 'j': 'じ',
    't': 'たちつてとっ', 'd': 'だぢづでど', 'n': 'なにぬねのん', 'h': 'ひふほ',
    'b': 'ばびぶべぼ', 'p': 'ぱぴぷぺぽ', 'm': 'まみむめも', 'y': 'やゆよ',
    'r': 'らりるれろ', 'w': 'わ', 'c': 'ち', 'f': 'ふ', 'v': 'ゔ', 'x': 'ぁぃぅぇぉ',
}


# SKK 辭書 -> 送りなし、送りあり 兩張表 / SKK dictionary into entries without and with okurigana
def parse_skk(path, maxcand):
    out, ari = OrderedDict(), OrderedDict()
    for raw in open(path, encoding='euc_jis_2004', errors='replace'):
        if raw.startswith(';') or ' /' not in raw:
            continue
        yomi, rest = raw.rstrip('\n').split(' /', 1)
        cands = []
        for c in rest.split('/'):
            c = c.split(';')[0]
            if not c or c.startswith('(') or c in cands:
                continue
            cands.append(c)
        cands = cands[:maxcand]
        if yomi and yomi[-1].isascii() and yomi[-1].isalpha() and len(yomi) > 1:
            stem, cons = yomi[:-1], yomi[-1]
            for kana in OKURI.get(cons, ''):
                ari.setdefault(stem + kana, []).extend(c + kana for c in cands)
        elif all('ぁ' <= ch <= 'ゖ' or ch == 'ー' for ch in yomi):
            out.setdefault(yomi, []).extend(cands)
    return out, ari


def is_reading(s):
    """讀音緩衝區只放平假名與ー（最多 8 個）；其他鍵（mkskk 把英文縮寫的送りあり也展開了）
    永遠查不到，丟掉。
    The reading buffer holds only hiragana and ー, at most 8; other keys could never be found, so they are dropped."""
    return 0 < len(s) <= 8 and all('ぁ' <= c <= 'ゖ' or c == 'ー' for c in s)


def cmd_skk(a, cs):
    """送りなし前 4、送りあり前 4、各再 4，再接其餘；鍵 = 讀音（UTF-16BE）。
    Order: 4 entries without okurigana, 4 with, 4 more of each, then the rest; key = reading."""
    nasi, ari = OrderedDict(), OrderedDict()
    for p in a.src:
        n, r = parse_skk(p, a.max_cand)
        for k, v in n.items(): nasi.setdefault(k, []).extend(v)
        for k, v in r.items(): ari.setdefault(k, []).extend(v)
    rows = []
    for k in list(nasi) + [k for k in ari if k not in nasi]:
        n, r = nasi.get(k, []), ari.get(k, [])
        cands = n[:4] + r[:4] + n[4:8] + r[4:8] + n[8:] + r[8:]
        if not cs.can(k) or cs.size(k) > 16 or not is_reading(k):
            continue
        seen = []
        for c in cands:
            if cs.can(c) and cs.size(c) <= 16 and c not in seen and c != k:
                seen.append(c)
        rows += [(F.key16(k), i, c) for i, c in enumerate(seen[:a.max_cand])]
    rows.sort(key=lambda r: (r[0], r[1]))
    return F.write_table([(k, cs.norm(c)) for k, _, c in rows], a.order, F.TF_CONV, F.KEY_UTF16,
                         '1234567890', '漢字', '候補', None)


# ---------------------------------------------------------------- mozc
def kcode(s):
    """讀音碼：ぁ(U+3041)–ん(U+3093) = 01–53h，ー = 54h（和編碼無關）/ reading code, independent of any charset"""
    out = bytearray()
    for ch in s:
        if ch == 'ー':
            out.append(0x54)
        elif 'ぁ' <= ch <= 'ん':
            out.append(ord(ch) - 0x3040)
        else:
            return None
    return bytes(out)


# 平假名轉片假名 / hiragana to katakana
def kata(s):
    return ''.join(chr(ord(c) + 0x60) if 'ぁ' <= c <= 'ゖ' else c for c in s)


def cmd_mozc(a, cs):
    """同 mkmozc.py；值存 UTF-16，'=' = 和讀音相同（平假名），'K' = 讀音的片假名。
    Values are UTF-16; '=' equals the reading in hiragana, 'K' is the reading in katakana."""
    d, classes = a.src[0], a.src[1]
    lines = [l for l in open(classes) if not l.startswith('#')]
    NC, Q = map(int, lines[0].split())
    rc = list(map(int, lines[1].split()))
    lc = list(map(int, lines[2].split()))
    M = [list(map(int, l.split())) for l in lines[3:3 + NC]]
    pos = {}
    for l in open(d + '/id.def', encoding='utf-8'):
        i, p = l.rstrip('\n').split(' ', 1)
        pos[int(i)] = p
    ents = {}
    for f in sorted(glob.glob(d + '/dictionary0*.txt')):
        for line in open(f, encoding='utf-8'):
            r, l, rr, c, s = line.rstrip('\n').split('\t')[:5]
            l, rr, c = int(l), int(rr), int(c)
            if len(r) > 8 or c > a.max_cost:
                continue
            if a.no_proper and '固有名詞' in pos[l] and '地域' not in pos[l]:
                continue
            k = kcode(r)
            if k is None:
                continue
            if s == r:
                v = '='
            elif s == kata(r):
                v = 'K'
            else:
                if not cs.can(s) or cs.size(s) > 16:
                    continue
                v = cs.norm(s)
            ents.setdefault(k, []).append((min(round(c / Q), 255), lc[l], rc[rr], v))
    recs = []
    for k in sorted(ents):
        cands, seen = [], set()
        for e in sorted(ents[k], key=lambda e: e[0]):
            key = (e[1], e[2], e[3])
            if key in seen:
                continue
            seen.add(key)
            cands.append(e)
            if len(cands) >= a.max_cand:
                break
        recs.append((k, cands))
    unk = 1851                                      # 名詞,一般 / common noun
    params = (NC, rc[0], lc[0], lc[unk], rc[unk], 255)
    return F.write_mozc(recs, M, params, a.order, '1234567890', '漢字', '候補')


# ---------------------------------------------- 韓文、漢字 / Hangul, hanja
def cmd_hangul(a, cs):
    """韓文兩套式：組字規則在 DIME 裡，字表只帶名稱與旗標（不再需要 KS X 1001 音節表：
    顯示不了的音節由前端的 can_output 決定）。
    Hangul 2-beolsik: DIME itself has the rules, so the table holds only names and flags."""
    return F.write_table([], a.order, F.TF_HANGUL, F.KEY_ASCII, '1234567890', '한글', '', None, K=1)


def cmd_hanja(a, cs):
    """Unihan kHangul 讀音；鍵 = 讀音音節（UTF-16BE），值 = 漢字。
    --charset euc_kr 時只留 KS X 1001 的漢字（同 DOSIME），同一讀音依 KS X 1001 順序。
    Unihan kHangul readings: key = the syllable, value = the hanja.  With --charset euc_kr only hanja of KS X 1001
    are kept, in that standard's order."""
    rows = set()
    for line in open(a.src[0], encoding='utf-8'):
        if line.startswith('#') or '\tkHangul\t' not in line:
            continue
        cp, _, val = line.rstrip('\n').split('\t')
        ch = chr(int(cp[2:], 16))
        if cs.name:
            try:
                hb = ch.encode(cs.name)
            except UnicodeError:
                continue
            if cs.name == 'euc_kr' and (len(hb) != 2 or not 0xCA <= hb[0] <= 0xFD):
                continue
        for r in val.split():
            r = r.split(':')[0]
            if len(r) == 1 and cs.can(r) and (not cs.name or cs.size(r) == 2):
                rows.add((r, ch))
    order = (lambda rc: (F.key16(rc[0]), rc[1].encode(cs.name))) if cs.name else \
            (lambda rc: (F.key16(rc[0]), ord(rc[1])))
    rows = sorted(rows, key=order)
    return F.write_table([(F.key16(r), h) for r, h in rows], a.order, F.TF_CONV, F.KEY_UTF16,
                         '1234567890', '漢字', '漢字', None)


def cmd_codepage(a, cs):
    """前端用的輸出編碼表（Unicode -> 本地碼），例如 DOS 的 Big5 顯示層：
         dimec.py codepage --charset big5eten --cpnum 950 -o BIG5.DTB
       只收雙位元組碼與 80h 以上的單位元組碼；ASCII 一律照原樣。
    Encoder table for frontends, Unicode to local code, for example for a Big5 display on DOS.  Only
    double-byte codes and single bytes from 80h are listed; ASCII is always itself."""
    if not cs.name:
        sys.exit('codepage needs --charset')
    pairs = {}
    singles = [bytes([b]) for b in range(0x80, 0x100)]
    doubles = [bytes([l, t]) for l in range(0x81, 0xFF) for t in range(0x40, 0xFF)]
    for b in singles + doubles:
        try:
            ch = b.decode(cs.name)
        except UnicodeError:
            continue
        if len(ch) != 1 or ord(ch) < 0x80 or not cs.can(ch):
            continue
        try:
            canon = ch.encode(cs.name)          # 同一個字有兩個碼時取編碼器的選擇 / of two codes for one character, keep the encoder's
        except UnicodeError:
            continue
        if canon != b or ord(ch) in pairs:
            continue
        pairs[ord(ch)] = int.from_bytes(b, 'big')
    return F.write_codepage(list(pairs.items()), a.order, a.cpnum)


CMDS = {'phrase': (cmd_phrase, 1), 'assoc': (cmd_assoc, 1), 'cin': (cmd_cin, 1),
        'skk': (cmd_skk, -1), 'mozc': (cmd_mozc, 2), 'hangul': (cmd_hangul, 0),
        'hanja': (cmd_hanja, 1), 'codepage': (cmd_codepage, 0)}


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser(description='DIME table compiler')
    ap.add_argument('cmd', choices=CMDS)
    ap.add_argument('src', nargs='*')
    ap.add_argument('-o', '--out', required=True)
    ap.add_argument('--be', action='store_true', help='big-endian (68k)')
    ap.add_argument('--charset', help='keep only what this codec can encode (big5eten, gb2312, cp932, euc_kr, ...)')
    ap.add_argument('--limit', type=int, help='phrase: largest file size in bytes')
    ap.add_argument('--top', type=int, default=18)
    ap.add_argument('--auto', action='store_true')
    ap.add_argument('--label')
    ap.add_argument('--sellbl', default='選字')
    ap.add_argument('--max-cand', type=int, default=None)
    ap.add_argument('--max-cost', type=int, default=99999)
    ap.add_argument('--no-proper', action='store_true')
    ap.add_argument('--cpnum', type=int, default=0, help='codepage: code page number to record')
    a = ap.parse_args()
    fn, nsrc = CMDS[a.cmd]
    if (nsrc >= 0 and len(a.src) != nsrc) or (nsrc < 0 and not a.src):
        ap.error(f'{a.cmd}: wrong number of source files')
    if a.max_cand is None:
        a.max_cand = 8 if a.cmd == 'mozc' else 16
    if a.charset == 'big5eten':
        import big5
        big5.register()
    if a.charset == 'hannom':
        import hannom
        hannom.register()
    a.order = 1 if a.be else 0
    out = fn(a, Charset(a.charset))
    open(a.out, 'wb').write(out)
    print(f'{a.out}: {len(out)} bytes')


if __name__ == '__main__':
    main()
