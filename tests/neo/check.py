#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""在 MAME 的 AlphaSmart NEO 上執行原廠韌體，用鍵盤測試編輯 applet
Test the editor applet by typing at an AlphaSmart NEO running its original firmware in MAME

  python3 tests/neo/check.py --mame MAME --cab DIR --font DtreFont12.OS3KApp [--seeds 4]

--mame：betawise/mame 的 alphasmart 分支編出的執行檔 / built from the alphasmart branch of betawise/mame
--cab： 從 NEO Manager 3.9.3 的 Data1.cab 解出的檔案。韌體有著作權，不要提交。
        files extracted from Data1.cab of NEO Manager 3.9.3.  The firmware is copyrighted: do not commit it.

1. 用注音打 sentences.txt 的每一句，結果要和這裡另外寫的選詞程式相同，並列出選字正確率。
2. 隨機編輯，包括選聯想詞、換選字鍵、開關聯想詞：文件內容與游標要和這裡的 Python 模型相同。
3. 關機再開，內容還在。
1. Types every sentence in Bopomofo; the result must match an independent word picker here.  Also
   reports how many characters come out right.
2. Random editing, with associated phrases picked, selection keys changed and associations switched
   on and off, must agree with the Python model here, caret included.
3. The text must survive switching off and on.
"""
import argparse
import os
import random
import shutil
import subprocess
import sys
import tempfile
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import big5                 # noqa: E402
import dimec                # noqa: E402

big5.register()
CS = dimec.Charset('big5eten')
APPLETS, APPLETS_END = 0x70000, 0x1F0000
NAMES = {' ': 'Space', '=': 'Equals', '-': 'Minus', '.': 'Period', ',': 'Comma', ';': 'Semicolon',
         "'": 'Quote', '[': 'Left bracket', ']': 'Right bracket', '/': 'Slash', '\\': 'Backslash'}
SHIFT = dict(zip('!@#$%^&*()_+{}|:"<>?', "1234567890-=[]\\;',./"))
# 開機、進選單、選第 2 個 applet / power on, open the menu, pick the second applet
BOOT = ['wait 150', 'key Y', 'wait 200', 'key Enter', 'wait 370', 'key Applets', 'wait 100', 'key Down',
        'wait 60', 'key Enter', 'wait 90']


def typed(text):
    out = []
    for c in text:
        base = SHIFT.get(c, c)
        name = NAMES.get(base, base.upper())
        out.append('key ' + ('Left Shift+' if c in SHIFT or c.isupper() else '') + name)
    return out


# ---------------------------------------------------------------- 詞庫 / dictionary
def load_words(data):
    best = {}
    for reading, value, score in dimec.data_lines(data):
        ph = tuple(dimec.phone(s) for s in reading.split('-'))
        if None in ph or not CS.can(value):
            continue
        k, sc = (ph, CS.norm(value)), max(-32767, min(32767, round(float(score) * 1000)))
        if best.get(k, -99999) < sc:
            best[k] = sc
    return best


def pick(phones, table):
    """分數總和最大的切法 / the cut with the highest total score"""
    n = len(phones)
    b = [(-1e18, '')] * (n + 1)
    b[0] = (0, '')
    for i in range(n):
        for l in range(1, 9):
            w = table.get(phones[i:i + l]) if i + l <= n else None
            if w and b[i][0] + w[0] > b[i + l][0]:
                b[i + l] = (b[i][0] + w[0], b[i][1] + w[1])
    return b[n][1]


def load_assoc(data):
    """每個字的前幾個聯想詞：2 到 4 字的詞依分數，去掉第一個字
    The first associations of each character: words of 2 to 4 characters by score, less the first"""
    best = defaultdict(dict)
    for _, v, score in dimec.data_lines(data):
        if 2 <= len(v) <= 4 and CS.can(v) and CS.size(v) == 2 * len(v) and dimec.dbcs_lead(v[0], CS):
            best[v[0]][v[1:]] = max(float(score), best[v[0]].get(v[1:], -1e9))
    return {k: sorted(d, key=lambda c: -d[c])[:4] for k, d in best.items()}


def readings(text, best):
    """句子的讀音：用全詞庫裡最可能的切法 / a sentence's reading, by its likeliest cut in the full data"""
    by_word = defaultdict(list)
    for (ph, v), sc in best.items():
        if len(ph) == len(v):
            by_word[v].append((sc, ph))
    n = len(text)
    b = [(-1e18, ())] * (n + 1)
    b[0] = (0, ())
    for i in range(n):
        for l in range(1, min(8, n - i) + 1):
            if text[i:i + l] in by_word:
                sc, ph = max(by_word[text[i:i + l]])
                if b[i][0] + sc > b[i + l][0]:
                    b[i + l] = (b[i][0] + sc, b[i][1] + ph)
    return b[n][1]


def syllable_keys(ph):
    """音節碼 -> 大千按鍵 / syllable code to keys of the standard layout"""
    i, m, f, t = ph >> 9, ph >> 7 & 3, ph >> 3 & 15, ph & 7
    return ('1qaz2wsxedcrfv5tgbyhn'[i - 1] if i else '') + ('ujm'[m - 1] if m else '') + \
        ('8ik,9ol.0p;/-'[f - 1] if f else '') + ' 6347'[t]


# ---------------------------------------------------------------- 編輯模型 / editing model
class Model:
    def __init__(self):
        self.docs, self.cur, self.k = [''] * 8, [0] * 8, 0

    def width(self, c):
        return 6 if ord(c) < 128 else 12

    def lines(self):
        """(開頭, 結尾, 是否折行) / (start, end, wrapped)"""
        out, p = [], 0
        for para in self.docs[self.k].split('\n'):
            x, start = 0, p
            for i, c in enumerate(para):
                if x + self.width(c) > 264:
                    out.append((start, p + i, True))
                    start, x = p + i, 0
                x += self.width(c)
            out.append((start, p + len(para), False))
            p += len(para) + 1
        return out

    def near(self, line, x):
        start, end, wrapped = line
        t, px, p = self.docs[self.k], 0, start
        while p < end and px + self.width(t[p]) // 2 < x and not (wrapped and p + 1 >= end):
            px += self.width(t[p])
            p += 1
        return p

    def insert(self, s):
        t, c = self.docs[self.k], self.cur[self.k]
        self.docs[self.k] = t[:c] + s + t[c:]
        self.cur[self.k] = c + len(s)

    def key(self, k):
        t, c, ls = self.docs[self.k], self.cur[self.k], self.lines()
        i = max(n for n, l in enumerate(ls) if l[0] <= c)
        x = sum(map(self.width, t[ls[i][0]:c]))
        if k.startswith('File '):
            self.k = int(k[5:]) - 1
            return
        if k == 'Enter':
            return self.insert('\n')
        if k == 'Backspace' and c:
            t, c = t[:c - 1] + t[c:], c - 1
        elif k == 'Delete':
            t = t[:c] + t[c + 1:]
        elif k == 'Up' and i:
            c = self.near(ls[i - 1], x)
        elif k == 'Down' and i + 1 < len(ls):
            c = self.near(ls[i + 1], x)
        c = {'Left': max(0, c - 1), 'Right': min(len(t), c + 1), 'Home': ls[i][0], 'End': self.near(ls[i], 99999),
             'Left Ctrl+Home': 0, 'Left Ctrl+End': len(t)}.get(k, c)
        self.docs[self.k], self.cur[self.k] = t, c


# ---------------------------------------------------------------- MAME
class Neo:
    def __init__(self, a, work):
        self.mame, self.dir = os.path.abspath(a.mame), work
        for d in ('roms/asneo', 'cfg', 'nv/asneo'):
            os.makedirs(os.path.join(work, d))
        for n in ('os3kneorom.os3kos', 'smallos3kneorom.os3kos'):
            shutil.copy(os.path.join(a.cab, n), os.path.join(work, 'roms', 'asneo', n))
        with open(os.path.join(work, 'cfg', 'asneo.cfg'), 'w') as f:       # 可寫入的 Flash / writable flash
            f.write('<mameconfig version="10"><system name="asneo"><input><port tag=":NOR_PROFILE" type="CONFIG" '
                    'mask="1" defvalue="0" value="1" /></input></system></mameconfig>')
        shutil.copy(os.path.join(HERE, 'neo.lua'), work)
        self.mame_run(['-nvram_directory', 'seed', '-seconds_to_run', '2'])
        with open(os.path.join(work, 'seed', 'asneo', 'flashnv'), 'rb') as f:
            self.seed = f.read()
        self.apps = [os.path.join(a.cab, 'alphawordplus.os3kapp'), os.path.join(a.built, 'DimeEdit.OS3KApp'),
                     a.font, os.path.join(a.built, 'DimeDict.OS3KApp'),
                     os.path.join(a.built, 'DimeAssoc.OS3KApp')]

    def mame_run(self, args):
        subprocess.run([self.mame, 'asneo', '-rompath', 'roms', '-cfg_directory', 'cfg', '-video', 'none', '-sound', 'none',
                        '-nothrottle'] + args, cwd=self.dir, check=True, capture_output=True, timeout=1800,
                       env=dict(os.environ, SDL_VIDEODRIVER='dummy'))

    def fresh(self):
        """清空記憶體，裝好 applet / blank RAM with the applets installed"""
        flash, at = bytearray(self.seed), APPLETS
        for p in self.apps:
            with open(p, 'rb') as f:
                d = f.read()
            flash[at:at + len(d)] = d
            at += len(d)
        assert at <= APPLETS_END, 'applets do not fit'
        shutil.rmtree(os.path.join(self.dir, 'nv', 'asneo'))
        os.makedirs(os.path.join(self.dir, 'nv', 'asneo'))
        with open(os.path.join(self.dir, 'nv', 'asneo', 'flashnv'), 'wb') as f:
            f.write(flash)

    def play(self, actions):
        """執行後回傳 SRAM 的內容 / returns what SRAM holds afterwards"""
        with open(os.path.join(self.dir, 'keys.txt'), 'w') as f:
            f.write('\n'.join(actions + ['wait 30']) + '\n')
        self.mame_run(['-nvram_directory', 'nv', '-seconds_to_run', '9000', '-autoboot_script', 'neo.lua',
                       '-autoboot_delay', '0'])
        with open(os.path.join(self.dir, 'nv', 'asneo', 'ramnv'), 'rb') as f:
            return f.read()


def test_sentences(neo, best, table):
    acts, want, text = list(BOOT), [], open(os.path.join(HERE, 'sentences.txt'), encoding='utf-8').read().split()
    for s in text:
        ph = readings(s, best)
        assert len(ph) <= 20, s
        acts += typed(''.join(map(syllable_keys, ph))) + ['wait 12', 'key Enter', 'wait 4', 'key Enter', 'wait 4']
        want.append(pick(ph, table))
    neo.fresh()
    ram = neo.play(acts)
    good = sum(a == b for w, s in zip(want, text) for a, b in zip(w, s))
    print('sentences: %d, %.1f%% of %d characters right' % (len(text), 100 * good / sum(map(len, text)), sum(map(len, text))))
    data = ('\n'.join(want) + '\n').encode()
    assert data in ram, 'typed text differs'
    assert data in neo.play(['wait 400', 'key Applets', 'wait 60']), 'text lost after switching off'


def test_editing(neo, table, assoc, seed):
    letters, on, shown, picked = False, True, [], 0      # shown：目前的聯想詞 / the associations on screen
    r, e, acts = random.Random(seed), Model(), list(BOOT)
    single = sorted((k[0], v[1]) for k, v in table.items() if len(k) == 1 and k[0] >= 8)     # 不含單獨的聲調 / no bare tones
    moves = ['Left', 'Right', 'Up', 'Down'] * 5 + ['Home', 'End', 'Left Ctrl+Home', 'Left Ctrl+End', 'Enter',
                                                   'File 1', 'File 2', 'Backspace', 'Delete',
                                                   'Left Ctrl+K', 'Left Ctrl+A']
    for _ in range(1500):
        q = r.random()
        if shown and q < .4:                    # 選聯想詞，有時取消 / pick an association, sometimes cancel
            acts += ['key Down', 'wait 3']
            i = r.randrange(5)
            if i < len(shown):
                acts += typed(('asdf' if letters and r.random() < .7 else '1234')[i])
                e.insert(shown[i])
                shown = assoc.get(shown[i][-1], [])
                picked += 1
            else:
                acts.append('key ' + r.choice(['Escape', 'Backspace']))
                shown = []
            acts.append('wait 3')
            continue
        if q < .36:
            ph, v = r.choice(single)
            acts += typed(syllable_keys(ph)) + ['wait 6', 'key Enter', 'wait 3']
            e.insert(v)
            shown = assoc.get(v, []) if on else []
        elif q < .46:
            k, v = r.choice([('A', 'A'), ('B', 'B'), ('<', '，'), ('>', '。'), ('[', '「')])
            acts += typed(k)
            e.insert(v)
            shown = []
        else:
            k = r.choice(moves)
            if k == 'Down' and shown:
                continue
            acts.append('key ' + k)
            if k == 'Left Ctrl+K':
                letters = not letters
                continue
            on ^= k == 'Left Ctrl+A'
            shown = []
            e.key(k)
        acts.append('wait 2')
    acts += typed('Z')                          # 標出游標的位置 / marks where the caret is
    e.insert('Z')
    neo.fresh()
    ram = neo.play(acts)
    for d in e.docs:
        assert d.encode() in ram, 'seed %d: document differs' % seed
    print('editing: seed %d ok, %d and %d characters, %d associations picked' % (seed, len(e.docs[0]), len(e.docs[1]), picked))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mame', required=True)
    ap.add_argument('--cab', required=True)
    ap.add_argument('--font', required=True, help='DTRE 的 DtreFont12.OS3KApp / from DTRE')
    ap.add_argument('--built', default=os.path.join(ROOT, 'build', 'neo'))
    ap.add_argument('--data', default=os.path.join(ROOT, 'build', 'ext', 'McBopomofo', 'Source', 'Data', 'data.txt'))
    ap.add_argument('--limit', type=int, default=409600, help='同 Makefile 的 LIMIT / as LIMIT in the Makefile')
    ap.add_argument('--seeds', type=int, default=4)
    a = ap.parse_args()
    best = load_words(a.data)
    kept = dimec.trim(best, a.limit, CS)
    table, assoc = {}, load_assoc(a.data)
    for ph, v in sorted(kept, key=lambda k: (-kept[k], CS.key(k[1]))):
        table.setdefault(ph, (kept[ph, v], v))
    with tempfile.TemporaryDirectory() as work:
        neo = Neo(a, work)
        test_sentences(neo, best, table)
        for seed in range(1, a.seeds + 1):
            test_editing(neo, table, assoc, seed)
    print('neo: all passed')


if __name__ == '__main__':
    main()
