#pragma once
#include <windows.h>

#include <cstdlib>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <filesystem>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/ai.h"
#include "core/bearoff.h"
#include "core/records.h"
#include "core/fibs_record.h"
#include "ui/boards.h"
#include "ui/console.h"
#include "core/dice.h"
#include "core/dice_stats.h"
#include "core/match.h"
#include "net/clip.h"
#include "net/fibs_conn.h"
#include "net/fibs_recorder.h"
#include "core/review.h"
#include "ui/sound.h"
#include "ui/engine_helper.h"
#include "core/engine_task.h"

using Microsoft::WRL::ComPtr;

constexpr UINT WM_APP_NET = WM_APP + 1;
constexpr UINT WM_APP_PICTURE = WM_APP + 2;  // tests: save a picture of the window (App::savePicture)
constexpr UINT_PTR TIMER_AI = 1;
constexpr UINT_PTR TIMER_ANIM = 2;
constexpr UINT_PTR TIMER_REVIEW = 3;
constexpr UINT_PTR TIMER_QUICK = 9;  // a job at the third process (deep.cpp)
constexpr UINT_PTR TIMER_ROLL = 4;  // a roll has been shown long enough: the checkers may move

enum MenuId {
    ID_NEW_BASE = 100,       // 2-player: ID_NEW_BASE + length (1..15), +99 unlimited
    ID_NEWAI_BASE = 500,     // vs computer: ID_NEWAI_BASE + length, +99 unlimited
    ID_RESIGN_SINGLE = 201, ID_RESIGN_GAMMON = 202, ID_RESIGN_BG = 203,
    ID_EXIT = 299,
    ID_PHYSICAL = 301, ID_STATS = 302, ID_DICELOG = 303, ID_RESET_STATS = 304, ID_RECORDS = 305, ID_RESET_RECORDS = 306, ID_FIBS_RECORD = 307, ID_FIBS_STATS = 308, ID_RESET_FIBS_STATS = 309,
    ID_HELP = 401, ID_ABOUT = 402, ID_GUIDE = 403,
    ID_AI_BASE = 600,        // + level 1..7
    ID_HINT = 811, ID_FULLSCREEN = 812, ID_CON_NOISE = 827, ID_OPTIONS = 829, ID_BOARDS = 830, ID_MATCHES = 831, ID_WATCH = 832, ID_MISTAKES = 833, ID_PERFORMANCE = 834, ID_SETUP = 835,
    ID_NEW_MATCH = 98,      // opens the New match screen (Ctrl+N)
    ID_AUTO_CONNECT = 989,  // start-up: log in to FIBS with the saved login (Options)
    ID_TEST_CONNECT = 990,  // for the tests: FIBSMASTER_TEST_AUTOCONNECT=1 connects as guest to FIBSMASTER_FIBS_HOST
    ID_LOBBY = 701, ID_ON_RESIGN_N = 702, ID_ON_RESIGN_G = 703, ID_ON_RESIGN_B = 704,
    ID_ON_LEAVE = 705, ID_ON_LOCAL = 706, ID_ON_SHOW = 707, ID_GREETING = 708,
};

enum ButtonId {
    BTN_ROLL = 1, BTN_DOUBLE, BTN_TAKE, BTN_DROP, BTN_UNDO, BTN_DONE, BTN_NEXT, BTN_NEWMATCH, BTN_CANCEL,
    BTN_ON_ROLL, BTN_ON_DOUBLE, BTN_ON_ACCEPT, BTN_ON_REJECT, BTN_ON_JOIN, BTN_ON_LOCAL, BTN_ON_LOBBY, BTN_ON_LEAVE,
    // suggestions switch in the side panel
    BTN_AS_HINT = 100,
    // invitation banner
    BTN_INV_ACCEPT = 120, BTN_INV_DECLINE,
    // chat beside the board: match or public, and mute
    BTN_CHAT_MATCH = 130, BTN_CHAT_PUBLIC, BTN_CHAT_MUTE, BTN_AS_BEAROFF, BTN_AS_ROLLBEAR, BTN_LOBBY, BTN_CHAT_BOTH, BTN_CHAT_TO, BTN_CHAT_GREETING,
    BTN_WATCH_TO = 170,  // + who reads what we write while watching: 0 players and watchers, 1 watchers, 2 and 3 one player
    // New match screen
    BTN_NM_TWO = 200, BTN_NM_AI, BTN_NM_START, BTN_NM_CANCEL,
    BTN_NM_LEVEL = 210,   // + level 1..7
    BTN_NM_LEN = 220,     // + index into kMatchLengths
    // match summary card
    BTN_CARD_REMATCH = 300, BTN_CARD_NEW, BTN_CARD_CLOSE, BTN_CARD_LOBBY, BTN_CARD_AGAIN,
    // Options panel: BTN_OPT + row * 10 + choice
    BTN_OPT = 4000, BTN_OPT_BOARDS = 4998, BTN_OPT_CLOSE = 4999,
    // board editor: + part, ready-made colour, recent colour; Boards page: BTN_BOARD + board (last: it needs the room)
    BTN_BOARD_CLOSE = 5030, BTN_BOARD_EDIT, BTN_BOARD_COPY, BTN_BOARD_DELETE, BTN_BOARD_TAB = 5035,
    BTN_PART = 5040, BTN_READYMADE = 5050, BTN_RECENT = 5070, BTN_PICK_DONE = 5080, BTN_PICK_UNDO, BTN_PICK_NAME, BTN_PICTURE,
    BTN_PICTURE_OFF, BTN_PICK_TAB = 5086, BTN_BOARD = 5100, BTN_BOARD_NEW = 5300,
    // Matches page and replay: BTN_MATCH + row
    BTN_MATCHES_CLOSE = 5400, BTN_RP_FIRST, BTN_RP_BACK, BTN_RP_NEXT, BTN_RP_LAST, BTN_RP_MISTAKE_BACK, BTN_RP_MISTAKE, BTN_RP_PLAY,
    BTN_RP_MAT, BTN_RP_CLOSE, BTN_CARD_REVIEW, BTN_WATCH_STOP,
    // My mistakes: BTN_MISTAKE + row; the quiz
    BTN_MI_CLOSE = 5420, BTN_MI_QUIZ, BTN_MI_ORDER, BTN_MI_MINOR, BTN_MI_KIND = 5425,
    BTN_QZ_UNDO = 5430, BTN_QZ_DONE, BTN_QZ_DOUBLE, BTN_QZ_ROLL, BTN_QZ_TAKE, BTN_QZ_DROP, BTN_QZ_SHOW, BTN_QZ_NEXT, BTN_QZ_MATCH, BTN_QZ_CLOSE,
    // position setup: + side, die (0: none), minus or plus, play
    BTN_SU_PLACE = 5450, BTN_SU_SIDE = 5452, BTN_SU_DIE = 5455, BTN_SU_LENGTH = 5462, BTN_SU_SCORE = 5464, BTN_SU_CUBE = 5468, BTN_SU_OWNER = 5470,
    BTN_SU_CRAWFORD, BTN_SU_START = 5475, BTN_SU_ASK = 5480, BTN_SU_CLOSE, BTN_SU_PLAY = 5485,
    BTN_GUIDE_CLOSE = 5500, BTN_GUIDE = 5501,  // + topic
    BTN_MATCH = 10000, BTN_MISTAKE = 20000,
};
// Options panel rows: title, one-line note, choices
struct OptionRow {
    const wchar_t* title;
    const wchar_t* note;
    std::vector<const wchar_t*> choices;
};
enum OptionId { OPT_HINT, OPT_DEPTH, OPT_BEAROFF, OPT_FORCED, OPT_AUTOROLL, OPT_ROLLBEAR, OPT_NEXTGAME, OPT_RECONNECT, OPT_GREETING, OPT_SPEED, OPT_CUBE, OPT_DICE, OPT_FULLSCREEN, OPT_LOGIN, OPT_TEXTSIZE, OPT_DETAILS, OPT_TUTOR, OPT_SOUND, OPT_RACE, OPT_SOUNDSET, OPT_CELEBRATE, OPT_PANEL };
constexpr ULONGLONG kNextGameMs = 5000;  // Next game of a local match: the result can be read first
constexpr int kCubePlayoutTrials = 360;  // games per branch for a close cube decision
inline const std::vector<OptionRow>& optionRows() {  // in the order of OptionId
    static const std::vector<OptionRow> rows = {
        {L"Suggestions in local games", L"moves and cube (key H). Not in FIBS matches", {L"Off", L"On"}},
        {L"Analysis depth", L"3-ply mostly takes 1 to 6 s. XG calls these 3 and 4", {L"GNU 2-ply", L"GNU 3-ply"}},
        {L"Auto bear-off", L"GNU is best. On FIBS always Smooth, no analysis", {L"Off", L"GNU", L"Smooth"}},
        {L"Forced moves", L"played for you when a roll allows only one play", {L"Off", L"On"}},
        {L"Auto-roll", L"rolls for you when you can't double", {L"Off", L"On"}},
        {L"Auto-roll during bear-off", L"with Auto bear-off; gives up the chance to double", {L"Off", L"On"}},
        {L"Next game of a local match", L"by itself after 5 s; on FIBS you press Join", {L"Ask (N)", L"Automatic"}},
        {L"Auto-reconnect to FIBS", L"after a dropped connection (needs a saved login)", {L"Off", L"On"}},
        {L"Greeting at the start of a match", L"waits in the chat box on FIBS; Enter sends it", {L"Off", L"On", L"Edit..."}},
        {L"Speed", L"checkers and the computer opponent", {L"Normal", L"Fast", L"Instant"}},
        {L"World class: cube", L"playing close calls out takes 2 to 3 s each", {L"GNU 2-ply", L"Play out"}},
        {L"Dice", L"your own dice: in local games only", {L"Windows RNG", L"Type them in"}},
        {L"Full screen", L"key F11", {L"Off", L"On"}},
        {L"Log in to FIBS at start", L"with the last account used", {L"Off", L"On"}},
        {L"FIBS text size", L"messages and chat", {L"Small", L"Normal", L"Large"}},
        {L"Player details in chat", L"rating, experience, client, idle after names", {L"Off", L"On"}},
        {L"Tutor in local games", L"stops you once before a mistake", {L"Off", L"On"}},
        {L"Sounds", L"dice, checkers, your turn on FIBS, invitations", {L"Off", L"Quiet", L"Normal"}},
        {L"Auto bear-off starts", L"at the race: brings them home too", {L"All home", L"At the race"}},
        {L"Sound set", L"a click plays a sample", {L"Wood", L"Classy", L"Corny"}},
        {L"Win and loss animation", L"a short one over the board; a click ends it", {L"Off", L"On"}},
        {L"Side panel", L"game information, chat and lobby, beside the board", {L"Left", L"Right"}},
    };
    return rows;
}

// How the Options panel is arranged: two columns of sections.
struct OptionSection {
    const wchar_t* title;
    int column;
    std::vector<int> rows;  // OptionId
};
inline const std::vector<OptionSection>& optionSections() {
    static const std::vector<OptionSection> sections = {
        {L"Playing", 0, {OPT_FORCED, OPT_AUTOROLL, OPT_BEAROFF, OPT_RACE, OPT_ROLLBEAR, OPT_NEXTGAME, OPT_DICE}},
        {L"Suggestions and analysis", 0, {OPT_HINT, OPT_DEPTH, OPT_TUTOR, OPT_CUBE}},
        {L"FIBS", 1, {OPT_LOGIN, OPT_RECONNECT, OPT_GREETING, OPT_DETAILS}},
        {L"Look and sound", 1, {OPT_PANEL, OPT_SPEED, OPT_TEXTSIZE, OPT_FULLSCREEN, OPT_CELEBRATE, OPT_SOUND, OPT_SOUNDSET}},
    };
    return sections;
}

// first id of the buttons that are not in the old row of action buttons
constexpr int kFirstExtraButton = BTN_AS_HINT;
constexpr int kMatchLengths[8] = {1, 3, 5, 7, 9, 11, 15, 0};  // 0 = unlimited

enum class Mode { TwoPlayer = 0, VsComputer = 1 };

class Lobby;

// A roll as FIBS tells it, shown under the cube information
struct ShownRoll {
    int d[2] = {0, 0};
    bool cant = false, done = false;  // no move with it; the turn is over
    ULONGLONG at = 0;
    void set(int a, int b) { *this = ShownRoll{{a, b}, false, false, GetTickCount64()}; }
};

// State of our own game on FIBS, driven by server messages.
struct OnlineGame {
    ShownRoll theirs;         // the opponent's last roll
    ShownRoll ours;           // our last roll; shown beside theirs when it couldn't be moved (FIBS then sends no board with it)
    bool inMatch = false;     // a match with us as a player is running
    bool assisted = false;    // engine suggestions were on at some point in this match
    bool haveBoard = false;
    bg::fibs::BoardState bs;
    bg::Board board;
    bool rollOrDouble = false, oppDoubled = false, oppResigned = false, betweenGames = false;
    int resignPoints = 0;             // points we win if we accept the opponent's resignation
    // Cube states FIBS doesn't announce with a prompt. After we double we wait for the
    // answer; after the opponent takes, we are still on roll but may not double, and FIBS
    // may or may not roll for us: if no dice come within a moment we roll ourselves.
    bool weDoubled = false;
    bool mustRoll = false;
    ULONGLONG mustRollAt = 0;
    // FIBS said "Please roll or double" this turn: the only time doubling is allowed
    // (its board keeps "may double" set even in the Crawford game).
    bool doublePrompt = false;
    // One outstanding command: after roll/double/accept/reject/join, wait for FIBS's answer
    // (or 3 s) before sending another (a double click must not send it twice).
    ULONGLONG awaitingReply = 0;
    // "It's your turn to roll or double." (after the opponent couldn't move) comes with no
    // new board: we asked for one and wait for it before deciding.
    ULONGLONG needBoardSince = 0;
    // Crawford game: the first game in which someone is 1-away (score when it started).
    bool crawfordKnown = false;
    int crawfordScore[2] = {-1, -1};
    std::string opponent;             // name from the match start line
    // what this match is worth to our FIBS rating (FIBS's formula, ratings at the start)
    bool stakeKnown = false;
    double stakeWin = 0, stakeLose = 0;
    long long startedAt = 0;          // unix time the match started
    // for the history: the opponent as FIBS listed them at the start, and how the match began
    bool resumed = false;
    int notPlaying = 0;            // "You're not playing" answers in a row, no board between them
    ULONGLONG idleSince = 0;       // our turn, no dice and no prompt from FIBS since
    bool idleAsked = false;        // ... and we asked for the board
    int finalScore[2] = {-1, -1};
    double oppRatingStart = 0;
    int oppExpStart = 0;
    std::string oppClient;
    double ratingChange = 0;          // at the match's end: the rating it won or lost
    bool ratingChangeKnown = false;
    bool matchOver = false, waitingServer = false;
    bool moving = false;
    bg::TurnState ts;
    std::string tsKey;
    // auto bear-off and forced moves (App::autoMoveStep): the turn (tsKey) it has looked at, and its moves for that turn
    std::string bearKey;
    std::vector<bg::Move> bearMoves;
    size_t bearIdx = 0;
    bool bearing = false;
    bool bearForced = false;       // ... a forced move, not a bear-off
    bool autoRolled = false;       // auto-roll has rolled this turn (it tries once)
    // waiting for the opponent: since when nothing in the game has changed
    ULONGLONG quietSince = 0;
    std::string quietKey;
    bool heard = false;            // the opponent has done something since the match began here
    bool joined = false;           // we joined the next game, they haven't yet
    int waited = 0;                // seconds, once it is worth saying (else 0)
    std::vector<std::wstring> history;
    std::wstring message;
};

// Copies started by the automated tests (any FIBSMASTER_TEST_* setting, or FIBSMASTER_BACKGROUND=1)
// open underneath other windows and never take the focus, so they don't interrupt the user.
inline bool backgroundLaunch() {
    static int v = -1;
    if (v < 0) {
        v = 0;
        for (const wchar_t* k : {L"FIBSMASTER_TEST_AUTOCONNECT", L"FIBSMASTER_TEST_ACCOUNTS", L"FIBSMASTER_BACKGROUND"}) {
            wchar_t* e = nullptr;
            size_t n = 0;
            if (_wdupenv_s(&e, &n, k) == 0 && e) {
                v = 1;
                free(e);
            }
        }
    }
    return v == 1;
}
// Show a window and bring it to the front (or, for a test copy, show it at the back).
inline void showWindowFront(HWND h) {
    if (backgroundLaunch()) {
        SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        // un-minimize only: SW_SHOWNORMAL would also undo full screen and maximized
        ShowWindow(h, IsIconic(h) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(h);
    }
}

// Replace a file as a whole (written beside it, then renamed): a crash or a full disk in the
// middle of saving leaves the old file, never half of a new one.
bool saveWhole(const std::filesystem::path& file, const std::string& text);
std::wstring fromUtf8(const std::string& s);
std::string toUtf8(const std::wstring& w);
std::wstring cleanLine(std::wstring s, size_t longest = 120);

class App {
public:
    App();
    ~App();
    bool init(HWND hwnd, HINSTANCE inst);
    HMENU buildMenu();
    void paint();
    void savePicture();
    // Your own mark, else what the name and the client say.
    bg::PlayerKind kindOf(const std::string& name) const;
    const char* kindTag(const std::string& name) const;  // " (bot)", " (computer)" or ""
    void markMenu(HWND owner, const std::string& name);
    // friends, blocked players and notes (people.cpp)
    struct Person {
        int standing = 0;  // 1 friend, 2 blocked
        std::wstring note;
    };
    const Person& person(const std::string& name) const;
    std::wstring personMark(const std::string& name, bool notes = true) const;
    void play(Sound s, int count = 1);  // sound.cpp
    void resize(UINT w, UINT h);
    void onLButton(int px, int py);
    void onRButton(int px, int py);
    void onMouseMove(int px, int py);
    void onLButtonUp(bool released);  // false: something else took the mouse
    bool dragging() const { return edge_ || pick_.drag != 0 || drag_.from >= 0; }
    void onKey(WPARAM vk);
    void onWheel(int delta);
    void onChar(wchar_t ch);
    void onCommand(int id);
    void onDpiChanged();
    void onTimer(UINT_PTR id);
    void onNetwork();
    HWND lobbyWindow() const;
    bool lobbyVisible() const { return lobbyVisible_; }
    void openLobby();
    bool onPanelEdge(int px, int py) const;  // the gap between board and panel: drag it to resize
    void closeLobby();
    ID2D1Factory* d2dFactory() const { return d2d_.Get(); }
    IDWriteFactory* textFactory() const { return dw_.Get(); }
    void refreshMenuChecks();

    // ---- called by the lobby ----
    void fibsConnect(const std::wstring& user, const std::wstring& pass, bool remember, bool guest, bool again = false);
    void fibsDisconnect();
    void fibsCommand(const std::wstring& cmd, bool echo);
    bool fibsConnected() const { return conn_.active(); }
    bool loadSavedLogin(std::wstring& user, std::wstring& pass);  // the last account used
    // FIBS accounts saved in Windows Credential Manager, the last one used first
    std::vector<std::wstring> savedAccounts();
    bool loadLoginFor(const std::wstring& user, std::wstring& pass);
    void forgetLogin(const std::wstring& user);
    const std::string& fibsAccount() const { return account_; }
    void showOnlineBoard();
    void watchPlayer(const std::string& name);
    std::wstring recordAgainst(const std::string& name) const;  // "5-3", our matches with them ("" if none)
    int matchesAgainst(const std::string& name) const;
    bool lobbyReadyOnly() const { return lobbyReadyOnly_; }
    void setLobbyReadyOnly(bool on) { lobbyReadyOnly_ = on; saveSettings(); }
    const std::deque<ConLine>& consoleLog() const { return conLog_; }
    // the lobby's messages: only hidden, so they come back when switched on
    bool showServerText() const { return conServer_; }
    bool showPlays() const { return conNoise_; }
    void setLobbyText(bool server, bool plays);
    int fibsTextSize() const { return textSize_; }
    // ---- docked console (main.cpp) ----
    HBRUSH ctlColor(HDC dc, HWND child);
    void dockSend();
    void paintDockHint();
    // public chat (FIBS shouts), beside the board and in the lobby
    bool shout(const std::wstring& text);
    bool publicMuted() const { return chatMuted_ || (loggedIn_ && own_.silent); }
    void setPublicMuted(bool on);
    bool reconnecting() const { return reconnectAt_ != 0; }

private:
    // ---- local game actions ----
    void newMatch(int length, Mode mode, bool confirm);
    void rollPressed();
    void applyRoll(bg::Roll r, bool physical);
    void applyOpening(int white, int black, bool physical);
    void donePressed();
    void undoPressed();
    void doublePressed();
    void takePressed(bool take);
    void nextPressed();
    void resign(bg::WinKind kind);
    void afterTurnStart();
    void clickTarget(int moverPoint, bool right);
    void persist();
    void saveSettings();
    void saveRecords();
    void recordLocalResult();
    void loadSettings();
    void setLevel(bg::AiLevel l);
    void openNewMatch();
    void showLocalCard();
    void showFibsCard(const std::wstring& result);
    bool extraButton(int id);  // assists, banner, New match screen and card buttons
    void drawNewMatchOverlay();
    void drawCard();
    void drawInviteBanner();
    void addExtraButtons();
    double ownFibsRating() const;
    // No engine while a FIBS match is on, ours or one we watch, wherever the program is looking: no suggestions, no tutor,
    // no computer opponent, no review, quiz or position setup. The same while we reconnect to a match.
    bool engineRests() const { return online_.inMatch || watch_.on || (interrupted_ && (reconnecting() || (conn_.active() && (!loggedIn_ || GetTickCount64() - loggedInAt_ < 60000)))); }
    bool interrupted_ = false;  // the connection broke in the middle of a match
    void syncEngineMatch();  // tell the GNU engine the score of the game on screen
    void recordFibsGame(const std::string& line);
    void saveFibsRecord();
    void drawFibsRecordOverlay();
    void drawFibsOpponents();
    void drawFibsProgress(D2D1_RECT_F o);
    void drawProgressGames(float x, float r, float cx0, float cx1, float lineBot, float barsH, D2D1_RECT_F o);
    // Results screen: 0-1 page tabs (Progress, Opponents), 2 Matches/Games, 3 Per hour,
    // 4 By hand / With suggestions
    D2D1_RECT_F resultsTab_[6]{};     // 5: page 2, Performance
    bool assistedPage_ = false;    // show the matches played with suggestions (else those by hand)
    bool anyAssisted() const;
    static constexpr int kOppCols = 12;
    std::vector<std::pair<D2D1_RECT_F, std::string>> oppName_;  // the names shown there (click to mark)
    D2D1_RECT_F oppHead_[kOppCols]{};  // Opponents page: column headings (click to sort)
    int oppSort_ = 1;                  // column sorted by (1: last played)
    bool oppSortDesc_ = true;
    int oppScroll_ = 0;                // first row shown (mouse wheel, arrow keys)
    bg::FibsRecord fibsRecord_;  // FIBS results by opponent (fibs_record.txt)
    void logDice(const wchar_t* who, int a, int b, bool physical, bool opening);
    void aiStep();
    void onlineStep();  // our turn on FIBS without a prompt: offer the Roll button
    void toggleFullscreen();
    void updateHint(const bg::TurnState& ts);
    void setHint(const std::vector<bg::Move>& moves, const std::wstring& label);
    void showAbout();
    // deep.cpp: GNU 3-ply, in a second process
    bool deep_ = false;            // for suggestions, the review and position setup
    int depth() const { return deep_ ? 3 : 2; }  // plies
    void depthChanged();
    EngineHelper live_, second_;   // for the game being played; for the review and position setup
    // The 2-ply work goes to a third: suggestions for a turn, and the review of matches. One at a time, in turn.
    struct QuickJob { std::string task; std::function<void(const std::string&)> done; };  // (done gets "" when it failed)
    EngineHelper quick_;
    bool quickWarm_ = false;       // it has answered, so its engine is loaded and the next answer comes at once
    QuickJob quickNow_, quickNext_;
    void quickAsk(const std::string& task, std::function<void(const std::string&)> done);
    void quickStep();
    void showHint(const bg::Board& b, int side, bg::Roll r, const std::vector<bg::Move>& moves);
    void judge(const std::filesystem::path& file, const bg::MatchRecord& m, const bg::RecGame& game, int g, int s);
    void keepStep(const std::filesystem::path& file, int g, int s, const bg::StepReview& v);
    std::string liveTask_, aiTask_, aiAnswer_;
    ULONGLONG liveSince_ = 0;
    bool engineSeen_ = false;
    std::function<void(const std::string&)> liveDone_;
    int secondFor_ = 0;            // OvReplay, OvSetup
    std::filesystem::path secondFile_;
    std::pair<int, int> secondStep_{0, 0};
    void setDeep(bool on);
    void askLive(const std::string& task, std::function<void(const std::string&)> done);
    bool aiDeep(const std::string& task, std::string& answer);
    bool aiThinking() const;
    void deepStep();
    int deeperLeft() const;        // steps of the match on the replay page
    std::wstring cubeAdviceText(bool take, const bg::Board& b, int side);
    void autoMoveStep();
    std::wstring localCubeHint();  // the same in local games (double or roll, take or pass)
    bool aiTurnNow() const;
    std::wstring sideName(int side) const;
    bg::TurnState* humanTurn();


    // ---- online (online.cpp) ----
    void onNetLine(const std::string& line);
    void captureRatingStake();
    void onBoardLine(const bg::fibs::BoardState& bs);
    void onGameText(const std::string& line);
    void onlineDone();
    void onlineSend(const std::string& cmd);
    void onlineButton(int id);
    bool onlineView() const { return onlineView_ && online_.haveBoard; }
    void say(const std::wstring& text, ConKind kind = ConKind::Plain, const std::wstring& who = L"", bool gameChat = false,
             bool publicChat = false);
    ConKind classifyLine(const std::string& line) const;
    void openResults();
    void updateDock();  // show the console next to the board while the online board is shown

    // ---- layout / drawing (render.cpp) ----
    struct Hit { enum Kind { None, Point, Bar, Tray, Button } kind = None; int p0 = 0; int button = 0; };
    enum class BtnStyle { Action, Chip, Overlay, Hidden, Check };
    struct Button {
        int id;
        D2D1_RECT_F r;
        std::wstring label;
        bool enabled;
        BtnStyle style = BtnStyle::Action;
        bool on = false;    // chips: selected / switched on
        bool glow = false;  // chips: draw attention (e.g. bear-off just started)
    };
    // how long a roll is seen before the checkers move: some bots send both at once
    ULONGLONG rollHold() const { return speed_ == 2 ? 0 : ULONGLONG(900 * animScale()); }
    bool rollLive(const ShownRoll& r) const { return r.d[0] && (!r.done || GetTickCount64() - r.at < rollHold()); }
    void drawRollOwner(D2D1_RECT_F r);
    struct View {
        ShownRoll rolls[2];  // the other player's last roll (when watching, both players')
        bg::Board board;
        const bg::TurnState* ts = nullptr;  // set while a human enters moves
        int labelSide = 0;
        std::wstring title, subtitle, names[2], cubeText, diceNote, message;
        int exp[2] = {-1, -1};         // FIBS experience (-1: not known)
        std::wstring ratingLine[2];  // FIBS: rating, and the change on a win / loss of this match
        int score[2] = {0, 0};
        int onTurn = -1;
        std::vector<int> dice;
        std::vector<bool> used;
        int diceSide = 0;
        std::vector<std::wstring> history;
        std::vector<bg::Move> hint;      // recommended play (mover's numbering), when shown
        int hintSide = 0;
        std::wstring hintText;
    };
    void drawHint();
    void drawHintText(D2D1_RECT_F r);
    void buildView();
    void layout();
    Hit hitTest(float x, float y) const;
    void createDeviceResources();
    void drawBoard();
    // boards.cpp
    BoardLook look_ = kBoardLooks[0];      // what is drawn with now
    std::vector<OwnBoard> ownBoards_;            // the player's boards (own_boards.txt)
    int boardChoice_ = 0;                  // kBoardLooks, or kOwnBoard + ownBoards_ (saved)
    ComPtr<ID2D1Bitmap> boardLayer_, thumbLayer_;
    float boardLayerKey_[6]{}, thumbKey_[5]{};
    BoardLook chosenLook(int i) const;
    void setLook(const BoardLook& l);
    ComPtr<ID2D1Bitmap> toLayer(const std::function<void()>& draw);
    void drawBoardArt(bool labels);
    void drawPoint(int p0, float x, bool top, float innerT, float innerB);
    void drawScene(int scene, D2D1_RECT_F r);
    void drawExotic(int scene, D2D1_RECT_F r);
    void fillDown(D2D1_RECT_F r, const std::vector<D2D1_GRADIENT_STOP>& stops);
    void glow(float x, float y, float rx, float ry, D2D1_COLOR_F c, float core = 0);
    void drawSlab(D2D1_RECT_F r, int side);
    void line(D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_COLOR_F c, float w);
    void poly(const std::vector<D2D1_POINT_2F>& p, D2D1_COLOR_F c, float stroke = 0);
    void penLine(D2D1_POINT_2F a, D2D1_POINT_2F b, int seed, float w, float wander, float alpha = 1);
    void grain(D2D1_RECT_F r, bool upright, int seed, unsigned c, float strength);
    void fan(float x, float y, float size, float dir, D2D1_COLOR_F c);
    void boardButtons(std::vector<Button>& out);
    void drawBoardsOverlay();
    bool boardButton(int id);
    // the board editor: beside the board, which changes while you work
    struct Picker {
        int tab = 0;                  // colours, background
        int part = 0;                 // which of the six colours
        float h = 0, s = 0, v = 0;    // 0..1
        std::wstring hex;             // being typed ("" = shows the colour)
        std::wstring note;            // what was wrong with a picture
        bool naming = false;          // typing goes to the name
        OwnBoard before;              // the board when it was opened
        int drag = 0;                 // 1 colour area, 2 hue bar, 3..5 a slider (zoom, dim, points), 6 the picture
        D2D1_POINT_2F last{};
        D2D1_RECT_F area{}, hue{}, box{}, nameBox{}, slider[3]{};
    } pick_;
    std::vector<unsigned> recent_;    // colours chosen lately, latest first (saved)
    std::vector<int> dropped_;        // pictures taken off a board: deleted when nothing uses them
    std::map<std::pair<int, int>, ComPtr<ID2D1Bitmap>> pictures_;  // by number and longest side
    D2D1_RECT_F sceneRect_{};         // the playing area of the board on screen
    int boardTab_ = 0;
    bool askDelete_ = false;
    std::wstring boardName(int i) const;
    void loadOwnBoards();
    void saveOwnBoards();
    void makeOwn(int from, const std::wstring& name);
    void deleteOwn(int i);
    std::filesystem::path pictureFile(int id) const;
    void cleanPictures();
    std::wstring importPicture(const std::filesystem::path& file, int& id);
    ID2D1Bitmap* pictureBitmap(int id, int side);
    int pictureSide(const BoardLook& l, D2D1_RECT_F r) const;
    void drawPicture(const BoardLook& l, D2D1_RECT_F r, bool thumb);
    void choosePicture();
    void openBoards();
    std::vector<int> boardsOnTab() const;
    BoardLook* editing();             // the board of the player's own that is in use, or null
    void openPicker();
    void endNaming();
    bool pickerPress(float x, float y);
    void pickerWheel(int delta);
    void pickPart(int part);
    void setPicked(unsigned c, bool keepHue = false);
    void rememberPicked();
    void closePicker();
    void pickerLayout();
    void pickerButtons(std::vector<Button>& out);
    void drawPicker();
    void pickAt(float x, float y);
    void pickerKey(WPARAM vk);
    void pickerChar(wchar_t ch);
    // watch.cpp: a match between others, only to look at
    struct Watch {
        bool on = false, haveBoard = false;
        std::string name;              // whom we watch: side 0
        int to = 0;                    // who reads what we write (BTN_WATCH_TO)
        ULONGLONG overAt = 0;          // their match ended then: nothing more is sent to it
        bg::fibs::BoardState bs;
        bg::Board board;
        ShownRoll rolls[2];            // each player's last roll
        std::vector<std::wstring> history;
        std::wstring note;
    } watch_;
    void stopWatching();
    bool canWriteToWatched() const { return watch_.on && !watch_.overAt && conn_.active(); }
    void watchedMatchOver(const std::wstring& why);
    void watchedLeft(const std::wstring& why);
    bool sendToWatched(const std::wstring& text);
    void clearMatchDraft();
    void chatTabs(std::vector<Button>& out);
    void watchBoard(const bg::fibs::BoardState& bs);
    bool watchText(const std::string& line);
    void watchView(View& v);
    void watchButtons(std::vector<Button>& out);
    void drawWatchPanel();
    // review.cpp: matches kept, played through again and judged
    bg::fibs::Recorder recorder_;     // our match on FIBS as it is played
    struct SavedMatch {
        std::filesystem::path file;
        bg::MatchRecord m;
        std::filesystem::file_time_type stamp{};
        bg::MatchReview review;        // kept beside the match (.review)
        int left = 0;                  // steps still to be judged
        bool open = false;             // a FIBS match that can still be resumed: replay only, the engine doesn't look at it
        std::array<bg::SideReview, 2> sum;
    };
    std::vector<SavedMatch> matches_;  // the Matches page, latest first
    int matchScroll_ = 0;
    struct Replay {
        bg::MatchRecord m;
        bool open = false;             // SavedMatch::open
        std::filesystem::path file;
        int game = 0, step = 0;
        bool moved = false;            // the play has been made (else: just rolled)
        bool playing = false;
        ULONGLONG playedAt = 0;
        bg::MatchReview reviews;
        bool judged = false;           // something new to keep (keepReplay)
        int back = 0;                  // the page it was opened from
        bg::SideReview sum[2];
        int left = 1;                  // steps still to be judged
        std::wstring note;
    } replay_;
    // study.cpp: reviews in the background, the mistakes, the quiz, the Performance page
    bool matchesStale_ = true, mistakesStale_ = true;
    bool reviewing_ = false;           // TIMER_REVIEW runs
    ULONGLONG lastInput_ = 0;          // the last key or click
    void loadMatches();
    void reviewDone(SavedMatch& s);
    void keepReplay();
    bool reviewWaiting();
    int reviewsLeft() const;
    void reviewStepNow();
    std::wstring reviewsText() const;
    struct Mistake {
        int match, game, step;         // match: index in matches_
        bg::Question q;
        double error;
        std::string key;
    };
    std::vector<Mistake> mistakes_;
    int mistakeScroll_ = 0;
    int mistakesKind_ = 0;             // 0 all, 1 checker plays, 2 cube
    bool mistakesMinor_ = false, mistakesWorst_ = true;
    std::wstring mistakesNote_;
    struct Asked { int streak = 0, right = 0, wrong = 0; long long last = 0; };
    std::map<std::string, Asked> asked_;  // quiz.txt
    struct Quiz {
        bg::MatchRecord m;             // length and names only
        bg::RecGame game;              // score only
        bg::RecStep step;
        bg::StepReview review, answer; // of what was played in the match; of the answer
        bg::Question q = bg::Question::None;
        std::string key;
        std::filesystem::path file;
        int at[2] = {0, 0};            // game and step
        bg::TurnState ts;
        bool answered = false, right = false, shown = false, over = false;
        int asked = 0, good = 0;
        std::vector<std::string> seen;
    } quiz_;
    void loadQuiz();
    void saveQuiz();
    const Asked& askedAbout(const std::string& key) const;
    void collectMistakes();
    void openMistakes();
    void startQuiz(int first);         // -1: whatever is due
    void askQuiz(const Mistake& k);
    void nextQuiz();
    void answerQuiz(bool right, bool shown);
    bool quizButton(int id);
    void quizKey(WPARAM vk);
    void quizView(View& v);
    void studyButtons(std::vector<Button>& out);
    bool studyButton(int id);
    void studyKey(WPARAM vk);
    void drawMistakes();
    void drawQuizPanel();
    bool performanceLocal_ = false;    // Performance page: matches against the computer
    void drawPerformance(D2D1_RECT_F o);
    void openReplayAt(const std::filesystem::path& file, int game, int step);
    // setup.cpp: any position, and what the engine thinks of it
    struct Setup {
        bg::Position p;
        bool loaded = false, asked = false;
        bool deeper = false;           // GNU 3-ply is still to come
        int plies = 2;
        int place = 0, shown = 0;      // colour a click adds; the play whose arrows show
        bg::PositionAdvice advice;
        std::wstring note;
    } setup_;
    void openSetup();
    void closeSetup();
    void fixSetup();
    void setupFromReplay();
    void askSetup();
    void setupPress(float x, float y);
    void setupMove(int side, int from, int to);
    void setupRemove(float x, float y);
    void setupButtons(std::vector<Button>& out);
    bool setupButton(int id);
    void setupKey(WPARAM vk);
    void setupView(View& v);
    void drawSetupPanel();
    std::filesystem::path matchFile(bool fibs, long long time, const std::string& opponent) const;
    void saveFibsMatch();
    // the tutor (local games): warns once before a mistake; the same choice again goes through
    bool tutor_ = false;
    bool autoActing_ = false;          // the program plays for the player now: nothing to warn about
    std::string tutorSaid_;
    bool tutorStops(bg::RecStep::Kind kind);
    void saveLocalMatch();
    void importMatches();
    void openMatches();
    void openReplay(int i);
    const bg::RecStep* replayStep() const;
    void replayMove(int by);
    void replayGame(int g);
    void replayMistake(int by);
    void reviewSome();
    void replayView(View& v);
    void exportMat();
    D2D1_RECT_F matchesPage() const;
    // guide.cpp
    int guideTopic_ = 0;
    float guideScroll_ = 0;
    void openGuide(int topic);
    int guideKeysTopic() const;
    void guideButtons(std::vector<Button>& out);
    bool guideButton(int id);
    void guideKey(WPARAM vk);
    void drawGuide();
    void guideNumber(D2D1_POINT_2F at, int n);
    ID2D1Bitmap* guidePicture(int id);
    int matchRows() const;
    void matchButtons(std::vector<Button>& out);
    bool matchButton(int id);
    void matchKey(WPARAM vk);
    void drawMatches();
    void drawReplayPanel();
    void drawCheckers();
    void drawHighlights();
    void drawPanel();
    void drawBrand();              // the wordmark over the side panel
    D2D1_RECT_F brand_{};
    ComPtr<ID2D1Bitmap> brandMark_;
    void drawStatsOverlay();
    void drawButton(const Button& b);
    void drawRecordsOverlay();
    void drawDie(D2D1_RECT_F r, int value, int side, bool dim);
    void drawChecker(float cx, float cy, int side, int count, float radius = -1, float lift = 0);
    // checker animation: any change of the shown board slides the checkers that moved
    struct Flight {
        int side;
        D2D1_POINT_2F from, to;
        float delay;  // ms after the animation starts
    };
    D2D1_POINT_2F slotPos(int side, int slot, int index) const;  // slot: 0 bar, 1..24 display point, 25 off
    void startAnimation(const bg::Board& from, const bg::Board& to);
    void drawFlights();
    bool animating() const { return !flights_.empty(); }
    std::vector<Flight> flights_;
    bg::Board restBoard_;   // shown board minus checkers still in flight
    bg::Board shownBoard_;  // last board the animation reached
    bool haveShown_ = false, shownOnline_ = false, rollHeld_ = false;
    ULONGLONG animStart_ = 0;
    float animEnd_ = 0;
    void fillRect(D2D1_RECT_F r, D2D1_COLOR_F c);
    void text(const std::wstring& s, D2D1_RECT_F r, IDWriteTextFormat* f, D2D1_COLOR_F c);
    float textWidth(const std::wstring& s, IDWriteTextFormat* f);
    float paragraph(const std::wstring& s, D2D1_RECT_F r, IDWriteTextFormat* f, D2D1_COLOR_F c);  // over several lines; its height
    float pointX(int p0) const;
    bool pointTop(int p0) const { return p0 >= 13; }
    int toDisplay(int side, int pt) const { return side == 0 ? pt : 25 - pt; }
    void rebuildButtons();

    HWND hwnd_ = nullptr;
    HINSTANCE inst_ = nullptr;
    float dpiScale_ = 1.0f;
    ComPtr<ID2D1Factory> d2d_;
    ComPtr<ID2D1RenderTarget> rt_;           // what is drawn to: the window (hwndRt_) or printDc_
    ComPtr<ID2D1HwndRenderTarget> hwndRt_;
    HDC printDc_ = nullptr;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1RadialGradientBrush> gradW_, gradB_;  // 3D checker bodies
    ComPtr<IDWriteFactory> dw_;
    ComPtr<IDWriteTextFormat> fmtCardTitle_, fmtCardScore_;  // the match-over card
    ComPtr<IDWriteTextFormat> fmtTinyL_, fmtTinyR_;  // 10.5 pt, left / right aligned
    ComPtr<IDWriteTextFormat> fmt_, fmtSmall_, fmtMono_, fmtBold_, fmtCenter_, fmtTiny_, fmtSmallCenter_;

    float W_ = 0, H_ = 0;
    D2D1_RECT_F board_{}, panel_{};
    float bx_ = 0, by_ = 0, bw_ = 0, bh_ = 0, frameX_ = 0, frameY_ = 0;
    float colW_ = 0, barW_ = 0, trayW_ = 0, ph_ = 0, cd_ = 0;
    std::vector<Button> buttons_;
    View view_;

    // local game
    bg::Match match_{5};
    Mode mode_ = Mode::TwoPlayer;
    bg::AiLevel aiLevel_ = bg::AiLevel::Expert;
    const int aiSide_ = 1;  // the computer plays Black
    std::vector<bg::Move> aiMoves_;
    size_t aiIdx_ = 0;
    bool aiPlanned_ = false;
    bg::Dice dice_;
    bg::DiceStats stats_;
    bg::DiceStats fibsStats_;   // rolls seen in our FIBS matches (fibs_dice_stats.txt)
    bool statsFibsPage_ = false;  // dice statistics screen shows the FIBS page
    void recordFibsDice(const std::string& line);
    void openSessionLog();
    bool physicalDice_ = false;
    bool awaitingManual_ = false;
    std::vector<int> manual_;
    int selected_ = -1;
    // A checker being dragged: from a point of the player on turn (25 = bar). A press that doesn't move is a click.
    struct Drag {
        int from = -1;
        bool moved = false;
        D2D1_POINT_2F start{}, at{};
        int side = -1;       // position setup: whose checker
        bool empty = false;  // ... and nothing there to drag
    } drag_;
    void dropChecker(const Drag& d, bool released);
    void setupDrop(const Drag& d, bool released);
    int hitPoint(const Hit& h, int side) const;  // in the player's own numbering; -1 = nowhere
    enum Overlay { OvNone = 0, OvStats = 1, OvRecords = 2, OvNewMatch = 3, OvCard = 4, OvFibsRecord = 5, OvOptions = 6, OvBoards = 7, OvPicker = 8, OvMatches = 9, OvReplay = 10, OvWatch = 11, OvMistakes = 12, OvQuiz = 13, OvSetup = 14, OvGuide = 15 };
    // pages with the board and a side panel of their own
    bool boardPage() const { return overlay_ == OvReplay || overlay_ == OvWatch || overlay_ == OvQuiz || overlay_ == OvSetup; }
    int overlay_ = OvNone;
    // New match screen choices
    Mode nmMode_ = Mode::VsComputer;
    bg::AiLevel nmLevel_ = bg::AiLevel::Expert;
    int nmLen_ = 2;  // index into kMatchLengths
    // match summary card (local or FIBS)
    struct Card {
        std::wstring title;
        std::wstring score, under;     // "7 – 0", and the small line under it
        std::vector<std::wstring> lines;
        bool fibs = false;
        bool won = true;
        double rating = 0, change = 0; // local matches; on FIBS they are looked up when FIBS has them
        double fibsRatingBefore = 0;
    } card_;
    bg::AiLevel matchLevel_ = bg::AiLevel::Expert;  // level the current match counts at (lowest used)
    double lastRatingDelta_ = 0;
    D2D1_RECT_F subtitleRect_{};
    double fibsRatingStart_ = 0;
    bg::Records records_;
    // options
    int sounds_ = 2;               // 0 off, 1 quiet, 2 normal
    int soundSet_ = 0;             // 0 wood, 1 classy, 2 corny
    // celebrate.cpp: the animation at the end of a game or a match
    bool celebrate_ = true;
    struct Party {
        ULONGLONG at = 0;          // when it began (0: none)
        bool won = false, match = false;
        std::wstring line;
    } party_;
    ULONGLONG endSoundAt_ = 0;
    void celebrate(bool won, bool match, const std::wstring& line);
    void endParty();
    bool celebrating() const;
    float partyLength() const;
    void drawParty();
    D2D1_RECT_F cardRect() const;
    ULONGLONG localNextAt_ = 0;    // when the next game of a local match starts by itself
    bool turnRang_ = false;        // the bell of this turn has rung
    std::string soundDice_;        // the dice last heard
    void turnSound();
    int speed_ = 0;                // speed: 0 normal, 1 fast, 2 instant (no animation)
    UINT tickMs() const { return speed_ == 0 ? 450 : speed_ == 1 ? 150 : 40; }
    float animScale() const { return speed_ == 0 ? 1.0f : 0.5f; }
    void drawOptionsOverlay();
    bool optionChoice(int row, int choice);  // Options panel click; false if not a choice
    struct OptionPlace { int section, row; D2D1_RECT_F r; };  // row -1: the section's heading
    std::vector<OptionPlace> optionPlaces() const;
    void waitStep();
    int waitLong() const;          // seconds of waiting after which leaving is offered
    std::wstring waitText() const;
    int optionValue(int row) const;
    bool lobbyReadyOnly_ = false;  // lobby player list: only players ready to play
    bool showHint_ = false;     // suggestions in local games
    bool autoBearoff_ = true;   // bear off by a fixed rule once the race is on and all are home (Options)
    bool cubeYes_ = false;      // what cubeHintText_ says: take, double
    std::string cubeHintKey_;
    std::wstring cubeHintText_;
    std::string hintKey_;
    std::vector<bg::Move> hintMoves_;
    std::wstring hintText_;
    bool fullscreen_ = false;
    std::deque<ConLine> conLog_;
    bool conServer_ = true;  // the lobby shows FIBS's own lines
    ULONGLONG commandAt_ = 0;  // the player's last command: its answer is always shown
    bool conNoise_ = false;  // show other players' match results etc.
    int fibsAtStart_ = 1;  // 0 off, 1 on (last account used)
    bool conDetails_ = true; // add rating, experience, client... after player names in the console
    std::wstring withPlayerDetails(const std::wstring& text, std::wstring& who) const;
    ConsoleView dock_;
    HWND dockInput_ = nullptr;
    HBRUSH conBrush_ = nullptr;
    HFONT dockFont_ = nullptr;
    int dockState_ = 0;  // 0 a match of ours, 1 watching but nothing can be sent, 2 watching
    ULONGLONG watchSaidAt_ = 0;
    bool dockShown_ = false;
    // Two chats share the panel beside the board. Each keeps its own unsent text, so a message
    // typed for the opponent can't end up in front of everyone.
    int chatView_ = 0;         // beside the board: 0 match, 1 public, 2 both
    bool dockPublic_ = false;  // the box writes to everyone. With both chats open only for one line, then to the opponent again
    bool greetingOn_ = false;      // Options: put greeting_ in the match chat's box when a new match starts
    std::wstring greeting_;        // greeting.txt
    bool editGreeting();
    void greetingPressed();
    void offerGreeting();
    // Asks for one line of text in a small dialog. False if cancelled.
    bool askLine(HWND owner, const wchar_t* title, const wchar_t* prompt, std::wstring& text, size_t longest);
    bool chatMuted_ = false;       // public chat hidden (saved)
    int dockUnread_[2] = {0, 0};   // lines that came while the other chat was open: match, public
    std::wstring dockDraft_[2];
    ULONGLONG shoutAt_ = 0;        // our last shout: FIBS's complaint about it belongs in the public chat
    void setDockPublic(bool pub);
    void setChatView(int view);
    void refreshDock();
    // Offline forced moves and auto-roll
    bool autoForced_ = true, autoRoll_ = true, autoReconnect_ = true;
    int textSize_ = 1;           // FIBS messages: 0 small, 1 normal, 2 large
    bool autoNext_ = false;      // the next game of a local match starts after a pause
    bool autoRollBear_ = false;  // rolls during an automatic bear-off, also when a double is possible
    std::vector<bg::Move> localMoves_;
    size_t localIdx_ = 0;
    ULONGLONG playedAt_ = 0;       // when a right-click played the last checker of a turn, and when a right-click confirmed one
    ULONGLONG confirmedAt_ = 0;
    ULONGLONG diceAt_ = 0;         // when the dice of this turn appeared (right-click)
    bg::BearoffMode bearoffStyle_ = bg::BearoffMode::Best;  // chosen in Options, kept while it is switched off
    bool localBear_ = false;       // it is a bear-off, not a forced move
    bool localActive_ = false, localTried_ = false;  // playing a forced move; looked at this turn already
    void setAutoBearoff(bool on);
    bool raceBear_ = false;  // Auto bear-off starts once the race is on, not only when all are home
    bool autoBears(const bg::Board& b, int side, bg::BearoffMode style, bool gammonsCount) const;  // Auto bear-off plays this turn
    bool autoBearsLocal(const bg::Board& b, int side) const;
    bool autoBearsFibs() const;
    bg::BearoffMode bearoffStyle() const;  // the style that plays now
    bg::Play bearoffPlay(const bg::Board& b, int side, bg::Roll r);
    void localAutoStep();
    void localAuto();
    // Reconnect: only after FIBS dropped a login that worked and that the player didn't end
    bool stayConnected_ = false;
    ULONGLONG reconnectAt_ = 0, loggedInAt_ = 0;
    int reconnectTries_ = 0;
    void connectionLost();
    void reconnectTick();
    bool dockVisible_ = false;  // ... and not hidden behind the results pages
    float dockW_ = 0, dockTop_ = 0, histBottom_ = 0;
    float liftButtons_ = 0, liftSwitches_ = 0;  // in a low window the panel's lines close up, to leave room for the chat
    WINDOWPLACEMENT prevPlacement_{sizeof(WINDOWPLACEMENT)};
    std::wstring message_;
    std::wstring rolled_;   // this turn's roll in words: the line to come back to while its checkers are moved
    bool firstRoll_ = false;  // ... and this is that roll
    bool howTo_ = false;    // how checkers are moved is told with the player's first roll of a game only
    int lastLength_ = 5;
    std::filesystem::path dataDir_;
    // The FIBS account whose results are loaded: each has its own folder accounts\<name>\.
    std::string account_;
    // this account's rating over time and its matches (history.txt), for the results charts
    struct RatingPoint { long long t = 0; double rating = 0; int exp = 0; };
    bool progressPerHour_ = false;     // Progress page rating chart: rating per hour on top (H)
    struct MatchPoint {
        long long t = 0;
        bool won = false, assisted = false;
        int length = 0, seconds = 0;
        double change = 0;   // rating points won or lost (FIBS's formula)
        double expected = 0; // FIBS's win chance for us at the start, 0..1
        std::string opp;
        double oppRating = 0;  // theirs at the start (0: not recorded)
        double oppAfter = 0;   // and after the match (FIBS's formula)
    };
    // what is known of an opponent apart from finished matches
    struct OppSeen {
        double first = 0, latest = 0;  // their rating when a match with them started
        long long last = 0;            // the last time a match started or stopped
        bool unfinished = false;       // a match FIBS keeps saved, with its score so far
        int ours = 0, theirs = 0;
    };
    std::map<std::string, OppSeen> oppSeen_;
    static double ratingAfter(const MatchPoint& p, int oppExp);
    struct GamePoint {
        long long t = 0;
        bool won = false, assisted = false;
        int points = 0, kind = 0, length = 0;
        std::string opp;
    };
    std::vector<GamePoint> gameHist_;
    bool progressGames_ = false;  // Progress page: games instead of matches (key G)
    std::vector<RatingPoint> ratingHist_;
    std::vector<MatchPoint> matchHist_;
    double expectedWin_ = 0;
    void loadHistory();
    void seenOpponent(const std::string& opp, long long t, double rating);
    void leftOpponent(const std::string& opp, long long t, int ours, int theirs);
    void appendHistory(const std::string& line);
    void recordRating(double rating, int exp);
    void recordMatchHistory(bool won);
    // ---- connection watch (online.cpp): a silent connection is asked, then dropped and made again
    void connectionWatch();
    void beginMatch(const std::string& opp, bool resumed);
    ULONGLONG watchTickAt_ = 0;    // the last watch (a long gap: the PC slept)
    ULONGLONG watchFrom_ = 0;      // silence counts from here at the earliest (after a sleep)
    ULONGLONG probeAt_ = 0;        // asked FIBS for a sign of life, no answer yet
    bool adoptMatch_ = false;      // FIBS says we are playing and we didn't know: take the match over
    std::string settingsText();
    void recordLeftMatch(const std::string& reason);
    bool opponentLeftLine(const std::string& line) const;
    ULONGLONG logOpenedAt_ = 0;    // the session log file: a new one every day
    int resultsPage_ = 0;  // results screen: 0 progress (charts), 1 opponents
    std::filesystem::path accountDir() const;
    void switchAccount(const std::string& name);
    void loadAccountData();

    // online
    bg::fibs::Connection conn_;
    std::unique_ptr<Lobby> lobby_;
    bool lobbyOpen_ = false;     // the player wants to see it ...
    bool lobbyVisible_ = false;  // ... and no page needs the room
    Lobby& lobby();              // made when it is first needed
    void updateLobby();
    int gameWidth_ = 0, lobbyWidth_ = 0;  // the side panel, set by dragging its edge (0: the usual width)
    bool panelLeft_ = false;              // the side panel stands left of the board (Options)
    bool edge_ = false;                   // ... being dragged now
    bool boardFits_ = true;               // the board is in view and keeps its proportions (false: a page fills the window)
    void widenWindow(float dips);
    OnlineGame online_;
    bool onlineView_ = false;
    bool loginSent_ = false, loggedIn_ = false, guest_ = false;
    std::string user_, pass_;
    bool keepPass_ = false;  // to Windows Credential Manager, once FIBS has accepted it
    std::string lastServerLine_;
    bool inMotd_ = false;
    static constexpr size_t kNoteLength = 200;
    std::map<std::string, Person> people_;
    D2D1_RECT_F oppNameRect_{};          // the opponent's name in the side panel
    void loadPeople();
    void savePeople();
    void setPerson(const std::string& name, const Person& p);
    bool editNote(HWND owner, const std::string& name);
    std::map<std::string, bool> marks_;  // players you marked yourself: true = bot, false = person (marks.txt)
    void loadMarks();
    void markPlayer(const std::string& name, int mark);  // 0 automatic, 1 person, 2 bot
    bg::PlayerKind autoKind(const std::string& name) const;
    std::map<std::string, bg::fibs::WhoInfo> who_;
    // Our unfinished matches, as FIBS lists them ("show saved", asked after the login and when a match ends)
    struct Unfinished { int length = 0, ours = 0, theirs = 0; };  // length 0 = unlimited
    std::map<std::string, Unfinished> saved_;
    ULONGLONG savedQuiet_ = 0;  // we asked, not the player: the answer isn't shown until then
    void askSaved();
    bool savedLine(const std::string& line);  // true: part of an answer nobody needs to see
    bg::fibs::OwnInfo own_;

};
