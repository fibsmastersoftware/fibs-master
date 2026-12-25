// The Boards page (a gallery), the board editor beside the live board, and the player's own pictures.
#include <windows.h>
#include <commdlg.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "ui/app.h"
#include "ui/boards.h"

namespace {
constexpr unsigned kReadyMade[16] = {0x1E1E1E, 0x5A3B22, 0x8A5A30, 0xC9A06A, 0xEFE0C0, 0xFFFFFF, 0xC0C0C0, 0x7A7F87,
                                     0x2F6B45, 0x1F8A70, 0x1F4E6B, 0x2C6FBB, 0x5B4BB5, 0x8C2F39, 0xE0562B, 0xF2B632};
constexpr size_t kMaxOwn = 11;       // with "New board", the page is full
constexpr size_t kMaxName = 28;
constexpr int kThumbSide = 640;      // pictures in the gallery
constexpr int kKeepSide = 3840;      // a picture is kept at most this long
constexpr float kMaxZoom = 4, kMaxDim = 0.85f, kMinSolid = 0.15f;
constexpr unsigned kYellow = 0xFFD54A, kBright = 0xECECEC, kGrey = 0x9A9A9A, kWarn = 0xFFA94D;

D2D1_POINT_2F pt(float x, float y) { return D2D1::Point2F(x, y); }

unsigned fromHsv(float h, float s, float v) {
    const float k = (h - std::floor(h)) * 6, f = k - std::floor(k), p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float c[3] = {v, t, p};
    switch (int(k)) {
        case 1: c[0] = q; c[1] = v; c[2] = p; break;
        case 2: c[0] = p; c[1] = v; c[2] = t; break;
        case 3: c[0] = p; c[1] = q; c[2] = v; break;
        case 4: c[0] = t; c[1] = p; c[2] = v; break;
        case 5: c[0] = v; c[1] = p; c[2] = q; break;
    }
    auto b = [](float x) { return unsigned(std::clamp(int(x * 255 + 0.5f), 0, 255)); };
    return b(c[0]) << 16 | b(c[1]) << 8 | b(c[2]);
}

void toHsv(unsigned c, float& h, float& s, float& v) {
    const float r = ((c >> 16) & 255) / 255.f, g = ((c >> 8) & 255) / 255.f, b = (c & 255) / 255.f;
    const float hi = std::max({r, g, b}), d = hi - std::min({r, g, b});
    v = hi;
    s = hi > 0 ? d / hi : 0;
    if (d <= 0) return;  // a grey has no hue: the bar stays where it is
    h = (hi == r ? std::fmod((g - b) / d + 6, 6.f) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4) / 6;
}

bool checkersAlike(const BoardLook& l) {
    for (int s : {16, 8, 0})
        if (std::abs(int((l.light >> s) & 255) - int((l.dark >> s) & 255)) >= 60) return false;
    return true;
}

IWICImagingFactory* wic() {
    static ComPtr<IWICImagingFactory> f = [] {
        ComPtr<IWICImagingFactory> w;
        (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(w.GetAddressOf()));
        return w;
    }();
    return f.Get();
}

ComPtr<IWICBitmapSource> scaled(IWICBitmapSource* src, int side) {
    UINT w = 0, h = 0;
    src->GetSize(&w, &h);
    ComPtr<IWICBitmapSource> same = src;
    if (int(std::max(w, h)) <= side) return same;
    const double k = double(side) / std::max(w, h);
    ComPtr<IWICBitmapScaler> s;
    if (FAILED(wic()->CreateBitmapScaler(s.GetAddressOf())) ||
        FAILED(s->Initialize(src, std::max(1u, UINT(w * k + 0.5)), std::max(1u, UINT(h * k + 0.5)), WICBitmapInterpolationModeFant)))
        return nullptr;
    ComPtr<IWICBitmapSource> out;
    s.As(&out);
    return out;
}
}  // namespace

// ------------------------------------------------------------------ the player's boards
BoardLook App::chosenLook(int i) const {
    if (i >= kOwnBoard && i - kOwnBoard < int(ownBoards_.size())) return ownBoards_[i - kOwnBoard].look;
    return kBoardLooks[i >= 0 && i < kBoards && i != kOldOwnBoard ? i : 0];
}

std::wstring App::boardName(int i) const {
    return i >= kOwnBoard && i - kOwnBoard < int(ownBoards_.size()) ? ownBoards_[i - kOwnBoard].name : std::wstring(chosenLook(i).name);
}

void App::loadOwnBoards() {
    std::ifstream f(dataDir_ / L"own_boards.txt", std::ios::binary);
    std::string s;
    while (ownBoards_.size() < kMaxOwn && std::getline(f, s)) {
        if (s.rfind("board ", 0) != 0) continue;
        std::istringstream in(s.substr(6));
        OwnBoard b;
        BoardLook& l = b.look;
        int art = 0;
        in >> art >> l.scene;
        for (int p = 0; p < 6; ++p) {
            in >> boardColour(l, p);
            boardColour(l, p) &= 0xFFFFFF;
        }
        in >> l.solidA >> l.solidB >> l.px >> l.py >> l.zoom >> l.dim >> l.picture;
        if (!in || art < int(BoardArt::Plain) || art > int(BoardArt::Scene)) continue;
        l.art = BoardArt(art);
        l.solidA = std::clamp(l.solidA, kMinSolid, 1.f);
        l.solidB = std::clamp(l.solidB, kMinSolid, 1.f);
        l.px = std::clamp(l.px, 0.f, 1.f);
        l.py = std::clamp(l.py, 0.f, 1.f);
        l.zoom = std::clamp(l.zoom, 1.f, kMaxZoom);
        l.dim = std::clamp(l.dim, 0.f, kMaxDim);
        if (std::getline(f, s) && s.rfind("name ", 0) == 0) b.name = cleanLine(fromUtf8(s.substr(5)));
        if (b.name.empty()) b.name = L"My board";
        ownBoards_.push_back(b);
    }
}

void App::saveOwnBoards() {
    std::ostringstream s;
    s << "fibsmaster-boards 1\n";
    for (OwnBoard& b : ownBoards_) {
        BoardLook& l = b.look;
        s << "board " << int(l.art) << ' ' << l.scene;
        for (int p = 0; p < 6; ++p) s << ' ' << boardColour(l, p);
        s << ' ' << l.solidA << ' ' << l.solidB << ' ' << l.px << ' ' << l.py << ' ' << l.zoom << ' ' << l.dim << ' ' << l.picture
          << "\nname " << toUtf8(b.name) << "\n";
    }
    saveWhole(dataDir_ / L"own_boards.txt", s.str());
}

// A new board that starts as a copy of `from`; the editor opens on it.
void App::makeOwn(int from, const std::wstring& name) {
    if (ownBoards_.size() >= kMaxOwn) return;
    OwnBoard b;
    b.look = chosenLook(from);
    b.look.name = L"";
    if (b.look.art == BoardArt::Classic) b.look.art = BoardArt::Plain;  // (the classic checkers have fixed colours)
    auto taken = [&](const std::wstring& n) { return std::any_of(ownBoards_.begin(), ownBoards_.end(), [&](const OwnBoard& o) { return o.name == n; }); };
    const std::wstring base = name.substr(0, kMaxName - 3);
    b.name = base;
    for (int n = 2; taken(b.name); ++n) b.name = base + L" " + std::to_wstring(n);
    ownBoards_.push_back(b);
    boardChoice_ = kOwnBoard + int(ownBoards_.size()) - 1;
    thumbLayer_.Reset();
    saveOwnBoards();
    saveSettings();
    openPicker();
}

void App::deleteOwn(int i) {
    if (i < 0 || i >= int(ownBoards_.size())) return;
    dropped_.push_back(ownBoards_[i].look.picture);
    ownBoards_.erase(ownBoards_.begin() + i);
    boardChoice_ = 0;
    thumbLayer_.Reset();
    saveOwnBoards();
    saveSettings();
    cleanPictures();
}

// ------------------------------------------------------------------ pictures
std::filesystem::path App::pictureFile(int id) const {
    std::error_code ec;
    const auto base = dataDir_ / L"boards" / (L"picture-" + std::to_wstring(id));
    auto jpg = base, png = base;
    jpg += L".jpg";
    png += L".png";
    return std::filesystem::exists(png, ec) ? png : jpg;
}

// Deletes the copies this program made of pictures that no board uses any more.
void App::cleanPictures() {
    for (int id : dropped_) {
        if (id <= 0 || std::any_of(ownBoards_.begin(), ownBoards_.end(), [&](const OwnBoard& b) { return b.look.picture == id; })) continue;
        std::error_code ec;
        std::filesystem::remove(pictureFile(id), ec);
        std::erase_if(pictures_, [&](const auto& p) { return p.first.first == id; });
    }
    dropped_.clear();
}

// Checks a picture and keeps a copy of it, upright and no larger than needed. Returns what is wrong, or "".
std::wstring App::importPicture(const std::filesystem::path& file, int& id) {
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(file, ec);
    if (ec) return L"That file can't be opened.";
    if (bytes > 20u * 1024 * 1024) return L"That picture is over 20 MB. Please choose a smaller one.";
    const std::wstring bad = L"That file is damaged, or it isn't a JPG or PNG picture.";
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    GUID kind{};
    UINT w = 0, h = 0;
    if (!wic() || FAILED(wic()->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, dec.GetAddressOf())) ||
        FAILED(dec->GetContainerFormat(&kind)) || (kind != GUID_ContainerFormatJpeg && kind != GUID_ContainerFormatPng) ||
        FAILED(dec->GetFrame(0, frame.GetAddressOf())) || FAILED(frame->GetSize(&w, &h)) || !w || !h)
        return bad;
    const std::wstring size = L"That picture is " + std::to_wstring(w) + L" x " + std::to_wstring(h) + L". ";
    if (std::max(w, h) < 1280 || std::min(w, h) < 720) return size + L"It needs at least 1280 x 720.";
    if (std::max(w, h) > 8000) return size + L"The longest side can be 8000 at most.";
    const bool jpg = kind == GUID_ContainerFormatJpeg;
    if (jpg) {  // Windows shows a half-downloaded JPG with a grey rest: its end mark must follow its last piece of picture
        std::ifstream in(file, std::ios::binary);
        const std::string all((std::istreambuf_iterator<char>(in)), {});
        const size_t scan = all.rfind("\xFF\xDA"), end = all.rfind("\xFF\xD9");
        if (scan == std::string::npos || end == std::string::npos || end < scan) return bad;
    }
    // phones save sideways and note how to turn it
    WICBitmapTransformOptions turn = WICBitmapTransformRotate0;
    ComPtr<IWICMetadataQueryReader> meta;
    if (jpg && SUCCEEDED(frame->GetMetadataQueryReader(meta.GetAddressOf()))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(meta->GetMetadataByName(L"/app1/ifd/{ushort=274}", &v)) && v.vt == VT_UI2) {
            static const int turns[9] = {0, 0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
                                         WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90,
                                         WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270};
            if (v.uiVal <= 8) turn = WICBitmapTransformOptions(turns[v.uiVal]);
        }
        PropVariantClear(&v);
    }
    const ComPtr<IWICBitmapSource> fitted = scaled(frame.Get(), kKeepSide);
    ComPtr<IWICFormatConverter> conv;
    ComPtr<IWICBitmap> ready;
    WICPixelFormatGUID fmt = jpg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    if (!fitted || FAILED(wic()->CreateFormatConverter(conv.GetAddressOf())) ||
        FAILED(conv->Initialize(fitted.Get(), fmt, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(wic()->CreateBitmapFromSource(conv.Get(), WICBitmapCacheOnLoad, ready.GetAddressOf())))  // reads every pixel
        return bad;
    ComPtr<IWICBitmapFlipRotator> rot;
    if (FAILED(wic()->CreateBitmapFlipRotator(rot.GetAddressOf())) || FAILED(rot->Initialize(ready.Get(), turn))) return bad;

    std::filesystem::create_directories(dataDir_ / L"boards", ec);
    int next = 1;
    while (std::filesystem::exists(pictureFile(next), ec)) ++next;
    auto out = pictureFile(next);
    out.replace_extension(jpg ? L".jpg" : L".png");
    const bool saved = [&] {
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> enc;
        ComPtr<IWICBitmapFrameEncode> fe;
        ComPtr<IPropertyBag2> opts;
        if (FAILED(wic()->CreateStream(stream.GetAddressOf())) || FAILED(stream->InitializeFromFilename(out.c_str(), GENERIC_WRITE)) ||
            FAILED(wic()->CreateEncoder(kind, nullptr, enc.GetAddressOf())) || FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
            FAILED(enc->CreateNewFrame(fe.GetAddressOf(), opts.GetAddressOf())))
            return false;
        if (jpg) {
            PROPBAG2 o{};
            wchar_t key[] = L"ImageQuality";
            o.pstrName = key;
            VARIANT q;
            VariantInit(&q);
            q.vt = VT_R4;
            q.fltVal = 0.93f;
            opts->Write(1, &o, &q);
        }
        return SUCCEEDED(fe->Initialize(opts.Get())) && SUCCEEDED(fe->SetPixelFormat(&fmt)) && SUCCEEDED(fe->WriteSource(rot.Get(), nullptr)) &&
               SUCCEEDED(fe->Commit()) && SUCCEEDED(enc->Commit());
    }();
    if (!saved) {
        std::filesystem::remove(out, ec);
        return L"The picture couldn't be saved. Is the disk full?";
    }
    id = next;
    return L"";
}

ID2D1Bitmap* App::pictureBitmap(int id, int side) {
    const auto key = std::make_pair(id, side);
    if (const auto it = pictures_.find(key); it != pictures_.end()) return it->second.Get();
    ComPtr<ID2D1Bitmap> bmp;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    if (wic() && SUCCEEDED(wic()->CreateDecoderFromFilename(pictureFile(id).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, dec.GetAddressOf())) &&
        SUCCEEDED(dec->GetFrame(0, frame.GetAddressOf())) && SUCCEEDED(wic()->CreateFormatConverter(conv.GetAddressOf())))
        if (const ComPtr<IWICBitmapSource> s = scaled(frame.Get(), side);
            s && SUCCEEDED(conv->Initialize(s.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
            rt_->CreateBitmapFromWicBitmap(conv.Get(), D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96),
                                           bmp.GetAddressOf());
    if (side != kThumbSide) std::erase_if(pictures_, [](const auto& p) { return p.first.second != kThumbSide; });  // one large one at a time
    pictures_[key] = bmp;  // (null when it is gone: the board colour shows)
    return bmp.Get();
}

// The part of the picture that fills R.
static D2D1_RECT_F pictureWindow(const BoardLook& l, D2D1_RECT_F R, D2D1_SIZE_F size) {
    const float W = R.right - R.left, H = R.bottom - R.top;
    const float k = std::max(W / size.width, H / size.height) * l.zoom;
    const float w = std::min(size.width, W / k), h = std::min(size.height, H / k);
    const float x = std::clamp(l.px * size.width - w / 2, 0.f, size.width - w), y = std::clamp(l.py * size.height - h / 2, 0.f, size.height - h);
    return D2D1::RectF(x, y, x + w, y + h);
}

int App::pictureSide(const BoardLook& l, D2D1_RECT_F R) const {
    const float need = std::max(R.right - R.left, R.bottom - R.top) * dpiScale_ * l.zoom * 1.3f;
    for (int s : {960, 1400, 2000, 2800})
        if (need <= s) return s;
    return kKeepSide;
}

void App::drawPicture(const BoardLook& l, D2D1_RECT_F R, bool thumb) {
    fillRect(R, rgb(l.felt));
    if (ID2D1Bitmap* b = pictureBitmap(l.picture, thumb ? kThumbSide : pictureSide(l, R))) {
        const D2D1_RECT_F src = pictureWindow(l, R, b->GetSize());
        rt_->DrawBitmap(b, R, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, src);
    }
}

void App::choosePicture() {
    wchar_t file[1024] = L"";
    wchar_t test[1024];
    if (GetEnvironmentVariableW(L"FIBSMASTER_TEST_PICTURE", test, 1024) - 1 < 1023) {  // automated test: no dialog
        wcscpy_s(file, test);
    } else {
        OPENFILENAMEW o{sizeof o};
        o.hwndOwner = hwnd_;
        o.lpstrFilter = L"Pictures (JPG, PNG)\0*.jpg;*.jpeg;*.png\0";
        o.lpstrFile = file;
        o.nMaxFile = 1024;
        o.lpstrTitle = L"Choose a picture for your board";
        o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_DONTADDTORECENT;
        if (!GetOpenFileNameW(&o)) return;
    }
    if (overlay_ != OvPicker || !editing()) return;  // (the game went on behind the dialog)
    const HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    int id = 0;
    pick_.note = importPicture(file, id);
    SetCursor(old);
    if (!pick_.note.empty()) return;
    BoardLook& l = *editing();
    dropped_.push_back(l.picture);
    if (l.art != BoardArt::Scene) {
        l.solidA = 0.6f;
        l.solidB = 0.7f;
    }
    if (!l.picture) l.felt = 0x101014;  // dimming goes towards the board colour
    l.art = BoardArt::Scene;
    l.picture = id;
    l.px = l.py = 0.5f;
    l.zoom = 1;
    l.dim = 0.2f;
}

// ------------------------------------------------------------------ the editor
BoardLook* App::editing() { return boardChoice_ >= kOwnBoard && boardChoice_ - kOwnBoard < int(ownBoards_.size()) ? &ownBoards_[boardChoice_ - kOwnBoard].look : nullptr; }

void App::openPicker() {
    if (!editing()) return;
    pick_ = Picker{};
    pick_.before = ownBoards_[boardChoice_ - kOwnBoard];
    overlay_ = OvPicker;
    selected_ = -1;
    pickPart(0);
}

void App::pickPart(int part) {
    pick_.part = part;
    pick_.hex.clear();
    toHsv(boardColour(*editing(), part), pick_.h, pick_.s, pick_.v);
}

void App::setPicked(unsigned c, bool keepHue) {
    boardColour(*editing(), pick_.part) = c;
    if (!keepHue) toHsv(c, pick_.h, pick_.s, pick_.v);
    pick_.hex.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The colour of this part goes to the front of the recent ones, if it was changed.
void App::rememberPicked() {
    const unsigned c = boardColour(*editing(), pick_.part);
    if (c == boardColour(pick_.before.look, pick_.part)) return;
    std::erase(recent_, c);
    recent_.insert(recent_.begin(), c);
    if (recent_.size() > 8) recent_.resize(8);
}

void App::endNaming() {
    pick_.naming = false;
    std::wstring& n = ownBoards_[boardChoice_ - kOwnBoard].name;
    n = cleanLine(n);
    if (n.empty()) n = L"My board";
}

void App::closePicker() {
    if (editing()) {
        endNaming();
        rememberPicked();
    }
    pick_.drag = 0;
    saveOwnBoards();
    saveSettings();
    cleanPictures();
    openBoards();
}

void App::pickerLayout() {
    const float l = panel_.left + 14, r = panel_.right - 14, t = panel_.top;
    pick_.area = pick_.hue = pick_.box = {};
    for (auto& s : pick_.slider) s = {};
    pick_.nameBox = D2D1::RectF(l, t + 12, r, t + 40);
    if (pick_.tab == 0) {
        const float y = t + 176, h = std::clamp(panel_.bottom - t - 470, 90.f, 240.f);
        pick_.area = D2D1::RectF(l, y, r, y + h);
        pick_.hue = D2D1::RectF(l, y + h + 12, r, y + h + 28);
        pick_.box = D2D1::RectF(l, y + h + 40, l + 108, y + h + 68);
        return;
    }
    const BoardLook* e = editing();
    if (!e || e->art != BoardArt::Scene) return;
    float y = t + 252;
    for (int i = e->picture ? 0 : 1; i < 3; ++i, y += 50) pick_.slider[i] = D2D1::RectF(l + 8, y, r - 8, y + 12);
}

void App::pickerButtons(std::vector<Button>& out) {
    const BoardLook* e = editing();
    if (!e) return;
    pickerLayout();
    const float l = panel_.left + 14, r = panel_.right - 14, w = r - l, t = panel_.top, half = (w - 10) / 2;
    auto hidden = [&](int id, float x, float y, float cw, float ch) {
        out.push_back({id, D2D1::RectF(x, y, x + cw, y + ch), L"", true, BtnStyle::Hidden});
    };
    hidden(BTN_PICK_NAME, l, t + 12, w, 28);
    out.push_back({BTN_PICK_TAB, D2D1::RectF(l, t + 48, l + half, t + 74), L"Colours", true, BtnStyle::Chip, pick_.tab == 0});
    out.push_back({BTN_PICK_TAB + 1, D2D1::RectF(l + half + 10, t + 48, r, t + 74), L"Background", true, BtnStyle::Chip, pick_.tab == 1});
    if (pick_.tab == 0) {
        const float pw = (w - 16) / 3;
        for (int i = 0; i < 6; ++i) hidden(BTN_PART + i, l + (i % 3) * (pw + 8), t + 84 + (i / 3) * 45, pw, 42);
        const float cw = (w - 7 * 6) / 8, y = pick_.box.bottom + 28;
        for (int i = 0; i < 16; ++i) hidden(BTN_READYMADE + i, l + (i % 8) * (cw + 6), y + (i / 8) * 28, cw, 22);
        for (size_t i = 0; i < recent_.size(); ++i) hidden(BTN_RECENT + int(i), l + i * (cw + 6), y + 76, cw, 22);
    } else if (e->picture) {
        out.push_back({BTN_PICTURE, D2D1::RectF(l, t + 86, l + half, t + 122), L"Change...", true, BtnStyle::Overlay});
        out.push_back({BTN_PICTURE_OFF, D2D1::RectF(l + half + 10, t + 86, r, t + 122), L"Remove", true, BtnStyle::Overlay});
    } else {
        out.push_back({BTN_PICTURE, D2D1::RectF(l, t + 86, r, t + 122), L"Use my own picture...", true, BtnStyle::Overlay});
    }
    const float by = panel_.bottom - 50;
    out.push_back({BTN_PICK_DONE, D2D1::RectF(l, by, l + half, by + 38), L"Done", true, BtnStyle::Overlay});
    out.push_back({BTN_PICK_UNDO, D2D1::RectF(l + half + 10, by, r, by + 38), L"Undo all", true, BtnStyle::Overlay});
}

void App::drawPicker() {
    BoardLook* e = editing();
    if (!e) return;
    const D2D1_COLOR_F bright = rgb(kBright), dim = rgb(kGrey);
    fillRect(panel_, rgb(0x24262C));
    pickerLayout();
    const float l = panel_.left + 14, r = panel_.right - 14, t = panel_.top;
    auto handle = [&](float x, float y, float size, unsigned c) {
        const D2D1_ELLIPSE el = D2D1::Ellipse(pt(x, y), size, size);
        brush_->SetColor(rgb(c));
        rt_->FillEllipse(el, brush_.Get());
        brush_->SetColor(rgb(0x000000, 0.6f));
        rt_->DrawEllipse(el, brush_.Get(), 4.5f);
        brush_->SetColor(rgb(0xFFFFFF));
        rt_->DrawEllipse(el, brush_.Get(), 2.5f);
    };
    // the name, a box to type in
    fillRect(pick_.nameBox, rgb(0x15161A));
    brush_->SetColor(rgb(pick_.naming ? kYellow : 0x5A5E67));
    rt_->DrawRectangle(pick_.nameBox, brush_.Get(), 1);
    text(ownBoards_[boardChoice_ - kOwnBoard].name + (pick_.naming ? L"_" : L""),
         D2D1::RectF(pick_.nameBox.left + 10, pick_.nameBox.top + 4, r - (pick_.naming ? 4 : 52), pick_.nameBox.bottom), fmt_.Get(), bright);
    if (!pick_.naming) text(L"Rename", D2D1::RectF(r - 48, pick_.nameBox.top + 7, r, pick_.nameBox.bottom), fmtTinyL_.Get(), dim);

    if (pick_.tab == 1) {
        float y = t + 130;
        for (const wchar_t* s : {L"JPG or PNG, up to 20 MB, at least 1280 x 720", L"and at most 8000 pixels on the longest side.", L"It is copied for this board and stays on this PC."}) {
            text(s, D2D1::RectF(l, y, r + 8, y + 16), fmtTinyL_.Get(), dim);
            y += 15;
        }
        if (!pick_.note.empty()) text(pick_.note, D2D1::RectF(l, t + 182, r, t + 226), fmt_.Get(), rgb(kWarn));
        const float v[3] = {(e->zoom - 1) / (kMaxZoom - 1), e->dim / kMaxDim, (e->solidA - kMinSolid) / (1 - kMinSolid)};
        const wchar_t* names[3] = {L"Zoom", L"Dim the background", L"Points: see-through to solid"};
        for (int i = 0; i < 3; ++i) {
            const D2D1_RECT_F& s = pick_.slider[i];
            if (s.right <= s.left) continue;
            const float cy = (s.top + s.bottom) / 2, x = s.left + v[i] * (s.right - s.left);
            text(names[i], D2D1::RectF(l, s.top - 20, r, s.top - 2), fmtSmall_.Get(), bright);
            brush_->SetColor(rgb(0x45484F));
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(s.left, cy - 3, s.right, cy + 3), 3, 3), brush_.Get());
            brush_->SetColor(rgb(0x4E7ACB));
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(s.left, cy - 3, x, cy + 3), 3, 3), brush_.Get());
            handle(x, cy, 7, 0x4E7ACB);
        }
        if (e->picture) {
            text(L"Drag the picture on the board to move it.", D2D1::RectF(l, t + 376, r, t + 392), fmtTinyL_.Get(), dim);
            text(L"The mouse wheel zooms.", D2D1::RectF(l, t + 391, r, t + 407), fmtTinyL_.Get(), dim);
        }
        for (auto& b : buttons_) drawButton(b);
        return;
    }

    auto gradient = [&](const D2D1_RECT_F& rc, bool down, const std::vector<D2D1_GRADIENT_STOP>& stops) {
        ComPtr<ID2D1GradientStopCollection> coll;
        ComPtr<ID2D1LinearGradientBrush> b;
        rt_->CreateGradientStopCollection(stops.data(), UINT32(stops.size()), coll.GetAddressOf());
        if (!coll) return;
        rt_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(pt(rc.left, rc.top), down ? pt(rc.left, rc.bottom) : pt(rc.right, rc.top)),
                                       coll.Get(), b.GetAddressOf());
        if (b) rt_->FillRoundedRectangle(D2D1::RoundedRect(rc, 5, 5), b.Get());
    };
    auto chip = [&](const D2D1_RECT_F& rc, unsigned c, bool on) {
        brush_->SetColor(rgb(c));
        rt_->FillRoundedRectangle(D2D1::RoundedRect(rc, 5, 5), brush_.Get());
        brush_->SetColor(on ? rgb(kYellow) : rgb(0x5A5E67));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(rc, 5, 5), brush_.Get(), on ? 2.5f : 1.f);
    };
    const unsigned now = boardColour(*e, pick_.part);
    for (const Button& b : buttons_) {
        if (b.id >= BTN_PART && b.id < BTN_PART + 6) {
            const int i = b.id - BTN_PART;
            chip(D2D1::RectF(b.r.left, b.r.top, b.r.right, b.r.top + 22), boardColour(*e, i), i == pick_.part);
            text(i == 1 && e->art == BoardArt::Scene ? L"Dimming" : kBoardParts[i], D2D1::RectF(b.r.left, b.r.top + 24, b.r.right + 8, b.r.bottom),
                 fmtTinyL_.Get(), i == pick_.part ? rgb(kYellow) : bright);
        } else if (b.id >= BTN_READYMADE && b.id < BTN_READYMADE + 16) {
            chip(b.r, kReadyMade[b.id - BTN_READYMADE], kReadyMade[b.id - BTN_READYMADE] == now);
        } else if (b.id >= BTN_RECENT && b.id < BTN_RECENT + int(recent_.size())) {
            chip(b.r, recent_[b.id - BTN_RECENT], recent_[b.id - BTN_RECENT] == now);
        }
    }
    // the colour area: more colour to the right, darker below
    const D2D1_RECT_F& a = pick_.area;
    gradient(a, false, {{0, rgb(0xFFFFFF)}, {1, rgb(fromHsv(pick_.h, 1, 1))}});
    gradient(a, true, {{0, rgb(0x000000, 0)}, {1, rgb(0x000000)}});
    std::vector<D2D1_GRADIENT_STOP> rainbow;
    for (int i = 0; i <= 6; ++i) rainbow.push_back({i / 6.f, rgb(fromHsv(i == 6 ? 0 : i / 6.f, 1, 1))});
    gradient(pick_.hue, false, rainbow);
    handle(a.left + pick_.s * (a.right - a.left), a.bottom - pick_.v * (a.bottom - a.top), 8, now);
    handle(pick_.hue.left + pick_.h * (pick_.hue.right - pick_.hue.left), (pick_.hue.top + pick_.hue.bottom) / 2, 9, fromHsv(pick_.h, 1, 1));
    // the hex box, then before and now
    const D2D1_RECT_F& box = pick_.box;
    fillRect(box, rgb(0x15161A));
    brush_->SetColor(pick_.hex.empty() ? rgb(0x5A5E67) : rgb(kYellow));
    rt_->DrawRectangle(box, brush_.Get(), 1);
    wchar_t hex[16];
    swprintf(hex, 16, L"#%06X", now);
    text(pick_.hex.empty() ? std::wstring(hex) : L"#" + pick_.hex + L"_", D2D1::RectF(box.left + 10, box.top + 4, box.right, box.bottom), fmt_.Get(), bright);
    const unsigned was = boardColour(pick_.before.look, pick_.part);
    const float mid = box.right + 12, half = (r - mid) / 2;
    fillRect(D2D1::RectF(mid, box.top, mid + half, box.bottom), rgb(was));
    fillRect(D2D1::RectF(mid + half, box.top, r, box.bottom), rgb(now));
    auto on = [](unsigned c) { return luminance(c) > 0.5f ? rgb(0x1E1E1E) : rgb(0xFFFFFF); };
    text(L"before", D2D1::RectF(mid + 5, box.top + 7, mid + half, box.bottom), fmtTinyL_.Get(), on(was));
    text(L"now", D2D1::RectF(mid + half + 5, box.top + 7, r, box.bottom), fmtTinyL_.Get(), on(now));
    text(L"Ready-made colours", D2D1::RectF(l, box.bottom + 10, r, box.bottom + 26), fmtTinyL_.Get(), dim);
    text(recent_.empty() ? L"Recent colours will show here" : L"Recent colours", D2D1::RectF(l, box.bottom + 86, r, box.bottom + 102), fmtTinyL_.Get(), dim);
    const bool alike = checkersAlike(*e);
    text(alike ? L"Your checkers and theirs are hard to tell apart." : L"Drag, or type a hex colour such as 2F6B45.",
         D2D1::RectF(l, panel_.bottom - 72, r + 8, panel_.bottom - 54), fmtTinyL_.Get(), alike ? rgb(kWarn) : dim);
    for (auto& b : buttons_) drawButton(b);
}

// A press in the editor: true when something is being dragged from here.
bool App::pickerPress(float x, float y) {
    if (!editing()) return false;
    auto in = [&](const D2D1_RECT_F& r, float m) { return r.right > r.left && x >= r.left - m && x <= r.right + m && y >= r.top - m && y <= r.bottom + m; };
    pick_.drag = in(pick_.area, 4) ? 1 : in(pick_.hue, 5) ? 2 : 0;
    for (int i = 0; i < 3; ++i)
        if (in(pick_.slider[i], 8)) pick_.drag = 3 + i;
    if (!pick_.drag && pick_.tab == 1 && editing()->picture && in(sceneRect_, 0)) pick_.drag = 6;
    pick_.last = pt(x, y);
    if (!pick_.drag) return false;
    if (pick_.naming) endNaming();
    SetCapture(hwnd_);
    if (pick_.drag != 6) pickAt(x, y);
    return true;
}

void App::pickAt(float x, float y) {
    BoardLook* e = editing();
    if (!e) return;
    if (pick_.drag == 6) {  // the picture follows the mouse
        if (ID2D1Bitmap* b = pictureBitmap(e->picture, pictureSide(*e, sceneRect_))) {
            const D2D1_SIZE_F size = b->GetSize();
            D2D1_RECT_F s = pictureWindow(*e, sceneRect_, size);
            const float k = (s.right - s.left) / (sceneRect_.right - sceneRect_.left);
            e->px = (s.left + s.right) / 2 / size.width - (x - pick_.last.x) * k / size.width;
            e->py = (s.top + s.bottom) / 2 / size.height - (y - pick_.last.y) * k / size.height;
            s = pictureWindow(*e, sceneRect_, size);  // no further than its edge
            e->px = (s.left + s.right) / 2 / size.width;
            e->py = (s.top + s.bottom) / 2 / size.height;
        }
        pick_.last = pt(x, y);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const D2D1_RECT_F& rc = pick_.drag == 1 ? pick_.area : pick_.drag == 2 ? pick_.hue : pick_.slider[pick_.drag - 3];
    if (rc.right <= rc.left) return;
    const float fx = std::clamp((x - rc.left) / (rc.right - rc.left), 0.f, 1.f);
    if (pick_.drag >= 3) {
        if (pick_.drag == 3) e->zoom = 1 + fx * (kMaxZoom - 1);
        else if (pick_.drag == 4) e->dim = fx * kMaxDim;
        else {
            e->solidA = kMinSolid + fx * (1 - kMinSolid);
            e->solidB = std::min(1.f, e->solidA + 0.1f);  // the darker points need a little more
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (pick_.drag == 1) {
        pick_.s = fx;
        pick_.v = 1 - std::clamp((y - rc.top) / (rc.bottom - rc.top), 0.f, 1.f);
    } else {
        pick_.h = std::min(fx, 0.999f);
    }
    setPicked(fromHsv(pick_.h, pick_.s, pick_.v), true);
}

void App::onMouseMove(int px, int py) {
    if (edge_) {
        (lobbyVisible_ ? lobbyWidth_ : gameWidth_) = std::clamp(int(panelLeft_ ? px / dpiScale_ - 15 : W_ - 15 - px / dpiScale_), 270, 700);
        layout();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const float x = px / dpiScale_, y = py / dpiScale_;
    if (pick_.drag && overlay_ == OvPicker) pickAt(x, y);
    if (drag_.from < 0) return;
    drag_.at = D2D1::Point2F(x, y);
    if (!drag_.moved && std::hypot(x - drag_.start.x, y - drag_.start.y) > 5) {
        drag_.moved = true;
        selected_ = drag_.from;  // shows where it can go
    }
    if (drag_.moved) InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::onLButtonUp(bool released) {
    if (edge_) {
        edge_ = false;
        // what is kept is the width it really got
        (lobbyVisible_ ? lobbyWidth_ : gameWidth_) = int(panel_.right - panel_.left + 0.5f);
        ReleaseCapture();
        saveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (drag_.from >= 0) {
        const Drag d = drag_;
        drag_ = Drag{};  // (first: letting go of the mouse comes back here)
        if (GetCapture() == hwnd_) ReleaseCapture();
        dropChecker(d, released);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (!pick_.drag) return;
    pick_.drag = 0;
    if (GetCapture() == hwnd_) ReleaseCapture();
    saveOwnBoards();
}

void App::pickerWheel(int delta) {
    BoardLook* e = editing();
    if (!e || pick_.tab != 1 || !e->picture) return;
    e->zoom = std::clamp(e->zoom * std::pow(1.1f, delta / 120.f), 1.f, kMaxZoom);
    saveOwnBoards();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::pickerKey(WPARAM vk) {
    if (vk == VK_RETURN || vk == VK_ESCAPE) {
        if (pick_.naming) {
            endNaming();
            saveOwnBoards();
        } else if (!pick_.hex.empty()) {
            pick_.hex.clear();  // (a colour half typed: only that is dropped)
        } else {
            closePicker();
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Typing goes to the name while it is being changed, otherwise to the hex box; its sixth digit sets the colour.
void App::pickerChar(wchar_t ch) {
    if (!editing()) return;
    std::wstring in(1, ch);
    if (ch == 22) {  // Ctrl+V
        in.clear();
        if (OpenClipboard(hwnd_)) {
            if (HANDLE d = GetClipboardData(CF_UNICODETEXT))
                if (auto* t = static_cast<const wchar_t*>(GlobalLock(d))) {
                    in.assign(t, wcsnlen(t, 64));
                    GlobalUnlock(d);
                }
            CloseClipboard();
        }
    }
    if (pick_.naming) {
        std::wstring& n = ownBoards_[boardChoice_ - kOwnBoard].name;
        if (ch == 8 && !n.empty()) n.pop_back();
        for (wchar_t c : in)
            if (c >= 32 && c != 127 && n.size() < kMaxName) n += c;
    } else if (pick_.tab == 0) {
        if (ch == 22) pick_.hex.clear();
        if (ch == 8 && !pick_.hex.empty()) pick_.hex.pop_back();
        for (wchar_t c : in)
            if (c < 128 && iswxdigit(c) && pick_.hex.size() < 6) pick_.hex += wchar_t(towupper(c));
        if (pick_.hex.size() == 6) {
            setPicked(unsigned(std::wcstoul(pick_.hex.c_str(), nullptr, 16)));
            saveOwnBoards();
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ------------------------------------------------------------------ the Boards page
static D2D1_RECT_F galleryRect(D2D1_RECT_F b) { return D2D1::RectF(b.left + 10, b.top + 10, b.right - 10, b.bottom - 10); }

static D2D1_RECT_F boardThumb(D2D1_RECT_F o, int slot) {  // four across, three down
    const float gap = 14, w = (o.right - o.left - 60 - 3 * gap) / 4, h = (o.bottom - o.top - 58 - 88) / 3;
    const float x = o.left + 30 + (slot % 4) * (w + gap), y = o.top + 58 + (slot / 4) * h;
    return D2D1::RectF(x, y, x + w, y + h - 30);
}

void App::openBoards() {
    overlay_ = OvBoards;
    askDelete_ = false;
    boardTab_ = boardChoice_ >= kOwnBoard ? 3 : boardChoice_ >= kExoticBoards ? 2 : boardChoice_ > kOldOwnBoard ? 1 : 0;
    thumbLayer_.Reset();
}

std::vector<int> App::boardsOnTab() const {
    std::vector<int> v;
    if (boardTab_ == 3)
        for (int i = 0; i < int(ownBoards_.size()); ++i) v.push_back(kOwnBoard + i);
    else
        for (int i = boardTab_ == 2 ? kExoticBoards : boardTab_ ? kOldOwnBoard + 1 : 0; i < (boardTab_ == 2 ? kBoards : boardTab_ ? kExoticBoards : kOldOwnBoard); ++i) v.push_back(i);
    return v;
}

void App::boardButtons(std::vector<Button>& out) {
    const D2D1_RECT_F o = galleryRect(board_);
    static const wchar_t* const tabs[4] = {L"Boards", L"Old-school and scenic", L"Exotic", L"My boards"};
    float x = o.left + 30;
    for (int i = 0; i < 4; ++i) {
        const float w = 34 + 7.f * wcslen(tabs[i]);
        out.push_back({BTN_BOARD_TAB + i, D2D1::RectF(x, o.top + 16, x + w, o.top + 44), tabs[i], true, BtnStyle::Chip, boardTab_ == i});
        x += w + 8;
    }
    const std::vector<int> list = boardsOnTab();
    auto tile = [&](int slot, int id) {
        const D2D1_RECT_F t = boardThumb(o, slot);
        out.push_back({id, D2D1::RectF(t.left, t.top, t.right, t.bottom + 22), L"", true, BtnStyle::Hidden});
    };
    for (size_t i = 0; i < list.size(); ++i) tile(int(i), BTN_BOARD + list[i]);
    if (boardTab_ == 3 && ownBoards_.size() < kMaxOwn) tile(int(list.size()), BTN_BOARD_NEW);
    const float y = o.bottom - 52;
    const bool own = boardChoice_ >= kOwnBoard;
    out.push_back({BTN_BOARD_CLOSE, D2D1::RectF(o.left + 30, y, o.left + 160, y + 38), L"Close (Esc)", true, BtnStyle::Overlay});
    out.push_back({BTN_BOARD_EDIT, D2D1::RectF(o.left + 170, y, o.left + 330, y + 38), own ? L"Edit this board" : L"Copy and edit", own || ownBoards_.size() < kMaxOwn, BtnStyle::Overlay});
    if (own) {
        out.push_back({BTN_BOARD_COPY, D2D1::RectF(o.left + 340, y, o.left + 430, y + 38), L"Copy", ownBoards_.size() < kMaxOwn, BtnStyle::Overlay});
        out.push_back({BTN_BOARD_DELETE, D2D1::RectF(o.left + 440, y, o.left + 590, y + 38), askDelete_ ? L"Yes, delete it" : L"Delete", true, BtnStyle::Overlay});
    }
}

void App::drawBoardsOverlay() {
    const D2D1_RECT_F o = galleryRect(board_);
    fillRect(o, rgb(0x15161A));
    const std::vector<int> list = boardsOnTab();
    float key[5] = {W_, H_, bw_, dpiScale_ + 10 * boardTab_, bx_};
    if (!thumbLayer_ || memcmp(key, thumbKey_, sizeof key) != 0) {
        memcpy(thumbKey_, key, sizeof key);
        for (int i : list)
            if (const int p = chosenLook(i).picture) pictureBitmap(p, kThumbSide);
        thumbLayer_ = toLayer([&] {
            // the real drawing code on a small board
            const float keep[] = {bx_, by_, bw_, bh_, frameX_, frameY_, colW_, barW_, trayW_, ph_, cd_};
            const BoardLook look = look_;
            for (size_t n = 0; n < list.size(); ++n) {
                const D2D1_RECT_F t = boardThumb(o, int(n));
                setLook(chosenLook(list[n]));
                bx_ = t.left; by_ = t.top; bw_ = t.right - t.left; bh_ = t.bottom - t.top;
                frameX_ = 5; frameY_ = 6;
                colW_ = barW_ = (bw_ - 2 * frameX_) / 14.4f;
                trayW_ = colW_ * 1.4f;
                ph_ = (bh_ - 2 * frameY_) * 0.42f;
                cd_ = std::min(colW_ * 0.92f, ph_ / 5);
                rt_->PushAxisAlignedClip(t, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                drawBoardArt(false);
                const int spots[8][3] = {{6, 0, 5}, {8, 0, 3}, {13, 0, 5}, {24, 0, 2}, {19, 1, 5}, {17, 1, 3}, {12, 1, 5}, {1, 1, 2}};
                for (auto& s : spots)
                    for (int k = 0; k < s[2]; ++k) {
                        const D2D1_POINT_2F c = slotPos(s[1], s[0], k);
                        drawChecker(c.x, c.y, s[1], 0, cd_ / 2 - 0.5f);
                    }
                rt_->PopAxisAlignedClip();
            }
            bx_ = keep[0]; by_ = keep[1]; bw_ = keep[2]; bh_ = keep[3]; frameX_ = keep[4]; frameY_ = keep[5];
            colW_ = keep[6]; barW_ = keep[7]; trayW_ = keep[8]; ph_ = keep[9]; cd_ = keep[10];
            setLook(look);
        });
    }
    if (thumbLayer_) rt_->DrawBitmap(thumbLayer_.Get(), o, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, o);
    for (size_t n = 0; n < list.size(); ++n) {
        const D2D1_RECT_F t = boardThumb(o, int(n));
        const bool on = list[n] == boardChoice_;
        brush_->SetColor(on ? rgb(kYellow) : rgb(0x45484F));
        rt_->DrawRectangle(D2D1::RectF(t.left - 2, t.top - 2, t.right + 2, t.bottom + 2), brush_.Get(), on ? 3.f : 1.f);
        rt_->PushAxisAlignedClip(D2D1::RectF(t.left, t.bottom, t.right + 4, t.bottom + 26), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        text(boardName(list[n]), D2D1::RectF(t.left, t.bottom + 4, t.right, t.bottom + 24), fmtSmall_.Get(), on ? rgb(kYellow) : rgb(kBright));
        rt_->PopAxisAlignedClip();
    }
    if (boardTab_ == 3 && ownBoards_.size() < kMaxOwn) {
        const D2D1_RECT_F t = boardThumb(o, int(list.size()));
        fillRect(t, rgb(0x24262C));
        brush_->SetColor(rgb(0x5A5E67));
        rt_->DrawRectangle(t, brush_.Get(), 1);
        const float cx = (t.left + t.right) / 2, cy = (t.top + t.bottom) / 2;
        line(pt(cx - 14, cy), pt(cx + 14, cy), rgb(kBright), 3);
        line(pt(cx, cy - 14), pt(cx, cy + 14), rgb(kBright), 3);
        text(L"New board", D2D1::RectF(t.left, t.bottom + 4, t.right, t.bottom + 24), fmtSmall_.Get(), rgb(kBright));
    }
    text(askDelete_ ? L"Delete \"" + boardName(boardChoice_) + L"\"? This can't be undone."
         : boardTab_ == 3 ? std::wstring(ownBoards_.size() < kMaxOwn ? L"Click a board to use it. A new board starts as a copy of the one you use now."
                                                               : L"This page is full. Delete a board to make room for another.")
         : boardChoice_ >= kOwnBoard ? std::wstring(L"Click a board to use it.")
                          : std::wstring(L"Click a board to use it. \"Copy and edit\" makes one of your own from it."),
         D2D1::RectF(o.left + 30, o.bottom - 78, o.right - 10, o.bottom - 58), fmtSmall_.Get(), rgb(askDelete_ ? kWarn : kGrey));
    for (auto& b : buttons_) drawButton(b);
}

bool App::boardButton(int id) {
    if (id < BTN_BOARD_CLOSE || id > BTN_BOARD_NEW) return false;
    const bool asked = askDelete_;
    askDelete_ = false;
    if (id == BTN_BOARD_CLOSE) { overlay_ = OvNone; return true; }
    if (id >= BTN_BOARD_TAB && id < BTN_BOARD_TAB + 4) { boardTab_ = id - BTN_BOARD_TAB; return true; }
    if (id == BTN_BOARD_NEW) { makeOwn(boardChoice_, L"My board"); return true; }
    if (id == BTN_BOARD_COPY || (id == BTN_BOARD_EDIT && boardChoice_ < kOwnBoard)) {
        makeOwn(boardChoice_, boardName(boardChoice_) + L" copy");
        return true;
    }
    if (id == BTN_BOARD_EDIT) { openPicker(); return true; }
    if (id == BTN_BOARD_DELETE) {
        if (asked) deleteOwn(boardChoice_ - kOwnBoard);
        else askDelete_ = true;
        return true;
    }
    if (id >= BTN_BOARD) {
        boardChoice_ = id - BTN_BOARD;
        saveSettings();
        return true;
    }
    // the editor
    BoardLook* e = editing();
    if (!e) return false;
    if (pick_.naming && id != BTN_PICK_NAME) endNaming();
    if (id == BTN_PICK_NAME) pick_.naming = true;
    else if (id == BTN_PICK_TAB || id == BTN_PICK_TAB + 1) {
        pick_.tab = id - BTN_PICK_TAB;
        pick_.hex.clear();
        pick_.note.clear();
    } else if (id >= BTN_PART && id < BTN_PART + 6) {
        rememberPicked();
        pickPart(id - BTN_PART);
    } else if (id >= BTN_READYMADE && id < BTN_READYMADE + 16) setPicked(kReadyMade[id - BTN_READYMADE]);
    else if (id >= BTN_RECENT && id < BTN_RECENT + int(recent_.size())) setPicked(recent_[id - BTN_RECENT]);
    else if (id == BTN_PICTURE) choosePicture();
    else if (id == BTN_PICTURE_OFF) {
        dropped_.push_back(e->picture);
        e->picture = 0;
        e->art = BoardArt::Plain;
        e->solidA = e->solidB = 1;
        e->dim = 0;
        pick_.note.clear();
    } else if (id == BTN_PICK_DONE) {
        closePicker();
        return true;
    } else if (id == BTN_PICK_UNDO) {
        dropped_.push_back(e->picture);
        ownBoards_[boardChoice_ - kOwnBoard] = pick_.before;
        pick_.note.clear();
        pickPart(pick_.part);
    } else return false;
    saveOwnBoards();
    return true;
}
