#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""把 DIME Chinese Editor 的文件存成 UTF-8 文字檔 / save the editor's documents as UTF-8 text files

  pip install neotools
  python3 neoget.py [目錄 / directory]

neotools 的 files 指令是給 AlphaWord 用的，會轉換字元；這裡讀原始內容。
neotools' own files command is meant for AlphaWord and converts characters; this reads raw bytes.
"""
import os
import sys

from neotools import file
from neotools.device import Device

EDITOR = 0xFFC0         # DIME_NEO_ID_EDIT


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    os.makedirs(out, exist_ok=True)
    with Device.connect() as dev:
        for f in file.list_files(dev, EDITOR):
            data = bytes(file.read_file(dev, EDITOR, f)).split(b'\0')[0]    # 後面可能補 0 / may be padded
            if not data:
                continue
            path = os.path.join(out, 'neo%d.txt' % f.space)
            with open(path, 'wb') as g:
                g.write(data)
            print('%s: %d bytes' % (path, len(data)))


if __name__ == '__main__':
    main()
