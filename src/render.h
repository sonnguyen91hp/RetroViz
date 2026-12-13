#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include "com.h"
#include "dsp.h"
#include "palette.h"
#include <vector>

// Draws the LED display with Direct2D. The unlit "ghost" grid and labels are
// pre-rendered into a bitmap, so each frame only draws the lit segments.
class Renderer {
public:
    bool init(HWND hwnd);
    void resize(UINT w, UINT h);
    void invalidateBackground() { bgValid_ = false; }
    void draw(const Analyzer& a, const Settings& s);

private:
    struct Meter { float x, y, w, h, cx, cy, R, clipBot; };
    struct Layout {
        float W, H, pad, fs, lab;
        float specTop, specBot, bw, gap, rowH;
        int rows;
        float vuX, vuW, vuY, vuRowH, segW;
        int segs;
        bool showTrace;
        float trX0, trX1, trY0, trY1;   // rhythm trace box
        Meter meter[2];
    };

    bool createTarget();
    void buildBackground(const Analyzer& a, const Settings& s);
    Layout layout(const Analyzer& a, const Settings& s) const;
    void text(ID2D1RenderTarget* rt, const wchar_t* str, float x, float y, float w, DWRITE_TEXT_ALIGNMENT align);
    void textF(ID2D1RenderTarget* rt, IDWriteTextFormat* f, const wchar_t* str, float x, float y, float w, float h,
               DWRITE_TEXT_ALIGNMENT align);
    void lit(float x, float y, float w, float h, UINT32 rgb);
    void meterFace(ID2D1RenderTarget* t, const Meter& m, int ch);
    void drawTrace(const Analyzer& a, const Layout& L);
    void drawNeedles(const Analyzer& a, const Layout& L);
    unsigned bgKey(const Analyzer& a, const Settings& s) const;

    HWND hwnd_ = nullptr;
    Com<ID2D1Factory> factory_;
    Com<IDWriteFactory> dwrite_;
    Com<ID2D1HwndRenderTarget> rt_;
    Com<ID2D1SolidColorBrush> brush_;
    Com<IDWriteTextFormat> font_, meterFont_, vuFont_, bpmFont_;
    Com<ID2D1Bitmap> bg_;
    bool bgValid_ = false;
    unsigned bgKey_ = ~0u;
    UINT32 traceColour_ = 0x3DFF6E;
    std::vector<UINT32> rowColour_, bandColour_, vuColour_;   // per-segment colours from the palette
    bool byFrequency_ = false;
    float fontSize_ = 0;
};
