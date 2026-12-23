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

float Analyzer::meterPosition(float db) {
    // Peak-power meter face: -60..0 dB over the first 80%, 0..+6 dB spread over the last 20%.
    return db <= 0.f ? 0.8f * (db + 60.f) / 60.f : 0.8f + 0.2f * db / 6.f;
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

// Tempo from the autocorrelation of the last 8 s of onset strength. Peaks at the beat period
// (and its multiples) show up whatever instrument carries the beat. A comb over 1x/2x/4x the
// period and a mild preference for 80-160 BPM resolve half/double-time; the shown value is the
// median of the last few estimates, so it is steady but follows tempo changes within seconds.
void Analyzer::estimateTempo() {
    const int N = kOnsetLen;
    std::vector<float> x(N);
    float mean = 0.f;
    for (int i = 0; i < N; ++i) { x[i] = onsetEnv_[(onsetHead_ + i) % N]; mean += x[i]; }
    mean /= N;
    for (float& v : x) v -= mean;
    auto acf = [&](int lag) {
        float sum = 0.f;
        for (int i = lag; i < N; ++i) sum += x[i] * x[i - lag];
        return sum / (N - lag);
    };
    const float a0 = acf(0);
    if (a0 <= 1e-6f) { confidence_ = 0; tempoHist_.clear(); bpm = 0; return; }

    const int minLag = (int)(kOnsetRate * 60.f / 190.f), maxLag = (int)(kOnsetRate * 60.f / 55.f);
    std::vector<float> r(4 * maxLag + 2, 0.f);
    for (int l = 1; l < (int)r.size() && l < N / 2; ++l) r[l] = acf(l) / a0;

    int best = 0;
    float bestScore = -1e9f;
    for (int l = minLag; l <= maxLag; ++l) {
        float score = r[l] + 0.5f * r[2 * l] + 0.25f * r[std::min(4 * l, (int)r.size() - 1)];
        const float bpmHere = 60.f * kOnsetRate / l;
        const float oct = std::log2(bpmHere / 115.f);
        score *= std::exp(-0.5f * oct * oct / (0.75f * 0.75f));
        if (score > bestScore) { bestScore = score; best = l; }
    }
    // Parabolic interpolation for a fractional lag, so the BPM isn't stuck to 100 Hz steps.
    float lag = (float)best;
    if (best > 1 && best + 1 < (int)r.size()) {
        const float y0 = r[best - 1], y1 = r[best], y2 = r[best + 1], den = y0 - 2 * y1 + y2;
        if (std::fabs(den) > 1e-9f) lag += std::clamp(0.5f * (y0 - y2) / den, -0.5f, 0.5f);
    }
    confidence_ = r[best];
    if (confidence_ < 0.3f) {   // no regular pulse (ambient, speech, noise)
        if (++lowConfidence_ >= 6) { bpm = 0; tempoHist_.clear(); }
        return;
    }
    lowConfidence_ = 0;
    tempoHist_.push_back(60.f * kOnsetRate / lag);
    if (tempoHist_.size() > 7) tempoHist_.erase(tempoHist_.begin());
    std::vector<float> sorted = tempoHist_;
    std::sort(sorted.begin(), sorted.end());
    if (sorted.size() >= 3) bpm = sorted[sorted.size() / 2];
}

void Analyzer::configure(int bandCount) {
    prevDb_.clear();
    bandIndex_.clear();
    const int step = bandCount == 16 ? 2 : 1;   // 16 bands = every other 1/3-octave centre
    for (int i = 0; i < 31; i += step) bandIndex_.push_back(i);
    level.assign(bandIndex_.size(), 0.f);
    peak.assign(bandIndex_.size(), 0.f);
    peakTimer_.assign(bandIndex_.size(), 0.f);
    for (int c = 0; c < 2; ++c) {
        chLevel[c].assign(bandIndex_.size(), 0.f);
        chPeak[c].assign(bandIndex_.size(), 0.f);
        chTimer_[c].assign(bandIndex_.size(), 0.f);
    }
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

    std::vector<float> chDb[2] = {std::vector<float>(nb, -200.f), std::vector<float>(nb, -200.f)};
    std::vector<float> chTarget[2] = {std::vector<float>(nb, 0.f), std::vector<float>(nb, 0.f)};
    float peakAbs[2] = {0.f, 0.f};

    if (!silent && rate > 0) {
        const float binHz = (float)rate / kFft;
        const int maxBin = kFft / 2 - 1;
        const float halfStep = std::pow(2.f, (bandIndex_.size() == 16 ? 1.f / 3.f : 1.f / 6.f));
        // Hann: coherent gain 0.5, noise bandwidth 1.5 bins. Converts summed power to sine amplitude.
        const float ampScale = 4.f / kFft / std::sqrt(1.5f);
        std::vector<float> power[2] = {std::vector<float>(nb), std::vector<float>(nb)};

        for (int c = 0; c < 2; ++c) {
            const float* x = c ? r : l;
            for (int i = 0; i < kFft; ++i) buf_[i] = {x[i] * window_[i], 0.f};
            fft();
            for (int b = 0; b < nb; ++b) {
                const float fc = kCentre[bandIndex_[b]];
                const float fLo = fc / halfStep, fHi = std::min(fc * halfStep, rate * 0.5f);
                int kLo = std::max(1, (int)std::ceil(fLo / binHz));
                int kHi = std::min(maxBin, (int)std::floor(fHi / binHz));
                float pw = 0.f;
                if (kLo <= kHi) {
                    for (int k = kLo; k <= kHi; ++k) pw += std::norm(buf_[k]);
                } else {
                    // Narrow low band with no bin inside it: interpolate at the centre frequency.
                    float xx = fc / binHz;
                    int k0 = std::clamp((int)xx, 1, maxBin - 1);
                    float t = xx - k0;
                    pw = (1 - t) * std::norm(buf_[k0]) + t * std::norm(buf_[k0 + 1]);
                }
                power[c][b] = pw;
            }
        }
        auto toDb = [&](float pw, int b) {
            const float fc = kCentre[bandIndex_[b]];
            return 20.f * std::log10(std::sqrt(pw) * ampScale + 1e-9f) + s.tilt * std::log2(fc / 1000.f);
        };
        for (int b = 0; b < nb; ++b) {
            bandDb[b] = toDb(0.5f * (power[0][b] + power[1][b]), b);   // mono = average power
            chDb[0][b] = toDb(power[0][b], b);
            chDb[1][b] = toDb(power[1][b], b);
        }

        // Auto level: the loudest band ever reached becomes full height. It relaxes slowly
        // (a few dB per minute) so a quieter album still fills the display after a while.
        const float frameMax = std::max(*std::max_element(chDb[0].begin(), chDb[0].end()),
                                        *std::max_element(chDb[1].begin(), chDb[1].end()));
        const float minCeil = s.dbFloor + 24.f;
        if (maxDb_ < minCeil) maxDb_ = minCeil;
        if (frameMax > maxDb_) maxDb_ = frameMax;
        else maxDb_ = std::max(minCeil, maxDb_ - s.autoLevelDecay / 60.f * dt);
        const float ceiling = s.autoLevel ? maxDb_ : s.dbCeiling;
        auto norm = [&](float db) { return std::clamp((db - s.dbFloor) / (ceiling - s.dbFloor), 0.f, 1.f); };
        for (int b = 0; b < nb; ++b) {
            target[b] = norm(bandDb[b]);
            chTarget[0][b] = norm(chDb[0][b]);
            chTarget[1][b] = norm(chDb[1][b]);
        }

        const int vuN = 2048;
        for (int i = kFft - vuN; i < kFft; ++i) { rms[0] += l[i] * l[i]; rms[1] += r[i] * r[i]; }
        rms[0] = std::sqrt(rms[0] / vuN);
        rms[1] = std::sqrt(rms[1] / vuN);
        for (int i = kFft - 1024; i < kFft; ++i) {
            peakAbs[0] = std::max(peakAbs[0], std::fabs(l[i]));
            peakAbs[1] = std::max(peakAbs[1], std::fabs(r[i]));
        }
    }

    bool moving = false;
    auto bars = [&](std::vector<float>& lv, std::vector<float>& pk, std::vector<float>& tm,
                    const std::vector<float>& tg) {
        for (int b = 0; b < nb; ++b) {
            // Classic LED analyzer ballistics: near-instant rise, steady fall.
            if (tg[b] > lv[b]) lv[b] += (tg[b] - lv[b]) * std::min(1.f, dt * 40.f);
            else lv[b] = std::max(tg[b], lv[b] - s.fallSpeed * dt);

            if (lv[b] >= pk[b]) { pk[b] = lv[b]; tm[b] = s.peakHold; }
            else if ((tm[b] -= dt) < 0.f) {
                if (s.peakStyle == 1) {   // fly up and off the top, then start again from the bar
                    pk[b] += s.peakRise * dt;
                    if (pk[b] > 1.05f) { pk[b] = lv[b]; tm[b] = s.peakHold; }
                } else {
                    pk[b] = std::max(lv[b], pk[b] - s.peakFall * dt);
                }
            }
            if (lv[b] > 0.001f || (pk[b] > 0.001f && pk[b] <= 1.f)) moving = true;
        }
    };
    bars(level, peak, peakTimer_, target);
    bars(chLevel[0], chPeak[0], chTimer_[0], chTarget[0]);
    bars(chLevel[1], chPeak[1], chTimer_[1], chTarget[1]);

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

        // Analog meter, -60..+6 dB face. Peak style: reads sample peaks (0 dBFS = +3),
        // jumps up in ~10 ms and falls back ~20 dB/s. VU style: RMS, ~300 ms, 0 VU at VuZeroAtDbfs.
        const bool peakStyle = s.meterBallistics == 0;
        const float inDb = peakStyle ? 20.f * std::log10(peakAbs[c] + 1e-9f) + 3.f
                                     : 20.f * std::log10(rms[c] + 1e-9f) - s.vuRefDbfs;
        if (peakStyle) {
            if (inDb > meterDb_[c]) meterDb_[c] = approach(meterDb_[c], inDb, dt, 0.01f);
            else meterDb_[c] = std::max(inDb, meterDb_[c] - 20.f * dt);
        } else {
            meterDb_[c] = inDb;
        }
        meterDb_[c] = std::max(meterDb_[c], -70.f);
        const float tgt = meterPosition(meterDb_[c]);
        // The needle itself is a damped spring, so it overshoots a little like a real movement.
        const float wn = peakStyle ? 34.f : 17.f, zeta = peakStyle ? 0.6f : 0.72f;
        for (float t = 0; t < dt; t += 0.003f) {
            const float h = std::min(0.003f, dt - t);
            needleVel_[c] += (wn * wn * (tgt - needle[c]) - 2.f * zeta * wn * needleVel_[c]) * h;
            needle[c] += needleVel_[c] * h;
            if (needle[c] < -0.02f) { needle[c] = -0.02f; needleVel_[c] = 0; }   // end stops
            if (needle[c] > 1.04f) { needle[c] = 1.04f; needleVel_[c] = 0; }
        }
        if (inDb > 3.f) lampTimer_[c] = 0.35f;
        lampTimer_[c] -= dt;
        peakLamp[c] = lampTimer_[c] > 0;
        if (needle[c] > 0.002f || std::fabs(needleVel_[c]) > 0.01f) moving = true;
    }

    // Road paint: one dash passes per beat (100 BPM pace when no beat is found).
    if (!silent) {
        // One centre-line dash per beat; the road moves at the same speed (7 dashes per road length).
        const float beats = dt * (bpm > 0 ? bpm : 100.f) / 60.f;
        dashPhase = std::fmod(dashPhase + beats, 1.f);
        roadScroll = std::fmod(roadScroll + beats / 7.f, 1.f);
        postPhase = std::fmod(postPhase + beats / 4.f, 1.f);
    }
    detectSection(bandDb, silent, dt, s);

    // ---- Rhythm: onset strength from the whole spectrum (spectral flux) ----
    // Each band's rise in dB since the last frame, summed over all bands, so hi-hats, snares,
    // guitars and vocals count as much as kick drums.
    time_ += dt;
    float flux = 0.f;
    if (!silent && (int)prevDb_.size() == nb) {
        for (int b = 0; b < nb; ++b) {
            const float lo = s.dbFloor;
            const float d = std::max(bandDb[b], lo) - std::max(prevDb_[b], lo);
            if (d > 0) flux += d;
        }
        flux /= nb;
    }
    prevDb_ = bandDb;

    // Resample the onset strength to a steady 100 Hz envelope for tempo analysis.
    onsetAcc_ += dt * kOnsetRate;
    while (onsetAcc_ >= 1.f) {
        onsetEnv_[onsetHead_] = flux;
        onsetHead_ = (onsetHead_ + 1) % kOnsetLen;
        onsetAcc_ -= 1.f;
    }
    if (!silent) {
        if (time_ - lastSound_ > 1.f) soundStart_ = time_;   // music (re)started
        lastSound_ = time_;
    }
    if ((tempoTimer_ -= dt) <= 0.f) {
        tempoTimer_ = 0.5f;
        if (time_ - soundStart_ > 3.f) estimateTempo();   // wait for a few beats of history
    }
    if (time_ - lastSound_ > 3.f) { bpm = 0; tempoHist_.clear(); }

    // ---- Rhythm trace: each hit rings a damped resonator, so the line swings up then down ----
    // Adaptive gain: the strongest recent hit fills most of the box, quiet songs included.
    fluxPeak_ = std::max(fluxPeak_ * std::exp(-dt / 6.f), flux);
    fluxMean_ = approach(fluxMean_, flux, dt, 0.4f);
    const float drive = fluxPeak_ > 1e-4f ? std::max(0.f, flux - fluxMean_) / fluxPeak_ : 0.f;

    // Beat pulse for the road glow and the car: a strong hit, or either VU above -3.
    beatPulse *= std::exp(-dt * 5.f);
    sinceBeat_ += dt;
    if (!silent && drive > 0.45f && sinceBeat_ > 0.18f) { beatPulse = std::max(beatPulse, std::min(1.f, 0.5f + drive)); sinceBeat_ = 0; }
    const float loud = std::max(vu[0], vu[1]) - vuPosition(-3.f);
    if (!silent && loud > 0) beatPulse = std::max(beatPulse, std::min(0.8f, 0.35f + loud * 3.f));   // beats still punch above it
    const float w0 = 2.f * kPi * 6.f, zeta = 0.22f;
    for (float t = 0; t < dt; t += 0.002f) {
        const float h = std::min(0.002f, dt - t);
        resVel_ += (w0 * w0 * (drive * 0.06f - resPos_) - 2.f * zeta * w0 * resVel_) * h;
        resPos_ += resVel_ * h;
    }
    resDc_ = approach(resDc_, resPos_, dt, 0.8f);   // keep the baseline centred
    const float ac = resPos_ - resDc_;
    resPeak_ = std::max(resPeak_ * std::exp(-dt / 5.f), std::fabs(ac));
    const float v = resPeak_ > 1e-6f ? std::clamp(ac / resPeak_ * 0.95f, -1.f, 1.f) : 0.f;

    traceAcc_ += dt * kTrace / 4.f;   // one sweep across the display every 4 seconds
    const int steps = (int)traceAcc_;
    for (int i = 1; i <= steps; ++i) {
        trace[traceHead] = traceLast_ + (v - traceLast_) * i / steps;
        traceHead = (traceHead + 1) % kTrace;
    }
    if (steps > 0) { traceAcc_ -= steps; traceLast_ = v; }
    active_ = moving;
}

// ---- Section changes (road B turns) ----
// A fingerprint of the sound (each band's level, in bels) is kept 20 times a second. Once a second
// the average of the last 2 s is compared with the 3 s before. A distance well above what is
// normal for this song (median + k * spread over the last 30 s) counts as a new section: a chorus,
// a breakdown, a drop, a change of style. At least 10 s between changes, so the road never zig-zags.
void Analyzer::detectSection(const std::vector<float>& bandDb, bool silent, float dt, const Settings& s) {
    const int nb = (int)bandDb.size();
    sinceSection_ += dt;
    if (silent || s.turnSensitivity <= 0) {
        featCount_ = 0;   // start fresh when the music comes back
        novHist_.clear();
        return;
    }
    if ((int)feat_.size() != kFeatLen || (int)feat_[0].size() != nb) {
        feat_.assign(kFeatLen, std::vector<float>(nb, 0.f));
        featCount_ = 0;
        novHist_.clear();
    }
    featAcc_ += dt * kFeatRate;
    while (featAcc_ >= 1.f) {
        featAcc_ -= 1.f;
        auto& f = feat_[featHead_];
        for (int b = 0; b < nb; ++b) f[b] = std::max(bandDb[b], s.dbFloor - 20.f) / 10.f;
        featHead_ = (featHead_ + 1) % kFeatLen;
        featCount_ = std::min(featCount_ + 1, kFeatLen);
    }
    if ((novTimer_ -= dt) > 0.f) return;
    novTimer_ = 1.f;
    const int cur = 2 * kFeatRate, prev = 3 * kFeatRate;
    if (featCount_ < cur + prev) return;
    float dist = 0.f;
    for (int b = 0; b < nb; ++b) {
        float a = 0.f, p = 0.f;
        for (int i = 0; i < cur; ++i) a += feat_[(featHead_ - 1 - i + 2 * kFeatLen) % kFeatLen][b];
        for (int i = cur; i < cur + prev; ++i) p += feat_[(featHead_ - 1 - i + 2 * kFeatLen) % kFeatLen][b];
        const float d = a / cur - p / prev;
        dist += d * d;
    }
    dist = std::sqrt(dist);
    if (novHist_.size() >= 10) {   // ~15 s of music before judging what is normal for this song
        std::vector<float> h = novHist_;
        std::nth_element(h.begin(), h.begin() + h.size() / 2, h.end());
        const float med = h[h.size() / 2];
        for (auto& v : h) v = std::fabs(v - med);
        std::nth_element(h.begin(), h.begin() + h.size() / 2, h.end());
        const float spread = 1.4826f * h[h.size() / 2];
        const float k = s.turnSensitivity == 1 ? 3.5f : s.turnSensitivity == 3 ? 2.0f : 2.5f;
        if (dist > med + k * spread + 0.3f && sinceSection_ >= 10.f) {
            ++sectionChanges;
            sinceSection_ = 0.f;
        }
    }
    novHist_.push_back(dist);
    if (novHist_.size() > 30) novHist_.erase(novHist_.begin());
}
