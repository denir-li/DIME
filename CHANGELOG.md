<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 版本說明 / Changelog

## 0.95：支援 AlphaSmart NEO 與 Dana / AlphaSmart NEO and Dana
- 新前端：AlphaSmart NEO，含注音輸入與編輯器（`frontends/neo`），在 MAME 以原廠韌體測試。
  New frontend: AlphaSmart NEO, with Bopomofo input and an editor (`frontends/neo`), tested on the original firmware in MAME.
- `dimec.py phrase --limit`：單字全留、詞依詞頻收到指定大小，給空間小的平台用。
  `dimec.py phrase --limit` keeps all single characters and then words by frequency up to a size, for small platforms.
- `dime.prc` 宣告支援寬螢幕：主畫面用滿 560×160（直式也可以），組字對話框關閉後不再留下兩條直線。其他機種不受影響。
  `dime.prc` declares wide-screen support: the main screen fills 560×160 (tall mode too), and closing the composing
  dialog no longer leaves two vertical lines.  Other devices are unaffected.
- 在模擬的 Dana（PHEM64、DANA-emu，ROM 1.5）上測過實體鍵盤、螢幕鍵盤、系統模式、軟重設、直式畫面；TRGpro、Palm Vx、HandEra 330 重測過。
  Tested on an emulated Dana (PHEM64 and DANA-emu, ROM 1.5): its keyboard, the on-screen keyboard, System Mode, soft reset and tall mode; retested on
  TRGpro, Palm Vx and HandEra 330.
- `dime.prc` 和 `dime.sis` 的版本號改成 0.95；更新 TRGpro 模擬的舊說明。
  `dime.prc` and `dime.sis` now carry version 0.95; outdated notes on emulating the TRGpro are updated.

## 0.94：和 DTRE 對齊 / in step with DTRE
- README 寫明 DIME 和 DTRE 合稱 Denir CJK System，並補上 DTRE 的連結與各平台的搭配方式。
  The READMEs name the Denir CJK System and link to DTRE, with what each platform uses it for.
- `NOTICE` 補上：編進 U-Boot 時採用 BSD-2-Clause-Patent；EPOC 套件的 UID 未登記。
  `NOTICE` now says to use BSD-2-Clause-Patent when built into U-Boot, and that the EPOC package UID is unregistered.
- 只改文件，程式和 0.93 相同。
  Documentation only; the code is that of 0.93.

## 0.93：測試說明分成中英兩份 / test notes in two languages
- `tests/` 的 4 份說明各分成英文（`README.md`）和正體中文（`README.zh-TW.md`）。
  The four documents in `tests/` now come in English (`README.md`) and Traditional Chinese (`README.zh-TW.md`).
- 註明 EPOC 測試說明提到的部分截圖和指令檔沒有收錄。
  Noted that some screenshots and a script mentioned in the EPOC test notes are not included.
- 只改文件，程式和 0.92 相同。
  Documentation only; the code is that of 0.92.

## 0.92：文件補齊英文版，加上畫面 / English documents and screenshots
- `docs/` 的 9 份文件各分成英文（`X.md`）和正體中文（`X.zh-TW.md`）。
  The nine documents in `docs/` now come in English (`X.md`) and Traditional Chinese (`X.zh-TW.md`).
- 主 README 和各前端的 README 加上模擬器畫面，圖檔在 `docs/images/`。
  The main README and those of the frontends show emulator screenshots, kept in `docs/images/`.
- DOS：記下 FreeDOS EDIT 會把含 AEh、AFh 的字（例如「是」）顯示錯誤，存檔不受影響。
  DOS: noted that FreeDOS EDIT misdraws characters containing AEh or AFh; saved files are correct.
- 只改文件，程式和 0.91 相同。
  Documentation only; the code is that of 0.91.

## 0.91：前端說明分成中英兩份 / frontend READMEs in two languages
- 8 個前端的說明各分成英文（`README.md`）和正體中文（`README.zh-TW.md`）兩份。
  The README of each of the 8 frontends now comes as an English and a Traditional Chinese file.
- 只改文件，程式和 0.90 相同。
  Documentation only; the code is that of 0.90.

## 0.90：中英文說明與註解 / English and Chinese throughout
- 主 README 分成英文（`README.md`）和正體中文（`README.zh-TW.md`）兩份，內容相同。
  The main README now comes as an English and a Traditional Chinese file with the same content.
- 全部原始碼的註解都有正體中文和英文，並補上函式、資料結構和按鍵處理流程的說明。寫法見 `CONTRIBUTING.md`。
  All source comments are in both languages, with added notes on functions, data structures and the flow of keys.
- **程式行為沒有改動**，編譯結果和 0.89 相同，已安裝的程式不必更新。
  No change in behaviour: the programs are those of 0.89 and need no update.

## 0.89：造字區的畫面 / showing user-defined characters
- 還沒造的字，DIME 自己的畫面（Palm OS、EPOC、coreboot）也畫成「DIY」，小字型畫四個角加「＋」，和 DTRE 相同；
  以前是空心方框。畫法來自 DTRE 的 `dtre_diy.h`。
  DIME's own drawing on Palm OS, EPOC and coreboot now uses DTRE's mark for characters not drawn yet.
- 搭配新版 DTRE，在模擬的 HandEra 330、Fossil Wrist PDA、OsariS、5mx 上打字、選字、送進內建程式都正確。
  Verified with the current DTRE on an emulated HandEra 330, Fossil Wrist PDA, OsariS and Series 5mx.
- **修正 `dime.sis` 在 ER5 機器上裝不起來**：以前用 Linux 版 `makesis` 打包，做出的是 ER6 格式，5mx 認不出來。
  改用 ER5 SDK 的 `MAKESIS.EXE`，已在模擬的 5mx 上安裝成功。`make epoc` 因此需要 Wine。
  `dime.sis` now installs on ER5: it is packed with the SDK's `MAKESIS.EXE` (through Wine) instead of the Linux port.
- 要換的是 `dime.prc`、`DIME.FEP`、`DIMEPOP.EXE`；表格和 0.88 相同。/ Update the programs; the tables are those of 0.88.

## 0.88：Big5 造字區 / user-defined Big5 characters
- Big5 的 FA40–FEFE（785 碼）對到 U+E000–E310，和 DTRE、DOSCJK、Windows 相同。以前這一區當成未定義，造字打不出來，轉碼也會遺失。
  FA40-FEFE now map to U+E000-E310, as in DTRE, DOSCJK and Windows.  They used to be undefined.
- **要一起換新的 `CP950.DTB`（Palm 是 `CP950.PDB`）、`BIG5.DCT`、`BIG5.PDB`**。程式、詞庫和其他字表沒有改動。
  Update `CP950.DTB`/`.PDB`, `BIG5.DCT` and `BIG5.PDB`; programs and the other tables are unchanged.
- `tools/cjkfont.py` 新增 `--user`、`--patch`，把自己造的字放進字型；還沒造的字顯示「DIY」方框。
  `tools/cjkfont.py` can add your own glyphs; empty places show a box reading DIY.
- 做法見 `docs/USER-CHARS.md`；新增 `tests/udatest.py`。/ See `docs/USER-CHARS.md`.

## 0.87.1：Palm OS 5 驗證 / verified on Palm OS 5
- 0.87 的 `dime.prc` 在模擬的 Tungsten E2（Palm OS 5.4.7）和 Fossil Wrist PDA（4.1.2）上通過測試，程式沒有改動。
  The 0.87 `dime.prc` passes on an emulated Tungsten E2 (Palm OS 5.4.7) and Fossil Wrist PDA (4.1.2); no code changes.

## 0.87：Palm OS 5 的系統模式 / system mode on Palm OS 5
- Palm OS 5 改用公開的系統通知，點鍵盤鈕就能叫出 dime 的組字對話框。**只在 3.5 上模擬測過，還沒在 OS 5 上跑過。**
  System mode now works through a public notification on Palm OS 5.  Tested only by simulating it on 3.5.
- 系統模式的對話框改用自己的 6 KB 堆疊；以前借用原程式約 4 KB 的堆疊，有溢位的風險。
  The system-mode dialog has its own 6 KB stack instead of sharing the caller's 4 KB.
- 修正 Big5 造字區（FA40–FEFE）的字碼被解成英數字，例如 FA41 變成「A」（0.85、0.86 的 `BIG5.DCT`、`BIG5.PDB`）。
  User-defined Big5 codes no longer decode to ASCII.  Update `BIG5.DCT` and `BIG5.PDB`.

## 0.86：EPOC 和 Palm OS 的轉碼 / conversion on EPOC and Palm OS
- EPOC 新增 `DIMECONV.EXE`：執行後逐項詢問檔名、編碼和繁簡轉換；只用 EPOC 原生 API，不需要 STDLIB。
  New `DIMECONV.EXE` on EPOC asks for the file, encodings and script; native API only, no STDLIB needed.
- Palm OS 的 DimePad 新增「Convert」選單（簡→繁、繁→簡、繁→日文新字體、新字體→繁）和「Paste」。
  需要的表用 `make palm-pdb` 產生（`S2T.PDB` 等；雙位元組版貼上中文要 `BIG5.PDB`）。
  DimePad gains a Convert menu and Paste.  `make palm-pdb` builds the table databases.
- `dime.prc` 多了第三個程式段 `dimeconv`。轉碼核心不再呼叫 68000 的 32 位元乘法函式。
  The converter lives in a third code resource and no longer needs the 32-bit multiply routine.

## 0.85：Big5 改用倚天排法 / Big5 follows the ETEN layout
- C6A1–C8D3（假名、俄文字母、圈號、部首）改照倚天的字碼，例如「ぁ」是 C6E7，以前是 C6A5。
  新的 `tools/big5.py` 供所有工具共用；注音、倉頡、行列多了丶、廴、癶等部首候選字。
  Kana, Cyrillic, circled digits and radicals at C6A1-C8D3 now use ETEN's codes, as files from Taiwan do.
- **DTRE 的 `DTRE950.CP`、DIME 的 `CP950.DTB`、以 Big5 排序的字型（`GLYPH.PDB`、`B5_16.FNT`）要一起更新**，
  新舊混用時，這一區會顯示成別的字；常用漢字不受影響。
  已經建過字表的話，用 `python3 tools/mktables.py --force` 重做。/ Rebuild existing tables with `--force`.
  Update DTRE950.CP, CP950.DTB and Big5-ordered fonts together; ordinary hanzi are unaffected.
- 轉碼工具補上倚天重複收錄的廴、无、癶、隶、〃、仝。/ dimeconv also decodes ETEN's duplicate codes.

## 0.84：漢字轉碼 / text conversion
- 新的核心模組 `core/src/dime_conv.c` 和命令列工具 `dimeconv`（電腦與 DOS）：編碼互轉、繁簡、日文新字體。
  New core module and command-line tool `dimeconv` (desktop and DOS): encodings, simplified and
  traditional Chinese, Japanese shinjitai.
- 轉碼表由 `tools/mkconv.py` 產生，需要重新執行 `make sources`（多了 OpenCC）。
  Tables are built by `tools/mkconv.py`; run `make sources` again, OpenCC was added.

## 0.83：首次公開 / first public release

### 內容 / contents
- 可攜的 C 核心：注音、查表式輸入法（倉頡、五筆、拼音、漢喃等）、假名與 SKK／Mozc、韓文與漢字。
  A portable C core: Bopomofo, table-based methods, kana with SKK or Mozc, Hangul with Hanja.
- 前端：DOS、UEFI、U-Boot、GRUB 2、libpayload、Haiku、EPOC、Palm OS。
  Frontends for DOS, UEFI, U-Boot, GRUB 2, libpayload, Haiku, EPOC and Palm OS.
- 可搭配顯示層 DTRE：DOS 的 UTF-8 模式，以及 UEFI、U-Boot、libpayload 的獨立組字列。
  Works with the DTRE display layer: UTF-8 on DOS, a separate input line on UEFI, U-Boot and libpayload.
- DOS 的 UTF-8 模式下，Backspace、Delete、左右鍵以整個字為單位。
  In UTF-8 mode on DOS, Backspace, Delete, Left and Right work on whole characters.
- 字表由固定版本的公開來源產生；和 DOSIME 2.3 的行為比對資料在 `tests/golden/`。
  Tables are built from pinned sources; behaviour is checked against sessions recorded from DOSIME 2.3.

### 已知限制 / known limitations
- 沒有任何平台在實機上驗證過。/ Nothing has been verified on real hardware.
- 各平台的限制見其 README。/ See each frontend's README.
