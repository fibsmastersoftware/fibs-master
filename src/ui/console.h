#pragma once
// A readable FIBS console: a dark rich-text view with a time stamp per line and
// colours by kind (chat, your commands, game events, notices...). Used both in the
// FIBS lobby and docked next to the board during online play.
#include <windows.h>

#include <deque>
#include <string>

enum class ConKind { Plain, Mine, Chat, Shout, Game, Notice, Status, Noise, Banner };

struct ConLine {
    ConKind kind = ConKind::Plain;
    std::wstring who;   // speaker for chat/shouts (shown in bold)
    std::wstring text;
    WORD hour = 0, minute = 0;
    bool gameChat = false;  // chat in your match (says, kibitzes, whispers): shown next to the board
    bool keep = false;       // shown even where server text or game plays are hidden: invitations, answers to a command
    bool publicChat = false;  // shouts, and FIBS's answer to one of ours: the public chat
};

enum class ConFilter { All, Match, Public, Both };  // Both: match and public chat, each line marked

class ConsoleView {
public:
    HWND create(HWND parent, int id, HINSTANCE inst, UINT dpi);
    HWND hwnd() const { return h_; }
    void setDpi(UINT dpi);
    void add(const ConLine& l);
    void setLines(const std::deque<ConLine>& lines);
    void setFilter(ConFilter f) { filter_ = f; }
    // 0 small, 1 normal, 2 large; for lines added from now on
    void setTextSize(int s) { halfPoints_ = s == 0 ? 21 : s == 2 ? 29 : 24; }
    // what the lobby shows besides people, notices and answers
    void setShown(bool server, bool plays) { server_ = server; plays_ = plays; }
    void toEnd();
    bool atEnd() const;
    void setMuted(bool on) { muted_ = on; }  // hides other players' shouts

private:
    void run(const std::wstring& s, COLORREF c, bool bold, bool mono, int smaller = 0);  // smaller: in half points
    void words(const std::wstring& s, COLORREF c, bool bold);
    int halfPoints_ = 24;
    HWND h_ = nullptr;
    UINT dpi_ = 96;
    int lines_ = 0;
    ConFilter filter_ = ConFilter::All;
    bool muted_ = false, server_ = true, plays_ = true;
};

// Writes what belongs in an empty edit box (Windows' own hint is too dark to read here).
void paintHint(HWND edit, HFONT font, const std::wstring& text);

// Dark colours shared by the console and the command box next to it.
constexpr COLORREF kConBg = RGB(0x1E, 0x1F, 0x22);
constexpr COLORREF kConText = RGB(0xE6, 0xE6, 0xE6);
