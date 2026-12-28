// SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
// ==========================================================================
// DimeFep.cpp - DIME 的 EPOC 前端（FEP，Front End Processor），EPOC Release 5
//               EPOC FEP for DIME (Psion Series 5mx / Revo / OsariS, ER5)
//
// 依 ER5 C++ SDK 的 FEPBASE.H、COEFEPFF.H、COEMAIN.H 寫成（系統載入的是
// \System\Fep\ 底下 UID 為 10000079 / 10001189（窄字元）的 DLL，序號 1 是
// NewFepL、序號 2 是 SynchronouslyExecuteSettingsDialogL）。
// Written against the ER5 SDK headers; Cone loads \System\Fep\*.FEP with UIDs
// 10000079/10001189 (narrow) and calls ordinals 1 and 2.
//
// 同一個目錄放字表與設定（格式同 UEFIME）：
//   DIME.CFG    /Gfile 點陣字檔（預設 DIMEGLY.BIN）、/N 不載入注音、/A asdf 選字、/K0 /K1 /K2 注音排列、/M 右端標記、/T Shift+Space、/I inline 組字、
//               /Cnnn 編碼表 CPnnn.DTB（預設 950），其他行是表格檔名
//   PHRASE.DTB  ASSOC.DTB  CP950.DTB  DIMEGLY.BIN（底部列的點陣字）  DIME.USR（學習表）
// The same directory holds the tables and the settings, in UEFIME's format:
//   DIME.CFG    /Gfile glyph file (default DIMEGLY.BIN), /N no Bopomofo, /A select with asdf, /K0 /K1 /K2
//               Bopomofo layout, /M right-end mark, /T Shift+Space, /I inline, /Cnnn encoder table
//               CPnnn.DTB (default 950); any other line names a table
//   DIMEGLY.BIN is the font of the bottom bar, DIME.USR the user dictionary.
//
// 兩種顯示方式 / two display modes:
//   bar（預設）：組字和候選字都畫在螢幕底部的列（同 DOS 第 26 列），中文用 DIMEGLY.BIN 的
//               點陣字自己畫，不需要系統有中文字型；送出的字以雙位元組交給編輯器。
//   inline（/I）：組字顯示在支援 FEP 的編輯器裡（MFepItemSupportingFepInlineEditing），
//               只有候選字在底部列；編輯器要能顯示這些字。
//   bar (default): composition and candidates are drawn in a bar at the bottom, like row 26 on DOS, with
//               the glyphs of DIMEGLY.BIN, so the system needs no Chinese font; text reaches the editor as
//               double-byte characters.
//   inline (/I): the composition appears inside a FEP-aware editor and only candidates use the bar; the
//               editor must be able to show the characters.
//
// 收鍵：ER5 的 FEP 自己在 app UI 的 control stack 放一個優先權 ECoeStackPriorityFep 的控制項；
// 送出：CharacterQueue() 有值時用它，否則用 CCoeEnv::SimulateKeyEventL（同步呼叫，會再經過
// 我們的控制項，所以用 iSimulating 擋掉）。
// EPOC 的 DLL 不能有可寫的靜態資料：所有狀態都在 CDimeFep 裡。
// Keys: an ER5 FEP puts its own control on the app UI's control stack at ECoeStackPriorityFep.  Delivery:
// through CharacterQueue() when there is one, otherwise CCoeEnv::SimulateKeyEventL, which is synchronous and
// passes our control again, hence the iSimulating flag.  An EPOC DLL has no writable static data, so all
// state lives in CDimeFep.
// ==========================================================================
#include <e32std.h>
#include <e32base.h>
#include <e32keys.h>
#include <f32file.h>
#include <w32std.h>
#include <gdi.h>
#include <coedef.h>
#include <coemain.h>
#include <coeaui.h>
#include <coecntrl.h>
#include <fepbase.h>
#include <coefepff.h>
#include <txtfrmat.h>

extern "C" {
#include "epglue.h"
}

const TInt KMaxTabs = DIME_MAX_TABLES + 1;      // + 編碼表 / + encoder
const TInt KMaxEvents = 8;
const TInt KMaxBarRows = 4;

class CDimeFep;

// ---- 接收按鍵的控制項（control stack 上，優先權 FEP）/ key-receiving control ----
class CDimeFepControl : public CCoeControl {
public:
    CDimeFepControl(CDimeFep& aFep) : iFep(aFep) {}
    virtual TKeyResponse OfferKeyEventL(const TKeyEvent& aKeyEvent, TEventCode aType);
private:
    CDimeFep& iFep;
};

// ---- 底部列 / the bar ----
class CDimeBar : public CCoeControl {
public:
    CDimeBar(CDimeFep& aFep) : iFep(aFep) {}
    ~CDimeBar() { iWg.Close(); }
    void ConstructL();
    void Refresh();
    virtual void Draw(const TRect& aRect) const;
private:
    TInt Layout(TInt aWidth, TInt* aRowStart) const;
    TInt MarkPx() const;                        // 右端標記（/M）占的點數，含間隔；沒開是 0 / pixels of the mark + gap
    CDimeFep& iFep;
    RWindowGroup iWg;
    dime_char32 iCells[DOS_BARCELLS];
    dime_u8 iAttr[DOS_BARCELLS];
    TInt iCount;
};

// 沒有輸入欄時，第一個送出的鍵可能開出強制回應的對話框（Agenda 週檢視），而 SimulateKeyEventL
// 要等它關閉才回來。這個主動物件在對話框的巢狀迴圈裡接手，把剩下的字送進去。
// With no editor, the first key sent may open a modal dialog (Agenda week view), and
// SimulateKeyEventL returns only when it closes.  This runs inside the dialog's nested loop and
// hands over the rest of the text.
class CDimeDrain : public CActive {
public:
    CDimeDrain(TCallBack aWork) : CActive(EPriorityIdle), iWork(aWork) {}
    ~CDimeDrain() { Cancel(); }
    void Kick()
    {
        if (IsActive() || !CActiveScheduler::Current()) return;
        if (!IsAdded()) CActiveScheduler::Add(this);
        TRequestStatus* status = &iStatus;
        SetActive();
        User::RequestComplete(status, KErrNone);
    }
private:
    void RunL() { iWork.CallBack(); }
    void DoCancel() {}                          // 要求一發出就完成了 / completed at once
    TCallBack iWork;
};

// ---- FEP 本體 / the FEP ----
class CDimeFep : public CCoeFep, public MFepGetterOfFormatOfFepInlineText, public MCoeFocusObserver,
                 public MCoeForegroundObserver {
public:
    CDimeFep() : iCoeEnv(CCoeEnv::Static()) {}
    ~CDimeFep();
    void ConstructL(const CCoeFepParameters& aParameters, const TDesC& aFullFileNameOfDll);

    TKeyResponse HandleKeyL(const TKeyEvent& aKeyEvent);
    // 旗標只放行模擬出來的那一個鍵：它開出的對話框裡，使用者的鍵仍要經過我們
    // the flag lets through just the simulated key: keys typed in a dialog it opens are still ours
    TBool TakeSimulated() { TBool was = iSimulating; iSimulating = EFalse; return was; }
    TBool IsActive() const { return IsOn(); }
    void QueueEvent(const ep_event* aEvent);    // C 的回呼：只複製，不會 leave
    TInt ReadTable(dime_u16 aTable, dime_u32 aOff, dime_u16 aLen, void* aDst);
    TBool Glyph(dime_char32 aChar, TUint8* aBits);
    // 格子大小：沒有點陣字檔時 ASCII 用系統字型 8 點寬、列高 16
    // cell size: without a glyph file, ASCII uses the system font at 8 pixels and rows are 16 high
    TInt WideW() const { return iGlyphIndex ? iGly.w : 16; }
    TInt NarrowW() const { return iGlyphIndex && iGly.ascii ? iGly.nw : 8; }
    TInt RowH() const { return iGlyphIndex && iGly.ascii ? iGly.h : (iGlyphIndex && iGly.h > 16 ? iGly.h : 16); }
    TBool GlyphAscii() const { return iGlyphIndex && iGly.ascii; }
    const dime_u8* PropW() const { return GlyphAscii() && iGly.prop ? iGly.pw : NULL; }   // 比例字寬 / proportional ASCII
    TInt CellW(dime_char32 aChar) const { return ep_cellw(aChar, NarrowW(), WideW(), PropW()); }
    const ep_glyinfo& GlyInfo() const { return iGly; }
    ep_ime& Ime() { return iIme; }
    TBool InlineMode() const { return iInline; }
    TBool EditorInline() const { return iEditorInline; }
    CCoeEnv& Env() const { return *iCoeEnv; }

    // CCoeFep
    virtual void CancelTransaction();
    // 只有不跑 active scheduler 的程式才會呼叫這兩個 / only called by programs without a scheduler
    virtual void NotifyOfGainingForeground() { HandleGainingForeground(); }
    virtual void NotifyOfLosingForeground() { HandleLosingForeground(); }
    // MFepGetterOfFormatOfFepInlineText：組字加底線，轉換中的段加粗 / underline, bold while converting
    virtual void GetFormatOfFepInlineText(TCharFormat& aFormat, TInt& aNumberOfCharactersWithSameFormat,
                                          TInt aPositionOfCharacter) const;
    // MCoeFocusObserver
    virtual void HandleChangeInFocus();
    // MCoeForegroundObserver
    virtual void HandleGainingForeground();
    virtual void HandleLosingForeground();

private:
    // CCoeFep（私有的純虛擬函式）/ private pure virtuals of CCoeFep
    virtual void WriteAttributeDataToStreamL(TUid, RWriteStream&) const {}
    virtual void ReadAttributeDataFromStreamL(TUid, RReadStream&) {}
    virtual void IsOnHasChangedState();
    virtual TEventResponse OfferKeyEventL(const TKeyEvent& aKeyEvent, TInt aEventCode);
    virtual TEventResponse OfferPointerEventL(const TPointerEvent&, const CCoeControl*) { return EEventWasNotConsumed; }

    struct TQueued { ep_event iEv; dime_u16 iText[EP_BUF]; };
    void FlushEventsL();
    void SimulateL(const TKeyEvent& aKey);
    void WholeCharL(const TKeyEvent& aKey, unsigned aCode);
    void InsertL(const TDesC& aText);
    void DrainL();                              // 送出 iPending / hand over iPending
    static TInt DrainCallBack(TAny* aFep);
    void Commit();                              // 失去焦點：送出組字中的內容 / focus lost: commit pending text
    MFepItemSupportingFepInlineEditing* Editor() const;
    TBool LoadTable(const TDesC& aName, TBool aAttach);
    void LoadConfigL();
    void LoadUser();
    void SaveUser();

    CCoeEnv* iCoeEnv;
    TFileName iDir;                             // DIME.FEP 所在目錄 / our directory
    TBuf<16> iGlyName;                          // DIME.CFG 的 /Gfile，預設 DIMEGLY.BIN / glyph file name
    RSemaphore iFlag;                           // 全域旗標 DimeFepActive：讓 DIMEPOP 知道 FEP 已經在用 / tells DIMEPOP the FEP is active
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
    TBool iInline;
    TBool iEditorInline;                        // 編輯器裡有 inline 組字 / inline edit open
    MFepItemSupportingFepInlineEditing* iInlineEditor;
    TBool iSimulating;
    TBool iSimulated;                           // 處理這個鍵時模擬過按鍵 / keys were simulated for this one
    TBuf<EP_BUF> iPending;                      // 還沒送出的字 / text not handed over yet
    CDimeDrain* iDrain;
    TUint iGeneration;                          // FlushEventsL 被重入的次數 / counts re-entry
    TQueued* iQueue;
    TInt iQueued;
    ep_event iShown;                            // 目前 inline 的分段（給 GetFormat…）
    CDimeFepControl* iControl;
    CDimeBar* iBar;
    TBool iObserving;
    TBool iForeground;                          // 已登錄 MCoeForegroundObserver / registered
};

// ---- C 回呼 / C callbacks (user = CDimeFep*) ----
extern "C" {
// 給核心和 epglue 的 C 回呼，轉到物件的方法 / C callbacks for the core and epglue, forwarded to the object
static int fep_read(void* aUser, dime_u16 aT, dime_u32 aOff, dime_u16 aLen, void* aDst)
{
    return ((CDimeFep*)aUser)->ReadTable(aT, aOff, aLen, aDst);
}
static dime_bool fep_can_output(void* aUser, dime_char32 aC)
{
    return ep_can_output(&((CDimeFep*)aUser)->Ime(), aC);
}
static void fep_emit(void* aUser, const ep_event* aEv)
{
    ((CDimeFep*)aUser)->QueueEvent(aEv);
}
}

// ==================== 按鍵 / keys ====================
TKeyResponse CDimeFepControl::OfferKeyEventL(const TKeyEvent& aKeyEvent, TEventCode aType)
{
    // 只處理 EEventKey；我們自己模擬的鍵、FEP 關閉時直接放行
    // EEventKey only; keys we simulate ourselves, and all keys while the FEP is off, pass through
    if (aType != EEventKey || iFep.TakeSimulated() || !iFep.IsActive()) return EKeyWasNotConsumed;
    return iFep.HandleKeyL(aKeyEvent);
}

// 給不跑 active scheduler 的程式（例如 OPL）：CCoeFep::OfferKeyEventL(MCharacterQueue&, ...) 會呼叫這裡
CCoeFep::TEventResponse CDimeFep::OfferKeyEventL(const TKeyEvent& aKeyEvent, TInt aEventCode)
{
    if (aEventCode != EEventKey || !IsOn()) return EEventWasNotConsumed;
    return HandleKeyL(aKeyEvent) == EKeyWasConsumed ? EEventWasConsumed : EEventWasNotConsumed;
}

// EKey*：ER5 的非字元鍵從 0x1000 開始，80h～FFh 是一般字元 / non-character keys start at 0x1000
static unsigned MapKey(const TKeyEvent& aKey, unsigned& aMods)
{
    aMods = 0;
    if (aKey.iModifiers & EModifierShift) aMods |= EP_SHIFT;
    if (aKey.iModifiers & EModifierCtrl) aMods |= EP_CTRL;
    if (aKey.iModifiers & EModifierFunc) aMods |= EP_FUNC;
    // Ctrl+Space 的字元碼是 0，用掃描碼認 / Ctrl+Space carries code 0, go by the scan code
    if ((aMods & EP_CTRL) && !aKey.iCode && aKey.iScanCode == EStdKeySpace) return ' ';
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
    if (aKey.iCode >= (TUint)EKeyF1 && aKey.iCode <= (TUint)EKeyF12) return EP_K_F1 + (aKey.iCode - EKeyF1);
    if (aKey.iCode < 0x80) return aKey.iCode;
    return 0;                                   // 其他（含 8 位元字元）交給程式 / not ours
}

// 一個按鍵：轉成 epglue 的代碼、送進輸入法、處理送出的字、更新底部列；最後決定原按鍵要不要放行
// One key: translate it for epglue, feed the input method, deliver text, refresh the bar, and decide
// whether the key itself passes on
TKeyResponse CDimeFep::HandleKeyL(const TKeyEvent& aKeyEvent)
{
    unsigned mods;
    unsigned code = MapKey(aKeyEvent, mods);
    if (!code) return EKeyWasNotConsumed;
    code = ep_symbol(&iIme, code, &mods, aKeyEvent.iScanCode);
    iQueued = 0;
    iSimulated = EFalse;
    TBool consumed = ep_key(&iIme, code, mods) != 0;
    FlushEventsL();
    iBar->Refresh();
    if (!consumed && iIme.utf8 && !(mods & (EP_CTRL | EP_FUNC))) WholeCharL(aKeyEvent, code);
    // 模擬按鍵會改掉 CCoeControlStack 正在走訪的位置（iKeyIndex 是成員變數），之後原按鍵會
    // 跳過該收到的控制項（例如對話框），所以原按鍵也用模擬的
    // Simulating a key moves the position CCoeControlStack is iterating with (iKeyIndex is a
    // member), so the original would skip the control meant to get it, such as a dialog:
    // simulate the original as well
    if (!consumed && iSimulated) { SimulateL(aKeyEvent); consumed = ETrue; }
    // 沒被用掉的鍵：送出的字已經先交給編輯器，原按鍵接著由 control stack 傳下去
    // an unused key: committed text has gone to the editor first, and the control stack now passes the key on
    return consumed ? EKeyWasConsumed : EKeyWasNotConsumed;
}

// 編輯器以位元組為單位刪除和移動，UTF-8 的一個漢字要按三次。這裡看游標旁邊的字有幾個位元組，
// 補送不足的次數。有選取範圍時不處理：編輯器本來就一次刪完。
// The editor deletes and moves by bytes, so a hanzi in UTF-8 takes three presses.  Look at the
// character beside the cursor and send the missing presses.  With a selection there is nothing to do: the editor deletes it in one go.
// 只在 DTRE 的 DTREON 執行時才做：UniFEP 的編輯器自己處理 UTF-8，補送
// 可能會多刪。 / Only while DTRE's DTREON is running: UniFEP's editor handles
// UTF-8 itself, so extra presses might remove too much.
static TBool DtreActive()
{
    RSemaphore s;
    if (s.OpenGlobal(_L("DtreOn")) != KErrNone) return EFalse;
    s.Close();
    return ETrue;
}

void CDimeFep::WholeCharL(const TKeyEvent& aKey, unsigned aCode)
{
    const TBool shift = (aKey.iModifiers & EModifierShift) != 0;
    TBool back;
    if (aCode == EP_K_BKSP) back = !shift;      // Shift+Del 往後刪 / Shift+Del deletes forwards
    else if (aCode == EP_K_DEL) back = EFalse;
    else if (aCode == EP_K_LEFT && !shift) back = ETrue;
    else if (aCode == EP_K_RIGHT && !shift) back = EFalse;
    else return;
    MCoeFepAwareItem* item = iCoeEnv->FocusedFepAwareItem();
    MFepItemSupportingFepContextInformation* ctx = item ? item->ItemSupportingFepContextInformation() : NULL;
    if (!ctx || ctx->FepContextLengthOfSelection() || !DtreActive()) return;
    TBuf<4> near;
    if (back) ctx->GetFepContextTextBeforeInsertionPoint(near);
    else ctx->GetFepContextTextAfterInsertionPoint(near);
    const dime_u8* t = (const dime_u8*)near.Ptr();
    TInt more = (back ? ep_utf8_prev(t, near.Length()) : ep_utf8_next(t, near.Length())) - 1;
    while (more-- > 0) SimulateL(aKey);
}

// 模擬一個按鍵；期間的旗標讓它不會再進輸入法 / simulate a key, flagged so that it does not come back to us
void CDimeFep::SimulateL(const TKeyEvent& aKey)
{
    iSimulating = ETrue;
    TRAPD(err, iCoeEnv->SimulateKeyEventL(aKey, EEventKey));
    iSimulating = EFalse;
    iSimulated = ETrue;
    User::LeaveIfError(err);
}

// ==================== 事件 -> 編輯器 / events -> editor ====================
void CDimeFep::QueueEvent(const ep_event* aEv)
{
    if (iQueued >= KMaxEvents) return;
    TQueued& q = iQueue[iQueued++];
    q.iEv = *aEv;
    TInt n = aEv->len < EP_BUF ? aEv->len : EP_BUF;
    for (TInt i = 0; i < n; i++) q.iText[i] = aEv->text[i];
    q.iEv.text = q.iText;
    q.iEv.len = n;
}

// 有焦點而且支援 inline 的編輯器，沒有就是 NULL / the focused editor if it supports inline editing, else NULL
MFepItemSupportingFepInlineEditing* CDimeFep::Editor() const
{
    MCoeFepAwareItem* item = iCoeEnv->FocusedFepAwareItem();
    return item ? item->ItemSupportingFepInlineEditing() : NULL;
}

// 文字單位 -> 描述子：窄字元版每個單位就是一個 8 位元的 TText
// output units to a descriptor: in narrow builds a unit is one 8-bit TText
static void ToDes(const ep_event& aEv, TDes& aDes)
{
    aDes.Zero();
    for (TInt i = 0; i < aEv.len && aDes.Length() < aDes.MaxLength(); i++) aDes.Append(TChar(aEv.text[i]));
}

// 把文字交給程式：先放進 iPending，再由 DrainL 依情況用編輯器、字元佇列或模擬按鍵送出
// Hand text to the application: it goes to iPending, and DrainL sends it through the editor, the character
// queue or simulated keys, whichever applies
void CDimeFep::InsertL(const TDesC& aText)
{
    if (iPending.Length() + aText.Length() > iPending.MaxLength()) return;
    iPending.Append(aText);
    DrainL();
}

void CDimeFep::DrainL()
{
    MCharacterQueue* q = CharacterQueue();      // OPL 等：字元佇列 / character queue
    while (iPending.Length()) {
        // 支援 FEP 的編輯器：開始後立刻送出。每次都重新看：Sheet 的儲存格收到第一個鍵才打開
        // 輸入欄 / FEP-aware editors: start and commit.  Checked each time round, as a cell in
        // Sheet only opens its editor on the first key
        MFepItemSupportingFepInlineEditing* ed = Editor();
        if (ed) {
            TBuf<EP_BUF> rest(iPending);
            iPending.Zero();
            ed->StartFepInlineEditL(rest, rest.Length(), *this);
            ed->CommitFepInlineEditL();
            break;
        }
        TText c = iPending[0];
        iPending.Delete(0, 1);
        if (q) { q->AppendCharacterL(c); continue; }
        TKeyEvent k;                            // 雙位元組字送兩個 8 位元碼 / DBCS = two codes
        k.iCode = c;
        k.iScanCode = 0;
        k.iModifiers = 0;
        k.iRepeats = 0;
        if (iPending.Length()) iDrain->Kick();  // 這個鍵開了對話框時接手 / in case it opens a dialog
        SimulateL(k);
    }
    iDrain->Cancel();
}

// iDrain 主動物件的回呼；出錯就放棄剩下的字 / callback of the active object iDrain; on error the rest is dropped
TInt CDimeFep::DrainCallBack(TAny* aFep)
{
    CDimeFep* fep = (CDimeFep*)aFep;
    TRAPD(err, fep->DrainL());
    if (err) fep->iPending.Zero();
    return 0;
}

// 執行 epglue 排進佇列的組字事件（開始、變更、送出、取消）/ carry out the composition events queued by epglue: start, change, commit, cancel
void CDimeFep::FlushEventsL()
{
    TBuf<EP_BUF> text;
    TInt n = iQueued;
    iQueued = 0;
    const TUint generation = ++iGeneration;
    for (TInt i = 0; i < n && generation == iGeneration; i++) {
        // 上一個事件開了對話框、又處理過別的鍵時，佇列裡已經是別的事件
        // a dialog opened by the last event has handled other keys: the queue is theirs now
        const ep_event& e = iQueue[i].iEv;
        if (e.op == EP_STARTED) continue;
        if (e.op == EP_STOPPED) {               // 沒送出就結束 = 取消 / stop without commit
            if (iEditorInline) { iInlineEditor->CancelFepInlineEdit(); iEditorInline = EFalse; }
            continue;
        }
        ToDes(e, text);
        if (e.confirmed) {
            if (iEditorInline) {
                iShown = e;
                iInlineEditor->UpdateFepInlineTextL(text, text.Length());
                iInlineEditor->CommitFepInlineEditL();
                iEditorInline = EFalse;
            } else InsertL(text);
            continue;
        }
        // 組字中（只有 /I）/ composition, inline mode only
        iShown = e;
        if (!iEditorInline) {
            iInlineEditor = Editor();
            if (!iInlineEditor) continue;       // 這個控制項不能 inline：底部列會顯示 / no inline support here: the bar shows it
            iInlineEditor->StartFepInlineEditL(text, e.caret, *this);
            iEditorInline = ETrue;
        } else iInlineEditor->UpdateFepInlineTextL(text, e.caret);
    }
}

// 編輯器問組字的格式：回傳這個位置的格式和它延續幾個字 / the editor asks how to format the composition: give the format here and how far it runs
void CDimeFep::GetFormatOfFepInlineText(TCharFormat& aFormat, TInt& aNumberOfCharactersWithSameFormat,
                                        TInt aPositionOfCharacter) const
{
    if (iInlineEditor) iInlineEditor->GetFormatBeforeInsertionPointForFepInlineEdit(aFormat);
    aFormat.iFontPresentation.iUnderline = EUnderlineOn;
    TInt end = iShown.len;
    for (TInt s = 0; s < iShown.nseg; s++) {
        if (aPositionOfCharacter < iShown.sstart[s]) { end = iShown.sstart[s]; break; }
        if (aPositionOfCharacter < iShown.send[s]) {
            end = iShown.send[s];
            if (iShown.sactive[s]) aFormat.iFontSpec.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
            break;
        }
    }
    aNumberOfCharactersWithSameFormat = end - aPositionOfCharacter;
    if (aNumberOfCharactersWithSameFormat < 1) aNumberOfCharactersWithSameFormat = 1;
}

// ==================== 焦點 / focus ====================
void CDimeFep::Commit()
{
    iQueued = 0;
    ep_deactivate(&iIme);
    TRAPD(err, FlushEventsL());
    if (err && iEditorInline) { iInlineEditor->CancelFepInlineEdit(); iEditorInline = EFalse; }
    iBar->Refresh();
}

// 系統要求取消組字 / the system asks to cancel the composition
void CDimeFep::CancelTransaction()
{
    if (iEditorInline) { iInlineEditor->CancelFepInlineEdit(); iEditorInline = EFalse; }
    dime_reset(iCtx);
    iBar->Refresh();
}

void CDimeFep::IsOnHasChangedState() { if (!IsOn()) CancelTransaction(); else iBar->Refresh(); }
void CDimeFep::HandleChangeInFocus() { Commit(); }
// 切到前景時不一定有焦點變化，所以底部列要在這裡重畫 / the focus may not change: redraw the bar here
void CDimeFep::HandleGainingForeground() { iBar->Refresh(); }
// 要在這裡送出組字：之後 Cone 會先清掉有焦點的輸入欄才通知焦點變化，那時只能送按鍵，UTF-8 的
// 81h、8Fh 等位元組會被編輯器丟掉。 / Commit here: Cone later clears the focused field before
// reporting the focus change, leaving only key events, of which editors drop bytes like 81h, 8Fh.
void CDimeFep::HandleLosingForeground() { Commit(); SaveUser(); }

// ==================== 字表 / tables ====================
TInt CDimeFep::ReadTable(dime_u16 aT, dime_u32 aOff, dime_u16 aLen, void* aDst)
{
    if (aT >= KMaxTabs || (TInt)(aOff + aLen) > iSize[aT]) return -1;
    TPtr8 p((TUint8*)aDst, aLen);
    TInt pos = (TInt)aOff;
    if (iFile[aT].Seek(ESeekStart, pos) != KErrNone || iFile[aT].Read(p, aLen) != KErrNone || p.Length() != aLen)
        return -1;
    return 0;
}

// 開啟一個字表並保持開著；aAttach = 順便掛上核心 / open a table and keep it open; aAttach also attaches it to the core
TBool CDimeFep::LoadTable(const TDesC& aName, TBool aAttach)
{
    if (iNumTabs >= KMaxTabs) return EFalse;
    TFileName path(iDir);
    path.Append(aName);
    RFile& f = iFile[iNumTabs];
    if (f.Open(iCoeEnv->FsSession(), path, EFileRead | EFileShareReadersOnly) != KErrNone) return EFalse;
    if (f.Size(iSize[iNumTabs]) != KErrNone) { f.Close(); return EFalse; }
    if (aAttach && dime_attach(iCtx, (dime_u16)iNumTabs) < 0) { f.Close(); return EFalse; }
    iNumTabs++;
    return ETrue;
}

// 讀一個字的點陣；沒有字形的造字區字元畫 DIY 記號 / read a glyph; an undrawn user-defined character gets the DIY mark
TBool CDimeFep::Glyph(dime_char32 aChar, TUint8* aBits)
{
    long i = iGlyphIndex ? ep_glyph_find(iGlyphIndex, iGly.count, aChar) : -1;
    if (i < 0) return iGlyphIndex && ep_glyph_diy(&iGly, aChar, aBits);
    TPtr8 p(aBits, iGly.size);
    TInt pos = (TInt)iGly.glyphs + iGly.size * (TInt)i;
    return iGlyphFile.Seek(ESeekStart, pos) == KErrNone && iGlyphFile.Read(p, iGly.size) == KErrNone
           && p.Length() == iGly.size;
}

// 讀 DIME.CFG，套用選項並載入表格 / read DIME.CFG, apply options and load tables
void CDimeFep::LoadConfigL()
{
    TBool utf8 = EFalse, phrase = ETrue, asdf = EFalse, shiftsp = EFalse;
    TInt bpmflay = 0, mark = 0;
    TBuf<8> cp(_L("950"));
    TBuf<16> names[DIME_MAX_TABLES];
    TInt n = 0;
    TFileName path(iDir);
    path.Append(_L("DIME.CFG"));
    RFile f;
    if (f.Open(iCoeEnv->FsSession(), path, EFileRead | EFileShareReadersOnly) == KErrNone) {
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
                else if (c == 't') shiftsp = ETrue; else if (c == 'i') iInline = ETrue;
                else if (c == 'c' && line.Length() <= 2 + 5) cp.Copy(line.Mid(2));
                else if (c == 'g' && line.Length() >= 3 && line.Length() <= 2 + 16) iGlyName.Copy(line.Mid(2));   // /Gfile：點陣字檔名 / glyph file
            } else if (n < DIME_MAX_TABLES && line.Length() <= 16) names[n++].Copy(line);
        }
    }
    if (phrase && LoadTable(_L("PHRASE.DTB"), ETrue)) { LoadTable(_L("ASSOC.DTB"), ETrue); LoadUser(); }
    for (TInt k = 0; k < n; k++) LoadTable(names[k], ETrue);
    if (!dime_engine_count(iCtx)) User::Leave(KErrNotFound);
    ep_init(&iIme, iCtx, iInline, fep_emit, this);
#ifndef _UNICODE                                // ER5：窄字元版要有編碼表，或用 UTF-8 / narrow build
    if (utf8) ep_set_utf8(&iIme);               // /U：給 UniFEP，不需要 CPnnn.DTB / for UniFEP, no CPnnn.DTB
    else {
        TBuf<16> enc(_L("CP"));
        enc.Append(cp);
        enc.Append(_L(".DTB"));
        if (!LoadTable(enc, EFalse)) User::Leave(KErrNotFound);
        if (ep_set_encoder(&iIme, fep_read, this, (dime_u16)(iNumTabs - 1)) < 0) User::Leave(KErrCorrupt);
    }
#else
    (void)utf8;
#endif
    iIme.dos.big5ui = (dime_u8)phrase;
    if (asdf) dos_ime_set_asdf(&iIme.dos);
    dos_ime_set_layout(&iIme.dos, (dime_u8)bpmflay);
    dos_ime_set_mark(&iIme.dos, mark, fep_can_output, this);
    if (shiftsp) iIme.dos.togmask = 0x03;
}

// 載入學習表 / load the user dictionary
void CDimeFep::LoadUser()
{
    TFileName path(iDir);
    path.Append(_L("DIME.USR"));
    RFile f;
    if (f.Open(iCoeEnv->FsSession(), path, EFileRead | EFileShareReadersOnly) != KErrNone) return;
    TBuf8<512> b;
    dime_u32 off = 0;
    while (f.Read(b) == KErrNone && b.Length()) {
        dime_userdict_write(iCtx, off, b.Ptr(), (dime_u16)b.Length());
        off += b.Length();
    }
    f.Close();
    dime_userdict_end(iCtx);
}

// 每個程式都有自己的 FEP 實體：失去前景時寫回，後寫的蓋過先寫的
// each application has its own FEP instance; the last one to lose the foreground wins
void CDimeFep::SaveUser()
{
    if (!iCtx || !dime_userdict_dirty(iCtx) || !dime_userdict_bytes(iCtx)) return;
    TFileName path(iDir);
    path.Append(_L("DIME.USR"));
    RFile f;
    if (f.Replace(iCoeEnv->FsSession(), path, EFileWrite) != KErrNone) return;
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

// ==================== 建構 / construction ====================
void CDimeFep::ConstructL(const CCoeFepParameters& aParameters, const TDesC& aFullFileNameOfDll)
{
    // 預設開啟；中英切換由 dime 自己處理（Ctrl+Space）/ on by default, dime toggles itself
    BaseConstructL(0, aParameters.ApplicationUid(), aParameters.NameOfApplicationIniFile(),
                   aParameters.DefaultOnKeyData(), aParameters.DefaultOffKeyData(), ETrue);
    TParsePtrC parse(aFullFileNameOfDll);
    iDir = parse.DriveAndPath();
    iGlyName = _L("DIMEGLY.BIN");
    // 只要還有一個程式載著 FEP，旗標就存在；全部卸載就自動消失。失敗不影響輸入。
    // exists while any application has the FEP loaded; a failure here is harmless
    if (iFlag.CreateGlobal(_L("DimeFepActive"), 0) == KErrAlreadyExists) iFlag.OpenGlobal(_L("DimeFepActive"));
    iQueue = (TQueued*)User::AllocL(sizeof(TQueued) * KMaxEvents);
    iEnv.read = fep_read;
    iEnv.can_output = fep_can_output;
    iEnv.user = this;
    iMem = User::AllocL(dime_ctx_size());
    iCtx = dime_init(iMem, dime_ctx_size(), &iEnv);
    if (!iCtx) User::Leave(KErrNoMemory);
    LoadConfigL();

    // 點陣字（可省略：沒有就只畫 ASCII）/ glyphs, optional
    TFileName gp(iDir);
    gp.Append(iGlyName);
    if (iGlyphFile.Open(iCoeEnv->FsSession(), gp, EFileRead | EFileShareReadersOnly) == KErrNone) {
        TBuf8<EP_GLYHDR> h;                     // DIMEGLY1（16x16）或 DIMEGLY2（精品點陣體、俐方體等）/ either glyph file format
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

    iDrain = new(ELeave) CDimeDrain(TCallBack(DrainCallBack, this));
    iControl = new(ELeave) CDimeFepControl(*this);
    STATIC_CAST(CCoeAppUi*, iCoeEnv->AppUi())->AddToStackL(iControl, ECoeStackPriorityFep,
                                                          ECoeStackFlagRefusesFocus | ECoeStackFlagSharable);
    iBar = new(ELeave) CDimeBar(*this);
    iBar->ConstructL();
    iCoeEnv->AddFocusObserverL(*this);
    iObserving = ETrue;
    iCoeEnv->AddForegroundObserverL(*this);
    iForeground = ETrue;
    iBar->Refresh();                            // 載入時可能已經在前景 / may be in front already
}

// 程式結束或換 FEP 時：存學習表、撤銷登錄、釋放資源 / on exit or FEP change: save, unregister, release
CDimeFep::~CDimeFep()
{
    delete iDrain;
    SaveUser();
    if (iFlag.Handle()) iFlag.Close();
    if (iForeground) iCoeEnv->RemoveForegroundObserver(*this);
    if (iObserving) iCoeEnv->RemoveFocusObserver(*this);
    if (iControl) { STATIC_CAST(CCoeAppUi*, iCoeEnv->AppUi())->RemoveFromStack(iControl); delete iControl; }
    delete iBar;
    for (TInt i = 0; i < iNumTabs; i++) iFile[i].Close();
    iGlyphFile.Close();
    User::Free(iGlyphIndex);
    User::Free(iMem);
    User::Free(iQueue);
}

// ==================== 底部列 / bar ====================
void CDimeBar::ConstructL()
{
    // 自己的 window group，排在 FEP 的層級，不接收焦點 / own window group at FEP priority
    iWg = RWindowGroup(iFep.Env().WsSession());
    User::LeaveIfError(iWg.Construct(0x64696D65, EFalse));             // 用戶端 handle：'dime'
    iWg.SetOrdinalPosition(0, ECoeWinPriorityFep);
    CreateWindowL(&iWg);
    Window().SetShadowDisabled(ETrue);
    ActivateL();
    MakeVisible(EFalse);
}

// 依螢幕寬度換列（以點計），寬字不切開；回傳列數 / wrap at the screen width, returns rows
TInt CDimeBar::MarkPx() const
{
    const dime_char32* m;
    TInt n = dos_ime_mark(&iFep.Ime().dos, &m), px = 0;
    if (!n) return 0;
    for (TInt i = 0; i < n; i++) px += iFep.CellW(m[i]);
    return px + iFep.NarrowW();
}

// 底部列依寬度換列，回傳列數 / wrap the bar to the width; returns rows
TInt CDimeBar::Layout(TInt aWidth, TInt* aRowStart) const
{
    TInt dummy[KMaxBarRows];
    aWidth -= MarkPx();                         // 第一列右端留給標記 / room for the mark on row 0
    return ep_layout(iCells, iCount, aWidth, iFep.NarrowW(), iFep.WideW(), iFep.PropW(), aRowStart ? aRowStart : dummy, KMaxBarRows);
}

// 重新取得內容，決定要不要顯示、多高，再重畫 / fetch the contents, decide on visibility and height, redraw
void CDimeBar::Refresh()
{
    ep_ime& e = iFep.Ime();
    iCount = 0;
    // 每個載入 FEP 的程式都有自己的底部列，層級相同：只有前景程式顯示，並提到最上層
    // Every program that loaded the FEP has its own bar at the same priority: only the one
    // with the focus shows it, and brings it to the front
    RWsSession& ws = iFep.Env().WsSession();
    const TBool front = ws.GetFocusWindowGroup() == iFep.Env().RootWin().Identifier();
    if (front && e.dos.chinese && iFep.IsActive()) {
        TBool show = ETrue;
        if (iFep.InlineMode() && iFep.EditorInline()) {   // 組字在編輯器裡：只顯示候選字 / candidates only
            dime_cands cl;
            dime_get_candidates(e.ctx, &cl);
            show = cl.kind != DIME_CL_NONE && cl.count;
        }
        if (show) iCount = ep_bar(&e, iCells, iAttr);
        while (iCount && iCells[iCount - 1] == ' ' && iAttr[iCount - 1] == DOS_A_BAR) iCount--;
    }
    if (!iCount) { MakeVisible(EFalse); return; }
    TSize scr = iFep.Env().ScreenDevice()->SizeInPixels();
    TInt rows = Layout(scr.iWidth, NULL);
    TRAPD(err, SetExtentL(TPoint(0, scr.iHeight - iFep.RowH() * rows), TSize(scr.iWidth, iFep.RowH() * rows)));
    if (err) { MakeVisible(EFalse); return; }
    iWg.SetOrdinalPosition(0, ECoeWinPriorityFep);
    MakeVisible(ETrue);
    DrawNow();
}

// 畫底部列：逐格畫點陣字或系統字型，右端是標記 / draw the bar cell by cell, with the mark at the right end
void CDimeBar::Draw(const TRect&) const
{
    CWindowGc& gc = SystemGc();
    TInt start[KMaxBarRows];
    TInt rows = Layout(Rect().Width(), start);
    const CFont* font = iFep.Env().NormalFont();
    const ep_glyinfo& g = iFep.GlyInfo();
    const TInt rh = iFep.RowH();
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(KRgbWhite);
    gc.Clear();
    gc.UseFont(font);
    const dime_char32* mk;
    const TInt mn = dos_ime_mark(&iFep.Ime().dos, &mk);
    dime_u8 mattr[2] = { DOS_A_MARK, DOS_A_MARK };
    for (TInt r = 0; r < rows; r++) {
        for (TInt seg = 0; seg < (r == 0 && mn ? 2 : 1); seg++) {        // seg 1：右端標記 / the right-end mark
        const dime_char32* cells = seg ? mk : iCells;
        const dime_u8* attrs = seg ? mattr : iAttr;
        TInt first = seg ? 0 : start[r];
        TInt end = seg ? mn : (r + 1 < rows ? start[r + 1] : iCount), x = seg ? Rect().Width() - MarkPx() + iFep.NarrowW() : 0, y = rh * r;
        for (TInt i = first; i < end; i++) {
            TBool narrow = cells[i] < 0x80;
            TInt cw = iFep.CellW(cells[i]);
            TBool inv = attrs[i] == DOS_A_CUR;                          // 游標／選取：反白 / cursor or selection: inverse
            TRgb fg = inv ? KRgbWhite : KRgbBlack, bg = inv ? KRgbBlack : KRgbWhite;
            gc.SetPenStyle(CGraphicsContext::ENullPen);
            gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
            gc.SetBrushColor(bg);
            gc.DrawRect(TRect(x, y, x + cw, y + rh));
            TUint8 bits[128];
            if (narrow && !iFep.GlyphAscii()) {                         // 16x16 字檔沒有 ASCII：系統字型 / no ASCII in 16x16 files: system font
                TBuf<1> ch;
                ch.Append(TChar(cells[i]));
                gc.SetPenStyle(CGraphicsContext::ESolidPen);
                gc.SetPenColor(fg);
                gc.SetBrushStyle(CGraphicsContext::ENullBrush);
                gc.DrawText(ch, TPoint(x, y + font->AscentInPixels() + (rh - font->HeightInPixels()) / 2));
            } else if (cells[i] != ' ' && iFep.Glyph(cells[i], bits)) {
                gc.SetBrushColor(fg);                                   // 每列連續的點畫成一個矩形 / each run of pixels becomes one rectangle
                TInt gy = y + (rh - g.h) / 2;
                for (TInt py = 0; py < g.h; py++) {
                    const TUint8* row = bits + py * g.rowbytes;
                    for (TInt px = 0; px < cw; ) {
                        if (!(row[px >> 3] & (0x80 >> (px & 7)))) { px++; continue; }
                        TInt q = px;
                        while (q < cw && (row[q >> 3] & (0x80 >> (q & 7)))) q++;
                        gc.DrawRect(TRect(x + px, gy + py, x + q, gy + py + 1));
                        px = q;
                    }
                }
            }
            x += cw;
        }
        }
    }
    gc.DiscardFont();
}

// ==================== DLL 匯出 / DLL exports (COEFEPFF.H: ordinals 1 and 2) ====================
EXPORT_C CCoeFep* NewFepL(const CCoeFepParameters& aFepParameters, const TDesC& aFullFileNameOfDll)
{
    CDimeFep* fep = new(ELeave) CDimeFep;
    CleanupStack::PushL(fep);
    fep->ConstructL(aFepParameters, aFullFileNameOfDll);
    CleanupStack::Pop();                        // fep
    return fep;
}

// DLL 序號 2：系統的 FEP 設定 / DLL ordinal 2: the system's FEP settings
EXPORT_C void SynchronouslyExecuteSettingsDialogL()
{
    User::InfoPrint(_L("dime: edit DIME.CFG"));   // 設定都在 DIME.CFG / settings live in DIME.CFG
}

GLDEF_C TInt E32Dll(TDllReason) { return KErrNone; }
