// The Matches page: every recorded match, played through again on the board, with a review by the engine.
// The review runs only while no match of ours is being played on FIBS.
#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "core/gnubg_engine.h"
#include "ui/app.h"
#include "ui/boards.h"

using namespace bg;

namespace {
const D2D1_COLOR_F kText = rgb(0xECECEC), kDim = rgb(0x9A9A9A), kPage = rgb(0x15161A), kPanel = rgb(0x383A40), kAmber = rgb(0xFFD54A);
D2D1_COLOR_F verdictColour(Verdict v) {
    static const unsigned c[] = {0x9A9A9A, 0xFFD54A, 0xFF9F43, 0xFF6B6B};
    return rgb(c[int(v)]);
}
std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
std::wstring dateText(long long t, const wchar_t* format) {
    const time_t tt = time_t(t);
    tm local{};
    wchar_t buf[64] = L"";
    if (t > 0 && localtime_s(&local, &tt) == 0) wcsftime(buf, 64, format, &local);
    return buf;
}
std::string readFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
}  // namespace

// ------------------------------------------------------------------ keeping matches
// matches\ in the account's folder: one file for each match on FIBS; matches\ in the data folder: local matches.
std::filesystem::path App::matchFile(bool fibs, long long time, const std::string& opponent) const {
    std::wstring who;
    for (char c : opponent)
        if (isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') who += wchar_t(c);
    return (fibs ? accountDir() : dataDir_) / L"matches" / (dateText(time, L"%Y%m%d-%H%M%S") + (who.empty() ? L"" : L"-" + who) + L".txt");
}

void App::saveFibsMatch() {
    if (account_.empty() || !recorder_.active()) return;
    const std::string t = recorder_.record();
    if (t.empty()) return;
    matchesStale_ = true;
    const auto file = matchFile(true, recorder_.head().time, recorder_.head().names[1]);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    saveWhole(file, t);
}

// A local match that is over (or an unlimited session that ends): its own log is the record.
void App::saveLocalMatch() {
    MatchRecord h;
    h.time = (long long)time(nullptr);
    h.length = match_.length();
    h.names[0] = mode_ == Mode::VsComputer ? "You" : "White";
    h.names[1] = mode_ == Mode::VsComputer ? "Computer" : "Black";
    h.assisted = showHint_;
    std::string t = recordHeader(h);
    for (const auto& l : match_.log) t += l + "\n";
    MatchRecord check;
    if (!parseRecord(t, check) || check.games[0].steps.empty()) return;
    matchesStale_ = true;
    const auto file = matchFile(false, h.time, mode_ == Mode::VsComputer ? toUtf8(aiLevelName(matchLevel_)) : "2players");
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    saveWhole(file, t);
}

// Matches played before there were records are still in the session logs: read once for each account.
void App::importMatches() {
    if (account_.empty()) return;
    std::error_code ec;
    const auto dir = accountDir() / L"matches";
    if (std::filesystem::exists(dir / L"imported.txt", ec)) return;
    std::filesystem::create_directories(dir, ec);
    for (const auto& from : {dataDir_ / L"fibs_sessions" / L"archive", dataDir_ / L"fibs_sessions"}) {
        for (auto& e : std::filesystem::directory_iterator(from, ec)) {
            int y = 0, mo = 0, d = 0;
            if (e.path().extension() != L".txt" || swscanf_s(e.path().filename().c_str(), L"session-%4d%2d%2d", &y, &mo, &d) != 3) continue;
            tm day{};
            day.tm_year = y - 1900;
            day.tm_mon = mo - 1;
            day.tm_mday = d;
            day.tm_isdst = -1;
            for (const std::string& t : fibs::recordsFromLog(readFile(e.path()), account_, (long long)mktime(&day))) {
                MatchRecord m;
                if (!parseRecord(t, m)) continue;
                const auto file = matchFile(true, m.time, m.names[1]);
                if (!std::filesystem::exists(file, ec)) saveWhole(file, t);
            }
        }
    }
    saveWhole(dir / L"imported.txt", "The matches in the session logs have been read.\n");
}

// ------------------------------------------------------------------ the tutor
bool App::tutorStops(RecStep::Kind kind) {
    if (!tutor_ || autoActing_ || onlineView() || engineRests() || !gnubg::ready() || aiTurnNow()) return false;
    const Phase ph = match_.phase();
    const TurnState& ts = match_.turnState();
    const Board b = ph == Phase::Moving ? ts.board() : match_.board();
    const std::string key = std::to_string(match_.gameNumber()) + ":" + std::to_string(int(ph)) + ":" + std::to_string(int(kind)) + ":" + std::to_string(match_.cube()) + ":" + b.serialize();
    if (key == tutorSaid_) return false;  // said already: it is the player's choice
    MatchRecord m;
    m.length = match_.length();
    RecGame g;
    for (int s : {0, 1}) g.score[s] = match_.score(s);
    g.crawford = match_.crawfordGame();
    RecStep s;
    s.kind = kind;
    s.side = kind == RecStep::Take || kind == RecStep::Drop ? 1 - match_.turn() : match_.turn();
    s.cube = match_.cube();
    s.owner = match_.cubeOwner();
    s.before = s.after = b;
    StepReview v;
    if (ph == Phase::Moving) {
        syncEngineMatch();
        v = reviewPlay(ts.startBoard(), ts.side(), ts.roll(), b);
    } else v = reviewStep(m, g, s);
    if (verdict(v.error()) == Verdict::Fine) return false;
    tutorSaid_ = key;
    const double cost = std::max(v.loss, v.cubeLoss);
    wchar_t t[64];
    if (match_.length()) swprintf(t, 64, L"it costs %.1f%% winning chance. ", cost * 100);
    else swprintf(t, 64, L"it costs %.2f points a game. ", cost);
    message_ = std::wstring(L"Tutor: ") + (verdict(v.error()) == Verdict::Doubtful ? L"doubtful, " : verdict(v.error()) == Verdict::Mistake ? L"a mistake, " : L"a blunder, ") + t +
               (ph == Phase::Moving               ? L"Undo (U) to try again, or Done to keep it."
                : kind == RecStep::Play   ? L"Think about doubling, or Roll again to go on."
                : kind == RecStep::Double ? L"Roll instead, or Double again to go on."
                                          : L"Choose again to go on.");
    return true;
}

// ------------------------------------------------------------------ the page
void App::openMatches() {
    loadMatches();
    overlay_ = OvMatches;
    matchScroll_ = 0;
}

void App::openReplay(int i) {
    if (i < 0 || i >= int(matches_.size())) return;
    replay_ = Replay{};
    replay_.m = matches_[i].m;
    replay_.file = matches_[i].file;
    replay_.reviews = matches_[i].review;
    replay_.left = matches_[i].left;
    replay_.open = matches_[i].open;
    const auto sum = sides(replay_.m, replay_.reviews);
    for (int k : {0, 1}) replay_.sum[k] = sum[k];
    replay_.back = OvMatches;
    overlay_ = OvReplay;
    haveShown_ = false;
    selected_ = -1;
}

void App::openReplayAt(const std::filesystem::path& file, int game, int step) {
    for (size_t i = 0; i < matches_.size(); ++i)
        if (matches_[i].file == file) {
            const int back = overlay_;
            openReplay(int(i));
            replay_.back = back;
            replay_.game = game;
            replay_.step = step;
            return;
        }
}

const RecStep* App::replayStep() const {
    if (replay_.game >= int(replay_.m.games.size())) return nullptr;
    const auto& s = replay_.m.games[replay_.game].steps;
    return replay_.step < int(s.size()) ? &s[replay_.step] : nullptr;
}

// One step forward or back; a play is first shown as rolled, then as moved.
void App::replayMove(int by) {
    const auto& games = replay_.m.games;
    if (games.empty()) return;
    auto steps = [&](int g) { return int(games[g].steps.size()); };
    const RecStep* s = replayStep();
    if (by > 0) {
        if (s && s->kind == RecStep::Play && !replay_.moved) { replay_.moved = true; return; }
        if (replay_.step + 1 < steps(replay_.game)) { ++replay_.step; replay_.moved = false; }
        else if (replay_.game + 1 < int(games.size())) { ++replay_.game; replay_.step = 0; replay_.moved = false; }
        else replay_.playing = false;
    } else {
        if (replay_.moved) { replay_.moved = false; return; }
        if (replay_.step > 0) --replay_.step;
        else if (replay_.game > 0) { --replay_.game; replay_.step = std::max(0, steps(replay_.game) - 1); }
        else return;
        s = replayStep();
        replay_.moved = s && s->kind == RecStep::Play;
    }
}

void App::replayGame(int g) {
    replay_.game = std::clamp(g, 0, std::max(0, int(replay_.m.games.size()) - 1));
    replay_.step = 0;
    replay_.moved = false;
}

// The next (or last) step of ours that the review found fault with.
void App::replayMistake(int by) {
    int g = replay_.game, s = replay_.step;
    for (;;) {
        s += by;
        while (g >= 0 && g < int(replay_.reviews.size()) && (s < 0 || s >= int(replay_.reviews[g].size()))) {
            g += by;
            if (g < 0 || g >= int(replay_.reviews.size())) break;
            s = by > 0 ? 0 : int(replay_.reviews[g].size()) - 1;
        }
        if (g < 0 || g >= int(replay_.reviews.size())) break;
        const StepReview& r = replay_.reviews[g][s];
        if (r.done && replay_.m.games[g].steps[s].side == 0 && verdict(r.error()) != Verdict::Fine) {
            replay_.game = g;
            replay_.step = s;
            replay_.moved = false;
            replay_.playing = false;
            replay_.note.clear();
            return;
        }
    }
    replay_.note = replay_.left ? L"None found so far in that direction." : L"No more mistakes in that direction.";
}

// From the timer: the replay goes on by itself, and the review is set to work when there is something to judge.
void App::reviewSome() {
    if (overlay_ == OvReplay && replay_.playing && GetTickCount64() - replay_.playedAt > 1100) {
        replay_.playedAt = GetTickCount64();
        replayMove(1);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (!reviewing_ && reviewWaiting()) {
        reviewing_ = true;
        SetTimer(hwnd_, TIMER_REVIEW, 10, nullptr);
    }
}

// What the board shows: the position before the roll, or after the play; the better play as arrows.
void App::replayView(View& v) {
    v.labelSide = 0;
    v.title = L"Replay";
    v.names[0] = wide(replay_.m.names[0]);
    v.names[1] = wide(replay_.m.names[1]);
    v.board = Board::initial();
    const RecStep* s = replayStep();
    if (!s) return;
    v.board = replay_.moved ? s->after : s->before;
    if (s->kind == RecStep::Play) {
        v.dice = s->roll.isDouble() ? std::vector<int>(4, s->roll.d1) : std::vector<int>{s->roll.d1, s->roll.d2};
        v.used.assign(v.dice.size(), false);
        v.diceSide = s->side;
    }
    const StepReview& r = replay_.reviews[replay_.game][replay_.step];
    if (!replay_.moved && r.done && !r.best.empty()) {
        v.hint = r.best;
        v.hintSide = s->side;
    }
}

void App::exportMat() {
    int left = 0;
    const std::string t = toMat(replay_.m, &left);
    if (t.empty()) {
        replay_.note = L"This match was joined in the middle, which a .mat file can't hold.";
        return;
    }
    std::wstring name = replay_.file.stem().wstring() + L".mat";
    wchar_t file[MAX_PATH] = L"";
    wchar_t test[MAX_PATH];
    if (GetEnvironmentVariableW(L"FIBSMASTER_TEST_MAT", test, MAX_PATH)) {
        wcscpy_s(file, test);
    } else {
        wcscpy_s(file, name.c_str());
        OPENFILENAMEW o{sizeof o};
        o.hwndOwner = hwnd_;
        o.lpstrFilter = L"Match file (*.mat)\0*.mat\0";
        o.lpstrDefExt = L"mat";
        o.lpstrFile = file;
        o.nMaxFile = MAX_PATH;
        o.lpstrTitle = L"Save the match";
        o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetSaveFileNameW(&o)) return;
    }
    replay_.note = !saveWhole(file, t) ? L"The file could not be saved there."
                   : left ? L"Saved, without " + std::to_wstring(left) + (left == 1 ? L" game" : L" games") + L" that was joined in the middle."
                          : L"Saved as " + std::filesystem::path(file).filename().wstring() + L".";
}

// ------------------------------------------------------------------ buttons and keys
D2D1_RECT_F App::matchesPage() const { return D2D1::RectF(std::min(board_.left, panel_.left) + 10, board_.top + 10, std::max(board_.right, panel_.right) - 10, board_.bottom - 10); }
int App::matchRows() const {
    const D2D1_RECT_F o = matchesPage();
    return std::max(1, int((o.bottom - o.top - 178) / 30));
}

void App::matchButtons(std::vector<Button>& out) {
    if (overlay_ == OvMatches) {
        const D2D1_RECT_F o = matchesPage();
        const int rows = matchRows();
        matchScroll_ = std::clamp(matchScroll_, 0, std::max(0, int(matches_.size()) - rows));
        for (int i = 0; i < rows && matchScroll_ + i < int(matches_.size()); ++i)
            out.push_back({BTN_MATCH + matchScroll_ + i, D2D1::RectF(o.left + 20, o.top + 96 + i * 30, o.right - 20, o.top + 124 + i * 30), L"", true, BtnStyle::Hidden});
        out.push_back({BTN_MATCHES_CLOSE, D2D1::RectF(o.left + 30, o.bottom - 58, o.left + 190, o.bottom - 20), L"Close (Esc)", true, BtnStyle::Overlay});
        return;
    }
    const float x = panel_.left + 14, r = panel_.right - 14, w = (r - x - 3 * 6) / 4, y = panel_.top + 280;
    const wchar_t* label[4] = {L"|<", L"<", L">", L">|"};
    for (int i = 0; i < 4; ++i)
        out.push_back({BTN_RP_FIRST + i, D2D1::RectF(x + i * (w + 6), y, x + i * (w + 6) + w, y + 32), label[i], true, BtnStyle::Overlay});
    const float h = (r - x - 8) / 2;
    auto chip = [&](int id, int col, int row, const wchar_t* t, bool on = false, bool enabled = true) {
        out.push_back({id, D2D1::RectF(x + col * (h + 8), y + 40 + row * 32, x + col * (h + 8) + h, y + 67 + row * 32), t, enabled, BtnStyle::Chip, on});
    };
    chip(BTN_RP_MISTAKE_BACK, 0, 0, L"Previous mistake");
    chip(BTN_RP_MISTAKE, 1, 0, L"Next mistake (M)");
    chip(BTN_RP_PLAY, 0, 1, replay_.playing ? L"Pause (Space)" : L"Play (Space)", replay_.playing);
    chip(BTN_RP_MAT, 1, 1, L"Save as .mat");
    out.push_back({BTN_RP_CLOSE, D2D1::RectF(x, panel_.bottom - 48, r, panel_.bottom - 12), replay_.back == OvQuiz ? L"Back to the quiz (Esc)" : L"Back to matches (Esc)", true, BtnStyle::Overlay});
}

bool App::matchButton(int id) {
    if (overlay_ == OvMatches && id >= BTN_MATCH) { openReplay(id - BTN_MATCH); return true; }
    replay_.note.clear();
    switch (id) {
        case BTN_MATCHES_CLOSE: overlay_ = OvNone; haveShown_ = false; return true;
        case BTN_RP_FIRST: replayGame(replay_.step || replay_.moved ? replay_.game : replay_.game - 1); return true;
        case BTN_RP_BACK: replay_.playing = false; replayMove(-1); return true;
        case BTN_RP_NEXT: replay_.playing = false; replayMove(1); return true;
        case BTN_RP_LAST:
            if (replay_.game + 1 < int(replay_.m.games.size())) replayGame(replay_.game + 1);
            else if (!replay_.m.games.empty()) {
                replay_.step = std::max(0, int(replay_.m.games[replay_.game].steps.size()) - 1);
                const RecStep* s = replayStep();
                replay_.moved = s && s->kind == RecStep::Play;
            }
            return true;
        case BTN_RP_MISTAKE: replayMistake(1); return true;
        case BTN_RP_MISTAKE_BACK: replayMistake(-1); return true;
        case BTN_RP_PLAY: replay_.playing = !replay_.playing; replay_.playedAt = 0; return true;
        case BTN_RP_MAT: exportMat(); return true;
        case BTN_RP_CLOSE:
            keepReplay();
            if (replay_.back == OvQuiz && !engineRests()) {
                overlay_ = OvQuiz;
                haveShown_ = false;
            } else openMatches();
            return true;
    }
    return false;
}

void App::matchKey(WPARAM vk) {
    if (overlay_ == OvMatches) {
        if (vk == VK_ESCAPE || vk == 'M') matchButton(BTN_MATCHES_CLOSE);
        else if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT) matchScroll_ += vk == VK_UP ? -1 : vk == VK_DOWN ? 1 : vk == VK_PRIOR ? -matchRows() : matchRows();
        else if (vk == VK_RETURN) openReplay(matchScroll_);
    } else {
        const int id = vk == VK_ESCAPE ? BTN_RP_CLOSE : vk == VK_LEFT ? BTN_RP_BACK : vk == VK_RIGHT ? BTN_RP_NEXT : vk == VK_HOME || vk == VK_UP ? BTN_RP_FIRST
                       : vk == VK_END || vk == VK_DOWN ? BTN_RP_LAST : vk == 'M' ? (GetKeyState(VK_SHIFT) < 0 ? BTN_RP_MISTAKE_BACK : BTN_RP_MISTAKE)
                       : vk == VK_SPACE ? BTN_RP_PLAY : 0;
        if (id) matchButton(id);
        else if (vk == 'E') setupFromReplay();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ drawing
void App::drawMatches() {
    const D2D1_RECT_F o = matchesPage();
    fillRect(o, kPage);
    const float x = o.left + 30, r = o.right - 20;
    text(L"Matches", D2D1::RectF(x, o.top + 22, r, o.top + 50), fmtBold_.Get(), kText);
    text(L"Click a match to play it through again and see its review. The last column is your performance (lower is better).", D2D1::RectF(x, o.top + 46, r, o.top + 66), fmtSmall_.Get(), kDim);
    const float w = r - x, c[] = {x, x + w * 0.19f, x + w * 0.42f, x + w * 0.54f, x + w * 0.66f, x + w * 0.91f};
    const wchar_t* head[] = {L"Date", L"Opponent", L"Length", L"Score", L"Result", L"Performance"};
    for (int i = 0; i < 6; ++i) text(head[i], D2D1::RectF(c[i], o.top + 74, r, o.top + 92), fmtTinyL_.Get(), kDim);
    if (matches_.empty())
        text(L"No matches yet. Every match you play is kept here from now on.", D2D1::RectF(x, o.top + 110, r, o.top + 132), fmtSmall_.Get(), kText);
    for (const Button& b : buttons_) {
        if (b.id < BTN_MATCH) { drawButton(b); continue; }
        const MatchRecord& m = matches_[b.id - BTN_MATCH].m;
        if ((b.id - BTN_MATCH) % 2 == 0) fillRect(b.r, rgb(0x1E2025));
        const float t = b.r.top + 5, d = b.r.bottom;
        const int a = m.score(0), z = m.score(1);
        const bool over = m.finished();
        text(dateText(m.time, L"%b %d, %Y  %H:%M"), D2D1::RectF(c[0], t, c[1], d), fmtSmall_.Get(), kText);
        text((m.fibs ? L"" : L"Local: ") + wide(m.names[1]), D2D1::RectF(c[1], t, c[2], d), fmtSmall_.Get(), kText);
        text(m.length ? std::to_wstring(m.length) + (m.length == 1 ? L" point" : L" points") : std::wstring(L"unlimited"), D2D1::RectF(c[2], t, c[3], d), fmtSmall_.Get(), kDim);
        text(std::to_wstring(a) + L" \u2013 " + std::to_wstring(z), D2D1::RectF(c[3], t, c[4], d), fmtSmall_.Get(), kText);
        std::wstring res = over ? (a > z ? L"Won" : L"Lost") : m.length ? L"Not finished" : L"Session";
        if (m.assisted) res += L", with suggestions";
        const SavedMatch& kept = matches_[b.id - BTN_MATCH];
        if (!kept.left && kept.sum[0].decisions) {
            wchar_t p[16];
            swprintf(p, 16, L"%.1f", kept.sum[0].rating());
            text(p, D2D1::RectF(c[5], t, r, d), fmtSmall_.Get(), kText);
        }
        text(res, D2D1::RectF(c[4], t, c[5], d), fmtSmall_.Get(), !over ? kDim : a > z ? rgb(0x7ED957) : rgb(0xFF6B6B));
    }
    const int more = int(matches_.size()) - matchScroll_ - matchRows();
    if (more > 0 || matchScroll_ > 0)
        text(std::to_wstring(matches_.size()) + L" matches: mouse wheel or arrow keys for the rest", D2D1::RectF(o.left + 206, o.bottom - 48, r, o.bottom - 28), fmtSmall_.Get(), kDim);
}

void App::drawReplayPanel() {
    fillRect(panel_, kPanel);
    const float x = panel_.left + 14, r = panel_.right - 14;
    float y = panel_.top + 12;
    const MatchRecord& m = replay_.m;
    if (m.games.empty()) return;
    const RecGame& g = m.games[replay_.game];
    const bool percent = m.length > 0;
    auto value = [&](double v, bool sign) {  // winning chances of the match, or points in unlimited play
        wchar_t b[32];
        if (percent) swprintf(b, 32, sign ? L"%+.1f%%" : L"%.1f%%", v * 100);
        else swprintf(b, 32, sign ? L"%+.2f" : L"%.2f", v);
        return std::wstring(b);
    };
    text((m.length ? L"Match to " + std::to_wstring(m.length) : std::wstring(L"Unlimited")) + L"  \u2022  " + dateText(m.time, L"%b %d, %Y"),
         D2D1::RectF(x, y, r, y + 22), fmtBold_.Get(), kText);
    y += 24;
    text(L"Game " + std::to_wstring(replay_.game + 1) + L" of " + std::to_wstring(m.games.size()) + (g.crawford ? L" (Crawford)" : L"") + L", step " +
             std::to_wstring(g.steps.empty() ? 0 : replay_.step + 1) + L" of " + std::to_wstring(g.steps.size()),
         D2D1::RectF(x, y, r, y + 18), fmtSmall_.Get(), kDim);
    y += 24;
    const RecStep* s = replayStep();
    for (int k = 0; k < 2; ++k) {
        if (s && s->side == k) fillRect(D2D1::RectF(x - 6, y - 2, r + 6, y + 24), rgb(0x4A4D55));
        drawChecker(x + 11, y + 11, k, 0, 9);
        text(view_.names[k], D2D1::RectF(x + 28, y + 2, r - 120, y + 22), fmtSmall_.Get(), kText);
        text(std::to_wstring(g.score[k]) + L" pts  \u2022  " + std::to_wstring(view_.board.pipCount(k)) + L" pips", D2D1::RectF(r - 118, y + 2, r, y + 22), fmtSmall_.Get(), kText);
        y += 28;
    }
    if (!s) {
        text(L"Nothing was played in this game.", D2D1::RectF(x, y, r, y + 20), fmtSmall_.Get(), kDim);
    } else {
        const int cube = s->kind == RecStep::Double ? s->cube * 2 : s->cube;
        text(L"Cube " + std::to_wstring(cube) + (s->owner < 0 ? L", centered" : L", owned by " + view_.names[s->owner]), D2D1::RectF(x, y, r, y + 18), fmtSmall_.Get(), kDim);
        y += 24;
        const float ds = 34;
        for (size_t i = 0; i < view_.dice.size(); ++i) {
            const float dx = x + i * (ds + 7);
            drawDie(D2D1::RectF(dx, y, dx + ds, y + ds), view_.dice[i], s->side, false);
        }
        const std::wstring who = view_.names[s->side];
        const wchar_t* did[] = {L"", L" doubles", L" takes", L" drops", L" resigns"};
        const std::wstring line = s->kind != RecStep::Play ? who + did[int(s->kind)] : s->moves.empty() ? std::wstring(L"No move") : wide(movesText(s->moves));
        text(line, D2D1::RectF(s->kind == RecStep::Play ? x + view_.dice.size() * (ds + 7) + 6 : x, y + 1, r, y + 38), fmtSmall_.Get(), kText);
        y += ds + 10;
        const StepReview& v = replay_.reviews[replay_.game][replay_.step];
        const float rowH = 18;
        auto say = [&](const std::wstring& t, D2D1_COLOR_F c, float lines = 1) {
            text(t, D2D1::RectF(x, y, r, y + rowH * lines), fmtSmall_.Get(), c);
            y += rowH * lines;
        };
        if (!v.done) {
            say(replay_.open ? L"No review yet: this match can still be resumed on FIBS." : engineRests() ? L"The review waits until your FIBS match is over." : gnubg::ready() ? L"Looking at this step..." : L"The engine is loading...", kDim, 2);
        } else {
            const Verdict vd = verdict(v.error());
            const std::wstring unit = percent ? L" winning chance" : L" points a game";
            if (s->kind == RecStep::Resign) say(L"Not judged.", kDim);
            else if (!v.decision && !v.cubeDecision) say(s->moves.empty() ? L"Nothing to decide." : L"The only play.", kDim);
            else {
                if (v.loss > 0.0005) {
                    say(std::wstring(vd != Verdict::Fine && v.loss >= v.cubeLoss ? verdictName(vd) : L"Close") + L": costs " + value(v.loss, false) + unit,
                        verdictColour(v.loss >= v.cubeLoss ? vd : Verdict::Fine));
                    const wchar_t* better[] = {L"", L"Better: no double yet", L"Better: drop", L"Better: take", L""};
                    say(s->kind == RecStep::Play ? L"Better: " + wide(movesText(v.best)) : std::wstring(better[int(s->kind)]), kText);
                } else if (s->kind != RecStep::Play || v.decision) say(L"The best choice.", rgb(0x7ED957));
                if (v.cubeLoss > 0.0005)
                    say(L"Doubling first: " + value(v.cubeLoss, true), verdictColour(v.cubeLoss > v.loss ? vd : Verdict::Fine));
            }
            if (s->kind == RecStep::Play && !s->opening) say(L"Luck of this roll: " + value(v.luck, true), kDim);
            if (v.plies > 2) say(L"Looked at with GNU " + std::to_wstring(v.plies) + L"-ply.", kDim);
            else if (deeperLeft() && v.loss + v.cubeLoss > 0.0005) say(L"Looking deeper (" + std::to_wstring(depth()) + L"-ply)...", kAmber);
        }
    }
    for (const Button& b : buttons_) drawButton(b);
    // the whole match
    y = panel_.top + 388;
    if (!replay_.note.empty()) text(replay_.note, D2D1::RectF(x, y - 6, r, y + 26), fmtSmall_.Get(), kAmber);
    y += 22;
    if (panel_.bottom - 54 - y < 58) return;
    int total = 0;
    for (const auto& v : replay_.reviews) total += int(v.size());
    text(L"Review", D2D1::RectF(x, y, r, y + 20), fmtBold_.Get(), kText);
    if (replay_.left && total)
        text(engineRests() ? L"waits" : std::to_wstring((total - replay_.left) * 100 / total) + L"%", D2D1::RectF(x + 58, y + 3, r, y + 20), fmtTinyL_.Get(), kAmber);
    else if (const int n = deeperLeft(); n && !engineRests())
        text(std::to_wstring(depth()) + L"-ply: " + std::to_wstring(n), D2D1::RectF(x + 58, y + 3, r, y + 20), fmtTinyL_.Get(), kAmber);
    const float a = x + (r - x) * 0.46f, b = x + (r - x) * 0.74f;
    text(view_.names[0], D2D1::RectF(a, y + 2, b - 4, y + 18), fmtTinyL_.Get(), kDim);
    text(view_.names[1], D2D1::RectF(b, y + 2, r, y + 18), fmtTinyL_.Get(), kDim);
    y += 22;
    auto row = [&](const std::wstring& t, const std::wstring& one, const std::wstring& two, D2D1_COLOR_F c) {
        if (y + 17 > panel_.bottom - 54) return;
        text(t, D2D1::RectF(x, y, a, y + 17), fmtSmall_.Get(), kDim);
        text(one, D2D1::RectF(a, y, b, y + 17), fmtSmall_.Get(), c);
        text(two, D2D1::RectF(b, y, r, y + 17), fmtSmall_.Get(), c);
        y += 18;
    };
    const SideReview *p = &replay_.sum[0], *q = &replay_.sum[1];
    auto num = [](int n) { return std::to_wstring(n); };
    auto average = [](const SideReview& v) {
        wchar_t t[24];
        swprintf(t, 24, L"%.1f", v.rating());
        return std::wstring(t);
    };
    for (Verdict v : {Verdict::Blunder, Verdict::Mistake, Verdict::Doubtful})
        row(v == Verdict::Doubtful ? L"Doubtful" : std::wstring(verdictName(v)) + L"s", num(p->count[int(v)]), num(q->count[int(v)]), verdictColour(v));
    row(L"Decisions", num(p->decisions), num(q->decisions), kText);
    row(L"Performance", average(*p), average(*q), kText);
    row(L"Luck", value(p->luck, true), value(q->luck, true), kText);
}
