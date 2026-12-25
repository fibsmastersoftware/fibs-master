// GNU 3-ply: asked of a second process (engine_helper), so nothing here waits for it. What GNU 2-ply says is on
// screen at once, and the deeper answer replaces it when it comes.
#include "core/bearoff.h"
#include "core/gnubg_engine.h"
#include "ui/app.h"

using namespace bg;

namespace {
constexpr double kClear = 0.01;  // points: a deeper look changes the suggestion on screen only for more than this
std::wstring plyName(int plies) { return std::to_wstring(plies) + L"-ply"; }
const std::wstring kChecking = L", checking ";  // + plyName
constexpr ULONGLONG kLongest = 20000;  // the computer plays its 2-ply choice when 3-ply takes longer than this
bool deeperWanted(const StepReview& v, int depth) { return v.done && v.plies < depth && v.loss + v.cubeLoss > 0.0005; }
}  // namespace

void App::setDeep(bool on) {
    deep_ = on;
    depthChanged();
}

void App::depthChanged() {
    hintKey_.clear();
    cubeHintKey_.clear();
    live_.cancel();
    second_.cancel();
}

// A job for the third process; one waiting is replaced, one being done is finished first (a tenth of a second or so).
void App::quickAsk(const std::string& task, std::function<void(const std::string&)> done) {
    quickNext_ = {task, std::move(done)};
    quickStep();
}

void App::quickStep() {
    std::string a;
    const bool got = quick_.answer(a);
    if (!quickNow_.task.empty() && !quick_.busy()) {
        const QuickJob job = std::move(quickNow_);
        quickNow_ = {};
        quickWarm_ = got;
        if (job.done) job.done(got ? a : "");
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (quickNow_.task.empty() && !quickNext_.task.empty()) {
        quickNow_ = std::move(quickNext_);
        quickNext_ = {};
        quick_.ask(quickNow_.task);  // (when that fails, the next look finds it not busy)
    }
    if (quickNow_.task.empty()) KillTimer(hwnd_, TIMER_QUICK);
    else SetTimer(hwnd_, TIMER_QUICK, 15, nullptr);
    if (!quick_.running()) quickWarm_ = false;
}

// For what is being played now: the computer's decision or a suggestion. The newest question replaces the one before.
void App::askLive(const std::string& task, std::function<void(const std::string&)> done) {
    if (task == liveTask_ && live_.busy()) return;
    liveTask_ = live_.ask(task) ? task : "";
    liveDone_ = std::move(done);
    liveSince_ = GetTickCount64();
}

// The computer's decision at Grandmaster. False: still thinking. True with an empty answer: no helper here, use 2-ply.
bool App::aiDeep(const std::string& task, std::string& answer) {
    answer.clear();
    if (aiTask_ == task) {
        answer.swap(aiAnswer_);
        aiTask_.clear();
        return true;
    }
    if (!live_.works()) return true;
    if (task == liveTask_ && live_.busy() && GetTickCount64() - liveSince_ > kLongest) {
        live_.cancel();
        return true;
    }
    askLive(task, [this, task](const std::string& a) {
        aiTask_ = task;
        aiAnswer_ = a;
    });
    return false;
}

bool App::aiThinking() const { return live_.busy() && aiLevel_ == AiLevel::Grandmaster && aiTurnNow() && !onlineView(); }

// Takes on the game's own timer: fetches answers, and looks for the next step worth a second look.
void App::deepStep() {
    quickStep();
    if (!engineSeen_ && gnubg::ready()) {  // loaded: a suggestion made without it is made again
        engineSeen_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    std::string a;
    if (live_.answer(a)) {
        const auto done = std::move(liveDone_);
        liveTask_.clear();
        if (done) done(a);
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (!liveTask_.empty() && !live_.busy()) {  // it failed: what 2-ply says stands
        liveTask_.clear();
        for (std::wstring* s : {&hintText_, &cubeHintText_})
            if (const size_t at = s->find(kChecking); at != std::wstring::npos) s->erase(at, kChecking.size() + 5);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    // the review and the position page: never while a FIBS match is on
    const bool review = depth() > 2 && overlay_ == OvReplay && !engineRests();
    const bool setup = depth() > 2 && overlay_ == OvSetup && setup_.asked && setup_.deeper && !engineRests();
    if (secondFor_ && !(secondFor_ == OvReplay ? review && replay_.file == secondFile_ : setup)) {
        second_.cancel();
        secondFor_ = 0;
    }
    if (second_.answer(a)) {
        if (secondFor_ == OvSetup) {
            PositionAdvice p;
            if (task::readPosition(a, p)) {
                setup_.advice = p;
                setup_.shown = 0;
                setup_.plies = depth();
            }
            setup_.deeper = false;
        } else if (secondFor_ == OvReplay) {
            const auto [g, s] = secondStep_;
            StepReview v;
            if (g < int(replay_.reviews.size()) && s < int(replay_.reviews[g].size()) && task::readStep(a, v)) {
                replay_.reviews[g][s] = v;
                const auto sum = sides(replay_.m, replay_.reviews);
                for (int i : {0, 1}) replay_.sum[i] = sum[i];
                for (SavedMatch& m : matches_)
                    if (m.file == replay_.file && !m.left) {
                        m.review = replay_.reviews;
                        reviewDone(m);
                    }
            }
        }
        secondFor_ = 0;
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (secondFor_ && !second_.busy()) {
        secondFor_ = 0;  // it failed: the 2-ply answer stays
        setup_.deeper = false;
    }
    if (secondFor_ || !second_.works() || !gnubg::ready()) return;
    if (setup) {
        if (second_.ask(task::position(setup_.p, depth()))) secondFor_ = OvSetup;
    } else if (review && !replay_.left) {
        // the step on screen first, then the others that seem to have cost something
        int g = replay_.game, s = replay_.step;
        const auto& r = replay_.reviews;
        if (!(g < int(r.size()) && s < int(r[g].size()) && deeperWanted(r[g][s], depth()))) {
            for (g = 0; g < int(r.size()); ++g) {
                for (s = 0; s < int(r[g].size()) && !deeperWanted(r[g][s], depth()); ++s) {}
                if (s < int(r[g].size())) break;
            }
            if (g == int(r.size())) return;
        }
        const RecGame& game = replay_.m.games[g];
        if (second_.ask(task::step(replay_.m, game, game.steps[s], depth()))) {
            secondFor_ = OvReplay;
            secondFile_ = replay_.file;
            secondStep_ = {g, s};
        }
    }
}

int App::deeperLeft() const {
    if (depth() == 2 || !second_.works()) return 0;
    int n = 0;
    for (const auto& g : replay_.reviews)
        for (const StepReview& v : g) n += deeperWanted(v, depth());
    return n;
}

// A cube decision for the score set last in the engine: the text for 2-ply now, and for 3-ply later.
std::wstring App::cubeAdviceText(bool take, const Board& b, int side) {
    auto words = [take](bool yes, bool tooGood, const std::wstring& who) {
        return L"Suggestion (" + who + (take ? yes ? L"): take the double." : L"): drop the double."
                                                      : yes ? L"): double." : tooGood ? L"): roll, too good to double." : L"): roll, don't double.");
    };
    bool yes = false, tooGood = false;
    if (take) yes = gnubg::shouldTake(b, side, 2);
    else {
        const gnubg::CubeAdvice a = gnubg::cubeAdvice(b, side, 2);
        yes = a.shouldDouble;
        tooGood = a.tooGood;
    }
    cubeYes_ = yes;
    if (depth() > 2)
        askLive(take ? task::take(b, side, depth()) : task::cube(b, side, depth()), [this, take, words, yes, tooGood, key = cubeHintKey_, who = L"GNU " + plyName(depth())](const std::string& a) {
            bool y = false, good = false;
            if (key == cubeHintKey_ && (take ? task::readTake(a, y) : task::readCube(a, y, good))) {
                cubeYes_ = y;
                cubeHintText_ = words(y, good, y == yes && good == tooGood ? who : who + L", updated");
            }
        });
    return words(yes, tooGood, depth() > 2 && live_.busy() ? L"GNU" + kChecking + plyName(depth()) : L"GNU");
}

void App::setHint(const std::vector<Move>& moves, const std::wstring& label) {
    if (&moves != &hintMoves_) hintMoves_ = moves;
    hintText_ = label;
    for (const Move& m : moves) {
        hintText_ += L"  ";
        hintText_ += m.from == kBar ? std::wstring(L"bar") : std::to_wstring(m.from);
        hintText_ += L"/";
        hintText_ += m.to == kOff ? std::wstring(L"off") : std::to_wstring(m.to);
        if (m.hit) hintText_ += L"*";
    }
}

// Recommended play for the turn being entered: GNU, or the exact best-play table in a pure bear-off. Computed once
// per turn (cached by position + roll).
void App::updateHint(const TurnState& ts) {
    const Roll r = ts.roll();
    const std::string key = ts.startBoard().serialize() + "|" + std::to_string(ts.side()) + std::to_string(r.d1) + std::to_string(r.d2) + (usingGnubg() ? "g" : "") +
                            "|" + std::to_string(match_.score(0)) + "-" + std::to_string(match_.score(1)) + "/" + std::to_string(match_.length()) + "x" + std::to_string(match_.cube());
    if (key == hintKey_) return;
    syncEngineMatch();
    hintKey_ = key;
    hintMoves_.clear();
    if (ts.noMoves()) {
        hintText_ = L"Suggestion: no legal move.";
        return;
    }
    const bool exact = isPureBearoff(ts.startBoard(), ts.side());
    const Board b = ts.startBoard();
    const int side = ts.side();
    const bool ask = !exact && usingGnubg() && quick_.works() && uniqueResults(b, side, r).size() > 1;
    if (ask && quickWarm_) {  // the window doesn't wait for it: the dice show at once, the arrows a moment later
        hintText_.clear();
        quickAsk(task::play(b, side, r, 2), [this, key, b, side, r](const std::string& a) {
            if (key != hintKey_) return;
            syncEngineMatch();
            std::vector<Move> moves;
            showHint(b, side, r, task::readPlay(a, moves) ? moves : recommendPlay(b, side, r).moves);
        });
        return;
    }
    if (ask) quickAsk(task::play(b, side, r, 2), nullptr);  // loads its engine for the turns to come
    showHint(b, side, r, recommendPlay(b, side, r).moves);
}

// Shows what 2-ply says and, if chosen, has 3-ply look too.
void App::showHint(const Board& b, int side, Roll r, const std::vector<Move>& moves) {
    const std::string key = hintKey_;
    const bool exact = isPureBearoff(b, side);
    setHint(moves, exact ? L"Suggestion (exact):" : usingGnubg() ? L"Suggestion (GNU):" : L"Suggestion:");
    if (depth() > 2 && !exact && usingGnubg() && uniqueResults(b, side, r).size() > 1)
        askLive(task::play(b, side, r, depth()), [this, key, who = L"Suggestion (GNU " + plyName(depth())](const std::string& a) {
            std::vector<Move> moves;
            double gain = 0;
            if (key != hintKey_) return;
            if (!task::readPlay(a, moves, &gain)) { setHint(hintMoves_, L"Suggestion (GNU):"); return; }
            // One steady suggestion: it changes only for a play that is clearly better, and never under a move already begun
            const TurnState* now = humanTurn();
            const bool change = gain >= kClear && now && now->played().empty();
            if (change) setHint(moves, who + L", updated):");
            else setHint(hintMoves_, gain >= kClear ? std::wstring(L"Suggestion (GNU):") : who + L"):");
        });
    if (depth() > 2 && live_.busy()) setHint(hintMoves_, L"Suggestion (GNU" + kChecking + plyName(depth()) + L"):");
}
