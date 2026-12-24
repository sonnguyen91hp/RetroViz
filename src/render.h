#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <string>
#include <random>
#include <vector>
#include "com.h"
#include "dsp.h"
#include "palette.h"

// Draws the display with Direct2D. Everything that does not move (unlit segments, labels,
// meter faces, the dot-matrix grid) is pre-rendered into a bitmap, so each frame only draws
// what is lit. Road-mode segments are pre-tessellated meshes for the same reason.
class Renderer {
public:
    bool init(HWND hwnd);
    void resize(UINT w, UINT h);
    void invalidateBackground() { bgValid_ = false; }
    void draw(const Analyzer& a, const Settings& s);

    // Text for the scrolling dot-matrix display; empty shows a blank panel.
    void setMarqueeText(const std::wstring& text);
    bool marqueeScrolling() const { return mqScroll_; }

    // Short message across the top for a couple of seconds (palette or view name after a key press).
    void showToast(const std::wstring& text, float seconds = 2.2f) { toast_ = text; toastLeft_ = seconds; }
    bool toastActive() const { return toastLeft_ > 0; }

    // Road B: bend the road to a random side for a few seconds (a change in the music or a new track).
    void startTurn();
    bool turning() const { return curveStart_ >= 0.f; }

private:
    struct Meter { float x, y, w, h; };   // analog meter window
    struct Quad { D2D1_POINT_2F p[4]; };
    struct Layout {
        float W, H, pad, fs, lab, gapS;
        float specTop, specBot, bw, gap, rowH;
        int rows;
        float vuX, vuW, vuY, vuRowH, segW;
        int segs;
        bool showTrace;
        float trX0, trX1, trY0, trY1;   // rhythm trace box
        bool analog;
        Meter meter[2];
        bool road;
        int roadRows, roadSegs;         // A: rows along depth; B: segments across each lane
        float roadTopHalf, roadBotHalf, centreGap, depthK;
        bool showMarquee;
        float mqX0, mqY0, mqPitch;
        int mqCols;
    };

    bool createTarget();
    void buildBackground(const Analyzer& a, const Settings& s);
    Layout layout(const Analyzer& a, const Settings& s) const;
    unsigned bgKey(const Analyzer& a, const Settings& s) const;

    void text(ID2D1RenderTarget* rt, const wchar_t* str, float x, float y, float w, DWRITE_TEXT_ALIGNMENT align);
    void textF(ID2D1RenderTarget* rt, IDWriteTextFormat* f, const wchar_t* str, float x, float y, float w, float h,
               DWRITE_TEXT_ALIGNMENT align);
    void lit(float x, float y, float w, float h, UINT32 rgb);

    // Road mode
    float roadY(const Layout& L, float t) const;             // depth 0 (near) .. 1 (far) -> screen y
    float roadEdge(const Layout& L, float y) const;          // left road edge x at screen y
    float laneX(const Layout& L, float y, float frac, int ch) const;   // 0 = road edge .. 1 = centre line
    Quad roadCell(const Layout& L, int ch, float f0, float f1, float t0, float t1) const;
    Quad vuSlat(const Layout& L, int ch, int i, int n) const;
    void fillQuad(ID2D1RenderTarget* t, const Quad& q);
    bool makeMesh(const Quad& q, Com<ID2D1Mesh>& out);
    void buildRoadMeshes(const Layout& L, const Analyzer& a, int view);
    void drawRoad(const Analyzer& a, const Settings& s, const Layout& L);
    void drawDashes(ID2D1RenderTarget* t, const Layout& L, float phase, float pulse);
    void buildCar(const Layout& L, int style);
    void drawCar(const Layout& L, float pulse);

    // Analog meters
    float meterX(const Meter& m, float pos) const;
    void meterFace(ID2D1RenderTarget* t, const Meter& m, int ch, bool peakStyle);
    void drawNeedles(const Analyzer& a, const Layout& L);

    void drawTrace(const Analyzer& a, const Layout& L);
    void drawMarquee(const Layout& L, float dt);
    void drawToast(const Layout& L, float dt);
    void drawMovingRoad(const Analyzer& a, const Settings& s, const Layout& L);
    void buildMesh(const std::vector<D2D1_TRIANGLE>& tris, Com<ID2D1Mesh>& out);

    HWND hwnd_ = nullptr;
    Com<ID2D1Factory> factory_;
    Com<IDWriteFactory> dwrite_;
    Com<ID2D1HwndRenderTarget> rt_;
    Com<ID2D1SolidColorBrush> brush_;
    Com<IDWriteTextFormat> font_, meterFont_, meterTitle_, bpmFont_;
    Com<ID2D1Bitmap> bg_;
    bool bgValid_ = false;
    unsigned bgKey_ = ~0u;
    UINT32 traceColour_ = 0x3DFF6E, lampColour_ = 0xFFB020, clipColour_ = 0xFF3B2F;
    std::vector<UINT32> rowColour_, bandColour_, vuColour_;
    bool byFrequency_ = false;
    float fontSize_ = 0;

    struct Seg { Com<ID2D1Mesh> body, glow; };
    std::vector<Seg> roadSegs_;   // [ch][band][cell]
    std::vector<Seg> vuSlats_;    // [ch][slat]: slab top and its glow
    std::vector<Seg> vuKerbs_;    // [ch][slat]: kerb face and kerb line
    Com<ID2D1PathGeometry> hazeGeo_;
    Com<ID2D1LinearGradientBrush> hazeBrush_;
    Quad kerbFace(const Layout& L, int ch, int i, int n, bool line) const;
    float kerbH(const Layout& L, float y) const;
    int vuSlatCount_ = 20;

    std::wstring mqText_;
    std::vector<unsigned char> mqMask_;   // kMqRows x mqW_, 1 = lit dot
    int mqW_ = 0;
    float mqOffset_ = 0;
    bool mqScroll_ = false;
    float marqueeSpeed_ = 30.f;
    float marginScale_ = 1.2f;   // road VU wedge distance from the road edge, in font heights
    float capGap_ = 4.f;
    bool vuReverse_ = false, roadMoves_ = true;
    struct CarPart {
        Com<ID2D1Geometry> geo;
        UINT32 colour;
        float alpha;
        float stroke;   // 0 = fill, else outline width
        bool pulse;     // brightens on beats (tail-light glow)
    };
    std::vector<CarPart> car_;
    float carYaw_ = 0.f, carBuiltYaw_ = 0.f;   // radians, positive = nose to the right
    float carDip_ = 0;
    Com<ID2D1StrokeStyle> roundStroke_;
    std::wstring toast_;
    float toastLeft_ = 0;
    // Road B turns. While road B is drawn, roadCell, vuSlat,
    // kerbFace and the dashes pass their points through bent(): the road and the pavement edge move
    // sideways, VU slats keep their outer end fixed and stretch, and posts slide but stay upright.
    // A turn is a curved stretch of road that appears at the far end and comes toward you at the
    // road's own speed. roadDist_ counts road lengths travelled; curveStart_ is where the curve
    // begins (-1 = no curve). shiftTab_ holds the sideways shift on screen at depth t = i/32.
    float roadDist_ = 0.f, prevScroll_ = -1.f, curveStart_ = -1.f;
    float shiftTab_[33] = {};
    void updateCurve(const Analyzer& a, const Layout& L);
    bool vuMoving_ = false;   // road B with travelling strips: the VU slats travel too
    float vuScroll_ = 0.f;
    void slatRange(const Layout& L, int i, int n, float& ya, float& yb) const;
    int turnDir_ = 1;
    bool bendOn_ = false;
    std::mt19937 rng_{std::random_device{}()};
    float bendShift(const Layout& L, float y) const;
    float depthAt(const Layout& L, float y) const;   // screen y -> road depth 0..1, the inverse of roadY
    D2D1_POINT_2F bent(const Layout& L, D2D1_POINT_2F p, float yRef) const;
    void drawRoadB(const Analyzer& a, const Settings& s, const Layout& L);
    void drawEdgesAndSurface(const Layout& L);
    void drawVuPavement(const Analyzer& a, const Settings& s, const Layout& L);
    void fillTris(const std::vector<D2D1_TRIANGLE>& v, UINT32 c, float alpha);
    // Lampposts beside road B, drawn from unit-size geometry (base at 0,0, height 1, arm toward +x).
    struct PostPart { Com<ID2D1PathGeometry> geo; int kind; };   // 0 body outline, 1 detail line, 2 lamp strip, 3 lit band
    std::vector<PostPart> post_;
    float postLensX_ = 0, postLensY_ = 0;   // middle of the lamp strip
    void buildPost();
    void drawPosts(const Analyzer& a, const Layout& L, float clipTop);
    std::vector<D2D1_TRIANGLE> tris_[6];
    std::vector<std::vector<D2D1_TRIANGLE>> groupTris_;   // moving road: [kind][colour group], rebuilt each frame
    static constexpr int kMqRows = 12;
    LARGE_INTEGER lastFrame_{};
};
