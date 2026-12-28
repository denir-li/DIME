# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""hannom.py - Python 編碼 'hannom'（越南漢喃，自訂的 EUC 形式，字碼頁 5773）
               the 'hannom' codec: an EUC-style Han-Nom code, code page 5773 (experimental)

對照表是 data/hannom.txt，由 tools/mkhannom.py 產生 / the mapping is data/hannom.txt.
用法 / usage:  import hannom; hannom.register()
"""
import codecs, os

HANNOM_MAP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'hannom.txt')


def register(path=HANNOM_MAP):
    """註冊 Python 編碼 'hannom'（越南漢喃，見 mkhannom.py）/ register the 'hannom' codec"""
    dec, enc = {}, {}
    for line in open(path, encoding='utf-8'):
        if line.startswith('#'):
            continue
        c, u, _ = line.rstrip('\n').split('\t')
        b = bytes.fromhex(c); ch = chr(int(u[2:], 16))
        dec[b] = ch; enc.setdefault(ch, b)

    def encode(text, errors='strict'):
        out = bytearray()
        for ch in text:
            if ord(ch) < 0x80: out.append(ord(ch))
            elif ch in enc: out += enc[ch]
            elif errors == 'replace': out += b'?'
            else: raise UnicodeEncodeError('hannom', text, 0, 1, 'not in HANNOM')
        return bytes(out), len(text)

    def decode(data, errors='strict'):
        data = bytes(data); out = []; i = 0
        while i < len(data):
            if data[i] < 0x80: out.append(chr(data[i])); i += 1; continue
            ch = dec.get(data[i:i + 2])
            if ch is None:
                if errors == 'strict': raise UnicodeDecodeError('hannom', data, i, i + 2, 'undefined')
                out.append('\ufffd')
            else: out.append(ch)
            i += 2
        return ''.join(out), len(data)
    info = codecs.CodecInfo(encode, decode, name='hannom')
    codecs.register(lambda name: info if name == 'hannom' else None)
