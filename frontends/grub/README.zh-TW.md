<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的 GRUB 2 前端

[English](README.md) | **正體中文**

在 GRUB 裡用注音、倉頡等表格、假名轉漢字和韓文輸入。`dime.mod` 登記一個名為 `dime` 的輸入終端機，包住原本的鍵盤或序列埠。

<table><tr>
<td><img src="../../docs/images/grub-compose.png" alt="dime read" width="400"></td>
<td><img src="../../docs/images/grub-command-line.png" alt="指令列" width="400"></td>
</tr><tr>
<td>用 <code>dime read</code> 輸入，正在組字</td>
<td>套修補後，在指令列開啟 <code>/台灣.txt</code></td>
</tr></table>

QEMU 裡的 GRUB 2.14（BIOS、gfxterm）。

| 檔案 | 內容 |
|---|---|
| `dimegrub.c` | `dime` 指令、輸入終端機、組字列、`dime read` 的行編輯 |
| `grubkey.c` | GRUB 按鍵 → BIOS 形式，之後和 DOS、UEFI、U-Boot 版共用 `efikey.c`、`doskey.c` |
| `Makefile.core.def`、`install.sh` | 用 GRUB 的 contrib 機制編譯，不必改 GRUB 的原始碼樹 |
| `patches/` | GRUB 本身的修補（選用）：讓指令列與選單編輯器收中文 |

## 兩種用法

GRUB 的指令列和選單編輯器會丟掉所有非 ASCII 的按鍵，所以：

| | 原版 GRUB＋`dime.mod` | 套 `patches/` 重編的 GRUB＋`dime.mod` |
|---|---|---|
| `dime read 變數 [提示]` | 可以輸入中文 | 可以 |
| `grub>` 指令列 | 只收 ASCII | 可以（含折行、雙寬字） |
| 選單編輯器（按 e） | 只收 ASCII | 可以 |

原版 GRUB 想執行含中文的指令，可以先讀進變數：`dime read c`，再 `eval "$c"`。

## 使用

```
loadfont unicode                        # GRUB 附的 unicode.pf2 有漢字與注音
insmod gfxterm
terminal_output gfxterm                 # 文字模式（CP437）顯示不了漢字
insmod dime
dime attach /dime/PHRASE.DTB /dime/ASSOC.DTB
dime on
```

| 指令 | 作用 |
|---|---|
| `dime attach 檔案…` | 載入字表（最多 6 個） |
| `dime on`、`dime off` | 開始使用／換回原本的輸入終端機 |
| `dime read 變數 [提示]` | 讀一行放進環境變數；Esc 取消（傳回失敗） |
| `dime layout std\|eten26\|hsu` | 注音鍵盤：大千、倚天 26 鍵、許氏 |
| `dime mark on\|ascii\|off` | 組字列右端標記【祐】或 [祐] |
| `dime usrload 檔案` | 載入學習表（DIME.USR，和其他平台同格式） |
| `dime status` | 狀態 |

- 中英切換：Ctrl+Space 或 F12；換輸入法：F11，或 Ctrl+Shift+Space（只有 BIOS 版）。
  UEFI 版的 GRUB 不回報空格鍵的 Shift，所以 Ctrl+Shift+Space 會變成中英切換，請用 F11。
  F11、F12 在 SeaBIOS 和 OVMF 上都有效；實機的 BIOS 不一定會回報這兩個鍵。
- **一開始是英數模式，而且不畫任何東西**，選單的 `e`、`c` 等快速鍵照常。切到中文才會出現組字列；
  回到選單前請先切回英數。
- 組字列畫在最後一列；游標已經在最後一列時改畫在第一列，那一列原本的內容會被蓋掉。
- 序列終端機要設成 UTF-8：`terminfo -u serial vt100`。

## 編譯

模組要和使用的 GRUB 同一個版本。需要 GRUB 原始碼、gnulib（`bootstrap.conf` 指定的版本）、
autoconf-archive、gawk（mawk 會在產生 `moddep.lst` 時失敗）、flex、bison、gettext、autopoint。

```
frontends/grub/install.sh /tmp/dime-contrib
cd <GRUB 原始碼>
git apply <DIME>/frontends/grub/patches/0001-normal-accept-unicode-text.patch      # 選用
GRUB_CONTRIB=/tmp/dime-contrib ./bootstrap
mkdir b && cd b && ../configure --target=x86_64 --with-platform=efi && make
```

得到 `b/grub-core/dime.mod`，複製到 `/boot/grub/<平台>/`（例如 `x86_64-efi`、`i386-pc`）。
只加 `dime.mod` 不需要換掉系統的 GRUB。

## 授權

本目錄的原始碼是 Apache-2.0 OR BSD-2-Clause-Patent，和 GPLv3 相容。GRUB 要求模組以 GPLv3 相容條款散布，
所以**編譯出來的 `dime.mod` 整體是 GPLv3+**。`patches/` 是 GRUB 的修改，授權是 GPL-3.0-or-later。

## 已知限制

- **Secure Boot**：開啟時 GRUB 通常不准載入外部模組，`insmod dime` 會失敗；要關掉 Secure Boot，或自行簽署內含 dime 的 GRUB。
- **學習表不能存檔**：GRUB 沒有一般的寫檔功能，學到的詞重開機就沒了。
- **UEFI 的文字模式**能不能顯示漢字看韌體的字型，建議用 gfxterm。
- `read` 指令和密碼輸入仍只收 ASCII。
- 大端序平台要用 `--be` 產生的字表；沒有測過 x86 以外的平台。

## 驗證

`tests/grubtest.py`：在 QEMU（SeaBIOS、OVMF）開機，用 QMP 送真正的鍵盤按鍵。

- 隨機按鍵比對（GRUB 2.14 的 i386-pc 與 x86_64-efi）：注音、倉頡＋簡易、韓文＋漢字、假名＋SKK 各 2 組，
  逐鍵比對組字列和交給 GRUB 的按鍵，和 host 版全部相同。
- 實際用途：`dime read` 的插入／移動／刪除、折行與捲動；指令列用注音打檔名開 `/台灣.txt`；選單編輯器改完執行；
  序列埠輸入與貼上 UTF-8；`dime off`、`rmmod dime` 後鍵盤正常。

| GRUB | i386-pc | x86_64-efi |
|---|---|---|
| 2.14 套修補 | 通過 | 通過 |
| 2.12 套修補 | 通過 | 只編譯 |
| Ubuntu 24.04 的 2.12 原版＋`dime.mod` | 通過 | 通過 |

**還沒上過實機。** 其他發行版的 GRUB（Debian、Fedora 等）也沒試過。
```
make test-grub GRUBDIR=<用 install.sh --test 建好的 GRUB 建置目錄>
```
