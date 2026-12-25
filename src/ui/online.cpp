// FIBS online play: connection handling, CLIP messages, and our own match state.
#include <windows.h>
#include <winioctl.h>
#include <wincred.h>

#include <cstdlib>
#include <algorithm>
#include <ctime>
#include <regex>
#include <set>
#include <cmath>
#include <fstream>
#include <sstream>
#include <filesystem>

#include "ui/app.h"
#include "core/gnubg_engine.h"
#include "version.h"
#include "ui/lobby.h"

using namespace bg;

namespace {
const wchar_t* kCredTarget = L"FIBSMaster:FIBS";

std::wstring widen(const std::string& s) {
    std::wstring w;
    for (unsigned char c : s) w += wchar_t(c);
    return w;
}
std::string narrow(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s += c < 128 ? char(c) : '?';
    return s;
}
bool startsWith(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
std::string lower(std::string s) {
    for (char& c : s) c = char(tolower((unsigned char)c));
    return s;
}
// `name` appears in `line` as a whole word (so "al" does not match "alice").
bool hasWord(const std::string& line, const std::string& name) {
    if (name.empty()) return false;
    auto isName = [](char c) { return isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    for (size_t p = line.find(name); p != std::string::npos; p = line.find(name, p + 1)) {
        bool startOk = p == 0 || !isName(line[p - 1]);
        bool endOk = p + name.size() >= line.size() || !isName(line[p + name.size()]);
        if (startOk && endOk) return true;
    }
    return false;
}
}  // namespace

// ------------------------------------------------------------------ credentials
// One saved login per FIBS account: "FIBSMaster:FIBS:<name>".
static std::wstring accountTarget(const std::wstring& user) { return std::wstring(kCredTarget) + L":" + user; }

static bool readCred(const std::wstring& target, std::wstring& user, std::wstring& pass) {
    PCREDENTIALW c = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &c)) return false;
    user = c->UserName ? c->UserName : L"";
    pass.assign(reinterpret_cast<wchar_t*>(c->CredentialBlob), c->CredentialBlobSize / sizeof(wchar_t));
    CredFree(c);
    return !user.empty();
}

// FIBSMASTER_TEST_ACCOUNTS=name,name,...: made-up accounts for the automated tests (with a test
// server only); the real saved logins are then never read or written.
static bool testAccounts(std::vector<std::wstring>* out) {
    wchar_t* env = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&env, &len, L"FIBSMASTER_TEST_ACCOUNTS") != 0 || !env) return false;
    std::wstring v = env;
    free(env);
    if (out) {
        size_t a = 0;
        while (a <= v.size()) {
            size_t b = v.find(L',', a);
            if (b == std::wstring::npos) b = v.size();
            if (b > a) out->push_back(v.substr(a, b - a));
            a = b + 1;
        }
    }
    return true;
}

bool App::loadLoginFor(const std::wstring& user, std::wstring& pass) {
    std::vector<std::wstring> test;
    if (testAccounts(&test)) {
        bool known = std::find(test.begin(), test.end(), user) != test.end();
        pass = known ? L"testpass" : L"";
        return known;
    }
    std::wstring u;
    if (readCred(accountTarget(user), u, pass) && u == user) return true;
    SecureZeroMemory(pass.data(), pass.size() * sizeof(wchar_t));
    pass.clear();
    return false;
}

bool App::loadSavedLogin(std::wstring& user, std::wstring& pass) {
    auto all = savedAccounts();
    if (all.empty()) return false;
    user = all[0];
    return loadLoginFor(user, pass);
}

std::vector<std::wstring> App::savedAccounts() {
    std::vector<std::wstring> out;
    DWORD n = 0;
    PCREDENTIALW* list = nullptr;
    if (testAccounts(&out)) {
    } else if (CredEnumerateW((std::wstring(kCredTarget) + L":*").c_str(), 0, &n, &list)) {
        for (DWORD i = 0; i < n; ++i) {
            std::wstring u = list[i]->UserName ? list[i]->UserName : L"";
            if (!u.empty() && std::find(out.begin(), out.end(), u) == out.end()) out.push_back(u);
        }
        CredFree(list);
    }
    std::sort(out.begin(), out.end());
    // the account used last comes first
    std::wstring last = widen(account_);
    auto it = std::find(out.begin(), out.end(), last);
    if (it != out.end()) std::rotate(out.begin(), it, it + 1);
    return out;
}

void App::forgetLogin(const std::wstring& user) {
    if (testAccounts(nullptr)) return;
    CredDeleteW(accountTarget(user).c_str(), CRED_TYPE_GENERIC, 0);
}

static void saveLogin(const std::wstring& user, const std::wstring& pass) {
    std::wstring target = accountTarget(user);
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = const_cast<wchar_t*>(target.c_str());
    c.UserName = const_cast<wchar_t*>(user.c_str());
    c.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<wchar_t*>(pass.data()));
    c.CredentialBlobSize = DWORD(pass.size() * sizeof(wchar_t));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    CredWriteW(&c, 0);
}

HWND App::lobbyWindow() const { return lobby_ ? lobby_->hwnd() : nullptr; }

// ------------------------------------------------------------------ connection
void App::fibsConnect(const std::wstring& user, const std::wstring& pass, bool remember, bool guest, bool again) {
    if (!again) reconnectTries_ = 0;
    stayConnected_ = false;  // until FIBS accepts the login
    reconnectAt_ = 0;
    lobby();
    if (!guest && user.find(L' ') != std::wstring::npos) {
        MessageBoxW(hwnd_, L"FIBS user names cannot contain spaces.", L"FIBS", MB_ICONWARNING);
        return;
    }
    if (!guest && !again && !testAccounts(nullptr)) {
        if (!remember) forgetLogin(user);
    }
    keepPass_ = !guest && !again && remember && !testAccounts(nullptr);  // kept once FIBS has accepted it
    guest_ = guest;
    user_ = narrow(user);
    pass_ = narrow(pass);
    loginSent_ = loggedIn_ = false;
    adoptMatch_ = false;
    probeAt_ = 0;
    watch_ = Watch{};
    // a game from an earlier connection is gone; FIBS sends the board again if it is resumed
    online_ = OnlineGame{};
    who_.clear();
    saved_.clear();
    savedQuiet_ = 0;
    lobby_->playersChanged(&who_, user_);
    lobby_->setStatus(L"Connecting to FIBS...");
    lobby_->setConnected(true, false);
    // FIBSMASTER_FIBS_HOST=host[:port] points the client at a test server (development only).
    std::string host = "fibs.com";
    int port = 4321;
    char* env = nullptr;
    size_t envLen = 0;
    if (_dupenv_s(&env, &envLen, "FIBSMASTER_FIBS_HOST") == 0 && env) {
        std::string h = env;
        free(env);
        if (!h.empty()) {
            size_t c = h.find(':');
            host = h.substr(0, c);
            if (c != std::string::npos) port = std::atoi(h.c_str() + c + 1);
            say(L"Test server from FIBSMASTER_FIBS_HOST", ConKind::Notice);
        }
    }
    say(L"Connecting to " + widen(host) + L":" + std::to_wstring(port) + (guest ? L" as guest (new account)" : L"") + L"...",
        ConKind::Status);
    openSessionLog();
    conn_.start(host, port, hwnd_, WM_APP_NET);
}

// One log file per connection in fibs_sessions\, the newest 30 kept. Used to find out
// what the server sent when something goes wrong (passwords are never written).
void App::openSessionLog() {
    std::error_code ec;
    auto dir = dataDir_ / L"fibs_sessions";
    std::filesystem::create_directories(dir, ec);
    std::vector<std::filesystem::path> old;
    for (auto& e : std::filesystem::directory_iterator(dir, ec))
        if (e.path().extension() == L".txt") old.push_back(e.path());
    std::sort(old.begin(), old.end());
    // older logs are kept for game reviews: moved to archive\ (an NTFS-compressed folder,
    // so they take a fraction of the space and stay readable as plain text)
    if (old.size() > 29) {
        auto arch = dir / L"archive";
        if (!std::filesystem::exists(arch, ec)) {
            std::filesystem::create_directories(arch, ec);
            HANDLE h = CreateFileW(arch.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                USHORT fmt = COMPRESSION_FORMAT_DEFAULT;  // new files in the folder are compressed
                DWORD got = 0;
                DeviceIoControl(h, FSCTL_SET_COMPRESSION, &fmt, sizeof fmt, nullptr, 0, &got, nullptr);
                CloseHandle(h);
            }
        }
        for (size_t i = 0; i + 29 < old.size(); ++i) {
            // copy (the copy is compressed by the folder), then remove the original
            auto to = arch / old[i].filename();
            if (std::filesystem::copy_file(old[i], to, std::filesystem::copy_options::overwrite_existing, ec))
                std::filesystem::remove(old[i], ec);
        }
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"session-%04d%02d%02d-%02d%02d%02d.txt", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    conn_.setLog(dir / name);
    logOpenedAt_ = GetTickCount64();
    conn_.note(std::string("FIBS Master ") + FIBSMASTER_VERSION);
}


void App::fibsDisconnect() {
    const bool waiting = reconnecting();
    stayConnected_ = false;
    reconnectAt_ = 0;
    reconnectTries_ = 0;
    if (loggedIn_) conn_.send("bye");
    conn_.close();
    if (waiting) {
        online_.message = L"Not connected to FIBS.";
        lobby_->setStatus(L"Not connected.");
        lobby_->setConnected(false, false);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

// The connection ended without the player asking for it: try again, slower each time. A login
// that lasted two minutes starts the count afresh. Only the login is repeated: nobody is invited,
// and no match is joined.
void App::connectionLost() {
    if (!stayConnected_ || !autoReconnect_ || guest_) return;
    std::wstring p;
    const bool saved = loadLoginFor(widen(user_), p);
    SecureZeroMemory(p.data(), p.size() * sizeof(wchar_t));
    if (!saved) {
        say(L"To reconnect by itself, FIBS Master needs a saved login (tick Remember login).", ConKind::Notice);
        return;
    }
    if (loggedInAt_ && GetTickCount64() - loggedInAt_ > 120000) reconnectTries_ = 0;
    loggedInAt_ = 0;
    static const int delays[] = {10, 30, 60, 120, 300, 600};
    int d = delays[std::min(reconnectTries_, 5)];
    char* env = nullptr;  // automated tests: don't wait
    size_t len = 0;
    if (_dupenv_s(&env, &len, "FIBSMASTER_TEST_RECONNECT_SEC") == 0 && env) {
        d = std::max(1, std::atoi(env));
        free(env);
    }
    ++reconnectTries_;
    reconnectAt_ = GetTickCount64() + ULONGLONG(d) * 1000;
    const std::wstring s = L"Connection lost. Trying again in " + std::to_wstring(d) + L" s.";
    say(s, ConKind::Status);
    online_.message = s;
    lobby_->setStatus(s + L" (Stop cancels.)");
    lobby_->setConnected(false, false);
}

void App::reconnectTick() {
    if (!reconnectAt_ || conn_.active() || GetTickCount64() < reconnectAt_) return;
    std::wstring p;
    if (!loadLoginFor(widen(user_), p)) { reconnectAt_ = 0; return; }
    const OnlineGame before = online_;
    fibsConnect(widen(user_), p, false, false, true);
    SecureZeroMemory(p.data(), p.size() * sizeof(wchar_t));
    stayConnected_ = true;
    // the board stays on screen while we are away
    online_.haveBoard = before.haveBoard;
    online_.bs = before.bs;
    online_.board = before.board;
    online_.history = before.history;
    online_.message = L"Reconnecting to FIBS...";
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Is FIBS still there? A connection can die without a word (Wi-Fi gone, the PC asleep, the
// server stuck): nothing arrives, sends seem to work, and Windows may take ten minutes to say so.
// FIBS is rarely silent (other players' lines come all the time), so after 30 s of silence in a
// match (90 s otherwise) ask for something small; no sign of life for 30 s more: drop the
// connection and say so. A login that never finishes is dropped as well.
void App::connectionWatch() {
    static const ULONGLONG test = [] {  // automated tests: shorter times
        char* v = nullptr;
        size_t n = 0;
        ULONGLONG ms = 0;
        if (_dupenv_s(&v, &n, "FIBSMASTER_TEST_QUIET_SEC") == 0 && v) {
            ms = ULONGLONG(std::max(1, std::atoi(v))) * 1000;
            free(v);
        }
        return ms;
    }();
    const ULONGLONG now = GetTickCount64(), gap = watchTickAt_ ? now - watchTickAt_ : 0;
    watchTickAt_ = now;
    const bool slept = gap > 10000;
    if (slept) {
        // the clocks ran on while nothing could happen: not FIBS's silence
        watchFrom_ = now;
        conn_.note("suspended for " + std::to_string(gap / 1000) + " s (the PC slept?)");
    }
    if (!conn_.active()) {
        probeAt_ = 0;
        return;
    }
    const ULONGLONG heard = std::max<ULONGLONG>(conn_.lastReceived(), watchFrom_);
    if (!loggedIn_) {
        // (as guest someone is registering a new account, at their own pace)
        if (!guest_ && conn_.connectedAt() && now - std::max<ULONGLONG>(conn_.connectedAt(), watchFrom_) > (test ? test * 2 : 45000)) {
            conn_.note("connection watch: the login wasn't finished in time; dropping the connection");
            conn_.close();
        }
        return;
    }
    if (probeAt_ && conn_.lastReceived() >= probeAt_) probeAt_ = 0;
    if (probeAt_) {
        if (now - std::max(probeAt_, watchFrom_) > (test ? test : 30000)) {
            conn_.note("connection watch: FIBS doesn't answer; dropping the connection");
            say(L"FIBS doesn't answer any more. Dropping the connection.", ConKind::Notice);
            probeAt_ = 0;
            conn_.close();
        }
        return;
    }
    if (slept || now - heard > (test ? test : online_.inMatch ? 30000 : 90000)) {
        probeAt_ = now;
        conn_.send("whois " + (own_.name.empty() ? user_ : own_.name));
    }
}

void App::fibsCommand(const std::wstring& cmd, bool echo) {
    if (!conn_.active()) {
        say(L"Not connected to FIBS.", ConKind::Notice);
        return;
    }
    {
        std::string c = lower(narrow(cmd));
        c = c.substr(0, c.find(' '));
        // the player logs out by typing: that is not a dropped connection
        if (c == "bye" || c == "adios" || c == "quit" || c == "exit" || c == "logout" || c == "tschoe" || c == "ciao" || c == "end")
            stayConnected_ = false;
    }
    if (echo) {
        std::string last = lastServerLine_;
        for (auto& ch : last) ch = char(tolower(static_cast<unsigned char>(ch)));
        bool secret = last.find("password") != std::string::npos;
        commandAt_ = GetTickCount64();
        say(secret ? std::wstring(L"********") : cmd, ConKind::Mine);
    }
    conn_.send(narrow(cmd));
}

// Says something to everyone on FIBS. False if it was not sent.
bool App::shout(const std::wstring& text) {
    const size_t a = text.find_first_not_of(L" \t"), b = text.find_last_not_of(L" \t");
    if (a == std::wstring::npos) return false;
    const std::string last = lower(lastServerLine_);
    // FIBS may be waiting for a name or a password: that must never go to everyone
    if (!conn_.active() || !loggedIn_ || guest_ || (!fibs::clipCode(last) && last.find("password") != std::string::npos)) {
        say(L"Not sent: public chat needs a finished FIBS login.", ConKind::Notice, L"", false, true);
        return false;
    }
    shoutAt_ = GetTickCount64();
    conn_.send("shout " + narrow(text.substr(a, b - a + 1)));
    return true;
}

void App::showOnlineBoard() {
    if (!online_.haveBoard) {
        MessageBoxW(hwnd_, L"There is no online game yet. Invite a player or accept an invitation first.",
                    L"FIBS", MB_ICONINFORMATION);
        return;
    }
    onlineView_ = true;
    showWindowFront(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::onlineSend(const std::string& cmd) {
    if (!conn_.active() || !loggedIn_) {
        online_.message = L"Not connected to FIBS.";
        return;
    }
    conn_.send(cmd);
    say(widen(cmd), ConKind::Mine);
}

void App::onNetwork() {
    for (auto& ev : conn_.drain()) {
        lobby();
        switch (ev.kind) {
            case fibs::NetEvent::Connected:
                lobby_->setStatus(guest_ ? L"Connected as guest." : L"Connected. Logging in...");
                break;
            case fibs::NetEvent::Line:
                for (const std::string& part : fibs::splitGlued(ev.text)) onNetLine(part);
                break;
            case fibs::NetEvent::Disconnected:
                say(L"Disconnected: " + widen(ev.text), ConKind::Notice);
                lobby_->setStatus(L"Not connected (" + widen(ev.text) + L").");
                lobby_->setConnected(false, false);
                loggedIn_ = loginSent_ = false;
                SecureZeroMemory(pass_.data(), pass_.size());
                pass_.clear();
                who_.clear();
                if (online_.inMatch) {
                    recordLeftMatch("disconnected");
                    interrupted_ = true;
                    online_.inMatch = false;
                    online_.moving = false;
                    online_.message = L"Disconnected from FIBS. The match is saved on the server; log in again to resume.";
                }
                connectionLost();
                refreshDock();
                break;
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ incoming lines
void App::onNetLine(const std::string& line) {
    if (!line.empty() && line != "> ") {
        lastServerLine_ = line;
    }

    if (startsWith(line, "login:")) {
        if (!loginSent_) {
            loginSent_ = true;
            if (guest_) {
                conn_.send("guest");
                say(L"guest", ConKind::Mine);
            } else {
                conn_.send(std::string("login ") + kPersonClient + " 1008 " + user_ + " " + pass_);
                lobby_->setStatus(L"Logging in as " + widen(user_) + L"...");
            }
        } else if (!loggedIn_ && !guest_) {
            lobby_->setStatus(L"Login failed: FIBS did not accept that user name and password.");
            say(L"Login failed.", ConKind::Notice);
            stayConnected_ = false;  // asking again wouldn't help
            conn_.close();
        }
        return;
    }

    int code = fibs::clipCode(line);
    if (code) {
        auto t = fibs::splitWords(line);
        auto rest = [&](size_t from) {  // text after the first `from` words
            size_t pos = 0;
            for (size_t i = 0; i < from && pos != std::string::npos; ++i) {
                pos = line.find(' ', pos);
                if (pos != std::string::npos) ++pos;
            }
            return pos == std::string::npos ? std::wstring() : widen(line.substr(pos));
        };
        std::wstring who = t.size() > 1 ? widen(t[1]) : L"";
        // a blocked player: messages, says, shouts, whispers and kibitzes are not shown
        if ((code == 9 || (code >= 12 && code <= 15)) && t.size() > 1 && person(t[1]).standing == 2) return;
        switch (code) {
            case 1:
                loggedIn_ = true;
                stayConnected_ = !guest_;
                loggedInAt_ = GetTickCount64();
                if (t.size() > 1 && lower(t[1]) != "guest") switchAccount(t[1]);  // this account's results
                if (keepPass_) saveLogin(widen(user_), widen(pass_));
                keepPass_ = false;
                SecureZeroMemory(pass_.data(), pass_.size());
                pass_.clear();
                lobby_->setConnected(true, true);
                lobby_->setStatus(L"Logged in as " + who + L".");
                say(L"Logged in as " + who + L".", ConKind::Status);
                conn_.send("set boardstyle 3");
                askSaved();
                return;
            case 2:
                if (fibs::parseOwnInfo(line, own_)) {
                    recordRating(own_.rating, own_.experience);
                    if (!own_.autoboard) conn_.send("toggle autoboard");
                    if (!own_.dbl) conn_.send("toggle double");
                    refreshDock();
                    lobby_->publicChatChanged();
                    lobby_->setReady(own_.ready);
                    wchar_t buf[200];
                    swprintf(buf, 200, L"%hs  \u2022  %.2f  \u2022  %d exp", own_.name.c_str(), own_.rating, own_.experience);
                    lobby_->setStatus(buf);
                }
                return;
            case 3: inMotd_ = true; return;
            case 4: inMotd_ = false; return;
            case 5: {
                fibs::WhoInfo w;
                if (fibs::parseWho(line, w)) {
                    if (w.name == own_.name || w.name == user_) {
                        lobby_->setReady(w.ready);
                        own_.ready = w.ready;
                        wchar_t buf[200];
                        swprintf(buf, 200, L"%hs  \u2022  %.2f  \u2022  %d exp", w.name.c_str(), w.rating, w.experience);
                        lobby_->setStatus(buf);
                        recordRating(w.rating, w.experience);
                    }
                    who_[w.name] = w;
                    lobby_->playersChanged(&who_, own_.name.empty() ? user_ : own_.name);
                }
                return;
            }
            case 6: return;
            case 7:
                if (t.size() > 1 && person(t[1]).standing == 1) say(L"Your friend " + who + L" logged in.", ConKind::Status);
                return;
            case 8:
                if (t.size() > 1) {
                    who_.erase(t[1]);
                    lobby_->playerLeft(t[1]);
                    lobby_->playersChanged(&who_, own_.name);
                    if (watch_.on && t[1] == watch_.name) watchedLeft(who + L" has left FIBS.");
                    else if (watch_.on && t[1] == watch_.bs.opponent) watchedMatchOver(who + L" has left FIBS.");
                    if (online_.inMatch && t[1] == online_.bs.opponent) {
                        recordLeftMatch("opponent-disconnected");
                        online_.inMatch = false;
                        online_.moving = false;
                        online_.message = who + L" disconnected. FIBS saved the match; you can resume it later.";
                    }
                }
                return;
            case 9: say(rest(3), ConKind::Chat, who + L" (message)"); return;
            case 10: say(L"Message delivered to " + who + L".", ConKind::Status); return;
            case 11: say(L"Message saved for " + who + L".", ConKind::Status); return;
            case 12: say(rest(2), ConKind::Chat, who, true); return;
            case 13: say(rest(2), who == L"TourneyBot" ? ConKind::Noise : ConKind::Shout, who, false, true); return;
            case 14: say(rest(2), ConKind::Chat, who + L" (whisper)", true); return;
            case 15: say(rest(2), ConKind::Chat, who + L" (kibitz)", true); return;
            case 16: say(rest(2), ConKind::Chat, L"You \u2192 " + who, true); return;
            case 17: shoutAt_ = 0; say(rest(1), ConKind::Shout, L"You", false, true); return;
            case 18: say(rest(1), ConKind::Chat, L"You (whisper)", true); return;
            case 19: say(rest(1), ConKind::Chat, L"You (kibitz)", true); return;
        }
    }
    if (inMotd_) { say(widen(line), ConKind::Banner); return; }

    if (startsWith(line, "board:")) {
        fibs::BoardState bs;
        if (fibs::parseBoard(line, bs) && bs.isOwnGame()) {
            onBoardLine(bs);
        } else if (!bs.isOwnGame()) {
            watchBoard(bs);
        }
        return;
    }
    if (line.empty() || line == "> ") return;
    {   // invitations of blocked players: "Bob wants to play a 5 point match with you.", then "Type 'join Bob' to accept."
        const std::string who = startsWith(line, "Type 'join ") ? line.substr(11, line.find('\'', 11) - 11) : line.substr(0, line.find(' '));
        if (person(who).standing == 2 && (startsWith(line, "Type 'join ") || (line.find(" wants to ") != std::string::npos && line.find("match with you") != std::string::npos))) return;
    }
    if (savedLine(line)) return;
    if (!watchText(line)) onGameText(line);
    // FIBS's answer to a shout it didn't pass on belongs in the public chat
    const bool aboutShout = shoutAt_ && GetTickCount64() - shoutAt_ < 5000 && startsWith(line, "** ") && lower(line).find("shout") != std::string::npos;
    if (aboutShout) shoutAt_ = 0;
    // how what we wrote to a match we watch was received
    const bool heard = watchSaidAt_ && GetTickCount64() - watchSaidAt_ < 5000 && startsWith(line, "** ") &&
                       (line.find(" heard you") != std::string::npos || line.find("won't listen") != std::string::npos ||
                        line.find("no one called") != std::string::npos || line.find("talk if you") != std::string::npos ||
                        line.find("not watching or playing") != std::string::npos);
    say(widen(line), classifyLine(line), L"", heard, aboutShout);
    if (heard && watch_.on && line.find("not watching or playing") != std::string::npos) watchedLeft(L"FIBS says you are not watching any more.");
}

// Dice of our own FIBS matches, both players, for the FIBS dice statistics. Rolls in
// games we only watch are not counted (the name must be our opponent's).
void App::recordFibsDice(const std::string& line) {
    if (!online_.inMatch) return;
    const std::string& opp = online_.opponent.empty() ? online_.bs.opponent : online_.opponent;
    static const std::regex reRoll(R"(^(\S+) rolls? ([1-6]) and ([1-6]))");
    static const std::regex reOpen(R"(^You rolled ([1-6]), (\S+) rolled ([1-6]))");
    std::smatch m;
    if (std::regex_search(line, m, reRoll)) {
        int side = m[1] == "You" ? 0 : m[1] == opp ? 1 : -1;
        if (side < 0) return;
        fibsStats_.recordRoll(side, Roll{std::stoi(m[2]), std::stoi(m[3])});
    } else if (std::regex_search(line, m, reOpen) && m[2] == opp) {
        fibsStats_.recordOpeningDie(0, std::stoi(m[1]));
        fibsStats_.recordOpeningDie(1, std::stoi(m[3]));
    } else {
        return;
    }
    fibsStats_.save(dataDir_ / L"fibs_dice_stats.txt");
}

// Our own game just ended: add it to the FIBS record (by opponent, by hand or with suggestions).
void App::recordFibsGame(const std::string& line) {
    if (!online_.inMatch || online_.opponent.empty()) return;
    static const std::regex reWin(R"(^(\S+) wins? the game and gets? (\d+) points?)");
    static const std::regex reGiveUp(R"(^(\S+) gives? up\. (\S+) wins? (\d+) points?)");
    static const std::regex reAccept(R"(^(\S+) accepts? and wins? (\d+) points?)");
    std::smatch m;
    std::string winner;
    int points = 0;
    if (std::regex_search(line, m, reWin) || std::regex_search(line, m, reAccept)) {
        winner = m[1];
        points = std::stoi(m[2]);
    } else if (std::regex_search(line, m, reGiveUp)) {
        winner = m[2];
        points = std::stoi(m[3]);
    } else {
        return;
    }
    if (winner != "You" && winner != online_.opponent) return;  // someone else's game
    celebrate(winner == "You", false, (winner == "You" ? std::wstring(L"You win ") : widen(winner) + L" wins ") + std::to_wstring(points) + (points == 1 ? L" point" : L" points"));
    const bool assisted = online_.assisted;
    if (auto it = who_.find(online_.opponent); it != who_.end()) fibsRecord_.noteClient(online_.opponent, it->second.client);
    // single, gammon or backgammon: points over the cube (FIBS scores the full value, resignations too)
    int cube = std::max(1, online_.bs.cube), kind = 0;
    if (points > 0 && points % cube == 0 && points / cube <= 3) kind = points / cube;
    fibsRecord_.addGame(online_.opponent, assisted, winner == "You", points, kind);
    saveFibsRecord();
    if (!account_.empty()) {
        GamePoint g{(long long)time(nullptr), winner == "You", assisted, points, kind, online_.bs.matchLength, online_.opponent};
        gameHist_.push_back(g);
        char gb[200];
        snprintf(gb, sizeof gb, "g %lld %d %d %d %d %d %s", g.t, g.won ? 1 : 0, g.points, g.assisted ? 1 : 0, g.kind, g.length,
                 g.opp.c_str());
        appendHistory(gb);
    }
    const auto& bs = online_.bs;
    conn_.note(std::string("RESULT game ") + (winner == "You" ? "won" : "lost") + " " + std::to_string(points) +
               " point(s) vs " + online_.opponent + kindTag(online_.opponent) + ", played " +
               (assisted ? "with suggestions" : "by hand") + ", " +
               (bs.unlimited() ? std::string("unlimited") : std::to_string(bs.matchLength) + "-point match") +
               ", score before " + std::to_string(bs.score[0]) + "-" + std::to_string(bs.score[1]) +
               ", cube " + std::to_string(bs.cube));
}

// ------------------------------------------------------------------ rating history (history.txt)
// r <unix time> <rating> <experience>                       our rating whenever it changes
// m <unix time> <won> <length> <with suggestions> <seconds> <rating change> <FIBS win chance> <opponent>
// o <unix time> <opponent> <their rating> <their experience>  a match with them starts or goes on
// g <unix time> <won> <points> <with suggestions> <1 single, 2 gammon, 3 backgammon, 0 unknown> <match length> <opponent>
void App::loadHistory() {
    ratingHist_.clear();
    matchHist_.clear();
    gameHist_.clear();
    oppSeen_.clear();
    std::ifstream f(accountDir() / L"history.txt");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        std::string k;
        ss >> k;
        if (k == "r") {
            RatingPoint p;
            if (ss >> p.t >> p.rating >> p.exp) ratingHist_.push_back(p);
        } else if (k == "g") {
            GamePoint g;
            int won = 0, ap = 0;
            if (ss >> g.t >> won >> g.points >> ap >> g.kind >> g.length >> g.opp) {
                g.won = won != 0;
                g.assisted = ap != 0;
                gameHist_.push_back(g);
            }
        } else if (k == "m") {
            MatchPoint p;
            int won = 0, ap = 0;
            if (ss >> p.t >> won >> p.length >> ap >> p.seconds >> p.change >> p.expected >> p.opp) {
                p.won = won != 0;
                p.assisted = ap != 0;
                int oppExp = 0;
                if (!(ss >> p.oppRating)) p.oppRating = 0;
                if (!(ss >> oppExp)) oppExp = 400;
                p.oppAfter = ratingAfter(p, oppExp);
                matchHist_.push_back(p);
                oppSeen_[p.opp].unfinished = false;
            }
        } else if (k == "o") {
            long long t = 0;
            std::string opp;
            double rating = 0;
            if (ss >> t >> opp >> rating) seenOpponent(opp, t, rating);
        } else if (k == "l") {
            long long t = 0;
            std::string opp, why;
            int length = 0, ours = 0, theirs = 0;
            if (ss >> t >> opp >> why >> length >> ours >> theirs) leftOpponent(opp, t, ours, theirs);
        }
    }
}

void App::seenOpponent(const std::string& opp, long long t, double rating) {
    OppSeen& s = oppSeen_[opp];
    s.last = std::max(s.last, t);
    if (rating <= 0) return;
    if (s.first <= 0) s.first = rating;
    s.latest = rating;
}

void App::leftOpponent(const std::string& opp, long long t, int ours, int theirs) {
    OppSeen& s = oppSeen_[opp];
    s.last = std::max(s.last, t);
    s.unfinished = true;
    s.ours = ours;
    s.theirs = theirs;
}

// The opponent's rating after a match: FIBS's formula from their side (0: not known).
double App::ratingAfter(const MatchPoint& p, int oppExp) {
    if (p.oppRating <= 0 || p.expected <= 0 || p.length <= 0) return p.oppRating;
    const double k = 4.0 * std::sqrt(double(p.length)) * (oppExp < 400 ? 2.0 - oppExp / 400.0 : 1.0);
    return p.oppRating + (p.won ? -k * (1 - p.expected) : k * p.expected);
}

void App::appendHistory(const std::string& line) {
    std::error_code ec;
    std::filesystem::create_directories(accountDir(), ec);
    std::ofstream(accountDir() / L"history.txt", std::ios::app) << line << "\n";
}

void App::recordRating(double rating, int exp) {
    if (account_.empty() || rating <= 0) return;
    if (!ratingHist_.empty() && std::fabs(ratingHist_.back().rating - rating) < 0.005 && ratingHist_.back().exp == exp)
        return;
    RatingPoint p{(long long)time(nullptr), rating, exp};
    ratingHist_.push_back(p);
    char buf[100];
    snprintf(buf, sizeof buf, "r %lld %.2f %d", p.t, p.rating, p.exp);
    appendHistory(buf);
}

void App::recordMatchHistory(bool won) {
    if (account_.empty()) return;
    MatchPoint p;
    p.t = (long long)time(nullptr);
    p.won = won;
    p.assisted = online_.assisted;
    p.length = online_.bs.matchLength;
    p.seconds = online_.startedAt ? int(p.t - online_.startedAt) : 0;
    if (online_.ratingChangeKnown) p.change = online_.ratingChange;
    p.expected = online_.stakeKnown ? expectedWin_ : 0;
    p.opp = online_.opponent;
    p.oppRating = online_.oppRatingStart;
    p.oppAfter = ratingAfter(p, online_.oppExpStart);
    oppSeen_[p.opp].unfinished = false;
    matchHist_.push_back(p);
    char buf[400];
    // ... then (newer lines): opponent's rating and experience at the start, their client,
    // final score (ours, theirs), resumed 0/1
    snprintf(buf, sizeof buf, "m %lld %d %d %d %d %.3f %.4f %s %.2f %d %s %d %d %d", p.t, won ? 1 : 0, p.length, p.assisted ? 1 : 0,
             p.seconds, p.change, p.expected, p.opp.c_str(), online_.oppRatingStart, online_.oppExpStart,
             online_.oppClient.empty() ? "-" : online_.oppClient.c_str(), online_.finalScore[0], online_.finalScore[1],
             online_.resumed ? 1 : 0);
    appendHistory(buf);
}

// "l <t> <opponent> <reason> <length> <our score> <their score> <seconds> <resumed>": a match that
// ended without a result (we left it, or the connection dropped). FIBS keeps it saved.
void App::recordLeftMatch(const std::string& reason) {
    if (online_.opponent.empty() || account_.empty()) return;
    char buf[300];
    long long t = (long long)time(nullptr);
    snprintf(buf, sizeof buf, "l %lld %s %s %d %d %d %d %d", t, online_.opponent.c_str(), reason.c_str(), online_.bs.matchLength,
             online_.bs.score[0], online_.bs.score[1], online_.startedAt ? int(t - online_.startedAt) : 0, online_.resumed ? 1 : 0);
    appendHistory(buf);
    leftOpponent(online_.opponent, t, online_.bs.score[0], online_.bs.score[1]);
    askSaved();
}

void App::askSaved() {
    if (!loggedIn_ || guest_ || !conn_.active()) return;
    savedQuiet_ = GetTickCount64() + 15000;
    conn_.send("show saved");
}

//   opponent          matchlength   score (your points first)
//  *Bob                     3                1 -  1        (* playing now, ** logged in)
// or: no saved games.
bool App::savedLine(const std::string& line) {
    static const std::regex head(R"(^[>\s]*opponent\s+matchlength\s+score)"), none(R"(^[>\s]*no saved games)"),
        row(R"(^[>\s]*\*{0,2}(\S+)\s+(\d{1,4}|unlimited)\s+(\d{1,4})\s*-\s*(\d{1,4})\s*$)");
    const bool quiet = GetTickCount64() < savedQuiet_;
    std::smatch m;
    if (std::regex_search(line, head) || std::regex_search(line, none)) {
        saved_.clear();
        savedQuiet_ = quiet && std::regex_search(line, head) ? GetTickCount64() + 2000 : 0;  // the rows follow at once
        return quiet;
    }
    if (std::regex_match(line, m, row)) {
        saved_[m[1]] = {m[2] == "unlimited" ? 0 : std::stoi(m[2]), std::stoi(m[3]), std::stoi(m[4])};
        return quiet;
    }
    if (line.rfind("** There's no saved match with ", 0) == 0) askSaved();
    return false;
}

std::wstring App::recordAgainst(const std::string& name) const {
    auto it = fibsRecord_.byName.find(name);
    if (it == fibsRecord_.byName.end()) return L"";
    ResultCount r = it->second[0];
    r += it->second[1];
    if (!r.matches()) return L"";
    return std::to_wstring(r.matchesWon) + L"\u2013" + std::to_wstring(r.matchesLost);
}

int App::matchesAgainst(const std::string& name) const {
    auto it = fibsRecord_.byName.find(name);
    return it == fibsRecord_.byName.end() ? 0 : it->second[0].matches() + it->second[1].matches();
}

bool App::anyAssisted() const {
    return std::any_of(matchHist_.begin(), matchHist_.end(), [](const MatchPoint& m) { return m.assisted; });
}

double App::ownFibsRating() const {
    const std::string& me = own_.name.empty() ? user_ : own_.name;
    auto it = who_.find(me);
    return it != who_.end() ? it->second.rating : own_.rating;
}

void App::showFibsCard(const std::wstring& result) {
    card_ = Card{};
    card_.fibs = true;
    const std::wstring opp = widen(online_.opponent);
    card_.won = result.starts_with(L"You ");
    card_.title = opp.empty() ? std::wstring(L"Match over") : card_.won ? std::wstring(L"You win!") : opp + L" wins";
    if (online_.finalScore[0] >= 0) {
        card_.score = std::to_wstring(online_.finalScore[0]) + L" \u2013 " + std::to_wstring(online_.finalScore[1]);
        card_.under = std::to_wstring(online_.bs.matchLength) + L"-point match against " + opp;
    } else card_.under = result;
    card_.fibsRatingBefore = fibsRatingStart_;
    overlay_ = OvCard;
    onlineView_ = true;
}

// Adds a line to the console log, the lobby console and the console next to the board.
// "GammonBot_IV" -> "GammonBot_IV [1823.4 · 45210 exp · idle 3m · client: x · bot]" for the
// first mention of each player FIBS has listed, as FIBS reported them when the line came.
std::wstring App::withPlayerDetails(const std::wstring& text, std::wstring& who) const {
    auto details = [&](const std::string& name) -> std::wstring {
        auto it = who_.find(name);
        if (it == who_.end()) return L"";
        const bg::fibs::WhoInfo& w = it->second;
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.1f \x01 %d exp", w.rating, w.experience);
        std::string d = buf;
        if (w.idle >= 60) d += " \x01 idle " + std::to_string(w.idle / 60) + "m";
        if (w.login > 0) {
            long long mins = ((long long)time(nullptr) - w.login) / 60;
            if (mins >= 0) d += " \x01 on " + (mins >= 60 ? std::to_string(mins / 60) + "h" : std::to_string(mins) + "m");
        }
        if (!w.client.empty()) d += " \x01 client: " + w.client;
        if (const PlayerKind k = kindOf(name); k != PlayerKind::Person) d += k == PlayerKind::Bot ? " \x01 bot" : " \x01 computer";
        if (!w.opponent.empty()) d += " \x01 playing " + w.opponent;
        std::wstring wd;
        for (wchar_t c : widen(d)) {
            if (c == 1) wd += L"\u00B7"; else wd += c;  // separator: a middle dot
        }
        return L" [" + wd + L"]";
    };
    std::set<std::string> done;
    if (!who.empty()) {
        std::string n = narrow(who);
        std::wstring d = details(n);
        if (!d.empty()) { who += d; done.insert(n); }
    }
    std::wstring out;
    size_t i = 0;
    auto nameChar = [](wchar_t c) { return iswalnum(c) || c == L'_' || c == L'-' || c == L'.'; };
    while (i < text.size()) {
        if (!nameChar(text[i])) { out += text[i++]; continue; }
        size_t j = i;
        while (j < text.size() && nameChar(text[j])) ++j;
        std::wstring word = text.substr(i, j - i);
        while (!word.empty() && (word.back() == L'.' || word.back() == L'-')) { word.pop_back(); --j; }
        if (word.empty()) { out += text[i++]; continue; }  // a lone '.' or '-'
        out += word;
        std::string n = narrow(word);
        if (!done.count(n)) {
            std::wstring d = details(n);
            if (!d.empty()) { out += d; done.insert(n); }
        }
        i = j;
    }
    return out;
}

void App::say(const std::wstring& text0, ConKind kind, const std::wstring& who0, bool gameChat, bool publicChat) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::wstring text = text0, who = who0;
    if (conDetails_ && kind != ConKind::Mine && kind != ConKind::Banner && kind != ConKind::Status && text0.find(L"   ") == std::wstring::npos)  // (not into a table)
        text = withPlayerDetails(text0, who);
    ConLine l{kind, who, text, t.wHour, t.wMinute, gameChat};
    l.publicChat = publicChat;
    l.keep = (commandAt_ && GetTickCount64() - commandAt_ < 5000 && kind != ConKind::Game) ||
             text0.find(L"match with you") != std::wstring::npos || text0.rfind(L"Type 'join ", 0) == 0;
    conLog_.push_back(l);
    if (conLog_.size() > 3000) conLog_.erase(conLog_.begin(), conLog_.begin() + 500);
    if (lobby_) lobby_->addLine(l);
    dock_.add(l);
    // count what came for the chat that isn't open
    if (gameChat && chatView_ == 1 && kind == ConKind::Chat) ++dockUnread_[0];
    if (publicChat && chatView_ == 0 && kind == ConKind::Shout && !publicMuted()) ++dockUnread_[1];
}

// Colour plain server lines: your game, notices, and other players' results (dimmed,
// hidden unless Options > FIBS console shows them).
ConKind App::classifyLine(const std::string& line) const {
    if (!loggedIn_) return ConKind::Banner;
    const std::string& me = own_.name.empty() ? user_ : own_.name;
    const std::string& opp = online_.bs.opponent;
    const bool aboutMe = startsWith(line, "You ") || hasWord(line, "you") || hasWord(line, me) || (online_.inMatch && hasWord(line, opp));
    if (startsWith(line, "** Player ") && !aboutMe) return ConKind::Plain;  // others come and go
    if (startsWith(line, "** ")) return ConKind::Notice;
    static const std::regex play(R"(^(?:\S+ (?:rolls?|rolled|moves?|doubles?|redoubles?|accepts?|rejects?|wins?|gives? up|can't move|wants to resign)\b)"
                                 R"(|Starting a new game|Please move|It's your turn|score in |Type 'join' if|Value of |You'll |You won't ))");
    if (std::regex_search(line, play) || (line.find(" start a ") != std::string::npos && line.find(" match") != std::string::npos))
        return aboutMe || startsWith(line, "Starting") || startsWith(line, "Please") || startsWith(line, "It's") || startsWith(line, "score") || startsWith(line, "Type")
                   ? ConKind::Game : ConKind::Noise;
    return aboutMe && online_.inMatch ? ConKind::Game : ConKind::Plain;
}

// Our match with `opp` begins, or goes on after FIBS loaded it.
void App::beginMatch(const std::string& opp, bool resumed) {
    online_ = OnlineGame{};
    if (watch_.on || overlay_ == OvWatch) clearMatchDraft();
    watch_ = Watch{};  // (FIBS stops the watching itself)
    if (overlay_ == OvSetup) closeSetup();
    if (boardPage() || overlay_ == OvCard) overlay_ = OvNone;
    drag_ = Drag{};
    adoptMatch_ = false;
    online_.inMatch = true;
    online_.opponent = opp;
    online_.startedAt = (long long)time(nullptr);
    online_.resumed = resumed;
    recorder_.start(online_.startedAt, own_.name.empty() ? user_ : own_.name, opp);
    if (auto w = who_.find(opp); w != who_.end()) {
        online_.oppRatingStart = w->second.rating;
        online_.oppExpStart = w->second.experience;
        online_.oppClient = w->second.client;
    }
    if (!account_.empty()) {
        seenOpponent(opp, online_.startedAt, online_.oppRatingStart);
        char seen[200];
        snprintf(seen, sizeof seen, "o %lld %s %.2f %d", online_.startedAt, opp.c_str(), online_.oppRatingStart, online_.oppExpStart);
        appendHistory(seen);
    }
    online_.message = L"Match with " + widen(opp) + (resumed ? L" resumed." : L" started.");
    fibsRatingStart_ = ownFibsRating();
    say(L"Match with " + widen(opp) + (resumed ? L" resumed" : L" started") + L". Type below to chat with your opponent.", ConKind::Status, L"", true);
    if (const std::wstring& note = person(opp).note; !note.empty()) say(L"Your note on " + widen(opp) + L": " + note, ConKind::Status, L"", true);
    onlineView_ = true;
    interrupted_ = false;
    selected_ = -1;
    if (!resumed && greetingOn_ && !greeting_.empty()) offerGreeting();
}

// The greeting is the player's to send: it waits in the match chat's box, over nothing they have begun to write.
void App::offerGreeting() {
    if (!dockPublic_ && dockInput_ && GetWindowTextLengthW(dockInput_) == 0) {
        SetWindowTextW(dockInput_, greeting_.c_str());
        SendMessageW(dockInput_, EM_SETSEL, WPARAM(-1), LPARAM(-1));
    } else if (dockPublic_ && dockDraft_[0].empty()) dockDraft_[0] = greeting_;
}

void App::onGameText(const std::string& line) {
    static const std::regex reInvite(R"(^(\S+) wants to (?:play an? (?:\d+ point|unlimited) match|resume a saved match) with you\.)");
    static const std::regex reStart1(R"(^\*\* You are now playing (?:a \d+ point|an unlimited) match with (\S+))");
    static const std::regex reStart2(R"(^\*\* Player (\S+) has joined you for)");
    static const std::regex reStart3(R"(^(\S+) has joined you\. Your running match was loaded)");
    static const std::regex reStart4(R"(^You are now playing with (\S+)\. Your running match was loaded)");
    static const std::regex reDoubles(R"(^(\S+) (?:doubles|redoubles to \d+)\. Type 'accept')");
    static const std::regex reResign(R"(^(\S+) wants to resign\.)");
    static const std::regex reMatchEnd(R"(^(\S+) wins? the (?:\d+ point|unlimited) match)");
    std::smatch m;
    std::wstring wl = widen(line);

    lobby_->serverLine(line);
    if (std::regex_search(line, m, reInvite)) {
        lobby_->addInvitation(m[1], wl);
        return;
    }
    std::string opp;
    bool resumed = false;
    if (std::regex_search(line, m, reStart1) || std::regex_search(line, m, reStart2)) opp = m[1];
    else if (std::regex_search(line, m, reStart3) || std::regex_search(line, m, reStart4)) {
        opp = m[1];
        resumed = true;
    }
    if (!opp.empty()) {
        const bool late = lobby_->matchStarted(opp, startsWith(line, "** Player ") || line.find(" has joined you.") != std::string::npos);
        beginMatch(opp, resumed);
        lobbyOpen_ = false;  // the board gets the room
        if (late) {
            online_.message = widen(opp) + L" accepted the invitation you had cancelled. Play, or leave the match saved (Online menu).";
            say(online_.message, ConKind::Notice, L"", true);
        }
        online_.history.push_back(wl);
        conn_.send("board");
        showWindowFront(hwnd_);
        return;
    }
    // FIBS and we disagree about whether we are playing: FIBS is right.
    if (startsWith(line, "** You are already playing") && !online_.inMatch) {
        conn_.note("state: FIBS says we are playing; asking for the board to take the match over");
        adoptMatch_ = true;
        conn_.send("board");
    } else if (online_.inMatch && (startsWith(line, "** You're not playing") || startsWith(line, "** You're not watching or playing"))) {
        // (one may be the late answer to a command from the match before: ask, and believe the third)
        if (++online_.notPlaying < 3) {
            conn_.send("board");
        } else {
            conn_.note("state: FIBS says we aren't playing; the match with " + online_.opponent + " is no longer running");
            recordLeftMatch("not-playing");
            online_.inMatch = online_.moving = false;
            online_.message = L"FIBS says this match is no longer running (it stays saved).";
            return;
        }
    }
    // FIBS does not send a new board after it rolls our dice (by itself when we can't
    // double, or after 'roll'); without the board we don't know the dice. Ask for it.
    if (startsWith(line, "You roll ") && (online_.inMatch || online_.haveBoard)) conn_.send("board");
    if (startsWith(line, "You roll ")) online_.mustRoll = false;
    if (line.find("wins the game") != std::string::npos || startsWith(line, "You win the game") ||
        line.find("gives up") != std::string::npos || startsWith(line, "You give up") ||
        line.find("accepts and win") != std::string::npos || startsWith(line, "You accept and win") ||
        line.find(" rejects") != std::string::npos)
        online_.weDoubled = online_.mustRoll = false;
    // The offer is answered. (FIBS can say so without our 'accept': some offers it takes for us.)
    if (line.find("wins the game") != std::string::npos || startsWith(line, "You win the game") || line.find("gives up") != std::string::npos || startsWith(line, "You give up") ||
        line.find("accepts and win") != std::string::npos || startsWith(line, "You accept") || startsWith(line, "You reject") || startsWith(line, "Starting a new game") ||
        startsWith(line, "Type 'join'"))
        online_.oppDoubled = online_.oppResigned = false;
    if (startsWith(line, "Starting a new game") || startsWith(line, "Type 'join'")) online_.joined = false;
    recordFibsDice(line);
    if (online_.inMatch) {  // the opponent's roll: FIBS puts it in words only, its board has our dice alone
        static const std::regex reTheirs(R"(^(\S+) (?:rolls ([1-6]) and ([1-6])|(can't move)))");
        const std::string& them = online_.opponent.empty() ? online_.bs.opponent : online_.opponent;
        static const std::regex reOurs(R"(^You roll ([1-6]) and ([1-6]))");
        if (startsWith(line, "Starting a new game") || startsWith(line, "You roll ")) online_.theirs = online_.ours = ShownRoll{};
        if (std::regex_search(line, m, reOurs)) online_.ours.set(std::stoi(m[1]), std::stoi(m[2]));
        else if (startsWith(line, "You can't move")) online_.ours.cant = online_.ours.done = true;
        else if (std::regex_search(line, m, reTheirs) && m[1] == them) {
            if (m[4].matched) online_.theirs.cant = online_.theirs.done = true;
            else online_.theirs.set(std::stoi(m[2]), std::stoi(m[3]));
            online_.heard = true;
        }
    }
    if (online_.inMatch && recorder_.text(line)) saveFibsMatch();

    // FIBS answered our last command
    if (startsWith(line, "You ") || startsWith(line, "** ") || startsWith(line, "Starting a new game") ||
        line.find(" accepts") != std::string::npos || line.find(" rejects") != std::string::npos)
        online_.awaitingReply = 0;
    if (startsWith(line, "You roll ") || startsWith(line, "You double")) online_.doublePrompt = false;

    if (startsWith(line, "It's your turn to roll or double")) {
        // the opponent couldn't move (on the bar): no new board comes with this prompt
        online_.rollOrDouble = true;
        online_.doublePrompt = true;
        online_.needBoardSince = GetTickCount64();
        conn_.note("state: opponent could not move; asking for the board");
        conn_.send("board");
        online_.message = L"Your turn: Roll (R) or Double (D).";
    } else if (startsWith(line, "It's your turn. Please roll or double")) {
        online_.rollOrDouble = true;
        online_.doublePrompt = true;
        // a doubling prompt means this is not the Crawford game
        if (online_.crawfordKnown && online_.bs.score[0] == online_.crawfordScore[0] &&
            online_.bs.score[1] == online_.crawfordScore[1])
            online_.crawfordScore[0] = online_.crawfordScore[1] = -1;
        online_.message = L"Your turn: Roll (R) or Double (D).";
    } else if (std::regex_search(line, m, reDoubles)) {
        online_.oppDoubled = true;
        lobbyOpen_ = false;  // the answer is given beside the board
        online_.message = wl.substr(0, wl.find(L" Type")) + L" Accept (A) or Reject (P)?";
        online_.history.push_back(wl);
        FlashWindow(hwnd_, TRUE);
    } else if (std::regex_search(line, m, reResign) && m[1] != "You") {
        online_.oppResigned = true;
        lobbyOpen_ = false;  // the answer is given beside the board
        static const std::regex rePts(R"(You will win (\d+) point)");
        std::smatch pm;
        online_.resignPoints = std::regex_search(line, pm, rePts) ? std::stoi(pm[1]) : 0;
        online_.message = wl + L" Accept (A) or Reject (P)?";
    } else if (startsWith(line, "Type 'join' if you want to play the next game")) {
        online_.betweenGames = true;
        online_.moving = online_.rollOrDouble = online_.doublePrompt = false;
        online_.message = L"Game over. Press 'Join next game' (N) to continue the match.";
    } else if (std::regex_search(line, m, reMatchEnd)) {
        if (online_.inMatch && !online_.opponent.empty()) {
            const bool assisted = online_.assisted;
            fibsRecord_.addMatch(online_.opponent, assisted, m[1] == "You");
            // the rating change: FIBS's own (our rating arrives just before this line), else the formula's
            double now = ownFibsRating();
            online_.ratingChange = 0;
            online_.ratingChangeKnown = false;
            if (fibsRatingStart_ > 0 && now > 0 && std::fabs(now - fibsRatingStart_) > 0.001 &&
                std::fabs(now - fibsRatingStart_) < 200) {
                online_.ratingChange = now - fibsRatingStart_;
                online_.ratingChangeKnown = true;
            } else if (online_.stakeKnown && (online_.stakeWin > 0 || online_.stakeLose > 0)) {
                online_.ratingChange = m[1] == "You" ? online_.stakeWin : -online_.stakeLose;
                online_.ratingChangeKnown = true;
            }
            if (online_.ratingChangeKnown) fibsRecord_.addRating(online_.opponent, assisted, online_.ratingChange);
            saveFibsRecord();
            {   // the final score, from "... wins the 9 point match 11-4 ."
                static const std::regex reScore(R"((\d+)-(\d+) *\.?\s*$)");
                std::smatch sm;
                online_.finalScore[0] = online_.finalScore[1] = -1;
                if (std::regex_search(line, sm, reScore)) {
                    int a = std::stoi(sm[1]), b = std::stoi(sm[2]);  // winner's score first
                    online_.finalScore[0] = m[1] == "You" ? a : b;
                    online_.finalScore[1] = m[1] == "You" ? b : a;
                }
            }
            recordMatchHistory(m[1] == "You");
            conn_.note(std::string("RESULT match ") + (m[1] == "You" ? "won" : "lost") + " vs " + online_.opponent +
                       kindTag(online_.opponent) + ", played " +
                       (assisted ? "with suggestions" : "by hand") + ": " + line);
        }
        online_.inMatch = false;
        online_.matchOver = true;
        online_.oppDoubled = online_.oppResigned = online_.weDoubled = online_.mustRoll = false;
        online_.moving = online_.betweenGames = online_.rollOrDouble = false;
        std::wstring said = wl;  // FIBS writes "... match 7-0 ."
        if (said.size() > 2 && said.ends_with(L" .")) said.erase(said.size() - 2, 1);
        online_.message = said + L" The result has been rated by FIBS.";
        online_.history.push_back(wl);
        showFibsCard(said);
        if (!online_.opponent.empty()) celebrate(m[1] == "You", true, L"");
        askSaved();
    } else if (startsWith(line, "** You terminated the game")) {
        if (online_.inMatch) recordLeftMatch("you-left");
        online_.inMatch = false;
        online_.moving = online_.rollOrDouble = online_.oppDoubled = online_.oppResigned = online_.weDoubled = false;
        online_.message = L"You left the match. FIBS saved it; invite the same player again to resume.";
    } else if (online_.inMatch && opponentLeftLine(line)) {
        recordLeftMatch("opponent-left");
        online_.inMatch = false;
        online_.moving = online_.rollOrDouble = online_.oppDoubled = online_.oppResigned = online_.weDoubled = false;
        online_.message = wl + L" (FIBS saves the match.)";
    } else if (startsWith(line, "** ")) {
        // Server error/notice. If our move was rejected, let the player enter it again.
        if (online_.waitingServer && (line.find("move") != std::string::npos || line.find("You can't") != std::string::npos ||
                                      line.find("You must") != std::string::npos || line.find("Please") != std::string::npos)) {
            online_.waitingServer = false;
            online_.moving = true;
            online_.ts.reset();
        }
        online_.message = wl;
    } else if (startsWith(line, "You can't move")) {
        online_.message = L"You can't move with that roll.";
        online_.history.push_back(wl);
    } else if (startsWith(line, "Starting a new game")) {
        online_.betweenGames = false;
        endParty();
        online_.history.push_back(wl);
        online_.message = wl;
    } else if (online_.weDoubled && !startsWith(line, "You ") &&
               (line.find(" accepts the double") != std::string::npos || line.find(" accepts the redouble") != std::string::npos)) {
        // our double was taken: still our roll, no cube for us
        online_.weDoubled = false;
        online_.mustRoll = true;
        online_.mustRollAt = GetTickCount64() + 4000;  // FIBS usually rolls for us after ~1.5 s
        conn_.note("state: double taken, we are on roll");
        online_.message = wl + L" Your roll.";
        online_.history.push_back(wl);
    } else if (line.find(" accepts the double") != std::string::npos || startsWith(line, "You accept the double") ||
               line.find(" accepts the redouble") != std::string::npos || startsWith(line, "You accept the redouble") ||
               line.find("rejects. The game continues") != std::string::npos) {
        online_.oppDoubled = online_.oppResigned = false;
        online_.message = wl;
        online_.history.push_back(wl);
    } else if (line.find(" roll") != std::string::npos || line.find(" moves ") != std::string::npos ||
               line.find("wins the game") != std::string::npos || startsWith(line, "You win the game") ||
               line.find("gives up") != std::string::npos || startsWith(line, "You give up") ||
               line.find("accepts and win") != std::string::npos || startsWith(line, "You accept and win") ||
               startsWith(line, "The only possible move") || startsWith(line, "Bearing off") ||
               startsWith(line, "score in ") || startsWith(line, "You double") ||
               line.find("wants to resign") != std::string::npos) {
        if (online_.inMatch || online_.matchOver) online_.history.push_back(wl);
        recordFibsGame(line);
        if (line.find("wins the game") != std::string::npos || startsWith(line, "You win the game") ||
            line.find("gives up") != std::string::npos || startsWith(line, "You give up") ||
            line.find("accept") != std::string::npos)
            online_.message = wl;
    }
    if (online_.history.size() > 300) online_.history.erase(online_.history.begin(), online_.history.begin() + 100);
}

// The rating points this match wins or loses, from both players' ratings as the match
// begins (FIBS rates with its published formula). Unlimited matches are not rated.
void App::captureRatingStake() {
    if (online_.stakeKnown || !online_.inMatch || !online_.haveBoard) return;
    const auto& bs = online_.bs;
    if (bs.matchLength <= 0) return;
    if (bs.unlimited()) {
        online_.stakeKnown = true;
        return;
    }
    const std::string meName = own_.name.empty() ? user_ : own_.name;
    double mine = ownFibsRating();
    int exp = own_.experience;
    if (auto it = who_.find(meName); it != who_.end()) exp = it->second.experience;
    auto op = who_.find(online_.opponent);
    if (mine <= 0 || op == who_.end() || op->second.rating <= 0) return;
    FibsRatingChange c = fibsRatingChange(mine, op->second.rating, exp, bs.matchLength);
    online_.stakeKnown = true;
    online_.stakeWin = c.win;
    online_.stakeLose = c.lose;
    // FIBS's own expectation that we win (the formula its rating uses)
    expectedWin_ = 1.0 - 1.0 / (std::pow(10.0, (mine - op->second.rating) * std::sqrt(double(bs.matchLength)) / 2000.0) + 1.0);
}

void App::onBoardLine(const fibs::BoardState& bs) {
    if (adoptMatch_ && !online_.inMatch) {
        conn_.note("state: taking over the running match with " + bs.opponent);
        lobby_->matchStarted(bs.opponent, false);
        beginMatch(bs.opponent, true);
        lobbyOpen_ = false;
        online_.betweenGames = bs.turn == 0;  // the next game waits for our 'join'
    }
    online_.notPlaying = 0;
    online_.haveBoard = true;
    online_.needBoardSince = 0;
    online_.waitingServer = false;  // the server's board is the truth from here on
    online_.bs = bs;
    if (online_.inMatch && !online_.matchOver && recorder_.board(bs)) saveFibsMatch();
    captureRatingStake();
    online_.board = bs.toBoard();
    if (bs.oppDice[0] && !bs.myTurn() && (!online_.theirs.d[0] || online_.theirs.done)) online_.theirs.set(bs.oppDice[0], bs.oppDice[1]);  // the opening roll
    else if (bs.myTurn() && bs.myDice[0]) online_.theirs = ShownRoll{};  // we have rolled: theirs is gone
    else if (bs.myTurn()) online_.theirs.done = true;
    if (!online_.matchOver) online_.inMatch = bs.turn != 0 || online_.inMatch;
    // the first score with someone 1-away starts the Crawford game
    if (!bs.unlimited() && bs.matchLength > 1 && !online_.crawfordKnown &&
        (bs.score[0] == bs.matchLength - 1 || bs.score[1] == bs.matchLength - 1)) {
        online_.crawfordKnown = true;
        online_.crawfordScore[0] = bs.score[0];
        online_.crawfordScore[1] = bs.score[1];
        conn_.note("state: Crawford game at " + std::to_string(bs.score[0]) + "-" + std::to_string(bs.score[1]));
    }
    if (!bs.myTurn() || (bs.myDice[0] > 0)) online_.doublePrompt = false;
    if (!online_.board.valid()) online_.history.push_back(L"(warning: board from server did not add up to 15 checkers each)");

    bool myRoll = bs.myTurn() && bs.myDice[0] > 0 && bs.myDice[1] > 0;
    if (myRoll || !bs.myTurn()) online_.mustRoll = false;
    bool prompted = online_.doublePrompt && bs.myTurn() && !myRoll;
    online_.rollOrDouble = prompted || bs.myTurn() && !myRoll && !online_.oppDoubled && !online_.weDoubled &&
                           (bs.mayDouble[0] || (online_.mustRoll && GetTickCount64() >= online_.mustRollAt));
    if (myRoll && bs.canMove > 0) {
        std::string key = online_.board.serialize() + "|" + std::to_string(bs.myDice[0]) + std::to_string(bs.myDice[1]);
        if (key != online_.tsKey) {
            online_.ts = TurnState(online_.board, 0, Roll{bs.myDice[0], bs.myDice[1]});
            online_.tsKey = key;
            online_.moving = true;
            diceAt_ = GetTickCount64();
            online_.waitingServer = false;
            selected_ = online_.ts.board().bar(0) ? kBar : -1;
            online_.message = L"You rolled " + std::to_wstring(bs.myDice[0]) + L"-" + std::to_wstring(bs.myDice[1]) +
                              L".";
            // how to go on only with the first roll of a game, before a checker has moved; news always
            if (online_.board.pipCount(0) == 167) online_.message += L" Click a checker, then its destination, then Done (Enter).";
            else if (bs.canMove < (bs.myDice[0] == bs.myDice[1] ? 4 : 2))
                online_.message += bs.canMove == 1 ? std::wstring(L" Only 1 die can be played.") : L" Only " + std::to_wstring(bs.canMove) + L" dice can be played.";
            if (online_.ts.required() != bs.canMove)
                online_.history.push_back(L"(note: FIBS says " + std::to_wstring(bs.canMove) + L" moves, this program computed " +
                                          std::to_wstring(online_.ts.required()) + L")");
        }
    } else {
        online_.moving = false;
        if (myRoll && bs.canMove == 0) online_.message = L"You can't move with that roll.";
        else if (bs.turn != 0 && !bs.myTurn() && !online_.oppDoubled && !online_.oppResigned)
            online_.message = L"Waiting for " + widen(bs.opponent) + L"...";
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ actions
void App::onlineDone() {
    if (!online_.moving) return;
    if (!online_.ts.complete()) {
        online_.message = L"You still have dice to play.";
        return;
    }
    std::string cmd = fibs::moveCommand(online_.bs, online_.ts.played());
    onlineSend(cmd);
    online_.history.push_back(L"You: " + widen(cmd.substr(5)));
    online_.moving = false;
    online_.waitingServer = true;
    online_.message = L"Move sent.";
    online_.theirs = ShownRoll{};  // our turn is over: the next roll shown is a new one
    selected_ = -1;
}

// Tell the GNU engine the score of the local game.
void App::syncEngineMatch() { useMatchForEngine(match_); }

std::wstring App::localCubeHint() {
    const bg::Phase ph = match_.phase();
    if (!showHint_ || engineRests() || !gnubg::ready() || awaitingManual_ || aiTurnNow()) return L"";
    const bool offered = ph == bg::Phase::DoubleOffered;
    if (!offered && !(ph == bg::Phase::PreRoll && match_.canDouble())) return L"";
    std::string key = "local:" + match_.board().serialize() + ":" + std::to_string(match_.turn()) + ":" + std::to_string(match_.cube()) +
                      ":" + std::to_string(match_.length()) + ":" + std::to_string(match_.score(0)) + "-" + std::to_string(match_.score(1)) +
                      (offered ? "t" : "d");
    if (key == cubeHintKey_) return cubeHintText_;
    cubeHintKey_ = key;
    if (match_.length() > 0) useMatchForEngine(match_);  // while a double is offered the cube still has its old value
    else gnubg::setLongMatch(match_.cubeOwner());
    cubeHintText_ = cubeAdviceText(offered, match_.board(), match_.turn());
    return cubeHintText_;
}

// What this program plays by itself on FIBS (Options, on unless switched off) is what FIBS's own settings do: forced
// moves ("toggle automove") and, with all our checkers home and no contact left, bearing off ("toggle greedy").
// A roll is borne off only when every die takes a checker off; with any other there is something to choose, and it is
// the player's. No engine and no table is asked. One checker per tick, then the move is sent. It looks at a turn once:
// if the player has started the move, or FIBS refuses ours, the turn is the player's.
void App::autoMoveStep() {
    if (!online_.moving) { online_.bearing = false; return; }
    if (online_.bearKey != online_.tsKey) {
        online_.bearKey = online_.tsKey;
        Play forced;
        online_.bearForced = autoForced_ && forcedPlay(online_.board, 0, online_.ts.roll(), forced);
        online_.bearing = online_.ts.played().empty() && (online_.bearForced || autoBears(online_.board, 0));
        if (!online_.bearing) return;
        online_.bearMoves = online_.bearForced ? forced.moves : chooseBearoff(online_.board, 0, online_.ts.roll(), BearoffMode::Usual).moves;
        if (!online_.bearForced && !std::all_of(online_.bearMoves.begin(), online_.bearMoves.end(), [](const Move& m) { return m.to == kOff; })) {
            online_.bearing = false;
            return;
        }
        online_.bearIdx = 0;
        selected_ = -1;
        online_.message = L"You rolled " + std::to_wstring(online_.bs.myDice[0]) + L"-" + std::to_wstring(online_.bs.myDice[1]) +
                          (online_.bearForced ? std::wstring(L". Forced move...") : std::wstring(L". Auto bear-off..."));
    } else if (!online_.bearing) {
        return;
    } else if (!(online_.bearForced ? autoForced_ : autoBearoff_) || online_.ts.played().size() != online_.bearIdx) {
        online_.bearing = false;  // switched off, or the player took over
        online_.message = L"Stopped. Finish the move, then Done (Enter).";
    } else if (online_.bearIdx < online_.bearMoves.size()) {
        if (!online_.ts.playMove(online_.bearMoves[online_.bearIdx++])) {
            online_.bearing = false;
            online_.ts.reset();
            online_.message = L"Please play the move.";
        }
    } else {
        online_.bearing = false;
        onlineDone();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Our turn and no prompt came from FIBS: after a moment offer the Roll button, so the player is
// never stuck. Nothing is rolled here; a roll FIBS doesn't expect only gets an error line back.
int App::waitLong() const {
    static const int test = [] {
        char* env = nullptr;  // automated tests: don't wait that long
        size_t len = 0;
        int v = 0;
        if (_dupenv_s(&env, &len, "FIBSMASTER_TEST_WAIT_SEC") == 0 && env) {
            v = std::max(1, std::atoi(env));
            free(env);
        }
        return v;
    }();
    if (test) return test;
    // A bot answers at once or not at all; one that says nothing after FIBS has loaded a running match is not there.
    // People may think, or come back.
    const bool bot = kindOf(online_.opponent) == PlayerKind::Bot, silent = online_.resumed && !online_.heard;
    return bot ? (silent ? 6 : 20) : silent ? 30 : 60;
}

// How long the opponent has kept us waiting. Counted from the last change in the game, so a bot that never answers
// after a resumed match can't leave the player guessing.
void App::waitStep() {
    const auto& o = online_;
    const ULONGLONG now = GetTickCount64();
    const bool theirs = conn_.active() && loggedIn_ && o.inMatch && !o.oppDoubled && !o.oppResigned && !o.betweenGames && !o.moving && !o.rollOrDouble &&
                        (o.weDoubled || o.joined || (o.haveBoard && o.bs.turn != 0 && !o.bs.myTurn()));
    const std::string key = !theirs ? "" : o.board.serialize() + "|" + std::to_string(o.bs.oppDice[0]) + std::to_string(o.bs.oppDice[1]) + (o.weDoubled ? "d" : "") + (o.joined ? "j" : "");
    if (key != o.quietKey) {
        online_.quietKey = key;
        online_.quietSince = now;
    }
    const int seconds = theirs ? int((now - o.quietSince) / 1000) : 0, waited = seconds >= std::min(20, waitLong()) ? seconds : 0;
    if (waited != o.waited) {
        online_.waited = waited;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

std::wstring App::waitText() const {
    const auto& o = online_;
    const std::wstring name = widen(o.opponent.empty() ? o.bs.opponent : o.opponent);
    const int m = o.waited / 60, s = o.waited % 60;
    return L"Waiting for " + name + (o.weDoubled ? L" to answer your double" : o.joined ? L" to join the next game" : o.bs.oppDice[0] ? L" to move" : L" to roll") + L": " +
           (m ? std::to_wstring(m) + L" min " : L"") + std::to_wstring(s) + L" s." + (o.waited >= waitLong() ? L" You can leave: FIBS saves the match, and your rating stays." : L"");
}

void App::onlineStep() {
    autoMoveStep();
    waitStep();
    const auto& bs = online_.bs;
    const ULONGLONG now = GetTickCount64();
    if (online_.mustRoll && !online_.rollOrDouble && now >= online_.mustRollAt && bs.myTurn() && bs.myDice[0] == 0) {
        online_.rollOrDouble = true;
        online_.message = L"Your double was taken. Roll (R).";
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    const bool idle = conn_.active() && loggedIn_ && online_.inMatch && online_.haveBoard && bs.myTurn() && bs.myDice[0] == 0 &&
                      !online_.moving && !online_.oppDoubled && !online_.oppResigned && !online_.betweenGames &&
                      !online_.rollOrDouble && !online_.weDoubled && !online_.mustRoll && !online_.waitingServer;
    if (!idle) {
        online_.idleSince = 0;
        online_.idleAsked = false;
    } else if (!online_.idleSince) {
        online_.idleSince = now;
    } else if (!online_.idleAsked && now - online_.idleSince > 4000) {
        online_.idleAsked = true;
        conn_.send("board");
    } else if (now - online_.idleSince > 6000) {
        online_.rollOrDouble = true;
        online_.message = L"Your turn: Roll (R).";
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    // Auto-roll: FIBS mostly rolls by itself when we can't double. This covers the times it waits
    // (after our double was taken, a resumed match). Never when FIBS offers the cube, unless
    // "Auto-roll during bear-off" is on. Once a turn.
    if (!bs.myTurn() || bs.myDice[0] > 0) online_.autoRolled = false;
    else if (!online_.autoRolled && online_.rollOrDouble && online_.inMatch && conn_.active() && !online_.oppDoubled &&
             !online_.oppResigned && !online_.weDoubled && !online_.waitingServer &&
             ((autoRoll_ && !online_.doublePrompt && (online_.mustRoll || !bs.mayDouble[0])) ||
              (autoBearoff_ && autoRollBear_ && (online_.doublePrompt || online_.mustRoll || !bs.mayDouble[0]) &&  // (FIBS has asked)
               isPureBearoff(online_.board, 0)))) {  // the player chose to roll here, cube or not
        online_.autoRolled = true;
        onlineButton(BTN_ON_ROLL);
    }
}

void App::onlineButton(int id) {
    // One command at a time: roll/double/accept/reject/join wait for FIBS's answer (or 3 s),
    // so a double click or key repeat can't send one twice.
    if (id == BTN_ON_ROLL || id == BTN_ON_DOUBLE || id == BTN_ON_ACCEPT || id == BTN_ON_REJECT || id == BTN_ON_JOIN) {
        ULONGLONG now = GetTickCount64();
        if (online_.awaitingReply && now - online_.awaitingReply < 3000) {
            conn_.note("duplicate command suppressed (waiting for FIBS's answer)");
            return;
        }
        online_.awaitingReply = now;
    }
    switch (id) {
        case BTN_ON_ROLL: onlineSend("roll"); online_.rollOrDouble = online_.mustRoll = false; break;
        case BTN_ON_DOUBLE: onlineSend("double"); online_.rollOrDouble = false; online_.weDoubled = true; online_.message = L"You doubled. Waiting for the answer..."; break;
        case BTN_ON_ACCEPT: onlineSend("accept"); online_.oppDoubled = online_.oppResigned = false; break;
        case BTN_ON_REJECT: onlineSend("reject"); online_.oppDoubled = online_.oppResigned = false; break;
        case BTN_ON_JOIN: onlineSend("join"); online_.betweenGames = false; online_.joined = true; online_.message = L"Waiting for your opponent to join the next game..."; break;
        case BTN_ON_LOBBY: openLobby(); return;
        case BTN_ON_LEAVE: onCommand(ID_ON_LEAVE); return;
        case BTN_ON_LOCAL: onlineView_ = false; selected_ = -1; break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Our opponent left our match: "Bob has left the game with alice.", "** Bob terminated the game",
// "Bob drops connection". The name must be the whole first word (BlunderBot_IX leaving its own
// game is not BlunderBot leaving ours), and "with <name>" must be us.
bool App::opponentLeftLine(const std::string& line) const {
    const std::string& opp = online_.bs.opponent;
    if (opp.empty()) return false;
    std::string l = startsWith(line, "** ") ? line.substr(3) : line;
    if (startsWith(l, "Player ")) l = l.substr(7);  // "** Player Bob has left the game. The game was saved."
    if (l.compare(0, opp.size(), opp) != 0 || l.size() == opp.size() || l[opp.size()] != ' ') return false;
    if (l.find("terminated") == std::string::npos && l.find("left the game") == std::string::npos &&
        l.find("drops connection") == std::string::npos)
        return false;
    auto w = l.find(" with ");
    if (w != std::string::npos && !own_.name.empty()) {
        std::string other = l.substr(w + 6);
        auto e = other.find_first_of(" .");
        if (e != std::string::npos) other.erase(e);
        if (other != own_.name) return false;
    }
    return true;
}
