// Watching a match between other players on FIBS: the board on a page of its own. Nothing here can act on a match
// of ours, and the engine has no say: no suggestions and no review while a match is being played.
#include <windows.h>

#include <algorithm>
#include <regex>

#include "ui/app.h"
#include "ui/boards.h"
#include "ui/lobby.h"

using namespace bg;

static const D2D1_COLOR_F kText = rgb(0xECECEC), kDim = rgb(0x9A9A9A), kPanel = rgb(0x383A40), kAmber = rgb(0xFFD54A);
static std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

void App::watchPlayer(const std::string& name) {
    if (online_.inMatch) {
        say(L"You can't watch another match while you're playing one.", ConKind::Notice);
        return;
    }
    if (watch_.on && watch_.name == name) {
        overlay_ = OvWatch;
        lobbyOpen_ = false;
        showWindowFront(hwnd_);
    } else {
        fibsCommand(L"watch " + wide(name), true);  // the page opens when FIBS agrees
    }
}

// Their match is over, or broke off: what is typed stays in the box until another one starts.
void App::watchedMatchOver(const std::wstring& why) {
    if (!watch_.on || watch_.overAt) return;
    watch_.overAt = GetTickCount64();
    say(why + L" The match is over, so nothing you type here is sent to it.", ConKind::Status, L"", true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::watchedLeft(const std::wstring& why) {
    if (!watch_.on) return;
    watch_.on = false;
    watch_.note = L"No longer watching: " + why;
    say(why + L" You are no longer watching, so nothing you type here is sent.", ConKind::Status, L"", true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Kibitz reaches both players and everyone watching, whisper only those watching. False if it was not sent.
bool App::sendToWatched(const std::wstring& text) {
    const size_t a = text.find_first_not_of(L" \t");
    if (a == std::wstring::npos) return false;
    if (!canWriteToWatched()) {
        say(L"Not sent: you are not watching a match being played.", ConKind::Notice, L"", true);
        return false;
    }
    const std::string& one = watch_.to == 2 ? watch_.name : watch_.bs.opponent;
    if (watch_.to >= 2 && one.empty()) return false;
    watchSaidAt_ = GetTickCount64();
    fibsCommand((watch_.to == 0 ? L"kibitz " : watch_.to == 1 ? L"whisper " : L"tell " + wide(one) + L" ") + text.substr(a), false);
    return true;
}

void App::stopWatching() {
    clearMatchDraft();
    if (watch_.on && conn_.active()) conn_.send("unwatch");
    watch_ = Watch{};
    if (overlay_ == OvWatch) {
        overlay_ = OvNone;
        lobbyOpen_ = conn_.active() && !online_.inMatch;  // back to where watching started
    }
    haveShown_ = false;
}

void App::watchBoard(const fibs::BoardState& bs) {
    if (!watch_.on || bs.player != watch_.name) return;
    const Board b = bs.toBoard();
    if (!b.valid()) return;
    if (watch_.haveBoard && bs.opponent != watch_.bs.opponent) {  // someone else plays there now
        if (watch_.to == 3) watch_.to = 0, clearMatchDraft();
        watch_.overAt = 0;
    }
    if (watch_.overAt && GetTickCount64() - watch_.overAt > 5000) watch_.overAt = 0;  // they play on
    watch_.bs = bs;
    watch_.board = b;
    watch_.haveBoard = true;
    for (int s = 0; s < 2; ++s) {
        const int* d = s == 0 ? bs.myDice : bs.oppDice;
        ShownRoll& r = watch_.rolls[s];
        if (bs.turn == 0 || bs.myTurn() != (s == 0)) r.done = true;
        else if (d[0] && (!r.d[0] || r.done)) r.set(d[0], d[1]);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// True when the line belongs to the match we watch: then it is not about a match of ours.
bool App::watchText(const std::string& line) {
    static const std::regex reStart(R"(^You're now watching (\S+?)\.)");
    static const std::regex reRoll(R"(^(\S+) rolls? ([1-6]) and ([1-6]))");
    std::smatch m;
    if (std::regex_search(line, m, reStart)) {
        if (online_.inMatch) return false;
        clearMatchDraft();
        watch_ = Watch{};
        watch_.on = true;
        watch_.name = m[1];
        watch_.note = L"Waiting for the board...";
        onlineView_ = false;
        if (overlay_ == OvSetup) closeSetup();
        overlay_ = OvWatch;
        lobbyOpen_ = false;
        haveShown_ = false;
        say(L"Watching " + wide(watch_.name) + L". You can write to the players and the others watching.", ConKind::Status, L"", true);
        conn_.send("board");
        showWindowFront(hwnd_);
        return true;
    }
    if (!watch_.on || online_.inMatch) return false;
    if (line.find("You stop watching ") != std::string::npos || line.find("You're not watching anymore") != std::string::npos ||
        line.find(" bans you from watching") != std::string::npos) {
        watchedLeft(wide(line));
        return true;
    }
    const std::string first = line.substr(0, line.find(' '));
    const std::string& opp = watch_.bs.opponent;
    const bool theirs = first == watch_.name || (!opp.empty() && first == opp);
    if (!theirs && line.rfind("Starting a new game with ", 0) != 0 && line.rfind("score in ", 0) != 0 && line.rfind("** " + watch_.name, 0) != 0) return false;
    static const std::regex reOver(R"( wins the \d+ point match)");
    if (theirs && std::regex_search(line, reOver)) watchedMatchOver(wide(line));
    else if (line.rfind("Starting a new game with ", 0) == 0 || (theirs && line.find(" start a ") != std::string::npos)) watch_.overAt = 0;
    // reports of other matches of the same people ("wins a 5 point match against") tell nothing new here
    if (std::regex_search(line, m, reRoll)) {
        const int s = first == watch_.name ? 0 : 1;
        watch_.rolls[s].set(std::stoi(m[2]), std::stoi(m[3]));
        watch_.rolls[1 - s].done = true;
    } else if (theirs && line.find(" can't move") != std::string::npos) {
        ShownRoll& r = watch_.rolls[first == watch_.name ? 0 : 1];
        r.cant = r.done = true;
    } else if (line.rfind("Starting a new game with ", 0) == 0) {
        watch_.rolls[0] = watch_.rolls[1] = ShownRoll{};
    }
    watch_.note = wide(line);
    watch_.history.push_back(watch_.note);
    if (watch_.history.size() > 300) watch_.history.erase(watch_.history.begin(), watch_.history.begin() + 100);
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void App::watchView(View& v) {
    v.board = watch_.haveBoard ? watch_.board : Board::initial();
    v.names[0] = wide(watch_.name);
    v.names[1] = wide(watch_.bs.opponent);
    for (int s = 0; s < 2; ++s) v.score[s] = watch_.bs.score[s];
    for (int s = 0; s < 2; ++s) {
        v.rolls[s] = watch_.rolls[s];
        if (v.rolls[s].d[0] && (v.dice.empty() || v.rolls[s].at > v.rolls[1 - s].at)) {
            v.dice = {v.rolls[s].d[0], v.rolls[s].d[1]};
            v.used = {false, false};
            v.diceSide = s;
        }
    }
    v.onTurn = !watch_.haveBoard || watch_.bs.turn == 0 ? -1 : watch_.bs.myTurn() ? 0 : 1;
}

void App::watchButtons(std::vector<Button>& out) {
    const float x = panel_.left + 14, r = panel_.right - 14;
    if (lobby_ && !lobby_->invitationNames().empty()) {
        const float w = (r - x - 10) / 2, y = panel_.top + 290;
        out.push_back({BTN_INV_ACCEPT, D2D1::RectF(x, y, x + w, y + 32), L"Accept", true, BtnStyle::Overlay});
        out.push_back({BTN_INV_DECLINE, D2D1::RectF(x + w + 10, y, r, y + 32), L"Dismiss", true, BtnStyle::Overlay});
    }
    chatTabs(out);
    // who reads the box: a row of its own over it
    const float ty = panel_.bottom - 58 - 28 - 26, cx = panel_.left + 10, cr = panel_.right - 10;
    if (chatView_ == 2 && !publicMuted())
        out.push_back({BTN_CHAT_TO, D2D1::RectF(cr - 106, ty - 22, cr, ty - 2), dockPublic_ ? L"To the match" : L"To everyone...", true, BtnStyle::Chip, dockPublic_});
    if (chatView_ != 1) {
        const int n = watch_.bs.opponent.empty() ? 3 : 4;
        const float cw = (cr - cx - 4 * (n - 1)) / n;
        for (int i = 0; i < n; ++i)
            out.push_back({BTN_WATCH_TO + i, D2D1::RectF(cx + i * (cw + 4), ty, cx + i * (cw + 4) + cw, ty + 22),
                           i == 0 ? L"All" : i == 1 ? L"Watchers" : i == 2 ? wide(watch_.name) : wide(watch_.bs.opponent), canWriteToWatched(), BtnStyle::Chip,
                           !dockPublic_ && watch_.to == i && canWriteToWatched()});
    }
    out.push_back({BTN_WATCH_STOP, D2D1::RectF(x, panel_.bottom - 48, r, panel_.bottom - 12), watch_.on ? L"Stop watching (Esc)" : L"Close (Esc)", true, BtnStyle::Overlay});
}

void App::drawWatchPanel() {
    fillRect(panel_, kPanel);
    const float x = panel_.left + 14, r = panel_.right - 14;
    float y = panel_.top + 12;
    const auto& bs = watch_.bs;
    text(L"Watching" + (!watch_.haveBoard ? std::wstring() : bs.unlimited() ? std::wstring(L"  \u2022  unlimited match") : L"  \u2022  match to " + std::to_wstring(bs.matchLength)),
         D2D1::RectF(x, y, r, y + 22), fmtBold_.Get(), kText);
    y += 32;
    for (int s = 0; s < 2; ++s) {
        if (view_.names[s].empty()) continue;
        if (view_.onTurn == s) fillRect(D2D1::RectF(x - 6, y - 2, r + 6, y + 44), rgb(0x4A4D55));
        drawChecker(x + 11, y + 13, s, 0, 10);
        text(view_.names[s], D2D1::RectF(x + 30, y + 4, r - 120, y + 26), fmtSmall_.Get(), kText);
        text(std::to_wstring(view_.score[s]) + L" pts  \u2022  " + std::to_wstring(view_.board.pipCount(s)) + L" pips", D2D1::RectF(r - 118, y + 4, r, y + 26), fmtSmall_.Get(), kText);
        if (auto w = who_.find(s == 0 ? watch_.name : bs.opponent); w != who_.end()) {
            wchar_t t[80];
            swprintf(t, 80, L"rating %.1f  \u2022  experience %d", w->second.rating, w->second.experience);
            text(t, D2D1::RectF(x + 30, y + 24, r, y + 42), fmtSmall_.Get(), kDim);
        }
        y += 50;
    }
    if (watch_.haveBoard) {
        const bool both = bs.mayDouble[0] && bs.mayDouble[1];
        text(L"Cube: " + std::to_wstring(bs.cube) + (bs.cube <= 1 || both ? L"  (centered)" : bs.mayDouble[0] ? L"  (" + view_.names[0] + L")" : L"  (" + view_.names[1] + L")"),
             D2D1::RectF(x, y, r, y + 22), fmt_.Get(), kText);
        y += 28;
        for (size_t i = 0; i < view_.dice.size(); ++i) drawDie(D2D1::RectF(x + i * 56, y, x + i * 56 + 46, y + 46), view_.dice[i], view_.diceSide, false);
        drawRollOwner(D2D1::RectF(x + 116, y, r, y + 46));
        y += 54;
    }
    const bool invited = lobby_ && !lobby_->invitationNames().empty();
    text(invited ? lobby_->invitationTexts().back() : watch_.note, D2D1::RectF(x, y, r, panel_.top + 286), fmtSmall_.Get(), kAmber);
    for (const Button& b : buttons_) drawButton(b);
    {
        const float ly = panel_.bottom - 58 - 28 - 26 - 21;
        const bool brief = chatView_ == 2;  // (the button for everyone is beside it)
        const std::wstring one = watch_.to == 2 ? wide(watch_.name) : wide(bs.opponent);
        text(dockPublic_ ? (publicMuted() ? L"Public chat is muted" : L"To EVERYONE on FIBS:")
             : !canWriteToWatched() ? (watch_.on && conn_.active() ? L"Match over: nothing is sent" : L"Not watching: nothing is sent")
             : watch_.to == 0 ? (brief ? L"To players + watchers:" : L"To both players and everyone watching:")
             : watch_.to == 1 ? (brief ? L"To watchers only:" : L"Only to the others watching:")
                              : (brief ? L"Only to " : L"Privately, only to ") + one + L":",
             D2D1::RectF(x - 2, ly, brief ? r - 108 : r, ly + 18), fmtSmall_.Get(), dockPublic_ ? rgb(0xC0B4FF) : canWriteToWatched() ? kText : kAmber);
    }
    y = panel_.top + (invited ? 336.f : 300.f);
    const int rows = std::max(0, int((histBottom_ - 4 - y - 24) / 17));
    if (!rows) return;
    text(L"History", D2D1::RectF(x, y, r, y + 20), fmtBold_.Get(), kText);
    y += 24;
    for (int i = std::max(0, int(watch_.history.size()) - rows); i < int(watch_.history.size()); ++i, y += 17)
        text(watch_.history[i], D2D1::RectF(x, y, r, y + 17), fmtSmall_.Get(), kDim);
}
