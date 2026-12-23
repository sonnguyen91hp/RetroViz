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
    int   peakStyle   = 0;      // 0 = dots fall after the hold, 1 = dots fly upward and vanish
    bool  analogVu    = false;  // analog needle meters instead of LED bars
    bool  compact     = false;  // spectrum at 70% height
    bool  trace       = true;   // rhythm trace in the space a compact spectrum frees up
    bool  autoLevel   = true;   // full bar height follows the loudest level reached
    int   view        = 0;      // 0 normal spectrum, 1 road (lanes across), 2 road (bass near, treble far)
    int   marquee     = 2;      // now-playing display: 0 off, 1 above the spectrum, 2 at the bottom
    bool  roadMoves   = true;   // road B: band strips travel toward you and cycle round
    int   roadCar     = 1;      // road B car ahead of you: 0 off, 1 Camaro, 2 Challenger, 3 Mustang style
    bool  roadPosts   = true;   // road B lampposts beside the road
    int   turnSensitivity = 2; // road B turns on music changes: 0 off, 1 low, 2 normal, 3 high
    bool  roadVuReverse = false; // road VU wedges fill from the wide top down instead of from the tip up
    int   meterBallistics = 0;  // analog needles: 0 peak power (fast), 1 classic VU (~300 ms)
    float marqueeSpeed = 30.f;  // now-playing scroll speed, dot columns per second
    bool  fullscreen  = true;
    int   fps         = 60;     // frame cap while music plays
    float dbFloor     = -60.f;  // band level shown as an empty bar
    float dbCeiling   = -6.f;   // band level shown as a full bar
    float tilt        = 2.0f;   // dB per octave added above 1 kHz (and removed below) so highs show up
    float fallSpeed   = 1.4f;   // bar fall speed, full height per second
    float peakHold    = 1.5f;   // seconds a peak dot stays before falling
    float peakFall    = 0.7f;   // peak dot fall speed, full height per second
    float peakRise    = 0.9f;   // peak dot fly-up speed, full height per second
    float autoLevelDecay = 3.f; // dB per minute the auto level relaxes, so it adapts to quieter music
    float vuRefDbfs   = -18.f;  // digital level that reads 0 VU

    // Custom palette: colours from bottom to top (or low to high frequency), optionally with positions.
    std::wstring customColours   = L"#3DFF6E, 0.70:#FFD23A, 0.86:#FF3B2F";
    std::wstring customDirection = L"height";   // "height" or "frequency"
    bool         customBlend     = false;       // false = hard steps like real LEDs, true = smooth gradient

    void load();
    void save() const;
    static std::wstring iniPath();
};
