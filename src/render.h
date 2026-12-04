#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include "com.h"
#include "dsp.h"

struct Palette {
    const wchar_t* name;
    UINT32 on, hot, red;   // 0xRRGGBB: normal segments, upper segments, top/over-zero segments
};

extern const Palette kPalettes[];
extern const int kPaletteCount;

// Draws the LED display with Direct2D. The unlit "ghost" grid and labels are
// pre-rendered into a bitmap, so each frame only draws the lit segments.
class Renderer {
public:
    bool init(HWND hwnd);
    void resize(UINT w, UINT h);
    void invalidateBackground() { bgValid_ = false; }
    void draw(const Analyzer& a, const Settings& s);

private:
    struct Layout {
        float W, H, pad, fs;
        float specTop, specBot, bw, gap, rowH;
        int rows;
        float vuX, vuW, vuY, vuRowH, segW;
        int segs;
    };

    bool createTarget();
    void buildBackground(const Analyzer& a, const Settings& s);
    Layout layout(const Analyzer& a, const Settings& s) const;
    void text(ID2D1RenderTarget* rt, const wchar_t* str, float x, float y, float w, DWRITE_TEXT_ALIGNMENT align);
    void lit(float x, float y, float w, float h, UINT32 rgb);

    HWND hwnd_ = nullptr;
    Com<ID2D1Factory> factory_;
    Com<IDWriteFactory> dwrite_;
    Com<ID2D1HwndRenderTarget> rt_;
    Com<ID2D1SolidColorBrush> brush_;
    Com<IDWriteTextFormat> font_;
    Com<ID2D1Bitmap> bg_;
    bool bgValid_ = false;
    int bgColour_ = -1, bgBands_ = -1;
    bool bgVu_ = false;
    float fontSize_ = 0;
};
