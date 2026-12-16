#include "nowplaying.h"
#include <windows.h>
#include <chrono>

#ifdef _MSC_VER
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#define RETROVIZ_SMTC 1
#endif

namespace {

std::wstring trim(std::wstring s) {
    const auto a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return L"";
    const auto b = s.find_last_not_of(L" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Title of the foreground window when it covers its whole monitor (a game or fullscreen video).
std::wstring fullscreenTitle() {
    HWND w = GetForegroundWindow();
    if (!w || !IsWindowVisible(w)) return L"";
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId()) return L"";
    wchar_t cls[64] = {};
    GetClassNameW(w, cls, 64);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd")) return L"";
    RECT r;
    if (!GetWindowRect(w, &r)) return L"";
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return L"";
    if (r.left > mi.rcMonitor.left || r.top > mi.rcMonitor.top || r.right < mi.rcMonitor.right ||
        r.bottom < mi.rcMonitor.bottom)
        return L"";
    wchar_t title[256] = {};
    GetWindowTextW(w, title, 256);
    return trim(title);
}

#ifdef RETROVIZ_SMTC
using namespace winrt::Windows::Media::Control;

// "Artist - Title", and whether it is playing right now.
std::wstring mediaTitle(GlobalSystemMediaTransportControlsSessionManager const& mgr, bool& playing) {
    playing = false;
    try {
        auto session = mgr.GetCurrentSession();
        if (!session) return L"";
        auto props = session.TryGetMediaPropertiesAsync().get();
        std::wstring title = trim(props.Title().c_str()), artist = trim(props.Artist().c_str());
        auto info = session.GetPlaybackInfo();
        playing = info && info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        if (title.empty()) return L"";
        return artist.empty() ? title : artist + L" - " + title;
    } catch (...) {
        return L"";
    }
}
#endif

}  // namespace

void NowPlaying::start() {
    if (thread_.joinable()) return;
    stop_ = false;
    thread_ = std::thread([this] { run(); });
}

void NowPlaying::stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

std::wstring NowPlaying::text() {
    std::lock_guard<std::mutex> lock(mu_);
    return text_;
}

void NowPlaying::run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#ifdef RETROVIZ_SMTC
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    GlobalSystemMediaTransportControlsSessionManager mgr{nullptr};
    try {
        mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    } catch (...) {
    }
#endif
    while (!stop_) {
        std::wstring media;
        bool playing = false;
#ifdef RETROVIZ_SMTC
        if (mgr) media = mediaTitle(mgr, playing);
#endif
        const std::wstring app = fullscreenTitle();
        std::wstring t;
        if (!media.empty() && playing) t = app.empty() ? media : media + L"     •     " + app;
        else if (!app.empty()) t = app;
        else t = media;   // paused or stopped: still show the last track
        {
            std::lock_guard<std::mutex> lock(mu_);
            text_ = t;
        }
        for (int i = 0; i < 15 && !stop_; ++i) Sleep(100);
    }
#ifdef RETROVIZ_SMTC
    mgr = nullptr;
    winrt::uninit_apartment();
#endif
}
