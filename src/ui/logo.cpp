// The wordmark (assets/wordmark-dark.png, inside the program as a resource): over the side panel, and in the About box.
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <vector>

#include "ui/logo.h"

using Microsoft::WRL::ComPtr;

std::vector<BYTE> wordmarkPixels(int high, int& wide) {
    std::vector<BYTE> px;
    const HMODULE self = GetModuleHandleW(nullptr);
    const HRSRC found = FindResourceW(self, MAKEINTRESOURCEW(2), RT_RCDATA);
    const HGLOBAL held = found ? LoadResource(self, found) : nullptr;
    if (!held || high < 1) return px;
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> data;
    ComPtr<IWICBitmapDecoder> file;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> pixels;
    ComPtr<IWICBitmapScaler> sized;
    UINT pw = 0, ph = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.GetAddressOf()))) ||
        FAILED(wic->CreateStream(data.GetAddressOf())) ||
        FAILED(data->InitializeFromMemory(static_cast<BYTE*>(LockResource(held)), SizeofResource(self, found))) ||
        FAILED(wic->CreateDecoderFromStream(data.Get(), nullptr, WICDecodeMetadataCacheOnDemand, file.GetAddressOf())) ||
        FAILED(file->GetFrame(0, frame.GetAddressOf())) || FAILED(frame->GetSize(&pw, &ph)) || !ph ||
        FAILED(wic->CreateFormatConverter(pixels.GetAddressOf())) ||
        FAILED(pixels->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return px;
    wide = std::max(1, int(double(pw) * high / ph + 0.5));
    if (FAILED(wic->CreateBitmapScaler(sized.GetAddressOf())) || FAILED(sized->Initialize(pixels.Get(), UINT(wide), UINT(high), WICBitmapInterpolationModeFant))) return px;
    px.resize(size_t(wide) * high * 4);
    if (FAILED(sized->CopyPixels(nullptr, UINT(wide) * 4, UINT(px.size()), px.data()))) px.clear();
    return px;
}

// A band w x h in the dark of the wordmark's background, the wordmark `mark` high in its middle. Null if it can't be made.
static HBITMAP wordmarkBand(int w, int h, int mark) {
    int mw = 0;
    const std::vector<BYTE> px = wordmarkPixels(mark, mw);
    if (px.empty() || mw > w || mark > h) return nullptr;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    void* bits = nullptr;
    const HBITMAP out = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!out) return nullptr;
    BYTE* to = static_cast<BYTE*>(bits);
    const BYTE back[4] = {0x1D, 0x17, 0x15, 0xFF};
    for (int i = 0; i < w * h * 4; ++i) to[i] = back[i % 4];
    const int x0 = (w - mw) / 2, y0 = (h - mark) / 2;
    for (int y = 0; y < mark; ++y)
        for (int x = 0; x < mw; ++x) {
            const BYTE* from = &px[(size_t(y) * mw + x) * 4];
            BYTE* p = to + (size_t(y + y0) * w + x + x0) * 4;
            for (int c = 0; c < 3; ++c) p[c] = BYTE(std::min(255, from[c] + back[c] * (255 - from[3]) / 255));
        }
    return out;
}

HBITMAP addWordmark(HWND box) {
    const UINT dpi = GetDpiForWindow(box);
    const int high = MulDiv(92, dpi, 96), mark = MulDiv(56, dpi, 96);
    RECT in{}, r{};
    GetClientRect(box, &in);
    const HBITMAP band = wordmarkBand(in.right, high, mark);
    if (!band) return nullptr;
    for (HWND c = GetWindow(box, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        GetWindowRect(c, &r);
        MapWindowPoints(nullptr, box, reinterpret_cast<POINT*>(&r), 2);
        SetWindowPos(c, nullptr, r.left, r.top + high, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    GetWindowRect(box, &r);
    SetWindowPos(box, nullptr, r.left, std::max(0L, r.top - high / 2), r.right - r.left, r.bottom - r.top + high, SWP_NOZORDER | SWP_NOACTIVATE);
    const HWND top = CreateWindowExW(0, L"STATIC", L"FIBS Master", WS_CHILD | WS_VISIBLE | SS_BITMAP, 0, 0, in.right, high, box, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(top, STM_SETIMAGE, IMAGE_BITMAP, LPARAM(band));
    return band;
}
