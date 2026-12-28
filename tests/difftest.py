#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""difftest.py - DIME vs the recorded behaviour of DOSIME 2.3, key by key.

【中文說明】tests/golden/<組合>.txt 是固定的測試資料：隨機按鍵、每按一個鍵之後第 26 列的內容，
以及程式最後收到的文字，錄自 DIME 的前身 DOSIME 2.3。這裡把同樣的按鍵送給
  (1) host 的 DIME（build/dimehost，經過 frontends/dos/doskey.c），或
  (2) --dos3：模擬器（tests/pcemu，Unicorn）裡執行的 DOSIME 3（build/dos/DOSIME.COM），
逐鍵比對。字表要用 tools/fetch-sources.sh 的固定版本產生。
The golden files hold random keys, the text of row 26 after every key and the text the program
received, recorded from DOSIME 2.3, the predecessor of DIME.

  python3 tests/difftest.py [--session all] [--seeds 20] [--dos3]
  --dos3 --utf8：顯示層回報 code page 65001（DTRE /C65001），輸出 UTF-8；用固定資料的按鍵，和 host 版比對
                 the display layer reports code page 65001; the golden keys, compared with the host build
  python3 tests/difftest.py --update     有意改變行為時，用 host 版重寫 / rewrite after an intended change
"""
import argparse, os, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

SC = {c: s for s, row in [(0x02, '1234567890-='), (0x10, 'qwertyuiop[]'), (0x1E, "asdfghjkl;'"),
                          (0x2C, 'zxcvbnm,./')] for s, c in zip(range(s, s + 20), row)}
DACHEN = dict(zip('ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ',
                  '1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/-'))
INI, MED, FIN = 'ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙ', 'ㄧㄨㄩ', 'ㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ'
TONEKEY = {1: '6', 2: '3', 3: '4', 4: '7'}


# 字元 -> (BIOS 按鍵, Shift 狀態) / character to (BIOS key, shift state)
def k(ch, sh=0):
    return ((SC.get(ch.lower(), 0x39 if ch == ' ' else 0) << 8) | ord(ch), sh)


def phones_in_dict():
    """有詞開頭的音節 / phones that start at least one word (from the index of PHRASE.DTB)"""
    b = open(table_path('PHRASE'), 'rb').read()
    ioff = struct.unpack_from('<I', b, 0x10)[0]
    return [p for p in range(1 << 14) if struct.unpack_from('<H', b, ioff + p * 8 + 4)[0]]


def setup():
    """註冊 hannom 編碼，回傳音節表 / register the hannom codec, return the phones"""
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    import big5, hannom
    hannom.register()
    big5.register()
    PHONES[:] = phones_in_dict()
    return PHONES


# 音節碼 -> 大千的按鍵 / syllable code to keys of the standard layout
def syl_keys(p):
    i, m, f, t = p >> 9, (p >> 7) & 3, (p >> 3) & 15, p & 7
    s = ''
    if i: s += DACHEN[INI[i - 1]]
    if m: s += DACHEN[MED[m - 1]]
    if f: s += DACHEN[FIN[f - 1]]
    return [k(c) for c in s] + [k(TONEKEY[t]) if t else k(' ')]


# 依權重產生注音的隨機操作 / random actions for the phrase engine, by weight
def gen(rng, phones, n):
    seq = []
    acts = [('syl', 40), ('down', 6), ('digit', 7), ('space', 5), ('left', 3), ('right', 2),
            ('home', 1), ('end', 1), ('bs', 5), ('esc', 2), ('enter', 6), ('alt', 3),
            ('punct', 2), ('shiftA', 1), ('pgdn', 3), ('pgup', 1), ('shiftdig', 4),
            ('toggle', 1), ('partial', 3), ('e0pgdn', 1), ('f1', 1), ('ctrlx', 1), ('up', 1)]
    pool = [a for a, w in acts for _ in range(w)]
    while len(seq) < n:
        a = rng.choice(pool)
        if a == 'syl':     seq += syl_keys(rng.choice(phones))
        elif a == 'down':  seq.append((0x5000, 0))
        elif a == 'digit': seq.append(k(rng.choice('1234567890')))
        elif a == 'space': seq.append(k(' '))
        elif a == 'left':  seq.append((0x4B00, 0))
        elif a == 'right': seq.append((0x4D00, 0))
        elif a == 'home':  seq.append((0x4700, 0))
        elif a == 'end':   seq.append((0x4F00, 0))
        elif a == 'up':    seq.append((0x4800, 0))
        elif a == 'bs':    seq.append((0x0E08, 0))
        elif a == 'esc':   seq.append((0x011B, 0))
        elif a == 'enter': seq.append((0x1C0D, 0))
        elif a == 'alt':   seq.append(((0x79 + rng.randrange(3)) << 8, 0x08))
        elif a == 'punct': seq.append((0x333C, 0x02))
        elif a == 'shiftA': seq.append((0x1E41, 0x02))
        elif a == 'pgdn':  seq.append((0x5100, 0))
        elif a == 'pgup':  seq.append((0x4900, 0))
        elif a == 'e0pgdn': seq.append((0x51E0, 0))
        elif a == 'f1':    seq.append((0x3B00, 0))
        elif a == 'ctrlx': seq.append((0x2D18, 0x04))
        elif a == 'shiftdig':
            d = rng.randrange(10)
            seq.append((((0x02 + d) << 8) | ord('!@#$%^&*()'[d]), 0x02))
        elif a == 'toggle': seq.append((0x3920, 0x04))
        elif a == 'partial': seq.append(k(rng.choice('1qaz2wsxujm8ik,9ol.0p;/-')))
    return seq


ROMAJI = ('a i u e o ka ki ku ke ko sa shi su se so ta chi tsu te to na ni nu ne no ha hi fu he ho '
          'ma mi mu me mo ya yu yo ra ri ru re ro wa wo n ga gi gu ge go za ji zu ze zo da de do '
          'ba bi bu be bo pa pi pu pe po kya kyu kyo sha shu sho cha chu cho nya ryo gyo ja ju jo '
          'tte kka sse ppa nn - , .').split()
CYCLE = (0x3920, 0x06)
E0LEFT, E0RIGHT = (0x4BE0, 0), (0x4DE0, 0)


def gen_table(rng, n, letters, extra=(), cycle=False, words=None):
    """查表引擎的隨機按鍵：字根、空白、選字、翻頁、Enter／Esc／BS、其他鍵
    Random keys for table engines: radicals, Space, selection, paging, editing and unrelated keys"""
    seq = []
    acts = [('key', 40), ('space', 8), ('digit', 8), ('enter', 4), ('esc', 2), ('bs', 4),
            ('pgdn', 2), ('down', 2), ('left', 2), ('right', 2), ('e0l', 1), ('e0r', 1),
            ('f1', 1), ('ctrlx', 1), ('punct', 1), ('upper', 1)] + list(extra)
    if cycle:
        acts.append(('cycle', 3))
    pool = [a for a, w in acts for _ in range(w)]
    while len(seq) < n:
        a = rng.choice(pool)
        if a == 'key':
            seq += [k(c) for c in (rng.choice(words) if words else rng.choice(letters))]
        elif a == 'space': seq.append(k(' '))
        elif a == 'digit': seq.append(k(rng.choice('1234567890')))
        elif a == 'enter': seq.append((0x1C0D, 0))
        elif a == 'esc':   seq.append((0x011B, 0))
        elif a == 'bs':    seq.append((0x0E08, 0))
        elif a == 'pgdn':  seq.append((0x5100, 0))
        elif a == 'down':  seq.append((0x5000, 0))
        elif a == 'left':  seq.append((0x4B00, 0))
        elif a == 'right': seq.append((0x4D00, 0))
        elif a == 'e0l':   seq.append(E0LEFT)
        elif a == 'e0r':   seq.append(E0RIGHT)
        elif a == 'f1':    seq.append((0x3B00, 0))
        elif a == 'ctrlx': seq.append((0x2D18, 0x04))
        elif a == 'punct': seq.append((0x333C, 0x02))
        elif a == 'upper':
            c = rng.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ')
            seq.append(((SC[c.lower()] << 8) | ord(c), 0x02))
        elif a == 'cycle': seq.append(CYCLE)
        elif a == 'f9':    seq.append((0x4300, 0))
        elif a == 'shiftkey':
            c = rng.choice('qwertop')
            seq.append(((SC[c] << 8) | ord(c.upper()), 0x02))
        elif a == 'bopo':
            seq += syl_keys(rng.choice(PHONES))
    return seq


PHONES = []
LOWER = 'abcdefghijklmnopqrstuvwxyz'
# 名稱: (顯示編碼, 字表, host 旗標, 按鍵產生器) / display codec, tables, host flags, key generator
SESSIONS = {
    'phrase':  ('big5eten', ['PHRASE', 'ASSOC'], ['--cp', 'CP950'], None),
    'words':   ('big5eten', ['PHRASE', 'ASSOC'], ['--cp', 'CP950'], None),     # 打真實的詞 / real words
    'cangjie': ('big5eten', ['PHRASE', 'ASSOC', 'CANGJIE', 'SIMPCJ'],
                ['--cp', 'CP950'], lambda r, n: gen_table(r, n, LOWER, [('bopo', 10)], cycle=True)),
    'wubi':    ('gb2312', ['WUBI'], ['--nobig5ui'],
                lambda r, n: gen_table(r, n, LOWER)),
    'pinyin':  ('gb2312', ['PINYIN'], ['--nobig5ui'],
                lambda r, n: gen_table(r, n, LOWER, words=['zhong', 'wen', 'shu', 'ru', 'fa', 'ni', 'hao',
                                                            'shi', 'jie', 'xue', 'sheng', 'a', 'e', 'lv'])),
    'kana':    ('cp932', ['HIRAGANA', 'KATAKANA'],
                ['--nobig5ui'], lambda r, n: gen_table(r, n, LOWER, cycle=True, words=ROMAJI)),
    'skk':     ('cp932', ['HIRAGANA', 'SKKDIC', 'KATAKANA'], ['--nobig5ui'],
                lambda r, n: gen_table(r, n, LOWER, [('space', 6)], cycle=True, words=ROMAJI)),
    'mozc':    ('cp932', ['HIRAGANA', 'MOZC'], ['--nobig5ui'],
                lambda r, n: gen_table(r, n, LOWER, [('space', 6)], words=ROMAJI)),
    'hangul':  ('euc_kr', ['HANGUL', 'HANJA'],
                ['--nobig5ui', '--cp', 'CP949'],
                lambda r, n: gen_table(r, n, LOWER, [('f9', 5), ('shiftkey', 4)])),
    'hannom':  ('hannom', ['HANNOM'], ['--nobig5ui'],
                lambda r, n: gen_table(r, n, LOWER, words=['noom', 'chuwx', 'hai', 'nam', 'nawm', 'nawmf',
                                                            'vieetj', 'tieesng', 'a', 'dd'])),
}


CPFILE = {'big5eten': 'CP950', 'gb2312': 'CP936', 'cp932': 'CP932', 'euc_kr': 'CP949', 'hannom': 'CP5773'}


def load_tk(pc, seg):
    """執行 tk.asm：讀鍵直到 F10，回傳收到的位元組 / run the key reader, return what it received"""
    pc.run(pc.load_com(os.path.join(ROOT, 'build', 'dos', 'TK.COM'), seg, env_prog=b'C:\\TK.COM'),
           limit=2_000_000_000)
    n, op = struct.unpack('<HH', pc.rd(seg * 16 + 0x103, 4))
    return pc.rd(seg * 16 + op, n)


def new_pc(files, display=950):
    """模擬的 PC；display 是顯示層的 code page，None = 沒有顯示層 / display code page, None = no display layer"""
    sys.path.insert(0, os.path.join(HERE, 'pcemu'))
    from pcemu import PC
    pc = PC(files)
    pc.display = display
    pc.uc.mem_write(0xB8000, b'\x20\x07' * 2080)
    return pc


def bar_utf8(raw):
    """UTF-8 時的第 26 列：屬性第 7 位元設 1 的兩格是一個字的 UTF-16 高、低位元組（DTRE 的約定）
    row 26 in UTF-8 mode: two cells with attribute bit 7 hold the high and low byte of UTF-16"""
    s, i = '', 0
    while i < len(raw):
        if raw[i + 1] & 0x80:
            assert i + 3 < len(raw) and raw[i + 3] & 0x80, 'half a character in row 26'
            s += chr(raw[i] << 8 | raw[i + 2]); i += 4
        else:
            s += chr(raw[i]); i += 2
    return s


class Dosime3:
    """DOSIME 3（DIME 的 DOS 前端，build/dos/DOSIME.COM）在模擬器裡執行"""
    def __init__(self, utf8=False): self.utf8 = utf8

    def run(self, seq, sess):
        codec, tabs = sess[0], sess[1]
        files = {f'C:\\BPMF\\{t}.DTB': table_path(t) for t in ('PHRASE', 'ASSOC')}
        cp = CPFILE[codec]
        if not self.utf8:
            files[f'C:\\BPMF\\{cp}.DTB'] = os.path.join(ROOT, 'build', 'cp', cp + '.DTB')
        tail = b'' if 'PHRASE' in tabs else b' /N'
        for t in tabs:
            if t in ('PHRASE', 'ASSOC'):
                continue
            files[f'C:\\BPMF\\{t}.DTB'] = table_path(t)
            tail += b' C:\\BPMF\\' + t.encode() + b'.DTB'
        pc = new_pc(files, 65001 if self.utf8 else int(cp[2:]))
        st = pc.run(pc.load_com(os.path.join(ROOT, 'build', 'dos', 'DOSIME.COM'), 0x2000,
                                env_prog=b'C:\\BPMF\\DOSIME.COM', tail=tail))
        self.load_msgs = [m.strip() for m in pc.out]
        # 常駐以外的記憶體塗成 CCh：用到沒保留的部分就會出錯 / fill memory that was not kept with CCh, so that using it shows
        self.paras = st[2] if st and st[0] == 0x31 else 0
        if self.paras:
            base = 0x20000
            pc.uc.mem_write(base + self.paras * 16, b'\xCC' * (0x10000 - self.paras * 16))
            # 中斷用堆疊塗上 A5h，事後看最深用到哪裡 / stack high-water mark
            stk, size = self.stack_seg()
            pc.uc.mem_write(base + stk, b'\xA5' * (size - 64))
        bars = []

        def rec(p):
            raw = p.rd(0xB8000 + 0xFA0, 160)
            bars.append((bar_utf8(raw) if self.utf8 else raw[0::2].decode(codec, 'replace')).rstrip())
            return None
        keys = []
        for x in seq:
            keys += [x, rec]
        pc.keys = keys
        got = load_tk(pc, 0x7000)
        if self.paras:
            stk, size = self.stack_seg()
            mem = pc.rd(0x20000 + stk, size)
            unused = len(mem) - len(mem.lstrip(b'\xA5'))
            self.stack_used = size - unused
            self.max_stack = max(getattr(self, 'max_stack', 0), self.stack_used)
            self.max_paras = max(getattr(self, 'max_paras', 0), self.paras)
        return bars, got.decode('utf-8' if self.utf8 else codec, 'replace')

    # 從連結圖找出中斷用堆疊，量最深用量 / find the interrupt stack in the link map, to measure its peak use
    def stack_seg(self):
        for line in open(os.path.join(ROOT, 'build', 'dos', 'dosime.map')):
            w = line.split()
            if w and w[0] == 'STACKSEG':
                return int(w[3], 16), int(w[4], 16)
        raise SystemExit('STACKSEG not in map')


# 同一串按鍵送給 host 版，傳回 (每鍵的第 26 列, 收到的文字) / run the keys through the host build: (row 26 after each key, text)
def host(seq, tables, codec='big5eten', flags=()):
    lines = []
    for ax, sh in seq:
        lines += ['K %04X %X' % (ax, sh), 'B']
    lines.append('K 4400 0')                    # 同模擬器的結束鍵 F10 / end key
    r = subprocess.run([os.path.join(ROOT, 'build', 'dimehost')] + list(flags) + tables,
                       input='\n'.join(lines).encode(), capture_output=True, check=True)
    text = r.stdout.decode('utf-8')
    bars = [l[4:] for l in text.split('\n') if l.startswith('BAR ')]
    out = text[text.index('OUT ') + 4:].rstrip('\n')
    # 還原成 TK.COM 收到的位元組（Big5＋原始按鍵）再解碼 / rebuild TK.COM's byte stream
    raw = bytearray()
    for ch in out:
        o = ord(ch)
        raw += bytes([o & 0xFF]) if 0xF780 <= o <= 0xF7FF or o < 0x80 else ch.encode(codec)
    return bars, raw.decode(codec, 'replace')


# 建置好的字表 / a built table
def table_path(name):
    return os.path.join(ROOT, 'build', 'tables', name + '.DTB')


# host 版的額外參數 / extra options for the host build
def host_flags(sess):
    f = sess[2]
    return [os.path.join(ROOT, 'build', 'cp', x + '.DTB') if i and f[i - 1] == '--cp' else x for i, x in enumerate(f)]


# ---- 固定測試資料 / golden files ----
ESC = {'\\': '\\\\', '\r': '\\r', '\n': '\\n', '\b': '\\b', '\x1b': '\\e', '\x18': '\\x'}
UNESC = {v[1]: k for k, v in ESC.items()}


# 標準答案檔的跳脫字元 / escapes in the golden files
def esc(s):
    return ''.join(ESC.get(c, c) for c in s)


def unesc(s):
    out, it = [], iter(s)
    for c in it:
        out.append(UNESC[next(it)] if c == '\\' else c)
    return ''.join(out)


# 標準答案的讀寫 / reading and writing golden files
def golden_path(name):
    return os.path.join(HERE, 'golden', name + '.txt')


def read_golden(name):
    """-> [(按鍵, 第 26 列, 收到的文字)] / [(keys, row 26 after each, text received)]"""
    res, bar = [], ''
    for line in open(golden_path(name), encoding='utf-8', newline='\n'):
        line = line.rstrip('\n')
        if line.startswith('#'):
            continue
        if line.startswith('S '):
            seq, bars = [], []
        elif line.startswith('O '):
            res.append((seq, bars, unesc(line[2:])))
        else:
            key, val = line.split(' ', 1)
            seq.append((int(key[:4], 16), int(key[5:], 16)))
            if val != '=':
                bar = unesc(val[1:])
            bars.append(bar)
    return res


def write_golden(name, res):
    head = [l for l in open(golden_path(name), encoding='utf-8') if l.startswith('#')]
    with open(golden_path(name), 'w', encoding='utf-8', newline='\n') as f:
        f.writelines(head)
        for i, (seq, bars, out) in enumerate(res):
            f.write(f'S {i + 1}\n')
            last = None
            for (ax, sh), b in zip(seq, bars):
                f.write(f'{ax:04X}/{sh:X} ' + ('=' if b == last else '|' + esc(b)) + '\n')
                last = b
            f.write(f'O {esc(out)}\n')


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--seeds', type=int, default=20, help='每種組合比對幾串 / sequences per session')
    ap.add_argument('--session', default='all', choices=list(SESSIONS) + ['all'])
    ap.add_argument('--dos3', action='store_true', help='test DOSIME 3 (build/dos/DOSIME.COM) in the '
                    'emulator instead of the host build')
    ap.add_argument('--utf8', action='store_true', help='with --dos3: UTF-8 output (code page 65001)')
    ap.add_argument('--update', action='store_true', help='rewrite the golden files from the host build')
    a = ap.parse_args()
    if a.utf8 and not a.dos3:
        ap.error('--utf8 needs --dos3')
    setup()
    fails = 0
    for name in list(SESSIONS) if a.session == 'all' else [a.session]:
        miss = [t for t in SESSIONS[name][1] if not os.path.exists(table_path(t))]
        if miss:                                        # Mozc 要另外下載 / Mozc is an optional download
            print(f'[{name}] skipped, no {miss[0]}.DTB')
            fails += name != 'mozc'
            continue
        fails += run_session(a, name)
    sys.exit(1 if fails else 0)


# 比對一種輸入法組合，傳回不同的筆數 / compare one combination of engines
def run_session(a, name):
    sess = SESSIONS[name]
    tables, flags = [table_path(t) for t in sess[1]], host_flags(sess)
    gold = read_golden(name)
    if a.update:
        write_golden(name, [(seq,) + host(seq, tables, sess[0], flags) for seq, _, _ in gold])
        print(f'[{name}] {len(gold)} sequences rewritten')
        return 0
    dos3 = Dosime3(a.utf8) if a.dos3 else None
    fails = keys = 0
    for n, (seq, b1, o1) in enumerate(gold[:a.seeds], 1):
        if a.utf8:      # 不限字集；第 26 列放不下 BMP 以外的字，顯示「?」/ any character; row 26 shows ? outside the BMP
            b1, o1 = host(seq, tables, 'utf-8', [] if sess[0] == 'big5eten' else ['--nobig5ui'])
            b1 = [''.join(c if ord(c) < 0x10000 else '?' for c in b) for b in b1]
        b2, o2 = dos3.run(seq, sess) if dos3 else host(seq, tables, sess[0], flags)
        keys += len(seq)
        bad = next((i for i, (x, y) in enumerate(zip(b1, b2)) if x != y), None)
        if bad is None and (len(b1) != len(b2) or o1 != o2):
            bad = min(len(b1), len(b2))
        if bad is not None:
            fails += 1
            print(f'sequence {n}: first difference after key {bad} {seq[bad] if bad < len(seq) else "END"}')
            for j in range(max(0, bad - 3), min(len(seq), bad + 1)):
                print(f'   key {j} {seq[j][0]:04X}/{seq[j][1]:X}')
                print(f'     golden : {b1[j] if j < len(b1) else "-"}')
                print(f'     dime   : {b2[j] if j < len(b2) else "-"}')
            if o1 != o2:
                print(f'   OUT golden: {o1!r}\n   OUT dime  : {o2!r}')
            if fails >= 5:
                break
    extra = f'  | DOSIME 3 resident {dos3.max_paras * 16} bytes, ISR stack used {dos3.max_stack}' if dos3 else ''
    print(f'[{name}] {n} sequences, {keys} keys, {fails} with differences{extra}')
    return fails


if __name__ == '__main__':
    main()
