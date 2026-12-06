#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <windows.h>

namespace pixpeek::ui26 {

// Deep Midnight Obsidian + Sky-Cyan (#28B2F5) 2026 Studio Palette (1-to-1 mockup match)
struct Palette {
    uint32_t titleBg;        // Top integrated title+menu bar (#0C0F14)
    uint32_t toolbarBg;      // Command bar & sidebar surface (#0E1117)
    uint32_t popupBg;        // Floating popups & elevated panels (#131720)
    uint32_t statusBg;       // Bottom status bar (#0B0E14)
    uint32_t canvasBg;       // Viewport backdrop behind image & dot grid (#090C11)
    uint32_t checkerA;       // Alpha checkerboard dark tile
    uint32_t checkerB;       // Alpha checkerboard light tile
    uint32_t divider;        // 1px crisp structural hairline (#1A202D)
    uint32_t borderSubtle;   // Subtle pill/card border (#222A39)
    uint32_t controlFill;    // Rest state for dark pill groups & buttons (#141822)
    uint32_t hoverFill;      // Hover state (#1E2534)
    uint32_t hoverBorder;    // Hover border (#2F3A52)
    uint32_t pressFill;      // Pressed state (#19202D)
    uint32_t chipFill;       // Input box / format chip fill (#141923)
    uint32_t chipBorder;     // Input box / format chip border (#232B3B)
    uint32_t accentTop;      // Primary sky-cyan top (#2CB7FA)
    uint32_t accentBot;      // Primary sky-cyan bottom (#1FA7ED)
    uint32_t accentHoverTop; // Hover sky-cyan top (#42C2FF)
    uint32_t accentHoverBot; // Hover sky-cyan bottom (#2BB3F7)
    uint32_t accentPress;    // Pressed sky-cyan (#1792D4)
    uint32_t accentSoft;     // Soft translucent cyan tint (#0F2536)
    uint32_t accentText;     // Crisp cyan highlight text (#38BDF8)
    uint32_t textPrimary;    // High-contrast primary text (#F1F5F9)
    uint32_t textSecondary;  // Secondary label text (#94A3B8)
    uint32_t textMuted;      // Dimmed/shortcut text (#64748B)
    uint32_t iconColor;      // Rest Lucide stroke glyph (#9AA5B8)
    uint32_t iconHover;      // Hover glyph (#F8FAFC)
    uint32_t menuPopupBg;    // Owner-drawn popup menu background
    uint32_t menuPopupHover; // Owner-drawn popup menu selected item
    uint32_t menuPopupBorder;// Popup menu separator / border
    bool isDark;
};

inline Palette GetPalette(bool dark) noexcept {
    if (dark) {
        return Palette{
            /* titleBg */         0xFF0C0F14u,
            /* toolbarBg */       0xFF0E1117u,
            /* popupBg */         0xFF131720u,
            /* statusBg */        0xFF0B0E14u,
            /* canvasBg */        0xFF090C11u,
            /* checkerA */        0xFF151922u,
            /* checkerB */        0xFF1D222Eu,
            /* divider */         0xFF1A202Du,
            /* borderSubtle */    0xFF222A39u,
            /* controlFill */     0xFF141822u,
            /* hoverFill */       0xFF1E2534u,
            /* hoverBorder */     0xFF2F3A52u,
            /* pressFill */       0xFF181F2Du,
            /* chipFill */        0xFF141923u,
            /* chipBorder */      0xFF232B3Bu,
            /* accentTop */       0xFF2CB7FAu,
            /* accentBot */       0xFF1FA7EDu,
            /* accentHoverTop */  0xFF42C2FFu,
            /* accentHoverBot */  0xFF2BB3F7u,
            /* accentPress */     0xFF1792D4u,
            /* accentSoft */      0xFF0F2536u,
            /* accentText */      0xFF38BDF8u,
            /* textPrimary */     0xFFF1F5F9u,
            /* textSecondary */   0xFF94A3B8u,
            /* textMuted */       0xFF64748Bu,
            /* iconColor */       0xFF9AA5B8u,
            /* iconHover */       0xFFF8FAFCu,
            /* menuPopupBg */     0xFF11151Eu,
            /* menuPopupHover */  0xFF1E2636u,
            /* menuPopupBorder */ 0xFF222A3Au,
            /* isDark */          true
        };
    }
    return Palette{
        /* titleBg */         0xFFF5F6FAu,
        /* toolbarBg */       0xFFFFFFFFu,
        /* popupBg */         0xFFFFFFFFu,
        /* statusBg */        0xFFF5F6FAu,
        /* canvasBg */        0xFFE8ECF2u,
        /* checkerA */        0xFFD8DCE5u,
        /* checkerB */        0xFFECEFF5u,
        /* divider */         0xFFDDE2ECu,
        /* borderSubtle */    0xFFCFD6E4u,
        /* controlFill */     0xFFEDF0F6u,
        /* hoverFill */       0xFFE2E8F2u,
        /* hoverBorder */     0xFFC0CBE0u,
        /* pressFill */       0xFFD4DDECu,
        /* chipFill */        0xFFF0F3F8u,
        /* chipBorder */      0xFFCED6E4u,
        /* accentTop */       0xFF00A8E0u,
        /* accentBot */       0xFF008EC4u,
        /* accentHoverTop */  0xFF19BAEEu,
        /* accentHoverBot */  0xFF009FD6u,
        /* accentPress */     0xFF007AABu,
        /* accentSoft */      0xFFD9F3FCu,
        /* accentText */      0xFF007EADu,
        /* textPrimary */     0xFF0F172Au,
        /* textSecondary */   0xFF475569u,
        /* textMuted */       0xFF7C8A9Eu,
        /* iconColor */       0xFF334155u,
        /* iconHover */       0xFF0F172Au,
        /* menuPopupBg */     0xFFFFFFFFu,
        /* menuPopupHover */  0xFFEBF1FAu,
        /* menuPopupBorder */ 0xFFDDE3EEu,
        /* isDark */          false
    };
}

inline COLORREF ArgbToColorRef(uint32_t argb) noexcept {
    uint8_t r = static_cast<uint8_t>((argb >> 16) & 0xFF);
    uint8_t g = static_cast<uint8_t>((argb >> 8) & 0xFF);
    uint8_t b = static_cast<uint8_t>(argb & 0xFF);
    return RGB(r, g, b);
}

inline void BlendPixel(uint8_t* dib, int w, int h, int stride, int x, int y, uint32_t argb, float coverage = 1.0f) noexcept {
    if (x < 0 || y < 0 || x >= w || y >= h || coverage <= 0.002f) return;
    uint32_t srcA = static_cast<uint32_t>(((argb >> 24) & 0xFF) * std::clamp(coverage, 0.0f, 1.0f) + 0.5f);
    if (srcA == 0) return;
    uint8_t* p = dib + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
    if (srcA >= 255) {
        p[0] = static_cast<uint8_t>(argb & 0xFF);
        p[1] = static_cast<uint8_t>((argb >> 8) & 0xFF);
        p[2] = static_cast<uint8_t>((argb >> 16) & 0xFF);
        p[3] = 255;
        return;
    }
    uint32_t inv = 255 - srcA;
    uint32_t sb = argb & 0xFF;
    uint32_t sg = (argb >> 8) & 0xFF;
    uint32_t sr = (argb >> 16) & 0xFF;
    p[0] = static_cast<uint8_t>((sb * srcA + p[0] * inv + 127) / 255);
    p[1] = static_cast<uint8_t>((sg * srcA + p[1] * inv + 127) / 255);
    p[2] = static_cast<uint8_t>((sr * srcA + p[2] * inv + 127) / 255);
    p[3] = 255;
}

inline uint32_t LerpArgb(uint32_t a, uint32_t b, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    auto lerpCh = [&](int shift) -> uint32_t {
        float ca = static_cast<float>((a >> shift) & 0xFF);
        float cb = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<uint32_t>(ca + (cb - ca) * t + 0.5f) << shift;
    };
    return lerpCh(24) | lerpCh(16) | lerpCh(8) | lerpCh(0);
}

inline void FillRectSolid(uint8_t* dib, int w, int h, int stride, int x0, int y0, int x1, int y1, uint32_t argb) noexcept {
    int lx0 = std::max(0, x0), ly0 = std::max(0, y0);
    int lx1 = std::min(w, x1), ly1 = std::min(h, y1);
    uint32_t a = (argb >> 24) & 0xFF;
    if (a == 255) {
        for (int y = ly0; y < ly1; ++y) {
            uint32_t* row = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(y) * stride);
            for (int x = lx0; x < lx1; ++x) row[x] = argb;
        }
    } else if (a > 0) {
        for (int y = ly0; y < ly1; ++y) {
            for (int x = lx0; x < lx1; ++x) BlendPixel(dib, w, h, stride, x, y, argb, 1.0f);
        }
    }
}

inline void FillCheckerRect(uint8_t* dib, int w, int h, int stride, int x0, int y0, int x1, int y1,
                            uint32_t colA, uint32_t colB, int cell = 6) noexcept {
    int lx0 = std::max(0, x0), ly0 = std::max(0, y0);
    int lx1 = std::min(w, x1), ly1 = std::min(h, y1);
    for (int y = ly0; y < ly1; ++y) {
        uint32_t* row = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(y) * stride);
        int cy = (y - y0) / cell;
        for (int x = lx0; x < lx1; ++x) {
            int cx = (x - x0) / cell;
            row[x] = ((cx ^ cy) & 1) ? colA : colB;
        }
    }
}

inline float SdfRoundedBox(float px, float py, float cx, float cy, float hx, float hy, float r) noexcept {
    float qx = std::fabs(px - cx) - (hx - r);
    float qy = std::fabs(py - cy) - (hy - r);
    float mx = std::max(qx, 0.0f);
    float my = std::max(qy, 0.0f);
    return std::sqrt(mx * mx + my * my) + std::min(std::max(qx, qy), 0.0f) - r;
}

inline void FillRoundedRectAA(uint8_t* dib, int w, int h, int stride,
                              float x, float y, float rw, float rh, float radius,
                              uint32_t colTop, uint32_t colBot = 0) noexcept {
    if (rw <= 0.0f || rh <= 0.0f) return;
    if (colBot == 0) colBot = colTop;
    float r = std::min(radius, std::min(rw, rh) * 0.5f);
    float cx = x + rw * 0.5f;
    float cy = y + rh * 0.5f;
    float hx = rw * 0.5f;
    float hy = rh * 0.5f;

    int ix0 = std::max(0, static_cast<int>(std::floor(x)) - 1);
    int iy0 = std::max(0, static_cast<int>(std::floor(y)) - 1);
    int ix1 = std::min(w, static_cast<int>(std::ceil(x + rw)) + 1);
    int iy1 = std::min(h, static_cast<int>(std::ceil(y + rh)) + 1);

    for (int py = iy0; py < iy1; ++py) {
        float fy = py + 0.5f;
        float t = std::clamp((fy - y) / rh, 0.0f, 1.0f);
        uint32_t col = (colTop == colBot) ? colTop : LerpArgb(colTop, colBot, t);
        for (int px = ix0; px < ix1; ++px) {
            float d = SdfRoundedBox(px + 0.5f, fy, cx, cy, hx, hy, r);
            if (d < 0.75f) {
                float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                BlendPixel(dib, w, h, stride, px, py, col, cov);
            }
        }
    }
}

inline void StrokeRoundedRectAA(uint8_t* dib, int w, int h, int stride,
                                float x, float y, float rw, float rh, float radius,
                                float thickness, uint32_t argb) noexcept {
    if (rw <= 0.0f || rh <= 0.0f || thickness <= 0.0f) return;
    float r = std::min(radius, std::min(rw, rh) * 0.5f);
    float cx = x + rw * 0.5f;
    float cy = y + rh * 0.5f;
    float hx = rw * 0.5f;
    float hy = rh * 0.5f;
    float halfT = thickness * 0.5f;

    int ix0 = std::max(0, static_cast<int>(std::floor(x - halfT)) - 1);
    int iy0 = std::max(0, static_cast<int>(std::floor(y - halfT)) - 1);
    int ix1 = std::min(w, static_cast<int>(std::ceil(x + rw + halfT)) + 1);
    int iy1 = std::min(h, static_cast<int>(std::ceil(y + rh + halfT)) + 1);

    for (int py = iy0; py < iy1; ++py) {
        float fy = py + 0.5f;
        for (int px = ix0; px < ix1; ++px) {
            float d = std::fabs(SdfRoundedBox(px + 0.5f, fy, cx, cy, hx, hy, r)) - halfT;
            if (d < 0.75f) {
                float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                BlendPixel(dib, w, h, stride, px, py, argb, cov);
            }
        }
    }
}

inline void DrawLineAA(uint8_t* dib, int w, int h, int stride,
                       float x0, float y0, float x1, float y1,
                       float thickness, uint32_t argb) noexcept {
    float halfT = thickness * 0.5f;
    int ix0 = std::max(0, static_cast<int>(std::floor(std::min(x0, x1) - halfT)) - 1);
    int iy0 = std::max(0, static_cast<int>(std::floor(std::min(y0, y1) - halfT)) - 1);
    int ix1 = std::min(w, static_cast<int>(std::ceil(std::max(x0, x1) + halfT)) + 1);
    int iy1 = std::min(h, static_cast<int>(std::ceil(std::max(y0, y1) + halfT)) + 1);

    float dx = x1 - x0;
    float dy = y1 - y0;
    float len2 = dx * dx + dy * dy;

    for (int py = iy0; py < iy1; ++py) {
        float fy = py + 0.5f;
        for (int px = ix0; px < ix1; ++px) {
            float fx = px + 0.5f;
            float t = (len2 > 1e-6f) ? std::clamp(((fx - x0) * dx + (fy - y0) * dy) / len2, 0.0f, 1.0f) : 0.0f;
            float qx = x0 + t * dx - fx;
            float qy = y0 + t * dy - fy;
            float d = std::sqrt(qx * qx + qy * qy) - halfT;
            if (d < 0.75f) {
                float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                BlendPixel(dib, w, h, stride, px, py, argb, cov);
            }
        }
    }
}

inline void DrawCircleAA(uint8_t* dib, int w, int h, int stride,
                         float cx, float cy, float radius,
                         float thickness, bool filled, uint32_t argb) noexcept {
    float halfT = thickness * 0.5f;
    float pad = radius + (filled ? 1.0f : halfT + 1.0f);
    int ix0 = std::max(0, static_cast<int>(std::floor(cx - pad)));
    int iy0 = std::max(0, static_cast<int>(std::floor(cy - pad)));
    int ix1 = std::min(w, static_cast<int>(std::ceil(cx + pad)));
    int iy1 = std::min(h, static_cast<int>(std::ceil(cy + pad)));

    for (int py = iy0; py < iy1; ++py) {
        float dy = (py + 0.5f) - cy;
        for (int px = ix0; px < ix1; ++px) {
            float dx = (px + 0.5f) - cx;
            float dist = std::sqrt(dx * dx + dy * dy);
            float d = filled ? (dist - radius) : (std::fabs(dist - radius) - halfT);
            if (d < 0.75f) {
                float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                BlendPixel(dib, w, h, stride, px, py, argb, cov);
            }
        }
    }
}

inline void DrawArcAA(uint8_t* dib, int w, int h, int stride,
                      float cx, float cy, float radius,
                      float startDeg, float sweepDeg,
                      float thickness, uint32_t argb) noexcept {
    int segs = std::max(14, static_cast<int>(std::fabs(sweepDeg) / 8.0f));
    const float kDeg2Rad = 3.14159265f / 180.0f;
    float prevX = cx + std::cos(startDeg * kDeg2Rad) * radius;
    float prevY = cy + std::sin(startDeg * kDeg2Rad) * radius;
    for (int i = 1; i <= segs; ++i) {
        float ang = (startDeg + sweepDeg * (static_cast<float>(i) / segs)) * kDeg2Rad;
        float nx = cx + std::cos(ang) * radius;
        float ny = cy + std::sin(ang) * radius;
        DrawLineAA(dib, w, h, stride, prevX, prevY, nx, ny, thickness, argb);
        prevX = nx;
        prevY = ny;
    }
}

// 2x2 supersampled anti-aliased filled polygon for razor-sharp solid vector glyphs
struct Pt2f { float x, y; };

inline void FillPolygonAA(uint8_t* dib, int w, int h, int stride,
                          const Pt2f* pts, int count, uint32_t argb) noexcept {
    if (!pts || count < 3) return;
    float minX = pts[0].x, maxX = pts[0].x, minY = pts[0].y, maxY = pts[0].y;
    for (int i = 1; i < count; ++i) {
        minX = std::min(minX, pts[i].x); maxX = std::max(maxX, pts[i].x);
        minY = std::min(minY, pts[i].y); maxY = std::max(maxY, pts[i].y);
    }
    int ix0 = std::max(0, static_cast<int>(std::floor(minX)) - 1);
    int iy0 = std::max(0, static_cast<int>(std::floor(minY)) - 1);
    int ix1 = std::min(w, static_cast<int>(std::ceil(maxX)) + 1);
    int iy1 = std::min(h, static_cast<int>(std::ceil(maxY)) + 1);

    auto inside = [&](float sx, float sy) -> bool {
        bool in = false;
        for (int i = 0, j = count - 1; i < count; j = i++) {
            float yi = pts[i].y, yj = pts[j].y;
            if (((yi > sy) != (yj > sy)) &&
                (sx < (pts[j].x - pts[i].x) * (sy - yi) / (yj - yi) + pts[i].x)) {
                in = !in;
            }
        }
        return in;
    };

    static constexpr float kOff[4][2] = { {0.25f, 0.25f}, {0.75f, 0.25f}, {0.25f, 0.75f}, {0.75f, 0.75f} };
    for (int py = iy0; py < iy1; ++py) {
        for (int px = ix0; px < ix1; ++px) {
            int hits = 0;
            for (int s = 0; s < 4; ++s) {
                if (inside(px + kOff[s][0], py + kOff[s][1])) ++hits;
            }
            if (hits > 0) BlendPixel(dib, w, h, stride, px, py, argb, hits * 0.25f);
        }
    }
}

inline void FillRotatedRoundedBoxAA(uint8_t* dib, int w, int h, int stride,
                                    float cx, float cy, float hx, float hy, float radius,
                                    float angleRad, uint32_t argb) noexcept {
    float ca = std::cos(angleRad), sa = std::sin(angleRad);
    float bound = std::sqrt(hx * hx + hy * hy) + 2.0f;
    int ix0 = std::max(0, static_cast<int>(std::floor(cx - bound)));
    int iy0 = std::max(0, static_cast<int>(std::floor(cy - bound)));
    int ix1 = std::min(w, static_cast<int>(std::ceil(cx + bound)));
    int iy1 = std::min(h, static_cast<int>(std::ceil(cy + bound)));
    float r = std::min(radius, std::min(hx, hy));

    for (int py = iy0; py < iy1; ++py) {
        float dy = (py + 0.5f) - cy;
        for (int px = ix0; px < ix1; ++px) {
            float dx = (px + 0.5f) - cx;
            float lx = dx * ca + dy * sa;
            float ly = -dx * sa + dy * ca;
            float d = SdfRoundedBox(lx, ly, 0.0f, 0.0f, hx, hy, r);
            if (d < 0.75f) {
                BlendPixel(dib, w, h, stride, px, py, argb, std::clamp(0.5f - d, 0.0f, 1.0f));
            }
        }
    }
}

inline void DrawToggleSwitchAA(uint8_t* dib, int w, int h, int stride,
                               float x, float y, float sw, float sh, bool on,
                               const Palette& pal) noexcept {
    float r = sh * 0.5f;
    uint32_t bg = on ? pal.accentTop : pal.controlFill;
    FillRoundedRectAA(dib, w, h, stride, x, y, sw, sh, r, bg);
    StrokeRoundedRectAA(dib, w, h, stride, x, y, sw, sh, r, 1.0f, on ? pal.accentHoverTop : pal.borderSubtle);
    float kr = r - 2.5f;
    float kx = on ? (x + sw - r) : (x + r);
    float ky = y + r;
    DrawCircleAA(dib, w, h, stride, kx, ky, kr, 0.0f, true, on ? 0xFFFFFFFFu : 0xFFB0B6C2u);
}

inline void DrawDropdownArrowAA(uint8_t* dib, int w, int h, int stride,
                                float cx, float cy, float sz, uint32_t col) noexcept {
    Pt2f tri[3] = {
        { cx - sz, cy - sz * 0.45f },
        { cx + sz, cy - sz * 0.45f },
        { cx,      cy + sz * 0.65f }
    };
    FillPolygonAA(dib, w, h, stride, tri, 3, col);
}

enum class IconId {
    None = 0,
    Paste1to1,
    Open,
    Save,
    Prev,
    Next,
    ZoomOut,
    ZoomIn,
    Zoom100,
    Fit,
    Fullscreen,
    RotateL,
    RotateR,
    Crop,
    Undo,
    Thumbs,
    Batch,
    Info,
    Settings,
    AppLogo,
    UploadTray,
    WinMin,
    WinMax,
    WinRestore,
    WinClose,
    ToolPointer,
    ToolHeal,
    ToolClone,
    ToolBrush,
    ToolEraser,
    ToolText,
    ToolShape,
    ToolEyedropper,
    ColorSwap,
    AlignLeft,
    AlignCenter,
    AlignRight,
    AlignJustify,
    FolderTree,
    TreePc,
    TreeDrive,
    TreeFolder,
    TreeFolderOpen,
    TreeDesktop,
    TreePictures,
    TreeDownloads,
    TreeDocuments,
    TreeUser,
    TreeMusic,
    TreeVideo,
    TreeRefresh,
    TreeSync
};

// Crisp uniform 1.4px Lucide-style thin-stroke vector glyphs matching the 2026 mockups 1-to-1
inline void DrawVectorIcon(uint8_t* dib, int w, int h, int stride,
                           IconId id, float cx, float cy, float s, uint32_t col,
                           uint32_t bgKnockout = 0xFF0E1117u) noexcept {
    (void)bgKnockout;
    const float u = s / 16.0f;
    const float t = std::max(1.25f, 1.32f * u);
    auto X = [&](float gx) { return cx + (gx - 8.0f) * u; };
    auto Y = [&](float gy) { return cy + (gy - 8.0f) * u; };

    switch (id) {
    case IconId::Paste1to1: {
        // Lucide Clipboard (thin stroke)
        StrokeRoundedRectAA(dib, w, h, stride, X(3.0f), Y(3.2f), 10.0f * u, 11.2f * u, 1.8f * u, t, col);
        FillRoundedRectAA(dib, w, h, stride, X(5.6f), Y(1.8f), 4.8f * u, 2.4f * u, 1.0f * u, bgKnockout);
        StrokeRoundedRectAA(dib, w, h, stride, X(5.4f), Y(1.8f), 5.2f * u, 2.6f * u, 1.1f * u, t, col);
        break;
    }
    case IconId::Open: {
        // Lucide Folder (thin crisp outline)
        DrawLineAA(dib, w, h, stride, X(2.0f), Y(4.2f), X(2.0f), Y(12.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.0f), Y(12.2f), X(14.0f), Y(12.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(14.0f), Y(12.2f), X(14.0f), Y(5.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(14.0f), Y(5.8f), X(8.0f), Y(5.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(5.8f), X(6.6f), Y(3.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.6f), Y(3.8f), X(2.4f), Y(3.8f), t, col);
        break;
    }
    case IconId::Save: {
        // Lucide Save / Floppy (thin outline)
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(2.4f), X(11.0f), Y(2.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(11.0f), Y(2.4f), X(13.6f), Y(5.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.6f), Y(5.0f), X(13.6f), Y(13.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.6f), Y(13.6f), X(2.4f), Y(13.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(13.6f), X(2.4f), Y(2.4f), t, col);
        StrokeRoundedRectAA(dib, w, h, stride, X(4.8f), Y(2.4f), 5.2f * u, 3.6f * u, 0.4f * u, t * 0.9f, col);
        StrokeRoundedRectAA(dib, w, h, stride, X(4.6f), Y(8.6f), 6.8f * u, 5.0f * u, 0.5f * u, t * 0.9f, col);
        break;
    }
    case IconId::Prev: {
        // Delicate Lucide ChevronLeft
        DrawLineAA(dib, w, h, stride, X(10.0f), Y(3.8f), X(5.8f), Y(8.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.8f), Y(8.0f), X(10.0f), Y(12.2f), t, col);
        break;
    }
    case IconId::Next: {
        // Delicate Lucide ChevronRight
        DrawLineAA(dib, w, h, stride, X(6.0f), Y(3.8f), X(10.2f), Y(8.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(10.2f), Y(8.0f), X(6.0f), Y(12.2f), t, col);
        break;
    }
    case IconId::ZoomOut: {
        DrawCircleAA(dib, w, h, stride, X(7.0f), Y(7.0f), 4.5f * u, t, false, col);
        DrawLineAA(dib, w, h, stride, X(10.3f), Y(10.3f), X(13.8f), Y(13.8f), t * 1.15f, col);
        DrawLineAA(dib, w, h, stride, X(5.0f), Y(7.0f), X(9.0f), Y(7.0f), t * 0.95f, col);
        break;
    }
    case IconId::ZoomIn: {
        DrawCircleAA(dib, w, h, stride, X(7.0f), Y(7.0f), 4.5f * u, t, false, col);
        DrawLineAA(dib, w, h, stride, X(10.3f), Y(10.3f), X(13.8f), Y(13.8f), t * 1.15f, col);
        DrawLineAA(dib, w, h, stride, X(5.0f), Y(7.0f), X(9.0f), Y(7.0f), t * 0.95f, col);
        DrawLineAA(dib, w, h, stride, X(7.0f), Y(5.0f), X(7.0f), Y(9.0f), t * 0.95f, col);
        break;
    }
    case IconId::Fit: {
        // Lucide Scan / Fit corners (thin crisp lines)
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(5.4f), X(2.4f), Y(2.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(2.6f), X(5.4f), Y(2.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(10.6f), Y(2.6f), X(13.6f), Y(2.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.6f), Y(2.6f), X(13.6f), Y(5.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(10.6f), X(2.4f), Y(13.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(13.4f), X(5.4f), Y(13.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(10.6f), Y(13.4f), X(13.6f), Y(13.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.6f), Y(13.4f), X(13.6f), Y(10.6f), t, col);
        break;
    }
    case IconId::Fullscreen: {
        // Lucide Maximize2 diagonal arrows
        DrawLineAA(dib, w, h, stride, X(9.6f), Y(2.6f), X(13.4f), Y(2.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.4f), Y(2.6f), X(13.4f), Y(6.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.2f), Y(2.8f), X(9.0f), Y(7.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.4f), Y(13.4f), X(2.6f), Y(13.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.6f), Y(13.4f), X(2.6f), Y(9.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.8f), Y(13.2f), X(7.0f), Y(9.0f), t, col);
        break;
    }
    case IconId::RotateL: {
        DrawArcAA(dib, w, h, stride, X(8.2f), Y(8.4f), 4.7f * u, -142.0f, 260.0f, t, col);
        DrawLineAA(dib, w, h, stride, X(3.6f), Y(3.6f), X(3.6f), Y(6.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.6f), Y(6.8f), X(6.8f), Y(6.8f), t, col);
        break;
    }
    case IconId::RotateR: {
        DrawArcAA(dib, w, h, stride, X(7.8f), Y(8.4f), 4.7f * u, -38.0f, -260.0f, t, col);
        DrawLineAA(dib, w, h, stride, X(12.4f), Y(3.6f), X(12.4f), Y(6.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.4f), Y(6.8f), X(9.2f), Y(6.8f), t, col);
        break;
    }
    case IconId::Crop: {
        DrawLineAA(dib, w, h, stride, X(4.6f), Y(1.8f), X(4.6f), Y(11.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(4.6f), Y(11.4f), X(14.2f), Y(11.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(1.8f), Y(4.6f), X(11.4f), Y(4.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(11.4f), Y(4.6f), X(11.4f), Y(14.2f), t, col);
        break;
    }
    case IconId::Undo: {
        // Lucide Undo2 thin curved arrow
        DrawLineAA(dib, w, h, stride, X(6.2f), Y(3.4f), X(3.0f), Y(6.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.0f), Y(6.6f), X(6.2f), Y(9.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.4f), Y(6.6f), X(10.0f), Y(6.6f), t, col);
        DrawArcAA(dib, w, h, stride, X(10.0f), Y(9.6f), 3.0f * u, -90.0f, 180.0f, t, col);
        DrawLineAA(dib, w, h, stride, X(10.0f), Y(12.6f), X(7.2f), Y(12.6f), t, col);
        break;
    }
    case IconId::Thumbs: {
        // Lucide LayoutGrid (4 thin rounded squares)
        StrokeRoundedRectAA(dib, w, h, stride, X(2.2f), Y(2.2f), 4.8f * u, 4.8f * u, 1.0f * u, t, col);
        StrokeRoundedRectAA(dib, w, h, stride, X(9.0f), Y(2.2f), 4.8f * u, 4.8f * u, 1.0f * u, t, col);
        StrokeRoundedRectAA(dib, w, h, stride, X(2.2f), Y(9.0f), 4.8f * u, 4.8f * u, 1.0f * u, t, col);
        StrokeRoundedRectAA(dib, w, h, stride, X(9.0f), Y(9.0f), 4.8f * u, 4.8f * u, 1.0f * u, t, col);
        break;
    }
    case IconId::Batch: {
        // Lucide Layers (3 crisp thin diamond planes)
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(2.2f), X(13.8f), Y(5.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.8f), Y(5.4f), X(8.0f), Y(8.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(8.6f), X(2.2f), Y(5.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.2f), Y(5.4f), X(8.0f), Y(2.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(8.6f), X(8.0f), Y(11.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(11.6f), X(13.6f), Y(8.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(11.4f), X(8.0f), Y(14.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(14.2f), X(13.6f), Y(11.4f), t, col);
        break;
    }
    case IconId::Info: {
        // Lucide Info circle
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(8.0f), 6.0f * u, t, false, col);
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(5.1f), 0.75f * u, 0.0f, true, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(7.4f), X(8.0f), Y(11.2f), t, col);
        break;
    }
    case IconId::Settings: {
        // Lucide Settings thin gear outline
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(8.0f), 4.4f * u, t, false, col);
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(8.0f), 1.9f * u, t * 0.9f, false, col);
        const float kDeg = 3.14159265f / 180.0f;
        for (int i = 0; i < 8; ++i) {
            float a = i * 45.0f * kDeg;
            float x0 = X(8.0f) + std::cos(a) * 4.5f * u;
            float y0 = Y(8.0f) + std::sin(a) * 4.5f * u;
            float x1 = X(8.0f) + std::cos(a) * 6.3f * u;
            float y1 = Y(8.0f) + std::sin(a) * 6.3f * u;
            DrawLineAA(dib, w, h, stride, x0, y0, x1, y1, t * 1.15f, col);
        }
        break;
    }
    case IconId::UploadTray: {
        // Lucide Upload (arrow up + bottom tray — exact match to Image 1 empty card!)
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(10.6f), X(8.0f), Y(2.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(4.8f), Y(6.0f), X(8.0f), Y(2.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(11.2f), Y(6.0f), X(8.0f), Y(2.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.6f), Y(10.2f), X(2.6f), Y(13.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.6f), Y(13.0f), X(13.4f), Y(13.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.4f), Y(13.0f), X(13.4f), Y(10.2f), t, col);
        break;
    }
    case IconId::WinMin: {
        DrawLineAA(dib, w, h, stride, X(3.5f), Y(8.0f), X(12.5f), Y(8.0f), std::max(1.1f, 1.15f * u), col);
        break;
    }
    case IconId::WinMax: {
        StrokeRoundedRectAA(dib, w, h, stride, X(3.6f), Y(3.6f), 8.8f * u, 8.8f * u, 1.1f * u, std::max(1.1f, 1.15f * u), col);
        break;
    }
    case IconId::WinRestore: {
        StrokeRoundedRectAA(dib, w, h, stride, X(3.2f), Y(5.2f), 7.6f * u, 7.6f * u, 0.9f * u, std::max(1.1f, 1.15f * u), col);
        DrawLineAA(dib, w, h, stride, X(5.4f), Y(3.2f), X(12.8f), Y(3.2f), std::max(1.1f, 1.15f * u), col);
        DrawLineAA(dib, w, h, stride, X(12.8f), Y(3.2f), X(12.8f), Y(10.6f), std::max(1.1f, 1.15f * u), col);
        break;
    }
    case IconId::WinClose: {
        float wt = std::max(1.15f, 1.2f * u);
        DrawLineAA(dib, w, h, stride, X(3.8f), Y(3.8f), X(12.2f), Y(12.2f), wt, col);
        DrawLineAA(dib, w, h, stride, X(12.2f), Y(3.8f), X(3.8f), Y(12.2f), wt, col);
        break;
    }
    case IconId::AppLogo: {
        FillRoundedRectAA(dib, w, h, stride, cx - s * 0.5f, cy - s * 0.5f, s, s, s * 0.25f, 0xFF2CB7FAu, 0xFF1FA7EDu);
        uint32_t darkInk = 0xFF07131Eu;
        float it = std::max(1.2f, 1.35f * u);
        StrokeRoundedRectAA(dib, w, h, stride, X(3.0f), Y(3.0f), 10.0f * u, 10.0f * u, 1.8f * u, it, darkInk);
        DrawCircleAA(dib, w, h, stride, X(5.8f), Y(5.8f), 1.05f * u, 0.0f, true, darkInk);
        DrawLineAA(dib, w, h, stride, X(3.4f), Y(11.6f), X(7.2f), Y(7.8f), it, darkInk);
        DrawLineAA(dib, w, h, stride, X(7.2f), Y(7.8f), X(9.6f), Y(10.0f), it, darkInk);
        DrawLineAA(dib, w, h, stride, X(9.2f), Y(9.6f), X(11.2f), Y(7.8f), it, darkInk);
        DrawLineAA(dib, w, h, stride, X(11.2f), Y(7.8f), X(12.6f), Y(9.4f), it, darkInk);
        break;
    }
    case IconId::ToolPointer: {
        // Thin-stroke Lucide MousePointer2 (exact match to Image 2!)
        DrawLineAA(dib, w, h, stride, X(3.8f), Y(2.2f), X(13.0f), Y(8.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.0f), Y(8.2f), X(8.6f), Y(9.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.6f), Y(9.4f), X(6.6f), Y(13.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.6f), Y(13.8f), X(3.8f), Y(2.2f), t, col);
        break;
    }
    case IconId::ToolHeal: {
        // Thin-stroke Lucide Bandage (exact match to Image 2!)
        const float ang = -0.785398f;
        const float ca = std::cos(ang), sa = std::sin(ang);
        auto pt = [&](float lx, float ly) -> Pt2f {
            return { X(8.0f + lx * ca - ly * sa), Y(8.0f + lx * sa + ly * ca) };
        };
        Pt2f a = pt(-3.8f, -2.2f), b = pt(3.8f, -2.2f), c = pt(3.8f, 2.2f), d = pt(-3.8f, 2.2f);
        DrawLineAA(dib, w, h, stride, a.x, a.y, b.x, b.y, t, col);
        DrawLineAA(dib, w, h, stride, d.x, d.y, c.x, c.y, t, col);
        Pt2f cL = pt(-3.8f, 0.0f), cR = pt(3.8f, 0.0f);
        DrawArcAA(dib, w, h, stride, cL.x, cL.y, 2.2f * u, 45.0f, 180.0f, t, col);
        DrawArcAA(dib, w, h, stride, cR.x, cR.y, 2.2f * u, -135.0f, 180.0f, t, col);
        // 4 tiny crisp dots in center
        Pt2f d1 = pt(-0.9f, -0.7f), d2 = pt(0.9f, -0.7f), d3 = pt(-0.9f, 0.7f), d4 = pt(0.9f, 0.7f);
        DrawCircleAA(dib, w, h, stride, d1.x, d1.y, 0.55f * u, 0.0f, true, col);
        DrawCircleAA(dib, w, h, stride, d2.x, d2.y, 0.55f * u, 0.0f, true, col);
        DrawCircleAA(dib, w, h, stride, d3.x, d3.y, 0.55f * u, 0.0f, true, col);
        DrawCircleAA(dib, w, h, stride, d4.x, d4.y, 0.55f * u, 0.0f, true, col);
        break;
    }
    case IconId::ToolClone: {
        // Thin-stroke Lucide Stamp (exact match to Image 2!)
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(4.2f), 2.1f * u, t, false, col);
        DrawLineAA(dib, w, h, stride, X(6.8f), Y(6.1f), X(6.0f), Y(9.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(9.2f), Y(6.1f), X(10.0f), Y(9.2f), t, col);
        StrokeRoundedRectAA(dib, w, h, stride, X(2.6f), Y(9.2f), 10.8f * u, 2.6f * u, 1.0f * u, t, col);
        DrawLineAA(dib, w, h, stride, X(3.0f), Y(13.6f), X(13.0f), Y(13.6f), t, col);
        break;
    }
    case IconId::ToolBrush: {
        // Thin-stroke Lucide Brush (exact match to Image 1 & 2!)
        DrawLineAA(dib, w, h, stride, X(13.6f), Y(2.4f), X(7.4f), Y(8.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.2f), Y(2.0f), X(6.4f), Y(7.8f), t * 0.85f, col);
        DrawCircleAA(dib, w, h, stride, X(5.2f), Y(10.6f), 2.1f * u, t, false, col);
        DrawLineAA(dib, w, h, stride, X(3.6f), Y(11.6f), X(2.0f), Y(13.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.4f), Y(12.7f), X(2.0f), Y(13.8f), t, col);
        break;
    }
    case IconId::ToolEraser: {
        // Thin-stroke Lucide Eraser (exact match to Image 2!)
        DrawLineAA(dib, w, h, stride, X(9.4f), Y(2.6f), X(13.8f), Y(7.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.8f), Y(7.0f), X(7.6f), Y(13.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(7.6f), Y(13.2f), X(4.4f), Y(13.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(4.4f), Y(13.2f), X(2.2f), Y(11.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.2f), Y(11.0f), X(9.4f), Y(2.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.8f), Y(6.8f), X(10.2f), Y(11.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.6f), Y(13.2f), X(13.8f), Y(13.2f), t, col);
        break;
    }
    case IconId::ToolText: {
        // Clean thin-stroke Lucide Type (T) (exact match to Image 2!)
        DrawLineAA(dib, w, h, stride, X(3.2f), Y(3.2f), X(12.8f), Y(3.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.2f), Y(3.2f), X(3.2f), Y(5.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.8f), Y(3.2f), X(12.8f), Y(5.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(3.2f), X(8.0f), Y(13.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.6f), Y(13.2f), X(10.4f), Y(13.2f), t, col);
        break;
    }
    case IconId::ToolShape: {
        // Lucide Shapes (crisp triangle top + circle bottom-left + rounded square bottom-right)
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(2.2f), X(11.0f), Y(7.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(11.0f), Y(7.2f), X(5.0f), Y(7.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.0f), Y(7.2f), X(8.0f), Y(2.2f), t, col);
        DrawCircleAA(dib, w, h, stride, X(4.8f), Y(11.4f), 2.5f * u, t, false, col);
        StrokeRoundedRectAA(dib, w, h, stride, X(9.0f), Y(9.0f), 4.8f * u, 4.8f * u, 1.0f * u, t, col);
        break;
    }
    case IconId::ToolEyedropper: {
        // Thin-stroke Lucide Pipette (exact match to Image 2!)
        DrawLineAA(dib, w, h, stride, X(10.2f), Y(3.4f), X(12.6f), Y(5.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.6f), Y(5.8f), X(5.4f), Y(13.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.4f), Y(13.0f), X(2.4f), Y(13.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(13.6f), X(3.0f), Y(10.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.0f), Y(10.6f), X(10.2f), Y(3.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.8f), Y(3.6f), X(12.4f), Y(7.2f), t, col);
        DrawCircleAA(dib, w, h, stride, X(12.2f), Y(3.8f), 1.6f * u, t, false, col);
        break;
    }
    case IconId::ColorSwap: {
        // Clean thin horizontal swap arrows (exact match to Image 2!)
        DrawLineAA(dib, w, h, stride, X(3.2f), Y(5.6f), X(12.6f), Y(5.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(10.2f), Y(3.4f), X(12.6f), Y(5.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(10.2f), Y(7.8f), X(12.6f), Y(5.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.8f), Y(10.4f), X(3.4f), Y(10.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.8f), Y(8.2f), X(3.4f), Y(10.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.8f), Y(12.6f), X(3.4f), Y(10.4f), t, col);
        break;
    }
    case IconId::AlignLeft: {
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(3.6f), X(13.6f), Y(3.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(6.6f), X(10.0f), Y(6.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(9.6f), X(12.8f), Y(9.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(12.6f), X(8.6f), Y(12.6f), t, col);
        break;
    }
    case IconId::AlignCenter: {
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(3.6f), X(13.6f), Y(3.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(4.2f), Y(6.6f), X(11.8f), Y(6.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.8f), Y(9.6f), X(13.2f), Y(9.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(4.8f), Y(12.6f), X(11.2f), Y(12.6f), t, col);
        break;
    }
    case IconId::AlignRight: {
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(3.6f), X(13.6f), Y(3.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.0f), Y(6.6f), X(13.6f), Y(6.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.2f), Y(9.6f), X(13.6f), Y(9.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(7.4f), Y(12.6f), X(13.6f), Y(12.6f), t, col);
        break;
    }
    case IconId::AlignJustify: {
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(3.6f), X(13.6f), Y(3.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(6.6f), X(13.6f), Y(6.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(9.6f), X(13.6f), Y(9.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(12.6f), X(13.6f), Y(12.6f), t, col);
        break;
    }
    case IconId::FolderTree: {
        // Lucide PanelRight + tree lines (right-side explorer sidebar button)
        StrokeRoundedRectAA(dib, w, h, stride, X(2.0f), Y(2.4f), 12.0f * u, 11.2f * u, 1.8f * u, t, col);
        DrawLineAA(dib, w, h, stride, X(9.2f), Y(2.8f), X(9.2f), Y(13.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(10.8f), Y(5.4f), X(12.6f), Y(5.4f), t * 0.9f, col);
        DrawLineAA(dib, w, h, stride, X(10.8f), Y(8.0f), X(12.6f), Y(8.0f), t * 0.9f, col);
        DrawLineAA(dib, w, h, stride, X(10.8f), Y(10.6f), X(12.2f), Y(10.6f), t * 0.9f, col);
        break;
    }
    case IconId::TreePc: {
        // Lucide Monitor (Этот компьютер)
        StrokeRoundedRectAA(dib, w, h, stride, X(2.0f), Y(2.4f), 12.0f * u, 8.2f * u, 1.3f * u, t, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(10.8f), X(8.0f), Y(13.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.0f), Y(13.4f), X(11.0f), Y(13.4f), t, col);
        break;
    }
    case IconId::TreeDrive: {
        // Lucide HardDrive (Локальный диск)
        StrokeRoundedRectAA(dib, w, h, stride, X(2.0f), Y(4.2f), 12.0f * u, 7.6f * u, 1.6f * u, t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(8.8f), X(13.6f), Y(8.8f), t * 0.85f, col);
        DrawCircleAA(dib, w, h, stride, X(11.3f), Y(10.3f), 0.7f * u, 0.0f, true, col);
        DrawCircleAA(dib, w, h, stride, X(9.2f), Y(10.3f), 0.7f * u, 0.0f, true, col);
        break;
    }
    case IconId::TreeFolder: {
        // Warm crisp folder silhouette/outline
        DrawLineAA(dib, w, h, stride, X(2.0f), Y(3.8f), X(6.4f), Y(3.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.4f), Y(3.8f), X(7.8f), Y(5.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(7.8f), Y(5.6f), X(14.0f), Y(5.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(14.0f), Y(5.6f), X(14.0f), Y(12.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(14.0f), Y(12.6f), X(2.0f), Y(12.6f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.0f), Y(12.6f), X(2.0f), Y(3.8f), t, col);
        break;
    }
    case IconId::TreeFolderOpen: {
        // Open folder outline
        DrawLineAA(dib, w, h, stride, X(2.0f), Y(3.8f), X(6.2f), Y(3.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.2f), Y(3.8f), X(7.5f), Y(5.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(7.5f), Y(5.4f), X(12.8f), Y(5.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.8f), Y(5.4f), X(12.8f), Y(7.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.0f), Y(3.8f), X(2.0f), Y(12.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.0f), Y(12.4f), X(3.6f), Y(7.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.6f), Y(7.4f), X(14.4f), Y(7.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(14.4f), Y(7.4f), X(12.8f), Y(12.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.8f), Y(12.4f), X(2.0f), Y(12.4f), t, col);
        break;
    }
    case IconId::TreeDesktop: {
        // Desktop window frame
        StrokeRoundedRectAA(dib, w, h, stride, X(2.0f), Y(2.8f), 12.0f * u, 9.2f * u, 1.4f * u, t, col);
        DrawLineAA(dib, w, h, stride, X(2.4f), Y(9.6f), X(13.6f), Y(9.6f), t * 0.85f, col);
        DrawLineAA(dib, w, h, stride, X(6.2f), Y(13.4f), X(9.8f), Y(13.4f), t, col);
        break;
    }
    case IconId::TreePictures: {
        // Lucide Image (Изображения)
        StrokeRoundedRectAA(dib, w, h, stride, X(2.2f), Y(2.6f), 11.6f * u, 10.8f * u, 1.5f * u, t, col);
        DrawCircleAA(dib, w, h, stride, X(5.6f), Y(5.8f), 1.0f * u, 0.0f, true, col);
        DrawLineAA(dib, w, h, stride, X(2.8f), Y(11.6f), X(6.6f), Y(8.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.6f), Y(8.0f), X(9.2f), Y(10.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(9.2f), Y(10.2f), X(11.2f), Y(8.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(11.2f), Y(8.2f), X(13.2f), Y(10.6f), t, col);
        break;
    }
    case IconId::TreeDownloads: {
        // Lucide Download (Загрузки)
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(2.6f), X(8.0f), Y(10.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.0f), Y(7.4f), X(8.0f), Y(10.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(11.0f), Y(7.4f), X(8.0f), Y(10.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.6f), Y(10.6f), X(2.6f), Y(13.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(2.6f), Y(13.2f), X(13.4f), Y(13.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(13.4f), Y(13.2f), X(13.4f), Y(10.6f), t, col);
        break;
    }
    case IconId::TreeDocuments: {
        // Lucide FileText (Документы)
        DrawLineAA(dib, w, h, stride, X(3.4f), Y(2.2f), X(9.6f), Y(2.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(9.6f), Y(2.2f), X(12.6f), Y(5.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.6f), Y(5.2f), X(12.6f), Y(13.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.6f), Y(13.8f), X(3.4f), Y(13.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(3.4f), Y(13.8f), X(3.4f), Y(2.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(5.6f), Y(8.0f), X(10.4f), Y(8.0f), t * 0.9f, col);
        DrawLineAA(dib, w, h, stride, X(5.6f), Y(10.6f), X(10.4f), Y(10.6f), t * 0.9f, col);
        break;
    }
    case IconId::TreeUser: {
        // Lucide User (Профиль)
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(5.2f), 2.5f * u, t, false, col);
        DrawArcAA(dib, w, h, stride, X(8.0f), Y(14.2f), 4.6f * u, -160.0f, 140.0f, t, col);
        break;
    }
    case IconId::TreeMusic: {
        // Lucide Music
        DrawLineAA(dib, w, h, stride, X(6.2f), Y(11.6f), X(6.2f), Y(4.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(6.2f), Y(4.2f), X(12.6f), Y(3.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.6f), Y(3.0f), X(12.6f), Y(10.4f), t, col);
        DrawCircleAA(dib, w, h, stride, X(4.7f), Y(11.8f), 1.6f * u, t, false, col);
        DrawCircleAA(dib, w, h, stride, X(11.1f), Y(10.6f), 1.6f * u, t, false, col);
        break;
    }
    case IconId::TreeVideo: {
        // Lucide Film / Play box
        StrokeRoundedRectAA(dib, w, h, stride, X(2.2f), Y(3.2f), 11.6f * u, 9.6f * u, 1.6f * u, t, col);
        Pt2f tri[3] = { { X(6.6f), Y(5.8f) }, { X(10.6f), Y(8.0f) }, { X(6.6f), Y(10.2f) } };
        FillPolygonAA(dib, w, h, stride, tri, 3, col);
        break;
    }
    case IconId::TreeRefresh: {
        // Lucide RefreshCw
        DrawArcAA(dib, w, h, stride, X(8.0f), Y(8.0f), 4.6f * u, -50.0f, 290.0f, t, col);
        DrawLineAA(dib, w, h, stride, X(12.2f), Y(3.2f), X(12.4f), Y(6.4f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.4f), Y(6.4f), X(9.4f), Y(6.2f), t, col);
        break;
    }
    case IconId::TreeSync: {
        // Lucide Crosshair / Locate current folder
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(8.0f), 4.2f * u, t, false, col);
        DrawCircleAA(dib, w, h, stride, X(8.0f), Y(8.0f), 1.1f * u, 0.0f, true, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(1.8f), X(8.0f), Y(3.8f), t, col);
        DrawLineAA(dib, w, h, stride, X(8.0f), Y(12.2f), X(8.0f), Y(14.2f), t, col);
        DrawLineAA(dib, w, h, stride, X(1.8f), Y(8.0f), X(3.8f), Y(8.0f), t, col);
        DrawLineAA(dib, w, h, stride, X(12.2f), Y(8.0f), X(14.2f), Y(8.0f), t, col);
        break;
    }
    default:
        break;
    }
}

} // namespace pixpeek::ui26
