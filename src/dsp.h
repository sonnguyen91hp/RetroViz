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

    std::vector<float> level, peak;               // mono (normal mode)
    std::vector<float> chLevel[2], chPeak[2];     // left and right channel (road mode)
    float dashPhase = 0;                          // road centre-line animation, 0..1 per dash
    float beatPulse = 0;                          // 1 on a beat or a loud peak, fading to 0 (road glow, car)
    float roadScroll = 0;                         // road B travel, 0..1 = one road length
    float postPhase = 0;                          // road B lampposts, 0..1 = one post spacing (4 dashes)
    int   sectionChanges = 0;                     // counts big changes in the music (road B turns)
    float vu[2] = {0, 0}, vuPeak[2] = {0, 0};

    // Analog meter: needle position 0..1 on the -60..+6 dB face, with mechanical overshoot.
    float needle[2] = {0, 0};
    bool  peakLamp[2] = {false, false};
    static float meterPosition(float db);

    // Rhythm trace: a sweeping heartbeat-style line driven by bass hits.
    static constexpr int kTrace = 600;
    std::vector<float> trace = std::vector<float>(kTrace, 0.f);
    int   traceHead = 0;   // next sample to write; the sweep is drawn left to right
    float bpm = 0;         // 0 = no steady beat found
    float tempoConfidence() const { return confidence_; }

    float autoCeilingDb() const { return maxDb_; }

    // VU scale: position (0..1) of a VU dB value, shared with the renderer for labels.
    static float vuPosition(float db);

private:
    void fft();
    std::vector<int> bandIndex_;   // which ISO 1/3-octave centres are in use
    std::vector<float> peakTimer_, chTimer_[2];
    float meterDb_[2] = {-70.f, -70.f};
    float vuPeakTimer_[2] = {0, 0};
    float vuLin_[2] = {0, 0};
    std::vector<float> window_;
    std::vector<std::complex<float>> buf_, twiddle_;
    std::vector<int> bitrev_;
    bool active_ = true;
    float maxDb_ = -1000.f;
    float needleVel_[2] = {0, 0}, lampTimer_[2] = {0, 0};
    void estimateTempo();
    void detectSection(const std::vector<float>& bandDb, bool silent, float dt, const Settings& s);
    // Section changes: a fingerprint (band levels) 20 times a second; once a second the last 2 s
    // are compared with the 3 s before.
    static constexpr int kFeatRate = 20, kFeatLen = 100;
    std::vector<std::vector<float>> feat_;
    std::vector<float> novHist_;
    int   featHead_ = 0, featCount_ = 0;
    float featAcc_ = 0, novTimer_ = 0, sinceSection_ = 100.f;
    static constexpr float kOnsetRate = 100.f;   // onset envelope sample rate (Hz)
    static constexpr int   kOnsetLen = 800;      // 8 seconds of history
    std::vector<float> onsetEnv_ = std::vector<float>(kOnsetLen, 0.f);
    std::vector<float> prevDb_, tempoHist_;
    int   onsetHead_ = 0, lowConfidence_ = 0;
    float onsetAcc_ = 0, tempoTimer_ = 0, lastSound_ = -10, soundStart_ = 0, confidence_ = 0;
    float fluxPeak_ = 0, fluxMean_ = 0, resPos_ = 0, resVel_ = 0, resPeak_ = 0, resDc_ = 0;
    float sinceBeat_ = 1;
    float traceAcc_ = 0, traceLast_ = 0, time_ = 0;
};
