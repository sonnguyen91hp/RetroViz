// RetroViz: a lightweight 80s/90s hi-fi style LED spectrum analyzer and VU meter
// for Windows. Captures system audio with WASAPI loopback and draws with Direct2D.

#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>

#include <algorithm>
#include <string>
#include <vector>

#include "audio.h"
#include "dsp.h"
#include "render.h"
#include "settings.h"

namespace {

constexpr wchar_t kClass[]   = L"RetroVizWindow";
constexpr wchar_t kTitle[]   = L"RetroViz";
constexpr wchar_t kRunKey[]  = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr UINT    WM_TRAY    = WM_APP + 1;
constexpr UINT    kTimerCursor = 1;

enum Cmd : UINT {
    CMD_COLOUR0 = 100,   // +palette index
    CMD_BANDS31 = 200, CMD_BANDS16, CMD_VU, CMD_MONITOR, CMD_FULLSCREEN, CMD_AUTOSTART, CMD_SHOWHIDE, CMD_EXIT,
};

struct App {
    HWND hwnd = nullptr;
    HICON icon = nullptr;
    UINT taskbarCreated = 0;
    Settings cfg;
    Renderer renderer;
    Analyzer analyzer;
    LoopbackCapture capture;
    bool visible = true;
    bool dirty = true;        // something changed that needs a redraw even when silent
    DWORD lastMouseMove = 0;
} app;

// ---------- monitors ----------

std::vector<RECT> monitors() {
    struct Mon { RECT rc; bool primary; };
    std::vector<Mon> list;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(m, &mi);
        reinterpret_cast<std::vector<Mon>*>(p)->push_back({mi.rcMonitor, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&list));
    // Stable order: primary first, then left to right.
    std::stable_sort(list.begin(), list.end(), [](const Mon& a, const Mon& b) {
        if (a.primary != b.primary) return a.primary;
        return a.rc.left != b.rc.left ? a.rc.left < b.rc.left : a.rc.top < b.rc.top;
    });
    std::vector<RECT> out;
    for (auto& m : list) out.push_back(m.rc);
    return out;
}

int resolvedMonitor(int count) {
    if (count <= 0) return 0;
    if (app.cfg.monitor < 0) return count > 1 ? 1 : 0;   // auto: first secondary monitor
    return app.cfg.monitor % count;
}

void placeWindow() {
    auto mons = monitors();
    if (mons.empty()) return;
    const RECT rc = mons[resolvedMonitor((int)mons.size())];
    if (app.cfg.fullscreen) {
        SetWindowLongPtrW(app.hwnd, GWL_STYLE, WS_POPUP | (app.visible ? WS_VISIBLE : 0));
        SetWindowPos(app.hwnd, HWND_TOP, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                     SWP_FRAMECHANGED | SWP_NOACTIVATE);
    } else {
        const int w = std::min(1280L, rc.right - rc.left), h = std::min(720L, rc.bottom - rc.top);
        SetWindowLongPtrW(app.hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | (app.visible ? WS_VISIBLE : 0));
        SetWindowPos(app.hwnd, HWND_TOP, rc.left + (rc.right - rc.left - w) / 2, rc.top + (rc.bottom - rc.top - h) / 2,
                     w, h, SWP_FRAMECHANGED | SWP_NOACTIVATE);
    }
    app.dirty = true;
}

// ---------- start with Windows ----------

bool autostartEnabled() {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    const bool exists = RegQueryValueExW(key, kTitle, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    RegCloseKey(key);
    return exists;
}

void setAutostart(bool on) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring v = L"\"" + std::wstring(path) + L"\"";
        RegSetValueExW(key, kTitle, 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()),
                       (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kTitle);
    }
    RegCloseKey(key);
}

// ---------- icon (drawn in code: four little LED bars) ----------

HICON makeIcon() {
    const int S = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = S;
    bi.bV5Height = -S;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HDC dc = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    if (!color) return LoadIcon(nullptr, IDI_APPLICATION);
    auto* px = static_cast<UINT32*>(bits);
    const int heights[4] = {5, 8, 6, 3};   // in 3-px segments
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            UINT32 c = 0xFF050806;   // dark glass, opaque
            if (x >= 3 && x < 29 && y >= 3 && y < 29) {
                const int bar = (x - 3) / 7, inBar = (x - 3) % 7;
                const int seg = (28 - y) / 3, inSeg = (28 - y) % 3;
                if (bar < 4 && inBar < 5 && inSeg < 2 && seg < heights[bar])
                    c = seg >= 7 ? 0xFFFF3B2F : seg >= 6 ? 0xFFFFD23A : 0xFF3DFF6E;
            }
            if (x < 1 || y < 1 || x > 30 || y > 30) c = 0x00000000;   // transparent corner margin
            px[y * S + x] = c;
        }
    HBITMAP mask = CreateBitmap(S, S, 1, 1, nullptr);
    ICONINFO ii{TRUE, 0, 0, mask, color};
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return icon ? icon : LoadIcon(nullptr, IDI_APPLICATION);
}

// ---------- tray ----------

void trayAdd() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = app.hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = app.icon;
    lstrcpynW(nid.szTip, L"RetroViz - right-click for options", ARRAYSIZE(nid.szTip));
    Shell_NotifyIconW(NIM_ADD, &nid);
}

void trayRemove() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = app.hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

void setVisible(bool v) {
    app.visible = v;
    ShowWindow(app.hwnd, v ? SW_SHOW : SW_HIDE);
    if (v) { SetForegroundWindow(app.hwnd); app.dirty = true; }
}

void showMenu() {
    HMENU colours = CreatePopupMenu();
    for (int i = 0; i < kPaletteCount; ++i)
        AppendMenuW(colours, MF_STRING | (i == app.cfg.colour ? MF_CHECKED : 0), CMD_COLOUR0 + i, kPalettes[i].name);
    HMENU bands = CreatePopupMenu();
    AppendMenuW(bands, MF_STRING | (app.cfg.bands == 31 ? MF_CHECKED : 0), CMD_BANDS31, L"31 bands (1/3 octave)");
    AppendMenuW(bands, MF_STRING | (app.cfg.bands == 16 ? MF_CHECKED : 0), CMD_BANDS16, L"16 bands (2/3 octave)");

    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(colours), L"Colour\tC");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(bands), L"Bands\tB");
    AppendMenuW(m, MF_STRING | (app.cfg.showVu ? MF_CHECKED : 0), CMD_VU, L"VU meters\tV");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CMD_MONITOR, L"Next monitor\tM");
    AppendMenuW(m, MF_STRING | (app.cfg.fullscreen ? MF_CHECKED : 0), CMD_FULLSCREEN, L"Fullscreen\tF");
    AppendMenuW(m, MF_STRING | (autostartEnabled() ? MF_CHECKED : 0), CMD_AUTOSTART, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CMD_SHOWHIDE, app.visible ? L"Hide to tray\tEsc" : L"Show");
    AppendMenuW(m, MF_STRING, CMD_EXIT, L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(app.hwnd);   // so the menu closes when you click elsewhere
    TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, app.hwnd, nullptr);
    PostMessageW(app.hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);   // also destroys the submenus
}

void command(UINT id) {
    Settings& c = app.cfg;
    if (id >= CMD_COLOUR0 && id < CMD_COLOUR0 + (UINT)kPaletteCount) c.colour = (int)(id - CMD_COLOUR0);
    else switch (id) {
        case CMD_BANDS31: c.bands = 31; app.analyzer.configure(31); break;
        case CMD_BANDS16: c.bands = 16; app.analyzer.configure(16); break;
        case CMD_VU: c.showVu = !c.showVu; break;
        case CMD_MONITOR: {
            const int n = (int)monitors().size();
            c.monitor = n ? (resolvedMonitor(n) + 1) % n : 0;
            placeWindow();
            break;
        }
        case CMD_FULLSCREEN: c.fullscreen = !c.fullscreen; placeWindow(); break;
        case CMD_AUTOSTART: setAutostart(!autostartEnabled()); return;
        case CMD_SHOWHIDE: setVisible(!app.visible); return;
        case CMD_EXIT: DestroyWindow(app.hwnd); return;
        default: return;
    }
    c.save();
    app.renderer.invalidateBackground();
    app.dirty = true;
}

LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == app.taskbarCreated && msg != 0) { trayAdd(); return 0; }   // Explorer restarted
    switch (msg) {
        case WM_SIZE:
            app.renderer.resize(LOWORD(lp), HIWORD(lp));
            app.dirty = true;
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            placeWindow();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            app.dirty = true;
            return 0;
        }
        case WM_KEYDOWN:
            switch (wp) {
                case 'C': command(CMD_COLOUR0 + (app.cfg.colour + 1) % kPaletteCount); break;
                case 'B': command(app.cfg.bands == 31 ? CMD_BANDS16 : CMD_BANDS31); break;
                case 'V': command(CMD_VU); break;
                case 'M': command(CMD_MONITOR); break;
                case 'F': case VK_F11: command(CMD_FULLSCREEN); break;
                case VK_ESCAPE: setVisible(false); break;
            }
            return 0;
        case WM_CONTEXTMENU:
            showMenu();
            return 0;
        case WM_COMMAND:
            command(LOWORD(wp));
            return 0;
        case WM_TRAY:
            if (LOWORD(lp) == WM_LBUTTONUP) setVisible(!app.visible);
            else if (LOWORD(lp) == WM_RBUTTONUP) showMenu();
            return 0;
        case WM_MOUSEMOVE:
            app.lastMouseMove = GetTickCount();
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && app.cfg.fullscreen && GetTickCount() - app.lastMouseMove > 2000) {
                SetCursor(nullptr);
                return TRUE;
            }
            break;
        case WM_TIMER:
            if (wp == kTimerCursor && app.cfg.fullscreen && GetTickCount() - app.lastMouseMove > 2000) {
                POINT pt;
                GetCursorPos(&pt);
                if (WindowFromPoint(pt) == h) SetCursor(nullptr);   // hide the pointer over the display
            }
            return 0;
        case WM_CLOSE:
            setVisible(false);   // closing hides to tray; Exit is in the menu
            return 0;
        case WM_DESTROY:
            trayRemove();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

double now() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)freq.QuadPart;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    // One copy only: a second launch just brings the running one back.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"RetroViz.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(kClass, nullptr)) {
            ShowWindow(other, SW_SHOW);
            SetForegroundWindow(other);
        }
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);   // never compete with your work
    timeBeginPeriod(1);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    app.cfg.load();
    app.analyzer.configure(app.cfg.bands);
    app.icon = makeIcon();
    app.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = app.icon;
    wc.hIconSm = app.icon;
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    // Tool window: no taskbar button, it lives in the tray.
    app.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, kTitle, WS_POPUP, 0, 0, 640, 360, nullptr, nullptr, inst, nullptr);
    if (!app.hwnd) return 1;
    placeWindow();
    ShowWindow(app.hwnd, SW_SHOW);
    trayAdd();
    SetTimer(app.hwnd, kTimerCursor, 500, nullptr);

    if (!app.renderer.init(app.hwnd)) {
        MessageBoxW(nullptr, L"Direct2D could not start.", kTitle, MB_ICONERROR);
        return 1;
    }
    app.capture.start();

    std::vector<float> l(Analyzer::kFft), r(Analyzer::kFft);
    uint64_t lastCount = 0;
    double lastAudio = 0, last = now();
    bool running = true;

    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        const double frameStart = now();
        const float dt = (float)std::min(0.1, frameStart - last);
        last = frameStart;

        bool silent = true;
        if (app.visible) {
            uint64_t count = 0;
            const int rate = app.capture.snapshot(l.data(), r.data(), Analyzer::kFft, count);
            if (count != lastCount) { lastCount = count; lastAudio = frameStart; }
            silent = frameStart - lastAudio > 0.2;   // loopback delivers nothing when nothing plays
            const bool wasActive = app.analyzer.active();
            app.analyzer.process(l.data(), r.data(), rate, silent, dt, app.cfg);
            // Once everything has settled to zero, stop drawing until audio returns.
            if (app.analyzer.active() || wasActive || app.dirty) {
                app.renderer.draw(app.analyzer, app.cfg);
                app.dirty = false;
            }
        }

        // Full frame rate while music plays; a few checks per second when idle or hidden.
        const double fps = !app.visible ? 4.0 : !app.analyzer.active() ? 10.0 : app.cfg.fps;
        const double wait = frameStart + 1.0 / fps - now();
        if (wait > 0)
            MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD)(wait * 1000.0), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }

    app.capture.stop();
    timeEndPeriod(1);
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return 0;
}
