# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""big5.py - Python 編碼 'big5eten'：台灣實際使用的 Big5 / Big5 as used in Taiwan

等於 cp950，再加上倚天的擴充 / cp950 plus the ETEN extension:
  A3C0-A3E0  控制碼符號 / control pictures
  C6A1-C8D3  圈號、部首、假名、俄文字母、箭頭 / circled digits, radicals, kana, Cyrillic, arrows
和造字區 / and the user-defined area:
  FA40-FEFE  785 碼，依序對到 U+E000-E310，和 Windows、DTRE、DOSCJK 相同 / in order, as on Windows
Python 的 cp950 在 C6A1 起也有假名，但用的是 Unicode 早期 BIG5.TXT 的排法，和倚天系統、
Windows 造字區、HKSCS、網頁標準都不同（「ぁ」是 C6A5，應為 C6E7），所以整區換掉。
Python's cp950 has kana at C6A1 too, but in the order of Unicode's early BIG5.TXT, which matches neither
ETEN nor HKSCS nor the web standard, so that range is replaced.

標準區已有的字不用擴充區的碼 / characters of the standard range keep their standard code.
用法 / usage:  import big5; big5.register()
"""
import codecs

LO, HI = 0xC6A1, 0xC8D3
TRAILS = [*range(0x40, 0x7F), *range(0xA1, 0xFF)]
UDA = [l << 8 | t for l in range(0xFA, 0xFF) for t in TRAILS]        # 造字區 / user-defined
# HKSCS 表沒收或對到部首區的位置 / positions that Python's HKSCS table leaves out or maps to a radical
EXTRA = {0xC6CD: '幺', 0xC6CF: '廴', 0xC6D3: '无', 0xC6D5: '癶', 0xC6D7: '隶', 0xC6DE: '〃', 0xC6DF: '仝'}


def one(b, codec):
    """b 整個解成一個字才算；'ignore' 會丟掉前一個位元組，把 FA41 解成 A
    a character only if both bytes decode; 'ignore' would drop the lead byte and turn FA41 into A"""
    try: ch = b.decode(codec)
    except UnicodeDecodeError: return ''
    return ch if len(ch) == 1 else ''


def tables():
    """回傳 ({位元組: 字}, {字: 位元組}) / decoding and encoding maps"""
    dec, enc = {}, {}
    codes = [l << 8 | t for l in range(0xA1, 0xFA) for t in TRAILS]
    ext = [c for c in codes if LO <= c <= HI or 0xA3C0 <= c <= 0xA3E0]
    for c in codes:
        if LO <= c <= HI: continue
        b = c.to_bytes(2, 'big')
        ch = one(b, 'cp950')
        if ch:
            dec[b] = ch
            if ch.encode('cp950') == b: enc[ch] = b
    for c in ext:
        b = c.to_bytes(2, 'big')
        ch = chr(0x2400 + c - 0xA3C0) if c < 0xA3E0 else '\u2421' if c == 0xA3E0 else EXTRA.get(c) or one(b, 'big5hkscs')
        if ch and b not in dec:
            dec[b] = ch
            enc.setdefault(ch, b)
    for ch in map(chr, range(0x80, 0xFFFE)):        # cp950 只編碼的字（例如 ¥）/ encode-only characters
        if ch not in enc:
            try: b = ch.encode('cp950')
            except UnicodeEncodeError: continue
            if not LO <= int.from_bytes(b, 'big') <= HI: enc[ch] = b
    for i, c in enumerate(UDA):
        b, ch = c.to_bytes(2, 'big'), chr(0xE000 + i)
        dec[b], enc[ch] = ch, b
    return dec, enc


# 登錄成 Python 編碼 big5eten / register the Python codec big5eten
def register():
    dec, enc = tables()

    def encode(text, errors='strict'):
        out = bytearray()
        for i, ch in enumerate(text):
            if ch < '\x80': out.append(ord(ch))
            elif ch in enc: out += enc[ch]
            elif errors == 'replace': out += b'?'
            elif errors != 'ignore': raise UnicodeEncodeError('big5eten', text, i, i + 1, 'not in Big5')
        return bytes(out), len(text)

    def decode(data, errors='strict'):
        data, out, i = bytes(data), [], 0
        while i < len(data):
            if data[i] < 0x80: out.append(chr(data[i])); i += 1; continue
            ch = dec.get(data[i:i + 2])
            if ch: out.append(ch); i += 2; continue
            if errors == 'strict': raise UnicodeDecodeError('big5eten', data, i, min(i + 2, len(data)), 'undefined')
            if errors == 'replace': out.append('\ufffd')
            i += 2 if i + 1 < len(data) and data[i + 1] >= 0x80 else 1
        return ''.join(out), len(data)
    info = codecs.CodecInfo(encode, decode, name='big5eten')
    codecs.register(lambda name: info if name == 'big5eten' else None)
