#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

// Finds what is playing, on a background thread every ~1.5 s:
//  - the media session Windows shows in its volume flyout (Spotify, YouTube in a browser, most players)
//  - the title of a fullscreen app or game in front, other than RetroViz itself
class NowPlaying {
public:
    void start();
    void stop();
    std::wstring text();   // empty when nothing is known

private:
    void run();
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::mutex mu_;
    std::wstring text_;
};
