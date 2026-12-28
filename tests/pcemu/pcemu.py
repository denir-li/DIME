#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""pcemu.py - 用 Unicorn 模擬的最小實模式 PC，測試 DOS 前端 / a minimal real-mode PC for the DOS frontend

模擬的部分：中斷向量、INT 10h（含 DOSIME 查詢顯示層的 AX=B5D0h）、INT 16h 鍵盤、INT 21h
（印字、檔案、向量、常駐、結束）、INT 2Fh 的 XMS、CRTC 暫存器。
Emulates just enough: interrupt vectors, INT 10h (with the AX=B5D0h display-layer query), INT 16h,
INT 21h (print, files, vectors, TSR, exit), XMS through INT 2Fh and the CRTC registers.
需要 / needs: pip install unicorn
"""
import struct, sys
from unicorn import *
from unicorn.x86_const import *

R = {n: getattr(sys.modules['unicorn.x86_const'], 'UC_X86_REG_' + n) for n in
     'AX BX CX DX SI DI BP SP CS DS ES SS FS GS IP EFLAGS'.split()}
STUBSEG, XMSSEG = 0xF000, 0xF100


# 16 位元 PC 的最小模擬：CPU 用 Unicorn，BIOS 和 DOS 用 Python / a minimal 16-bit PC: Unicorn for the CPU, Python for BIOS and DOS
class PC:
    def __init__(self, files):
        self.uc = uc = Uc(UC_ARCH_X86, UC_MODE_16)
        uc.mem_map(0, 0x110000)
        self.files = files            # DOS 路徑（大寫）-> 主機路徑 / DOS path (upper) -> host path
        self.handles = {}
        self.out = []
        self.xms = {}
        self.nexth = 1
        self.mode = 3
        self.crtc = {0x09: 0x4F, 0x12: 0x8F}    # 80x25 文字模式：字高 16 線，共 400 線 / 80x25 text: 16 scan lines, 400 lines
        self.crtcidx = 0
        self.win = 0                           # INT 2Fh AX=1600h 回報的 Windows 主版本，0 = 沒有 / Windows major version, 0 = none
        self.display = None                    # 模擬的顯示層字碼頁，None = 沒有 / code page of the emulated display layer, None = none
        self.stopped = None
        self.keys = []
        # IVT -> F000:n*4 (iret)
        for n in range(256):
            uc.mem_write(n * 4, struct.pack('<HH', n * 4, STUBSEG))
            uc.mem_write(STUBSEG * 16 + n * 4, b'\xcf')
        uc.mem_write(XMSSEG * 16, b'\xcb')                     # retf
        # BIOS 資料區 / BIOS data area
        bda = 0x400
        uc.mem_write(bda + 0x49, b'\x03')
        uc.mem_write(bda + 0x4A, struct.pack('<H', 80))
        uc.mem_write(bda + 0x84, b'\x18')
        uc.mem_write(bda + 0x60, struct.pack('<H', 0x0D0E))
        uc.hook_add(UC_HOOK_CODE, self.on_stub, begin=STUBSEG * 16, end=STUBSEG * 16 + 0x3FF)
        uc.hook_add(UC_HOOK_CODE, self.on_xms, begin=XMSSEG * 16, end=XMSSEG * 16)
        uc.hook_add(UC_HOOK_INSN, self.on_out, None, 1, 0, UC_X86_INS_OUT)
        uc.hook_add(UC_HOOK_INSN, self.on_in, None, 1, 0, UC_X86_INS_IN)
        uc.hook_add(UC_HOOK_INTR, self.on_intr)

    # INT n：自己依中斷向量表跳轉 / INT n: jump through the vector table ourselves
    def on_intr(self, uc, intno, _):
        # Unicorn 不會依中斷向量表處理真實模式的 INT，這裡自己做 / Unicorn does not dispatch real-mode INT through the IVT: do it here.
        ip, cs, fl = self.r('IP'), self.r('CS'), self.r('EFLAGS') & 0xFFFF
        sp, ss = self.r('SP'), self.r('SS')
        sp = (sp - 6) & 0xFFFF
        uc.mem_write(self.lin(ss, sp), struct.pack('<HHH', ip, cs, fl))
        self.w('SP', sp)
        self.w('EFLAGS', fl & ~0x0300)
        off, seg = struct.unpack('<HH', self.rd(intno * 4, 4))
        self.w('CS', seg)
        self.w('IP', off)

    # ---------------- helpers
    def r(self, n): return self.uc.reg_read(R[n])
    # 暫存器、位址、記憶體的小工具 / helpers for registers, addresses and memory
    def w(self, n, v): self.uc.reg_write(R[n], v)
    def lin(self, seg, off): return (seg << 4) + off
    def rd(self, a, n): return bytes(self.uc.mem_read(a, n))
    # 設定返回後的進位旗標 / set the carry flag seen after return
    def setcf(self, cf):
        sp = self.r('SP'); ss = self.r('SS')
        a = self.lin(ss, sp + 4)
        fl = struct.unpack('<H', self.rd(a, 2))[0]
        fl = (fl | 1) if cf else (fl & ~1)
        self.uc.mem_write(a, struct.pack('<H', fl))

    # ---------------- CRTC
    def on_out(self, uc, port, size, value, _):
        if port == 0x3D4:
            self.crtcidx = value & 0xFF
            if size == 2:
                self.crtc[self.crtcidx] = (value >> 8) & 0xFF
        elif port == 0x3D5:
            self.crtc[self.crtcidx] = value & 0xFF

    # I/O 埠：只有 CRTC / I/O ports: only the CRTC
    def on_in(self, uc, port, size, _):
        return {0x3D5: self.crtc.get(self.crtcidx, 0), 0x3D4: self.crtcidx}.get(port, 0)

    # ---------------- XMS
    def on_xms(self, uc, addr, size, _):
        ah = self.r('AX') >> 8
        if ah == 0x09:
            h = self.nexth; self.nexth += 1
            self.xms[h] = bytearray(self.r('DX') * 1024)
            self.w('AX', 1); self.w('DX', h)
        elif ah == 0x0A:
            self.xms.pop(self.r('DX'), None); self.w('AX', 1)
        elif ah == 0x0B:
            s = self.lin(self.r('DS'), self.r('SI'))
            ln, sh, so, dh, do = struct.unpack('<IHIHI', self.rd(s, 16))
            # XMS 搬移的位址：handle 或 seg:off / an XMS move address: a handle or seg:off
            def addr_of(h, o):
                return ('x', h, o) if h else ('m', None, self.lin(o >> 16, o & 0xFFFF))
            k, h, o = addr_of(sh, so)
            data = bytes(self.xms[h][o:o + ln]) if k == 'x' else self.rd(o, ln)
            k, h, o = addr_of(dh, do)
            if k == 'x':
                self.xms[h][o:o + ln] = data
            else:
                self.uc.mem_write(o, data)
            self.w('AX', 1)
        else:
            self.w('AX', 0)

    # ---------------- 中斷服務 / interrupt stubs
    def on_stub(self, uc, addr, size, _):
        n = (addr - STUBSEG * 16) // 4
        ax = self.r('AX'); ah, al = ax >> 8, ax & 0xFF
        if n == 0x10:
            if ah == 0x00:
                self.mode = al & 0x7F
                uc.mem_write(0x449, bytes([self.mode]))
                if self.mode in (2, 3):                    # 和真的 BIOS 一樣重設 CRTC 與畫面 / real BIOS: CRTC + screen reset
                    self.crtc[0x09], self.crtc[0x12] = 0x4F, 0x8F
                    uc.mem_write(0xB8000, b'\x20\x07' * 16384)
            elif ax == 0x1A00:
                self.w('AX', 0x1A); self.w('BX', 0x08)
            elif ax == 0xB5D0 and self.display:            # 顯示層：26 列，文字頁在 B800 / display layer
                self.w('AX', 0xD0B5); self.w('BX', 0x0210); self.w('CX', 26)
                self.w('DX', self.display); self.w('ES', 0xB800)
        elif n == 0x16:
            self.int16(ah)
        elif n == 0x2F:
            if ax == 0x1600 and self.win:
                self.w('AX', self.win)
            elif ax == 0x4300:
                self.w('AX', 0x4380)
            elif ax == 0x4310:
                self.w('ES', XMSSEG); self.w('BX', 0)
        elif n == 0x21:
            self.dos(ah, al)

    # ---------------- 鍵盤 / keyboard: self.keys = [(ax, shiftflags) or callable(pc)]
    def nextkey(self, pop):
        while self.keys and self.keys[0] == 'PAUSE':      # 偷看時當一次沒有鍵 / peek sees "no key" once
            self.keys.pop(0)
            if not pop:
                return None
        while self.keys and callable(self.keys[0]):
            v = self.keys[0](self)
            if v is None:
                self.keys.pop(0)
            else:
                self.keys[0] = v
        if not self.keys:
            # F10 = 測試結束；選字清單開著時輸入法會吃掉它，送幾次還沒結束就停下來
            # F10 ends the test; an open candidate list swallows it, so stop after a few
            self.ends += pop
            if self.ends > 8:
                self.uc.emu_stop()
            return (0x4400, 0)
        return self.keys.pop(0) if pop else self.keys[0]

    # BIOS 鍵盤服務 / BIOS keyboard services
    def int16(self, ah):
        if ah in (0x00, 0x10):
            ax, sh = self.nextkey(True)
            self.uc.mem_write(0x417, bytes([sh]))
            self.w('AX', ax)
        elif ah in (0x01, 0x11):
            kv = self.nextkey(False)
            sp, ss = self.r('SP'), self.r('SS')
            a = self.lin(ss, sp + 4)
            fl = struct.unpack('<H', self.rd(a, 2))[0]
            if kv is None:
                fl |= 0x40
            else:
                self.w('AX', kv[0]); fl &= ~0x40
            self.uc.mem_write(a, struct.pack('<H', fl))
        elif ah == 0x02:
            self.w('AX', self.rd(0x417, 1)[0])

    # 用到的 DOS 功能 / the DOS functions in use
    def dos(self, ah, al):
        uc = self.uc
        if ah == 0x09:
            a = self.lin(self.r('DS'), self.r('DX'))
            s = bytearray()
            while True:
                b = self.rd(a, 1)[0]
                if b == 0x24: break
                s.append(b); a += 1
            self.out.append(s.decode('cp950', 'replace'))
        elif ah == 0x33 and al == 0x06:            # 真正的 DOS 版本 / true DOS version
            self.w('BX', 0x3205 if getattr(self, 'ntvdm', False) else 0x1606)
            self.w('AX', 0x3300)
        elif ah == 0x35:
            off, seg = struct.unpack('<HH', self.rd(al * 4, 4))
            self.w('ES', seg); self.w('BX', off)
        elif ah == 0x25:
            uc.mem_write(al * 4, struct.pack('<HH', self.r('DX'), self.r('DS')))
        elif ah == 0x3D:
            a = self.lin(self.r('DS'), self.r('DX'))
            name = bytes(self.uc.mem_read(a, 128)).split(b'\0')[0].decode().upper()
            if name in self.files:
                h = 5 + len(self.handles)
                src = self.files[name]             # 路徑或內容 / a host path or the contents
                self.handles[h] = [src if isinstance(src, bytes) else open(src, 'rb').read(), 0]
                self.w('AX', h); self.setcf(0)
            else:
                self.out.append('[open failed: %s]' % name)
                self.w('AX', 2); self.setcf(1)
        elif ah == 0x3C:
            a = self.lin(self.r('DS'), self.r('DX'))
            name = bytes(self.uc.mem_read(a, 128)).split(b'\0')[0].decode().upper()
            h = 5 + len(self.handles)
            self.handles[h] = [bytearray(), 0, name]
            self.w('AX', h); self.setcf(0)
        elif ah == 0x40:
            f = self.handles[self.r('BX')]
            d = self.rd(self.lin(self.r('DS'), self.r('DX')), self.r('CX'))
            f[0] += d; self.w('AX', len(d)); self.setcf(0)
        elif ah == 0x3E and len(self.handles.get(self.r('BX'), [])) == 3:
            f = self.handles[self.r('BX')]
            self.files[f[2]] = bytes(f[0])
            self.written = getattr(self, 'written', {}); self.written[f[2]] = bytes(f[0])
            self.setcf(0)
        elif ah == 0x3F:
            f = self.handles[self.r('BX')]
            n = self.r('CX'); d = f[0][f[1]:f[1] + n]; f[1] += len(d)
            uc.mem_write(self.lin(self.r('DS'), self.r('DX')), d)
            self.w('AX', len(d)); self.setcf(0)
        elif ah == 0x42:
            f = self.handles[self.r('BX')]
            f[1] = (self.r('CX') << 16) | self.r('DX'); self.setcf(0)
        elif ah in (0x3E, 0x49):
            self.setcf(0)
        elif ah in (0x31, 0x4C):
            self.stopped = (ah, al, self.r('DX'))
            uc.emu_stop()

    # ---------------- run
    def load_com(self, path, seg, env_prog=b'C:\\TEST.COM', tail=b''):
        uc = self.uc
        base = seg * 16
        uc.mem_write(base + 0x100, open(path, 'rb').read())
        envseg = seg - 0x20
        env = b'PATH=C:\\\0\0' + struct.pack('<H', 1) + env_prog + b'\0'
        uc.mem_write(envseg * 16, env)
        uc.mem_write(base + 0x2C, struct.pack('<H', envseg))
        uc.mem_write(base + 0x80, bytes([len(tail)]) + tail + b'\r')
        return seg

    # 從 seg:ip 執行到程式結束 / run from seg:ip until the program ends
    def run(self, seg, ip=0x100, limit=50_000_000):
        for n in ('CS', 'DS', 'ES', 'SS'):
            self.w(n, seg)
        self.w('SP', 0xFFFE)
        self.uc.mem_write(seg * 16 + 0xFFFE, b'\0\0')
        self.stopped, self.ends = None, 0
        self.uc.emu_start(seg * 16 + ip, 0xFFFFFFFF, count=limit)
        return self.stopped
