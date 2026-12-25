#include "ui/lobby.h"

#include <commctrl.h>
#include <d2d1.h>
#include <dwrite.h>
#include <uxtheme.h>
#include <wrl/client.h>

#include <algorithm>
#include <regex>

#include "ui/app.h"
#include "version.h"

#undef small  // (a Windows header defines it)

#pragma comment(lib, "uxtheme.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using Microsoft::WRL::ComPtr;

namespace {
// (the numbers are used by tools/online_test.py)
enum Ctl {
    IDC_USER = 1001, IDC_PASS = 1002, IDC_REMEMBER = 1003, IDC_CONNECT = 1004, IDC_DISCONNECT = 1005, IDC_GUEST = 1006, IDC_FORGET = 1007,
    IDC_PLAYERS = 1008, IDC_READYONLY = 1009, IDC_INVITE = 1010, IDC_READY = 1011, IDC_WATCH = 1012, IDC_CLOSE = 1013,
    IDC_CONSOLE = 1014, IDC_CMD = 1015, IDC_SEND = 1016, IDC_ALLMSG = 1017, IDC_PUBLIC = 1018, IDC_MUTE = 1019,
    IDC_JOIN = 1020, IDC_JOIN2 = 1021, IDC_DISMISS = 1022, IDC_DISMISS2 = 1023, IDC_CANCEL_INVITE = 1024, IDC_SERVER = 1025, IDC_PLAYS = 1026,
    IDC_LENGTH = 1030,  // ... 1036
};
constexpr const wchar_t* kLengths[] = {L"1", L"3", L"5", L"7", L"9", L"11", L"unlimited"};
constexpr int kLengthCount = 7;
constexpr UINT_PTR TIMER_REFRESH = 7;
constexpr ULONGLONG kRetryMs = 4000, kSlowMs = 60000;
constexpr int kRetries = 5;

constexpr UINT32 cBg = 0x26282D, cField = 0x1B1C20, cPublic = 0x3A3055, cCard = 0x33363D, cButton = 0x40444D, cText = 0xF1F2F4, cDim = 0xA9AEB8,
                 cFaint = 0x7C818C, cBlue = 0x3B78D8, cGreen = 0x2E9E63, cReady = 0x5FD693, cAmber = 0xFFC04D, cPlaying = 0x7FB2F0, cSelect = 0x35507A;
constexpr COLORREF ref(UINT32 c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

std::wstring widen(const std::string& s) {
    std::wstring w;
    for (unsigned char c : s) w += wchar_t(c);
    return w;
}
int stateOf(const bg::fibs::WhoInfo& w) {
    return !w.opponent.empty() ? 3 : !w.watching.empty() ? 2 : w.away ? 4 : w.ready ? 0 : 1;
}

LRESULT CALLBACK LobbyProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(cs->lpCreateParams));
    }
    if (m == WM_MEASUREITEM) {  // the list asks while it is being created
        reinterpret_cast<MEASUREITEMSTRUCT*>(lp)->itemHeight = MulDiv(29, GetDpiForWindow(h), 96);
        return TRUE;
    }
    auto* self = reinterpret_cast<Lobby*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (self && self->hwnd()) return self->proc(m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}
}  // namespace

// Draws on a device context with Direct2D, so shapes and text match the board's.
struct Lobby::Paint {
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<IDWriteTextFormat> title, bold, body, small, wrapped;
    ID2D1Factory* d2d;
    Paint(ID2D1Factory* f, IDWriteFactory* dw) : d2d(f) {
        auto make = [&](float size, DWRITE_FONT_WEIGHT w, bool wrap, ComPtr<IDWriteTextFormat>& out) {
            if (FAILED(dw->CreateTextFormat(L"Segoe UI", nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", out.GetAddressOf()))) return;
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            if (wrap) return;
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> dots;
            dw->CreateEllipsisTrimmingSign(out.Get(), dots.GetAddressOf());
            out->SetTrimming(&t, dots.Get());
        };
        make(18, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, title);
        make(14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, bold);
        make(14.5f, DWRITE_FONT_WEIGHT_NORMAL, false, body);
        make(13, DWRITE_FONT_WEIGHT_NORMAL, false, small);
        make(13, DWRITE_FONT_WEIGHT_NORMAL, true, wrapped);
    }
    // Everything after this is in device-independent units from the corner of r.
    bool begin(HDC dc, const RECT& r, UINT dpi) {
        if (!rt) {
            auto p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
            if (FAILED(d2d->CreateDCRenderTarget(&p, rt.GetAddressOf())) || FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0), brush.GetAddressOf()))) {
                rt.Reset();
                return false;
            }
        }
        if (r.right <= r.left || r.bottom <= r.top || FAILED(rt->BindDC(dc, &r))) return false;
        rt->SetDpi(float(dpi), float(dpi));
        rt->BeginDraw();
        return true;
    }
    void end() {
        if (rt->EndDraw() == D2DERR_RECREATE_TARGET) {
            brush.Reset();
            rt.Reset();
        }
    }
    void clear(UINT32 c) { rt->Clear(D2D1::ColorF(c)); }
    void round(D2D1_RECT_F r, float rad, UINT32 c) {
        brush->SetColor(D2D1::ColorF(c));
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), brush.Get());
    }
    void outline(D2D1_RECT_F r, float rad, UINT32 c) {
        brush->SetColor(D2D1::ColorF(c));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + .75f, r.top + .75f, r.right - .75f, r.bottom - .75f), rad, rad), brush.Get(), 1.5f);
    }
    void dot(float x, float y, float rad, UINT32 c) {
        brush->SetColor(D2D1::ColorF(c));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), rad, rad), brush.Get());
    }
    void line(float x0, float y0, float x1, float y1, UINT32 c, float w) {
        brush->SetColor(D2D1::ColorF(c));
        rt->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), brush.Get(), w);
    }
    void text(const std::wstring& s, D2D1_RECT_F r, IDWriteTextFormat* f, UINT32 c, DWRITE_TEXT_ALIGNMENT a = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (r.right <= r.left || !f) return;
        brush->SetColor(D2D1::ColorF(c));
        f->SetTextAlignment(a);
        rt->DrawText(s.c_str(), UINT32(s.size()), f, r, brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
};

Lobby::Lobby(App* app, HWND parent, HINSTANCE inst) : app_(app), inst_(inst) {
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = LobbyProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"FIBSMasterLobby";
    RegisterClassExW(&wc);
    fieldBrush_ = CreateSolidBrush(ref(cField));
    publicBrush_ = CreateSolidBrush(ref(cPublic));
    gfx_ = std::make_unique<Paint>(app->d2dFactory(), app->textFactory());
    readyOnly_ = app->lobbyReadyOnly();
    create(parent);
}

Lobby::~Lobby() {
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
    if (font_) DeleteObject(font_);
    if (fieldBrush_) DeleteObject(fieldBrush_);
    if (publicBrush_) DeleteObject(publicBrush_);
}

void Lobby::makeFonts() {
    HFONT f = CreateFontW(-dp(16), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    for (int id : {IDC_USER, IDC_PASS, IDC_CMD, IDC_PLAYERS}) SendDlgItemMessageW(hwnd_, id, WM_SETFONT, WPARAM(f), TRUE);
    if (font_) DeleteObject(font_);
    font_ = f;
    const int widths[] = {150, 70, 165, 64, 104, 150};
    for (int i = 0; i < 6; ++i) ListView_SetColumnWidth(GetDlgItem(hwnd_, IDC_PLAYERS), i, dp(widths[i]));
}

void Lobby::create(HWND parent) {
    HWND h = CreateWindowExW(WS_EX_CONTROLPARENT, L"FIBSMasterLobby", L"FIBS lobby", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 400, 600, parent,
                             nullptr, inst_, this);
    dpi_ = GetDpiForWindow(h);
    auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 10, 10, h, HMENU(INT_PTR(id)), inst_, nullptr);
    };
    auto button = [&](const wchar_t* text, int id) {
        // the button under the mouse is a little lighter
        SetWindowSubclass(mk(L"BUTTON", text, BS_OWNERDRAW, id), [](HWND b, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR self) -> LRESULT {
            auto* L = reinterpret_cast<Lobby*>(self);
            const int id = GetDlgCtrlID(b);
            if (m == WM_MOUSEMOVE && L->hot_ != id) {
                L->hot_ = id;
                TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, b, 0};
                TrackMouseEvent(&t);
                InvalidateRect(b, nullptr, FALSE);
            } else if (m == WM_MOUSELEAVE) {
                if (L->hot_ == id) L->hot_ = 0;
                InvalidateRect(b, nullptr, FALSE);
            } else if (m == WM_ERASEBKGND) return 1;
            else if (m == WM_LBUTTONDBLCLK) m = WM_LBUTTONDOWN;  // two quick presses are two presses
            return DefSubclassProc(b, m, w, l);
        }, 1, DWORD_PTR(this));
    };
    // (made in the order Tab goes through them)
    button(L"Ready to play", IDC_READY);
    button(L"Log out", IDC_DISCONNECT);
    button(L"Back to game", IDC_CLOSE);
    mk(L"EDIT", L"", ES_AUTOHSCROLL, IDC_USER);
    mk(L"EDIT", L"", ES_AUTOHSCROLL | ES_PASSWORD, IDC_PASS);
    button(L"Remember me", IDC_REMEMBER);
    button(L"Forget this account", IDC_FORGET);
    button(L"Log in", IDC_CONNECT);
    button(L"New account...", IDC_GUEST);
    button(L"Accept", IDC_JOIN);
    button(L"Dismiss", IDC_DISMISS);
    button(L"Accept", IDC_JOIN2);
    button(L"Dismiss", IDC_DISMISS2);
    button(L"Cancel", IDC_CANCEL_INVITE);
    button(L"Ready only", IDC_READYONLY);
    HWND lv = mk(WC_LISTVIEWW, L"Players online", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDRAWFIXED, IDC_PLAYERS);
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SetWindowTheme(lv, L"DarkMode_Explorer", nullptr);
    SetWindowTheme(ListView_GetHeader(lv), L"DarkMode_ItemsView", nullptr);
    // the dark header keeps black text unless it is told otherwise; it asks its parent, the list
    SetWindowSubclass(lv, [](HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) -> LRESULT {
        if (m == WM_NOTIFY && reinterpret_cast<NMHDR*>(l)->code == NM_CUSTOMDRAW &&
            reinterpret_cast<NMHDR*>(l)->hwndFrom == ListView_GetHeader(h)) {
            auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(l);
            if (cd->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->dwDrawStage == CDDS_ITEMPREPAINT) SetTextColor(cd->hdc, ref(cText));
            return CDRF_DODEFAULT;
        }
        return DefSubclassProc(h, m, w, l);
    }, 1, 0);
    ListView_SetBkColor(lv, ref(cField));
    const wchar_t* cols[] = {L"Name", L"Rating", L"Status", L"Exp", L"You vs them", L"Client"};
    for (int i = 0; i < 6; ++i) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<wchar_t*>(cols[i]);
        c.cx = 80;
        ListView_InsertColumn(lv, i, &c);
    }
    int order[] = {0, 3, 1, 2, 4, 5};  // experience stands right beside the name
    ListView_SetColumnOrderArray(lv, 6, order);
    for (int i = 0; i < kLengthCount; ++i) button(i == 6 ? L"\u221E" : kLengths[i], IDC_LENGTH + i);
    button(L"Invite", IDC_INVITE);
    button(L"Watch", IDC_WATCH);
    button(L"All", IDC_ALLMSG);
    button(L"Public", IDC_PUBLIC);
    button(L"Mute", IDC_MUTE);
    button(L"Server text", IDC_SERVER);
    button(L"Game plays", IDC_PLAYS);
    if (HWND con = con_.create(h, IDC_CONSOLE, inst_, dpi_)) ShowWindow(con, SW_SHOW);
    mk(L"EDIT", L"", ES_AUTOHSCROLL, IDC_CMD);
    button(L"Send", IDC_SEND);
    // what belongs in an empty box
    for (int id : {IDC_USER, IDC_PASS, IDC_CMD})
        SetWindowSubclass(GetDlgItem(h, id), [](HWND e, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR self) -> LRESULT {
            const LRESULT r = DefSubclassProc(e, m, w, l);
            if (m == WM_PAINT) {
                auto* L = reinterpret_cast<Lobby*>(self);
                paintHint(e, L->font_, L->hint(GetDlgCtrlID(e)));
            } else if (m == WM_CHAR || m == WM_SETTEXT || m == WM_KEYDOWN || m == WM_ENABLE) InvalidateRect(e, nullptr, TRUE);
            return r;
        }, 2, DWORD_PTR(this));

    hwnd_ = h;
    makeFonts();
    refreshAccounts();
    setConnected(false, false);
    setStatus(L"Not connected. FIBS (fibs.com) is free.");
    publicChatChanged();
    selectionChanged();
    SetTimer(h, TIMER_REFRESH, 1000, nullptr);
}

void Lobby::place(const RECT& r) { MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE); }

void Lobby::setVisible(bool on) {
    if (!on && IsChild(hwnd_, GetFocus())) SetFocus(GetParent(hwnd_));
    if (on) refreshPlayers();
    ShowWindow(hwnd_, on ? SW_SHOWNA : SW_HIDE);
}

void Lobby::setGame(bool yourTurn) {
    if (yourTurn == yourTurn_) return;
    yourTurn_ = yourTurn;
    SetDlgItemTextW(hwnd_, IDC_CLOSE, yourTurn ? L"Your turn" : L"Back to game");
}

void Lobby::focusLogin() {
    if (form_) SetFocus(GetDlgItem(hwnd_, getText(IDC_USER).empty() ? IDC_USER : IDC_PASS));
}

void Lobby::dpiChanged() {
    dpi_ = GetDpiForWindow(hwnd_);
    makeFonts();
    // the list asks for the height of its rows again when it hears that its place changed
    HWND lv = GetDlgItem(hwnd_, IDC_PLAYERS);
    RECT r;
    GetWindowRect(lv, &r);
    WINDOWPOS wp{lv, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOOWNERZORDER | SWP_NOZORDER};
    SendMessageW(lv, WM_WINDOWPOSCHANGED, 0, LPARAM(&wp));
    layout();
}

int Lobby::outCard() const { return wanted_.retryAt ? 1 : !note_.empty() ? 3 : !sent_.name.empty() && !sent_.cancelled ? 2 : 0; }

void Lobby::layout() {
    if (!hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const int W = rc.right, H = rc.bottom, m = dp(12), gap = dp(6), r = W - m, bh = dp(30);
    HDWP dw = BeginDeferWindowPos(40);
    auto put = [&](int id, int x, int y, int w, int h, bool show = true) {
        dw = DeferWindowPos(dw, GetDlgItem(hwnd_, id), nullptr, x, y, std::max(w, 1), std::max(h, 1),
                            SWP_NOZORDER | SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    };
    auto field = [&](int i, int id, int x, int y, int w, bool show = true) {
        fields_[i] = show ? RECT{x, y, x + w, y + dp(32)} : RECT{};
        put(id, x + dp(9), y + dp(6), w - dp(18), dp(21), show);
    };
    int y = dp(10);
    put(IDC_CLOSE, r - dp(108), y, dp(108), bh);
    put(IDC_DISCONNECT, r - dp(108 + 6 + 72), y, dp(72), bh, !form_);
    titleBox_ = {m, y, r - dp(108 + 6) - (form_ ? 0 : dp(72 + 6)), y + bh};
    y += bh + dp(6);
    put(IDC_READY, r - dp(126), y - dp(4), dp(126), dp(28), !form_ && loggedIn_);
    statusBox_ = {m, y, !form_ && loggedIn_ ? r - dp(130) : r, y + dp(20)};
    y += dp(28);

    const int half = (r - m - gap) / 2;
    field(0, IDC_USER, m, y, half, form_);
    field(1, IDC_PASS, m + half + gap, y, half, form_);
    put(IDC_REMEMBER, m, y + dp(38), half, bh, form_);
    put(IDC_FORGET, m + half + gap, y + dp(38), half, bh, form_);
    put(IDC_CONNECT, m, y + dp(74), half, dp(34), form_);
    put(IDC_GUEST, m + half + gap, y + dp(74), half, dp(34), form_);
    if (form_) y += dp(120);

    // invitations come first: to us, then ours
    for (int i = 0; i < 2; ++i) {
        const bool on = i < int(invitations_.size());
        cards_[i] = on ? RECT{m, y, r, y + dp(54)} : RECT{};
        put(i ? IDC_DISMISS2 : IDC_DISMISS, r - dp(8 + 76), y + dp(11), dp(76), dp(32), on);
        put(i ? IDC_JOIN2 : IDC_JOIN, r - dp(8 + 76 + 6 + 76), y + dp(11), dp(76), dp(32), on);
        if (on) y += dp(60);
    }
    const int out = outCard(), ch = out == 3 ? dp(74) : dp(54);
    cards_[2] = out ? RECT{m, y, r, y + ch} : RECT{};
    put(IDC_CANCEL_INVITE, r - dp(8 + 76), y + (ch - dp(32)) / 2, dp(76), dp(32), out != 0);
    if (out) y += ch + dp(6);

    // the players and the messages share the rest
    const bool list = !form_;
    const int below = dp(34 + 8 + 32) + m;  // tabs, the command box
    const int fixed = list ? dp(30 + 6 + 30 + 6 + 32 + 12) : 0;
    const int rest = std::max(H - y - below - fixed, dp(120));
    const int listH = list ? rest * 58 / 100 : 0;
    listHead_ = list ? RECT{m, y, r - dp(110), y + dp(26)} : RECT{};
    put(IDC_READYONLY, r - dp(108), y - dp(2), dp(108), dp(28), list);
    if (list) y += dp(30);
    put(IDC_PLAYERS, m, y, r - m, listH, list);
    if (list) y += listH + dp(6);
    lengthBox_ = list ? RECT{m, y, m + dp(48), y + bh} : RECT{};
    const int cw = std::min(dp(44), (r - m - dp(50) - 6 * dp(4)) / kLengthCount);
    for (int i = 0; i < kLengthCount; ++i) put(IDC_LENGTH + i, m + dp(50) + i * (cw + dp(4)), y, cw, bh, list);
    if (list) y += bh + dp(6);
    put(IDC_INVITE, m, y, r - m - gap - dp(96), dp(32), list);
    put(IDC_WATCH, r - dp(96), y, dp(96), dp(32), list);
    if (list) y += dp(32 + 12);

    const bool conEnd = con_.atEnd();
    put(IDC_ALLMSG, m, y, dp(42), dp(28));
    put(IDC_PUBLIC, m + dp(46), y, dp(66), dp(28));
    put(IDC_SERVER, r - dp(220), y, dp(108), dp(28), !public_);
    put(IDC_PLAYS, r - dp(110), y, dp(110), dp(28), !public_);
    put(IDC_MUTE, r - dp(76), y, dp(76), dp(28), public_);
    y += dp(34);
    const int cy = H - m - dp(32);
    put(IDC_CONSOLE, m, y, r - m, cy - dp(8) - y);
    field(2, IDC_CMD, m, cy, r - m - gap - dp(76));
    put(IDC_SEND, r - dp(76), cy, dp(76), dp(32));
    if (dw) EndDeferWindowPos(dw);
    if (conEnd) con_.toEnd();  // still at the newest line in its new size
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ drawing
void Lobby::paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd_, &ps);
    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (gfx_->begin(dc, rc, dpi_)) {
        Paint& g = *gfx_;
        g.clear(cBg);
        auto box = [&](const RECT& r) { return D2D1::RectF(dip(r.left), dip(r.top), dip(r.right), dip(r.bottom)); };
        g.text(L"FIBS lobby", box(titleBox_), g.title.Get(), cText);
        g.text(status_, box(statusBox_), g.small.Get(), cDim);
        for (int i = 0; i < 3; ++i)
            if (fields_[i].right > fields_[i].left) g.round(box(fields_[i]), 6, i == 2 && public_ ? cPublic : cField);
        if (listHead_.right > listHead_.left) {
            std::wstring n = L"Players online";
            if (loggedIn_ && online_) n += L" (" + std::to_wstring(online_) + L")";
            g.text(n, box(listHead_), g.bold.Get(), cText);
            g.text(L"Points", box(lengthBox_), g.small.Get(), cDim);
        }
        auto about = [&](const std::string& name) {
            std::wstring s;
            if (who_)
                if (auto it = who_->find(name); it != who_->end()) s = std::to_wstring(int(it->second.rating + 0.5)) + L", exp " + std::to_wstring(it->second.experience);
            return s;
        };
        for (int i = 0; i < 2; ++i) {  // the newest first
            if (i >= int(invitations_.size())) break;
            const size_t k = invitations_.size() - 1 - i;
            const D2D1_RECT_F c = box(cards_[i]);
            g.round(c, 8, cCard);
            g.round(D2D1::RectF(c.left, c.top + 8, c.left + 4, c.bottom - 8), 2, cReady);
            static const std::wregex len(L"(\\d+) point|unlimited|resume");
            std::wsmatch mm;
            std::wstring what = L"invites you";
            if (std::regex_search(invitationTexts_[k], mm, len))
                what = mm[1].matched ? mm[1].str() + (mm[1].str() == L"1" ? L" point" : L" points") : mm.str() == L"resume" ? std::wstring(L"resume") : std::wstring(L"unlimited");
            if (const std::wstring a = about(invitations_[k]); !a.empty()) what += L" \u2022 " + a;
            if (i == 1 && invitations_.size() > 2) what += L" \u2022 " + std::to_wstring(invitations_.size() - 2) + L" more";
            g.text(widen(invitations_[k]) + L" invites you", D2D1::RectF(c.left + 14, c.top + 6, c.right - 172, c.top + 28), g.bold.Get(), cText);
            g.text(what, D2D1::RectF(c.left + 14, c.top + 27, c.right - 172, c.top + 47), g.small.Get(), cDim);
        }
        if (const int out = outCard()) {
            const D2D1_RECT_F c = box(cards_[2]);
            g.round(c, 8, cCard);
            g.round(D2D1::RectF(c.left, c.top + 8, c.left + 4, c.bottom - 8), 2, cAmber);
            const float l = c.left + 14, r = c.right - 94;
            if (out == 3) g.text(note_, D2D1::RectF(l, c.top + 4, r, c.bottom - 4), g.wrapped.Get(), cText);
            else {
                std::wstring head, line;
                UINT32 color = cDim;
                if (out == 1) {
                    head = L"Inviting " + widen(wanted_.name) + L" in a moment";
                    line = L"FIBS wants a pause between invitations";
                } else {
                    const ULONGLONG s = (GetTickCount64() - sent_.at) / 1000;
                    wchar_t t[32];
                    swprintf(t, 32, L"%llu:%02llu", s / 60, s % 60);
                    head = L"Waiting for " + widen(sent_.name);
                    line = sent_.what + L" \u2022 " + t;
                    std::string busy;
                    if (who_)
                        if (auto it = who_->find(sent_.name); it != who_->end() && it->second.opponent != me_) busy = it->second.opponent;
                    if (!busy.empty()) line += L" \u2022 now playing " + widen(busy);
                    else if (s * 1000 >= kSlowMs) line += L" \u2022 no answer yet";
                    if (!busy.empty() || s * 1000 >= kSlowMs) color = cAmber;
                }
                g.text(head, D2D1::RectF(l, c.top + 6, r, c.top + 28), g.bold.Get(), cText);
                g.text(line, D2D1::RectF(l, c.top + 27, r, c.top + 47), g.small.Get(), color);
            }
        }
        g.end();
    }
    EndPaint(hwnd_, &ps);
}

bool Lobby::isOn(int id) const {
    return id == IDC_READY ? ready_ : id == IDC_READYONLY ? readyOnly_ : id == IDC_REMEMBER ? remember_ : id == IDC_SERVER ? app_->showServerText() : id == IDC_PLAYS ? app_->showPlays() : id == IDC_ALLMSG ? !public_ : id == IDC_PUBLIC ? public_
           : id == IDC_LENGTH + length_;
}

Lobby::Look Lobby::lookOf(int id) const {
    switch (id) {
        case IDC_CONNECT: case IDC_INVITE: return Look::Primary;
        case IDC_JOIN: case IDC_JOIN2: return Look::Good;
        case IDC_FORGET: case IDC_MUTE: return Look::Quiet;
        case IDC_CLOSE: return yourTurn_ ? Look::Good : Look::Plain;
        case IDC_READY: case IDC_READYONLY: case IDC_REMEMBER: case IDC_SERVER: case IDC_PLAYS: return Look::Toggle;
        case IDC_ALLMSG: case IDC_PUBLIC: return Look::Chip;
    }
    return id >= IDC_LENGTH && id < IDC_LENGTH + kLengthCount ? Look::Chip : Look::Plain;
}

void Lobby::drawButton(const DRAWITEMSTRUCT& d) {
    if (!gfx_->begin(d.hDC, d.rcItem, dpi_)) return;
    Paint& g = *gfx_;
    const int id = int(d.CtlID);
    const Look look = lookOf(id);
    const bool on = isOn(id), off = d.itemState & ODS_DISABLED;
    const bool inCard = id >= IDC_JOIN && id <= IDC_CANCEL_INVITE;
    const float w = dip(d.rcItem.right - d.rcItem.left), h = dip(d.rcItem.bottom - d.rcItem.top);
    const D2D1_RECT_F all = D2D1::RectF(0, 0, w, h);
    g.clear(inCard ? cCard : cBg);
    UINT32 fill = look == Look::Primary ? cBlue : look == Look::Good ? cGreen : look == Look::Chip ? (on ? cBlue : 0x31343B)
                  : look == Look::Quiet || look == Look::Toggle ? (inCard ? cCard : cBg) : inCard ? 0x4A4F59 : cButton;
    if (off) fill = look == Look::Quiet || look == Look::Toggle ? cBg : 0x2E3036;
    else if (d.itemState & ODS_SELECTED || hot_ == id) {  // lighter under the mouse, darker while pressed
        const int by = d.itemState & ODS_SELECTED ? -14 : 14;
        UINT32 c = 0;
        for (int s = 0; s < 24; s += 8) c |= UINT32(std::clamp(int(fill >> s & 255) + by, 0, 255)) << s;
        fill = c;
    }
    g.round(all, 6, fill);
    const UINT32 ink = off ? 0x747983 : look == Look::Quiet ? cDim : cText;
    if (look == Look::Toggle) {  // a small switch
        const float y = h / 2, x = 4;
        g.round(D2D1::RectF(x, y - 8, x + 28, y + 8), 8, off ? 0x3A3D44 : on ? cGreen : 0x555A64);
        g.dot(on ? x + 20 : x + 8, y, 5.5f, off ? 0x747983 : 0xFFFFFF);
        g.text(getText(id), D2D1::RectF(x + 35, 0, w, h), g.small.Get(), ink);
    } else {
        const bool strong = look == Look::Primary || look == Look::Good;
        g.text(getText(id), D2D1::RectF(4, 0, w - 4, h), strong ? g.bold.Get() : g.small.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (d.itemState & ODS_FOCUS && !(d.itemState & ODS_NOFOCUSRECT)) g.outline(all, 6, 0xC8D8F0);
    g.end();
}

void Lobby::drawRow(const DRAWITEMSTRUCT& d) {
    const int i = int(d.itemID);
    if (i < 0 || i >= int(rows_.size())) return;
    if (!gfx_->begin(d.hDC, d.rcItem, dpi_)) return;
    Paint& g = *gfx_;
    HWND lv = d.hwndItem;
    const Row& row = rows_[i];
    const bool selected = ListView_GetItemState(lv, i, LVIS_SELECTED) != 0;
    const UINT32 bg = selected ? cSelect : i % 2 ? 0x202227 : cField;
    g.clear(bg);
    const float h = dip(d.rcItem.bottom - d.rcItem.top);
    for (int c = 0; c < 6; ++c) {
        RECT r;
        if (!ListView_GetSubItemRect(lv, i, c, c ? LVIR_BOUNDS : LVIR_LABEL, &r)) continue;
        wchar_t buf[256] = L"";
        ListView_GetItemText(lv, i, c, buf, 256);
        const float l = dip(r.left - d.rcItem.left) + (c ? 6 : 8), e = dip(r.right - d.rcItem.left) - 6;
        UINT32 ink = row.standing == 2 ? 0x6E737D : c == 0 ? row.standing == 1 ? 0xFFD54A : cText : c == 1 ? cText : cDim;
        float x = l;
        if (c == 2) {
            const UINT32 colors[] = {cReady, cFaint, cPlaying, cPlaying, cAmber};
            const UINT32 s = row.standing == 2 ? 0x6E737D : colors[row.state];
            g.dot(l + 4, h / 2, 4, s);
            x += 14;
            ink = row.standing == 2 ? s : row.state == 0 ? cReady : row.state == 4 ? cAmber : cDim;
        }
        if (selected && ink != cReady && ink != 0xFFD54A) ink = cText;
        g.text(buf, D2D1::RectF(x, 0, e, h), c == 0 ? g.bold.Get() : c == 1 ? g.body.Get() : g.small.Get(), ink);
    }
    g.end();
}

// ------------------------------------------------------------------ login
std::wstring Lobby::getText(int id) const {
    HWND c = GetDlgItem(hwnd_, id);
    int n = GetWindowTextLengthW(c);
    std::wstring s(size_t(n) + 1, L'\0');
    GetWindowTextW(c, s.data(), n + 1);
    s.resize(size_t(n));
    return s;
}

void Lobby::setStatus(const std::wstring& s) {
    status_ = s;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The account used last, with its password, unless a name was typed already.
void Lobby::refreshAccounts() {
    std::wstring pick = getText(IDC_USER);
    if (pick.empty())
        if (auto all = app_->savedAccounts(); !all.empty()) pick = all[0];
    SetDlgItemTextW(hwnd_, IDC_USER, pick.c_str());
    accountChosen(pick);
}

// A name was typed: its saved password, if it has one.
void Lobby::accountChosen(const std::wstring& name) {
    std::wstring p;
    bool saved = !name.empty() && app_->loadLoginFor(name, p);
    SetDlgItemTextW(hwnd_, IDC_PASS, p.c_str());
    remember_ = saved || name.empty();
    redraw(IDC_REMEMBER);
    EnableWindow(GetDlgItem(hwnd_, IDC_FORGET), saved && !app_->fibsConnected());
    SecureZeroMemory(p.data(), p.size() * sizeof(wchar_t));
}

bool Lobby::startAutoLogin() {
    if (app_->savedAccounts().empty() || app_->fibsConnected()) return false;
    refreshAccounts();
    connectNow();
    return true;
}

void Lobby::connectNow() {
    std::wstring u = getText(IDC_USER), p = getText(IDC_PASS);
    if (u.empty() || p.empty()) {
        setStatus(L"Enter your FIBS user name and password, or press New account.");
        return;
    }
    app_->fibsConnect(u, p, remember_, false);
    SecureZeroMemory(p.data(), p.size() * sizeof(wchar_t));
}

void Lobby::setConnected(bool connected, bool loggedIn) {
    connected_ = connected;
    loggedIn_ = loggedIn;
    form_ = !connected && !app_->reconnecting();
    if (!connected) accountChosen(getText(IDC_USER));
    EnableWindow(GetDlgItem(hwnd_, IDC_SEND), connected && !(public_ && app_->publicMuted()));
    if (!connected) {
        filling_ = true;
        ListView_DeleteAllItems(GetDlgItem(hwnd_, IDC_PLAYERS));
        filling_ = false;
        rows_.clear();
        online_ = 0;
        sent_ = {};
        wanted_ = {};
        note_.clear();
        clearInvitations();
    }
    SetDlgItemTextW(hwnd_, IDC_DISCONNECT, loggedIn ? L"Log out" : L"Stop");
    selectionChanged();
    // a control that just went away may have had the keyboard
    HWND f = GetFocus();
    layout();
    if (IsChild(hwnd_, f) && !IsWindowVisible(f) && IsWindowVisible(hwnd_)) SetFocus(GetParent(hwnd_));
}

// ------------------------------------------------------------------ messages
const wchar_t* Lobby::hint(int id) const {
    return id == IDC_USER ? L"FIBS user name" : id == IDC_PASS ? L"Password" : !public_ ? L"FIBS command, e.g. who or help"
           : app_->publicMuted() ? L"Public chat is muted" : L"To EVERYONE on FIBS";
}

void Lobby::showPublic(bool on) {
    if (on != public_) {
        draft_[public_] = getText(IDC_CMD);  // text typed for one is never sent to the other
        public_ = on;
        SetDlgItemTextW(hwnd_, IDC_CMD, draft_[on].c_str());
    }
    publicChatChanged();
}

void Lobby::publicChatChanged() {
    const bool muted = app_->publicMuted();
    con_.setFilter(public_ ? ConFilter::Public : ConFilter::All);
    con_.setMuted(muted);
    con_.setShown(app_->showServerText(), app_->showPlays());
    redraw(IDC_SERVER);
    redraw(IDC_PLAYS);
    con_.setTextSize(app_->fibsTextSize());
    con_.setLines(app_->consoleLog());
    SetDlgItemTextW(hwnd_, IDC_MUTE, muted ? L"Unmute" : L"Mute");
    SetDlgItemTextW(hwnd_, IDC_SEND, public_ ? L"Shout" : L"Send");
    EnableWindow(GetDlgItem(hwnd_, IDC_CMD), !(public_ && muted));
    EnableWindow(GetDlgItem(hwnd_, IDC_SEND), app_->fibsConnected() && !(public_ && muted));
    InvalidateRect(GetDlgItem(hwnd_, IDC_CMD), nullptr, TRUE);
    layout();
}

void Lobby::setReady(bool ready) {
    ready_ = ready;
    redraw(IDC_READY);
}

// ------------------------------------------------------------------ players
void Lobby::playersChanged(const std::map<std::string, bg::fibs::WhoInfo>* who, const std::string& me) {
    who_ = who;
    me_ = me;
    playersDirty_ = true;
}

std::string Lobby::selectedPlayer() const {
    const int i = ListView_GetNextItem(GetDlgItem(hwnd_, IDC_PLAYERS), -1, LVNI_SELECTED);
    return i >= 0 && i < int(rows_.size()) ? rows_[i].name : std::string();
}

void Lobby::selectionChanged() {
    const std::string p = selectedPlayer();
    const std::wstring label = p.empty() ? std::wstring(L"Select a player to invite") : L"Invite " + widen(p);
    if (getText(IDC_INVITE) != label) SetDlgItemTextW(hwnd_, IDC_INVITE, label.c_str());
    for (int id : {IDC_INVITE, IDC_WATCH}) EnableWindow(GetDlgItem(hwnd_, id), loggedIn_ && !p.empty() && p != me_);
}

void Lobby::refreshPlayers() {
    if (!playersDirty_ || !who_) return;
    playersDirty_ = false;
    HWND lv = GetDlgItem(hwnd_, IDC_PLAYERS);
    const std::string selected = selectedPlayer();

    std::vector<const bg::fibs::WhoInfo*> rows;
    for (auto& [name, w] : *who_)
        // ready to play = ready, not in a match, not watching, not away
        if (!readyOnly_ || stateOf(w) == 0) rows.push_back(&w);
    // Default: ready and idle players first, then by rating. Clicking a column heading
    // sorts by that column instead (click again to reverse).
    int col = sortCol_;
    bool desc = sortDesc_;
    std::stable_sort(rows.begin(), rows.end(), [&](auto* a, auto* b) {
        if (col < 0) {
            bool fa = a->ready && a->opponent.empty(), fb = b->ready && b->opponent.empty();
            if (fa != fb) return fa;  // then friends
            const bool pa = app_->person(a->name).standing == 1, pb = app_->person(b->name).standing == 1;
            if (pa != pb) return pa;
            return a->rating > b->rating;
        }
        int c = 0;
        switch (col) {
            case 0: c = _stricmp(a->name.c_str(), b->name.c_str()); break;
            case 1: c = a->rating < b->rating ? -1 : a->rating > b->rating ? 1 : 0; break;
            case 3: c = a->experience < b->experience ? -1 : a->experience > b->experience ? 1 : 0; break;
            case 2: c = stateOf(*a) - stateOf(*b); break;
            case 5: c = _stricmp(a->client.c_str(), b->client.c_str()); break;
            case 4: c = app_->matchesAgainst(a->name) - app_->matchesAgainst(b->name); break;
        }
        if (c == 0) return a->rating > b->rating;
        return desc ? c > 0 : c < 0;
    });
    // filled again without losing the place the reader has scrolled to
    const int top = ListView_GetTopIndex(lv);
    filling_ = true;
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(lv);
    rows_.clear();
    int i = 0;
    for (auto* w : rows) {
        rows_.push_back({w->name, stateOf(*w), app_->person(w->name).standing});
        std::wstring name = widen(w->name) + (w->name == me_ ? L" (you)" : app_->personMark(w->name, false));  // (no notes in the lobby)
        LVITEMW it{};
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = name.data();
        ListView_InsertItem(lv, &it);
        auto set = [&](int col, std::wstring s) { ListView_SetItemText(lv, i, col, s.data()); };
        wchar_t buf[64];
        swprintf(buf, 64, L"%.0f", w->rating);
        set(1, buf);
        set(2, !w->opponent.empty() ? L"Playing " + widen(w->opponent)
               : !w->watching.empty() ? L"Watching " + widen(w->watching)
               : w->away ? std::wstring(L"Away")
               : w->ready ? std::wstring(L"Ready") : std::wstring(L"Not accepting"));
        set(3, std::to_wstring(w->experience));
        set(4, app_->recordAgainst(w->name));
        std::wstring cl = widen(w->client);
        if (const bg::PlayerKind k = app_->kindOf(w->name); k != bg::PlayerKind::Person) cl += k == bg::PlayerKind::Bot ? L"  \u2022 bot" : L"  \u2022 computer";
        set(5, cl);
        if (w->name == selected) ListView_SetItemState(lv, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ++i;
    }
    if (top > 0 && i > 0) {
        ListView_EnsureVisible(lv, i - 1, FALSE);
        ListView_EnsureVisible(lv, std::min(top, i - 1), FALSE);
    }
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lv, nullptr, TRUE);
    filling_ = false;
    online_ = int(who_->size());
    selectionChanged();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Lobby::updateSortArrows() {
    HWND hdr = ListView_GetHeader(GetDlgItem(hwnd_, IDC_PLAYERS));
    for (int i = 0; i < Header_GetItemCount(hdr); ++i) {
        HDITEMW hi{};
        hi.mask = HDI_FORMAT;
        Header_GetItem(hdr, i, &hi);
        hi.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
        if (i == sortCol_) hi.fmt |= sortDesc_ ? HDF_SORTDOWN : HDF_SORTUP;
        Header_SetItem(hdr, i, &hi);
    }
}

// ------------------------------------------------------------------ invitations to us
void Lobby::addInvitation(const std::string& from, const std::wstring& text) {
    removeInvitation(from);
    invitations_.push_back(from);
    invitationTexts_.push_back(text);
    app_->play(Sound::Invitation);
    FLASHWINFO fi{sizeof fi, GetAncestor(hwnd_, GA_ROOT), FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0};
    FlashWindowEx(&fi);
    layout();
}

void Lobby::removeInvitation(const std::string& from) {
    for (size_t i = 0; i < invitations_.size(); ++i)
        if (invitations_[i] == from) {
            invitations_.erase(invitations_.begin() + i);
            invitationTexts_.erase(invitationTexts_.begin() + i);
            layout();
            return;
        }
}

void Lobby::clearInvitations() {
    invitations_.clear();
    invitationTexts_.clear();
    layout();
}

void Lobby::answer(size_t card, bool accept) {
    if (card >= invitations_.size()) return;
    const std::string who = invitations_[invitations_.size() - 1 - card];
    removeInvitation(who);
    if (accept) app_->fibsCommand(L"join " + widen(who), true);
}

// ------------------------------------------------------------------ our invitation
void Lobby::setNote(const std::wstring& text) {
    note_ = text;
    SetDlgItemTextW(hwnd_, IDC_CANCEL_INVITE, outCard() == 3 ? L"OK" : L"Cancel");
    layout();
}

void Lobby::invite(const std::string& name, bool resume, const std::wstring& length) {
    wanted_ = {};
    wanted_.name = name;
    wanted_.command = L"invite " + widen(name);  // without a length FIBS takes up the saved match
    if (!resume) wanted_.command += L" " + (length.empty() ? std::wstring(kLengths[length_]) : length);
    wanted_.at = GetTickCount64();
    setNote(L"");
    app_->fibsCommand(wanted_.command, true);
}

// Cancel, or OK on a note
void Lobby::cancelInvite() {
    const int out = outCard();
    if (out == 1) wanted_ = {};
    if (out == 2) {
        sent_.cancelled = true;
        const std::wstring who = widen(sent_.name);
        setNote(L"No longer waiting for " + who + L". FIBS can't withdraw an invitation, so " + who + L" may still accept. Inviting someone else replaces it.");
        return;
    }
    setNote(L"");
}

void Lobby::inviteTick() {
    if (wanted_.retryAt && GetTickCount64() >= wanted_.retryAt) {
        wanted_.retryAt = 0;
        wanted_.at = GetTickCount64();
        app_->fibsCommand(wanted_.command, true);
        // the card stays until FIBS answers
        wanted_.retryAt = wanted_.at + 3 * kRetryMs;
    }
    if (outCard() == 2) InvalidateRect(hwnd_, &cards_[2], FALSE);
}

void Lobby::serverLine(const std::string& line) {
    if (line.rfind("** ", 0) != 0) return;
    static const std::regex invited(R"(^\*\* You invited (\S+) to (?:an? (\d+) point|(an unlimited)|(resume)))");
    std::smatch m;
    if (std::regex_search(line, m, invited)) {
        wanted_ = {};
        sent_ = {m[1], m[2].matched ? widen(m[2]) + (m[2] == "1" ? L" point" : L" points") : m[3].matched ? std::wstring(L"unlimited") : std::wstring(L"saved match"),
                 GetTickCount64(), false};
        setNote(L"");
        return;
    }
    if (wanted_.name.empty()) return;
    if (line.find("wait for your last invitation") != std::string::npos) {
        if (++wanted_.tries > kRetries) {
            wanted_ = {};
            setNote(L"FIBS isn't taking a new invitation yet. Please try again in a little while.");
        } else {
            wanted_.retryAt = GetTickCount64() + kRetryMs;
            setNote(L"");
        }
        return;
    }
    // any other answer about it: it wasn't sent, and FIBS says why
    if (GetTickCount64() - wanted_.at < 8000 && (line.rfind("** You", 0) == 0 || line.find(wanted_.name) != std::string::npos)) {
        wanted_ = {};
        setNote(widen(line.substr(3)));
    }
}

void Lobby::playerLeft(const std::string& name) {
    removeInvitation(name);
    if (wanted_.name == name || sent_.name == name) {
        const bool tell = wanted_.name == name || !sent_.cancelled;
        if (wanted_.name == name) wanted_ = {};
        if (sent_.name == name) sent_ = {};
        setNote(tell ? widen(name) + L" logged out without answering your invitation." : L"");
    }
}

bool Lobby::matchStarted(const std::string& opponent, bool theyJoined) {
    const bool late = theyJoined && sent_.cancelled && sent_.name == opponent;
    sent_ = {};
    wanted_ = {};
    setNote(L"");
    removeInvitation(opponent);
    return late;
}

// ------------------------------------------------------------------ messages from Windows
LRESULT Lobby::proc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE: layout(); return 0;
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_TIMER:
            if (wp == TIMER_REFRESH) {
                if (IsWindowVisible(hwnd_)) refreshPlayers();  // (while hidden, when it is shown again)
                inviteTick();
            }
            return 0;
        case WM_LBUTTONDOWN: SetFocus(GetParent(hwnd_)); return 0;  // the board's keys work again
        case WM_CTLCOLORSTATIC:  // a disabled box
        case WM_CTLCOLOREDIT: {
            HDC dc = HDC(wp);
            const bool shout = public_ && HWND(lp) == GetDlgItem(hwnd_, IDC_CMD);
            SetTextColor(dc, ref(msg == WM_CTLCOLORSTATIC ? cDim : cText));
            SetBkColor(dc, ref(shout ? cPublic : cField));
            return LRESULT(shout ? publicBrush_ : fieldBrush_);
        }
        case WM_DRAWITEM: {
            const auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (d.CtlType == ODT_LISTVIEW) drawRow(d);
            else drawButton(d);
            return TRUE;
        }
        case WM_NOTIFY: {
            auto* nm = reinterpret_cast<NMHDR*>(lp);
            if (nm->idFrom != IDC_PLAYERS) break;
            if (nm->code == NM_RCLICK) {  // mark a player as a person or a bot
                const int i = reinterpret_cast<NMITEMACTIVATE*>(lp)->iItem;
                if (i >= 0 && i < int(rows_.size())) app_->markMenu(hwnd_, std::string(rows_[i].name));
                refreshPlayers();
                return 0;
            }
            if (nm->code == LVN_ITEMCHANGED && !filling_) {
                selectionChanged();
                return 0;
            }
            if (nm->code == LVN_COLUMNCLICK) {
                int c = reinterpret_cast<NMLISTVIEW*>(lp)->iSubItem;
                if (c == sortCol_) sortDesc_ = !sortDesc_;
                else {
                    sortCol_ = c;
                    sortDesc_ = c == 1 || c == 3 || c == 4 || c == 6;  // numbers: highest first
                }
                updateSortArrows();
                playersDirty_ = true;
                refreshPlayers();
                return 0;
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp), code = HIWORD(wp);
            HWND focus = GetFocus();
            if (id == IDCANCEL) {  // Esc
                app_->closeLobby();
                return 0;
            }
            if (id == IDOK) {  // Enter key (IsDialogMessage)
                const int f = GetDlgCtrlID(focus);
                if (f == IDC_CMD) id = IDC_SEND;
                else if (f == IDC_USER || f == IDC_PASS) id = IDC_CONNECT;
                else if (GetParent(focus) == hwnd_ && SendMessageW(focus, WM_GETDLGCODE, 0, 0) & DLGC_BUTTON) id = f;
                else return 0;
                code = BN_CLICKED;
            }
            if (id == IDC_USER) {
                if (code == EN_CHANGE && focus == GetDlgItem(hwnd_, IDC_USER)) accountChosen(getText(IDC_USER));
                return 0;
            }
            if (code != BN_CLICKED) return 0;  // (gaining and losing the keyboard, too)
            if (HWND b = GetDlgItem(hwnd_, id); b && !IsWindowEnabled(b)) return 0;
            if (id >= IDC_LENGTH && id < IDC_LENGTH + kLengthCount) {
                const int before = length_;
                length_ = id - IDC_LENGTH;
                redraw(IDC_LENGTH + before);
                redraw(id);
                return 0;
            }
            switch (id) {
                case IDC_CLOSE: app_->closeLobby(); return 0;
                case IDC_CONNECT: connectNow(); return 0;
                case IDC_REMEMBER:
                    remember_ = !remember_;
                    redraw(id);
                    return 0;
                case IDC_FORGET: {
                    std::wstring u = getText(IDC_USER);
                    if (u.empty()) return 0;
                    if (MessageBoxW(hwnd_, (L"Remove the saved login for " + u + L" from Windows Credential Manager?\n\n"
                                            L"Its results and history in FIBS Master are kept.").c_str(),
                                    L"Forget account", MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
                        return 0;
                    app_->forgetLogin(u);
                    SetWindowTextW(GetDlgItem(hwnd_, IDC_USER), L"");
                    refreshAccounts();
                    return 0;
                }
                case IDC_GUEST:
                    if (MessageBoxW(hwnd_,
                                    L"This connects to FIBS as 'guest' so you can register a new account.\n\n"
                                    L"Follow the server's instructions in the message area below: type\n"
                                    L"    name YourChosenName\n"
                                    L"in the command box, then your new password twice when asked.\n\n"
                                    L"FIBS sends passwords unencrypted; use a password you don't use anywhere else.\n"
                                    L"When done, press Stop and log in with your new name.",
                                    L"New FIBS account", MB_OKCANCEL | MB_ICONINFORMATION) == IDOK) {
                        showPublic(false);  // the registration is typed as commands
                        app_->fibsConnect(L"guest", L"", false, true);
                    }
                    return 0;
                case IDC_DISCONNECT: app_->fibsDisconnect(); return 0;
                case IDC_SEND: {
                    std::wstring c = getText(IDC_CMD);
                    if (c.empty()) return 0;
                    if (!public_) app_->fibsCommand(c, true);
                    else if (c[0] == L'/') app_->fibsCommand(c.substr(1), true);
                    else if (!app_->shout(c)) return 0;
                    SetDlgItemTextW(hwnd_, IDC_CMD, L"");
                    return 0;
                }
                case IDC_ALLMSG: showPublic(false); return 0;
                case IDC_PUBLIC: showPublic(true); return 0;
                case IDC_SERVER: app_->setLobbyText(!app_->showServerText(), app_->showPlays()); return 0;
                case IDC_PLAYS: app_->setLobbyText(app_->showServerText(), !app_->showPlays()); return 0;
                case IDC_MUTE: app_->setPublicMuted(!app_->publicMuted()); return 0;
                case IDC_WATCH:
                    if (const std::string p = selectedPlayer(); !p.empty()) app_->watchPlayer(p);
                    return 0;
                case IDC_INVITE:
                    if (const std::string p = selectedPlayer(); !p.empty()) invite(p);
                    return 0;
                case IDC_READY: app_->fibsCommand(L"toggle ready", true); return 0;  // (the switch follows FIBS's answer)
                case IDC_READYONLY:
                    readyOnly_ = !readyOnly_;
                    app_->setLobbyReadyOnly(readyOnly_);
                    redraw(id);
                    playersDirty_ = true;
                    refreshPlayers();
                    return 0;
                case IDC_JOIN: answer(0, true); return 0;
                case IDC_JOIN2: answer(1, true); return 0;
                case IDC_DISMISS: answer(0, false); return 0;
                case IDC_DISMISS2: answer(1, false); return 0;
                case IDC_CANCEL_INVITE: cancelInvite(); return 0;
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
