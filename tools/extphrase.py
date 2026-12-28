#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""extphrase.py - 在注音詞庫（種類 1）補上 Big5 以外的單字
                  add single characters beyond Big5 to a Bopomofo phrase table

  python3 tools/extphrase.py PHRASE.DTB -o PHRASEX.DTB --chars extra.txt [--be]

讀音取自 pypinyin（MIT，pip install pypinyin）。拼音和音節碼的對照不寫死：拿詞庫裡已有的
單字，逐一和 pypinyin 的讀音比對，由多數決學出來，所以也順便驗證了讀音資料。
簡體字、日文新字體先用 OpenCC 的對照表（--map，Apache-2.0）找到正體字，沿用字庫裡的讀音
（台灣讀音，例如 发 用發、髮的）；沒有對照的才用 pypinyin。
新字排在同音的原有單字之後（分數比全表最低的還低），不影響原本的選詞結果。
Readings come from pypinyin (MIT).  The map from pinyin to phone codes is learnt by majority vote
from the characters already in the table, which also checks the data.  Simplified and Japanese forms take
the readings of their traditional characters through OpenCC's tables (--map, Apache-2.0), so they
follow the usage of the table (Taiwan); pypinyin covers the rest.  New characters sort after
the existing ones, with scores below the table's minimum, so conversion results do not change.
"""
import argparse, collections, os, struct, sys, unicodedata
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dimefmt


def load(path):
    """-> (recs, maxlen)，recs 的格式同 dimefmt.write_phrase / same shape as write_phrase takes"""
    b = open(path, 'rb').read()
    if b[:4] != b'DIME' or b[4] != dimefmt.KIND_PHRASE:
        sys.exit(f'{path}: not a phrase table')
    e, c16 = ('>', 'utf-16-be') if b[6] else ('<', 'utf-16-le')
    idx, area = struct.unpack_from(e + 'II', b, 16)
    recs = {}
    for ph in range(dimefmt.NPHONES):
        off, size, n = struct.unpack_from(e + 'IHH', b, idx + 8 * ph)
        o = area + off
        for _ in range(n):
            syl, ln, sc = struct.unpack_from(e + 'BBh', b, o)
            rest = struct.unpack_from(e + '%dH' % (syl - 1), b, o + 4)
            o += 4 + 2 * (syl - 1)
            recs.setdefault(ph, []).append((syl, rest, sc, b[o:o + 2 * ln].decode(c16)))
            o += 2 * ln
    return recs, b[36]


# pypinyin 的讀音 / readings from pypinyin
def readings(ch):
    from pypinyin import pinyin_dict
    return [r for r in pinyin_dict.pinyin_dict.get(ord(ch), '').split(',') if r]


TONES = {'\u0304': 0, '\u0301': 1, '\u030c': 2, '\u0300': 3}    # 音節碼的聲調欄：一聲 0 … 輕聲 4 / tone field of a syllable code, neutral = 4


def split(r):
    """'fà' -> ('fa', 3)；沒有調號是輕聲 4 / no mark: neutral"""
    tone, out = 4, ''
    for c in unicodedata.normalize('NFD', r):
        if c in TONES:
            tone = TONES[c]
        else:
            out += c
    return unicodedata.normalize('NFC', out), tone


def learn(single):
    """拼音（不含聲調）-> 音節碼 >> 3 / toneless pinyin -> phone >> 3.
    回傳 (對照, 一致率) / returns (map, agreement)"""
    votes = collections.defaultdict(collections.Counter)
    for ch, phones in single.items():
        rs = [split(r) for r in readings(ch)]
        if len(rs) == 1 and len(phones) == 1:           # 只用沒有破音的字 / unambiguous only
            ph = next(iter(phones))
            if ph & 7 == rs[0][1]:                      # 聲調也要相同，擋掉兩岸讀音不同的字
                votes[rs[0][0]][ph >> 3] += 1           # same tone: skips cross-strait differences
    return ({p: v.most_common(1)[0][0] for p, v in votes.items()},
            sum(v.most_common(1)[0][1] for v in votes.values()) / max(1, sum(sum(v.values()) for v in votes.values())))


# 找出原字庫沒有的字，配上讀音和低於門檻的分數後加入 / add characters missing from the table, with readings and scores below the threshold
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('table')
    ap.add_argument('-o', '--out', required=True)
    ap.add_argument('--chars', required=True, help='UTF-8，依常用程度排序 / characters, most common first')
    ap.add_argument('--map', action='append', default=[],
                    help='OpenCC 字表：字 TAB 正體字（空白分開）/ OpenCC table: char TAB traditional forms')
    ap.add_argument('--rmap', action='append', default=[], help='同上，左右相反 / the same, reversed')
    ap.add_argument('--be', action='store_true')
    ap.add_argument('--max-readings', type=int, default=4)
    a = ap.parse_args()
    recs, maxlen = load(a.table)
    single = {}
    for ph, l in recs.items():
        for n, rest, sc, v in l:
            if n == 1 and len(v) == 1:
                single.setdefault(v, set()).add(ph)
    low = min(sc for l in recs.values() for n, _, sc, v in l)
    pmap, agree = learn(single)
    trad = {}
    for path, rev in [(f, 0) for f in a.map] + [(f, 1) for f in a.rmap]:
        for line in open(path, encoding='utf-8'):
            if '\t' in line and line[0] != '#':
                k, v = line.rstrip('\n').split('\t')[:2]
                for t in v.split():
                    k2, t2 = (t, k) if rev else (k, t)
                    trad.setdefault(k2, []).append(t2)
    extra = [c for c in dict.fromkeys(open(a.chars, encoding='utf-8').read()) if c > ' ' and c not in single]
    added, none, unknown = 0, [], collections.Counter()
    new = {}
    for k, ch in enumerate(extra):
        # 依正體字讀音的常用程度排 / the traditional forms' readings, most frequent first
        got = sorted({(-sc2, ph) for t in trad.get(ch, []) for ph in single.get(t, ())
                      for n, _, sc2, v in recs[ph] if n == 1 and v == t})
        phs = list(dict.fromkeys(ph for _, ph in got))
        for r in ([] if phs else readings(ch)):
            base, tone = split(r)
            if base not in pmap:
                unknown[r] += 1
            elif pmap[base] << 3 | tone not in phs:
                phs.append(pmap[base] << 3 | tone)
        if not phs:
            none.append(ch)
        sc = max(-32768, low - 500 - k)
        for ph in phs[:a.max_readings]:
            new.setdefault(ph, []).append((1, (), sc, ch))
            added += 1
    for ph, l in new.items():
        old = recs.get(ph, [])
        k = sum(1 for r in old if r[0] == 1)            # 單字在群組最前面 / singles lead the group
        assert all(r[0] == 1 for r in old[:k])
        recs[ph] = old[:k] + l + old[k:]
    out = dimefmt.write_phrase(recs, 1 if a.be else 0, maxlen, low if new else 0)
    open(a.out, 'wb').write(out)
    top = max((sum(1 for r in l if r[0] == 1), ph) for ph, l in recs.items())
    print(f'{a.out}: +{len(extra) - len(none)} characters ({added} readings), {len(out)} bytes; '
          f'{len(pmap)} syllables learnt, {agree:.1%} agreement; busiest syllable {top[0]} characters')
    if none:
        print(f'  no reading: {len(none)} {"".join(none[:60])}')
    if unknown:
        print('  syllables not in the table:', ' '.join(r for r, _ in unknown.most_common(30)))


if __name__ == '__main__':
    main()
