#include "settings.h"
#include <windows.h>
#include <cwchar>
#include <cstdlib>

static const wchar_t* kSec = L"RetroViz";

std::wstring Settings::iniPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, n);
    size_t slash = p.find_last_of(L"\\/");
    if (slash != std::wstring::npos) p.resize(slash + 1);
    return p + L"settings.ini";
}

static int readInt(const std::wstring& ini, const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(kSec, key, def, ini.c_str());
}

static float readFloat(const std::wstring& ini, const wchar_t* key, float def) {
    wchar_t buf[64];
    GetPrivateProfileStringW(kSec, key, L"", buf, 64, ini.c_str());
    if (!buf[0]) return def;
    wchar_t* end = nullptr;
    float v = (float)wcstod(buf, &end);
    return end == buf ? def : v;
}

static void writeVal(const std::wstring& ini, const wchar_t* key, const wchar_t* fmt, double v) {
    wchar_t buf[64];
    swprintf(buf, 64, fmt, v);
    WritePrivateProfileStringW(kSec, key, buf, ini.c_str());
}

void Settings::load() {
    const std::wstring ini = iniPath();
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) { save(); return; }
    colour     = readInt(ini, L"Colour", colour);
    bands      = readInt(ini, L"Bands", bands) == 16 ? 16 : 31;
    monitor    = readInt(ini, L"Monitor", monitor);
    showVu     = readInt(ini, L"ShowVU", showVu) != 0;
    fullscreen = readInt(ini, L"Fullscreen", fullscreen) != 0;
    fps        = readInt(ini, L"FPS", fps);
    dbFloor    = readFloat(ini, L"DbFloor", dbFloor);
    dbCeiling  = readFloat(ini, L"DbCeiling", dbCeiling);
    tilt       = readFloat(ini, L"TiltDbPerOctave", tilt);
    fallSpeed  = readFloat(ini, L"FallSpeed", fallSpeed);
    peakHold   = readFloat(ini, L"PeakHoldSeconds", peakHold);
    peakFall   = readFloat(ini, L"PeakFallSpeed", peakFall);
    vuRefDbfs  = readFloat(ini, L"VuZeroAtDbfs", vuRefDbfs);

    if (fps < 10) fps = 10;
    if (fps > 240) fps = 240;
    if (dbCeiling <= dbFloor + 6.f) dbCeiling = dbFloor + 6.f;
}

void Settings::save() const {
    const std::wstring ini = iniPath();
    writeVal(ini, L"Colour", L"%.0f", colour);
    writeVal(ini, L"Bands", L"%.0f", bands);
    writeVal(ini, L"Monitor", L"%.0f", monitor);
    writeVal(ini, L"ShowVU", L"%.0f", showVu ? 1 : 0);
    writeVal(ini, L"Fullscreen", L"%.0f", fullscreen ? 1 : 0);
    writeVal(ini, L"FPS", L"%.0f", fps);
    writeVal(ini, L"DbFloor", L"%.1f", dbFloor);
    writeVal(ini, L"DbCeiling", L"%.1f", dbCeiling);
    writeVal(ini, L"TiltDbPerOctave", L"%.1f", tilt);
    writeVal(ini, L"FallSpeed", L"%.2f", fallSpeed);
    writeVal(ini, L"PeakHoldSeconds", L"%.2f", peakHold);
    writeVal(ini, L"PeakFallSpeed", L"%.2f", peakFall);
    writeVal(ini, L"VuZeroAtDbfs", L"%.1f", vuRefDbfs);
}
