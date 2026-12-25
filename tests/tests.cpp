// Core tests. Run: build\bgtests.exe   (exit code 0 = all passed)
#include <random>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "ui/sound.h"
#include "core/bearoff.h"
#include "core/dice.h"
#include "core/dice_stats.h"
#include "core/match.h"
#include "core/match_record.h"
#include "core/review.h"
#include "core/engine_task.h"
#include "net/fibs_recorder.h"
#include "core/records.h"
#include "core/fibs_record.h"
#include "core/gnubg_engine.h"
#include "core/rules.h"
#include "version.h"

using namespace bg;

static int g_fail = 0, g_checks = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_fail;                                                            \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                        \
    } while (0)

struct Test { const char* name; std::function<void()> fn; };
static std::vector<Test>& tests() { static std::vector<Test> t; return t; }
struct Reg { Reg(const char* n, std::function<void()> f) { tests().push_back({n, f}); } };
#define TEST(name) static void name(); static Reg reg_##name(#name, name); static void name()

// ---------- helpers ----------
struct FakeSource : ByteSource {
    std::vector<uint8_t> bytes; size_t i = 0;
    void fill(uint8_t* out, size_t n) override {
        for (size_t k = 0; k < n; ++k) out[k] = bytes[i++ % bytes.size()];
    }
};
struct FailingSource : ByteSource {
    void fill(uint8_t*, size_t) override { throw DiceFailure("simulated failure"); }
};

// Build a position: lists of {point, count} for each side; the rest are borne off.
static Board pos(std::vector<std::pair<int, int>> white, std::vector<std::pair<int, int>> black) {
    Board b;
    for (auto [pt, n] : white) b.p[0][pt] = int8_t(n);
    for (auto [pt, n] : black) b.p[1][pt] = int8_t(n);
    for (int s = 0; s < 2; ++s) b.p[s][kOff] = int8_t(kCheckers - b.onBoard(s));
    return b;
}

// ================= DICE =================
TEST(dice_mapping_is_exactly_uniform) {
    int faces[7] = {}, rejected = 0;
    for (int b = 0; b < 256; ++b) {
        int f = byteToFace(uint8_t(b));
        if (f == 0) ++rejected; else faces[f]++;
    }
    CHECK(rejected == 4);
    for (int f = 1; f <= 6; ++f) CHECK(faces[f] == 42);
    for (int b = 252; b < 256; ++b) CHECK(byteToFace(uint8_t(b)) == 0);
}

TEST(dice_rejects_high_bytes) {
    auto src = std::make_unique<FakeSource>();
    src->bytes = {255, 252, 0, 5, 253, 6, 251};
    Dice d(std::move(src));
    CHECK(d.rollDie() == 1);  // 255,252 skipped; 0 -> 1
    CHECK(d.rollDie() == 6);  // 5 -> 6
    CHECK(d.rollDie() == 1);  // 253 skipped; 6 -> 1
    CHECK(d.rollDie() == 6);  // 251 -> 6
}

TEST(dice_fail_closed) {
    bool threw = false;
    try { Dice d(std::make_unique<FailingSource>()); d.rollDie(); } catch (const DiceFailure&) { threw = true; }
    CHECK(threw);
    threw = false;
    auto src = std::make_unique<FakeSource>();
    src->bytes = {255};  // broken source that only yields rejected bytes
    try { Dice d(std::move(src)); d.rollDie(); } catch (const DiceFailure&) { threw = true; }
    CHECK(threw);
}

TEST(chi_square_pvalues_correct) {
    CHECK(std::fabs(chiSquareUpperTail(11.0705, 5) - 0.05) < 1e-4);
    CHECK(std::fabs(chiSquareUpperTail(66.6188, 35) - 0.001) < 2e-5);
    CHECK(std::fabs(chiSquareUpperTail(1.0, 1) - 0.3173) < 1e-4);
    CHECK(std::fabs(chiSquareUpperTail(49.8018, 35) - 0.05) < 1e-4);
}

// Statistical: a failure at p<1e-4 is retried once so a true fluke doesn't break the build.
static bool statisticalRun() {
    Dice d;
    DiceStats st;
    for (int i = 0; i < 3'000'000; ++i) st.recordRoll(i & 1, d.roll());
    uint64_t both[6];
    for (int f = 0; f < 6; ++f) both[f] = st.face[0][f] + st.face[1][f];
    ChiSquare a = chiSquareUniform(both, 6);
    ChiSquare p = chiSquareUniform(&st.pair[0][0], 36);
    ChiSquare h = chiSquareHomogeneity(st.face[0], st.face[1]);
    double dbl = double(st.doubles[0] + st.doubles[1]) / 3'000'000.0;
    std::printf("    faces p=%.4f  pairs p=%.4f  white-vs-black p=%.4f  doubles=%.4f%%\n", a.p, p.p, h.p, dbl * 100);
    // doubles: sd of proportion = sqrt(p(1-p)/n) ~ 0.000215; allow 5 sd
    return a.p > 1e-4 && p.p > 1e-4 && h.p > 1e-4 && std::fabs(dbl - 1.0 / 6) < 5 * 0.000215;
}
TEST(system_dice_statistically_uniform) {
    bool ok = statisticalRun();
    if (!ok) { std::printf("    borderline; re-running once\n"); ok = statisticalRun(); }
    CHECK(ok);
}

TEST(opening_roll_favors_nobody) {
    Dice d;
    const int N = 400'000;
    int whiteStarts = 0, ties = 0;
    for (int i = 0; i < N; ++i) {
        Match m(1);
        for (;;) {
            if (m.openingRoll(d.rollDie(), d.rollDie())) break;
            ++ties;
        }
        if (m.turn() == 0) ++whiteStarts;
    }
    double z = (whiteStarts - N / 2.0) / std::sqrt(N / 4.0);
    double tieRate = double(ties) / (N + ties);
    std::printf("    White started %d of %d (z=%.2f), tie rate %.4f (expected 0.1667)\n", whiteStarts, N, z, tieRate);
    CHECK(std::fabs(z) < 4.5);
    CHECK(std::fabs(tieRate - 1.0 / 6) < 0.005);
}

// ================= RULES =================
TEST(initial_position_valid) {
    Board b = Board::initial();
    CHECK(b.valid());
    CHECK(b.pipCount(0) == 167);
    CHECK(b.pipCount(1) == 167);
}

TEST(doubles_use_four_moves) {
    TurnState t(Board::initial(), 0, Roll{4, 4});
    CHECK(t.required() == 4);
}

TEST(must_use_both_dice_when_possible) {
    // White checker on 13; Black blocks White's 7. 6-5: 13/7 blocked, so must play 13/8/2.
    Board b = pos({{13, 1}}, {{18, 2}});  // Black's 18 == White's 7
    auto plays = legalPlays(b, 0, Roll{6, 5});
    CHECK(!plays.empty());
    for (auto& p : plays) {
        CHECK(p.moves.size() == 2);
        CHECK(p.result.p[0][2] == 1);
    }
}

TEST(must_play_higher_die_if_only_one_playable) {
    // White on 13. Black blocks White's 2 (Black's 23). 6-5: either die alone works but
    // neither continuation lands (7->2, 8->2 blocked). Must play the 6: 13/7.
    Board b = pos({{13, 1}}, {{23, 2}});
    auto plays = legalPlays(b, 0, Roll{5, 6});
    CHECK(plays.size() == 1);
    CHECK(plays[0].moves.size() == 1);
    CHECK(plays[0].moves[0].from == 13 && plays[0].moves[0].to == 7);
}

TEST(bar_must_enter_first_and_can_be_blocked) {
    // White on bar; Black holds all of White's 19..24 (Black's 1..6).
    Board b = pos({{kBar, 1}, {6, 5}}, {{1, 2}, {2, 2}, {3, 2}, {4, 2}, {5, 2}, {6, 2}});
    TurnState t(b, 0, Roll{6, 5});
    CHECK(t.required() == 0);
    CHECK(t.noMoves());
    // Open White's 20 (Black's 5): enter with the 5 only; then the 6 is legal from the board.
    Board b2 = pos({{kBar, 1}, {6, 5}}, {{1, 2}, {2, 2}, {3, 2}, {4, 2}, {6, 2}});
    auto plays = legalPlays(b2, 0, Roll{6, 5});
    for (auto& p : plays) CHECK(p.moves[0].from == kBar && p.moves[0].to == 20);
}

TEST(hitting_sends_to_bar) {
    Board b = pos({{13, 1}}, {{15, 1}});  // Black's 15 == White's 10
    TurnState t(b, 0, Roll{3, 1});
    CHECK(t.playPath(13, 10));
    CHECK(t.board().bar(1) == 1);
    CHECK(t.board().p[1][15] == 0);
    CHECK(t.board().valid());
}

TEST(bear_off_rules) {
    // Higher die bears off rearmost checker when nothing is behind it.
    Board b = pos({{3, 1}, {5, 1}}, {{24, 1}});
    auto plays = legalPlays(b, 0, Roll{6, 3});  // 6 bears off the 5, 3 bears off the 3
    bool found = false;
    for (auto& p : plays) if (p.result.off(0) == kCheckers) found = true;
    CHECK(found);
    // Cannot bear off with a checker outside home.
    Board c = pos({{7, 1}, {2, 1}}, {{24, 1}});
    for (auto& p : legalPlays(c, 0, Roll{2, 1})) CHECK(p.moves[0].to != kOff);

    // The higher die comes first, however the dice are named, unless only the lower one can go first
    const Board start = Board::initial();
    for (int hi = 2; hi <= 6; ++hi)
        for (int lo = 1; lo < hi; ++lo)
            for (Roll r : {Roll{hi, lo}, Roll{lo, hi}}) {
                const auto all = legalPlays(start, 0, r);
                for (const Play& p : all) {
                    const Play& first = *std::find_if(all.begin(), all.end(), [&](const Play& q) { return q.result == p.result; });
                    const bool can = std::any_of(all.begin(), all.end(), [&](const Play& q) { return q.result == p.result && q.moves[0].die == hi; });
                    CHECK(first.moves[0].die == (can ? hi : lo));
                }
            }
    Board bar = start;  // on the bar, and their 6 point is held: the 1 enters, then the 6
    --bar.p[0][24];
    ++bar.p[0][kBar];
    for (const Play& p : legalPlays(bar, 0, Roll{6, 1})) CHECK(p.moves[0].from == kBar && p.moves[0].die == 1 && p.moves[1].die == 6);
    // A 6 cannot bear off from the 3 while a checker is on the 5.
    std::vector<Move> ms;
    singleMoves(pos({{3, 1}, {5, 1}}, {{24, 1}}), 0, 6, ms);
    for (auto& m : ms) CHECK(m.from == 5);
}

TEST(combined_path_same_checker) {
    TurnState t(Board::initial(), 0, Roll{6, 5});
    auto paths = t.pathsFrom(24);
    bool to13 = false;
    for (auto& p : paths) if (p.to == 13 && p.moves.size() == 2) to13 = true;
    CHECK(to13);
    CHECK(t.playPath(24, 13));
    CHECK(t.complete());
    CHECK(t.undo());
    CHECK(!t.complete());
    CHECK(t.undo());
    CHECK(t.board() == Board::initial());
}

TEST(win_kinds) {
    CHECK(winKind(pos({}, {{6, 15}}), 0) == WinKind::Gammon);                 // Black none off
    CHECK(winKind(pos({}, {{6, 14}, {20, 1}}), 0) == WinKind::Backgammon);   // in White's home
    CHECK(winKind(pos({}, {{6, 14}, {kBar, 1}}), 0) == WinKind::Backgammon); // on bar
    Board s = pos({}, {{6, 1}});
    s.p[1][kOff] = 14;
    CHECK(winKind(s, 0) == WinKind::Single);
}

// Random games with real dice: every position stays valid and every game ends.
TEST(random_games_stay_valid) {
    Dice d;
    uint32_t lcg = 12345;  // only picks among legal plays; never used for dice
    int games = 0;
    for (int g = 0; g < 300; ++g) {
        Match m(0);
        while (!m.openingRoll(d.rollDie(), d.rollDie())) {}
        int turns = 0;
        while (m.phase() != Phase::GameOver && turns < 2000) {
            if (m.phase() == Phase::PreRoll) m.roll(d.roll());
            auto plays = legalPlays(m.turnState().startBoard(), m.turn(), m.turnState().roll());
            lcg = lcg * 1664525u + 1013904223u;
            const Play& p = plays[(lcg >> 8) % plays.size()];
            for (auto& mv : p.moves) CHECK(m.turnStateMut().playMove(mv));
            CHECK(m.board().valid());
            CHECK(m.commitTurn());
            ++turns;
        }
        CHECK(m.phase() == Phase::GameOver);
        ++games;
    }
    CHECK(games == 300);
}

// ================= MATCH =================
TEST(cube_take_and_drop) {
    Match m(0);
    while (!m.openingRoll(3, 1)) {}
    CHECK(m.turn() == 0);
    m.turnStateMut().playPath(8, 5);
    m.turnStateMut().playPath(6, 5);
    CHECK(m.commitTurn());
    CHECK(m.turn() == 1 && m.phase() == Phase::PreRoll);
    CHECK(m.canDouble());
    CHECK(m.offerDouble());
    CHECK(m.take());
    CHECK(m.cube() == 2 && m.cubeOwner() == 0);
    CHECK(!m.canDouble());  // Black no longer owns the cube
    CHECK(m.roll(Roll{2, 1}));
    while (!m.turnState().complete()) {
        auto ps = legalPlays(m.turnState().startBoard(), 1, Roll{2, 1});
        for (auto& mv : ps[0].moves) m.turnStateMut().playMove(mv);
    }
    CHECK(m.commitTurn());
    CHECK(m.canDouble());   // White owns it
    CHECK(m.offerDouble());
    CHECK(m.drop());
    CHECK(m.score(0) == 2 && m.phase() == Phase::GameOver);
}

TEST(crawford_rule) {
    Match m(3);
    while (!m.openingRoll(5, 2)) {}
    m.resign(1, WinKind::Gammon);  // White +2 -> 2-0, match point
    CHECK(m.score(0) == 2);
    CHECK(m.nextGame());
    CHECK(m.crawfordGame());
    while (!m.openingRoll(2, 1)) {}  // White starts with 2-1
    CHECK(m.turnStateMut().playPath(24, 23));
    CHECK(m.turnStateMut().playPath(13, 11));
    CHECK(m.commitTurn());
    CHECK(m.phase() == Phase::PreRoll && m.turn() == 1);
    CHECK(!m.canDouble());  // trailer may not double in the Crawford game
    m.resign(0, WinKind::Single);
    CHECK(m.score(1) == 1);
    CHECK(m.nextGame());
    CHECK(!m.crawfordGame());  // post-Crawford: cube is back
}

TEST(serialize_round_trip_mid_turn) {
    Match m(7);
    while (!m.openingRoll(6, 4)) {}
    CHECK(m.turnStateMut().playPath(24, 18));
    std::string s = m.serialize();
    Match r(1);
    CHECK(r.deserialize(s));
    CHECK(r.phase() == Phase::Moving);
    CHECK(r.turnState().roll().d1 == 6 && r.turnState().roll().d2 == 4);
    CHECK(r.turnState().played().size() == 1);
    CHECK(r.board() == m.board());
    CHECK(r.length() == 7);
    CHECK(r.serialize() == s);
    // and after the turn is committed
    CHECK(m.turnStateMut().playPath(24, 20));
    CHECK(m.commitTurn());
    std::string s2 = m.serialize();
    CHECK(r.deserialize(s2));
    CHECK(r.phase() == Phase::PreRoll && r.turn() == 1);
}

TEST(dice_stats_save_load) {
    DiceStats st;
    st.recordRoll(0, {3, 3});
    st.recordOpeningDie(1, 6);
    auto path = std::filesystem::temp_directory_path() / "fibsmaster_stats_test.txt";
    CHECK(st.save(path));
    DiceStats l;
    CHECK(l.load(path));
    CHECK(l.face[0][2] == 2 && l.face[1][5] == 1 && l.doubles[0] == 1 && l.pair[2][2] == 1);
    std::filesystem::remove(path);
}

// ================= AI =================
#include "core/ai.h"

TEST(ai_unique_results_match_rules_engine) {
    // Compare the fast generator with the reference generator on positions from real games.
    Dice d;
    int compared = 0;
    for (int g = 0; g < 40; ++g) {
        Match m(0);
        while (!m.openingRoll(d.rollDie(), d.rollDie())) {}
        for (int t = 0; t < 400 && m.phase() != Phase::GameOver; ++t) {
            if (m.phase() == Phase::PreRoll) m.roll(d.roll());
            const Board& b = m.turnState().startBoard();
            Roll r = m.turnState().roll();
            auto fast = uniqueResults(b, m.turn(), r);
            auto ref = legalPlays(b, m.turn(), r);
            std::vector<std::string> a, c;
            for (auto& x : fast) a.push_back(x.serialize());
            for (auto& p : ref) c.push_back(p.result.serialize());
            std::sort(a.begin(), a.end());
            std::sort(c.begin(), c.end());
            c.erase(std::unique(c.begin(), c.end()), c.end());
            CHECK(a == c);
            ++compared;
            Play p = choosePlay(b, m.turn(), r, AiLevel::Expert);
            for (auto& mv : p.moves) CHECK(m.turnStateMut().playMove(mv));
            CHECK(m.commitTurn());
        }
    }
    std::printf("    compared %d positions\n", compared);
}

static int playGame(Dice& d, AiLevel white, bool blackPlaysFirstLegal) {
    Match m(0);
    while (!m.openingRoll(d.rollDie(), d.rollDie())) {}
    for (int t = 0; t < 1000 && m.phase() != Phase::GameOver; ++t) {
        if (m.phase() == Phase::PreRoll) m.roll(d.roll());
        const Board& b = m.turnState().startBoard();
        Roll r = m.turnState().roll();
        Play p = (m.turn() == 1 && blackPlaysFirstLegal) ? legalPlays(b, 1, r)[0] : choosePlay(b, m.turn(), r, white);
        for (auto& mv : p.moves) m.turnStateMut().playMove(mv);
        m.commitTurn();
    }
    return m.lastResult().winner;
}

TEST(ai_beats_naive_player) {
    Dice d;
    int wins = 0;
    const int N = 200;
    for (int g = 0; g < N; ++g) wins += playGame(d, AiLevel::Expert, true) == 0;
    std::printf("    Expert AI won %d of %d against a naive player\n", wins, N);
    CHECK(wins > N * 0.65);
}


static int playLevels(Dice& d, AiLevel white, AiLevel black) {
    Match m(0);
    while (!m.openingRoll(d.rollDie(), d.rollDie())) {}
    for (int t = 0; t < 1000 && m.phase() != Phase::GameOver; ++t) {
        if (m.phase() == Phase::PreRoll) m.roll(d.roll());
        const Board& b = m.turnState().startBoard();
        Play p = choosePlay(b, m.turn(), m.turnState().roll(), m.turn() == 0 ? white : black);
        for (auto& mv : p.moves) m.turnStateMut().playMove(mv);
        m.commitTurn();
    }
    return m.lastResult().winner;
}

TEST(ai_levels_deterministic_and_ordered) {
    // Same position and roll -> same play, at every level (noise comes from a position hash).
    Board b = Board::initial();
    for (int l = 1; l <= kAiLevels; ++l)
        for (Roll r : {Roll{3, 1}, Roll{6, 5}, Roll{4, 4}}) {
            Play a = choosePlay(b, 0, r, AiLevel(l)), c = choosePlay(b, 0, r, AiLevel(l));
            CHECK(a.result == c.result);
        }
    // Beginner is clearly weaker than Expert (calibrated ~17% wins; allow a wide margin).
    Dice d;
    int wins = 0;
    const int N = 300;
    for (int g = 0; g < N; ++g) {
        bool beginnerWhite = g % 2 == 0;
        int w = playLevels(d, beginnerWhite ? AiLevel::Beginner : AiLevel::Expert,
                           beginnerWhite ? AiLevel::Expert : AiLevel::Beginner);
        wins += (w == 0) == beginnerWhite;
    }
    std::printf("    Beginner won %d of %d against Expert\n", wins, N);
    CHECK(wins < N * 0.35);
}

TEST(recommended_play_is_legal) {
    Dice d;
    Match m(0);
    while (!m.openingRoll(d.rollDie(), d.rollDie())) {}
    for (int t = 0; t < 60 && m.phase() != Phase::GameOver; ++t) {
        if (m.phase() == Phase::PreRoll) m.roll(d.roll());
        const Board& b = m.turnState().startBoard();
        Play p = recommendPlay(b, m.turn(), m.turnState().roll());
        bool legal = false;
        for (auto& l : legalPlays(b, m.turn(), m.turnState().roll())) legal |= l.result == p.result;
        CHECK(legal);
        for (auto& mv : p.moves) CHECK(m.turnStateMut().playMove(mv));
        CHECK(m.commitTurn());
    }
}

TEST(ai_cube_decisions_sane) {
    // Big race lead: double. Opponent far behind in a race: should drop.
    Match m(0);
    while (!m.openingRoll(3, 1)) {}
    Board b = pos({{3, 5}, {2, 5}, {1, 5}}, {{20, 5}, {19, 5}, {18, 5}});  // White ~30 pips, Black ~285
    CHECK(winProbability(b, 0) > 0.99);
    Board even = pos({{6, 5}, {5, 5}, {4, 5}}, {{6, 5}, {5, 5}, {4, 5}});
    double pe = winProbability(even, 0);
    CHECK(pe > 0.5 && pe < 0.8);
}

// ================= FIBS CLIP =================
#include "net/clip.h"

static const char* kSpecBoard =
    "board:You:someplayer:3:0:0:0:-2:0:0:0:0:5:0:3:0:0:0:-5:5:0:0:0:-3:0:-5:0:0:0:0:2:0:1:6:2:0:0:1:1:1:0:1:-1:0:25:0:0:0:0:2:0:0:0";

TEST(fibs_parse_board_from_spec) {
    fibs::BoardState bs;
    CHECK(fibs::parseBoard(kSpecBoard, bs));
    {   // damaged lines are no boards: a die of 9, 20 checkers on a point, a cube of 0
        const std::string good = kSpecBoard;
        auto with = [&](int field, const char* value) {
            size_t at = 0;
            for (int i = 0; i < field; ++i) at = good.find(':', at) + 1;
            return good.substr(0, at) + value + good.substr(good.find(':', at));
        };
        fibs::BoardState x;
        CHECK(fibs::parseBoard(with(33, "3"), x) && !fibs::parseBoard(with(33, "9"), x) && !fibs::parseBoard(with(10, "20"), x) && !fibs::parseBoard(with(37, "0"), x));
    }
    CHECK(bs.isOwnGame() && bs.opponent == "someplayer" && bs.matchLength == 3);
    CHECK(bs.turn == 1 && bs.colour == 1 && bs.myTurn());
    CHECK(bs.myDice[0] == 6 && bs.myDice[1] == 2);
    CHECK(bs.canMove == 2 && bs.cube == 1 && bs.mayDouble[0]);
    Board b = bs.toBoard();
    CHECK(b == Board::initial());  // the spec example is the starting position
    // Our engine and FIBS agree a 6-2 opening needs 2 checkers moved.
    TurnState t(b, 0, Roll{6, 2});
    CHECK(t.required() == bs.canMove);
    CHECK(t.playPath(24, 18));
    CHECK(t.playPath(13, 11));
    CHECK(fibs::moveCommand(bs, t.played()) == "move 24-18 13-11");
}

TEST(fibs_parse_board_other_direction) {
    // Same position seen by a player who is X and moves 1 -> 24.
    std::string s = "board:You:someplayer:5:1:2:0:-2:0:0:0:0:5:0:3:0:0:0:-5:5:0:0:0:-3:0:-5:0:0:0:0:2:0:-1:0:0:3:1:2:1:0:0:-1:1:25:0:0:0:0:0:0:0:0:0";
    fibs::BoardState bs;
    CHECK(fibs::parseBoard(s, bs));
    CHECK(bs.colour == -1 && bs.direction == 1 && bs.myTurn());
    Board b = bs.toBoard();
    CHECK(b.valid());
    CHECK(b == Board::initial());
    CHECK(bs.absPoint(24) == 1 && bs.absPoint(1) == 24);
    CHECK(fibs::moveCommand(bs, {Move{25, 20, 5, false}, Move{6, 0, 6, false}}) == "move bar-5 19-off");
}

TEST(fibs_split_glued_messages) {
    std::string glued = std::string(kSpecBoard) + "5 anotherplayer - - 0 0 1439.79 1262 410 1041251697 somehost.com - -";
    auto parts = fibs::splitGlued(glued);
    CHECK(parts.size() == 2);
    CHECK(parts[0] == kSpecBoard);
    CHECK(fibs::clipCode(parts[1]) == 5);
    auto p2 = fibs::splitGlued("someplayer accepts the double. The cube shows 2.13 anotherplayer Anybody for a 5 point match?");
    CHECK(p2.size() == 2 && p2[0] == "someplayer accepts the double. The cube shows 2." &&
          fibs::clipCode(p2[1]) == 13);
    CHECK(fibs::splitGlued(kSpecBoard).size() == 1);
}

TEST(fibs_parse_who_and_own_info) {
    fibs::WhoInfo w;
    CHECK(fibs::parseWho("5 someplayer mgnu_advanced - 0 0 1418.61 23 1914 1041272421 192.168.40.3 MacFIBS someplayer@somewhere.com", w));
    CHECK(w.name == "someplayer" && w.opponent == "mgnu_advanced" && w.watching.empty());
    CHECK(std::fabs(w.rating - 1418.61) < 1e-9 && w.experience == 23 && w.client == "MacFIBS");
    fibs::OwnInfo o;
    CHECK(fibs::parseOwnInfo("2 myself 1 1 0 0 0 0 1 1 2396 0 1 0 1 3457.85 0 0 0 0 0 Australia/Melbourne", o));
    CHECK(o.name == "myself" && o.autoboard && !o.automove && o.dbl && o.experience == 2396 && !o.ready);
    CHECK(std::fabs(o.rating - 3457.85) < 1e-9);
    CHECK(fibs::clipCode("12 someplayer Hello") == 12);
    CHECK(fibs::clipCode("1418 is not a code") == 0);
    CHECK(fibs::clipCode("You roll 3 and 4.") == 0);
}


// ================= AUTO BEAR-OFF =================
static std::vector<int> home(const Board& b, int side) {
    std::vector<int> h;
    for (int i = 1; i <= 6; ++i) h.push_back(b.p[side][i]);
    return h;
}

TEST(bearoff_detects_pure_race) {
    CHECK(isPureBearoff(pos({{6, 5}, {1, 10}}, {{6, 15}}), 0));          // Black is past White
    CHECK(!isPureBearoff(pos({{6, 5}, {1, 10}}, {{24, 1}, {6, 14}}), 0)); // Black's 24 == White's 1: contact
    CHECK(!isPureBearoff(pos({{7, 1}, {1, 14}}, {{6, 15}}), 0));          // not all home
    CHECK(!isPureBearoff(pos({{6, 5}}, {{kBar, 1}, {6, 14}}), 0));        // opponent on the bar
}

TEST(bearoff_best_table_values) {
    // Values from the exact study (tools/bearoff_results.txt)
    CHECK(std::fabs(bearoffExpectedRolls(pos({{6, 15}}, {{6, 15}}), 0) - 12.266) < 0.001);
    CHECK(std::fabs(bearoffExpectedRolls(pos({{5, 5}, {4, 5}, {3, 5}}, {{6, 15}}), 0) - 8.710) < 0.001);
    CHECK(std::fabs(bearoffExpectedRolls(pos({{1, 1}}, {{6, 15}}), 0) - 1.0) < 1e-6);
}

TEST(bearoff_usual_vs_gaps_choices) {
    // 6pt:2, 4pt:3; roll 2-1. Usual moves the highest checker; gaps fills the 2pt and 5pt.
    Board b = pos({{6, 2}, {4, 3}}, {{6, 15}});
    Play u = chooseBearoff(b, 0, Roll{2, 1}, BearoffMode::Usual);
    Play g = chooseBearoff(b, 0, Roll{1, 2}, BearoffMode::Gaps);
    CHECK((home(u.result, 0) == std::vector<int>{0, 0, 0, 4, 1, 0}));
    CHECK((home(g.result, 0) == std::vector<int>{0, 1, 0, 2, 1, 1}));
    // Bearing off takes priority when the die allows it
    Play o = chooseBearoff(pos({{6, 2}, {3, 1}}, {{6, 15}}), 0, Roll{3, 1}, BearoffMode::Usual);
    CHECK(o.result.off(0) == kCheckers - 2);
}

TEST(bearoff_from_the_race) {
    const Board far = pos({{9, 1}, {8, 1}, {6, 1}, {4, 1}}, {{6, 15}});
    CHECK(isRace(far, 0) && isRace(far, 1) && !isPureBearoff(far, 0) && !gammonRisk(far, 0));  // (some are off)
    CHECK(movesText(chooseBearoff(far, 0, Roll{3, 1}, BearoffMode::Usual).moves) == "9/6 8/7");  // least waste
    CHECK(movesText(chooseBearoff(far, 0, Roll{1, 3}, BearoffMode::Gaps).moves) == "9/6 6/5");   // the empty point (as 8/5 9/8)
    CHECK(!isRace(Board::initial(), 0));
    CHECK(!isRace(pos({{10, 15}}, {{16, 1}, {6, 14}}), 0) && isRace(pos({{10, 15}}, {{14, 1}, {6, 14}}), 0));  // (their 16 is our 9)
    CHECK(!isRace(pos({{6, 15}}, {{kBar, 1}, {1, 14}}), 0));
    CHECK(gammonRisk(pos({{12, 10}, {6, 5}}, {{2, 4}}), 0) && !gammonRisk(pos({{7, 2}, {6, 13}}, {{12, 5}, {6, 10}}), 0));
    // every roll of a race has a legal play, down to the end
    Dice d;
    for (int t = 0; t < 400; ++t) {
        Board b = pos({}, {{6, 15}});
        for (int k = 0; k < 15; ++k) ++b.p[0][1 + (d.rollDie() - 1) * 3];
        b.p[0][kOff] = 0;
        for (int n = 0; b.onBoard(0) && n < 200; ++n) {
            const Roll r = d.roll();
            const auto legal = legalPlays(b, 0, r);
            const Play p = chooseBearoff(b, 0, r, t % 2 ? BearoffMode::Usual : BearoffMode::Gaps);
            CHECK(std::any_of(legal.begin(), legal.end(), [&](const Play& q) { return q.result == p.result; }));
            CHECK(p.result.pipCount(0) < b.pipCount(0));
            b = p.result;
        }
        CHECK(b.off(0) == kCheckers);
    }
}

TEST(bearoff_best_never_worse_and_always_legal) {
    Dice d;
    int n = 0;
    for (int t = 0; t < 3000; ++t) {
        Board b = pos({}, {{6, 15}});
        int left = 1 + int(d.rollDie() + d.rollDie() + d.rollDie()) - 3 + int(d.rollDie() * 2);
        left = std::min(left, 15);
        for (int k = 0; k < left; ++k) ++b.p[0][d.rollDie()];
        b.p[0][kOff] = int8_t(kCheckers - b.onBoard(0));
        Roll r = d.roll();
        auto legal = legalPlays(b, 0, r);
        double eBest = 0, eOther[3] = {};
        for (int m = 1; m <= 3; ++m) {
            Play p = chooseBearoff(b, 0, r, BearoffMode(m));
            bool found = false;
            for (auto& l : legal) found |= l.result == p.result;
            CHECK(found);
            double e = bearoffExpectedRolls(p.result, 0);
            if (m == 3) eBest = e; else eOther[m] = e;
        }
        CHECK(eBest <= eOther[1] + 1e-6 && eBest <= eOther[2] + 1e-6);
        ++n;
    }
    CHECK(n == 3000);
}

int main() {
    for (auto& t : tests()) {
        int before = g_fail;
        std::printf("%-44s", t.name);
        std::fflush(stdout);
        std::printf("\n");
        t.fn();
        std::printf("    -> %s\n", g_fail == before ? "ok" : "FAILED");
    }
    std::printf("\n%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}

TEST(records_count_games_and_rate_matches) {
    Records r;
    GameResult g;
    g.winner = 0; g.points = 2; g.kind = WinKind::Gammon;
    r.recordGame(AiLevel::Casual, g);
    g.winner = 1; g.points = 4; g.kind = WinKind::Single; g.dropped = true;
    r.recordGame(AiLevel::Casual, g);
    g.winner = 1; g.points = 3; g.kind = WinKind::Backgammon; g.dropped = false;
    r.recordGame(AiLevel::Expert, g);
    const LevelRecord& c = r.level[int(AiLevel::Casual)];
    CHECK(c.gamesWon == 1 && c.gamesLost == 1 && c.gammonsWon == 1 && c.gammonsLost == 0);
    CHECK(c.pointsWon == 2 && c.pointsLost == 4);
    CHECK(r.level[int(AiLevel::Expert)].backgammonsLost == 1);
    CHECK(r.total().gamesLost == 2 && r.total().pointsLost == 7);

    // FIBS formula: equal ratings, 1-point match, new player (factor 5): +-4*0.5*5 = 10.
    Records e;
    e.rating = levelRating(AiLevel::Expert);
    e.recordMatch(AiLevel::Expert, 1, true);
    CHECK(std::fabs(e.rating - (1800 + 10)) < 1e-9 && e.experience == 1);
    CHECK(e.level[int(AiLevel::Expert)].matchesWon == 1);
    // Beating a much weaker level gains little; losing to it costs a lot.
    Records w, l;
    w.experience = l.experience = 1000;  // factor 1
    w.recordMatch(AiLevel::Beginner, 5, true);
    l.recordMatch(AiLevel::Beginner, 5, false);
    CHECK(w.rating > 1500 && w.rating - 1500 < 0.6);
    CHECK(1500 - l.rating > 8.0 && 1500 - l.rating < 9.0);
    CHECK(std::fabs(fibsUpsetProbability(0, 7) - 0.5) < 1e-12);
    // levels are ordered
    for (int i = 1; i < kAiLevels; ++i) CHECK(levelRating(AiLevel(i)) < levelRating(AiLevel(i + 1)));

    Records back;
    CHECK(back.deserialize(r.serialize()));
    CHECK(back.serialize() == r.serialize());
    CHECK(!back.deserialize("garbage"));
}

TEST(forced_play_detection) {
    Play p;
    // Opening position, 6-5: several different plays -> not forced.
    CHECK(!forcedPlay(Board::initial(), 0, Roll{6, 5}, p));
    // A single White checker left.
    Board b{};
    b.p[0][3] = 1;
    b.p[0][kOff] = 14;
    b.p[1][24] = 15;
    CHECK(forcedPlay(b, 0, Roll{6, 5}, p));  // bears off with the 6, the 5 is unused
    CHECK(p.moves.size() == 1 && p.result.off(0) == 15);
    b.p[0][3] = 0; b.p[0][10] = 1; b.p[0][kOff] = 14;
    CHECK(forcedPlay(b, 0, Roll{2, 1}, p));  // 10/8/7 or 10/9/7: same position
    CHECK(p.result.p[0][7] == 1);
    b.p[0][kOff] = 13; b.p[0][20] = 1;      // two checkers: 2-1 has several plays
    CHECK(!forcedPlay(b, 0, Roll{2, 1}, p));
}

// GNU Backgammon evaluator: loads the networks and plays standard opening moves.
TEST(gnubg_engine_opening_moves) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) {
        std::printf("  (skipped: %s not found)\n", GNUBG_WEIGHTS_FOR_TESTS);
        return;
    }
    gnubg::Eval e = gnubg::evaluate(Board::initial(), 0, 0);
    CHECK(e.win > 0.45f && e.win < 0.58f);  // on roll at the start: a little better than even
    auto movesOf = [](const Play& p) {
        std::vector<std::pair<int, int>> v;
        for (const Move& m : p.moves) v.push_back({m.from, m.to});
        std::sort(v.begin(), v.end());
        return v;
    };
    using V = std::vector<std::pair<int, int>>;
    // 3-1: 8/5 6/5   6-1: 13/7 8/7   (standard openings)
    CHECK(movesOf(gnubg::bestPlay(Board::initial(), 0, Roll{3, 1}, 0)) == (V{{6, 5}, {8, 5}}));
    CHECK(movesOf(gnubg::bestPlay(Board::initial(), 0, Roll{6, 1}, 0)) == (V{{8, 7}, {13, 7}}));
    CHECK(movesOf(gnubg::bestPlay(Board::initial(), 1, Roll{3, 1}, 1)) == (V{{6, 5}, {8, 5}}));
}

// Accepting a resignation in a match: by match winning chances, not points.
TEST(gnubg_resignation_match) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    // closed out: the opponent (side 1) has 2 on the bar against our closed board, a gammon likely
    Board c = Board::empty();
    for (int q = 1; q <= 6; ++q) c.p[0][q] = 2;
    c.p[0][8] = 3;
    c.p[1][kBar] = 2; c.p[1][24] = 1; c.p[1][6] = 5; c.p[1][7] = 4; c.p[1][8] = 3;
    gnubg::MatchContext m;
    m.length = 7;
    // we are 1-away (post-Crawford for them): a single resignation wins the match: accept
    m.away[0] = 1; m.away[1] = 5;
    gnubg::setMatch(m);
    gnubg::ResignAdvice a = gnubg::resignationAdvice(c, 0, 1, 1, 2);
    CHECK(a.accept && a.mwcAccept == 1.0);
    // 2-away each: the single leaves us 1-away, the gammon we are likely to win takes the match: reject
    m.away[0] = 2; m.away[1] = 2;
    gnubg::setMatch(m);
    a = gnubg::resignationAdvice(c, 0, 1, 1, 2);
    CHECK(!a.accept && a.mwcPlayOn > a.mwcAccept);
    // ... but a gammon resignation (2 points) wins the match: accept
    CHECK(gnubg::resignationAdvice(c, 0, 1, 2, 2).accept);
    // opening position at 7-7: a free point is better than an even game: accept
    m.away[0] = m.away[1] = 7;
    gnubg::setMatch(m);
    a = gnubg::resignationAdvice(Board::initial(), 0, 1, 1, 2);
    CHECK(a.accept && a.mwcAccept > 0.5 && a.mwcPlayOn > 0.4 && a.mwcPlayOn < 0.6);
}

// Our own resignations at match play: by match winning chances, not money gammon odds.
TEST(gnubg_resign_offer) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    gnubg::MatchContext m;
    m.length = 7;
    // a dead race: our 5 checkers on the 6-point can't all come off in one roll, and the
    // opponent's last checker comes off next turn - lost, no gammon: resign a single at any score
    Board r = Board::empty();
    r.p[0][6] = 5; r.p[0][kOff] = 10;
    r.p[1][1] = 1; r.p[1][kOff] = 14;
    m.away[0] = m.away[1] = 7;
    gnubg::setMatch(m);
    gnubg::ResignOffer o = gnubg::resignOffer(r, 0, 2);
    CHECK(o.kind == 1);
    // closed out, a gammon likely, 2-away each: the single leaves the opponent 1-away, the gammon
    // ends the match - resigning the single is far better than playing on
    // (all of theirs home on a closed board, three of ours on the bar)
    Board c = Board::empty();
    for (int q = 1; q <= 6; ++q) c.p[1][q] = q <= 3 ? 3 : 2;
    c.p[0][kBar] = 3;
    for (int q = 13; q <= 18; ++q) c.p[0][q] = 2;
    m.away[0] = m.away[1] = 2;
    gnubg::setMatch(m);
    o = gnubg::resignOffer(c, 0, 2);
    CHECK(o.kind == 1 && o.mwcResign > o.mwcPlayOn + 0.1);
    // double match point: any resignation loses the match, so play on while any chance is left
    m.away[0] = m.away[1] = 1;
    gnubg::setMatch(m);
    o = gnubg::resignOffer(c, 0, 2);
    CHECK(o.mwcResign == 0.0 && (o.kind == 0) == (o.mwcPlayOn > 0.001));
    // the opening position is a live game: never resign
    m.away[0] = m.away[1] = 7;
    gnubg::setMatch(m);
    CHECK(gnubg::resignOffer(Board::initial(), 0, 2).kind == 0);
}

// The Kazaross XG2 match equity table can be switched in and back out.
TEST(gnubg_met_switch) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    double before = gnubg::metProb(1, 2);
    gnubg::useMet(1);
    CHECK(std::fabs(gnubg::metProb(1, 2) - 0.67736) < 1e-4);
    CHECK(std::fabs(gnubg::metProb(5, 5) - 0.5) < 1e-4);
    gnubg::useMet(0);
    CHECK(std::fabs(gnubg::metProb(1, 2) - before) < 1e-6);
}

// GNU match play: cube decisions and match-aware moves.
TEST(gnubg_match_cube_decisions) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    gnubg::MatchContext m;
    m.length = 7;
    m.away[0] = m.away[1] = 7;
    gnubg::setMatch(m);
    // opening position: no double, take
    gnubg::CubeAdvice a = gnubg::cubeAdvice(Board::initial(), 0, 0);
    CHECK(!a.shouldDouble && !a.tooGood && a.opponentShouldTake);
    // race, 23 pips against 65 with us on roll: double, and the opponent should pass
    Board r = Board::empty();
    r.p[0][3] = 3; r.p[0][2] = 4; r.p[0][1] = 6; r.p[0][kOff] = 2;
    r.p[1][6] = 4; r.p[1][5] = 4; r.p[1][4] = 3; r.p[1][3] = 2; r.p[1][2] = 1; r.p[1][1] = 1;
    a = gnubg::cubeAdvice(r, 0, 0);
    CHECK(a.shouldDouble && !a.opponentShouldTake);
    CHECK(!gnubg::shouldTake(r, 0, 0));
    // the same race seen from the other side: side 1 on roll and far behind must not double
    a = gnubg::cubeAdvice(r, 1, 0);
    CHECK(!a.shouldDouble);
    // closed out with a gammon likely: too good to double
    Board c = Board::empty();
    for (int q = 1; q <= 6; ++q) c.p[0][q] = 2;
    c.p[0][8] = 3;
    c.p[1][kBar] = 2; c.p[1][24] = 1; c.p[1][6] = 5; c.p[1][7] = 4; c.p[1][8] = 3;
    a = gnubg::cubeAdvice(c, 0, 0);
    CHECK(a.tooGood && !a.shouldDouble);
    // unlimited play (setLongMatch): the same clear cases, and only the cube's owner may redouble
    gnubg::setLongMatch(-1);
    a = gnubg::cubeAdvice(Board::initial(), 0, 2);
    CHECK(!a.shouldDouble && !a.tooGood && gnubg::shouldTake(Board::initial(), 1, 2));
    CHECK(gnubg::cubeAdvice(r, 0, 2).shouldDouble && !gnubg::shouldTake(r, 0, 2));
    CHECK(gnubg::cubeAdvice(c, 0, 2).tooGood);
    gnubg::setLongMatch(1);
    CHECK(!gnubg::cubeAdvice(r, 0, 2).shouldDouble);
    gnubg::setLongMatch(0);
    CHECK(gnubg::cubeAdvice(r, 0, 2).shouldDouble && !gnubg::shouldTake(r, 0, 2));
    gnubg::setMatch(m);
    // match-aware moves still play the standard openings
    auto from = [](const Play& p) {
        std::vector<std::pair<int, int>> v;
        for (const Move& mv : p.moves) v.push_back({mv.from, mv.to});
        std::sort(v.begin(), v.end());
        return v;
    };
    CHECK(from(gnubg::bestPlay(Board::initial(), 0, Roll{3, 1}, 0)) == (std::vector<std::pair<int, int>>{{6, 5}, {8, 5}}));
    CHECK(from(gnubg::bestPlay(Board::initial(), 1, Roll{3, 1}, 0)) == (std::vector<std::pair<int, int>>{{6, 5}, {8, 5}}));
    gnubg::setMoney();
}

TEST(fibs_record_computer_players) {
    FibsRecord r;
    r.addMatch("carl", true, true);
    r.addMatch("carl", true, false);
    r.addMatch("alice", false, true);
    r.computers.insert("carl");  // FIBS listed carl's client as computer_player
    CHECK(r.kindOf("carl") == PlayerKind::Computer && r.kindOf("alice") == PlayerKind::Person && r.kindOf("GammonBot_II") == PlayerKind::Bot);
    {   // the client of the last time counts: nobody is stuck, and no client changes nothing
        FibsRecord k = r;
        k.noteClient("carl", kPersonClient);
        CHECK(k.kindOf("carl") == PlayerKind::Person);
        k.noteClient("alice", "pybot");
        k.noteClient("alice", "-");
        CHECK(k.kindOf("alice") == PlayerKind::Bot);
        k.noteClient("carl", "computer_player");
        k.addGame("bots", false, true, 1);  // a player with that name is still a player
        FibsRecord back;
        CHECK(back.deserialize(k.serialize()) && back.kindOf("alice") == PlayerKind::Bot && back.kindOf("carl") == PlayerKind::Computer &&
              back.byName["bots"][0].gamesWon == 1);
    }
    // stored and read back; the computers line comes last
    std::string s = r.serialize();
    CHECK(s.rfind("computers carl\n") == s.size() - std::string("computers carl\n").size());
    FibsRecord b;
    CHECK(b.deserialize(s) && b.computers.count("carl") && b.byName.size() == 2);
    // gammons: counted, stored on their own lines, read back
    r.addGame("carl", true, true, 2, 2);
    r.addGame("carl", true, false, 3, 3);
    r.addGame("carl", true, true, 1, 1);
    r.addGame("carl", true, true, 4, 0);  // unknown kind: not in the gammon base
    std::string g = r.serialize();
    FibsRecord gb;
    CHECK(gb.deserialize(g));
    const ResultCount& gc = gb.byName["carl"][1];
    CHECK(gc.gammonGames == 3 && gc.gammonsWon == 1 && gc.backgammonsLost == 1 && gc.gamesWon == 3 && gc.matchesWon == 1);
    // rating points per opponent: stored and read back
    r.addRating("carl", true, 6.95);
    r.addRating("carl", true, -3.64);
    FibsRecord rb;
    CHECK(rb.deserialize(r.serialize()));
    CHECK(rb.byName["carl"][1].ratedMatches == 2 && std::fabs(rb.byName["carl"][1].ratingPoints - 3.31) < 1e-6);
    // files from older versions (no computers line) still load
    FibsRecord old;
    CHECK(old.deserialize("fibsrecord1\nGammonBot 1 3 2 10 8 12 9\n") && old.byName.count("GammonBot") &&
          old.byName["GammonBot"][1].matchesWon == 3 && old.computers.empty());
}

TEST(fibs_record_storage) {
    for (const char* n : {"PureTD_3", "puretd", "PureTDiii", "MonteCarlo", "montecarlo2", "ziggy", "pubeval", "GammonBot_XVIII", "BlunderBot",
                          "TourneyBot", "bot_lupib_r", "botLock", "gammonbot", "BOT", "bot1"})
        CHECK(botName(n));
    for (const char* n : {"montana", "pure", "Abbott", "abbot", "Talbot", "JimTalbot", "bottom", "Botany", "MonteCarloFan", "Bothwell", "Nava"})
        CHECK(!botName(n));
    FibsRecord r;
    r.addGame("GammonBot_XVIII", true, true, 1);
    r.addMatch("GammonBot_XVIII", true, true);
    r.addGame("GammonBot_II", true, false, 2);
    r.addMatch("GammonBot_II", true, false);
    r.addGame("ParlorBot_I", false, true, 1);
    r.addGame("alice", false, false, 1);
    FibsRecord back;
    CHECK(back.deserialize(r.serialize()));
    CHECK(back.serialize() == r.serialize());
    CHECK(winRateText(3, 1) == L"-");
    CHECK(winRateText(60, 40) == L"60% +/- 10");
}

// Score-order and mirror fixtures (the "score swap" trap): the same position seen from the
// other side, with the scores and cube owner swapped, must give the same decisions and
// match winning chances; and the score order must really be used.
TEST(bot_clients) {
    for (const char* c : {"computer_player", "Computer_player", "ComputerPlayer", "computer_assisted", "GNU_2PLY_BOT", "GNU_4PLY_BOT"}) CHECK(clientKind(c) == PlayerKind::Computer);
    for (const char* c : {"bgreborn_bot", "ParlorBot", "pybot", "PureTD_Bot", "bot_1p_matches_only"}) CHECK(clientKind(c) == PlayerKind::Bot);
    // our own names: a person by default, the engine's only with suggestions on; FIBS takes 20 characters
    CHECK(std::string(kPersonClient).size() <= 20);
    for (const char* c : {"Padgammon_v3.3.1", "JavaFIBS", "-", "", kPersonClient}) CHECK(clientKind(c) == PlayerKind::Person);
}

TEST(rating_per_hour) {
    CHECK(ratingPerHour({}, 3600).empty());
    // 30-minute matches: nothing until an hour is played, then the latest two
    auto v = ratingPerHour({{true, 1800, 4}, {true, 1800, 2}, {true, 1800, -8}, {true, 1800, 1}}, 3600);
    CHECK(v.size() == 4 && std::isnan(v[0]));
    CHECK(std::abs(v[1] - 6) < 1e-9 && std::abs(v[2] + 6) < 1e-9 && std::abs(v[3] + 7) < 1e-9);
    // whole matches only: 40 + 40 minutes is a window of 80
    v = ratingPerHour({{true, 2400, 3}, {true, 2400, 5}, {true, 2400, 1}}, 3600);
    CHECK(std::isnan(v[0]) && std::abs(v[1] - 6) < 1e-9 && std::abs(v[2] - 4.5) < 1e-9);
    // a match longer than the window stands alone
    v = ratingPerHour({{true, 1800, 50}, {true, 7200, 10}}, 3600);
    CHECK(std::abs(v[1] - 5) < 1e-9);
    // matches that aren't counted are left out: the value stays
    v = ratingPerHour({{false, 9000, 50}, {true, 3600, 7}, {false, 900, -20}, {true, 3600, 3}}, 3600);
    CHECK(std::isnan(v[0]) && std::abs(v[1] - 7) < 1e-9 && std::abs(v[2] - 7) < 1e-9 && std::abs(v[3] - 3) < 1e-9);
}

TEST(fibs_rating_change) {
    // FIBS's own example: 1500 vs 1925, 7-point match, experienced player
    FibsRatingChange c = fibsRatingChange(1500, 1925, 5000, 7);
    CHECK(std::abs(c.win - 8.31) < 0.01 && std::abs(c.lose - 2.28) < 0.01);
    // ... as the first match of a new player: doubled (x2 at experience 0, x1.5 at 200, x1 from 400)
    FibsRatingChange n = fibsRatingChange(1500, 1925, 0, 7);
    CHECK(std::abs(n.win - 2 * c.win) < 0.01);
    FibsRatingChange h = fibsRatingChange(1500, 1925, 200, 7);
    CHECK(std::abs(h.win - 1.5 * c.win) < 0.01);
    FibsRatingChange e = fibsRatingChange(1500, 1925, 400, 7);
    CHECK(std::abs(e.win - c.win) < 1e-9);
    // the favourite's side of the same match mirrors it
    FibsRatingChange f = fibsRatingChange(1925, 1500, 5000, 7);
    CHECK(std::abs(f.win - c.lose) < 1e-9 && std::abs(f.lose - c.win) < 1e-9);
    // unlimited: unrated
    FibsRatingChange u = fibsRatingChange(1500, 1500, 5000, 0);
    CHECK(u.win == 0 && u.lose == 0);
}

TEST(gnubg_value_after_move) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    gnubg::MatchContext c;
    c.length = 7;
    c.away[0] = 7; c.away[1] = 7;
    gnubg::setMatch(c);
    Board b = Board::initial();
    // after an opening 3-1 (8/5 6/5): about even, on the 0..1 match-winning scale
    std::vector<Play> plays = legalPlays(b, 0, Roll{3, 1});
    double lo = 2, hi = -2;
    for (auto& p : plays) {
        double v = gnubg::valueAfterMove(p.result, 0, 0);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    CHECK(lo > 0.3 && hi < 0.7 && hi > 0.5);
    gnubg::setMoney();
}

TEST(gnubg_cube_rollout) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    auto ctx = [](int a0, int a1, int cube, int owner) {
        gnubg::MatchContext c;
        c.length = 7;
        c.away[0] = a0; c.away[1] = a1; c.cube = cube; c.owner = owner;
        return c;
    };
    // the race from the mirror test: side 0 has 14 pips left against 51 - a huge lead
    Board race = Board::empty();
    race.p[0][3] = 3; race.p[0][2] = 4; race.p[0][1] = 6; race.p[0][kOff] = 2;
    race.p[1][6] = 4; race.p[1][5] = 4; race.p[1][4] = 3; race.p[1][3] = 2; race.p[1][2] = 1; race.p[1][1] = 1;
    gnubg::setMatch(ctx(5, 5, 1, -1));
    gnubg::CubeRollout r = gnubg::cubeRollout(race, 0, 72, 10);
    CHECK(r.trials == 72);
    CHECK(r.dt > r.dp && std::abs(r.nd - r.dp) < 0.01);  // a sure win: a pass, worth a cash
    gnubg::CubeRollout again = gnubg::cubeRollout(race, 0, 72, 10);
    CHECK(again.nd == r.nd && again.dt == r.dt);  // same position, same analysis dice
    // the opening position: nobody doubles, and a double would be an easy take
    gnubg::setMatch(ctx(5, 5, 1, -1));
    gnubg::CubeRollout o = gnubg::cubeRollout(Board::initial(), 0, 360, 10);
    CHECK(o.nd > 0.45 && o.nd < 0.62);
    CHECK(o.dt < o.nd + 0.01 && o.dt < o.dp);
    gnubg::CubeDecision d = gnubg::cubeDecision(Board::initial(), 0, 360);
    CHECK(!d.doubleIt && d.take);
    // mirrored seats and scores give the doubler the same chances
    Board m = race;
    for (int i = 0; i <= 25; ++i) { m.p[0][i] = race.p[1][i]; m.p[1][i] = race.p[0][i]; }
    gnubg::setMatch(ctx(4, 6, 1, -1));
    gnubg::CubeRollout x = gnubg::cubeRollout(race, 0, 72, 10);
    gnubg::setMatch(ctx(6, 4, 1, -1));
    gnubg::CubeRollout y = gnubg::cubeRollout(m, 1, 72, 10);
    CHECK(std::abs(x.nd - y.nd) < 0.02 && std::abs(x.dt - y.dt) < 0.02 && std::abs(x.dp - y.dp) < 1e-6);
    // the race at a centred cube: double, and the opponent passes
    gnubg::setMatch(ctx(5, 5, 1, -1));
    gnubg::CubeDecision rd = gnubg::cubeDecision(race, 0, 72);
    CHECK(rd.doubleIt && !rd.take);
}

TEST(gnubg_match_mirror_and_score_order) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    auto mirror = [](const Board& b) {
        Board m = b;
        for (int i = 0; i <= 25; ++i) { m.p[0][i] = b.p[1][i]; m.p[1][i] = b.p[0][i]; }
        return m;
    };
    auto ctx = [](int a0, int a1, int cube, int owner, bool crawford) {
        gnubg::MatchContext c;
        c.length = 7;
        c.away[0] = a0; c.away[1] = a1; c.cube = cube; c.owner = owner; c.crawford = crawford;
        return c;
    };
    auto swapped = [](gnubg::MatchContext c) {
        std::swap(c.away[0], c.away[1]);
        if (c.owner >= 0) c.owner = 1 - c.owner;
        return c;
    };
    // positions: the start, a race, a middle game with a blot on each side
    Board race = Board::empty();
    race.p[0][3] = 3; race.p[0][2] = 4; race.p[0][1] = 6; race.p[0][kOff] = 2;
    race.p[1][6] = 4; race.p[1][5] = 4; race.p[1][4] = 3; race.p[1][3] = 2; race.p[1][2] = 1; race.p[1][1] = 1;
    Board mid = Board::initial();
    mid.p[0][24] = 1; mid.p[0][18] = 1; mid.p[0][8] = 2; mid.p[0][5] = 2; mid.p[0][6] = 4; mid.p[0][13] = 5;
    mid.p[1][13] = 4; mid.p[1][9] = 1; mid.p[1][24] = 2; mid.p[1][8] = 3; mid.p[1][6] = 5;
    CHECK(mid.valid());
    const Board positions[] = {Board::initial(), race, mid};
    const gnubg::MatchContext contexts[] = {
        ctx(2, 5, 1, -1, false), ctx(5, 2, 1, -1, false), ctx(4, 4, 2, 0, false),
        ctx(4, 4, 2, 1, false),  ctx(1, 4, 1, -1, true),  ctx(3, 1, 1, -1, false),
    };
    int n = 0;
    for (const Board& b : positions)
        for (const gnubg::MatchContext& c : contexts) {
            gnubg::setMatch(c);
            gnubg::CubeAdvice a = gnubg::cubeAdvice(b, 0, 0);
            Play p = gnubg::bestPlay(b, 0, Roll{4, 2}, 0);
            gnubg::setMatch(swapped(c));
            gnubg::CubeAdvice m = gnubg::cubeAdvice(mirror(b), 1, 0);
            Play q = gnubg::bestPlay(mirror(b), 1, Roll{4, 2}, 0);
            CHECK(a.shouldDouble == m.shouldDouble && a.tooGood == m.tooGood && a.opponentShouldTake == m.opponentShouldTake);
            CHECK(std::abs(a.mwcNoDouble - m.mwcNoDouble) < 1e-4);
            CHECK(std::abs(a.mwcDoubleTake - m.mwcDoubleTake) < 1e-4);
            CHECK(p.moves.size() == q.moves.size());
            for (size_t i = 0; i < p.moves.size() && i < q.moves.size(); ++i)
                CHECK(p.moves[i].from == q.moves[i].from && p.moves[i].to == q.moves[i].to);
            ++n;
        }
    CHECK(n == 18);
    // score order is used: at the start, being 2-away against 5-away is worth more than the reverse
    gnubg::setMatch(ctx(2, 5, 1, -1, false));
    double lead = gnubg::cubeAdvice(Board::initial(), 0, 0).mwcNoDouble;
    gnubg::setMatch(ctx(5, 2, 1, -1, false));
    double trail = gnubg::cubeAdvice(Board::initial(), 0, 0).mwcNoDouble;
    CHECK(lead > 0.6 && trail < 0.4 && std::abs(lead + trail - 1) < 0.02);
    // Crawford game: nobody doubles, even with a decisive race lead
    gnubg::setMatch(ctx(4, 1, 1, -1, true));
    CHECK(!gnubg::cubeAdvice(race, 0, 0).shouldDouble);
    // after Crawford, doubling costs the trailer (3-away against 1-away) nothing, and the
    // leader takes
    gnubg::setMatch(ctx(3, 1, 1, -1, false));
    gnubg::CubeAdvice pc = gnubg::cubeAdvice(Board::initial(), 0, 0);
    CHECK(pc.mwcDoubleTake > pc.mwcNoDouble - 0.002 && pc.opponentShouldTake);
    // the side that doesn't own the cube can't double, however strong
    gnubg::setMatch(ctx(4, 4, 2, 1, false));
    CHECK(!gnubg::cubeAdvice(race, 0, 0).shouldDouble);
    gnubg::setMoney();
}

// ------------------------------------------------------------------ match records
// A whole match played at random, with doubles and resignations now and then.
static Match randomMatch(std::mt19937& rng, int length) {
    Match m(length);
    auto die = [&] { return int(rng() % 6) + 1; };
    for (int guard = 0; guard < 20000 && m.phase() != Phase::MatchOver; ++guard) {
        switch (m.phase()) {
            case Phase::Opening: m.openingRoll(die(), die()); break;
            case Phase::PreRoll:
                if (m.canDouble() && rng() % 25 == 0) m.offerDouble();
                else if (rng() % 400 == 0) m.resign(m.turn(), WinKind::Gammon);
                else m.roll(Roll{die(), die()});
                break;
            case Phase::DoubleOffered: rng() % 3 ? m.take() : m.drop(); break;
            case Phase::Moving: {
                const auto plays = legalPlays(m.turnState().startBoard(), m.turn(), m.turnState().roll());
                for (const Move& mv : plays[rng() % plays.size()].moves) m.turnStateMut().playMove(mv);
                m.commitTurn();
                break;
            }
            case Phase::GameOver: m.nextGame(); break;
            default: break;
        }
    }
    return m;
}

static MatchRecord localRecord(const Match& m) {
    MatchRecord h;
    h.time = 1700000000;
    h.length = m.length();
    h.names[0] = "Ann Lee";
    h.names[1] = "Computer";
    std::string t = recordHeader(h);
    for (const auto& l : m.log) t += l + "\n";
    MatchRecord r;
    CHECK(parseRecord(t, r));
    return r;
}

TEST(match_records_from_local_logs) {
    std::mt19937 rng(77);
    for (int k = 0; k < 40; ++k) {
        const Match m = randomMatch(rng, k % 4 == 0 ? 1 : 5);
        const MatchRecord r = localRecord(m);
        CHECK(r.time == 1700000000 && r.length == m.length() && r.names[0] == "Ann Lee" && !r.fibs);
        CHECK(int(r.games.size()) == m.gameNumber() && r.finished());
        CHECK(r.score(0) == m.score(0) && r.score(1) == m.score(1));
        int crawford = 0;
        for (const RecGame& g : r.games) {
            crawford += g.crawford;
            CHECK(g.fromStart && g.winner >= 0 && g.points > 0 && !g.steps.empty());
            for (size_t i = 0; i < g.steps.size(); ++i) {
                CHECK(g.steps[i].after.valid());
                CHECK(g.steps[i].opening == (i == 0));
                if (i) CHECK(g.steps[i].before == g.steps[i - 1].after);
                if (g.steps[i].kind == RecStep::Play) {
                    bool legal = false;
                    for (const Play& p : legalPlays(g.steps[i].before, g.steps[i].side, g.steps[i].roll)) legal = legal || p.result == g.steps[i].after;
                    CHECK(legal);
                }
            }
        }
        const auto& all = m.log;
        CHECK(crawford == int(std::count_if(all.begin(), all.end(), [](const std::string& l) { return l.find("(Crawford") != std::string::npos; })));
        int left = -1;
        const std::string mat = toMat(r, &left);
        CHECK(left == 0 && mat.find(" point match\n\n Game 1\n Ann_Lee : 0") != std::string::npos);
        CHECK(mat.find(" and the match\n") != std::string::npos);
    }
    MatchRecord bad;
    CHECK(!parseRecord("", bad) && !parseRecord("something else\n", bad));
    CHECK(!parseRecord(recordHeader(bad), bad));  // nothing played
    // a line that can't be played ends the record of that game, not the program
    CHECK(parseRecord(recordHeader(bad) + "Game 1\nWhite 3-1: 8/5 6/5\nBlack 6-6: 2/off\nWhite 2-1: 6/4\n", bad));
    CHECK(bad.games[0].steps.size() == 1 && !bad.games[0].fromStart);
}

// The same matches as FIBS would send them, in either direction and colour.
TEST(match_records_from_fibs) {
    std::mt19937 rng(78);
    for (int k = 0; k < 40; ++k) {
        const MatchRecord want = localRecord(randomMatch(rng, 5));
        const int colour = k & 1 ? 1 : -1, dir = k & 2 ? 1 : -1;
        fibs::Recorder rec;
        rec.start(1700000000, "Ann Lee", "Bob");
        int score[2] = {0, 0};
        const auto& g0 = want.games[0].steps;
        const size_t joinAt = k % 5 == 4 && g0.size() > 9 && g0[7].kind == RecStep::Play ? 7 : 0;  // some are resumed in the middle of the first game
        for (size_t gi = 0; gi < want.games.size(); ++gi) {
            const RecGame& g = want.games[gi];
            auto board = [&](const Board& b, int turn, const RecStep& s, bool dice) {
                std::string t = "board:You:Bob:5:" + std::to_string(score[0]) + ":" + std::to_string(score[1]);
                fibs::BoardState bs;
                bs.direction = dir;
                int pts[26] = {};
                for (int q = 1; q <= 24; ++q) {
                    pts[bs.absPoint(q)] += colour * b.p[0][q];
                    pts[bs.absPoint(25 - q)] -= colour * b.p[1][q];
                }
                pts[dir == -1 ? 25 : 0] = colour * b.bar(0);
                pts[dir == -1 ? 0 : 25] = -colour * b.bar(1);
                for (int v : pts) t += ":" + std::to_string(v);
                t += ":" + std::to_string(turn == 0 ? colour : -colour);
                const bool mine = dice && turn == 0, his = dice && turn == 1;
                t += ":" + std::to_string(mine ? s.roll.d1 : 0) + ":" + std::to_string(mine ? s.roll.d2 : 0);
                t += ":" + std::to_string(his ? s.roll.d1 : 0) + ":" + std::to_string(his ? s.roll.d2 : 0);
                t += ":" + std::to_string(s.cube) + ":" + (s.owner != 1 ? "1" : "0") + ":" + (s.owner != 0 ? "1" : "0") + ":0:";
                t += std::to_string(colour) + ":" + std::to_string(dir) + (dir == -1 ? ":0:25:" : ":25:0:");
                t += std::to_string(b.off(0)) + ":" + std::to_string(b.off(1)) + ":" + std::to_string(b.bar(0)) + ":" + std::to_string(b.bar(1));
                t += ":2:0:0:0";
                CHECK(fibs::parseBoard(t, bs));
                CHECK(bs.toBoard() == b);
                rec.board(bs);
            };
            const std::string who[2] = {"You", "Bob"};
            for (size_t i = 0; i < g.steps.size(); ++i) {
                const RecStep& s = g.steps[i];
                if (gi == 0 && i < joinAt) continue;
                if (gi == 0 && joinAt && i == joinAt) board(s.before, s.side, s, false);
                if (i == 0) {
                    rec.text("Starting a new game with Bob.");
                    rec.text("You rolled 4, Bob rolled 4");
                    rec.text("You rolled " + std::to_string(s.side == 0 ? s.roll.d1 : s.roll.d2) + ", Bob rolled " + std::to_string(s.side == 0 ? s.roll.d2 : s.roll.d1));
                    board(s.before, s.side, s, true);
                } else if (s.kind == RecStep::Play) {
                    rec.text(who[s.side] + (s.side ? " rolls " : " roll ") + std::to_string(s.roll.d1) + " and " + std::to_string(s.roll.d2) + ".");
                    if (s.side == 0) board(s.before, 0, s, true);
                }
                if (s.kind == RecStep::Play) {
                    if (s.moves.empty()) rec.text(who[s.side] + " can't move.");
                    if (s.after.off(s.side) < 15) board(s.after, 1 - s.side, s, false);
                } else if (s.kind == RecStep::Double) {
                    rec.text(s.side ? "Bob doubles. Type 'accept' or 'reject'." : "You double. Please wait for Bob to accept or reject.");
                } else if (s.kind == RecStep::Take) {
                    rec.text(s.side ? "Bob accepts the double." : "You accept the double. The cube shows " + std::to_string(s.cube * 2) + ".");
                }
            }
            const RecStep& last = g.steps.back();
            const std::string n = std::to_string(g.points);
            if (last.kind == RecStep::Drop) rec.text(g.winner == 0 ? "Bob gives up. You win " + n + " point." : "You give up. Bob wins " + n + " point.");
            else if (last.kind == RecStep::Resign) rec.text(g.winner == 0 ? "You accept and win " + n + " points." : "Bob accepts and wins " + n + " points.");
            else rec.text(g.winner == 0 ? "You win the game and get " + n + " points. Congratulations!" : "Bob wins the game and gets " + n + " points. Sorry.");
            score[g.winner] += g.points;
        }
        MatchRecord got;
        CHECK(parseRecord(rec.record(), got));
        CHECK(got.fibs && got.length == 5 && got.names[1] == "Bob" && got.games.size() == want.games.size());
        CHECK(got.score(0) == want.score(0) && got.score(1) == want.score(1));
        for (size_t gi = 0; gi < got.games.size() && gi < want.games.size(); ++gi) {
            const size_t skip = gi == 0 ? joinAt : 0;
            const auto &a = got.games[gi].steps, &b = want.games[gi].steps;
            CHECK(got.games[gi].fromStart == (skip == 0));
            CHECK(a.size() + skip == b.size() || skip >= b.size());
            for (size_t i = 0; i < a.size() && i + skip < b.size(); ++i) {
                const RecStep &x = a[i], &y = b[i + skip];
                CHECK(x.kind == y.kind && x.side == y.side && x.after == y.after && x.cube == y.cube && x.owner == y.owner);
            }
            if (!skip) CHECK(got.games[gi].crawford == want.games[gi].crawford);
        }
    }
}

TEST(review_judges_plays_cube_and_luck) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    MatchRecord m;
    auto load = [&](int length, const std::string& lines) {
        MatchRecord h;
        h.length = length;
        CHECK(parseRecord(recordHeader(h) + lines, m));
    };
    for (int length : {0, 5}) {
        load(length, "Game 1\nWhite 3-1: 8/5 6/5\nBlack 6-4: 24/18 18/14\nWhite 6-6: 24/18 24/18 13/7 13/7\nBlack 2-1: 6/4 24/23\n");
        const RecGame& g = m.games[0];
        const StepReview good = reviewStep(m, g, g.steps[0]);
        CHECK(good.decision && good.loss == 0 && good.best.empty() && good.luck == 0 && !good.cubeDecision);
        const StepReview lucky = reviewStep(m, g, g.steps[2]);
        CHECK(lucky.luck > 0.02 && lucky.cubeDecision);
        load(length, "Game 1\nWhite 3-1: 24/21 24/23\nBlack 6-4: 24/18 18/14\n");
        const StepReview bad = reviewStep(m, m.games[0], m.games[0].steps[0]);
        CHECK(bad.loss > 0 && bad.error() > 0.08 && movesText(bad.best) == "8/5 6/5");
        CHECK(length ? bad.loss < 0.2 : bad.loss < 1.0);
        // doubling at once, and passing that, are both blunders; taking it is right
        load(length, "Game 1\nWhite 3-1: 8/5 6/5\nBlack doubles to 2\nWhite takes\nBlack 6-5: 24/18 18/13\n");
        CHECK(verdict(reviewStep(m, m.games[0], m.games[0].steps[1]).error()) >= Verdict::Mistake);
        CHECK(reviewStep(m, m.games[0], m.games[0].steps[2]).loss == 0);
        CHECK(!reviewStep(m, m.games[0], m.games[0].steps[3]).cubeDecision);
        load(length, "Game 1\nWhite 3-1: 8/5 6/5\nBlack doubles to 2\nWhite drops\nBlack wins 1 point(s)\n");
        CHECK(verdict(reviewStep(m, m.games[0], m.games[0].steps[2]).error()) == Verdict::Blunder);
    }
    // a hopeless race for the other side, cube not used
    Board b = Board::empty();
    b.p[0][1] = 4; b.p[0][2] = 2; b.p[0][0] = 9;
    b.p[1][6] = 8; b.p[1][5] = 7;
    load(5, "Game 1\nPosition 1 -1 " + b.serialize() + "\nWhite 2-1: 2/off 1/off\n");
    const StepReview missed = reviewStep(m, m.games[0], m.games[0].steps[0]);
    CHECK(missed.cubeDecision && missed.cubeLoss >= 0);
    gnubg::setMoney();
}

// No level doubles after a normal opening, and none drops there.
TEST(ai_cube_in_the_opening) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    for (int length : {0, 7})
        for (int l = 1; l <= kAiLevels; ++l) {
            const AiLevel level = AiLevel(l);
            for (int a = 1; a <= 6; ++a)
                for (int c = 1; c < a; ++c) {
                    Match m(length);
                    CHECK(m.openingRoll(a, c));
                    for (auto& mv : choosePlay(m.board(), m.turn(), Roll{a, c}, AiLevel::WorldClass).moves) CHECK(m.turnStateMut().playMove(mv));
                    CHECK(m.commitTurn());
                    CHECK(!aiShouldDouble(m, level));
                    CHECK(m.offerDouble());
                    CHECK(aiShouldTake(m, level));
                }
        }
}
TEST(ai_no_double_after_split_31) {  // 24/21 24/23: every level but World class used to double here
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    for (int length : {0, 1, 5, 7})
        for (int l = 1; l <= kAiLevels; ++l) {
            Match m(length);
            CHECK(m.openingRoll(3, 1));
            CHECK(m.turnStateMut().playMove({24, 21, 3}) && m.turnStateMut().playMove({24, 23, 1}));
            CHECK(m.commitTurn());
            CHECK(!aiShouldDouble(m, AiLevel(l)));
            CHECK(winProbability(m.board(), m.turn()) < 0.65);  // the estimate used without the network
        }
}

// What the second process does, without the process: the same answers, there and back as text.
TEST(engine_tasks) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    const Board b = Board::initial();
    gnubg::MatchContext c;
    c.length = 7;
    c.away[0] = 3;
    c.away[1] = 5;
    c.cube = 2;
    c.owner = 0;
    gnubg::setMatch(c);
    const std::string play = task::play(b, 0, Roll{3, 1}, 1), cube = task::cube(b, 0, 2), take = task::take(b, 1, 2);
    const Play p = gnubg::bestPlay(b, 0, Roll{3, 1}, 1);
    const gnubg::CubeAdvice a = gnubg::cubeAdvice(b, 0, 2);
    const bool takes = gnubg::shouldTake(b, 1, 2);
    gnubg::setMoney();  // (the task brings its own score)
    std::vector<Move> moves;
    double gain = -1;
    CHECK(task::readPlay(task::run(play), moves, &gain) && movesText(moves) == movesText(p.moves) && gain >= 0);
    bool yes = false, good = true;
    CHECK(task::readCube(task::run(cube), yes, good) && yes == a.shouldDouble && good == a.tooGood);
    CHECK(task::readTake(task::run(take), yes) && yes == takes);
    MatchRecord m;
    m.length = 5;
    m.games.resize(1);
    RecStep s;
    s.roll = Roll{6, 4};
    s.before = s.after = b;
    s.moves = {{24, 18, 6}, {13, 9, 4}};
    for (const Move& x : s.moves) s.after.apply(0, x);
    m.games[0].steps = {s, s};
    const RecStep& at = m.games[0].steps[1];
    const StepReview here = reviewStep(m, m.games[0], at, 1);
    StepReview there;
    CHECK(task::readStep(task::run(task::step(m, m.games[0], at, 1)), there));
    CHECK(there.done && there.plies == 1 && std::fabs(there.loss - here.loss) < 1e-6 && std::fabs(there.luck - here.luck) < 1e-6 && movesText(there.best) == movesText(here.best));
    Position q;
    q.board = b;
    q.length = 5;
    q.roll = Roll{3, 1};
    PositionAdvice x = advise(q), y;
    CHECK(task::readPosition(task::run(task::position(q, 2)), y) && y.plays.size() == x.plays.size() && std::fabs(y.plays[0].value - x.plays[0].value) < 1e-6);
    q.roll = Roll{0, 0};
    x = advise(q);
    CHECK(task::readPosition(task::run(task::position(q, 2)), y) && y.cube && std::fabs(y.win - x.win) < 1e-6 && y.take == x.take);
    for (const char* bad : {"", "play", "play 9 1", "cube 2 7 3 5 1 -1 0 0 1 2 3", "nonsense 2"}) CHECK(task::run(bad) == "error");
    CHECK(!task::readPlay("error", moves) && !task::readPlay("", moves) && !task::readStep("cube 1 1", there));
    gnubg::setMoney();
}

TEST(review_is_kept_as_text) {
    MatchRecord m;
    m.games.resize(2);
    m.games[0].steps.resize(2);
    m.games[1].steps.resize(1);
    m.games[0].steps[1].side = 1;
    MatchReview r(2);
    r[0].resize(2);
    r[1].resize(1);
    r[0][0].done = r[0][0].decision = true;
    r[0][0].loss = 0.05;
    r[0][0].unit = 0.25;
    r[0][0].best = {{25, 21, 4, true}, {6, 0, 6, false}};
    r[1][0].done = true;
    r[1][0].cubeLoss = 0.1;
    MatchReview back;
    CHECK(parseReview(reviewText(r), m, back));
    CHECK(back[0][0].best.size() == 2 && back[0][0].best[0].from == 25 && back[0][0].best[0].hit && back[0][0].best[1].to == 0);
    CHECK(!back[0][1].done);
    const auto s = sides(m, back);
    CHECK(s[0].decisions == 2 && s[0].cubeDecisions == 1 && s[1].decisions == 0);
    CHECK(std::abs(s[0].rating() - 500 * (0.2 + 0.1) / 2) < 1e-3);
    CHECK(questionAt(m.games[0].steps[0], back[0][0]) == Question::Play);
    CHECK(questionAt(m.games[1].steps[0], back[1][0]) == Question::DoubleOrRoll);
    CHECK(questionAt(m.games[0].steps[1], back[0][1]) == Question::None);
    m.games[1].steps.resize(2);  // the match went on: the review no longer fits
    CHECK(!parseReview(reviewText(r), m, back));
    CHECK(!parseReview("", m, back) && !parseReview("fibsmaster-review 1\ngame 2\n1 1", m, back));
    m.games.resize(1);
    CHECK(!parseReview(reviewText(r), m, back));
}

TEST(position_advice) {
    if (!gnubg::init(GNUBG_WEIGHTS_FOR_TESTS)) return;
    Position p;
    p.board = Board::initial();
    CHECK(positionProblem(p).empty());
    for (int length : {0, 7}) {
        p.length = length;
        p.roll = Roll{3, 1};
        PositionAdvice a = advise(p);
        CHECK(a.plays.size() == 5 && movesText(a.plays[0].moves).find("8/5") != std::string::npos);
        for (size_t i = 1; i < a.plays.size(); ++i) CHECK(a.plays[i].value <= a.plays[i - 1].value);
        p.side = 1;  // the same for the other side
        PositionAdvice o = advise(p);
        CHECK(o.plays.size() == 5 && std::abs(o.plays[0].value - a.plays[0].value) < 0.01);
        p.side = 0;
        p.roll = Roll{0, 0};
        a = advise(p);
        CHECK(a.cube && a.mayDouble && !a.shouldDouble && a.take && a.win > 0.45 && a.win < 0.58);
        CHECK(a.plays.empty() && a.noDouble > a.doubleTake);
        CHECK(length ? std::abs(a.doublePass - 0.5) > 0.03 : std::abs(a.doublePass - 1) < 0.1);
        p.owner = 1;
        p.cube = 2;
        CHECK(!advise(p).mayDouble);
        p.owner = -1;
        p.cube = 1;
    }
    p.roll = Roll{3, 0};
    CHECK(!positionProblem(p).empty());
    p.roll = Roll{0, 0};
    p.score[0] = 7;
    CHECK(!positionProblem(p).empty());
    p.score[0] = 0;
    p.board.p[0][6] = 4;
    CHECK(!positionProblem(p).empty() && advise(p).plays.empty());
}

TEST(sounds_of_every_set) {
    std::vector<float> first;
    for (int set = 0; set < 3; ++set)
        for (Sound s : {Sound::Dice, Sound::Checker, Sound::Turn, Sound::Invitation, Sound::Win, Sound::Loss, Sound::Sample})
            for (int count : {1, 4}) {
                const std::vector<float> w = soundWave(s, set, count, 0.2f);
                const float seconds = float(w.size()) / kSoundRate;
                CHECK(seconds > 0.04f && seconds < (s == Sound::Win || s == Sound::Loss || s == Sound::Sample ? 4.6f : 3.f));
                float peak = 0;
                double sum = 0;
                bool sane = true;
                for (float x : w) sane = sane && std::isfinite(x), peak = std::max(peak, std::abs(x)), sum += x;
                CHECK(sane && peak > 0.12f && peak <= 1);
                CHECK(std::abs(sum / w.size()) < 0.05);            // no hum that only moves the loudspeaker
                CHECK(std::abs(w.back()) < 0.02f);                 // no click at the end
                if (s == Sound::Win && count == 1) {
                    CHECK(w != first);  // the sets differ
                    first = w;
                }
            }
}
