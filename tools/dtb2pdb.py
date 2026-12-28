#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""dtb2pdb.py - dime 字表（.DTB）、點陣字（DIMEGLY.BIN）-> Palm OS 資料庫（.PDB）.

Palm OS 的資料庫由一筆筆記錄組成，每筆最多約 64 KB，所以字表要切開存。這裡切成
固定大小的記錄（預設 32 KB，必須是 2 的次方，最後一筆可以比較短）：裝置上用
「位移 >> shift」就能算出在第幾筆，不需要 68000 沒有的 32 位元除法。
dime 讀取時可能跨過記錄邊界，frontends/palmos/pmcore.c 的 pm_read 會拆開讀。
字表本身最好用大端序（mktables.py --be），68k 讀起來比較快；小端序也能用。

Splits a file into fixed-size records (default 32 KB, a power of two; the
last one may be shorter) of a Palm OS database, creator 'DIME'; type 'Dtbl'
(input tables), 'Dcpg' (codepage encoder), 'Dgly' (DIMEGLY1 glyphs) or 'Dcnv'
(.DCT conversion tables).

  python3 dtb2pdb.py PHRASE.DTB -o PHRASE.PDB [--name "DIME PHRASE"] [--recsize 32768]
"""
import argparse, os, struct, sys, time

EPOCH_1904 = 2082844800                 # 1904-01-01 到 1970-01-01 的秒數 / seconds between the epochs


# 把資料切成固定大小的記錄，組成 PDB / split the data into fixed-size records and build a PDB
def build(data, name, recsize, typ=b'Dtbl', creator=b'DIME'):
    if recsize & (recsize - 1) or not 256 <= recsize <= 32768:
        sys.exit('--recsize must be a power of two between 256 and 32768')
    recs = [data[i:i + recsize] for i in range(0, len(data), recsize)] or [b'']
    if len(recs) > 65535:
        sys.exit('too many records')
    now = int(time.time()) + EPOCH_1904
    nm = name.encode('latin-1')[:31]
    hdr = struct.pack('>32sHHIIIIII4s4sIIH', nm, 0x0008, 1, now, now, 0, 0, 0, 0, typ, creator, 0, 0, len(recs))
    off = 78 + 8 * len(recs) + 2
    ents = b''
    for i, r in enumerate(recs):
        ents += struct.pack('>IB3s', off, 0, (i + 1).to_bytes(3, 'big'))
        off += len(r)
    return hdr + ents + b'\0\0' + b''.join(recs)


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('file')
    ap.add_argument('-o', '--out', required=True)
    ap.add_argument('--name', help='database name (default: "DIME " + file stem)')
    ap.add_argument('--recsize', type=int, default=32768)
    a = ap.parse_args()
    data = open(a.file, 'rb').read()
    name = a.name or 'DIME ' + os.path.splitext(os.path.basename(a.file))[0].upper()
    # 資料庫種類：字表 Dtbl、編碼表 Dcpg、點陣字 Dgly、轉碼表 Dcnv / database type by content
    typ = b'Dcnv' if data[:8] == b'DIMECNV1' else b'Dgly' if data[:8] == b'DIMEGLY1' else b'Dcpg' if data[:4] == b'DIME' and data[4] == 5 else b'Dtbl'
    out = build(data, name, a.recsize, typ)
    open(a.out, 'wb').write(out)
    print(f'{a.out}: "{name}", {len(data)} bytes in {(len(data) + a.recsize - 1) // a.recsize} records')


if __name__ == '__main__':
    main()
