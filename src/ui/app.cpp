#include "ui/logo.h"
#include "ui/app.h"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

#include "core/gnubg_engine.h"
#include "ui/lobby.h"
#include "version.h"

using namespace bg;

App::App() = default;
App::~App() {
    conn_.close();
    if (conBrush_) DeleteObject(conBrush_);
    if (dockFont_) DeleteObject(dockFont_);
}

// Enter in the docked command box sends it to FIBS; Esc returns focus to the board.
static LRESULT CALLBACK DockInputProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
    auto* app = reinterpret_cast<App*>(ref);
    if (m == WM_KEYDOWN && wp == VK_RETURN) { app->dockSend(); return 0; }
    if (m == WM_KEYDOWN && wp == VK_ESCAPE) { SetFocus(GetParent(h)); return 0; }
    if (m == WM_KEYDOWN && wp == 'L' && GetKeyState(VK_CONTROL) < 0) { app->onCommand(ID_LOBBY); return 0; }  // (L alone is a letter here)
    if (m == WM_CHAR && (wp == L'\r' || wp == 27 || wp == 12)) return 0;  // no beep
    const LRESULT r = DefSubclassProc(h, m, wp, lp);
    if (m == WM_PAINT) app->paintDockHint();
    else if (m == WM_CHAR || m == WM_KEYDOWN || m == WM_SETTEXT) InvalidateRect(h, nullptr, TRUE);
    return r;
}

void App::paintDockHint() {
    paintHint(dockInput_, dockFont_, dockPublic_ ? publicMuted() ? L"Muted" : L"Shout to everyone (Enter)" : dockState_ == 1 ? L"Nothing is sent now" : L"Chat (Enter) \u2022 /command for FIBS");
}

HBRUSH App::ctlColor(HDC dc, HWND child) {
    if (child != dockInput_) return nullptr;
    // the box for everyone is violet, like the shouts; the one for the opponent is grey
    static const HBRUSH publicBrush = CreateSolidBrush(RGB(0x3A, 0x30, 0x55));
    SetTextColor(dc, kConText);
    SetBkColor(dc, dockPublic_ ? RGB(0x3A, 0x30, 0x55) : RGB(0x2A, 0x2C, 0x31));
    return dockPublic_ ? publicBrush : conBrush_;
}

void App::dockSend() {
    int n = GetWindowTextLengthW(dockInput_);
    if (n <= 0 || !dockVisible_) return;
    const bool watching = overlay_ == OvWatch;
    std::wstring s(size_t(n) + 1, L'\0');
    GetWindowTextW(dockInput_, s.data(), n + 1);
    s.resize(size_t(n));
    // A leading '/' sends a FIBS command as typed; plain text goes to the chat that is open.
    if (s[0] == L'/') fibsCommand(s.substr(1), true);
    else if (!dockPublic_ && watching) {
        if (!sendToWatched(s)) return;
    } else if (!dockPublic_) fibsCommand(L"say " + s, false);
    else if (!shout(s)) return;  // (not sent: the text stays in the box)
    SetWindowTextW(dockInput_, L"");
    if (chatView_ == 2 && dockPublic_) setDockPublic(false);
    if (!watching) SetFocus(hwnd_);  // back to the board, so Enter / R / D work again
}

void App::setDockPublic(bool pub) {
    if (pub != dockPublic_) {
        int n = GetWindowTextLengthW(dockInput_);
        std::wstring s(size_t(n) + 1, L'\0');
        GetWindowTextW(dockInput_, s.data(), n + 1);
        s.resize(size_t(n));
        dockDraft_[dockPublic_] = s;
        dockPublic_ = pub;
        SetWindowTextW(dockInput_, dockDraft_[pub].c_str());
        SendMessageW(dockInput_, EM_SETSEL, WPARAM(-1), LPARAM(-1));
    }
    refreshDock();
}

// What was typed for one match never goes to the next.
void App::clearMatchDraft() {
    dockDraft_[0].clear();
    if (!dockPublic_ && dockInput_) SetWindowTextW(dockInput_, L"");
}

void App::setChatView(int view) {
    chatView_ = view;
    setDockPublic(view == 1);
    saveSettings();
}

// Shows the chat that is open: its lines, and who the box writes to.
void App::refreshDock() {
    if (chatView_ == 2) dockUnread_[0] = dockUnread_[1] = 0;
    else dockUnread_[chatView_] = 0;
    dock_.setFilter(chatView_ == 2 ? ConFilter::Both : chatView_ == 1 ? ConFilter::Public : ConFilter::Match);
    dock_.setMuted(publicMuted());
    dock_.setLines(conLog_);
    const bool closed = dockPublic_ ? publicMuted() : dockState_ == 1;
    if (closed && GetFocus() == dockInput_) SetFocus(hwnd_);
    EnableWindow(dockInput_, !closed);
    InvalidateRect(dockInput_, nullptr, TRUE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::setPublicMuted(bool on) {
    chatMuted_ = on;
    if (!on && loggedIn_ && own_.silent) {  // this account asked FIBS not to send shouts
        own_.silent = false;
        conn_.send("toggle silent");
    }
    saveSettings();
    if (on) dockUnread_[1] = 0;
    if (on && chatView_ == 2) setDockPublic(false);
    else refreshDock();
    if (lobby_) lobby_->publicChatChanged();
}

// Makes the window wider if it is narrower than this (not when maximised or full screen).
void App::widenWindow(float dips) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const float wDip = rc.right / dpiScale_;
    if (fullscreen_ || IsZoomed(hwnd_) || wDip >= dips) return;
    RECT wr;
    GetWindowRect(hwnd_, &wr);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
    int newW = std::min<int>(int(wr.right - wr.left + (dips - wDip) * dpiScale_), mi.rcWork.right - mi.rcWork.left);
    int left = std::max<int>(mi.rcWork.left, std::min<int>(wr.left, mi.rcWork.right - newW));
    SetWindowPos(hwnd_, nullptr, left, wr.top, newW, wr.bottom - wr.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

// The lobby takes the side panel's place, so the board never has to make room for both. The pages that
// use the whole window or a panel of their own come first: it is back when they close.
void App::updateLobby() {
    const bool visible = lobby_ && lobbyOpen_ && (!overlay_ || overlay_ == OvWatch);
    const bool fits = !overlay_ || boardPage() || overlay_ == OvCard;
    if (lobby_) {
        const auto& o = online_;
        lobby_->setGame(o.inMatch && conn_.active() && !o.bearing && (o.rollOrDouble || o.moving || o.oppDoubled || o.oppResigned || o.betweenGames));
    }
    if (visible == lobbyVisible_ && fits == boardFits_) return;
    const bool changed = visible != lobbyVisible_;
    lobbyVisible_ = visible;
    boardFits_ = fits;
    layout();
    if (changed) lobby_->setVisible(visible);
}

bool App::onPanelEdge(int px, int py) const {
    const float x = px / dpiScale_, y = py / dpiScale_;
    const float edge = panelLeft_ ? panel_.right + 5 : panel_.left - 5;
    return boardFits_ && overlay_ != OvCard && x >= edge - 6 && x < edge + 6 && y >= panel_.top && y < panel_.bottom;
}

Lobby& App::lobby() {
    if (!lobby_) lobby_ = std::make_unique<Lobby>(this, hwnd_, inst_);
    return *lobby_;
}

void App::setLobbyText(bool server, bool plays) {
    conServer_ = server;
    conNoise_ = plays;
    saveSettings();
    refreshMenuChecks();
    if (lobby_) lobby_->publicChatChanged();
}

void App::openLobby() {
    lobby();
    if (overlay_ == OvPicker) closePicker();
    if (overlay_ == OvSetup) closeSetup();
    if (overlay_ && overlay_ != OvWatch) {
        if (boardPage()) haveShown_ = false;
        overlay_ = OvNone;
    }
    lobbyOpen_ = true;
    updateLobby();
    updateDock();
    if (GetFocus() == hwnd_ || backgroundLaunch()) lobby_->focusLogin();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::closeLobby() {
    lobbyOpen_ = false;
    updateLobby();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::updateDock() {
    updateLobby();
    if (!dock_.hwnd()) return;
    const bool watching = overlay_ == OvWatch, want = onlineView() || watching;
    // these pages cover the side panel; the chat is a window of its own and would lie on top of them
    const bool visible = want && !lobbyVisible_ && overlay_ != OvFibsRecord && overlay_ != OvOptions && overlay_ != OvPicker && overlay_ != OvMatches && overlay_ != OvMistakes && overlay_ != OvGuide && (watching || !boardPage());
    if (const int state = !watching ? 0 : canWriteToWatched() ? 2 : 1; state != dockState_) {
        const bool page = !state != !dockState_;
        dockState_ = state;
        if (page && want == dockShown_) layout();
        refreshDock();
    }
    if (visible != dockVisible_) {
        dockVisible_ = visible;
        if (!visible && GetFocus() == dockInput_) SetFocus(hwnd_);
        ShowWindow(dock_.hwnd(), visible ? SW_SHOWNA : SW_HIDE);
        ShowWindow(dockInput_, visible ? SW_SHOWNA : SW_HIDE);
    }
    if (want == dockShown_) return;
    dockShown_ = want;
    if (want) {
        widenWindow(1180);  // room for the chat
    }
    layout();
}

// The results pages open on the kind of match played last (by hand or with suggestions).
void App::openResults() {
    overlay_ = OvFibsRecord;
    assistedPage_ = !matchHist_.empty() && matchHist_.back().assisted;
    oppScroll_ = 0;
}

std::wstring App::sideName(int side) const {
    if (mode_ == Mode::VsComputer) return side == aiSide_ ? L"Computer" : L"You";
    return side == 0 ? L"White" : L"Black";
}

// ------------------------------------------------------------------ init
bool App::init(HWND hwnd, HINSTANCE inst) {
    hwnd_ = hwnd;
    inst_ = inst;
    dpiScale_ = GetDpiForWindow(hwnd) / 96.0f;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dw_.GetAddressOf()))))
        return false;
    auto mk = [&](ComPtr<IDWriteTextFormat>& f, const wchar_t* face, float size, DWRITE_FONT_WEIGHT w) {
        dw_->CreateTextFormat(face, nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                              L"en-us", f.GetAddressOf());
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    };
    mk(fmt_, L"Segoe UI", 14, DWRITE_FONT_WEIGHT_NORMAL);
    mk(fmtBold_, L"Segoe UI", 15, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    mk(fmtSmall_, L"Segoe UI", 12, DWRITE_FONT_WEIGHT_NORMAL);
    mk(fmtTiny_, L"Segoe UI", 10, DWRITE_FONT_WEIGHT_NORMAL);
    mk(fmtMono_, L"Consolas", 13, DWRITE_FONT_WEIGHT_NORMAL);
    mk(fmtCenter_, L"Segoe UI", 13, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    mk(fmtSmallCenter_, L"Segoe UI", 11.5f, DWRITE_FONT_WEIGHT_NORMAL);
    fmtSmallCenter_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    fmtSmallCenter_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmtSmallCenter_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmtCenter_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    fmtCenter_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmtTiny_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    fmtTiny_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmtSmall_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    mk(fmtCardTitle_, L"Georgia", 21, DWRITE_FONT_WEIGHT_NORMAL);
    mk(fmtCardScore_, L"Cambria", 44, DWRITE_FONT_WEIGHT_NORMAL);
    for (IDWriteTextFormat* f : {fmtCardTitle_.Get(), fmtCardScore_.Get()}) {
        f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    mk(fmtTinyL_, L"Segoe UI", 10.5f, DWRITE_FONT_WEIGHT_NORMAL);
    mk(fmtTinyR_, L"Segoe UI", 10.5f, DWRITE_FONT_WEIGHT_NORMAL);
    fmtTinyR_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    fmtTinyL_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmtTinyR_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    wchar_t* appdata = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&appdata, &len, L"APPDATA") == 0 && appdata) {
        dataDir_ = std::filesystem::path(appdata) / kDataFolder;
        free(appdata);
    } else {
        dataDir_ = std::filesystem::current_path() / L"FIBSMasterData";
    }
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
    stats_.load(dataDir_ / L"dice_stats.txt");
    fibsStats_.load(dataDir_ / L"fibs_dice_stats.txt");
    {
        std::ifstream f(dataDir_ / L"records.txt");
        std::stringstream ss;
        ss << f.rdbuf();
        records_.deserialize(ss.str());
    }
    {
        std::ifstream f(dataDir_ / L"account.txt");  // the FIBS account used last
        std::getline(f, account_);
        while (!account_.empty() && (account_.back() == '\r' || account_.back() == ' ')) account_.pop_back();
    }

    loadSettings();
    loadAccountData();
    std::ifstream f(dataDir_ / L"autosave.txt");
    if (f) {
        std::stringstream ss;
        ss << f.rdbuf();
        Match m(5);
        if (m.deserialize(ss.str()) && m.phase() != Phase::MatchOver) {
            match_ = std::move(m);
            lastLength_ = match_.length();
            message_ = L"Resumed your unfinished match.";
        }
    }
    if (message_.empty()) message_ = L"New 5-point match. Press Roll (R) for the opening roll.";
    SetTimer(hwnd_, TIMER_AI, tickMs(), nullptr);
    // FIBS console docked next to the board during online play (hidden otherwise)
    conBrush_ = CreateSolidBrush(RGB(0x2A, 0x2C, 0x31));
    UINT dpi = GetDpiForWindow(hwnd_);
    dockFont_ = CreateFontW(-MulDiv(16, dpi, 96), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                            L"Segoe UI");
    dock_.create(hwnd_, 2001, inst_, dpi);
    dock_.setTextSize(textSize_);
    dockInput_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_, HMENU(INT_PTR(2002)), inst_,
                                 nullptr);
    SendMessageW(dockInput_, WM_SETFONT, WPARAM(dockFont_), TRUE);
    SetWindowSubclass(dockInput_, DockInputProc, 1, DWORD_PTR(this));
    setDockPublic(chatView_ == 1);  // next to the board: the chat of your match, the public one, or both
    // Automated online test (tools/online_test.py): connect to the test server at start-up.
    char* env = nullptr;
    size_t envLen = 0;
    if (_dupenv_s(&env, &envLen, "FIBSMASTER_TEST_AUTOCONNECT") == 0 && env) {
        bool on = env[0] == '1';
        free(env);
        char* host = nullptr;
        if (on && _dupenv_s(&host, &envLen, "FIBSMASTER_FIBS_HOST") == 0 && host) {
            free(host);
            PostMessageW(hwnd_, WM_COMMAND, ID_TEST_CONNECT, 0);
        }
    } else if (fibsAtStart_) {
        PostMessageW(hwnd_, WM_COMMAND, ID_AUTO_CONNECT, 0);
    }
    std::thread(prepareBearoffTable).detach();  // ~1 s; ready before any bear-off
    {
        // GNU Backgammon's neural net (a few seconds to load); the built-in engine is used until then.
        std::thread([path = weightsPath()] { gnubg::init(path); }).detach();
    }
    return true;
}

HMENU App::buildMenu() {
    HMENU bar = CreateMenu();
    auto lengths = [](HMENU m, int base) {
        for (int n : {1, 3, 5, 7, 9, 11, 15})
            AppendMenuW(m, MF_STRING, base + n, (std::to_wstring(n) + (n == 1 ? L" point" : L" points")).c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, base + 99, L"Unlimited session (money play)");
    };
    HMENU game = CreatePopupMenu(), nm = CreatePopupMenu(), na = CreatePopupMenu(), lv = CreatePopupMenu(),
          rs = CreatePopupMenu();
    lengths(na, ID_NEWAI_BASE);
    lengths(nm, ID_NEW_BASE);
    AppendMenuW(game, MF_STRING, ID_NEW_MATCH, L"&New match...\tCtrl+N");
    DestroyMenu(na);
    DestroyMenu(nm);
    for (int l = 1; l <= kAiLevels; ++l) AppendMenuW(lv, MF_STRING, ID_AI_BASE + l, aiLevelDescription(AiLevel(l)));
    AppendMenuW(game, MF_POPUP, (UINT_PTR)lv, L"Computer &strength");
    AppendMenuW(rs, MF_STRING, ID_RESIGN_SINGLE, L"Single game");
    AppendMenuW(rs, MF_STRING, ID_RESIGN_GAMMON, L"Gammon");
    AppendMenuW(rs, MF_STRING, ID_RESIGN_BG, L"Backgammon");
    AppendMenuW(game, MF_POPUP, (UINT_PTR)rs, L"&Resign");
    AppendMenuW(game, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(game, MF_STRING, ID_RECORDS, L"Records vs computer...\tK");
    AppendMenuW(game, MF_STRING, ID_RESET_RECORDS, L"Reset records...");
    AppendMenuW(game, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(game, MF_STRING, ID_EXIT, L"E&xit");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)game, L"&Game");

    HMENU dm = CreatePopupMenu();
    AppendMenuW(dm, MF_STRING, ID_PHYSICAL, L"Use &physical dice (type rolls in)");
    AppendMenuW(dm, MF_STRING, ID_STATS, L"Dice &statistics...\tS");
    AppendMenuW(dm, MF_STRING, ID_FIBS_STATS, L"&FIBS dice statistics...");
    AppendMenuW(dm, MF_STRING, ID_DICELOG, L"Open dice &log");
    AppendMenuW(dm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(dm, MF_STRING, ID_RESET_STATS, L"&Reset statistics...");
    AppendMenuW(dm, MF_STRING, ID_RESET_FIBS_STATS, L"Reset FIBS dice statistics...");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)dm, L"&Dice");

    HMENU om = CreatePopupMenu(), ors = CreatePopupMenu();
    AppendMenuW(om, MF_STRING, ID_LOBBY, L"FIBS &lobby (connect, players, invitations)\tL");
    AppendMenuW(om, MF_STRING, ID_ON_SHOW, L"Show &online board");
    AppendMenuW(om, MF_STRING, ID_WATCH, L"&Watch a match...\tW");
    AppendMenuW(om, MF_STRING, ID_ON_LOCAL, L"Show &local game");
    AppendMenuW(om, MF_STRING, ID_FIBS_RECORD, L"My FIBS &results and opponents...\tP");
    AppendMenuW(om, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(ors, MF_STRING, ID_ON_RESIGN_N, L"Single game");
    AppendMenuW(ors, MF_STRING, ID_ON_RESIGN_G, L"Gammon");
    AppendMenuW(ors, MF_STRING, ID_ON_RESIGN_B, L"Backgammon");
    AppendMenuW(om, MF_STRING, ID_GREETING, L"&Greeting at the start of a match...");
    AppendMenuW(om, MF_POPUP, (UINT_PTR)ors, L"Offer &resignation");
    AppendMenuW(om, MF_STRING, ID_ON_LEAVE, L"Lea&ve match (FIBS saves it)");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)om, L"&Online");

    AppendMenuW(bar, MF_STRING, ID_MATCHES, L"&Matches");  // key M
    HMENU sm = CreatePopupMenu();
    AppendMenuW(sm, MF_STRING, ID_MISTAKES, L"My &mistakes and quiz...\tQ");
    AppendMenuW(sm, MF_STRING, ID_PERFORMANCE, L"My &performance...");
    AppendMenuW(sm, MF_STRING, ID_SETUP, L"&Set up a position...\tE");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)sm, L"&Study");
    AppendMenuW(bar, MF_STRING, ID_BOARDS, L"&Boards");  // key V
    AppendMenuW(bar, MF_STRING, ID_OPTIONS, L"O&ptions");  // opens the Options panel (key O)

    HMENU hm = CreatePopupMenu();
    AppendMenuW(hm, MF_STRING, ID_GUIDE, L"&Guide\tF1");
    AppendMenuW(hm, MF_STRING, ID_HELP, L"&Keys and mouse");
    AppendMenuW(hm, MF_STRING, ID_ABOUT, L"&About FIBS Master and its dice");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)hm, L"&Help");
    return bar;
}

void App::refreshMenuChecks() {
    HMENU m = GetMenu(hwnd_);
    if (!m) return;
    CheckMenuItem(m, ID_PHYSICAL, physicalDice_ ? MF_CHECKED : MF_UNCHECKED);
    for (int l = 1; l <= kAiLevels; ++l)
        CheckMenuItem(m, ID_AI_BASE + l, l == int(aiLevel_) ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, ID_CON_NOISE, conNoise_ ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, ID_HINT, showHint_ ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, ID_FULLSCREEN, fullscreen_ ? MF_CHECKED : MF_UNCHECKED);
}

// ------------------------------------------------------------------ persistence
bool saveWhole(const std::filesystem::path& file, const std::string& text) {
    auto tmp = file;
    tmp += L".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << text;
        f.flush();
        if (!f) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file, ec);
    return !ec;
}

void App::persist() {
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
    auto tmp = dataDir_ / L"autosave.tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << match_.serialize();
    }
    std::filesystem::rename(tmp, dataDir_ / L"autosave.txt", ec);
}

std::wstring fromUtf8(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
std::string toUtf8(const std::wstring& w) {
    std::string s(size_t(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}
// One line of plain text: a line break would start another FIBS command.
std::wstring cleanLine(std::wstring s, size_t longest) {
    for (wchar_t& c : s)
        if (c < 32 || c == 127) c = L' ';
    const size_t a = s.find_first_not_of(L' '), b = s.find_last_not_of(L' ');
    return a == std::wstring::npos ? L"" : s.substr(a, std::min<size_t>(b - a + 1, longest));
}

bool App::askLine(HWND owner, const wchar_t* title, const wchar_t* prompt, std::wstring& line, size_t longest) {
    struct Box {
        std::wstring text;
        const wchar_t *title, *prompt;
        size_t longest;
        static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
            if (m == WM_INITDIALOG) {
                SetWindowLongPtrW(h, GWLP_USERDATA, l);
                auto* b = reinterpret_cast<Box*>(l);
                SetWindowTextW(h, b->title);
                RECT rc{0, 0, 260, 72};
                MapDialogRect(h, &rc);
                RECT u{0, 0, 4, 8};
                MapDialogRect(h, &u);  // 4 x 8 units in pixels
                const HFONT f = HFONT(SendMessageW(h, WM_GETFONT, 0, 0));
                auto mk = [&](const wchar_t* cls, const wchar_t* t, DWORD st, DWORD ex, int id, int x, int y, int cx, int cy) {
                    RECT r{x, y, x + cx, y + cy};
                    MapDialogRect(h, &r);
                    HWND c = CreateWindowExW(ex, cls, t, WS_CHILD | WS_VISIBLE | st, r.left, r.top, r.right - r.left, r.bottom - r.top, h,
                                             HMENU(INT_PTR(id)), nullptr, nullptr);
                    SendMessageW(c, WM_SETFONT, WPARAM(f), TRUE);
                    return c;
                };
                mk(L"STATIC", b->prompt, 0, 0, 0, 8, 7, 244, 18);
                HWND e = mk(L"EDIT", b->text.c_str(), WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 10, 8, 28, 244, 14);
                SendMessageW(e, EM_SETLIMITTEXT, b->longest, 0);
                SendMessageW(e, EM_SETSEL, 0, -1);
                mk(L"BUTTON", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK, 146, 50, 50, 14);
                mk(L"BUTTON", L"Cancel", WS_TABSTOP, 0, IDCANCEL, 202, 50, 50, 14);
                SetFocus(e);
                return FALSE;
            }
            if (m == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL)) {
                if (LOWORD(w) == IDOK) {
                    wchar_t t[512] = L"";
                    GetDlgItemTextW(h, 10, t, 512);
                    reinterpret_cast<Box*>(GetWindowLongPtrW(h, GWLP_USERDATA))->text = t;
                }
                EndDialog(h, LOWORD(w));
                return TRUE;
            }
            return FALSE;
        }
    } box{line, title, prompt, longest};
    // a dialog template in memory: the header, no menu, the default class, a title and a font
#pragma pack(push, 2)
    struct {
        DLGTEMPLATE t{WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_MODALFRAME | DS_CENTER, 0, 0, 0, 0, 260, 72};
        WORD menu = 0, cls = 0;
        wchar_t title[1] = L"";
        WORD size = 9;
        wchar_t font[9] = L"Segoe UI";
    } tpl;
#pragma pack(pop)
    if (DialogBoxIndirectParamW(inst_, &tpl.t, owner, Box::proc, LPARAM(&box)) != IDOK) return false;
    line = cleanLine(box.text, longest);
    return true;
}

// The button by the match chat and the Online menu: write the greeting, and it is on.
void App::greetingPressed() {
    if (editGreeting()) greetingOn_ = !greeting_.empty();
    saveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool App::editGreeting() {
    if (!askLine(hwnd_, L"Greeting", L"When a new match starts on FIBS, this waits in the match chat's box: press Enter to send it to your opponent. Leave it empty for no greeting.", greeting_, 120)) return false;
    saveWhole(dataDir_ / L"greeting.txt", toUtf8(greeting_) + "\n");
    return true;
}

// Settings are "name=value" lines.
void App::loadSettings() {
    std::ifstream in(dataDir_ / L"settings.txt");
    std::map<std::string, int> v;
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq != std::string::npos) v[line.substr(0, eq)] = std::atoi(line.c_str() + eq + 1);
    }
    auto get = [&](const char* k, int def) { auto it = v.find(k); return it == v.end() ? def : it->second; };
    mode_ = get("mode", 1) == 1 ? Mode::VsComputer : Mode::TwoPlayer;
    aiLevel_ = AiLevel(std::clamp(get("level", int(AiLevel::Expert)), 1, kAiLevels));
    matchLevel_ = AiLevel(std::clamp(get("match_level", int(aiLevel_)), 1, kAiLevels));
    physicalDice_ = get("physical", 0) != 0;
    showHint_ = get("hint", 0) != 0;
    autoBearoff_ = get("fibs_auto_bearoff", 1) != 0;
    bearoffStyle_ = get("bearoff_style", 3) == 3 ? BearoffMode::Best : BearoffMode::Gaps;  // (1 was Regular, once a choice)
    raceBear_ = get("bearoff_from_race", 0) != 0;
    autoForced_ = get("forced_moves", 1) != 0;
    autoRoll_ = get("roll_when_no_double", 1) != 0;
    tutor_ = get("tutor", 0) != 0;
    gameWidth_ = std::clamp(get("panel_width", 0), 0, 700);
    lobbyWidth_ = std::clamp(get("lobby_width", 0), 0, 700);
    deep_ = get("analysis_plies", 2) == 3;
    chatView_ = std::clamp(get("chat_view", 0), 0, 2);
    textSize_ = std::clamp(get("fibs_text_size", 1), 0, 2);
    autoNext_ = get("fibs_auto_next_game", 0) != 0;
    autoRollBear_ = get("roll_in_bearoff", 0) != 0;
    autoReconnect_ = get("fibs_reconnect", 1) != 0;
    chatMuted_ = get("public_chat_muted", 0) != 0;
    {
        std::ifstream g(dataDir_ / L"greeting.txt", std::ios::binary);
        std::string text;
        std::getline(g, text);
        greeting_ = cleanLine(fromUtf8(text));
    }
    greetingOn_ = get("greeting", 0) != 0 && !greeting_.empty();
    boardChoice_ = get("board", 0);
    loadOwnBoards();
    if (ownBoards_.empty() && get("own_board", 0) != 0) {  // from when there was one: it moves to the list
        OwnBoard b;
        b.name = L"My board";
        b.look.name = L"";
        for (int i = 0; i < 6; ++i) {
            unsigned& c = boardColour(b.look, i);
            c = unsigned(get(("own_board_" + std::to_string(i)).c_str(), int(c))) & 0xFFFFFF;
        }
        ownBoards_.push_back(b);
        saveOwnBoards();
    }
    if (boardChoice_ == kOldOwnBoard && !ownBoards_.empty()) boardChoice_ = kOwnBoard;
    if (boardChoice_ < 0 || boardChoice_ == kOldOwnBoard || (boardChoice_ >= kBoards && !editing())) boardChoice_ = 0;
    for (int i = 0; i < 8; ++i)
        if (const int c = get(("recent_colour_" + std::to_string(i)).c_str(), -1); c >= 0) recent_.push_back(unsigned(c) & 0xFFFFFF);
    loadMarks();
    loadPeople();
    loadQuiz();
    sounds_ = std::clamp(get("sounds", 2), 0, 2);
    soundSet_ = std::clamp(get("sound_set", 0), 0, 2);
    celebrate_ = get("celebrate", 1) != 0;
    panelLeft_ = get("panel_left", 0) != 0;
    speed_ = std::clamp(get("speed", 0), 0, 2);
    setCubePlayoutTrials(get("cube_playout", 0) ? kCubePlayoutTrials : 0);
    conDetails_ = get("console_details", 1) != 0;
    fibsAtStart_ = std::clamp(get("fibs_at_start", 1), 0, 1);
    lobbyReadyOnly_ = get("lobby_ready_only", 0) != 0;
    conNoise_ = get("console_noise", 0) != 0;
    conServer_ = get("console_server", 1) != 0;
}

void App::saveSettings() {
    std::ostringstream s;
    s << "fibsmaster-settings 1\n"
      << "mode=" << int(mode_) << "\n"
      << "level=" << int(aiLevel_) << "\n"
      << "match_level=" << int(matchLevel_) << "\n"
      << "physical=" << (physicalDice_ ? 1 : 0) << "\n"
      << "hint=" << (showHint_ ? 1 : 0) << "\n"
      << "fibs_auto_bearoff=" << (autoBearoff_ ? 1 : 0) << "\n"
      << "bearoff_style=" << int(bearoffStyle_) << "\n"
      << "bearoff_from_race=" << (raceBear_ ? 1 : 0) << "\n"
      << "forced_moves=" << (autoForced_ ? 1 : 0) << "\n"
      << "roll_when_no_double=" << (autoRoll_ ? 1 : 0) << "\n"
      << "tutor=" << (tutor_ ? 1 : 0) << "\n"
      << "panel_width=" << gameWidth_ << "\n"
      << "panel_left=" << (panelLeft_ ? 1 : 0) << "\n"
      << "lobby_width=" << lobbyWidth_ << "\n"
      << "analysis_plies=" << (deep_ ? 3 : 2) << "\n"
      << "chat_view=" << chatView_ << "\n"
      << "fibs_text_size=" << textSize_ << "\n"
      << "fibs_auto_next_game=" << (autoNext_ ? 1 : 0) << "\n"
      << "roll_in_bearoff=" << (autoRollBear_ ? 1 : 0) << "\n"
      << "fibs_reconnect=" << (autoReconnect_ ? 1 : 0) << "\n"
      << "public_chat_muted=" << (chatMuted_ ? 1 : 0) << "\n"
      << "greeting=" << (greetingOn_ ? 1 : 0) << "\n"
      << "board=" << boardChoice_ << "\n"
      << "sounds=" << sounds_ << "\n"
      << "sound_set=" << soundSet_ << "\n"
      << "celebrate=" << (celebrate_ ? 1 : 0) << "\n"
      << "speed=" << speed_ << "\n"
      << "cube_playout=" << (cubePlayoutTrials() ? 1 : 0) << "\n"
      << "console_details=" << (conDetails_ ? 1 : 0) << "\n"
      << "fibs_at_start=" << fibsAtStart_ << "\n"
      << "lobby_ready_only=" << (lobbyReadyOnly_ ? 1 : 0) << "\n"
      << "console_server=" << (conServer_ ? 1 : 0) << "\n"
      << "console_noise=" << (conNoise_ ? 1 : 0) << "\n";
    for (size_t i = 0; i < recent_.size(); ++i) s << "recent_colour_" << i << "=" << recent_[i] << "\n";
    saveWhole(dataDir_ / L"settings.txt", s.str());
}

// Changing the strength mid-match: the computer plays at the new level from its next
// move, and the match counts in the records at the lowest level used, so switching to a
// weaker level to finish a match can't improve your record at a stronger one.
void App::setLevel(AiLevel l) {
    bool inMatch = mode_ == Mode::VsComputer && match_.phase() != Phase::MatchOver &&
                   (match_.gameNumber() > 1 || match_.phase() != Phase::Opening);
    aiLevel_ = l;
    live_.cancel();  // (a long think at Grandmaster ends here)
    matchLevel_ = inMatch ? AiLevel(std::min(int(matchLevel_), int(l))) : l;
    saveSettings();
    refreshMenuChecks();
    message_ = std::wstring(L"Computer strength: ") + aiLevelName(l) + L". It applies from the computer's next move.";
    if (inMatch && matchLevel_ != l)
        message_ += std::wstring(L" This match counts as ") + aiLevelName(matchLevel_) + L" in your records (the lowest level used).";
}

// Options panel: the current choice of each row, and a click on a choice.
int App::optionValue(int row) const {
    switch (row) {
        case OPT_HINT: return showHint_ ? 1 : 0;
        case OPT_DEPTH: return deep_ ? 1 : 0;
        case OPT_BEAROFF: return !autoBearoff_ ? 0 : bearoffStyle_ == BearoffMode::Best ? 1 : 2;
        case OPT_FORCED: return autoForced_ ? 1 : 0;
        case OPT_AUTOROLL: return autoRoll_ ? 1 : 0;
        case OPT_ROLLBEAR: return autoRollBear_ ? 1 : 0;
        case OPT_RACE: return raceBear_ ? 1 : 0;
        case OPT_TEXTSIZE: return textSize_;
        case OPT_NEXTGAME: return autoNext_ ? 1 : 0;
        case OPT_RECONNECT: return autoReconnect_ ? 1 : 0;
        case OPT_GREETING: return greetingOn_ ? 1 : 0;
        case OPT_SPEED: return speed_;
        case OPT_CUBE: return cubePlayoutTrials() ? 1 : 0;
        case OPT_DICE: return physicalDice_ ? 1 : 0;
        case OPT_FULLSCREEN: return fullscreen_ ? 1 : 0;
        case OPT_LOGIN: return fibsAtStart_;
        case OPT_DETAILS: return conDetails_ ? 1 : 0;
        case OPT_TUTOR: return tutor_ ? 1 : 0;
        case OPT_SOUND: return sounds_;
        case OPT_SOUNDSET: return soundSet_;
        case OPT_CELEBRATE: return celebrate_ ? 1 : 0;
        case OPT_PANEL: return panelLeft_ ? 0 : 1;
    }
    return -1;
}

bool App::optionChoice(int row, int c) {
    if (row < 0 || row >= int(optionRows().size()) || c < 0 || c >= int(optionRows()[row].choices.size())) return false;
    if (optionValue(row) == c) {
        if (row == OPT_SOUNDSET) play(Sound::Sample);  // to hear it again
        return true;
    }
    switch (row) {
        case OPT_HINT: showHint_ = c == 1; break;
        case OPT_BEAROFF:
            if (c) bearoffStyle_ = c == 1 ? BearoffMode::Best : BearoffMode::Gaps;
            setAutoBearoff(c != 0);
            break;
        case OPT_FORCED: autoForced_ = c == 1; break;
        case OPT_AUTOROLL: autoRoll_ = c == 1; break;
        case OPT_ROLLBEAR: autoRollBear_ = c == 1; break;
        case OPT_RACE: raceBear_ = c == 1; break;
        case OPT_GREETING:
            if (c == 2 || (c == 1 && greeting_.empty())) greetingOn_ = editGreeting() ? !greeting_.empty() : greetingOn_;
            else greetingOn_ = c == 1;
            break;
        case OPT_TEXTSIZE:
            textSize_ = c;
            dock_.setTextSize(c);
            dock_.setLines(conLog_);
            if (lobby_) lobby_->publicChatChanged();
            break;
        case OPT_NEXTGAME: autoNext_ = c == 1; break;
        case OPT_RECONNECT:
            autoReconnect_ = c == 1;
            if (!autoReconnect_ && reconnecting()) fibsDisconnect();
            break;
        case OPT_SPEED:
            speed_ = c;
            SetTimer(hwnd_, TIMER_AI, tickMs(), nullptr);
            break;
        case OPT_DEPTH: setDeep(c == 1); break;
        case OPT_CUBE: setCubePlayoutTrials(c ? kCubePlayoutTrials : 0); break;
        case OPT_DICE: onCommand(ID_PHYSICAL); break;
        case OPT_FULLSCREEN: toggleFullscreen(); break;
        case OPT_LOGIN: fibsAtStart_ = c; break;
        case OPT_DETAILS: conDetails_ = c == 1; break;
        case OPT_TUTOR: tutor_ = c == 1; break;
        case OPT_SOUND:
            sounds_ = c;
            play(Sound::Dice);  // how loud it is
            break;
        case OPT_SOUNDSET:
            soundSet_ = c;
            play(Sound::Sample);
            break;
        case OPT_PANEL:
            panelLeft_ = c == 0;
            layout();
            break;
        case OPT_CELEBRATE:
            celebrate_ = c == 1;
            endParty();
            break;
    }
    return true;
}

void App::openNewMatch() {
    nmMode_ = mode_;
    nmLevel_ = aiLevel_;
    nmLen_ = 2;
    for (int i = 0; i < 8; ++i)
        if (kMatchLengths[i] == lastLength_) nmLen_ = i;
    overlay_ = OvNewMatch;
}

void App::showLocalCard() {
    card_ = Card{};
    int w = match_.matchWinner();
    bool vs = mode_ == Mode::VsComputer;
    card_.title = vs ? (w == 0 ? L"You win!" : L"The computer wins") : sideName(w) + L" wins!";
    card_.won = !vs || w == 0;
    card_.score = std::to_wstring(match_.score(0)) + L" \u2013 " + std::to_wstring(match_.score(1));
    card_.under = std::to_wstring(match_.length()) + L"-point match, " + std::to_wstring(match_.gameNumber()) + L" game" + (match_.gameNumber() > 1 ? L"s" : L"");
    if (vs) {
        const LevelRecord& rec = records_.level[int(matchLevel_)];
        wchar_t buf[200];
        card_.rating = records_.rating;
        card_.change = lastRatingDelta_;
        swprintf(buf, 200, L"vs %ls:  matches %d\u2013%d,  games %d\u2013%d", aiLevelName(matchLevel_),
                 rec.matchesWon, rec.matchesLost, rec.gamesWon, rec.gamesLost);
        card_.lines.push_back(buf);
    }
    overlay_ = OvCard;
}

// Handles the suggestions switch, the invitation banner, the New match screen and the card.
bool App::extraButton(int id) {
    switch (id) {
        case BTN_AS_BEAROFF: setAutoBearoff(!autoBearoff_); break;
        case BTN_AS_ROLLBEAR:
            autoRollBear_ = !autoRollBear_;
            (onlineView() ? online_.message : message_) =
                autoRollBear_ ? L"Your bear-off will roll by itself, also when you could double." : L"Auto-roll during bear-off is off.";
            break;
        case BTN_AS_HINT:
            if (!onlineView()) showHint_ = !showHint_;
            break;
        case BTN_INV_ACCEPT:
        case BTN_INV_DECLINE:
            if (lobby_ && !lobby_->invitationNames().empty()) {
                std::string who = lobby_->invitationNames().back();
                lobby_->removeInvitation(who);
                if (id == BTN_INV_ACCEPT) fibsCommand(L"join " + std::wstring(who.begin(), who.end()), true);
            }
            return true;
        case BTN_LOBBY: onCommand(ID_LOBBY); return true;
        case BTN_CHAT_MATCH: setChatView(0); return true;
        case BTN_CHAT_PUBLIC: setChatView(1); return true;
        case BTN_CHAT_BOTH: setChatView(2); return true;
        case BTN_CHAT_GREETING: greetingPressed(); return true;
        case BTN_CHAT_TO:
            setDockPublic(!dockPublic_);
            SetFocus(dockInput_);
            return true;
        case BTN_WATCH_TO: case BTN_WATCH_TO + 1: case BTN_WATCH_TO + 2: case BTN_WATCH_TO + 3:
            watch_.to = id - BTN_WATCH_TO;
            if (dockPublic_) setDockPublic(false);
            SetFocus(dockInput_);
            return true;
        case BTN_CHAT_MUTE: setPublicMuted(!publicMuted()); return true;
        case BTN_NM_TWO: nmMode_ = Mode::TwoPlayer; return true;
        case BTN_NM_AI: nmMode_ = Mode::VsComputer; return true;
        case BTN_NM_START: {
            overlay_ = OvNone;
            if (nmMode_ == Mode::VsComputer) aiLevel_ = nmLevel_;
            newMatch(kMatchLengths[nmLen_], nmMode_, false);  // the screen already warns about abandoning
            refreshMenuChecks();
            return true;
        }
        case BTN_NM_CANCEL: overlay_ = OvNone; return true;
        case BTN_OPT_CLOSE: overlay_ = OvNone; return true;
        case BTN_OPT_BOARDS: openBoards(); return true;
        case BTN_CARD_REMATCH: overlay_ = OvNone; newMatch(lastLength_, mode_, false); return true;
        case BTN_CARD_NEW: openNewMatch(); return true;
        case BTN_WATCH_STOP: stopWatching(); return true;
        case BTN_CARD_REVIEW:
            openMatches();
            openReplay(0);
            return true;
        case BTN_CARD_CLOSE: overlay_ = OvNone; return true;
        case BTN_CARD_AGAIN:  // the same opponent and length once more: the player's own click sends the invitation
            overlay_ = OvNone;
            openLobby();
            lobby().invite(online_.opponent, false, online_.bs.unlimited() ? L"unlimited" : std::to_wstring(online_.bs.matchLength));
            return true;
        case BTN_CARD_LOBBY: overlay_ = OvNone; openLobby(); return true;
        default:
            if (id > BTN_NM_LEVEL && id <= BTN_NM_LEVEL + kAiLevels) { nmLevel_ = AiLevel(id - BTN_NM_LEVEL); return true; }
            if (id >= BTN_NM_LEN && id < BTN_NM_LEN + 8) { nmLen_ = id - BTN_NM_LEN; return true; }
            if (overlay_ == OvMatches || overlay_ == OvReplay) return matchButton(id);
            if (overlay_ == OvMistakes || overlay_ == OvQuiz) return studyButton(id);
            if (overlay_ == OvSetup) return setupButton(id);
            if (overlay_ == OvGuide) return guideButton(id);
            if (boardButton(id)) return true;
            if (id >= BTN_OPT && id < BTN_OPT_BOARDS && optionChoice((id - BTN_OPT) / 10, (id - BTN_OPT) % 10)) {
                saveSettings();
                return true;
            }
            return false;
    }
    saveSettings();
    refreshMenuChecks();
    return true;
}

// ------------------------------------------------------------------ people, computers and bots
void App::loadMarks() {
    std::ifstream f(dataDir_ / L"marks.txt");
    std::string name, what;
    while (f >> name >> what) marks_[name] = what == "bot";
}

PlayerKind App::autoKind(const std::string& name) const {
    if (auto it = who_.find(name); it != who_.end() && !it->second.client.empty() && it->second.client != "-")
        return botName(name) ? PlayerKind::Bot : clientKind(it->second.client);
    return fibsRecord_.kindOf(name);
}

PlayerKind App::kindOf(const std::string& name) const {
    if (auto it = marks_.find(name); it != marks_.end()) return it->second ? PlayerKind::Bot : PlayerKind::Person;
    return autoKind(name);
}

static const wchar_t* const kKindNames[] = {L"person", L"computer", L"bot"};  // in the order of PlayerKind
const char* App::kindTag(const std::string& name) const {
    static const char* const tags[] = {"", " (computer)", " (bot)"};
    return tags[int(kindOf(name))];
}

void App::markPlayer(const std::string& name, int mark) {
    if (mark == 0) marks_.erase(name);
    else marks_[name] = mark == 2;
    std::string s;
    for (const auto& [n, bot] : marks_) s += n + (bot ? " bot\n" : " person\n");
    saveWhole(dataDir_ / L"marks.txt", s);
    if (lobby_) lobby_->playersChanged(&who_, own_.name.empty() ? user_ : own_.name);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::markMenu(HWND owner, const std::string& name) {
    const auto it = marks_.find(name);
    const int now = it == marks_.end() ? 0 : it->second ? 2 : 1;
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, std::wstring(name.begin(), name.end()).c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (const auto sm = saved_.find(name); loggedIn_ && sm != saved_.end()) {  // FIBS has an unfinished match of ours with them
        const Unfinished& s = sm->second;
        const auto w = who_.find(name);
        const bool here = w != who_.end(), busy = here && w->second.opponent != "-" && !w->second.opponent.empty();
        const std::wstring score = L" (you " + std::to_wstring(s.ours) + L", they " + std::to_wstring(s.theirs) + L")";
        AppendMenuW(m, MF_STRING | (here && !busy && !online_.inMatch ? 0 : MF_GRAYED), 8,
                    ((s.length ? L"Resume match to " + std::to_wstring(s.length) : std::wstring(L"Resume unlimited match")) + score +
                     (!here ? L": not logged in" : online_.inMatch ? L"" : busy ? L": playing now" : L"")).c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(m, MF_STRING | (now == 0 ? MF_CHECKED : 0), 1, (std::wstring(L"Automatic (") + kKindNames[int(autoKind(name))] + L")").c_str());
    AppendMenuW(m, MF_STRING | (now == 1 ? MF_CHECKED : 0), 2, L"Mark as a person");
    AppendMenuW(m, MF_STRING | (now == 2 ? MF_CHECKED : 0), 3, L"Mark as a bot");
    if (auto w = who_.find(name); loggedIn_ && w != who_.end() && w->second.opponent != "-" && !w->second.opponent.empty()) {
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (online_.inMatch ? MF_GRAYED : 0), 4, L"Watch this match");
    }
    const Person p = person(name);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (p.standing == 1 ? MF_CHECKED : 0), 5, L"Friend");
    AppendMenuW(m, MF_STRING | (p.standing == 2 ? MF_CHECKED : 0), 6, L"Blocked (hide their chat and invitations)");
    AppendMenuW(m, MF_STRING, 7, p.note.empty() ? L"Add a private note..." : L"Edit the note...");
    if (!p.note.empty()) {
        std::wstring n;
        for (wchar_t c : p.note.substr(0, 70)) n += c == L'&' ? std::wstring(L"&&") : std::wstring(1, c);
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, (L"\u270E " + n + (p.note.size() > 70 ? L"..." : L"")).c_str());
    }
    POINT pt;
    GetCursorPos(&pt);
    const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, owner, nullptr);
    DestroyMenu(m);
    if (cmd == 4) watchPlayer(name);
    else if (cmd == 5 || cmd == 6) setPerson(name, Person{p.standing == cmd - 4 ? 0 : cmd - 4, p.note});
    else if (cmd == 7) editNote(owner, name);
    else if (cmd == 8) {
        openLobby();  // it shows how the invitation goes
        lobby_->invite(name, true);
    }
    else if (cmd) markPlayer(name, cmd - 1);
}

void App::saveFibsRecord() {
    std::error_code ec;
    std::filesystem::create_directories(accountDir(), ec);
    auto tmp = accountDir() / L"fibs_record.tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << fibsRecord_.serialize();
    }
    std::filesystem::rename(tmp, accountDir() / L"fibs_record.txt", ec);
}

// ------------------------------------------------------------------ FIBS accounts
std::filesystem::path App::accountDir() const {
    if (account_.empty()) return dataDir_;
    return dataDir_ / L"accounts" / std::wstring(account_.begin(), account_.end());
}

// This account's FIBS results.
void App::loadAccountData() {
    loadHistory();
    std::ifstream f(accountDir() / L"fibs_record.txt");
    std::stringstream ss;
    ss << f.rdbuf();
    fibsRecord_ = bg::FibsRecord{};
    fibsRecord_.deserialize(ss.str());
}

// Logged in as `name`: from now on its results and history are the ones shown and kept.
// A new account starts empty.
void App::switchAccount(const std::string& name) {
    if (name.empty() || name == account_) return;
    if (!account_.empty()) saveFibsRecord();
    account_ = name;
    saveWhole(dataDir_ / L"account.txt", account_ + "\n");
    loadAccountData();
    matchesStale_ = true;
    oppScroll_ = 0;
    conn_.note("account " + name + ": results for " + std::to_string(fibsRecord_.byName.size()) + " opponents");
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::saveRecords() {
    std::error_code ec;
    auto tmp = dataDir_ / L"records.tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << records_.serialize();
    }
    std::filesystem::rename(tmp, dataDir_ / L"records.txt", ec);
}

// A local game against the computer just ended: add it to the records for the current
// strength, and update the local rating when the match is over (unlimited sessions:
// after every game, rated as a 1-point match).
void App::recordLocalResult() {
    Phase ph = match_.phase();
    if (ph == Phase::MatchOver) saveLocalMatch();
    if (ph == Phase::GameOver || ph == Phase::MatchOver) {
        const GameResult& g = match_.lastResult();
        const bool you = mode_ == Mode::VsComputer && g.winner == 0;
        celebrate(mode_ == Mode::TwoPlayer || you, ph == Phase::MatchOver,
                  (you ? std::wstring(L"You win ") : (mode_ == Mode::VsComputer ? std::wstring(L"The computer") : sideName(g.winner)) + L" wins ") +
                      std::to_wstring(g.points) + (g.points == 1 ? L" point" : L" points"));
    }
    if (mode_ != Mode::VsComputer) {
        if (ph == Phase::MatchOver) showLocalCard();
        return;
    }
    if (ph != Phase::GameOver && ph != Phase::MatchOver) return;
    const GameResult& r = match_.lastResult();
    double before = records_.rating;
    records_.recordGame(matchLevel_, r, 0);
    if (match_.length() == 0) records_.recordMatch(matchLevel_, 1, r.winner == 0, false);
    else if (ph == Phase::MatchOver) records_.recordMatch(matchLevel_, match_.length(), match_.matchWinner() == 0);
    lastRatingDelta_ = records_.rating - before;
    if (ph == Phase::MatchOver) showLocalCard();
    if (records_.rating != before) {
        wchar_t buf[120];
        swprintf(buf, 120, L" Local rating %.1f (%+.1f).", records_.rating, records_.rating - before);
        message_ += buf;
    }
    saveRecords();
}

void App::logDice(const wchar_t* who, int a, int b, bool physical, bool opening) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::ofstream f(dataDir_ / L"dice_log.txt", std::ios::app);
    char line[200];
    std::snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d  game %d  %-8ls  %d-%d  %s%s%s\n", t.wYear,
                  t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, match_.gameNumber(), who, a, b,
                  physical ? "physical" : "system-rng", mode_ == Mode::VsComputer ? "  (vs computer)" : "",
                  opening ? "  (opening: White-Black)" : "");
    f << line;
}

// ------------------------------------------------------------------ helpers
bool App::aiTurnNow() const {
    if (mode_ != Mode::VsComputer) return false;
    Phase ph = match_.phase();
    if (ph == Phase::DoubleOffered) return 1 - match_.turn() == aiSide_;
    return (ph == Phase::PreRoll || ph == Phase::Moving) && match_.turn() == aiSide_;
}

TurnState* App::humanTurn() {
    if (overlay_ == OvQuiz) return quiz_.q == Question::Play && !quiz_.answered && !quiz_.over ? &quiz_.ts : nullptr;
    if (onlineView()) return online_.moving ? &online_.ts : nullptr;
    if (match_.phase() != Phase::Moving || aiTurnNow()) return nullptr;
    return &match_.turnStateMut();
}

// ------------------------------------------------------------------ actions
void App::newMatch(int length, Mode mode, bool confirm) {
    bool inProgress = match_.phase() != Phase::MatchOver && (match_.gameNumber() > 1 || match_.phase() != Phase::Opening);
    if (confirm && inProgress &&
        MessageBoxW(hwnd_, L"Abandon the current match and start a new one?", L"New match",
                    MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (match_.length() == 0) saveLocalMatch();  // an unlimited session ends when another match starts
    match_ = Match(length);
    mode_ = mode;
    lastLength_ = length;
    matchLevel_ = aiLevel_;
    selected_ = -1;
    awaitingManual_ = false;
    aiPlanned_ = false;
    aiMoves_.clear();
    onlineView_ = false;
    message_ = (length ? std::to_wstring(length) + L"-point match" : std::wstring(L"Unlimited session")) +
               (mode == Mode::VsComputer ? L" against the computer (you are White)" : L", 2 players") +
               L". Press Roll (R) for the opening roll.";
    persist();
    saveSettings();
}

void App::rollPressed() {
    Phase ph = match_.phase();
    if (ph != Phase::Opening && ph != Phase::PreRoll) return;
    if (ph == Phase::PreRoll && match_.canDouble() && tutorStops(RecStep::Play)) return;
    if (physicalDice_) {
        awaitingManual_ = true;
        manual_.clear();
        message_ = ph == Phase::Opening ? std::wstring(L"Physical dice: type ") + sideName(0) + L"'s die, then " +
                                              sideName(1) + L"'s die (1-6). Esc cancels."
                                        : std::wstring(L"Physical dice: type ") + sideName(match_.turn()) +
                                              L" two dice (1-6). Esc cancels.";
        return;
    }
    try {
        if (ph == Phase::Opening) {
            // Each side gets one die from the same RNG; ties are rerolled.
            int ties = 0;
            for (;;) {
                int w = dice_.rollDie(), b = dice_.rollDie();
                stats_.recordOpeningDie(0, w);
                stats_.recordOpeningDie(1, b);
                logDice(L"both", w, b, false, true);
                if (match_.openingRoll(w, b)) break;
                ++ties;
            }
            stats_.save(dataDir_ / L"dice_stats.txt");
            message_ = L"Opening roll: " + sideName(0) + L" " + std::to_wstring(match_.openingDie(0)) + L", " +
                       sideName(1) + L" " + std::to_wstring(match_.openingDie(1)) +
                       (ties ? L" (after " + std::to_wstring(ties) + (ties == 1 ? L" tie)" : L" ties)") : L"") + L". " +
                       sideName(match_.turn()) + (mode_ == Mode::VsComputer && match_.turn() == 0 ? L" play" : L" plays") +
                       L" first.";
            howTo_ = true;
            afterTurnStart();
        } else {
            Roll r = dice_.roll();
            stats_.recordRoll(match_.turn(), r);
            stats_.save(dataDir_ / L"dice_stats.txt");
            applyRoll(r, false);
        }
    } catch (const DiceFailure& e) {
        MessageBoxA(hwnd_, e.what(), "Dice error - no roll made", MB_ICONERROR);
    }
    persist();
}

void App::applyRoll(Roll r, bool physical) {
    logDice(sideName(match_.turn()).c_str(), r.d1, r.d2, physical, false);
    match_.roll(r);
    message_ = sideName(match_.turn()) + L" rolled " + std::to_wstring(r.d1) + L"-" + std::to_wstring(r.d2) + L".";
    afterTurnStart();
}

void App::applyOpening(int w, int b, bool physical) {
    logDice(L"both", w, b, physical, true);
    if (!match_.openingRoll(w, b)) {
        message_ = L"Tie (" + std::to_wstring(w) + L"-" + std::to_wstring(b) + L"). Type both dice again.";
        manual_.clear();
        awaitingManual_ = true;
        return;
    }
    message_ = L"Opening roll: " + sideName(0) + L" " + std::to_wstring(w) + L", " + sideName(1) + L" " +
               std::to_wstring(b) + L". " + sideName(match_.turn()) + L" first.";
    howTo_ = true;
    afterTurnStart();
}

void App::afterTurnStart() {
    selected_ = -1;
    aiPlanned_ = false;
    aiMoves_.clear();
    localActive_ = localTried_ = false;
    diceAt_ = GetTickCount64();
    if (aiTurnNow()) return;
    const TurnState& ts = match_.turnState();
    rolled_ = message_;
    if (ts.noMoves()) {
        message_ += L" No legal moves - press Done (Enter).";
        return;
    }
    if (ts.board().bar(ts.side()) > 0) selected_ = kBar;
    if (howTo_) message_ += L" Click a checker, then its destination. Right-click moves by the higher die.";
    firstRoll_ = howTo_;
    howTo_ = false;
}

void App::donePressed() {
    if (onlineView()) { onlineDone(); return; }
    if (match_.phase() != Phase::Moving) return;
    if (!match_.turnState().complete()) {
        message_ = L"You still have dice to play.";
        return;
    }
    if (tutorStops(RecStep::Play)) return;
    match_.commitTurn();
    selected_ = -1;
    if (match_.phase() == Phase::PreRoll) {
        if (!aiTurnNow())
            message_ = (mode_ == Mode::VsComputer ? std::wstring(L"Your turn: roll") : sideName(match_.turn()) + L" to roll") +
                       (match_.canDouble() ? L" or double." : L".");
    } else {
        const GameResult& r = match_.lastResult();
        static const wchar_t* kind[] = {L"", L"", L" with a gammon", L" with a backgammon"};
        message_ = sideName(r.winner) + (mode_ == Mode::VsComputer && r.winner == 0 ? L" win " : L" wins ") +
                   std::to_wstring(r.points) + L" point" + (r.points > 1 ? L"s" : L"") + kind[int(r.kind)] + L"!";
        if (match_.phase() == Phase::MatchOver) message_ += L" Match over.";
        recordLocalResult();
    }
    persist();
}

void App::undoPressed() {
    TurnState* ts = humanTurn();
    if (ts && ts->undo()) {
        selected_ = ts->board().bar(ts->side()) ? kBar : -1;
        message_ = L"Move undone.";
        if (!onlineView()) persist();
    }
}

void App::doublePressed() {
    if (match_.canDouble() && tutorStops(RecStep::Double)) return;
    if (!match_.offerDouble()) {
        message_ = match_.crawfordGame() ? L"No doubling in the Crawford game." : L"Doubling isn't allowed now.";
        return;
    }
    message_ = sideName(match_.turn()) + (mode_ == Mode::VsComputer && match_.turn() == 0 ? L" double" : L" doubles") +
               L" to " + std::to_wstring(match_.cube() * 2) + L". ";
    if (mode_ == Mode::VsComputer && match_.turn() == aiSide_) message_ += L"Take (T) or Drop (P)?";
    else if (mode_ == Mode::TwoPlayer) message_ += sideName(1 - match_.turn()) + L": Take (T) or Drop (P)?";
    persist();
}

void App::takePressed(bool take) {
    if (match_.phase() != Phase::DoubleOffered) return;
    if (tutorStops(take ? RecStep::Take : RecStep::Drop)) return;
    int taker = 1 - match_.turn();
    std::wstring who = sideName(taker);
    bool you = mode_ == Mode::VsComputer && taker == 0;
    if (take) {
        match_.take();
        message_ = who + (you ? L" take" : L" takes") + L". Cube is " + std::to_wstring(match_.cube()) + L".";
    } else {
        match_.drop();
        message_ = who + (you ? L" drop" : L" drops") + L". " + sideName(match_.lastResult().winner) + L" +" +
                   std::to_wstring(match_.lastResult().points) + L".";
        if (match_.phase() == Phase::MatchOver) message_ += L" Match over.";
        recordLocalResult();
    }
    persist();
}

void App::nextPressed() {
    if (match_.phase() == Phase::GameOver) {
        match_.nextGame();
        endParty();
        message_ = L"Game " + std::to_wstring(match_.gameNumber()) +
                   (match_.crawfordGame() ? L" (Crawford game: no doubling)" : L"") + L". Press Roll (R).";
        persist();
    } else if (match_.phase() == Phase::MatchOver) {
        newMatch(lastLength_, mode_, false);
    }
}

void App::resign(WinKind kind) {
    Phase ph = match_.phase();
    if (ph == Phase::Opening || ph == Phase::GameOver || ph == Phase::MatchOver) return;
    int side = mode_ == Mode::VsComputer ? 0 : (ph == Phase::DoubleOffered ? 1 - match_.turn() : match_.turn());
    int pts = int(kind) * match_.cube();
    std::wstring q = sideName(side) + L" resign" + (mode_ == Mode::VsComputer ? L"" : L"s") + L", giving " +
                     sideName(1 - side) + L" " + std::to_wstring(pts) + L" point(s). Continue?";
    if (MessageBoxW(hwnd_, q.c_str(), L"Resign", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    match_.resign(side, kind);
    selected_ = -1;
    aiPlanned_ = false;
    message_ = sideName(side) + L" resigned.";
    if (match_.phase() == Phase::MatchOver) message_ += L" Match over.";
    recordLocalResult();
    persist();
}

// Offline: rolls when there is nothing to decide, and plays a roll that allows only one play.
// Undo or a move by the player ends it for that turn.
// Options and the box beside the board. It takes effect at once, also in the turn being played.
void App::setAutoBearoff(bool on) {
    autoBearoff_ = on;
    if (!on) return;
    localTried_ = false;
    online_.bearKey.clear();
}

// Local games: Smooth is a fixed rule, GNU plays what the suggestions show.
BearoffMode App::bearoffStyle() const { return bearoffStyle_; }

// The fixed rule leaves a race to the player while a gammon that counts could still be lost.
bool App::autoBears(const Board& b, int side, BearoffMode style, bool gammonsCount) const {
    if (!autoBearoff_) return false;
    if (isPureBearoff(b, side)) return true;
    if (!raceBear_ || !isRace(b, side)) return false;
    return style == BearoffMode::Best || !gammonsCount || !gammonRisk(b, side);
}
bool App::autoBearsLocal(const Board& b, int side) const {
    return autoBears(b, side, bearoffStyle(), match_.length() == 0 || match_.length() - match_.score(1 - side) > match_.cube());
}
bool App::autoBearsFibs() const {  // always by the fixed rule
    const auto& bs = online_.bs;
    return autoBears(online_.board, 0, BearoffMode::Gaps, bs.unlimited() || bs.matchLength - bs.score[1] > bs.cube);
}

Play App::bearoffPlay(const Board& b, int side, Roll r) {
    const BearoffMode m = bearoffStyle();
    if (m != BearoffMode::Best) return chooseBearoff(b, side, r, m);
    syncEngineMatch();
    return recommendPlay(b, side, r);  // the very call the suggestions make
}

void App::localAutoStep() {
    if (onlineView() || awaitingManual_ || overlay_ || aiTurnNow()) return;
    autoActing_ = true;
    localAuto();
    autoActing_ = false;
}

void App::localAuto() {
    const Phase ph = match_.phase();
    if (ph != Phase::GameOver || !autoNext_) localNextAt_ = 0;
    else if (!localNextAt_) localNextAt_ = GetTickCount64() + kNextGameMs;
    else if (GetTickCount64() >= localNextAt_) {
        localNextAt_ = 0;
        nextPressed();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!physicalDice_ && ph == Phase::PreRoll && autoRollBear_ && autoBearsLocal(match_.board(), match_.turn())) {
        rollPressed();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (autoRoll_ && !physicalDice_ &&
        ((ph == Phase::PreRoll && !match_.canDouble()) || (ph == Phase::Opening && match_.gameNumber() > 1))) {
        rollPressed();  // (the first roll of a match stays the player's: it starts the match)
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (ph != Phase::Moving) return;
    TurnState& ts = match_.turnStateMut();
    if (!localActive_) {
        if (localTried_) return;
        localTried_ = true;
        if (!ts.played().empty()) return;
        Play p;
        localBear_ = false;
        if (autoForced_ && ts.noMoves()) localMoves_.clear();
        else if (autoForced_ && forcedPlay(ts.startBoard(), ts.side(), ts.roll(), p)) localMoves_ = p.moves;
        else if (autoBearsLocal(ts.startBoard(), ts.side())) {
            localMoves_ = bearoffPlay(ts.startBoard(), ts.side(), ts.roll()).moves;
            localBear_ = true;
        } else return;
        message_ += localBear_ ? std::wstring(L" Auto bear-off (") + bearoffModeName(bearoffStyle()) + L")." : std::wstring(ts.noMoves() ? L" No move: passing." : L" Forced move.");
        localActive_ = true;
        localIdx_ = 0;
        selected_ = -1;
    } else if (!(localBear_ ? autoBearoff_ : autoForced_) || ts.played().size() != localIdx_) {
        localActive_ = false;  // the player took over
    } else if (localIdx_ < localMoves_.size()) {
        if (!ts.playMove(localMoves_[localIdx_++])) {
            localActive_ = false;
            ts.reset();
        }
    } else {
        localActive_ = false;
        donePressed();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ computer opponent
void App::aiStep() {
    if (mode_ != Mode::VsComputer || onlineView() || awaitingManual_ || overlay_ || !aiTurnNow() || engineRests()) return;
    syncEngineMatch();
    Phase ph = match_.phase();
    const bool deep = aiLevel_ == AiLevel::Grandmaster && gnubg::ready();
    const AiLevel level = deep ? AiLevel::WorldClass : aiLevel_;  // (what is used when there is nothing to think about)
    std::string answer;
    auto cube = [&](bool take) {  // its task: the score as it is judged for the cube
        cubeContext(match_);
        const std::string t = take ? task::take(match_.board(), match_.turn(), 3) : task::cube(match_.board(), match_.turn(), 3);
        useMatchForEngine(match_);
        return t;
    };
    if (ph == Phase::DoubleOffered) {
        if (deep && !aiDeep(cube(true), answer)) return;
        bool yes = false;
        takePressed(task::readTake(answer, yes) ? yes : aiShouldTake(match_, level));
    } else if (ph == Phase::PreRoll) {
        if (deep && match_.canDouble() && !aiDeep(cube(false), answer)) return;
        bool yes = false, tooGood = false;
        if (task::readCube(answer, yes, tooGood) ? yes : aiShouldDouble(match_, level)) doublePressed();
        else rollPressed();  // same dice code path as the human
    } else if (ph == Phase::Moving) {
        TurnState& ts = match_.turnStateMut();
        if (!aiPlanned_) {
            ts.reset();
            if (deep && !isPureBearoff(ts.startBoard(), aiSide_) && uniqueResults(ts.startBoard(), aiSide_, ts.roll()).size() > 1 &&
                !aiDeep(task::play(ts.startBoard(), aiSide_, ts.roll(), 3), answer)) {
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            if (!task::readPlay(answer, aiMoves_)) aiMoves_ = choosePlay(ts.startBoard(), aiSide_, ts.roll(), level).moves;
            aiIdx_ = 0;
            aiPlanned_ = true;
            if (aiMoves_.empty()) message_ += L" Computer can't move.";
            return;
        }
        if (aiIdx_ < aiMoves_.size()) {
            ts.playMove(aiMoves_[aiIdx_++]);
            return;
        }
        aiPlanned_ = false;
        aiMoves_.clear();
        donePressed();
        if (match_.phase() == Phase::PreRoll)
            message_ = std::wstring(L"Your turn: roll") + (match_.canDouble() ? L" or double." : L".");
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::onTimer(UINT_PTR id) {
    if (id == TIMER_ANIM) {
        if (!animating() || float(GetTickCount64() - animStart_) >= animEnd_ + 20) {
            flights_.clear();
            if (!celebrating()) {
                endParty();
                KillTimer(hwnd_, TIMER_ANIM);
            }
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == TIMER_ROLL) {
        KillTimer(hwnd_, TIMER_ROLL);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == TIMER_QUICK) { quickStep(); return; }
    if (id == TIMER_REVIEW) { reviewStepNow(); return; }
    if (id != TIMER_AI) return;
    connectionWatch();
    reconnectTick();
    // a connection can last for days: a new log every day and every 20 MB, between matches (the
    // older ones go to the compressed archive, see openSessionLog)
    if (loggedIn_ && conn_.active() && !online_.inMatch) {
        static const ULONGLONG day = [] {
            char* v = nullptr;
            size_t n = 0;
            ULONGLONG ms = 86400000;
            if (_dupenv_s(&v, &n, "FIBSMASTER_TEST_LOG_SEC") == 0 && v) {
                ms = ULONGLONG(std::max(1, std::atoi(v))) * 1000;
                free(v);
            }
            return ms;
        }();
        if (logOpenedAt_ && (GetTickCount64() - logOpenedAt_ > day || conn_.logBytes() > 20000000)) {
            conn_.note("the log goes on in a new file");
            openSessionLog();
            conn_.note("the log goes on: account " + account_ + ", still connected");
        }
    }
    // during a FIBS match keep the PC from sleeping (a sleeping PC loses the game on FIBS);
    // without ES_CONTINUOUS this only resets the idle timer, so sleep comes back afterwards
    // On battery Windows goes to standby once the screen is off, whatever a program asks, and cuts the
    // network after 5 minutes: keep the screen on then.
    if (online_.inMatch && conn_.active()) {
        static ULONGLONG lastAwake = 0;
        ULONGLONG t = GetTickCount64();
        if (t - lastAwake > 30000) {
            lastAwake = t;
            SYSTEM_POWER_STATUS ps{};
            bool battery = GetSystemPowerStatus(&ps) && ps.ACLineStatus == 0;
            SetThreadExecutionState(battery ? ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED : ES_SYSTEM_REQUIRED);
            static bool said = false;
            if (battery && !said) say(L"The PC is on battery: plug it in, or it may sleep in the middle of a match.", ConKind::Notice);
            said = battery;
        }
    }
    reviewSome();
    deepStep();
    if (animating()) return;  // let the checkers land first
    aiStep();
    localAutoStep();
    if (onlineView()) onlineStep();
    turnSound();
}

void App::toggleFullscreen() {
    DWORD style = GetWindowLongW(hwnd_, GWL_STYLE);
    if (!fullscreen_) {
        MONITORINFO mi{sizeof mi};
        if (!GetWindowPlacement(hwnd_, &prevPlacement_) ||
            !GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTOPRIMARY), &mi))
            return;
        SetWindowLongW(hwnd_, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        fullscreen_ = true;
    } else {
        SetWindowLongW(hwnd_, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd_, &prevPlacement_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        fullscreen_ = false;
    }
    refreshMenuChecks();
}

// ------------------------------------------------------------------ moving checkers
void App::clickTarget(int mp, bool right) {
    TurnState* tsp = humanTurn();
    if (!tsp) return;
    TurnState& ts = *tsp;
    if (ts.complete()) {
        message_ = ts.noMoves() ? L"No legal moves - press Done (Enter)." : L"All dice played. Press Done (Enter) or Undo (U).";
        return;
    }
    if (right) {
        if (mp == kOff) return;
        auto paths = ts.pathsFrom(mp);
        const TurnState::Path* best = nullptr;
        for (auto& p : paths)
            if (p.moves.size() == 1 && (!best || p.moves[0].die > best->moves[0].die)) best = &p;
        if (!best) { message_ = L"That checker can't move."; return; }
        ts.playPath(mp, best->to);
    } else if (selected_ < 0 || mp == selected_) {
        if (mp == selected_) { selected_ = -1; return; }
        if (mp != kOff && !ts.pathsFrom(mp).empty()) selected_ = mp;
        else message_ = L"No legal move for a checker there.";
        return;
    } else if (!ts.playPath(selected_, mp)) {
        if (mp != kOff && !ts.pathsFrom(mp).empty()) selected_ = mp;
        else message_ = L"Not a legal destination.";
        return;
    }
    selected_ = -1;
    if (ts.complete()) playedAt_ = right ? GetTickCount64() : 0;
    if (!ts.complete() && ts.board().bar(ts.side()) > 0) selected_ = kBar;
    if (!onlineView()) {  // the roll stays there to read; a complaint about the last click goes
        message_ = ts.complete() && firstRoll_ ? std::wstring(L"All dice played. Press Done (Enter) or Undo (U).") : rolled_;
        persist();
    }
}

// ------------------------------------------------------------------ input
void App::onLButton(int px, int py) {
    float x = px / dpiScale_, y = py / dpiScale_;
    lastInput_ = GetTickCount64();
    endParty();
    if (onPanelEdge(px, py)) {
        edge_ = true;
        SetCapture(hwnd_);
        return;
    }
    if (overlay_ == OvSetup) {
        rebuildButtons();
        setupPress(x, y);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvPicker) {
        if (pickerPress(x, y)) return;
    }
    if (overlay_ == OvFibsRecord) {
        if (resultsPage_ == 1)
            for (const auto& [r, name] : oppName_)
                if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
                    markMenu(hwnd_, std::string(name));
                    return;
                }
        if (resultsPage_ == 1)
            for (int c = 0; c < kOppCols; ++c)
                if (x >= oppHead_[c].left && x < oppHead_[c].right && y >= oppHead_[c].top && y < oppHead_[c].bottom) {
                    if (oppSort_ == c) oppSortDesc_ = !oppSortDesc_;
                    else { oppSort_ = c; oppSortDesc_ = c != 0; }  // names A to Z, numbers highest first
                    oppScroll_ = 0;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    return;
                }
        for (int i = 0; i < 6; ++i)
            if (x >= resultsTab_[i].left && x < resultsTab_[i].right && y >= resultsTab_[i].top && y < resultsTab_[i].bottom) {
                if (i == 4) {
                    assistedPage_ = !assistedPage_;
                    oppScroll_ = 0;
                } else if (i == 3) {
                    if (resultsPage_ == 0) progressPerHour_ = !progressPerHour_;
                    else continue;
                } else if (i == 2) {
                    if (resultsPage_ == 0) progressGames_ = !progressGames_;
                    else if (resultsPage_ == 2) performanceLocal_ = !performanceLocal_;
                    else continue;
                } else if (i == 5) {
                    resultsPage_ = 2;
                } else {
                    resultsPage_ = i;
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
    }
    if (overlay_ == OvStats || overlay_ == OvRecords || overlay_ == OvFibsRecord) { overlay_ = 0; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (!overlay_ && x >= subtitleRect_.left && x < subtitleRect_.right && y >= subtitleRect_.top && y < subtitleRect_.bottom) {
        // click on "Strength: X" picks the computer's strength
        HMENU m = CreatePopupMenu();
        for (int l = 1; l <= kAiLevels; ++l)
            AppendMenuW(m, MF_STRING | (l == int(aiLevel_) ? MF_CHECKED : 0), ID_AI_BASE + l, aiLevelDescription(AiLevel(l)));
        POINT pt{px, py};
        ClientToScreen(hwnd_, &pt);
        int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
        DestroyMenu(m);
        if (cmd) onCommand(cmd);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (boardPage() || overlay_ == OvMatches || overlay_ == OvMistakes || overlay_ == OvGuide) rebuildButtons();
    if (!overlay_ && onlineView() && x >= oppNameRect_.left && x < oppNameRect_.right && y >= oppNameRect_.top && y < oppNameRect_.bottom) {
        markMenu(hwnd_, std::string(online_.bs.opponent));
        return;
    }
    Hit h = hitTest(x, y);
    if (overlay_ && overlay_ != OvQuiz && h.kind != Hit::Button) return;  // New match screen / card: only their buttons
    if (h.kind == Hit::Button) {
        for (auto& b : buttons_)
            if (b.id == h.button && !b.enabled) return;
        if (h.button >= kFirstExtraButton) extraButton(h.button);
        else if (h.button >= BTN_ON_ROLL) onlineButton(h.button);
        else switch (h.button) {
            case BTN_ROLL: rollPressed(); break;
            case BTN_DOUBLE: doublePressed(); break;
            case BTN_TAKE: takePressed(true); break;
            case BTN_DROP: takePressed(false); break;
            case BTN_UNDO: undoPressed(); break;
            case BTN_DONE: donePressed(); break;
            case BTN_NEXT: case BTN_NEWMATCH: nextPressed(); break;
            case BTN_CANCEL: awaitingManual_ = false; message_ = L"Roll cancelled."; break;
        }
    } else if (humanTurn() && (!awaitingManual_ || overlay_)) {
        const TurnState& ts = *humanTurn();
        const int mp = hitPoint(h, ts.side());
        if (mp > 0 && !ts.complete() && !ts.pathsFrom(mp).empty()) {  // a checker that can move: a drag or a click, the release tells
            drag_ = Drag{mp, false, D2D1::Point2F(x, y), D2D1::Point2F(x, y)};
            SetCapture(hwnd_);
        } else if (mp >= 0) clickTarget(mp, false);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int App::hitPoint(const Hit& h, int side) const {
    return h.kind == Hit::Point ? toDisplay(side, h.p0) : h.kind == Hit::Bar ? kBar : h.kind == Hit::Tray ? kOff : -1;
}

void App::dropChecker(const Drag& d, bool released) {
    if (d.side >= 0) { setupDrop(d, released); return; }
    TurnState* ts = humanTurn();
    const auto rest = [&] { selected_ = ts && ts->board().bar(ts->side()) ? kBar : -1; };
    if (!released || !ts || (overlay_ && overlay_ != OvQuiz)) { if (d.moved) rest(); return; }
    if (!d.moved) { clickTarget(d.from, false); return; }
    const int to = hitPoint(hitTest(d.at.x, d.at.y), ts->side());
    if (to < 0 || to == d.from) { rest(); return; }  // put back
    selected_ = d.from;
    const size_t before = ts->played().size();
    if (!ts->pathsFrom(to).empty() || to == kBar) {  // (a click there would pick up that checker instead)
        bool legal = false;
        for (const auto& p : ts->pathsFrom(d.from)) legal |= p.to == to;
        if (!legal) { message_ = L"Not a legal destination."; rest(); return; }
    }
    clickTarget(to, false);
    ts = humanTurn();
    if (!ts || ts->played().size() == before) { rest(); return; }
    haveShown_ = false;  // it is where it was dropped: nothing slides
    play(Sound::Checker);
}

static const wchar_t kAboutText[] =
                        kAppTitle L"\nCopyright \u00A9 2026 FIBSMaster. Free software under the GNU General Public License v3, "
                        L"without any warranty; see LICENSE.txt and THIRD-PARTY.txt beside the program. The computer opponent and the "
                        L"suggestions use GNU Backgammon's evaluator and neural net.\n\n"
                        L"Local games: dice come only from the Windows system random number generator (BCryptGenRandom), "
                        L"which is cryptographically secure and seeded by the operating system.\n\n"
                        L"Each die: draw a random byte; 252-255 are discarded and redrawn; otherwise face = 1 + byte mod 6. "
                        L"Every face is backed by exactly 42 byte values, so no face is favored.\n\n"
                        L"The dice code cannot see the board, the score or whose turn it is, and nothing is rolled ahead "
                        L"of time. You and the computer get dice from the same code; the computer only chooses its move "
                        L"after the roll and decides on doubling before it, and has no randomness of its own.\n\n"
                        L"Online games: the FIBS server rolls the dice; this program cannot influence them.\n\n"
                        L"Every local roll is written to the dice log, and Dice > Dice statistics tests the results.";
static HBITMAP g_wordmark = nullptr;

static LRESULT CALLBACK aboutProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_PAINT && g_wordmark) {  // Windows would paint the strip under the button where it was before the box grew
        PAINTSTRUCT ps;
        const HDC dc = BeginPaint(h, &ps);
        RECT rc{}, b{};
        GetClientRect(h, &rc);
        if (const HWND ok = FindWindowExW(h, nullptr, L"Button", nullptr)) {
            GetWindowRect(ok, &b);
            MapWindowPoints(nullptr, h, reinterpret_cast<POINT*>(&b), 2);
        }
        FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
        rc.top = b.top - (rc.bottom - b.bottom);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_3DFACE));
        const UINT dpi = GetDpiForWindow(h);  // the dedication, small, at the very bottom beside the button
        const HFONT font = CreateFontW(-MulDiv(12, dpi, 96), 0, 0, 0, FW_NORMAL, TRUE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Georgia");
        const HGDIOBJ old = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        rc.left = MulDiv(12, dpi, 96);
        DrawTextW(dc, L"Dedicated to inim", -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_NCDESTROY) RemoveWindowSubclass(h, aboutProc, id);
    return DefSubclassProc(h, m, wp, lp);
}

static LRESULT CALLBACK aboutHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_ACTIVATE) {  // the box is there, with its text
        wchar_t cls[16] = L"";
        GetClassNameW(HWND(wp), cls, 16);
        if (std::wstring(cls) == L"#32770" && GetDlgItem(HWND(wp), 0xFFFF)) {
            SetWindowSubclass(HWND(wp), aboutProc, 1, 0);
            if (!g_wordmark) g_wordmark = addWordmark(HWND(wp));
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

void App::showAbout() {
    const HHOOK hook = SetWindowsHookExW(WH_CBT, aboutHook, nullptr, GetCurrentThreadId());
    MessageBoxW(hwnd_, kAboutText, L"About", MB_OK);
    if (hook) UnhookWindowsHookEx(hook);
    if (g_wordmark) DeleteObject(g_wordmark);
    g_wordmark = nullptr;
}

void App::onRButton(int px, int py) {
    if (drag_.from >= 0) return;
    lastInput_ = GetTickCount64();
    endParty();
    const float x = px / dpiScale_, y = py / dpiScale_;
    if (overlay_ == OvSetup) {
        setupRemove(x, y);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ != OvQuiz && (awaitingManual_ || overlay_)) return;
    if (!overlay_) rebuildButtons();  // (the move may have been finished since the last picture)
    Hit h = hitTest(x, y);
    // Before the roll, a right-click anywhere on the board rolls. It never doubles or answers a double. When all dice
    // are played it confirms the move. Only the second half of a double right-click that played the last checker doesn't
    // count; a checker played with the left button leaves nothing to wait for.
    const ULONGLONG now = GetTickCount64();
    if (h.kind != Hit::Button && !overlay_ && x >= board_.left && x < board_.right && y >= board_.top && y < board_.bottom)
        for (const Button& b : buttons_)
            if (b.id == BTN_DONE && b.enabled) {
                if (now - playedAt_ < 300 || (now - diceAt_ < 600 && humanTurn() && humanTurn()->noMoves())) return;
                confirmedAt_ = now;
                if (onlineView()) onlineDone();
                else donePressed();
                rebuildButtons();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            } else if (b.enabled && now - confirmedAt_ < 600 && (b.id == BTN_ROLL || b.id == BTN_ON_ROLL)) {
                return;  // (a double click: the next roll is another decision)
            } else if ((b.id == BTN_ROLL || b.id == BTN_ON_ROLL) && b.enabled) {
                if (b.id == BTN_ROLL) rollPressed();
                else onlineButton(BTN_ON_ROLL);
                rebuildButtons();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
    // the second half of a double click, or a click meant to roll that came late, moves nothing
    if (!humanTurn() || (!overlay_ && GetTickCount64() - diceAt_ < 600)) return;
    int s = humanTurn()->side();
    if (h.kind == Hit::Point) clickTarget(s == 0 ? h.p0 : 25 - h.p0, true);
    else if (h.kind == Hit::Bar) clickTarget(kBar, true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::onChar(wchar_t ch) {
    if (overlay_ == OvPicker) { pickerChar(ch); return; }
    if (!awaitingManual_ || ch < L'1' || ch > L'6') return;
    manual_.push_back(ch - L'0');
    if (manual_.size() < 2) {
        message_ = L"First die: " + std::to_wstring(manual_[0]) + L". Type the second die.";
    } else {
        awaitingManual_ = false;
        int a = manual_[0], b = manual_[1];
        manual_.clear();
        if (match_.phase() == Phase::Opening) applyOpening(a, b, true);
        else if (match_.phase() == Phase::PreRoll) applyRoll(Roll{a, b}, true);
        persist();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::onWheel(int delta) {
    if (overlay_ == OvPicker) { pickerWheel(delta); return; }
    lastInput_ = GetTickCount64();
    if (overlay_ == OvMatches || overlay_ == OvReplay || overlay_ == OvMistakes) {
        if (overlay_ == OvMatches) matchScroll_ -= delta / 40;
        else if (overlay_ == OvMistakes) mistakeScroll_ -= delta / 40;
        else matchButton(delta > 0 ? BTN_RP_BACK : BTN_RP_NEXT);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvGuide) guideScroll_ -= float(delta) / 2;  // (kept in range when drawn)
    else if (overlay_ != OvFibsRecord || resultsPage_ != 1) return;
    else oppScroll_ -= delta / 40;  // three rows a notch
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::onKey(WPARAM vk) {
    lastInput_ = GetTickCount64();
    endParty();
    if (drag_.from >= 0) return;  // a checker is in the hand
    if (vk == 'N' && GetKeyState(VK_CONTROL) < 0) { openNewMatch(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (overlay_ == OvNewMatch) {
        if (vk == VK_RETURN) extraButton(BTN_NM_START);
        else if (vk == VK_ESCAPE) overlay_ = OvNone;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvPicker) {
        pickerKey(vk);
        return;
    }
    if (overlay_ == OvGuide && vk != VK_F11) {
        guideKey(vk);
        return;
    }
    if (vk == VK_F1) {
        onCommand(ID_GUIDE);
        return;
    }
    if (overlay_ == OvOptions) {
        if (vk == VK_ESCAPE || vk == VK_RETURN || vk == 'O') overlay_ = OvNone;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvWatch && vk != VK_F11) {  // (L: the lobby, and back with W or its Watch button)
        if (vk == VK_ESCAPE) stopWatching();
        else if (vk == 'L') onCommand(ID_LOBBY);
        else if (vk == 'C') setChatView((chatView_ + 1) % 3);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if ((overlay_ == OvMatches || overlay_ == OvReplay) && vk != VK_F11) {
        matchKey(vk);
        return;
    }
    if ((overlay_ == OvMistakes || overlay_ == OvQuiz) && vk != VK_F11) {
        studyKey(vk);
        return;
    }
    if (overlay_ == OvSetup && vk != VK_F11) {
        setupKey(vk);
        return;
    }
    if (overlay_ == OvCard) {
        if (vk == 'M') extraButton(BTN_CARD_REVIEW);
        else if (vk == 'N' && !card_.fibs) extraButton(BTN_CARD_REMATCH);
        else if (vk == 'N' && conn_.active() && !online_.opponent.empty()) extraButton(BTN_CARD_AGAIN);
        else if (vk == 'L' && card_.fibs) extraButton(BTN_CARD_LOBBY);
        else if (vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_SPACE) overlay_ = OvNone;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvFibsRecord && resultsPage_ == 0 && vk == 'H') {  // rating per hour, on the rating chart
        progressPerHour_ = !progressPerHour_;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvFibsRecord && vk == 'G') {
        if (resultsPage_ == 2) performanceLocal_ = !performanceLocal_;
        else {
            progressGames_ = !progressGames_;
            resultsPage_ = 0;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvFibsRecord && vk == 'M' && (assistedPage_ || anyAssisted())) {
        assistedPage_ = !assistedPage_;
        oppScroll_ = 0;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvFibsRecord && resultsPage_ == 1 && (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT)) {
        oppScroll_ += vk == VK_UP ? -1 : vk == VK_DOWN ? 1 : vk == VK_PRIOR ? -15 : 15;  // (kept in range when drawn)
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvFibsRecord && vk == 'P' && resultsPage_ == 0) { overlay_ = 0; InvalidateRect(hwnd_, nullptr, FALSE); return; }  // the same key closes it
    if (overlay_ == OvFibsRecord && (vk == VK_TAB || vk == VK_LEFT || vk == VK_RIGHT || vk == 'P' || vk == 'O')) {
        resultsPage_ = vk == 'P' ? 0 : vk == 'O' ? 1 : (resultsPage_ + (vk == VK_LEFT ? 2 : 1)) % 3;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ == OvStats && (vk == VK_TAB || vk == 'F' || vk == 'L')) {
        statsFibsPage_ = vk == VK_TAB ? !statsFibsPage_ : vk == 'F';
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (overlay_ && (vk == VK_ESCAPE || vk == 'S' || vk == 'K')) { overlay_ = 0; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (overlay_ && vk != VK_F11) return;  // a page covers the board: no key may roll or double behind it
    if (awaitingManual_) {
        if (vk == VK_ESCAPE) { awaitingManual_ = false; message_ = L"Roll cancelled."; }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (vk == VK_F11) { toggleFullscreen(); return; }
    if (vk == 'S') { overlay_ = 1; statsFibsPage_ = onlineView(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (vk == 'K') { overlay_ = 2; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (vk == 'O') { overlay_ = OvOptions; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (vk == 'L') { onCommand(ID_LOBBY); return; }
    if (vk == 'M') { onCommand(ID_MATCHES); return; }
    if (vk == 'Q') { onCommand(ID_MISTAKES); return; }
    if (vk == 'E') { onCommand(ID_SETUP); return; }
    if (vk == 'W') { onCommand(ID_WATCH); return; }
    if (vk == 'V') { onCommand(ID_BOARDS); return; }
    if (vk == 'C') { if (dockShown_) setChatView((chatView_ + 1) % 3); return; }
    if (vk == 'H') { if (!onlineView()) onCommand(ID_HINT); return; }
    if (vk == VK_ESCAPE) {
        if (selected_ < 0 && fullscreen_) toggleFullscreen();
        selected_ = -1;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (vk == 'U' || vk == VK_BACK) { undoPressed(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if ((vk == VK_RETURN || vk == VK_SPACE) && !aiTurnNow()) { donePressed(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    // keys map to whichever buttons are currently shown
    int want = 0;
    for (auto& b : buttons_) {
        if (!b.enabled) continue;
        bool match = (vk == 'R' && (b.id == BTN_ROLL || b.id == BTN_ON_ROLL)) ||
                     (vk == 'D' && (b.id == BTN_DOUBLE || b.id == BTN_ON_DOUBLE)) ||
                     (vk == 'T' && (b.id == BTN_TAKE || b.id == BTN_ON_ACCEPT)) ||
                     (vk == 'A' && b.id == BTN_ON_ACCEPT) ||
                     (vk == 'P' && (b.id == BTN_DROP || b.id == BTN_ON_REJECT)) ||
                     (vk == 'N' && (b.id == BTN_NEXT || b.id == BTN_NEWMATCH || b.id == BTN_ON_JOIN));
        if (match) { want = b.id; break; }
    }
    if (!want && vk == 'P') {  // (while a double waits for an answer, P drops it)
        openResults();
        resultsPage_ = 0;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (want >= BTN_ON_ROLL) onlineButton(want);
    else switch (want) {
        case BTN_ROLL: rollPressed(); break;
        case BTN_DOUBLE: doublePressed(); break;
        case BTN_TAKE: takePressed(true); break;
        case BTN_DROP: takePressed(false); break;
        case BTN_NEXT: case BTN_NEWMATCH: nextPressed(); break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::onCommand(int id) {
    lastInput_ = GetTickCount64();
    if (overlay_ == OvSetup && id != ID_SETUP) closeSetup();  // (keeps the position)
    if (id > ID_NEW_BASE && id <= ID_NEW_BASE + 99) { newMatch(id == ID_NEW_BASE + 99 ? 0 : id - ID_NEW_BASE, Mode::TwoPlayer, true); }
    else if (id > ID_NEWAI_BASE && id <= ID_NEWAI_BASE + 99) { newMatch(id == ID_NEWAI_BASE + 99 ? 0 : id - ID_NEWAI_BASE, Mode::VsComputer, true); }
    else if (id > ID_AI_BASE && id <= ID_AI_BASE + kAiLevels) {
        setLevel(AiLevel(id - ID_AI_BASE));
    } else switch (id) {
        case ID_CON_NOISE: setLobbyText(conServer_, !conNoise_); break;
        case ID_HINT:
            showHint_ = !showHint_;
            saveSettings();
            break;
        case ID_FULLSCREEN: toggleFullscreen(); break;
        case ID_BOARDS:
            if (overlay_ == OvBoards) overlay_ = OvNone;
            else if (overlay_ == OvPicker) closePicker();
            else openBoards();
            break;
        case ID_WATCH:
            if (watch_.on) {
                overlay_ = OvWatch;
                lobbyOpen_ = false;
                haveShown_ = false;
            } else {
                openLobby();
                say(L"To watch a match, select one of its players in the list and press Watch.", ConKind::Notice);
            }
            break;
        case ID_MATCHES:
            if (overlay_ == OvMatches || overlay_ == OvReplay) overlay_ = OvNone;
            else openMatches();
            haveShown_ = false;
            break;
        case ID_MISTAKES: openMistakes(); break;
        case ID_PERFORMANCE:
            matchesStale_ = true;
            openResults();
            resultsPage_ = 2;
            break;
        case ID_SETUP:
            if (overlay_ == OvSetup) closeSetup();
            else openSetup();
            break;
        case ID_OPTIONS: overlay_ = overlay_ == OvOptions ? OvNone : OvOptions; break;
        case ID_NEW_MATCH: openNewMatch(); break;
        case ID_TEST_CONNECT: {  // with a made-up account (FIBSMASTER_TEST_ACCOUNTS), else as guest
            std::wstring u, p;
            if (loadSavedLogin(u, p)) fibsConnect(u, p, false, false);
            else fibsConnect(L"guest", L"", false, true);
            break;
        }
        case ID_AUTO_CONNECT: {
            // the saved logins (Windows Credential Manager); without one, just the lobby's login form.
            // With the last account used.
            openLobby();
            lobby_->startAutoLogin();
            break;
        }
        case ID_RESIGN_SINGLE: resign(WinKind::Single); break;
        case ID_RESIGN_GAMMON: resign(WinKind::Gammon); break;
        case ID_RESIGN_BG: resign(WinKind::Backgammon); break;
        case ID_EXIT: DestroyWindow(hwnd_); return;
        case ID_PHYSICAL:
            physicalDice_ = !physicalDice_;
            saveSettings();
            message_ = physicalDice_ ? L"Physical dice ON: after pressing Roll, type the dice you rolled (local games only)."
                                     : L"Physical dice OFF: the Windows system RNG rolls the dice.";
            break;
        case ID_STATS: overlay_ = OvStats; statsFibsPage_ = onlineView(); break;
        case ID_FIBS_STATS: overlay_ = OvStats; statsFibsPage_ = true; break;
        case ID_RESET_FIBS_STATS:
            if (MessageBoxW(hwnd_, L"Reset the FIBS dice statistics to zero? This cannot be undone.",
                            L"Reset FIBS dice statistics", MB_YESNO | MB_ICONWARNING) == IDYES) {
                fibsStats_.reset();
                fibsStats_.save(dataDir_ / L"fibs_dice_stats.txt");
            }
            break;
        case ID_RECORDS: overlay_ = 2; break;
        case ID_FIBS_RECORD: openResults(); break;
        case ID_RESET_RECORDS:
            if (MessageBoxW(hwnd_, L"Reset all records against the computer and your local rating? This cannot be undone.",
                            L"Reset records", MB_YESNO | MB_ICONWARNING) == IDYES) {
                records_ = Records{};
                saveRecords();
            }
            break;
        case ID_DICELOG: {
            auto p = dataDir_ / L"dice_log.txt";
            if (std::filesystem::exists(p)) ShellExecuteW(hwnd_, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else message_ = L"No dice rolled yet.";
            break;
        }
        case ID_RESET_STATS:
            if (MessageBoxW(hwnd_, L"Reset the lifetime dice statistics to zero? This cannot be undone.\n(The dice log file is kept.)",
                            L"Reset statistics", MB_YESNO | MB_ICONWARNING) == IDYES) {
                stats_.reset();
                stats_.save(dataDir_ / L"dice_stats.txt");
            }
            break;
        case ID_GREETING: greetingPressed(); break;
        case ID_LOBBY:
            if (lobbyVisible_) closeLobby();
            else openLobby();
            break;
        case ID_ON_SHOW:
            if (online_.haveBoard) onlineView_ = true;
            else message_ = L"No online game yet. Use Online > FIBS lobby to connect and start a match.";
            break;
        case ID_ON_LOCAL: onlineView_ = false; selected_ = -1; break;
        case ID_ON_RESIGN_N: case ID_ON_RESIGN_G: case ID_ON_RESIGN_B: {
            if (!online_.inMatch) { onlineSend("resign n"); break; }  // (says why it can't be done)
            const int kind = id - ID_ON_RESIGN_N;
            static const wchar_t* const what[] = {L"a single game", L"a gammon", L"a backgammon"};
            const std::wstring q = std::wstring(L"Offer to resign ") + what[kind] + L"? Your opponent gets " +
                                   std::to_wstring((kind + 1) * online_.bs.cube) + L" point(s) if they accept.";
            if (MessageBoxW(hwnd_, q.c_str(), L"Resign on FIBS", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                onlineSend(kind == 0 ? "resign n" : kind == 1 ? "resign g" : "resign b");
            break;
        }
        case ID_ON_LEAVE:
            if (online_.inMatch && MessageBoxW(hwnd_, L"Leave the online match? FIBS saves it so you can resume later with the same opponent.",
                                               L"Leave match", MB_YESNO | MB_ICONQUESTION) == IDYES)
                onlineSend("leave");  // recorded when FIBS confirms it
            break;
        case ID_HELP:
            openGuide(guideKeysTopic());
            break;
        case ID_GUIDE:
            if (overlay_ == OvGuide) guideButton(BTN_GUIDE_CLOSE);
            else openGuide(guideTopic_);
            break;
        case ID_ABOUT:
            showAbout();
            break;
    }
    refreshMenuChecks();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
