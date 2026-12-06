#include "PaintPopups.h"
#include "DpiLayout.h"
#include "Theme2026.h"
#include "UiLang.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <commctrl.h>
#include <windowsx.h>

namespace pixpeek::ui {

namespace {

// Clamps popup rect cleanly inside nearest monitor work area
POINT ClampPopupPos(POINT anchor, int w, int h) {
    HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    RECT wa{ 0, 0, 1920, 1080 };
    if (GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;
    int x = std::clamp<int>(anchor.x, wa.left + 4, std::max<int>(wa.left + 4, wa.right - w - 4));
    int y = std::clamp<int>(anchor.y, wa.top + 4, std::max<int>(wa.top + 4, wa.bottom - h - 4));
    return { x, y };
}

void HsvToRgb(float hDeg, float s01, float v01, uint8_t& r, uint8_t& g, uint8_t& b) noexcept {
    float h = std::fmod(std::fmod(hDeg, 360.0f) + 360.0f, 360.0f);
    float c = v01 * s01;
    float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    float m = v01 - c;
    float rf = 0, gf = 0, bf = 0;
    if (h < 60)       { rf = c; gf = x; bf = 0; }
    else if (h < 120) { rf = x; gf = c; bf = 0; }
    else if (h < 180) { rf = 0; gf = c; bf = x; }
    else if (h < 240) { rf = 0; gf = x; bf = c; }
    else if (h < 300) { rf = x; gf = 0; bf = c; }
    else              { rf = c; gf = 0; bf = x; }
    r = static_cast<uint8_t>(std::clamp((rf + m) * 255.0f + 0.5f, 0.0f, 255.0f));
    g = static_cast<uint8_t>(std::clamp((gf + m) * 255.0f + 0.5f, 0.0f, 255.0f));
    b = static_cast<uint8_t>(std::clamp((bf + m) * 255.0f + 0.5f, 0.0f, 255.0f));
}

void RgbToHsv(uint8_t r, uint8_t g, uint8_t b, float& hDeg, float& s01, float& v01) noexcept {
    float rf = r / 255.0f, gf = g / 255.0f, bf = b / 255.0f;
    float cmax = std::max({ rf, gf, bf });
    float cmin = std::min({ rf, gf, bf });
    float d = cmax - cmin;
    v01 = cmax;
    s01 = (cmax > 1e-6f) ? (d / cmax) : 0.0f;
    if (d < 1e-6f) hDeg = 0.0f;
    else if (cmax == rf) hDeg = 60.0f * std::fmod(((gf - bf) / d), 6.0f);
    else if (cmax == gf) hDeg = 60.0f * (((bf - rf) / d) + 2.0f);
    else                 hDeg = 60.0f * (((rf - gf) / d) + 4.0f);
    if (hDeg < 0.0f) hDeg += 360.0f;
}

// Creates Screenshot 11's exact teardrop cursor: rounded drop with sharp bottom-left point,
// crisp white outline + dark subtle halo, filled with the live sampled RGB color!
HCURSOR CreateTeardropColorCursor(uint32_t rgb) {
    const int sz = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = sz;
    bi.bV5Height = -sz;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    if (hdc) ReleaseDC(nullptr, hdc);
    if (!hColor || !bits) {
        if (hColor) DeleteObject(hColor);
        return LoadCursorW(nullptr, IDC_CROSS);
    }

    auto* px = static_cast<uint8_t*>(bits);
    std::memset(px, 0, sz * sz * 4);
    const int stride = sz * 4;
    uint8_t fr = static_cast<uint8_t>((rgb >> 16) & 0xFF);
    uint8_t fg = static_cast<uint8_t>((rgb >> 8) & 0xFF);
    uint8_t fb = static_cast<uint8_t>(rgb & 0xFF);

    // Teardrop geometry: circle centered at (16, 15) radius 9.5, extended cleanly to sharp bottom-left tip (6.5, 24.5)
    // Exact SDF of a teardrop = union of circle and bottom-left quadrant box bounded by tangent!
    auto teardropSdf = [](float x, float y) -> float {
        const float cx = 16.5f, cy = 14.5f, r = 9.2f;
        float dx = x - cx, dy = y - cy;
        if (dx <= 0.0f && dy >= 0.0f) {
            // Sharp bottom-left corner at (cx - r, cy + r) = (7.3, 23.7)
            float qx = std::max(-dx - r, 0.0f);
            float qy = std::max(dy - r, 0.0f);
            float outside = std::sqrt(qx * qx + qy * qy);
            float inside = std::min(std::max(-dx - r, dy - r), 0.0f);
            return outside + inside;
        }
        return std::sqrt(dx * dx + dy * dy) - r;
    };

    for (int y = 0; y < sz; ++y) {
        for (int x = 0; x < sz; ++x) {
            float d = teardropSdf(x + 0.5f, y + 0.5f);
            uint8_t* p = px + y * stride + x * 4;
            if (d < -1.2f) {
                // Solid live-sampled fill color
                p[0] = fb; p[1] = fg; p[2] = fr; p[3] = 255;
            } else if (d < 0.7f) {
                // Crisp white border
                float a = std::clamp(1.0f - std::max(0.0f, d - 0.0f), 0.0f, 1.0f);
                p[0] = 255; p[1] = 255; p[2] = 255; p[3] = static_cast<uint8_t>(a * 255.0f + 0.5f);
            } else if (d < 1.9f) {
                // Subtle dark outer halo so white border pops on white backgrounds too
                float a = std::clamp((1.9f - d) / 1.2f, 0.0f, 1.0f) * 0.85f;
                p[0] = 16; p[1] = 18; p[2] = 24; p[3] = static_cast<uint8_t>(a * 255.0f + 0.5f);
            }
        }
    }

    HBITMAP hMask = CreateBitmap(sz, sz, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = FALSE;
    ii.xHotspot = 7;  // Exact bottom-left pointed tip!
    ii.yHotspot = 24;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HCURSOR cur = CreateIconIndirect(&ii);
    DeleteObject(hColor);
    DeleteObject(hMask);
    return cur ? cur : LoadCursorW(nullptr, IDC_CROSS);
}

void RunPopupLoop(HWND popup, bool& doneFlag) {
    MSG msg;
    while (!doneFlag && IsWindow(popup) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            doneFlag = true;
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

// ---------- Progressive Non-Linear Size Mapping + Delta Slider Helper ----------
struct ProgSeg { float t0, t1; int v0, v1, step; };

int ProgFracToVal(float f, int maxVal) noexcept {
    f = std::clamp(f, 0.0f, 1.0f);
    if (maxVal >= 5000) {
        static constexpr ProgSeg kSegs[] = {
            { 0.00f, 0.25f,    1,   50,   1 },
            { 0.25f, 0.50f,   50,  250,   5 },
            { 0.50f, 0.72f,  250, 1000,  25 },
            { 0.72f, 1.00f, 1000, 5000, 100 }
        };
        for (const auto& s : kSegs) {
            if (f <= s.t1 || s.t1 >= 1.0f) {
                float u = std::clamp((f - s.t0) / std::max(0.0001f, s.t1 - s.t0), 0.0f, 1.0f);
                int raw = s.v0 + static_cast<int>(std::lround(u * (s.v1 - s.v0)));
                if (s.step > 1) raw = ((raw + s.step / 2) / s.step) * s.step;
                return std::clamp(raw, 1, 5000);
            }
        }
        return 5000;
    }
    if (maxVal >= 1000) {
        static constexpr ProgSeg kSegs[] = {
            { 0.00f, 0.30f,   1,   60,  1 },
            { 0.30f, 0.60f,  60,  240,  5 },
            { 0.60f, 0.82f, 240,  500, 10 },
            { 0.82f, 1.00f, 500, 1000, 25 }
        };
        for (const auto& s : kSegs) {
            if (f <= s.t1 || s.t1 >= 1.0f) {
                float u = std::clamp((f - s.t0) / std::max(0.0001f, s.t1 - s.t0), 0.0f, 1.0f);
                int raw = s.v0 + static_cast<int>(std::lround(u * (s.v1 - s.v0)));
                if (s.step > 1) raw = ((raw + s.step / 2) / s.step) * s.step;
                return std::clamp(raw, 1, 1000);
            }
        }
        return 1000;
    }
    return std::clamp(1 + static_cast<int>(std::lround(f * (maxVal - 1))), 1, maxVal);
}

float ProgValToFrac(int val, int maxVal) noexcept {
    val = std::clamp(val, 1, maxVal);
    if (maxVal >= 5000) {
        static constexpr ProgSeg kSegs[] = {
            { 0.00f, 0.25f,    1,   50,   1 },
            { 0.25f, 0.50f,   50,  250,   5 },
            { 0.50f, 0.72f,  250, 1000,  25 },
            { 0.72f, 1.00f, 1000, 5000, 100 }
        };
        for (const auto& s : kSegs) {
            if (val <= s.v1) {
                float u = static_cast<float>(val - s.v0) / std::max(1, s.v1 - s.v0);
                return s.t0 + u * (s.t1 - s.t0);
            }
        }
        return 1.0f;
    }
    if (maxVal >= 1000) {
        static constexpr ProgSeg kSegs[] = {
            { 0.00f, 0.30f,   1,   60,  1 },
            { 0.30f, 0.60f,  60,  240,  5 },
            { 0.60f, 0.82f, 240,  500, 10 },
            { 0.82f, 1.00f, 500, 1000, 25 }
        };
        for (const auto& s : kSegs) {
            if (val <= s.v1) {
                float u = static_cast<float>(val - s.v0) / std::max(1, s.v1 - s.v0);
                return s.t0 + u * (s.t1 - s.t0);
            }
        }
        return 1.0f;
    }
    return static_cast<float>(val - 1) / std::max(1, maxVal - 1);
}

// Draws dark slider track + blue delta segment from refFrac (last used) to curFrac + matching knob
void DrawDeltaSliderTrack(uint8_t* dib, int w, int h, int stride,
                          const RECT& tr, float curFrac, float refFrac, bool changed,
                          float knobR, uint32_t knobBg, const ui26::Palette& pal) noexcept {
    curFrac = std::clamp(curFrac, 0.0f, 1.0f);
    refFrac = std::clamp(refFrac, 0.0f, 1.0f);
    float tw = static_cast<float>(std::max<LONG>(1, tr.right - tr.left));
    float th = static_cast<float>(std::max<LONG>(2, tr.bottom - tr.top));
    float rad = th * 0.5f;
    ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(tr.left), static_cast<float>(tr.top), tw, th, rad, pal.chipBorder);
    if (changed) {
        float a = std::min(refFrac, curFrac);
        float b = std::max(refFrac, curFrac);
        float segX = tr.left + tw * a;
        float segW = std::max(th, tw * (b - a));
        ui26::FillRoundedRectAA(dib, w, h, stride, segX, static_cast<float>(tr.top), segW, th, rad, pal.accentTop);
    }
    float kx = tr.left + tw * curFrac;
    float ky = (tr.top + tr.bottom) * 0.5f;
    if (changed) {
        ui26::DrawCircleAA(dib, w, h, stride, kx, ky, knobR, 0.0f, true, pal.accentTop);
        ui26::DrawCircleAA(dib, w, h, stride, kx, ky, knobR, 1.8f, false, 0xFFFFFFFFu);
    } else {
        ui26::DrawCircleAA(dib, w, h, stride, kx, ky, knobR, 0.0f, true, knobBg);
        ui26::DrawCircleAA(dib, w, h, stride, kx, ky, knobR, 2.0f, false, pal.textSecondary);
    }
}

// ---------- 1. Floating Slider Popover (Screenshot 2) ----------
struct SliderPopCtx {
    int minVal = 1, maxVal = 100, val = 50, refVal = 50;
    bool progressive = false;
    bool dark = true;
    bool dragging = false;
    bool done = false;
    bool committed = false;
    RECT trackRc{};
    std::function<void(int)> onLive;
};

LRESULT CALLBACK SliderPopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<SliderPopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<SliderPopCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto valToF = [&](int v) -> float {
        if (ctx->progressive) return ProgValToFrac(v, ctx->maxVal);
        return (ctx->maxVal > ctx->minVal) ? static_cast<float>(v - ctx->minVal) / (ctx->maxVal - ctx->minVal) : 0.0f;
    };

    auto updateFromX = [&](int x) {
        int span = std::max<int>(1, ctx->trackRc.right - ctx->trackRc.left);
        float f = std::clamp(static_cast<float>(x - ctx->trackRc.left) / span, 0.0f, 1.0f);
        int nv = ctx->progressive
            ? ProgFracToVal(f, ctx->maxVal)
            : (ctx->minVal + static_cast<int>(f * (ctx->maxVal - ctx->minVal) + 0.5f));
        nv = std::clamp(nv, ctx->minVal, ctx->maxVal);
        if (nv != ctx->val) {
            ctx->val = nv;
            ctx->committed = true;
            if (ctx->onLive) ctx->onLive(nv);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    };

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) { ctx->done = true; DestroyWindow(hwnd); }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        auto pal = ui26::GetPalette(ctx->dark);
        UINT dpi = DpiLayout::GetWindowDpi(hwnd);

        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h; bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ ob = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            int stride = w * 4;
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f, 1.0f, pal.borderSubtle);

            int padX = DpiLayout::Scale(18, dpi);
            int th = DpiLayout::Scale(4, dpi);
            int ty = (h - th) / 2;
            ctx->trackRc = { padX, ty, w - padX, ty + th };
            float curF = valToF(ctx->val);
            float refF = valToF(ctx->refVal);
            DrawDeltaSliderTrack(dib, w, h, stride, ctx->trackRc, curF, refF, ctx->val != ctx->refVal,
                                 static_cast<float>(DpiLayout::Scale(7, dpi)), pal.popupBg, pal);

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        ctx->dragging = true;
        SetCapture(hwnd);
        updateFromX(GET_X_LPARAM(lParam));
        return 0;
    case WM_MOUSEMOVE:
        if (ctx->dragging) updateFromX(GET_X_LPARAM(lParam));
        return 0;
    case WM_LBUTTONUP:
        if (ctx->dragging) { ctx->dragging = false; ReleaseCapture(); }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------- 2. Full Brush Settings Popup (Screenshots 3, 4, 5) ----------
struct BrushPreset {
    int size;
    int softness;
    BrushShape shape;
    RECT rc{};
};

struct BrushPopCtx {
    PaintState* st = nullptr;
    bool dark = true;
    bool done = false;
    std::function<void()> onLive;

    RECT rcSizeTrack{}, rcSoftTrack{}, rcStepTrack{};
    RECT rcSizeVal{}, rcSoftVal{}, rcStepVal{};
    RECT rcDabBox{}, rcWheelBox{}, rcWaveBox{};
    std::vector<BrushPreset> presets;
    int dragWhat = 0; // 1=size, 2=soft, 3=step, 4=wheelAngle, 5=wheelRound
    HWND inlineEdit = nullptr;
    int inlineEditField = 0; // 1=size, 2=soft, 3=step
    HFONT font = nullptr, fontBold = nullptr, fontSmall = nullptr;
    HBRUSH editBgBrush = nullptr;
};

LRESULT CALLBACK BrushPopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<BrushPopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<BrushPopCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto commitInlineEdit = [&]() {
        if (!ctx->inlineEdit || !IsWindow(ctx->inlineEdit)) return;
        wchar_t buf[32]{};
        GetWindowTextW(ctx->inlineEdit, buf, 32);
        try {
            int v = std::stoi(buf);
            if (ctx->inlineEditField == 1) ctx->st->brushSize = std::clamp(v, 1, 5000);
            else if (ctx->inlineEditField == 2) ctx->st->softness = std::clamp(v, 0, 100);
            else if (ctx->inlineEditField == 3) ctx->st->spacing = std::clamp(v, 1, 200);
            if (ctx->onLive) ctx->onLive();
        } catch (...) {}
        DestroyWindow(ctx->inlineEdit);
        ctx->inlineEdit = nullptr;
        ctx->inlineEditField = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
    };

    auto openInlineEdit = [&](int field, const RECT& r, int curVal) {
        commitInlineEdit();
        ctx->inlineEditField = field;
        std::wstring s = std::to_wstring(curVal);
        int boxH = static_cast<int>(r.bottom - r.top);
        int textH = 14;
        if (HDC hdc = GetDC(hwnd)) {
            HFONT oldF = static_cast<HFONT>(SelectObject(hdc, ctx->font));
            TEXTMETRICW tm{};
            if (GetTextMetricsW(hdc, &tm) && tm.tmHeight > 0) textH = tm.tmHeight;
            SelectObject(hdc, oldF);
            ReleaseDC(hwnd, hdc);
        }
        int eh = std::min(std::max(12, boxH), textH + 1);
        int ey = r.top + (boxH - eh) / 2;
        ctx->inlineEdit = CreateWindowExW(
            0, L"Edit", s.c_str(),
            WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL,
            r.left, ey, r.right - r.left, eh,
            hwnd, reinterpret_cast<HMENU>(7001), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(ctx->inlineEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->font), TRUE);
        SendMessageW(ctx->inlineEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        InvalidateRect(hwnd, nullptr, FALSE);
        SetFocus(ctx->inlineEdit);
        SendMessageW(ctx->inlineEdit, EM_SETSEL, 0, -1);
    };

    auto applyDrag = [&](int x, int y) {
        auto frac = [&](const RECT& r) {
            return std::clamp(static_cast<float>(x - r.left) / std::max<int>(1, r.right - r.left), 0.0f, 1.0f);
        };
        if (ctx->dragWhat == 1) {
            // Progressive step curve 1..5000 (step 1 -> 5 -> 25 -> 100)
            float f = frac(ctx->rcSizeTrack);
            ctx->st->brushSize = ProgFracToVal(f, 5000);
        } else if (ctx->dragWhat == 2) {
            ctx->st->softness = std::clamp(static_cast<int>(frac(ctx->rcSoftTrack) * 100.0f + 0.5f), 0, 100);
        } else if (ctx->dragWhat == 3) {
            ctx->st->spacing = std::clamp(1 + static_cast<int>(frac(ctx->rcStepTrack) * 199.0f + 0.5f), 1, 200);
        } else if (ctx->dragWhat == 4) {
            float cx = (ctx->rcWheelBox.left + ctx->rcWheelBox.right) * 0.5f;
            float cy = (ctx->rcWheelBox.top + ctx->rcWheelBox.bottom) * 0.5f;
            float rMax = std::min(ctx->rcWheelBox.right - ctx->rcWheelBox.left, ctx->rcWheelBox.bottom - ctx->rcWheelBox.top) * 0.40f;
            float ang = std::atan2(y - cy, x - cx) * (180.0f / 3.14159265f);
            if (ang < 0.0f) ang += 360.0f;
            ctx->st->angleDeg = static_cast<int>(ang + 0.5f) % 360;
            float dist = std::hypot(x - cx, y - cy);
            if (dist < rMax * 0.85f) {
                ctx->st->roundness = std::clamp(static_cast<int>((dist / rMax) * 100.0f), 15, 100);
            } else {
                ctx->st->roundness = 100;
            }
        }
        if (ctx->onLive) ctx->onLive();
        InvalidateRect(hwnd, nullptr, FALSE);
    };

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) {
            commitInlineEdit();
            ctx->done = true;
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CTLCOLOREDIT: {
        auto pal = ui26::GetPalette(ctx->dark);
        HDC ehdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(ehdc, ui26::ArgbToColorRef(pal.textPrimary));
        SetBkColor(ehdc, ui26::ArgbToColorRef(pal.chipFill));
        return reinterpret_cast<INT_PTR>(ctx->editBgBrush);
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == 7001 && HIWORD(wParam) == EN_KILLFOCUS) {
            commitInlineEdit();
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        auto pal = ui26::GetPalette(ctx->dark);
        UINT dpi = DpiLayout::GetWindowDpi(hwnd);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h; bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ ob = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            int stride = w * 4;
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f, 1.0f, pal.borderSubtle);

            int pad = S(12);
            int leftW = S(186);
            int rightX = pad + leftW + S(10);
            int rightW = w - rightX - pad;

            // Top-left card: Размер + Мягкость
            int c1H = S(108);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(pad), static_cast<float>(pad),
                                    static_cast<float>(leftW), static_cast<float>(c1H), 6.0f, pal.titleBg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(pad), static_cast<float>(pad),
                                      static_cast<float>(leftW), static_cast<float>(c1H), 6.0f, 1.0f, pal.divider);

            // Mid-left card: Шаг
            int c2Y = pad + c1H + S(8);
            int c2H = S(58);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(pad), static_cast<float>(c2Y),
                                    static_cast<float>(leftW), static_cast<float>(c2H), 6.0f, pal.titleBg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(pad), static_cast<float>(c2Y),
                                      static_cast<float>(leftW), static_cast<float>(c2H), 6.0f, 1.0f, pal.divider);

            // Top-right boxes: Live Dab Preview + Angle/Roundness Wheel
            int halfRW = (rightW - S(8)) / 2;
            ctx->rcDabBox = { rightX, pad, rightX + halfRW, pad + c1H };
            ctx->rcWheelBox = { rightX + halfRW + S(8), pad, rightX + rightW, pad + c1H };
            PaintEngine::RenderDabPreview(dib, w, h, stride, ctx->rcDabBox, *ctx->st, pal.checkerA, pal.checkerB);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcDabBox.left), static_cast<float>(ctx->rcDabBox.top),
                                      static_cast<float>(halfRW), static_cast<float>(c1H), 4.0f, 1.0f, pal.divider);

            // Angle/Roundness Wheel (exact match to Screenshots 3, 4, 5!)
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcWheelBox.left), static_cast<float>(ctx->rcWheelBox.top),
                                    static_cast<float>(ctx->rcWheelBox.right - ctx->rcWheelBox.left), static_cast<float>(c1H), 4.0f, pal.titleBg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcWheelBox.left), static_cast<float>(ctx->rcWheelBox.top),
                                      static_cast<float>(ctx->rcWheelBox.right - ctx->rcWheelBox.left), static_cast<float>(c1H), 4.0f, 1.0f, pal.divider);
            float wcx = (ctx->rcWheelBox.left + ctx->rcWheelBox.right) * 0.5f;
            float wcy = (ctx->rcWheelBox.top + ctx->rcWheelBox.bottom) * 0.5f;
            float wr = std::min<int>(static_cast<int>(ctx->rcWheelBox.right - ctx->rcWheelBox.left), c1H) * 0.36f;
            ui26::DrawLineAA(dib, w, h, stride, wcx - wr - 3, wcy, wcx + wr + 3, wcy, 1.0f, pal.divider);
            ui26::DrawLineAA(dib, w, h, stride, wcx, wcy - wr - 3, wcx, wcy + wr + 3, 1.0f, pal.divider);
            ui26::DrawCircleAA(dib, w, h, stride, wcx, wcy, wr, 1.4f, false, pal.textMuted);
            float radA = ctx->st->angleDeg * (3.14159265f / 180.0f);
            float ax = wcx + std::cos(radA) * (wr + 4.0f);
            float ay = wcy + std::sin(radA) * (wr + 4.0f);
            ui26::DrawCircleAA(dib, w, h, stride, ax, ay, 3.2f, 0.0f, true, pal.accentText);
            float ry = wr * (ctx->st->roundness / 100.0f);
            ui26::DrawCircleAA(dib, w, h, stride, wcx, wcy - ry, 3.5f, 0.0f, true, pal.textSecondary);
            ui26::DrawCircleAA(dib, w, h, stride, wcx, wcy + ry, 3.5f, 0.0f, true, pal.textSecondary);

            // Mid-right wide box: Live Wavy Stroke Preview (showing Шаг/Spacing!)
            ctx->rcWaveBox = { rightX, c2Y, rightX + rightW, c2Y + c2H };
            PaintEngine::RenderWavyStrokePreview(dib, w, h, stride, ctx->rcWaveBox, *ctx->st, pal.checkerA, pal.checkerB);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcWaveBox.left), static_cast<float>(ctx->rcWaveBox.top),
                                      static_cast<float>(rightW), static_cast<float>(c2H), 4.0f, 1.0f, pal.divider);

            // Sliders inside Left Cards (with blue delta highlight from last-used values!)
            auto drawSliderRow = [&](int rx, int ry, int rw, const wchar_t* lbl, const std::wstring& valStr,
                                     float frac01, float refFrac01, bool changed, RECT& outTrack, RECT& outVal) {
                int tx0 = rx + S(10), tx1 = rx + rw - S(10);
                int ty = ry + S(28);
                outTrack = { tx0, ty, tx1, ty + S(4) };
                outVal = { tx1 - S(58), ry + S(4), tx1, ry + S(22) };
                DrawDeltaSliderTrack(dib, w, h, stride, outTrack, frac01, refFrac01, changed,
                                     static_cast<float>(S(6)), pal.titleBg, pal);

                SetBkMode(mem, TRANSPARENT);
                HFONT of = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                RECT lr{ tx0, ry + S(4), tx1 - S(58), ry + S(22) };
                DrawTextW(mem, lbl, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                ui26::FillRoundedRectAA(dib, w, h, stride,
                                        static_cast<float>(outVal.left), static_cast<float>(outVal.top),
                                        static_cast<float>(outVal.right - outVal.left), static_cast<float>(outVal.bottom - outVal.top),
                                        4.0f, pal.chipFill);
                ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                          static_cast<float>(outVal.left), static_cast<float>(outVal.top),
                                          static_cast<float>(outVal.right - outVal.left), static_cast<float>(outVal.bottom - outVal.top),
                                          4.0f, 1.0f, pal.chipBorder);
                SelectObject(mem, ctx->font);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                RECT trVal{ outVal.left + 2, outVal.top, outVal.right - 4, outVal.bottom };
                DrawTextW(mem, valStr.c_str(), -1, &trVal, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                SelectObject(mem, of);
            };

            drawSliderRow(pad, pad + S(4), leftW, i18n::Tr(L"Размер", L"Size"), std::to_wstring(ctx->st->brushSize) + L"px",
                          ProgValToFrac(ctx->st->brushSize, 5000), ProgValToFrac(ctx->st->lastUsed.brushSize, 5000),
                          ctx->st->brushSize != ctx->st->lastUsed.brushSize, ctx->rcSizeTrack, ctx->rcSizeVal);
            drawSliderRow(pad, pad + S(54), leftW, i18n::Tr(L"Мягкость", L"Softness"), std::to_wstring(ctx->st->softness) + L"%",
                          ctx->st->softness / 100.0f, ctx->st->lastUsed.softness / 100.0f,
                          ctx->st->softness != ctx->st->lastUsed.softness, ctx->rcSoftTrack, ctx->rcSoftVal);
            drawSliderRow(pad, c2Y + S(6), leftW, i18n::Tr(L"Шаг", L"Spacing"), std::to_wstring(ctx->st->spacing) + L"%",
                          (ctx->st->spacing - 1) / 199.0f, (ctx->st->lastUsed.spacing - 1) / 199.0f,
                          ctx->st->spacing != ctx->st->lastUsed.spacing, ctx->rcStepTrack, ctx->rcStepVal);

            // Angle degree label bottom-right of wheel box
            SetBkMode(mem, TRANSPARENT);
            HFONT of = static_cast<HFONT>(SelectObject(mem, ctx->fontSmall));
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
            std::wstring degStr = std::to_wstring(ctx->st->angleDeg) + L"°";
            RECT dr{ ctx->rcWheelBox.right - S(30), ctx->rcWheelBox.bottom - S(16), ctx->rcWheelBox.right - S(4), ctx->rcWheelBox.bottom - S(2) };
            DrawTextW(mem, degStr.c_str(), -1, &dr, DT_RIGHT | DT_BOTTOM | DT_SINGLELINE);

            // Presets: "⌄ Основной круглый" (3 rows) + "⌄ Основные фигуры" (2 rows)
            ctx->presets.clear();
            int py = c2Y + c2H + S(12);
            auto drawHeader = [&](const wchar_t* title) {
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(pad), static_cast<float>(py),
                                        static_cast<float>(w - pad * 2), static_cast<float>(S(24)), 5.0f, pal.controlFill);
                SelectObject(mem, ctx->fontBold);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
                RECT hr{ pad + S(10), py, w - pad, py + S(24) };
                DrawTextW(mem, title, -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                py += S(30);
            };

            drawHeader(i18n::Tr(L"⌄  Основной круглый", L"⌄  Basic Round"));
            const int roundRow1[10] = { 1, 5, 10, 15, 20, 30, 50, 70, 100, 200 };
            const int roundRow2[10] = { 5, 10, 20, 30, 40, 50, 70, 100, 150, 200 };
            const int roundRow3[10] = { 5, 10, 20, 30, 40, 50, 70, 100, 150, 200 };
            const int softVals[3] = { 0, 35, 85 };
            const int* rows[3] = { roundRow1, roundRow2, roundRow3 };
            int cellW = (w - pad * 2) / 10;
            int cellH = S(36);

            for (int rIdx = 0; rIdx < 3; ++rIdx) {
                for (int cIdx = 0; cIdx < 10; ++cIdx) {
                    int szVal = rows[rIdx][cIdx];
                    int sft = softVals[rIdx];
                    RECT cr{ pad + cIdx * cellW, py, pad + (cIdx + 1) * cellW, py + cellH };
                    ctx->presets.push_back({ szVal, sft, BrushShape::Round, cr });

                    bool isSel = (ctx->st->brushShape == BrushShape::Round &&
                                  ctx->st->brushSize == szVal && std::abs(ctx->st->softness - sft) <= 5);
                    if (isSel) {
                        ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(cr.left + 1), static_cast<float>(cr.top),
                                                  static_cast<float>(cellW - 2), static_cast<float>(cellH - 1), 4.0f, 1.2f, pal.accentTop);
                    }
                    float dotR = std::clamp(1.2f + std::sqrt(static_cast<float>(szVal)) * 0.72f, 1.3f, S(10) * 1.0f);
                    float dcx = (cr.left + cr.right) * 0.5f;
                    float dcy = static_cast<float>(cr.top + S(12));
                    int ix0 = std::max(0, static_cast<int>(dcx - dotR - 1));
                    int iy0 = std::max(0, static_cast<int>(dcy - dotR - 1));
                    int ix1 = std::min(w, static_cast<int>(dcx + dotR + 2));
                    int iy1 = std::min(h, static_cast<int>(dcy + dotR + 2));
                    for (int yy = iy0; yy < iy1; ++yy)
                        for (int xx = ix0; xx < ix1; ++xx) {
                            float m = PaintEngine::EvalBrushMask((xx + 0.5f) - dcx, (yy + 0.5f) - dcy, dotR, sft / 100.0f, BrushShape::Round, 0, 1, false);
                            if (m > 0.005f) ui26::BlendPixel(dib, w, h, stride, xx, yy, pal.iconColor, m);
                        }
                    SelectObject(mem, ctx->fontSmall);
                    SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
                    std::wstring ns = std::to_wstring(szVal);
                    RECT tr{ cr.left, cr.top + S(22), cr.right, cr.bottom };
                    DrawTextW(mem, ns.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
                py += cellH;
            }

            py += S(6);
            drawHeader(i18n::Tr(L"⌄  Основные фигуры", L"⌄  Basic Shapes"));
            struct ShapeSpec { BrushShape sh; int sz; int sft; };
            const ShapeSpec shapes[10] = {
                { BrushShape::Square, 6, 0 }, { BrushShape::Square, 20, 0 }, { BrushShape::Square, 50, 0 },
                { BrushShape::Star4, 40, 15 }, { BrushShape::Star4, 80, 0 },
                { BrushShape::Star6, 50, 10 }, { BrushShape::Star6, 90, 0 },
                { BrushShape::Calligraphy, 30, 0 }, { BrushShape::Cross, 50, 0 }, { BrushShape::Hexagon, 60, 0 }
            };
            for (int cIdx = 0; cIdx < 10; ++cIdx) {
                RECT cr{ pad + cIdx * cellW, py, pad + (cIdx + 1) * cellW, py + cellH };
                ctx->presets.push_back({ shapes[cIdx].sz, shapes[cIdx].sft, shapes[cIdx].sh, cr });
                bool isSel = (ctx->st->brushShape == shapes[cIdx].sh && ctx->st->brushSize == shapes[cIdx].sz);
                if (isSel) {
                    ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(cr.left + 1), static_cast<float>(cr.top),
                                              static_cast<float>(cellW - 2), static_cast<float>(cellH - 1), 4.0f, 1.2f, pal.accentTop);
                }
                float dotR = static_cast<float>(S(8));
                float dcx = (cr.left + cr.right) * 0.5f;
                float dcy = static_cast<float>(cr.top + S(12));
                int ix0 = std::max(0, static_cast<int>(dcx - dotR - 1));
                int iy0 = std::max(0, static_cast<int>(dcy - dotR - 1));
                int ix1 = std::min(w, static_cast<int>(dcx + dotR + 2));
                int iy1 = std::min(h, static_cast<int>(dcy + dotR + 2));
                for (int yy = iy0; yy < iy1; ++yy)
                    for (int xx = ix0; xx < ix1; ++xx) {
                        float m = PaintEngine::EvalBrushMask((xx + 0.5f) - dcx, (yy + 0.5f) - dcy, dotR, shapes[cIdx].sft / 100.0f, shapes[cIdx].sh, 0, 1, false);
                        if (m > 0.005f) ui26::BlendPixel(dib, w, h, stride, xx, yy, pal.iconColor, m);
                    }
                SelectObject(mem, ctx->fontSmall);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
                std::wstring ns = std::to_wstring(shapes[cIdx].sz);
                RECT tr{ cr.left, cr.top + S(22), cr.right, cr.bottom };
                DrawTextW(mem, ns.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            SelectObject(mem, of);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        auto hitTrack = [&](const RECT& r) {
            RECT t = r; t.top -= 8; t.bottom += 8; t.left -= 6; t.right += 6;
            return PtInRect(&t, pt) != FALSE;
        };
        if (PtInRect(&ctx->rcSizeVal, pt)) { openInlineEdit(1, ctx->rcSizeVal, ctx->st->brushSize); return 0; }
        if (PtInRect(&ctx->rcSoftVal, pt)) { openInlineEdit(2, ctx->rcSoftVal, ctx->st->softness); return 0; }
        if (PtInRect(&ctx->rcStepVal, pt)) { openInlineEdit(3, ctx->rcStepVal, ctx->st->spacing); return 0; }
        commitInlineEdit();

        if (hitTrack(ctx->rcSizeTrack)) { ctx->dragWhat = 1; SetCapture(hwnd); applyDrag(pt.x, pt.y); return 0; }
        if (hitTrack(ctx->rcSoftTrack)) { ctx->dragWhat = 2; SetCapture(hwnd); applyDrag(pt.x, pt.y); return 0; }
        if (hitTrack(ctx->rcStepTrack)) { ctx->dragWhat = 3; SetCapture(hwnd); applyDrag(pt.x, pt.y); return 0; }
        if (PtInRect(&ctx->rcWheelBox, pt)) { ctx->dragWhat = 4; SetCapture(hwnd); applyDrag(pt.x, pt.y); return 0; }

        for (const auto& pr : ctx->presets) {
            if (PtInRect(&pr.rc, pt)) {
                ctx->st->brushSize = pr.size;
                ctx->st->softness = pr.softness;
                ctx->st->brushShape = pr.shape;
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (ctx->dragWhat != 0) applyDrag(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_LBUTTONUP:
        if (ctx->dragWhat != 0) { ctx->dragWhat = 0; ReleaseCapture(); }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------- 3. Custom Dark Color Picker + Outside Teardrop Eyedropper (Screenshots 10 & 11) ----------
struct ColorPopCtx {
    PaintState* st = nullptr;
    uint32_t origRgb = 0;
    uint32_t curRgb = 0;
    int* alphaPtr = nullptr; // optional 0..100% transparency slider
    int origAlpha = 100;
    int curAlpha = 100;
    float hue = 0.0f, sat = 1.0f, val = 1.0f;
    bool dark = true;
    bool done = false;
    bool accepted = false;
    std::function<void(uint32_t)> onLive;

    RECT rcSv{}, rcHue{}, rcAlpha{}, rcPreview{}, rcClose{}, rcCancel{}, rcOk{};
    std::vector<RECT> swatchRects;
    HWND edH = nullptr, edS = nullptr, edB = nullptr;
    HWND edR = nullptr, edG = nullptr, edBl = nullptr, edHex = nullptr;
    bool updatingEdits = false;
    int dragMode = 0; // 1=SV, 2=Hue, 3=Alpha
    bool outsidePick = false;
    uint32_t hoveredOutsideRgb = 0x00FF0000u;
    HCURSOR teardropCur = nullptr;
    HFONT font = nullptr, fontBold = nullptr;
    HBRUSH editBgBrush = nullptr;
};

void SyncColorEdits(ColorPopCtx* ctx) {
    ctx->updatingEdits = true;
    uint8_t r = static_cast<uint8_t>((ctx->curRgb >> 16) & 0xFF);
    uint8_t g = static_cast<uint8_t>((ctx->curRgb >> 8) & 0xFF);
    uint8_t b = static_cast<uint8_t>(ctx->curRgb & 0xFF);
    if (ctx->edH)  SetWindowTextW(ctx->edH, std::to_wstring(static_cast<int>(ctx->hue + 0.5f) % 360).c_str());
    if (ctx->edS)  SetWindowTextW(ctx->edS, std::to_wstring(static_cast<int>(ctx->sat * 100.0f + 0.5f)).c_str());
    if (ctx->edB)  SetWindowTextW(ctx->edB, std::to_wstring(static_cast<int>(ctx->val * 100.0f + 0.5f)).c_str());
    if (ctx->edR)  SetWindowTextW(ctx->edR, std::to_wstring(r).c_str());
    if (ctx->edG)  SetWindowTextW(ctx->edG, std::to_wstring(g).c_str());
    if (ctx->edBl) SetWindowTextW(ctx->edBl, std::to_wstring(b).c_str());
    if (ctx->edHex) {
        wchar_t hx[16];
        swprintf_s(hx, L"#%02X%02X%02X", r, g, b);
        SetWindowTextW(ctx->edHex, hx);
    }
    ctx->updatingEdits = false;
}

LRESULT CALLBACK ColorPopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ColorPopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<ColorPopCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto applyRgb = [&](uint32_t rgb, bool syncEdits = true) {
        ctx->curRgb = rgb & 0x00FFFFFFu;
        uint8_t r = static_cast<uint8_t>((ctx->curRgb >> 16) & 0xFF);
        uint8_t g = static_cast<uint8_t>((ctx->curRgb >> 8) & 0xFF);
        uint8_t b = static_cast<uint8_t>(ctx->curRgb & 0xFF);
        RgbToHsv(r, g, b, ctx->hue, ctx->sat, ctx->val);
        if (syncEdits) SyncColorEdits(ctx);
        if (ctx->onLive) ctx->onLive(ctx->curRgb);
        InvalidateRect(hwnd, nullptr, FALSE);
    };

    auto applyHsv = [&](bool syncEdits = true) {
        uint8_t r, g, b;
        HsvToRgb(ctx->hue, ctx->sat, ctx->val, r, g, b);
        ctx->curRgb = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
        if (syncEdits) SyncColorEdits(ctx);
        if (ctx->onLive) ctx->onLive(ctx->curRgb);
        InvalidateRect(hwnd, nullptr, FALSE);
    };

    auto updateTeardropAtCursor = [&]() {
        POINT spt{};
        GetCursorPos(&spt);
        HDC ddc = GetDC(nullptr);
        if (ddc) {
            COLORREF c = GetPixel(ddc, spt.x, spt.y);
            ReleaseDC(nullptr, ddc);
            if (c != CLR_INVALID) {
                uint32_t rgb = (static_cast<uint32_t>(GetRValue(c)) << 16) |
                               (static_cast<uint32_t>(GetGValue(c)) << 8) |
                               static_cast<uint32_t>(GetBValue(c));
                if (!ctx->teardropCur || rgb != ctx->hoveredOutsideRgb) {
                    ctx->hoveredOutsideRgb = rgb;
                    if (ctx->teardropCur) DestroyCursor(ctx->teardropCur);
                    ctx->teardropCur = CreateTeardropColorCursor(rgb);
                }
            }
        }
        if (ctx->teardropCur) SetCursor(ctx->teardropCur);
    };

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLOREDIT: {
        auto pal = ui26::GetPalette(ctx->dark);
        HDC ehdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(ehdc, ui26::ArgbToColorRef(pal.textPrimary));
        SetBkColor(ehdc, ui26::ArgbToColorRef(pal.chipFill));
        return reinterpret_cast<INT_PTR>(ctx->editBgBrush);
    }
    case WM_TIMER:
        if (wParam == 9001 && ctx->dragMode == 0) {
            // Live detection of cursor moving OUTSIDE the palette -> Screenshot 11 teardrop cursor!
            POINT spt{}; GetCursorPos(&spt);
            RECT wr{}; GetWindowRect(hwnd, &wr);
            bool inside = PtInRect(&wr, spt) != FALSE;
            if (!inside) {
                if (!ctx->outsidePick) {
                    ctx->outsidePick = true;
                    SetCapture(hwnd);
                }
                updateTeardropAtCursor();
            } else if (ctx->outsidePick) {
                ctx->outsidePick = false;
                if (GetCapture() == hwnd) ReleaseCapture();
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            }
            return 0;
        }
        break;
    case WM_SETCURSOR:
        if (ctx->outsidePick && ctx->teardropCur) {
            SetCursor(ctx->teardropCur);
            return TRUE;
        }
        break;
    case WM_COMMAND: {
        if (ctx->updatingEdits || HIWORD(wParam) != EN_CHANGE) break;
        UINT id = LOWORD(wParam);
        wchar_t buf[32]{};
        GetWindowTextW(reinterpret_cast<HWND>(lParam), buf, 32);
        if (id == 8007) { // HEX
            std::wstring s = buf;
            if (!s.empty() && s[0] == L'#') s.erase(0, 1);
            if (s.size() == 6) {
                try {
                    uint32_t v = std::stoul(s, nullptr, 16);
                    applyRgb(v, false);
                    ctx->updatingEdits = true;
                    SetWindowTextW(ctx->edH, std::to_wstring(static_cast<int>(ctx->hue + 0.5f) % 360).c_str());
                    SetWindowTextW(ctx->edS, std::to_wstring(static_cast<int>(ctx->sat * 100.0f + 0.5f)).c_str());
                    SetWindowTextW(ctx->edB, std::to_wstring(static_cast<int>(ctx->val * 100.0f + 0.5f)).c_str());
                    SetWindowTextW(ctx->edR, std::to_wstring((v >> 16) & 0xFF).c_str());
                    SetWindowTextW(ctx->edG, std::to_wstring((v >> 8) & 0xFF).c_str());
                    SetWindowTextW(ctx->edBl, std::to_wstring(v & 0xFF).c_str());
                    ctx->updatingEdits = false;
                } catch (...) {}
            }
        } else if (id >= 8001 && id <= 8006) {
            try {
                int v = std::stoi(buf);
                if (id == 8001) { ctx->hue = static_cast<float>(std::clamp(v, 0, 359)); applyHsv(false); }
                else if (id == 8002) { ctx->sat = std::clamp(v, 0, 100) / 100.0f; applyHsv(false); }
                else if (id == 8003) { ctx->val = std::clamp(v, 0, 100) / 100.0f; applyHsv(false); }
                else {
                    uint8_t r = static_cast<uint8_t>((ctx->curRgb >> 16) & 0xFF);
                    uint8_t g = static_cast<uint8_t>((ctx->curRgb >> 8) & 0xFF);
                    uint8_t b = static_cast<uint8_t>(ctx->curRgb & 0xFF);
                    if (id == 8004) r = static_cast<uint8_t>(std::clamp(v, 0, 255));
                    if (id == 8005) g = static_cast<uint8_t>(std::clamp(v, 0, 255));
                    if (id == 8006) b = static_cast<uint8_t>(std::clamp(v, 0, 255));
                    applyRgb((r << 16) | (g << 8) | b, false);
                }
            } catch (...) {}
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        auto pal = ui26::GetPalette(ctx->dark);
        UINT dpi = DpiLayout::GetWindowDpi(hwnd);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h; bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ ob = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            int stride = w * 4;

            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, S(34), pal.titleBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, S(34), w, S(35), pal.divider);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f, 1.0f, pal.borderSubtle);

            // Title + Close X
            SetBkMode(mem, TRANSPARENT);
            HFONT of = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT tr{ S(12), 0, w - S(34), S(34) };
            DrawTextW(mem, i18n::Tr(L"Палитра цветов", L"Color Picker"), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            ctx->rcClose = { w - S(32), S(4), w - S(6), S(30) };
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, pal.textSecondary);
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, pal.textSecondary);

            // 2D SV Gradient Square (212x212)
            int svX = S(14), svY = S(46), svSz = S(212);
            ctx->rcSv = { svX, svY, svX + svSz, svY + svSz };
            for (int yy = 0; yy < svSz; ++yy) {
                float v01 = 1.0f - static_cast<float>(yy) / std::max(1, svSz - 1);
                uint32_t* row = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(svY + yy) * stride);
                for (int xx = 0; xx < svSz; ++xx) {
                    float s01 = static_cast<float>(xx) / std::max(1, svSz - 1);
                    uint8_t r, g, b;
                    HsvToRgb(ctx->hue, s01, v01, r, g, b);
                    row[svX + xx] = 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
                }
            }
            // Picker reticle on SV square
            float px = svX + ctx->sat * (svSz - 1);
            float py = svY + (1.0f - ctx->val) * (svSz - 1);
            ui26::DrawCircleAA(dib, w, h, stride, px, py, static_cast<float>(S(7)), 2.5f, false, 0xCC000000u);
            ui26::DrawCircleAA(dib, w, h, stride, px, py, static_cast<float>(S(7)), 1.4f, false, 0xFFFFFFFFu);

            // Vertical Hue Rainbow Bar (20x212, red at bottom -> purple -> red at top like Screenshot 10)
            int hueX = svX + svSz + S(12), hueW = S(18);
            ctx->rcHue = { hueX, svY, hueX + hueW, svY + svSz };
            for (int yy = 0; yy < svSz; ++yy) {
                float hDeg = (1.0f - static_cast<float>(yy) / std::max(1, svSz - 1)) * 360.0f;
                uint8_t r, g, b;
                HsvToRgb(hDeg, 1.0f, 1.0f, r, g, b);
                uint32_t col = 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
                uint32_t* row = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(svY + yy) * stride);
                for (int xx = 0; xx < hueW; ++xx) row[hueX + xx] = col;
            }
            float hy = svY + (1.0f - ctx->hue / 360.0f) * (svSz - 1);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(hueX - 2), hy - 3.0f,
                                      static_cast<float>(hueW + 4), 6.0f, 2.0f, 1.5f, 0xFFFFFFFFu);

            // Current color preview square (with checkerboard underneath when alpha < 100%)
            int rx = hueX + hueW + S(14);
            ctx->rcPreview = { rx, svY, rx + S(64), svY + S(60) };
            for (int py2 = svY; py2 < svY + S(60); ++py2) {
                uint32_t* prow = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(py2) * stride);
                for (int px2 = rx; px2 < rx + S(64); ++px2) {
                    prow[px2] = (((px2 >> 3) ^ (py2 >> 3)) & 1) ? pal.checkerA : pal.checkerB;
                }
            }
            uint32_t prevAlphaByte = static_cast<uint32_t>(std::clamp(ctx->curAlpha, 0, 100) * 255 / 100);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rx), static_cast<float>(svY),
                                    static_cast<float>(S(64)), static_cast<float>(S(60)), 5.0f, (prevAlphaByte << 24) | ctx->curRgb);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rx), static_cast<float>(svY),
                                      static_cast<float>(S(64)), static_cast<float>(S(60)), 5.0f, 1.0f, pal.borderSubtle);

            // Labels for H/S/B, R/G/B, HEX
            SelectObject(mem, ctx->font);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
            const wchar_t* l1[3] = { L"H:", L"S:", L"B:" };
            const wchar_t* l2[3] = { L"R:", L"G:", L"B:" };
            int rowY = svY + S(70);
            for (int i = 0; i < 3; ++i) {
                RECT r1{ rx, rowY + i * S(30), rx + S(18), rowY + i * S(30) + S(24) };
                RECT r2{ rx + S(68), rowY + i * S(30), rx + S(86), rowY + i * S(30) + S(24) };
                DrawTextW(mem, l1[i], -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                DrawTextW(mem, l2[i], -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }
            RECT rhx{ rx, svY + S(168), rx + S(36), svY + S(192) };
            DrawTextW(mem, L"HEX:", -1, &rhx, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            // Optional Alpha / Transparency horizontal slider bar (checkerboard -> curRgb)
            int botY = svY + svSz + S(18);
            ctx->rcAlpha = {};
            if (ctx->alphaPtr) {
                int alY = svY + svSz + S(12);
                SelectObject(mem, ctx->font);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
                RECT alLbl{ S(14), alY, S(140), alY + S(18) };
                DrawTextW(mem, i18n::Tr(L"Прозрачность:", L"Opacity:"), -1, &alLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                wchar_t abuf[16];
                swprintf_s(abuf, L"%d%%", std::clamp(ctx->curAlpha, 0, 100));
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                RECT alVal{ w - S(64), alY, w - S(14), alY + S(18) };
                DrawTextW(mem, abuf, -1, &alVal, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

                int barX = S(14), barY = alY + S(20), barW = w - S(28), barH = S(14);
                ctx->rcAlpha = { barX, barY, barX + barW, barY + barH };
                uint32_t cr = (ctx->curRgb >> 16) & 0xFFu;
                uint32_t cg = (ctx->curRgb >> 8) & 0xFFu;
                uint32_t cb = ctx->curRgb & 0xFFu;
                for (int yy = 0; yy < barH; ++yy) {
                    uint32_t* row = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(barY + yy) * stride);
                    for (int xx = 0; xx < barW; ++xx) {
                        uint32_t bg = ((((barX + xx) >> 2) ^ ((barY + yy) >> 2)) & 1) ? pal.checkerA : pal.checkerB;
                        uint32_t a = static_cast<uint32_t>(xx * 255 / std::max(1, barW - 1));
                        uint32_t inv = 255u - a;
                        uint32_t br = ((cr * a + ((bg >> 16) & 0xFFu) * inv + 127u) / 255u);
                        uint32_t bgc = ((cg * a + ((bg >> 8) & 0xFFu) * inv + 127u) / 255u);
                        uint32_t bb = ((cb * a + (bg & 0xFFu) * inv + 127u) / 255u);
                        row[barX + xx] = 0xFF000000u | (br << 16) | (bgc << 8) | bb;
                    }
                }
                ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(barX), static_cast<float>(barY),
                                          static_cast<float>(barW), static_cast<float>(barH), 4.0f, 1.0f, pal.borderSubtle);
                float ax = barX + (std::clamp(ctx->curAlpha, 0, 100) / 100.0f) * std::max(1, barW - 1);
                ui26::DrawCircleAA(dib, w, h, stride, ax, barY + barH * 0.5f, static_cast<float>(S(7)), 0.0f, true, pal.accentTop);
                ui26::DrawCircleAA(dib, w, h, stride, ax, barY + barH * 0.5f, static_cast<float>(S(7)), 1.8f, false, 0xFFFFFFFFu);

                botY = barY + barH + S(14);
            }
            ctx->swatchRects.clear();
            int swD = S(20);
            int swX = S(14);
            size_t maxSw = std::min<size_t>(ctx->st->recentColors.size(), 8);
            for (size_t i = 0; i < maxSw; ++i) {
                RECT sr{ swX, botY + S(4), swX + swD, botY + S(4) + swD };
                ctx->swatchRects.push_back(sr);
                float scx = (sr.left + sr.right) * 0.5f, scy = (sr.top + sr.bottom) * 0.5f;
                ui26::DrawCircleAA(dib, w, h, stride, scx, scy, swD * 0.48f, 0.0f, true, 0xFF000000u | ctx->st->recentColors[i]);
                ui26::DrawCircleAA(dib, w, h, stride, scx, scy, swD * 0.48f, 1.2f, false, pal.borderSubtle);
                swX += swD + S(5);
            }

            int btnH = S(30), btnW = S(84);
            ctx->rcOk = { w - S(14) - btnW, botY, w - S(14), botY + btnH };
            ctx->rcCancel = { ctx->rcOk.left - S(10) - btnW, botY, ctx->rcOk.left - S(10), botY + btnH };

            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcCancel.left), static_cast<float>(ctx->rcCancel.top),
                                    static_cast<float>(btnW), static_cast<float>(btnH), btnH * 0.5f, pal.popupBg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcCancel.left), static_cast<float>(ctx->rcCancel.top),
                                      static_cast<float>(btnW), static_cast<float>(btnH), btnH * 0.5f, 1.0f, pal.borderSubtle);

            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcOk.left), static_cast<float>(ctx->rcOk.top),
                                    static_cast<float>(btnW), static_cast<float>(btnH), btnH * 0.5f, pal.accentTop, pal.accentBot);

            SelectObject(mem, ctx->fontBold);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
            DrawTextW(mem, i18n::Tr(L"Отмена", L"Cancel"), -1, &ctx->rcCancel, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SetTextColor(mem, RGB(255, 255, 255));
            DrawTextW(mem, i18n::Tr(L"ОК", L"OK"), -1, &ctx->rcOk, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            SelectObject(mem, of);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT cli{}; GetClientRect(hwnd, &cli);
        if (!PtInRect(&cli, pt)) {
            // Outside-palette click picks live screen/canvas pixel under teardrop tip!
            updateTeardropAtCursor();
            applyRgb(ctx->hoveredOutsideRgb, true);
            return 0;
        }
        if (PtInRect(&ctx->rcClose, pt) || PtInRect(&ctx->rcCancel, pt)) {
            ctx->curRgb = ctx->origRgb;
            ctx->curAlpha = ctx->origAlpha;
            if (ctx->alphaPtr) *ctx->alphaPtr = ctx->origAlpha;
            if (ctx->onLive) ctx->onLive(ctx->curRgb);
            ctx->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (PtInRect(&ctx->rcOk, pt)) {
            if (ctx->alphaPtr) *ctx->alphaPtr = ctx->curAlpha;
            ctx->accepted = true;
            ctx->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (ctx->alphaPtr) {
            RECT hitA = ctx->rcAlpha;
            hitA.top -= 6; hitA.bottom += 6;
            if (PtInRect(&hitA, pt)) {
                ctx->dragMode = 3;
                SetCapture(hwnd);
                float f = std::clamp(static_cast<float>(pt.x - ctx->rcAlpha.left) / std::max<int>(1, ctx->rcAlpha.right - ctx->rcAlpha.left - 1), 0.0f, 1.0f);
                ctx->curAlpha = std::clamp(static_cast<int>(std::lround(f * 100.0f)), 0, 100);
                *ctx->alphaPtr = ctx->curAlpha;
                if (ctx->onLive) ctx->onLive(ctx->curRgb);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (PtInRect(&ctx->rcSv, pt)) {
            ctx->dragMode = 1;
            SetCapture(hwnd);
            ctx->sat = std::clamp(static_cast<float>(pt.x - ctx->rcSv.left) / std::max<int>(1, ctx->rcSv.right - ctx->rcSv.left - 1), 0.0f, 1.0f);
            ctx->val = 1.0f - std::clamp(static_cast<float>(pt.y - ctx->rcSv.top) / std::max<int>(1, ctx->rcSv.bottom - ctx->rcSv.top - 1), 0.0f, 1.0f);
            applyHsv(true);
            return 0;
        }
        if (PtInRect(&ctx->rcHue, pt)) {
            ctx->dragMode = 2;
            SetCapture(hwnd);
            float f = 1.0f - std::clamp(static_cast<float>(pt.y - ctx->rcHue.top) / std::max<int>(1, ctx->rcHue.bottom - ctx->rcHue.top - 1), 0.0f, 1.0f);
            ctx->hue = std::clamp(f * 359.9f, 0.0f, 359.9f);
            applyHsv(true);
            return 0;
        }
        for (size_t i = 0; i < ctx->swatchRects.size(); ++i) {
            if (PtInRect(&ctx->swatchRects[i], pt) && i < ctx->st->recentColors.size()) {
                applyRgb(ctx->st->recentColors[i], true);
                return 0;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (ctx->dragMode == 1) {
            ctx->sat = std::clamp(static_cast<float>(pt.x - ctx->rcSv.left) / std::max<int>(1, ctx->rcSv.right - ctx->rcSv.left - 1), 0.0f, 1.0f);
            ctx->val = 1.0f - std::clamp(static_cast<float>(pt.y - ctx->rcSv.top) / std::max<int>(1, ctx->rcSv.bottom - ctx->rcSv.top - 1), 0.0f, 1.0f);
            applyHsv(true);
            return 0;
        }
        if (ctx->dragMode == 2) {
            float f = 1.0f - std::clamp(static_cast<float>(pt.y - ctx->rcHue.top) / std::max<int>(1, ctx->rcHue.bottom - ctx->rcHue.top - 1), 0.0f, 1.0f);
            ctx->hue = std::clamp(f * 359.9f, 0.0f, 359.9f);
            applyHsv(true);
            return 0;
        }
        if (ctx->dragMode == 3 && ctx->alphaPtr) {
            float f = std::clamp(static_cast<float>(pt.x - ctx->rcAlpha.left) / std::max<int>(1, ctx->rcAlpha.right - ctx->rcAlpha.left - 1), 0.0f, 1.0f);
            int a = std::clamp(static_cast<int>(std::lround(f * 100.0f)), 0, 100);
            if (a != ctx->curAlpha) {
                ctx->curAlpha = a;
                *ctx->alphaPtr = a;
                if (ctx->onLive) ctx->onLive(ctx->curRgb);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (ctx->outsidePick) {
            RECT cli{}; GetClientRect(hwnd, &cli);
            if (PtInRect(&cli, pt)) {
                ctx->outsidePick = false;
                if (GetCapture() == hwnd) ReleaseCapture();
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            } else {
                updateTeardropAtCursor();
            }
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (ctx->dragMode != 0) { ctx->dragMode = 0; ReleaseCapture(); }
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 9001);
        if (GetCapture() == hwnd) ReleaseCapture();
        if (ctx->teardropCur) { DestroyCursor(ctx->teardropCur); ctx->teardropCur = nullptr; }
        ctx->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Shared inline manual numeric editor for slider readouts inside popups (supports negative numbers)
struct PopupNumEdit {
    HWND ed = nullptr;
    HBRUSH bgBrush = nullptr;
    int* target = nullptr;
    int minV = 0;
    int maxV = 100;
    std::function<void()> onDone;

    static LRESULT CALLBACK SubclassProc(HWND hw, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR uid, DWORD_PTR ref) {
        auto* self = reinterpret_cast<PopupNumEdit*>(ref);
        if (msg == WM_KEYDOWN) {
            if (wp == VK_RETURN) { if (self) self->Commit(true); return 0; }
            if (wp == VK_ESCAPE) { if (self) self->Commit(false); return 0; }
        } else if (msg == WM_KILLFOCUS) {
            if (self) self->Commit(true);
            return 0;
        } else if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(hw, SubclassProc, uid);
        }
        return DefSubclassProc(hw, msg, wp, lp);
    }

    void Open(HWND parent, const RECT& r, int* ptr, int lo, int hi, HFONT font, bool dark, std::function<void()> cb) {
        Commit(true);
        target = ptr; minV = lo; maxV = hi; onDone = std::move(cb);
        auto pal = ui26::GetPalette(dark);
        if (bgBrush) DeleteObject(bgBrush);
        bgBrush = CreateSolidBrush(ui26::ArgbToColorRef(pal.chipFill));
        int eh = std::max<int>(14, static_cast<int>(r.bottom - r.top) - 2);
        ed = CreateWindowExW(0, L"Edit", std::to_wstring(*ptr).c_str(),
                             WS_CHILD | WS_VISIBLE | ES_RIGHT | ES_AUTOHSCROLL,
                             r.left + 2, r.top + 1, std::max<int>(22, static_cast<int>(r.right - r.left) - 4), eh,
                             parent, reinterpret_cast<HMENU>(7055), GetModuleHandleW(nullptr), nullptr);
        if (ed) {
            SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            SendMessageW(ed, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
            SetWindowSubclass(ed, SubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
            SetFocus(ed);
            SendMessageW(ed, EM_SETSEL, 0, -1);
        }
    }

    void Commit(bool apply) {
        if (!ed) return;
        HWND hw = ed;
        int* ptr = target;
        int lo = minV, hi = maxV;
        auto cb = std::move(onDone);
        ed = nullptr;
        target = nullptr;
        if (apply && ptr && IsWindow(hw)) {
            wchar_t buf[32]{};
            GetWindowTextW(hw, buf, 31);
            *ptr = std::clamp(_wtoi(buf), lo, hi);
        }
        if (IsWindow(hw)) DestroyWindow(hw);
        if (cb) cb();
    }

    ~PopupNumEdit() {
        if (ed && IsWindow(ed)) DestroyWindow(ed);
        if (bgBrush) DeleteObject(bgBrush);
    }
};

// ---------- 4. Text Format Popup (Screenshot 8) ----------
struct FormatPopCtx {
    PaintState* st = nullptr;
    bool dark = true;
    bool done = false;
    std::function<void()> onLive;
    RECT rcClose{}, rcLineTrack{}, rcLetterTrack{}, rcLineVal{}, rcLetterVal{}, rcAlign[4]{}, rcStyle[4]{};
    int dragWhat = 0;
    HFONT font = nullptr, fontBold = nullptr;
    PopupNumEdit numEdit;
};

LRESULT CALLBACK FormatPopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FormatPopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<FormatPopCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto applyDrag = [&](int x) {
        auto frac = [&](const RECT& r) {
            return std::clamp(static_cast<float>(x - r.left) / std::max<int>(1, r.right - r.left), 0.0f, 1.0f);
        };
        if (ctx->dragWhat == 1) ctx->st->lineSpacing = std::clamp(-50 + static_cast<int>(std::lround(frac(ctx->rcLineTrack) * 150.0f)), -50, 100);
        else if (ctx->dragWhat == 2) ctx->st->letterSpacing = std::clamp(-15 + static_cast<int>(std::lround(frac(ctx->rcLetterTrack) * 65.0f)), -15, 50);
        if (ctx->onLive) ctx->onLive();
        InvalidateRect(hwnd, nullptr, FALSE);
    };

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) { ctx->numEdit.Commit(true); ctx->done = true; DestroyWindow(hwnd); }
        return 0;
    case WM_CTLCOLOREDIT: {
        auto pal = ui26::GetPalette(ctx->dark);
        HDC ehdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(ehdc, ui26::ArgbToColorRef(pal.textPrimary));
        SetBkColor(ehdc, ui26::ArgbToColorRef(pal.chipFill));
        return reinterpret_cast<INT_PTR>(ctx->numEdit.bgBrush);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        auto pal = ui26::GetPalette(ctx->dark);
        UINT dpi = DpiLayout::GetWindowDpi(hwnd);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h; bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ ob = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            int stride = w * 4;
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, S(34), pal.titleBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, S(34), w, S(35), pal.divider);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f, 1.0f, pal.borderSubtle);

            SetBkMode(mem, TRANSPARENT);
            HFONT of = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT tr{ 0, 0, w, S(34) };
            DrawTextW(mem, i18n::Tr(L"Формат", L"Format"), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            ctx->rcClose = { w - S(30), S(4), w - S(4), S(30) };
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, pal.textSecondary);
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, pal.textSecondary);

            int pad = S(14);
            auto drawSl = [&](int y, const wchar_t* lbl, int val, int refVal, int minV, int maxV, RECT& outR, RECT& outValR) {
                SelectObject(mem, ctx->fontBold);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                RECT lr{ pad, y, w - pad - S(50), y + S(20) };
                DrawTextW(mem, lbl, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                outValR = { w - pad - S(46), y, w - pad, y + S(20) };
                ui26::FillRoundedRectAA(dib, w, h, stride,
                                        static_cast<float>(outValR.left), static_cast<float>(outValR.top),
                                        static_cast<float>(outValR.right - outValR.left), static_cast<float>(outValR.bottom - outValR.top),
                                        4.0f, pal.chipFill);
                ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                          static_cast<float>(outValR.left), static_cast<float>(outValR.top),
                                          static_cast<float>(outValR.right - outValR.left), static_cast<float>(outValR.bottom - outValR.top),
                                          4.0f, 1.0f, pal.chipBorder);
                SelectObject(mem, ctx->font);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                RECT vr{ outValR.left + 2, outValR.top, outValR.right - 4, outValR.bottom };
                DrawTextW(mem, std::to_wstring(val).c_str(), -1, &vr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                int ty = y + S(28);
                outR = { pad, ty, w - pad, ty + S(4) };
                float span = static_cast<float>(std::max(1, maxV - minV));
                float curF = std::clamp((val - minV) / span, 0.0f, 1.0f);
                float refF = std::clamp((refVal - minV) / span, 0.0f, 1.0f);
                DrawDeltaSliderTrack(dib, w, h, stride, outR, curF, refF, val != refVal,
                                     static_cast<float>(S(6)), pal.popupBg, pal);
            };
            drawSl(S(46), i18n::Tr(L"Межстрочный интервал", L"Line Spacing"), ctx->st->lineSpacing, ctx->st->lastUsed.lineSpacing, -50, 100, ctx->rcLineTrack, ctx->rcLineVal);
            drawSl(S(96), i18n::Tr(L"Межбуквенный интервал", L"Letter Spacing"), ctx->st->letterSpacing, ctx->st->lastUsed.letterSpacing, -15, 50, ctx->rcLetterTrack, ctx->rcLetterVal);

            // Выровнять / Align
            SelectObject(mem, ctx->fontBold);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT alLbl{ pad, S(146), w - pad, S(164) };
            DrawTextW(mem, i18n::Tr(L"Выровнять", L"Align"), -1, &alLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            int bw = (w - pad * 2 - S(12)) / 4, bh = S(34);
            const float barFrac[4] = { 0.62f, 1.0f, 0.78f, 1.0f };
            for (int i = 0; i < 4; ++i) {
                int bx = pad + i * (bw + S(4));
                ctx->rcAlign[i] = { bx, S(168), bx + bw, S(168) + bh };
                bool on = (static_cast<int>(ctx->st->textAlign) == i);
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(S(168)),
                                        static_cast<float>(bw), static_cast<float>(bh), 5.0f, on ? pal.accentTop : pal.controlFill);
                uint32_t col = on ? 0xFFFFFFFFu : pal.textSecondary;
                float fullW = static_cast<float>(S(18));
                float xBase = bx + (bw - fullW) * 0.5f;
                float yBase = S(168) + (bh - S(13)) * 0.5f;
                float barH = std::max(1.5f, static_cast<float>(S(2)));
                float stepY = static_cast<float>(S(4));
                for (int r = 0; r < 4; ++r) {
                    float rw = (i == 3) ? fullW : (fullW * barFrac[r]);
                    float rx = xBase;
                    if (i == 1) rx = xBase + (fullW - rw) * 0.5f;
                    else if (i == 2) rx = xBase + (fullW - rw);
                    ui26::FillRoundedRectAA(dib, w, h, stride, rx, yBase + r * stepY, rw, barH, 0.6f, col);
                }
            }

            // Стиль (exact serif icons: Tᴛ, Italic I, Bold B, Underlined U)
            RECT stLbl{ pad, S(212), w - pad, S(230) };
            SelectObject(mem, ctx->fontBold);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            DrawTextW(mem, i18n::Tr(L"Стиль", L"Style"), -1, &stLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            bool stOn[4] = { ctx->st->textAllCaps, ctx->st->textItalic, ctx->st->textBold, ctx->st->textUnderline };
            HFONT fSerifBig   = CreateFontW(-S(16), 0, 0, 0, FW_BOLD,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_ROMAN, L"Georgia");
            HFONT fSerifSmall = CreateFontW(-S(11), 0, 0, 0, FW_BOLD,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_ROMAN, L"Georgia");
            HFONT fSerifItal  = CreateFontW(-S(16), 0, 0, 0, FW_BOLD,   TRUE,  FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_ROMAN, L"Georgia");
            HFONT fSansU      = CreateFontW(-S(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            for (int i = 0; i < 4; ++i) {
                int bx = pad + i * (bw + S(4));
                ctx->rcStyle[i] = { bx, S(234), bx + bw, S(234) + bh };
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(S(234)),
                                        static_cast<float>(bw), static_cast<float>(bh), 5.0f, stOn[i] ? pal.accentTop : pal.controlFill);
                uint32_t fg = stOn[i] ? 0xFFFFFFFFu : pal.textSecondary;
                SetTextColor(mem, ui26::ArgbToColorRef(fg));
                if (i == 0) {
                    // T + smaller subscript T (exact match to Screenshot 1!)
                    SelectObject(mem, fSerifBig);
                    RECT r1{ bx, S(234), bx + bw - S(7), S(234) + bh };
                    DrawTextW(mem, L"T", -1, &r1, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    SelectObject(mem, fSerifSmall);
                    RECT r2{ bx + S(10), S(239), bx + bw, S(234) + bh };
                    DrawTextW(mem, L"T", -1, &r2, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                } else if (i == 1) {
                    SelectObject(mem, fSerifItal);
                    DrawTextW(mem, L"I", -1, &ctx->rcStyle[i], DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                } else if (i == 2) {
                    SelectObject(mem, fSerifBig);
                    DrawTextW(mem, L"B", -1, &ctx->rcStyle[i], DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                } else {
                    SelectObject(mem, fSansU);
                    RECT ru = ctx->rcStyle[i];
                    ru.bottom -= S(3);
                    DrawTextW(mem, L"U", -1, &ru, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    float uw = static_cast<float>(S(11));
                    float ux = bx + (bw - uw) * 0.5f;
                    float uy = static_cast<float>(S(234) + bh - S(8));
                    ui26::FillRoundedRectAA(dib, w, h, stride, ux, uy, uw, 1.5f, 0.5f, fg);
                }
            }
            SelectObject(mem, of);
            DeleteObject(fSerifBig);
            DeleteObject(fSerifSmall);
            DeleteObject(fSerifItal);
            DeleteObject(fSansU);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (PtInRect(&ctx->rcLineVal, pt)) {
            ctx->numEdit.Open(hwnd, ctx->rcLineVal, &ctx->st->lineSpacing, -50, 100, ctx->font, ctx->dark, [ctx, hwnd]() {
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
            });
            return 0;
        }
        if (PtInRect(&ctx->rcLetterVal, pt)) {
            ctx->numEdit.Open(hwnd, ctx->rcLetterVal, &ctx->st->letterSpacing, -15, 50, ctx->font, ctx->dark, [ctx, hwnd]() {
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
            });
            return 0;
        }
        ctx->numEdit.Commit(true);
        if (PtInRect(&ctx->rcClose, pt)) { ctx->done = true; DestroyWindow(hwnd); return 0; }
        auto hitT = [&](const RECT& r) { RECT t = r; t.top -= 8; t.bottom += 8; return PtInRect(&t, pt) != FALSE; };
        if (hitT(ctx->rcLineTrack)) { ctx->dragWhat = 1; SetCapture(hwnd); applyDrag(pt.x); return 0; }
        if (hitT(ctx->rcLetterTrack)) { ctx->dragWhat = 2; SetCapture(hwnd); applyDrag(pt.x); return 0; }
        for (int i = 0; i < 4; ++i) {
            if (PtInRect(&ctx->rcAlign[i], pt)) {
                ctx->st->textAlign = static_cast<TextAlign>(i);
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (PtInRect(&ctx->rcStyle[i], pt)) {
                if (i == 0) ctx->st->textAllCaps = !ctx->st->textAllCaps;
                else if (i == 1) ctx->st->textItalic = !ctx->st->textItalic;
                else if (i == 2) ctx->st->textBold = !ctx->st->textBold;
                else if (i == 3) ctx->st->textUnderline = !ctx->st->textUnderline;
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (ctx->dragWhat != 0) applyDrag(GET_X_LPARAM(lParam));
        return 0;
    case WM_LBUTTONUP:
        if (ctx->dragWhat != 0) { ctx->dragWhat = 0; ReleaseCapture(); }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------- 5. Text Styles Popup (1-to-1 with Screenshots 2, 3, 4) ----------
struct StylesPopCtx {
    PaintState* st = nullptr;
    bool dark = true;
    bool done = false;
    bool pickingColor = false;
    std::function<void()> onLive;
    RECT rcClose{};
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    int scrollY = 0;
    int contentH = 0;

    enum class Kind { SectionToggle, SubToggle, Slider, ColorRow, SegRow, ShapeRow };
    struct Item {
        Kind kind;
        RECT rc{};          // content coordinates (below header)
        RECT track{};       // slider track or swatch rect
        const wchar_t* label = L"";
        bool* flag = nullptr;
        int* value = nullptr;
        int refValue = 0;
        int minV = 0, maxV = 100;
        bool formatFloat1 = false; // e.g. 305.0 / 160.0
        uint32_t* color = nullptr;
        int* colorAlpha = nullptr; // optional 0..100% alpha paired with ColorRow
        // SegRow / ShapeRow
        int segCount = 0;
        const wchar_t* segLabels[3]{};
        int segVal = 0;
        int segTarget = 0; // 1=curveMode, 2=deformShape, 3=deformCorner, 4=bgScope
    };
    std::vector<Item> items;
    int dragItem = -1;
    PopupNumEdit numEdit;
};

// Builds the full vertical layout of all 5 style sections; returns total needed height
int LayoutStylesPopup(StylesPopCtx* ctx, int w, UINT dpi) {
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };
    PaintState& st = *ctx->st;
    ctx->items.clear();
    const int pad = S(12), headH = S(36), segH = S(30), slH = S(46), rowH = S(30), gap = S(8);
    int y = S(44);
    using K = StylesPopCtx::Kind;

    auto section = [&](const wchar_t* name, bool* flag) {
        StylesPopCtx::Item it{ K::SectionToggle };
        it.rc = { pad, y, w - pad, y + headH };
        it.label = name; it.flag = flag;
        ctx->items.push_back(it);
        y += headH + (*flag ? S(8) : gap);
    };
    auto subToggle = [&](const wchar_t* name, bool* flag) {
        StylesPopCtx::Item it{ K::SubToggle };
        it.rc = { pad, y, w - pad, y + rowH };
        it.label = name; it.flag = flag;
        ctx->items.push_back(it);
        y += rowH + S(4);
    };
    auto colorRow = [&](uint32_t* c, int* a = nullptr) {
        StylesPopCtx::Item it{ K::ColorRow };
        it.rc = { pad, y, w - pad, y + rowH };
        int swW = S(38), swH = S(24);
        it.track = { w - pad - swW, y + (rowH - swH) / 2, w - pad, y + (rowH + swH) / 2 };
        it.label = i18n::Tr(L"Цвет", L"Color"); it.color = c; it.colorAlpha = a;
        ctx->items.push_back(it);
        y += rowH + S(4);
    };
    auto slider = [&](const wchar_t* name, int* v, int refV, int lo, int hi, bool float1 = false) {
        StylesPopCtx::Item it{ K::Slider };
        it.rc = { pad, y, w - pad, y + slH };
        it.track = { pad, y + S(30), w - pad, y + S(34) };
        it.label = name; it.value = v; it.refValue = refV; it.minV = lo; it.maxV = hi; it.formatFloat1 = float1;
        ctx->items.push_back(it);
        y += slH + S(4);
    };
    auto segRow = [&](int target, int curVal, int cnt, const wchar_t* a, const wchar_t* b, const wchar_t* c = nullptr) {
        StylesPopCtx::Item it{ K::SegRow };
        it.rc = { pad, y, w - pad, y + segH };
        it.segTarget = target; it.segVal = curVal; it.segCount = cnt;
        it.segLabels[0] = a; it.segLabels[1] = b; it.segLabels[2] = c;
        ctx->items.push_back(it);
        y += segH + S(8);
    };
    auto shapeRow = [&](int curVal) {
        StylesPopCtx::Item it{ K::ShapeRow };
        it.rc = { pad, y, w - pad, y + segH };
        it.segTarget = 2; it.segVal = curVal; it.segCount = 3;
        ctx->items.push_back(it);
        y += segH + S(8);
    };
    auto endGroup = [&]() { y += S(6); };

    // 1. Кривая / Curve
    section(i18n::Tr(L"Кривая", L"Curve"), &st.styleCurve);
    if (st.styleCurve) {
        segRow(1, static_cast<int>(st.curveMode), 3,
               i18n::Tr(L"Дуга", L"Arc"), i18n::Tr(L"Круг", L"Circle"), i18n::Tr(L"Половина", L"Half"));
        slider(i18n::Tr(L"Сила", L"Amount"), &st.curveAmount, st.lastUsed.curveAmount, -100, 100);
        endGroup();
    }

    // 2. Деформация / Deform
    section(i18n::Tr(L"Деформация", L"Deform"), &st.styleDeform);
    if (st.styleDeform) {
        shapeRow(static_cast<int>(st.deformShape));
        segRow(3, static_cast<int>(st.deformCorner), 2, i18n::Tr(L"Круглая", L"Round"), i18n::Tr(L"Угловая", L"Sharp"));
        slider(i18n::Tr(L"Размер кромки", L"Edge Size"),        &st.deformEdge,   st.lastUsed.deformEdge,   -100, 100);
        slider(i18n::Tr(L"Размер центра", L"Center Size"),      &st.deformCenter, st.lastUsed.deformCenter, -100, 100);
        slider(i18n::Tr(L"Смещение по X", L"Horizontal Shift"), &st.deformHoriz,  st.lastUsed.deformHoriz,  -100, 100);
        slider(i18n::Tr(L"Смещение по Y", L"Vertical Shift"),   &st.deformVert,   st.lastUsed.deformVert,   -100, 100);
        endGroup();
    }

    // 3. Фон / Background
    section(i18n::Tr(L"Фон", L"Background"), &st.styleBg);
    if (st.styleBg) {
        colorRow(&st.bgColor, &st.bgAlpha);
        subToggle(i18n::Tr(L"Вырез", L"Punch Out"), &st.bgPunch);
        slider(i18n::Tr(L"Отступ", L"Padding"), &st.bgOffset, st.lastUsed.bgOffset, -100, 100);
        segRow(4, static_cast<int>(st.bgScope), 3,
               i18n::Tr(L"Весь", L"Full"), i18n::Tr(L"Строка", L"Line"), i18n::Tr(L"Слово", L"Word"));
        endGroup();
    }

    // 4. Контур / Outline
    section(i18n::Tr(L"Контур", L"Outline"), &st.styleOutline);
    if (st.styleOutline) {
        colorRow(&st.outlineColor, &st.outlineAlpha);
        subToggle(i18n::Tr(L"Вырез", L"Punch Out"), &st.outlinePunch);
        slider(i18n::Tr(L"Толщина",     L"Size"),      &st.outlineWidth, st.lastUsed.outlineWidth, 1, 100);
        slider(i18n::Tr(L"Расстояние",  L"Distance"),  &st.outlineDist,  st.lastUsed.outlineDist,  0, 100);
        slider(i18n::Tr(L"Направление", L"Direction"), &st.outlineAngle, st.lastUsed.outlineAngle, 0, 360, true);
        endGroup();
    }

    // 5. Тень / Shadow
    section(i18n::Tr(L"Тень", L"Shadow"), &st.styleShadow);
    if (st.styleShadow) {
        colorRow(&st.shadowColor, &st.shadowOpacity);
        slider(i18n::Tr(L"Размытие",       L"Blur"),      &st.shadowBlur,    st.lastUsed.shadowBlur,    0, 100);
        slider(i18n::Tr(L"Расстояние",     L"Distance"),  &st.shadowOffset,  st.lastUsed.shadowOffset,  0, 100);
        slider(i18n::Tr(L"Направление",    L"Direction"), &st.shadowAngle,   st.lastUsed.shadowAngle,   0, 360, true);
        slider(i18n::Tr(L"Непрозрачность", L"Opacity"),   &st.shadowOpacity, st.lastUsed.shadowOpacity, 0, 100);
        endGroup();
    }

    ctx->contentH = y + S(10);
    return ctx->contentH;
}

void ResizeStylesPopup(HWND hwnd, StylesPopCtx* ctx) {
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd);
    int w = wr.right - wr.left;
    int fullH = LayoutStylesPopup(ctx, w, dpi);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    int maxH = std::max(DpiLayout::Scale(280, dpi), static_cast<int>(mi.rcWork.bottom - mi.rcWork.top) - DpiLayout::Scale(48, dpi));
    int h = std::min(fullH, maxH);
    int maxScroll = std::max(0, fullH - h);
    ctx->scrollY = std::clamp(ctx->scrollY, 0, maxScroll);
    int top = wr.top;
    if (top + h > mi.rcWork.bottom) top = std::max<int>(mi.rcWork.top, mi.rcWork.bottom - h);
    SetWindowPos(hwnd, nullptr, wr.left, top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK StylesPopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<StylesPopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<StylesPopCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto sliderSet = [&](int idx, int x) {
        auto& it = ctx->items[idx];
        float f = std::clamp(static_cast<float>(x - it.track.left) / std::max<LONG>(1, it.track.right - it.track.left), 0.0f, 1.0f);
        int v = it.minV + static_cast<int>(std::lround(f * (it.maxV - it.minV)));
        if (v != *it.value) {
            *it.value = v;
            if (ctx->onLive) ctx->onLive();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    };

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && ctx->dragItem < 0 && !ctx->pickingColor) {
            ctx->numEdit.Commit(true);
            ctx->done = true;
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CTLCOLOREDIT: {
        auto pal = ui26::GetPalette(ctx->dark);
        HDC ehdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(ehdc, ui26::ArgbToColorRef(pal.textPrimary));
        SetBkColor(ehdc, ui26::ArgbToColorRef(pal.chipFill));
        return reinterpret_cast<INT_PTR>(ctx->numEdit.bgBrush);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        auto pal = ui26::GetPalette(ctx->dark);
        UINT dpi = DpiLayout::GetWindowDpi(hwnd);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };
        if (ctx->items.empty()) LayoutStylesPopup(ctx, w, dpi);

        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h; bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ ob = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            int stride = w * 4;
            const int hdrH = S(36);
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);

            SetBkMode(mem, TRANSPARENT);
            HFONT of = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));

            // Clip scrollable body strictly below header
            HRGN bodyClip = CreateRectRgn(1, hdrH + 1, w - 1, h - 1);
            SelectClipRgn(mem, bodyClip);

            const int swW = S(34), swH = S(18);
            using K = StylesPopCtx::Kind;
            for (const auto& it : ctx->items) {
                RECT r = it.rc;
                OffsetRect(&r, 0, -ctx->scrollY);
                if (r.bottom < hdrH || r.top > h) continue;

                if (it.kind == K::SectionToggle) {
                    const bool on = *it.flag;
                    ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(r.left), static_cast<float>(r.top),
                                            static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top),
                                            6.0f, pal.controlFill);
                    // Chevron arrow ⌄ (expanded) or › (collapsed)
                    float cx = static_cast<float>(r.left + S(14));
                    float cy = (r.top + r.bottom) * 0.5f;
                    float cs = static_cast<float>(S(3));
                    if (on) {
                        ui26::DrawLineAA(dib, w, h, stride, cx - cs, cy - cs * 0.5f, cx, cy + cs * 0.6f, 1.5f, pal.textSecondary);
                        ui26::DrawLineAA(dib, w, h, stride, cx, cy + cs * 0.6f, cx + cs, cy - cs * 0.5f, 1.5f, pal.textSecondary);
                    } else {
                        ui26::DrawLineAA(dib, w, h, stride, cx - cs * 0.5f, cy - cs, cx + cs * 0.6f, cy, 1.5f, pal.textSecondary);
                        ui26::DrawLineAA(dib, w, h, stride, cx + cs * 0.6f, cy, cx - cs * 0.5f, cy + cs, 1.5f, pal.textSecondary);
                    }
                    SelectObject(mem, ctx->fontBold);
                    SetTextColor(mem, ui26::ArgbToColorRef(on ? pal.textPrimary : pal.textSecondary));
                    RECT lr{ r.left + S(26), r.top, r.right - swW - S(16), r.bottom };
                    DrawTextW(mem, it.label, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                    ui26::DrawToggleSwitchAA(dib, w, h, stride,
                                             static_cast<float>(r.right - S(10) - swW),
                                             static_cast<float>(r.top + (r.bottom - r.top - swH) / 2),
                                             static_cast<float>(swW), static_cast<float>(swH), on, pal);
                } else if (it.kind == K::SubToggle) {
                    const bool on = *it.flag;
                    SelectObject(mem, ctx->fontBold);
                    SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                    RECT lr{ r.left, r.top, r.right - swW - S(10), r.bottom };
                    DrawTextW(mem, it.label, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                    ui26::DrawToggleSwitchAA(dib, w, h, stride,
                                             static_cast<float>(r.right - swW),
                                             static_cast<float>(r.top + (r.bottom - r.top - swH) / 2),
                                             static_cast<float>(swW), static_cast<float>(swH), on, pal);
                } else if (it.kind == K::ColorRow) {
                    SelectObject(mem, ctx->fontBold);
                    SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                    RECT lr{ r.left, r.top, r.right - S(46), r.bottom };
                    DrawTextW(mem, it.label, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                    RECT sr = it.track;
                    OffsetRect(&sr, 0, -ctx->scrollY);
                    uint32_t swAlpha = it.colorAlpha ? static_cast<uint32_t>(std::clamp(*it.colorAlpha, 0, 100) * 255 / 100) : 255u;
                    if (swAlpha < 255u) {
                        for (int sy = std::max<int>(hdrH + 1, sr.top); sy < std::min<int>(h - 1, sr.bottom); ++sy) {
                            uint32_t* srow = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(sy) * stride);
                            for (int sx = std::max<int>(1, sr.left); sx < std::min<int>(w - 1, sr.right); ++sx) {
                                srow[sx] = (((sx >> 2) ^ (sy >> 2)) & 1) ? pal.checkerA : pal.checkerB;
                            }
                        }
                    }
                    ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(sr.left), static_cast<float>(sr.top),
                                            static_cast<float>(sr.right - sr.left), static_cast<float>(sr.bottom - sr.top),
                                            4.0f, (swAlpha << 24) | (*it.color & 0xFFFFFFu));
                    ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(sr.left), static_cast<float>(sr.top),
                                              static_cast<float>(sr.right - sr.left), static_cast<float>(sr.bottom - sr.top),
                                              4.0f, 1.0f, pal.chipBorder);
                } else if (it.kind == K::Slider) {
                    SelectObject(mem, ctx->fontBold);
                    SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                    RECT lr{ r.left, r.top, r.right - S(52), r.top + S(20) };
                    DrawTextW(mem, it.label, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                    RECT valPill{ r.right - S(48), r.top, r.right, r.top + S(20) };
                    ui26::FillRoundedRectAA(dib, w, h, stride,
                                            static_cast<float>(valPill.left), static_cast<float>(valPill.top),
                                            static_cast<float>(valPill.right - valPill.left), static_cast<float>(valPill.bottom - valPill.top),
                                            4.0f, pal.chipFill);
                    ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                              static_cast<float>(valPill.left), static_cast<float>(valPill.top),
                                              static_cast<float>(valPill.right - valPill.left), static_cast<float>(valPill.bottom - valPill.top),
                                              4.0f, 1.0f, pal.chipBorder);
                    wchar_t vb[32];
                    swprintf_s(vb, L"%d", *it.value);
                    SelectObject(mem, ctx->fontSmall);
                    SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                    RECT vr{ valPill.left + 2, valPill.top, valPill.right - 4, valPill.bottom };
                    DrawTextW(mem, vb, -1, &vr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                    RECT tr = it.track;
                    OffsetRect(&tr, 0, -ctx->scrollY);
                    float span = static_cast<float>(std::max(1, it.maxV - it.minV));
                    float curF = (*it.value - it.minV) / span;
                    float refF = (it.refValue - it.minV) / span;
                    DrawDeltaSliderTrack(dib, w, h, stride, tr, curF, refF, *it.value != it.refValue,
                                         static_cast<float>(S(6)), pal.popupBg, pal);
                } else if (it.kind == K::SegRow || it.kind == K::ShapeRow) {
                    int cnt = it.segCount;
                    int segGap = S(4);
                    int bw = (r.right - r.left - segGap * (cnt - 1)) / cnt;
                    int bh = r.bottom - r.top;
                    for (int s = 0; s < cnt; ++s) {
                        int bx = r.left + s * (bw + segGap);
                        bool sel = (it.segVal == s);
                        ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(r.top),
                                                static_cast<float>(bw), static_cast<float>(bh), 5.0f,
                                                sel ? pal.accentTop : pal.controlFill);
                        if (it.kind == K::SegRow) {
                            SelectObject(mem, sel ? ctx->fontBold : ctx->fontSmall);
                            SetTextColor(mem, ui26::ArgbToColorRef(sel ? 0xFFFFFFFFu : pal.textSecondary));
                            RECT br{ bx, r.top, bx + bw, r.bottom };
                            DrawTextW(mem, it.segLabels[s], -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                        } else {
                            // 3 Deform Shape filled vector icons (BottomDip | Bulge/Diamond | TopArch)
                            float cx = bx + bw * 0.5f, cy = r.top + bh * 0.5f;
                            float hw = static_cast<float>(S(8)), hh = static_cast<float>(S(5));
                            uint32_t fg = sel ? 0xFFFFFFFFu : pal.textSecondary;
                            for (int px = static_cast<int>(cx - hw); px <= static_cast<int>(cx + hw); ++px) {
                                float u = std::fabs((px - cx) / hw); // 0 center .. 1 edge
                                float yTop = cy - hh, yBot = cy + hh;
                                if (s == 0) { // BottomDip (chevron down)
                                    yTop = cy - hh * (0.5f + 0.5f * u);
                                    yBot = cy + hh * (1.1f - 0.5f * u);
                                } else if (s == 1) { // Bulge / Hexagon
                                    yTop = cy - hh * (1.15f - 0.55f * u);
                                    yBot = cy + hh * (1.15f - 0.55f * u);
                                } else { // TopArch (roof up)
                                    yTop = cy - hh * (1.1f - 0.5f * u);
                                    yBot = cy + hh * (0.5f + 0.5f * u);
                                }
                                ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(px), yTop, static_cast<float>(px), yBot, 1.3f, fg);
                            }
                        }
                    }
                }
            }
            SelectClipRgn(mem, nullptr);
            DeleteObject(bodyClip);

            // Sleek thin scrollbar indicator on right edge if content overflows
            if (ctx->contentH > h) {
                int trackH = h - hdrH - S(12);
                float thumbH = std::max(static_cast<float>(S(24)), static_cast<float>(trackH) * (h - hdrH) / std::max(1, ctx->contentH - hdrH));
                float maxScr = static_cast<float>(std::max(1, ctx->contentH - h));
                float thumbY = hdrH + S(6) + (trackH - thumbH) * (ctx->scrollY / maxScr);
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(w - S(6)), thumbY, static_cast<float>(S(3)), thumbH, 1.5f, pal.chipBorder);
            }

            // Header bar (always pinned on top)
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, hdrH, pal.titleBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, hdrH, w, hdrH + 1, pal.divider);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f, 1.0f, pal.borderSubtle);
            SelectObject(mem, ctx->fontBold);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT tr{ 0, 0, w, hdrH };
            DrawTextW(mem, i18n::Tr(L"Стили", L"Styles"), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            ctx->rcClose = { w - S(30), S(4), w - S(4), S(32) };
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, pal.textSecondary);
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, pal.textSecondary);

            SelectObject(mem, of);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (PtInRect(&ctx->rcClose, pt)) { ctx->numEdit.Commit(true); ctx->done = true; DestroyWindow(hwnd); return 0; }
        UINT dpi = DpiLayout::GetWindowDpi(hwnd);
        if (pt.y <= DpiLayout::Scale(36, dpi)) return 0;
        POINT cpt{ pt.x, pt.y + ctx->scrollY };
        using K = StylesPopCtx::Kind;
        for (int i = 0; i < static_cast<int>(ctx->items.size()); ++i) {
            auto& it = ctx->items[i];
            if (!PtInRect(&it.rc, cpt)) continue;
            if (it.kind == K::SectionToggle) {
                *it.flag = !*it.flag;
                if (ctx->onLive) ctx->onLive();
                ResizeStylesPopup(hwnd, ctx);
            } else if (it.kind == K::SubToggle) {
                *it.flag = !*it.flag;
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (it.kind == K::ColorRow) {
                POINT anc{ it.track.left, it.track.bottom - ctx->scrollY + 4 };
                ClientToScreen(hwnd, &anc);
                uint32_t* colPtr = it.color;
                int* alphaPtr = it.colorAlpha;
                ctx->pickingColor = true;
                ShowColorPickerPopup(hwnd, anc, *colPtr, *ctx->st, ctx->dark, [ctx, hwnd, colPtr](uint32_t liveRgb) {
                    *colPtr = liveRgb;
                    if (ctx->onLive) ctx->onLive();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }, alphaPtr);
                ctx->pickingColor = false;
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (it.kind == K::Slider) {
                RECT valScreen{ it.rc.right - DpiLayout::Scale(48, dpi), it.rc.top - ctx->scrollY,
                                it.rc.right, it.rc.top - ctx->scrollY + DpiLayout::Scale(20, dpi) };
                if (PtInRect(&valScreen, pt)) {
                    ctx->numEdit.Open(hwnd, valScreen, it.value, it.minV, it.maxV, ctx->fontSmall, ctx->dark, [ctx, hwnd]() {
                        if (ctx->onLive) ctx->onLive();
                        InvalidateRect(hwnd, nullptr, FALSE);
                    });
                    return 0;
                }
                ctx->numEdit.Commit(true);
                ctx->dragItem = i;
                SetCapture(hwnd);
                sliderSet(i, cpt.x);
            } else if (it.kind == K::SegRow || it.kind == K::ShapeRow) {
                int cnt = it.segCount;
                int segW = std::max<int>(1, (it.rc.right - it.rc.left) / cnt);
                int idx = std::clamp<int>((cpt.x - it.rc.left) / segW, 0, cnt - 1);
                if (it.segTarget == 1) ctx->st->curveMode = static_cast<CurveMode>(idx);
                else if (it.segTarget == 2) ctx->st->deformShape = static_cast<DeformShape>(idx);
                else if (it.segTarget == 3) ctx->st->deformCorner = static_cast<DeformCorner>(idx);
                else if (it.segTarget == 4) ctx->st->bgScope = static_cast<TextBgScope>(idx);
                it.segVal = idx;
                if (ctx->onLive) ctx->onLive();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (ctx->dragItem >= 0 && ctx->dragItem < static_cast<int>(ctx->items.size())) {
            sliderSet(ctx->dragItem, GET_X_LPARAM(lParam));
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (ctx->dragItem >= 0) {
            ctx->dragItem = -1;
            if (msg == WM_LBUTTONUP) ReleaseCapture();
        }
        return 0;
    case WM_MOUSEWHEEL: {
        RECT cr{}; GetClientRect(hwnd, &cr);
        int maxScroll = std::max(0, ctx->contentH - static_cast<int>(cr.bottom));
        if (maxScroll > 0) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            ctx->scrollY = std::clamp(ctx->scrollY - (delta > 0 ? 40 : -40), 0, maxScroll);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE || wParam == VK_RETURN) { ctx->done = true; DestroyWindow(hwnd); }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------- 6. Simple Sleek Dark List Popover (Fonts / Mirror Mode) ----------
struct ListPopCtx {
    std::vector<std::wstring> items;
    int selected = 0;
    int hovered = -1;
    bool dark = true;
    bool done = false;
    bool chosen = false;
    HFONT font = nullptr;
};

LRESULT CALLBACK ListPopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ListPopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<ListPopCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd);
    int rowH = DpiLayout::Scale(28, dpi);

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) { ctx->done = true; DestroyWindow(hwnd); }
        return 0;
    case WM_MOUSEMOVE: {
        int idx = (GET_Y_LPARAM(lParam) - DpiLayout::Scale(4, dpi)) / rowH;
        if (idx < 0 || idx >= static_cast<int>(ctx->items.size())) idx = -1;
        if (idx != ctx->hovered) { ctx->hovered = idx; InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int idx = (GET_Y_LPARAM(lParam) - DpiLayout::Scale(4, dpi)) / rowH;
        if (idx >= 0 && idx < static_cast<int>(ctx->items.size())) {
            ctx->selected = idx;
            ctx->chosen = true;
        }
        ctx->done = true;
        DestroyWindow(hwnd);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        auto pal = ui26::GetPalette(ctx->dark);
        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h; bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ ob = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            int stride = w * 4;
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f, 1.0f, pal.borderSubtle);
            SetBkMode(mem, TRANSPARENT);
            HFONT of = static_cast<HFONT>(SelectObject(mem, ctx->font));
            int pad = DpiLayout::Scale(4, dpi);
            for (size_t i = 0; i < ctx->items.size(); ++i) {
                int y = pad + static_cast<int>(i) * rowH;
                bool isSel = (static_cast<int>(i) == ctx->selected);
                bool isHov = (static_cast<int>(i) == ctx->hovered);
                if (isSel || isHov) {
                    ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(pad), static_cast<float>(y),
                                            static_cast<float>(w - pad * 2), static_cast<float>(rowH - 2), 5.0f,
                                            isSel ? pal.accentTop : pal.hoverFill);
                }
                SetTextColor(mem, ui26::ArgbToColorRef(isSel ? 0xFFFFFFFFu : pal.textPrimary));
                RECT tr{ pad + DpiLayout::Scale(10, dpi), y, w - pad, y + rowH - 2 };
                DrawTextW(mem, ctx->items[i].c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }
            SelectObject(mem, of);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RegisterClassOnce(const wchar_t* name, WNDPROC proc) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    if (GetClassInfoExW(GetModuleHandleW(nullptr), name, &wc)) return;
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = name;
    RegisterClassExW(&wc);
}

} // namespace

bool ShowSliderPopover(HWND parent, POINT screenAnchor, int minVal, int maxVal,
                       int& inOutVal, bool dark, std::function<void(int)> onLiveChange,
                       int refVal, bool progressive) {
    RegisterClassOnce(L"PixPeekSliderPop", SliderPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    int w = DpiLayout::Scale(240, dpi);
    int h = DpiLayout::Scale(46, dpi);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    SliderPopCtx ctx;
    ctx.minVal = minVal; ctx.maxVal = maxVal;
    ctx.val = std::clamp(inOutVal, minVal, maxVal);
    ctx.refVal = (refVal == -999999) ? ctx.val : std::clamp(refVal, minVal, maxVal);
    ctx.progressive = progressive;
    ctx.dark = dark; ctx.onLive = std::move(onLiveChange);

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekSliderPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (!hw) return false;
    DpiLayout::SetImmersiveDarkMode(hw, dark);
    ShowWindow(hw, SW_SHOW);
    RunPopupLoop(hw, ctx.done);
    if (IsWindow(hw)) DestroyWindow(hw);
    inOutVal = ctx.val;
    return ctx.committed;
}

void ShowBrushSettingsPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                            std::function<void()> onLiveChange) {
    RegisterClassOnce(L"PixPeekBrushPop", BrushPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    int w = DpiLayout::Scale(420, dpi);
    int h = DpiLayout::Scale(412, dpi);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    auto pal = ui26::GetPalette(dark);
    BrushPopCtx ctx;
    ctx.st = &state; ctx.dark = dark; ctx.onLive = std::move(onLiveChange);
    ctx.font = DpiLayout::CreateUiFont(dpi, 9, false);
    ctx.fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
    ctx.fontSmall = DpiLayout::CreateUiFont(dpi, 7, false);
    ctx.editBgBrush = CreateSolidBrush(ui26::ArgbToColorRef(pal.chipFill));

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekBrushPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        ShowWindow(hw, SW_SHOW);
        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }
    DeleteObject(ctx.font);
    DeleteObject(ctx.fontBold);
    DeleteObject(ctx.fontSmall);
    DeleteObject(ctx.editBgBrush);
}

bool ShowColorPickerPopup(HWND parent, POINT screenAnchor, uint32_t& inOutRgb,
                          PaintState& state, bool dark,
                          std::function<void(uint32_t)> onLiveChange,
                          int* inOutAlpha) {
    RegisterClassOnce(L"PixPeekColorPop", ColorPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };
    int w = S(416), h = inOutAlpha ? S(364) : S(320);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    auto pal = ui26::GetPalette(dark);
    ColorPopCtx ctx;
    ctx.st = &state;
    ctx.origRgb = inOutRgb & 0x00FFFFFFu;
    ctx.curRgb = ctx.origRgb;
    ctx.alphaPtr = inOutAlpha;
    ctx.origAlpha = inOutAlpha ? std::clamp(*inOutAlpha, 0, 100) : 100;
    ctx.curAlpha = ctx.origAlpha;
    ctx.dark = dark;
    ctx.onLive = std::move(onLiveChange);
    RgbToHsv(static_cast<uint8_t>((ctx.curRgb >> 16) & 0xFF),
             static_cast<uint8_t>((ctx.curRgb >> 8) & 0xFF),
             static_cast<uint8_t>(ctx.curRgb & 0xFF),
             ctx.hue, ctx.sat, ctx.val);
    ctx.font = DpiLayout::CreateUiFont(dpi, 9, false);
    ctx.fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
    ctx.editBgBrush = CreateSolidBrush(ui26::ArgbToColorRef(pal.chipFill));

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekColorPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        int rx = S(14) + S(212) + S(12) + S(18) + S(14);
        int svY = S(46);
        int rowY = svY + S(70);
        auto makeEd = [&](int x, int y, int ew, int eh, UINT id, bool num) {
            HWND e = CreateWindowExW(0, L"Edit", L"",
                                     WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | (num ? (ES_NUMBER | ES_RIGHT) : ES_UPPERCASE),
                                     x, y, ew, eh, hw, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                     GetModuleHandleW(nullptr), nullptr);
            SendMessageW(e, WM_SETFONT, reinterpret_cast<WPARAM>(ctx.font), FALSE);
            return e;
        };
        ctx.edH   = makeEd(rx + S(18), rowY + S(0),  S(44), S(22), 8001, true);
        ctx.edS   = makeEd(rx + S(18), rowY + S(30), S(44), S(22), 8002, true);
        ctx.edB   = makeEd(rx + S(18), rowY + S(60), S(44), S(22), 8003, true);
        ctx.edR   = makeEd(rx + S(86), rowY + S(0),  S(44), S(22), 8004, true);
        ctx.edG   = makeEd(rx + S(86), rowY + S(30), S(44), S(22), 8005, true);
        ctx.edBl  = makeEd(rx + S(86), rowY + S(60), S(44), S(22), 8006, true);
        ctx.edHex = makeEd(rx + S(38), svY + S(168), S(92), S(24), 8007, false);
        SyncColorEdits(&ctx);

        // 30ms timer enables live outside-palette teardrop eyedropper cursor (Screenshot 11!)
        SetTimer(hw, 9001, 30, nullptr);
        ShowWindow(hw, SW_SHOW);
        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }

    DeleteObject(ctx.font);
    DeleteObject(ctx.fontBold);
    DeleteObject(ctx.editBgBrush);

    if (ctx.accepted) {
        inOutRgb = ctx.curRgb;
        if (inOutAlpha) *inOutAlpha = ctx.curAlpha;
        state.PushRecentColor(ctx.curRgb);
        return true;
    }
    if (inOutAlpha) *inOutAlpha = ctx.origAlpha;
    return false;
}

void ShowTextFormatPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange) {
    RegisterClassOnce(L"PixPeekFormatPop", FormatPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    int w = DpiLayout::Scale(254, dpi);
    int h = DpiLayout::Scale(286, dpi);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    FormatPopCtx ctx;
    ctx.st = &state; ctx.dark = dark; ctx.onLive = std::move(onLiveChange);
    ctx.font = DpiLayout::CreateUiFont(dpi, 9, false);
    ctx.fontBold = DpiLayout::CreateUiFont(dpi, 9, true);

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekFormatPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        ShowWindow(hw, SW_SHOW);
        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }
    DeleteObject(ctx.font);
    DeleteObject(ctx.fontBold);
}

void ShowTextStylesPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange) {
    RegisterClassOnce(L"PixPeekStylesPop", StylesPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    int w = DpiLayout::Scale(300, dpi);

    StylesPopCtx ctx;
    ctx.st = &state; ctx.dark = dark; ctx.onLive = std::move(onLiveChange);
    ctx.fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
    ctx.fontSmall = DpiLayout::CreateUiFont(dpi, 9, false);
    int fullH = LayoutStylesPopup(&ctx, w, dpi);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(MonitorFromPoint(screenAnchor, MONITOR_DEFAULTTONEAREST), &mi);
    int maxH = std::max(DpiLayout::Scale(280, dpi), static_cast<int>(mi.rcWork.bottom - mi.rcWork.top) - DpiLayout::Scale(48, dpi));
    int h = std::min(fullH, maxH);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekStylesPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        ShowWindow(hw, SW_SHOW);
        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }
    DeleteObject(ctx.fontBold);
    DeleteObject(ctx.fontSmall);
}

void ShowFontFamilyPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange) {
    RegisterClassOnce(L"PixPeekListPop", ListPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    ListPopCtx ctx;
    ctx.items = { L"Segoe UI", L"Arial", L"Calibri", L"Impact", L"Consolas",
                  L"Times New Roman", L"Verdana", L"Georgia", L"Tahoma", L"Trebuchet MS" };
    ctx.selected = 0;
    for (size_t i = 0; i < ctx.items.size(); ++i) {
        if (_wcsicmp(ctx.items[i].c_str(), state.fontFamily.c_str()) == 0) { ctx.selected = static_cast<int>(i); break; }
    }
    ctx.dark = dark;
    ctx.font = DpiLayout::CreateUiFont(dpi, 9, false);

    int w = DpiLayout::Scale(176, dpi);
    int h = DpiLayout::Scale(8, dpi) + static_cast<int>(ctx.items.size()) * DpiLayout::Scale(28, dpi);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekListPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        ShowWindow(hw, SW_SHOW);
        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }
    DeleteObject(ctx.font);
    if (ctx.chosen) {
        state.fontFamily = ctx.items[ctx.selected];
        if (onLiveChange) onLiveChange();
    }
}

void ShowMirrorModePopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange) {
    RegisterClassOnce(L"PixPeekListPop", ListPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    ListPopCtx ctx;
    ctx.items = {
        i18n::Tr(L"Нет",            L"Off"),
        i18n::Tr(L"По горизонтали", L"Horizontal"),
        i18n::Tr(L"По вертикали",   L"Vertical"),
        i18n::Tr(L"Обе оси",        L"Both Axes")
    };
    ctx.selected = static_cast<int>(state.mirror);
    ctx.dark = dark;
    ctx.font = DpiLayout::CreateUiFont(dpi, 9, false);

    int w = DpiLayout::Scale(156, dpi);
    int h = DpiLayout::Scale(8, dpi) + static_cast<int>(ctx.items.size()) * DpiLayout::Scale(28, dpi);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekListPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        ShowWindow(hw, SW_SHOW);
        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }
    DeleteObject(ctx.font);
    if (ctx.chosen) {
        state.mirror = static_cast<MirrorMode>(ctx.selected);
        if (onLiveChange) onLiveChange();
    }
}

namespace {

struct HoverTipState {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    RECT anchor{};
    std::wstring text;
    bool dark = true;
    bool visible = false;
    bool pending = false;
    HFONT font = nullptr;
    UINT dpi = 96;
};

HoverTipState g_tip;

LRESULT CALLBACK HoverTipWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_TIMER && wParam == 1) {
        KillTimer(hwnd, 1);
        g_tip.pending = false;
        if (g_tip.text.empty()) return 0;
        if (g_tip.owner && (!IsWindowVisible(g_tip.owner) || IsIconic(g_tip.owner))) return 0;
        POINT cur{};
        if (GetCursorPos(&cur) && (cur.x != 0 || cur.y != 0)) {
            if (!PtInRect(&g_tip.anchor, cur)) return 0;
        } else {
            cur = { (g_tip.anchor.left + g_tip.anchor.right) / 2, (g_tip.anchor.top + g_tip.anchor.bottom) / 2 };
        }

        UINT dpi = g_tip.owner ? DpiLayout::GetWindowDpi(g_tip.owner) : 96u;
        if (!g_tip.font || g_tip.dpi != dpi) {
            if (g_tip.font) DeleteObject(g_tip.font);
            g_tip.font = DpiLayout::CreateUiFont(dpi, 8, false);
            g_tip.dpi = dpi;
        }
        HDC hdc = GetDC(hwnd);
        SIZE sz = DpiLayout::MeasureText(hdc, g_tip.font, g_tip.text);
        if (hdc) ReleaseDC(hwnd, hdc);

        int padX = DpiLayout::Scale(10, dpi);
        int padY = DpiLayout::Scale(6, dpi);
        int tw = sz.cx + padX * 2;
        int th = sz.cy + padY * 2;
        int tx = (g_tip.anchor.left + g_tip.anchor.right - tw) / 2;
        int ty = g_tip.anchor.bottom + DpiLayout::Scale(7, dpi);

        HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof(mi) };
        if (GetMonitorInfoW(mon, &mi)) {
            if (tx + tw > mi.rcWork.right - 6) tx = mi.rcWork.right - tw - 6;
            if (tx < mi.rcWork.left + 6) tx = mi.rcWork.left + 6;
            if (ty + th > mi.rcWork.bottom - 6) {
                ty = g_tip.anchor.top - th - DpiLayout::Scale(7, dpi);
            }
            if (ty < mi.rcWork.top + 6) ty = mi.rcWork.top + 6;
        }

        SetWindowPos(hwnd, HWND_TOPMOST, tx, ty, tw, th, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g_tip.visible = true;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            auto pal = ui26::GetPalette(g_tip.dark);
            HDC mem = CreateCompatibleDC(hdc);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bmp && bits) {
                HGDIOBJ oldB = SelectObject(mem, bmp);
                auto* dib = static_cast<uint8_t*>(bits);
                int stride = w * 4;
                ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
                ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f, 1.0f, pal.hoverBorder);
                SetBkMode(mem, TRANSPARENT);
                HFONT oldF = static_cast<HFONT>(SelectObject(mem, g_tip.font));
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                RECT tr{ 0, 0, w, h };
                DrawTextW(mem, g_tip.text.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(mem, oldF);
                BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
                SelectObject(mem, oldB);
            }
            if (bmp) DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

void TrackHoverTooltip(HWND owner, const RECT& screenAnchorRect, const std::wstring& text, bool dark) {
    if (text.empty()) {
        HideHoverTooltip();
        return;
    }
    if ((g_tip.pending || g_tip.visible) &&
        g_tip.text == text &&
        g_tip.anchor.left == screenAnchorRect.left &&
        g_tip.anchor.top == screenAnchorRect.top &&
        g_tip.anchor.right == screenAnchorRect.right &&
        g_tip.anchor.bottom == screenAnchorRect.bottom) {
        return;
    }

    if (!g_tip.hwnd || !IsWindow(g_tip.hwnd)) {
        static bool reg = false;
        if (!reg) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = HoverTipWndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = L"PixPeekHoverTip";
            RegisterClassExW(&wc);
            reg = true;
        }
        g_tip.hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            L"PixPeekHoverTip", L"", WS_POPUP,
            0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (g_tip.hwnd) {
            DpiLayout::SetImmersiveDarkMode(g_tip.hwnd, dark);
        }
    }
    if (!g_tip.hwnd) return;

    KillTimer(g_tip.hwnd, 1);
    if (g_tip.visible) {
        ShowWindow(g_tip.hwnd, SW_HIDE);
        g_tip.visible = false;
    }
    g_tip.owner = owner;
    g_tip.anchor = screenAnchorRect;
    g_tip.text = text;
    g_tip.dark = dark;
    g_tip.pending = true;
    SetTimer(g_tip.hwnd, 1, 500, nullptr);
}

void HideHoverTooltip() {
    if (g_tip.hwnd && IsWindow(g_tip.hwnd)) {
        KillTimer(g_tip.hwnd, 1);
        if (g_tip.visible) {
            ShowWindow(g_tip.hwnd, SW_HIDE);
            g_tip.visible = false;
        }
    }
    g_tip.pending = false;
    g_tip.text.clear();
}

void DestroyHoverTooltip() {
    HideHoverTooltip();
    if (g_tip.hwnd) {
        if (IsWindow(g_tip.hwnd)) DestroyWindow(g_tip.hwnd);
        g_tip.hwnd = nullptr;
    }
    if (g_tip.font) {
        DeleteObject(g_tip.font);
        g_tip.font = nullptr;
    }
    g_tip.owner = nullptr;
    g_tip.dpi = 96;
}

// ---------- 7. Sleek Custom Dark Floating Multiline Text Editor ----------
namespace {

struct DarkTextPopCtx {
    std::wstring title;
    std::wstring value;
    bool dark = true;
    bool done = false;
    bool accepted = false;
    std::function<void(const std::wstring&)> onLive;
    HWND ed = nullptr;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    HBRUSH editBgBrush = nullptr;
    RECT rcClose{};
    RECT rcOk{};
    RECT rcCancel{};
    int hoveredBtn = 0; // 1=ok, 2=cancel, 3=close
    bool draggingHeader = false;
    POINT dragOff{};
};

LRESULT CALLBACK DarkTextEditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                      UINT_PTR, DWORD_PTR dwRef) {
    auto* ctx = reinterpret_cast<DarkTextPopCtx*>(dwRef);
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_ESCAPE && ctx) {
            ctx->accepted = false;
            ctx->done = true;
            DestroyWindow(GetParent(hwnd));
            return 0;
        }
        if (wParam == VK_RETURN && (GetKeyState(VK_CONTROL) & 0x8000) && ctx) {
            PostMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
            return 0;
        }
    }
    if (msg == WM_CHAR && (wParam == L'\n' || wParam == L'\r') && (GetKeyState(VK_CONTROL) & 0x8000)) {
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, DarkTextEditSubclass, 1);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

std::wstring ReadEditClean(HWND ed) {
    int len = GetWindowTextLengthW(ed);
    std::wstring s(static_cast<size_t>(std::max(0, len)), L'\0');
    if (len > 0) GetWindowTextW(ed, &s[0], len + 1);
    s.erase(std::remove(s.begin(), s.end(), L'\r'), s.end());
    return s;
}

LRESULT CALLBACK DarkTextPopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<DarkTextPopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<DarkTextPopCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd);
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLOREDIT: {
        HDC ehdc = reinterpret_cast<HDC>(wParam);
        auto pal = ui26::GetPalette(ctx->dark);
        SetTextColor(ehdc, ui26::ArgbToColorRef(pal.textPrimary));
        SetBkColor(ehdc, ui26::ArgbToColorRef(pal.controlFill));
        return reinterpret_cast<LRESULT>(ctx->editBgBrush);
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == 6101 && HIWORD(wParam) == EN_CHANGE && ctx->onLive) {
            ctx->onLive(ReadEditClean(ctx->ed));
            return 0;
        }
        if (LOWORD(wParam) == IDOK) {
            ctx->value = ReadEditClean(ctx->ed);
            ctx->accepted = true;
            ctx->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            ctx->accepted = false;
            ctx->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        auto pal = ui26::GetPalette(ctx->dark);

        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ ob = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            int stride = w * 4;

            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, S(34), pal.titleBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, S(34), w, S(35), pal.divider);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f, 1.0f, pal.borderSubtle);

            // Border frame around edit box
            int pad = S(14);
            int edTop = S(46), edH = S(104);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(pad - 2), static_cast<float>(edTop - 2),
                                    static_cast<float>(w - pad * 2 + 4), static_cast<float>(edH + 4), 6.0f, pal.controlFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(pad - 2), static_cast<float>(edTop - 2),
                                      static_cast<float>(w - pad * 2 + 4), static_cast<float>(edH + 4), 6.0f, 1.0f, pal.accentTop);

            // Header title & close X
            SetBkMode(mem, TRANSPARENT);
            HFONT of = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT tr{ S(14), 0, w - S(34), S(34) };
            DrawTextW(mem, ctx->title.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            ctx->rcClose = { w - S(30), S(4), w - S(4), S(30) };
            uint32_t xCol = (ctx->hoveredBtn == 3) ? pal.textPrimary : pal.textSecondary;
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, xCol);
            ui26::DrawLineAA(dib, w, h, stride, static_cast<float>(ctx->rcClose.right - S(7)), static_cast<float>(ctx->rcClose.top + S(7)),
                             static_cast<float>(ctx->rcClose.left + S(7)), static_cast<float>(ctx->rcClose.bottom - S(7)), 1.6f, xCol);

            // Hint + action buttons
            int btnY = edTop + edH + S(14);
            int btnH = S(30);
            int btnW = S(84);
            ctx->rcCancel = { w - pad - btnW, btnY, w - pad, btnY + btnH };
            ctx->rcOk = { ctx->rcCancel.left - S(8) - btnW, btnY, ctx->rcCancel.left - S(8), btnY + btnH };

            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcOk.left), static_cast<float>(ctx->rcOk.top),
                                    static_cast<float>(btnW), static_cast<float>(btnH), 6.0f,
                                    ctx->hoveredBtn == 1 ? pal.accentHoverTop : pal.accentTop,
                                    ctx->hoveredBtn == 1 ? pal.accentHoverBot : pal.accentBot);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcCancel.left), static_cast<float>(ctx->rcCancel.top),
                                    static_cast<float>(btnW), static_cast<float>(btnH), 6.0f,
                                    ctx->hoveredBtn == 2 ? pal.hoverFill : pal.controlFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->rcCancel.left), static_cast<float>(ctx->rcCancel.top),
                                      static_cast<float>(btnW), static_cast<float>(btnH), 6.0f, 1.0f, pal.chipBorder);

            SelectObject(mem, ctx->fontSmall);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
            RECT hrc{ pad, btnY, ctx->rcOk.left - S(8), btnY + btnH };
            DrawTextW(mem, i18n::Tr(L"Enter — перенос · Ctrl+Enter — готово", L"Enter: newline · Ctrl+Enter: done"), -1, &hrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            SelectObject(mem, ctx->fontBold);
            SetTextColor(mem, RGB(7, 19, 30));
            DrawTextW(mem, i18n::Tr(L"Готово", L"Done"), -1, &ctx->rcOk, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(mem, ctx->font);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            DrawTextW(mem, i18n::Tr(L"Отмена", L"Cancel"), -1, &ctx->rcCancel, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            SelectObject(mem, of);
            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (ctx->draggingHeader) {
            POINT scr = pt;
            ClientToScreen(hwnd, &scr);
            SetWindowPos(hwnd, nullptr, scr.x - ctx->dragOff.x, scr.y - ctx->dragOff.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            return 0;
        }
        int hov = PtInRect(&ctx->rcOk, pt) ? 1 : (PtInRect(&ctx->rcCancel, pt) ? 2 : (PtInRect(&ctx->rcClose, pt) ? 3 : 0));
        if (hov != ctx->hoveredBtn) { ctx->hoveredBtn = hov; InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (PtInRect(&ctx->rcClose, pt) || PtInRect(&ctx->rcCancel, pt)) {
            ctx->accepted = false;
            ctx->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (PtInRect(&ctx->rcOk, pt)) {
            ctx->value = ReadEditClean(ctx->ed);
            ctx->accepted = true;
            ctx->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (pt.y < S(34)) {
            ctx->draggingHeader = true;
            ctx->dragOff = pt;
            SetCapture(hwnd);
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (ctx->draggingHeader) { ctx->draggingHeader = false; ReleaseCapture(); }
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) { ctx->accepted = false; ctx->done = true; DestroyWindow(hwnd); return 0; }
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

bool ShowDarkTextInputPopup(HWND parent, POINT screenAnchor, const std::wstring& title,
                            std::wstring& inOutText, bool dark,
                            std::function<void(const std::wstring&)> onLive) {
    RegisterClassOnce(L"PixPeekDarkTextPop", DarkTextPopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };
    int w = S(420), h = S(204);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    DarkTextPopCtx ctx;
    ctx.title = title;
    ctx.value = inOutText;
    ctx.dark = dark;
    ctx.onLive = std::move(onLive);
    ctx.font = DpiLayout::CreateUiFont(dpi, 9, false);
    ctx.fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
    ctx.fontSmall = DpiLayout::CreateUiFont(dpi, 8, false);
    auto pal = ui26::GetPalette(dark);
    ctx.editBgBrush = CreateSolidBrush(ui26::ArgbToColorRef(pal.controlFill));

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekDarkTextPop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        std::wstring crlf;
        for (wchar_t ch : inOutText) { if (ch == L'\n') crlf += L'\r'; crlf += ch; }
        int pad = S(14);
        ctx.ed = CreateWindowExW(0, L"EDIT", crlf.c_str(),
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL,
                                 pad, S(46), w - pad * 2, S(104), hw,
                                 reinterpret_cast<HMENU>(6101), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(ctx.ed, WM_SETFONT, reinterpret_cast<WPARAM>(ctx.font), TRUE);
        SetWindowSubclass(ctx.ed, DarkTextEditSubclass, 1, reinterpret_cast<DWORD_PTR>(&ctx));

        ShowWindow(hw, SW_SHOW);
        SetForegroundWindow(hw);
        SetFocus(ctx.ed);
        SendMessageW(ctx.ed, EM_SETSEL, 0, -1);

        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }

    DeleteObject(ctx.font);
    DeleteObject(ctx.fontBold);
    DeleteObject(ctx.fontSmall);
    DeleteObject(ctx.editBgBrush);

    if (ctx.accepted) {
        inOutText = ctx.value;
        return true;
    }
    return false;
}

namespace {

struct ShapePopCtx {
    PaintState* st = nullptr;
    bool dark = true;
    bool done = false;
    int hovered = -1;
    std::function<void()> onLive;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    RECT tileRc[12]{};
};

LRESULT CALLBACK ShapePopProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ShapePopCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    UINT dpi = DpiLayout::GetWindowDpi(hwnd);
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) ctx->done = true;
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) { ctx->done = true; return 0; }
        break;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, ctx->hovered >= 0 ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int hit = -1;
        for (int i = 0; i < 12; ++i) {
            if (PtInRect(&ctx->tileRc[i], pt)) { hit = i; break; }
        }
        if (hit != ctx->hovered) {
            ctx->hovered = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        for (int i = 0; i < 12; ++i) {
            if (PtInRect(&ctx->tileRc[i], pt)) {
                ctx->st->shapeKind = static_cast<ShapeKind>(i);
                if (ctx->onLive) ctx->onLive();
                ctx->done = true;
                return 0;
            }
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp || !bits) {
            if (bmp) DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        auto* dib = static_cast<uint8_t*>(bits);
        HGDIOBJ oldB = SelectObject(mem, bmp);
        const int stride = w * 4;
        const auto pal = ui26::GetPalette(ctx->dark);

        ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.popupBg);
        ui26::StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f,
                                  static_cast<float>(S(10)), 1.0f, pal.borderSubtle);

        SetBkMode(mem, TRANSPARENT);
        HFONT oldF = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
        RECT hdr{ S(14), S(10), w - S(14), S(30) };
        DrawTextW(mem, i18n::Tr(L"Фигуры", L"Shapes"), -1, &hdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(mem, ctx->fontSmall);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
        RECT hint{ S(80), S(10), w - S(14), S(30) };
        DrawTextW(mem, i18n::Tr(L"Shift — пропорции / угол", L"Shift — constrain / angle"), -1, &hint, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

        const int padX = S(12), topY = S(36), gap = S(8);
        const int cols = 4, rows = 3;
        const int tileW = (w - padX * 2 - gap * (cols - 1)) / cols;
        const int tileH = (h - topY - S(12) - gap * (rows - 1)) / rows;
        const float tileRad = static_cast<float>(S(8));

        for (int i = 0; i < 12; ++i) {
            int col = i % cols;
            int row = i / cols;
            int tx = padX + col * (tileW + gap);
            int ty = topY + row * (tileH + gap);
            ctx->tileRc[i] = { tx, ty, tx + tileW, ty + tileH };

            ShapeKind k = static_cast<ShapeKind>(i);
            bool sel = (ctx->st->shapeKind == k);
            bool hov = (ctx->hovered == i);

            uint32_t bg = sel ? pal.accentSoft : (hov ? pal.hoverFill : pal.controlFill);
            uint32_t bd = sel ? pal.accentTop : (hov ? pal.hoverBorder : pal.divider);
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(tx), static_cast<float>(ty),
                                    static_cast<float>(tileW), static_cast<float>(tileH),
                                    tileRad, bg);
            ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                      static_cast<float>(tx), static_cast<float>(ty),
                                      static_cast<float>(tileW), static_cast<float>(tileH),
                                      tileRad, sel ? 1.4f : 1.0f, bd);

            // Render crisp live SDF shape miniature inside each tile
            PaintState iconSt{};
            iconSt.shapeKind = k;
            iconSt.shapeStrokeWidth = (k == ShapeKind::Arrow || k == ShapeKind::DoubleArrow) ? 3 : 2;
            iconSt.shapeStroke = true;
            iconSt.shapeFill = (k == ShapeKind::Heart || k == ShapeKind::Star5) ? sel : false;
            iconSt.primaryColor = (sel ? pal.accentText : (hov ? pal.iconHover : pal.textPrimary)) & 0x00FFFFFFu;
            iconSt.shapeFillColor = pal.accentTop & 0x00FFFFFFu;
            iconSt.shapeOpacity = 100;
            iconSt.shapeShadow = false;

            float icx = tx + tileW * 0.5f;
            float icy = static_cast<float>(ty + S(23));
            float r = static_cast<float>(S(11));
            float sx0 = icx - r, sy0 = icy - r, sx1 = icx + r, sy1 = icy + r;
            if (k == ShapeKind::Arrow || k == ShapeKind::DoubleArrow || k == ShapeKind::Line) {
                sx0 = icx - r * 0.95f; sy0 = icy + r * 0.85f;
                sx1 = icx + r * 0.95f; sy1 = icy - r * 0.85f;
            } else if (k == ShapeKind::Rect || k == ShapeKind::RoundedRect || k == ShapeKind::Callout) {
                sx0 = icx - r * 1.15f; sy0 = icy - r * 0.82f;
                sx1 = icx + r * 1.15f; sy1 = icy + r * 0.88f;
            }
            RECT clip{ tx + 2, ty + 2, tx + tileW - 2, ty + tileH - S(16) };
            PaintEngine::RenderShapeOnDib(dib, w, h, stride, sx0, sy0, sx1, sy1, iconSt, 1.0f, &clip);

            SelectObject(mem, sel ? ctx->fontBold : ctx->fontSmall);
            SetTextColor(mem, ui26::ArgbToColorRef(sel ? pal.accentText : (hov ? pal.textPrimary : pal.textSecondary)));
            RECT lr{ tx + 2, ty + tileH - S(20), tx + tileW - 2, ty + tileH - S(3) };
            DrawTextW(mem, PaintEngine::ShapeKindName(k), -1, &lr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }

        SelectObject(mem, oldF);
        BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldB);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

void ShowShapePickerPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                          std::function<void()> onLiveChange) {
    RegisterClassOnce(L"PixPeekShapePop", ShapePopProc);
    UINT dpi = DpiLayout::GetWindowDpi(parent);
    int w = DpiLayout::Scale(364, dpi);
    int h = DpiLayout::Scale(242, dpi);
    POINT pos = ClampPopupPos(screenAnchor, w, h);

    ShapePopCtx ctx;
    ctx.st = &state;
    ctx.dark = dark;
    ctx.onLive = std::move(onLiveChange);
    ctx.fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
    ctx.fontSmall = DpiLayout::CreateUiFont(dpi, 8, false);

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekShapePop", L"",
                              WS_POPUP | WS_CLIPCHILDREN, pos.x, pos.y, w, h,
                              parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        ShowWindow(hw, SW_SHOW);
        RunPopupLoop(hw, ctx.done);
        if (IsWindow(hw)) DestroyWindow(hw);
    }
    DeleteObject(ctx.fontBold);
    DeleteObject(ctx.fontSmall);
}

} // namespace pixpeek::ui
