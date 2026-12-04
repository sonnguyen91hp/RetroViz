#pragma once
#include <string>
#include <vector>
#include "settings.h"

// A bar colour scheme: colour stops along the bar height (bottom to top) or
// across the bands (low to high frequency), either stepped like real LEDs or blended.
struct Palette {
    struct Stop { float pos; unsigned rgb; };   // rgb = 0xRRGGBB
    std::wstring name;
    std::vector<Stop> stops;
    bool byFrequency = false;
    bool blend = false;

    unsigned at(float f) const;   // colour at 0..1
};

// Built-in palettes followed by "Custom" (parsed from settings.ini).
std::vector<Palette> allPalettes(const Settings& s);
const Palette& activePalette(const Settings& s);   // cached; call refreshPalettes() after settings change
void refreshPalettes(const Settings& s);
int paletteCount();
