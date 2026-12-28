#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""uefidemo.py - 在 QEMU＋OVMF 的 UEFI Shell 裡用 UEFIME 打中文並截圖.

  python3 tests/uefidemo.py -o shot   -> shot-1.png（候選字）、shot-2.png（echo 的結果）
"""
import argparse, os, shutil, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import uefitest as U
import difftest as D


# 開機、打字、截圖 / boot, type and take screenshots
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-o', '--out', default='uefidemo')
    ap.add_argument('--cfg', default='', help="UEFIME.CFG 的內容，例如 '/M' / contents of UEFIME.CFG")
    ap.add_argument('--dtre', metavar='DIR', help='先載入這個目錄的 DTRE.EFI、DTRE16.DFB / load DTRE from this directory first')
    a = ap.parse_args()
    from PIL import Image
    work = tempfile.mkdtemp()
    esp = os.path.join(work, 'esp', 'EFI', 'BOOT')
    os.makedirs(esp)
    for src, dst in ((('uefi', 'UEFIME.EFI'), 'UEFIME.EFI'), (('uefi', 'FONT.HPK'), 'FONT.HPK'),
                     (('tables', 'PHRASE.DTB'), 'PHRASE.DTB'), (('tables', 'ASSOC.DTB'), 'ASSOC.DTB')):
        shutil.copy(os.path.join(ROOT, 'build', *src), os.path.join(esp, dst))
    if a.cfg:
        open(os.path.join(esp, 'UEFIME.CFG'), 'w').write(a.cfg + '\r\n')
    if a.dtre:
        for f in ('DTRE.EFI', 'DTRE16.DFB'):
            shutil.copy(os.path.join(a.dtre, f), os.path.join(esp, f))
    open(os.path.join(work, 'esp', 'startup.nsh'), 'w').write(
        'fs0:\r\ncd \\EFI\\BOOT\r\n' + ('load DTRE.EFI\r\n' if a.dtre else '') + 'load UEFIME.EFI\r\n')
    vars_ = os.path.join(work, 'vars.fd'); shutil.copy(U.VARS, vars_)
    serial, sock = os.path.join(work, 'serial.log'), os.path.join(work, 'qmp.sock')
    qemu = subprocess.Popen(['qemu-system-x86_64', '-machine', 'q35', '-m', '256', '-display', 'none',
                             '-drive', f'if=pflash,format=raw,readonly=on,file={U.OVMF}',
                             '-drive', f'if=pflash,format=raw,file={vars_}',
                             '-drive', f'format=raw,file=fat:rw:{os.path.join(work, "esp")}',
                             '-serial', f'file:{serial}', '-qmp', f'unix:{sock},server,nowait', '-net', 'none'])
    q = U.QMP(sock)
    t0 = time.time()
    while 'UEFIME (DIME) loaded' not in (open(serial, errors='replace').read() if os.path.exists(serial) else ''):
        if time.time() - t0 > 120:
            qemu.kill(); raise SystemExit('timeout')
        time.sleep(0.5)
    time.sleep(1)

    # 依序打出 s / type the characters of s
    def keys(s):
        for c in s:
            q.key(U.qcodes(*D.k(c))); time.sleep(0.15)

    q.key(['f12']); time.sleep(0.3)                   # 切到英數 / English
    keys('echo ')
    q.key(['f12']); time.sleep(0.3)                   # 切回中文 / Chinese
    keys('ji3g4w96j0 bp6')                            # 我是台灣人
    keys('w96j0 '); q.key(['down']); time.sleep(1)    # 臺灣：打開候選字 / open the candidates
    q.cmd('screendump', filename=os.path.join(work, '1.ppm'))
    keys('2'); q.key(['ret']); time.sleep(0.5)       # 選「臺灣」並送出 / choose the second candidate and commit
    q.key(['esc']); time.sleep(0.3); q.key(['ret']); time.sleep(1.5)   # 關掉聯想詞，執行 echo
    q.cmd('screendump', filename=os.path.join(work, '2.ppm'))
    qemu.kill()
    for n in ('1', '2'):
        Image.open(os.path.join(work, n + '.ppm')).save(f'{a.out}-{n}.png')
        print(f'{a.out}-{n}.png')
    shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    main()
