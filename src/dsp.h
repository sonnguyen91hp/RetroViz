#pragma once
#include <complex>
#include <vector>
#include "settings.h"

// Turns raw stereo samples into what the display shows: band levels with
// peak-hold dots, and two VU meters. All outputs are normalised to 0..1.
class Analyzer {
public:
    static constexpr int kFft = 4096;   // ~85 ms window at 48 kHz

    Analyzer();
    void configure(int bandCount);

    // l/r hold the newest kFft samples. silent = no new audio is arriving.
    void process(const float* l, const float* r, int sampleRate, bool silent, float dt, const Settings& s);

    // True while anything on screen is still moving (bars, peaks or meters above zero).
    bool active() const { return active_; }

    int bandCount() const { return (int)level.size(); }
    const wchar_t* bandLabel(int i) const;

    std::vector<float> level, peak;
    float vu[2] = {0, 0}, vuPeak[2] = {0, 0};

    // VU scale: position (0..1) of a VU dB value, shared with the renderer for labels.
    static float vuPosition(float db);

private:
    void fft();
    std::vector<int> bandIndex_;   // which ISO 1/3-octave centres are in use
    std::vector<float> peakTimer_;
    float vuPeakTimer_[2] = {0, 0};
    float vuLin_[2] = {0, 0};
    std::vector<float> window_;
    std::vector<std::complex<float>> buf_, twiddle_;
    std::vector<int> bitrev_;
    bool active_ = true;
};
