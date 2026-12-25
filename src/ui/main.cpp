#include <windows.h>
#include <functional>
#include <string>

#include "ui/app.h"
#include "ui/engine_helper.h"
#include "version.h"

static const wchar_t* kWindowClass = L"FIBSMaster";

static App* g_app = nullptr;

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            if (g_app) g_app->paint();
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_APP_PICTURE:
            if (g_app) g_app->savePicture();
            return 0;
        case WM_SIZE:
            if (g_app) g_app->resize(LOWORD(lp), HIWORD(lp));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLORSTATIC:  // (the chat box while it is closed)
        case WM_CTLCOLOREDIT:
            if (g_app)
                if (HBRUSH b = g_app->ctlColor(HDC(wp), HWND(lp))) return LRESULT(b);
            break;
        case WM_LBUTTONDOWN: SetFocus(hwnd); if (g_app) g_app->onLButton(short(LOWORD(lp)), short(HIWORD(lp))); return 0;
        case WM_RBUTTONDOWN: SetFocus(hwnd); if (g_app) g_app->onRButton(short(LOWORD(lp)), short(HIWORD(lp))); return 0;
        case WM_SETCURSOR: {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            if (g_app && HWND(wp) == hwnd && LOWORD(lp) == HTCLIENT && g_app->onPanelEdge(p.x, p.y)) {
                SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
                return TRUE;
            }
            break;
        }
        case WM_MOUSEMOVE: if (g_app && g_app->dragging()) g_app->onMouseMove(short(LOWORD(lp)), short(HIWORD(lp))); return 0;
        case WM_LBUTTONUP:
            if (g_app && g_app->dragging()) {
                g_app->onMouseMove(short(LOWORD(lp)), short(HIWORD(lp)));
                g_app->onLButtonUp(true);
            }
            return 0;
        case WM_CAPTURECHANGED: if (g_app) g_app->onLButtonUp(false); return 0;
        case WM_MOUSEWHEEL: if (g_app) g_app->onWheel(GET_WHEEL_DELTA_WPARAM(wp)); return 0;
        case WM_KEYDOWN: if (g_app) g_app->onKey(wp); return 0;
        case WM_CHAR: if (g_app) g_app->onChar(wchar_t(wp)); return 0;
        case WM_COMMAND: if (g_app) g_app->onCommand(LOWORD(wp)); return 0;
        case WM_TIMER: if (g_app) g_app->onTimer(wp); return 0;
        case WM_APP_NET: if (g_app) g_app->onNetwork(); return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            UINT dpi = GetDpiForWindow(hwnd);
            mmi->ptMinTrackSize = {MulDiv(980, dpi, 96), MulDiv(660, dpi, 96)};
            return 0;
        }
        case WM_DPICHANGED: {
            auto* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            if (g_app) g_app->onDpiChanged();
            return 0;
        }
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int show) {
    if (std::wstring(args) == L"--engine") return runEngineProcess();
    // One copy per data folder: two would log in as the same player and write the same files.
    wchar_t appData[MAX_PATH] = L"";
    GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH);
    HANDLE single = CreateMutexW(nullptr, FALSE,
                                 (L"Local\\FIBSMaster_" + std::to_wstring(std::hash<std::wstring>{}(appData))).c_str());
    if (single && WaitForSingleObject(single, 3000) == WAIT_TIMEOUT) {
        if (HWND other = backgroundLaunch() ? nullptr : FindWindowW(kWindowClass, nullptr)) showWindowFront(other);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    // the logo (fibsmaster.rc): the exact size for the taskbar and for the title bar
    const auto icon = [&](int size) { return static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(size), GetSystemMetrics(size), LR_SHARED)); };
    wc.hIcon = icon(SM_CXICON);
    wc.hIconSm = icon(SM_CXSMICON);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    // test copies never take the focus (WS_EX_NOACTIVATE), so they can't interrupt the user
    HWND hwnd = CreateWindowExW(backgroundLaunch() ? WS_EX_NOACTIVATE : 0, wc.lpszClassName, kAppTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                                CW_USEDEFAULT, 1280, 800, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    UINT dpi = GetDpiForWindow(hwnd);
    SetWindowPos(hwnd, nullptr, 0, 0, MulDiv(1280, dpi, 96), MulDiv(800, dpi, 96), SWP_NOMOVE | SWP_NOZORDER);

    App app;
    if (!app.init(hwnd, inst)) {
        MessageBoxW(hwnd, L"Could not initialise Direct2D/DirectWrite.", kAppTitle, MB_ICONERROR);
        return 1;
    }
    SetMenu(hwnd, app.buildMenu());
    g_app = &app;
    app.refreshMenuChecks();
    RECT rc;
    GetClientRect(hwnd, &rc);
    app.resize(rc.right, rc.bottom);
    if (backgroundLaunch()) {
        // a test copy: behind the user's windows, without the focus. (Not ShowWindow: Windows
        // replaces its first call's setting with the launcher's, which shows and activates.)
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        ShowWindow(hwnd, show);
    }
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        HWND lobby = app.lobbyWindow();
        if (app.lobbyVisible() && IsChild(lobby, msg.hwnd) && IsDialogMessageW(lobby, &msg)) continue;  // Tab, Enter and Esc in the lobby
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_app = nullptr;
    return 0;
}
