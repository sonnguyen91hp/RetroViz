#include "palette.h"
#include <algorithm>
#include <cwchar>
#include <cwctype>

namespace {

std::vector<Palette> g_palettes;

unsigned lerp(unsigned a, unsigned b, float t) {
    auto ch = [&](int s) {
        float x = ((a >> s) & 255) + (((b >> s) & 255) - (float)((a >> s) & 255)) * t;
        return (unsigned)(x + 0.5f) << s;
    };
    return ch(16) | ch(8) | ch(0);
}

std::wstring trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) ++a;
    while (b > a && iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

// "#3DFF6E, 0.70:#FFD23A, 0.86:#FF3B2F" -> stops. Colours without a position are spread evenly.
Palette parseCustom(const Settings& s) {
    Palette p;
    p.name = L"Custom (settings.ini)";
    p.byFrequency = _wcsicmp(trim(s.customDirection).c_str(), L"frequency") == 0;
    p.blend = s.customBlend;

    std::vector<std::wstring> tokens;
    std::wstring cur;
    for (wchar_t c : s.customColours + L",") {
        if (c == L',' || c == L';') { if (!trim(cur).empty()) tokens.push_back(trim(cur)); cur.clear(); }
        else cur += c;
    }
    const int n = (int)tokens.size();
    for (int i = 0; i < n; ++i) {
        std::wstring t = tokens[i];
        float pos = n == 1 ? 0.f : p.blend ? (float)i / (n - 1) : (float)i / n;
        size_t colon = t.find(L':');
        if (colon != std::wstring::npos) {
            pos = std::clamp((float)wcstod(t.substr(0, colon).c_str(), nullptr), 0.f, 1.f);
            t = trim(t.substr(colon + 1));
        }
        if (!t.empty() && t[0] == L'#') t.erase(0, 1);
        if (t.size() != 6) continue;
        wchar_t* end = nullptr;
        unsigned long rgb = wcstoul(t.c_str(), &end, 16);
        if (end != t.c_str() + 6) continue;
        p.stops.push_back({pos, (unsigned)rgb});
    }
    std::stable_sort(p.stops.begin(), p.stops.end(), [](auto& a, auto& b) { return a.pos < b.pos; });
    if (p.stops.empty()) p.stops = {{0.f, 0x3DFF6E}, {.70f, 0xFFD23A}, {.86f, 0xFF3B2F}};
    return p;
}

}  // namespace

unsigned Palette::at(float f) const {
    if (stops.empty()) return 0x3DFF6E;
    if (f <= stops.front().pos) return stops.front().rgb;
    for (size_t i = 1; i < stops.size(); ++i) {
        if (f < stops[i].pos) {
            if (!blend) return stops[i - 1].rgb;
            float span = stops[i].pos - stops[i - 1].pos;
            return lerp(stops[i - 1].rgb, stops[i].rgb, span > 0 ? (f - stops[i - 1].pos) / span : 1.f);
        }
    }
    return stops.back().rgb;
}

std::vector<Palette> allPalettes(const Settings& s) {
    // Stepped palettes mimic real LED bars: a main colour with warning and clip zones at the top.
    std::vector<Palette> v = {
        {L"Classic green",  {{0, 0x3DFF6E}, {.70f, 0xFFD23A}, {.86f, 0xFF3B2F}}, false, false},
        {L"Amber",          {{0, 0xFFAE1A}, {.70f, 0xFFD76A}, {.86f, 0xFF4A24}}, false, false},
        {L"VFD cyan",       {{0, 0x5FF6E8}, {.70f, 0xB9FFF7}, {.86f, 0xFF5A7A}}, false, false},
        {L"Blue",           {{0, 0x4AA8FF}, {.70f, 0xB8DCFF}, {.86f, 0xFF4A6A}}, false, false},
        {L"LCD green (one colour)", {{0, 0x3DFF6E}}, false, false},
        {L"Amber (one colour)",     {{0, 0xFFAE1A}}, false, false},
        {L"Fire",    {{0, 0xFF2A00}, {.55f, 0xFF8C00}, {1, 0xFFF06A}}, false, true},
        {L"Ice",     {{0, 0x1E5BFF}, {.60f, 0x3FD0FF}, {1, 0xE8FBFF}}, false, true},
        {L"Rainbow (by frequency)", {{0, 0xFF3B3B}, {.17f, 0xFF9A2E}, {.33f, 0xFFE53B}, {.5f, 0x3DFF6E},
                                     {.67f, 0x3FD9FF}, {.83f, 0x4A6BFF}, {1, 0xB04AFF}}, true, true},
        {L"Sunset (by frequency)",  {{0, 0xFF3D7F}, {.5f, 0xFF8A3D}, {1, 0xFFD23A}}, true, true},

        // Traditional Japanese colours (nippon-iro): kurenai, momo, sakura, asagi, yamabuki, shu, wakatake.
        {L"Japan: Sakura",          {{0, 0xCB1B45}, {.55f, 0xF596AA}, {1, 0xFEDFE1}}, false, true},
        {L"Japan: Asagi and Shu",   {{0, 0x33A6B8}, {.70f, 0xFFB11B}, {.86f, 0xEB6101}}, false, false},
        {L"Japan: Ukiyo-e (by frequency)", {{0, 0x2B5F9E}, {.25f, 0x33A6B8}, {.45f, 0x5DAC81}, {.65f, 0xFFB11B},
                                             {.85f, 0xEB6101}, {1, 0xCB1B45}}, true, true},

        // Warhammer 40,000: Space Marine 2 - Ultramarine blue, gilded trim, blood red.
        {L"Space Marine 2: Ultramarines", {{0, 0x2F6BD6}, {.70f, 0xD4AF37}, {.86f, 0xC0141E}}, false, false},
        {L"Space Marine 2: Imperial gold", {{0, 0x8C6A1C}, {.5f, 0xD4AF37}, {1, 0xFFF2C2}}, false, true},

        // Warhammer 40,000: Darktide - sickly hive-city green, bone, rust; and a plague gradient.
        {L"Darktide: Hive green",   {{0, 0x7FA650}, {.70f, 0xD8CFA6}, {.86f, 0xC2491D}}, false, false},
        {L"Darktide: Plague (by frequency)", {{0, 0x4E6B1F}, {.35f, 0x9DB83A}, {.7f, 0xD9C84A}, {1, 0xB5651D}},
         true, true},

        // Cyberpunk 2077 - signature yellow, HUD red and netrunner cyan, neon magenta.
        {L"Cyberpunk: Night City yellow", {{0, 0xFCEE0A}, {.70f, 0x00F0FF}, {.86f, 0xFF003C}}, false, false},
        {L"Cyberpunk: Netrunner HUD",     {{0, 0xFF5F56}, {.70f, 0x5EF6FF}, {.86f, 0xFCEE0A}}, false, false},
        {L"Cyberpunk: Neon (by frequency)", {{0, 0x00F0FF}, {.35f, 0x7B2BFF}, {.7f, 0xFF2A6D}, {1, 0xFCEE0A}},
         true, true},
    };
    // Families for the menu: "Japan: Sakura" -> group "Japan", name "Sakura".
    for (size_t i = 0; i < v.size(); ++i) {
        Palette& p = v[i];
        const auto colon = p.name.find(L": ");
        if (colon != std::wstring::npos) {
            p.group = p.name.substr(0, colon);
            p.name = p.name.substr(colon + 2);
        } else {
            p.group = i < 6 ? L"Classic hi-fi" : L"Gradients";
        }
        for (const wchar_t* tag : {L" (by frequency)", L" (one colour)"}) {
            const auto at = p.name.find(tag);
            if (at != std::wstring::npos) p.name.erase(at);
        }
    }
    v.push_back(parseCustom(s));
    v.back().group = L"Custom";
    v.back().name = L"Your colours (settings.ini)";
    return v;
}

void refreshPalettes(const Settings& s) { g_palettes = allPalettes(s); }

int paletteCount() { return (int)g_palettes.size(); }

const Palette& activePalette(const Settings& s) {
    if (g_palettes.empty()) refreshPalettes(s);
    const int n = (int)g_palettes.size();
    return g_palettes[((s.palette % n) + n) % n];
}
