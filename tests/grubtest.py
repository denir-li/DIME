#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""grubtest.py - GRUB 前端在 QEMU 裡的端對端測試 / end-to-end test of the GRUB frontend in QEMU.

【中文說明】
  1. 用建好的 GRUB（install.sh --test 版）做一張開機光碟：grub.cfg 載入 dime.mod、
     字表，開啟 dime，然後進入 GRUB 的指令列；
  2. 用 QEMU 開機，經 QMP 送出真正的 PS/2 按鍵（隨機產生，和 difftest.py 同一套產生器）；
  3. 送 F10（測試版才有）：模組把紀錄印到序列埠：每個原始按鍵、之後的組字列、
     交給 GRUB 的按鍵；
  4. host 版（build/dimehost 的 G 指令：同一份 grubkey.c、efikey.c、doskey.c、核心）
     重播同樣的原始按鍵，逐鍵比對。
另外檢查實際用途：
  - dime read：打「我是台灣人」，看環境變數的內容；
  - 指令列（套了 patches/ 的 GRUB 才有）：用注音打出中文檔名，看 cat 有沒有讀到。

Boots a CD image made with a test build of GRUB in QEMU, loads dime.mod and its tables, and sends real PS/2 keys
through QMP.  F10 makes the module print its log on the serial port: every raw key, the bar after it and the keys
given to GRUB.  The host build then replays the raw keys and must agree at every step.  Two practical checks
follow: `dime read` with a Chinese sentence, and, in a patched GRUB, `cat` with a Chinese file name.

  python3 tests/grubtest.py --grub <GRUB 建置目錄> [--session phrase] [--seeds 2]
      [--stock]      # 沒套修補的 GRUB：不測指令列的中文
      [--release]    # 沒加 --test 的模組，只能配 --session none
      [--moddir DIR] # 模組目錄（預設 <建置目錄>/grub-core）
"""
import argparse, os, random, shutil, socket, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D
import uefitest as U

SESSIONS = {
    'phrase':  (['PHRASE', 'ASSOC'], None),
    'cangjie': (['PHRASE', 'ASSOC', 'CANGJIE', 'SIMPCJ'], D.SESSIONS['cangjie'][3]),
    'hangul':  (['HANGUL', 'HANJA'], D.SESSIONS['hangul'][3]),
    'skk':     (['HIRAGANA', 'SKKDIC', 'KATAKANA'], D.SESSIONS['skk'][3]),
}


# QEMU 裡的 GRUB / GRUB running in QEMU
class Grub:
    def __init__(self, a, tables, out='gfxterm serial', extra=''):
        self.w = tempfile.mkdtemp()
        iso = os.path.join(self.w, 'iso')
        os.makedirs(os.path.join(iso, 'boot', 'grub', 'fonts'))
        os.makedirs(os.path.join(iso, 'dime'))
        for t in tables:
            shutil.copy(D.table_path(t), os.path.join(iso, 'dime', t + '.DTB'))
        open(os.path.join(iso, '台灣.txt'), 'w').write('FILE-CONTENT-OK\n')
        font = a.font or os.path.join(a.grub, 'unicode.pf2')
        shutil.copy(font, os.path.join(iso, 'boot', 'grub', 'fonts', 'unicode.pf2'))
        att = ' '.join(f'/dime/{t}.DTB' for t in tables)
        open(os.path.join(iso, 'boot', 'grub', 'grub.cfg'), 'w').write(f'''
serial --unit=0 --speed=115200
insmod terminfo
terminfo -u serial vt100
loadfont unicode
set gfxmode={a.gfxmode}
insmod all_video
insmod gfxterm
terminal_output {out}
{extra}
insmod dime
dime attach {att}
dime on
{'' if a.release else 'dime log'}
echo DIME-READY
''')
        img = os.path.join(self.w, 'g.iso')
        r = subprocess.run([a.mkrescue, '--directory=' + a.moddir, '-o', img, iso], capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(r.stderr)
        self.serial, sock = os.path.join(self.w, 'serial.log'), os.path.join(self.w, 'qmp')
        ser = os.path.join(self.w, 'ser')
        cmd = ['qemu-system-x86_64', '-m', '256', '-display', 'none', '-cdrom', img, '-boot', 'd', '-no-reboot',
               '-net', 'none', '-chardev', f'socket,id=s,path={ser},server=on,wait=off,logfile={self.serial}',
               '-serial', 'chardev:s', '-qmp', f'unix:{sock},server,nowait']
        if a.efi:
            v = os.path.join(self.w, 'vars.fd'); shutil.copy(U.VARS, v)
            cmd += ['-machine', 'q35', '-drive', f'if=pflash,format=raw,readonly=on,file={U.OVMF}',
                    '-drive', f'if=pflash,format=raw,file={v}']
        self.p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.q = U.QMP(sock)
        self.s = socket.socket(socket.AF_UNIX); self.s.connect(ser)
        threading.Thread(target=self._drain, daemon=True).start()
        self.wait('DIME-READY', 120)
        time.sleep(1)

    # 讀掉序列埠的資料，避免塞住 / drain the serial port so that it never blocks
    def _drain(self):
        try:
            while self.s.recv(65536): pass
        except OSError: pass

    def send(self, b, pause=0.15):
        """從序列埠輸入 / type on the serial terminal"""
        self.s.sendall(b); time.sleep(pause)

    # 目前為止的序列輸出 / serial output so far
    def text(self):
        return open(self.serial, encoding='utf-8', errors='replace').read()

    # 等某段文字出現 / wait for some text
    def wait(self, s, timeout=60, start=0):
        t0 = time.time()
        while s not in self.text()[start:]:
            if time.time() - t0 > timeout or self.p.poll() is not None:
                t = self.text(); self.close()
                raise SystemExit(f'timeout waiting for {s!r}:\n{t[-1500:]}')
            time.sleep(0.2)

    # 按鍵、打字、切換中英 / press keys, type, toggle Chinese
    def key(self, codes, pause=0.12):
        self.q.key(codes); time.sleep(pause)

    def type(self, s):
        for c in s:
            self.key(['ret'] if c == '\n' else U.qcodes(ord(c), 0))

    def toggle(self):
        self.key(['ctrl', 'spc'])

    # 螢幕截圖 / screenshot
    def shot(self, path):
        time.sleep(0.8); self.q.cmd('screendump', filename=path)

    # 結束並清理 / stop and clean up
    def close(self):
        self.p.kill(); self.p.wait(); shutil.rmtree(self.w, ignore_errors=True)


def parse(text):
    """解析測試紀錄：(鍵, 狀態, [交給 GRUB 的鍵], 組字列) / parse the log: [(key, status, [keys to GRUB], bar)]"""
    hx = text[text.rindex('LOG-BEGIN') + 9:text.rindex('LOG-END')]
    v = [int(x, 16) for x in hx.split()]
    ev, i = [], 0
    while i < len(v):
        assert v[i] == ord('G'), (i, v[i])
        k, st = v[i + 1], v[i + 2]; i += 3
        o = []
        while v[i] == ord('O'):
            o.append(v[i + 1]); i += 2
        assert v[i] == ord('B')
        n = v[i + 1]
        ev.append((k, st, o, ''.join(map(chr, v[i + 2:i + 2 + n])).rstrip()))
        i += 2 + n
    return ev


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--grub', required=True)
    ap.add_argument('--moddir')
    ap.add_argument('--mkrescue')
    ap.add_argument('--font')
    ap.add_argument('--efi', action='store_true')
    ap.add_argument('--stock', action='store_true')
    ap.add_argument('--release', action='store_true', help='沒有 dime log 的正式版，配合 --session none')
    ap.add_argument('--gfxmode', default='640x480')
    ap.add_argument('--session', default='phrase', choices=list(SESSIONS) + ['all', 'none'])
    ap.add_argument('--seeds', type=int, default=2)
    ap.add_argument('--seed0', type=int, default=1)
    ap.add_argument('--len', type=int, default=50)
    ap.add_argument('--shots', help='存畫面的目錄 / directory for screenshots')
    a = ap.parse_args()
    a.moddir = a.moddir or os.path.join(a.grub, 'grub-core')
    a.mkrescue = a.mkrescue or os.path.join(a.grub, 'grub-mkrescue')
    phones = D.setup()
    fails = 0

    # 印出一項結果並累計失敗數 / print one result and count failures
    def check(name, ok, info=''):
        nonlocal fails
        fails += not ok
        print(f'{"ok  " if ok else "FAIL"} {name}{"" if ok else ": " + repr(info)}', flush=True)

    names = list(SESSIONS) if a.session == 'all' else [] if a.session == 'none' else [a.session]
    for name in names:
        tables, gen = SESSIONS[name]
        for seed in range(a.seed0, a.seed0 + a.seeds):
            rng = random.Random(seed)
            seq = D.gen(rng, phones, a.len) if gen is None else gen(rng, a.len)
            g = Grub(a, tables)
            g.toggle()
            for ax, sh in seq:
                g.key(U.qcodes(ax, sh))
            g.key(['f10'])
            g.wait('LOG-END', 60)
            ev = parse(g.text()); g.close()
            r = subprocess.run([os.path.join(ROOT, 'build', 'dimehost')] + [D.table_path(t) for t in tables],
                               input='N\n' + ''.join(f'G {k:x} {s:x}\nB\n' for k, s, _, _ in ev),
                               capture_output=True, check=True, text=True).stdout.split('\n')
            ho = [[int(x, 16) for x in l.split()[1:]] for l in r if l.startswith('GO')]
            hb = [l[4:] for l in r if l.startswith('BAR ')]
            bad = [i for i, e in enumerate(ev) if e[2] != ho[i] or e[3] != hb[i]]
            sent = sum(len(e[2]) for e in ev)
            cjk = sum(x > 0x7F and not x & 0x800000 and x < 0x110000 for e in ev for x in e[2])
            check(f'[{name}] seed {seed}: {len(seq) + 1} keys sent, {len(ev)} seen, {sent} keys to GRUB ({cjk} CJK)',
                  not bad and len(ev) == len(seq) + 1 and cjk > 0,
                  bad and (ev[bad[0]], ho[bad[0]], hb[bad[0]]))

    # 實際用途 / real use
    g = Grub(a, ['PHRASE', 'ASSOC'])
    n = len(g.text())
    g.type('dime read x name:\n')
    g.toggle()
    g.type('ji3g4w96j0 bp6')
    if a.shots: g.shot(os.path.join(a.shots, 'compose.ppm'))
    g.type('\n')                                      # 送出組字 / commit
    g.key(['left']); g.key(['left']); g.key(['backspace'])  # 刪「台」/ delete one in the middle
    g.toggle(); g.type('A'); g.key(['end']); g.type('z\n')
    g.type('echo "[$x]"\n'); time.sleep(1)
    check('dime read: insert, move, delete', '[我是A灣人z]' in g.text()[n:], g.text()[-300:])
    if a.shots: g.shot(os.path.join(a.shots, 'read.ppm'))
    if not a.stock:
        n = len(g.text())
        g.type('cat /'); g.toggle(); g.type('w96j0 \n'); g.toggle(); g.type('.txt\n')
        time.sleep(2)
        check('GRUB command line opens /台灣.txt', 'FILE-CONTENT-OK' in g.text()[n:], g.text()[-300:])
        if a.shots: g.shot(os.path.join(a.shots, 'cmdline.ppm'))
    # 一行很長、在畫面底部捲動 / a long line that wraps and scrolls at the bottom
    for _ in range(8): g.type('echo f\n')
    n = len(g.text())
    g.type('dime read y Q\n'); g.toggle()
    for _ in range(16): g.type('ji3g4w96j0 bp6\n')
    if a.shots: g.shot(os.path.join(a.shots, 'long.ppm'))
    g.toggle(); g.key(['home']); g.type('X'); g.key(['delete']); g.key(['delete'])
    g.key(['end']); g.key(['backspace']); g.type('Z\n')
    if a.shots: g.shot(os.path.join(a.shots, 'long2.ppm'))
    g.type('echo "[$y]"\n'); time.sleep(1)
    want = '[X' + ('我是台灣人' * 16)[2:-1] + 'Z]'
    check('dime read: long line, wrap and scroll', want in g.text()[n:].replace('\n', '').replace('\r', ''), g.text()[-300:])
    n = len(g.text())
    g.type('dime off\n'); g.type('echo OFF-$x-OK\n'); time.sleep(1)
    check('dime off: keyboard still works', 'OFF-我是A灣人z-OK' in g.text()[n:], g.text()[-300:])
    g.type('rmmod dime\n'); g.type('echo AFTER-$x\n'); time.sleep(1)
    check('rmmod dime: keyboard still works', 'AFTER-我' in g.text()[n:], g.text()[-300:])
    g.close()

    # 序列終端機輸入：Ctrl+Space 是 NUL、Alt+字元是 Esc 開頭、貼上的 UTF-8 / serial terminal input
    g = Grub(a, ['PHRASE', 'ASSOC'], extra='terminal_input console serial')
    n = len(g.text())
    g.send(b'dime read z\r', 0.5)
    g.send('貼上é'.encode(), 0.5)
    g.send(b'\x00')
    for c in b'ji3g4\r': g.send(bytes([c]))
    g.send(b'\x00'); g.send(b'\x1b[D', 0.4); g.send(b'-'); g.send(b'\x1b2', 0.4); g.send(b'\r', 0.5)
    for c in b'echo "[$z]"\r': g.send(bytes([c]), 0.05)
    time.sleep(1)
    check('serial input: Ctrl+Space, cursor keys, pasted UTF-8', '[貼上é我-是]' in g.text()[n:], g.text()[-300:])
    g.close()

    # 選單編輯器（套了修補才收中文）/ the menu editor, patched GRUB only
    if not a.stock:
        g = Grub(a, ['PHRASE', 'ASSOC'], extra='set timeout=-1\nmenuentry "T" { echo hello; sleep 1 }')
        g.key(['e']); time.sleep(1); g.key(['down']); g.type('echo '); g.toggle(); g.type('ji3g4w96j0 ')
        if a.shots: g.shot(os.path.join(a.shots, 'editor.ppm'))
        g.type('\n'); g.toggle(); g.key(['backspace']); g.key(['left']); g.type('B'); g.key(['end']); g.type('\n')
        g.key(['ctrl', 'x']); time.sleep(1)
        check('menu editor: edit and run', '我是B台 echo hello' in g.text()[-6000:], g.text()[-300:])
        g.close()
    print('all ok' if not fails else f'{fails} failures')
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
