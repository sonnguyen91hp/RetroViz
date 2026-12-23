#include "settings.h"
#include <windows.h>
#include <cwchar>
#include <cstdlib>
#include <algorithm>

static const wchar_t* kSec = L"RetroViz";

std::wstring Settings::iniPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, n);
    size_t slash = p.find_last_of(L"\\/");
    if (slash != std::wstring::npos) p.resize(slash + 1);
    return p + L"settings.ini";
}

static std::wstring readStr(const std::wstring& ini, const wchar_t* key, const std::wstring& def) {
    wchar_t buf[1024];
    DWORD n = GetPrivateProfileStringW(kSec, key, L"\x1F", buf, 1024, ini.c_str());
    if (n == 1 && buf[0] == L'\x1F') return def;   // key missing
    return std::wstring(buf, n);
}

static int readInt(const std::wstring& ini, const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(kSec, key, def, ini.c_str());
}

static float readFloat(const std::wstring& ini, const wchar_t* key, float def) {
    std::wstring s = readStr(ini, key, L"");
    if (s.empty()) return def;
    wchar_t* end = nullptr;
    float v = (float)wcstod(s.c_str(), &end);
    return end == s.c_str() ? def : v;
}

static void writeStr(const std::wstring& ini, const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(kSec, key, v.c_str(), ini.c_str());
}

static void writeNum(const std::wstring& ini, const wchar_t* key, const wchar_t* fmt, double v) {
    wchar_t buf[64];
    swprintf(buf, 64, fmt, v);
    writeStr(ini, key, buf);
}

void Settings::load() {
    const std::wstring ini = iniPath();
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) { save(); return; }
    palette     = readInt(ini, L"Palette", readInt(ini, L"Colour", palette));   // "Colour" was the v0.1 name
    bands       = readInt(ini, L"Bands", bands) == 16 ? 16 : 31;
    monitorId   = readStr(ini, L"MonitorId", monitorId);
    monitorName = readStr(ini, L"MonitorName", monitorName);
    showVu      = readInt(ini, L"ShowVU", showVu) != 0;
    showPeaks   = readInt(ini, L"ShowPeaks", showPeaks) != 0;
    peakStyle   = readInt(ini, L"PeakStyle", peakStyle) == 1 ? 1 : 0;
    analogVu    = readInt(ini, L"AnalogVU", analogVu) != 0;
    compact     = readInt(ini, L"CompactSpectrum", compact) != 0;
    trace       = readInt(ini, L"RhythmTrace", trace) != 0;
    autoLevel   = readInt(ini, L"AutoLevel", autoLevel) != 0;
    view        = std::clamp(readInt(ini, L"View", view), 0, 2);
    marquee     = std::clamp(readInt(ini, L"NowPlaying", marquee), 0, 2);
    roadMoves   = readInt(ini, L"RoadBMoves", roadMoves) != 0;
    roadCar     = std::clamp(readInt(ini, L"RoadBCar", roadCar), 0, 3);
    roadVuReverse = readInt(ini, L"RoadVuReverse", roadVuReverse) != 0;
    roadPosts = readInt(ini, L"RoadBLampposts", roadPosts) != 0;
    turnSensitivity = std::clamp(readInt(ini, L"RoadBTurns", turnSensitivity), 0, 3);
    meterBallistics = readInt(ini, L"MeterBallistics", meterBallistics) == 1 ? 1 : 0;
    marqueeSpeed = readFloat(ini, L"NowPlayingSpeed", marqueeSpeed);
    peakRise    = readFloat(ini, L"PeakRiseSpeed", peakRise);
    autoLevelDecay = readFloat(ini, L"AutoLevelDecayDbPerMin", autoLevelDecay);
    fullscreen  = readInt(ini, L"Fullscreen", fullscreen) != 0;
    fps         = readInt(ini, L"FPS", fps);
    dbFloor     = readFloat(ini, L"DbFloor", dbFloor);
    dbCeiling   = readFloat(ini, L"DbCeiling", dbCeiling);
    tilt        = readFloat(ini, L"TiltDbPerOctave", tilt);
    fallSpeed   = readFloat(ini, L"FallSpeed", fallSpeed);
    peakHold    = readFloat(ini, L"PeakHoldSeconds", peakHold);
    peakFall    = readFloat(ini, L"PeakFallSpeed", peakFall);
    vuRefDbfs   = readFloat(ini, L"VuZeroAtDbfs", vuRefDbfs);
    customColours   = readStr(ini, L"CustomColours", customColours);
    customDirection = readStr(ini, L"CustomDirection", customDirection);
    customBlend     = readInt(ini, L"CustomBlend", customBlend) != 0;

    if (fps < 10) fps = 10;
    if (fps > 240) fps = 240;
    if (dbCeiling <= dbFloor + 6.f) dbCeiling = dbFloor + 6.f;
    save();   // writes any keys added in newer versions, so they are visible in the file
}

void Settings::save() const {
    const std::wstring ini = iniPath();
    WritePrivateProfileStringW(kSec, L"Colour", nullptr, ini.c_str());   // replaced by Palette
    writeNum(ini, L"Palette", L"%.0f", palette);
    writeNum(ini, L"Bands", L"%.0f", bands);
    writeStr(ini, L"MonitorId", monitorId);
    writeStr(ini, L"MonitorName", monitorName);
    writeNum(ini, L"ShowVU", L"%.0f", showVu ? 1 : 0);
    writeNum(ini, L"ShowPeaks", L"%.0f", showPeaks ? 1 : 0);
    writeNum(ini, L"PeakStyle", L"%.0f", peakStyle);
    writeNum(ini, L"AnalogVU", L"%.0f", analogVu ? 1 : 0);
    writeNum(ini, L"CompactSpectrum", L"%.0f", compact ? 1 : 0);
    writeNum(ini, L"RhythmTrace", L"%.0f", trace ? 1 : 0);
    writeNum(ini, L"AutoLevel", L"%.0f", autoLevel ? 1 : 0);
    writeNum(ini, L"View", L"%.0f", view);
    writeNum(ini, L"NowPlaying", L"%.0f", marquee);
    writeNum(ini, L"RoadBMoves", L"%.0f", roadMoves ? 1 : 0);
    writeNum(ini, L"RoadBCar", L"%.0f", roadCar);
    writeNum(ini, L"RoadVuReverse", L"%.0f", roadVuReverse ? 1 : 0);
    writeNum(ini, L"RoadBLampposts", L"%.0f", roadPosts ? 1 : 0);
    writeNum(ini, L"RoadBTurns", L"%.0f", (double)turnSensitivity);
    writeNum(ini, L"MeterBallistics", L"%.0f", meterBallistics);
    writeNum(ini, L"NowPlayingSpeed", L"%.1f", marqueeSpeed);
    writeNum(ini, L"PeakRiseSpeed", L"%.2f", peakRise);
    writeNum(ini, L"AutoLevelDecayDbPerMin", L"%.1f", autoLevelDecay);
    writeNum(ini, L"Fullscreen", L"%.0f", fullscreen ? 1 : 0);
    writeNum(ini, L"FPS", L"%.0f", fps);
    writeNum(ini, L"DbFloor", L"%.1f", dbFloor);
    writeNum(ini, L"DbCeiling", L"%.1f", dbCeiling);
    writeNum(ini, L"TiltDbPerOctave", L"%.1f", tilt);
    writeNum(ini, L"FallSpeed", L"%.2f", fallSpeed);
    writeNum(ini, L"PeakHoldSeconds", L"%.2f", peakHold);
    writeNum(ini, L"PeakFallSpeed", L"%.2f", peakFall);
    writeNum(ini, L"VuZeroAtDbfs", L"%.1f", vuRefDbfs);
    writeStr(ini, L"CustomColours", customColours);
    writeStr(ini, L"CustomDirection", customDirection);
    writeNum(ini, L"CustomBlend", L"%.0f", customBlend ? 1 : 0);
}
