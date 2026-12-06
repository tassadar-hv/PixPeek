#include "ImageCanvas.h"
#include "DpiLayout.h"
#include "PaintPopups.h"
#include "Theme2026.h"
#include "UiLang.h"
#include "../core/ParallelFor.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <emmintrin.h>
#include <windowsx.h>

namespace pixpeek {

namespace {

const double kZoomTable[] = {
    0.01, 0.02, 0.03, 0.10, 0.14, 0.16, 0.19, 0.21, 0.25, 0.28, 0.33, 0.38, 0.43,
    0.50, 0.57, 0.66, 0.76, 0.87, 1.00, 1.15, 1.32, 1.50, 1.74, 2.00, 2.30, 2.60,
    3.00, 3.50, 4.00, 4.50, 5.00, 6.00, 7.00, 8.00, 9.00, 10.0, 12.0, 14.0, 16.0,
    20.0, 30.0
};

inline uint32_t RgbToBgra(uint32_t rgb) {
    uint8_t r = static_cast<uint8_t>((rgb >> 16) & 0xFF);
    uint8_t g = static_cast<uint8_t>((rgb >> 8) & 0xFF);
    uint8_t b = static_cast<uint8_t>(rgb & 0xFF);
    return (0xFFu << 24) | (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

inline uint32_t BlendAlphaOverBg(uint32_t srcBgra, uint32_t bgBgra) {
    uint32_t a = (srcBgra >> 24) & 0xFF;
    if (a == 255) return srcBgra;
    if (a == 0) return bgBgra;
    uint32_t inv = 255 - a;
    uint32_t sb = srcBgra & 0xFF;
    uint32_t sg = (srcBgra >> 8) & 0xFF;
    uint32_t sr = (srcBgra >> 16) & 0xFF;
    uint32_t db = bgBgra & 0xFF;
    uint32_t dg = (bgBgra >> 8) & 0xFF;
    uint32_t dr = (bgBgra >> 16) & 0xFF;
    uint32_t ob = (sb * a + db * inv) / 255;
    uint32_t og = (sg * a + dg * inv) / 255;
    uint32_t or_ = (sr * a + dr * inv) / 255;
    return (0xFFu << 24) | (or_ << 16) | (og << 8) | ob;
}

inline uint32_t CheckerBg(int x, int y, uint32_t colA, uint32_t colB) {
    return (((x >> 3) ^ (y >> 3)) & 1) ? colA : colB;
}

// Fast bilinear blend of 4 BGRA pixels using SSE2 16-bit integer math
inline uint32_t BilinearSampleBgra(const uint8_t* p00, const uint8_t* p10,
                                   const uint8_t* p01, const uint8_t* p11,
                                   uint32_t fx8, uint32_t fy8) {
    uint32_t ix8 = 256 - fx8;
    uint32_t iy8 = 256 - fy8;
    uint32_t w00 = (ix8 * iy8) >> 8;
    uint32_t w10 = (fx8 * iy8) >> 8;
    uint32_t w01 = (ix8 * fy8) >> 8;
    uint32_t w11 = (fx8 * fy8) >> 8;

    uint32_t c00, c10, c01, c11;
    std::memcpy(&c00, p00, 4);
    std::memcpy(&c10, p10, 4);
    std::memcpy(&c01, p01, 4);
    std::memcpy(&c11, p11, 4);

    __m128i zero = _mm_setzero_si128();
    __m128i v00 = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(c00)), zero);
    __m128i v10 = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(c10)), zero);
    __m128i v01 = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(c01)), zero);
    __m128i v11 = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(c11)), zero);

    __m128i acc = _mm_add_epi16(
        _mm_add_epi16(_mm_mullo_epi16(v00, _mm_set1_epi16(static_cast<short>(w00))),
                      _mm_mullo_epi16(v10, _mm_set1_epi16(static_cast<short>(w10)))),
        _mm_add_epi16(_mm_mullo_epi16(v01, _mm_set1_epi16(static_cast<short>(w01))),
                      _mm_mullo_epi16(v11, _mm_set1_epi16(static_cast<short>(w11)))));

    acc = _mm_srli_epi16(acc, 8);
    __m128i packed = _mm_packus_epi16(acc, zero);
    return static_cast<uint32_t>(_mm_cvtsi128_si32(packed));
}

} // namespace

ImageCanvas::~ImageCanvas() {
    ReleaseBackbuffer();
    if (zoomCursor_) {
        DestroyCursor(zoomCursor_);
        zoomCursor_ = nullptr;
    }
}

bool ImageCanvas::Create(HWND parent, HINSTANCE hInst, int controlId,
                         SelectionPasteController* overlay, const AppSettings* settings) {
    overlay_ = overlay;
    settings_ = settings;

    static bool classReg = false;
    if (!classReg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(9, 12, 17));
        wc.lpszClassName = L"PixPeekImageCanvas";
        RegisterClassExW(&wc);
        classReg = true;
    }

    hwnd_ = CreateWindowExW(
        0,
        L"PixPeekImageCanvas",
        L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 100, 100,
        parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(controlId)),
        hInst,
        this);
    return hwnd_ != nullptr;
}

LRESULT CALLBACK ImageCanvas::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ImageCanvas* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ImageCanvas*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ImageCanvas*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ImageCanvas::EnsureBackbuffer(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (dibBmp_ && dibW_ == w && dibH_ == h) return;

    ReleaseBackbuffer();
    memDc_ = CreateCompatibleDC(nullptr);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    dibBmp_ = CreateDIBSection(memDc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dibBmp_ && bits) {
        dibOldBmp_ = SelectObject(memDc_, dibBmp_);
        dibBits_ = static_cast<uint8_t*>(bits);
        dibW_ = w;
        dibH_ = h;
    } else {
        ReleaseBackbuffer();
    }
}

void ImageCanvas::ReleaseBackbuffer() {
    if (memDc_ && dibOldBmp_) {
        SelectObject(memDc_, dibOldBmp_);
        dibOldBmp_ = nullptr;
    }
    if (dibBmp_) {
        DeleteObject(dibBmp_);
        dibBmp_ = nullptr;
    }
    if (memDc_) {
        DeleteDC(memDc_);
        memDc_ = nullptr;
    }
    dibBits_ = nullptr;
    dibW_ = 0;
    dibH_ = 0;
    std::vector<uint8_t>().swap(imgCache_);
    std::vector<uint8_t>().swap(baseCache_);
    paintDirtyRects_.clear();
    baseCacheW_ = baseCacheH_ = 0;
    baseCacheValid_ = false;
    imgCachePartial_ = false;
    paintEngine_.ClearTipCache();
    if (fsOverlayFont_) {
        DeleteObject(fsOverlayFont_);
        fsOverlayFont_ = nullptr;
        fsOverlayFontDpi_ = 0;
    }
}

void ImageCanvas::SetImage(ImageBuffer* img, bool resetView) {
    image_ = img;
    if (!image_ || !image_->IsValid()) {
        scrollX_ = scrollY_ = 0;
        UpdateScrollbars();
        Invalidate();
        return;
    }
    if (resetView) {
        if (!lockScroll_) {
            scrollX_ = 0;
            scrollY_ = 0;
        }
        if (!lockZoom_) {
            if (isFullscreen_) {
                ApplyFullscreenFitMode(settings_ ? settings_->fsFitMode : FullscreenFitMode::FitBigOnly);
            } else {
                ApplyFitMode(settings_ ? settings_->fitMode : FitMode::FitBigToDesktop, false);
            }
        } else {
            ClampScroll();
            UpdateScrollbars();
            Invalidate();
        }
    } else {
        ClampScroll();
        UpdateScrollbars();
        Invalidate();
    }
}

void ImageCanvas::SetFullscreen(bool fs) noexcept {
    isFullscreen_ = fs;
    if (!hwnd_) return;
    if (fs) {
        hasHScroll_ = hasVScroll_ = false;
        hoverScrollBar_ = 0;
        if (image_ && image_->IsValid()) {
            ApplyFullscreenFitMode(settings_ ? settings_->fsFitMode : FullscreenFitMode::FitBigOnly);
        }
    } else {
        UpdateScrollbars();
        if (image_ && image_->IsValid() && !lockZoom_) {
            ApplyFitMode(settings_ ? settings_->fitMode : FitMode::FitBigToDesktop, false);
        }
    }
}

void ImageCanvas::SetFullscreenOverlayText(const std::wstring& text) {
    if (fsOverlayText_ == text) return;
    fsOverlayText_ = text;
    if (isFullscreen_ && hwnd_) {
        InvalidateOverlayOnly();
    }
}

void ImageCanvas::ApplyFitMode(FitMode mode, bool /*allowResizeParent*/) {
    if (!image_ || !image_->IsValid() || !hwnd_) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = std::max(1, static_cast<int>(rc.right - rc.left));
    int ch = std::max(1, static_cast<int>(rc.bottom - rc.top));

    RECT workArea{};
    HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(mon, &mi)) {
        workArea = mi.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    }
    int dw = std::max(100, static_cast<int>(workArea.right - workArea.left) - 24);
    int dh = std::max(100, static_cast<int>(workArea.bottom - workArea.top) - 96);

    double iw = static_cast<double>(image_->width);
    double ih = static_cast<double>(image_->height);
    double newZoom = 1.0;

    switch (mode) {
    case FitMode::FitWindowToImage1to1:
    case FitMode::NoFit:
        newZoom = 1.0;
        break;
    case FitMode::FitAllToWindow:
        newZoom = std::min(cw / iw, ch / ih);
        break;
    case FitMode::FitBigToWindow:
        newZoom = (iw > cw || ih > ch) ? std::min(cw / iw, ch / ih) : 1.0;
        break;
    case FitMode::FitWidthToWindow:
        newZoom = cw / iw;
        break;
    case FitMode::FitHeightToWindow:
        newZoom = ch / ih;
        break;
    case FitMode::FitSmallToWindow:
        newZoom = std::max(cw / iw, ch / ih);
        break;
    case FitMode::FitAllToDesktop:
        newZoom = std::min(std::min(cw, dw) / iw, std::min(ch, dh) / ih);
        break;
    case FitMode::FitBigToDesktop:
        if (iw > cw || ih > ch) {
            newZoom = std::min(cw / iw, ch / ih);
        } else if (iw > dw || ih > dh) {
            newZoom = std::min(dw / iw, dh / ih);
        } else {
            newZoom = 1.0;
        }
        break;
    case FitMode::FitWidthToDesktop:
        newZoom = cw / iw;
        break;
    case FitMode::FitHeightToDesktop:
        newZoom = ch / ih;
        break;
    case FitMode::FitSmallToDesktop:
        newZoom = std::max(cw / iw, ch / ih);
        break;
    }

    zoom_ = std::clamp(newZoom, 0.01, 64.0);
    if (!lockScroll_) {
        scrollX_ = 0;
        scrollY_ = 0;
    }
    ClampScroll();
    UpdateScrollbars();
    Invalidate();
    if (onChanged) onChanged();
}

void ImageCanvas::ApplyFullscreenFitMode(FullscreenFitMode mode) {
    if (!image_ || !image_->IsValid() || !hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    double cw = std::max(1, static_cast<int>(rc.right - rc.left));
    double ch = std::max(1, static_cast<int>(rc.bottom - rc.top));
    double iw = static_cast<double>(image_->width);
    double ih = static_cast<double>(image_->height);

    double newZoom = 1.0;
    switch (mode) {
    case FullscreenFitMode::Original1to1: newZoom = 1.0; break;
    case FullscreenFitMode::FitBigOnly:
        newZoom = (iw > cw || ih > ch) ? std::min(cw / iw, ch / ih) : 1.0;
        break;
    case FullscreenFitMode::FitAll:
    case FullscreenFitMode::Stretch:
        newZoom = std::min(cw / iw, ch / ih);
        break;
    case FullscreenFitMode::FitWidth:  newZoom = cw / iw; break;
    case FullscreenFitMode::FitHeight: newZoom = ch / ih; break;
    case FullscreenFitMode::FitSmallSide: newZoom = std::max(cw / iw, ch / ih); break;
    }
    zoom_ = std::clamp(newZoom, 0.01, 64.0);
    scrollX_ = scrollY_ = 0;
    ClampScroll();
    Invalidate();
    if (onChanged) onChanged();
}

void ImageCanvas::SetZoom(double newZoom, int anchorClientX, int anchorClientY) {
    newZoom = std::clamp(newZoom, 0.01, 64.0);
    if (!image_ || !image_->IsValid()) {
        zoom_ = newZoom;
        return;
    }

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = std::max(1, static_cast<int>(rc.right - rc.left));
    int ch = std::max(1, static_cast<int>(rc.bottom - rc.top));
    if (anchorClientX < 0) anchorClientX = cw / 2;
    if (anchorClientY < 0) anchorClientY = ch / 2;

    int ox = 0, oy = 0;
    GetImageOffset(ox, oy);
    double imgX = (anchorClientX - ox) / zoom_;
    double imgY = (anchorClientY - oy) / zoom_;

    zoom_ = newZoom;

    int dispW = std::max(1, static_cast<int>(std::round(image_->width * zoom_)));
    int dispH = std::max(1, static_cast<int>(std::round(image_->height * zoom_)));
    scrollX_ = static_cast<int>(std::round(imgX * zoom_)) - anchorClientX;
    scrollY_ = static_cast<int>(std::round(imgY * zoom_)) - anchorClientY;
    if (dispW <= cw) scrollX_ = 0;
    if (dispH <= ch) scrollY_ = 0;

    ClampScroll();
    UpdateScrollbars();
    Invalidate();
    if (onChanged) onChanged();
}

void ImageCanvas::ZoomIn(int anchorClientX, int anchorClientY) {
    int method = settings_ ? settings_->zoomMethod : 0;
    int stepPct = settings_ ? std::clamp(settings_->zoomStepPercent, 1, 100) : 10;
    double next = zoom_;
    if (method == 2) {
        for (double z : kZoomTable) {
            if (z > zoom_ + 0.001) { next = z; break; }
        }
        if (next == zoom_) next = zoom_ * 1.2;
    } else if (method == 1) {
        next = zoom_ + stepPct / 100.0;
    } else {
        next = zoom_ * (1.0 + stepPct / 100.0);
        if (next - zoom_ < 0.02) next = zoom_ + 0.02;
    }
    SetZoom(next, anchorClientX, anchorClientY);
}

void ImageCanvas::ZoomOut(int anchorClientX, int anchorClientY) {
    int method = settings_ ? settings_->zoomMethod : 0;
    int stepPct = settings_ ? std::clamp(settings_->zoomStepPercent, 1, 100) : 10;
    double next = zoom_;
    if (method == 2) {
        for (int i = static_cast<int>(std::size(kZoomTable)) - 1; i >= 0; --i) {
            if (kZoomTable[i] < zoom_ - 0.001) { next = kZoomTable[i]; break; }
        }
    } else if (method == 1) {
        next = zoom_ - stepPct / 100.0;
    } else {
        next = zoom_ / (1.0 + stepPct / 100.0);
    }
    SetZoom(next, anchorClientX, anchorClientY);
}

void ImageCanvas::Zoom100() {
    SetZoom(1.0);
}

void ImageCanvas::ScrollBy(int dx, int dy) {
    if (!image_ || !image_->IsValid()) return;
    scrollX_ += dx;
    scrollY_ += dy;
    ClampScroll();
    UpdateScrollbars();
    Invalidate();
    if (onChanged) onChanged();
}

void ImageCanvas::SetScrollOffsets(int x, int y) {
    scrollX_ = x;
    scrollY_ = y;
    ClampScroll();
    UpdateScrollbars();
    Invalidate();
}

void ImageCanvas::ScrollToCorner(int numpadKey1to9) {
    if (!image_ || !image_->IsValid()) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int dispW = static_cast<int>(std::round(image_->width * zoom_));
    int dispH = static_cast<int>(std::round(image_->height * zoom_));
    int maxX = std::max(0, dispW - cw);
    int maxY = std::max(0, dispH - ch);

    switch (numpadKey1to9) {
    case 7: scrollX_ = 0;        scrollY_ = 0; break;
    case 8: scrollX_ = maxX / 2; scrollY_ = 0; break;
    case 9: scrollX_ = maxX;     scrollY_ = 0; break;
    case 4: scrollX_ = 0;        scrollY_ = maxY / 2; break;
    case 5: scrollX_ = maxX / 2; scrollY_ = maxY / 2; break;
    case 6: scrollX_ = maxX;     scrollY_ = maxY / 2; break;
    case 1: scrollX_ = 0;        scrollY_ = maxY; break;
    case 2: scrollX_ = maxX / 2; scrollY_ = maxY; break;
    case 3: scrollX_ = maxX;     scrollY_ = maxY; break;
    default: break;
    }
    ClampScroll();
    UpdateScrollbars();
    Invalidate();
}

void ImageCanvas::ClampScroll() {
    if (!image_ || !image_->IsValid() || !hwnd_) {
        scrollX_ = scrollY_ = 0;
        return;
    }
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = std::max(1, static_cast<int>(rc.right - rc.left));
    int ch = std::max(1, static_cast<int>(rc.bottom - rc.top));
    int dispW = std::max(1, static_cast<int>(std::round(image_->width * zoom_)));
    int dispH = std::max(1, static_cast<int>(std::round(image_->height * zoom_)));
    int maxX = std::max(0, dispW - cw);
    int maxY = std::max(0, dispH - ch);
    scrollX_ = std::clamp(scrollX_, 0, maxX);
    scrollY_ = std::clamp(scrollY_, 0, maxY);
}

void ImageCanvas::UpdateScrollbars() {
    if (!hwnd_) return;
    if (isFullscreen_ || !image_ || !image_->IsValid()) {
        hasHScroll_ = hasVScroll_ = false;
        maxScrollX_ = maxScrollY_ = 0;
        hScrollHit_ = hScrollTrack_ = hScrollThumb_ = {};
        vScrollHit_ = vScrollTrack_ = vScrollThumb_ = {};
        hoverScrollBar_ = 0;
        SCROLLINFO si{ sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, 0, 0, 0, 0, 0 };
        SetScrollInfo(hwnd_, SB_HORZ, &si, FALSE);
        SetScrollInfo(hwnd_, SB_VERT, &si, FALSE);
        return;
    }

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = std::max(1, static_cast<int>(rc.right - rc.left));
    int ch = std::max(1, static_cast<int>(rc.bottom - rc.top));
    int dispW = std::max(1, static_cast<int>(std::round(image_->width * zoom_)));
    int dispH = std::max(1, static_cast<int>(std::round(image_->height * zoom_)));

    bool needH = dispW > cw + 2;
    bool needV = dispH > ch + 2;
    hasHScroll_ = needH;
    hasVScroll_ = needV;
    maxScrollX_ = std::max(0, dispW - cw);
    maxScrollY_ = std::max(0, dispH - ch);

    // Keep Win32 SCROLLINFO metadata synchronized (never visibly painted because WM_NCCALCSIZE/WM_NCPAINT suppress native bars)
    SCROLLINFO si{ sizeof(si) };
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = needH ? (dispW - 1) : 0;
    si.nPage = static_cast<UINT>(cw);
    si.nPos = scrollX_;
    SetScrollInfo(hwnd_, SB_HORZ, &si, FALSE);

    si.nMax = needV ? (dispH - 1) : 0;
    si.nPage = static_cast<UINT>(ch);
    si.nPos = scrollY_;
    SetScrollInfo(hwnd_, SB_VERT, &si, FALSE);
    // Strip WS_HSCROLL/WS_VSCROLL so Win32 never reserves NC space or hijacks clicks as HTVSCROLL/HTHSCROLL
    LONG curStyle = GetWindowLongW(hwnd_, GWL_STYLE);
    if (curStyle & (WS_HSCROLL | WS_VSCROLL)) {
        SetWindowLongW(hwnd_, GWL_STYLE, curStyle & ~(WS_HSCROLL | WS_VSCROLL));
    }

    // Compute sleek floating dark overlay pill scrollbar rects (clear of 4px outer window resize border!)
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };
    const int edgePad = S(6);
    const int cornerGap = S(17);
    const int hitDepth = S(18);
    const int minThumb = S(30);

    hScrollHit_ = hScrollTrack_ = hScrollThumb_ = {};
    vScrollHit_ = vScrollTrack_ = vScrollThumb_ = {};

    if (needH) {
        int tx0 = edgePad;
        int tx1 = std::max(tx0 + minThumb, cw - (needV ? cornerGap : edgePad));
        int trackLen = std::max(1, tx1 - tx0);
        int thumbW = std::clamp(static_cast<int>(std::lround(static_cast<double>(trackLen) * cw / dispW)), minThumb, trackLen);
        int travel = std::max(0, trackLen - thumbW);
        int thumbX = tx0 + (maxScrollX_ > 0 ? static_cast<int>(std::lround(static_cast<double>(travel) * scrollX_ / maxScrollX_)) : 0);
        bool active = (hoverScrollBar_ == 1 || dragMode_ == DragMode::ScrollH);
        int thick = active ? S(8) : S(5);
        int ty1 = ch - edgePad;
        int ty0 = ty1 - thick;
        hScrollTrack_ = { tx0, ty0, tx1, ty1 };
        hScrollThumb_ = { thumbX, ty0, thumbX + thumbW, ty1 };
        hScrollHit_   = { tx0, ch - hitDepth, tx1, ch };
    }

    if (needV) {
        int ty0 = edgePad;
        int ty1 = std::max(ty0 + minThumb, ch - (needH ? cornerGap : edgePad));
        int trackLen = std::max(1, ty1 - ty0);
        int thumbH = std::clamp(static_cast<int>(std::lround(static_cast<double>(trackLen) * ch / dispH)), minThumb, trackLen);
        int travel = std::max(0, trackLen - thumbH);
        int thumbY = ty0 + (maxScrollY_ > 0 ? static_cast<int>(std::lround(static_cast<double>(travel) * scrollY_ / maxScrollY_)) : 0);
        bool active = (hoverScrollBar_ == 2 || dragMode_ == DragMode::ScrollV);
        int thick = active ? S(8) : S(5);
        int tx1 = cw - edgePad;
        int tx0 = tx1 - thick;
        vScrollTrack_ = { tx0, ty0, tx1, ty1 };
        vScrollThumb_ = { tx0, thumbY, tx1, thumbY + thumbH };
        vScrollHit_   = { cw - hitDepth, ty0, cw, ty1 };
    }
}

int ImageCanvas::HitTestScrollbar(int cx, int cy) const noexcept {
    if (isFullscreen_ || !image_ || !image_->IsValid()) return 0;
    POINT pt{ cx, cy };
    if (hasVScroll_ && PtInRect(&vScrollHit_, pt)) return 2;
    if (hasHScroll_ && PtInRect(&hScrollHit_, pt)) return 1;
    return 0;
}

void ImageCanvas::InvalidateScrollbarStrips() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    int strip = DpiLayout::Scale(18, dpi);
    if (hasHScroll_ || !IsRectEmpty(&hScrollHit_)) {
        InvalidateClient({ 0, rc.bottom - strip, rc.right, rc.bottom });
    }
    if (hasVScroll_ || !IsRectEmpty(&vScrollHit_)) {
        InvalidateClient({ rc.right - strip, 0, rc.right, rc.bottom });
    }
}

void ImageCanvas::DrawOverlayScrollbars(uint8_t* dibBits, int clientW, int clientH, int strideBytes) {
    if (isFullscreen_ || (!hasHScroll_ && !hasVScroll_)) return;
    const bool dark = !settings_ || settings_->darkMode;
    auto pal = ui26::GetPalette(dark);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

    auto drawBar = [&](bool isHorz, const RECT& track, const RECT& thumb, bool hovered, bool dragging) {
        if (IsRectEmpty(&track) || IsRectEmpty(&thumb)) return;
        const int edgePad = S(6);
        const int thick = (hovered || dragging) ? S(8) : S(5);
        RECT tr = track;
        RECT th = thumb;
        if (isHorz) {
            tr.bottom = clientH - edgePad;
            tr.top = tr.bottom - thick;
            th.bottom = tr.bottom;
            th.top = tr.top;
        } else {
            tr.right = clientW - edgePad;
            tr.left = tr.right - thick;
            th.right = tr.right;
            th.left = tr.left;
        }
        float rad = thick * 0.5f;

        // Subtle dark translucent pill track only when hovered or dragging
        if (hovered || dragging) {
            uint32_t trackCol = dark ? 0x660B1018u : 0x300F172Au;
            ui26::FillRoundedRectAA(dibBits, clientW, clientH, strideBytes,
                                    static_cast<float>(tr.left), static_cast<float>(tr.top),
                                    static_cast<float>(tr.right - tr.left), static_cast<float>(tr.bottom - tr.top),
                                    rad, trackCol);
        }

        // Sleek floating pill thumb with hairline contrast border (legible on both black & white images!)
        uint32_t thumbCol = dragging ? pal.accentTop
                          : hovered  ? (dark ? 0xE6788AA4u : 0xCC475569u)
                                     : (dark ? 0xB84B5B73u : 0x9964748Bu);
        uint32_t borderCol = dragging ? 0x9007131Eu
                           : (dark ? 0x7006090Eu : 0x55FFFFFFu);
        ui26::FillRoundedRectAA(dibBits, clientW, clientH, strideBytes,
                                static_cast<float>(th.left), static_cast<float>(th.top),
                                static_cast<float>(th.right - th.left), static_cast<float>(th.bottom - th.top),
                                rad, thumbCol);
        ui26::StrokeRoundedRectAA(dibBits, clientW, clientH, strideBytes,
                                  static_cast<float>(th.left), static_cast<float>(th.top),
                                  static_cast<float>(th.right - th.left), static_cast<float>(th.bottom - th.top),
                                  rad, 0.9f, borderCol);
    };

    if (hasHScroll_) {
        drawBar(true, hScrollTrack_, hScrollThumb_, hoverScrollBar_ == 1, dragMode_ == DragMode::ScrollH);
    }
    if (hasVScroll_) {
        drawBar(false, vScrollTrack_, vScrollThumb_, hoverScrollBar_ == 2, dragMode_ == DragMode::ScrollV);
    }
}

void ImageCanvas::GetImageOffset(int& outOx, int& outOy) const noexcept {
    outOx = 0;
    outOy = 0;
    if (!image_ || !image_->IsValid() || !hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int dispW = std::max(1, static_cast<int>(std::round(image_->width * zoom_)));
    int dispH = std::max(1, static_cast<int>(std::round(image_->height * zoom_)));
    bool center = isFullscreen_ ? (settings_ ? settings_->fsCenter : true)
                                : (settings_ ? settings_->centerImage : true);

    outOx = (dispW < cw) ? (center ? (cw - dispW) / 2 : 0) : -scrollX_;
    outOy = (dispH < ch) ? (center ? (ch - dispH) / 2 : 0) : -scrollY_;
}

void ImageCanvas::ImageRectToClient(const PixelRect& r, RECT& outRc) const noexcept {
    int ox = 0, oy = 0;
    GetImageOffset(ox, oy);
    outRc.left   = ox + static_cast<LONG>(std::floor(r.x * zoom_));
    outRc.top    = oy + static_cast<LONG>(std::floor(r.y * zoom_));
    outRc.right  = ox + static_cast<LONG>(std::ceil((r.x + r.w) * zoom_));
    outRc.bottom = oy + static_cast<LONG>(std::ceil((r.y + r.h) * zoom_));
}

void ImageCanvas::ClientToImage(int cx, int cy, int32_t& outIx, int32_t& outIy) const noexcept {
    int ox = 0, oy = 0;
    GetImageOffset(ox, oy);
    outIx = static_cast<int32_t>(std::floor((cx - ox) / zoom_));
    outIy = static_cast<int32_t>(std::floor((cy - oy) / zoom_));
}

void ImageCanvas::GetViewportCenterImageCoord(int32_t& outIx, int32_t& outIy) const noexcept {
    if (!hwnd_ || !image_ || !image_->IsValid()) {
        outIx = outIy = 0;
        return;
    }
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    ClientToImage((rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2, outIx, outIy);
    outIx = std::clamp<int32_t>(outIx, 0, static_cast<int32_t>(image_->width) - 1);
    outIy = std::clamp<int32_t>(outIy, 0, static_cast<int32_t>(image_->height) - 1);
}

void ImageCanvas::InvalidateClient(const RECT& rc) {
    if (!hwnd_ || rc.right <= rc.left || rc.bottom <= rc.top) return;
    InvalidateRect(hwnd_, &rc, FALSE);
}

RECT ImageCanvas::BrushRingClientRect(POINT pt) const noexcept {
    RECT rc{};
    if (!paintState_ || !paintState_->IsBrushLike()) return rc;
    int r = static_cast<int>(std::ceil(std::max(1.5, paintState_->ActiveSize() * 0.5 * zoom_) * 1.42)) + 4; // square corners reach r*sqrt2
    rc = { pt.x - r, pt.y - r, pt.x + r + 1, pt.y + r + 1 };
    return rc;
}

void ImageCanvas::InvalidateHoverOverlays(POINT newPt) {
    InvalidateClient(lastRingRc_);
    InvalidateClient(lastCloneMarkRc_);
    InvalidateClient(BrushRingClientRect(newPt));
}

void ImageCanvas::MarkBaseCacheDirty(const RECT& clientRc, bool paintLayerOnly) {
    if (clientRc.right <= clientRc.left || clientRc.bottom <= clientRc.top) return;
    if (!baseCacheValid_) return;
    if (!paintLayerOnly) {
        if (!imgCachePartial_) {
            imgCacheDirtyRc_ = clientRc;
            imgCachePartial_ = true;
        } else {
            UnionRect(&imgCacheDirtyRc_, &imgCacheDirtyRc_, &clientRc);
        }
    }
    // Merge overlapping dirty rects immediately so OnPaint NEVER recomposites the same screen region 24x!
    RECT merged = clientRc;
    for (size_t i = 0; i < paintDirtyRects_.size(); ) {
        RECT inter{};
        if (IntersectRect(&inter, &paintDirtyRects_[i], &merged)) {
            UnionRect(&merged, &merged, &paintDirtyRects_[i]);
            paintDirtyRects_.erase(paintDirtyRects_.begin() + static_cast<ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    if (paintDirtyRects_.size() < 8) {
        paintDirtyRects_.push_back(merged);
    } else {
        UnionRect(&paintDirtyRects_.back(), &paintDirtyRects_.back(), &merged);
    }
}

void ImageCanvas::InvalidateImageSpan(int32_t x0, int32_t y0, int32_t x1, int32_t y1, bool paintLayerOnly) {
    if (!paintState_ || !image_ || !image_->IsValid()) { Invalidate(); return; }
    int32_t basePad = static_cast<int32_t>(std::ceil(paintState_->ActiveSize() * 0.72)) + 3;
    if (paintState_->scatter) basePad += static_cast<int32_t>(std::ceil(std::max(2.0f, paintState_->ActiveSize() * 0.65f))) + 2;

    auto emitSpan = [&](int32_t ax, int32_t ay, int32_t bx, int32_t by) {
        // Subdivide long diagonal segments into tight boxes so diagonal swipes never recomposite the whole viewport!
        int32_t adx = std::abs(bx - ax), ady = std::abs(by - ay);
        int chunks = (adx > 48 && ady > 48) ? std::clamp(std::max(adx, ady) / 64, 2, 6) : 1;
        for (int c = 0; c < chunks; ++c) {
            int32_t sx0 = ax + (bx - ax) * c / chunks;
            int32_t sy0 = ay + (by - ay) * c / chunks;
            int32_t sx1 = ax + (bx - ax) * (c + 1) / chunks;
            int32_t sy1 = ay + (by - ay) * (c + 1) / chunks;
            PixelRect pr{ std::min(sx0, sx1) - basePad, std::min(sy0, sy1) - basePad,
                          std::abs(sx1 - sx0) + 2 * basePad + 1, std::abs(sy1 - sy0) + 2 * basePad + 1 };
            RECT rc{};
            ImageRectToClient(pr, rc);
            InflateRect(&rc, 3, 3);
            MarkBaseCacheDirty(rc, paintLayerOnly);
            InvalidateClient(rc);
        }
    };

    emitSpan(x0, y0, x1, y1);
    if (paintLayerOnly && paintState_->activeTool == PaintTool::Brush && paintState_->mirror != MirrorMode::None) {
        int32_t W = static_cast<int32_t>(image_->width) - 1;
        int32_t H = static_cast<int32_t>(image_->height) - 1;
        if (paintState_->mirror == MirrorMode::Horizontal || paintState_->mirror == MirrorMode::Both)
            emitSpan(W - x0, y0, W - x1, y1);
        if (paintState_->mirror == MirrorMode::Vertical || paintState_->mirror == MirrorMode::Both)
            emitSpan(x0, H - y0, x1, H - y1);
        if (paintState_->mirror == MirrorMode::Both)
            emitSpan(W - x0, H - y0, W - x1, H - y1);
    }
}

void ImageCanvas::InvalidateSelectionOutline(const PixelRect& imgRect) {
    if (imgRect.IsEmpty()) return;
    RECT rc{};
    ImageRectToClient(imgRect, rc);
    const int p = 3; // outer hairline + main line + AA slack
    InvalidateClient({ rc.left - p, rc.top - p, rc.right + p, rc.top + p });         // top
    InvalidateClient({ rc.left - p, rc.bottom - p, rc.right + p, rc.bottom + p });   // bottom
    InvalidateClient({ rc.left - p, rc.top - p, rc.left + p, rc.bottom + p });       // left
    InvalidateClient({ rc.right - p, rc.top - p, rc.right + p, rc.bottom + p });     // right
}

void ImageCanvas::InvalidatePasteArea(const PixelRect& imgRect) {
    if (imgRect.IsEmpty()) return;
    RECT rc{};
    ImageRectToClient(imgRect, rc);
    InflateRect(&rc, 3, 3);
    InvalidateClient(rc);
}

void ImageCanvas::Invalidate() {
    baseCacheValid_ = false;
    imgCachePartial_ = false;
    paintDirtyRects_.clear();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void ImageCanvas::InvalidateOverlayOnly() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void ImageCanvas::DrawSolidSelectionRect(uint8_t* dibBits, int clientW, int clientH, int strideBytes,
                                         const RECT& rc, uint32_t mainCol, bool isPaste) {
    int l = rc.left, t = rc.top, r = rc.right - 1, b = rc.bottom - 1;
    if (r < l || b < t) return;

    // 4 continuous solid lines with ZERO corner dots/squares.
    // Subtle 1px outer dark hairline guarantees visibility on pure white images too.
    const uint32_t outerContrast = isPaste ? 0xB80A1224u : 0xB0000000u;
    for (int x = l - 1; x <= r + 1; ++x) {
        ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, x, t - 1, outerContrast);
        ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, x, b + 1, outerContrast);
    }
    for (int y = t; y <= b; ++y) {
        ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, l - 1, y, outerContrast);
        ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, r + 1, y, outerContrast);
    }

    auto setPx = [&](int x, int y, uint32_t c) {
        if (x < 0 || y < 0 || x >= clientW || y >= clientH) return;
        std::memcpy(dibBits + static_cast<size_t>(y) * strideBytes + static_cast<size_t>(x) * 4, &c, 4);
    };

    for (int x = l; x <= r; ++x) {
        setPx(x, t, mainCol);
        setPx(x, b, mainCol);
    }
    for (int y = t; y <= b; ++y) {
        setPx(l, y, mainCol);
        setPx(r, y, mainCol);
    }

    if (isPaste && (r - l) >= 3 && (b - t) >= 3) {
        // Subtle inner luminous accent line for floating paste preview
        const uint32_t innerGlow = 0xD060A5FAu;
        for (int x = l + 1; x <= r - 1; ++x) {
            ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, x, t + 1, innerGlow);
            ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, x, b - 1, innerGlow);
        }
        for (int y = t + 2; y <= b - 2; ++y) {
            ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, l + 1, y, innerGlow);
            ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, r - 1, y, innerGlow);
        }
    }
}

int ImageCanvas::HitTestRectEdge(const RECT& rc, int cx, int cy) const noexcept {
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    const int hitPad = DpiLayout::Scale(6, dpi);
    int mask = 0;
    if (std::abs(cx - rc.left) <= hitPad && cy >= rc.top - hitPad && cy <= rc.bottom + hitPad) mask |= 1;
    if (std::abs(cy - rc.top) <= hitPad && cx >= rc.left - hitPad && cx <= rc.right + hitPad) mask |= 2;
    if (std::abs(cx - rc.right) <= hitPad && cy >= rc.top - hitPad && cy <= rc.bottom + hitPad) mask |= 4;
    if (std::abs(cy - rc.bottom) <= hitPad && cx >= rc.left - hitPad && cx <= rc.right + hitPad) mask |= 8;
    if ((mask & 1) && (mask & 4)) {
        if (std::abs(cx - rc.left) <= std::abs(cx - rc.right)) mask &= ~4;
        else mask &= ~1;
    }
    if ((mask & 2) && (mask & 8)) {
        if (std::abs(cy - rc.top) <= std::abs(cy - rc.bottom)) mask &= ~8;
        else mask &= ~2;
    }
    return mask;
}

int ImageCanvas::HitTestSelectionEdge(int cx, int cy) const noexcept {
    if (!overlay_ || !overlay_->HasSelection() || !image_ || !image_->IsValid()) return 0;
    RECT selRc{};
    ImageRectToClient(overlay_->SelectionRect(), selRc);
    return HitTestRectEdge(selRc, cx, cy);
}

int ImageCanvas::HitTestPasteEdge(int cx, int cy) const noexcept {
    if (!overlay_ || !overlay_->HasFloatingPaste() || !image_ || !image_->IsValid()) return 0;
    RECT pasteRc{};
    ImageRectToClient(overlay_->FloatingPaste().Rect(), pasteRc);
    return HitTestRectEdge(pasteRc, cx, cy);
}

HCURSOR ImageCanvas::CursorForEdgeMask(int mask) const noexcept {
    if (mask == (1 | 2) || mask == (4 | 8)) return LoadCursorW(nullptr, IDC_SIZENWSE);
    if (mask == (4 | 2) || mask == (1 | 8)) return LoadCursorW(nullptr, IDC_SIZENESW);
    if (mask & (1 | 4)) return LoadCursorW(nullptr, IDC_SIZEWE);
    if (mask & (2 | 8)) return LoadCursorW(nullptr, IDC_SIZENS);
    return LoadCursorW(nullptr, IDC_ARROW);
}

HCURSOR ImageCanvas::GetZoomCursor() noexcept {
    if (zoomCursor_) return zoomCursor_;
    const int sz = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = sz;
    bi.bV5Height = -sz;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    if (hdc) ReleaseDC(nullptr, hdc);
    if (!hColor || !bits) {
        if (hColor) DeleteObject(hColor);
        return LoadCursorW(nullptr, IDC_ARROW);
    }

    auto* px = static_cast<uint8_t*>(bits);
    std::memset(px, 0, sz * sz * 4);
    const int stride = sz * 4;

    // Premultiplied-safe alpha helper for cursor ARGB
    auto putPx = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (x < 0 || y < 0 || x >= sz || y >= sz || a == 0) return;
        uint8_t* p = px + y * stride + x * 4;
        uint32_t oa = p[3];
        if (oa == 0) {
            p[0] = b; p[1] = g; p[2] = r; p[3] = a;
        } else {
            uint32_t inv = 255 - a;
            uint32_t outA = a + (oa * inv + 127) / 255;
            if (outA > 0) {
                p[0] = static_cast<uint8_t>((b * a + p[0] * oa * inv / 255) / outA);
                p[1] = static_cast<uint8_t>((g * a + p[1] * oa * inv / 255) / outA);
                p[2] = static_cast<uint8_t>((r * a + p[2] * oa * inv / 255) / outA);
                p[3] = static_cast<uint8_t>(std::min<uint32_t>(255, outA));
            }
        }
    };

    auto drawCircle = [&](float cx, float cy, float rad, float thick, bool fill, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        for (int y = 0; y < sz; ++y) {
            for (int x = 0; x < sz; ++x) {
                float dx = (x + 0.5f) - cx;
                float dy = (y + 0.5f) - cy;
                float dist = std::sqrt(dx * dx + dy * dy);
                float d = fill ? (dist - rad) : (std::fabs(dist - rad) - thick * 0.5f);
                if (d < 0.75f) {
                    float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                    putPx(x, y, r, g, b, static_cast<uint8_t>(a * cov + 0.5f));
                }
            }
        }
    };

    auto drawSeg = [&](float x0, float y0, float x1, float y1, float thick, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        float dx = x1 - x0, dy = y1 - y0;
        float len2 = dx * dx + dy * dy;
        for (int y = 0; y < sz; ++y) {
            for (int x = 0; x < sz; ++x) {
                float fx = x + 0.5f, fy = y + 0.5f;
                float t = len2 > 1e-6f ? std::clamp(((fx - x0) * dx + (fy - y0) * dy) / len2, 0.0f, 1.0f) : 0.0f;
                float qx = x0 + t * dx - fx, qy = y0 + t * dy - fy;
                float d = std::sqrt(qx * qx + qy * qy) - thick * 0.5f;
                if (d < 0.75f) {
                    float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                    putPx(x, y, r, g, b, static_cast<uint8_t>(a * cov + 0.5f));
                }
            }
        }
    };

    // Crisp 2026 magnifying glass with '+' centered at (12, 12), visible on both light & dark images
    drawCircle(12.0f, 12.0f, 8.2f, 0.0f, true, 240, 248, 255, 64);        // subtle glass lens tint
    drawSeg(18.2f, 18.2f, 27.5f, 27.5f, 5.2f, 15, 20, 30, 235);          // handle outer dark outline
    drawCircle(12.0f, 12.0f, 9.0f, 3.6f, false, 15, 20, 30, 235);        // rim outer dark outline
    drawSeg(18.2f, 18.2f, 27.2f, 27.2f, 2.8f, 255, 255, 255, 255);       // crisp white handle
    drawCircle(12.0f, 12.0f, 9.0f, 1.8f, false, 255, 255, 255, 255);     // crisp white lens rim
    // '+' sign inside lens (dark halo + white core)
    drawSeg(8.5f, 12.0f, 15.5f, 12.0f, 3.2f, 15, 20, 30, 220);
    drawSeg(12.0f, 8.5f, 12.0f, 15.5f, 3.2f, 15, 20, 30, 220);
    drawSeg(8.7f, 12.0f, 15.3f, 12.0f, 1.6f, 255, 255, 255, 255);
    drawSeg(12.0f, 8.7f, 12.0f, 15.3f, 1.6f, 255, 255, 255, 255);

    HBITMAP hMask = CreateBitmap(sz, sz, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = FALSE;
    ii.xHotspot = 12;
    ii.yHotspot = 12;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    zoomCursor_ = CreateIconIndirect(&ii);

    DeleteObject(hColor);
    DeleteObject(hMask);
    return zoomCursor_ ? zoomCursor_ : LoadCursorW(nullptr, IDC_ARROW);
}

void ImageCanvas::ZoomToSelection(PixelRect sr) {
    if (!image_ || !image_->IsValid() || sr.IsEmpty() || !hwnd_) return;
    RECT cli{};
    GetClientRect(hwnd_, &cli);
    int cw = std::max(1, static_cast<int>(cli.right - cli.left));
    int ch = std::max(1, static_cast<int>(cli.bottom - cli.top));

    // Scale so the selected piece fills ~2/3 of the viewport (leaving context around it)
    const double targetFrac = 2.0 / 3.0;
    double nz = std::min((cw * targetFrac) / sr.w, (ch * targetFrac) / sr.h);
    nz = std::clamp(nz, 0.01, 64.0);

    // Clear selection right away (sr is passed by value, so safe from aliasing!)
    overlay_->ClearAll();
    zoom_ = nz;

    // Update scrollbars first so GetClientRect reflects final viewport size after scrollbars appear
    UpdateScrollbars();
    GetClientRect(hwnd_, &cli);
    int cw2 = std::max(1, static_cast<int>(cli.right - cli.left));
    int ch2 = std::max(1, static_cast<int>(cli.bottom - cli.top));

    int dispW = std::max(1, static_cast<int>(std::round(image_->width * zoom_)));
    int dispH = std::max(1, static_cast<int>(std::round(image_->height * zoom_)));
    double centerImgX = sr.x + sr.w * 0.5;
    double centerImgY = sr.y + sr.h * 0.5;
    scrollX_ = (dispW > cw2) ? static_cast<int>(std::round(centerImgX * zoom_)) - cw2 / 2 : 0;
    scrollY_ = (dispH > ch2) ? static_cast<int>(std::round(centerImgY * zoom_)) - ch2 / 2 : 0;

    ClampScroll();
    UpdateScrollbars();
    Invalidate();
    if (onChanged) onChanged();
}

uint32_t ImageCanvas::SampleCompositePixel(int32_t ix, int32_t iy) const noexcept {
    if (!image_ || !image_->IsValid() ||
        ix < 0 || iy < 0 ||
        ix >= static_cast<int32_t>(image_->width) ||
        iy >= static_cast<int32_t>(image_->height)) {
        return 0;
    }
    uint32_t basePx = 0;
    std::memcpy(&basePx, image_->Row(static_cast<uint32_t>(iy)) + static_cast<size_t>(ix) * 4, 4);
    if (paintLayer_ && paintLayer_->IsValid() &&
        paintLayer_->width == image_->width && paintLayer_->height == image_->height) {
        uint32_t lp = 0;
        std::memcpy(&lp, paintLayer_->Row(static_cast<uint32_t>(iy)) + static_cast<size_t>(ix) * 4, 4);
        if ((lp >> 24) > 0) {
            basePx = BlendAlphaOverBg(lp, basePx);
        }
    }
    return basePx;
}

void ImageCanvas::DrawOverlay(uint8_t* dibBits, int clientW, int clientH, int strideBytes) {
    if (!overlay_ || !image_ || !image_->IsValid()) return;

    if (overlay_->HasFloatingPaste()) {
        const auto& paste = overlay_->FloatingPaste();
        RECT sr{};
        ImageRectToClient(paste.Rect(), sr);

        int dx0 = std::max<int>(std::max<int>(0, paintClip_.left), sr.left);
        int dy0 = std::max<int>(std::max<int>(0, paintClip_.top), sr.top);
        int dx1 = std::min<int>(std::min<int>(clientW, paintClip_.right), sr.right);
        int dy1 = std::min<int>(std::min<int>(clientH, paintClip_.bottom), sr.bottom);

        int srW = std::max<int>(1, sr.right - sr.left);
        int srH = std::max<int>(1, sr.bottom - sr.top);
        const ImageBuffer& clip = paste.clipNative;
        bool blendAlpha = clip.hasAlpha;
        const InlineTextOverlayInfo ito = getInlineTextOverlay ? getInlineTextOverlay() : InlineTextOverlayInfo{};

        // For inline on-canvas text editing: draw sleek translucent glass box behind the live text
        if (ito.active) {
            const uint32_t glassCol = ito.selectAll ? 0x4428B2F5u : 0x36FFFFFFu;
            for (int cy = dy0; cy < dy1; ++cy) {
                for (int cx = dx0; cx < dx1; ++cx) {
                    ui26::BlendPixel(dibBits, clientW, clientH, strideBytes, cx, cy, glassCol);
                }
            }
        }

        // Render clipNative visually scaled by canvas zoom without mutating target image
        for (int cy = dy0; cy < dy1; ++cy) {
            double fy = (static_cast<double>(cy - sr.top) + 0.5) * clip.height / srH - 0.5;
            int iy = std::clamp(static_cast<int>(std::floor(fy + (zoom_ >= 1.0 ? 0.5 : 0.0))),
                                0, static_cast<int>(clip.height) - 1);
            const uint8_t* sRow = clip.Row(static_cast<uint32_t>(iy));
            uint8_t* dRow = dibBits + static_cast<size_t>(cy) * strideBytes;

            for (int cx = dx0; cx < dx1; ++cx) {
                double fx = (static_cast<double>(cx - sr.left) + 0.5) * clip.width / srW - 0.5;
                int ix = std::clamp(static_cast<int>(std::floor(fx + (zoom_ >= 1.0 ? 0.5 : 0.0))),
                                    0, static_cast<int>(clip.width) - 1);
                uint32_t sp;
                std::memcpy(&sp, sRow + ix * 4, 4);
                if (!blendAlpha || (sp >> 24) == 255) {
                    sp |= 0xFF000000u;
                    std::memcpy(dRow + cx * 4, &sp, 4);
                } else if ((sp >> 24) > 0) {
                    uint32_t dp;
                    std::memcpy(&dp, dRow + cx * 4, 4);
                    dp = BlendAlphaOverBg(sp, dp);
                    std::memcpy(dRow + cx * 4, &dp, 4);
                }
            }
        }

        if (ito.active) {
            // Crisp 1px cyan rounded box border + blinking vertical caret '|' (matches inline text mockup)
            ui26::StrokeRoundedRectAA(dibBits, clientW, clientH, strideBytes,
                                      static_cast<float>(sr.left) + 0.5f, static_cast<float>(sr.top) + 0.5f,
                                      static_cast<float>(srW) - 1.0f, static_cast<float>(srH) - 1.0f,
                                      4.0f, 1.3f, 0xFF28B2F5u);
            if (ito.caretVisible && clip.width > 0 && clip.height > 0) {
                float sx = static_cast<float>(srW) / static_cast<float>(clip.width);
                float sy = static_cast<float>(srH) / static_cast<float>(clip.height);
                float cx = sr.left + ito.caretX * sx;
                float cy0 = sr.top + ito.caretY * sy;
                float cy1 = cy0 + std::max(10.0f, ito.caretH * sy);
                ui26::DrawLineAA(dibBits, clientW, clientH, strideBytes, cx + 1.0f, cy0, cx + 1.0f, cy1, 1.6f, 0xC0FFFFFFu);
                ui26::DrawLineAA(dibBits, clientW, clientH, strideBytes, cx, cy0, cx, cy1, 1.6f, 0xFF0D1117u);
            }
        } else {
            DrawSolidSelectionRect(dibBits, clientW, clientH, strideBytes, sr, 0xFF3B82F6u, true);
        }
    } else if (hasDraftSel_ && !draftSel_.IsEmpty()) {
        RECT sr{};
        ImageRectToClient(draftSel_, sr);
        DrawSolidSelectionRect(dibBits, clientW, clientH, strideBytes, sr, 0xFFFFFFFFu, false);
    } else if (overlay_->HasSelection()) {
        RECT sr{};
        ImageRectToClient(overlay_->SelectionRect(), sr);
        DrawSolidSelectionRect(dibBits, clientW, clientH, strideBytes, sr, 0xFFFFFFFFu, false);
    }

    lastRingRc_ = {};
    lastCloneMarkRc_ = {};
    // Paint tool live overlays (brush preview ring, clone source crosshair, eyedropper color ring)
    if (!isFullscreen_ && paintState_ && paintState_->panelOpen && paintState_->activeTool != PaintTool::Pointer) {
        int ox = 0, oy = 0;
        GetImageOffset(ox, oy);

        // Live 60-FPS analytic SDF Shape preview while dragging (0ms full-res cost until mouse release!)
        if (dragMode_ == DragMode::DrawShape && image_) {
            float sx0 = ox + static_cast<float>(shapeStartImgX_ * zoom_);
            float sy0 = oy + static_cast<float>(shapeStartImgY_ * zoom_);
            float sx1 = ox + static_cast<float>(shapeCurImgX_ * zoom_);
            float sy1 = oy + static_cast<float>(shapeCurImgY_ * zoom_);
            RECT imgClip{
                std::max(0, ox),
                std::max(0, oy),
                std::min(clientW, ox + static_cast<int>(std::ceil(image_->width * zoom_))),
                std::min(clientH, oy + static_cast<int>(std::ceil(image_->height * zoom_)))
            };
            PaintEngine::RenderShapeOnDib(dibBits, clientW, clientH, strideBytes,
                                          sx0, sy0, sx1, sy1, *paintState_,
                                          static_cast<float>(zoom_), &imgClip);
        }

        // Clone / Heal source crosshair indicator
        if ((paintState_->activeTool == PaintTool::Clone || paintState_->activeTool == PaintTool::Heal) &&
            paintState_->hasCloneSource) {
            int32_t sx = paintState_->cloneSrcX;
            int32_t sy = paintState_->cloneSrcY;
            if (dragMode_ == DragMode::PaintStroke && paintState_->cloneOffsetLocked) {
                sx = lastPaintImgX_ + paintState_->cloneOffsetX;
                sy = lastPaintImgY_ + paintState_->cloneOffsetY;
            }
            float scx = ox + static_cast<float>((sx + 0.5) * zoom_);
            float scy = oy + static_cast<float>((sy + 0.5) * zoom_);
            lastCloneMarkRc_ = { static_cast<LONG>(scx) - 14, static_cast<LONG>(scy) - 14,
                                 static_cast<LONG>(scx) + 15, static_cast<LONG>(scy) + 15 };
            ui26::DrawCircleAA(dibBits, clientW, clientH, strideBytes, scx, scy, 7.0f, 2.4f, false, 0xCC000000u);
            ui26::DrawCircleAA(dibBits, clientW, clientH, strideBytes, scx, scy, 7.0f, 1.2f, false, 0xFF60A5FAu);
            ui26::DrawLineAA(dibBits, clientW, clientH, strideBytes, scx - 10.0f, scy, scx + 10.0f, scy, 1.2f, 0xFFFFFFFFu);
            ui26::DrawLineAA(dibBits, clientW, clientH, strideBytes, scx, scy - 10.0f, scx, scy + 10.0f, 1.2f, 0xFFFFFFFFu);
        }

        if (hoverInCanvas_) {
            float hx = static_cast<float>(hoverClientPt_.x);
            float hy = static_cast<float>(hoverClientPt_.y);
            if (paintState_->IsBrushLike()) {
                lastRingRc_ = BrushRingClientRect(hoverClientPt_);
                float r = std::max(1.5f, static_cast<float>(paintState_->ActiveSize() * 0.5 * zoom_));
                const PaintTool t = paintState_->activeTool;
                const bool shaped = (t == PaintTool::Brush || t == PaintTool::Eraser || t == PaintTool::Clone);
                const BrushShape shape = shaped ? paintState_->brushShape : BrushShape::Round;
                const float angle = shaped ? static_cast<float>(paintState_->angleDeg) : 0.0f;
                const float round01 = shaped ? std::clamp(paintState_->roundness, 15, 100) / 100.0f : 1.0f;
                if (shape == BrushShape::Round && round01 >= 0.999f) {
                    ui26::DrawCircleAA(dibBits, clientW, clientH, strideBytes, hx, hy, r + 0.8f, 1.6f, false, 0xA0000000u);
                    ui26::DrawCircleAA(dibBits, clientW, clientH, strideBytes, hx, hy, r, 1.2f, false, 0xF0FFFFFFu);
                } else {
                    // Cursor outline = 100% exact boundary of DabMask::Eval (sharp vertices for Square/Hexagon/Cross, 96-pt exact ShapeNormUnit curve for Star4/Star6/Calligraphy/Oval)
                    float xs[96], ys[96];
                    int vCount = 0;
                    const float angRad = angle * (3.14159265f / 180.0f);
                    const float ca = std::cos(angRad), sa = std::sin(angRad);
                    auto pushLocal = [&](float lx, float ly) {
                        ly *= round01;
                        xs[vCount] = lx * ca - ly * sa;
                        ys[vCount] = lx * sa + ly * ca;
                        ++vCount;
                    };
                    if (shape == BrushShape::Square) {
                        pushLocal(-r, -r); pushLocal(r, -r); pushLocal(r, r); pushLocal(-r, r);
                    } else if (shape == BrushShape::Hexagon) {
                        const float hr = r * 0.92f;
                        const float rx = hr / 0.8660254f;
                        for (int i = 0; i < 6; ++i) {
                            float a = i * (3.14159265f / 3.0f);
                            pushLocal(std::cos(a) * rx, std::sin(a) * rx);
                        }
                    } else if (shape == BrushShape::Cross) {
                        const float a = r * 0.34f;
                        pushLocal(-a, -r); pushLocal(a, -r); pushLocal(a, -a);
                        pushLocal(r, -a);  pushLocal(r, a);  pushLocal(a, a);
                        pushLocal(a, r);   pushLocal(-a, r); pushLocal(-a, a);
                        pushLocal(-r, a);  pushLocal(-r, -a); pushLocal(-a, -a);
                    } else {
                        vCount = 96;
                        PaintEngine::BuildBrushOutline(shape, r, angle, round01, xs, ys, vCount);
                    }
                    for (int pass = 0; pass < 2; ++pass) {
                        const float grow = pass == 0 ? 0.8f : 0.0f;
                        const float width = pass == 0 ? 1.6f : 1.1f;
                        const uint32_t col = pass == 0 ? 0xA0000000u : 0xF0FFFFFFu;
                        for (int i = 0; i < vCount; ++i) {
                            int j = (i + 1) % vCount;
                            float li = std::sqrt(xs[i] * xs[i] + ys[i] * ys[i]);
                            float lj = std::sqrt(xs[j] * xs[j] + ys[j] * ys[j]);
                            float gi = li > 0.01f ? (li + grow) / li : 1.0f;
                            float gj = lj > 0.01f ? (lj + grow) / lj : 1.0f;
                            ui26::DrawLineAA(dibBits, clientW, clientH, strideBytes,
                                             hx + xs[i] * gi, hy + ys[i] * gi, hx + xs[j] * gj, hy + ys[j] * gj,
                                             width, col);
                        }
                    }
                }
            }
        }
    }

    DrawOverlayScrollbars(dibBits, clientW, clientH, strideBytes);
}

void ImageCanvas::RenderEmptyState(HDC hdc, int cw, int ch) {
    bool dark = !settings_ || settings_->darkMode;
    auto pal = ui26::GetPalette(dark);
    int strideBytes = cw * 4;
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);

    // 1. Deep midnight obsidian backdrop + subtle dot grid (1-to-1 with Image 1!)
    ui26::FillRectSolid(dibBits_, cw, ch, strideBytes, 0, 0, cw, ch, pal.canvasBg);
    const int gridStep = std::max(14, DpiLayout::Scale(20, dpi));
    const uint32_t dotCol = dark ? 0xFF171C26u : 0xFFD2D8E4u;
    for (int gy = gridStep / 2; gy < ch; gy += gridStep) {
        uint32_t* row = reinterpret_cast<uint32_t*>(dibBits_ + static_cast<size_t>(gy) * strideBytes);
        for (int gx = gridStep / 2; gx < cw; gx += gridStep) {
            row[gx] = dotCol;
        }
    }

    // 2. Centered elevated glass drop-zone card
    int cardW = std::min(cw - DpiLayout::Scale(32, dpi), DpiLayout::Scale(496, dpi));
    int cardH = std::min(ch - DpiLayout::Scale(28, dpi), DpiLayout::Scale(334, dpi));
    int cardX = (cw - cardW) / 2;
    int cardY = std::max(DpiLayout::Scale(14, dpi), (ch - cardH) / 2);
    float cardRad = static_cast<float>(DpiLayout::Scale(18, dpi));

    uint32_t cardFill = dark ? 0xFF0E1219u : 0xFFFAFBFEu;
    uint32_t cardBorder = dark ? 0xFF1C2331u : 0xFFD8DEE9u;
    ui26::FillRoundedRectAA(dibBits_, cw, ch, strideBytes,
                            static_cast<float>(cardX), static_cast<float>(cardY),
                            static_cast<float>(cardW), static_cast<float>(cardH),
                            cardRad, cardFill);
    ui26::StrokeRoundedRectAA(dibBits_, cw, ch, strideBytes,
                              static_cast<float>(cardX), static_cast<float>(cardY),
                              static_cast<float>(cardW), static_cast<float>(cardH),
                              cardRad, 1.0f, cardBorder);

    // 3. Top upload icon rounded badge (54x54, soft cyan tint + border)
    int badgeSz = DpiLayout::Scale(54, dpi);
    int badgeX = (cw - badgeSz) / 2;
    int badgeY = cardY + DpiLayout::Scale(28, dpi);
    float badgeRad = static_cast<float>(DpiLayout::Scale(13, dpi));
    ui26::FillRoundedRectAA(dibBits_, cw, ch, strideBytes,
                            static_cast<float>(badgeX), static_cast<float>(badgeY),
                            static_cast<float>(badgeSz), static_cast<float>(badgeSz),
                            badgeRad, dark ? 0xFF102232u : 0xFFE6F4FDu);
    ui26::StrokeRoundedRectAA(dibBits_, cw, ch, strideBytes,
                              static_cast<float>(badgeX), static_cast<float>(badgeY),
                              static_cast<float>(badgeSz), static_cast<float>(badgeSz),
                              badgeRad, 1.0f, dark ? 0xFF1D415Cu : 0xFFBAE6FDu);
    ui26::DrawVectorIcon(dibBits_, cw, ch, strideBytes, ui26::IconId::UploadTray,
                         badgeX + badgeSz * 0.5f, badgeY + badgeSz * 0.5f,
                         static_cast<float>(DpiLayout::Scale(22, dpi)), pal.accentText);

    // 4. Two side-by-side CTA buttons: [Открыть] / [Open] + [Из буфера] / [Paste]
    int btnH = DpiLayout::Scale(38, dpi);
    int btnY = cardY + DpiLayout::Scale(146, dpi);
    int btnGap = DpiLayout::Scale(10, dpi);
    int openBtnW = DpiLayout::Scale(164, dpi);
    int pasteBtnW = DpiLayout::Scale(132, dpi);
    int totalBtnW = openBtnW + btnGap + pasteBtnW;
    int bx0 = (cw - totalBtnW) / 2;
    float btnRad = static_cast<float>(DpiLayout::Scale(9, dpi));

    emptyBtnRect_ = { bx0, btnY, bx0 + openBtnW, btnY + btnH };
    emptyPasteBtnRect_ = { bx0 + openBtnW + btnGap, btnY, bx0 + totalBtnW, btnY + btnH };

    ui26::FillRoundedRectAA(dibBits_, cw, ch, strideBytes,
                            static_cast<float>(emptyBtnRect_.left), static_cast<float>(emptyBtnRect_.top),
                            static_cast<float>(openBtnW), static_cast<float>(btnH), btnRad,
                            emptyBtnHover_ ? pal.accentHoverTop : pal.accentTop,
                            emptyBtnHover_ ? pal.accentHoverBot : pal.accentBot);
    ui26::DrawVectorIcon(dibBits_, cw, ch, strideBytes, ui26::IconId::Open,
                         static_cast<float>(emptyBtnRect_.left + DpiLayout::Scale(22, dpi)),
                         emptyBtnRect_.top + btnH * 0.5f,
                         static_cast<float>(DpiLayout::Scale(15, dpi)), 0xFF07131Eu);

    ui26::FillRoundedRectAA(dibBits_, cw, ch, strideBytes,
                            static_cast<float>(emptyPasteBtnRect_.left), static_cast<float>(emptyPasteBtnRect_.top),
                            static_cast<float>(pasteBtnW), static_cast<float>(btnH), btnRad,
                            emptyPasteBtnHover_ ? pal.hoverFill : pal.controlFill);
    ui26::StrokeRoundedRectAA(dibBits_, cw, ch, strideBytes,
                              static_cast<float>(emptyPasteBtnRect_.left), static_cast<float>(emptyPasteBtnRect_.top),
                              static_cast<float>(pasteBtnW), static_cast<float>(btnH), btnRad, 1.0f,
                              emptyPasteBtnHover_ ? pal.hoverBorder : pal.borderSubtle);
    ui26::DrawVectorIcon(dibBits_, cw, ch, strideBytes, ui26::IconId::Paste1to1,
                         static_cast<float>(emptyPasteBtnRect_.left + DpiLayout::Scale(20, dpi)),
                         emptyPasteBtnRect_.top + btnH * 0.5f,
                         static_cast<float>(DpiLayout::Scale(14, dpi)), pal.textPrimary,
                         emptyPasteBtnHover_ ? pal.hoverFill : pal.controlFill);

    // 5. Format pills row: HEIC, AVIF, RAW, GIF, WebP, SVG, PNG · JPG
    const wchar_t* fmts[] = { L"HEIC", L"AVIF", L"RAW", L"GIF", L"WebP", L"SVG", L"PNG · JPG" };
    constexpr int fmtCount = 7;
    HFONT titleFont = DpiLayout::CreateUiFont(dpi, 15, true);
    HFONT btnFont   = DpiLayout::CreateUiFont(dpi, 9, true);
    HFONT chipFont  = DpiLayout::CreateUiFont(dpi, 7, false);
    HFONT keyFont   = DpiLayout::CreateUiFont(dpi, 8, true);

    int chipWidths[fmtCount]{};
    int chipGap = DpiLayout::Scale(6, dpi);
    int totalChipsW = 0;
    for (int i = 0; i < fmtCount; ++i) {
        SIZE sz = DpiLayout::MeasureText(memDc_, chipFont, fmts[i]);
        chipWidths[i] = sz.cx + DpiLayout::Scale(14, dpi);
        totalChipsW += chipWidths[i] + (i > 0 ? chipGap : 0);
    }
    int chipY = cardY + DpiLayout::Scale(204, dpi);
    int chipH = DpiLayout::Scale(22, dpi);
    int cx = (cw - totalChipsW) / 2;
    float chipRad = static_cast<float>(DpiLayout::Scale(6, dpi));
    for (int i = 0; i < fmtCount; ++i) {
        ui26::FillRoundedRectAA(dibBits_, cw, ch, strideBytes,
                                static_cast<float>(cx), static_cast<float>(chipY),
                                static_cast<float>(chipWidths[i]), static_cast<float>(chipH),
                                chipRad, pal.chipFill);
        ui26::StrokeRoundedRectAA(dibBits_, cw, ch, strideBytes,
                                  static_cast<float>(cx), static_cast<float>(chipY),
                                  static_cast<float>(chipWidths[i]), static_cast<float>(chipH),
                                  chipRad, 1.0f, pal.chipBorder);
        cx += chipWidths[i] + chipGap;
    }

    // 6. Subtle horizontal divider inside card
    int divY = cardY + DpiLayout::Scale(244, dpi);
    ui26::FillRectSolid(dibBits_, cw, ch, strideBytes,
                        cardX + DpiLayout::Scale(28, dpi), divY,
                        cardX + cardW - DpiLayout::Scale(28, dpi), divY + 1, pal.divider);

    // 7. 4 Shortcut keycap columns below divider
    const wchar_t* keys[]   = { L"O", L"Ctrl+V", L"T", L"P" };
    const wchar_t* labels[] = {
        i18n::Tr(L"Открыть",   L"Open"),
        i18n::Tr(L"Буфер",     L"Paste"),
        i18n::Tr(L"Миниатюры", L"Thumbnails"),
        i18n::Tr(L"Настройки", L"Settings")
    };
    int colAreaW = cardW - DpiLayout::Scale(64, dpi);
    int colW = colAreaW / 4;
    int colStartX = cardX + DpiLayout::Scale(32, dpi);
    int keyY = divY + DpiLayout::Scale(18, dpi);
    int keyH = DpiLayout::Scale(22, dpi);
    for (int i = 0; i < 4; ++i) {
        int colCx = colStartX + i * colW + colW / 2;
        SIZE ksz = DpiLayout::MeasureText(memDc_, keyFont, keys[i]);
        int kw = std::max(DpiLayout::Scale(24, dpi), static_cast<int>(ksz.cx) + DpiLayout::Scale(14, dpi));
        int kx = colCx - kw / 2;
        ui26::FillRoundedRectAA(dibBits_, cw, ch, strideBytes,
                                static_cast<float>(kx), static_cast<float>(keyY),
                                static_cast<float>(kw), static_cast<float>(keyH),
                                static_cast<float>(DpiLayout::Scale(5, dpi)), pal.chipFill);
        ui26::StrokeRoundedRectAA(dibBits_, cw, ch, strideBytes,
                                  static_cast<float>(kx), static_cast<float>(keyY),
                                  static_cast<float>(kw), static_cast<float>(keyH),
                                  static_cast<float>(DpiLayout::Scale(5, dpi)), 1.0f, pal.chipBorder);
    }

    // Draw all ClearType text cleanly onto memDc_
    SetBkMode(memDc_, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(memDc_, titleFont));
    SetTextColor(memDc_, ui26::ArgbToColorRef(pal.textPrimary));
    RECT rTitle{ cardX + 20, cardY + DpiLayout::Scale(96, dpi), cardX + cardW - 20, cardY + DpiLayout::Scale(128, dpi) };
    DrawTextW(memDc_, i18n::Tr(L"Перетащите фото сюда", L"Drop an image here"), -1, &rTitle, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(memDc_, btnFont);
    SetTextColor(memDc_, RGB(7, 19, 30));
    RECT rOpenTxt{ emptyBtnRect_.left + DpiLayout::Scale(32, dpi), emptyBtnRect_.top, emptyBtnRect_.right - DpiLayout::Scale(10, dpi), emptyBtnRect_.bottom };
    DrawTextW(memDc_, i18n::Tr(L"Открыть файл", L"Open File"), -1, &rOpenTxt, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SetTextColor(memDc_, ui26::ArgbToColorRef(pal.textPrimary));
    RECT rPasteTxt{ emptyPasteBtnRect_.left + DpiLayout::Scale(28, dpi), emptyPasteBtnRect_.top, emptyPasteBtnRect_.right - DpiLayout::Scale(8, dpi), emptyPasteBtnRect_.bottom };
    DrawTextW(memDc_, i18n::Tr(L"Из буфера", L"Paste"), -1, &rPasteTxt, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(memDc_, chipFont);
    SetTextColor(memDc_, ui26::ArgbToColorRef(pal.textSecondary));
    cx = (cw - totalChipsW) / 2;
    for (int i = 0; i < fmtCount; ++i) {
        RECT cr{ cx, chipY, cx + chipWidths[i], chipY + chipH };
        DrawTextW(memDc_, fmts[i], -1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        cx += chipWidths[i] + chipGap;
    }

    for (int i = 0; i < 4; ++i) {
        int colCx = colStartX + i * colW + colW / 2;
        SIZE ksz = DpiLayout::MeasureText(memDc_, keyFont, keys[i]);
        int kw = std::max(DpiLayout::Scale(24, dpi), static_cast<int>(ksz.cx) + DpiLayout::Scale(14, dpi));
        int kx = colCx - kw / 2;
        SelectObject(memDc_, keyFont);
        SetTextColor(memDc_, ui26::ArgbToColorRef(pal.textPrimary));
        RECT kr{ kx, keyY, kx + kw, keyY + keyH };
        DrawTextW(memDc_, keys[i], -1, &kr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        SelectObject(memDc_, chipFont);
        SetTextColor(memDc_, ui26::ArgbToColorRef(pal.textMuted));
        RECT lr{ colStartX + i * colW, keyY + keyH + DpiLayout::Scale(5, dpi),
                 colStartX + (i + 1) * colW, keyY + keyH + DpiLayout::Scale(22, dpi) };
        DrawTextW(memDc_, labels[i], -1, &lr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(memDc_, oldF);
    DeleteObject(titleFont);
    DeleteObject(btnFont);
    DeleteObject(chipFont);
    DeleteObject(keyFont);

    BitBlt(hdc, 0, 0, cw, ch, memDc_, 0, 0, SRCCOPY);
}

void ImageCanvas::RenderImgToCache(int cw, int ch, const RECT& r) {
    if (!image_ || !image_->IsValid() || cw <= 0 || ch <= 0) return;
    const size_t need = static_cast<size_t>(cw) * ch * 4;
    if (imgCache_.size() != need) imgCache_.resize(need);
    uint8_t* dstBuf = imgCache_.data();

    const int clX0 = std::clamp<int>(r.left, 0, cw);
    const int clY0 = std::clamp<int>(r.top, 0, ch);
    const int clX1 = std::clamp<int>(r.right, 0, cw);
    const int clY1 = std::clamp<int>(r.bottom, 0, ch);
    if (clX0 >= clX1 || clY0 >= clY1) return;

    bool dark = !settings_ || settings_->darkMode;
    auto pal = ui26::GetPalette(dark);
    uint32_t bgBgra = isFullscreen_
        ? RgbToBgra(settings_ ? settings_->fsBgColor : 0x00000000u)
        : (settings_ && settings_->mainBgColor != 0x001E1E1Eu && settings_->mainBgColor != 0x000E1014u
           ? RgbToBgra(settings_->mainBgColor)
           : pal.canvasBg);

    int strideBytes = cw * 4;

    for (int y = clY0; y < clY1; ++y) {
        uint32_t* row = reinterpret_cast<uint32_t*>(dstBuf + static_cast<size_t>(y) * strideBytes);
        std::fill(row + clX0, row + clX1, bgBgra);
    }

    int ox = 0, oy = 0;
    GetImageOffset(ox, oy);
    int dispW = std::max(1, static_cast<int>(std::round(image_->width * zoom_)));
    int dispH = std::max(1, static_cast<int>(std::round(image_->height * zoom_)));

    if (!isFullscreen_) {
        const int shPad = 10;
        int sx0 = std::max(clX0, ox - shPad);
        int sy0 = std::max(clY0, oy - shPad + 3);
        int sx1 = std::min(clX1, ox + dispW + shPad);
        int sy1 = std::min(clY1, oy + dispH + shPad + 3);
        uint32_t shBase = dark ? 0x55000000u : 0x260F172Au;
        for (int y = sy0; y < sy1; ++y) {
            const bool rowInsideImg = (y >= oy && y < oy + dispH);
            for (int x = sx0; x < sx1; ++x) {
                if (rowInsideImg && x >= ox && x < ox + dispW) {
                    x = ox + dispW - 1;
                    continue;
                }
                int dx = (x < ox) ? (ox - x) : ((x >= ox + dispW) ? (x - (ox + dispW - 1)) : 0);
                int dy = (y < oy + 3) ? (oy + 3 - y) : ((y >= oy + dispH + 3) ? (y - (oy + dispH + 2)) : 0);
                float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
                if (dist < shPad) {
                    float k = 1.0f - (dist / shPad);
                    ui26::BlendPixel(dstBuf, cw, ch, strideBytes, x, y, shBase, k * k);
                }
            }
        }
    }

    int dstX0 = std::max(clX0, ox);
    int dstY0 = std::max(clY0, oy);
    int dstX1 = std::min(clX1, ox + dispW);
    int dstY1 = std::min(clY1, oy + dispH);

    AlphaMode alphaMode = settings_ ? settings_->alphaMode : AlphaMode::BlendBgColor;
    bool useAlpha = image_->hasAlpha && (alphaMode != AlphaMode::IgnoreAlpha);
    bool useChecker = (alphaMode == AlphaMode::Checkerboard);
    bool useBilinear = (zoom_ != 1.0) &&
        (isFullscreen_ ? (settings_ ? settings_->fsResample : true)
                       : ((zoom_ < 1.0 && (!settings_ || settings_->useResampleFit)) ||
                          (zoom_ > 1.0 && (!settings_ || settings_->useResampleZoom))));

    if (dstX0 < dstX1 && dstY0 < dstY1) {
        if (std::abs(zoom_ - 1.0) < 1e-6) {
            for (int cy = dstY0; cy < dstY1; ++cy) {
                uint32_t sy = static_cast<uint32_t>(cy - oy);
                if (sy >= image_->height) break;
                const uint32_t* sRow = reinterpret_cast<const uint32_t*>(image_->Row(sy));
                uint32_t* dRow = reinterpret_cast<uint32_t*>(dstBuf + static_cast<size_t>(cy) * strideBytes);
                int sx0 = dstX0 - ox;
                int count = dstX1 - dstX0;
                if (!useAlpha) {
                    std::memcpy(dRow + dstX0, sRow + sx0, static_cast<size_t>(count) * 4);
                } else {
                    for (int i = 0; i < count; ++i) {
                        uint32_t bg = useChecker ? CheckerBg(dstX0 + i, cy, pal.checkerA, pal.checkerB) : bgBgra;
                        dRow[dstX0 + i] = BlendAlphaOverBg(sRow[sx0 + i], bg);
                    }
                }
            }
        } else if (!useBilinear) {
            double invScale = 1.0 / zoom_;
            uint32_t stepX = static_cast<uint32_t>(invScale * 65536.0);
            uint32_t startFx = static_cast<uint32_t>(((dstX0 - ox + 0.5) * invScale) * 65536.0);
            uint32_t maxSx = image_->width - 1;
            const int32_t minRows = (static_cast<int64_t>(dstX1 - dstX0) * (dstY1 - dstY0) >= 65536) ? 64 : ((dstY1 - dstY0) + 1);
            ParallelFor(dstY0, dstY1, minRows, [&](int32_t yBegin, int32_t yEnd) {
                for (int cy = yBegin; cy < yEnd; ++cy) {
                    uint32_t sy = std::min<uint32_t>(image_->height - 1, static_cast<uint32_t>((cy - oy + 0.5) * invScale));
                    const uint32_t* sRow = reinterpret_cast<const uint32_t*>(image_->Row(sy));
                    uint32_t* dRow = reinterpret_cast<uint32_t*>(dstBuf + static_cast<size_t>(cy) * strideBytes);
                    uint32_t fx = startFx;
                    for (int cx = dstX0; cx < dstX1; ++cx) {
                        uint32_t sx = std::min<uint32_t>(maxSx, fx >> 16);
                        uint32_t px = sRow[sx];
                        if (useAlpha) {
                            uint32_t bg = useChecker ? CheckerBg(cx, cy, pal.checkerA, pal.checkerB) : bgBgra;
                            px = BlendAlphaOverBg(px, bg);
                        }
                        dRow[cx] = px;
                        fx += stepX;
                    }
                }
            });
        } else {
            int spanW = dstX1 - dstX0;
            std::vector<int> x0(spanW), x1(spanW);
            std::vector<uint16_t> fx8(spanW);
            for (int i = 0; i < spanW; ++i) {
                double sxf = ((dstX0 + i - ox) + 0.5) / zoom_ - 0.5;
                int ix0 = static_cast<int>(std::floor(sxf));
                double frac = sxf - ix0;
                x0[i] = std::clamp(ix0, 0, static_cast<int>(image_->width) - 1);
                x1[i] = std::clamp(ix0 + 1, 0, static_cast<int>(image_->width) - 1);
                fx8[i] = static_cast<uint16_t>(std::clamp(static_cast<int>(frac * 256.0 + 0.5), 0, 256));
            }
            const int32_t minRows = (static_cast<int64_t>(spanW) * (dstY1 - dstY0) >= 65536) ? 64 : ((dstY1 - dstY0) + 1);
            ParallelFor(dstY0, dstY1, minRows, [&](int32_t yBegin, int32_t yEnd) {
                for (int cy = yBegin; cy < yEnd; ++cy) {
                    double syf = ((cy - oy) + 0.5) / zoom_ - 0.5;
                    int iy0 = static_cast<int>(std::floor(syf));
                    uint32_t fy8 = static_cast<uint32_t>(std::clamp(static_cast<int>((syf - iy0) * 256.0 + 0.5), 0, 256));
                    int iy1 = std::clamp(iy0 + 1, 0, static_cast<int>(image_->height) - 1);
                    iy0 = std::clamp(iy0, 0, static_cast<int>(image_->height) - 1);

                    const uint8_t* r0 = image_->Row(static_cast<uint32_t>(iy0));
                    const uint8_t* r1 = image_->Row(static_cast<uint32_t>(iy1));
                    uint32_t* dRow = reinterpret_cast<uint32_t*>(dstBuf + static_cast<size_t>(cy) * strideBytes);
                    for (int i = 0; i < spanW; ++i) {
                        uint32_t px = BilinearSampleBgra(r0 + x0[i] * 4, r0 + x1[i] * 4, r1 + x0[i] * 4, r1 + x1[i] * 4, fx8[i], fy8);
                        if (useAlpha) {
                            uint32_t bg = useChecker ? CheckerBg(dstX0 + i, cy, pal.checkerA, pal.checkerB) : bgBgra;
                            px = BlendAlphaOverBg(px, bg);
                        }
                        dRow[dstX0 + i] = px;
                    }
                }
            });
        }
    }

    if (!isFullscreen_) {
        uint32_t frameCol = dark ? 0x30FFFFFFu : 0x240F172Au;
        int fl = ox - 1, ft = oy - 1, fr = ox + dispW, fb = oy + dispH;
        if (ft >= clY0 && ft < clY1) {
            for (int x = std::max(clX0, fl); x <= std::min(clX1 - 1, fr); ++x)
                ui26::BlendPixel(dstBuf, cw, ch, strideBytes, x, ft, frameCol);
        }
        if (fb >= clY0 && fb < clY1) {
            for (int x = std::max(clX0, fl); x <= std::min(clX1 - 1, fr); ++x)
                ui26::BlendPixel(dstBuf, cw, ch, strideBytes, x, fb, frameCol);
        }
        if (fl >= clX0 && fl < clX1) {
            for (int y = std::max(clY0, ft + 1); y <= std::min(clY1 - 1, fb - 1); ++y)
                ui26::BlendPixel(dstBuf, cw, ch, strideBytes, fl, y, frameCol);
        }
        if (fr >= clX0 && fr < clX1) {
            for (int y = std::max(clY0, ft + 1); y <= std::min(clY1 - 1, fb - 1); ++y)
                ui26::BlendPixel(dstBuf, cw, ch, strideBytes, fr, y, frameCol);
        }
    }
}

void ImageCanvas::CompositePaintLayerRegion(int cw, int ch, const RECT& r) {
    if (!image_ || !image_->IsValid() || cw <= 0 || ch <= 0) return;
    const size_t need = static_cast<size_t>(cw) * ch * 4;
    if (baseCache_.size() != need) baseCache_.resize(need);
    if (imgCache_.size() != need) return;

    const int clX0 = std::clamp<int>(r.left, 0, cw);
    const int clY0 = std::clamp<int>(r.top, 0, ch);
    const int clX1 = std::clamp<int>(r.right, 0, cw);
    const int clY1 = std::clamp<int>(r.bottom, 0, ch);
    if (clX0 >= clX1 || clY0 >= clY1) return;

    const int strideBytes = cw * 4;
    const size_t rowBytes = static_cast<size_t>(clX1 - clX0) * 4;
    const int32_t copyMinRows = (rowBytes * static_cast<size_t>(clY1 - clY0) >= 262144) ? 64 : ((clY1 - clY0) + 1);
    ParallelFor(clY0, clY1, copyMinRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int y = yBegin; y < yEnd; ++y) {
            const size_t off = static_cast<size_t>(y) * strideBytes + static_cast<size_t>(clX0) * 4;
            std::memcpy(baseCache_.data() + off, imgCache_.data() + off, rowBytes);
        }
    });

    const bool hasPaintLayer = (paintLayer_ && paintLayer_->IsValid() &&
                                paintLayer_->width == image_->width &&
                                paintLayer_->height == image_->height);
    if (!hasPaintLayer) return;

    int ox = 0, oy = 0;
    GetImageOffset(ox, oy);
    int dispW = std::max(1, static_cast<int>(std::round(image_->width * zoom_)));
    int dispH = std::max(1, static_cast<int>(std::round(image_->height * zoom_)));
    int dstX0 = std::max(clX0, ox);
    int dstY0 = std::max(clY0, oy);
    int dstX1 = std::min(clX1, ox + dispW);
    int dstY1 = std::min(clY1, oy + dispH);
    if (dstX0 >= dstX1 || dstY0 >= dstY1) return;

    uint8_t* dstBuf = baseCache_.data();
    const int64_t compArea = static_cast<int64_t>(dstX1 - dstX0) * (dstY1 - dstY0);
    const int32_t compMinRows = (compArea >= 65536) ? 64 : ((dstY1 - dstY0) + 1);
    if (std::abs(zoom_ - 1.0) < 1e-6) {
        ParallelFor(dstY0, dstY1, compMinRows, [&](int32_t yBegin, int32_t yEnd) {
            for (int cy = yBegin; cy < yEnd; ++cy) {
                uint32_t sy = static_cast<uint32_t>(cy - oy);
                if (sy >= paintLayer_->height) break;
                const uint32_t* lRow = reinterpret_cast<const uint32_t*>(paintLayer_->Row(sy));
                uint32_t* dRow = reinterpret_cast<uint32_t*>(dstBuf + static_cast<size_t>(cy) * strideBytes);
                int sx0 = dstX0 - ox;
                int count = dstX1 - dstX0;
                for (int i = 0; i < count; ++i) {
                    uint32_t lp = lRow[sx0 + i];
                    uint32_t a = lp >> 24;
                    if (a == 0) continue;
                    dRow[dstX0 + i] = (a == 255) ? lp : BlendAlphaOverBg(lp, dRow[dstX0 + i]);
                }
            }
        });
    } else if (zoom_ >= 1.0 || !(isFullscreen_ ? (settings_ ? settings_->fsResample : true)
                                               : (!settings_ || settings_->useResampleFit))) {
        double invScale = 1.0 / zoom_;
        uint32_t stepX = static_cast<uint32_t>(invScale * 65536.0);
        uint32_t startFx = static_cast<uint32_t>(((dstX0 - ox + 0.5) * invScale) * 65536.0);
        uint32_t maxSx = paintLayer_->width - 1;
        ParallelFor(dstY0, dstY1, compMinRows, [&](int32_t yBegin, int32_t yEnd) {
            for (int cy = yBegin; cy < yEnd; ++cy) {
                uint32_t sy = std::min<uint32_t>(paintLayer_->height - 1, static_cast<uint32_t>((cy - oy + 0.5) * invScale));
                const uint32_t* lRow = reinterpret_cast<const uint32_t*>(paintLayer_->Row(sy));
                uint32_t* dRow = reinterpret_cast<uint32_t*>(dstBuf + static_cast<size_t>(cy) * strideBytes);
                uint32_t fx = startFx;
                for (int cx = dstX0; cx < dstX1; ++cx) {
                    uint32_t sx = std::min<uint32_t>(maxSx, fx >> 16);
                    uint32_t lp = lRow[sx];
                    uint32_t a = lp >> 24;
                    if (a != 0) {
                        dRow[cx] = (a == 255) ? lp : BlendAlphaOverBg(lp, dRow[cx]);
                    }
                    fx += stepX;
                }
            }
        });
    } else {
        // Zoomed out with bilinear paintLayer: fast skip whenever all 4 source paintLayer pixels are transparent!
        int spanW = dstX1 - dstX0;
        std::vector<int> x0(spanW), x1(spanW);
        std::vector<uint16_t> fx8(spanW);
        for (int i = 0; i < spanW; ++i) {
            double sxf = ((dstX0 + i - ox) + 0.5) / zoom_ - 0.5;
            int ix0 = static_cast<int>(std::floor(sxf));
            double frac = sxf - ix0;
            x0[i] = std::clamp(ix0, 0, static_cast<int>(paintLayer_->width) - 1);
            x1[i] = std::clamp(ix0 + 1, 0, static_cast<int>(paintLayer_->width) - 1);
            fx8[i] = static_cast<uint16_t>(std::clamp(static_cast<int>(frac * 256.0 + 0.5), 0, 256));
        }
        ParallelFor(dstY0, dstY1, compMinRows, [&](int32_t yBegin, int32_t yEnd) {
            for (int cy = yBegin; cy < yEnd; ++cy) {
                double syf = ((cy - oy) + 0.5) / zoom_ - 0.5;
                int iy0 = static_cast<int>(std::floor(syf));
                uint32_t fy8 = static_cast<uint32_t>(std::clamp(static_cast<int>((syf - iy0) * 256.0 + 0.5), 0, 256));
                int iy1 = std::clamp(iy0 + 1, 0, static_cast<int>(paintLayer_->height) - 1);
                iy0 = std::clamp(iy0, 0, static_cast<int>(paintLayer_->height) - 1);

                const uint32_t* lr0 = reinterpret_cast<const uint32_t*>(paintLayer_->Row(static_cast<uint32_t>(iy0)));
                const uint32_t* lr1 = reinterpret_cast<const uint32_t*>(paintLayer_->Row(static_cast<uint32_t>(iy1)));
                uint32_t* dRow = reinterpret_cast<uint32_t*>(dstBuf + static_cast<size_t>(cy) * strideBytes);
                for (int i = 0; i < spanW; ++i) {
                    int ax = x0[i], bx = x1[i];
                    if (((lr0[ax] | lr0[bx] | lr1[ax] | lr1[bx]) >> 24) == 0) continue;
                    uint32_t lp = BilinearSampleBgra(
                        reinterpret_cast<const uint8_t*>(lr0 + ax),
                        reinterpret_cast<const uint8_t*>(lr0 + bx),
                        reinterpret_cast<const uint8_t*>(lr1 + ax),
                        reinterpret_cast<const uint8_t*>(lr1 + bx),
                        fx8[i], fy8);
                    uint32_t a = lp >> 24;
                    if (a != 0) dRow[dstX0 + i] = (a == 255) ? lp : BlendAlphaOverBg(lp, dRow[dstX0 + i]);
                }
            }
        });
    }
}

void ImageCanvas::Render(HDC hdc, const RECT* clip) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return;

    bool resized = (cw != dibW_ || ch != dibH_ || !dibBits_);
    EnsureBackbuffer(cw, ch);
    if (!dibBits_ || !memDc_) return;

    // Only recomposite the dirty rect; the rest of the backbuffer is still valid on screen.
    RECT cl{ 0, 0, cw, ch };
    if (clip && !resized) {
        IntersectRect(&cl, &cl, clip);
        if (IsRectEmpty(&cl)) return;
    }
    paintClip_ = cl;
    const int clX0 = cl.left, clY0 = cl.top, clX1 = cl.right, clY1 = cl.bottom;

    if (!image_ || !image_->IsValid()) {
        baseCacheValid_ = false;
        if (isFullscreen_) {
            uint32_t bgBgra = RgbToBgra(settings_ ? settings_->fsBgColor : 0x00000000u);
            uint32_t* dstAll = reinterpret_cast<uint32_t*>(dibBits_);
            size_t totalPx = static_cast<size_t>(cw) * ch;
            for (size_t i = 0; i < totalPx; ++i) dstAll[i] = bgBgra;
            BitBlt(hdc, 0, 0, cw, ch, memDc_, 0, 0, SRCCOPY);
        } else {
            RenderEmptyState(hdc, cw, ch);
        }
        return;
    }

    emptyBtnRect_ = {};
    emptyPasteBtnRect_ = {};
    const bool dark = !settings_ || settings_->darkMode;

    const bool needFullRebuild =
        !baseCacheValid_ || baseCacheW_ != cw || baseCacheH_ != ch ||
        baseCacheImg_ != image_ || std::abs(baseCacheZoom_ - zoom_) > 1e-9 ||
        baseCacheScrollX_ != scrollX_ || baseCacheScrollY_ != scrollY_ ||
        baseCacheDark_ != dark || baseCacheFs_ != isFullscreen_;

    if (needFullRebuild) {
        RECT full{ 0, 0, cw, ch };
        RenderImgToCache(cw, ch, full);
        CompositePaintLayerRegion(cw, ch, full);
        baseCacheW_ = cw;
        baseCacheH_ = ch;
        baseCacheImg_ = image_;
        baseCacheZoom_ = zoom_;
        baseCacheScrollX_ = scrollX_;
        baseCacheScrollY_ = scrollY_;
        baseCacheDark_ = dark;
        baseCacheFs_ = isFullscreen_;
        baseCacheValid_ = true;
        imgCachePartial_ = false;
        paintDirtyRects_.clear();
    } else {
        if (imgCachePartial_) {
            RenderImgToCache(cw, ch, imgCacheDirtyRc_);
            imgCachePartial_ = false;
        }
        if (!paintDirtyRects_.empty()) {
            for (const RECT& pr : paintDirtyRects_) {
                CompositePaintLayerRegion(cw, ch, pr);
            }
            paintDirtyRects_.clear();
        }
    }

    // Fast scanline copy of dirty clip rect from cached base -> DIB backbuffer (~0.1 ms!)
    const int strideBytes = cw * 4;
    const size_t copyBytes = static_cast<size_t>(clX1 - clX0) * 4;
    const uint8_t* srcBase = baseCache_.data();
    for (int y = clY0; y < clY1; ++y) {
        const size_t off = static_cast<size_t>(y) * strideBytes + static_cast<size_t>(clX0) * 4;
        std::memcpy(dibBits_ + off, srcBase + off, copyBytes);
    }

    DrawOverlay(dibBits_, cw, ch, strideBytes);
    if (isFullscreen_ && !fsOverlayText_.empty()) {
        UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
        if (!fsOverlayFont_ || fsOverlayFontDpi_ != dpi) {
            if (fsOverlayFont_) DeleteObject(fsOverlayFont_);
            fsOverlayFont_ = CreateFontW(
                -DpiLayout::Scale(15, dpi), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Courier New");
            fsOverlayFontDpi_ = dpi;
        }
        int saved = SaveDC(memDc_);
        IntersectClipRect(memDc_, clX0, clY0, clX1, clY1);
        SetBkMode(memDc_, TRANSPARENT);
        SelectObject(memDc_, fsOverlayFont_);
        int padX = DpiLayout::Scale(4, dpi);
        int padY = DpiLayout::Scale(2, dpi);
        RECT tr{ padX, padY, std::max(padX + 1, cw - padX), std::max(padY + 1, ch - padY) };
        SetTextColor(memDc_, RGB(0, 255, 0));
        DrawTextW(memDc_, fsOverlayText_.c_str(), -1, &tr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        RestoreDC(memDc_, saved);
    }
    BitBlt(hdc, clX0, clY0, clX1 - clX0, clY1 - clY0, memDc_, clX0, clY0, SRCCOPY);
}

LRESULT ImageCanvas::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_NCCALCSIZE:
        return 0;

    case WM_NCPAINT:
        return 0;

    case WM_NCHITTEST: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        POINT cpt = pt;
        ScreenToClient(hwnd_, &cpt);
        if (HitTestScrollbar(cpt.x, cpt.y) != 0) {
            return HTCLIENT; // never let outer resize grip or Win32 NC hit-test steal our overlay scrollbars!
        }
        HWND root = GetAncestor(hwnd_, GA_ROOT);
        if (!isFullscreen_ && root && !IsZoomed(root)) {
            RECT wr{};
            GetWindowRect(root, &wr);
            const int bw = 4;
            if (pt.x < wr.left + bw || pt.x >= wr.right - bw ||
                pt.y < wr.top + bw  || pt.y >= wr.bottom - bw) {
                return HTTRANSPARENT;
            }
        }
        return HTCLIENT;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd_, &ps);
        Render(hdc, &ps.rcPaint);
        EndPaint(hwnd_, &ps);
        return 0;
    }

    case WM_PRINTCLIENT:
        if (wParam) Render(reinterpret_cast<HDC>(wParam));
        return 0;

    case WM_SIZE:
        ClampScroll();
        UpdateScrollbars();
        Invalidate();
        return 0;

    case WM_HSCROLL:
    case WM_VSCROLL: {
        int bar = (msg == WM_HSCROLL) ? SB_HORZ : SB_VERT;
        SCROLLINFO si{ sizeof(si), SIF_ALL };
        GetScrollInfo(hwnd_, bar, &si);
        int pos = si.nPos;
        switch (LOWORD(wParam)) {
        case SB_LINELEFT:  pos -= 32; break;
        case SB_LINERIGHT: pos += 32; break;
        case SB_PAGELEFT:  pos -= static_cast<int>(si.nPage); break;
        case SB_PAGERIGHT: pos += static_cast<int>(si.nPage); break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
        }
        if (msg == WM_HSCROLL) scrollX_ = pos;
        else scrollY_ = pos;
        ClampScroll();
        UpdateScrollbars();
        Invalidate();
        return 0;
    }

    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTCLIENT && !isFullscreen_) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd_, &pt);

            if (!image_ || !image_->IsValid()) {
                if (PtInRect(&emptyBtnRect_, pt) || PtInRect(&emptyPasteBtnRect_, pt)) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }

            if (dragMode_ == DragMode::ScrollH || dragMode_ == DragMode::ScrollV ||
                HitTestScrollbar(pt.x, pt.y) != 0) {
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            if (dragMode_ == DragMode::ResizeSelection || dragMode_ == DragMode::ResizePaste) {
                SetCursor(CursorForEdgeMask(resizeEdgeMask_));
                return TRUE;
            }
            if (dragMode_ == DragMode::MoveSelection || dragMode_ == DragMode::MovePaste) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return TRUE;
            }
            if (dragMode_ == DragMode::Pan) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }

            if (paintState_ && paintState_->panelOpen && paintState_->activeTool != PaintTool::Pointer) {
                if (paintState_->activeTool == PaintTool::Text) {
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                } else {
                    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                }
                return TRUE;
            }

            if (overlay_ && overlay_->HasSelection()) {
                int mask = HitTestSelectionEdge(pt.x, pt.y);
                if (mask != 0) {
                    SetCursor(CursorForEdgeMask(mask));
                    return TRUE;
                }
                RECT selRc{};
                ImageRectToClient(overlay_->SelectionRect(), selRc);
                if (PtInRect(&selRc, pt)) {
                    SetCursor(GetZoomCursor());
                    return TRUE;
                }
            } else if (overlay_ && overlay_->HasFloatingPaste()) {
                int mask = HitTestPasteEdge(pt.x, pt.y);
                if (mask != 0) {
                    SetCursor(CursorForEdgeMask(mask));
                    return TRUE;
                }
                RECT pasteRc{};
                ImageRectToClient(overlay_->FloatingPaste().Rect(), pasteRc);
                if (PtInRect(&pasteRc, pt)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL)); // drag to move
                    return TRUE;
                }
            }

            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    }

    case WM_LBUTTONDBLCLK:
        if (overlay_ && overlay_->HasFloatingPaste()) return 0; // floating object: never toggle fullscreen
        if (!isFullscreen_ && paintState_ && paintState_->panelOpen &&
            paintState_->activeTool != PaintTool::Pointer) {
            return 0; // enter fullscreen on double-click ONLY when Pointer tool is active
        }
        if (image_ && image_->IsValid()) {
            if (onToggleFullscreen) onToggleFullscreen();
        }
        return 0;

    case WM_LBUTTONDOWN: {
        SetFocus(GetParent(hwnd_));
        int cx = GET_X_LPARAM(lParam);
        int cy = GET_Y_LPARAM(lParam);
        POINT pt{ cx, cy };

        ui::HideHoverTooltip();
        if (!image_ || !image_->IsValid()) {
            if (!isFullscreen_) {
                if (PtInRect(&emptyBtnRect_, pt) && onEmptyOpenClick) {
                    onEmptyOpenClick();
                } else if (PtInRect(&emptyPasteBtnRect_, pt) && onEmptyPasteClick) {
                    onEmptyPasteClick();
                }
            }
            return 0;
        }

        if (isFullscreen_) {
            // Fullscreen is for looking: clicks never flip files (double-click exits, see WM_LBUTTONDBLCLK)
            if (cx < 20 && cy < 20) {
                if (onToggleFullscreen) onToggleFullscreen();
            }
            return 0;
        }

        // Custom sleek overlay scrollbars (checked before paste/paint/selection!)
        if (int sbHit = HitTestScrollbar(cx, cy); sbHit != 0) {
            hoverScrollBar_ = sbHit;
            if (sbHit == 1 && hasHScroll_ && maxScrollX_ > 0) {
                dragMode_ = DragMode::ScrollH;
                int thumbW = std::max<int>(1, hScrollThumb_.right - hScrollThumb_.left);
                int trackLen = std::max<int>(1, hScrollTrack_.right - hScrollTrack_.left);
                int travel = std::max(1, trackLen - thumbW);
                if (cx >= hScrollThumb_.left && cx <= hScrollThumb_.right) {
                    scrollDragGrabOff_ = cx - hScrollThumb_.left;
                } else {
                    scrollDragGrabOff_ = thumbW / 2;
                    int newThumbX = std::clamp(cx - scrollDragGrabOff_, static_cast<int>(hScrollTrack_.left),
                                               static_cast<int>(hScrollTrack_.right) - thumbW);
                    scrollX_ = static_cast<int>(std::lround(static_cast<double>(newThumbX - hScrollTrack_.left) * maxScrollX_ / travel));
                    ClampScroll();
                    UpdateScrollbars();
                    Invalidate();
                }
                SetCapture(hwnd_);
                InvalidateScrollbarStrips();
                return 0;
            }
            if (sbHit == 2 && hasVScroll_ && maxScrollY_ > 0) {
                dragMode_ = DragMode::ScrollV;
                int thumbH = std::max<int>(1, vScrollThumb_.bottom - vScrollThumb_.top);
                int trackLen = std::max<int>(1, vScrollTrack_.bottom - vScrollTrack_.top);
                int travel = std::max(1, trackLen - thumbH);
                if (cy >= vScrollThumb_.top && cy <= vScrollThumb_.bottom) {
                    scrollDragGrabOff_ = cy - vScrollThumb_.top;
                } else {
                    scrollDragGrabOff_ = thumbH / 2;
                    int newThumbY = std::clamp(cy - scrollDragGrabOff_, static_cast<int>(vScrollTrack_.top),
                                               static_cast<int>(vScrollTrack_.bottom) - thumbH);
                    scrollY_ = static_cast<int>(std::lround(static_cast<double>(newThumbY - vScrollTrack_.top) * maxScrollY_ / travel));
                    ClampScroll();
                    UpdateScrollbars();
                    Invalidate();
                }
                SetCapture(hwnd_);
                InvalidateScrollbarStrips();
                return 0;
            }
        }

        if (overlay_ && overlay_->HasFloatingPaste()) {
            // Dragging any edge/corner of floating paste stretches/shrinks it;
            // LMB clicking ANYWHERE ELSE on the image (inside or outside piece) commits it immediately!
            int mask = HitTestPasteEdge(cx, cy);
            if (mask != 0) {
                dragMode_ = DragMode::ResizePaste;
                resizeEdgeMask_ = mask;
                dragStartClient_ = pt;
                dragStartSel_ = overlay_->FloatingPaste().Rect();
                movedDuringDrag_ = false;
                SetCapture(hwnd_);
                SetCursor(CursorForEdgeMask(mask));
            } else {
                RECT pasteRc{};
                ImageRectToClient(overlay_->FloatingPaste().Rect(), pasteRc);
                if (PtInRect(&pasteRc, pt)) {
                    // LMB drag inside = move it; a plain click = edit text / commit image paste
                    dragMode_ = DragMode::MovePaste;
                    lmbPasteDrag_ = true;
                    dragStartClient_ = pt;
                    dragStartImgX_ = overlay_->FloatingPaste().imageX;
                    dragStartImgY_ = overlay_->FloatingPaste().imageY;
                    movedDuringDrag_ = false;
                    SetCapture(hwnd_);
                } else if (onCommitPaste) {
                    onCommitPaste(); // click outside = apply
                }
            }
            return 0;
        }

        // Paint / Retouch Left-Sidebar tools when active
        if (paintState_ && paintState_->panelOpen && paintState_->activeTool != PaintTool::Pointer) {
            int32_t ix = 0, iy = 0;
            ClientToImage(cx, cy, ix, iy);
            bool inImg = (ix >= 0 && iy >= 0 &&
                          ix < static_cast<int32_t>(image_->width) &&
                          iy < static_cast<int32_t>(image_->height));

            if (paintState_->activeTool == PaintTool::Text) {
                if (inImg && onTextPlace) {
                    onTextPlace(ix, iy);
                }
                return 0;
            }

            if (paintState_->activeTool == PaintTool::Shape && paintLayer_) {
                int ox = 0, oy = 0;
                GetImageOffset(ox, oy);
                float fx = static_cast<float>((cx - ox) / zoom_);
                float fy = static_cast<float>((cy - oy) / zoom_);
                shapeStartImgX_ = fx;
                shapeStartImgY_ = fy;
                shapeCurImgX_ = fx;
                shapeCurImgY_ = fy;
                dragMode_ = DragMode::DrawShape;
                SetCapture(hwnd_);
                InvalidateOverlayOnly();
                return 0;
            }

            if (paintState_->IsBrushLike() && paintLayer_) {
                bool altDown = (GetKeyState(VK_MENU) & 0x8000) != 0;
                bool isCloneSourceClick = (paintState_->activeTool == PaintTool::Clone &&
                                           (altDown || paintState_->cloneMode == CloneMode::Source));
                bool isHealSourceClick = (paintState_->activeTool == PaintTool::Heal && altDown);
                if (isCloneSourceClick || isHealSourceClick) {
                    if (inImg) {
                        paintState_->hasCloneSource = true;
                        paintState_->cloneSrcX = ix;
                        paintState_->cloneSrcY = iy;
                        paintState_->cloneOffsetLocked = false;
                        if (paintState_->activeTool == PaintTool::Clone) {
                            paintState_->cloneMode = CloneMode::Paint;
                        }
                        if (onPaintStateChanged) onPaintStateChanged();
                        Invalidate();
                    }
                    return 0;
                }
                if (paintState_->activeTool == PaintTool::Clone && !paintState_->hasCloneSource) {
                    if (onPaintStateChanged) onPaintStateChanged();
                    return 0;
                }
                bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                int32_t prevX = paintState_->lastStrokeX;
                int32_t prevY = paintState_->lastStrokeY;
                bool hadPrev = paintState_->hasLastStrokePt;
                constexpr bool paintLayerOnly = true; // All brush-like tools (Brush/Eraser/Clone/Heal) target paintLayer_
                if (paintEngine_.BeginStroke(*image_, *paintLayer_, *paintState_, ix, iy)) {
                    if (shiftDown && hadPrev && (paintState_->activeTool == PaintTool::Brush || paintState_->activeTool == PaintTool::Eraser)) {
                        paintEngine_.ContinueStroke(*image_, *paintLayer_, *paintState_, prevX, prevY, ix, iy);
                        InvalidateImageSpan(prevX, prevY, ix, iy, paintLayerOnly);
                    } else {
                        InvalidateImageSpan(ix, iy, ix, iy, paintLayerOnly);
                    }
                    dragMode_ = DragMode::PaintStroke;
                    lastPaintImgX_ = ix;
                    lastPaintImgY_ = iy;
                    SetCapture(hwnd_);
                }
                return 0;
            }
        }

        if (overlay_ && overlay_->HasSelection()) {
            int mask = HitTestSelectionEdge(cx, cy);
            if (mask != 0) {
                dragMode_ = DragMode::ResizeSelection;
                resizeEdgeMask_ = mask;
                dragStartClient_ = pt;
                dragStartSel_ = overlay_->SelectionRect();
                movedDuringDrag_ = false;
                SetCapture(hwnd_);
                SetCursor(CursorForEdgeMask(mask));
                return 0;
            }

            // LMB click inside selection zooms into selection rather than dragging it
            RECT selRc{};
            ImageRectToClient(overlay_->SelectionRect(), selRc);
            if (PtInRect(&selRc, pt)) {
                dragMode_ = DragMode::ClickZoomSelection;
                dragStartClient_ = pt;
                movedDuringDrag_ = false;
                SetCapture(hwnd_);
                return 0;
            }
        }

        int32_t ix = 0, iy = 0;
        ClientToImage(cx, cy, ix, iy);
        dragMode_ = DragMode::DrawSelection;
        hasDraftSel_ = false;
        draftSel_ = {};
        dragStartClient_ = pt;
        dragStartImgX_ = std::clamp<int32_t>(ix, 0, static_cast<int32_t>(image_->width));
        dragStartImgY_ = std::clamp<int32_t>(iy, 0, static_cast<int32_t>(image_->height));
        movedDuringDrag_ = false;
        SetCapture(hwnd_);
        return 0;
    }

    case WM_MOUSEMOVE: {
        int cx = GET_X_LPARAM(lParam);
        int cy = GET_Y_LPARAM(lParam);
        hoverInCanvas_ = true;
        hoverClientPt_ = { cx, cy };
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
        TrackMouseEvent(&tme);

        if (!image_ || !image_->IsValid()) {
            if (!isFullscreen_) {
                POINT pt{ cx, cy };
                bool hovOpen = PtInRect(&emptyBtnRect_, pt) != FALSE;
                bool hovPaste = PtInRect(&emptyPasteBtnRect_, pt) != FALSE;
                if (hovOpen != emptyBtnHover_ || hovPaste != emptyPasteBtnHover_) {
                    emptyBtnHover_ = hovOpen;
                    emptyPasteBtnHover_ = hovPaste;
                    Invalidate();
                }
                bool dark = !settings_ || settings_->darkMode;
                if (hovOpen) {
                    RECT sr = emptyBtnRect_;
                    MapWindowPoints(hwnd_, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&sr), 2);
                    ui::TrackHoverTooltip(GetParent(hwnd_), sr, L"Открыть изображение с диска (O)", dark);
                } else if (hovPaste) {
                    RECT sr = emptyPasteBtnRect_;
                    MapWindowPoints(hwnd_, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&sr), 2);
                    ui::TrackHoverTooltip(GetParent(hwnd_), sr, L"Вставить изображение из буфера обмена (Ctrl+V)", dark);
                } else {
                    ui::HideHoverTooltip();
                }
            }
            return 0;
        }

        if (dragMode_ != DragMode::PaintStroke && image_ && image_->IsValid() && onPixelHover) {
            int32_t ix = 0, iy = 0;
            ClientToImage(cx, cy, ix, iy);
            if (ix >= 0 && iy >= 0 && ix < static_cast<int32_t>(image_->width) && iy < static_cast<int32_t>(image_->height)) {
                uint32_t bgra = SampleCompositePixel(ix, iy);
                onPixelHover(ix, iy, bgra, true);
            } else {
                onPixelHover(0, 0, 0, false);
            }
        }

        if (dragMode_ == DragMode::ScrollH && hasHScroll_ && maxScrollX_ > 0) {
            int thumbW = std::max<int>(1, hScrollThumb_.right - hScrollThumb_.left);
            int trackLen = std::max<int>(1, hScrollTrack_.right - hScrollTrack_.left);
            int travel = std::max(1, trackLen - thumbW);
            int newThumbX = std::clamp(cx - scrollDragGrabOff_, static_cast<int>(hScrollTrack_.left),
                                       static_cast<int>(hScrollTrack_.right) - thumbW);
            int newScroll = static_cast<int>(std::lround(static_cast<double>(newThumbX - hScrollTrack_.left) * maxScrollX_ / travel));
            if (newScroll != scrollX_) {
                scrollX_ = newScroll;
                ClampScroll();
                UpdateScrollbars();
                Invalidate();
            }
            return 0;
        } else if (dragMode_ == DragMode::ScrollV && hasVScroll_ && maxScrollY_ > 0) {
            int thumbH = std::max<int>(1, vScrollThumb_.bottom - vScrollThumb_.top);
            int trackLen = std::max<int>(1, vScrollTrack_.bottom - vScrollTrack_.top);
            int travel = std::max(1, trackLen - thumbH);
            int newThumbY = std::clamp(cy - scrollDragGrabOff_, static_cast<int>(vScrollTrack_.top),
                                       static_cast<int>(vScrollTrack_.bottom) - thumbH);
            int newScroll = static_cast<int>(std::lround(static_cast<double>(newThumbY - vScrollTrack_.top) * maxScrollY_ / travel));
            if (newScroll != scrollY_) {
                scrollY_ = newScroll;
                ClampScroll();
                UpdateScrollbars();
                Invalidate();
            }
            return 0;
        } else if (dragMode_ == DragMode::Pan) {
            int dx = cx - dragStartClient_.x;
            int dy = cy - dragStartClient_.y;
            if (std::abs(dx) > 2 || std::abs(dy) > 2) movedDuringDrag_ = true;
            // Right-drag pulls image in drag direction -> scroll moves opposite
            scrollX_ = dragStartScrollX_ - dx;
            scrollY_ = dragStartScrollY_ - dy;
            ClampScroll();
            UpdateScrollbars();
            Invalidate();
        } else if (dragMode_ == DragMode::MovePaste && overlay_ && image_) {
            int dxPx = static_cast<int>(std::round((cx - dragStartClient_.x) / zoom_));
            int dyPx = static_cast<int>(std::round((cy - dragStartClient_.y) / zoom_));
            if (dxPx != 0 || dyPx != 0) movedDuringDrag_ = true;
            const PixelRect before = overlay_->FloatingPaste().Rect();
            overlay_->SetFloatingPastePos(dragStartImgX_ + dxPx, dragStartImgY_ + dyPx,
                                          image_->width, image_->height);
            const PixelRect after = overlay_->FloatingPaste().Rect();
            if (before.x != after.x || before.y != after.y) {
                InvalidatePasteArea(before);
                InvalidatePasteArea(after);
                if (onChanged) onChanged();
            }
        } else if (dragMode_ == DragMode::MoveSelection && overlay_ && image_) {
            // RMB drag moves selection cleanly while preserving exact width & height!
            int dxPx = static_cast<int>(std::round((cx - dragStartClient_.x) / zoom_));
            int dyPx = static_cast<int>(std::round((cy - dragStartClient_.y) / zoom_));
            if (dxPx != 0 || dyPx != 0) movedDuringDrag_ = true;
            PixelRect r = dragStartSel_;
            int32_t maxX = std::max<int32_t>(0, static_cast<int32_t>(image_->width) - r.w);
            int32_t maxY = std::max<int32_t>(0, static_cast<int32_t>(image_->height) - r.h);
            r.x = std::clamp<int32_t>(dragStartSel_.x + dxPx, 0, maxX);
            r.y = std::clamp<int32_t>(dragStartSel_.y + dyPx, 0, maxY);
            const PixelRect before = overlay_->SelectionRect();
            if (r.x != before.x || r.y != before.y) {
                overlay_->SetSelection(r, image_->width, image_->height);
                InvalidateSelectionOutline(before);
                InvalidateSelectionOutline(overlay_->SelectionRect());
                if (onChanged) onChanged();
            }
        } else if (dragMode_ == DragMode::ResizePaste && overlay_ && image_) {
            int32_t ix = 0, iy = 0;
            ClientToImage(cx, cy, ix, iy);
            movedDuringDrag_ = true;
            int32_t l = dragStartSel_.x, t = dragStartSel_.y;
            int32_t r = dragStartSel_.x + dragStartSel_.w, b = dragStartSel_.y + dragStartSel_.h;
            if (resizeEdgeMask_ & 1) l = std::min(ix, r - 1);
            if (resizeEdgeMask_ & 2) t = std::min(iy, b - 1);
            if (resizeEdgeMask_ & 4) r = std::max(ix, l + 1);
            if (resizeEdgeMask_ & 8) b = std::max(iy, t + 1);
            const PixelRect before = overlay_->FloatingPaste().Rect();
            overlay_->SetFloatingPasteRect({ l, t, r - l, b - t },
                                           static_cast<int32_t>(image_->width),
                                           static_cast<int32_t>(image_->height));
            const PixelRect after = overlay_->FloatingPaste().Rect();
            if (before.x != after.x || before.y != after.y || before.w != after.w || before.h != after.h) {
                InvalidatePasteArea(before);
                InvalidatePasteArea(after);
                if (onChanged) onChanged();
            }
        } else if (dragMode_ == DragMode::ResizeSelection && overlay_ && image_) {
            int32_t ix = 0, iy = 0;
            ClientToImage(cx, cy, ix, iy);
            ix = std::clamp<int32_t>(ix, 0, static_cast<int32_t>(image_->width));
            iy = std::clamp<int32_t>(iy, 0, static_cast<int32_t>(image_->height));
            movedDuringDrag_ = true;
            int32_t l = dragStartSel_.x, t = dragStartSel_.y;
            int32_t r = dragStartSel_.x + dragStartSel_.w, b = dragStartSel_.y + dragStartSel_.h;
            if (resizeEdgeMask_ & 1) l = std::min(ix, r - 1);
            if (resizeEdgeMask_ & 2) t = std::min(iy, b - 1);
            if (resizeEdgeMask_ & 4) r = std::max(ix, l + 1);
            if (resizeEdgeMask_ & 8) b = std::max(iy, t + 1);
            const PixelRect before = overlay_->SelectionRect();
            PixelRect nr{ l, t, r - l, b - t };
            if (nr.x != before.x || nr.y != before.y || nr.w != before.w || nr.h != before.h) {
                overlay_->SetSelection(nr, image_->width, image_->height);
                InvalidateSelectionOutline(before);
                InvalidateSelectionOutline(overlay_->SelectionRect());
                if (onChanged) onChanged();
            }
        } else if (dragMode_ == DragMode::DrawSelection && overlay_ && image_) {
            if (std::abs(cx - dragStartClient_.x) >= 3 || std::abs(cy - dragStartClient_.y) >= 3) {
                movedDuringDrag_ = true;
            }
            if (movedDuringDrag_) {
                int32_t ix = 0, iy = 0;
                ClientToImage(cx, cy, ix, iy);
                ix = std::clamp<int32_t>(ix, 0, static_cast<int32_t>(image_->width));
                iy = std::clamp<int32_t>(iy, 0, static_cast<int32_t>(image_->height));
                PixelRect r = PixelRect{ dragStartImgX_, dragStartImgY_, ix - dragStartImgX_, iy - dragStartImgY_ }
                    .Normalized().ClampedTo(static_cast<int32_t>(image_->width), static_cast<int32_t>(image_->height));
                const PixelRect before = hasDraftSel_ ? draftSel_ : (overlay_->HasSelection() ? overlay_->SelectionRect() : PixelRect{});
                if (!hasDraftSel_ || r.x != before.x || r.y != before.y || r.w != before.w || r.h != before.h) {
                    // Pure lightweight draft preview during drag; apply to overlay_ cleanly on LMB release!
                    hasDraftSel_ = !r.IsEmpty();
                    draftSel_ = r;
                    InvalidateSelectionOutline(before);
                    if (hasDraftSel_) InvalidateSelectionOutline(draftSel_);
                }
            }
        } else if (dragMode_ == DragMode::PaintStroke && paintState_ && image_ && paintLayer_) {
            constexpr bool paintLayerOnly = true; // All brush-like tools (Brush/Eraser/Clone/Heal) target paintLayer_
            auto processPoint = [&](int pcx, int pcy) {
                int32_t ix = 0, iy = 0;
                ClientToImage(pcx, pcy, ix, iy);
                if (ix == lastPaintImgX_ && iy == lastPaintImgY_) return;
                paintEngine_.ContinueStroke(*image_, *paintLayer_, *paintState_, lastPaintImgX_, lastPaintImgY_, ix, iy);
                InvalidateImageSpan(lastPaintImgX_, lastPaintImgY_, ix, iy, paintLayerOnly);
                lastPaintImgX_ = ix;
                lastPaintImgY_ = iy;
                paintState_->lastStrokeX = ix;
                paintState_->lastStrokeY = iy;
                paintState_->hasLastStrokePt = true;
            };

            processPoint(cx, cy);
            // Coalesce high-polling-rate queued WM_MOUSEMOVE events into this frame -> zero cursor trail / lag!
            MSG qmsg{};
            int coalesced = 0;
            while (coalesced < 32 && PeekMessageW(&qmsg, hwnd_, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE)) {
                if ((qmsg.wParam & MK_LBUTTON) == 0) break;
                cx = GET_X_LPARAM(qmsg.lParam);
                cy = GET_Y_LPARAM(qmsg.lParam);
                hoverClientPt_ = { cx, cy };
                processPoint(cx, cy);
                ++coalesced;
            }

            InvalidateHoverOverlays({ cx, cy });
            if (paintState_->activeTool == PaintTool::Clone || paintState_->activeTool == PaintTool::Heal) {
                int ox = 0, oy = 0;
                GetImageOffset(ox, oy);
                LONG mx = ox + static_cast<LONG>((lastPaintImgX_ + paintState_->cloneOffsetX + 0.5) * zoom_);
                LONG my = oy + static_cast<LONG>((lastPaintImgY_ + paintState_->cloneOffsetY + 0.5) * zoom_);
                InvalidateClient({ mx - 15, my - 15, mx + 16, my + 16 });
            }
        } else if (dragMode_ == DragMode::DrawShape && paintState_ && image_) {
            int ox = 0, oy = 0;
            GetImageOffset(ox, oy);
            float fx = static_cast<float>((cx - ox) / zoom_);
            float fy = static_cast<float>((cy - oy) / zoom_);
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                PaintEngine::ConstrainShapeDrag(paintState_->shapeKind, shapeStartImgX_, shapeStartImgY_, fx, fy);
            }
            shapeCurImgX_ = fx;
            shapeCurImgY_ = fy;
            InvalidateOverlayOnly();
        } else if (dragMode_ == DragMode::ClickZoomSelection) {
            if (std::abs(cx - dragStartClient_.x) >= 8 || std::abs(cy - dragStartClient_.y) >= 8) {
                movedDuringDrag_ = true;
            }
        } else {
            int newSbHover = HitTestScrollbar(cx, cy);
            if (newSbHover != hoverScrollBar_) {
                hoverScrollBar_ = newSbHover;
                InvalidateScrollbarStrips();
            }
            if (paintState_ && paintState_->panelOpen && paintState_->activeTool != PaintTool::Pointer) {
                // Redraw only the old + new brush ring areas
                InvalidateHoverOverlays({ cx, cy });
            }
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        hoverInCanvas_ = false;
        ui::HideHoverTooltip();
        if (hoverScrollBar_ != 0) {
            hoverScrollBar_ = 0;
            InvalidateScrollbarStrips();
        }
        if (emptyBtnHover_ || emptyPasteBtnHover_) {
            emptyBtnHover_ = false;
            emptyPasteBtnHover_ = false;
            Invalidate();
        }
        if (paintState_ && paintState_->panelOpen && paintState_->activeTool != PaintTool::Pointer) {
            Invalidate();
        }
        return 0;

    case WM_LBUTTONUP: {
        if (dragMode_ == DragMode::ScrollH || dragMode_ == DragMode::ScrollV) {
            dragMode_ = DragMode::None;
            ReleaseCapture();
            hoverScrollBar_ = HitTestScrollbar(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            InvalidateScrollbarStrips();
            return 0;
        }
        if (dragMode_ == DragMode::PaintStroke) {
            dragMode_ = DragMode::None;
            ReleaseCapture();
            bool editedLayer = false;
            PaintLayerSnapshot snap;
            if (image_ && paintLayer_ && undoStack_ &&
                paintEngine_.EndStroke(*image_, *paintLayer_, *undoStack_, editedLayer, snap)) {
                if (editedLayer) {
                    if (onPaintLayerEdited) onPaintLayerEdited(std::move(snap));
                } else {
                    if (onImageEdited) onImageEdited();
                }
            }
            // All painted pixels are already composited live into baseCache_ -> zero release lag!
            return 0;
        }
        if (dragMode_ == DragMode::DrawShape) {
            dragMode_ = DragMode::None;
            ReleaseCapture();
            if (image_ && paintLayer_ && paintState_) {
                PaintLayerSnapshot snap;
                PixelRect dirty{};
                if (PaintEngine::StampShape(*image_, *paintLayer_,
                                            shapeStartImgX_, shapeStartImgY_,
                                            shapeCurImgX_, shapeCurImgY_,
                                            *paintState_, snap, &dirty)) {
                    paintState_->lastUsed.shapeStrokeWidth = paintState_->shapeStrokeWidth;
                    paintState_->lastUsed.shapeOpacity = paintState_->shapeOpacity;
                    RECT dirtyCli{};
                    ImageRectToClient(dirty, dirtyCli);
                    InflateRect(&dirtyCli, 2, 2);
                    MarkBaseCacheDirty(dirtyCli, true);
                    Invalidate();
                    if (onPaintLayerEdited) onPaintLayerEdited(std::move(snap));
                } else {
                    InvalidateOverlayOnly();
                }
            }
            return 0;
        }
        if (dragMode_ == DragMode::ClickZoomSelection) {
            dragMode_ = DragMode::None;
            ReleaseCapture();
            if (overlay_ && overlay_->HasSelection() && image_) {
                RECT selRc{};
                ImageRectToClient(overlay_->SelectionRect(), selRc);
                POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                if (PtInRect(&selRc, pt)) {
                    ZoomToSelection(overlay_->SelectionRect());
                }
            }
            return 0;
        }
        if (dragMode_ == DragMode::DrawSelection ||
            dragMode_ == DragMode::ResizeSelection ||
            dragMode_ == DragMode::ResizePaste ||
            dragMode_ == DragMode::MovePaste) {
            bool hadMove = movedDuringDrag_;
            DragMode prev = dragMode_;
            dragMode_ = DragMode::None;
            ReleaseCapture();

            if (prev == DragMode::MovePaste && lmbPasteDrag_) {
                lmbPasteDrag_ = false;
                if (!hadMove) {
                    if (isTextFloating && isTextFloating()) {
                        if (onEditFloatingText) onEditFloatingText();
                    } else if (onCommitPaste) {
                        onCommitPaste();
                    }
                }
                return 0;
            }

            if (prev == DragMode::DrawSelection && overlay_ && image_) {
                if (hadMove && hasDraftSel_ && !draftSel_.IsEmpty()) {
                    // Apply final selection cleanly on mouse release
                    overlay_->SetSelection(draftSel_, image_->width, image_->height);
                    hasDraftSel_ = false;
                    draftSel_ = {};
                    InvalidateSelectionOutline(overlay_->SelectionRect());
                    if (onChanged) onChanged();
                } else {
                    hasDraftSel_ = false;
                    draftSel_ = {};
                    if (!hadMove && overlay_->HasSelection()) {
                        // Click outside selection clears it
                        const PixelRect oldSel = overlay_->SelectionRect();
                        overlay_->ClearAll();
                        InvalidateSelectionOutline(oldSel);
                        if (onChanged) onChanged();
                    }
                }
            } else if (prev == DragMode::MovePaste || prev == DragMode::ResizePaste || prev == DragMode::ResizeSelection) {
                if (onChanged) onChanged();
            }
        }
        return 0;
    }

    case WM_RBUTTONDOWN: {
        SetFocus(GetParent(hwnd_));
        if (isFullscreen_) {
            return 0; // no right-click file flipping in fullscreen
        }
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (overlay_ && overlay_->HasFloatingPaste()) {
            RECT pasteRc{};
            ImageRectToClient(overlay_->FloatingPaste().Rect(), pasteRc);
            if (PtInRect(&pasteRc, pt)) {
                dragMode_ = DragMode::MovePaste;
                lmbPasteDrag_ = false;
                dragStartClient_ = pt;
                dragStartImgX_ = overlay_->FloatingPaste().imageX;
                dragStartImgY_ = overlay_->FloatingPaste().imageY;
                movedDuringDrag_ = false;
                SetCapture(hwnd_);
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return 0;
            }
        }
        if (overlay_ && overlay_->HasSelection()) {
            RECT selRc{};
            ImageRectToClient(overlay_->SelectionRect(), selRc);
            if (PtInRect(&selRc, pt)) {
                dragMode_ = DragMode::MoveSelection;
                dragStartClient_ = pt;
                dragStartSel_ = overlay_->SelectionRect();
                movedDuringDrag_ = false;
                SetCapture(hwnd_);
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return 0;
            }
        }
        dragMode_ = DragMode::Pan;
        dragStartClient_ = pt;
        dragStartScrollX_ = scrollX_;
        dragStartScrollY_ = scrollY_;
        movedDuringDrag_ = false;
        SetCapture(hwnd_);
        return 0;
    }

    case WM_RBUTTONUP: {
        if (dragMode_ == DragMode::Pan || dragMode_ == DragMode::MoveSelection || dragMode_ == DragMode::MovePaste) {
            bool wasDrag = movedDuringDrag_;
            dragMode_ = DragMode::None;
            ReleaseCapture();
            if (!wasDrag && settings_ && settings_->rightClickContextMenu && onContextMenu) {
                onContextMenu();
            }
        }
        return 0;
    }

    case WM_MBUTTONDOWN: {
        if ((GetKeyState(VK_CONTROL) & 0x8000) && image_ && image_->IsValid()) {
            int cx = GET_X_LPARAM(lParam);
            int cy = GET_Y_LPARAM(lParam);
            if (std::abs(zoom_ - 1.0) > 0.01) {
                SetZoom(1.0, cx, cy);
            } else {
                ApplyFitMode(settings_ ? settings_->fitMode : FitMode::FitBigToDesktop);
            }
        }
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(hwnd_, &pt);
        if (ctrl) {
            if (delta > 0) ZoomIn(pt.x, pt.y);
            else ZoomOut(pt.x, pt.y);
            return 0;
        }
        if (shift) {
            ScrollBy(delta > 0 ? -64 : 64, 0);
            return 0;
        }
        // Rolling mouse wheel while hovering an overlay scrollbar scrolls along that bar
        int sb = HitTestScrollbar(pt.x, pt.y);
        if (sb == 2 && hasVScroll_) {
            ScrollBy(0, delta > 0 ? -72 : 72);
            return 0;
        }
        if (sb == 1 && hasHScroll_) {
            ScrollBy(delta > 0 ? -72 : 72, 0);
            return 0;
        }
        // Plain mouse wheel over the image itself intentionally does nothing
        return 0;
    }

    case WM_CANCELMODE:
        if (dragMode_ == DragMode::PaintStroke && image_ && paintLayer_) {
            paintEngine_.CancelStroke(*image_, *paintLayer_);
            dragMode_ = DragMode::None;
            Invalidate();
        } else if (dragMode_ != DragMode::None) {
            dragMode_ = DragMode::None;
            InvalidateOverlayOnly();
        }
        return 0;

    case WM_DESTROY:
        ReleaseBackbuffer();
        return 0;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace pixpeek
