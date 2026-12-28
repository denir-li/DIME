#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""convtest.py - 轉碼測試 / conversion tests

  python3 tests/convtest.py build/dimeconv build/conv [--fuzz build/convfuzz] [--ext build/ext]

1. 每張字碼表的每個字碼、每個字和 Python 的編碼一致；2. 字形轉換和 tools/mkconv.py 的參考實作一致；
3. 自己寫的例句；4. 命令列工具的錯誤處理；5. 損壞的表格和任意切段。
"""
import argparse, os, random, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import big5, hannom, mkconv
hannom.register(); big5.register()
ap = argparse.ArgumentParser()
ap.add_argument('exe'); ap.add_argument('tables'); ap.add_argument('--fuzz'); ap.add_argument('--rounds', default='3000')
ap.add_argument('--ext', default=os.path.join(ROOT, 'build', 'ext'))
a = ap.parse_args()
fails = 0


# 印出一項結果並累計失敗數 / print one result and count failures
def check(what, ok, more=''):
    global fails
    fails += not ok
    print(('ok    ' if ok else 'FAIL  ') + what + ('' if ok else f'  {more}'))


# 執行 dimeconv，傳回 (結束碼, 輸出, 錯誤訊息) / run dimeconv: (exit code, output, messages)
def run(data, *args):
    p = subprocess.run([a.exe, '-d', a.tables, *args], input=data, capture_output=True)
    return p.returncode, p.stdout, p.stderr.decode()


# 只要輸出 / the output only
def conv(data, *args):
    return run(data, *args)[1]


# ---- 1. 字碼 / code points ----
for name, (dc, ec, _) in mkconv.CHARSETS.items():
    n = bad = 0
    codes = [bytes([b]) for b in range(0x80, 0x100)] + [bytes([x, y]) for x in range(0x81, 0xFF) for y in range(0x40, 0xFF)]
    if name == 'EUCJP': codes += [bytes([0x8E, y]) for y in range(0xA1, 0xE0)]
    good = {}
    for c in codes:
        try: u = c.decode(dc)
        except UnicodeDecodeError: continue
        if len(u) == 1 and (len(c) == 2 or u >= '\x80'): good[c] = u
    out = conv(b''.join(c + b'\n' for c in good), '-f', name.lower(), '-t', 'utf8').decode()
    bad += sum(x != y for x, y in zip(out.split('\n'), good.values())) + (len(out.split('\n')) != len(good) + 1)
    # 編碼：所有 BMP 和擴充 B 以後、Python 編得出來的字 / everything Python can encode
    chars = [chr(u) for u in [*range(0x80, 0xD800), *range(0xE000, 0xFFFD), *range(0x20000, 0x32000)]]
    enc = {}
    for ch in chars:
        try: b = ch.encode(ec)
        except UnicodeEncodeError: continue
        if len(b) <= 2 and b[:1] != b'\x8f' and (len(b) == 1 or b.decode(dc, 'replace') == ch): enc[ch] = b
    got = conv('\n'.join(enc).encode(), '-t', name.lower()).split(b'\n')
    e = [(x, w, g) for (x, w), g in zip(enc.items(), got) if w != g]
    check(f'{name}: {len(good)} codes, {len(enc)} characters', not bad and not e and len(got) == len(enc), (bad, e[:5]))
# ---- UTF ----
text = ''.join(chr(u) for u in [*range(1, 0xD800, 7), *range(0xE000, 0x110000, 97)] if u != 0xFEFF)
for enc, py in (('utf16', 'utf-16-le'), ('utf16be', 'utf-16-be')):
    check(f'{enc} both ways', conv(text.encode(), '-f', 'utf8', '-t', enc) == text.encode(py) and
          conv(text.encode(py), '-f', enc, '-t', 'utf8') == text.encode())
check('byte order marks',
      run('\ufeff中'.encode('utf-16-le'), '-t', 'utf8')[1] == '中'.encode() and run('中'.encode(), '-b', '-t', 'utf16')[1] == '\ufeff中'.encode('utf-16-le'))
for b in (b'\xc0\x80A', b'\xed\xa0\x80A', b'\xf4\x90\x80\x80A', b'\xe4\xb8A', b'\x80A', b'A\xe4'):
    r = run(b, '-f', 'utf8', '-t', 'utf8')
    check(f'bad UTF-8 {b.hex()}', r[0] == 1 and 'A' in r[1].decode() and '\ufffd' in r[1].decode(), r)
r = run(b'\xa4A\xa4\xa4\xff', '-f', 'big5')
check('Big5: 0xFF undefined', r[0] == 1 and r[1].decode().startswith(b'\xa4A'.decode('cp950') + '中'), r)
kana = 'ぁゃアДⅰ①癶'
r = run(kana.encode(), '-t', 'big5')
check('ETEN extension both ways', r[1].hex() == 'c6e7c76ac77cc7f7c6b5c6a1c6d5' and conv(r[1], '-f', 'big5').decode() == kana, r)
r = run(b'\xfa\x40\xfa\x41\xfe\xfex', '-f', 'big5')
check('user-defined Big5 codes both ways', r[0] == 0 and r[1].decode() == '\ue000\ue001\ue310x' and conv(r[1], '-t', 'big5') == b'\xfa\x40\xfa\x41\xfe\xfex', r)
r = run('\ue311'.encode(), '-t', 'big5')
check('private use beyond U+E310 is not in Big5', r[0] == 1, r)
r = run('中💡\u30fb'.encode(), '-t', 'big5', '-x')
check('missing characters: &#x...; and look-alikes', r[0] == 1 and r[1] == '中'.encode('big5') + b'&#x1F4A1;' + '\u2027'.encode('cp950'), r)

# ---- 2. 字形：和參考實作比對 / scripts against the reference ----
rnd = random.Random(1)
ref = {n: mkconv.script(n, a.ext) for n in mkconv.SCRIPTS}
opt = {'S2T': 's2t', 'T2S': 't2s', 'T2J': 't2j', 'J2T': 'j2t'}
for n, s in ref.items():
    words = [*s.words]; chars = [*s.char]
    lines = [*words, *chars]
    for _ in range(6000):                           # 詞和字隨意相接，造成重疊 / random joins that overlap
        l = ''
        while len(l) < rnd.randint(2, 80): l += rnd.choice(words) if words and rnd.random() < .6 else rnd.choice(chars)
        lines.append(l[:90])
    got = conv('\n'.join(lines).encode(), '-c', opt[n]).decode().split('\n')
    e = [(l, s.convert(l), g) for l, g in zip(lines, got) if s.convert(l) != g]
    check(f'{n}: {len(words)} words, {len(chars)} characters, {len(lines)} lines', not e and len(got) == len(lines), e[:2])
    long = ''.join(lines[-400:])                    # 沒有斷點的長文，要分段決定 / longer than the buffer
    g = conv(long.encode(), '-c', opt[n]).decode()
    diff = sum(x != y for x, y in zip(g, s.convert(long)))
    check(f'{n}: {len(long)} characters without a break', len(g) == len(long) and diff == 0, f'{diff} differ')

# ---- 3. 例句 / sentences ----
S = [('s2t', '头发很长，发现后面有皇后。', '頭髮很長，發現後面有皇后。'),
     ('s2t', '干部说衣服要晒干，不要干涉。', '幹部說衣服要曬乾，不要干涉。'),
     ('s2t', '公里和里面，台湾的邮政编码。', '公里和裡面，台灣的郵政編碼。'),
     ('s2t', '钟表坏了，一见钟情。', '鐘錶壞了，一見鍾情。'),
     ('t2s', '乾隆皇帝的衣服很乾淨。', '乾隆皇帝的衣服很干净。'),
     ('t2s', '為什麼圖書館裡沒有人？', '为什么图书馆里没有人？'),
     ('t2j', '國語學習與廣東的圖書館', '国語学習与広東的図書館'),
     ('j2t', '弁護士は弁当を食べる。学校の図書館。', '辯護士は辨當を食べる。學校の圖書館。'),
     ('s2j', '图书馆的学习', '図書館的学習'), ('j2s', '広島の図書館、欠席', '广岛の图书馆、缺席')]
for c, x, y in S: check(f'{c} {x}', conv(x.encode(), '-c', c).decode() == y, conv(x.encode(), '-c', c).decode())
check('big5 -> gb2312, t2s', conv('頭髮'.encode('big5'), '-f', 'cp950', '-t', 'GB-2312', '-c', 'T2S') == '头发'.encode('gb2312'))

# ---- 4. 命令列 / command line ----
with tempfile.TemporaryDirectory() as d:
    f, o = os.path.join(d, 'in.txt'), os.path.join(d, 'out.txt')
    open(f, 'wb').write('中文'.encode('big5'))
    check('input that is not UTF-8 needs -f, and no output file is made', run(b'', '-t', 'utf8', f, o)[0] == 2 and not os.path.exists(o))
    check('same input and output refused', run(b'', '-f', 'big5', f, f)[0] == 2 and open(f, 'rb').read() == '中文'.encode('big5'))
    check('file to file', run(b'', '-f', 'big5', f, o)[0] == 0 and open(o, 'rb').read() == '中文'.encode())
    check('unknown names refused', run(b'', '-f', 'nope')[0] == 2 and run(b'', '-c', 'nope')[0] == 2 and run(b'', '-q')[0] == 2)
    b = open(os.path.join(a.tables, 'S2T.DCT'), 'rb').read()
    open(os.path.join(d, 'S2T.DCT'), 'wb').write(b[:-1])
    p = subprocess.run([a.exe, '-d', d, '-c', 's2t'], input=b'', capture_output=True)
    check('truncated table refused', p.returncode == 2 and b'damaged' in p.stderr)

# ---- 5. 損壞 / damage ----
if a.fuzz:
    t = '\n'.join(rnd.choice([*ref['S2T'].words]) * rnd.randint(1, 3) + rnd.choice(['', '。', 'abc', '𠀀']) for _ in range(4000)).encode()
    for cs in ('BIG5', 'HANNOM', 'SJIS'):
        p = subprocess.run([a.fuzz, a.rounds, *(os.path.join(a.tables, x + '.DCT') for x in (cs, 'S2T', 'T2J'))], input=t, capture_output=True, env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
        check(f'fuzz with {cs}: {p.stdout.decode().strip()}', p.returncode == 0, p.stderr.decode()[-1500:])
print('all passed' if not fails else f'{fails} failed')
sys.exit(1 if fails else 0)
