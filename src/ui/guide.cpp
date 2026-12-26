// The guide (F1, or Guide in the menu): short topics for someone who has never used FIBS. A picture with numbered arrows, and
// what each number means. The pictures are in assets\guide, inside the program as resources; the arrows are drawn here.
#include "app.h"

#include <algorithm>
#include <cmath>
#include <wincodec.h>

using Microsoft::WRL::ComPtr;

namespace {
constexpr float L = -1, R = 9999, T = -1;  // a number beside the picture, at the left or right, or above it
struct Mark { float x, y, fromX, fromY; };  // an arrow: its tip, and its number at the other end, in the picture's own pixels
struct Topic {
    const wchar_t* title;
    int picture;  // resource number, 0: none
    const wchar_t* intro;
    std::vector<Mark> marks;
    std::vector<const wchar_t*> steps;  // the first ones belong to the arrows
    std::vector<const wchar_t*> more;
};

const std::vector<Topic>& topics() {
    static const std::vector<Topic> all = {
        {L"Start here", 10,
         L"FIBS Master plays backgammon on FIBS, a free server on the Internet where people from all over the world meet, and against the computer on this PC. This is a match on FIBS:",
         {{420, 420, 560, 480}, {1462, 155, R, 155}, {1462, 435, R, 435}, {1462, 727, R, 727}},
         {L"The board. Your checkers move down to the 1 point, and home is at the bottom right. Drag a checker, or click it and then its place.",
          L"Both players: rating, score, pips still to go, and what winning or losing this match does to the rating.",
          L"What to do now, and the buttons for it.",
          L"Chat with your opponent, or with everyone on FIBS."},
         {L"To try things out without FIBS, press Ctrl+N and play against the computer. It needs no account.",
          L"Worth finding early: your record against every opponent (key P, then Tab), private notes on players, the review of any finished match (M), a quiz made of your own mistakes (Q), 33 boards and an editor for your own (V)."}},
        {L"Log in to FIBS", 11, L"Press L, or the Lobby button beside the board. The first time you need an account. It is free, and FIBS allows one for each person.",
         {{445, 210, R, 210}, {14, 118, L, 118}, {445, 118, R, 118}, {18, 162, L, 162}, {14, 210, L, 210}},
         {L"No account yet? Press New account, then type  name  and the name you want in the box at the bottom, for example:  name Robin  and your password when FIBS asks for it.",
          L"Your FIBS name.",
          L"Your password. FIBS doesn't encrypt it, so choose one you use nowhere else.",
          L"Remember me keeps the login in Windows' own password store.",
          L"Log in. The players who are online appear."},
         {L"To be logged in whenever the program starts, switch on Log in to FIBS at start (O, Options)."}},
        {L"Lobby and invitations", 12, L"The lobby (L) lists who is online. To play, you invite someone or accept an invitation.",
         {{438, 72, R, 64}, {26, 261, L, 261}, {12, 478, L, 478}, {14, 525, L, 525}, {438, 130, R, 130}, {22, 811, L, 811}},
         {L"Ready to play: only then can others invite you.",
          L"Click a player. A star marks a friend. Right-click for more: friend, block, a private note, or resume a match you left.",
          L"Choose the length of the match in points. For a first match, 1 or 3 is short.",
          L"Invite. They have to accept; Cancel stops waiting.",
          L"An invitation to you: Accept or Dismiss.",
          L"This box takes FIBS commands, such as  who  or  help."},
         {L"Watch shows a match between others, with its chat.",
          L"A match you leave is saved by FIBS. Invite the same player again and it goes on where it stopped."}},
        {L"Play a match", 13, L"Everything about the match is beside the board. You play your own game.",
         {{288, 99, R, 99}, {361, 196, R, 196}, {19, 375, L, 375}, {19, 515, L, 515}, {361, 31, R, 31}},
         {L"What the match is worth: rating points if you win or lose.",
          L"Double: ask to play for twice the points. Your opponent takes, or gives up the game.",
          L"Roll, or right-click anywhere on the board. After moving, press Done, or right-click again. Undo (U) takes a move back.",
          L"Auto bear-off plays your rolls once all your checkers are home and past the opponent (see Smooth bear-off). Auto-roll rolls for you meanwhile.",
          L"Back to the lobby. The match goes on."},
         {L"When only one move is possible it is played for you, and your dice are rolled when you can't double. Options (O) has a switch for each.",
          L"After a game in a longer match, press Join (N) for the next one.",
          L"If the opponent has gone, Leave match appears after a while. FIBS keeps the match, and your rating doesn't change.",
          L"Suggestions, tutor and review rest while a FIBS match is on."}},
        {L"Smooth bear-off", 20, L"Auto bear-off has a style called Smooth. It takes a checker off whenever a die allows it. When a die can't, it spreads your checkers over the home board instead of stacking them. An example, with 2-1 to play:",
         {{420, 60, 420, T}, {690, 40, 690, T}, {1190, 290, 1190, T}},
         {L"Neither die takes a checker off: the 1 and 2 points are empty. Both dice have to move checkers inside.",
          L"A simple rule moves the rearmost checkers. Now all five are on the 4 point, and only 10 of the 36 next rolls take two or more off.",
          L"Smooth fills empty points: 4 to 2, and 4 to 3. Now 25 of the 36 next rolls take two or more off."},
         {L"The rule, one die at a time, the higher first: take a checker off if the die can. If not, make the move that leaves the most points covered. If several do, move from the tallest stack, and then from the highest point.",
          L"It is a fixed rule that looks at your own checkers only. It doesn't calculate, look ahead or ask the GNU engine. That is why it is the style used on FIBS.",
          L"The idea is an old one. Antonio Ortega described it as \"smoothing\" in 1993, and Walter Trice gave much the same rule in 2004 (\"When Not To Bear Off\", GammonVillage). Smooth is named after it.",
          L"How good is it? In bear-offs that began in computer games, perfect play wins 66.0% against a perfect opponent, Smooth 65.4%, and always moving the rearmost checker 64.2%.",
          L"To switch it: the Auto bear-off box beside the board, or Options (O). It starts once all your checkers are home, or, with At the race in Options, as soon as the two sides have passed each other. It then brings your checkers home too, but leaves the moves to you while you could still lose a gammon. In local games you can also choose GNU."}},
        {L"Chat and shouts", 14, L"At the bottom right are two chats: Match and Public. The line above the box always says who will read what you type.",
         {{152, 9, 152, T}, {14, 227, L, 227}, {238, 9, 238, T}, {366, 24, R, 24}},
         {L"To write to everyone on FIBS, press Public (or key C). FIBS calls such a message a shout.",
          L"The box turns purple and says To EVERYONE on FIBS. Type your message and press Enter. All who are online can read it.",
          L"Both shows the two chats together. There a line goes to your opponent, unless you press To everyone... first.",
          L"Mute hides the public chat."},
         {L"Match writes to your opponent only.",
          L"Without a match, open the lobby (L), choose Public above the messages, and type in the box at the bottom.",
          L"Greeting, beside the chats: a line of your own that waits in the box when a match starts. Enter sends it.",
          L"FIBS asks everyone to keep it friendly. Rude language is not tolerated there."}},
        {L"Against the computer", 15, L"Ctrl+N starts a match on this PC, against the computer or a second person. Here the program can help you learn.",
         {{817, 60, 735, 60}, {350, 588, 430, 540}, {817, 453, 735, 453}, {817, 556, 735, 556}},
         {L"The strength, from Beginner to Grandmaster. Click it to change it.",
          L"Suggestions show the best move as arrows, in the order to play them.",
          L"The same in words. Before your roll it says whether to double.",
          L"Switches suggestions on and off (key H)."},
         {L"Tutor (O, Options) keeps quiet until you make a doubtful move. It then says what the move costs, and you can take it back.",
          L"Suggestions and tutor work in these games, not in FIBS matches."}},
        {L"Opponents and progress", 16, L"Key P shows your progress on FIBS: rating, form, and results by match length. Tab goes to your opponents:",
         {{1406, 41, R, 41}, {33, 145, L, 145}, {33, 199, L, 199}, {33, 255, L, 255}, {33, 405, L, 405}},
         {L"The three pages. Performance shows how well you played, not whether you won.",
          L"Totals for people and bots, and for all together under the line.",
          L"Click a heading to sort.",
          L"Click a name to mark a friend, block a player, or write a private note. The note shows when you next meet.",
          L"Bots are listed after the people. If one is in the wrong group, click its name to change that."},
         {L"All of this stays on your PC. Nobody on FIBS is told."}},
        {L"Match review", 17, L"Every match is kept. Press M, then click one to play it through again.",
         {{15, 244, L, 244}, {321, 421, R, 410}, {17, 461, L, 461}, {321, 461, R, 472}, {15, 600, L, 600}},
         {L"What this move gave up, and what was better. The arrows on the board show it too.",
          L"Next mistake (M) jumps to your next one.",
          L"Play goes through the match by itself. The arrow keys go step by step.",
          L"Save as .mat writes the match for other backgammon programs.",
          L"The totals for both players, and who had the luck."},
         {L"The review is made while a page like this is open or the program is left alone, never while you play on FIBS. A FIBS match that can still be resumed is reviewed once it is finished.",
          L"Key E takes a position over to set it up differently and ask what is best."}},
        {L"Quiz on your mistakes", 18, L"Key Q lists the mistakes the review found in your matches. Start the quiz to meet those positions again.",
         {{15, 61, L, 61}, {15, 258, L, 258}, {321, 355, R, 355}, {15, 406, L, 406}},
         {L"Where the position comes from.",
          L"The question. Play the move on the board.",
          L"Done shows whether it was right.",
          L"Show me gives the answer."},
         {L"A position comes back until you have it right three times in a row.",
          L"Performance, in the Study menu, shows over time whether you give up less."}},
        {L"Boards and your own", 19, L"Key V shows the boards on four tabs. Click one to use it. Copy and edit makes one of your own from it:",
         {{17, 27, L, 22}, {17, 72, L, 72}, {17, 113, L, 122}, {17, 320, L, 320}, {321, 72, R, 72}, {17, 747, L, 747}},
         {L"Its name.",
          L"Colours: change them one by one.",
          L"Choose the part: frame, board, points or checkers.",
          L"Pick its colour. The board changes as you drag.",
          L"Background: put your own picture behind the board (JPG or PNG, at least 1280 x 720).",
          L"Done keeps it under My boards."},
         {L"You can have up to eleven of your own."}},
        {L"Keys and mouse", 0, L"", {}, {},
         {L"Drag a checker, or click it and then its place. Right-click a checker to move it by the higher die. Click the tray at the right to bear off.",
          L"Right-click anywhere on the board to roll, and again to confirm when all dice are played.",
          L"R   roll\nD   double\nT or A   take, accept\nP   drop, reject\nU   undo\nEnter   done\nN   next game, join",
          L"L   FIBS lobby\nC   match chat, public chat, both\nW   watch a match\nP   progress on FIBS\nM   matches and their review\nQ   mistakes and quiz\nE   set up a position",
          L"V   boards\nO   options\nH   suggestions in local games\nK   records against the computer\nS   dice statistics\nCtrl+N   new match on this PC\nF11   full screen\nF1   this guide"}},
    };
    return all;
}
const D2D1_COLOR_F kPageColour = D2D1::ColorF(0x15161A), kArrow = D2D1::ColorF(0xFFC83D), kInk = D2D1::ColorF(0x15161A);
constexpr float kNav = 190;
}  // namespace

ID2D1Bitmap* App::guidePicture(int id) {
    const auto key = std::make_pair(-id, 0);  // (the player's own pictures have positive numbers)
    if (const auto it = pictures_.find(key); it != pictures_.end()) return it->second.Get();
    ComPtr<ID2D1Bitmap> bmp;
    const HMODULE self = GetModuleHandleW(nullptr);
    const HRSRC found = FindResourceW(self, MAKEINTRESOURCEW(id), RT_RCDATA);
    const HGLOBAL held = found ? LoadResource(self, found) : nullptr;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> data;
    ComPtr<IWICBitmapDecoder> file;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> pixels;
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (held && SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.GetAddressOf()))) &&
        SUCCEEDED(wic->CreateStream(data.GetAddressOf())) &&
        SUCCEEDED(data->InitializeFromMemory(static_cast<BYTE*>(LockResource(held)), SizeofResource(self, found))) &&
        SUCCEEDED(wic->CreateDecoderFromStream(data.Get(), nullptr, WICDecodeMetadataCacheOnDemand, file.GetAddressOf())) &&
        SUCCEEDED(file->GetFrame(0, frame.GetAddressOf())) && SUCCEEDED(wic->CreateFormatConverter(pixels.GetAddressOf())) &&
        SUCCEEDED(pixels->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        rt_->CreateBitmapFromWicBitmap(pixels.Get(), D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), bmp.GetAddressOf());
    pictures_[key] = bmp;
    return bmp.Get();
}

void App::openGuide(int topic) {
    overlay_ = OvGuide;
    guideTopic_ = std::clamp(topic, 0, int(topics().size()) - 1);
    guideScroll_ = 0;
    haveShown_ = false;
    selected_ = -1;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int App::guideKeysTopic() const { return int(topics().size()) - 1; }

void App::guideButtons(std::vector<Button>& out) {
    const D2D1_RECT_F o = matchesPage();
    const float x = o.left + 18;
    for (int i = 0; i < int(topics().size()); ++i)
        out.push_back({BTN_GUIDE + i, D2D1::RectF(x, o.top + 58 + i * 33, x + kNav - 28, o.top + 86 + i * 33), topics()[i].title, true, BtnStyle::Chip, i == guideTopic_});
    out.push_back({BTN_GUIDE_CLOSE, D2D1::RectF(x, o.bottom - 52, x + kNav - 28, o.bottom - 16), L"Close (Esc)", true, BtnStyle::Overlay});
}

bool App::guideButton(int id) {
    if (id == BTN_GUIDE_CLOSE) { overlay_ = OvNone; haveShown_ = false; return true; }
    if (id < BTN_GUIDE || id >= BTN_GUIDE + int(topics().size())) return false;
    openGuide(id - BTN_GUIDE);
    return true;
}

void App::guideKey(WPARAM vk) {
    if (vk == VK_ESCAPE || vk == VK_F1) guideButton(BTN_GUIDE_CLOSE);
    else if (vk == VK_UP || vk == VK_LEFT) openGuide(guideTopic_ - 1);
    else if (vk == VK_DOWN || vk == VK_RIGHT || vk == VK_TAB || vk == VK_SPACE) openGuide(guideTopic_ + 1);
    else if (vk == VK_PRIOR || vk == VK_NEXT) guideScroll_ += vk == VK_NEXT ? 200.f : -200.f;  // (kept in range when drawn)
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::drawGuide() {
    const D2D1_RECT_F o = matchesPage();
    fillRect(o, kPageColour);
    text(L"Guide", D2D1::RectF(o.left + 24, o.top + 20, o.left + kNav, o.top + 46), fmtBold_.Get(), D2D1::ColorF(0xFFFFFF));
    for (const Button& b : buttons_) drawButton(b);
    fillRect(D2D1::RectF(o.left + kNav + 4, o.top + 20, o.left + kNav + 5, o.bottom - 16), D2D1::ColorF(0x3A3D44));

    const Topic& t = topics()[guideTopic_];
    const float x0 = o.left + kNav + 24, x1 = o.right - 24, top = o.top + 20, bottom = o.bottom - 16;
    float left = x0, right = x1, y = top;
    text(t.title, D2D1::RectF(x0, y, x1, y + 26), fmtBold_.Get(), D2D1::ColorF(0xFFFFFF));
    y += 30;
    // a high picture stands at the right of the text, a wide one above it
    ID2D1Bitmap* bmp = t.picture ? guidePicture(t.picture) : nullptr;
    if (bmp) {
        const D2D1_SIZE_F s = bmp->GetSize();
        const bool wide = s.width > s.height;
        D2D1_RECT_F p{};
        if (wide) y += paragraph(t.intro, D2D1::RectF(x0, y, x1, bottom), fmt_.Get(), D2D1::ColorF(0xD8DAE0)) + 10;
        const float side = 36, above = std::any_of(t.marks.begin(), t.marks.end(), [](const Mark& m) { return m.fromY < 0; }) ? side : 0;  // for the numbers
        y += wide ? above : 0;
        const float room = wide ? (bottom - y) * 0.56f : bottom - top, across = wide ? x1 - x0 - 2 * side : std::min((x1 - x0) * 0.45f, 420.f);
        const float k = std::min({room / s.height, across / s.width, 1.f});
        if (wide) {
            p = D2D1::RectF(x0 + side, y, x0 + side + s.width * k, y + s.height * k);
            y = p.bottom + 12;
        } else {
            p = D2D1::RectF(x1 - side - s.width * k, top, x1 - side, top + s.height * k);
            right = p.left - side - 20;
        }
        rt_->DrawBitmap(bmp, p, 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        brush_->SetColor(D2D1::ColorF(0x5A5E68));
        rt_->DrawRectangle(p, brush_.Get(), 1.f);
        for (size_t i = 0; i < t.marks.size(); ++i) {
            const Mark& m = t.marks[i];
            const D2D1_POINT_2F a = D2D1::Point2F(m.fromX == L ? p.left - 22 : m.fromX == R ? p.right + 22 : p.left + m.fromX * k, m.fromY == T ? p.top - 22 : p.top + m.fromY * k), b = D2D1::Point2F(p.left + m.x * k, p.top + m.y * k);
            const float dx = b.x - a.x, dy = b.y - a.y, d = std::max(1.f, std::sqrt(dx * dx + dy * dy)), ux = dx / d, uy = dy / d;
            auto stroke = [&](D2D1_COLOR_F c, float w) {
                line(a, b, c, w);
                line(b, D2D1::Point2F(b.x - 9 * ux + 5 * uy, b.y - 9 * uy - 5 * ux), c, w);
                line(b, D2D1::Point2F(b.x - 9 * ux - 5 * uy, b.y - 9 * uy + 5 * ux), c, w);
            };
            stroke(kInk, 5.5f);
            stroke(kArrow, 2.6f);
            guideNumber(a, int(i) + 1);
        }
    }
    if (left > x1 || right - left < 60) return;
    // the text, which can be moved when it is longer than the page
    const D2D1_RECT_F clip = D2D1::RectF(left - 2, y, right, bottom);
    rt_->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
    float at = y - guideScroll_;
    const D2D1_COLOR_F ink = D2D1::ColorF(0xD8DAE0);
    if (*t.intro && right < x1) at += paragraph(t.intro, D2D1::RectF(left, at, right, at + 2000), fmt_.Get(), ink) + 12;
    for (size_t i = 0; i < t.steps.size(); ++i) {
        guideNumber(D2D1::Point2F(left + 10, at + 10), int(i) + 1);
        at += std::max(20.f, paragraph(t.steps[i], D2D1::RectF(left + 30, at, right, at + 2000), fmt_.Get(), D2D1::ColorF(0xFFFFFF))) + 8;
    }
    if (!t.steps.empty()) at += 6;
    for (const wchar_t* m : t.more)
        if (!wcschr(m, L'\n')) at += paragraph(m, D2D1::RectF(left, at, right, at + 2000), fmt_.Get(), ink) + 10;
    // the keys: groups beside each other, the key in front of what it does
    const float third = (right - left) / 3;
    float col = left, low = at;
    for (const wchar_t* m : t.more) {
        const std::wstring all = m;
        if (all.find(L'\n') == std::wstring::npos) continue;
        float ky = at + 12;
        for (size_t from = 0; from < all.size();) {
            const size_t end = std::min(all.find(L'\n', from), all.size()), gap = all.find(L"   ", from);
            text(all.substr(from, gap - from), D2D1::RectF(col, ky, col + 60, ky + 20), fmtBold_.Get(), D2D1::ColorF(0xFFC83D));
            ky += std::max(19.f, paragraph(all.substr(gap + 3, end - gap - 3), D2D1::RectF(col + 66, ky + 1, col + third - 6, ky + 40), fmt_.Get(), D2D1::ColorF(0xFFFFFF))) + 9;
            from = end + 1;
        }
        low = std::max(low, ky);
        col += third;
    }
    at = std::max(at, low);
    rt_->PopAxisAlignedClip();
    const float most = std::max(0.f, at + guideScroll_ - bottom);
    if (guideScroll_ < 0 || guideScroll_ > most) {  // asked for more than there is: once again, in range
        guideScroll_ = std::clamp(guideScroll_, 0.f, most);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (most > 0) {  // where in the text we are
        const float h = bottom - y, len = h * h / (h + most), from = y + (h - len) * guideScroll_ / most;
        fillRect(D2D1::RectF(right + 6, from, right + 9, from + len), D2D1::ColorF(0x8A8E97));
    }
}

void App::guideNumber(D2D1_POINT_2F at, int n) {
    brush_->SetColor(kInk);
    rt_->FillEllipse(D2D1::Ellipse(at, 11.5f, 11.5f), brush_.Get());
    brush_->SetColor(kArrow);
    rt_->FillEllipse(D2D1::Ellipse(at, 10, 10), brush_.Get());
    text(std::to_wstring(n), D2D1::RectF(at.x - 10, at.y - 10, at.x + 10, at.y + 9), fmtSmallCenter_.Get(), kInk);
}
