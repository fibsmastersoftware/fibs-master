#pragma once
// The FIBS lobby: a column inside the main window, beside the board (key L). Login, invitations,
// player list, and the messages with a box for FIBS commands.
#include <windows.h>

#include <memory>
#include <string>
#include <map>
#include <vector>

#include "net/clip.h"
#include "ui/console.h"

class App;

class Lobby {
public:
    Lobby(App* app, HWND parent, HINSTANCE inst);
    ~Lobby();
    HWND hwnd() const { return hwnd_; }
    void place(const RECT& r);       // in the parent's pixels
    void setVisible(bool on);
    void focusLogin();               // the name or password box, if a login is needed
    void dpiChanged();
    void setGame(bool yourTurn);     // what the button back to the game says

    void addLine(const ConLine& l) { con_.add(l); }
    void resetConsole(const std::deque<ConLine>& lines) { con_.setLines(lines); }
    void publicChatChanged();  // muted or not
    void setStatus(const std::wstring& s);
    void setConnected(bool connected, bool loggedIn);
    void setReady(bool ready);
    // Start-up: log in with the account used last. False if no account is saved.
    bool startAutoLogin();
    void refreshAccounts();
    void playersChanged(const std::map<std::string, bg::fibs::WhoInfo>* who, const std::string& me);
    // invitations to us
    void addInvitation(const std::string& from, const std::wstring& text);
    void removeInvitation(const std::string& from);
    void invite(const std::string& name, bool resume = false, const std::wstring& length = L"");  // resume: the match FIBS has saved with them; length: else the one chosen
    void clearInvitations();
    const std::vector<std::string>& invitationNames() const { return invitations_; }
    const std::vector<std::wstring>& invitationTexts() const { return invitationTexts_; }
    // our own invitation: what FIBS says about it
    void serverLine(const std::string& line);
    void playerLeft(const std::string& name);  // logged out
    // A match began. True if they accepted an invitation that was cancelled here.
    bool matchStarted(const std::string& opponent, bool theyJoined);

    LRESULT proc(UINT msg, WPARAM wp, LPARAM lp);

private:
    struct Paint;  // Direct2D on a device context (lobby.cpp)
    enum class Look { Plain, Primary, Good, Quiet, Chip, Toggle };
    void create(HWND parent);
    void layout();
    void makeFonts();
    void refreshPlayers();
    void updateSortArrows();
    void selectionChanged();
    std::string selectedPlayer() const;
    std::wstring getText(int id) const;
    void accountChosen(const std::wstring& name);
    void connectNow();
    void showPublic(bool on);
    const wchar_t* hint(int id) const;  // shown in an empty box
    void paint();
    void drawButton(const DRAWITEMSTRUCT& d);
    void drawRow(const DRAWITEMSTRUCT& d);
    bool isOn(int id) const;
    Look lookOf(int id) const;
    void redraw(int id) { InvalidateRect(GetDlgItem(hwnd_, id), nullptr, FALSE); }
    void answer(size_t card, bool accept);

    void cancelInvite();
    void inviteTick();
    void setNote(const std::wstring& text);  // a card with OK on it
    int outCard() const;                     // 0 none, 1 waiting to send, 2 waiting for an answer, 3 a note
    int dp(int v) const { return MulDiv(v, dpi_, 96); }
    float dip(int px) const { return px * 96.f / dpi_; }

    App* app_;
    HINSTANCE inst_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HBRUSH fieldBrush_ = nullptr, publicBrush_ = nullptr;
    UINT dpi_ = 96;
    std::unique_ptr<Paint> gfx_;
    const std::map<std::string, bg::fibs::WhoInfo>* who_ = nullptr;
    std::string me_;
    std::wstring status_;
    bool form_ = true;        // the login form shows
    bool connected_ = false, loggedIn_ = false;
    bool ready_ = false, readyOnly_ = false, remember_ = true;
    int length_ = 2;          // index of the match length chips
    int online_ = 0;
    bool yourTurn_ = false;
    int hot_ = 0;             // the button under the mouse
    bool filling_ = false, playersDirty_ = false;
    int sortCol_ = -1;        // -1 = ready players first, then rating
    bool sortDesc_ = true;
    std::vector<std::string> invitations_;  // names, the newest last
    std::vector<std::wstring> invitationTexts_;
    struct Row {
        std::string name;
        int state = 0;     // 0 ready, 1 not accepting, 2 watching, 3 playing, 4 away
        int standing = 0;  // 1 friend, 2 blocked
    };
    std::vector<Row> rows_;   // parallel to the player list

    // Our invitation. FIBS has no command to withdraw one: cancelling only ends the wait here.
    struct Sent {
        std::string name;
        std::wstring what;    // "3 points"
        ULONGLONG at = 0;
        bool cancelled = false;
    } sent_;                  // FIBS confirmed it
    struct Wanted {
        std::string name;
        ULONGLONG at = 0, retryAt = 0;  // retryAt: FIBS asked to wait, it is sent again then
        int tries = 0;
        std::wstring command;
    } wanted_;                // Invite was pressed, FIBS hasn't confirmed it yet
    std::wstring note_;
    RECT cards_[3]{};         // two invitations to us, ours
    RECT fields_[3]{};        // frames around the edit boxes
    RECT titleBox_{}, statusBox_{}, listHead_{}, lengthBox_{};

    ConsoleView con_;
    bool public_ = false;      // the message area shows the public chat, and the box shouts
    std::wstring draft_[2];    // unsent text: commands, public chat
};
