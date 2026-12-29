<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的 AlphaSmart NEO 前端

[English](README.md) | **正體中文**

在 AlphaSmart NEO、NEO 2 的原廠系統上用注音寫中文的 SmartApplet。有自己的編輯器和八個檔案；不會改變 AlphaWord。顯示用 [DTRE](https://github.com/denir-li/dtre) 的 NEO 前端。

> 已在 NEO 實機（System 3.2）上使用，並在 MAME 執行原廠韌體（System 3.15，NEO 2 機型）驗證，見[測試](#測試)。

## 畫面

![注音輸入列：打到「入」的ㄖㄨ](../../docs/images/neo-compose.png)

*注音輸入列：打到「入」的ㄖㄨ（MAME 模擬器）*

![選字](../../docs/images/neo-candidates.png)

*選字（MAME 模擬器）*

![送出後的聯想詞，按 ↓ 選](../../docs/images/neo-associations.png)

*送出後的聯想詞，按 ↓ 選（MAME 模擬器）*

以上都是 MAME 模擬器執行原廠韌體（System 3.15）的畫面，不是實機；字型是夜照飛 12。

## 安裝

| 檔案 | 大小 | |
|---|---|---|
| `DimeEdit.OS3KApp` | 29 KB | 編輯器 |
| `DimeDict.OS3KApp` | 410 KB | 詞庫；或者改裝 218 KB 的 `DimeDict1.OS3KApp`，只有單字，常要自己選字 |
| `DimeAssoc.OS3KApp` | 245 KB | 聯想詞，可以不裝 |
| `DtreFont12.OS3KApp` | 336 KB | 字型，來自 DTRE；其他大小也可以 |

合計約 1,020 KB，`neotools info` 的 `free_rom` 要比這個大。出廠時的 NEO 約剩 750 KB，有兩種裝法：

- **保留所有原廠 applet**：用 `LIMIT=327680` 建置較小的詞庫，不裝聯想詞，合計約 693 KB。
- **拿掉英文拼字檢查和同義詞庫**：移除 applet 不會釋放空間，要全部清掉再重裝。先用 `neotools applets fetch` 備份每一個 applet，再執行 `neosetup.py 備份目錄`；它會先確認備份齊全，每裝一個就核對。清空也會刪掉文件，先用 `neoget.py` 取出來。

先備份文件，再用 `neotools applets install 檔名` 逐一安裝，不需要更新系統 ROM。之後從 Applets 選單開啟 **DIME Chinese Editor**。詞庫、聯想詞和字型是隱藏的 applet。

## 操作

| 按鍵 | 作用 |
|---|---|
| Ctrl+Space | 切換中文、英數 |
| Ctrl+L | 換鍵盤排列：大千、倚天 26 鍵、許氏 |
| Ctrl+K | 選字鍵換成 `asdfghjkl;` 或數字；用字母時數字也有效 |
| Ctrl+A | 聯想詞開關 |
| Ctrl+F | 換字型（有裝的） |
| File 1～File 8 | 換檔案 |
| Home、End | 列首、列尾；加 Ctrl 是文件開頭、結尾 |

中文模式：

| 按鍵 | 作用 |
|---|---|
| Space | 一聲；沒有輸入中的注音時選字 |
| ↓ | 選字；輸入列顯示聯想詞時，選聯想詞 |
| Enter | 送出組字；沒有組字時換行 |
| ←、→ | 在組字裡移動，選字會選游標後面的字（在最後時選前一個） |
| Esc | 取消 |
| Shift+字母、Caps Lock | 直接打英文 |

- **選字時**：數字鍵（或 `asdfghjkl;`）選字，Space、→、↓ 下一頁，←、↑ 上一頁，Enter 選第一個，Esc、Backspace 取消。
- **聯想詞**：按 Enter 送出後列在最底一列。不選就繼續打字，其他按鍵都照常。選了會接著列出下一批。
- **標點**：Shift+`,` `.` `/` `;` `1` `'` 是 ，。？：！、，Shift+`9` `0` 是（），`[` `]` 是「」，`{` `}` 是『』，`\` 是、。倚天和許氏排列時 `,` `.` 也是，。

每次編輯都直接寫進系統的檔案，不需要存檔。選過的字會記住，下次優先。

## 取出文件

文件是 UTF-8。接上 USB，用 `neoget.py` 存成 `neo1.txt` 到 `neo8.txt`：

```sh
pip install neotools
python3 frontends/neo/neoget.py 目錄
```

## 建置

需要 [Betawise](https://github.com/betawise/betawise) SDK 和它自己的工具鏈，以及 DTRE 的原始碼。

```sh
make sources
make -C frontends/neo BETAWISE=<betawise> DTRE=<dtre>
```

輸出在 `build/neo/`。`LIMIT=位元組` 改變詞庫大小。NEO 放不下完整詞庫（2.1 MB），所以單字全留，詞依詞頻取到上限。40 句、661 字的測試句，不選字直接打的正確率：

| 詞庫 | 正確 |
|---|---|
| 完整（2.1 MB） | 97% |
| 400 KB（預設） | 95% |
| 320 KB | 93% |
| 只有單字（218 KB） | 73% |

## 已知限制

- 沒有選取、複製與貼上。
- 聯想詞只看最後一個字。
- 學過的詞、鍵盤排列、選字鍵和其他設定只放在 applet 的記憶體裡，安裝或移除 applet 後會清掉。文件不受影響。
- AlphaWord 的檔案和這裡的檔案互不相通。

## 測試

```sh
python3 tests/neo/check.py --mame <mame> --cab <dir> --font DtreFont12.OS3KApp
```

在 MAME（betawise/mame 的 `alphasmart` 分支）執行原廠韌體，逐鍵操作後檢查記憶體裡的文件：

- 用注音打 40 句，和另外寫的選詞程式比對；關機再開，內容還在。
- 隨機編輯，每組 1,500 個動作，包括選聯想詞、換選字鍵，內容和游標與 Python 模型比對。

組字滿 20 個字時，每按一鍵最慢約 0.15 秒更新畫面，平常約 0.05 秒（MAME 的 NEO）。

實機：NEO（System 3.2）上用 neotools 0.3.6 和 `neosetup.py` 清空重裝，注音輸入、選字、聯想詞、換選字鍵和 `neoget.py` 都正常，關機再開文字還在。用到的系統呼叫在 System 3.01 就有，其他版本應該也能用，但還沒有執行過。

還沒測過：記憶體用盡、System 3.2 和 3.15 以外的版本。
