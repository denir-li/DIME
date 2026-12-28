<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 漢字轉碼

[English](CONV.md) | **正體中文**

## 使用
```
make sources conv                              # build/dimeconv, build/conv/*.DCT
export DIMECONV=build/conv                     # 表格的位置；預設在程式旁邊
dimeconv -f big5 -t utf8 old.txt new.txt       # Big5 -> UTF-8
dimeconv -c s2t < simplified.txt               # 簡 -> 繁（台灣字形）/ simplified -> traditional
dimeconv -f gbk -t big5 -c s2t a.txt b.txt     # 編碼和字形一起轉
```
DOS 版的參數也可以寫成 `/F:BIG5 /T:UTF8 /C:S2T`。不加參數會列出說明。

| 參數 | 說明 |
|---|---|
| `-f`、`-t` | `utf8 utf16 utf16be big5 gbk gb2312 sjis eucjp cp949 euckr hannom`，也接受 `950`、`cp936` 等字碼頁編號。`-t` 預設 utf8 |
| `-c` | `s2t t2s`（簡繁）、`t2j j2t`（繁體與日文新字體）、`s2j j2s`（簡體與日文） |
| `-x` | 目標編碼沒有的字寫成 `&#x4E2D;`，否則寫成 `?` |
| `-b` | 輸出 UTF-8／UTF-16 時加上 BOM |
| `-m` | 表格留在磁碟上：慢，但只要很少記憶體（DOS 記憶體不夠時會自動這樣做） |
| `-d` | 表格目錄；其次看環境變數 `DIMECONV`，再其次是程式所在的目錄 |

- 沒有 `-f` 時只認 UTF-8 和有 BOM 的 UTF-16，**不猜** Big5 或 GB，免得猜錯毀掉檔案。
- 結束碼：0 全部轉換；1 有字轉不過去或輸入有錯（數量印在 stderr）；2 沒有執行。
- 輸入和輸出不能是同一個檔。

## EPOC：DIMECONV.EXE
EPOC 沒有命令列，所以執行後逐項詢問：輸入檔、來源編碼（直接按 Enter 認 UTF-8／UTF-16）、
目標編碼、字形轉換、輸出檔（直接按 Enter 是 `原名-out.副檔名`）。沒寫磁碟代號的檔名放在程式所在目錄。
`.DCT` 依序在程式所在目錄、`D:\DIME\`、`C:\DIME\`、`D:\System\Fep\`、`C:\System\Fep\` 尋找。
在模擬的 Series 5mx 上，簡→繁再轉 Big5 的結果和電腦版逐位元組相同。

## Palm OS：DimePad 的 Convert 選單
- 轉換的是記事本裡的文字。要轉換別的程式的文字：在那邊複製，到 DimePad 用 Paste，轉換後 Copy All。
- 表格是 `make palm-pdb` 產生的 `S2T.PDB`、`T2S.PDB`、`T2J.PDB`、`J2T.PDB`；用到才開。
- 雙位元組版（沒有 DTRE 的 UTF-8）貼上中文要裝對應的字碼表（`BIG5.PDB`；GBK 等依偏好的字碼頁）。
  這種版本顯示不了、也複製不出字碼頁以外的字，例如 Big5 機器上「繁→簡」的簡體字，會提示幾個字遺失。
- 記事本最多 2048 個單位，放不下的部分也算在遺失字數裡。

## 編碼的細節
- Big5 是 cp950；C6A1–C8D3（假名、俄文字母、圈號、部首）照**倚天**的排法（`tools/big5.py`，和 DIME 的輸入相同）。
- 造字區 FA40–FEFE 對到 U+E000–E310，見 [USER-CHARS.md](USER-CHARS.zh-TW.md)。
- `gb2312` 和 `euckr` 讀取時接受 GBK 和 CP949，寫出時只用標準的字。
- 各編碼對「·、～、—、－、￥」等符號用了不同的 Unicode，找不到時會用長得一樣的那個代替。
- EUC-JP 的三位元組（JIS X 0212）不支援。

## 字形轉換
「发」可以是「發」或「髮」，單看一個字無法決定。做法是把文字切成詞，每個詞和單字都有代價
（-log 機率，來自小麥注音的詞頻），取總代價最小的切法。OpenCC 的詞也一起收，沒有詞頻的當作出現一次。

表格只留「較短的詞推不出來」的詞：8,411 個，S2T 整張表約 230 KB。

**準確度**：以 Universal Dependencies 的 Chinese GSD 語料（4,997 句，繁簡對照）測，
有多種寫法的字約 98.6% 正確；只看單字最常見的寫法則約 96.2%。

- 還是會錯的：里／裡、它／牠、布／佈、周／週、松／鬆，以及人名地名。重要的文件請校對。
- 只換字，不換用詞：「软件」變成「軟件」，不是「軟體」。
- `s2t` 的輸入應該是簡體；拿繁體再轉一次可能改掉原本正確的字。
- `t2j` 是逐字換成新字體，不是翻譯；`s2j`、`j2s` 分兩步，中間經過繁體。

## 核心 API
`core/include/dime_conv.h`。不配置記憶體、不呼叫平台 API；表格透過回呼讀取，一次最多 64 位元組，
所以可以放在 ROM、檔案或 far 記憶體。`dime_conv` 約 3 KB。

```
dime_cv_open(&t, read, user, size);
dime_conv_init(&c, DIME_CV_UTF8, 0, DIME_CV_TABLE, &big5, out, user);
dime_conv_script(&c, &t);                       /* 最多兩段 */
dime_conv_write(&c, bytes, n);                  /* 可以切在任何地方 */
dime_conv_end(&c);                              /* c.chars, c.bad, c.lost */
```

## 表格格式（.DCT）
一律小端序，用位元組組合，所有平台共用同一份檔案。

| 位移 | 內容 |
|---|---|
| 0 | `DIMECNV1` |
| 8 | 種類：1 字碼、2 字形；9 保留 |
| 10 | u16 字碼頁編號 |
| 12 | u32 檔案大小 |
| 16 | 查表 A：u32 索引位移、u32 頁位移、u16 索引數、u16 頁數、u8 值的寬度（2 或 3）、3 保留 |
| 32 | 字碼：查表 B（格式同上）。字形：u32 紀錄位移、u32 詞位移、u16 紀錄數 |

- 查表：`索引[鍵 >> 6]` 是頁號（u16，0 表示整頁空白，其餘從 1 起算），頁內以 `鍵 & 63` 取值，0 表示沒有。
- 字碼表：A 是字碼到 Unicode，B 是 Unicode 到字碼。
- 字形表：A 是字到紀錄編號（從 1 起算）。沒有紀錄的字不會變，也不在任何詞裡，所以是斷點。
- 紀錄 8 位元組：u24 預設寫法、u16 單字代價、u24 詞清單的位移（0 表示沒有）。
- 詞清單：u8 字數（0 結束）、u16 代價、第二字起的原字（u16）、轉換結果（u16）。長的在前。

## 測試
`make test-conv`：每個字碼和 Python 的編碼比對、字形和 `tools/mkconv.py` 的參考實作比對、例句、
損壞表格（ASan/UBSan）。DOS 版用 `make dosconv` 建置，在 QEMU 的 FreeDOS 上和電腦版逐位元組比對過。
