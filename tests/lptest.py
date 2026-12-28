#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""lptest.py - libpayload 前端在 QEMU＋coreboot 裡的端對端測試 / end-to-end test on coreboot in QEMU.

【中文說明】
  1. 把測試版示範 payload、字表、字型用 cbfstool 放進 coreboot.rom（QEMU q35）；
  2. 開機後送按鍵：PS/2（QMP）、USB 鍵盤（QMP、xHCI）、序列埠（xterm 位元組）；
     按鍵隨機產生，和 difftest.py 同一套產生器；
  3. F10（測試版才有）把紀錄印到序列埠：每個原始按鍵、之後的組字列、getchar() 收到的東西；
  4. host 版（build/dimehost：同一份 lpkey.c、termkey.c、efikey.c、doskey.c、核心）重播並逐鍵比對。
另外檢查 dimelp_readline 的編輯、折行、捲動，以及 dimelp_off 之後鍵盤正常。

  python3 tests/lptest.py --coreboot DIR --rom coreboot.rom [--session phrase|all|none]
      [--input ps2,usb,serial] [--seeds 2] [--shots DIR] [--release]
"""
import argparse, os, random, shutil, socket, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D
import uefitest as U
import ubootest as B

SESSIONS = {
    'phrase':  (['PHRASE', 'ASSOC'], None),
    'cangjie': (['PHRASE', 'ASSOC', 'CANGJIE', 'SIMPCJ'], D.SESSIONS['cangjie'][3]),
    'hangul':  (['HANGUL', 'HANJA'], D.SESSIONS['hangul'][3]),
    'skk':     (['HIRAGANA', 'SKKDIC', 'KATAKANA'], D.SESSIONS['skk'][3]),
}


def make_rom(a, tables, out):
    """payload、字表、字型 -> ROM / assemble the ROM"""
    shutil.copy(a.rom, out)
    tool = a.cbfstool or os.path.join(a.coreboot, 'build', 'cbfstool')
    elf = os.path.join(ROOT, 'build', 'libpayload' + ('' if a.release else '-test') + ('-dtre' if a.dtre_font else ''), 'dimedemo.elf')
    run = lambda *c: subprocess.run([tool, out, *c], check=True, capture_output=True)
    run('add-payload', '-n', 'fallback/payload', '-f', elf, '-c', 'lzma')
    if a.dtre_font: run('add', '-t', 'raw', '-n', 'dtre/DTRE16.DFB', '-f', a.dtre_font, '-c', 'lzma')
    for f, n in [] if a.dtre_font else [(os.path.join(ROOT, 'build', 'GLYPH16.BIN') , 'GLYPH.BIN')]:
        run('add', '-t', 'raw', '-n', 'dime/' + n, '-f', f, '-c', 'lzma')
    for f, n in [(D.table_path(t), t + '.DTB') for t in tables]:
        run('add', '-t', 'raw', '-n', 'dime/' + n, '-f', f, '-c', 'lzma')


# QEMU 裡的 coreboot 與 payload / coreboot and the payload running in QEMU
class Board:
    def __init__(self, a, tables, usb=False):
        self.w = tempfile.mkdtemp()
        rom = os.path.join(self.w, 'c.rom'); make_rom(a, tables, rom)
        ser, sock = (os.path.join(self.w, x) for x in ('ser', 'qmp'))
        self.rx = bytearray()
        cmd = ['qemu-system-x86_64', '-M', 'q35', '-m', '256', '-bios', rom, '-display', 'none', '-vga', 'std',
               '-net', 'none', '-no-reboot', '-chardev', f'socket,id=s,path={ser},server=on,wait=off',
               '-serial', 'chardev:s', '-qmp', f'unix:{sock},server,nowait']
        if usb: cmd += ['-device', 'qemu-xhci', '-device', 'usb-kbd']
        self.p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.q = U.QMP(sock)
        self.s = socket.socket(socket.AF_UNIX); self.s.connect(ser)
        threading.Thread(target=self._drain, daemon=True).start()
        self.wait('DIME-READY', 90); time.sleep(2 if usb else 1)

    # 收序列埠的資料 / collect serial output
    def _drain(self):
        try:
            while True:
                b = self.s.recv(65536)
                if not b: break
                self.rx += b
        except OSError: pass

    # 目前為止的輸出 / output so far
    def text(self):
        return bytes(self.rx).decode('utf-8', 'replace')

    # 等某段文字出現 / wait for some text
    def wait(self, s, timeout=60):
        t0 = time.time()
        while s not in self.text():
            if time.time() - t0 > timeout or self.p.poll() is not None:
                t = self.text(); self.close(); raise SystemExit(f'timeout waiting for {s!r}:\n{t[-1500:]}')
            time.sleep(0.2)

    # 鍵盤與序列埠的輸入 / keyboard and serial input
    def key(self, codes, pause=0.11): self.q.key(codes); time.sleep(pause)
    def send(self, b, pause=0.08): self.s.sendall(b); time.sleep(pause)

    def type(self, s):
        for c in s: self.key(['ret'] if c == '\n' else U.qcodes(ord(c), 0))

    # 螢幕截圖 / screenshot
    def shot(self, path): time.sleep(0.6); self.q.cmd('screendump', filename=path)
    # 結束並清理 / stop and clean up
    def close(self): self.p.kill(); self.p.wait(); self.s.close(); shutil.rmtree(self.w, ignore_errors=True)


def parse(text):
    """LOG -> [(host 指令, 輸出, 組字列)]"""
    v = [int(x, 16) for x in text[text.rindex('LOG-BEGIN') + 9:text.rindex('LOG-END')].split()]
    ev, i = [], 0
    while i < len(v):
        if v[i] == ord('K'):
            c = 'LK %x %x %x' % tuple(v[i + 1:i + 4]); i += 4
        else:
            assert v[i] == ord('U'), (i, v[i:i + 9])
            n = v[i + 1]; c = 'LU ' + ' '.join('%x' % x for x in v[i + 2:i + 2 + n]); i += 2 + n
        o = []
        while v[i] == ord('O'): o.append(v[i + 1]); i += 2
        assert v[i] == ord('B')
        n = v[i + 1]
        ev.append((c, o, ''.join(map(chr, v[i + 2:i + 2 + n])).rstrip())); i += 2 + n
    return ev


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--coreboot', required=True)
    ap.add_argument('--rom', required=True)
    ap.add_argument('--cbfstool')
    ap.add_argument('--release', action='store_true', help='正式版 payload，配合 --session none')
    ap.add_argument('--input', default='ps2,usb,serial')
    ap.add_argument('--session', default='phrase', choices=list(SESSIONS) + ['all', 'none'])
    ap.add_argument('--seeds', type=int, default=2)
    ap.add_argument('--seed0', type=int, default=1)
    ap.add_argument('--len', type=int, default=50)
    ap.add_argument('--shots')
    ap.add_argument('--dtre-font', help='DTRE16.DFB，配合 make DTRE=<dir> 建出的示範 payload / with a demo built with DTRE=')
    a = ap.parse_args()
    phones = D.setup()
    fails = 0

    # 印出一項結果並累計失敗數 / print one result and count failures
    def check(name, ok, info=''):
        nonlocal fails
        fails += not ok
        print(f'{"ok  " if ok else "FAIL"} {name}{"" if ok else ": " + repr(info)}', flush=True)

    for name in (list(SESSIONS) if a.session == 'all' else [] if a.session == 'none' else [a.session]):
        tables, gen = SESSIONS[name]
        for how in a.input.split(','):
            for seed in range(a.seed0, a.seed0 + a.seeds):
                rng = random.Random(seed)
                seq = D.gen(rng, phones, a.len) if gen is None else gen(rng, a.len)
                b = Board(a, tables, how == 'usb')
                if how == 'serial':
                    b.send(b'\x00')
                    for ax, sh in seq: b.send(B.term_bytes(ax, sh))
                    time.sleep(.3)
                else:
                    b.key(['f12'])
                    for ax, sh in seq: b.key(U.qcodes(ax, sh))
                b.key(['f10']); b.wait('LOG-END'); ev = parse(b.text()); b.close()
                r = subprocess.run([os.path.join(ROOT, 'build', 'dimehost')] + [D.table_path(t) for t in tables],
                                   input='N\n' + ''.join(e[0] + '\nB\n' for e in ev), capture_output=True, check=True,
                                   text=True).stdout.split('\n')
                ho = [[int(x, 16) for x in l.split()[1:]] for l in r if l.startswith('GO')]
                hb = [l[4:] for l in r if l.startswith('BAR ')]
                bad = [i for i, e in enumerate(ev) if e[1] != ho[i] or e[2] != hb[i]]
                sent = bytes(x for e in ev for x in e[1] if x < 256).decode('utf-8', 'replace')
                cjk = sum(ord(c) > 0x7F for c in sent)
                # USB 驅動程式會丟掉 Ctrl 加字母以外的鍵 / the USB driver drops Ctrl + non-letters
                lost = sum(1 for ax, sh in seq if sh & 4 and not 0 < ax & 0xFF < 0x1B) if how == 'usb' else 0
                check(f'[{name}] {how} seed {seed}: {len(seq) + 1} keys sent, {len(ev)} seen'
                      f'{f" ({lost} dropped by the USB driver)" if lost else ""}, {cjk} CJK characters out',
                      not bad and len(ev) == len(seq) + 1 - lost and cjk > 0 and '\ufffd' not in sent,
                      bad and (ev[bad[0]], ho[bad[0]], hb[bad[0]]))

    for how in a.input.split(','):
        b = Board(a, ['PHRASE', 'ASSOC'], how == 'usb')
        if how == 'serial':
            K = {'f12': b'\x00', 'left': b'\x1b[D', 'right': b'\x1b[C', 'home': b'\x1b[H', 'end': b'\x1b[F', 'delete': b'\x1b[3~',
                 'backspace': b'\x7f', 'esc': b'\x1b'}
            key = lambda k: b.send(K[k], 0.15)
            typ = lambda s: [b.send(c.encode().replace(b'\n', b'\r')) for c in s]
        else:
            key = lambda k: b.key([k]); typ = b.type
        shot = lambda n: a.shots and b.shot(os.path.join(a.shots, f'{how}-{n}.ppm'))
        last = lambda n: b.text()[n:]
        n = len(b.text())
        key('f12'); typ('ji3g4w96j0 bp6'); shot('compose'); typ('\n')
        key('left'); key('left'); key('backspace'); key('f12'); typ('A'); key('end'); typ('z\n'); time.sleep(.5)
        check(f'{how}: readline insert, move, delete', '[我是A灣人z]' in last(n), last(n)[-300:])
        n = len(b.text())
        for _ in range(12): typ('f\n')
        key('f12')
        for _ in range(26): typ('ji3g4w96j0 bp6\n')
        shot('long')
        key('f12'); key('home'); typ('X'); key('delete'); key('delete'); key('end'); key('backspace'); typ('Z\n'); time.sleep(.5)
        shot('long2')
        want = '[X' + ('我是台灣人' * 26)[2:-1] + 'Z]'
        check(f'{how}: long line, wrap and scroll', want in last(n).replace('\r', '').replace('\n', ''), last(n)[-400:])
        n = len(b.text())
        key('f12'); typ('w96'); key('esc'); key('f12'); typ('q'); key('esc'); time.sleep(.3)
        check(f'{how}: Esc clears the composition, then cancels the line', '(Esc)' in last(n), last(n)[-200:])
        n = len(b.text())
        typ('exit\n'); time.sleep(.3); typ('plain\n'); time.sleep(.3); typ('back\n'); time.sleep(.3)
        check(f'{how}: dimelp_off restores the drivers, on again works', '[plain]' in last(n) and '[back]' in last(n), last(n)[-300:])
        b.close()
    print('all ok' if not fails else f'{fails} failures')
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
