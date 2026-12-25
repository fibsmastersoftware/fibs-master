// People on FIBS as the player sees them: friends, blocked players and private notes. All of it stays on this PC
// (people.txt); nothing is sent to FIBS and nobody is told.
#include <windows.h>

#include <algorithm>
#include <fstream>

#include "ui/app.h"
#include "ui/lobby.h"

using namespace bg;

static std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

// One line for each: name, "friend", "blocked" or "-", then the note.
void App::loadPeople() {
    std::ifstream f(dataDir_ / L"people.txt", std::ios::binary);
    std::string line;
    while (std::getline(f, line)) {
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos || a == 0) continue;
        Person p;
        const std::string what = line.substr(a + 1, b - a - 1);
        p.standing = what == "friend" ? 1 : what == "blocked" ? 2 : 0;
        p.note = cleanLine(fromUtf8(line.substr(b + 1)), kNoteLength);
        if (p.standing || !p.note.empty()) people_[line.substr(0, a)] = p;
    }
}

void App::savePeople() {
    std::string s;
    for (const auto& [name, p] : people_) s += name + "\t" + (p.standing == 1 ? "friend" : p.standing == 2 ? "blocked" : "-") + "\t" + toUtf8(p.note) + "\n";
    saveWhole(dataDir_ / L"people.txt", s);
    if (lobby_) lobby_->playersChanged(&who_, own_.name.empty() ? user_ : own_.name);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

const App::Person& App::person(const std::string& name) const {
    static const Person nobody;
    const auto it = people_.find(name);
    return it == people_.end() ? nobody : it->second;
}

// What stands beside a name: a star for a friend, a cross for a blocked player, a pencil when there is a note.
std::wstring App::personMark(const std::string& name, bool notes) const {
    const Person& p = person(name);
    return std::wstring(p.standing == 1 ? L" \u2605" : p.standing == 2 ? L" \u2715" : L"") + (p.note.empty() || !notes ? L"" : L" \u270E");
}

void App::setPerson(const std::string& name, const Person& p) {
    if (p.standing || !p.note.empty()) people_[name] = p;
    else people_.erase(name);
    if (p.standing == 2 && lobby_) lobby_->removeInvitation(name);
    savePeople();
}

bool App::editNote(HWND owner, const std::string& name) {
    Person p = person(name);
    if (!askLine(owner, L"Note", (L"Your private note on " + wide(name) + L" (kept on this PC, never sent):").c_str(), p.note, kNoteLength)) return false;
    setPerson(name, p);
    return true;
}
