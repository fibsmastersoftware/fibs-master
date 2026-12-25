#include "ui/console.h"

#include <richedit.h>
#include <uxtheme.h>

#include <algorithm>

#pragma comment(lib, "uxtheme.lib")

HWND ConsoleView::create(HWND parent, int id, HINSTANCE inst, UINT dpi) {
    static HMODULE lib = LoadLibraryW(L"Msftedit.dll");
    (void)lib;
    h_ = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
                         WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_NOHIDESEL, 0, 0, 10,
                         10, parent, HMENU(INT_PTR(id)), inst, nullptr);
    if (!h_) return nullptr;
    SendMessageW(h_, EM_SETBKGNDCOLOR, 0, kConBg);
    SendMessageW(h_, EM_EXLIMITTEXT, 0, 4 * 1024 * 1024);
    SendMessageW(h_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(6, 6));
    SetWindowTheme(h_, L"DarkMode_Explorer", nullptr);  // dark scroll bar on Windows 10/11
    setDpi(dpi);
    return h_;
}

void ConsoleView::setDpi(UINT dpi) { dpi_ = dpi; }

namespace {
bool installed(const wchar_t* face) {
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, face);
    bool found = false;
    HDC dc = GetDC(nullptr);
    EnumFontFamiliesExW(dc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM p) -> int { *reinterpret_cast<bool*>(p) = true; return 0; },
                        LPARAM(&found), 0);
    ReleaseDC(nullptr, dc);
    return found;
}
// Windows 11's fonts made for reading on screen; Windows 10 has the older ones
const wchar_t* textFace() {
    static const wchar_t* f = installed(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
    return f;
}
const wchar_t* tableFace() {
    static const wchar_t* f = installed(L"Cascadia Mono") ? L"Cascadia Mono" : L"Consolas";
    return f;
}
// Lined up with spaces, as the tables FIBS sends are?
bool columns(const std::wstring& s) {
    const size_t from = s.find_first_not_of(L" \t"), to = s.find_last_not_of(L" \t");
    if (from == std::wstring::npos) return false;
    const std::wstring in = s.substr(from, to + 1 - from);
    return in.find(L"   ") != std::wstring::npos || in.find(L'\t') != std::wstring::npos;
}
// A line of FIBS's welcome without the box and the big letters drawn around it ("" = only decoration).
std::wstring undecorated(const std::wstring& s) {
    int drawn = 0;
    for (wchar_t ch : s) drawn += wcschr(L"_|/\\", ch) != nullptr;
    const size_t from = s.find_first_not_of(L" \t|+-=^_"), to = s.find_last_not_of(L" \t|+-=^_");
    if (drawn > 2 || from == std::wstring::npos) return L"";
    return s.substr(from, to + 1 - from);
}
}  // namespace

void ConsoleView::run(const std::wstring& s, COLORREF c, bool bold, bool mono, int smaller) {
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_COLOR | CFM_BOLD | CFM_FACE | CFM_SIZE;
    cf.crTextColor = c;
    cf.dwEffects = bold ? CFE_BOLD : 0;
    int size = halfPoints_ - smaller;
    if (mono) {  // FIBS's tables are about 46 characters wide: small enough to keep each row on one line, if it can be read
        RECT rc;
        GetClientRect(h_, &rc);
        size = std::clamp(int((rc.right - 12) * 96 / std::max(1u, GetDpiForWindow(h_)) / (46 * 0.782f) * 2), 18, halfPoints_ - 2);
    }
    cf.yHeight = size * 10;  // twips
    wcscpy_s(cf.szFaceName, mono ? tableFace() : textFace());
    SendMessageW(h_, EM_SETSEL, WPARAM(-1), LPARAM(-1));
    SendMessageW(h_, EM_SETCHARFORMAT, SCF_SELECTION, LPARAM(&cf));
    SendMessageW(h_, EM_REPLACESEL, FALSE, LPARAM(s.c_str()));
}

// A line with the player details in brackets a little smaller, so the message itself stands out.
void ConsoleView::words(const std::wstring& s, COLORREF c, bool bold) {
    if (columns(s)) return run(s, c, bold, true);
    size_t at = 0;
    for (size_t open; (open = s.find(L" [", at)) != std::wstring::npos;) {
        const size_t close = s.find(L']', open);
        if (close == std::wstring::npos) break;
        const std::wstring part = s.substr(open, close + 1 - open);
        run(s.substr(at, open - at), c, bold, false);
        if (part.find(L" \u00B7 ") != std::wstring::npos) run(part, RGB(0xA6, 0xAC, 0xB8), false, false, 4);
        else run(part, c, bold, false);
        at = close + 1;
    }
    if (at < s.size()) run(s.substr(at), c, bold, false);
}

void ConsoleView::add(const ConLine& l) {
    if (!h_ || (!l.keep && !server_ && (l.kind == ConKind::Plain || l.kind == ConKind::Banner)) ||
        (!l.keep && !plays_ && (l.kind == ConKind::Game || l.kind == ConKind::Noise)) || (filter_ == ConFilter::Match && !l.gameChat) ||
        (filter_ == ConFilter::Public && !l.publicChat) || (filter_ == ConFilter::Both && !l.gameChat && !l.publicChat) || (muted_ && l.kind == ConKind::Shout && l.who != L"You"))
        return;
    const std::wstring shown = l.kind == ConKind::Banner ? undecorated(l.text) : l.text;
    if (l.kind == ConKind::Banner && shown.empty()) return;
    // keep it bounded: drop the oldest 500 lines past 3000
    if (++lines_ > 3000) {
        LRESULT end = SendMessageW(h_, EM_LINEINDEX, 500, 0);
        SendMessageW(h_, EM_SETSEL, 0, end);
        SendMessageW(h_, EM_REPLACESEL, FALSE, LPARAM(L""));
        lines_ -= 500;
    }
    // Is the view at the bottom? Only then follow new lines, so reading back isn't disturbed.
    const bool follow = atEnd();

    wchar_t ts[16];
    swprintf(ts, 16, L"%02u:%02u  ", l.hour, l.minute);
    bool first = GetWindowTextLengthW(h_) == 0;
    if (!first) run(L"\r\n", kConText, false, false);
    PARAFORMAT2 pf{};  // a little air between lines, and wrapped lines are set in
    pf.cbSize = sizeof pf;
    pf.dwMask = PFM_SPACEAFTER | PFM_OFFSET;
    const bool table = columns(shown);
    pf.dySpaceAfter = table ? 20 : 80;
    pf.dxOffset = table ? 0 : 200;
    SendMessageW(h_, EM_SETPARAFORMAT, 0, LPARAM(&pf));
    if (!table) run(ts, RGB(0x94, 0x9B, 0xA8), false, false, 4);
    const bool both = filter_ == ConFilter::Both;
    if (both) run(l.publicChat ? L"PUBLIC  " : L"MATCH  ", l.publicChat ? RGB(0xC6, 0xBE, 0xFF) : RGB(0x7F, 0xC8, 0xFF), true, false, 6);
    const COLORREF server = RGB(0xF0, 0xF1, 0xF4);  // FIBS itself: as clear as people, who have their name in front in colour
    switch (l.kind) {
        case ConKind::Mine: words(L"> " + shown, RGB(0x9C, 0xC2, 0xF7), false); break;
        case ConKind::Chat:
            words(l.who + L": ", RGB(0x7F, 0xC8, 0xFF), true);
            words(shown, RGB(0xFF, 0xFF, 0xFF), false);
            break;
        case ConKind::Shout:
            words(l.who + (both ? L": " : l.who == L"You" ? L" shout: " : L" shouts: "), RGB(0xC6, 0xBE, 0xFF), true);
            words(shown, RGB(0xFF, 0xFF, 0xFF), false);
            break;
        case ConKind::Game: words(shown, RGB(0xFF, 0xDA, 0x66), false); break;
        case ConKind::Notice: words(shown, RGB(0xFF, 0xB8, 0x6B), false); break;
        case ConKind::Status: words(shown, RGB(0x7C, 0xE0, 0x9B), true); break;
        case ConKind::Noise: words(shown, RGB(0xC2, 0xC7, 0xD1), false); break;
        default: words(shown, server, false); break;
    }
    if (follow) toEnd();
}

bool ConsoleView::atEnd() const {
    SCROLLINFO si{sizeof si, SIF_ALL};
    return !GetScrollInfo(h_, SB_VERT, &si) || si.nPos + int(si.nPage) >= si.nMax - 2;
}

void ConsoleView::toEnd() {
    // (the last line at the bottom edge: SB_BOTTOM alone leaves a gap after the view has grown)
    SCROLLINFO si{sizeof si, SIF_ALL};
    POINT p{0, 0};
    if (GetScrollInfo(h_, SB_VERT, &si)) p.y = std::max(0, si.nMax - int(si.nPage));
    // a text that fits needs none of it, though Windows may still tell the range of the longer one before
    RECT rc{};
    GetClientRect(h_, &rc);
    POINTL first{}, last{};
    SendMessageW(h_, EM_POSFROMCHAR, WPARAM(&first), 0);
    SendMessageW(h_, EM_POSFROMCHAR, WPARAM(&last), GetWindowTextLengthW(h_));
    if (last.y - first.y + MulDiv(halfPoints_, GetDpiForWindow(h_), 96) <= rc.bottom) p.y = 0;
    SendMessageW(h_, EM_SETSCROLLPOS, 0, LPARAM(&p));
}

void paintHint(HWND edit, HFONT font, const std::wstring& text) {
    if (GetWindowTextLengthW(edit)) return;
    HDC dc = GetDC(edit);
    HGDIOBJ old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0x9A, 0xA0, 0xAC));
    RECT rc;
    GetClientRect(edit, &rc);
    rc.left += 2;
    DrawTextW(dc, text.c_str(), int(text.size()), &rc, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(edit, dc);
}

void ConsoleView::setLines(const std::deque<ConLine>& lines) {
    if (!h_) return;
    SendMessageW(h_, WM_SETREDRAW, FALSE, 0);
    SetWindowTextW(h_, L"");
    lines_ = 0;
    for (const ConLine& l : lines) add(l);
    SendMessageW(h_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(h_, nullptr, TRUE);
    toEnd();
}
