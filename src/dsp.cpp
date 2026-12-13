#include "dsp.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr float kPi = 3.14159265358979f;

// ISO 266 preferred 1/3-octave centre frequencies (nominal) and their labels.
constexpr float kCentre[31] = {20, 25, 31.5f, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
                               800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000,
                               12500, 16000, 20000};
const wchar_t* kLabel[31] = {L"20", L"25", L"31", L"40", L"50", L"63", L"80", L"100", L"125", L"160", L"200",
                             L"250", L"315", L"400", L"500", L"630", L"800", L"1k", L"1.2k", L"1.6k", L"2k",
                             L"2.5k", L"3.1k", L"4k", L"5k", L"6.3k", L"8k", L"10k", L"12k", L"16k", L"20k"};

// Piecewise VU scale, like the printed scale on a real meter: dB value -> position.
constexpr float kVuDb[]  = {-40, -20, -10, -7, -5, -3, -1, 0, 1, 3};
constexpr float kVuPos[] = {0.f, .2f, .4f, .5f, .6f, .7f, .8f, .85f, .9f, 1.f};

float approach(float cur, float target, float dt, float tau) {
    return cur + (target - cur) * (1.f - std::exp(-dt / tau));
}

}  // namespace

float Analyzer::needlePosition(float db) {
    // A real VU meter's scale is linear in voltage: +3 VU at full deflection.
    return std::pow(10.f, db / 20.f) / std::pow(10.f, 3.f / 20.f);
}

float Analyzer::vuPosition(float db) {
    if (db <= kVuDb[0]) return 0.f;
    for (int i = 1; i < 10; ++i) {
        if (db <= kVuDb[i]) {
            float t = (db - kVuDb[i - 1]) / (kVuDb[i] - kVuDb[i - 1]);
            return kVuPos[i - 1] + t * (kVuPos[i] - kVuPos[i - 1]);
        }
    }
    return 1.f;
}

Analyzer::Analyzer() {
    window_.resize(kFft);
    for (int i = 0; i < kFft; ++i) window_[i] = 0.5f - 0.5f * std::cos(2 * kPi * i / (kFft - 1));   // Hann
    buf_.resize(kFft);
    twiddle_.resize(kFft / 2);
    for (int i = 0; i < kFft / 2; ++i) twiddle_[i] = std::polar(1.f, -2 * kPi * i / kFft);
    bitrev_.resize(kFft);
    int bits = 0;
    while ((1 << bits) < kFft) ++bits;
    for (int i = 0; i < kFft; ++i) {
        int r = 0;
        for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
        bitrev_[i] = r;
    }
    configure(31);
}

void Analyzer::configure(int bandCount) {
    bandIndex_.clear();
    const int step = bandCount == 16 ? 2 : 1;   // 16 bands = every other 1/3-octave centre
    for (int i = 0; i < 31; i += step) bandIndex_.push_back(i);
    level.assign(bandIndex_.size(), 0.f);
    peak.assign(bandIndex_.size(), 0.f);
    peakTimer_.assign(bandIndex_.size(), 0.f);
    active_ = true;
}

const wchar_t* Analyzer::bandLabel(int i) const { return kLabel[bandIndex_[i]]; }

void Analyzer::fft() {
    for (int i = 0; i < kFft; ++i)
        if (i < bitrev_[i]) std::swap(buf_[i], buf_[bitrev_[i]]);
    for (int len = 2; len <= kFft; len <<= 1) {
        const int half = len / 2, stride = kFft / len;
        for (int i = 0; i < kFft; i += len) {
            for (int j = 0; j < half; ++j) {
                std::complex<float> t = buf_[i + j + half] * twiddle_[j * stride];
                buf_[i + j + half] = buf_[i + j] - t;
                buf_[i + j] += t;
            }
        }
    }
}

void Analyzer::process(const float* l, const float* r, int rate, bool silent, float dt, const Settings& s) {
    const int nb = (int)bandIndex_.size();
    std::vector<float> target(nb, 0.f), bandDb(nb, -200.f);
    float rms[2] = {0.f, 0.f};

    if (!silent && rate > 0) {
        for (int i = 0; i < kFft; ++i) buf_[i] = {0.5f * (l[i] + r[i]) * window_[i], 0.f};
        fft();

        const float binHz = (float)rate / kFft;
        const int maxBin = kFft / 2 - 1;
        const float halfStep = std::pow(2.f, (bandIndex_.size() == 16 ? 1.f / 3.f : 1.f / 6.f));
        // Hann: coherent gain 0.5, noise bandwidth 1.5 bins. Converts summed power to sine amplitude.
        const float ampScale = 4.f / kFft / std::sqrt(1.5f);

        for (int b = 0; b < nb; ++b) {
            const float fc = kCentre[bandIndex_[b]];
            const float fLo = fc / halfStep, fHi = std::min(fc * halfStep, rate * 0.5f);
            int kLo = std::max(1, (int)std::ceil(fLo / binHz));
            int kHi = std::min(maxBin, (int)std::floor(fHi / binHz));
            float power = 0.f;
            if (kLo <= kHi) {
                for (int k = kLo; k <= kHi; ++k) power += std::norm(buf_[k]);
            } else {
                // Narrow low band with no bin inside it: interpolate at the centre frequency.
                float x = fc / binHz;
                int k0 = std::clamp((int)x, 1, maxBin - 1);
                float t = x - k0;
                power = (1 - t) * std::norm(buf_[k0]) + t * std::norm(buf_[k0 + 1]);
            }
            float db = 20.f * std::log10(std::sqrt(power) * ampScale + 1e-9f);
            bandDb[b] = db + s.tilt * std::log2(fc / 1000.f);
        }

        // Auto level: the loudest band ever reached becomes full height. It relaxes slowly
        // (a few dB per minute) so a quieter album still fills the display after a while.
        const float frameMax = *std::max_element(bandDb.begin(), bandDb.end());
        const float minCeil = s.dbFloor + 24.f;
        if (maxDb_ < minCeil) maxDb_ = minCeil;
        if (frameMax > maxDb_) maxDb_ = frameMax;
        else maxDb_ = std::max(minCeil, maxDb_ - s.autoLevelDecay / 60.f * dt);
        const float ceiling = s.autoLevel ? maxDb_ : s.dbCeiling;
        for (int b = 0; b < nb; ++b)
            target[b] = std::clamp((bandDb[b] - s.dbFloor) / (ceiling - s.dbFloor), 0.f, 1.f);

        const int vuN = 2048;
        for (int i = kFft - vuN; i < kFft; ++i) { rms[0] += l[i] * l[i]; rms[1] += r[i] * r[i]; }
        rms[0] = std::sqrt(rms[0] / vuN);
        rms[1] = std::sqrt(rms[1] / vuN);
    }

    bool moving = false;
    for (int b = 0; b < nb; ++b) {
        // Classic LED analyzer ballistics: near-instant rise, steady fall.
        if (target[b] > level[b]) level[b] += (target[b] - level[b]) * std::min(1.f, dt * 40.f);
        else level[b] = std::max(target[b], level[b] - s.fallSpeed * dt);

        if (level[b] >= peak[b]) { peak[b] = level[b]; peakTimer_[b] = s.peakHold; }
        else if ((peakTimer_[b] -= dt) < 0.f) {
            if (s.peakStyle == 1) {   // fly up and off the top, then start again from the bar
                peak[b] += s.peakRise * dt;
                if (peak[b] > 1.05f) { peak[b] = level[b]; peakTimer_[b] = s.peakHold; }
            } else {
                peak[b] = std::max(level[b], peak[b] - s.peakFall * dt);
            }
        }

        if (level[b] > 0.001f || peak[b] > 0.001f) moving = true;
    }

    for (int c = 0; c < 2; ++c) {
        // VU ballistics: ~300 ms to reach 99% of a step.
        vuLin_[c] = approach(vuLin_[c], rms[c], dt, 0.065f);
        float db = 20.f * std::log10(vuLin_[c] + 1e-9f) - s.vuRefDbfs;
        vu[c] = vuPosition(db);
        if (vu[c] >= vuPeak[c]) { vuPeak[c] = vu[c]; vuPeakTimer_[c] = s.peakHold; }
        else if ((vuPeakTimer_[c] -= dt) < 0.f) {
            if (s.peakStyle == 1) {
                vuPeak[c] += s.peakRise * dt;
                if (vuPeak[c] > 1.05f) { vuPeak[c] = vu[c]; vuPeakTimer_[c] = s.peakHold; }
            } else {
                vuPeak[c] = std::max(vu[c], vuPeak[c] - s.peakFall * dt);
            }
        }
        if (vu[c] > 0.001f || (vuPeak[c] > 0.001f && vuPeak[c] <= 1.f)) moving = true;

        // Analog needle: a damped spring (slight overshoot, ~300 ms to settle) chasing the RMS level.
        const float rmsDb = 20.f * std::log10(rms[c] + 1e-9f) - s.vuRefDbfs;
        const float tgt = std::min(1.12f, needlePosition(rmsDb));
        const float wn = 17.f, zeta = 0.72f;
        for (float t = 0; t < dt; t += 0.004f) {
            const float h = std::min(0.004f, dt - t);
            needleVel_[c] += (wn * wn * (tgt - needle[c]) - 2.f * zeta * wn * needleVel_[c]) * h;
            needle[c] += needleVel_[c] * h;
            if (needle[c] < -0.015f) { needle[c] = -0.015f; needleVel_[c] = 0; }   // end stops
            if (needle[c] > 1.08f) { needle[c] = 1.08f; needleVel_[c] = 0; }
        }
        if (rmsDb > 2.f) lampTimer_[c] = 0.35f;
        lampTimer_[c] -= dt;
        peakLamp[c] = lampTimer_[c] > 0;
        if (std::fabs(needle[c]) > 0.002f || std::fabs(needleVel_[c]) > 0.01f) moving = true;
    }

    // Rhythm trace: bass hits make spikes on an otherwise calm baseline, like a heartbeat.
    time_ += dt;
    float bass = 0, all = 0;
    int nBass = 0;
    for (int b = 0; b < nb; ++b) {
        all += target[b];
        if (kCentre[bandIndex_[b]] <= 125.f) { bass += target[b]; ++nBass; }
    }
    bass = nBass ? bass / nBass : 0;
    all = nb ? all / nb : 0;
    const float onset = std::max(0.f, bass - bassSlow_);
    bassSlow_ = approach(bassSlow_, bass, dt, 0.18f);
    const float v = std::clamp(onset * 3.2f + all * 0.08f, 0.f, 1.f);

    if (onset * 3.2f > 0.35f && time_ - lastBeat_ > 0.28f) {
        const float gapS = time_ - lastBeat_;
        if (gapS < 2.f) {
            intervals_.push_back(gapS);
            if (intervals_.size() > 8) intervals_.erase(intervals_.begin());
        }
        lastBeat_ = time_;
    }
    if (time_ - lastBeat_ > 3.f) intervals_.clear();
    bpm = 0;
    if (intervals_.size() >= 4) {
        std::vector<float> sorted = intervals_;
        std::sort(sorted.begin(), sorted.end());
        float b = 60.f / sorted[sorted.size() / 2];
        while (b > 180.f) b *= 0.5f;
        while (b < 60.f) b *= 2.f;
        bpm = b;
    }

    traceAcc_ += dt * kTrace / 4.f;   // one sweep across the display every 4 seconds
    const int steps = (int)traceAcc_;
    for (int i = 1; i <= steps; ++i) {
        trace[traceHead] = traceLast_ + (v - traceLast_) * i / steps;
        traceHead = (traceHead + 1) % kTrace;
    }
    if (steps > 0) { traceAcc_ -= steps; traceLast_ = v; }
    active_ = moving;
}
