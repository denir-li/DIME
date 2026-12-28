#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""dosedit.py - DOSIME 的整字編輯 / whole-character editing in the DOS frontend

在模擬器（tests/pcemu）裡載入 DOSIME，前景程式用 INT 16h 讀鍵，由這裡的 Python 模型扮演兩種編輯器：
  byte   一次處理一個位元組（COMMAND.COM、大部分 DOS 程式）
  aware  自己就懂 UTF-8，一次處理一個字
隨機送 Backspace、Delete、左右鍵和插入，每一步都要和「一次一個字」的正確結果相同。
Two model editors read keys through DOSIME: one works by bytes, the other already knows UTF-8.
After every random key both must agree with a reference that edits by characters.

  python3 tests/dosedit.py [--seeds N]
"""
import argparse, os, random, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, 'pcemu'))
import difftest as D
from pcemu import PC

BS, DEL, LEFT, RIGHT, INSERT = 0x0E08, 0x5300, 0x4B00, 0x4D00, 0x4300
CHARS = 'aZ 9éßжλ中文台灣堃，한가あア€' + '\U00020000\U0002A6D6'      # 1～4 位元組 / 1 to 4 bytes
BASE = 80 * 3 + 9                                                     # 提示符號之後 / after a prompt
# 讀鍵、交給 INT 60h（模型），F10 結束；peek=先用 AH=01h 等鍵 / read, hand to INT 60h, F10 ends
READ = bytes.fromhex('b400cd163d00447404cd60ebf3b8004ccd21')
# 先推進時鐘、INT 61h（閒置時才重畫的模型用）/ advances the clock and calls INT 61h (idle redraw)
PEEK = bytes.fromhex('1e31c08ed8ff066c041fcd61b401cd1674eeb400cd163d00447404cd60ebe1b8004ccd21')


# UTF-8 的後續位元組 / a UTF-8 continuation byte
def cont(b):
    return b & 0xC0 == 0x80


# 扮演編輯器的模擬器 / an emulator that plays the editor
class Editor(PC):
    def start(self, aware):
        self.aware, self.buf, self.cur, self.got = aware, b'', 0, 0
        self.lazy = self.stale = False              # lazy：沒有鍵可讀時才重畫 / redraws only when idle
        self.mark = None                            # 選取的範圍 / a selected block
        self.win = self.left = 0                    # win：視窗寬度，超過就水平捲動 / width of a scrolling window
        self.show()

    # 重畫文字並放好游標 / redraw the text and place the cursor
    def show(self):
        page = bytearray(b'\x20\x07' * 2000)
        if self.win:                                # 一列，左右有框線 / one row between box characters
            self.left = min(max(self.left, self.cur - self.win + 1), self.cur)
            row = b'\xB3' + self.buf[self.left:self.left + self.win].ljust(self.win) + b'\xB3'
            page[1600:1600 + 2 * len(row):2] = row
            self.uc.mem_write(0xB8000, bytes(page))
            self.uc.mem_write(0x450, bytes([1 + self.cur - self.left, 10]))
            return
        for i, b in enumerate(self.buf):
            page[(BASE + i) * 2] = b
        self.uc.mem_write(0xB8000, bytes(page))
        p = BASE + self.cur
        self.uc.mem_write(0x450, bytes([p % 80, p // 80]))

    # 前一個、後一個字的位置（byte 模式只移一個位元組） / previous and next position; one byte in byte mode
    def back(self):
        i = self.cur - 1
        while self.aware and i > 0 and cont(self.buf[i]):
            i -= 1
        return max(i, 0)

    def ahead(self):
        i = min(self.cur + 1, len(self.buf))
        while self.aware and i < len(self.buf) and cont(self.buf[i]):
            i += 1
        return i

    # 編輯器對一個按鍵的反應 / the editor's reaction to a key
    def key(self, ax):
        self.got += 1
        if self.mark and ax in (BS, DEL):           # 刪掉選取的區塊 / delete the block
            a, b = self.mark; self.buf = self.buf[:a] + self.buf[b:]; self.cur, self.mark = a, None
            self.show(); return
        ax = ax & 0xFF00 if ax & 0xFF == 0xE0 else ax
        if ax == BS:
            i = self.back(); self.buf = self.buf[:i] + self.buf[self.cur:]; self.cur = i
        elif ax == INSERT:
            self.buf, self.cur = self.next
        elif ax == DEL:
            self.buf = self.buf[:self.cur] + self.buf[self.ahead():]
        elif ax == LEFT:
            self.cur = self.back()
        elif ax == RIGHT:
            self.cur = self.ahead()
        self.stale = True
        if not self.lazy or ax == INSERT: self.show(); self.stale = False

    # 攔下 INT 16h，記錄讀鍵與閒置 / catch INT 16h, noting reads and idling
    def on_stub(self, uc, addr, size, u):
        if (addr >> 2) & 0xFF == 0x60:
            self.key(self.r('AX')); self.idle = 0
        elif (addr >> 2) & 0xFF == 0x61:
            self.idle = getattr(self, 'idle', 0) + 1
            if self.stale and self.idle > 1: self.show(); self.stale = False
        else:
            super().on_stub(uc, addr, size, u)


def session(steps, aware, code, tail=b'', display=65001, lazy=False, win=0):
    """steps(pc) 是產生器，每次給一個按鍵 / a generator giving one key at a time"""
    pc = Editor({'C:\\BPMF\\PHRASE.DTB': D.table_path('PHRASE'), 'C:\\BPMF\\ASSOC.DTB': D.table_path('ASSOC'),
                 'C:\\BPMF\\CP950.DTB': os.path.join(ROOT, 'build', 'cp', 'CP950.DTB')})
    pc.display = display
    pc.uc.mem_write(0xB8000, b'\x20\x07' * 2080)
    com = os.path.join(ROOT, 'build', 'dos', 'DOSIME.COM')
    pc.run(pc.load_com(com, 0x2000, env_prog=b'C:\\BPMF\\DOSIME.COM', tail=tail))
    pc.start(aware)
    pc.lazy, pc.win = lazy, win
    g = steps(pc)
    pc.keys = []
    pc.uc.mem_write(0x50100, code)
    end = [False]

    def feed(p):                                    # DOSIME 向 BIOS 要鍵時，前一個鍵已經處理完 / the last key is done
        if end[0]:
            return None
        try:
            v = next(g)
        except StopIteration:
            end[0] = True
            return None
        p.keys.insert(1, v)
        p.keys.insert(2, feed)
        return None
    pc.keys = [feed]
    pc.run(0x5000, limit=2_000_000_000)
    return pc


# 命令列入口 / command line entry
def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--seeds', type=int, default=6)
    a = ap.parse_args()
    fails = 0

    # 印出一項結果並累計失敗數 / print one result and count failures
    def check(name, ok, info=''):
        nonlocal fails
        fails += not ok
        print(f'{"ok  " if ok else "FAIL"} {name} {info}')

    # 隨機操作並和正確結果比對 / random editing against the reference
    def rnd(seed, aware, err):
        def steps(pc):
            r = random.Random(seed)
            text, cur, last = [], 0, None
            for n in range(400):
                if last is not None and (pc.buf != ''.join(text).encode() or pc.cur != len(''.join(text[:cur]).encode())):
                    err.append(f'step {n} {last}: {pc.buf.decode("utf-8", "replace")!r} at {pc.cur}, want {"".join(text)!r} at {cur}')
                    return
                while len(text) < 60 and r.random() < .45:
                    c = r.choice(CHARS)
                    if r.random() < .3 and text: c = text[max(cur - 1, 0)]      # 常有重複的字 / often doubled
                    text.insert(cur, c); cur += 1
                pc.next = ''.join(text).encode(), len(''.join(text[:cur]).encode())
                yield (INSERT, 0)                   # 插入也是一個按鍵 / inserting takes a key too
                last = op = r.choice((BS, DEL, LEFT, LEFT, RIGHT))
                if op == BS and pc.win and not aware and pc.cur - pc.left < 4: last = op = RIGHT     # 左緣外看不到 / see the README
                if op == BS and cur: cur -= 1; del text[cur]
                elif op == DEL and cur < len(text): del text[cur]
                elif op == LEFT and cur: cur -= 1
                elif op == RIGHT and cur < len(text): cur += 1
                yield (op | (0xE0 if op != BS and r.random() < .5 else 0), 0)
            err.append('')
        return steps

    for aware in (False, True):
        for name, code, lazy, win in (('read', READ, 0, 0), ('peek', PEEK, 0, 0), ('peek, redraws when idle', PEEK, 1, 0),
                                      ('scrolls sideways', READ, 0, 23), ('scrolls sideways, peek', PEEK, 0, 23)):
            bad = []
            for s in range(a.seeds):
                err = []
                session(rnd(s, aware, err), aware, code, lazy=lazy, win=win)
                if err != ['']: bad.append(f'seed {s}: {err}')
            check(f'{"UTF-8 editor" if aware else "byte editor"}, {name}: {a.seeds} x 400 random keys', not bad, '; '.join(bad[:2]))

    # 只按一個鍵 / press a single key
    def one(text, cur, key, sh=0, **kw):
        def steps(pc):
            pc.buf, pc.cur = text, cur; pc.show()
            yield (key, sh)
        pc = session(steps, False, READ, **kw)
        return pc.buf, pc.cur, pc.got
    def menu(shape):                                # 選單程式：游標隱藏、停在中文旁 / a menu, cursor hidden beside text
        def steps(pc):
            pc.buf, pc.cur = z, 0; pc.show()
            pc.uc.mem_write(0x460, struct.pack('<H', shape))
            yield (RIGHT, 0)
        return session(steps, False, READ).got
    z = '台灣'.encode()
    check('Shift+Backspace deletes one byte', one(z, 6, BS, 1) == (z[:5], 5, 1))
    check('/E0 turns it off', one(z, 6, BS, tail=b' /E0') == (z[:5], 5, 1))
    check('Big5 display: keys unchanged', one(z, 6, BS, display=950) == (z[:5], 5, 1))
    check('inside a character: one byte', one(z, 5, BS) == (z[:4] + z[5:], 4, 1))
    check('broken UTF-8: one byte', one(z[:5], 5, BS) == (z[:4], 4, 1))
    def block(key, code, sh=0):                     # 「中台灣灣」選取「灣」後刪除，游標在區塊開頭 / block delete, cursor at its start
        def steps(pc):
            pc.buf, pc.cur, pc.mark = '中台灣灣'.encode(), 6, (6, 9); pc.show()
            yield (key, sh)
        return session(steps, False, code).buf.decode('utf-8', 'replace')
    for n, code in (('read', READ), ('peek', PEEK)):
        got = block(BS, code), block(DEL, code), block(DEL, code, 1)
        check(f'deleting a block leaves its neighbours alone, {n}', got == ('中台灣',) * 3, got)
    check('hidden cursor (menus): one key', (menu(0x2000), menu(0x0607)) == (1, 3), (menu(0x2000), menu(0x0607)))
    print('all ok' if not fails else f'{fails} failed')
    sys.exit(1 if fails else 0)


main()
