#pragma once
#include <string>

// All user-tunable values. Loaded from / saved to settings.ini next to the exe.
struct Settings {
    int   palette     = 0;      // index into the palette list (see render.cpp); the last entry is "Custom"
    int   bands       = 31;     // 31 (1/3 octave) or 16 (2/3 octave)
    std::wstring monitorId;     // stable id of the chosen monitor; empty = first secondary monitor
    std::wstring monitorName;   // shown in settings.ini so you can tell which one it is
    bool  showVu      = true;   // show the L/R VU meters under the spectrum
    bool  showPeaks   = true;   // show the peak-hold dots
    bool  fullscreen  = true;
    int   fps         = 60;     // frame cap while music plays
    float dbFloor     = -60.f;  // band level shown as an empty bar
    float dbCeiling   = -6.f;   // band level shown as a full bar
    float tilt        = 2.0f;   // dB per octave added above 1 kHz (and removed below) so highs show up
    float fallSpeed   = 1.4f;   // bar fall speed, full height per second
    float peakHold    = 1.5f;   // seconds a peak dot stays before falling
    float peakFall    = 0.7f;   // peak dot fall speed, full height per second
    float vuRefDbfs   = -18.f;  // digital level that reads 0 VU

    // Custom palette: colours from bottom to top (or low to high frequency), optionally with positions.
    std::wstring customColours   = L"#3DFF6E, 0.70:#FFD23A, 0.86:#FF3B2F";
    std::wstring customDirection = L"height";   // "height" or "frequency"
    bool         customBlend     = false;       // false = hard steps like real LEDs, true = smooth gradient

    void load();
    void save() const;
    static std::wstring iniPath();
};
