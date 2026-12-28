#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""ubootest.py - U-Boot 前端在 sandbox 裡的端對端測試 / end-to-end test in U-Boot sandbox.

【中文說明】
  1. 在虛擬終端機（pty）裡執行 U-Boot sandbox（裝了 frontends/uboot，--test 版）；
  2. 用 U-Boot 的 host load 載入字表、dime attach、dime on；
  3. 打入真正的終端機位元組（隨機產生，和 difftest.py 同一套產生器；方向鍵、功能鍵用
     xterm 的 CSI 序列，Ctrl+Space 是 NUL）；
  4. F12 切到英數、Ctrl+U 清掉指令列，打 dime log 把紀錄寫進記憶體、host save 存成檔；
  5. host 版（build/dimehost 的 R 指令：同一份 termkey.c、efikey.c、doskey.c、DIME）
     重播紀錄裡每個鍵的原始位元組，逐鍵比對組字列與送給 CLI 的內容。
最後另外檢查 CLI 真的收到中文：用 echo 打一段注音，看輸出。

  python3 tests/ubootest.py --uboot <U-Boot 目錄> [--session phrase] [--seeds 2]

--qemu-arm64：<U-Boot 目錄> 是建好的 qemu_arm64 版（有 u-boot.bin）。字表由 QEMU 預先放進記憶體，紀錄用 QMP
的 pmemsave 取出；--usb 改用 QEMU 的 USB 鍵盤（dime on usbkbd）。
With --qemu-arm64 the same test runs on an ARM64 U-Boot in QEMU; --usb types on QEMU's USB keyboard.
"""
import argparse, os, pty, random, re, select, shutil, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D
import uefitest as U

EXT = {0x48: b'\x1b[A', 0x50: b'\x1b[B', 0x4D: b'\x1b[C', 0x4B: b'\x1b[D', 0x47: b'\x1b[H', 0x4F: b'\x1b[F',
       0x49: b'\x1b[5~', 0x51: b'\x1b[6~', 0x3B: b'\x1bOP', 0x43: b'\x1b[20~'}
SESSIONS = {
    'phrase':  (['PHRASE', 'ASSOC'], None),
    'eten26':  (['PHRASE', 'ASSOC'], None, ['dime layout eten26', 'dime mark on'], ['--bpmf', '1', '--mark']),
    'hsu':     (['PHRASE', 'ASSOC'], None, ['dime layout hsu', 'dime mark ascii'], ['--bpmf', '2', '--mark2']),
    'cangjie': (['PHRASE', 'ASSOC', 'CANGJIE', 'SIMPCJ'], D.SESSIONS['cangjie'][3]),
    'hangul':  (['HANGUL', 'HANJA'], D.SESSIONS['hangul'][3]),
    'skk':     (['HIRAGANA', 'SKKDIC', 'KATAKANA'], D.SESSIONS['skk'][3]),
}


def term_bytes(ax, sh):
    """BIOS 形式的按鍵 -> xterm 送出的位元組 / what an xterm would send"""
    al, ah = ax & 0xFF, ax >> 8
    if ax == 0x3920 and sh & 0x04:
        return b'\x1b[23~' if sh & 0x03 else b'\x00'      # Ctrl+Shift+Space 變成 F11，Ctrl+Space 變成 NUL / become F11 and NUL
    if ax == 0x1C0D: return b'\r'
    if ax == 0x011B: return b'\x1b'
    if ax == 0x0E08: return b'\x7f'
    if al in (0, 0xE0):
        if 0x78 <= ah <= 0x80: return b'\x1b' + str((ah - 0x77) % 10).encode()   # Alt+n
        return EXT[ah]
    return bytes([al])


# sandbox 版 U-Boot，接在虛擬終端機上 / sandbox U-Boot on a pseudo terminal
class UBoot:
    def __init__(self, path):
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.chdir(path)
            os.execv('./u-boot', ['./u-boot', '-t', 'raw'])
        self.buf = b''

    # 收一段時間的輸出 / collect output for a while
    def read(self, t=0.2):
        end = time.time() + t
        while time.time() < end:
            r, _, _ = select.select([self.fd], [], [], 0.05)
            if r:
                try:
                    self.buf += os.read(self.fd, 65536)
                except OSError:
                    break

    # 等某段文字出現 / wait for some text
    def wait(self, s, timeout=30):
        end = time.time() + timeout
        while s not in self.buf:
            if time.time() > end:
                raise SystemExit(f'timeout waiting for {s!r}:\n' + self.buf[-1500:].decode(errors='replace'))
            self.read(0.1)

    def send(self, b, pause=0.06):
        os.write(self.fd, b)
        self.read(pause)

    def cmd(self, line, timeout=30):
        self.buf = b''
        self.send(line.encode() + b'\r')
        self.wait(b'=> ', timeout)

    def close(self):
        try:
            os.kill(self.pid, 9); os.waitpid(self.pid, 0)
        except OSError:
            pass


class Qemu(UBoot):
    """qemu_arm64 版 U-Boot：序列埠接在 pty 上，USB 模式的按鍵走 QMP / serial on a pty, USB keys over QMP"""
    TABLES, LOG = 0x44000000, 0x50000000

    def __init__(self, path, tables, usb):
        self.dir = tempfile.mkdtemp()
        sock = os.path.join(self.dir, 'qmp')
        cmd = ['qemu-system-aarch64', '-M', 'virt', '-cpu', 'cortex-a57', '-m', '512', '-display', 'none',
               '-net', 'none', '-bios', os.path.join(path, 'u-boot.bin'), '-monitor', 'none',
               '-chardev', 'stdio,id=s,signal=off', '-serial', 'chardev:s', '-qmp', f'unix:{sock},server,nowait']
        self.addrs, addr = [], self.TABLES
        for t in tables:
            cmd += ['-device', f'loader,file={D.table_path(t)},addr={addr:#x},force-raw=on']
            self.addrs.append(addr)
            addr += (os.path.getsize(D.table_path(t)) + 0xFFFFF) & ~0xFFFFF
        if usb:
            cmd += ['-device', 'qemu-xhci', '-device', 'usb-kbd']
        self.usb, self.typing = usb, False
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.execvp(cmd[0], cmd)
        self.buf = b''
        self.q = U.QMP(sock)
        end = time.time() + 60
        while b'=> ' not in self.buf:                  # 按空白鍵中斷自動開機 / stop autoboot
            if time.time() > end:
                raise SystemExit('no prompt:\n' + self.buf[-1500:].decode(errors='replace'))
            os.write(self.fd, b' '); self.read(0.3)
        self.cmd('')

    def key(self, ax, sh, pause=0.15):
        self.q.key(U.qcodes(ax, sh)); self.read(pause)

    def cmd(self, line, timeout=30):
        if not self.typing:                            # dime on 之前走序列埠 / serial until "dime on usbkbd"
            return super().cmd(line, timeout)
        self.buf = b''
        for c in line:
            self.key(*D.k(c))
        self.key(0x1C0D, 0)
        self.wait(b'=> ', timeout)

    # 取出客體記憶體裡的測試紀錄 / fetch the test log from guest memory
    def savelog(self, path):
        self.cmd(f'dime log {self.LOG:x}')
        self.cmd('echo SIZE=${filesize}.')
        m = re.findall(rb'SIZE=([0-9a-f]+)\.', self.buf)
        self.q.cmd('pmemsave', val=self.LOG, size=int(m[-1], 16), filename=path)
        time.sleep(0.5)

    def close(self):
        super().close()
        shutil.rmtree(self.dir, ignore_errors=True)


# 啟動、載入字表並開啟輸入法 / start, load the tables and switch DIME on
def start(ub_path, tables, setup=(), qemu=False, usb=False):
    if qemu:
        u = Qemu(ub_path, tables, usb)
        for addr in u.addrs:
            u.cmd(f'dime attach {addr:x}')
            if b'attached' not in u.buf:
                raise SystemExit(u.buf.decode(errors='replace'))
        for c in setup:
            u.cmd(c)
        if usb:
            u.cmd('usb start', 60)
            u.cmd('dime on usbkbd')
            u.typing = True
        else:
            u.cmd('dime on')
        return u
    u = UBoot(ub_path)
    u.wait(b'=> ', 60)
    addr = 0x1000000
    for t in tables:
        u.cmd(f'host load hostfs - {addr:x} {D.table_path(t)}')
        u.cmd(f'dime attach {addr:x}')
        if b'attached' not in u.buf:
            raise SystemExit(u.buf.decode(errors='replace'))
        addr += (os.path.getsize(D.table_path(t)) + 0xFFFFF) & ~0xFFFFF
    for c in setup:                                       # layout、mark：在 dime on 之前設 / before dime on
        u.cmd(c)
    u.cmd('dime on')
    return u


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--uboot', required=True)
    ap.add_argument('--session', default='phrase', choices=list(SESSIONS) + ['all'])
    ap.add_argument('--seeds', type=int, default=2)
    ap.add_argument('--seed0', type=int, default=1)
    ap.add_argument('--len', type=int, default=50)
    ap.add_argument('--qemu-arm64', action='store_true')
    ap.add_argument('--usb', action='store_true', help='QEMU USB 鍵盤 / type on the USB keyboard')
    a = ap.parse_args()
    phones = D.setup()
    fails = 0
    for name in (list(SESSIONS) if a.session == 'all' else [a.session]):
        tables, gen, setup, flags = (SESSIONS[name] + ([], []))[:4]
        for seed in range(a.seed0, a.seed0 + a.seeds):
            rng = random.Random(seed)
            seq = D.gen(rng, phones, a.len) if gen is None else gen(rng, a.len)
            u = start(a.uboot, tables, setup, a.qemu_arm64, a.usb)
            if a.usb:                                     # USB 鍵盤：按鍵走 QMP / keys over QMP
                for ax, sh in seq:
                    u.key(ax, sh)
                tail = [(0x011B, 0)] * 3
                for ax, sh in tail:
                    u.key(ax, sh)
                f12, ctrl_u = lambda: (u.q.key(['f12']), u.read(0.15)), lambda: u.key(0x1615, 4)
            else:
                for ax, sh in seq:
                    u.send(term_bytes(ax, sh), 0.08)
                for b in (b'\x1b', b'\x1b', b'\x1b'):      # 關掉清單 / close any list
                    u.send(b, 0.12)
                f12, ctrl_u = lambda: u.send(b'\x1b[24~', 0.1), lambda: u.send(b'\x15', 0.1)
            f12()                                         # F12：英數 / English
            # F12 可能切到中文（如果原本是英數）：看組字列決定要不要再切一次 / F12 may have switched to Chinese: look at the bar
            u.read(0.3)
            if '【英數】'.encode() not in u.buf[-400:]:
                f12()
            ctrl_u()                                      # Ctrl+U：清掉指令列 / kill the line
            log = os.path.join(tempfile.mkdtemp(), 'log.txt')
            if a.qemu_arm64:
                u.savelog(log)
            else:
                u.cmd('dime log 4000000')
                u.cmd(f'host save hostfs - 4000000 {log} ${{filesize}}')
            u.close()
            text = open(log, encoding='utf-8', errors='replace', newline='').read()
            keys = [l for l in text.split('\n') if l.startswith('R ')]
            bars = [l[2:].rstrip() for l in text.split('\n') if l.startswith('B ')]
            uout = text[text.index('OUT ') + 4:].rstrip('\n') if 'OUT ' in text else None
            r = subprocess.run([os.path.join(ROOT, 'build', 'dimehost')] + flags + [D.table_path(t) for t in tables],
                               input='\n'.join(x for l in keys for x in (l, 'B')).encode(),
                               capture_output=True, check=True)
            out = r.stdout.decode()
            hb = [l[4:] for l in out.split('\n') if l.startswith('BAR ')]
            hout = out[out.index('OUT ') + 4:].rstrip('\n')
            ok = bars == hb and uout == hout and len(keys) >= len(seq)
            fails += not ok
            print(f'{"ok  " if ok else "DIFF"} [{name}] seed {seed}: {len(seq)} keys typed, '
                  f'{len(keys)} keys logged, {len(uout or "")} chars to the CLI')
            if not ok:
                for i, (x, y) in enumerate(zip(bars, hb)):
                    if x != y:
                        print(f'   key {i} {keys[i]}: U-Boot {x!r}\n          host   {y!r}'); break
                if uout != hout:
                    print(f'   OUT U-Boot {uout!r}\n   OUT host   {hout!r}')

    # CLI 真的收到中文 / the CLI really receives the text
    if a.usb:                                             # 以下用序列埠位元組 / the rest sends serial bytes
        print('all ok' if not fails else f'{fails} failures')
        sys.exit(1 if fails else 0)
    u = start(a.uboot, ['PHRASE', 'ASSOC'], (), a.qemu_arm64)
    u.send(b'\x00', 0.1)                                  # 英數 / English
    for c in b'echo ':
        u.send(bytes([c]))
    u.send(b'\x00', 0.1)                                  # 中文 / Chinese
    for c in b'ji3g4w96j0 bp6':
        u.send(bytes([c]), 0.08)
    u.send(b'\r', 0.3)                                    # 送出組字 / commit
    u.buf = b''
    u.send(b'\r', 0.5)                                    # 執行 echo / run it
    u.wait(b'=> ')
    shown = u.buf.decode('utf-8', 'replace')
    u.close()
    ok = '我是台灣人' in shown
    fails += not ok
    print(f'{"ok  " if ok else "FAIL"} echo through the U-Boot CLI: {"我是台灣人" if ok else repr(shown[-200:])}')
    # 排列與右端標記 / layout and right-end mark
    for lay, keys, want, mark, col, text in (('eten26', b'ge ', '機', 'on', 74, '【祐】'), ('hsu', b'cem ', '先', 'ascii', 76, '[祐]'),
                                             ('std', b'5j4', '助', 'on', 74, '【祐】')):
        u = start(a.uboot, ['PHRASE', 'ASSOC'], [f'dime layout {lay}', f'dime mark {mark}'], a.qemu_arm64)
        u.buf = b''
        for c in keys:
            u.send(bytes([c]), 0.1)
        shown = u.buf.decode('utf-8', 'replace')
        u.close()
        ok = want in shown and f'\x1b[24;{col}H\x1b[0;1;33;44m{text}' in shown
        fails += not ok
        print(f'{"ok  " if ok else "FAIL"} layout {lay}, mark {mark}: {want} {text}{"" if ok else " " + repr(shown[-300:])}')
    print('all ok' if not fails else f'{fails} failures')
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
