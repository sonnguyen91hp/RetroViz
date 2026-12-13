#include "render.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace {
D2D1_COLOR_F rgb(UINT32 c, float a = 1.f) {
    return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a);
}
constexpr UINT32 kGlass = 0x040605;
constexpr float kPi = 3.14159265f;
constexpr float kSweep = 48.f * kPi / 180.f;   // analog needle swings +/- 48 degrees from vertical

D2D1_POINT_2F onArc(const float cx, const float cy, float r, float pos) {
    const float th = -kSweep + 2.f * kSweep * std::clamp(pos, -0.05f, 1.1f);
    return D2D1::Point2F(cx + r * std::sin(th), cy - r * std::cos(th));
}

// Row of the peak dot, or -1 when hidden (flown off the top in fly-up mode).
int peakRow(float peak, int rows, int style) {
    int pk = (int)std::lround(peak * rows);
    if (pk >= rows) pk = style == 1 ? -1 : rows - 1;
    return pk;
}
}  // namespace

bool Renderer::init(HWND hwnd) {
    hwnd_ = hwnd;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.put()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.put()))))
        return false;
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
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);   // crisp LED blocks, and cheaper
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
           (unsigned)s.analogVu << 17 | (unsigned)s.compact << 18 | (unsigned)s.trace << 19;
}

// Vertical stack, top to bottom: [RHYTHM label, trace] gap [SPECTRUM label, bars, frequency labels]
// gap [VU]. Thin outer margins, generous gaps between sections.
Renderer::Layout Renderer::layout(const Analyzer& a, const Settings& s) const {
    Layout L{};
    D2D1_SIZE_F sz = rt_->GetSize();
    L.W = sz.width;
    L.H = sz.height;
    L.pad = std::max(16.f, L.W * 0.03f);              // left/right margin
    L.fs = std::clamp(L.H * 0.022f, 11.f, 30.f);
    L.lab = L.fs * 1.7f;                              // height of a section label row
    const float mV = std::max(10.f, L.H * 0.022f);    // top/bottom margin
    const float gapS = std::max(L.fs * 2.2f, L.H * 0.04f);   // empty space between sections

    const float top = mV, bottom = L.H - mV;

    // VU section, anchored to the bottom.
    float vuTop = bottom;
    if (s.showVu) {
        if (s.analogVu) {
            vuTop = bottom - L.H * 0.27f;
        } else {
            const float rowsH = L.H * 0.13f;
            vuTop = bottom - (L.lab + rowsH + L.lab);    // label, two LED rows, scale numbers
            L.vuY = vuTop + L.lab;
            L.vuRowH = std::max(6.f, (rowsH - 8.f) / 2.f);
        }
    }

    // Spectrum: label row above, frequency labels below.
    L.specBot = (s.showVu ? vuTop - gapS : bottom) - L.lab;
    const float fullTop = top + L.lab;
    L.specTop = fullTop;
    L.showTrace = false;
    if (s.compact) {
        const float full = L.specBot - fullTop;
        L.specTop = L.specBot - 0.7f * full;
        if (s.trace) {
            // The trace takes the freed space, with its own label row and a gap above the spectrum label.
            L.trX0 = L.pad;
            L.trX1 = L.W - L.pad - L.fs * 7.f;
            L.trY0 = top + L.lab;
            L.trY1 = L.specTop - L.lab - gapS;
            if (L.trY1 - L.trY0 > L.fs * 3.f) L.showTrace = true;
        }
    }
    L.rows = std::clamp((int)std::lround((L.specBot - L.specTop) / (L.H / 48.f)), 10, 40);
    const int nb = a.bandCount();
    L.gap = std::max(2.f, L.W * 0.006f);
    L.bw = (L.W - 2 * L.pad - L.gap * (nb - 1)) / nb;
    L.rowH = (L.specBot - L.specTop) / L.rows;

    L.segs = L.W < 900 ? 30 : 50;
    if (s.showVu && !s.analogVu) {
        L.vuX = L.pad + L.fs * 1.6f;
        L.vuW = L.W - L.pad - L.vuX;
        L.segW = L.vuW / L.segs;
    }
    if (s.showVu && s.analogVu) {
        const float gap = L.pad * 1.5f;
        float h = bottom - vuTop;
        float w = std::min(h * 1.75f, (L.W - 2 * L.pad - gap) / 2.f);
        h = std::min(h, w / 1.45f);
        const float total = 2 * w + gap, x0 = (L.W - total) / 2.f, y0 = vuTop + (bottom - vuTop - h) / 2.f;
        for (int c = 0; c < 2; ++c) {
            Meter& m = L.meter[c];
            m.x = x0 + c * (w + gap);
            m.y = y0;
            m.w = w;
            m.h = h;
            m.cx = m.x + w / 2.f;
            const float arcTop = m.y + h * 0.26f;
            m.R = std::min(h * 0.95f, (w * 0.40f) / std::sin(kSweep));
            m.cy = arcTop + m.R;
            m.clipBot = m.y + h * 0.82f;   // needle disappears under the hood strip
        }
    }
    return L;
}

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

// Backlit analog VU meter face: cream dial, black scale, red zone above 0 VU, PEAK lamp, dark hood.
void Renderer::meterFace(ID2D1RenderTarget* t, const Meter& m, int ch) {
    const float h = m.h, b = h * .035f;
    const D2D1_ROUNDED_RECT bezel = D2D1::RoundedRect(D2D1::RectF(m.x - b, m.y - b, m.x + m.w + b, m.y + h + b), b * 1.5f,
                                                      b * 1.5f);
    brush_->SetColor(rgb(0x0E0F10));
    t->FillRoundedRectangle(bezel, brush_.get());
    brush_->SetColor(rgb(0x3A3C40));
    t->DrawRoundedRectangle(bezel, brush_.get(), 1.5f);

    // Warm backlit dial
    D2D1_GRADIENT_STOP stops[3] = {{0.f, rgb(0xFFF3CF)}, {0.6f, rgb(0xF4D892)}, {1.f, rgb(0xC99A45)}};
    Com<ID2D1GradientStopCollection> coll;
    Com<ID2D1RadialGradientBrush> glow;
    t->CreateGradientStopCollection(stops, 3, coll.put());
    if (coll)
        t->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(m.cx, m.y + h * .55f),
                                                                         D2D1::Point2F(0, 0), m.w * .62f, h * .85f),
                                     coll.get(), glow.put());
    const D2D1_RECT_F face = D2D1::RectF(m.x, m.y, m.x + m.w, m.y + h);
    if (glow) t->FillRectangle(face, glow.get());
    else { brush_->SetColor(rgb(0xF4D892)); t->FillRectangle(face, brush_.get()); }

    // Scale arc and red zone
    const float R = m.R, ink = std::max(1.2f, h * 0.008f);
    const float zero = Analyzer::needlePosition(0.f);
    brush_->SetColor(rgb(0x1A1410));
    for (int i = 0; i < 60; ++i)
        t->DrawLine(onArc(m.cx, m.cy, R, zero * i / 60.f), onArc(m.cx, m.cy, R, zero * (i + 1) / 60.f), brush_.get(), ink);
    brush_->SetColor(rgb(0xC8201A));
    for (int i = 0; i < 20; ++i) {
        const float p0 = zero + (1.f - zero) * i / 20.f, p1 = zero + (1.f - zero) * (i + 1) / 20.f;
        t->DrawLine(onArc(m.cx, m.cy, R * 0.985f, p0), onArc(m.cx, m.cy, R * 0.985f, p1), brush_.get(), h * 0.035f);
    }

    // Ticks and numbers
    const float marks[] = {-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3};
    for (float db : marks) {
        const float p = Analyzer::needlePosition(db);
        const bool major = (db == -20 || db == -10 || db == -7 || db == -5 || db == -3 || db == 0 || db == 3);
        brush_->SetColor(rgb(db > 0 ? 0xC8201A : 0x1A1410));
        t->DrawLine(onArc(m.cx, m.cy, R, p), onArc(m.cx, m.cy, R * (major ? 1.085f : 1.05f), p), brush_.get(),
                    ink * (major ? 1.6f : 1.f));
        if (!major && m.w < 420) continue;
        wchar_t buf[8];
        swprintf(buf, 8, db > 0 ? L"+%.0f" : db < 0 ? L"−%.0f" : L"%.0f", std::fabs(db));
        const D2D1_POINT_2F q = onArc(m.cx, m.cy, R * 1.17f, p);
        textF(t, meterFont_.get(), buf, q.x - 40, q.y - h * .06f, 80, h * .12f, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    brush_->SetColor(rgb(0x1A1410));
    for (float db : {-18.f, -16.f, -14.f, -12.f})
        t->DrawLine(onArc(m.cx, m.cy, R, Analyzer::needlePosition(db)),
                    onArc(m.cx, m.cy, R * 1.04f, Analyzer::needlePosition(db)), brush_.get(), ink);

    // "VU" legend
    brush_->SetColor(rgb(0x2A2018));
    textF(t, vuFont_.get(), L"VU", m.cx - h, m.y + h * .50f, 2 * h, h * .2f, DWRITE_TEXT_ALIGNMENT_CENTER);

    // PEAK lamp (unlit)
    brush_->SetColor(rgb(0x5A1410));
    t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(m.x + m.w * .86f, m.y + h * .68f), h * .035f, h * .035f), brush_.get());
    brush_->SetColor(rgb(0x2A2018));
    textF(t, meterFont_.get(), L"PEAK", m.x + m.w * .86f - 50, m.y + h * .725f, 100, h * .09f,
          DWRITE_TEXT_ALIGNMENT_CENTER);

    // Hood strip at the bottom, hiding the needle pivot
    brush_->SetColor(rgb(0x141516));
    t->FillRectangle(D2D1::RectF(m.x, m.clipBot, m.x + m.w, m.y + h), brush_.get());
    brush_->SetColor(rgb(0xBDB6A6));
    textF(t, meterFont_.get(), ch ? L"RIGHT" : L"LEFT", m.x, m.clipBot, m.w, m.y + h - m.clipBot,
          DWRITE_TEXT_ALIGNMENT_CENTER);
}

void Renderer::buildBackground(const Analyzer& a, const Settings& s) {
    const Layout L = layout(a, s);
    if (!font_ || std::fabs(fontSize_ - L.fs) > 0.5f) {
        fontSize_ = L.fs;
        makeFont(dwrite_.get(), font_, fontSize_, DWRITE_FONT_WEIGHT_SEMI_BOLD, false);
    }
    if (s.showVu && s.analogVu) {
        makeFont(dwrite_.get(), meterFont_, L.meter[0].h * 0.075f, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
        makeFont(dwrite_.get(), vuFont_, L.meter[0].h * 0.17f, DWRITE_FONT_WEIGHT_BOLD, true);
    }
    if (L.showTrace)
        makeFont(dwrite_.get(), bpmFont_, std::min(L.trY1 - L.trY0, L.fs * 6.f) * 0.6f, DWRITE_FONT_WEIGHT_BOLD, true);

    Com<ID2D1BitmapRenderTarget> bt;
    if (FAILED(rt_->CreateCompatibleRenderTarget(bt.put()))) return;
    bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    bt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    const Palette& p = activePalette(s);
    const int nb = a.bandCount();
    byFrequency_ = p.byFrequency;
    rowColour_.resize(L.rows);
    for (int r = 0; r < L.rows; ++r) rowColour_[r] = p.at((float)r / L.rows);
    bandColour_.resize(nb);
    for (int b = 0; b < nb; ++b) bandColour_[b] = p.at(nb > 1 ? (float)b / (nb - 1) : 0.f);
    vuColour_.resize(L.segs);
    for (int i = 0; i < L.segs; ++i) {
        // Stepped height palettes keep the real-meter zones: warning from -5 VU, red from 0 VU.
        const float f = (float)i / L.segs;
        const float vf = (p.byFrequency || p.blend) ? f
                         : f >= Analyzer::vuPosition(0.f) ? 0.9f : f >= Analyzer::vuPosition(-5.f) ? 0.75f : 0.f;
        vuColour_[i] = p.at(vf);
    }
    traceColour_ = p.at(p.byFrequency ? 0.5f : 0.f);
    const D2D1_COLOR_F label = rgb(traceColour_, 0.55f);
    auto ghost = [&](UINT32 c) { return rgb(c, 0.075f); };

    bt->BeginDraw();
    bt->Clear(rgb(kGlass));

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

    // Labels
    brush_->SetColor(label);
    if (L.showTrace) text(bt.get(), L"RHYTHM", L.pad, L.trY0 - L.lab, 400, DWRITE_TEXT_ALIGNMENT_LEADING);
    text(bt.get(), L"SPECTRUM", L.pad, L.specTop - L.lab, 400, DWRITE_TEXT_ALIGNMENT_LEADING);
    text(bt.get(), nb == 31 ? L"31-BAND  1/3 OCTAVE" : L"16-BAND  2/3 OCTAVE", L.W - L.pad - 400,
         L.specTop - L.lab, 400, DWRITE_TEXT_ALIGNMENT_TRAILING);
    const int every = std::max(1, (int)std::ceil(L.fs * 2.6f / (L.bw + L.gap)));
    for (int b = 0; b < nb; b += every) {
        const float cx = L.pad + b * (L.bw + L.gap) + L.bw / 2;
        text(bt.get(), a.bandLabel(b), cx - 60, L.specBot + L.fs * 0.35f, 120, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // Rhythm trace: monitor-style grid and BPM legend
    if (L.showTrace) {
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

    if (s.showVu && !s.analogVu) {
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

    if (s.showVu && s.analogVu) {
        bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int c = 0; c < 2; ++c) meterFace(bt.get(), L.meter[c], c);
        bt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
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
    const float w = L.trX1 - L.trX0, base = L.trY1 - (L.trY1 - L.trY0) * 0.15f, amp = (L.trY1 - L.trY0) * 0.8f;
    const float lw = std::max(1.5f, L.H * 0.0025f);
    auto pt = [&](int i) { return D2D1::Point2F(L.trX0 + w * i / (N - 1), base - a.trace[i] * amp); };
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < N - 1; ++i) {
            const int ahead = (i - head + N) % N;   // how far in front of the write head
            if (ahead < gapN) continue;
            const float fresh = (float)ahead / N;   // ~1 = just written, ~0 = about to be erased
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

void Renderer::drawNeedles(const Analyzer& a, const Layout& L) {
    for (int c = 0; c < 2; ++c) {
        const Meter& m = L.meter[c];
        if (a.peakLamp[c]) {
            const D2D1_POINT_2F lc = D2D1::Point2F(m.x + m.w * .86f, m.y + m.h * .68f);
            brush_->SetColor(rgb(0xFF2A1A, 0.35f));
            rt_->FillEllipse(D2D1::Ellipse(lc, m.h * .07f, m.h * .07f), brush_.get());
            brush_->SetColor(rgb(0xFF3B2F));
            rt_->FillEllipse(D2D1::Ellipse(lc, m.h * .035f, m.h * .035f), brush_.get());
        }
        rt_->PushAxisAlignedClip(D2D1::RectF(m.x, m.y, m.x + m.w, m.clipBot), D2D1_ANTIALIAS_MODE_ALIASED);
        const D2D1_POINT_2F tip = onArc(m.cx, m.cy, m.R * 1.06f, a.needle[c]);
        const D2D1_POINT_2F piv = D2D1::Point2F(m.cx, m.cy);
        const float off = m.h * 0.018f, lw = std::max(1.5f, m.h * 0.012f);
        brush_->SetColor(rgb(0x000000, 0.22f));   // shadow on the dial
        rt_->DrawLine(D2D1::Point2F(piv.x + off, piv.y + off), D2D1::Point2F(tip.x + off, tip.y + off), brush_.get(), lw);
        brush_->SetColor(rgb(0x141010));
        rt_->DrawLine(piv, tip, brush_.get(), lw);
        rt_->PopAxisAlignedClip();
    }
}

void Renderer::draw(const Analyzer& a, const Settings& s) {
    if (!rt_ && !createTarget()) return;
    if (rt_->CheckWindowState() & D2D1_WINDOW_STATE_OCCLUDED) return;
    if (!bgValid_ || bgKey_ != bgKey(a, s)) buildBackground(a, s);

    const Layout L = layout(a, s);

    rt_->BeginDraw();
    if (bg_) rt_->DrawBitmap(bg_.get(), D2D1::RectF(0, 0, L.W, L.H), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    else rt_->Clear(rgb(kGlass));

    const int nb = a.bandCount();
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
                const UINT32 c = vuColour_[i];
                const float x = std::round(L.vuX + i * L.segW + L.segW * .12f);
                const float x2 = std::round(L.vuX + i * L.segW + L.segW * .88f);
                lit(x, y, x2 - x, std::round(L.vuRowH), c);
            }
        }
    }

    if (L.showTrace || (s.showVu && s.analogVu)) {
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (L.showTrace) drawTrace(a, L);
        if (s.showVu && s.analogVu) drawNeedles(a, L);
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    }

    if (rt_->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) {
        bg_.reset();
        brush_.reset();
        rt_.reset();
        bgValid_ = false;
    }
}
