// Learning from one's own matches: the reviews are kept beside the matches and made in the background, the mistakes
// in them are listed and asked again as a quiz, and the Performance page shows how well each match was played.
// Nothing here runs while a match of ours is being played on FIBS.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <sstream>

#include "core/gnubg_engine.h"
#include "ui/app.h"
#include "ui/boards.h"

using namespace bg;

namespace {
const D2D1_COLOR_F kText = rgb(0xECECEC), kDim = rgb(0x9A9A9A), kPage = rgb(0x15161A), kPanel = rgb(0x383A40), kAmber = rgb(0xFFD54A),
                   kGood = rgb(0x7ED957), kBad = rgb(0xFF6B6B), kBlue = rgb(0x6FA8FF), kOrange = rgb(0xFF9F43);
constexpr int kLearned = 3;  // right answers in a row after which a position is not asked any more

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
std::filesystem::path reviewFile(std::filesystem::path match) { return match.replace_extension(L".review"); }
int stepsLeft(const MatchReview& r) {
    int n = 0;
    for (const auto& g : r) n += int(std::count_if(g.begin(), g.end(), [](const StepReview& v) { return !v.done; }));
    return n;
}
// in a match winning chances, in unlimited play points
std::wstring costText(double v, int length) {
    wchar_t b[40];
    if (length) swprintf(b, 40, L"%.1f%%", v * 100);
    else swprintf(b, 40, L"%.2f points", v);
    return b;
}
}  // namespace

// ------------------------------------------------------------------ the matches and their reviews
void App::loadMatches() {
    keepReplay();
    importMatches();
    std::vector<SavedMatch> old = std::move(matches_);
    matches_.clear();
    matchesStale_ = false;
    mistakesStale_ = true;
    std::error_code ec;
    for (const auto& dir : {accountDir() / L"matches", dataDir_ / L"matches"}) {
        for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (e.path().extension() != L".txt" || e.path().filename() == L"imported.txt") continue;
            // the match being played now is not for looking at
            if (online_.inMatch && recorder_.active() && e.path() == matchFile(true, recorder_.head().time, recorder_.head().names[1])) continue;
            SavedMatch s;
            s.file = e.path();
            s.stamp = std::filesystem::last_write_time(s.file, ec);
            const auto had = std::find_if(old.begin(), old.end(), [&](const SavedMatch& o) { return o.file == s.file && o.stamp == s.stamp && !o.open; });
            if (had != old.end()) { matches_.push_back(std::move(*had)); had->file.clear(); continue; }
            if (!parseRecord(readFile(s.file), s.m)) continue;
            if (!parseReview(readFile(reviewFile(s.file)), s.m, s.review)) {
                s.review.assign(s.m.games.size(), {});
                for (size_t g = 0; g < s.m.games.size(); ++g) s.review[g].resize(s.m.games[g].steps.size());
            }
            s.left = stepsLeft(s.review);
            s.sum = sides(s.m, s.review);
            matches_.push_back(std::move(s));
        }
        if (account_.empty()) break;  // (both are the same folder)
    }
    std::sort(matches_.begin(), matches_.end(), [](const SavedMatch& a, const SavedMatch& b) { return a.m.time > b.m.time; });
    // A FIBS match that was left can be resumed: until it is over, or a later one with the same player is, the engine
    // doesn't look at it. (An unlimited one is over when no game is running.)
    std::set<std::string> later;  // whoever a later match is over with
    for (SavedMatch& s : matches_) {
        const bool over = s.m.finished() || (s.m.length == 0 && !s.m.games.empty() && s.m.games.back().winner >= 0);
        s.open = s.m.fibs && !over && !later.count(s.m.names[1]);
        if (s.m.fibs && over) later.insert(s.m.names[1]);
        if (!s.open) continue;
        for (auto& g : s.review) g.assign(g.size(), {});
        s.left = 0;
        s.sum = {};
    }
}

void App::reviewDone(SavedMatch& s) {
    s.sum = sides(s.m, s.review);
    s.left = 0;
    mistakesStale_ = true;
    saveWhole(reviewFile(s.file), reviewText(s.review));
}

// What was judged on the replay page is kept.
void App::keepReplay() {
    if (!replay_.judged) return;
    replay_.judged = false;
    for (SavedMatch& s : matches_)
        if (s.file == replay_.file && s.left) {
            s.review = replay_.reviews;
            s.left = stepsLeft(s.review);
            if (!s.left) reviewDone(s);
        }
}

// Is there something to judge now? The match on the replay page first; the others while a page shows their results,
// or when nobody has touched the program for a while.
bool App::reviewWaiting() {
    if (engineRests() || !gnubg::ready()) return false;
    if (overlay_ == OvReplay) return replay_.left > 0;
    const bool page = overlay_ == OvMatches || overlay_ == OvMistakes || (overlay_ == OvFibsRecord && resultsPage_ == 2);
    if (!page && (overlay_ == OvQuiz || overlay_ == OvSetup || aiTurnNow() || GetTickCount64() - lastInput_ < 20000)) return false;
    if (matchesStale_) loadMatches();
    else keepReplay();
    return reviewsLeft() > 0;
}

int App::reviewsLeft() const {
    return int(std::count_if(matches_.begin(), matches_.end(), [](const SavedMatch& s) { return s.left > 0; }));
}

// A judged step goes to the match it belongs to, if that is still there and still waits for it.
void App::keepStep(const std::filesystem::path& file, int g, int s, const StepReview& v) {
    auto open = [&](const MatchReview& r) { return g < int(r.size()) && s < int(r[g].size()) && !r[g][s].done; };
    if (overlay_ == OvReplay) {
        if (replay_.file != file || !replay_.left || !open(replay_.reviews)) return;
        const RecStep& step = replay_.m.games[g].steps[s];
        replay_.reviews[g][s] = v;
        replay_.sum[step.side].add(step, v);
        replay_.judged = true;
        if (--replay_.left == 0) keepReplay();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    for (SavedMatch& m : matches_) {
        if (m.file != file || !m.left || !open(m.review)) continue;
        m.review[g][s] = v;
        if (!--m.left) reviewDone(m);
        if (overlay_ && (!m.left || m.left % 5 == 0)) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
}

// Has a step judged: by the third process, so the window stays quick, or here if that can't be.
void App::judge(const std::filesystem::path& file, const MatchRecord& m, const RecGame& game, int g, int s) {
    if (!quick_.works()) {
        keepStep(file, g, s, reviewStep(m, game, game.steps[s]));
        return;
    }
    quickAsk(task::step(m, game, game.steps[s], 2), [this, file, g, s](const std::string& a) {
        if (StepReview v; task::readStep(a, v)) keepStep(file, g, s, v);  // (else it is asked again)
    });
}

// From its own quick timer: one step at a time.
void App::reviewStepNow() {
    if (!quickNow_.task.empty() || !quickNext_.task.empty()) return;  // the step before is still being judged
    if (!reviewWaiting()) {
        KillTimer(hwnd_, TIMER_REVIEW);
        reviewing_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    auto firstOpen = [](const MatchReview& r, int& g, int& s) {
        for (g = 0; g < int(r.size()); ++g)
            for (s = 0; s < int(r[g].size()); ++s)
                if (!r[g][s].done) return true;
        return false;
    };
    int g = 0, s = 0;
    if (overlay_ == OvReplay) {
        g = replay_.game;
        s = replay_.step;
        const bool here = g < int(replay_.reviews.size()) && s < int(replay_.reviews[g].size()) && !replay_.reviews[g][s].done;
        if (!here && !firstOpen(replay_.reviews, g, s)) { replay_.left = 0; return; }
        const RecGame& game = replay_.m.games[g];
        judge(replay_.file, replay_.m, game, g, s);
        return;
    }
    for (SavedMatch& m : matches_) {
        if (!m.left) continue;
        if (firstOpen(m.review, g, s)) {
            judge(m.file, m.m, m.m.games[g], g, s);
        } else {
            m.left = 0;
            reviewDone(m);
        }
        return;
    }
}

// "3 matches still to be reviewed", for the pages that show results
std::wstring App::reviewsText() const {
    const int n = reviewsLeft();
    if (!n) return L"";
    const std::wstring t = std::to_wstring(n) + (n == 1 ? L" match" : L" matches") + L" still to be reviewed";
    if (engineRests()) return t + L": that waits until your FIBS match is over";
    for (const SavedMatch& s : matches_)
        if (s.left) {
            int all = 0;
            for (const auto& g : s.review) all += int(g.size());
            return t + L" (this one " + std::to_wstring(all ? (all - s.left) * 100 / all : 100) + L"%)";
        }
    return t;
}

// ------------------------------------------------------------------ the mistakes
void App::loadQuiz() {
    std::ifstream f(dataDir_ / L"quiz.txt");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream s(line);
        std::string key;
        Asked a;
        if (s >> key >> a.streak >> a.right >> a.wrong >> a.last) asked_[key] = a;
    }
}

void App::saveQuiz() {
    std::ostringstream s;
    for (const auto& [key, a] : asked_) s << key << ' ' << a.streak << ' ' << a.right << ' ' << a.wrong << ' ' << a.last << "\n";
    saveWhole(dataDir_ / L"quiz.txt", s.str());
}

const App::Asked& App::askedAbout(const std::string& key) const {
    static const Asked never;
    const auto it = asked_.find(key);
    return it == asked_.end() ? never : it->second;
}

// The player's own mistakes in every reviewed match, by the choices on the page.
void App::collectMistakes() {
    if (matchesStale_) loadMatches();
    if (!mistakesStale_) return;
    mistakesStale_ = false;
    mistakes_.clear();
    for (size_t i = 0; i < matches_.size(); ++i) {
        const SavedMatch& s = matches_[i];
        if (s.m.names[0] == "White" && !s.m.fibs) continue;  // two people on this PC: nobody knows who is who
        for (size_t g = 0; g < s.review.size(); ++g)
            for (size_t k = 0; k < s.review[g].size(); ++k) {
                const RecStep& step = s.m.games[g].steps[k];
                const StepReview& v = s.review[g][k];
                if (step.side != 0) continue;
                const Question q = questionAt(step, v);
                if (q == Question::None || (!mistakesMinor_ && verdict(v.error()) == Verdict::Doubtful)) continue;
                if ((mistakesKind_ == 1 && q != Question::Play) || (mistakesKind_ == 2 && q == Question::Play)) continue;
                if (q == Question::Play && autoBearoff_ && (isPureBearoff(step.before, 0) || (raceBear_ && isRace(step.before, 0) && !gammonRisk(step.before, 0)))) continue;  // the program plays those
                std::string key;
                for (wchar_t c : s.file.stem().wstring()) key += c < 128 ? char(c) : '?';
                key += ":" + std::to_string(g) + ":" + std::to_string(k);
                mistakes_.push_back({int(i), int(g), int(k), q, v.error(), key});
            }
    }
    if (mistakesWorst_) std::stable_sort(mistakes_.begin(), mistakes_.end(), [](const Mistake& a, const Mistake& b) { return a.error > b.error; });
}

void App::openMistakes() {
    matchesStale_ = true;
    mistakesStale_ = true;
    collectMistakes();
    mistakeScroll_ = 0;
    mistakesNote_.clear();
    overlay_ = OvMistakes;
}

// ------------------------------------------------------------------ the quiz
void App::startQuiz(int first) {
    if (engineRests()) { mistakesNote_ = L"The quiz waits until your FIBS match is over."; return; }
    if (!gnubg::ready()) { mistakesNote_ = L"The engine is loading. Try again in a moment."; return; }
    quiz_ = Quiz{};
    if (first >= 0) askQuiz(mistakes_[first]);
    else nextQuiz();
    if (quiz_.key.empty()) {
        mistakesNote_ = mistakes_.empty() ? L"There is nothing to ask yet." : L"You have learned all of these. Click one to try it again.";
        return;
    }
    overlay_ = OvQuiz;
}

void App::askQuiz(const Mistake& k) {
    const SavedMatch& s = matches_[k.match];
    quiz_.m = MatchRecord{};
    quiz_.m.length = s.m.length;
    quiz_.m.time = s.m.time;
    quiz_.m.names[1] = s.m.names[1];
    const RecGame& g = s.m.games[k.game];
    quiz_.game = RecGame{};
    for (int i : {0, 1}) quiz_.game.score[i] = g.score[i];
    quiz_.game.crawford = g.crawford;
    quiz_.step = g.steps[k.step];
    quiz_.review = s.review[k.game][k.step];
    quiz_.q = k.q;
    quiz_.key = k.key;
    quiz_.file = s.file;
    quiz_.at[0] = k.game;
    quiz_.at[1] = k.step;
    quiz_.ts = k.q == Question::Play ? TurnState(quiz_.step.before, 0, quiz_.step.roll) : TurnState();
    quiz_.answered = quiz_.right = quiz_.shown = false;
    quiz_.over = false;
    quiz_.seen.push_back(k.key);
    message_.clear();
    selected_ = k.q == Question::Play && quiz_.step.before.bar(0) ? kBar : -1;
    haveShown_ = false;
}

// The least known first, then the one not asked for the longest time, then the costliest.
void App::nextQuiz() {
    collectMistakes();
    const Mistake* best = nullptr;
    for (const Mistake& k : mistakes_) {
        const Asked& a = askedAbout(k.key);
        if (a.streak >= kLearned || std::find(quiz_.seen.begin(), quiz_.seen.end(), k.key) != quiz_.seen.end()) continue;
        if (best) {
            const Asked& b = askedAbout(best->key);
            if (std::make_tuple(b.streak, b.last, -best->error) <= std::make_tuple(a.streak, a.last, -k.error)) continue;
        }
        best = &k;
    }
    if (best) askQuiz(*best);
    else quiz_.over = true;
}

void App::answerQuiz(bool right, bool shown) {
    if (quiz_.answered) return;
    quiz_.answered = true;
    quiz_.right = right;
    quiz_.shown = shown;
    ++quiz_.asked;
    quiz_.good += right;
    Asked& a = asked_[quiz_.key];
    a.streak = right ? a.streak + 1 : 0;
    ++(right ? a.right : a.wrong);
    a.last = (long long)time(nullptr);
    saveQuiz();
    selected_ = -1;
    message_.clear();
}

bool App::quizButton(int id) {
    switch (id) {
        case BTN_QZ_UNDO:
            if (!quiz_.answered && quiz_.ts.undo()) selected_ = quiz_.ts.board().bar(0) ? kBar : -1;
            return true;
        case BTN_QZ_DONE: {
            if (quiz_.answered || quiz_.over) return true;
            if (!quiz_.ts.complete()) { message_ = L"You still have dice to play."; return true; }
            RecStep s = quiz_.step;
            s.moves = quiz_.ts.played();
            s.after = quiz_.ts.board();
            s.opening = true;  // (only the play counts here)
            quiz_.answer = reviewStep(quiz_.m, quiz_.game, s);
            answerQuiz(verdict(quiz_.answer.error()) == Verdict::Fine, false);
            return true;
        }
        case BTN_QZ_DOUBLE: answerQuiz(quiz_.step.kind == RecStep::Play, false); return true;  // (what was done in the match was wrong)
        case BTN_QZ_ROLL: answerQuiz(quiz_.step.kind == RecStep::Double, false); return true;
        case BTN_QZ_TAKE: answerQuiz(quiz_.step.kind == RecStep::Drop, false); return true;
        case BTN_QZ_DROP: answerQuiz(quiz_.step.kind == RecStep::Take, false); return true;
        case BTN_QZ_SHOW:
            quiz_.answer = quiz_.review;
            if (quiz_.q == Question::Play) quiz_.ts.reset();
            answerQuiz(false, true);
            return true;
        case BTN_QZ_NEXT: nextQuiz(); return true;
        case BTN_QZ_MATCH: openReplayAt(quiz_.file, quiz_.at[0], quiz_.at[1]); return true;
        case BTN_QZ_CLOSE:
            overlay_ = OvMistakes;
            mistakesNote_ = quiz_.asked ? std::to_wstring(quiz_.good) + L" of " + std::to_wstring(quiz_.asked) + L" right this time." : L"";
            selected_ = -1;
            message_.clear();
            haveShown_ = false;
            return true;
    }
    return false;
}

void App::quizKey(WPARAM vk) {
    int id = 0;
    if (vk == VK_ESCAPE) id = BTN_QZ_CLOSE;
    else if (vk == VK_RETURN || vk == VK_SPACE) id = quiz_.answered ? BTN_QZ_NEXT : quiz_.q == Question::Play ? BTN_QZ_DONE : 0;
    else
        for (const Button& b : buttons_)
            if (b.enabled && ((vk == 'U' && b.id == BTN_QZ_UNDO) || (vk == VK_BACK && b.id == BTN_QZ_UNDO) || (vk == 'D' && b.id == BTN_QZ_DOUBLE) ||
                              (vk == 'R' && b.id == BTN_QZ_ROLL) || (vk == 'T' && b.id == BTN_QZ_TAKE) || (vk == 'P' && b.id == BTN_QZ_DROP) ||
                              (vk == 'S' && b.id == BTN_QZ_SHOW) || (vk == 'N' && b.id == BTN_QZ_NEXT) || (vk == 'M' && b.id == BTN_QZ_MATCH)))
                id = b.id;
    if (id) quizButton(id);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::quizView(View& v) {
    v.labelSide = 0;
    v.names[0] = L"You";
    v.names[1] = wide(quiz_.m.names[1]);
    const bool play = quiz_.q == Question::Play;
    // your play stays on the board when it was right; else the position again, with the best play
    v.board = play && (!quiz_.answered || quiz_.right) ? quiz_.ts.board() : quiz_.step.before;
    if (!play) return;
    v.ts = quiz_.answered || quiz_.over ? nullptr : &quiz_.ts;
    const Roll r = quiz_.step.roll;
    v.dice = r.isDouble() ? std::vector<int>(4, r.d1) : std::vector<int>{r.d1, r.d2};
    v.used.assign(v.dice.size(), false);
    if (v.ts) {
        std::vector<int> left = v.ts->unusedDice();
        for (size_t i = 0; i < v.dice.size(); ++i) {
            const auto it = std::find(left.begin(), left.end(), v.dice[i]);
            if (it == left.end()) v.used[i] = true;
            else left.erase(it);
        }
    }
    if (quiz_.answered && !quiz_.right) {
        v.hint = quiz_.answer.best.empty() ? quiz_.review.best : quiz_.answer.best;
        v.hintSide = 0;
    }
}

// ------------------------------------------------------------------ buttons and keys
void App::studyButtons(std::vector<Button>& out) {
    if (overlay_ == OvMistakes) {
        collectMistakes();
        const D2D1_RECT_F o = matchesPage();
        const int rows = matchRows();
        mistakeScroll_ = std::clamp(mistakeScroll_, 0, std::max(0, int(mistakes_.size()) - rows));
        for (int i = 0; i < rows && mistakeScroll_ + i < int(mistakes_.size()); ++i)
            out.push_back({BTN_MISTAKE + mistakeScroll_ + i, D2D1::RectF(o.left + 20, o.top + 96 + i * 30, o.right - 20, o.top + 124 + i * 30), L"", true, BtnStyle::Hidden});
        float x = o.right - 20;
        auto chip = [&](int id, const wchar_t* t, float w, bool on) {
            x -= w;
            out.push_back({id, D2D1::RectF(x, o.top + 18, x + w - 8, o.top + 44), t, true, BtnStyle::Chip, on});
        };
        chip(BTN_MI_ORDER, L"Worst first", 100, mistakesWorst_);
        chip(BTN_MI_MINOR, L"Doubtful too", 112, mistakesMinor_);
        x -= 14;
        chip(BTN_MI_KIND + 2, L"Cube", 66, mistakesKind_ == 2);
        chip(BTN_MI_KIND + 1, L"Checker plays", 118, mistakesKind_ == 1);
        chip(BTN_MI_KIND, L"All", 54, mistakesKind_ == 0);
        out.push_back({BTN_MI_QUIZ, D2D1::RectF(o.left + 30, o.bottom - 58, o.left + 210, o.bottom - 20), L"Start the quiz (Q)", !mistakes_.empty() && !engineRests(), BtnStyle::Overlay});
        out.push_back({BTN_MI_CLOSE, D2D1::RectF(o.left + 222, o.bottom - 58, o.left + 352, o.bottom - 20), L"Close (Esc)", true, BtnStyle::Overlay});
        return;
    }
    const float x = panel_.left + 14, r = panel_.right - 14, w = (r - x - 10) / 2, y = panel_.top + 262;
    auto add = [&](int id, int col, int row, const wchar_t* t, bool on = true) {
        out.push_back({id, D2D1::RectF(x + col * (w + 10), y + row * 46, x + col * (w + 10) + w, y + row * 46 + 38), t, on, BtnStyle::Overlay});
    };
    if (quiz_.over) {
        // only the way back
    } else if (quiz_.answered) {
        out.push_back({BTN_QZ_NEXT, D2D1::RectF(x, y, r, y + 38), L"Next (Enter)", true, BtnStyle::Overlay});
    } else {
        if (quiz_.q == Question::Play) {
            add(BTN_QZ_UNDO, 0, 0, L"Undo (U)", !quiz_.ts.played().empty());
            add(BTN_QZ_DONE, 1, 0, L"Done (Enter)", quiz_.ts.complete());
        } else if (quiz_.q == Question::DoubleOrRoll) {
            add(BTN_QZ_ROLL, 0, 0, L"Just roll (R)");
            add(BTN_QZ_DOUBLE, 1, 0, L"Double (D)");
        } else {
            add(BTN_QZ_TAKE, 0, 0, L"Take (T)");
            add(BTN_QZ_DROP, 1, 0, L"Drop (P)");
        }
        out.push_back({BTN_QZ_SHOW, D2D1::RectF(x, y + 46, x + w, y + 73), L"Show me (S)", true, BtnStyle::Chip});
    }
    if (quiz_.answered && !quiz_.over)
        out.push_back({BTN_QZ_MATCH, D2D1::RectF(x, panel_.bottom - 82, r, panel_.bottom - 55), L"See it in the match (M)", true, BtnStyle::Chip});
    out.push_back({BTN_QZ_CLOSE, D2D1::RectF(x, panel_.bottom - 48, r, panel_.bottom - 12), L"Back to the list (Esc)", true, BtnStyle::Overlay});
}

bool App::studyButton(int id) {
    if (overlay_ == OvQuiz) return quizButton(id);
    if (overlay_ != OvMistakes) return false;
    if (id >= BTN_MISTAKE) { startQuiz(id - BTN_MISTAKE); return true; }
    mistakesNote_.clear();
    if (id == BTN_MI_QUIZ) { startQuiz(-1); return true; }
    if (id == BTN_MI_CLOSE) { overlay_ = OvNone; haveShown_ = false; return true; }
    if (id == BTN_MI_ORDER) mistakesWorst_ = !mistakesWorst_;
    else if (id == BTN_MI_MINOR) mistakesMinor_ = !mistakesMinor_;
    else if (id >= BTN_MI_KIND && id < BTN_MI_KIND + 3) mistakesKind_ = id - BTN_MI_KIND;
    else return false;
    mistakesStale_ = true;
    mistakeScroll_ = 0;
    return true;
}

void App::studyKey(WPARAM vk) {
    if (overlay_ == OvQuiz) { quizKey(vk); return; }
    if (vk == VK_ESCAPE) studyButton(BTN_MI_CLOSE);
    else if (vk == 'Q' || vk == VK_RETURN) studyButton(BTN_MI_QUIZ);
    else if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT) mistakeScroll_ += vk == VK_UP ? -1 : vk == VK_DOWN ? 1 : vk == VK_PRIOR ? -matchRows() : matchRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ drawing
void App::drawMistakes() {
    const D2D1_RECT_F o = matchesPage();
    fillRect(o, kPage);
    const float x = o.left + 30, r = o.right - 20;
    text(L"My mistakes", D2D1::RectF(x, o.top + 18, x + 200, o.top + 44), fmtBold_.Get(), kText);
    text(L"Found by the review in your matches. Click one, or start the quiz, to play it again.", D2D1::RectF(x, o.top + 48, r, o.top + 68), fmtSmall_.Get(), kDim);
    const float w = r - x, c[] = {x, x + w * 0.11f, x + w * 0.27f, x + w * 0.52f, x + w * 0.78f, x + w * 0.9f};
    const wchar_t* head[] = {L"Date", L"Opponent", L"You played", L"Better", L"Cost", L"Quiz"};
    for (int i = 0; i < 6; ++i) text(head[i], D2D1::RectF(c[i], o.top + 76, r, o.top + 94), fmtTinyL_.Get(), kDim);
    if (mistakes_.empty())
        text(matches_.empty()      ? L"No matches yet. Your mistakes are collected here once you have played some."
             : reviewsLeft() ? L"Nothing found yet: the review is still at work."
                                   : L"Nothing found with these choices.",
             D2D1::RectF(x, o.top + 110, r, o.top + 132), fmtSmall_.Get(), kText);
    for (const Button& b : buttons_) {
        if (b.id < BTN_MISTAKE) { drawButton(b); continue; }
        const int row = b.id - BTN_MISTAKE;
        const Mistake& k = mistakes_[row];
        const SavedMatch& s = matches_[k.match];
        const RecStep& step = s.m.games[k.game].steps[k.step];
        const StepReview& v = s.review[k.game][k.step];
        if (row % 2 == 0) fillRect(b.r, rgb(0x1E2025));
        const float t = b.r.top + 5, d = b.r.bottom;
        text(dateText(s.m.time, L"%b %d, %y"), D2D1::RectF(c[0], t, c[1], d), fmtSmall_.Get(), kDim);
        text((s.m.fibs ? L"" : L"Local: ") + wide(s.m.names[1]), D2D1::RectF(c[1], t, c[2] - 6, d), fmtSmall_.Get(), kText);
        std::wstring did, better;
        if (k.q == Question::Play) {
            did = std::to_wstring(step.roll.d1) + L"-" + std::to_wstring(step.roll.d2) + L":  " + wide(movesText(step.moves));
            better = wide(movesText(v.best));
        } else if (k.q == Question::DoubleOrRoll) {
            did = step.kind == RecStep::Double ? L"doubled" : L"rolled without doubling";
            better = step.kind == RecStep::Double ? L"no double" : L"double";
        } else {
            did = step.kind == RecStep::Take ? L"took a double" : L"dropped a double";
            better = step.kind == RecStep::Take ? L"drop" : L"take";
        }
        text(did, D2D1::RectF(c[2], t, c[3] - 6, d), fmtSmall_.Get(), kText);
        text(better, D2D1::RectF(c[3], t, c[4] - 6, d), fmtSmall_.Get(), kText);
        const Verdict vd = verdict(k.error);
        text(costText(std::max(v.loss, v.cubeLoss), s.m.length), D2D1::RectF(c[4], t, c[5], d), fmtSmall_.Get(), vd == Verdict::Blunder ? kBad : vd == Verdict::Mistake ? kOrange : kAmber);
        const Asked& a = askedAbout(k.key);
        if (a.right + a.wrong)
            text(a.streak >= kLearned ? std::wstring(L"learned") : std::to_wstring(a.right) + L" of " + std::to_wstring(a.right + a.wrong) + L" right",
                 D2D1::RectF(c[5], t, r, d), fmtSmall_.Get(), a.streak >= kLearned ? kGood : kDim);
    }
    const float nx = o.left + 366;
    const std::wstring left = reviewsText();
    text(!mistakesNote_.empty() ? mistakesNote_ : left, D2D1::RectF(nx, o.bottom - 58, r, o.bottom - 38), fmtSmall_.Get(), kAmber);
    if (!mistakes_.empty())
        text(std::to_wstring(mistakes_.size()) + (mistakes_.size() == 1 ? L" position" : L" positions") + (int(mistakes_.size()) > matchRows() ? L": mouse wheel or arrow keys for the rest" : L""),
             D2D1::RectF(nx, o.bottom - 38, r, o.bottom - 18), fmtSmall_.Get(), kDim);
}

void App::drawQuizPanel() {
    fillRect(panel_, kPanel);
    const float x = panel_.left + 14, r = panel_.right - 14;
    float y = panel_.top + 12;
    text(L"Quiz", D2D1::RectF(x, y, x + 100, y + 22), fmtBold_.Get(), kText);
    if (quiz_.asked) text(std::to_wstring(quiz_.good) + L" of " + std::to_wstring(quiz_.asked) + L" right", D2D1::RectF(r - 100, y + 2, r, y + 20), fmtSmall_.Get(), kDim);
    y += 26;
    for (const Button& b : buttons_) drawButton(b);
    if (quiz_.over) {
        paragraph(L"That was the last one for now. A position comes back until you have it right three times in a row.", D2D1::RectF(x, y, r, y + 80), fmtSmall_.Get(), kText);
        return;
    }
    paragraph(quiz_.m.names[1].empty() ? L"" : L"From your match with " + wide(quiz_.m.names[1]) + L", " + dateText(quiz_.m.time, L"%b %d, %Y"), D2D1::RectF(x, y, r, y + 34), fmtSmall_.Get(), kDim);
    y += 38;
    for (int k = 0; k < 2; ++k) {
        drawChecker(x + 11, y + 11, k, 0, 9);
        text(view_.names[k], D2D1::RectF(x + 28, y + 2, r - 120, y + 22), fmtSmall_.Get(), kText);
        text(std::to_wstring(quiz_.game.score[k]) + L" pts  \u2022  " + std::to_wstring(view_.board.pipCount(k)) + L" pips", D2D1::RectF(r - 118, y + 2, r, y + 22), fmtSmall_.Get(), kText);
        y += 26;
    }
    const RecStep& s = quiz_.step;
    text((quiz_.m.length ? L"Match to " + std::to_wstring(quiz_.m.length) : std::wstring(L"Unlimited")) + (quiz_.game.crawford ? L" (Crawford)" : L"") + L", cube " + std::to_wstring(s.cube) +
             (s.owner < 0 ? L" centered" : s.owner == 0 ? L", yours" : L", theirs"),
         D2D1::RectF(x, y, r, y + 18), fmtSmall_.Get(), kDim);
    y += 26;
    if (quiz_.q == Question::Play) {
        const float ds = 34;
        for (size_t i = 0; i < view_.dice.size(); ++i) drawDie(D2D1::RectF(x + i * (ds + 7), y, x + i * (ds + 7) + ds, y + ds), view_.dice[i], 0, view_.used[i]);
        y += ds + 8;
    }
    const std::wstring ask = quiz_.q == Question::Play ? L"What is your best play?" : quiz_.q == Question::DoubleOrRoll ? L"It is your turn. Double, or just roll?" : L"You are doubled. Take or drop?";
    paragraph(ask, D2D1::RectF(x, y, r, y + 36), fmtSmall_.Get(), kText);
    if (!quiz_.answered) {
        paragraph(message_, D2D1::RectF(x, panel_.top + 346, r, panel_.top + 390), fmtSmall_.Get(), kAmber);
        return;
    }
    y = panel_.top + 312;
    auto say = [&](const std::wstring& t, D2D1_COLOR_F c) { y += paragraph(t, D2D1::RectF(x, y, r, y + 60), fmtSmall_.Get(), c) + 4; };
    const double was = std::max(quiz_.review.loss, quiz_.review.cubeLoss);
    if (quiz_.right) say(L"Right!", kGood);
    else if (!quiz_.shown) say(L"Not this one.", kBad);
    if (quiz_.q == Question::Play) {
        if (!quiz_.shown && quiz_.answer.loss > 0.0005) say(L"Your play costs " + costText(quiz_.answer.loss, quiz_.m.length) + (quiz_.right ? L", close enough." : L"."), kText);
        const auto& best = quiz_.answer.best.empty() ? (quiz_.right ? quiz_.ts.played() : quiz_.review.best) : quiz_.answer.best;
        say(L"Best: " + wide(movesText(best)), kText);
        say(L"In the match you played " + wide(movesText(s.moves)) + L", which cost " + costText(was, quiz_.m.length) + L".", kDim);
    } else {
        const wchar_t* best = s.kind == RecStep::Play ? L"double" : s.kind == RecStep::Double ? L"just roll" : s.kind == RecStep::Take ? L"drop" : L"take";
        const wchar_t* did = s.kind == RecStep::Play ? L"rolled" : s.kind == RecStep::Double ? L"doubled" : s.kind == RecStep::Take ? L"took" : L"dropped";
        say(std::wstring(L"Best: ") + best, kText);
        say(std::wstring(L"In the match you ") + did + L", which cost " + costText(was, quiz_.m.length) + L".", kDim);
    }
    const Asked& a = askedAbout(quiz_.key);
    if (a.streak) say(a.streak >= kLearned ? std::wstring(L"Learned: it won't be asked again.") : std::to_wstring(a.streak) + L" in a row. Three and it is learned.", kDim);
}

// ------------------------------------------------------------------ how well each match was played
void App::drawPerformance(D2D1_RECT_F o) {
    if (matchesStale_) loadMatches();
    const float x = o.left + 24, r = o.right - 20;
    float y = o.top + 14;
    wchar_t buf[200];
    text(L"Performance", D2D1::RectF(x, y, x + 200, y + 28), fmtBold_.Get(), kText);
    y += 26;
    text(L"Points given up per decision, times 500, as the review sees it. Lower is better.", D2D1::RectF(x, y, r, y + 18), fmtSmall_.Get(), kDim);
    y += 28;
    // FIBS or the computer: two people sharing this PC are left out
    {
        const D2D1_RECT_F sw = D2D1::RectF(r - 220, y - 8, r, y + 12);
        resultsTab_[2] = sw;
        const float half = (sw.left + sw.right) / 2;
        for (int i : {0, 1}) {
            const D2D1_RECT_F h = i ? D2D1::RectF(half + 1, sw.top, sw.right, sw.bottom) : D2D1::RectF(sw.left, sw.top, half - 1, sw.bottom);
            fillRect(h, performanceLocal_ == (i == 1) ? rgb(0x2D6CDF) : rgb(0x2A2C32));
            text(i ? L"Computer (G)" : L"FIBS", h, fmtSmallCenter_.Get(), performanceLocal_ == (i == 1) ? rgb(0xFFFFFF) : kDim);
        }
    }
    std::vector<const SavedMatch*> list;  // oldest first
    for (auto it = matches_.rbegin(); it != matches_.rend(); ++it)
        if (!it->left && it->m.fibs != performanceLocal_ && it->m.assisted == assistedPage_ && it->sum[0].decisions > 0 && (it->m.fibs || it->m.names[0] != "White")) list.push_back(&*it);
    const std::wstring left = reviewsText();
    text(left, D2D1::RectF(x, y - 6, r - 230, y + 12), fmtSmall_.Get(), kAmber);
    y += 22;
    if (list.empty()) {
        text(left.empty() ? L"No reviewed matches here yet. Every match you play is reviewed once it is over." : L"The first results appear in a moment.",
             D2D1::RectF(x, y, r, y + 20), fmtSmall_.Get(), kText);
        return;
    }
    SideReview all, last, opp;
    const SavedMatch* best = nullptr;
    for (size_t i = 0; i < list.size(); ++i) {
        all += list[i]->sum[0];
        opp += list[i]->sum[1];
        if (i + 10 >= list.size()) last += list[i]->sum[0];
        if (list[i]->sum[0].decisions >= 20 && (!best || list[i]->sum[0].rating() < best->sum[0].rating())) best = list[i];
    }
    auto level = [](double v) { return v < 5 ? L"very strong" : v < 10 ? L"strong" : v < 15 ? L"solid" : v < 25 ? L"improving" : L"learning"; };
    struct Tile { std::wstring label, value, sub; };
    std::vector<Tile> tiles;
    auto num = [&](double v) { swprintf(buf, 200, L"%.1f", v); return std::wstring(buf); };
    const size_t lately = std::min<size_t>(10, list.size());
    tiles.push_back({lately == 1 ? std::wstring(L"Last match") : L"Last " + std::to_wstring(lately) + L" matches", num(last.rating()), level(last.rating())});
    tiles.push_back({L"All matches", num(all.rating()), std::to_wstring(list.size()) + (list.size() == 1 ? L" match, " : L" matches, ") + std::to_wstring(all.decisions) + L" decisions"});
    tiles.push_back({L"Best match", best ? num(best->sum[0].rating()) : L"\u2013", best ? L"against " + wide(best->m.names[1]) : std::wstring(L"from 20 decisions on")});
    const double share = all.error > 0 ? all.cubeError / all.error * 100 : 0;
    swprintf(buf, 200, L"%.0f%%", share);
    tiles.push_back({L"Lost with the cube", buf, L"the rest with the checkers"});
    swprintf(buf, 200, L"%.1f", double(all.count[3]) / list.size());
    tiles.push_back({L"Blunders per match", buf, std::to_wstring(all.count[3]) + L" in all"});
    tiles.push_back({performanceLocal_ ? L"The computer" : L"Your opponents", num(opp.rating()), L"in the same matches"});
    const float gap = 8, tw = (r - x - gap * (tiles.size() - 1)) / tiles.size();
    for (size_t i = 0; i < tiles.size(); ++i) {
        const float tx = x + i * (tw + gap);
        fillRect(D2D1::RectF(tx, y, tx + tw, y + 62), rgb(0x202227));
        text(tiles[i].label, D2D1::RectF(tx + 10, y + 5, tx + tw - 4, y + 21), fmtTinyL_.Get(), kDim);
        text(tiles[i].value, D2D1::RectF(tx + 10, y + 19, tx + tw - 4, y + 44), fmtBold_.Get(), kText);
        text(tiles[i].sub, D2D1::RectF(tx + 10, y + 43, tx + tw - 4, y + 60), fmtTinyL_.Get(), kDim);
    }
    y += 74;
    // ---- the chart: a dot for each match, a line for the last ten together
    const float cx0 = x + 44, cx1 = r;
    const size_t fit = std::max<size_t>(10, size_t((cx1 - cx0) / 6)), first = list.size() > fit ? list.size() - fit : 0, n = list.size() - first;
    const float barsH = 60, bot = o.bottom - 34 - barsH - 30, top = y + 24;
    std::vector<double> line10;
    double hi = 10;
    for (size_t i = first; i < list.size(); ++i) {
        SideReview s;
        for (size_t k = i + 1 > 10 ? i - 9 : 0; k <= i; ++k) s += list[k]->sum[0];
        line10.push_back(s.rating());
        hi = std::max({hi, s.rating() * 1.1, std::min(list[i]->sum[0].rating() * 1.05, 60.0)});
    }
    fillRect(D2D1::RectF(x, y + 8, x + 16, y + 11), kBlue);
    text(L"Last 10 matches together", D2D1::RectF(x + 22, y, x + 200, y + 18), fmtSmall_.Get(), kText);
    brush_->SetColor(kDim);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 212, y + 10), 3.5f, 3.5f), brush_.Get());
    text(L"Each match (green: won, red: lost). Higher up is better.", D2D1::RectF(x + 222, y, r, y + 18), fmtSmall_.Get(), kText);
    fillRect(D2D1::RectF(cx0, top, cx1, bot), rgb(0x1B1D22));
    auto py = [&](double v) { return float(top + std::min(v, hi) / hi * (bot - top)); };  // 0, perfect, at the top
    const double grid = hi > 40 ? 10 : hi > 16 ? 5 : 2;
    for (double v = 0; v <= hi; v += grid) {
        fillRect(D2D1::RectF(cx0, py(v), cx1, py(v) + 1), rgb(0x2C2F36));
        text(num(v).substr(0, num(v).find(L'.')), D2D1::RectF(x, py(v) - 8, cx0 - 6, py(v) + 8), fmtTinyR_.Get(), kDim);
    }
    const float step = (cx1 - cx0) / float(std::max<size_t>(n, 10));
    auto px = [&](size_t i) { return cx0 + step * (float(i) + 0.5f); };
    for (size_t i = 1; i < n; ++i) line(D2D1::Point2F(px(i - 1), py(line10[i - 1])), D2D1::Point2F(px(i), py(line10[i])), kBlue, 2);
    int most = 1;
    for (size_t i = 0; i < n; ++i) {
        const SavedMatch& s = *list[first + i];
        const bool over = s.m.finished(), won = s.m.score(0) > s.m.score(1);
        brush_->SetColor(!over ? kDim : won ? kGood : kBad);
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px(i), py(s.sum[0].rating())), 3.5f, 3.5f), brush_.Get());
        most = std::max(most, s.sum[0].count[2] + s.sum[0].count[3]);
    }
    // ---- blunders and mistakes
    text(L"Blunders (red) and mistakes (orange) in each match", D2D1::RectF(x, bot + 8, r, bot + 26), fmtSmall_.Get(), kText);
    const float bb = o.bottom - 30, bt = bb - barsH;
    fillRect(D2D1::RectF(cx0, bt, cx1, bb), rgb(0x1B1D22));
    text(std::to_wstring(most), D2D1::RectF(x, bt - 2, cx0 - 6, bt + 14), fmtTinyR_.Get(), kDim);
    const float bw = std::max(2.f, std::min(step * 0.7f, 26.f));
    for (size_t i = 0; i < n; ++i) {
        const auto& c = list[first + i]->sum[0].count;
        const float unit = (barsH - 4) / most, h3 = c[3] * unit, h2 = c[2] * unit;
        fillRect(D2D1::RectF(px(i) - bw / 2, bb - h3, px(i) + bw / 2, bb), kBad);
        fillRect(D2D1::RectF(px(i) - bw / 2, bb - h3 - h2, px(i) + bw / 2, bb - h3), kOrange);
    }
    text(L"Counts everything on your side of the board, also a bear-off or a forced move the program played for you.  Tab: next page. Esc: close.",
         D2D1::RectF(x, o.bottom - 24, r, o.bottom - 6), fmtTinyL_.Get(), kDim);
}
