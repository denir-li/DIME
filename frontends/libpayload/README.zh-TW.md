<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的 libpayload（coreboot）前端

[English](README.md) | **正體中文**

libpayload 是寫 coreboot payload 用的程式庫。這個前端是一個小程式庫 `libdime.a`，連結進你的 payload 之後，
就能在沒有作業系統的情況下用注音、倉頡、假名轉漢字和韓文輸入，畫面上也能顯示漢字。

<table><tr>
<td><img src="../../docs/images/libpayload.png" alt="示範 payload" width="560"></td>
</tr><tr>
<td>示範 payload：在最後一列組字</td>
</tr></table>

QEMU 裡的 coreboot，800x600 framebuffer，沒有用 DTRE。

| 檔案 | 內容 |
|---|---|
| `dimelp.h`、`dimelp.c` | 程式庫：輸入驅動程式、UTF-8 漢字顯示、組字列、`dimelp_readline` |
| `lpkey.c` | libpayload 按鍵 → BIOS 形式，之後和 DOS、UEFI、U-Boot、GRUB 版共用同一份程式 |
| `demo/dimedemo.c` | 示範 payload：打一行、印一行 |
| `lp.config` | 需要的 libpayload 設定（heap 8 MB、CBFS、LZMA） |
| `patches/` | libpayload 的修補（選用，見下面的 USB） |

## 使用

```c
console_init();
usb_initialize();
dimelp_font_cbfs("dime/GLYPH.BIN");         /* 之後 printf("台灣\n") 就能顯示在 framebuffer 上 */
dimelp_attach_cbfs("dime/PHRASE.DTB");
dimelp_attach_cbfs("dime/ASSOC.DTB");
dimelp_on();                                /* 一開始是英數模式，什麼都不畫 */
if (dimelp_readline("姓名：", buf, sizeof buf)) printf("%s\n", buf);
dimelp_off();                               /* 啟動下一個程式之前還原 */
```

- **getchar()**：ASCII 和 `KEY_*` 照舊；中文是一串 0x80–0xFF 的 UTF-8 位元組，一次一個。
  libpayload 內建的 `readline()` 會丟掉這些位元組，請用 `dimelp_readline()`。
- **中英切換**：Ctrl+Space 或 F12；**換輸入法**：F11，或 Ctrl+Shift+Space（PS/2）。
- **組字列**只在中文模式、等按鍵時出現。畫面上會先存下底下的內容，收起時原樣還原；序列埠畫在最後一列。
  自己直接畫 framebuffer 之前，先呼叫 `dimelp_bar_hide()`。
- **學習表**：libpayload 沒有檔案系統，用 `dimelp_usrsave`／`dimelp_usrload` 取出和放回，存在哪裡由 payload 決定。

## 編譯

```
make -C frontends/libpayload COREBOOT=<coreboot 原始碼>       # 得到 build/libpayload/libdime.a、dimedemo.elf
make sources-all build/GLYPH16.BIN                            # 16x16 點陣字型
cbfstool coreboot.rom add-payload -n fallback/payload -f dimedemo.elf -c lzma
cbfstool coreboot.rom add -t raw -c lzma -n dime/PHRASE.DTB -f PHRASE.DTB      # ASSOC.DTB、GLYPH.BIN 同理
```

**搭配 DTRE**：payload 連結了 DTRE 的 `libdtre.a`，而且先呼叫 `dtre_lp_on()` 時，文字、游標、組字列都由 DTRE 畫，
不必載入 `dime/GLYPH.BIN`；組字列有自己的一列，不蓋住畫面。示範 payload 加上 `DTRE=<dtre 原始碼>` 建置，字型放在 CBFS 的 `dtre/DTRE16.DFB`；
測試是 `lptest.py --dtre-font DTRE16.DFB`。

需要 coreboot 的 `3rdparty/vboot` 子模組。壓縮後 PHRASE.DTB 約 1 MB、ASSOC.DTB 150 KB、字型 320 KB，
Flash 太小時可以只放字表、省掉字型（只用序列埠），或改用比較小的查表輸入法（例如 CANGJIE.DTB）。

## 已知限制

- **USB 鍵盤**：libpayload 的驅動程式會丟掉 Ctrl 加字母以外的組合，所以 Ctrl+Space 沒作用，請用 F12、F11。
- **QEMU 的 USB 鍵盤**不回應 HID 描述元的請求，libpayload 會整把放棄；要套 `patches/0001-*.patch`。
  會回應的實體鍵盤不需要這個修補。
- **PgUp、PgDn**：libpayload 的 PS/2 對照表把兩者寫反（`drivers/i8042/keyboard.c`，掃描碼 49h 給 `KEY_NPAGE`）。
  輸入法內部已改看掃描碼，所以翻頁方向正確；交給 payload 的值維持 libpayload 原樣。
- **VGA 文字模式**沒辦法顯示漢字，組字列只會出現在序列埠；請用線性 framebuffer。
- tinycurses、PDCurses 的 `getch()` 不經過這裡，不支援。

## 驗證

`tests/lptest.py` 在 QEMU q35＋coreboot（800x600 framebuffer）跑：

- 隨機按鍵：注音、倉頡＋簡易、韓文＋漢字、假名＋SKK，乘上 PS/2、USB（xHCI）、序列埠，各 2 組共 24 組，
  逐鍵比對組字列和 `getchar()` 收到的內容，和 host 版相同。
- `dimelp_readline` 的插入、移動、刪除、三列長的折行與捲動、Esc；`dimelp_off` 後鍵盤正常。畫面用截圖看過。

測試用的 coreboot 是 7181b895（2026-12-24），用 Ubuntu 24.04 的 GCC 13 建置（把 `-std=gnu23` 改成 `gnu2x`）。
**只測過 32 位元 x86；還沒上過實機**，也沒試過 x86_64、ARM 的 libpayload。
