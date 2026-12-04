#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Captures whatever the default Windows output device is playing (WASAPI loopback)
// on a background thread, and keeps the most recent samples in a ring buffer.
// Follows the default device when you switch between speakers and headphones.
class LoopbackCapture {
public:
    ~LoopbackCapture() { stop(); }
    void start();
    void stop();

    // Copies the newest n frames (oldest first) of each channel into l and r.
    // Returns the sample rate; writeCount tells the caller whether new audio arrived.
    int snapshot(float* l, float* r, int n, uint64_t& writeCount);

private:
    void run();
    bool session();   // one capture session on the current default device
    void push(const unsigned char* data, unsigned frames, bool silent);
    bool sleepOrQuit(int ms);

    static constexpr int kRing = 16384;   // per channel, power of two

    std::thread       thread_;
    std::atomic<bool> quit_{false};

    std::mutex         mutex_;
    std::vector<float> ringL_ = std::vector<float>(kRing, 0.f);
    std::vector<float> ringR_ = std::vector<float>(kRing, 0.f);
    size_t             pos_     = 0;
    uint64_t           written_ = 0;
    int                rate_    = 48000;

    // format of the current session
    int  channels_ = 2, bytesPerSample_ = 4, blockAlign_ = 8;
    bool isFloat_  = true;
};
