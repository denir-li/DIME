/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * uefime.c - UEFIME：DIME 的 UEFI 前端（開機服務驅動程式）
 *            UEFIME, the UEFI frontend of DIME (boot service driver)
 *
 * 在 UEFI Shell 用 `load uefime.efi` 載入後常駐：
 *   - 就地掛勾主控台的 ConIn：Shell 與其他程式讀到的是組好的字（UCS-2）；
 *   - 從 ConsoleInHandle 的 SimpleTextInputEx 讀原始按鍵（才有 Ctrl／Alt 狀態），
 *     轉成 BIOS 形式後交給 frontends/dos/doskey.c（和 DOS 版同一份按鍵對應）；
 *   - 組字列、候選字畫在 ConOut 的最後一列；
 *   - 字表、學習表從驅動程式所在目錄讀：PHRASE.DTB、ASSOC.DTB、UEFIME.CFG 列出的表格、
 *     DIME.USR；FONT.HPK（tools/mkhiifont.py 產生）會登錄成 HII 字型，讓主控台畫得出中文。
 * Loaded with `load uefime.efi`, it replaces gST->ConIn so that the Shell
 * and other programs read composed text, and draws the IME line on the last
 * row of ConOut.
 *
 * UEFIME.CFG：一行一個設定，`/N` 不載入注音、`/A` asdfghjkl; 選字、`/T` Shift+Space 切換，
 * 其他行是表格檔名（相對於驅動程式的目錄，依序掛上）。
 * ========================================================================== */
#include "efi.h"
#include "dime.h"
#include "doskey.h"
#include "efikey.h"
#include "dtre_console.h"           /* 取自 DTRE / from DTRE */

static EFI_SYSTEM_TABLE  *ST;
static EFI_BOOT_SERVICES *BS;
static EFI_HANDLE         self;
static EFI_SIMPLE_TEXT_INPUT_PROTOCOL    *orig;      /* 主控台的 ConIn（就地掛勾）/ hooked in place */
static EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *origex;
static EFI_INPUT_RESET    orig_reset;              /* 原本的函式與事件 / saved originals */
static EFI_INPUT_READ_KEY orig_read;
static EFI_EVENT          orig_wait, my_wait;
static EFI_FILE_PROTOCOL *dir_root;
static CHAR16 dir[260];                     /* 驅動程式所在目錄（以 \ 結尾）/ our directory */

static dime_env env;
static dime_ctx *ctx;
static dos_ime dos;
static struct { UINT8 *data; UINTN size; } tabs[DIME_MAX_TABLES];
static UINTN ntab;

static CHAR16 q[64];                        /* 送出的字 / committed characters */
static UINTN qh, qt;
static EFI_INPUT_KEY pend;
static int havepend;

/* clang 可能為結構複製產生 memcpy／memset 呼叫 / the compiler may emit these */
void *memcpy(void *d, const void *s, UINTN n)
{
    UINT8 *a = d; const UINT8 *b = s;
    while (n--) *a++ = *b++;
    return d;
}
/* 編譯器會呼叫的函式 / the compiler may call this */
void *memset(void *d, int v, UINTN n)
{
    UINT8 *a = d;
    while (n--) *a++ = (UINT8)v;
    return d;
}

#ifdef UEFIME_TEST
/* 測試用紀錄：每個原始按鍵與之後的組字列 / test log of raw keys and bars */
static CHAR16 tlog[65536];
static UINTN tlogn;
/* 測試紀錄 / test log */
static void tl_c(CHAR16 c) { if (tlogn + 1 < sizeof tlog / 2) tlog[tlogn++] = c; }
static void tl_hex(UINTN v, int digits)
{
    while (digits--) tl_c((CHAR16)"0123456789ABCDEF"[(v >> (4 * digits)) & 15]);
}
typedef struct { EFI_STATUS (EFIAPI *GetLog)(CHAR16 **, UINTN *); } UEFIME_TEST_PROTOCOL;
/* 給 tk.c 取測試紀錄的協定函式 / protocol function that hands the log to tk.c */
static EFI_STATUS EFIAPI get_log(CHAR16 **p, UINTN *n) { *p = tlog; *n = tlogn; return EFI_SUCCESS; }
static UEFIME_TEST_PROTOCOL testproto = { get_log };
static EFI_GUID test_guid = {0x8d0c9a3b,0x51e2,0x4c7a,{0x9b,0x4e,0x6d,0x69,0x6d,0x65,0x74,0x31}};
#endif

/* ============================ 字表讀取 / tables ============================ */
static int t_read(void *user, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void)user;
    if (t >= DIME_MAX_TABLES || !tabs[t].data || (UINTN)off + len > tabs[t].size) return -1;
    memcpy(dst, tabs[t].data + off, len);
    return 0;
}

/* 核心的 can_output 回呼 / the core's can_output callback */
static dime_bool t_can_out(void *user, dime_char32 c)
{
    (void)user;
    return c < 0x10000;                     /* ConIn 只能送 UCS-2 / UCS-2 only */
}

/* UCS-2 字串的接續與複製 / append and copy UCS-2 strings */
static void cat(CHAR16 *d, const CHAR16 *s) { while (*d) d++; while ((*d++ = *s++) != 0) ; }
static void cpy(CHAR16 *d, const CHAR16 *s) { while ((*d++ = *s++) != 0) ; }

/* 讀整個檔案（驅動程式目錄 + name）/ read a whole file from our directory */
static EFI_STATUS read_file(const CHAR16 *name, UINT8 **data, UINTN *size)
{
    CHAR16 path[300];
    EFI_FILE_PROTOCOL *f;
    UINTN got, cap = 1 << 16, n = 0;
    UINT8 *buf, *nb;
    EFI_STATUS s;
    if (!dir_root) return EFI_NOT_FOUND;
    if (name[0] == '\\') cpy(path, name); else { cpy(path, dir); cat(path, name); }
    s = dir_root->Open(dir_root, &f, path, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(s)) return s;
    if (EFI_ERROR(BS->AllocatePool(EfiBootServicesData, cap, (void **)&buf))) { f->Close(f); return EFI_OUT_OF_RESOURCES; }
    for (;;) {
        if (n == cap) {                     /* 加倍 / grow */
            if (EFI_ERROR(BS->AllocatePool(EfiBootServicesData, cap * 2, (void **)&nb))) {
                BS->FreePool(buf); f->Close(f); return EFI_OUT_OF_RESOURCES;
            }
            memcpy(nb, buf, n); BS->FreePool(buf); buf = nb; cap *= 2;
        }
        got = cap - n;
        s = f->Read(f, &got, buf + n);
        if (EFI_ERROR(s) || !got) break;
        n += got;
    }
    f->Close(f);
    *data = buf; *size = n;
    return EFI_SUCCESS;
}

static EFI_STATUS last_status;
static int last_attach;

/* 讀檔並掛上核心，失敗回傳 -1 / read a file and attach it, -1 on failure */
static int attach(const CHAR16 *name)
{
    if (ntab >= DIME_MAX_TABLES) return -1;
    last_status = read_file(name, &tabs[ntab].data, &tabs[ntab].size);
    last_attach = 0;
    if (EFI_ERROR(last_status)) return -1;
    last_attach = dime_attach(ctx, (dime_u16)ntab);
    if (last_attach < 0) { BS->FreePool(tabs[ntab].data); return -1; }
    ntab++;
    return 0;
}

/* ---- 學習表 DIME.USR / user dictionary ---- */
static void load_usr(void)
{
    UINT8 *d; UINTN n, off = 0;
    if (EFI_ERROR(read_file(u"DIME.USR", &d, &n))) return;
    while (off < n) {
        dime_u16 c = (dime_u16)(n - off > 4096 ? 4096 : n - off);
        dime_userdict_write(ctx, off, d + off, c);
        off += c;
    }
    dime_userdict_end(ctx);
    BS->FreePool(d);
}

/* 學習表有變動時寫回 DIME.USR / write DIME.USR back if the user dictionary changed */
static void save_usr(void)
{
    CHAR16 path[300];
    EFI_FILE_PROTOCOL *f;
    UINT8 b[256];
    dime_u32 off = 0;
    dime_u16 n;
    if (!dir_root || !dime_userdict_dirty(ctx) || !dime_userdict_bytes(ctx)) return;
    cpy(path, dir); cat(path, u"DIME.USR");
    if (EFI_ERROR(dir_root->Open(dir_root, &f, path,
                                 EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0))) return;
    while ((n = dime_userdict_read(ctx, off, b, sizeof b)) != 0) {
        UINTN w = n;
        f->Write(f, &w, b);
        off += n;
    }
    f->Close(f);
}

/* ============================ 組字列 / IME line ============================ */
/* 有載入 DTRE 時，組字列畫在它多留的一列，不會被捲走，寬字也不必切換；沒有就畫在 ConOut 最後一列
   With DTRE loaded the bar goes to the extra line it keeps; otherwise to the last row of ConOut. */
static DTRE_CONSOLE_PROTOCOL *dtre(void)
{
    static EFI_GUID g = DTRE_CONSOLE_PROTOCOL_GUID;
    DTRE_CONSOLE_PROTOCOL *p;
    return EFI_ERROR(BS->LocateProtocol(&g, 0, (void **)&p)) ? 0 : p;
}

/* 畫最後一列；有 DTRE 就交給它。游標和顏色畫完要還原 / draw the last row, or let DTRE do it; cursor and colours are restored */
static void draw_bar(void)
{
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *o = ST->ConOut;
    static dime_char32 cells[DOS_BARCELLS];
    static dime_u8 attr[DOS_BARCELLS];
    CHAR16 buf[DOS_BARCELLS * 2 + 4];
    UINTN cols = 80, rows = 25, k, n, used = 0, bn = 0, cur;
    INT32 col = o->Mode->CursorColumn, row = o->Mode->CursorRow, at = o->Mode->Attribute;
    BOOLEAN vis = o->Mode->CursorVisible;
    DTRE_CONSOLE_PROTOCOL *d = dtre();
    if (d) {
        const dime_char32 *m = 0;
        UINTN mn = dos.markcells ? dos_ime_mark(&dos, &m) : 0;
        n = dos_bar(&dos, cells, attr);
        d->SetBar(d, (const UINT32 *)cells, attr, n, (const UINT32 *)m, mn, DOS_A_MARK, DOS_A_BAR);
        return;
    }
    o->QueryMode(o, (UINTN)o->Mode->Mode, &cols, &rows);
    n = dos_bar(&dos, cells, attr);
    o->EnableCursor(o, 0);
    o->SetCursorPosition(o, 0, rows - 1);
    cur = 0x100;
    {
        UINTN wide = 0;
        for (k = 0; k <= n; k++) {
            UINTN w = k < n ? (cells[k] < 0x80 ? 1 : 2) : 0;
            if (k == n || attr[k] != cur || used + w >= cols || bn + 3 >= DOS_BARCELLS) {   /* 輸出 / flush */
                if (bn) { buf[bn] = 0; o->OutputString(o, buf); bn = 0; }
                if (k == n || used + w >= cols) break;
                if (attr[k] != cur) { cur = attr[k]; o->SetAttribute(o, cur); }
            }
            /* 寬字要用 WIDE_CHAR（FFF1h）切換，主控台才會佔兩格 / wide glyphs need WIDE_CHAR */
            if ((w == 2) != (wide == 1)) { buf[bn++] = w == 2 ? 0xFFF1 : 0xFFF0; wide = w == 2; }
            buf[bn++] = cells[k] < 0x10000 ? (CHAR16)cells[k] : 0xFFFD;
            used += w;
        }
        if (wide) { buf[0] = 0xFFF0; buf[1] = 0; o->OutputString(o, buf); }
    }
    o->SetAttribute(o, DOS_A_BAR);
    {   UINTN stop = cols - 1 - dos.markcells;     /* 右端標記前留空 / pad up to the mark */
        if (!dos.markcells || stop < used) stop = cols - 1;
        for (bn = 0; used < stop && bn < DOS_BARCELLS; used++) buf[bn++] = ' ';   /* 不寫最後一格（會捲動）/ the last cell would scroll */
        buf[bn] = 0;
        if (bn) o->OutputString(o, buf);
    }
    if (dos.markcells && used + dos.markcells < cols) {          /* 右端標記（/M）/ right-end mark */
        const dime_char32 *m;
        dime_u8 mn = dos_ime_mark(&dos, &m), i;
        bn = 0;
        {   int wd = 0;
            for (i = 0; i < mn; i++) {
                int w2 = m[i] >= 0x80;
                if (w2 != wd) { buf[bn++] = w2 ? 0xFFF1 : 0xFFF0; wd = w2; }
                buf[bn++] = (CHAR16)m[i];
            }
            if (wd) buf[bn++] = 0xFFF0;
            buf[bn] = 0;
        }
        o->SetAttribute(o, DOS_A_MARK);
        o->OutputString(o, buf);
    }
    o->SetAttribute(o, (UINTN)at);
    o->SetCursorPosition(o, (UINTN)col, (UINTN)row);
    o->EnableCursor(o, vis);
}

/* ============================ ConIn 包裝 / ConIn wrapper ==================== */
static int raw_key(EFI_KEY_DATA *kd)
{
    if (origex) return !EFI_ERROR(origex->ReadKeyStrokeEx(origex, kd));
    kd->KeyState.KeyShiftState = 0;
    return !EFI_ERROR(orig_read(orig, &kd->Key));
}

/* 取代 ConIn 的 ReadKeyStroke：先給佇列裡的字，再處理新按鍵 / replaces ConIn's ReadKeyStroke: queued text first, then new keys */
static EFI_STATUS EFIAPI my_read(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, EFI_INPUT_KEY *Key)
{
    EFI_KEY_DATA kd;
    (void)This;
    for (;;) {
        dime_u16 ax, r, n, k;
        dime_u8 sh;
        dime_char32 buf[16];
        if (qh != qt) { Key->ScanCode = 0; Key->UnicodeChar = q[qh]; qh = (qh + 1) & 63; return EFI_SUCCESS; }
        if (havepend) { *Key = pend; havepend = 0; return EFI_SUCCESS; }
        if (!raw_key(&kd)) return EFI_NOT_READY;
        if (!kd.Key.ScanCode && !kd.Key.UnicodeChar) continue;     /* 只有 shift 鍵 / partial */
        ax = efi_to_bios(kd.Key.ScanCode, kd.Key.UnicodeChar, kd.KeyState.KeyShiftState, &sh);
#ifdef UEFIME_TEST
        tl_c('K'); tl_c(' '); tl_hex(kd.Key.ScanCode, 4); tl_c(' '); tl_hex(kd.Key.UnicodeChar, 4);
        tl_c(' '); tl_hex(kd.KeyState.KeyShiftState, 8); tl_c('\n');
#endif
        r = ax ? dos_key(&dos, ax, sh) : 0;
        while ((n = dime_take_commit(ctx, buf, 16)) != 0)
            for (k = 0; k < n; k++)
                if (((qt + 1) & 63) != qh) { q[qt] = buf[k] < 0x10000 ? (CHAR16)buf[k] : 0xFFFD; qt = (qt + 1) & 63; }
        draw_bar();
#ifdef UEFIME_TEST
        {
            dime_char32 cells[DOS_BARCELLS];
            dime_u16 bn = dos_bar(&dos, cells, 0), j;
            tl_c('B'); tl_c(' ');
            for (j = 0; j < bn; j++) tl_c(cells[j] < 0x10000 ? (CHAR16)cells[j] : 0xFFFD);
            tl_c('\n');
        }
#endif
        if (!(r & DIME_R_CONSUMED)) {
            if (qh == qt) { *Key = kd.Key; return EFI_SUCCESS; }
            pend = kd.Key; havepend = 1;    /* 字先送，鍵排在後面 / text first, then the key */
        }
        if (dime_userdict_dirty(ctx) && qh != qt) {
            EFI_TPL t = BS->RaiseTPL(TPL_HIGH_LEVEL);
            BS->RestoreTPL(t);
            if (t <= TPL_CALLBACK) save_usr();              /* 學到新詞就存 / persist learning */
        }
        if (qh == qt && !havepend) return EFI_NOT_READY;    /* 輸入法用掉了 / consumed */
    }
}

/* 取代 ConIn 的 Reset：同時清掉組字 / replaces ConIn's Reset, also dropping the composition */
static EFI_STATUS EFIAPI my_reset(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, BOOLEAN ext)
{
    (void)This;
    qh = qt = 0; havepend = 0;
    dime_reset(ctx);
    return orig_reset(orig, ext);
}

/* WaitForKey：自己有字，或原本的裝置有鍵，就觸發 / signal when we or the device have a key */
static void EFIAPI wait_notify(EFI_EVENT ev, void *c)
{
    (void)c;
    if (qh != qt || havepend) { BS->SignalEvent(ev); return; }
    if (!EFI_ERROR(BS->CheckEvent(origex ? origex->WaitForKeyEx : orig_wait))) BS->SignalEvent(ev);
}

/* 就地掛勾：直接換掉主控台 ConIn 協定的函式指標與 WaitForKey。不換 gST->ConIn 指標，
   因為 Shell 每執行完一個指令都會把 gST->ConIn 還原成它記住的值。
   Hook in place: the Shell restores the gST->ConIn pointer after every
   command, so the console's protocol itself is patched. */
static void hook(int on)
{
    EFI_TPL t = BS->RaiseTPL(TPL_NOTIFY);
    if (on) {
        orig->Reset = my_reset; orig->ReadKeyStroke = my_read; orig->WaitForKey = my_wait;
    } else {
        orig->Reset = orig_reset; orig->ReadKeyStroke = orig_read; orig->WaitForKey = orig_wait;
    }
    BS->RestoreTPL(t);
}

/* Shell 的 unload：存檔並拆掉掛勾 / the Shell's unload: save and unhook */
static EFI_STATUS EFIAPI unload(EFI_HANDLE h)
{
    (void)h;
    if (orig->ReadKeyStroke != my_read) return EFI_UNSUPPORTED;   /* 後面還有人掛勾 / hooked again */
    save_usr();
    hook(0);
    { DTRE_CONSOLE_PROTOCOL *d = dtre(); if (d) d->SetBar(d, 0, 0, 0, 0, 0, 0, 0); }
    BS->CloseEvent(my_wait);
    return EFI_SUCCESS;
}

/* ============================ 設定與載入 / setup ============================ */
/* 驅動程式所在目錄：FilePath 可能分成好幾個檔案路徑節點（例如 "\EFI\BOOT" 和 "UEFIME.EFI"），
   全部接起來再取最後一個 \ 之前的部分。
   The driver's directory.  FilePath may come in several nodes, such as "\EFI\BOOT" and "UEFIME.EFI": join them
   all and keep what precedes the last backslash. */
static void find_dir(EFI_LOADED_IMAGE_PROTOCOL *li)
{
    static EFI_GUID fsg = EFI_SIMPLE_FILE_SYSTEM_GUID;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs;
    EFI_DEVICE_PATH *dp = li->FilePath;
    UINTN k, n = 0, last = 0;
    dir[0] = '\\'; dir[1] = 0;
    if (!li->DeviceHandle || EFI_ERROR(BS->HandleProtocol(li->DeviceHandle, &fsg, (void **)&fs))) return;
    if (EFI_ERROR(fs->OpenVolume(fs, &dir_root))) { dir_root = 0; return; }
    while (dp && !(dp->Type == 0x7F && dp->SubType == 0xFF)) {
        UINTN len = dp->Length[0] | (UINTN)dp->Length[1] << 8;
        if (len < 4) break;
        if (dp->Type == 4 && dp->SubType == 4) {
            CHAR16 *p = (CHAR16 *)((UINT8 *)dp + 4);
            if (n && dir[n - 1] != '\\' && p[0] != '\\' && n + 1 < sizeof dir / 2) dir[n++] = '\\';
            for (k = 0; k < (len - 4) / 2 && p[k] && n + 1 < sizeof dir / 2; k++) dir[n++] = p[k];
        }
        dp = (EFI_DEVICE_PATH *)((UINT8 *)dp + len);
    }
    for (k = 0; k < n; k++) if (dir[k] == '\\') last = k + 1;
    if (!last || dir[0] != '\\') { dir[0] = '\\'; last = 1; }
    dir[last] = 0;
}

/* 有 FONT.HPK 就登錄成 HII 字型 / register FONT.HPK as an HII font if present */
static void load_font(void)
{
    static EFI_GUID hg = EFI_HII_DATABASE_GUID;
    EFI_HII_DATABASE_PROTOCOL *hii;
    UINT8 *d; UINTN n;
    void *h;
    if (dtre()) return;                         /* DTRE 已登錄自己的字型 / DTRE registers its own font */
    if (EFI_ERROR(read_file(u"FONT.HPK", &d, &n))) return;
    if (!EFI_ERROR(BS->LocateProtocol(&hg, 0, (void **)&hii))) hii->NewPackageList(hii, d, self, &h);
}

/* UEFIME.CFG（UTF-8 或 ASCII）/ the configuration file */
static void config(int *phrase, int *asdf, int *shiftsp, int *bpmflay, int *mark, CHAR16 names[DIME_MAX_TABLES][64], UINTN *nn)
{
    UINT8 *d; UINTN n, i = 0;
    *nn = 0;
    if (EFI_ERROR(read_file(u"UEFIME.CFG", &d, &n))) return;
    while (i < n) {
        CHAR16 line[64];
        UINTN k = 0;
        while (i < n && (d[i] == '\r' || d[i] == '\n' || d[i] == ' ' || d[i] == '\t')) i++;
        while (i < n && d[i] != '\r' && d[i] != '\n') { if (k < 63) line[k++] = d[i]; i++; }
        while (k && (line[k - 1] == ' ' || line[k - 1] == '\t')) k--;
        line[k] = 0;
        if (!k || line[0] == '#') continue;
        if (line[0] == '/' && k == 3 && (line[1] | 0x20) == 'k' && line[2] >= '0' && line[2] <= '2') {
            *bpmflay = line[2] - '0';                 /* /K0 大千、/K1 倚天 26、/K2 許氏 / Bopomofo layout */
        } else if (line[0] == '/' && k == 3 && (line[1] | 0x20) == 'm' && line[2] == '2') {
            *mark = 2;                              /* /M2：半形 [祐] / half width */
        } else if (line[0] == '/' && k == 2) {
            CHAR16 c = line[1] | 0x20;
            if (c == 'n') *phrase = 0;
            else if (c == 'a') *asdf = 1;
            else if (c == 't') *shiftsp = 1;
            else if (c == 'm') *mark = 1;
        } else if (*nn < DIME_MAX_TABLES) cpy(names[(*nn)++], line);
    }
    BS->FreePool(d);
}

/* 載入：讀設定與字表、掛勾 ConIn、常駐 / load settings and tables, hook ConIn, stay resident */
EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st)
{
    static EFI_GUID lig = EFI_LOADED_IMAGE_GUID, exg = EFI_SIMPLE_TEXT_INPUT_EX_GUID;
    EFI_LOADED_IMAGE_PROTOCOL *li;
    CHAR16 names[DIME_MAX_TABLES][64];
    UINTN nn, k;
    int phrase = 1, asdf = 0, shiftsp = 0, bpmflay = 0, mark = 0;
    void *mem;
    ST = st; BS = st->BootServices; self = image;

    if (EFI_ERROR(BS->HandleProtocol(image, &lig, (void **)&li))) return EFI_UNSUPPORTED;
    find_dir(li);
    env.read = t_read;
    env.can_output = t_can_out;
    if (EFI_ERROR(BS->AllocatePool(EfiBootServicesData, dime_ctx_size(), &mem))) return EFI_OUT_OF_RESOURCES;
    ctx = dime_init(mem, dime_ctx_size(), &env);
    config(&phrase, &asdf, &shiftsp, &bpmflay, &mark, names, &nn);
    if (phrase) {
        if (attach(u"PHRASE.DTB") < 0) {
            CHAR16 m[40];
            UINTN j = 0, v = (UINTN)(last_status & 0xFF), a = (UINTN)(-last_attach);
            ST->ConOut->OutputString(ST->ConOut, u"UEFIME: cannot load ");
            ST->ConOut->OutputString(ST->ConOut, dir);
            ST->ConOut->OutputString(ST->ConOut, u"PHRASE.DTB (EFI status ");
            m[j++] = (CHAR16)('0' + v / 10); m[j++] = (CHAR16)('0' + v % 10);
            m[j++] = ','; m[j++] = ' '; m[j++] = 'd'; m[j++] = 'i'; m[j++] = 'm'; m[j++] = 'e'; m[j++] = ' ';
            m[j++] = '-'; m[j++] = (CHAR16)('0' + a % 10); m[j++] = ')'; m[j++] = '\r'; m[j++] = '\n'; m[j] = 0;
            ST->ConOut->OutputString(ST->ConOut, m);
            return EFI_NOT_FOUND;
        }
        attach(u"ASSOC.DTB");
        load_usr();
    }
    for (k = 0; k < nn; k++)
        if (attach(names[k]) < 0) {
            ST->ConOut->OutputString(ST->ConOut, u"UEFIME: cannot load ");
            ST->ConOut->OutputString(ST->ConOut, names[k]);
            ST->ConOut->OutputString(ST->ConOut, u"\r\n");
        }
    if (!dime_engine_count(ctx)) return EFI_NOT_FOUND;
    load_font();

    dos_ime_init(&dos, ctx);
    dos.big5ui = (dime_u8)phrase;
    if (asdf) dos_ime_set_asdf(&dos);
    dos_ime_set_layout(&dos, (dime_u8)bpmflay);
    dos_ime_set_mark(&dos, mark, t_can_out, 0);
    if (shiftsp) dos.togmask = 0x03;

    orig = ST->ConIn;
    if (EFI_ERROR(BS->HandleProtocol(ST->ConsoleInHandle, &exg, (void **)&origex))) origex = 0;
    orig_reset = orig->Reset; orig_read = orig->ReadKeyStroke; orig_wait = orig->WaitForKey;
    if (EFI_ERROR(BS->CreateEvent(EVT_NOTIFY_WAIT, TPL_NOTIFY, wait_notify, 0, &my_wait)))
        return EFI_OUT_OF_RESOURCES;
    hook(1);
    li->Unload = unload;
#ifdef UEFIME_TEST
    {
        EFI_HANDLE h = image;
        BS->InstallProtocolInterface(&h, &test_guid, 0, &testproto);
    }
#endif
    draw_bar();
    ST->ConOut->OutputString(ST->ConOut, u"UEFIME (DIME) loaded. Ctrl+Space or F12: Chinese/English; "
                                         u"Ctrl+Shift+Space or F11: next input method.\r\n");
    return EFI_SUCCESS;
}
