<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 參與貢獻 / Contributing

## 簽署 / Sign-off（DCO）
每個 commit 都要有 `Signed-off-by:`（`git commit -s`），表示你同意 [DCO](DCO) 的聲明。
Every commit needs a `Signed-off-by:` line (`git commit -s`) certifying the [DCO](DCO).

## 授權 / License
- 貢獻以 `Apache-2.0 OR BSD-2-Clause-Patent` 授權；新檔案開頭請加 SPDX 標頭；不能加標頭的檔案列在 `REUSE.toml`，用 `reuse lint` 檢查。
  Contributions are dual-licensed as above; start every new file with the SPDX line, or list it in
  `REUSE.toml` if it cannot hold one; check with `reuse lint`.
- 不要複製授權不相容的程式碼或資料（例如 GPL 的輸入法）；只參考概念時請寫進 `NOTICE`。
  Do not copy code or data under incompatible licenses; record idea-only references in `NOTICE`.
- 字型、ROM、轉好的第三方字表不要提交；`data/` 只放小型、授權相容而且寫明來源的資料。
  Do not commit fonts, ROM images or converted third-party tables; `data/` is only for small files
  with a compatible licence and a stated source.

## 核心規則 / Core rules（`core/`）
- 不呼叫平台 API、不用 `malloc`、狀態全放在 context 結構、沒有可寫的全域變數。
  No platform APIs, no `malloc`, all state in the context struct, no writable globals.
- 內部用 UTF-32、固定寬度型別，要能用 Open Watcom 16-bit 編譯（`make watcom`）。
  UTF-32 internally, fixed-width types, must build with 16-bit Open Watcom.

## 註解與文件 / Comments and documentation
- 註解用正體中文和英文各寫一次，內容要相同：短的寫在同一行，以 ` / ` 分開；長的先中文、後英文。說明目的、限制和單位，不要重述程式碼。
  Write comments in Traditional Chinese and in English, saying the same thing: short ones on one line separated by ` / `, longer
  ones Chinese first, then English. Explain purpose, limits and units rather than repeating the code.
- 文件有兩份：`X.md`（英文）和同一目錄的 `X.zh-TW.md`（正體中文）。改了一份也要改另一份。截圖放在 `docs/images/`。
  Documents come in pairs, `X.md` (English) and `X.zh-TW.md` beside it: keep them in step.  Screenshots go in `docs/images/`.

## 送出前 / Before sending
    make sources                    # 下載固定版本的字表來源（一次就好）/ once
    make test test-bpmf watcom        # watcom 需要 Open Watcom / needs Open Watcom

需要 git、python3、make、C 編譯器。另外：`test-dos` 要 `pip install unicorn`、nasm 和 Open Watcom；`fonts` 要
`pip install fonttools` 和 GNU Unifont（fonts-unifont）；含 Mozc 的測試先執行 `make sources-all tables-mozc`，沒有就略過。
Extras: `test-dos` needs unicorn, nasm and Open Watcom; `fonts` needs fonttools and GNU Unifont; tests with the
Mozc table are skipped unless you run `make sources-all tables-mozc`.

有改到某個前端時，另外執行對應的 `test-*` 目標。Run the matching `test-*` target for any frontend you touch.
