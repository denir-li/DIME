// SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
// ==========================================================================
// DimeConv.cpp - 漢字轉碼（EPOC，問答式）/ text conversion on EPOC, by asking
//
// EPOC 沒有命令列，執行後逐項詢問：輸入檔、來源編碼、目標編碼、繁簡／新字體轉換、輸出檔。
// 只用 EPOC 原生 API：ROM 裡不一定有 C 標準函式庫（STDLIB）。轉碼本身和其他平台
// 一樣，是 core/src/dime_conv.c；表格是同一批 .DCT。
// EPOC has no command line, so it asks.  Native API only, because the C library (STDLIB)
// is not in every ROM.  The conversion is core/src/dime_conv.c with the same .DCT tables.
//
// 表格依序在程式所在目錄、\DIME\、\System\Fep\（D: 和 C:）尋找。
// Tables are looked for in the program's directory, \DIME\ and \System\Fep\ on D: and C:.
// ==========================================================================
#include <e32base.h>
#include <e32cons.h>
#include <f32file.h>
extern "C" {
#include "dime_conv.h"
}

#define NTAB 4
#define NBLK 8
#define IOBUF 4096

struct TSrc {
    RFile file;
    TUint8* mem;            // 讀進記憶體的那一段，沒有就是 0 / the part in memory, or 0
    TUint32 lo, hi;
};

static CConsoleBase* con;
static RFs fs;
static dime_cv_table tab[NTAB];
static TSrc src[NTAB];
static int ntab;
static TUint8 blk[NBLK][512];
static struct { TSrc* s; TUint32 no; TInt len; } blkid[NBLK];
static dime_conv cv;
static TUint8 ibuf[IOBUF], obuf[IOBUF];
static TInt olen, werr;
static RFile fin, fout;
static TFileName self;

// 顯示錯誤並結束 / report an error and leave
static void Fail(const TDesC& a, const TDesC& b)
{
    con->Printf(_L("\nError: %S %S\n"), &a, &b);
    User::Leave(KErrGeneral);
}

// ---- 表格 / tables ----
static TInt ReadBlock(TSrc* s, TUint32 off, TUint8* buf, TInt n)
{
    while (n) {
        TUint32 no = off >> 9;
        TInt at = off & 511, k = 512 - at, b = (TInt)((no ^ (TUint32)(s - src) * 3) % NBLK);
        if (blkid[b].s != s || blkid[b].no != no) {
            TPtr8 p(blk[b], 512);
            blkid[b].s = 0;
            if (s->file.Read((TInt)(no << 9), p, 512) != KErrNone) return 0;
            blkid[b].len = p.Length();
            blkid[b].s = s; blkid[b].no = no;
        }
        if (k > n) k = n;
        if (at + k > blkid[b].len) return 0;
        Mem::Copy(buf, blk[b] + at, k);
        buf += k; off += k; n -= k;
    }
    return 1;
}

// dime_cv_table 的 read 回呼：記憶體裡有就複製，否則讀檔 / read callback: from memory if loaded, else from the file
static int ReadTable(void* user, dime_u32 off, void* buf, dime_u16 n)
{
    TSrc* s = (TSrc*)user;
    if (!s->mem) return ReadBlock(s, off, (TUint8*)buf, n);
    if (off < s->lo || off > s->hi || n > s->hi - off) return 0;
    Mem::Copy(buf, s->mem + (off - s->lo), n);
    return 1;
}

// 依序在幾個目錄找表格 / try the table directories in turn
static TBool OpenTable(RFile& f, const TDesC& name)
{
    static const TText* const dirs[] = { _S("D:\\DIME\\"), _S("C:\\DIME\\"), _S("D:\\System\\Fep\\"), _S("C:\\System\\Fep\\") };
    TParsePtrC here(self);
    TFileName path(here.DriveAndPath());
    path.Append(name);
    path.Append(_L(".DCT"));
    if (f.Open(fs, path, EFileRead | EFileShareReadersOnly) == KErrNone) return ETrue;
    for (TInt i = 0; i < 4; i++) {
        path.Copy(TPtrC(dirs[i]));
        path.Append(name);
        path.Append(_L(".DCT"));
        if (f.Open(fs, path, EFileRead | EFileShareReadersOnly) == KErrNone) return ETrue;
    }
    return EFalse;
}

// 字碼表只載入用得到的方向；記憶體不夠就留在磁碟上讀
// of an encoding only the direction in use is loaded; without memory it stays on disk
static const dime_cv_table* Load(const TDesC& name, TBool encode)
{
    TSrc* s = &src[ntab];
    dime_cv_table* t = &tab[ntab++];
    TInt size = 0;
    if (!OpenTable(s->file, name)) Fail(_L("missing table"), name);
    if (s->file.Size(size) != KErrNone || size <= 0) Fail(_L("cannot read table"), name);
    if (dime_cv_open(t, ReadTable, s, (dime_u32)size)) Fail(_L("damaged table"), name);
    s->lo = 0; s->hi = size;
    if (t->kind == DIME_CVK_CHARSET) {
        const dime_cv_trie* r = encode ? &t->b : &t->a;
        s->lo = r->idx < r->pages ? r->idx : r->pages;
        s->hi = r->idx < r->pages ? r->pages + (TUint32)r->npages * 64 * r->width : r->idx + (TUint32)r->nidx * 2;
    }
    if (s->hi <= s->lo) return t;
    TInt len = (TInt)(s->hi - s->lo);
    TUint8* mem = (TUint8*)User::Alloc(len);
    if (!mem) return t;
    for (TInt k = 0; k < len; ) {
        TInt n = Min(len - k, IOBUF);
        TPtr8 p(mem + k, n);
        if (s->file.Read((TInt)s->lo + k, p, n) != KErrNone || p.Length() != n) Fail(_L("cannot read table"), name);
        k += n;
    }
    s->mem = mem;
    return t;
}

// ---- 問答 / asking ----
static void Ask(const TDesC& question, TDes& ans)
{
    con->Write(question);
    ans.Zero();
    for (;;) {
        TKeyCode k = con->Getch();
        if (k == EKeyEnter) break;
        if (k == EKeyEscape) User::Leave(KErrCancel);
        if (k == EKeyBackspace) {
            if (ans.Length()) {
                ans.SetLength(ans.Length() - 1);
                con->Write(_L("\x08 \x08"));
            }
            continue;
        }
        if (k >= 32 && k < 127 && ans.Length() < ans.MaxLength()) {
            TBuf<1> c;
            c.Append(TChar((TUint)k));
            ans.Append(c);
            con->Write(c);
        }
    }
    con->Write(_L("\n"));
    ans.Trim();
}

struct TEnc { const TText* name; const TText* table; TInt enc; };
static const TEnc encs[] = {
    { _S("utf8"), 0, DIME_CV_UTF8 }, { _S("utf16"), 0, DIME_CV_UTF16LE }, { _S("utf16be"), 0, DIME_CV_UTF16BE },
    { _S("big5"), _S("BIG5"), 0 }, { _S("cp950"), _S("BIG5"), 0 }, { _S("gbk"), _S("GBK"), 0 },
    { _S("gb2312"), _S("GB2312"), 0 }, { _S("sjis"), _S("SJIS"), 0 }, { _S("eucjp"), _S("EUCJP"), 0 },
    { _S("cp949"), _S("CP949"), 0 }, { _S("euckr"), _S("EUCKR"), 0 }, { _S("hannom"), _S("HANNOM"), 0 }
};
struct TScript { const TText* name; const TText* a; const TText* b; };
static const TScript scripts[] = {
    { _S("s2t"), _S("S2T"), 0 }, { _S("t2s"), _S("T2S"), 0 }, { _S("t2j"), _S("T2J"), 0 }, { _S("j2t"), _S("J2T"), 0 },
    { _S("s2j"), _S("S2T"), _S("T2J") }, { _S("j2s"), _S("J2T"), _S("T2S") }
};

// 編碼名稱 -> 序號，不認得是負值 / encoding name to index, negative if unknown
static TInt Enc(const TDesC& s)
{
    for (TInt i = 0; i < (TInt)(sizeof encs / sizeof encs[0]); i++)
        if (s.CompareF(TPtrC(encs[i].name)) == 0) return i;
    return -1;
}

// 沒有磁碟代號的檔名放在程式所在的目錄 / a name without a drive lives beside the program
static void Full(const TDesC& name, TFileName& out)
{
    TParsePtrC here(self);
    if (name.Length() > 1 && name[1] == ':') out.Copy(name);
    else {
        out.Copy(here.DriveAndPath());
        if (name.Length() && name[0] == '\\') out.SetLength(2);
        if (out.Length() + name.Length() > out.MaxLength()) Fail(_L("name too long"), name);
        out.Append(name);
    }
}

// name.txt -> name-out.txt
static void AutoName(const TDesC& in, TFileName& out)
{
    TInt dot = in.LocateReverse('.');
    if (dot < 0 || dot < in.LocateReverse('\\')) dot = in.Length();
    if (in.Length() + 4 > out.MaxLength()) Fail(_L("name too long"), in);
    out.Copy(in.Left(dot));
    out.Append(_L("-out"));
    out.Append(in.Mid(dot));
}

// ---- 輸入輸出 / input and output ----
static void Flush()
{
    if (olen && fout.Write(TPtrC8(obuf, olen)) != KErrNone) werr = 1;
    olen = 0;
}

// 轉換結果進輸出緩衝區，滿了就寫檔 / buffer converted bytes, writing when full
static void Out(void*, const dime_u8* p, dime_u16 n)
{
    if (olen + n > IOBUF) Flush();
    Mem::Copy(obuf + olen, p, n);
    olen += n;
}

// 猜來源編碼用：是不是合法的 UTF-8 / for guessing the source encoding: is this valid UTF-8?
static TInt Utf8Ok(const TUint8* p, TInt n)
{
    TInt i = 0;
    while (i < n) {
        if (p[i] < 0x80) { i++; continue; }
        TInt need = p[i] >= 0xC2 && p[i] < 0xE0 ? 1 : p[i] >= 0xE0 && p[i] < 0xF0 ? 2 : p[i] >= 0xF0 && p[i] < 0xF5 ? 3 : 0;
        if (!need) return 0;
        for (TInt k = 1; k <= need; k++) {
            if (i + k == n) return n == IOBUF;          // 只有讀滿一整塊才可能切在字中間 / only a full block can end inside a character
            if ((p[i + k] & 0xC0) != 0x80) return 0;
        }
        i += need + 1;
    }
    return 1;
}

// 逐項詢問後轉換 / ask, then convert
static void RunL()
{
    TFileName name, inName, outName;
    TBuf<16> sFrom, sTo, sConv, yes;
    con->Write(_L("dimeconv - text conversion (Esc: quit)\n"
                  "encodings: utf8 utf16 big5 gbk gb2312\n"
                  "  sjis eucjp cp949 euckr hannom\n"
                  "scripts: s2t t2s t2j j2t s2j j2s\n\n"));
    Ask(_L("Input file: "), name);
    if (!name.Length()) return;
    Full(name, inName);
    if (fin.Open(fs, inName, EFileRead | EFileShareReadersOnly) != KErrNone) Fail(_L("cannot open"), inName);

    Ask(_L("From (Enter = UTF-8/16): "), sFrom);
    Ask(_L("To (Enter = utf8): "), sTo);
    Ask(_L("Script (Enter = none): "), sConv);
    TInt from = -1, to = 0, script = -1;
    if (sFrom.Length() && (from = Enc(sFrom)) < 0) Fail(_L("unknown encoding"), sFrom);
    if (sTo.Length() && (to = Enc(sTo)) < 0) Fail(_L("unknown encoding"), sTo);
    if (sConv.Length()) {
        for (script = 0; script < 6 && sConv.CompareF(TPtrC(scripts[script].name)) != 0; script++) { }
        if (script == 6) Fail(_L("unknown conversion"), sConv);
    }

    Ask(_L("Output file (Enter = automatic): "), name);
    if (name.Length()) Full(name, outName);
    else AutoName(inName, outName);
    if (outName.CompareF(inName) == 0) Fail(_L("same as input:"), outName);
    TEntry entry;
    if (fs.Entry(outName, entry) == KErrNone) {
        con->Printf(_L("%S exists. "), &outName);
        Ask(_L("Overwrite (y/n)? "), yes);
        if (yes.CompareF(_L("y")) != 0) return;
    }

    const dime_cv_table* tf = 0;
    const dime_cv_table* tt = 0;
    const dime_cv_table* sa = 0;
    const dime_cv_table* sb = 0;
    if (script >= 0) {
        sa = Load(TPtrC(scripts[script].a), EFalse);
        if (scripts[script].b) sb = Load(TPtrC(scripts[script].b), EFalse);
    }
    if (from >= 0 && encs[from].table) tf = Load(TPtrC(encs[from].table), EFalse);
    if (encs[to].table) tt = Load(TPtrC(encs[to].table), ETrue);

    TPtr8 in(ibuf, IOBUF);
    if (fin.Read(in) != KErrNone) Fail(_L("cannot read"), inName);
    if (from < 0) {                                     // 只認 BOM 和 UTF-8 / never guesses legacy ones
        if (in.Length() >= 2 && ibuf[0] == 0xFF && ibuf[1] == 0xFE) from = 1;
        else if (in.Length() >= 2 && ibuf[0] == 0xFE && ibuf[1] == 0xFF) from = 2;
        else if (Utf8Ok(ibuf, in.Length())) from = 0;
        else Fail(_L("not UTF-8; name the encoding:"), inName);
    }
    if (dime_conv_init(&cv, (dime_u8)encs[from].enc, tf, (dime_u8)encs[to].enc, tt, Out, 0)) Fail(_L("internal"), inName);
    if (sa) dime_conv_script(&cv, sa);
    if (sb) dime_conv_script(&cv, sb);
    if (fout.Replace(fs, outName, EFileWrite) != KErrNone) Fail(_L("cannot create"), outName);

    con->Write(_L("converting"));
    for (TInt blocks = 0; in.Length(); blocks++) {
        dime_conv_write(&cv, ibuf, (dime_u16)in.Length());
        if ((blocks & 3) == 0) con->Write(_L("."));
        if (fin.Read(in) != KErrNone) Fail(_L("cannot read"), inName);
    }
    dime_conv_end(&cv);
    Flush();
    if (fout.Flush() != KErrNone) werr = 1;
    fout.Close();
    if (werr) Fail(_L("write error (disk full?)"), outName);
    con->Printf(_L("\nwrote %S\n%u characters, %u bad, %u lost\n"), &outName,
                (TUint)cv.chars, (TUint)cv.bad, (TUint)cv.lost);
}

static void MainL()
{
    con = Console::NewL(_L("dimeconv"), TSize(KConsFullScreen, KConsFullScreen));
    User::LeaveIfError(fs.Connect());
    self = RProcess().FileName();
    TRAPD(err, RunL());
    if (err != KErrCancel) {
        if (err != KErrNone && err != KErrGeneral) con->Printf(_L("\nError %d\n"), err);
        con->Write(_L("\nPress any key to close."));
        con->Getch();
    }
    // 檔案與記憶體隨程式結束釋放 / files and memory go with the process
    fs.Close();
    delete con;
}

GLDEF_C TInt E32Main()
{
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, MainL());
    delete cleanup;
    return err;
}
