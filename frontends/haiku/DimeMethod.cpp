/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * DimeMethod.cpp - DIME 的 Haiku 輸入法附加元件（input_server method）
 *                  Haiku input method add-on for DIME
 *
 * 安裝到 ~/config/non-packaged/add-ons/input_server/methods/dime，字表放在
 * ~/config/settings/dime/（PHRASE.DTB、ASSOC.DTB、dime.cfg、DIME.USR，格式同 UEFIME）。
 *   - 按鍵：B_KEY_DOWN 交給 hkglue.c（再到 efikey.c、doskey.c，三個前端共用的對應）；
 *   - 組字：inline 組字（B_INPUT_METHOD_CHANGED 的 be:string、be:clause_*、be:selection），
 *     送出的字是 be:confirmed 的 CHANGED，接著 STOPPED；
 *   - 候選字：浮動的小視窗，位置依程式回覆的 be:location_reply（游標下方）。
 * Keys go through hkglue.c; composition is shown inline in the application;
 * candidates appear in a small floating window below the caret.
 * ========================================================================== */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <FindDirectory.h>
#include <Font.h>
#include <image.h>
#include <Input.h>
#include <InputServerMethod.h>
#include <InterfaceDefs.h>
#include <List.h>
#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <Screen.h>
#include <String.h>
#include <View.h>
#include <Window.h>

extern "C" {
#include "hkglue.h"
}

static const uint32 kMsgCandidates = 'dCnd';
static const uint32 kMsgHide = 'dHid';
static const uint32 kMsgMove = 'dMov';

/* 16x16 CMAP8 圖示：白底上的「中」字框 / a tiny icon */
static const uchar kIcon[16 * 16] = {
#define W 0x3f
#define B 0x00
#define T 0xff
    T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T, T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T,
    T,B,B,B,B,B,B,B,B,B,B,B,B,B,B,T, T,B,W,W,W,W,W,B,B,W,W,W,W,W,B,T,
    T,B,W,W,W,W,W,B,B,W,W,W,W,W,B,T, T,B,W,W,W,W,W,B,B,W,W,W,W,W,B,T,
    T,B,B,B,B,B,B,B,B,B,B,B,B,B,B,T, T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T,
    T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T, T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T,
    T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T, T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T,
    T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T, T,T,T,T,T,T,T,B,B,T,T,T,T,T,T,T,
    T,T,T,T,T,T,T,T,T,T,T,T,T,T,T,T, T,T,T,T,T,T,T,T,T,T,T,T,T,T,T,T,
#undef W
#undef B
#undef T
};

/* 工作列的圖示：BInputServerMethod::SetIcon 只換選單項目，工作列上的要等 input_server 再通知一次
   「這個輸入法啟用了」才會換。那個函式在 input_server 裡、不是公開 API，所以執行時才找；
   找不到就只有選單的圖示會變。
   SetIcon() changes only the menu item; the tray icon follows when input_server announces the
   method as active again.  That function is internal, so it is looked up at run time; when it is
   missing only the menu icon changes. */
struct OwnerTag { typedef _BMethodAddOn_* BInputServerMethod::*type; };
static OwnerTag::type sOwner;
template <OwnerTag::type M> struct OwnerAccess {    /* 樣板具現化可以指名私有成員 / may name a private member */
    struct Init { Init() { sOwner = M; } };
    static Init init;
};
template <OwnerTag::type M> typename OwnerAccess<M>::Init OwnerAccess<M>::init;
template struct OwnerAccess<&BInputServerMethod::fOwner>;

typedef status_t (*activated_fn)(_BMethodAddOn_*, bool);
typedef void (*set_active_fn)(void* server, BInputServerMethod*);

/* 在 input_server 本身找一個符號 / look up a symbol in input_server itself */
static void* FindServerSymbol(const char* name, int32 type)
{
    image_info info;
    int32 cookie = 0;
    void* p = NULL;
    while (get_next_image_info(B_CURRENT_TEAM, &cookie, &info) == B_OK)
        if (info.type == B_APP_IMAGE && get_image_symbol(info.id, name, type, &p) == B_OK) return p;
    return NULL;
}

/* Haiku（到 R1/beta6）卸載使用中的輸入法時，仍然留著指向它的指標，下一個按鍵就會當掉。
   所以卸載前先切回 Roman。input_server 自己要結束時不用做（那時在它的主執行緒上）。
   Haiku (up to R1/beta6) keeps a pointer to a method that is unloaded while active and crashes on
   the next key, so switch back to Roman first; not needed when input_server itself is quitting. */
static void LeaveActive()
{
    if (find_thread(NULL) == be_app->Thread()) return;
    set_active_fn set = (set_active_fn)FindServerSymbol(
        "_ZN11InputServer15SetActiveMethodEP18BInputServerMethod", B_SYMBOL_TYPE_TEXT);
    void* roman = FindServerSymbol("_ZN11InputServer13gKeymapMethodE", B_SYMBOL_TYPE_DATA);
    if (set && roman) set(be_app, (BInputServerMethod*)roman);
}

/* 畫一個字的 16x16 圖示：中文藍底、英數灰底 / a one-character icon, blue or (English) grey */
static bool DrawIcon(dime_char32 c, bool chinese, uchar* out)
{
    BBitmap bmp(BRect(0, 0, 15, 15), B_CMAP8, true);
    if (bmp.InitCheck() != B_OK || !bmp.Lock()) return false;
    BView* v = new BView(bmp.Bounds(), "icon", B_FOLLOW_NONE, B_WILL_DRAW);
    bmp.AddChild(v);
    rgb_color bg = { 0, 60, 160, 255 };
    if (!chinese) bg.red = bg.green = bg.blue = 96;
    v->SetHighColor(bg);
    v->SetLowColor(bg);
    v->FillRect(v->Bounds());
    v->SetHighColor(255, 255, 255);
    BFont f(be_plain_font);
    f.SetSize(14);
    v->SetFont(&f);
    char u[8];
    u[hk_utf8(c, u)] = 0;
    v->DrawString(u, BPoint(floorf((16 - f.StringWidth(u)) / 2 + 0.5f), 13));
    v->Sync();
    bmp.Unlock();
    for (int y = 0; y < 16; y++) memcpy(out + y * 16, (uchar*)bmp.Bits() + y * bmp.BytesPerRow(), 16);
    return true;
}

/* ---- 候選字視窗 / candidate window ---- */
class CandidateView : public BView {
public:
    CandidateView(BRect r) : BView(r, "candidates", B_FOLLOW_ALL, B_WILL_DRAW), fText("") {
        SetViewColor(255, 255, 230);
    }
    void SetText(const char* t) { fText = t; Invalidate(); }
    float Width() { return ceilf(StringWidth(fText)) + 12; }
    float Height() { font_height fh; GetFontHeight(&fh); return ceilf(fh.ascent) + ceilf(fh.descent) + 6; }
    virtual void Draw(BRect) {
        font_height fh;
        GetFontHeight(&fh);
        SetHighColor(0, 0, 0);
        DrawString(fText, BPoint(6, ceilf(fh.ascent) + 3));
    }
private:
    BString fText;
};

class CandidateWindow : public BWindow {
public:
    CandidateWindow()
        : BWindow(BRect(0, 0, 200, 22), "dime", B_NO_BORDER_WINDOW_LOOK, B_FLOATING_ALL_WINDOW_FEEL,
                  B_NOT_MOVABLE | B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_AVOID_FOCUS
                  | B_NOT_ANCHORED_ON_ACTIVATE),
          fWhere(20, 20), fLine(18) {
        fView = new CandidateView(Bounds());
        AddChild(fView);
        Run();
    }
    virtual void MessageReceived(BMessage* m) {
        switch (m->what) {
        case kMsgCandidates: {
            const char* t;
            if (m->FindString("text", &t) == B_OK) {
                fView->SetText(t);
                ResizeTo(fView->Width(), fView->Height());
                Place();
                if (IsHidden()) Show();
            }
            break;
        }
        case kMsgHide:
            if (!IsHidden()) Hide();
            break;
        case kMsgMove: {
            BPoint p; float h = 16;
            if (m->FindPoint("where", &p) == B_OK) {
                m->FindFloat("height", &h);
                fLine = h + 2;
                fWhere = BPoint(p.x, p.y + fLine);
                Place();
            }
            break;
        }
        default:
            BWindow::MessageReceived(m);
        }
    }
private:
    /* 不超出螢幕：右邊放不下就左移，下面放不下就移到這一行上面
       keep on screen: shift left, or go above the line when there is no room below */
    void Place() {
        BRect s = BScreen(this).Frame(), b = Bounds();
        BPoint p = fWhere;
        if (p.x + b.Width() > s.right) p.x = s.right - b.Width();
        if (p.x < s.left) p.x = s.left;
        if (p.y + b.Height() > s.bottom) p.y = fWhere.y - fLine - b.Height() - 2;
        MoveTo(p);
    }
    CandidateView* fView;
    BPoint fWhere;
    float fLine;                                /* 該行高度＋間距 / line height plus gap */
};

/* 接收程式回覆的游標位置。視窗可能還沒開，所以記住最後的位置，換視窗時再告訴它
   receives the caret location replies; the last one is kept for a window opened later */
class ReplyLooper : public BLooper {
public:
    ReplyLooper() : BLooper("dime replies"), fKnown(false), fHeight(16) { Run(); }
    void SetWindow(const BMessenger& win) { fWin = win; if (fKnown) Tell(); }     /* 先 Lock / lock first */
    virtual void MessageReceived(BMessage* m) {
        int32 op;
        BPoint p;
        if (m->what == B_INPUT_METHOD_EVENT && m->FindInt32("be:opcode", &op) == B_OK
            && op == B_INPUT_METHOD_LOCATION_REQUEST && m->FindPoint("be:location_reply", &p) == B_OK) {
            fKnown = true;
            fWhere = p;
            if (m->FindFloat("be:height_reply", &fHeight) != B_OK) fHeight = 16;
            Tell();
        } else BLooper::MessageReceived(m);
    }
private:
    void Tell() {
        BMessage mv(kMsgMove);
        mv.AddPoint("where", fWhere);
        mv.AddFloat("height", fHeight);
        fWin.SendMessage(&mv);
    }
    BMessenger fWin;
    bool fKnown;
    BPoint fWhere;
    float fHeight;
};

/* ---- 輸入法本體 / the method ---- */
class DimeMethod : public BInputServerMethod {
public:
    DimeMethod();
    virtual ~DimeMethod();
    virtual status_t InitCheck();
    virtual filter_result Filter(BMessage* message, BList* outList);
    virtual status_t MethodActivated(bool active);

    void Emit(const hk_event* e);               /* hkglue 的事件 -> BMessage */
private:
    bool LoadTable(const char* name);
    void LoadConfig();
    void LoadUser();
    void SaveUser();
    void UpdateCandidates();
    void UpdateIcon(bool tray);
    void Send(BMessage* m);
    void ShowCandidates(BMessage* m);

    BPath fDir;
    dime_env fEnv;
    dime_ctx* fCtx;
    hk_ime fIme;
    struct { char* data; size_t size; } fTab[DIME_MAX_TABLES];
    int fNumTabs;
    BList* fOut;                                /* 這次 Filter 的輸出 / current outList */
    ReplyLooper* fLooper;
    BMessenger fWin, fLoopMsg;                  /* 對象被刪掉後仍可安全使用 / safe once the target is gone */
    bool fListShown;
    dime_char32 fIconChar;
    bool fSelected;                             /* 目前選用的輸入法 / the active method */
    activated_fn fActivated;
    status_t fInit;
};

static DimeMethod* sMethod;                     /* 給 C 回呼用 / for the C callbacks */

static int read_cb(void* user, dime_u16 t, dime_u32 off, dime_u16 len, void* dst);
/* 給 hkglue 和核心的回呼 / callbacks for hkglue and the core */
static void emit_cb(void* user, const hk_event* e) { ((DimeMethod*)user)->Emit(e); }

struct TabRef { char* data; size_t size; };
static TabRef* sTabs;

static int read_cb(void*, dime_u16 t, dime_u32 off, dime_u16 len, void* dst)
{
    if (t >= DIME_MAX_TABLES || !sTabs[t].data || (size_t)off + len > sTabs[t].size) return -1;
    memcpy(dst, sTabs[t].data + off, len);
    return 0;
}

/* 讀設定和字表，建立核心與回覆用的 looper / read settings and tables, create the core and the looper for replies */
DimeMethod::DimeMethod()
    : BInputServerMethod("dime", kIcon), fCtx(NULL), fNumTabs(0), fOut(NULL), fLooper(NULL),
      fListShown(false), fIconChar(0), fSelected(false),
      fActivated((activated_fn)FindServerSymbol("_ZN14_BMethodAddOn_15MethodActivatedEb", B_SYMBOL_TYPE_TEXT)), fInit(B_ERROR)
{
    sMethod = this;
    memset(fTab, 0, sizeof fTab);
    sTabs = (TabRef*)fTab;
    if (find_directory(B_USER_SETTINGS_DIRECTORY, &fDir) != B_OK) return;
    fDir.Append("dime");
    memset(&fEnv, 0, sizeof fEnv);
    fEnv.read = read_cb;                        /* Haiku 是 UTF-8：所有字都送得出去 */
    void* mem = malloc(dime_ctx_size());
    if (!mem || !(fCtx = dime_init(mem, dime_ctx_size(), &fEnv))) return;
    LoadConfig();
    if (!dime_engine_count(fCtx)) return;
    hk_init(&fIme, fCtx, emit_cb, this);
    fLooper = new ReplyLooper();
    fLoopMsg = BMessenger(fLooper);
    UpdateIcon(false);
    fInit = B_OK;
}

/* input_server 結束或重新載入附加元件時 / when input_server quits or reloads its add-ons */
DimeMethod::~DimeMethod()
{
    if (fSelected) LeaveActive();
    SaveUser();
    /* input_server 結束時，BApplication 會先把視窗關掉並刪除，所以指標可能已經失效；
       LockTarget 會先確認對象還在。Quit 會等執行緒結束，之後才能卸載這個附加元件。
       BApplication deletes our window first when input_server quits, so check that the
       target still exists; Quit waits for its thread, which must end before unloading */
    if (fLoopMsg.LockTarget()) fLooper->Quit();
    BLooper* win;
    if (fWin.LockTarget()) { fWin.Target(&win); win->Quit(); }
    for (int i = 0; i < fNumTabs; i++) free(fTab[i].data);
    free(fCtx);
}

status_t DimeMethod::InitCheck() { return fInit; }

/* 讀一個字表並掛上核心 / load a table and attach it */
bool DimeMethod::LoadTable(const char* name)
{
    BPath p(fDir);
    p.Append(name);
    FILE* f = fopen(p.Path(), "rb");
    if (!f || fNumTabs >= DIME_MAX_TABLES) { if (f) fclose(f); return false; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* d = (char*)malloc(n > 0 ? n : 1);
    if (!d || fread(d, 1, n, f) != (size_t)n) { fclose(f); free(d); return false; }
    fclose(f);
    fTab[fNumTabs].data = d;
    fTab[fNumTabs].size = n;
    if (dime_attach(fCtx, (dime_u16)fNumTabs) < 0) { free(d); fTab[fNumTabs].data = NULL; return false; }
    fNumTabs++;
    return true;
}

/* dime.cfg：/N 不載入注音、/A asdf 選字、/K0 /K1 /K2 注音排列、/T Shift+Space，其他行是表格檔名 */
static dime_bool AllOut(void*, dime_char32);

/* 讀 dime.cfg 並載入表格 / read dime.cfg and load the tables */
void DimeMethod::LoadConfig()
{
    bool phrase = true, asdf = false, shiftsp = false;
    int mark = 0;
    int bpmflay = 0;
    char names[DIME_MAX_TABLES][64];
    int n = 0;
    BPath p(fDir);
    p.Append("dime.cfg");
    FILE* f = fopen(p.Path(), "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof line, f)) {
            char* s = line;
            while (*s == ' ' || *s == '\t') s++;
            char* e = s + strlen(s);
            while (e > s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
            if (!*s || *s == '#') continue;
            if (s[0] == '/' && (s[1] | 0x20) == 'k' && s[2] >= '0' && s[2] <= '2' && s[3] == 0) {
                bpmflay = s[2] - '0';                 // /K0 大千、/K1 倚天 26、/K2 許氏 / Bopomofo layout
            } else if (s[0] == '/' && (s[1] | 0x20) == 'm' && s[2] == '2' && s[3] == 0) {
                mark = 2;                           // /M2：半形 [祐] / half width
            } else if (s[0] == '/' && s[2] == 0) {
                char c = s[1] | 0x20;
                if (c == 'n') phrase = false; else if (c == 'm') mark = 1; else if (c == 'a') asdf = true; else if (c == 't') shiftsp = true;
            } else if (n < DIME_MAX_TABLES) strlcpy(names[n++], s, 64);
        }
        fclose(f);
    }
    if (phrase && LoadTable("PHRASE.DTB")) { LoadTable("ASSOC.DTB"); LoadUser(); }
    for (int i = 0; i < n; i++) LoadTable(names[i]);
    if (dime_engine_count(fCtx)) {
        hk_init(&fIme, fCtx, emit_cb, this);
        fIme.dos.big5ui = phrase;
        if (asdf) dos_ime_set_asdf(&fIme.dos);
        dos_ime_set_layout(&fIme.dos, (dime_u8)bpmflay);
        dos_ime_set_mark(&fIme.dos, mark, AllOut, NULL);     // Haiku 用 Unicode 字型，不挑字 / Unicode, any glyph
        if (shiftsp) fIme.dos.togmask = 0x03;
    }
}

/* 學習表的載入與儲存 / load and save the user dictionary */
void DimeMethod::LoadUser()
{
    BPath p(fDir);
    p.Append("DIME.USR");
    FILE* f = fopen(p.Path(), "rb");
    if (!f) return;
    char b[4096];
    size_t n;
    dime_u32 off = 0;
    while ((n = fread(b, 1, sizeof b, f)) > 0) { dime_userdict_write(fCtx, off, b, (dime_u16)n); off += n; }
    fclose(f);
    dime_userdict_end(fCtx);
}

void DimeMethod::SaveUser()
{
    if (!fCtx || !dime_userdict_dirty(fCtx) || !dime_userdict_bytes(fCtx)) return;
    BPath p(fDir);
    p.Append("DIME.USR");
    FILE* f = fopen(p.Path(), "wb");
    if (!f) return;
    char b[512];
    dime_u16 n;
    dime_u32 off = 0;
    while ((n = dime_userdict_read(fCtx, off, b, sizeof b)) != 0) { fwrite(b, 1, n, f); off += n; }
    fclose(f);
}

/* 組字事件轉成 B_INPUT_METHOD_EVENT 訊息 / turn a composition event into a B_INPUT_METHOD_EVENT message */
void DimeMethod::Emit(const hk_event* e)
{
    BMessage* m = new BMessage(B_INPUT_METHOD_EVENT);
    m->AddInt32("be:opcode", e->op);
    if (e->op == HK_STARTED) m->AddMessenger("be:reply_to", fLoopMsg);
    if (e->op == HK_CHANGED) {
        BString s(e->str, e->len);
        m->AddString("be:string", s);
        for (int i = 0; i < e->nclause; i++) {
            m->AddInt32("be:clause_start", e->cstart[i]);
            m->AddInt32("be:clause_end", e->cend[i]);
        }
        m->AddInt32("be:selection", e->sel0);
        m->AddInt32("be:selection", e->sel1);
        m->AddBool("be:confirmed", e->confirmed != 0);
    }
    Send(m);
    /* 每次組字都要位置：送出後的聯想詞視窗也用它（程式只在組字中回覆）
       ask on every change: the word list shown after a commit uses it too, and
       applications answer only while composing */
    if (e->op == HK_CHANGED && !e->confirmed && e->len) {
        m = new BMessage(B_INPUT_METHOD_EVENT);
        m->AddInt32("be:opcode", B_INPUT_METHOD_LOCATION_REQUEST);
        Send(m);
    }
}

/* 在 Filter 裡放進輸出清單，其他時候直接排進佇列 / inside Filter add to its output list, otherwise enqueue */
void DimeMethod::Send(BMessage* m)
{
    if (fOut) fOut->AddItem(m);
    else EnqueueMessage(m);
}

/* Haiku 用 UTF-8，什麼字都送得出去 / Haiku uses UTF-8, so everything can be delivered */
static dime_bool AllOut(void*, dime_char32) { return 1; }

/* 視窗在第一次要用時才開。關機被使用者取消時，input_server 已經把它關掉了，所以不在就重開一個
   the window opens on first use, and again if a cancelled shutdown closed it */
void DimeMethod::ShowCandidates(BMessage* m)
{
    if (!fWin.IsValid()) {
        fWin = BMessenger(new CandidateWindow());
        if (fLoopMsg.LockTarget()) { fLooper->SetWindow(fWin); fLooper->Unlock(); }
    }
    fWin.SendMessage(m);
}

/* 候選字視窗：開著清單就顯示「1台灣 2臺灣 …」（位置由 Emit 要）
   Candidate window, shown while a list is open; Emit asks for its position */
void DimeMethod::UpdateCandidates()
{
    char label[4], text[64];
    BString line;
    for (int k = 0; k < DIME_PAGE_MAX && hk_candidate_row(&fIme, k, label, text, sizeof text); k++) {
        if (k) line << "  ";
        line << label << text;
    }
    if (line.Length()) {
        const dime_char32* mk;
        int mn = dos_ime_mark(&fIme.dos, &mk);
        if (mn) {                                   // 右端標記：先空一格 / right-end mark after a gap
            line << "   ";
            for (int i = 0; i < mn; i++) { char u[8]; u[hk_utf8(mk[i], u)] = 0; line << u; }
        }
        BMessage m(kMsgCandidates);
        m.AddString("text", line);
        ShowCandidates(&m);
        fListShown = true;
    } else if (fListShown) {
        fWin.SendMessage(kMsgHide);
        fListShown = false;
    }
}

/* 狀態改變時更新 Deskbar 圖示上的字 / update the character on the Deskbar icon when the state changes */
void DimeMethod::UpdateIcon(bool tray)
{
    dime_char32 c = hk_state_char(&fIme);
    uchar bits[16 * 16];
    if (c == fIconChar || !DrawIcon(c, fIme.dos.chinese != 0, bits)) return;
    fIconChar = c;
    SetIcon(bits);
    if (tray && fActivated && sOwner) fActivated(this->*sOwner, true);   /* 會再呼叫 MethodActivated(true)，無副作用 / calls MethodActivated(true) again, harmlessly */
}

/* input_server 給的每個按鍵都經過這裡 / every key from input_server passes here */
filter_result DimeMethod::Filter(BMessage* message, BList* outList)
{
    if (fInit != B_OK || message->what != B_KEY_DOWN) return B_DISPATCH_MESSAGE;
    int32 key = 0, mods = 0, raw = 0;
    int8 byte = 0;
    message->FindInt32("key", &key);
    message->FindInt32("modifiers", &mods);
    message->FindInt32("raw_char", &raw);
    message->FindInt8("byte", &byte);
    fOut = outList;
    int consumed = hk_key(&fIme, (uint8)byte, raw, key, (unsigned)mods);
    UpdateCandidates();
    fOut = NULL;
    UpdateIcon(true);
    if (dime_userdict_dirty(fCtx)) SaveUser();
    /* 新的事件會取代原訊息：沒被用掉的鍵要把原訊息接在送出的字後面
       new events replace the message: re-append it when the key is not ours */
    if (!consumed && outList->CountItems() > 0) outList->AddItem(new BMessage(*message));
    if (outList->CountItems() > 0) return B_DISPATCH_MESSAGE;
    return consumed ? B_SKIP_MESSAGE : B_DISPATCH_MESSAGE;
}

/* 使用者在 Deskbar 選了或離開 DIME / the user selected or left DIME in the Deskbar */
status_t DimeMethod::MethodActivated(bool active)
{
    fSelected = active;
    if (fInit == B_OK && !active) {
        hk_deactivate(&fIme);                   /* 送出組字中的內容 / commit what is pending */
        fWin.SendMessage(kMsgHide);
        fListShown = false;
    }
    return BInputServerMethod::MethodActivated(active);
}

extern "C" _EXPORT BInputServerMethod* instantiate_input_method()
{
    return new DimeMethod();
}
