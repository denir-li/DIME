// SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
// ==========================================================================
// DimePop.cpp - dime 的彈出式輸入法（EPOC Release 3／4／5 共用）
//               pop-up input method for EPOC R3/R4/R5 (Psion Series 5, OsariS, 5mx, Revo)
//
// 不用 FEP 框架（ER5 才有），只用視窗伺服器最基本的功能：
//   - 用自己的 window group 搶全系統熱鍵 Ctrl+Space（RWindowGroup::CaptureKey）；
//   - 熱鍵按下時記住目前前景的程式，彈出底部列（組字、候選字，內容同 DOS 第 26 列），
//     中文用點陣字檔自己畫；
//   - 送出的字（Big5 等雙位元組）和輸入法沒用掉的鍵，用 RWsSession::SendEventToWindowGroup
//     當成按鍵送給原本的程式；再按一次熱鍵（或 Esc 且沒有組字）關閉，焦點還給原程式。
// 這個做法參考了 EpocIme（Kai-Hong Chen，OPL）的概念：搶熱鍵、送鍵給原程式；程式碼是另外寫的。
// No FEP framework, which only ER5 has; just basic window server services.  It captures the global hotkey
// Ctrl+Space with a window group of its own, remembers the foreground application, and pops up a bar with the
// same contents as row 26 on DOS, drawn with its own glyph file.  Committed text (Big5 and other double-byte
// codes) and unused keys go to that application as key events.  The hotkey again, or Esc with nothing pending,
// closes the bar and returns the focus.  The idea of capturing a hotkey and sending keys comes from EpocIme
// (Kai-Hong Chen, OPL); the code is written separately.
//
// 檔案放在 DIMEPOP.EXE 同一個目錄（例如 D:\Dime\）：PHRASE.DTB、ASSOC.DTB、CP950.DTB、
// DIMEGLY.BIN、DIME.CFG（同 DIME.FEP 的格式）、DIME.USR。
// These files sit next to DIMEPOP.EXE; DIME.CFG has the same format as for DIME.FEP.
// 結束：彈出時按 Ctrl+Esc。 / exit: Ctrl+Esc while the bar is shown.
// ==========================================================================
#include <e32std.h>
#include <e32base.h>
#include <e32keys.h>
#include <f32file.h>
#include <w32std.h>
#include <gdi.h>
#include <s32strm.h>
#include <s32stor.h>
#include <baclipb.h>
#include <txtetext.h>

extern "C" {
#include "epglue.h"
}

const TInt KMaxTabs = DIME_MAX_TABLES + 1;
const TInt KMaxRows = 3;
const TUint32 KWgHandle = 0x64696D65;           // 'dime'

class CDimePop : public CBase {
public:
    ~CDimePop();
    void ConstructL();
    void RunL();                                // 事件迴圈 / event loop
    TInt ReadTable(dime_u16 aT, dime_u32 aOff, dime_u16 aLen, void* aDst);
    ep_ime& Ime() { return iIme; }
    void Emit(const ep_event* aEv);             // 送出的字 -> 原程式 / committed text -> target
private:
    TInt OpenShared(RFile& aFile, const TDesC& aName);
    TBool LoadTable(const TDesC& aName, TBool aAttach);
    void LoadConfigL();
    void LoadUser();
    void SaveUser();
    void Open();
    void Close();
    void SendKey(TUint aCode, TUint aScan, TUint aModifiers);
    void PasteL(const TDesC8& aText);
    void WaitForTarget();
    void HandleKey(const TKeyEvent& aKey);
    void BackspaceL(const TKeyEvent& aKey);
    void Draw();
    TBool Glyph(dime_char32 aChar, TUint8* aBits);
    TInt Layout(TInt aWidth, TInt* aRowStart);
    TInt MarkPx();                              // 右端標記（/M）占的點數，含間隔 / pixels of the mark + gap

    RFs iFs;
    TFileName iDir;                             // DIMEPOP.EXE 所在目錄 / our directory
    TFileName iAlt;                             // 同一磁碟的 \System\Fep\（和 DIME.FEP 共用）/ shared with DIME.FEP
    TFileName iDataDir;                         // DIME.USR 放的目錄 / where DIME.USR lives
    TBuf<16> iGlyName;                          // DIME.CFG 的 /Gfile，預設 DIMEGLY.BIN / glyph file name
    RFile iFile[KMaxTabs];
    TInt iSize[KMaxTabs];
    TInt iNumTabs;
    RFile iGlyphFile;
    TUint8* iGlyphIndex;
    ep_glyinfo iGly;
    dime_env iEnv;
    TAny* iMem;
    dime_ctx* iCtx;
    ep_ime iIme;

    RWsSession iWs;
    RWindowGroup iWg;
    RBackedUpWindow iWin;
    CWsScreenDevice* iDev;
    CWindowGc* iGc;
    CFont* iFont;
    TInt32 iCapture, iCapture2;
    TBool iOpen;
    TInt iTarget;                               // 原程式的 window group / target window group
    TBool iQuit;
    dime_char32 iCells[DOS_BARCELLS];
    dime_u8 iAttr[DOS_BARCELLS];
    TInt iCount;
};

extern "C" {
// 給核心和 epglue 的 C 回呼 / C callbacks for the core and epglue
static int pop_read(void* aUser, dime_u16 aT, dime_u32 aOff, dime_u16 aLen, void* aDst)
{
    return ((CDimePop*)aUser)->ReadTable(aT, aOff, aLen, aDst);
}
static dime_bool pop_can_output(void* aUser, dime_char32 aC)
{
    return ep_can_output(&((CDimePop*)aUser)->Ime(), aC);
}
static void pop_emit(void* aUser, const ep_event* aEv)
{
    ((CDimePop*)aUser)->Emit(aEv);
}
}

// ==================== 字表 / tables（同 DimeFep.cpp）====================
TInt CDimePop::ReadTable(dime_u16 aT, dime_u32 aOff, dime_u16 aLen, void* aDst)
{
    if (aT >= KMaxTabs || (TInt)(aOff + aLen) > iSize[aT]) return -1;
    TPtr8 p((TUint8*)aDst, aLen);
    TInt pos = (TInt)aOff;
    if (iFile[aT].Seek(ESeekStart, pos) != KErrNone || iFile[aT].Read(p, aLen) != KErrNone || p.Length() != aLen)
        return -1;
    return 0;
}

// 先找自己的目錄，找不到再找 \System\Fep\（DIME.FEP 的字表和字型，裝一份就好）
// look in our own directory first, then in \System\Fep\ so the FEP's tables and font are shared
TInt CDimePop::OpenShared(RFile& aFile, const TDesC& aName)
{
    TFileName path(iDir);
    path.Append(aName);
    TInt r = aFile.Open(iFs, path, EFileRead | EFileShareReadersOnly);
    if (r != KErrNone && iAlt.Length()) {
        path = iAlt;
        path.Append(aName);
        r = aFile.Open(iFs, path, EFileRead | EFileShareReadersOnly);
    }
    return r;
}

// 開啟字表並保持開著；aAttach = 順便掛上核心 / open a table and keep it open; aAttach also attaches it
TBool CDimePop::LoadTable(const TDesC& aName, TBool aAttach)
{
    if (iNumTabs >= KMaxTabs) return EFalse;
    RFile& f = iFile[iNumTabs];
    if (OpenShared(f, aName) != KErrNone) return EFalse;
    if (f.Size(iSize[iNumTabs]) != KErrNone) { f.Close(); return EFalse; }
    if (aAttach && dime_attach(iCtx, (dime_u16)iNumTabs) < 0) { f.Close(); return EFalse; }
    iNumTabs++;
    return ETrue;
}

// 讀 DIME.CFG，套用選項並載入表格 / read DIME.CFG, apply options and load tables
void CDimePop::LoadConfigL()
{
    TBool utf8 = EFalse, phrase = ETrue, asdf = EFalse;
    TInt bpmflay = 0, mark = 0;
    TBuf<8> cp(_L("950"));
    TBuf<16> names[DIME_MAX_TABLES];
    TInt n = 0;
    RFile f;
    if (OpenShared(f, _L("DIME.CFG")) == KErrNone) {
        TBuf8<512> raw;
        f.Read(raw);
        f.Close();
        TInt i = 0;
        while (i < raw.Length()) {
            TInt j = i;
            while (j < raw.Length() && raw[j] != '\n' && raw[j] != '\r') j++;
            TPtrC8 line = raw.Mid(i, j - i);
            i = j + 1;
            while (line.Length() && (line[0] == ' ' || line[0] == '\t')) line.Set(line.Mid(1));
            while (line.Length() && line[line.Length() - 1] == ' ') line.Set(line.Left(line.Length() - 1));
            if (!line.Length() || line[0] == '#') continue;
            if (line[0] == '/' && line.Length() >= 2) {
                TChar c = TChar(line[1]).GetLowerCase();
                if (c == 'n') phrase = EFalse; else if (c == 'a') asdf = ETrue;
                else if (c == 'u') utf8 = ETrue;   // UniFEP：輸出 UTF-8 / output UTF-8
                else if (c == 'm') mark = (line.Length() == 3 && line[2] == '2') ? 2 : 1;   // 右端標記 /M【祐】、/M2 [祐]，缺字「示右」 / right-end mark
                else if (c == 'k' && line.Length() == 3 && line[2] >= '0' && line[2] <= '2') bpmflay = line[2] - '0';   // /K0 大千、/K1 倚天 26、/K2 許氏 / Bopomofo layout
                else if (c == 'c' && line.Length() <= 2 + 5) cp.Copy(line.Mid(2));
                else if (c == 'g' && line.Length() >= 3 && line.Length() <= 2 + 16) iGlyName.Copy(line.Mid(2));   // /Gfile：點陣字檔名 / glyph file
            } else if (n < DIME_MAX_TABLES && line.Length() <= 16) names[n++].Copy(line);
        }
    }
    if (phrase && LoadTable(_L("PHRASE.DTB"), ETrue)) { LoadTable(_L("ASSOC.DTB"), ETrue); LoadUser(); }
    for (TInt k = 0; k < n; k++) LoadTable(names[k], ETrue);
    if (!dime_engine_count(iCtx)) User::Leave(KErrNotFound);
    ep_init(&iIme, iCtx, 0, pop_emit, this);    // bar 模式：組字在底部列 / bar mode
    if (utf8) ep_set_utf8(&iIme);               // /U：給 UniFEP，不需要 CPnnn.DTB / for UniFEP, no CPnnn.DTB
    else {
        TBuf<16> enc(_L("CP"));
        enc.Append(cp);
        enc.Append(_L(".DTB"));
        if (!LoadTable(enc, EFalse)) User::Leave(KErrNotFound);
        if (ep_set_encoder(&iIme, pop_read, this, (dime_u16)(iNumTabs - 1)) < 0) User::Leave(KErrCorrupt);
    }
    iIme.dos.big5ui = (dime_u8)phrase;
    if (asdf) dos_ime_set_asdf(&iIme.dos);
    dos_ime_set_layout(&iIme.dos, (dime_u8)bpmflay);
    dos_ime_set_mark(&iIme.dos, mark, pop_can_output, this);
    iIme.dos.chinese = 1;                       // 彈出時就是中文 / Chinese while popped up
}

// 學習表的載入與儲存；有變動才存 / load and save the user dictionary, saving only after changes
void CDimePop::LoadUser()
{
    TFileName path(iDataDir);
    path.Append(_L("DIME.USR"));
    RFile f;
    if (f.Open(iFs, path, EFileRead | EFileShareReadersOnly) != KErrNone) return;
    TBuf8<512> b;
    dime_u32 off = 0;
    while (f.Read(b) == KErrNone && b.Length()) {
        dime_userdict_write(iCtx, off, b.Ptr(), (dime_u16)b.Length());
        off += b.Length();
    }
    f.Close();
    dime_userdict_end(iCtx);
}

void CDimePop::SaveUser()
{
    if (!iCtx || !dime_userdict_dirty(iCtx) || !dime_userdict_bytes(iCtx)) return;
    TFileName path(iDataDir);
    path.Append(_L("DIME.USR"));
    RFile f;
    if (f.Replace(iFs, path, EFileWrite) != KErrNone) return;
    TBuf8<512> b;
    dime_u32 off = 0;
    dime_u16 n;
    while ((n = dime_userdict_read(iCtx, off, (void*)b.Ptr(), (dime_u16)b.MaxLength())) != 0) {
        b.SetLength(n);
        if (f.Write(b) != KErrNone) break;
        off += n;
    }
    f.Close();
}

// ==================== 點陣字與畫面 / glyphs and drawing ====================
TBool CDimePop::Glyph(dime_char32 aChar, TUint8* aBits)
{
    long i = iGlyphIndex ? ep_glyph_find(iGlyphIndex, iGly.count, aChar) : -1;
    if (i < 0) return iGlyphIndex && ep_glyph_diy(&iGly, aChar, aBits);
    TPtr8 p(aBits, iGly.size);
    TInt pos = (TInt)iGly.glyphs + iGly.size * (TInt)i;
    return iGlyphFile.Seek(ESeekStart, pos) == KErrNone && iGlyphFile.Read(p, iGly.size) == KErrNone
           && p.Length() == iGly.size;
}

// 右端標記佔的寬度（點）/ width of the right-end mark in pixels
TInt CDimePop::MarkPx()
{
    const dime_char32* m;
    TBool gascii = iGlyphIndex && iGly.ascii;
    TInt nw = gascii ? iGly.nw : 8, ww = iGlyphIndex ? iGly.w : 16;
    TInt n = dos_ime_mark(&iIme.dos, &m), px = 0;
    if (!n) return 0;
    for (TInt i = 0; i < n; i++) px += ep_cellw(m[i], nw, ww, NULL);
    return px + nw;
}

// 依寬度換列，回傳列數 / wrap to the width; returns rows
TInt CDimePop::Layout(TInt aWidth, TInt* aRowStart)
{
    TBool gascii = iGlyphIndex && iGly.ascii;
    TInt nw = gascii ? iGly.nw : 8, ww = iGlyphIndex ? iGly.w : 16;
    aWidth -= MarkPx();                         // 第一列右端留給標記 / room for the mark on row 0
    return ep_layout(iCells, iCount, aWidth, nw, ww, gascii && iGly.prop ? iGly.pw : NULL, aRowStart, KMaxRows);
}

// 取得內容、調整視窗大小並畫出 / fetch the contents, size the window and draw
void CDimePop::Draw()
{
    TSize scr = iDev->SizeInPixels();
    TInt start[KMaxRows];
    TBool gascii = iGlyphIndex && iGly.ascii;
    TInt nw = gascii ? iGly.nw : 8, ww = iGlyphIndex ? iGly.w : 16;
    const dime_u8* pw = gascii && iGly.prop ? iGly.pw : NULL;      // 比例字寬 / proportional ASCII
    TInt rh = gascii ? iGly.h : (iGlyphIndex && iGly.h > 16 ? iGly.h : 16);
    iCount = ep_bar(&iIme, iCells, iAttr);
    while (iCount && iCells[iCount - 1] == ' ' && iAttr[iCount - 1] == DOS_A_BAR) iCount--;
    TInt rows = Layout(scr.iWidth, start);
    if (rows < 1) rows = 1;
    iWin.SetExtentErr(TPoint(0, scr.iHeight - rh * rows - 1), TSize(scr.iWidth, rh * rows + 1));   // 視窗伺服器保留內容 / backed-up window
    iGc->Activate(iWin);
    iGc->SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc->SetBrushColor(KRgbWhite);
    iGc->Clear();
    iGc->SetPenColor(KRgbBlack);
    iGc->DrawLine(TPoint(0, 0), TPoint(scr.iWidth, 0));
    iGc->UseFont(iFont);
    const dime_char32* mk;
    const TInt mn = dos_ime_mark(&iIme.dos, &mk);
    dime_u8 mattr[2] = { DOS_A_MARK, DOS_A_MARK };
    for (TInt r = 0; r < rows && iCount; r++) {
        for (TInt seg = 0; seg < (r == 0 && mn ? 2 : 1); seg++) {        // seg 1：右端標記 / the right-end mark
        const dime_char32* cells = seg ? mk : iCells;
        const dime_u8* attrs = seg ? mattr : iAttr;
        TInt first = seg ? 0 : start[r];
        TInt end = seg ? mn : (r + 1 < rows ? start[r + 1] : iCount), x = seg ? scr.iWidth - MarkPx() + nw : 0, y = 1 + rh * r;
        for (TInt i = first; i < end; i++) {
            TBool narrow = cells[i] < 0x80;
            TInt cw = ep_cellw(cells[i], nw, ww, seg ? NULL : pw);
            TBool inv = attrs[i] == DOS_A_CUR;
            TRgb fg = inv ? KRgbWhite : KRgbBlack, bg = inv ? KRgbBlack : KRgbWhite;
            iGc->SetPenStyle(CGraphicsContext::ENullPen);
            iGc->SetBrushStyle(CGraphicsContext::ESolidBrush);
            iGc->SetBrushColor(bg);
            iGc->DrawRect(TRect(x, y, x + cw, y + rh));
            TUint8 bits[128];
            if (narrow && !gascii) {
                TBuf<1> ch;
                ch.Append(TChar(cells[i]));
                iGc->SetPenStyle(CGraphicsContext::ESolidPen);
                iGc->SetPenColor(fg);
                iGc->SetBrushStyle(CGraphicsContext::ENullBrush);
                iGc->DrawText(ch, TPoint(x, y + iFont->AscentInPixels() + (rh - iFont->HeightInPixels()) / 2));
            } else if (cells[i] != ' ' && Glyph(cells[i], bits)) {
                iGc->SetBrushColor(fg);
                TInt gy = y + (rh - iGly.h) / 2;
                for (TInt py = 0; py < iGly.h; py++) {
                    const TUint8* row = bits + py * iGly.rowbytes;
                    for (TInt px = 0; px < cw; ) {
                        if (!(row[px >> 3] & (0x80 >> (px & 7)))) { px++; continue; }
                        TInt q = px;
                        while (q < cw && (row[q >> 3] & (0x80 >> (q & 7)))) q++;
                        iGc->DrawRect(TRect(x + px, gy + py, x + q, gy + py + 1));
                        px = q;
                    }
                }
            }
            x += cw;
        }
        }
    }
    iGc->DiscardFont();
    iGc->Deactivate();
    iWs.Flush();
}

// ==================== 彈出／關閉 / open and close ====================
void CDimePop::Open()
{
    iTarget = iWs.GetFocusWindowGroup();
    if (iTarget == iWg.Identifier()) return;
    iOpen = ETrue;
    iIme.dos.chinese = 1;
    iWg.EnableReceiptOfFocus(ETrue);
    iWg.SetOrdinalPosition(0);
    iWin.SetVisible(ETrue);
    Draw();
}

// 收起底部列；程式仍在背景等熱鍵 / hide the bar; the program stays, waiting for the hotkey
void CDimePop::Close()
{
    ep_deactivate(&iIme);                       // 組字中的內容送出 / commit pending text
    iOpen = EFalse;
    iWin.SetVisible(EFalse);
    iWg.EnableReceiptOfFocus(EFalse);
    iWg.SetOrdinalPosition(-1);
    if (iTarget) iWs.SetWindowGroupOrdinalPosition(iTarget, 0);   // 焦點還給原程式 / return the focus
    iWs.Flush();
    SaveUser();
}

// 送一個按鍵事件給原程式 / send a key event to the target application
void CDimePop::SendKey(TUint aCode, TUint aScan, TUint aModifiers)
{
    TWsEvent e;
    e.SetType(EEventKey);
    e.SetTimeNow();
    TKeyEvent* k = e.Key();
    k->iCode = aCode;
    k->iScanCode = aScan;
    k->iModifiers = aModifiers;
    k->iRepeats = 0;
    iWs.SendEventToWindowGroup(iTarget, e);
}

// ==================== 經剪貼簿送字 / committing through the clipboard ====================
// Eikon 的編輯器收到按鍵時會丟掉 81、8D、8F、90、9D、A0（CP1252 的不可印字元），UTF-8 的
// 「可」「不」「、」等就缺了位元組；貼上則不會過濾。DTRE 的 DTREON 讓西文 EPOC 顯示 UTF-8，
// 它在執行時才走這條路；UniFEP 自己處理 UTF-8，照舊送按鍵就好。
// Eikon's editors drop the key codes 81 8D 8F 90 9D A0 (unprintable in CP1252), which breaks
// many UTF-8 characters, but pasting is not filtered.  This path is used only while DTRE's
// DTREON is running (it shows UTF-8 on a Western EPOC); UniFEP handles UTF-8 and takes
// keys as before.
_LIT(KClip, "C:\\System\\Data\\Clpboard.cbd");      // ER3、ER4、ER5 都一樣 / the same on ER3 to ER5
_LIT(KClipSaved, "C:\\System\\Data\\DimeClip.tmp");

static TBool DroppedByEikon(TUint aCode)
{
    return aCode == 0x81 || aCode == 0x8D || aCode == 0x8F || aCode == 0x90 || aCode == 0x9D || aCode == 0xA0;
}

// DTRE 的 DTREON 是否在執行 / is DTRE's DTREON running?
static TBool DtreActive()
{
    RSemaphore s;
    if (s.OpenGlobal(_L("DtreOn")) != KErrNone) return EFalse;
    s.Close();
    return ETrue;
}

// 把文字放上系統剪貼簿 / put text on the system clipboard
static void WriteClipL(RFs& aFs, const TDesC8& aText)
{
    CClipboard* clip = CClipboard::NewForWritingLC(aFs);
    CPlainText* text = CPlainText::NewL();
    CleanupStack::PushL(text);
    text->InsertL(0, aText);
    text->CopyToStoreL(clip->Store(), clip->StreamDictionary(), 0, aText.Length());
    clip->CommitL();
    CleanupStack::PopAndDestroy(2);             // 釋放 text 和 clip / text and clip
}

// 等原程式處理完收到的按鍵：把自己降到比它低的優先權，再輪到我們執行時它就已經閒下來了
// Wait until the target has handled its keys: with our priority below its own, we only run
// again once it has gone idle
void CDimePop::WaitForTarget()
{
    RProcess me;
    TProcessPriority old = me.Priority();
    me.SetPriority(EPriorityLow);
    iWs.Flush();
    iWs.GetFocusWindowGroup();                  // 同步呼叫 / a synchronous call
    User::After(1);
    me.SetPriority(old);
}

// 使用者的剪貼簿先改名收好，貼完再換回來。第一個位元組用按鍵送：沒有輸入欄的畫面（Agenda
// 週檢視）收到後開出對話框，其餘的字再貼進去。若由 Ctrl+V 開對話框，Agenda 到它關閉前都占著
// 剪貼簿檔，下一個字就搬不動檔案。UTF-8 的領頭位元組不在會被丟掉的範圍。
// The user's clipboard is renamed away and put back.  The first byte goes as a key: a view with
// no editor (Agenda's week view) opens its dialog on it, and the rest is pasted there.  If Ctrl+V
// opened the dialog, Agenda would hold the clipboard file until it closed and the next
// character could not move it.  A UTF-8 lead byte is never one of the dropped codes.
void CDimePop::PasteL(const TDesC8& aText)
{
    iFs.Delete(KClipSaved);
    TInt r = iFs.Rename(KClip, KClipSaved);
    if (r != KErrNone && r != KErrNotFound) User::Leave(r);
    TRAPD(err, WriteClipL(iFs, aText.Mid(1)));
    if (err == KErrNone) {
        SendKey(aText[0], 0, 0);
        SendKey('V' - '@', 'V', EModifierCtrl);
        WaitForTarget();
    }
    iFs.Delete(KClip);
    if (r == KErrNone) iFs.Rename(KClipSaved, KClip);
    User::LeaveIfError(err);
}

// epglue 的送出事件：一般當按鍵送；UTF-8 有會被丟掉的位元組而且 DTRE 在執行時改用貼上
// Commit events from epglue: normally sent as keys, but pasted when UTF-8 text has bytes that would be
// dropped and DTRE is running
void CDimePop::Emit(const ep_event* aEv)
{
    if (aEv->op != EP_CHANGED || !aEv->confirmed) return;
    TInt i;
    if (iIme.utf8) {
        TBuf8<EP_BUF> text;
        TBool dropped = EFalse;
        for (i = 0; i < aEv->len && i < EP_BUF; i++) {
            text.Append(aEv->text[i]);
            if (DroppedByEikon(aEv->text[i])) dropped = ETrue;
        }
        if (dropped && DtreActive()) {
            TRAPD(err, PasteL(text));
            if (err == KErrNone) return;
        }
    }
    for (i = 0; i < aEv->len; i++) SendKey(aEv->text[i], 0, 0);     // 雙位元組字 = 兩個 8 位元碼 / two 8-bit codes
}

// EKey* -> EP_K_*（同 DimeFep.cpp）
static unsigned MapKey(const TKeyEvent& aKey, unsigned& aMods)
{
    aMods = 0;
    if (aKey.iModifiers & EModifierShift) aMods |= EP_SHIFT;
    if (aKey.iModifiers & EModifierCtrl) aMods |= EP_CTRL;
    if (aKey.iModifiers & EModifierFunc) aMods |= EP_FUNC;
    switch (aKey.iCode) {
    case EKeyLeftArrow:  return EP_K_LEFT;  case EKeyRightArrow: return EP_K_RIGHT;
    case EKeyUpArrow:    return EP_K_UP;    case EKeyDownArrow:  return EP_K_DOWN;
    case EKeyHome:       return EP_K_HOME;  case EKeyEnd:        return EP_K_END;
    case EKeyPageUp:     return EP_K_PGUP;  case EKeyPageDown:   return EP_K_PGDN;
    case EKeyInsert:     return EP_K_INS;   case EKeyDelete:     return EP_K_DEL;
    case EKeyEscape:     return EP_K_ESC;   case EKeyBackspace:  return EP_K_BKSP;
    case EKeyEnter:      return EP_K_ENTER; case EKeyTab:        return EP_K_TAB;
    default: break;
    }
    if (aKey.iCode < 0x80) return aKey.iCode;
    return 0;
}

// 原程式以位元組為單位刪除，UTF-8 的一個漢字要按三次，而我們看不到它的文字。做法是先送一次，
// 等它重畫：DTRE 的 DTREHOOK 畫到「剛好少最後一個位元組」的字時會發出全域旗標 DtreCut2
// （還剩兩個位元組）或 DtreCut3，據此補送。旗標只在這段期間存在，平常不影響畫字。
// The target deletes by bytes, so a hanzi in UTF-8 takes three presses, and we cannot see its
// text.  Send one and let it redraw: DTRE's DTREHOOK signals the global semaphore DtreCut2 (two
// bytes left) or DtreCut3 on drawing a character that lacks exactly its last byte, and we send
// the rest.  The semaphores exist only meanwhile, so normal drawing is not affected.
void CDimePop::BackspaceL(const TKeyEvent& aKey)
{
    RSemaphore cut[2];
    for (TInt i = 0; i < 2; i++) {
        User::LeaveIfError(cut[i].CreateGlobal(i ? _L("DtreCut3") : _L("DtreCut2"), 0));
        CleanupClosePushL(cut[i]);
    }
    SendKey(aKey.iCode, aKey.iScanCode, aKey.iModifiers);
    WaitForTarget();
    TInt more = cut[1].Count() > 0 ? 3 : cut[0].Count() > 0 ? 2 : 0;
    CleanupStack::PopAndDestroy(2);             // cut
    while (more-- > 0) SendKey(aKey.iCode, aKey.iScanCode, aKey.iModifiers);
}

// 收到的按鍵：先看熱鍵和關閉鍵，再交給輸入法；沒用掉的轉給原程式 / hotkey and closing keys first, then the input method; unused keys are forwarded
void CDimePop::HandleKey(const TKeyEvent& aKey)
{
    TBool ctrl = (aKey.iModifiers & EModifierCtrl) != 0;
    TBool hot = ctrl && !(aKey.iModifiers & EModifierShift) && (aKey.iCode == ' ' || aKey.iCode == 0);
    if (!iOpen) { if (hot) Open(); return; }
    if (hot) { Close(); return; }               // 再按一次熱鍵：關閉 / hotkey again: close
    if (ctrl && aKey.iCode == EKeyEscape) { Close(); iQuit = ETrue; return; }
    dime_preedit pe;
    dime_get_preedit(iCtx, &pe);
    dime_cands cl;
    dime_get_candidates(iCtx, &cl);
    if (aKey.iCode == EKeyEscape && !pe.len && cl.kind == DIME_CL_NONE) { Close(); return; }
    unsigned mods;
    unsigned code = MapKey(aKey, mods);
    if (code) code = ep_symbol(&iIme, code, &mods, aKey.iScanCode);
    TBool consumed = code && ep_key(&iIme, code, mods);
    iIme.dos.chinese = 1;                       // Ctrl+Space 在這裡是關閉，不切換英文
    if (!consumed) {                            // 其他鍵交給原程式 / not ours: to the target
        TInt err = KErrGeneral;
        if (code == EP_K_BKSP && !mods && iIme.utf8 && DtreActive()) { TRAP(err, BackspaceL(aKey)); }
        if (err != KErrNone) SendKey(aKey.iCode, aKey.iScanCode, aKey.iModifiers);
    }
    Draw();
}

// DIME.FEP 載入時會建立全域旗標 DimeFepActive；開得到就表示 FEP 正在用
// DIME.FEP creates the global semaphore DimeFepActive; if we can open it, the FEP is active
LOCAL_C TBool FepActive()
{
    RSemaphore s;
    if (s.OpenGlobal(_L("DimeFepActive")) != KErrNone) return EFalse;
    s.Close();
    return ETrue;
}

// 事件迴圈 / event loop
void CDimePop::RunL()
{
    TRequestStatus st;
    TWsEvent e;
    while (!iQuit) {
        iWs.EventReady(&st);
        User::WaitForRequest(st);
        iWs.GetEvent(e);
        if (e.Type() == EEventKey && !iOpen && FepActive()) {
            // FEP 已經在用：把全系統熱鍵還給它，把這次按鍵轉過去，DIMEPOP 結束
            // the FEP is active: give the hotkey back, forward this key press and quit
            if (iCapture > 0) { iWg.CancelCaptureKey(iCapture); iCapture = 0; }
            if (iCapture2 > 0) { iWg.CancelCaptureKey(iCapture2); iCapture2 = 0; }
            iTarget = iWs.GetFocusWindowGroup();
            if (iTarget && iTarget != iWg.Identifier()) SendKey(e.Key()->iCode, e.Key()->iScanCode, e.Key()->iModifiers);
            User::InfoPrint(_L("dime: DIME.FEP in use, DIMEPOP off"));
            iQuit = ETrue;
        }
        else if (e.Type() == EEventKey) HandleKey(*e.Key());
        else if (e.Type() == EEventFocusLost && iOpen) {   // 使用者切到別的程式 / the user switched away
            iOpen = EFalse;
            iWin.SetVisible(EFalse);
            iWg.EnableReceiptOfFocus(EFalse);
            iWs.Flush();
        }
    }
}

// ==================== 建構 / construction ====================
void CDimePop::ConstructL()
{
    User::LeaveIfError(iFs.Connect());
    TParsePtrC parse(RProcess().FileName());
    iDir = parse.DriveAndPath();
    iGlyName = _L("DIMEGLY.BIN");
    iAlt = parse.Drive();
    iAlt.Append(_L("\\System\\Fep\\"));
    if (iAlt.CompareF(iDir) == 0) iAlt.Zero();     // 本來就在那裡 / already there
    iDataDir = iDir;                            // 自己的目錄沒有 DIME.CFG 才改用共用目錄 / use the shared dir if we have no DIME.CFG
    if (iAlt.Length()) {
        TFileName c(iDir);
        c.Append(_L("DIME.CFG"));
        RFile probe;
        if (probe.Open(iFs, c, EFileRead | EFileShareReadersOnly) == KErrNone) probe.Close();
        else iDataDir = iAlt;
    }
    iEnv.read = pop_read;
    iEnv.can_output = pop_can_output;
    iEnv.user = this;
    iMem = User::AllocL(dime_ctx_size());
    iCtx = dime_init(iMem, dime_ctx_size(), &iEnv);
    if (!iCtx) User::Leave(KErrNoMemory);
    LoadConfigL();

    if (OpenShared(iGlyphFile, iGlyName) == KErrNone) {
        TBuf8<EP_GLYHDR> h;
        iGlyphFile.Read(h, EP_GLYHDR);
        if (ep_glyph_info(h.Ptr(), h.Length(), &iGly) == 0 && iGly.size <= 128) {
            iGlyphIndex = (TUint8*)User::AllocL(2 * iGly.count);
            TPtr8 p(iGlyphIndex, 2 * iGly.count);
            TInt pos = (TInt)iGly.index;
            iGlyphFile.Seek(ESeekStart, pos);
            iGlyphFile.Read(p, 2 * iGly.count);
            if (p.Length() != (TInt)(2 * iGly.count)) { User::Free(iGlyphIndex); iGlyphIndex = NULL; }
        }
    }

    User::LeaveIfError(iWs.Connect());
    iWg = RWindowGroup(iWs);
    User::LeaveIfError(iWg.Construct(KWgHandle, EFalse));
    iWg.SetOrdinalPosition(-1);
    // Ctrl+Space：ER4 的按鍵碼是 0（模擬器上實測 code=0 mod=a1），也搶 ' ' 以防其他版本不同
    // Ctrl+Space arrives as key code 0 on ER4 (measured); also capture ' ' for other releases
    iCapture = iWg.CaptureKey(0, EModifierCtrl | EModifierShift, EModifierCtrl);
    User::LeaveIfError(iCapture);
    iCapture2 = iWg.CaptureKey(' ', EModifierCtrl | EModifierShift, EModifierCtrl);
    iDev = new(ELeave) CWsScreenDevice(iWs);
    User::LeaveIfError(iDev->Construct());
    User::LeaveIfError(iDev->CreateContext(iGc));
    TFontSpec fs(_L("Swiss"), 150);             // ASCII 備用字型（16x16 字檔沒有 ASCII）/ font for ASCII, absent from 16x16 files
    User::LeaveIfError(iDev->GetNearestFontInTwips(iFont, fs));
    iWin = RBackedUpWindow(iWs);
    User::LeaveIfError(iWin.Construct(iWg, EGray4, KWgHandle + 1));
    iWin.SetVisible(EFalse);
    iWin.Activate();
    iWs.Flush();
}

// 取消搶鍵並釋放資源 / cancel the captured keys and release everything
CDimePop::~CDimePop()
{
    if (iCapture > 0) iWg.CancelCaptureKey(iCapture);
    if (iCapture2 > 0) iWg.CancelCaptureKey(iCapture2);
    iWin.Close();
    if (iFont) iDev->ReleaseFont(iFont);
    delete iGc;
    delete iDev;
    iWg.Close();
    iWs.Close();
    for (TInt i = 0; i < iNumTabs; i++) iFile[i].Close();
    iGlyphFile.Close();
    User::Free(iGlyphIndex);
    User::Free(iMem);
    iFs.Close();
}

LOCAL_C void MainL()
{
    if (FepActive()) {                          // 已經有 DIME.FEP 就不用 DIMEPOP / no need for DIMEPOP
        User::InfoPrint(_L("dime: DIME.FEP in use, DIMEPOP not started"));
        return;
    }
    CDimePop* pop = new(ELeave) CDimePop;
    CleanupStack::PushL(pop);
    pop->ConstructL();
    User::InfoPrint(_L("dime: Ctrl+Space"));
    pop->RunL();
    CleanupStack::PopAndDestroy();              // pop
}

GLDEF_C TInt E32Main()
{
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, MainL());
    if (err) User::InfoPrint(_L("dime: cannot start"));
    delete cleanup;
    return err;
}
