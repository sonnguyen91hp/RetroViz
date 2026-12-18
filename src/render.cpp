#include "render.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace {
D2D1_COLOR_F rgb(UINT32 c, float a = 1.f) {
    return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a);
}
UINT32 mix(UINT32 a, UINT32 b, float t) {
    auto ch = [&](int s) {
        const float x = ((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t;
        return (UINT32)std::clamp((int)std::lround(x), 0, 255) << s;
    };
    return ch(16) | ch(8) | ch(0);
}
constexpr UINT32 kGlass = 0x040605;
constexpr float kDepthK = 1.6f;   // road perspective: higher = far segments squeeze more

// Row of the peak dot, or -1 when hidden (flown off the top in fly-up mode).
int peakRow(float peak, int rows, int style) {
    int pk = (int)std::lround(peak * rows);
    if (pk >= rows) pk = style == 1 ? -1 : rows - 1;
    return pk;
}

float vlen(float x, float y) { return std::sqrt(x * x + y * y); }
}  // namespace

bool Renderer::init(HWND hwnd) {
    hwnd_ = hwnd;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.put()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.put()))))
        return false;
    QueryPerformanceCounter(&lastFrame_);
    return createTarget();
}

bool Renderer::createTarget() {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    D2D1_SIZE_U size = D2D1::SizeU(std::max<LONG>(1, rc.right - rc.left), std::max<LONG>(1, rc.bottom - rc.top));
    // 96 DPI = draw in physical pixels; the layout scales itself from the window size.
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                              D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
                                              96.f, 96.f);
    if (FAILED(factory_->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd_, size), rt_.put())))
        return false;
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);   // crisp LED blocks, cheaper, and needed by FillMesh
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt_->CreateSolidColorBrush(rgb(0xFFFFFF), brush_.put());
    bgValid_ = false;
    return true;
}

void Renderer::resize(UINT w, UINT h) {
    if (rt_) rt_->Resize(D2D1::SizeU(std::max(1u, w), std::max(1u, h)));
    bgValid_ = false;
}

unsigned Renderer::bgKey(const Analyzer& a, const Settings& s) const {
    return (unsigned)s.palette | (unsigned)a.bandCount() << 8 | (unsigned)s.showVu << 16 |
           (unsigned)s.analogVu << 17 | (unsigned)s.compact << 18 | (unsigned)s.trace << 19 |
           (unsigned)s.view << 20 | (unsigned)s.marquee << 22 | (unsigned)s.meterBallistics << 24 |
           (unsigned)s.roadMoves << 26 | (unsigned)s.roadVuReverse << 27 | (unsigned)s.roadCar << 28;
}

// Vertical stack, top to bottom:
//   [RHYTHM label, trace] gap [now playing (top)] gap [spectrum label, spectrum or road, labels]
//   gap [VU] gap [now playing (bottom)]
// Road mode has no VU section: its VU meters sit in the triangles beside the far end of the road.
Renderer::Layout Renderer::layout(const Analyzer& a, const Settings& s) const {
    Layout L{};
    D2D1_SIZE_F sz = rt_->GetSize();
    L.W = sz.width;
    L.H = sz.height;
    L.pad = std::max(16.f, L.W * 0.03f);
    L.fs = std::clamp(L.H * 0.022f, 11.f, 30.f);
    L.lab = L.fs * 1.7f;
    L.gapS = std::max(L.fs * 2.2f, L.H * 0.04f);
    L.road = s.view != 0;
    const float mV = std::max(10.f, L.H * 0.022f);
    float top = mV, bottom = L.H - mV;
    // Road views are about the picture: tighter gaps between rhythm, road and now playing.
    const float gs = L.road ? L.gapS * 0.55f : L.gapS;

    // Now-playing panel: 14 dot rows plus a one-dot frame.
    L.showMarquee = s.marquee != 0;
    float mqH = 0;
    if (L.showMarquee) {
        L.mqPitch = std::clamp(L.H * 0.0058f, 3.5f, 9.f);   // big dots, like a real matrix display
        mqH = (kMqRows + 2) * L.mqPitch;
        L.mqCols = std::max(20, (int)((L.W - 2 * L.pad) / L.mqPitch) - 2);
        L.mqX0 = (L.W - L.mqCols * L.mqPitch) / 2.f;
        if (s.marquee == 2) {
            L.mqY0 = bottom - mqH + L.mqPitch;
            bottom -= mqH + gs;
        }
    }

    // VU section, anchored to the bottom (normal view only).
    float vuTop = bottom;
    L.analog = !L.road && s.showVu && s.analogVu;
    if (!L.road && s.showVu) {
        if (L.analog) {
            vuTop = bottom - L.H * 0.30f;
            const float gap = L.pad;
            const float w = (L.W - 2 * L.pad - gap) / 2.f, h = bottom - vuTop - L.lab * 1.35f;
            for (int c = 0; c < 2; ++c) L.meter[c] = {L.pad + c * (w + gap), vuTop, w, h};
        } else {
            const float rowsH = L.H * 0.13f;
            vuTop = bottom - (L.lab + rowsH + L.lab);
            L.vuY = vuTop + L.lab;
            L.vuRowH = std::max(6.f, (rowsH - 8.f) / 2.f);
        }
    }

    // Spectrum / road: label row above, frequency labels below.
    const bool bottomLabels = !(L.road && s.view == 2);   // road B has no frequency labels
    L.specBot = (!L.road && s.showVu ? vuTop - L.gapS : bottom) - (bottomLabels ? L.lab : L.fs * 0.5f);
    const float fullTop = top + L.lab;
    const bool mqTop = L.showMarquee && s.marquee == 1;
    const float full = L.specBot - fullTop - (mqTop ? mqH + gs : 0.f);
    const bool shrink = L.road ? s.trace : s.compact;
    if (L.road && shrink) {
        // Rhythm box 20% taller than the v0.6 layout gave it; the road takes the rest.
        const float trH = 1.2f * (0.22f * full - L.lab - L.gapS);
        L.specTop = fullTop + trH + gs + (mqTop ? mqH + gs : 0.f) + L.lab;
    } else {
        L.specTop = L.specBot - (shrink ? 0.7f : 1.f) * full;
    }
    const float mqBoxTop = L.specTop - L.lab - gs - mqH;
    if (mqTop) L.mqY0 = mqBoxTop + L.mqPitch;
    L.showTrace = false;
    if (shrink && s.trace) {
        L.trX0 = L.pad;
        L.trX1 = L.W - L.pad - L.fs * 7.f;
        L.trY0 = top + L.lab;
        L.trY1 = (mqTop ? mqBoxTop : L.specTop - L.lab) - gs;
        if (L.trY1 - L.trY0 > L.fs * 3.f) L.showTrace = true;
    }

    const int nb = a.bandCount();
    L.rows = std::clamp((int)std::lround((L.specBot - L.specTop) / (L.H / 48.f)), 10, 40);
    L.gap = std::max(2.f, L.W * 0.006f);
    L.bw = (L.W - 2 * L.pad - L.gap * (nb - 1)) / nb;
    L.rowH = (L.specBot - L.specTop) / L.rows;
    L.segs = L.W < 900 ? 30 : 50;
    if (!L.road && s.showVu && !s.analogVu) {
        L.vuX = L.pad + L.fs * 1.6f;
        L.vuW = L.W - L.pad - L.vuX;
        L.segW = L.vuW / L.segs;
    }

    if (L.road) {
        L.roadTopHalf = L.W * 0.17f;
        L.centreGap = L.W * 0.03f;
        L.roadRows = std::clamp((int)std::lround((L.specBot - L.specTop) / (L.H / 40.f)), 10, 24);   // A: depth rows
        L.roadSegs = 14;                                                                              // B: across a lane
    }
    return L;
}

// ---- Road geometry -------------------------------------------------------------------------

float Renderer::roadY(const Layout& L, float t) const {
    const float d = (1.f - 1.f / (1.f + kDepthK * t)) / (1.f - 1.f / (1.f + kDepthK));
    return L.specBot - d * (L.specBot - L.specTop);
}

float Renderer::roadEdge(const Layout& L, float y) const {
    const float u = std::clamp((L.specBot - y) / (L.specBot - L.specTop), 0.f, 1.f);
    const float half = (L.W / 2 - L.pad) + u * (L.roadTopHalf - (L.W / 2 - L.pad));
    return L.W / 2 - half;
}

float Renderer::laneX(const Layout& L, float y, float frac, int ch) const {
    const float edge = roadEdge(L, y);
    const float scale = (L.W / 2 - edge) / (L.W / 2 - L.pad);
    const float inner = L.W / 2 - L.centreGap / 2 * scale;
    const float x = edge + frac * (inner - edge);
    return ch ? L.W - x : x;
}

Renderer::Quad Renderer::roadCell(const Layout& L, int ch, float f0, float f1, float t0, float t1) const {
    const float y0 = roadY(L, t0), y1 = roadY(L, t1);
    Quad q;
    q.p[0] = D2D1::Point2F(laneX(L, y0, f0, ch), y0);
    q.p[1] = D2D1::Point2F(laneX(L, y0, f1, ch), y0);
    q.p[2] = D2D1::Point2F(laneX(L, y1, f1, ch), y1);
    q.p[3] = D2D1::Point2F(laneX(L, y1, f0, ch), y1);
    return q;
}

// LED slat i (0 = the narrow tip) of the VU wedge beside the far end of the road.
Renderer::Quad Renderer::vuSlat(const Layout& L, int ch, int i, int n) const {
    if (vuReverse_) i = n - 1 - i;   // low level at the wide top, filling down toward the tip
    const float Hr = L.specBot - L.specTop;
    const float span = L.W / 2 - L.pad - L.roadTopHalf;
    const float mg = L.fs * marginScale_;   // room between the wedge and the road edge
    const float u0 = std::min(0.9f, mg / span + 0.04f);
    auto yAt = [&](float u) { return L.specBot - u * Hr; };
    const float ua = u0 + (1.f - u0) * i / n, ub = u0 + (1.f - u0) * (i + 0.62f) / n;
    const float ya = yAt(ua), yb = yAt(ub);
    auto xr = [&](float y) { return roadEdge(L, y) - mg; };
    Quad q;
    q.p[0] = D2D1::Point2F(L.pad, ya);
    q.p[1] = D2D1::Point2F(std::max(L.pad + 1.f, xr(ya)), ya);
    q.p[2] = D2D1::Point2F(std::max(L.pad + 1.f, xr(yb)), yb);
    q.p[3] = D2D1::Point2F(L.pad, yb);
    if (ch)
        for (auto& p : q.p) p.x = L.W - p.x;
    return q;
}

void Renderer::fillQuad(ID2D1RenderTarget* t, const Quad& q) {
    Com<ID2D1PathGeometry> g;
    if (FAILED(factory_->CreatePathGeometry(g.put()))) return;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(g->Open(sink.put()))) return;
    sink->BeginFigure(q.p[0], D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLines(q.p + 1, 3);
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    t->FillGeometry(g.get(), brush_.get());
}

bool Renderer::makeMesh(const Quad& q, Com<ID2D1Mesh>& out) {
    if (FAILED(rt_->CreateMesh(out.put()))) return false;
    Com<ID2D1TessellationSink> sink;
    if (FAILED(out->Open(sink.put()))) return false;
    D2D1_TRIANGLE tri[2] = {{q.p[0], q.p[1], q.p[2]}, {q.p[0], q.p[2], q.p[3]}};
    sink->AddTriangles(tri, 2);
    return SUCCEEDED(sink->Close());
}

namespace {
// A slightly larger copy of a quad, for the soft glow behind a lit segment.
D2D1_POINT_2F grow(D2D1_POINT_2F p, D2D1_POINT_2F c, float g) {
    return D2D1::Point2F(p.x + (p.x > c.x ? g : -g), p.y + (p.y > c.y ? g : -g));
}
}  // namespace

void Renderer::buildRoadMeshes(const Layout& L, const Analyzer& a, int view) {
    const int nb = a.bandCount(), cells = view == 1 ? L.roadRows : L.roadSegs;
    const bool moving = view == 2 && roadMoves_;
    roadSegs_.clear();
    if (!moving) roadSegs_.resize((size_t)2 * nb * cells);
    auto add = [&](Seg& sg, const Quad& q) {
        makeMesh(q, sg.body);
        D2D1_POINT_2F c = D2D1::Point2F((q.p[0].x + q.p[1].x + q.p[2].x + q.p[3].x) / 4,
                                        (q.p[0].y + q.p[1].y + q.p[2].y + q.p[3].y) / 4);
        const float g = std::max(1.5f, std::min(std::fabs(q.p[1].x - q.p[0].x), std::fabs(q.p[0].y - q.p[3].y)) * 0.35f);
        Quad o;
        for (int k = 0; k < 4; ++k) o.p[k] = grow(q.p[k], c, g);
        makeMesh(o, sg.glow);
    };
    for (int ch = 0; ch < 2 && !moving; ++ch)
        for (int b = 0; b < nb; ++b)
            for (int j = 0; j < cells; ++j) {
                Quad q = view == 1 ? roadCell(L, ch, (b + 0.12f) / nb, (b + 0.88f) / nb, (j + 0.1f) / cells,
                                              (j + 0.78f) / cells)
                                   : roadCell(L, ch, (j + 0.1f) / cells, (j + 0.86f) / cells, (b + 0.14f) / nb,
                                              (b + 0.80f) / nb);
                add(roadSegs_[((size_t)ch * nb + b) * cells + j], q);
            }
    vuSlats_.clear();
    vuSlats_.resize((size_t)2 * vuSlatCount_);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < vuSlatCount_; ++i) add(vuSlats_[(size_t)ch * vuSlatCount_ + i], vuSlat(L, ch, i, vuSlatCount_));
}

// Centre-line paint in the theme colour with a glow that swells on beats and loud peaks.
// Variant B: the dashes slide toward the viewer, one dash per beat.
void Renderer::drawDashes(ID2D1RenderTarget* t, const Layout& L, float phase, float pulse) {
    const float P = 1.f / 7.f;
    pulse = std::clamp(pulse, 0.f, 1.f);
    const UINT32 core = mix(traceColour_, 0xFFFFFF, 0.30f + 0.40f * pulse);
    for (int i = -1; i <= 7; ++i) {
        const float t0 = std::max(0.f, (i + 1.f - phase) * P), t1 = std::min(1.f, (i + 1.f - phase) * P + 0.5f * P);
        if (t1 <= t0) continue;
        const float y0 = roadY(L, t0), y1 = roadY(L, t1);
        const float scale = (L.W / 2 - roadEdge(L, (y0 + y1) / 2)) / (L.W / 2 - L.pad);
        const float hw = std::max(1.f, L.W * 0.003f * scale);
        const float layers[2][2] = {{2.5f + 5.f * pulse, 0.06f + 0.16f * pulse}, {1.6f + 1.6f * pulse, 0.16f + 0.28f * pulse}};
        for (const auto& ly : layers) {
            const float gw = hw * ly[0], gy = gw * 0.6f;
            brush_->SetColor(rgb(traceColour_, ly[1]));
            t->FillRectangle(D2D1::RectF(L.W / 2 - gw, y1 - gy, L.W / 2 + gw, y0 + gy), brush_.get());
        }
        brush_->SetColor(rgb(core));
        t->FillRectangle(D2D1::RectF(std::round(L.W / 2 - hw), std::round(y1), std::round(L.W / 2 + hw), std::round(y0)),
                         brush_.get());
    }
}

// A plain rear view of a 70s muscle car at the bottom of road B: wide body, duck-tail spoiler,
// split tail-light bars, racing stripes, a V8 plate and twin exhausts. Built once as geometry
// in screen space; each frame only fills it. Body and stripes take the theme's main colour,
// the tail lights its top (clip) colour.
void Renderer::buildCar(const Layout& L) {
    car_.clear();
    const float cw = std::min(L.W * 0.10f, (L.specBot - L.specTop) * 0.32f), chh = cw * 1.02f;
    const float cx = L.W / 2, base = L.specBot - L.H * 0.013f;
    auto P = [&](float x, float y) { return D2D1::Point2F(cx + x * cw, base - y * chh); };
    auto poly = [&](std::initializer_list<D2D1_POINT_2F> pts, UINT32 c, float alpha = 1.f, float stroke = 0.f,
                    bool pulse = false) {
        Com<ID2D1PathGeometry> g;
        if (FAILED(factory_->CreatePathGeometry(g.put()))) return;
        Com<ID2D1GeometrySink> sink;
        if (FAILED(g->Open(sink.put()))) return;
        auto it = pts.begin();
        sink->BeginFigure(*it, D2D1_FIGURE_BEGIN_FILLED);
        for (++it; it != pts.end(); ++it) sink->AddLine(*it);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        CarPart part{{}, c, alpha, stroke, pulse};
        part.geo.reset();
        *part.geo.put() = g.get();
        g.get()->AddRef();
        car_.push_back(std::move(part));
    };
    auto rect = [&](float x0, float y0, float x1, float y1, UINT32 c, float alpha = 1.f, bool pulse = false) {
        poly({P(x0, y0), P(x1, y0), P(x1, y1), P(x0, y1)}, c, alpha, 0.f, pulse);
    };
    auto ellipse = [&](float x, float y, float rx, float ry, UINT32 c, float alpha = 1.f, bool pulse = false) {
        Com<ID2D1EllipseGeometry> g;
        if (FAILED(factory_->CreateEllipseGeometry(D2D1::Ellipse(P(x, y), rx * cw, ry * chh), g.put()))) return;
        CarPart part{{}, c, alpha, 0.f, pulse};
        *part.geo.put() = g.get();
        g.get()->AddRef();
        car_.push_back(std::move(part));
    };
    const UINT32 main = traceColour_, clip = clipColour_;
    const UINT32 body = mix(main, 0x000000, 0.58f), trim = mix(main, 0x000000, 0.40f);
    const UINT32 stripe = mix(main, 0xFFFFFF, 0.30f);

    ellipse(0, 0.0f, 1.18f, 0.09f, 0x000000, 0.85f);                 // shadow
    for (int s : {-1, 1}) ellipse(s * 0.5f, -0.02f, 0.5f, 0.06f, clip, 0.22f, true);   // tail lights on the road
    for (int s : {-1, 1}) {                                           // wide rear tyres with tread
        rect(s * 0.78f, -0.02f, s * 1.07f, 0.27f, 0x161616);
        for (int k = 0; k < 5; ++k) rect(s * 0.80f, 0.02f + k * 0.05f, s * 1.05f, 0.032f + k * 0.05f, 0x303030);
    }
    poly({P(-0.90f, 0.10f), P(0.90f, 0.10f), P(0.93f, 0.22f), P(-0.93f, 0.22f)}, mix(main, 0x000000, 0.70f));   // bumper
    poly({P(-0.93f, 0.20f), P(0.93f, 0.20f), P(0.88f, 0.58f), P(-0.88f, 0.58f)}, body);                       // rear panel
    poly({P(-0.93f, 0.20f), P(0.93f, 0.20f), P(0.88f, 0.58f), P(-0.88f, 0.58f)}, main, 0.9f,
         std::max(1.5f, cw * 0.012f));                                                                         // outline
    rect(-0.93f, 0.58f, 0.93f, 0.63f, trim);                                                                  // duck-tail spoiler
    for (int s : {-1, 1}) {                                                                                    // split tail lights
        rect(s * 0.12f, 0.34f, s * 0.88f, 0.52f, clip, 0.30f, true);
        rect(s * 0.16f, 0.38f, s * 0.84f, 0.48f, clip);
        for (int k = 1; k < 5; ++k) {
            const float x = s * (0.16f + 0.136f * k);
            rect(x - 0.006f, 0.38f, x + 0.006f, 0.48f, mix(clip, 0x000000, 0.55f));
        }
    }
    rect(-0.15f, 0.26f, 0.15f, 0.36f, 0x0E0E0E);                                                              // plate
    poly({P(-0.64f, 0.63f), P(0.64f, 0.63f), P(0.44f, 0.95f), P(-0.44f, 0.95f)}, body);                        // cabin
    poly({P(-0.53f, 0.67f), P(0.53f, 0.67f), P(0.38f, 0.90f), P(-0.38f, 0.90f)}, 0x080A09);                    // rear window
    poly({P(-0.48f, 0.70f), P(-0.455f, 0.70f), P(-0.285f, 0.87f), P(-0.31f, 0.87f)}, mix(main, 0x000000, 0.65f));   // glint
    for (float x0 : {-0.15f, 0.05f}) {                                                                         // racing stripes
        rect(x0, 0.48f, x0 + 0.10f, 0.58f, stripe);
        rect(x0 * 0.7f, 0.90f, (x0 + 0.10f) * 0.7f, 0.95f, stripe);
    }
    for (int s : {-1, 1}) {                                                                                    // twin exhausts
        ellipse(s * 0.56f, 0.15f, 0.047f, 0.03f, 0x3C3C3C);
        ellipse(s * 0.56f, 0.15f, 0.026f, 0.016f, 0x050505);
    }
    const D2D1_POINT_2F a = P(-0.15f, 0.36f), b = P(0.15f, 0.26f);
    carPlate_ = D2D1::RectF(a.x, a.y, b.x, b.y);
    carDip_ = chh * 0.025f;
}

void Renderer::drawCar(const Layout& L, float pulse) {
    if (car_.empty()) return;
    pulse = std::clamp(pulse, 0.f, 1.f);
    rt_->SetTransform(D2D1::Matrix3x2F::Translation(0, carDip_ * pulse));   // the suspension dips on a hit
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (const CarPart& p : car_) {
        const float alpha = p.pulse ? std::min(1.f, p.alpha * (0.6f + 1.4f * pulse)) : p.alpha;
        brush_->SetColor(rgb(p.colour, alpha));
        if (p.stroke > 0) rt_->DrawGeometry(p.geo.get(), brush_.get(), p.stroke);
        else rt_->FillGeometry(p.geo.get(), brush_.get());
    }
    if (plateFont_) {
        brush_->SetColor(rgb(traceColour_));
        plateFont_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        rt_->DrawText(L"V8", 2, plateFont_.get(), carPlate_, brush_.get());
    }
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    (void)L;
}

void Renderer::drawRoad(const Analyzer& a, const Settings& s, const Layout& L) {
    const int nb = a.bandCount(), view = s.view, cells = view == 1 ? L.roadRows : L.roadSegs;
    auto litMesh = [&](const Seg& sg, UINT32 c) {
        if (!sg.body) return;
        brush_->SetColor(rgb(c, 0.16f));
        if (sg.glow) rt_->FillMesh(sg.glow.get(), brush_.get());
        brush_->SetColor(rgb(c));
        rt_->FillMesh(sg.body.get(), brush_.get());
    };
    const bool moving = s.view == 2 && s.roadMoves;
    if (moving) drawMovingRoad(a, s, L);
    for (int ch = 0; ch < 2 && !moving && roadSegs_.size() == (size_t)2 * nb * cells; ++ch) {
        if (a.chLevel[ch].size() != (size_t)nb) continue;
        for (int b = 0; b < nb; ++b) {
            const int on = (int)std::lround(a.chLevel[ch][b] * cells);
            const int pk = peakRow(a.chPeak[ch][b], cells, s.peakStyle);
            for (int j = 0; j < cells; ++j) {
                const bool isPeak = s.showPeaks && j == pk && a.chPeak[ch][b] > 0.03f;
                if (j >= on && !isPeak) continue;
                litMesh(roadSegs_[((size_t)ch * nb + b) * cells + j], byFrequency_ ? bandColour_[b] : rowColour_[j]);
            }
        }
    }
    if (s.view == 2) {
        drawDashes(rt_.get(), L, a.dashPhase, a.beatPulse);
        if (s.roadCar) drawCar(L, a.beatPulse);
    }
    if (s.showVu && vuSlats_.size() == (size_t)2 * vuSlatCount_) {
        for (int ch = 0; ch < 2; ++ch) {
            const int on = (int)std::lround(a.vu[ch] * vuSlatCount_);
            const int pk = peakRow(a.vuPeak[ch], vuSlatCount_, s.peakStyle);
            for (int i = 0; i < vuSlatCount_; ++i) {
                if (i >= on && !(s.showPeaks && i == pk && a.vuPeak[ch] > 0.03f)) continue;
                litMesh(vuSlats_[(size_t)ch * vuSlatCount_ + i], vuColour_[i]);
            }
        }
    }
}

void Renderer::buildMesh(const std::vector<D2D1_TRIANGLE>& tris, Com<ID2D1Mesh>& out) {
    out.reset();
    if (tris.empty() || FAILED(rt_->CreateMesh(out.put()))) return;
    Com<ID2D1TessellationSink> sink;
    if (FAILED(out->Open(sink.put()))) { out.reset(); return; }
    sink->AddTriangles(tris.data(), (UINT32)tris.size());
    if (FAILED(sink->Close())) out.reset();
}

// Road B with the strips travelling toward you: every band slides down the road with the
// centre-line paint, leaves at the near end and comes back at the far end, so the frequencies
// cycle round. Geometry changes every frame, so lit, glow and unlit cells are gathered into one
// mesh per colour and drawn with a handful of calls.
void Renderer::drawMovingRoad(const Analyzer& a, const Settings& s, const Layout& L) {
    const int nb = a.bandCount(), cells = L.roadSegs;
    const int groups = byFrequency_ ? nb : cells;
    groupTris_.resize((size_t)3 * groups);
    for (auto& v : groupTris_) v.clear();
    auto push = [&](int kind, int g, const Quad& q) {
        auto& v = groupTris_[(size_t)kind * groups + g];
        v.push_back({q.p[0], q.p[1], q.p[2]});
        v.push_back({q.p[0], q.p[2], q.p[3]});
    };
    const float S = 1.f + 1.f / nb, step = S / nb;   // a band slot, including one hidden slot for the wrap
    for (int b = 0; b < nb; ++b) {
        float f = (b + 1.f) / nb - a.roadScroll;
        f -= std::floor(f);
        const float u = f * S - step;
        const float t0 = std::max(0.f, u + 0.14f * step), t1 = std::min(1.f, u + 0.80f * step);
        if (t1 <= t0) continue;
        for (int ch = 0; ch < 2; ++ch) {
            const bool have = a.chLevel[ch].size() == (size_t)nb;
            const int on = have ? (int)std::lround(a.chLevel[ch][b] * cells) : 0;
            const int pk = have ? peakRow(a.chPeak[ch][b], cells, s.peakStyle) : -1;
            for (int j = 0; j < cells; ++j) {
                const Quad q = roadCell(L, ch, (j + 0.1f) / cells, (j + 0.86f) / cells, t0, t1);
                const int g = byFrequency_ ? b : j;
                const bool isPeak = have && s.showPeaks && j == pk && a.chPeak[ch][b] > 0.03f;
                if (j >= on && !isPeak) { push(0, g, q); continue; }
                const D2D1_POINT_2F c = D2D1::Point2F((q.p[0].x + q.p[2].x) / 2, (q.p[0].y + q.p[2].y) / 2);
                const float gw = std::max(1.5f, std::min(std::fabs(q.p[1].x - q.p[0].x), std::fabs(q.p[0].y - q.p[3].y)) * 0.35f);
                Quad o;
                for (int k = 0; k < 4; ++k)
                    o.p[k] = D2D1::Point2F(q.p[k].x + (q.p[k].x > c.x ? gw : -gw), q.p[k].y + (q.p[k].y > c.y ? gw : -gw));
                push(1, g, o);
                push(2, g, q);
            }
        }
    }
    const float alpha[3] = {0.075f, 0.16f, 1.f};
    for (int kind = 0; kind < 3; ++kind)
        for (int g = 0; g < groups; ++g) {
            const auto& v = groupTris_[(size_t)kind * groups + g];
            if (v.empty()) continue;
            Com<ID2D1Mesh> mesh;
            buildMesh(v, mesh);
            if (!mesh) continue;
            brush_->SetColor(rgb(byFrequency_ ? bandColour_[g] : rowColour_[g], alpha[kind]));
            rt_->FillMesh(mesh.get(), brush_.get());
        }
}

void Renderer::drawToast(const Layout& L, float dt) {
    if (toastLeft_ <= 0 || !font_) return;
    toastLeft_ -= dt;
    const float fade = std::clamp(toastLeft_ / 0.4f, 0.f, 1.f);
    const float w = std::min(L.W - 2 * L.pad, L.fs * 26.f), h = L.fs * 2.2f;
    const float x = (L.W - w) / 2, y = std::max(8.f, L.H * 0.022f);
    brush_->SetColor(rgb(0x000000, 0.85f * fade));
    rt_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush_.get());
    brush_->SetColor(rgb(traceColour_, 0.6f * fade));
    rt_->DrawRectangle(D2D1::RectF(x, y, x + w, y + h), brush_.get(), 1.f);
    brush_->SetColor(rgb(traceColour_, fade));
    text(rt_.get(), toast_.c_str(), x, y + (h - L.fs * 1.5f) / 2, w, DWRITE_TEXT_ALIGNMENT_CENTER);
}

// ---- Text helpers --------------------------------------------------------------------------

void Renderer::text(ID2D1RenderTarget* rt, const wchar_t* str, float x, float y, float w, DWRITE_TEXT_ALIGNMENT align) {
    textF(rt, font_.get(), str, x, y, w, fontSize_ * 1.5f, align);
}

void Renderer::textF(ID2D1RenderTarget* rt, IDWriteTextFormat* f, const wchar_t* str, float x, float y, float w,
                     float h, DWRITE_TEXT_ALIGNMENT align) {
    if (!f) return;
    f->SetTextAlignment(align);
    rt->DrawText(str, (UINT32)wcslen(str), f, D2D1::RectF(x, y, x + w, y + h), brush_.get());
}

static void makeFont(IDWriteFactory* dw, Com<IDWriteTextFormat>& f, float size, DWRITE_FONT_WEIGHT weight,
                     bool centre) {
    f.reset();
    // Bahnschrift ships with Windows 10/11 and has the right DIN-style "silkscreen" look.
    dw->CreateTextFormat(L"Bahnschrift", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_SEMI_CONDENSED,
                         std::max(6.f, size), L"en-us", f.put());
    if (f) {
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        if (centre) f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

// ---- Analog peak-power meters --------------------------------------------------------------
// Straight horizontal scale; every tick points at the needle pivot, which sits below the window.

namespace {
struct MeterGeo {
    float ys, px, py;
};
MeterGeo geo(const float x, const float y, const float w, const float h) {
    return {y + h * 0.40f, x + w * 0.48f, y + h * 1.22f};
}
}  // namespace

float Renderer::meterX(const Meter& m, float pos) const { return m.x + m.w * (0.10f + 0.76f * pos); }

void Renderer::meterFace(ID2D1RenderTarget* t, const Meter& m, int ch, bool peakStyle) {
    const float h = m.h, b = std::max(3.f, h * .03f);
    const MeterGeo G = geo(m.x, m.y, m.w, h);

    // Bezel
    const D2D1_ROUNDED_RECT bezel =
        D2D1::RoundedRect(D2D1::RectF(m.x - b, m.y - b, m.x + m.w + b, m.y + h + b), b * 1.2f, b * 1.2f);
    brush_->SetColor(rgb(0x0B0C0D));
    t->FillRoundedRectangle(bezel, brush_.get());
    brush_->SetColor(rgb(0x34363A));
    t->DrawRoundedRectangle(bezel, brush_.get(), 1.5f);

    // Backlit face in the theme colour: bright from the lamp at the bottom centre, darker at the corners.
    const UINT32 lamp = lampColour_;
    D2D1_GRADIENT_STOP stops[3] = {{0.f, rgb(mix(lamp, 0xFFFFFF, 0.25f))},
                                   {0.55f, rgb(mix(lamp, 0x000000, 0.35f))},
                                   {1.f, rgb(mix(lamp, 0x000000, 0.75f))}};
    Com<ID2D1GradientStopCollection> coll;
    Com<ID2D1RadialGradientBrush> glow;
    t->CreateGradientStopCollection(stops, 3, coll.put());
    if (coll)
        t->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(m.x + m.w * .5f, m.y + h * 1.0f),
                                                                         D2D1::Point2F(0, 0), m.w * .62f, h * 1.15f),
                                     coll.get(), glow.put());
    const D2D1_RECT_F face = D2D1::RectF(m.x, m.y, m.x + m.w, m.y + h);
    if (glow) t->FillRectangle(face, glow.get());
    else { brush_->SetColor(rgb(lamp)); t->FillRectangle(face, brush_.get()); }

    const UINT32 ink = 0x0E0C0A;
    const float lw = std::max(1.2f, h * 0.007f);
    auto along = [&](float pos, float d) {   // point on the ray from the pivot through the scale, d px past the line
        const float sx = meterX(m, pos), dx = sx - G.px, dy = G.ys - G.py, l = vlen(dx, dy);
        return D2D1::Point2F(sx + dx / l * d, G.ys + dy / l * d);
    };

    // Scale line and red zone from 0 to +6 dB
    brush_->SetColor(rgb(ink));
    t->DrawLine(D2D1::Point2F(meterX(m, 0), G.ys), D2D1::Point2F(meterX(m, 0.8f), G.ys), brush_.get(), lw * 1.3f);
    brush_->SetColor(rgb(0xC81E16));
    t->FillRectangle(D2D1::RectF(meterX(m, 0.8f), G.ys - lw, meterX(m, 1.f), G.ys + h * 0.03f), brush_.get());

    // dB ticks below the line, labels under them
    struct Mark { float db; const wchar_t* label; };
    const Mark dbs[] = {{-60, L"60"}, {-50, L"50"}, {-40, L"40"}, {-30, L"30"}, {-20, L"20"}, {-10, L"10"},
                        {-5, L"5"},   {-3, nullptr}, {0, L"0"},   {3, L"+3"},  {6, L"+6"}};
    for (const Mark& k : dbs) {
        const float p = Analyzer::meterPosition(k.db);
        brush_->SetColor(rgb(k.db > 0 ? 0xC81E16 : ink));
        t->DrawLine(along(p, 0), along(p, -h * (k.label ? 0.075f : 0.05f)), brush_.get(), lw * 1.2f);
        if (!k.label) continue;
        const D2D1_POINT_2F q = along(p, -h * 0.15f);
        textF(t, meterFont_.get(), k.label, q.x - 40, q.y - h * .05f, 80, h * .1f, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    for (float db = -55; db < 0; db += (db < -10 ? 10.f : 1.f)) {   // minor ticks
        if (db == -10 || db == -5 || db == -3) continue;
        const float p = Analyzer::meterPosition(db);
        brush_->SetColor(rgb(ink));
        t->DrawLine(along(p, 0), along(p, -h * 0.035f), brush_.get(), lw);
    }
    // Watts above the line (0 dB = 100 W into 4 ohms)
    const Mark watts[] = {{-50, L"1mW"}, {-40, L"10mW"}, {-30, L".1"}, {-20, L"1"},
                          {-10, L"10"},  {0, L"100"},    {3, L"200"},  {6, L"400"}};
    for (const Mark& k : watts) {
        const float p = Analyzer::meterPosition(k.db);
        brush_->SetColor(rgb(k.db > 0 ? 0xC81E16 : ink));
        t->DrawLine(along(p, 0), along(p, h * 0.06f), brush_.get(), lw * 1.2f);
        const D2D1_POINT_2F q = along(p, h * 0.13f);
        textF(t, meterFont_.get(), k.label, q.x - 50, q.y - h * .05f, 100, h * .1f, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    brush_->SetColor(rgb(ink, 0.85f));
    textF(t, meterFont_.get(), L"WATTS", m.x + m.w * 0.005f, G.ys - h * 0.18f, m.w * 0.085f, h * .1f,
          DWRITE_TEXT_ALIGNMENT_TRAILING);
    textF(t, meterFont_.get(), L"dB", m.x + m.w * 0.005f, G.ys + h * 0.10f, m.w * 0.085f, h * .1f,
          DWRITE_TEXT_ALIGNMENT_TRAILING);
    textF(t, meterTitle_.get(), peakStyle ? L"POWER OUTPUT" : L"VU", m.x, m.y + h * .62f, m.w, h * .12f,
          DWRITE_TEXT_ALIGNMENT_CENTER);

    // PEAK lamp (unlit)
    const D2D1_POINT_2F lc = D2D1::Point2F(m.x + m.w * .93f, m.y + h * .20f);
    brush_->SetColor(rgb(0x4A100C));
    t->FillEllipse(D2D1::Ellipse(lc, h * .03f, h * .03f), brush_.get());
    brush_->SetColor(rgb(ink));
    textF(t, meterFont_.get(), L"PEAK", lc.x - 50, lc.y + h * .04f, 100, h * .09f, DWRITE_TEXT_ALIGNMENT_CENTER);

    // Caption under the window
    brush_->SetColor(rgb(traceColour_, 0.55f));
    const float cy = m.y + h + b + capGap_;
    text(t, ch ? L"R   PEAK POWER" : L"L   PEAK POWER", m.x, cy, m.w / 2, DWRITE_TEXT_ALIGNMENT_LEADING);
    text(t, L"WATTS  4 OHMS", m.x + m.w / 2, cy, m.w / 2, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void Renderer::drawNeedles(const Analyzer& a, const Layout& L) {
    for (int c = 0; c < 2; ++c) {
        const Meter& m = L.meter[c];
        const MeterGeo G = geo(m.x, m.y, m.w, m.h);
        if (a.peakLamp[c]) {
            const D2D1_POINT_2F lc = D2D1::Point2F(m.x + m.w * .93f, m.y + m.h * .20f);
            brush_->SetColor(rgb(0xFF2A1A, 0.35f));
            rt_->FillEllipse(D2D1::Ellipse(lc, m.h * .06f, m.h * .06f), brush_.get());
            brush_->SetColor(rgb(0xFF3B2F));
            rt_->FillEllipse(D2D1::Ellipse(lc, m.h * .03f, m.h * .03f), brush_.get());
        }
        rt_->PushAxisAlignedClip(D2D1::RectF(m.x, m.y, m.x + m.w, m.y + m.h), D2D1_ANTIALIAS_MODE_ALIASED);
        const float pos = std::clamp(a.needle[c], -0.02f, 1.04f);
        const float sx = meterX(m, pos), dx = sx - G.px, dy = G.ys - G.py, l = vlen(dx, dy);
        const float ext = m.h * 0.10f;
        const D2D1_POINT_2F tip = D2D1::Point2F(sx + dx / l * ext, G.ys + dy / l * ext);
        const D2D1_POINT_2F piv = D2D1::Point2F(G.px, G.py);
        const float off = m.h * 0.016f, lw = std::max(1.5f, m.h * 0.011f);
        brush_->SetColor(rgb(0x000000, 0.25f));
        rt_->DrawLine(D2D1::Point2F(piv.x + off, piv.y + off), D2D1::Point2F(tip.x + off, tip.y + off), brush_.get(), lw);
        brush_->SetColor(rgb(0x0E0A08));
        rt_->DrawLine(piv, tip, brush_.get(), lw);
        rt_->PopAxisAlignedClip();
    }
}

// ---- Dot-matrix now-playing display ---------------------------------------------------------

// Drop accent marks ("Sơn Tùng" -> "Son Tung"): they don't fit a coarse dot matrix.
static std::wstring stripAccents(const std::wstring& in) {
    if (in.empty()) return in;
    std::wstring out;
    const int n = FoldStringW(MAP_COMPOSITE, in.c_str(), (int)in.size(), nullptr, 0);
    std::wstring dec(n > 0 ? n : 0, L'\0');
    if (n <= 0 || FoldStringW(MAP_COMPOSITE, in.c_str(), (int)in.size(), &dec[0], n) <= 0) dec = in;
    out.reserve(dec.size());
    for (wchar_t c : dec) {
        if (c >= 0x0300 && c <= 0x036F) continue;   // combining marks
        if (c == 0x0111) c = L'd';                  // đ
        else if (c == 0x0110) c = L'D';             // Đ
        out.push_back(c);
    }
    return out;
}

void Renderer::setMarqueeText(const std::wstring& raw) {
    const std::wstring textIn = stripAccents(raw);
    if (textIn == mqText_) return;
    mqText_ = textIn;
    mqMask_.clear();
    mqW_ = 0;
    mqOffset_ = 0;
    if (mqText_.empty()) return;
    // Rasterise with a small bitmap font (no smoothing), then read each pixel as one LED dot.
    // GDI handles any script Windows has a font for, including Vietnamese diacritics.
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return;
    LOGFONTW lf{};
    lf.lfHeight = -9;
    lf.lfWeight = FW_NORMAL;
    lf.lfQuality = NONANTIALIASED_QUALITY;
    wcscpy(lf.lfFaceName, L"Tahoma");
    HFONT font = CreateFontIndirectW(&lf);
    HGDIOBJ oldFont = SelectObject(dc, font);
    SIZE ext{};
    GetTextExtentPoint32W(dc, mqText_.c_str(), (int)mqText_.size(), &ext);
    const int w = std::clamp((int)ext.cx + 2, 1, 8000);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -kMqRows;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) {
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        memset(bits, 0, (size_t)w * kMqRows * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        TextOutW(dc, 1, 2, mqText_.c_str(), (int)mqText_.size());
        GdiFlush();
        mqW_ = w;
        mqMask_.resize((size_t)w * kMqRows);
        const UINT32* px = static_cast<const UINT32*>(bits);
        for (int i = 0; i < w * kMqRows; ++i) mqMask_[i] = ((px[i] >> 8) & 255) > 128;
        SelectObject(dc, oldBmp);
    }
    if (bmp) DeleteObject(bmp);
    SelectObject(dc, oldFont);
    DeleteObject(font);
    DeleteDC(dc);
}

void Renderer::drawMarquee(const Layout& L, float dt) {
    mqScroll_ = false;
    if (mqMask_.empty()) return;
    const int cols = L.mqCols;
    const float dot = std::max(1.5f, L.mqPitch * 0.72f);
    brush_->SetColor(rgb(traceColour_));
    int start = 0;
    const int period = mqW_ + cols / 3;
    if (mqW_ <= cols) {
        start = -(cols - mqW_) / 2;   // fits: centred, still
    } else {
        mqScroll_ = true;
        mqOffset_ = std::fmod(mqOffset_ + dt * marqueeSpeed_, (float)period);
        start = (int)mqOffset_;
    }
    for (int c = 0; c < cols; ++c) {
        int src = start + c;
        if (mqScroll_) src %= period;
        if (src < 0 || src >= mqW_) continue;
        const float x = std::round(L.mqX0 + c * L.mqPitch);
        for (int r = 0; r < kMqRows; ++r) {
            if (!mqMask_[(size_t)r * mqW_ + src]) continue;
            const float y = std::round(L.mqY0 + r * L.mqPitch);
            rt_->FillRectangle(D2D1::RectF(x, y, x + dot, y + dot), brush_.get());
        }
    }
}

// ---- Background ----------------------------------------------------------------------------

void Renderer::buildBackground(const Analyzer& a, const Settings& s) {
    const Layout L = layout(a, s);
    if (!font_ || std::fabs(fontSize_ - L.fs) > 0.5f) {
        fontSize_ = L.fs;
        makeFont(dwrite_.get(), font_, fontSize_, DWRITE_FONT_WEIGHT_SEMI_BOLD, false);
    }
    if (L.analog) {
        makeFont(dwrite_.get(), meterFont_, L.meter[0].h * 0.068f, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
        makeFont(dwrite_.get(), meterTitle_, L.meter[0].h * 0.085f, DWRITE_FONT_WEIGHT_BOLD, true);
    }
    if (L.showTrace)
        makeFont(dwrite_.get(), bpmFont_, std::min(L.trY1 - L.trY0, L.fs * 6.f) * 0.6f, DWRITE_FONT_WEIGHT_BOLD, true);
    marginScale_ = 1.6f;
    vuReverse_ = s.roadVuReverse;
    roadMoves_ = s.roadMoves;
    capGap_ = L.fs * 0.15f;
    marqueeSpeed_ = std::clamp(s.marqueeSpeed, 2.f, 400.f);

    const Palette& p = activePalette(s);
    const int nb = a.bandCount();
    byFrequency_ = p.byFrequency;
    const int rows = L.road ? (s.view == 1 ? L.roadRows : L.roadSegs) : L.rows;
    rowColour_.resize(rows);
    for (int r = 0; r < rows; ++r) rowColour_[r] = p.at((float)r / rows);
    bandColour_.resize(nb);
    for (int b = 0; b < nb; ++b) bandColour_[b] = p.at(nb > 1 ? (float)b / (nb - 1) : 0.f);
    const int vuN = L.road ? vuSlatCount_ : L.segs;
    vuColour_.resize(vuN);
    for (int i = 0; i < vuN; ++i) {
        // Stepped height palettes keep the real-meter zones: warning from -5 VU, red from 0 VU.
        const float f = (float)i / vuN;
        const float vf = (p.byFrequency || p.blend) ? f
                         : f >= Analyzer::vuPosition(0.f) ? 0.9f : f >= Analyzer::vuPosition(-5.f) ? 0.75f : 0.f;
        vuColour_[i] = p.at(vf);
    }
    traceColour_ = p.at(p.byFrequency ? 0.5f : 0.f);
    clipColour_ = p.stops.empty() ? 0xFF3B2F : p.stops.back().rgb;
    lampColour_ = mix(p.at(p.byFrequency ? 0.3f : 0.f), 0xFFF4D8, 0.30f);
    const D2D1_COLOR_F label = rgb(traceColour_, 0.55f);
    auto ghost = [&](UINT32 c) { return rgb(c, 0.075f); };

    if (L.road) buildRoadMeshes(L, a, s.view);
    car_.clear();
    if (L.road && s.view == 2 && s.roadCar) {
        buildCar(L);
        makeFont(dwrite_.get(), plateFont_, std::max(7.f, std::abs(carPlate_.bottom - carPlate_.top) * 0.85f), DWRITE_FONT_WEIGHT_BOLD, true);
    }
    else { roadSegs_.clear(); vuSlats_.clear(); }

    Com<ID2D1BitmapRenderTarget> bt;
    if (FAILED(rt_->CreateCompatibleRenderTarget(bt.put()))) return;
    bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    bt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    bt->BeginDraw();
    bt->Clear(rgb(kGlass));

    if (!L.road) {
        // Unlit spectrum segments
        for (int b = 0; b < nb; ++b) {
            const float x = std::round(L.pad + b * (L.bw + L.gap));
            for (int r = 0; r < L.rows; ++r) {
                brush_->SetColor(ghost(byFrequency_ ? bandColour_[b] : rowColour_[r]));
                const float y = L.specBot - (r + 1) * L.rowH;
                bt->FillRectangle(D2D1::RectF(x, std::round(y + L.rowH * .18f), std::round(x + L.bw),
                                              std::round(y + L.rowH * .82f)), brush_.get());
            }
        }
        brush_->SetColor(label);
        text(bt.get(), L"SPECTRUM", L.pad, L.specTop - L.lab, 400, DWRITE_TEXT_ALIGNMENT_LEADING);
        text(bt.get(), nb == 31 ? L"31-BAND  1/3 OCTAVE" : L"16-BAND  2/3 OCTAVE", L.W - L.pad - 400,
             L.specTop - L.lab, 400, DWRITE_TEXT_ALIGNMENT_TRAILING);
        const int every = std::max(1, (int)std::ceil(L.fs * 2.6f / (L.bw + L.gap)));
        for (int b = 0; b < nb; b += every) {
            const float cx = L.pad + b * (L.bw + L.gap) + L.bw / 2;
            text(bt.get(), a.bandLabel(b), cx - 60, L.specBot + L.fs * 0.35f, 120, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    } else {
        // Road surface, faint edge lines, unlit segments and VU slats
        const int cells = s.view == 1 ? L.roadRows : L.roadSegs;
        bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        brush_->SetColor(rgb(traceColour_, 0.025f));
        Quad road;
        road.p[0] = D2D1::Point2F(L.pad, L.specBot);
        road.p[1] = D2D1::Point2F(L.W - L.pad, L.specBot);
        road.p[2] = D2D1::Point2F(L.W / 2 + L.roadTopHalf, L.specTop);
        road.p[3] = D2D1::Point2F(L.W / 2 - L.roadTopHalf, L.specTop);
        fillQuad(bt.get(), road);
        brush_->SetColor(rgb(traceColour_, 0.22f));
        bt->DrawLine(road.p[0], road.p[3], brush_.get(), 1.5f);
        bt->DrawLine(road.p[1], road.p[2], brush_.get(), 1.5f);
        const bool moving = s.view == 2 && s.roadMoves;   // moving strips draw their own unlit cells
        for (int ch = 0; ch < 2 && !moving; ++ch)
            for (int b = 0; b < nb; ++b)
                for (int j = 0; j < cells; ++j) {
                    brush_->SetColor(ghost(byFrequency_ ? bandColour_[b] : rowColour_[j]));
                    fillQuad(bt.get(), s.view == 1 ? roadCell(L, ch, (b + 0.12f) / nb, (b + 0.88f) / nb,
                                                              (j + 0.1f) / cells, (j + 0.78f) / cells)
                                                   : roadCell(L, ch, (j + 0.1f) / cells, (j + 0.86f) / cells,
                                                              (b + 0.14f) / nb, (b + 0.80f) / nb));
                }
        if (s.showVu)
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < vuSlatCount_; ++i) {
                    brush_->SetColor(ghost(vuColour_[i]));
                    fillQuad(bt.get(), vuSlat(L, ch, i, vuSlatCount_));
                }
        bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        if (s.view == 1) drawDashes(bt.get(), L, 0.f, 0.2f);   // variant A: painted line stays still

        brush_->SetColor(label);
        text(bt.get(), s.showVu ? L"LEFT   VU" : L"LEFT", L.pad, L.specTop - L.lab, 400, DWRITE_TEXT_ALIGNMENT_LEADING);
        text(bt.get(), s.showVu ? L"VU   RIGHT" : L"RIGHT", L.W - L.pad - 400, L.specTop - L.lab, 400,
             DWRITE_TEXT_ALIGNMENT_TRAILING);
        text(bt.get(), nb == 31 ? L"31-BAND ROAD" : L"16-BAND ROAD", L.W / 2 - 200, L.specTop - L.lab, 400,
             DWRITE_TEXT_ALIGNMENT_CENTER);
        if (s.view == 1) {
            // Frequencies under each lane, bass at the outside
            for (int ch = 0; ch < 2; ++ch) {
                const float laneW = std::fabs(laneX(L, L.specBot, 1.f, ch) - laneX(L, L.specBot, 0.f, ch));
                const int every = std::max(1, (int)std::ceil(L.fs * 2.6f / (laneW / nb)));
                for (int b = 0; b < nb; b += every) {
                    const float cx = laneX(L, L.specBot, (b + 0.5f) / nb, ch);
                    text(bt.get(), a.bandLabel(b), cx - 60, L.specBot + L.fs * 0.35f, 120, DWRITE_TEXT_ALIGNMENT_CENTER);
                }
            }
        }
    }

    // Rhythm trace: monitor-style grid and BPM legend
    if (L.showTrace) {
        brush_->SetColor(label);
        text(bt.get(), L"RHYTHM", L.pad, L.trY0 - L.lab, 400, DWRITE_TEXT_ALIGNMENT_LEADING);
        const float gh = (L.trY1 - L.trY0) / 4.f;
        brush_->SetColor(rgb(traceColour_, 0.07f));
        for (int i = 0; i <= 4; ++i) {
            const float y = std::round(L.trY0 + i * gh);
            bt->FillRectangle(D2D1::RectF(L.trX0, y, L.trX1, y + 1), brush_.get());
        }
        for (float x = L.trX0; x <= L.trX1 + 0.5f; x += gh)
            bt->FillRectangle(D2D1::RectF(std::round(x), L.trY0, std::round(x) + 1, L.trY1), brush_.get());
        brush_->SetColor(label);
        text(bt.get(), L"BPM", L.trX1 + L.fs, L.trY1 - L.fs * 1.4f, L.W - L.pad - L.trX1 - L.fs,
             DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Digital VU (normal view)
    if (!L.road && s.showVu && !s.analogVu) {
        brush_->SetColor(label);
        text(bt.get(), L"VU", L.pad, L.vuY - L.lab, 100, DWRITE_TEXT_ALIGNMENT_LEADING);
        for (int c = 0; c < 2; ++c) {
            const float y = L.vuY + c * (L.vuRowH + 8.f);
            brush_->SetColor(label);
            text(bt.get(), c ? L"R" : L"L", L.pad, y + L.vuRowH / 2 - L.fs * 0.7f, 100, DWRITE_TEXT_ALIGNMENT_LEADING);
            for (int i = 0; i < L.segs; ++i) {
                brush_->SetColor(ghost(vuColour_[i]));
                const float x = L.vuX + i * L.segW;
                bt->FillRectangle(D2D1::RectF(std::round(x + L.segW * .12f), std::round(y),
                                              std::round(x + L.segW * .88f), std::round(y + L.vuRowH)), brush_.get());
            }
        }
        brush_->SetColor(label);
        const float scale[] = {-40, -20, -10, -7, -5, -3, -1, 0, 1, 3};
        const float ly = L.vuY + 2 * L.vuRowH + 8.f + L.fs * 0.3f;
        for (float db : scale) {
            if (L.W < 900 && (db == -7 || db == -3 || db == -1 || db == 1)) continue;
            wchar_t buf[8];
            swprintf(buf, 8, db > 0 ? L"+%.0f" : L"%.0f", db);
            const float x = L.vuX + Analyzer::vuPosition(db) * L.vuW;
            text(bt.get(), buf, x - 40, ly, 80, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    if (L.analog) {
        bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int c = 0; c < 2; ++c) meterFace(bt.get(), L.meter[c], c, s.meterBallistics == 0);
        bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    }

    // Now-playing panel: dark window with every unlit dot faintly visible
    if (L.showMarquee) {
        const float x0 = L.mqX0 - L.mqPitch, y0 = L.mqY0 - L.mqPitch;
        const D2D1_RECT_F panel = D2D1::RectF(x0, y0, L.mqX0 + (L.mqCols + 1) * L.mqPitch, L.mqY0 + (kMqRows + 1) * L.mqPitch);
        brush_->SetColor(rgb(0x000000));
        bt->FillRectangle(panel, brush_.get());
        brush_->SetColor(rgb(traceColour_, 0.18f));
        bt->DrawRectangle(panel, brush_.get(), 1.f);
        const float dot = std::max(1.5f, L.mqPitch * 0.72f);
        brush_->SetColor(rgb(traceColour_, 0.06f));
        for (int c = 0; c < L.mqCols; ++c) {
            const float x = std::round(L.mqX0 + c * L.mqPitch);
            for (int r = 0; r < kMqRows; ++r) {
                const float y = std::round(L.mqY0 + r * L.mqPitch);
                bt->FillRectangle(D2D1::RectF(x, y, x + dot, y + dot), brush_.get());
            }
        }
    }

    bt->EndDraw();
    bg_.reset();
    bt->GetBitmap(bg_.put());
    bgValid_ = true;
    bgKey_ = bgKey(a, s);
}

void Renderer::lit(float x, float y, float w, float h, UINT32 c) {
    // Cheap bloom: a faint larger block behind the bright one.
    const float g = std::max(2.f, std::min(w, h) * 0.35f);
    brush_->SetColor(rgb(c, 0.16f));
    rt_->FillRectangle(D2D1::RectF(x - g, y - g, x + w + g, y + h + g), brush_.get());
    brush_->SetColor(rgb(c));
    rt_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush_.get());
}

// Heart-monitor sweep: newest sample at the head, an erase gap in front of it, older line dimmer.
void Renderer::drawTrace(const Analyzer& a, const Layout& L) {
    const int N = Analyzer::kTrace, head = a.traceHead, gapN = N / 30;
    const float w = L.trX1 - L.trX0, base = (L.trY0 + L.trY1) * 0.5f, amp = (L.trY1 - L.trY0) * 0.47f;
    const float lw = std::max(2.5f, L.H * 0.0042f);   // thicker line, easier to see across a room
    auto pt = [&](int i) { return D2D1::Point2F(L.trX0 + w * i / (N - 1), base - a.trace[i] * amp); };
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < N - 1; ++i) {
            const int ahead = (i - head + N) % N;
            if (ahead < gapN) continue;
            const float fresh = (float)ahead / N;
            const float alpha = 0.25f + 0.75f * fresh;
            brush_->SetColor(rgb(traceColour_, pass == 0 ? alpha * 0.18f : alpha));
            rt_->DrawLine(pt(i), pt(i + 1), brush_.get(), pass == 0 ? lw * 4.f : lw);
        }
    }
    const D2D1_POINT_2F p = pt((head - 1 + N) % N);
    brush_->SetColor(rgb(traceColour_, 0.3f));
    rt_->FillEllipse(D2D1::Ellipse(p, lw * 4.f, lw * 4.f), brush_.get());
    brush_->SetColor(rgb(0xFFFFFF, 0.9f));
    rt_->FillEllipse(D2D1::Ellipse(p, lw * 1.6f, lw * 1.6f), brush_.get());

    wchar_t buf[16];
    if (a.bpm > 0) swprintf(buf, 16, L"%.0f", a.bpm);
    else wcscpy(buf, L"--");
    brush_->SetColor(rgb(traceColour_));
    textF(rt_.get(), bpmFont_.get(), buf, L.trX1 + L.fs, L.trY0, L.W - L.pad - L.trX1 - L.fs,
          L.trY1 - L.trY0 - L.fs * 1.2f, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void Renderer::draw(const Analyzer& a, const Settings& s) {
    if (!rt_ && !createTarget()) return;
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const float dt = std::clamp((float)(now.QuadPart - lastFrame_.QuadPart) / (float)freq.QuadPart, 0.f, 0.25f);
    lastFrame_ = now;
    if (rt_->CheckWindowState() & D2D1_WINDOW_STATE_OCCLUDED) return;
    if (!bgValid_ || bgKey_ != bgKey(a, s)) buildBackground(a, s);

    const Layout L = layout(a, s);

    rt_->BeginDraw();
    if (bg_) rt_->DrawBitmap(bg_.get(), D2D1::RectF(0, 0, L.W, L.H), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    else rt_->Clear(rgb(kGlass));

    const int nb = a.bandCount();
    if (L.road) {
        drawRoad(a, s, L);
    } else {
        for (int b = 0; b < nb; ++b) {
            const float x = std::round(L.pad + b * (L.bw + L.gap));
            const float w = std::round(x + L.bw) - x;
            const int on = (int)std::lround(a.level[b] * L.rows);
            const int pk = peakRow(a.peak[b], L.rows, s.peakStyle);
            for (int r = 0; r < L.rows; ++r) {
                const bool isPeak = s.showPeaks && r == pk && a.peak[b] > 0.03f;
                if (r >= on && !isPeak) continue;
                const UINT32 c = byFrequency_ ? bandColour_[b] : rowColour_[r];
                const float y = L.specBot - (r + 1) * L.rowH;
                const float top = std::round(y + L.rowH * .18f), bot = std::round(y + L.rowH * .82f);
                lit(x, top, w, bot - top, c);
            }
        }
        if (s.showVu && !s.analogVu) {
            for (int ch = 0; ch < 2; ++ch) {
                const float y = std::round(L.vuY + ch * (L.vuRowH + 8.f));
                const int on = (int)std::lround(a.vu[ch] * L.segs);
                const int pk = peakRow(a.vuPeak[ch], L.segs, s.peakStyle);
                for (int i = 0; i < L.segs; ++i) {
                    if (i >= on && !(s.showPeaks && i == pk && a.vuPeak[ch] > 0.03f)) continue;
                    const float x = std::round(L.vuX + i * L.segW + L.segW * .12f);
                    const float x2 = std::round(L.vuX + i * L.segW + L.segW * .88f);
                    lit(x, y, x2 - x, std::round(L.vuRowH), vuColour_[i]);
                }
            }
        }
    }

    if (L.showMarquee) drawMarquee(L, dt);
    else mqScroll_ = false;
    drawToast(L, dt);

    if (L.showTrace || L.analog) {
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (L.showTrace) drawTrace(a, L);
        if (L.analog) drawNeedles(a, L);
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    }

    if (rt_->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) {
        bg_.reset();
        brush_.reset();
        roadSegs_.clear();
        vuSlats_.clear();
        rt_.reset();
        bgValid_ = false;
    }
}
