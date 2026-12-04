#pragma once
#include <string>

// All user-tunable values. Loaded from / saved to settings.ini next to the exe.
struct Settings {
    int   colour      = 0;      // index into the palette list (0 green, 1 amber, 2 cyan, 3 blue)
    int   bands       = 31;     // 31 (1/3 octave) or 16 (2/3 octave)
    int   monitor     = -1;     // -1 = auto (first non-primary monitor), else index
    bool  showVu      = true;   // show the L/R VU meters under the spectrum
    bool  fullscreen  = true;
    int   fps         = 60;     // frame cap while music plays
    float dbFloor     = -60.f;  // band level shown as an empty bar
    float dbCeiling   = -6.f;   // band level shown as a full bar
    float tilt        = 2.0f;   // dB per octave added above 1 kHz (and removed below) so highs show up
    float fallSpeed   = 1.4f;   // bar fall speed, full height per second
    float peakHold    = 1.5f;   // seconds a peak dot stays before falling
    float peakFall    = 0.7f;   // peak dot fall speed, full height per second
    float vuRefDbfs   = -18.f;  // digital level that reads 0 VU

    void load();
    void save() const;
    static std::wstring iniPath();
};
