# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""dimefmt.py - DIME 字表格式 1 的寫入與讀取 / writers and readers for table format 1.

dimec.py（從來源編譯）和 extphrase.py 都經過這裡寫檔，
所以兩條路徑產生的字表可以逐位元組比對。格式說明見 docs/TABLES.md。
Both the source compiler and the legacy converter write through this module.
"""
import struct

KIND_PHRASE, KIND_ASSOC, KIND_TABLE, KIND_MOZC, KIND_CODEPAGE = 1, 2, 3, 4, 5
TF_AUTO, TF_CASE, TF_CONV, TF_HANGUL = 1, 2, 4, 16
KEY_ASCII, KEY_UTF16 = 0, 1
META = 64                       # 中繼資料區位移 / metadata block
META_SIZE = 568                 # selkeys 20 + label 18 + sellbl 18 + keynames 512
BODY = META + META_SIZE         # 632
NPHONES = 1 << 14
MOZC_BLK = 1024


def units(s):
    """字串 -> UTF-16 單位 / string -> UTF-16 code units"""
    b = s.encode('utf-16-le')
    return [b[i] | b[i + 1] << 8 for i in range(0, len(b), 2)]


# 字串的 UTF-16 位元組，順序依 e / UTF-16 bytes of a string in byte order e
def u16s(e, s):
    u = units(s)
    return struct.pack(e + '%dH' % len(u), *u)


def key16(s):
    """轉換表的鍵：UTF-16 大端序（位元組順序 = 碼位順序），與字表位元組順序無關。
    Conversion keys are UTF-16BE so that byte order equals code point order."""
    return s.encode('utf-16-be')


# 64 位元組的共同表頭 / the common 64-byte header
def header(kind, order, size, fields):
    e = '>' if order else '<'
    h = bytearray(64)
    h[0:4] = b'DIME'
    h[4], h[5], h[6] = kind, 1, order
    struct.pack_into(e + 'I', h, 8, size)
    h[16:16 + len(fields)] = fields
    return h


def meta(order, selkeys='', label='', sellbl='', keynames=None):
    """selkeys u16[10]；label、sellbl 各為 u8 長度 + u8 0 + u16[8]；keynames u16[128][2]"""
    e = '>' if order else '<'
    m = bytearray(META_SIZE)
    sk = units(selkeys)[:10]
    struct.pack_into(e + '%dH' % len(sk), m, 0, *sk)
    for off, s in ((20, label), (38, sellbl)):
        u = units(s)[:8]
        m[off] = len(u)
        struct.pack_into(e + '%dH' % len(u), m, off + 2, *u)
    for c, name in (keynames or {}).items():
        u = (units(name) + [0, 0])[:2]
        struct.pack_into(e + '2H', m, 56 + 4 * c, *u)
    return m


# ---------------------------------------------------------------- kind 1
def write_phrase(recs, order, maxlen=None, xscore=0):
    """recs: {第一個 phone: [(音節數, 後續 phones tuple, 分數, 值字串), ...（已排序）]}
    xscore：分數低於它的是擴充字，0 = 沒有 / extension characters score below it, 0 = none"""
    e = '>' if order else '<'
    index = bytearray(NPHONES * 8)
    area = bytearray()
    maxg = nrec = ml = 0
    for ph in sorted(recs):
        start = len(area)
        for n, rest, sc, val in recs[ph]:
            u = units(val)
            if len(u) > 255:
                raise ValueError('value too long')
            area += struct.pack(e + 'BBh', n, len(u), sc)
            area += struct.pack(e + '%dH' % len(rest), *rest)
            area += struct.pack(e + '%dH' % len(u), *u)
            ml = max(ml, n)
        g = len(area) - start
        if g > 0xFFFF:
            raise ValueError('group too large')
        maxg = max(maxg, g)
        nrec += len(recs[ph])
        struct.pack_into(e + 'IHH', index, ph * 8, start, g, len(recs[ph]))
    size = 64 + len(index) + len(area)
    f = struct.pack(e + 'IIIIIBxh', 64, 64 + len(index), len(area), nrec, maxg, maxlen or ml, xscore)
    return bytes(header(KIND_PHRASE, order, size, f) + index + area)


# ---------------------------------------------------------------- kind 2
def write_assoc(ents, order, top):
    """ents: [(第一個字, [後續字串, ...]), ...]；依碼位排序後寫出，每筆 <= 128 位元組
    ents: [(first character, [continuations...])]; sorted by code point, at most 128 bytes a record"""
    e = '>' if order else '<'
    index, data = bytearray(), bytearray()
    for ch, conts in sorted(ents, key=lambda x: ord(x[0])):
        rec = bytearray([0])
        for c in conts:
            u = units(c)
            piece = bytes([len(u)]) + struct.pack(e + '%dH' % len(u), *u)
            if len(rec) + len(piece) > 128 or rec[0] >= top:
                break
            rec += piece
            rec[0] += 1
        index += struct.pack(e + 'II', ord(ch), len(data))
        data += rec
    size = 64 + len(index) + len(data)
    f = struct.pack(e + 'IIIIH', 64, len(ents), 64 + len(index), len(data), top)
    return bytes(header(KIND_ASSOC, order, size, f) + index + data)


# ---------------------------------------------------------------- kind 3
def write_table(rows, order, flags, keytype, selkeys, label, sellbl, keynames, K=None):
    """rows: [(鍵 bytes, 值字串)]，已依鍵穩定排序、去掉重複（呼叫端負責）。
    值區相同的字只存一份（依第一次出現的順序）。
    rows: [(key bytes, value)], already sorted stably by key without duplicates, which is up to the caller.
    Equal values are stored once, in order of first appearance."""
    e = '>' if order else '<'
    if K is None:
        K = max((len(k) for k, _ in rows), default=1)
    vals, voff, vdata = {}, [], bytearray()
    for _, v in rows:
        if v not in vals:
            u = units(v)
            vals[v] = len(vdata)
            vdata += bytes([len(u)]) + struct.pack(e + '%dH' % len(u), *u)
        voff.append(vals[v])
    ent = bytearray()
    for (k, _), vo in zip(rows, voff):
        ent += k.ljust(K, b'\0') + struct.pack(e + 'I', vo)
    entoff = BODY
    valoff = entoff + len(ent)
    size = valoff + len(vdata)
    f = struct.pack(e + 'IIIIBBBB', len(rows), entoff, valoff, len(vdata), K, flags, keytype,
                    len(units(selkeys)[:10]))
    return bytes(header(KIND_TABLE, order, size, f) + meta(order, selkeys, label, sellbl, keynames)
                 + ent + vdata)


# ---------------------------------------------------------------- kind 4
def write_mozc(recs, matrix, params, order, selkeys, label, sellbl):
    """recs: [(讀音碼 bytes, [(成本, 左類別, 右類別, 值或 None/'=' 平假名/'K' 片假名)])]，依讀音碼排序。
    區塊 1,024 位元組，記錄不跨區塊；索引 = 每個區塊的第一個讀音碼（8 位元組）+ u32 位移。
    recs: [(reading code, [(cost, left class, right class, value)])], sorted by reading code.  Blocks are 1,024
    bytes and records never cross them; the index holds each block's first code (8 bytes) and u32 offset."""
    e = '>' if order else '<'
    NC, bos, eos, ul, ur, uc = params
    blocks, idx, cur, first = [], [], bytearray(), None
    for k, cands in recs:
        r = bytearray([len(k)]) + k + bytes([len(cands)])
        for c, l, rr, v in cands:
            if v == '=':
                r += bytes([c, l, rr, 0xFE])
            elif v == 'K':
                r += bytes([c, l, rr, 0xFF])
            else:
                u = units(v)
                r += bytes([c, l, rr, len(u)]) + struct.pack(e + '%dH' % len(u), *u)
        if len(r) > MOZC_BLK - 1:
            raise ValueError('record too large')
        if len(cur) + len(r) > MOZC_BLK - 1:          # 保留結尾的 0 / keep a 0 terminator
            blocks.append(bytes(cur.ljust(MOZC_BLK, b'\0'))); idx.append(first)
            cur, first = bytearray(), None
        if first is None:
            first = k
        cur += r
    blocks.append(bytes(cur.ljust(MOZC_BLK, b'\0'))); idx.append(first)
    matoff = BODY
    idxoff = matoff + NC * NC
    blkoff = (idxoff + 12 * len(blocks) + 15) & ~15
    size = blkoff + MOZC_BLK * len(blocks)
    f = struct.pack(e + 'IIIIBBBBBBH', len(blocks), idxoff, blkoff, matoff,
                    NC, bos, eos, ul, ur, uc, MOZC_BLK)
    out = bytearray(header(KIND_MOZC, order, size, f) + meta(order, selkeys, label, sellbl))
    for row in matrix:
        out += bytes(row)
    for i, k in enumerate(idx):
        out += k.ljust(8, b'\0') + struct.pack(e + 'I', blkoff + MOZC_BLK * i)
    out = out.ljust(blkoff, b'\0')
    for b in blocks:
        out += b
    return bytes(out)


# ---------------------------------------------------------------- kind 5
def write_codepage(pairs, order, cpnum):
    """前端的輸出編碼表：[(碼位, 本地碼)]，依碼位排序；每項 u32 碼位 + u16 本地碼。
    Frontend encoder: (code point, local code) sorted by code point."""
    e = '>' if order else '<'
    body = b''.join(struct.pack(e + 'IH', cp, code) for cp, code in sorted(pairs))
    f = struct.pack(e + 'IIH', len(pairs), 64, cpnum)
    return bytes(header(KIND_CODEPAGE, order, 64 + len(body), f) + body)


# ---------------------------------------------------------------- 讀取（驗證用）/ readers
def read_header(b):
    if b[:4] != b'DIME' or b[5] != 1:
        raise ValueError('not a DIME table')
    return b[4], b[6], ('>' if b[6] else '<')


def read_table(b):
    """kind 3 -> (欄位 dict, [(鍵 bytes, 值字串)])"""
    kind, order, e = read_header(b)
    nent, entoff, valoff, vsize, K, flags, keytype, nsel = struct.unpack_from(e + 'IIIIBBBB', b, 16)
    rows = []
    for i in range(nent):
        p = entoff + i * (K + 4)
        k = b[p:p + K].rstrip(b'\0')
        vo, = struct.unpack_from(e + 'I', b, p + K)
        n = b[valoff + vo]
        u = struct.unpack_from(e + '%dH' % n, b, valoff + vo + 1)
        rows.append((k, struct.pack('<%dH' % n, *u).decode('utf-16-le')))
    return dict(K=K, flags=flags, keytype=keytype, nsel=nsel), rows
