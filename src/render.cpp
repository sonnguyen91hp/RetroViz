#include "render.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace {
D2D1_COLOR_F rgb(UINT32 c, float a = 1.f) {
    return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a);
}
constexpr UINT32 kGlass = 0x040605;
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

Renderer::Layout Renderer::layout(const Analyzer& a, const Settings& s) const {
    Layout L{};
    D2D1_SIZE_F sz = rt_->GetSize();
    L.W = sz.width;
    L.H = sz.height;
    L.pad = std::max(16.f, L.W * 0.03f);
    L.fs = std::clamp(L.H * 0.022f, 11.f, 30.f);
    const float vuBlock = s.showVu ? L.H * 0.2f : 0.f;

    L.specTop = L.pad + L.fs * 1.8f;
    L.specBot = L.H - L.pad - L.fs * 1.8f - vuBlock;
    L.rows = std::clamp((int)std::lround((L.specBot - L.specTop) / (L.H / 48.f)), 14, 40);
    const int nb = a.bandCount();
    L.gap = std::max(2.f, L.W * 0.006f);
    L.bw = (L.W - 2 * L.pad - L.gap * (nb - 1)) / nb;
    L.rowH = (L.specBot - L.specTop) / L.rows;

    if (s.showVu) {
        L.vuX = L.pad + L.fs * 1.6f;
        L.vuW = L.W - L.pad - L.vuX;
        const float top = L.specBot + L.fs * 1.8f;
        L.vuY = top + L.fs * 1.4f;
        L.vuRowH = std::max(6.f, (L.H - L.pad - L.vuY - L.fs * 1.6f - 8.f) / 2.f);
        L.segs = L.W < 900 ? 30 : 50;
        L.segW = L.vuW / L.segs;
    }
    return L;
}

void Renderer::text(ID2D1RenderTarget* rt, const wchar_t* str, float x, float y, float w, DWRITE_TEXT_ALIGNMENT align) {
    font_->SetTextAlignment(align);
    rt->DrawText(str, (UINT32)wcslen(str), font_.get(), D2D1::RectF(x, y, x + w, y + fontSize_ * 1.5f), brush_.get());
}

void Renderer::buildBackground(const Analyzer& a, const Settings& s) {
    const Layout L = layout(a, s);
    if (!font_ || std::fabs(fontSize_ - L.fs) > 0.5f) {
        font_.reset();
        fontSize_ = L.fs;
        // Bahnschrift ships with Windows 10/11 and has the right DIN-style "silkscreen" look.
        dwrite_->CreateTextFormat(L"Bahnschrift", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                  DWRITE_FONT_STRETCH_SEMI_CONDENSED, fontSize_, L"en-us", font_.put());
        if (font_) font_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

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
    const D2D1_COLOR_F label = rgb(p.at(p.byFrequency ? 0.5f : 0.f), 0.55f);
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
    text(bt.get(), L"SPECTRUM", L.pad, L.pad, 400, DWRITE_TEXT_ALIGNMENT_LEADING);
    text(bt.get(), nb == 31 ? L"31-BAND  1/3 OCTAVE" : L"16-BAND  2/3 OCTAVE", L.W - L.pad - 400, L.pad, 400,
         DWRITE_TEXT_ALIGNMENT_TRAILING);
    const int every = std::max(1, (int)std::ceil(L.fs * 2.6f / (L.bw + L.gap)));
    for (int b = 0; b < nb; b += every) {
        const float cx = L.pad + b * (L.bw + L.gap) + L.bw / 2;
        text(bt.get(), a.bandLabel(b), cx - 60, L.specBot + L.fs * 0.35f, 120, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    if (s.showVu) {
        text(bt.get(), L"VU", L.pad, L.vuY - L.fs * 1.4f, 100, DWRITE_TEXT_ALIGNMENT_LEADING);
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

    bt->EndDraw();
    bg_.reset();
    bt->GetBitmap(bg_.put());
    bgValid_ = true;
    bgColour_ = s.palette;
    bgBands_ = nb;
    bgVu_ = s.showVu;
}

void Renderer::lit(float x, float y, float w, float h, UINT32 c) {
    // Cheap bloom: a faint larger block behind the bright one.
    const float g = std::max(2.f, std::min(w, h) * 0.35f);
    brush_->SetColor(rgb(c, 0.16f));
    rt_->FillRectangle(D2D1::RectF(x - g, y - g, x + w + g, y + h + g), brush_.get());
    brush_->SetColor(rgb(c));
    rt_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush_.get());
}

void Renderer::draw(const Analyzer& a, const Settings& s) {
    if (!rt_ && !createTarget()) return;
    if (rt_->CheckWindowState() & D2D1_WINDOW_STATE_OCCLUDED) return;
    if (!bgValid_ || bgColour_ != s.palette || bgBands_ != a.bandCount() || bgVu_ != s.showVu) buildBackground(a, s);

    const Layout L = layout(a, s);

    rt_->BeginDraw();
    if (bg_) rt_->DrawBitmap(bg_.get(), D2D1::RectF(0, 0, L.W, L.H), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    else rt_->Clear(rgb(kGlass));

    const int nb = a.bandCount();
    for (int b = 0; b < nb; ++b) {
        const float x = std::round(L.pad + b * (L.bw + L.gap));
        const float w = std::round(x + L.bw) - x;
        const int on = (int)std::lround(a.level[b] * L.rows);
        const int pk = std::min(L.rows - 1, (int)std::lround(a.peak[b] * L.rows));
        for (int r = 0; r < L.rows; ++r) {
            const bool isPeak = s.showPeaks && r == pk && a.peak[b] > 0.03f;
            if (r >= on && !isPeak) continue;
            const UINT32 c = byFrequency_ ? bandColour_[b] : rowColour_[r];
            const float y = L.specBot - (r + 1) * L.rowH;
            const float top = std::round(y + L.rowH * .18f), bot = std::round(y + L.rowH * .82f);
            lit(x, top, w, bot - top, c);
        }
    }

    if (s.showVu) {
        for (int ch = 0; ch < 2; ++ch) {
            const float y = std::round(L.vuY + ch * (L.vuRowH + 8.f));
            const int on = (int)std::lround(a.vu[ch] * L.segs);
            const int pk = std::min(L.segs - 1, (int)std::lround(a.vuPeak[ch] * L.segs));
            for (int i = 0; i < L.segs; ++i) {
                if (i >= on && !(s.showPeaks && i == pk && a.vuPeak[ch] > 0.03f)) continue;
                const UINT32 c = vuColour_[i];
                const float x = std::round(L.vuX + i * L.segW + L.segW * .12f);
                const float x2 = std::round(L.vuX + i * L.segW + L.segW * .88f);
                lit(x, y, x2 - x, std::round(L.vuRowH), c);
            }
        }
    }

    if (rt_->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) {
        bg_.reset();
        brush_.reset();
        rt_.reset();
        bgValid_ = false;
    }
}
