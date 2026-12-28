<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Emulator test environment for EPOC machines (MAME)

**English** | [正體中文](README.zh-TW.md)

Some files mentioned below (`fep-revo-*.png`, `dimepop-revo-*.png`, `s5idle.txt`) are not included.

Real EPOC ROMs run in MAME, with Lua scripts pressing keys and taking screenshots; the goal is to test the EPOC frontend automatically, as is done for UEFI (QEMU) and U-Boot (sandbox).

## Building MAME

Ubuntu's MAME 0.264 knows only the 10 MB 5mx ROM and has no OsariS driver, so use newer source and build only the Psion drivers (about 25 minutes on two cores):

```
git clone --depth 1 https://github.com/mamedev/mame.git && cd mame
make -j2 SUBTARGET=psion SOURCES=src/mame/psion/psion5mx.cpp,src/mame/psion/osaris.cpp \
     NOWERROR=1 TOOLS=0 NO_USE_MIDI=1 NO_USE_PORTAUDIO=1 NO_USE_PULSEAUDIO=1 USE_QTDEBUG=0 SYMBOLS=0
```

This produces the `psion` executable (version 0.289 in these tests).

**Versions**: the patches were made against the MAME development tree (after 0.289); on 2026-12-23 all four were confirmed to apply directly to `master`. The 0.289 release does not yet have `psion5.cpp`, `osaris.cpp`, `clps7110` or `clps6700`, only `psion5mx.cpp` (5mx, MC218, Revo, 618C), so they fail to apply to it.

## ROMs

The ROMs are firmware copyrighted by Psion and Oregon Scientific and are not in the repository; dump them from your own machines. File names and CRCs must match MAME's definitions:

| Machine | MAME name | File | CRC |
|---|---|---|---|
| Psion Series 5mx (ER5) | `psion5mx -bios 255` | `roms/psion5mx/s5mx_uk16_v255.rom` (16 MB) | `c3a7486c` |
| Oregon Scientific OsariS (ER4) | `osaris` | `roms/osaris/osaris_uk_v209.rom` (8 MB) | `2ea9ff1e` |
| Psion Revo (ER5) | `revo` | `roms/revo/revo_ukus8_v390.rom` (8 MB) | `846c8176` |
| Ericsson MC218 (ER5) | `mc218 -bios 259` | `roms/mc218/mc218_uk12_v259.rom` (12 MB) | `92f353b5` |
| Psion 618C (ER5, Traditional Chinese, built-in UniFEP) | `psion618c` | `roms/psion618c/psion618c_v14.rom` (16 MB) | `4691779d` |
| Psion Series 5 (ER3) | `psion5` | `roms/psion5/s5_uk_v145.rom` (6 MB) | `1d386469` |

## Running

```
DIME_MAME_SCRIPT=script.txt SDL_VIDEODRIVER=dummy ./psion osaris -rompath roms \
    -video none -sound none -nothrottle -skip_gameinfo \
    -autoboot_script tests/epoc/mamerun.lua -snapshot_directory snap [-hard cf.chd]
```

- **`mamerun.lua`**: follows a command file. Commands include `wait N` (frames), `type text`, special keys such as `key {ENTER}`, `snap` (screenshot) and `quit`.
- **`mkcf.sh`**: turns a directory into a CF card image (MBR plus FAT16, CHD format).

Both machines boot to the system screen at about 3 to 8 times real speed; keys and screenshots work.

## CF card: working on the OsariS (MAME patch)

MAME's OsariS driver had CompactFlash on its TODO list. `mame-osaris-cf.patch` (6 files, about 100 lines) adds it. Run `git apply` in the MAME directory before building. It does the following:

1. **The card's CIS** (`cf-cis.bin`, written into the CHD metadata by `mkcf.sh`): MAME's built-in CIS declares four configurations but no `CFTABLE_ENTRY` at all, and EPOC rejects the card after reading it. With the memory-mapped and contiguous I/O configurations provided instead, EPOC selects configuration 1 (I/O mode).
2. **CL-PS6700 I/O space** (from 0x44000000): it was not mapped. EPOC accesses the ATA registers at the standard PCMCIA byte addresses, while the card emulation puts each register in a 16-bit word, so the addresses are converted here.
3. **Card interrupt**: the PC card interface had no IREQ line, so the card's IREQ, its forwarding through the slot, and the controller's status and mask were added. A mask bit of 1 means enabled, as seen from EPOC writing 0400h. The status is level triggered: while IREQ remains, it is set again after being cleared, otherwise a multi-sector read stops at the 25th sector.
4. **Controller output wired to nEXTFIQ**: from the values EPOC writes to INTMR1, it enables only EXTFIQ, MCINT and a few other interrupts and never EINT1–3. The EINT2 guessed in the original comment is wrong.

**Result**: at boot EPOC does IDENTIFY, reads the MBR, the boot sector, the FAT and the root directory in turn, and then **D: "DIME"** appears. Verified:
- choosing D: with the disk icon at the lower left of the Documents column (tapped with the stylus) shows the `Dime` folder and `DIMESET.EXE` on the card;
- running on ER4 the `DIMESET.EXE` built with the ER5 SDK shows "dime installed", so ER5 programs that use only basic APIs run on ER4;
- `DIME.FEP` does not start on ER4, consistent with the "Release 005" restriction in the SDK headers.

**`mamerun.lua` commands**: `wait`, `type`, `key`, `chord Ctrl+Space` (hold several keys at once), `tap X Y` (tap screen coordinates with the stylus), `snap`, `quit`.

## CF card: 5mx, MC218 and Series 5 (ETNA, 2026-12-22)

`mame-etna-cf.patch` (applied last, in the order `mame-osaris-cf`, `mame-5mx-serial`, `mame-osaris-serial`, `mame-etna-cf`) implements ETNA's PC card controller. It is used as on the OsariS: `-hard cf.chd`, with the card made by `mkcf.sh`.

- **Why EPOC did not touch the card at all before**: MAME's ETNA did not keep the value of the timing register (0Dh). EPOC uses the slot only when what it writes can be read back.
- **Registers**: see the comments in `etna.cpp` in the patch. The interrupt goes to EINT1.
- **Addresses**: four 64 MB windows from 0x40000000: attribute memory, common memory, 8-bit I/O, 16-bit I/O.
- **The Series 5 differs**: on a 32-bit access to PC card space the ARM7100 produces only one 16-bit card cycle, with A1 supplied by A25. Splitting it into two reads as for a 32-bit access reads the wrong registers and the card is not recognized.

**Verified**: D: "DIME" appears on both the 5mx (ER5) and the Series 5 (ER3); a Word file created and saved on D: comes out of the image with the correct contents and `fsck.fat` reports no errors; on the 5mx, DIMEPOP runs directly from D: with its tables (including the 2.1 MB PHRASE.DTB) in D:\System\Fep\, typing 「台灣」 with associated phrases (`dimepop-5mx-cf.png`). Booting is normal with no card, or with a slot but no image.
**MC218 (V1.05(259), 2026-12-23)**: D: is recognized with no further change; a saved file is still there after a reboot, the image contents are correct and `fsck.fat` reports no errors; DIMEPOP run from D: types 「台灣」 (`dimepop-mc218-cf.png`).
**Not tested**: inserting or removing the card while running, cards in memory-mapped mode.

## Serial port and plptools: files can be sent to the 5mx (ER5)

`mame-5mx-serial.patch` adds the Windermere UART (shared by the Revo and MC218); together with `plpbridge` and plptools' `ncpd` and `plpftp`, files can be transferred to C: of the emulated 5mx.

**MAME patch** (`mame-5mx-serial.patch`, applied to `src/mame/psion/` of MAME 0.289):
- UART data path: byte level, 16-byte receive FIFO;
- the receive interrupt is raised only when the FIFO is half full (8 bytes) or on receive timeout (no data for about 4 character times), as on a real UART. With an interrupt per byte, EPOC cannot keep up;
- modem control lines: CTS, DSR and DCD come from a line-state file (environment variable `WIND_SERIAL_LINES`), with a modem status interrupt on change;
- every Windermere machine has `-bitb` (bitbanger). The receive speed is set by `WIND_SERIAL_CPS` (default 11520 characters per second); nothing is read while the FIFO is full;
- RTS and DTR on port C are written to the log, but EPOC does not use hardware flow control on this connection;
- includes an experimental `WIND_PORTD` hook (left over from the CF investigation) that does not affect the serial port.

**`plpbridge.c`** (instead of socat, connects the pty of ncpd to MAME's TCP):
1. Sends data to the emulated machine at the actual baud rate. The pty is in packet mode (TIOCPKT): when ncpd calls `tcflush()`, data not yet sent is discarded, as with a real serial port. With socat, stale connection requests pile up in TCP and the handshake never matches.
2. Writes DTR=0 to the line-state file when ncpd closes the serial port (HUPCL) and DTR=1 when it opens it; DTR is held for at least 0.5 s.
3. Queues packets going to the Psion, with ACKs inserted ahead of data.
4. **The bridge takes care of retransmitting data packets**: it keeps every data packet ncpd sends, sends one at a time, sends the next after acknowledgement, and resends after 2 seconds without progress. ncpd's own retransmissions are not forwarded (it uses time stamps and mistakes unacknowledged packets for acknowledged ones, after which both sides wait for ever). For the reason see "Large files: receive only".
5. Works around a problem in ncpd 1.0.13: EPOC's ACKs are cumulative, but ncpd uses time stamps to decide which packets have been acknowledged, so a retransmitted packet stays in the queue for ever and the link deadlocks. The bridge therefore expands a Psion ACK N into an ACK for every sequence number since the last one, and drops duplicate ACKs.

**`ptylines.c`**: loaded into ncpd with LD_PRELOAD so that the pty reports DSR, CTS and DCD (ncpd has no option to turn off the handshake check).

```sh
cc -O2 -o $EMU/plpbridge tests/epoc/plpbridge.c -lutil
cc -shared -fPIC -o $EMU/ptylines.so tests/epoc/ptylines.c -ldl
cp tests/epoc/{plpup,plpdown,plpwait,plpput}.sh tests/epoc/{relink,cable57600}.txt $EMU/
cd $EMU && MAME=/path/to/psion DIME=/path/to/core ./plpup.sh   # boot, Ctrl+L, set Cable, 57600
./plpwait.sh 240 && ./plpput.sh /path/to/files DIMEPOP.EXE CP950.DTB ...   # on failure, turns Remote link off and on, then retries
./plpdown.sh
```

While running, `mamerun.lua` reads `/tmp/mame_cmd` (the path can be changed with `DIME_MAME_CMD`) and runs the commands in it ahead of the script, for example `snap`, or "turn Remote link off and on" from `relink.txt`. Use `chord` for keyboard operations (held for several frames); keys sent with `key` or `type` are sometimes lost on the 5mx.

**Using save states to avoid long connections** (`plpckpt.sh`): files are sent one at a time, and after each one MAME is told to save its state (`save ckN`). When a transfer fails, MAME is restarted from the previous state (loaded by the script with `load`, not with `-state`: with `-state` the Lua script does not run), Remote link is turned off and on, and the file is sent again. Save one state after all files are sent; later tests load it directly with nothing to transfer.

**Results on ER5 (emulated 5mx, 2026-12-17)**:
- **DIMEPOP**: start it by selecting C:\DIMEPOP.EXE in System and pressing Enter. Ctrl+Space shows 【正倉頡】; pressing a shows the radical 「日」 and Space lists 「1日 2曰」; closing the input window sends 「日」 to the input field of the rename dialog.
- **DIME.FEP**: with DIME.FEP and the tables in C:\System\Fep\ (tables copied on the machine with `cp` of `plpftp`), running DIMESET.EXE shows "dime installed". Word opened afterwards has the DIME status bar at the bottom; a, Space, 1 sends 「日」 into the document.
- The English ROM has no Chinese font, so Word shows 「¤é」, that is Big5 A4 E9 (日), the same as on the OsariS (ER4). The input method's own bar uses the DIMEGLY font and shows Chinese correctly.

Settings used for the tests: `DIME.CFG` with `/N` and `CANGJIE.DTB`, 9×9 DIMEGLY as the font. 5mx touch: `DIME_TOUCH=50,3990,280,3940,695,305`; for example `tap 94 280` is the Word button.

**Sending large files in pieces** (`frontends/epoc/DimeJoin.cpp` → DIMEJOIN.EXE, 2.5 KB): on the computer, cut the file into 128 KB pieces with `split -b 131072 -d -a 3 PHRASE.DTB PHRASE.DTB.`, send them with DIMEJOIN.EXE to the same directory (`DEST='System\Fep' ./plpckpt.sh …`), then run DIMEJOIN.EXE on the machine. It joins `NAME.000`, `NAME.001`, … in order into NAME and deletes the pieces.

`plpckpt.sh` has a watchdog: if the ncpd log shows no new ACK for 60 seconds, it kills plpftp and starts again from the previous state; after 8 failed attempts on the same file it stops rather than skipping it (with one piece missing, the joined file is wrong).

**What was still open**:
- long transfers used to stall because of the packet-loss deadlock of point 4 above, now solved by retransmission in the bridge. Tools used to find the cause: a ring buffer of MAME UART2 events (creating `/tmp/wind_dump` writes the latest 8192 events to the log) and the bridge's timing log with `PLPBRIDGE_STATS=1`; a file of all zeros stalled too, proving it had nothing to do with the data;
- **the Bopomofo phrase table works on ER5 (2026-12-17)**: PHRASE.DTB split into 60 pieces (the first two 128 KB, the rest 32 KB), plus the split ASSOC.DTB, DIMEGLY.BIN, DIME.FEP and so on, all sent in one session (reconnecting only once); DIMEJOIN showed "joined 3" and all three files had the original sizes. After DIMESET, Word shows 【注音】 at the bottom; 5 j 4 composes 「助」, Enter sends it (Word shows §U, that is Big5 A7 55), followed by the 【聯想】 candidates 理、學貸款、益、教、學金、學、人、動詞、選、力;
- (solved, see "Large files: receive only" below) a single 2.1 MB file could not be sent at the time: twice, at 350–450 KB, the Psion went on receiving but sent nothing more (the UART log had only reads, no writes). A 512 KB file worked and so did pieces, so use DIMEJOIN for large files;
- use 115200 (the default) for ncpd's `-b`: the smaller the value, the shorter ncpd's retransmission timeout, and it mistakes a Psion busy writing for a disconnection. Lost packets are resent by the bridge instead;
- recovery in `plpckpt.sh` has three levels: resend if the link is still up; otherwise turn Remote link off and on; only then restart MAME from a save state;
- **Revo (ER5)**:
  - the Revo in MAME used to boot into BIST (built-in self test) every time. The cause was that my UART patch made CTS/DSR/DCD asserted from power-on, so the Revo took it for a factory test jig. The default is now "not connected", connected only when the line-state file says `1`, and the Revo boots into EPOC normally;
  - the Remote link dialog is the same as on the 5mx. Arrow keys tend to skip a step on the Revo, so select by letter (`c` = Cable, `o` = Off, `5` = 57600); see `revo-cable57600.txt` and `relink-letters.txt`;
  - handshake: the Revo sends the connection confirmation first, by which time ncpd's own connection request has often timed out, so ncpd treats it as a new request, sends no ACK, and both sides start over for ever. The bridge now answers ACK 0 on ncpd's behalf when it receives the Psion's confirmation (sequence > 3), and the Revo connects;
  - the substitute handshake ACK is delayed by 300 ms and omitted if ncpd answers itself, to avoid a half-open state;
  - after about 150 KB or more per session, the Revo receives without replying (like the 5mx with a single large file). MAME saves the Revo's RAM to NVRAM on normal exit, so the files can be sent over several sessions (end with `quit` of mamerun; do not kill it);
  - **DIMEPOP works on the Revo (2026-12-17)**: DIMEGLY sent in pieces and joined with DIMEJOIN, then DIMEPOP started; Ctrl+Space, a, Space shows 「1日 2曰」, and closing the input window sends 「日」 to the rename dialog (¤é, Big5 A4 E9);
- **BIST option**: the MAME machine configuration has a new "Serial port at power-on" setting. With "Factory test jig (BIST)", CTS/DSR/DCD are asserted at power-on and the Revo enters BIST (the screen shows BIST V1.03F (PV1.09F)); the default "No cable" boots normally. The 5mx does not look at this and boots normally with either. In the configuration file: `<port tag=":CONFIG" type="CONFIG" mask="1" defvalue="0" value="1" />`;
- the OsariS UART was not yet connected (it is also a CL-PS7111; the chip part is done and only a bitbanger in osaris.cpp was missing).

## Series 5 (ER3): the UART of the CL-PS7111 (2026-12-17)
MAME patch (included in `mame-5mx-serial.patch`):
- `clps7110.cpp/.h`: UART1/UART2 each have a 16-byte receive FIFO, reading `UARTDR` takes from the FIFO, writing goes through the `uart_tx<N>()` callback; URXFE1 (bit 22) of `SYSFLG1` and URXFE2 of `SYSFLG2`; `URXINT` is raised when the FIFO is half full, on idle timeout, or when there is data with the FIFO disabled; `UTXINT` is always set while the UART is enabled; `UMSINT` is set when a line changes and cleared by writing `UMSEOI`. All state goes into save states;
- `psion5.cpp`: adds a bitbanger, paced by `WIND_SERIAL_CPS` and reading the line-state file as on the 5mx;
- **polarity**: bit 8 (CTS) and bit 10 (DCD) of `SYSFLG1` are active low, bit 9 (DSR) is active high. At first all three were treated as active high, and after sending its first connection request the Psion only received. After the fix, `MACHINE=psion5 BIOS=145 ./plpup.sh` connects: plpftp shows "Connected to a Series 5 at 115200 baud". The OsariS uses the same chip and still boots normally after the change.

**Results on ER3 (emulated Series 5, English 1.45)**:
- transfers: DIME.CFG, DIMEPOP.EXE, CP950.DTB, CANGJIE.DTB (157 KB) and the 7 pieces of DIMEGLY all arrived; as on the 5mx, a single file of 190 KB or more stalls near the end ("receive only"), so send it in pieces;
- **DIMEPOP**: started with `run C:\DIMEPOP.EXE` of `plpftp`; Ctrl+Space shows 【正體倉頡】, a shows 「日」, Space shows 「【選字】1日 2曰」, 1 sends it to Sheet's input line, which shows 「¤é」 (Big5 A4 E9; the English ROM has no Chinese font, as on ER4/ER5). DIMEPOP built with the ER5 SDK runs directly on ER3;
- **DIMEJOIN**: the original version got KERN-EXEC 3 as soon as it ran on ER3 (near `AppendNumFixedWidth`); after changing it to build ".NNN" itself, joining works on ER3 (2 pieces joined into 10 bytes, pieces deleted);
- **Series 5 touch calibration (measured)**: `DIME_TOUCH=100,3990,245,4087,695,305`. Method: in Sketch, tap a row of points along straight lines using raw values (with `DIME_TOUCH=0,4095,0,4095,4096,4096` the coordinates of `tap` are the raw values), find the pixel position of each point in a screenshot and fit a line: X 5.608 per pixel, raw 98–3990; Y 12.65 per pixel, raw 241–4087. The X range matches MAME's original 100–3990 exactly; the Y range of 241–4087 corresponds to the 305-pixel screenshot including the panel artwork and is only for coordinate conversion in `mamerun.lua`. **Correction (2026-12-24)**: the driver's touch area is only 280 pixels high, corresponding to 234–3777; MAME's original 250–3770 is off by about 1 pixel and was correct all along; changing `psion5.cpp` to 245–4087 was a mistake and has been withdrawn. Check: with the new values, tapping pixels (500,30) and (300,200) in Sketch puts the points at (500.0,30.0) and (300.0,200.0), less than 1 pixel off. The picture is 695x305, the LCD is 640x240 starting at (45,5), and the dots below are the soft buttons (Word at x=95, Sheet 174, Data 255, Agenda 333, Time 415, Calc 494, Sketch 574, y=265).

## Checks of the shared directory and fonts (2026-12-17), and what is unconfirmed
- **`/Gfile`**: on the emulated 5mx, with only `CUBIC.BIN` in `\System\Fep\` (no `DIMEGLY.BIN`) and `/GCUBIC.BIN` in `DIME.CFG`, the bar at the bottom of Word shows 【正體倉頡】 and 【選字】1日 2曰 correctly, so the font file was found through `/G`;
- **DIMEPOP sharing the tables and fonts of `\System\Fep\` (retested and passed, 2026-12-17)**: a clean OsariS, files sent over serial. `\Dime\` has only `DIMEPOP.EXE`; `\System\Fep\` has `CANGJIE.DTB`, `CP950.DTB`, `G7.BIN` (BoutiqueBitmap 7×7) and `DIME.CFG` (with `/GG7.BIN`, `/N`, `CANGJIE.DTB`); no table in the root directory. DIMEPOP started from `\Dime\`: Ctrl+Space shows 【正體倉頡】, a shows 「日」, Space lists 【選字】1日 2曰, 1 sends it; the Chinese on the input line is drawn with the 7×7 font, so tables, code table, settings file and `/G` were all found in the shared directory;
- **clean 5mx (added 2026-12-17)**: same layout as the OsariS (`\Dime\` has only DIMEPOP, DIMESET, DIMEJOIN; `\System\Fep\` has the tables, `G7.BIN`, `DIME.CFG` (`/GG7.BIN`) and `DIME.FEP`); before DIMESET is run, DIMEPOP works in both Word and Sheet: 【正體倉頡】日 → 【選字】1日 2曰, drawn with the 7×7 font. The input line that could not be seen the previous time was indeed because I had broken the state of that old emulated machine (deleting a registered `DIME.FEP` halfway through a test);
- **DIME.FEP and DIMEPOP interfere when both are active**: on the 5mx, after DIMESET registered the FEP, opening Jotter with DIMEPOP already present and pressing Ctrl+Space shows two bars stacked at the bottom with garbled characters (each program draws one at the same place). So choose one on ER5 machines: with DIME.FEP, do not start DIMEPOP (`DIMESET.EXE off` unregisters the FEP); DIMEPOP is for ER3 and ER4, which have no FEP mechanism. Also, on this clean 5mx, opening Word, Sheet or Jotter with `plpftp run` popped up "Information: In use"; the cause was not investigated, and the program closed after Enter, so this time the text was not seen actually entering a document;
- **`/G` on the Revo (added, passed)**: clean `nvram/revo`, `\System\Fep\` with `DIME.FEP`, tables, `G7.BIN` and `DIME.CFG` (`/GG7.BIN`), no `DIMEGLY.BIN`. After DIMESET, in Word: 【正體倉頡】 → a, Space → 【選字】1日 2曰 (7×7) → 1 sends 「¤é」. No "In use" dialog on the Revo;
- **DIMEPOP shared directory and `/G` on the Series 5 (ER3) (added, passed)**: clean `nvram/psion5`, `\Dime\` with only DIMEPOP, `\System\Fep\` with tables, `G7.BIN`, `DIME.CFG` (`/GG7.BIN`). Ctrl+Space shows 【正體倉頡】, a shows 「日」, Space lists 【選字】1日 2曰, 1 sends it. Serial at 57600, each file under 100 KB, sent in one go, only CANGJIE in pieces;
- **the "In use" dialog**: seen only on that clean 5mx, not on the Revo or Series 5. DIMEPOP was running on the 5mx then, which may be related, but this was neither verified nor investigated;
- **after restarting from a saved NVRAM the serial port often will not connect** (seen on OsariS and Revo): the Remote link dialog keeps the settings saved at that time and has to be adjusted by hand, or start clean; this is a limitation of the test procedure, not of the program.
- procedure of the retest (follow it to repeat): `rm -rf nvram/osaris`, send `DIME.CFG`, `DIMEJOIN.EXE`, `DIMEPOP.EXE`, the 3 pieces of `CANGJIE.DTB`, `CP950.DTB` and the font file to the root directory, run DIMEJOIN to rebuild CANGJIE, then use `cp` of `plpftp` to copy the tables, font and settings file to `System/Fep/` and DIMEPOP to `Dime/`, and delete the copies in the root. The OsariS serial port runs at about 400–1000 cps and the whole set takes about 25 minutes; if it stalls, restart ncpd, and do not restart the emulator on a saved NVRAM (it will not connect; use a clean `nvram/osaris`).

## OsariS serial port (addition, 2026-12-17)
The OsariS chip (CL-PS7111) already had a complete UART, so only the machine level was added: a bitbanger and serial polling in `osaris.cpp`, done as for the Series 5 and 5mx (`WIND_SERIAL_CPS`, `WIND_SERIAL_LINES`); the patch is `mame-osaris-serial.patch` (apply `mame-osaris-cf.patch` and `mame-5mx-serial.patch` first).

Verified (emulated OsariS, ROM 209, `MACHINE=osaris BIOS=209 SCRIPT=s5idle.txt BOOTWAIT=75 NCPDBAUD=115200 BAUD=28800 ./plpup.sh`):
- plpftp shows "Connected to a Series 5 at 115200 baud" (the OsariS serial protocol calls itself Series 5), and `devs` lists C: (Internal, 7 MB) and Z: (RomDrive, 8 MB);
- uploading DIME.CFG (81 bytes) and CP950.DTB (82,516 bytes) succeeded, and the downloaded copies are identical under `cmp`;
- not yet done: running DIMEPOP on the OsariS (it has a CF card for files, so that route has always been available; serial is just one more choice).

## Large files: "receive only", cause and solution (2026-12-22)

**Symptom**: the same on the Series 5, OsariS, 5mx, Revo and 618C. When packets are lost and then resent out of order, the Psion gradually stops responding, and in the end keeps receiving data but sends not even ACKs.

Whether it happens depends on how often packets are lost, so lowering the baud rate or sending in pieces, as done earlier, only postponed it.

**Solution** (`plpbridge.c`): the bridge handles retransmission of data packets and does not forward ncpd's own; by default it sends one packet at a time and waits for the acknowledgement before the next (environment variable `PLPBRIDGE_WINDOW`, default 1). This produces no out-of-order packets. With a window larger than 1, after a loss it resends one at a time, in order, until it has caught up.

| Test | Result |
|---|---|
| Series 5, single 1 MB random file, window 4 | Completed, 1.5 KB/s, all 943 losses recovered; copy sent back is identical |
| Series 5, 200 KB, window 1 / 2 | 6.5 / 4.6 KB/s, 0 / 218 losses |
| 5mx, single PHRASE.DTB of 2.1 MB, window 1 | Completed, 4.5 KB/s, no losses; copy sent back is identical |
| 618C, about 3 MB sent continuously in one session | Completed, 6.8 KB/s, 1 retransmission |

So there is no longer any need to split files, use DIMEJOIN or retry from save states (`plpckpt.sh`): just use `plpftp put`. The records above and below that mention splitting date from before the fix. The Revo and OsariS were retested on 2026-12-24 (see "Hsu, large files, candidate selection on the Revo" below).

## After taking in the DTRE patches (2026-12-23)

- **5mx, DIMESET broadcast**: with DIME.FEP and DIMESET on the CF card, after running `D:\Dime\DIMESET.EXE` without rebooting, switching to the Word that was started at boot shows 【注音】 at once, and typing 「台灣」 sends correct Big5.
- **618C (UniFEP, `/U`)**: typing 「台灣」 works in the file name field and in the text; Backspace deletes one character at a time and no more (DtreOn does not exist, so no extra key is sent).
- The parts that need DTREON (sending text through the clipboard, deleting a whole Chinese character at once) were tested on the DTRE side; there is no DTREON here, so they were not retested.

## 0.59: fixes from the DTRE test report (2026-12-24)

The DTRE conversation tested groups A–E with 0.58 (5mx, Revo, 618C, also Series 5 and OsariS). The fixes are below; each was run comparing 0.58 and 0.59:

| Problem | Cause | Result on 5mx / OsariS emulator |
|---|---|---|
| Bottom bar covered by another program | Each program has its own bar at the same level (DTRE supplied a patch) | 5mx: reproduced with 0.58, correct with 0.59 |
| With that patch, no 【注音】 the first time a program comes to the foreground | `NotifyOfGainingForeground` is not called | 5mx: Sheet, Jotter and Agenda show it as soon as they are switched to |
| Composition lost when switching programs | Focus was cleared first, leaving only key events, which drop 8F under `/U` | 5mx: 0.58 loses one byte of 「台」, 0.59 is complete |
| Typing directly into a Sheet cell is incomplete | The first key only opens the input field; the remaining bytes were still sent as keys | 5mx (no DTREON): 0.58 loses one byte, 0.59 is complete |
| ㄤ, ㄦ, ㄥ and 「、」 could not be typed | Shift and Fn were treated as modifiers | 5mx (DIME.FEP), OsariS (DIMEPOP): 「中」「堂」「、」 correct; 「而」「，」 and adding a phrase with Fn+2 also correct on the 5mx |
| Digits on the Revo (Fn+letter) taken as adding a phrase | Same as above | Host test only (`eptest --symbols`) |

To judge whether a byte is missing: 8F has no width in the Western font, so it cannot be seen; press Backspace twice, and if `å` (E5) remains, all three bytes are there.
**Not tested**: results with DTREON running (there is no DTRE font here). On the 618C, DTREON and UniFEP draw over each other; that has to be handled in DTRE.

## 618C: a Traditional Chinese machine with built-in UniFEP (2026-12-22)

`psion618c`, ROM V1.08(14). It boots with a Traditional Chinese interface, and documents are stored and displayed in UTF-8; until DTRE is finished it can serve as the display-layer test environment for EPOC. The remote link defaults to "cable 115200", so no setting is needed: `MACHINE=psion618c BIOS=14 BAUD=115200 ./plpup.sh`, with only `wait` in the command file.

**DIME.FEP with `/U` works**: with DIME.FEP, DIME.CFG (`/U`, `/M`), PHRASE.DTB, ASSOC.DTB and DIMEGLY.BIN in `C:\System\Fep\`, run DIMESET.EXE and open the word processor: 【注音】 at the bottom, 【祐】 at the right end; `w96j0`, Space, Enter shows 「台灣」 directly in Chinese both in the "name" field and in the text, and associated phrases work (`fep-618c-word.png`).
**Not tested**: DIMEPOP `/U`, switching with the 618C's own input methods, the on-screen keyboard area.

- **FEP / DIMEPOP mutual exclusion (2026-12-18, code written, verification incomplete)**: `ConstructL` of DIME.FEP creates the global semaphore `DimeFepActive` (if it exists, `OpenGlobal`, ignoring failure) and closes it on destruction; DIMEPOP tries `OpenGlobal` at startup and when it receives the hot key in the background, and yields if it opens. Builds with the ER5 SDK, and `.data` / `.bss` of DIME.FEP / DIMEPOP / DIMESET / DIMEJOIN are still 0. **No result seen on the emulator yet**: after uploading to a clean 5mx and arranging `\System\Fep\` (remember to join CANGJIE.DTB with DIMEJOIN first; with a table missing the FEP silently fails to load), MAME's touch taps did not respond and programs opened with `plpftp run` popped up "Not found", so a "new" program that would load the FEP could not be opened reliably; programs already open do not load it. To be retried: clean boot, after DIMESET open Word from the System screen with the keyboard, then run DIMEPOP. **Do not delete or overwrite DIME.FEP on a machine where it is registered and then test**: the state gets broken.

- **ETEN 26-key (`/K1`) works on the Revo (2026-12-18)**: clean `nvram/revo`; `\System\Fep\` with `DIME.FEP`, `DIME.CFG` (`/K1`, `/GG7.BIN`), `CP950.DTB`, `G7.BIN` and a small single-character `PHRASE.DTB` (157 KB, keeping the 4 highest-scoring characters per reading, only to shorten the transfer; not the shipped table). After DIMESET, in Word: 【注音】 at the bottom; `g e` puts ㄐㄧ in the composition area and Space gives 「機」; `v u k` gives 「去」. Both went into the document (Word on the Revo uses a Latin font, so they show as the Big5 bytes ¾÷ and ¥h, like the earlier 「日」=¤é). Screenshots: `fep-revo-eten26.png`, `fep-revo-eten26-bar.png`.
- **Hsu (`/K2`) had not yet been verified on the emulator then (tested on the Revo on 2026-12-24)**: after changing DIME.CFG, the Word already open still used the `/K1` read when it was opened (the FEP reads the settings only when loaded), so a new program was needed. But Ctrl+E could not close Word, opening Jotter with `plpftp run` popped up "In use", and opening from the System screen gave the same Word, so no new program was started. The Hsu layout in the core has 53 unit tests and end-to-end tests through `dos_key`; only reading the setting on EPOC (`/K2`) had not been seen to work.
- **"Information: In use" also appeared on the Revo this time** (opening a program with `plpftp run Z:\System\Apps\Jotter\Jotter.app`), so it is not caused by DIMEPOP and looks more like a result of opening programs with `plpftp run`.

- **Right-end mark `/M` works on the Revo (2026-12-18)**: clean `nvram/revo`, `DIME.CFG` with `/K1`, `/GG7.BIN`, `/M`, DIME.FEP rebuilt after `/M` was added. After DIMESET, in Word, `g e`: 【注音】ㄐㄧ at the bottom and a 7×7 「祐」 at the far right of the composition line (G7.BIN has this character, so there is no fallback to 「示右」). Screenshots `fep-revo-mark.png`, `fep-revo-mark-zoom.png`. The lower right corner of the Revo screen is taken by the system's battery icon; the mark is drawn just below it and is not covered. **Not tested**: the 示右 fallback for a missing character (on EPOC), `/M` in DIMEPOP, 5mx / OsariS, whether the mark stays on the first line when the layout wraps.
- **`/M` in DIMEPOP works on the Revo (2026-12-18)**: clean `nvram/revo`, `C:\Dime\` with DIMEPOP.EXE, DIME.CFG (`/K1`, `/GG7.BIN`, `/M`), CP950.DTB, G7.BIN, PHRASE.DTB, no FEP. After `plpftp run C:\Dime\DIMEPOP.EXE`, `ps` does not list it (it is not an application), but Ctrl+Space (`chord Ctrl+Space`; the capitalization must follow MAME's key names) responds: 【注音】ㄐㄧ with a 7×7 「祐」 at the far right. Screenshot `dimepop-revo-mark.png`. The first attempt with `Ctrl+SPACE` (all capitals) did nothing and the letters went straight into the document.
- **Bracketed mark works on the Revo (2026-12-18)**: DIMEPOP, `/K1`, `/M`, `g e`: 【注音】ㄐㄧ on the left, 【祐】 (full-width brackets, 7×7) on the right. Screenshot `dimepop-revo-brackets.png`. `/M2` (half-width [祐]) and the FEP version were not looked at again on the emulator; only host and DOS tests.

## Hsu, large files, candidate selection on the Revo (2026-12-24, MAME emulator, English ROMs)

- **Large files (new plpbridge, otherwise as before, 57600 or below)**: the Revo took all files in one session, including the 2,135,752-byte PHRASE.DTB (513 s), with no retransmissions. Uploading to the OsariS took 516 s without trouble; the first read back disconnected at 1,462,000 bytes (unit disconnected), and after restarting ncpd it was read in 80 s and was identical to the original. The cause of the disconnection was not investigated.
- **Hsu `/K2` (Revo, DIME.FEP, Jotter)**: `tidxm` gives 「台灣」 and the associated-phrase bar appears; `jxl` gives 「中」 and candidates can be opened. Note that in the emulator script the key name of "i" contains `+`, so `chord` cannot be used; use `type i`.
- **Choosing candidates with digit keys on the Revo**: on this ROM the digit keys type digits directly, and pressing 2 selects the second candidate. Fn+2 is `#` and Fn+W gives only `w`, so "digits on the Revo need Fn" does not hold on the emulator (not confirmed on hardware).
- **Fix: Ctrl+Space in DIME.FEP did not switch between Chinese and English**. The character code is 0 and it was treated as an unrelated key; it is now recognized by the scan code `EStdKeySpace`. Reproduced on the Revo before the fix, correct after it (switching to English hides the bar and `abc` goes straight into the document, then switching back). Ctrl+Shift+Space goes through the same code and was not tested separately (only one input method was loaded this time). The 5mx was not retested.

## 0.61: typing directly in Agenda's week view (2026-12-24)

Retesting with 0.59, the DTRE conversation reported: typing in week view without opening a dialog first, the text does not go in, and the dialog that opens receives raw keys.

- **Cause**: week view has no input field, so the text is sent as keys; the first byte opens a modal dialog, and `SimulateKeyEventL` does not return until it is closed. The remaining text is stuck, and the "simulating" flag stays set, so every key in the dialog bypasses the input method.
- **Fix**: the flag lets through only the one simulated key; an active object (`CDimeDrain`) picks up the remaining text inside the dialog's nested loop and, once there is an input field, sends it in one go with inline edit.
- **Verification (5mx emulator, `/U`, no DTREON)**: before the fix the dialog received only the first byte; after it, all six bytes of 「台灣」 arrive, and further typing in the dialog also goes through the input method. Typing directly in Sheet and in Word works. With DTREON running, and on other models, not tested.

## 0.62: DIMEPOP typing in Agenda's week view with DTREON running (2026-12-24, patch from the DTRE conversation)

- **Problem**: after typing directly in week view opens a dialog, Chinese characters typed in it lose bytes such as `8F`, `81`, `8D` and turn into blanks.
- **Cause**: if the dialog was opened by Ctrl+V, Agenda holds the clipboard file until it closes, so the next character cannot move the file, falls back to sending keys, and Eikon drops the bytes.
- **Fix**: `PasteL` sends the first byte as a key and then pastes the rest. Only `DimePop.cpp` changes; the output of DIME.FEP and DIMESET is identical.
- **Verification by the DTRE conversation**: passed on the 5mx, OsariS, Series 5 and Revo emulators.
- **Verification here (OsariS, 0.61 against 0.62)**: there is no DTRE font, so a small program that only creates the global flag `DtreOn` stands in for DTREON. Type 「台灣」 in week view, then 「不」「可」 in the same dialog, then count the bytes from the end with ←: with 0.61, 「不」 and 「可」 each lack one byte; with 0.62 both have all 3.
- **Not tested**: real hardware.

## MAME for Android (2026-12-24)

An arm64 APK was built; on a Gemini PDA, OsariS loads and touch works. See [`android/README.md`](android/README.md).

## The version for upstream MAME (2026-12-24)

`mame-upstream/` holds the patches rewritten for submission upstream (six for CF and serial, one for the touch screen): the serial port now uses MAME's standard `rs232` slot (`-rs232 null_modem -bitb …`) instead of the `WIND_SERIAL_*` environment variables. The test environment still uses the `mame-*.patch` files above for now. For notes, limitations and MAME's AI disclosure rules, see [`mame-upstream/README.md`](mame-upstream/README.md).

## Two pitfalls of automatic screenshots (2026-12-26)

- With `-nothrottle` and `-video none`, a screenshot may show an old frame. Add `-noautoframeskip -frameskip 0`.
- The emulated machine's RAM is kept in NVRAM: wherever it stopped last time is where it resumes. To be reproducible, use an empty
  `-nvram_directory` each time. In file dialogs, `key {ENTER}` is more reliable for OK than tapping the screen.
- The 5mx ROM has no C standard library (STDLIB): a program linked with STDLIB shows "Cannot find program".
