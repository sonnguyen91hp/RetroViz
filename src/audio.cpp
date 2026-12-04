#include "audio.h"
#include "com.h"

#include <windows.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audioclient.h>

#include <cstring>

namespace {

std::wstring defaultDeviceId(IMMDeviceEnumerator* en) {
    Com<IMMDevice> dev;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, dev.put()))) return L"";
    LPWSTR id = nullptr;
    if (FAILED(dev->GetId(&id)) || !id) return L"";
    std::wstring s(id);
    CoTaskMemFree(id);
    return s;
}

}  // namespace

void LoopbackCapture::start() {
    if (thread_.joinable()) return;
    quit_ = false;
    thread_ = std::thread([this] { run(); });
}

void LoopbackCapture::stop() {
    quit_ = true;
    if (thread_.joinable()) thread_.join();
}

bool LoopbackCapture::sleepOrQuit(int ms) {
    for (int t = 0; t < ms && !quit_; t += 50) Sleep(50);
    return quit_;
}

void LoopbackCapture::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (!quit_) {
        // A session ends when the default device changes or disappears; start a new one.
        // If there is no output device at all, retry every couple of seconds.
        if (!session() && sleepOrQuit(2000)) break;
    }
    CoUninitialize();
}

bool LoopbackCapture::session() {
    Com<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), en.putVoid())))
        return false;

    Com<IMMDevice> dev;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, dev.put()))) return false;
    const std::wstring id = defaultDeviceId(en.get());

    Com<IAudioClient> client;
    if (FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.putVoid())))
        return false;

    WAVEFORMATEX* wf = nullptr;
    if (FAILED(client->GetMixFormat(&wf)) || !wf) return false;

    WORD tag = wf->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22) {
        // SubFormat GUIDs for PCM/float carry the plain format tag in Data1.
        tag = (WORD)reinterpret_cast<WAVEFORMATEXTENSIBLE*>(wf)->SubFormat.Data1;
    }
    channels_       = wf->nChannels;
    bytesPerSample_ = wf->wBitsPerSample / 8;
    blockAlign_     = wf->nBlockAlign;
    isFloat_        = (tag == WAVE_FORMAT_IEEE_FLOAT);
    const bool supported = channels_ >= 1 &&
        (isFloat_ ? bytesPerSample_ == 4
                  : (tag == WAVE_FORMAT_PCM && (bytesPerSample_ == 2 || bytesPerSample_ == 3 || bytesPerSample_ == 4)));
    {
        std::lock_guard<std::mutex> lk(mutex_);
        rate_ = (int)wf->nSamplesPerSec;
    }

    HRESULT hr = supported
        ? client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                             2000000 /* 200 ms in 100-ns units */, 0, wf, nullptr)
        : E_FAIL;
    CoTaskMemFree(wf);
    if (FAILED(hr)) return false;

    Com<IAudioCaptureClient> capture;
    if (FAILED(client->GetService(__uuidof(IAudioCaptureClient), capture.putVoid()))) return false;
    if (FAILED(client->Start())) return false;

    DWORD lastDeviceCheck = GetTickCount();
    bool ok = true;
    while (!quit_ && ok) {
        Sleep(10);

        UINT32 packet = 0;
        hr = capture->GetNextPacketSize(&packet);
        while (SUCCEEDED(hr) && packet > 0) {
            BYTE*  data   = nullptr;
            UINT32 frames = 0;
            DWORD  flags  = 0;
            hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) break;
            push(data, frames, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0);
            capture->ReleaseBuffer(frames);
            hr = capture->GetNextPacketSize(&packet);
        }
        if (FAILED(hr)) ok = false;   // e.g. AUDCLNT_E_DEVICE_INVALIDATED

        if (GetTickCount() - lastDeviceCheck > 1000) {
            lastDeviceCheck = GetTickCount();
            if (defaultDeviceId(en.get()) != id) ok = false;   // user switched output
        }
    }
    client->Stop();
    return true;
}

void LoopbackCapture::push(const unsigned char* data, unsigned frames, bool silent) {
    std::lock_guard<std::mutex> lk(mutex_);
    for (unsigned f = 0; f < frames; ++f) {
        float s[2] = {0.f, 0.f};
        if (!silent && data) {
            const unsigned char* frame = data + (size_t)f * blockAlign_;
            for (int c = 0; c < 2; ++c) {
                const unsigned char* p = frame + (size_t)(c < channels_ ? c : 0) * bytesPerSample_;
                if (isFloat_) {
                    float v; std::memcpy(&v, p, 4); s[c] = v;
                } else if (bytesPerSample_ == 2) {
                    int16_t v; std::memcpy(&v, p, 2); s[c] = v / 32768.f;
                } else if (bytesPerSample_ == 3) {
                    int32_t v = (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24);
                    s[c] = v / 2147483648.f;
                } else {
                    int32_t v; std::memcpy(&v, p, 4); s[c] = v / 2147483648.f;
                }
            }
        }
        ringL_[pos_] = s[0];
        ringR_[pos_] = s[1];
        pos_ = (pos_ + 1) & (kRing - 1);
    }
    written_ += frames;
}

int LoopbackCapture::snapshot(float* l, float* r, int n, uint64_t& writeCount) {
    std::lock_guard<std::mutex> lk(mutex_);
    if (n > kRing) n = kRing;
    size_t start = (pos_ + kRing - (size_t)n) & (kRing - 1);
    for (int i = 0; i < n; ++i) {
        size_t k = (start + i) & (kRing - 1);
        l[i] = ringL_[k];
        r[i] = ringR_[k];
    }
    writeCount = written_;
    return rate_;
}
