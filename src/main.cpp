// RetroViz: a lightweight 80s/90s hi-fi style LED spectrum analyzer and VU meter
// for Windows. Captures system audio with WASAPI loopback and draws with Direct2D.

#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <vector>

#include "audio.h"
#include "dsp.h"
#include "nowplaying.h"
#include "palette.h"
#include "render.h"
#include "settings.h"

namespace {

constexpr wchar_t kClass[]   = L"RetroVizWindow";
constexpr wchar_t kTitle[]   = L"RetroViz";
constexpr wchar_t kRunKey[]  = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr UINT    WM_TRAY    = WM_APP + 1;
constexpr UINT    kTimerCursor = 1;

enum Cmd : UINT {
    CMD_PALETTE0 = 100,   // +palette index
    CMD_BANDS31 = 200, CMD_BANDS16, CMD_VU, CMD_PEAKS, CMD_PEAKFALL, CMD_PEAKFLY, CMD_ANALOG,
    CMD_COMPACT, CMD_TRACE, CMD_AUTOLEVEL, CMD_FULLSCREEN, CMD_AUTOSTART, CMD_RELOAD, CMD_SHOWHIDE, CMD_EXIT,
    CMD_VIEW0 = 250,      // +view (normal, road A, road B)
    CMD_MARQUEE0 = 260,   // +now-playing position (off, top, bottom)
    CMD_BALLISTICS0 = 270,   // +analog needle ballistics (peak, VU)
    CMD_MONITOR0 = 300,   // +monitor index
};

struct App {
    HWND hwnd = nullptr;
    HICON icon = nullptr;
    UINT taskbarCreated = 0;
    Settings cfg;
    Renderer renderer;
    Analyzer analyzer;
    LoopbackCapture capture;
    NowPlaying nowPlaying;
    bool visible = true;
    bool dirty = true;        // something changed that needs a redraw even when silent
    DWORD lastMouseMove = 0;
} app;

// ---------- monitors ----------

struct Monitor {
    RECT rc{};
    bool primary = false;
    std::wstring gdi;    // \\.\DISPLAY2 - can change when cables move
    std::wstring id;     // device path of the physical monitor - stable, saved in settings.ini
    std::wstring name;   // friendly name, e.g. "DELL U2723QE"
};

std::vector<Monitor> monitors() {
    std::vector<Monitor> list;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(m, &mi);
        Monitor mon;
        mon.rc = mi.rcMonitor;
        mon.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        mon.gdi = mi.szDevice;
        reinterpret_cast<std::vector<Monitor>*>(p)->push_back(mon);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&list));

    // Friendly names and stable ids come from the display configuration API.
    UINT32 np = 0, nm = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) == ERROR_SUCCESS) {
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(np);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(nm);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths.data(), &nm, modes.data(), nullptr) == ERROR_SUCCESS) {
            for (UINT32 i = 0; i < np; ++i) {
                DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
                src.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                src.header.size = sizeof(src);
                src.header.adapterId = paths[i].sourceInfo.adapterId;
                src.header.id = paths[i].sourceInfo.id;
                if (DisplayConfigGetDeviceInfo(&src.header) != ERROR_SUCCESS) continue;
                DISPLAYCONFIG_TARGET_DEVICE_NAME tgt{};
                tgt.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
                tgt.header.size = sizeof(tgt);
                tgt.header.adapterId = paths[i].targetInfo.adapterId;
                tgt.header.id = paths[i].targetInfo.id;
                if (DisplayConfigGetDeviceInfo(&tgt.header) != ERROR_SUCCESS) continue;
                for (auto& m : list) {
                    if (m.gdi != src.viewGdiDeviceName || !m.id.empty()) continue;
                    m.name = tgt.monitorFriendlyDeviceName;
                    m.id = tgt.monitorDevicePath;
                }
            }
        }
    }
    for (auto& m : list) {
        if (m.id.empty()) m.id = m.gdi;
        if (m.name.empty()) m.name = L"Display";
    }
    // Stable order: primary first, then left to right.
    std::stable_sort(list.begin(), list.end(), [](const Monitor& a, const Monitor& b) {
        if (a.primary != b.primary) return a.primary;
        return a.rc.left != b.rc.left ? a.rc.left < b.rc.left : a.rc.top < b.rc.top;
    });
    return list;
}

// The saved monitor if it is connected; otherwise the first secondary monitor.
// A missing monitor does not overwrite the saved choice, so it comes back when reconnected.
int resolvedMonitor(const std::vector<Monitor>& mons) {
    if (mons.empty()) return 0;
    if (!app.cfg.monitorId.empty()) {
        for (size_t i = 0; i < mons.size(); ++i)
            if (_wcsicmp(mons[i].id.c_str(), app.cfg.monitorId.c_str()) == 0) return (int)i;
        int byName = -1, matches = 0;
        for (size_t i = 0; i < mons.size(); ++i)
            if (!app.cfg.monitorName.empty() && mons[i].name == app.cfg.monitorName) { byName = (int)i; ++matches; }
        if (matches == 1) return byName;   // same monitor on a different port
    }
    return mons.size() > 1 ? 1 : 0;
}

std::wstring monitorLabel(const Monitor& m, int index) {
    wchar_t buf[256];
    swprintf(buf, 256, L"%d.  %ls   %ld\u00D7%ld%ls\t%d", index + 1, m.name.c_str(), m.rc.right - m.rc.left,
             m.rc.bottom - m.rc.top, m.primary ? L"  (main display)" : L"", index + 1);
    return buf;
}

void placeWindow() {
    auto mons = monitors();
    if (mons.empty()) return;
    const RECT rc = mons[resolvedMonitor(mons)].rc;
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
    const auto pals = allPalettes(app.cfg);
    for (int i = 0; i < (int)pals.size(); ++i) {
        if (i == (int)pals.size() - 1) AppendMenuW(colours, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(colours, MF_STRING | (i == app.cfg.palette ? MF_CHECKED : 0), CMD_PALETTE0 + i, pals[i].name.c_str());
    }
    HMENU screens = CreatePopupMenu();
    const auto mons = monitors();
    const int current = resolvedMonitor(mons);
    for (int i = 0; i < (int)mons.size(); ++i)
        AppendMenuW(screens, MF_STRING | (i == current ? MF_CHECKED : 0), CMD_MONITOR0 + i, monitorLabel(mons[i], i).c_str());
    HMENU bands = CreatePopupMenu();
    AppendMenuW(bands, MF_STRING | (app.cfg.bands == 31 ? MF_CHECKED : 0), CMD_BANDS31, L"31 bands (1/3 octave)");
    AppendMenuW(bands, MF_STRING | (app.cfg.bands == 16 ? MF_CHECKED : 0), CMD_BANDS16, L"16 bands (2/3 octave)");

    HMENU views = CreatePopupMenu();
    const wchar_t* viewNames[] = {L"Normal spectrum", L"Road A: bands across each lane", L"Road B: bass near, treble far"};
    for (int i = 0; i < 3; ++i)
        AppendMenuW(views, MF_STRING | (app.cfg.view == i ? MF_CHECKED : 0), CMD_VIEW0 + i, viewNames[i]);
    HMENU marquee = CreatePopupMenu();
    const wchar_t* mqNames[] = {L"Off", L"Above the spectrum", L"At the bottom"};
    for (int i = 0; i < 3; ++i)
        AppendMenuW(marquee, MF_STRING | (app.cfg.marquee == i ? MF_CHECKED : 0), CMD_MARQUEE0 + i, mqNames[i]);
    HMENU needles = CreatePopupMenu();
    AppendMenuW(needles, MF_STRING | (app.cfg.meterBallistics == 0 ? MF_CHECKED : 0), CMD_BALLISTICS0,
                L"Peak power (fast up, slow fall)\tK");
    AppendMenuW(needles, MF_STRING | (app.cfg.meterBallistics == 1 ? MF_CHECKED : 0), CMD_BALLISTICS0 + 1,
                L"Classic VU (smooth)\tK");

    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(screens), L"Show on monitor");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(views), L"View\tR");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(colours), L"Colour palette\tC");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(bands), L"Bands\tB");
    HMENU peaks = CreatePopupMenu();
    AppendMenuW(peaks, MF_STRING | (app.cfg.showPeaks ? MF_CHECKED : 0), CMD_PEAKS, L"Show peak dots\tP");
    AppendMenuW(peaks, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(peaks, MF_STRING | (app.cfg.peakStyle == 0 ? MF_CHECKED : 0), CMD_PEAKFALL, L"Hold, then fall\tU");
    AppendMenuW(peaks, MF_STRING | (app.cfg.peakStyle == 1 ? MF_CHECKED : 0), CMD_PEAKFLY, L"Hold, then fly up\tU");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(peaks), L"Peak dots");
    AppendMenuW(m, MF_STRING | (app.cfg.autoLevel ? MF_CHECKED : 0), CMD_AUTOLEVEL, L"Auto level (bars reach the top)\tL");
    AppendMenuW(m, MF_STRING | (app.cfg.compact ? MF_CHECKED : 0), CMD_COMPACT, L"Compact spectrum (70% height)\tH");
    AppendMenuW(m, MF_STRING | (app.cfg.trace ? MF_CHECKED : 0) | (app.cfg.compact || app.cfg.view ? 0 : MF_GRAYED), CMD_TRACE,
                L"Rhythm trace above spectrum\tT");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(marquee), L"Now playing display\tN");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (app.cfg.showVu ? MF_CHECKED : 0), CMD_VU, L"VU meters\tV");
    AppendMenuW(m, MF_STRING | (app.cfg.analogVu ? MF_CHECKED : 0) | (app.cfg.showVu ? 0 : MF_GRAYED), CMD_ANALOG,
                L"Analog needle meters\tA");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(needles), L"Needle movement");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (app.cfg.fullscreen ? MF_CHECKED : 0), CMD_FULLSCREEN, L"Fullscreen\tF");
    AppendMenuW(m, MF_STRING | (autostartEnabled() ? MF_CHECKED : 0), CMD_AUTOSTART, L"Start with Windows");
    AppendMenuW(m, MF_STRING, CMD_RELOAD, L"Reload settings.ini\tCtrl+R");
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
    if (id >= CMD_PALETTE0 && id < CMD_PALETTE0 + (UINT)paletteCount()) c.palette = (int)(id - CMD_PALETTE0);
    else if (id >= CMD_VIEW0 && id < CMD_VIEW0 + 3) c.view = (int)(id - CMD_VIEW0);
    else if (id >= CMD_MARQUEE0 && id < CMD_MARQUEE0 + 3) c.marquee = (int)(id - CMD_MARQUEE0);
    else if (id >= CMD_BALLISTICS0 && id < CMD_BALLISTICS0 + 2) c.meterBallistics = (int)(id - CMD_BALLISTICS0);
    else if (id >= CMD_MONITOR0 && id < CMD_MONITOR0 + 50) {
        const auto mons = monitors();
        const size_t i = id - CMD_MONITOR0;
        if (i >= mons.size()) return;
        c.monitorId = mons[i].id;
        c.monitorName = mons[i].name;
        placeWindow();
    } else switch (id) {
        case CMD_BANDS31: c.bands = 31; app.analyzer.configure(31); break;
        case CMD_BANDS16: c.bands = 16; app.analyzer.configure(16); break;
        case CMD_VU: c.showVu = !c.showVu; break;
        case CMD_PEAKS: c.showPeaks = !c.showPeaks; break;
        case CMD_PEAKFALL: c.peakStyle = 0; c.showPeaks = true; break;
        case CMD_PEAKFLY: c.peakStyle = 1; c.showPeaks = true; break;
        case CMD_ANALOG: c.analogVu = !c.analogVu; c.showVu = true; break;
        case CMD_COMPACT: c.compact = !c.compact; break;
        case CMD_TRACE:
            if (c.view != 0) c.trace = !c.trace;   // road view: the trace sits above the road
            else if (!c.compact) { c.compact = true; c.trace = true; }   // the trace lives in the compact layout's top band
            else c.trace = !c.trace;
            break;
        case CMD_AUTOLEVEL: c.autoLevel = !c.autoLevel; break;
        case CMD_RELOAD:
            c.load();
            refreshPalettes(c);
            app.analyzer.configure(c.bands);
            placeWindow();
            break;
        case CMD_FULLSCREEN: c.fullscreen = !c.fullscreen; placeWindow(); break;
        case CMD_AUTOSTART: setAutostart(!autostartEnabled()); return;
        case CMD_SHOWHIDE: setVisible(!app.visible); return;
        case CMD_EXIT: DestroyWindow(app.hwnd); return;
        default: return;
    }
    c.save();
    refreshPalettes(c);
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
                case 'C': command(CMD_PALETTE0 + (app.cfg.palette + 1) % paletteCount()); break;
                case 'P': command(CMD_PEAKS); break;
                case 'U': command(app.cfg.peakStyle == 0 ? CMD_PEAKFLY : CMD_PEAKFALL); break;
                case 'A': command(CMD_ANALOG); break;
                case 'H': command(CMD_COMPACT); break;
                case 'T': command(CMD_TRACE); break;
                case 'L': command(CMD_AUTOLEVEL); break;
                case 'R':
                    if (GetKeyState(VK_CONTROL) < 0) command(CMD_RELOAD);
                    else command(CMD_VIEW0 + (UINT)((app.cfg.view + 1) % 3));
                    break;
                case 'N': command(CMD_MARQUEE0 + (UINT)((app.cfg.marquee + 1) % 3)); break;
                case 'K': command(CMD_BALLISTICS0 + (UINT)(1 - app.cfg.meterBallistics)); break;
                case 'B': command(app.cfg.bands == 31 ? CMD_BANDS16 : CMD_BANDS31); break;
                case 'V': command(CMD_VU); break;
                case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9':
                    command(CMD_MONITOR0 + (UINT)(wp - '1'));
                    break;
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

// --demo: a built-in test signal (noise bed plus a 120 BPM kick) instead of system audio,
// to preview looks and settings without playing music.
void demoSignal(float* l, float* r, int n, double t) {
    static unsigned seed = 1;
    static float b0 = 0, b1 = 0, b2 = 0;
    const float swell = 0.10f + 0.06f * (float)std::sin(t * 0.7);
    for (int i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const float w = ((seed >> 9) / 8388608.f - 1.f) * 0.3f;
        b0 = 0.99765f * b0 + w * 0.0990460f;
        b1 = 0.96300f * b1 + w * 0.2965164f;
        b2 = 0.57000f * b2 + w * 1.0526913f;
        const double ts = t - (n - i) / 48000.0, ph = std::fmod(ts, 0.5);
        const float kick = ph < 0.12 ? 0.7f * (float)(std::exp(-ph * 30) * std::sin(2 * 3.14159265 * 55 * ph)) : 0.f;
        l[i] = (b0 + b1 + b2) * swell + kick;
        r[i] = l[i] * 0.92f;
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    const bool demo = cmdLine && wcsstr(cmdLine, L"--demo");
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
    refreshPalettes(app.cfg);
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
    if (!demo) app.capture.start();
    app.nowPlaying.start();

    std::vector<float> l(Analyzer::kFft), r(Analyzer::kFft);
    uint64_t lastCount = 0;
    double lastAudio = 0, last = now(), lastTitle = -10;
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
            int rate = app.capture.snapshot(l.data(), r.data(), Analyzer::kFft, count);
            if (demo) { demoSignal(l.data(), r.data(), Analyzer::kFft, frameStart); rate = 48000; ++count; }
            if (count != lastCount) { lastCount = count; lastAudio = frameStart; }
            silent = frameStart - lastAudio > 0.2;   // loopback delivers nothing when nothing plays
            const bool wasActive = app.analyzer.active();
            app.analyzer.process(l.data(), r.data(), rate, silent, dt, app.cfg);
            if (frameStart - lastTitle > 0.5) {
                lastTitle = frameStart;
                app.renderer.setMarqueeText(app.cfg.marquee ? app.nowPlaying.text() : std::wstring());
                app.dirty = true;   // cheap: a redraw at most twice a second
            }
            // Once everything has settled to zero, stop drawing until audio returns
            // (the now-playing text keeps scrolling at a lower rate).
            if (app.analyzer.active() || wasActive || app.dirty || app.renderer.marqueeScrolling()) {
                app.renderer.draw(app.analyzer, app.cfg);
                app.dirty = false;
            }
        }

        // Full frame rate while music plays; a few checks per second when idle or hidden.
        const double fps = !app.visible ? 4.0 : app.analyzer.active() ? app.cfg.fps : app.renderer.marqueeScrolling() ? 30.0 : 10.0;
        const double wait = frameStart + 1.0 / fps - now();
        if (wait > 0)
            MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD)(wait * 1000.0), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }

    app.capture.stop();
    app.nowPlaying.stop();
    timeEndPeriod(1);
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return 0;
}
