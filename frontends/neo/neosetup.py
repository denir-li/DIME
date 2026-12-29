#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""清掉 NEO 上所有 applet，再裝回備份的原廠 applet 和 DIME，每裝一個就核對一次
Clear every applet from a NEO, then install the backed-up originals and DIME, checking each one

  python3 neosetup.py 備份目錄 / BACKUP-DIR [--also ID ...] [--yes]
  python3 neosetup.py BACKUP-DIR --resume             接著上次停下的地方裝 / carry on where it stopped

備份目錄放 `neotools applets fetch` 取出的 <編號>.os3kapp；DIME 和字型的檔案放在本程式旁邊。
為了空間，英文拼字檢查（40965）和同義詞庫（40983）不裝，要裝就用 --also。清空也會刪掉 NEO 上的文件。
BACKUP-DIR holds <ID>.os3kapp files from `neotools applets fetch`; the DIME and font applets lie
beside this program.  SpellCheck (40965) and the Thesaurus (40983) are left out for space unless
named with --also.  Clearing also deletes the documents on the NEO.
"""
import argparse
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SKIP = {40965, 40983}
DIME = ['DtreFont12', 'DimeEdit', 'DimeDict', 'DimeAssoc']
FIRST = 40960                   # AlphaWord 最先裝 / AlphaWord goes first


def neotools(*args, show=False):
    """執行 neotools，回傳 (輸出, 錯誤輸出) / run neotools"""
    p = subprocess.run(['neotools'] + list(args), stdout=None if show else subprocess.PIPE,
                       stderr=None if show else subprocess.PIPE, text=True)
    return p.stdout or '', p.stderr or ''


def installed(tries=6):
    """{編號: 大小}；讀不到就重試，因為切換到傳輸模式有時會失敗
    {ID: size}; retried, since switching to communication mode sometimes fails"""
    for i in range(tries):
        neotools('mode', '--comms')
        out, _ = neotools('applets', 'list')
        try:
            got = {a['applet_id']: a['rom_size'] for a in json.loads(out)}
            if 0 in got:                                # 系統一定在 / the system is always there
                return got
        except (ValueError, KeyError, TypeError):
            pass
        time.sleep(5)
    sys.exit('讀不到 NEO 的 applet 清單。重插 USB 後加 --resume 再執行。\n'
             'Cannot read the list from the NEO.  Reconnect it and run again with --resume.')


def load(path):
    """(路徑, 編號, 大小)，檔案要完整 / (path, ID, size) of a complete file"""
    with open(path, 'rb') as f:
        d = f.read()
    size = int.from_bytes(d[4:8], 'big')
    if d[:4] != b'\xc0\xff\xee\xad' or d[-4:] != b'\xca\xfe\xfe\xed' or size != len(d):
        sys.exit('檔案不完整 / damaged file: ' + path)
    return path, int.from_bytes(d[20:22], 'big'), size


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('backup')
    ap.add_argument('--also', type=int, nargs='*', default=[])
    ap.add_argument('--resume', action='store_true')
    ap.add_argument('--yes', action='store_true')
    a = ap.parse_args()

    have = installed()
    ours = [load(os.path.join(HERE, n + '.OS3KApp')) for n in DIME]
    dime_ids = {i for _, i, _ in ours}
    old = []
    for n in sorted(os.listdir(a.backup)):
        if n.lower().endswith('.os3kapp'):
            old.append(load(os.path.join(a.backup, n)))
    old = [x for x in old if x[1] not in dime_ids]
    # 裝置上的每個原廠 applet 都要有大小相同的備份，否則不清 / refuse to clear without a full backup
    sizes = {i: s for _, i, s in old}
    if FIRST not in sizes:
        sys.exit('備份裡沒有 AlphaWord / AlphaWord is not in the backup')
    if not a.resume:
        lost = [i for i, s in have.items() if i and i < 0xFFC0 and sizes.get(i) != s]
        if lost:
            sys.exit('這些 applet 沒有備份或大小不同，沒有清除 / not backed up, nothing cleared: %s' % lost)
    skip = SKIP - set(a.also)
    plan = sorted((x for x in old if x[1] not in skip), key=lambda x: (x[1] != FIRST, x[1])) + ours

    for path, i, size in plan:
        print('  %5d %7d  %s' % (i, size, os.path.basename(path)))
    print('共 %d 個，%d 位元組 / applets and bytes in all' % (len(plan), sum(s for _, _, s in plan)))
    if not a.resume:
        if not a.yes and input('清掉 NEO 上所有 applet 和文件，再裝以上這些？輸入 yes / Clear the NEO and install these? ') != 'yes':
            return
        neotools('applets', 'remove-all', '--yes', show=True)
        time.sleep(15)
        have = installed(12)
        if set(have) != {0}:
            sys.exit('沒有清乾淨，停在這裡 / not cleared, stopping: %s' % sorted(have))

    for n, (path, i, size) in enumerate(plan, 1):
        if i in have:
            if have[i] != size:
                sys.exit('%d 已經裝了，但大小不同，停在這裡 / installed with another size, stopping' % i)
            continue
        print('[%d/%d] %s' % (n, len(plan), os.path.basename(path)), flush=True)
        neotools('applets', 'install', '--yes', path, show=True)
        have = installed()
        if have.get(i) != size:
            sys.exit('沒有裝好，停在這裡。先不要重裝，把以上訊息留著。\n'
                     'It did not install, stopping.  Do not retry yet; keep the messages above.')
    neotools('info', show=True)
    neotools('mode', '--keyboard')
    print('全部裝好了 / all installed')


if __name__ == '__main__':
    main()
