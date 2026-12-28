<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# EPOC 機器的模擬器測試環境（MAME）

[English](README.md) | **正體中文**

內文提到的部分檔案（`fep-revo-*.png`、`dimepop-revo-*.png`、`s5idle.txt`）沒有收錄。

用 MAME 跑真的 EPOC ROM，以 Lua 腳本自動按鍵、截圖，目標是像 UEFI（QEMU）、U-Boot（sandbox）一樣自動測試 EPOC 前端。

## 建置 MAME

Ubuntu 的 MAME 0.264 只認得 10 MB 的 5mx ROM，也沒有 OsariS 的驅動，所以要用新版原始碼，只編 Psion 的驅動（兩核心約 25 分鐘）：

```
git clone --depth 1 https://github.com/mamedev/mame.git && cd mame
make -j2 SUBTARGET=psion SOURCES=src/mame/psion/psion5mx.cpp,src/mame/psion/osaris.cpp \
     NOWERROR=1 TOOLS=0 NO_USE_MIDI=1 NO_USE_PORTAUDIO=1 NO_USE_PULSEAUDIO=1 USE_QTDEBUG=0 SYMBOLS=0
```

產生 `psion` 執行檔（實測版本 0.289）。

**版本**：修補是對 MAME 開發版（0.289 之後）做的，2026-12-23 確認四個修補都能直接套用到 `master`。0.289 正式版還沒有 `psion5.cpp`、`osaris.cpp`、`clps7110`、`clps6700`，只有 `psion5mx.cpp`（5mx、MC218、Revo、618C），直接套會失敗。

## ROM

ROM 是 Psion、Oregon Scientific 有著作權的韌體，不放在 repo 裡，請從自己的機器傾印。檔名和 CRC 要和 MAME 的定義相同：

| 機器 | MAME 名稱 | 檔案 | CRC |
|---|---|---|---|
| Psion Series 5mx（ER5） | `psion5mx -bios 255` | `roms/psion5mx/s5mx_uk16_v255.rom`（16 MB） | `c3a7486c` |
| Oregon Scientific OsariS（ER4） | `osaris` | `roms/osaris/osaris_uk_v209.rom`（8 MB） | `2ea9ff1e` |
| Psion Revo（ER5） | `revo` | `roms/revo/revo_ukus8_v390.rom`（8 MB） | `846c8176` |
| Ericsson MC218（ER5） | `mc218 -bios 259` | `roms/mc218/mc218_uk12_v259.rom`（12 MB） | `92f353b5` |
| Psion 618C（ER5，繁體中文，內建 UniFEP） | `psion618c` | `roms/psion618c/psion618c_v14.rom`（16 MB） | `4691779d` |
| Psion Series 5（ER3） | `psion5` | `roms/psion5/s5_uk_v145.rom`（6 MB） | `1d386469` |

## 執行

```
DIME_MAME_SCRIPT=script.txt SDL_VIDEODRIVER=dummy ./psion osaris -rompath roms \
    -video none -sound none -nothrottle -skip_gameinfo \
    -autoboot_script tests/epoc/mamerun.lua -snapshot_directory snap [-hard cf.chd]
```

- **`mamerun.lua`**：照指令檔操作。指令有 `wait N`（畫格）、`type 文字`、`key {ENTER}` 這類特殊鍵、`snap`（截圖）、`quit`。
- **`mkcf.sh`**：把一個目錄做成 CF 卡映像（MBR 加 FAT16，CHD 格式）。

兩台機器都能開到系統畫面，速度約實機的 3～8 倍；按鍵和截圖都正常。

## CF 卡：OsariS 可以用了（MAME 修補）

MAME 的 OsariS 驅動原本把 CompactFlash 列在 TODO。`mame-osaris-cf.patch`（6 個檔案，約 100 行）把它補上了。建置 MAME 前先在 MAME 的目錄執行 `git apply`。補了這幾件事：

1. **CF 卡的 CIS**（`cf-cis.bin`，由 `mkcf.sh` 寫進 CHD 的中繼資料）：MAME 內建的 CIS 宣告了四種設定，卻沒有任何 `CFTABLE_ENTRY`，EPOC 讀完就拒絕這張卡。改成提供記憶體對映和連續 I/O 兩種設定後，EPOC 會選設定 1（I/O 模式）。
2. **CL-PS6700 的 I/O 空間**（0x44000000 起）：原本沒有對應。EPOC 用標準的 PCMCIA 位元組位址存取 ATA 暫存器，而卡片模擬是每個暫存器佔一個 16 位元字，所以在這裡換算。
3. **卡片中斷**：PC 卡介面原本沒有 IREQ 線，所以加上卡片的 IREQ、插槽的轉送，以及控制器的狀態和遮罩。遮罩位元為 1 表示開啟，這點是從 EPOC 寫入 0400h 看出來的。狀態是位準觸發：IREQ 還在時，清除後會再設定，否則多磁區讀取到第 25 個磁區就會停住。
4. **控制器輸出接到 nEXTFIQ**：從 EPOC 寫入 INTMR1 的值看，它只開啟 EXTFIQ、MCINT 等中斷，從來沒開 EINT1～3。原本註解裡猜的 EINT2 不對。

**結果**：開機時 EPOC 會依序做 IDENTIFY、讀 MBR、讀開機磁區、讀 FAT、讀根目錄，然後出現 **D: "DIME"**。實測：
- 用觸控筆點 Documents 列左下角的磁碟圖示選 D:，可以看到卡上的 `Dime` 資料夾和 `DIMESET.EXE`；
- 在 ER4 上執行用 ER5 SDK 編譯的 `DIMESET.EXE`，會顯示「dime installed」，代表只用基本 API 的 ER5 程式能在 ER4 上跑；
- `DIME.FEP` 在 ER4 上不會啟動，和 SDK 標頭檔裡的「Release 005」限制一致。

**`mamerun.lua` 的指令**：`wait`、`type`、`key`、`chord Ctrl+Space`（同時按住幾個鍵）、`tap X Y`（觸控筆點螢幕座標）、`snap`、`quit`。

## CF 卡：5mx、MC218 和 Series 5（ETNA，2026-12-22）

`mame-etna-cf.patch`（最後套，順序：`mame-osaris-cf`、`mame-5mx-serial`、`mame-osaris-serial`、`mame-etna-cf`）實作了 ETNA 的 PC 卡控制器，用法和 OsariS 相同：`-hard cf.chd`，卡片用 `mkcf.sh` 做。

- **先前 EPOC 完全不碰卡片的原因**：MAME 原本的 ETNA 不保存時序暫存器（0Dh）的值。寫入後讀得回來，EPOC 才會使用插槽。
- **暫存器**：見修補裡 `etna.cpp` 的註解。中斷接 EINT1。
- **位址**：0x40000000 起四個 64 MB 視窗：屬性記憶體、一般記憶體、8 位元 I/O、16 位元 I/O。
- **Series 5 的差異**：ARM7100 對 PC 卡空間做 32 位元存取時，只產生一個 16 位元卡片週期，A1 由 A25 提供。照 32 位元拆成兩次讀會讀錯暫存器，卡片認不出來。

**實測**：5mx（ER5）和 Series 5（ER3）都出現 D: "DIME"；在 D: 建立 Word 檔並存檔，從映像檔取出內容正確，`fsck.fat` 沒有錯誤；5mx 直接從 D: 執行 DIMEPOP，字表（含 2.1 MB 的 PHRASE.DTB）放在 D:\System\Fep\，打出「台灣」和聯想（`dimepop-5mx-cf.png`）。不插卡、或有插槽但沒有映像檔時都正常開機。
**MC218（V1.05(259)，2026-12-23）**：不用另外改就認得 D:；存檔後重開機檔案還在，映像檔內容正確、`fsck.fat` 沒有錯誤；從 D: 執行 DIMEPOP 打出「台灣」（`dimepop-mc218-cf.png`）。
**沒測**：執行中插拔卡片、記憶體對映模式的卡。

## 序列埠加 plptools：5mx 可以傳檔了（ER5）

`mame-5mx-serial.patch` 補上 Windermere 的 UART（Revo、MC218 也共用），配合 `plpbridge` 和 plptools 的 `ncpd`、`plpftp`，可以把檔案傳進模擬的 5mx 的 C:。

**MAME 修補**（`mame-5mx-serial.patch`，套在 MAME 0.289 的 `src/mame/psion/`）：
- UART 資料路徑：位元組層級，16 位元組接收 FIFO；
- 接收中斷要等 FIFO 半滿（8 個位元組）或接收逾時（約 4 個字元時間沒資料）才發，和真的 UART 一樣。每個位元組都發中斷的話，EPOC 會忙不過來；
- 數據機控制線：CTS、DSR、DCD 來自線路狀態檔（環境變數 `WIND_SERIAL_LINES`），有變化時發數據機狀態中斷；
- 每台 Windermere 機器都有 `-bitb`（bitbanger）。接收速度由 `WIND_SERIAL_CPS` 設定（預設 11520 字元/秒），FIFO 滿時不讀；
- 埠 C 的 RTS、DTR 會記在 log，但 EPOC 在這條連線上沒有用硬體流量控制；
- 附帶一個實驗用的 `WIND_PORTD` 掛鉤（CF 調查留下的），不影響序列埠。

**`plpbridge.c`**（代替 socat，連接 ncpd 的 pty 和 MAME 的 TCP）：
1. 依實際鮑率送資料給模擬機。pty 開封包模式（TIOCPKT）：ncpd 呼叫 `tcflush()` 時，沒送出的資料會丟掉，和真的序列埠一樣。用 socat 時，過期的連線要求會塞在 TCP 裡，握手一直對不上。
2. ncpd 關掉序列埠（HUPCL）時寫 DTR=0，打開時寫 DTR=1，到線路狀態檔；DTR 至少維持 0.5 秒。
3. 送往 Psion 的方向以封包排隊，ACK 插到資料前面。
4. **資料封包的重送由橋接負責**：保留 ncpd 送出的每個資料封包，一次送一個、確認後再送下一個，2 秒沒進展就重送。ncpd 自己的重送不轉（它會用時間戳記把還沒確認的封包誤判成已確認，兩邊就一直等）。原因見「大檔只收不送」。
5. 修正 ncpd 1.0.13 的問題：EPOC 的 ACK 是累積的，ncpd 卻用時間戳記判斷哪些封包已確認，被重送過的封包會永遠留在佇列，連線就卡死。所以把 Psion 的 ACK N 展開成「上次之後每一個序號」的 ACK，並丟掉重複的 ACK。

**`ptylines.c`**：用 LD_PRELOAD 載入 ncpd，讓 pty 回報 DSR、CTS、DCD（ncpd 沒有關掉握手檢查的選項）。

```sh
cc -O2 -o $EMU/plpbridge tests/epoc/plpbridge.c -lutil
cc -shared -fPIC -o $EMU/ptylines.so tests/epoc/ptylines.c -ldl
cp tests/epoc/{plpup,plpdown,plpwait,plpput}.sh tests/epoc/{relink,cable57600}.txt $EMU/
cd $EMU && MAME=/path/to/psion DIME=/path/to/core ./plpup.sh   # 開機，Ctrl+L 設 Cable、57600
./plpwait.sh 240 && ./plpput.sh /path/to/files DIMEPOP.EXE CP950.DTB ...   # 失敗時會把 Remote link 關掉再開，然後重試
./plpdown.sh
```

`mamerun.lua` 執行中會讀 `/tmp/mame_cmd`（環境變數 `DIME_MAME_CMD` 可改路徑），裡面的指令插隊執行，例如 `snap`，或 `relink.txt` 的「關掉再打開 Remote link」。鍵盤操作要用 `chord`（按住幾個畫格），`key`、`type` 送的鍵在 5mx 上有時會掉。

**用存檔狀態避開長時間連線**（`plpckpt.sh`）：一個一個檔案傳，每傳完一個就叫 MAME 存狀態（`save ckN`）。傳輸失敗時，從上一個狀態重開 MAME（由腳本 `load`，不要用 `-state`，用 `-state` 時 Lua 腳本不會執行），把 Remote link 關掉再開，然後重傳。檔案傳完後存一個狀態，之後測試直接載入，不用再傳。

**ER5 實測結果（模擬的 5mx，2026-12-17）**：
- **DIMEPOP**：在 System 選 C:\DIMEPOP.EXE 按 Enter 啟動。Ctrl+Space 出現【正倉頡】；按 a 顯示字根「日」，空白鍵列出「1日 2曰」；關掉輸入窗時，「日」送進重新命名對話框的輸入欄。
- **DIME.FEP**：DIME.FEP 和字表放在 C:\System\Fep\（字表用 `plpftp` 的 `cp` 在機器上複製），執行 DIMESET.EXE 會顯示「dime installed」。之後開的 Word 底部直接出現 DIME 的狀態列；按 a、空白鍵、1，「日」送進文件。
- 英文版 ROM 沒有中文字型，Word 裡顯示成「¤é」，也就是 Big5 的 A4 E9（日），和 OsariS（ER4）的結果一樣。輸入法自己的列用 DIMEGLY 字型，中文顯示正常。

測試用的設定：`DIME.CFG` 寫 `/N` 加上 `CANGJIE.DTB`，字型用 9×9 的 DIMEGLY。5mx 的觸控：`DIME_TOUCH=50,3990,280,3940,695,305`，例如 `tap 94 280` 是 Word 按鈕。

**大檔分段傳**（`frontends/epoc/DimeJoin.cpp` → DIMEJOIN.EXE，2.5 KB）：在電腦上用 `split -b 131072 -d -a 3 PHRASE.DTB PHRASE.DTB.` 切成 128 KB 的分段，連同 DIMEJOIN.EXE 傳到同一個目錄（`DEST='System\Fep' ./plpckpt.sh …`），再在機器上執行 DIMEJOIN.EXE。它會把 `NAME.000`、`NAME.001`……依序接成 NAME，接好後刪掉分段。

`plpckpt.sh` 有看門狗：ncpd 記錄 60 秒沒有新的 ACK，就把 plpftp 砍掉，從上一個狀態重來；同一個檔重試 8 次都失敗就停下來，不會跳過（分段少一段，接起來就是錯的）。

**還沒解決的**：
- 先前長時間傳輸會卡住，原因是上面第 4 點的封包遺失死結，已經由橋接補送解決。找原因用的工具：MAME 的 UART2 事件環形緩衝（建立 `/tmp/wind_dump` 就把最近 8192 個事件寫進 log），以及 `PLPBRIDGE_STATS=1` 的橋接時間紀錄；用全零的檔案也會卡住，證明和資料內容無關；
- **注音詞庫在 ER5 上測通了（2026-12-17）**：PHRASE.DTB 分成 60 段（前兩段 128 KB，其餘 32 KB），加上切段的 ASSOC.DTB、DIMEGLY.BIN 和 DIME.FEP 等，一個工作階段傳完（只重接一次連線），DIMEJOIN 顯示「joined 3」，三個檔大小都和原檔相同。執行 DIMESET 後開 Word，底部是【注音】；打 5 j 4 組出「助」，按 Enter 送出（Word 顯示 §U，即 Big5 A7 55），接著出現【聯想】：理、學貸款、益、教、學金、學、人、動詞、選、力；
- （已解決，見下面「大檔只收不送」）單一個 2.1 MB 的檔案當時傳不完：兩次都在 350～450 KB 時，Psion 繼續收資料，但不再傳出任何東西（UART 紀錄裡只有讀取、沒有寫入）。512 KB 的檔案可以，分段傳也可以，所以大檔請用 DIMEJOIN；
- ncpd 的 `-b` 要用 115200（預設）：數值越小，ncpd 的重送逾時越短，Psion 寫檔忙的時候會被誤判斷線。封包遺失改由橋接補送；
- `plpckpt.sh` 的恢復分三層：連線還在就直接重傳；不在就把 Remote link 關掉再開；再不行才從存檔狀態重開 MAME；
- **Revo（ER5）**：
  - 原本 MAME 的 Revo 開機一定進 BIST（內建自我測試）。原因是我的 UART 修補讓 CTS/DSR/DCD 一開機就是接上的狀態，Revo 會當成接了工廠測試治具。現在預設「沒接線」，只有線路狀態檔寫 `1` 才算接上，Revo 就正常開進 EPOC；
  - Remote link 對話框和 5mx 相同。方向鍵在 Revo 上容易多跳一格，改用字母選（`c` = Cable、`o` = Off、`5` = 57600），見 `revo-cable57600.txt`、`relink-letters.txt`；
  - 握手：Revo 會先送連線確認，那時 ncpd 自己的連線要求常常已經逾時，ncpd 就當成新的要求、不回 ACK，兩邊一直重來。橋接現在收到 Psion 的連線確認（序號 > 3）就替 ncpd 回 ACK 0，Revo 因此連上；
  - 握手補 ACK 改成延遲 300 ms，ncpd 自己回了就不補，避免半開狀態；
  - 每個工作階段大約傳 150 KB 以上後，Revo 會只收不回（和 5mx 傳單一大檔時一樣）。Revo 的 RAM 在 MAME 正常結束時會存進 NVRAM，所以分幾個工作階段傳完即可（用 mamerun 的 `quit` 結束，不要強制砍掉）；
  - **DIMEPOP 在 Revo 上測通（2026-12-17）**：DIMEGLY 分段傳、DIMEJOIN 接回後，啟動 DIMEPOP，Ctrl+Space、按 a、空白鍵出現「1日 2曰」，關掉輸入窗時「日」送進重新命名對話框（¤é，Big5 A4 E9）；
- **BIST 選項**：MAME 的機器設定多了「Serial port at power-on」。選「Factory test jig (BIST)」時開機 CTS/DSR/DCD 就是接上，Revo 會進入 BIST（畫面顯示 BIST V1.03F (PV1.09F)）；預設「No cable」正常開機。5mx 不看這個條件，兩種設定都正常開機。設定檔寫法：`<port tag=":CONFIG" type="CONFIG" mask="1" defvalue="0" value="1" />`；
- OsariS 的 UART 還沒接（它也是 CL-PS7111，晶片部分已經做好，只差 osaris.cpp 接一個 bitbanger）。

## Series 5（ER3）：CL-PS7111 的 UART（2026-12-17）
MAME 修補（`mame-5mx-serial.patch` 一起收錄）：
- `clps7110.cpp/.h`：UART1/UART2 各有 16 位元組接收 FIFO，`UARTDR` 讀出 FIFO、寫入走 `uart_tx<N>()` 回呼；`SYSFLG1` 的 URXFE1（bit 22）和 `SYSFLG2` 的 URXFE2；`URXINT` 在 FIFO 半滿、閒置逾時或關閉 FIFO 時有資料就發出，`UTXINT` 在 UART 開啟時一直成立，`UMSINT` 在線路改變時成立、寫 `UMSEOI` 清除。狀態都存進存檔狀態；
- `psion5.cpp`：加上 bitbanger，和 5mx 一樣用 `WIND_SERIAL_CPS` 控速、讀線路狀態檔；
- **極性**：`SYSFLG1` 的 bit 8（CTS）和 bit 10（DCD）是低態有效，bit 9（DSR）是高態有效。一開始三個都當高態有效，Psion 送出第一個連線要求後就只收不送。改正後，用 `MACHINE=psion5 BIOS=145 ./plpup.sh` 就能連上：plpftp 顯示「Connected to a Series 5 at 115200 baud」。OsariS 用同一顆晶片，改過以後照樣正常開機。

**ER3 實測（模擬的 Series 5，英文版 1.45）**：
- 傳檔：DIME.CFG、DIMEPOP.EXE、CP950.DTB、CANGJIE.DTB（157 KB）、DIMEGLY 的 7 個分段都傳成功；和 5mx 一樣，單一個 190 KB 以上的檔案會在後段「只收不送」，請分段傳；
- **DIMEPOP**：用 `plpftp` 的 `run C:\DIMEPOP.EXE` 啟動，Ctrl+Space 出現【正體倉頡】，按 a 顯示「日」，空白鍵出現「【選字】1日 2曰」，按 1 送進 Sheet 的輸入列，顯示「¤é」（Big5 A4 E9，英文 ROM 沒有中文字型，和 ER4/ER5 一樣）。ER5 SDK 建的 DIMEPOP 在 ER3 上可以直接跑；
- **DIMEJOIN**：原版在 ER3 上一跑就 KERN-EXEC 3（在 `AppendNumFixedWidth` 附近），改成自己組「.NNN」後在 ER3 上接檔成功（2 段接成 10 位元組，分段刪除）；
- **Series 5 的觸控校正（已量）**：`DIME_TOUCH=100,3990,245,4087,695,305`。量法：進 Sketch，用原始值（`DIME_TOUCH=0,4095,0,4095,4096,4096`，這樣 `tap` 的座標就是原始值）在直線上點一排點，從截圖找每個點的像素位置再做直線迴歸：X 每像素 5.608、原始值 98～3990；Y 每像素 12.65、原始值 241～4087。X 範圍剛好等於 MAME 原來設定的 100～3990，Y 的 241～4087 是對應含面板圖案的 305 像素截圖，只給 `mamerun.lua` 換算座標用。**更正（2026-12-24）**：驅動的觸控區只有 280 像素高，對應 234～3777，MAME 原來的 250～3770 誤差約 1 像素，本來就是對的；先前把 `psion5.cpp` 改成 245～4087 是錯的，已撤回。驗證：用新值在 Sketch 點像素 (500,30) 和 (300,200)，點落在 (500.0,30.0) 和 (300.0,200.0)，誤差不到 1 像素。畫面是 695x305，LCD 在 (45,5) 起的 640x240，下面的圓點是軟體按鍵（Word 在 x=95、Sheet 174、Data 255、Agenda 333、Time 415、Calc 494、Sketch 574，y=265）。

## 共用目錄與字型的驗證（2026-12-17）與還沒確認的事
- **`/Gfile`**：在模擬的 5mx 上，`\System\Fep\` 只放 `CUBIC.BIN`（沒有 `DIMEGLY.BIN`），`DIME.CFG` 寫 `/GCUBIC.BIN`，Word 底部的列正常顯示【正體倉頡】、【選字】1日 2曰，所以字檔是靠 `/G` 找到的；
- **DIMEPOP 共用 `\System\Fep\` 的字表和字型（重測通過，2026-12-17）**：乾淨的 OsariS，用序列埠傳檔。`\Dime\` 只有 `DIMEPOP.EXE`；`\System\Fep\` 放 `CANGJIE.DTB`、`CP950.DTB`、`G7.BIN`（精品點陣體 7×7）和 `DIME.CFG`（寫 `/GG7.BIN`、`/N`、`CANGJIE.DTB`）；根目錄沒有任何字表。從 `\Dime\` 啟動 DIMEPOP，Ctrl+Space 出現【正體倉頡】、按 a 顯示「日」、空白鍵列出【選字】1日 2曰、按 1 送出，輸入列的中文是 7×7 字檔畫的，所以字表、編碼表、設定檔和 `/G` 都是從共用目錄找到的；
- **乾淨的 5mx（2026-12-17 補測）**：布置和 OsariS 相同（`\Dime\` 只有 DIMEPOP、DIMESET、DIMEJOIN；`\System\Fep\` 放字表、`G7.BIN`、`DIME.CFG`（`/GG7.BIN`）、`DIME.FEP`），還沒執行 DIMESET 時，DIMEPOP 在 Word 和 Sheet 都正常：【正體倉頡】日 → 【選字】1日 2曰，中文是 7×7 字檔畫的。前一次看不到輸入列，確實是那台舊模擬機的狀態被我弄壞了（測到一半刪掉已登錄的 `DIME.FEP`）；
- **DIME.FEP 和 DIMEPOP 同時開著會互相干擾**：5mx 執行 DIMESET 登錄 FEP 之後，在已經有 DIMEPOP 的情況下開 Jotter，Ctrl+Space 之後底部出現兩個疊在一起的列，字被畫花（兩個程式各畫一列在同一個位置）。所以 ER5 的機器請二選一：用 DIME.FEP，就不要啟動 DIMEPOP（`DIMESET.EXE off` 可以取消登錄的 FEP）；DIMEPOP 是給沒有 FEP 機制的 ER3、ER4 用的。另外這台乾淨的 5mx 用 `plpftp run` 開 Word、Sheet、Jotter 時，會跳出「Information: In use」，原因沒查，Enter 之後程式就關掉，所以這次沒能看到字真的送進文件；
- **Revo 的 `/G`（補測通過）**：乾淨的 `nvram/revo`，`\System\Fep\` 放 `DIME.FEP`、字表、`G7.BIN` 和 `DIME.CFG`（`/GG7.BIN`），沒有 `DIMEGLY.BIN`。DIMESET 之後開 Word：【正體倉頡】→ 按 a、空白鍵 →【選字】1日 2曰（7×7 字）→ 按 1 送出「¤é」。Revo 上沒有出現「In use」對話框；
- **Series 5（ER3）的 DIMEPOP 共用目錄和 `/G`（補測通過）**：乾淨的 `nvram/psion5`，`\Dime\` 只有 DIMEPOP，`\System\Fep\` 放字表、`G7.BIN`、`DIME.CFG`（`/GG7.BIN`）。按 Ctrl+Space 出現【正體倉頡】，按 a 顯示「日」，空白鍵列出【選字】1日 2曰，按 1 送出。序列埠 57600，個別檔案都在 100 KB 以內，一次傳完，只有 CANGJIE 分段傳；
- **「In use」對話框**：只在那台乾淨 5mx 上出現，Revo 和 Series 5 上沒有。5mx 當時 DIMEPOP 正在執行，可能和它有關，但沒有驗證，也沒有查；
- **存過檔的 NVRAM 重開後序列埠常常連不上**（OsariS、Revo 都遇到）：Remote link 對話框會停在存檔時的設定，要手動調，或乾淨重來；這是測試流程的限制，不是程式的問題。
- 重測的流程（要重做時照這個）：`rm -rf nvram/osaris`，傳 `DIME.CFG`、`DIMEJOIN.EXE`、`DIMEPOP.EXE`、`CANGJIE.DTB` 的 3 個分段、`CP950.DTB`、字檔到根目錄，執行 DIMEJOIN 接回 CANGJIE，再用 `plpftp` 的 `cp` 把字表、字檔、設定檔複製到 `System/Fep/`、DIMEPOP 複製到 `Dime/`，刪掉根目錄的副本。OsariS 序列埠約 400～1000 cps，整套約 25 分鐘；中途卡住就重開 ncpd，不要在已存檔的 NVRAM 上重開模擬器（連線會接不上，要乾淨的 `nvram/osaris`）。

## OsariS 的序列埠（補充，2026-12-17）
OsariS 的晶片（CL-PS7111）早就有完整的 UART，這次只補機器這一層：`osaris.cpp` 加上 bitbanger 和序列埠輪詢，做法和 Series 5、5mx 相同（`WIND_SERIAL_CPS`、`WIND_SERIAL_LINES`），補丁在 `mame-osaris-serial.patch`（要先套 `mame-osaris-cf.patch` 和 `mame-5mx-serial.patch`）。

實測（模擬的 OsariS，ROM 209，`MACHINE=osaris BIOS=209 SCRIPT=s5idle.txt BOOTWAIT=75 NCPDBAUD=115200 BAUD=28800 ./plpup.sh`）：
- plpftp 顯示「Connected to a Series 5 at 115200 baud」（OsariS 的序列協定自稱 Series 5），`devs` 列出 C:（Internal 7 MB）和 Z:（RomDrive 8 MB）；
- 上傳 DIME.CFG（81 位元組）和 CP950.DTB（82,516 位元組）成功，下載回來後用 `cmp` 比對完全相同；
- 還沒做：OsariS 上跑 DIMEPOP（它有 CF 卡可以放檔案，所以這條路徑一直都能用，序列埠只是多一個選擇）。

## 大檔「只收不送」：原因和解法（2026-12-22）

**現象**：Series 5、OsariS、5mx、Revo、618C 都一樣。封包遺失、又以不照順序的方式補送時，Psion 會逐漸不再回應，最後繼續收資料，但連 ACK 都不送。

會不會發生取決於封包遺失的次數，所以先前降低鮑率、分段傳都只是延後。

**解法**（`plpbridge.c`）：資料封包的重送由橋接負責，不轉送 ncpd 自己的重送；預設一次只送一個封包，等確認再送下一個（環境變數 `PLPBRIDGE_WINDOW`，預設 1）。這樣就不會有亂序封包。視窗大於 1 時，遺失後一次只補一個、依序補到追上為止。

| 測試 | 結果 |
|---|---|
| Series 5，1 MB 亂數單檔，視窗 4 | 傳完，1.5 KB/s，遺失 943 次都補回來；傳回比對相同 |
| Series 5，200 KB，視窗 1 / 2 | 6.5 / 4.6 KB/s，遺失 0 / 218 |
| 5mx，PHRASE.DTB 2.1 MB 單檔，視窗 1 | 傳完，4.5 KB/s，零遺失；傳回比對相同 |
| 618C，同一個工作階段連續傳約 3 MB | 傳完，6.8 KB/s，補送 1 次 |

所以不必再切段、用 DIMEJOIN 或存檔狀態重試（`plpckpt.sh`），直接 `plpftp put` 即可；下面和上面提到要分段的紀錄都是修正前的。Revo 和 OsariS 已在 2026-12-24 重測（見後面的「許氏、大檔、Revo 選字」）。

## 導入 DTRE 的修補後（2026-12-23）

- **5mx，DIMESET 廣播**：DIME.FEP 和 DIMESET 都放在 CF 卡，執行 `D:\Dime\DIMESET.EXE` 後不重開機，切到開機時就預先啟動的 Word，馬上出現【注音】，打「台灣」送出 Big5 正確。
- **618C（UniFEP，`/U`）**：檔名欄和內文輸入「台灣」正常；Backspace 一次刪一個字、沒有多刪（DtreOn 不存在，所以不補送按鍵）。
- 需要 DTREON 的部分（剪貼簿送字、一次刪掉整個漢字）是在 DTRE 那邊測的，這裡沒有 DTREON，沒有重測。

## 0.59：依 DTRE 的測試回報修正（2026-12-24）

DTRE 對話用 0.58 測了 A～E 組（5mx、Revo、618C，另有 Series 5、OsariS），下面是修正，都用 0.58 和 0.59 對照跑過：

| 問題 | 原因 | 5mx／OsariS 模擬器結果 |
|---|---|---|
| 底部列被別的程式蓋住 | 每個程式各有一條同層級的列（DTRE 提供修補） | 5mx：0.58 重現，0.59 正常 |
| 套了上述修補後，程式第一次到前景時沒有【注音】 | `NotifyOfGainingForeground` 不會被呼叫 | 5mx：Sheet、Jotter、Agenda 一切過去就顯示 |
| 切換程式時組字遺失 | 焦點先被清掉，只能送按鍵，`/U` 時丟了 8F | 5mx：0.58 的「台」少一個位元組，0.59 完整 |
| Sheet 儲存格直接打字不完整 | 第一個鍵才打開輸入欄，其餘位元組仍送按鍵 | 5mx（沒有 DTREON）：0.58 少一個位元組，0.59 完整 |
| ㄤ、ㄦ、ㄥ 和「、」打不出來 | Shift、Fn 被當成修飾鍵 | 5mx（DIME.FEP）、OsariS（DIMEPOP）：「中」「堂」「、」正確；5mx 的「而」「，」、Fn+2 加詞也正確 |
| Revo 的數字（Fn+字母）被當成加詞 | 同上 | 只有 host 測試（`eptest --symbols`） |

判斷位元組有沒有少：8F 在西文字型裡沒有寬度，看不出來；按兩次 Backspace，還剩 `å`（E5）就是三個位元組都在。
**沒測**：DTREON 執行時的結果（這裡沒有 DTRE 字型）。618C 上 DTREON 會和 UniFEP 重複疊印，要在 DTRE 處理。

## 618C：內建 UniFEP 的繁體中文機（2026-12-22）

`psion618c`，ROM V1.08(14)。開機就是繁體中文介面，文件以 UTF-8 儲存和顯示，DTRE 完成前可以當 EPOC 的顯示層測試環境。遠端連接預設就是「傳輸線 115200」，不用改設定：`MACHINE=psion618c BIOS=14 BAUD=115200 ./plpup.sh`，指令檔只要 `wait`。

**DIME.FEP 加 `/U` 測通**：`C:\System\Fep\` 放 DIME.FEP、DIME.CFG（`/U`、`/M`）、PHRASE.DTB、ASSOC.DTB、DIMEGLY.BIN，執行 DIMESET.EXE 後開文書處理：底部【注音】、右端【祐】；打 `w96j0` 加空白鍵、Enter，「台灣」在「名字」欄和內文都直接顯示成中文，聯想也正常（`fep-618c-word.png`）。
**沒測**：DIMEPOP `/U`、和 618C 自己的輸入法切換、螢幕鍵盤區。

- **FEP／DIMEPOP 互斥偵測（2026-12-18，程式已寫、驗證未完成）**：DIME.FEP 的 `ConstructL` 建立全域號誌 `DimeFepActive`（已存在就 `OpenGlobal`，失敗忽略），解構時關閉；DIMEPOP 啟動時、以及背景收到熱鍵時用 `OpenGlobal` 試開，開得到就讓位。ER5 SDK 編譯通過，DIME.FEP／DIMEPOP／DIMESET／DIMEJOIN 的 `.data`／`.bss` 仍是 0。**模擬器上還沒看到結果**：乾淨 5mx 上傳、整理好 `\System\Fep\`（記得要先用 DIMEJOIN 接好 CANGJIE.DTB，缺字表時 FEP 會安靜地不載入）後，因為 MAME 的觸控點擊沒反應、`plpftp run` 開的程式會跳「Not found」，無法穩定開出一個「新」的程式來載入 FEP；已經開著的程式不會載入 FEP。需要再試：乾淨開機、DIMESET 之後從 System 畫面用鍵盤開 Word，再執行 DIMEPOP。**不要在已登錄 FEP 的機器上刪除／覆蓋 DIME.FEP 再測**，狀態會壞。

- **倚天 26 鍵（`/K1`）在 Revo 上測通（2026-12-18）**：乾淨的 `nvram/revo`；`\System\Fep\` 放 `DIME.FEP`、`DIME.CFG`（`/K1`、`/GG7.BIN`）、`CP950.DTB`、`G7.BIN`，和一個只有單字的小 `PHRASE.DTB`（157 KB，每個讀音留 4 個高分單字，只為了縮短傳輸時間，不是出貨的字表）。DIMESET 後開 Word：底部【注音】；打 `g e` 組字區出現ㄐㄧ，空白鍵後出現「機」；打 `v u k` 得到「去」。「機」「去」都送進了文件（Revo 的 Word 用 Latin 字型，所以顯示成 Big5 位元組 ¾÷、¥h，和之前 Revo 的「日」=¤é 一樣）。截圖：`fep-revo-eten26.png`、`fep-revo-eten26-bar.png`。
- **許氏（`/K2`）當時還沒在模擬器上驗證（2026-12-24 已在 Revo 測過）**：換了 DIME.CFG 之後，已經開著的 Word 還是用開啟時讀的 `/K1`（FEP 只在載入時讀設定），必須開新的程式。但 Ctrl+E 關不掉 Word，`plpftp run` 開 Jotter 會跳「In use」，從 System 畫面開的又是同一個 Word，所以沒開成新程式。核心的許氏排列有 53 個單元測試和經 `dos_key` 的端對端測試，只是 EPOC 上的設定讀取（`/K2`）沒看到結果。
- **「Information: In use」這次在 Revo 也出現了**（用 `plpftp run Z:\System\Apps\Jotter\Jotter.app` 開程式時），所以不是 DIMEPOP 造成的，比較像是 `plpftp run` 開程式時的現象。

- **右端標記 `/M` 在 Revo 上測通（2026-12-18）**：乾淨的 `nvram/revo`，`DIME.CFG` 為 `/K1`、`/GG7.BIN`、`/M`，DIME.FEP 是加入 `/M` 後重建的版本。DIMESET 後開 Word，打 `g e`：底部【注音】ㄐㄧ，組字列最右邊出現 7×7 的「祐」（G7.BIN 有這個字，所以不需要退到「示右」）。截圖 `fep-revo-mark.png`、`fep-revo-mark-zoom.png`。Revo 的螢幕右下角被系統的電池圖示佔著，標記畫在它的正下方，沒有被蓋住。**沒測**：缺字退「示右」（EPOC 端）、DIMEPOP 的 `/M`、5mx／OsariS、版面換列時標記是否留在第一列。
- **DIMEPOP 的 `/M` 在 Revo 上測通（2026-12-18）**：乾淨的 `nvram/revo`，`C:\Dime\` 放 DIMEPOP.EXE、DIME.CFG（`/K1`、`/GG7.BIN`、`/M`）、CP950.DTB、G7.BIN、PHRASE.DTB，沒有 FEP。`plpftp run C:\Dime\DIMEPOP.EXE` 之後 `ps` 看不到它（它不是應用程式），但 Ctrl+Space（`chord Ctrl+Space`，大小寫要照 MAME 的鍵名）有反應：【注音】ㄐㄧ，最右邊出現 7×7 的「祐」。截圖 `dimepop-revo-mark.png`。第一次用 `Ctrl+SPACE`（全大寫）沒有反應，字母直接進了文件。
- **括號版標記在 Revo 上測通（2026-12-18）**：DIMEPOP、`/K1`、`/M`，打 `g e`：左邊【注音】ㄐㄧ，右邊【祐】（全形括號，7×7 字）。截圖 `dimepop-revo-brackets.png`。`/M2`（半形 [祐]）和 FEP 版沒有再在模擬器上看，只有 host 與 DOS 的測試。

## 許氏、大檔、Revo 選字（2026-12-24，MAME 模擬器，英文 ROM）

- **大檔（新版 plpbridge，57600 以下同前）**：Revo 一個工作階段傳完全部檔案，含 2,135,752 位元組的 PHRASE.DTB（513 秒），沒有重送。OsariS 上傳 516 秒正常；第一次讀回在 1,462,000 位元組斷線（unit disconnected），重開 ncpd 後 80 秒讀完，和原檔完全相同。斷線原因未查。
- **許氏 `/K2`（Revo，DIME.FEP，Jotter）**：`tidxm` 得「台灣」、聯想列出現；`jxl` 得「中」並可開選字。注意模擬腳本的「i」鍵名含 `+`，不能用 `chord`，要用 `type i`。
- **Revo 數字鍵選字**：這個 ROM 的數字鍵直接打數字，按 2 可選第二個候選字。Fn+2 是 `#`，Fn+W 只出 `w`，所以「Revo 的數字要按 Fn」在模擬器上不成立（實機未確認）。
- **修正：DIME.FEP 的 Ctrl+Space 不能切中英**。字元碼是 0，被當成不相關的鍵；改用掃描碼 `EStdKeySpace` 認。Revo 上修正前重現、修正後正常（切英文後列收起、`abc` 直接進文件，再切回）。Ctrl+Shift+Space 走同一段程式，沒有另外測（這次只載入一個輸入法）。5mx 沒有重測。

## 0.61：Agenda 週檢視直接打字（2026-12-24）

DTRE 對話用 0.59 複測時回報：週檢視沒開對話框就打字，字送不進去，開出的對話框收到原始按鍵。

- **原因**：週檢視沒有輸入欄，字以按鍵送出；第一個位元組開出強制回應的對話框，`SimulateKeyEventL` 到它關閉才回來。剩下的字卡住，「模擬中」旗標也一直開著，對話框裡的按鍵全部繞過輸入法。
- **修正**：旗標只放行模擬出來的那一個鍵；剩下的字由主動物件（`CDimeDrain`）在對話框的巢狀迴圈裡接手，有輸入欄後用 inline edit 一次送完。
- **驗證（5mx 模擬器，`/U`，沒有 DTREON）**：修正前對話框只收到第一個位元組；修正後「台灣」六個位元組完整，在對話框裡接著打字也經過輸入法。Sheet 直接打字、Word 正常。開 DTREON 的情況和其他機型沒有測。

## 0.62：DTREON 開著時，DIMEPOP 在 Agenda 週檢視打字（2026-12-24，DTRE 對話提供的修補）

- **問題**：週檢視直接打字開出對話框後，在裡面再打的漢字少了 `8F`、`81`、`8D` 等位元組，變成空白。
- **原因**：對話框若由 Ctrl+V 開出，Agenda 到它關閉前都占著剪貼簿檔，下一個字搬不動檔案，退回送按鍵，位元組被 Eikon 丟掉。
- **修正**：`PasteL` 先用按鍵送第一個位元組，其餘再貼上。只改 `DimePop.cpp`，DIME.FEP 和 DIMESET 的輸出完全相同。
- **DTRE 對話的驗證**：5mx、OsariS、Series 5、Revo 模擬器通過。
- **這裡的驗證（OsariS，0.61 和 0.62 對照）**：沒有 DTRE 字型，所以用只建立全域旗標 `DtreOn` 的小程式代替 DTREON。週檢視打「台灣」，在同一個對話框再打「不」「可」，然後從結尾用 ← 數位元組：0.61 的「不」「可」各少一個位元組，0.62 都是完整的 3 個。
- **沒測**：實機。

## Android 版 MAME（2026-12-24）

已編出 arm64 的 APK，在 Gemini PDA 上實測 OsariS 可載入、觸控可用。見 [`android/README.zh-TW.md`](android/README.zh-TW.md)。

## 送 MAME 上游的版本（2026-12-24）

`mame-upstream/` 是重寫過、準備送上游的修補（CF、序列埠六個，觸控螢幕一個）：序列埠改用 MAME 標準的 `rs232` 插槽（`-rs232 null_modem -bitb …`），不再用 `WIND_SERIAL_*` 環境變數。測試環境暫時仍用上面的 `mame-*.patch`。說明、限制與 MAME 的 AI 揭露規定見 [`mame-upstream/README.zh-TW.md`](mame-upstream/README.zh-TW.md)。

## 自動截圖的兩個陷阱（2026-12-26）

- `-nothrottle` 配 `-video none` 時，截圖可能是舊畫面。加 `-noautoframeskip -frameskip 0`。
- 模擬機的 RAM 存在 NVRAM，上一次停在哪個畫面，下一次就從那裡繼續。要能重現，每次用空的
  `-nvram_directory`。檔案對話框的 OK 用 `key {ENTER}` 比點螢幕可靠。
- 5mx 的 ROM 沒有 C 標準函式庫（STDLIB）：連 STDLIB 的程式會顯示「Cannot find program」。
