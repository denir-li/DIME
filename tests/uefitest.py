#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""uefitest.py - UEFIME 在 QEMU＋OVMF 裡的端對端測試 / end-to-end test in QEMU + OVMF.

【中文說明】
  1. 做一個 ESP 目錄：\\EFI\\BOOT\\BOOTX64.EFI = TK.EFI（測試程式），旁邊放測試版
     UEFIME.EFI、字表、UEFIME.CFG；
  2. 用 QEMU 開機（OVMF 韌體、無畫面），等序列埠出現 TK READY；
  3. 經 QMP 的 send-key 送出真正的 PS/2 按鍵（隨機產生，和 difftest.py 同一套產生器），
     最後送 F10；
  4. TK 印出 UEFIME 的紀錄（每個原始 EFI 按鍵與之後的組字列）和程式收到的字；
  5. host 版（build/dimehost 的 E 指令，同一份 efikey.c、doskey.c、DIME）重播同樣的
     原始按鍵，逐鍵比對組字列與收到的字。
可加 --shot 另外存一張畫面（需要 FONT.HPK 才看得到中文）。

Boots an ESP directory with TK.EFI as the boot program and a test build of UEFIME beside it in QEMU with OVMF, sends
random PS/2 keys through QMP and ends with F10.  TK prints UEFIME's log, that is every raw EFI key and the bar after
it, and the text it received.  The host build then replays the raw keys and must agree at every step.  --shot also
saves a screenshot, which shows Chinese only with FONT.HPK.

  python3 tests/uefitest.py [--session phrase|cangjie|hangul|skk] [--seeds 2]
"""
import argparse, json, os, random, shutil, socket, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import difftest as D

OVMF = '/usr/share/OVMF/OVMF_CODE_4M.fd'
VARS = '/usr/share/OVMF/OVMF_VARS_4M.fd'
QC = {' ': 'spc', ',': 'comma', '.': 'dot', '/': 'slash', ';': 'semicolon', '-': 'minus', '=': 'equal',
      "'": 'apostrophe', '[': 'bracket_left', ']': 'bracket_right', '`': 'grave_accent', '\\': 'backslash'}
SHIFTED = dict(zip('!@#$%^&*()_+<>?:"{}~|', '1234567890-=,./;\'[]`\\'))
EXT = {0x48: 'up', 0x50: 'down', 0x4B: 'left', 0x4D: 'right', 0x47: 'home', 0x4F: 'end', 0x49: 'pgup',
       0x51: 'pgdn', 0x3B: 'f1', 0x43: 'f9', 0x44: 'f10'}
# 名稱: (UEFIME.CFG 內容, host 字表, 產生器)
SESSIONS = {
    'phrase':  ('', ['PHRASE', 'ASSOC'], None),
    'cangjie': ('CANGJIE.DTB\nSIMPCJ.DTB\n', ['PHRASE', 'ASSOC', 'CANGJIE', 'SIMPCJ'],
                D.SESSIONS['cangjie'][3]),
    'hangul':  ('/N\nHANGUL.DTB\nHANJA.DTB\n', ['HANGUL', 'HANJA'], D.SESSIONS['hangul'][3]),
    'skk':     ('/N\nHIRAGANA.DTB\nSKKDIC.DTB\nKATAKANA.DTB\n', ['HIRAGANA', 'SKKDIC', 'KATAKANA'],
                D.SESSIONS['skk'][3]),
}


def qcodes(ax, sh):
    """BIOS 形式的按鍵 -> QMP send-key 的 qcode 列表 / BIOS-style key -> qcodes"""
    al, ah = ax & 0xFF, ax >> 8
    mods = []
    if sh & 0x04: mods.append('ctrl')
    if sh & 0x08: mods.append('alt')
    if sh & 0x03: mods.append('shift')
    if ax == 0x1C0D: return mods + ['ret']
    if ax == 0x011B: return mods + ['esc']
    if ax == 0x0E08: return mods + ['backspace']
    if al in (0, 0xE0):
        if 0x78 <= ah <= 0x80: return [m for m in mods if m != 'shift'] + [str((ah - 0x77) % 10)]   # Alt+n
        return mods + [EXT[ah]]
    c = chr(al)
    if sh & 0x04 and al < 0x20: c = chr(al | 0x60)                  # Ctrl+字母 / Ctrl+letter
    if c in SHIFTED:
        return [m for m in mods if m != 'shift'] + ['shift', QC.get(SHIFTED[c], SHIFTED[c])]
    if c.isupper():
        return [m for m in mods if m != 'shift'] + ['shift', c.lower()]
    return mods + [QC.get(c, c)]


# QEMU 的 QMP 控制通道 / the QMP control channel of QEMU
class QMP:
    def __init__(self, path):
        for _ in range(100):
            try:
                self.s = socket.socket(socket.AF_UNIX); self.s.connect(path); break
            except OSError:
                time.sleep(0.1)
        self.f = self.s.makefile('rw')
        self.f.readline()
        self.cmd('qmp_capabilities')

    def cmd(self, name, **args):
        self.f.write(json.dumps({'execute': name, 'arguments': args}) + '\n'); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if 'return' in r or 'error' in r:
                return r

    def key(self, codes):
        return self.cmd('send-key', keys=[{'type': 'qcode', 'data': c} for c in codes], **{'hold-time': 40})


# 建置好的字表 / a built table
def table_file(name):
    return D.table_path(name)


# 準備 EFI 分割區、開機、送按鍵，傳回 TK.EFI 印的結果 / prepare the EFI partition, boot, send keys, return what TK.EFI prints
def run_qemu(seq, cfg, tables, shot=None, timeout=300):
    work = tempfile.mkdtemp()
    esp = os.path.join(work, 'esp', 'EFI', 'BOOT')
    os.makedirs(esp)
    shutil.copy(os.path.join(ROOT, 'build', 'uefi', 'test', 'TK.EFI'), os.path.join(esp, 'TK.EFI'))
    # 和使用者一樣用 Shell 的 load 載入驅動程式 / load the driver the way a user would
    open(os.path.join(work, 'esp', 'startup.nsh'), 'w').write('fs0:\r\ncd \\EFI\\BOOT\r\n'
                                                              'load UEFIME.EFI\r\nTK.EFI\r\n')
    shutil.copy(os.path.join(ROOT, 'build', 'uefi', 'test', 'UEFIME.EFI'), os.path.join(esp, 'UEFIME.EFI'))
    for t in tables:
        shutil.copy(table_file(t), os.path.join(esp, t + '.DTB'))
    font = os.path.join(ROOT, 'build', 'uefi', 'FONT.HPK')
    if os.path.exists(font):
        shutil.copy(font, os.path.join(esp, 'FONT.HPK'))
    if cfg:
        open(os.path.join(esp, 'UEFIME.CFG'), 'w').write(cfg)
    vars_ = os.path.join(work, 'vars.fd'); shutil.copy(VARS, vars_)
    serial, sock = os.path.join(work, 'serial.log'), os.path.join(work, 'qmp.sock')
    qemu = subprocess.Popen(['qemu-system-x86_64', '-machine', 'q35', '-m', '256', '-display', 'none',
                             '-drive', f'if=pflash,format=raw,readonly=on,file={OVMF}',
                             '-drive', f'if=pflash,format=raw,file={vars_}',
                             '-drive', f'format=raw,file=fat:rw:{os.path.join(work, "esp")}',
                             '-serial', f'file:{serial}', '-qmp', f'unix:{sock},server,nowait',
                             '-no-reboot', '-net', 'none'], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    q = QMP(sock)
    t0 = time.time()
    while 'TK READY' not in (open(serial, errors='replace').read() if os.path.exists(serial) else ''):
        txt = open(serial, errors='replace').read() if os.path.exists(serial) else ''
        if time.time() - t0 > timeout or qemu.poll() is not None or 'TK: ' in txt or 'error in StartImage' in txt:
            qemu.kill(); raise SystemExit('UEFI boot timed out:\n' + open(serial, errors='replace').read()[-2000:])
        time.sleep(0.5)
    for ax, sh in seq:
        q.key(qcodes(ax, sh)); time.sleep(0.12)
    if shot:
        time.sleep(1); q.cmd('screendump', filename=shot)
    # 清單開著時所有鍵都會被用掉（同 DOSIME），先用 Esc 關掉再送結束鍵 F10
    # every key is consumed while a list is open: close it with Esc before F10
    for _ in range(3):
        q.key(['esc']); time.sleep(0.12)
    q.key(['f10'])
    try:
        qemu.wait(timeout=60)
    except subprocess.TimeoutExpired:
        qemu.kill()
    text = open(serial, errors='replace').read()
    log, recv = [], []
    for line in text.split('\n'):
        line = line.strip().split('\x1b')[0]
        if line.startswith('LOG '):
            log.append(line[4:])
        elif line.startswith('RECV '):
            recv.append(line[5:])
    dec = lambda hx: ''.join(chr(int(h[i:i + 4], 16)) for h in hx for i in range(0, len(h), 4))
    shutil.rmtree(work, ignore_errors=True)
    if 'RESULT-END' not in text:
        raise SystemExit('no result from TK:\n' + text[-2000:])
    return dec(log), dec(recv)


def replay(log, tables):
    """紀錄裡的原始按鍵交給 host 版重播 / replay the logged raw keys on the host"""
    lines, bars = [], []
    for l in log.split('\n'):
        if l.startswith('K '):
            _, s, u, h = l.split()
            lines += [f'E {s} {u} {h}', 'B']
        elif l.startswith('B '):
            bars.append(l[2:].rstrip())
    r = subprocess.run([os.path.join(ROOT, 'build', 'dimehost'), '--bmp'] + [table_file(t) for t in tables],
                       input='\n'.join(lines).encode(), capture_output=True, check=True)
    out = r.stdout.decode()
    hb = [l[4:] for l in out.split('\n') if l.startswith('BAR ')]
    return bars, hb, out[out.index('OUT ') + 4:].rstrip('\n'), len(lines) // 2


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--session', default='phrase', choices=list(SESSIONS) + ['all'])
    ap.add_argument('--seeds', type=int, default=2)
    ap.add_argument('--seed0', type=int, default=1)
    ap.add_argument('--len', type=int, default=50)
    ap.add_argument('--shot', help='save a screen dump (PPM) of the first sequence')
    a = ap.parse_args()
    phones = D.setup()
    fails = 0
    for name in (list(SESSIONS) if a.session == 'all' else [a.session]):
        cfg, tables, gen = SESSIONS[name]
        for seed in range(a.seed0, a.seed0 + a.seeds):
            rng = random.Random(seed)
            seq = D.gen(rng, phones, a.len) if gen is None else gen(rng, a.len)
            seq = [x for x in seq if x != (0x51E0, 0) and x != (0x4BE0, 0) and x != (0x4DE0, 0)] or seq
            log, recv = run_qemu(seq, cfg, tables, a.shot if seed == a.seed0 else None)
            bars, hb, hout, nkeys = replay(log, tables)
            ok = bars == hb and recv == hout and nkeys >= len(seq) + 4
            fails += not ok
            print(f'{"ok  " if ok else "DIFF"} [{name}] seed {seed}: {len(seq)} keys sent, {nkeys} raw keys '
                  f'logged, received {len(recv)} chars')
            if not ok:
                for i, (x, y) in enumerate(zip(bars, hb)):
                    if x != y:
                        print(f'   key {i}: UEFIME {x!r}\n          host   {y!r}'); break
                if recv != hout:
                    print(f'   RECV UEFIME {recv!r}\n   RECV host   {hout!r}')
    print('all ok' if not fails else f'{fails} sequences differ')
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
