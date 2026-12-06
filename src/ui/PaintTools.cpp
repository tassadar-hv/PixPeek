#include "PaintTools.h"
#include "Theme2026.h"
#include "UiLang.h"
#include "../core/ParallelFor.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace pixpeek {

namespace {

inline uint8_t ClampU8(float v) noexcept {
    if (v <= 0.0f) return 0;
    if (v >= 255.0f) return 255;
    return static_cast<uint8_t>(v + 0.5f);
}

inline float Smoothstep(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline void EnsurePaintLayerAllocated(const ImageBuffer& baseImg, ImageBuffer& paintLayer) {
    if (!baseImg.IsValid()) return;
    if (!paintLayer.IsValid() || paintLayer.width != baseImg.width || paintLayer.height != baseImg.height) {
        // VirtualAlloc / HEAP_ZERO_MEMORY already hand back zeroed pages: no 4*W*H memset
        paintLayer.Allocate(baseImg.width, baseImg.height, 32, true, L"PaintLayer");
    }
}

inline uint32_t FastRand(uint32_t& s) noexcept {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

inline void CopyRegionPixels(const ImageBuffer& src, const PixelRect& r, std::vector<uint8_t>& out) {
    out.resize(static_cast<size_t>(r.w) * r.h * 4);
    for (int32_t y = 0; y < r.h; ++y) {
        std::memcpy(out.data() + static_cast<size_t>(y) * r.w * 4,
                    src.Row(static_cast<uint32_t>(r.y + y)) + static_cast<size_t>(r.x) * 4,
                    static_cast<size_t>(r.w) * 4);
    }
}

constexpr int32_t kSnapTile = 64;

// Per-dab precomputed brush tip parameters (trig hoisted out of the per-pixel loop)
struct DabMask {
    float radius, invRadius, soft, ca, sa, invRound, aaBand, inner, invOuter;
    BrushShape shape;
    bool hardTip;
    bool tiny;

    DabMask(float r, float softness01, BrushShape sh, float angleDeg, float roundness01, bool hard) noexcept {
        radius = r;
        invRadius = 1.0f / std::max(0.0001f, r);
        shape = sh;
        hardTip = hard;
        tiny = (r <= 0.55f);
        float ang = angleDeg * (3.14159265f / 180.0f);
        ca = std::cos(ang); sa = std::sin(ang);
        invRound = 1.0f / std::clamp(roundness01, 0.15f, 1.0f);
        soft = std::clamp(softness01, 0.0f, 1.0f);
        aaBand = std::min(0.95f, 1.25f / std::max(1.5f, r));
        inner = std::max(0.0f, (1.0f - soft) * (1.0f - aaBand));
        invOuter = 1.0f / std::max(0.001f, 1.0f - inner);
    }

    float Eval(float dx, float dy) const noexcept {
        if (tiny) return (std::fabs(dx) <= 0.52f && std::fabs(dy) <= 0.52f) ? 1.0f : 0.0f;
        float lx = dx * ca + dy * sa;
        float ly = (-dx * sa + dy * ca) * invRound;
        float normDist = 1.0f;
        switch (shape) {
        case BrushShape::Round: {
            float d2 = (lx * lx + ly * ly) * invRadius * invRadius;
            if (d2 >= 1.0f) return 0.0f;
            normDist = std::sqrt(d2);
            break;
        }
        case BrushShape::Square:
            normDist = std::max(std::fabs(lx), std::fabs(ly)) * invRadius;
            break;
        case BrushShape::Calligraphy: {
            const float c45 = 0.70710678f;
            float ux = (lx + ly) * c45;
            float uy = (-lx + ly) * c45 / 0.28f;
            normDist = std::sqrt(ux * ux + uy * uy) * invRadius;
            break;
        }
        case BrushShape::Star4: {
            float r = std::sqrt(lx * lx + ly * ly);
            if (r >= radius) return 0.0f;
            float a = std::atan2(ly, lx);
            float spike = 0.38f + 0.62f * std::pow(std::fabs(std::cos(2.0f * a)), 1.6f);
            normDist = r / (radius * spike);
            break;
        }
        case BrushShape::Star6: {
            float r = std::sqrt(lx * lx + ly * ly);
            if (r >= radius) return 0.0f;
            float a = std::atan2(ly, lx);
            float spike = 0.45f + 0.55f * std::pow(std::fabs(std::cos(3.0f * a)), 1.4f);
            normDist = r / (radius * spike);
            break;
        }
        case BrushShape::Cross: {
            float arm = radius * 0.34f;
            float d1 = std::max(std::fabs(lx) * invRadius, std::fabs(ly) / arm);
            float d2 = std::max(std::fabs(ly) * invRadius, std::fabs(lx) / arm);
            normDist = std::min(d1, d2);
            break;
        }
        case BrushShape::Hexagon: {
            float ax = std::fabs(lx);
            float ay = std::fabs(ly);
            float d = std::max(ay, ax * 0.8660254f + ay * 0.5f);
            normDist = d / (radius * 0.92f);
            break;
        }
        }
        if (normDist >= 1.0f) return 0.0f;
        if (hardTip) return 1.0f;
        if (normDist <= inner) return 1.0f;
        return 1.0f - Smoothstep((normDist - inner) * invOuter);
    }
};

} // namespace

namespace {
// Shape "norm" for a direction in the tip's local frame: boundary is where it reaches 1.
// All shapes are positively homogeneous of degree 1, so boundary distance = 1 / norm(unit dir).
float ShapeNormUnit(BrushShape shape, float lx, float ly) noexcept {
    switch (shape) {
    case BrushShape::Round: return std::sqrt(lx * lx + ly * ly);
    case BrushShape::Square: return std::max(std::fabs(lx), std::fabs(ly));
    case BrushShape::Calligraphy: {
        const float c45 = 0.70710678f;
        float ux = (lx + ly) * c45, uy = (-lx + ly) * c45 / 0.28f;
        return std::sqrt(ux * ux + uy * uy);
    }
    case BrushShape::Star4: case BrushShape::Star6: {
        float r = std::sqrt(lx * lx + ly * ly);
        float a = std::atan2(ly, lx);
        float spike = (shape == BrushShape::Star4)
            ? 0.38f + 0.62f * std::pow(std::fabs(std::cos(2.0f * a)), 1.6f)
            : 0.45f + 0.55f * std::pow(std::fabs(std::cos(3.0f * a)), 1.4f);
        return r / spike;
    }
    case BrushShape::Cross: {
        const float arm = 0.34f;
        float d1 = std::max(std::fabs(lx), std::fabs(ly) / arm);
        float d2 = std::max(std::fabs(ly), std::fabs(lx) / arm);
        return std::min(d1, d2);
    }
    case BrushShape::Hexagon: {
        float ax = std::fabs(lx), ay = std::fabs(ly);
        return std::max(ay, ax * 0.8660254f + ay * 0.5f) / 0.92f;
    }
    }
    return std::sqrt(lx * lx + ly * ly);
}
} // namespace

void PaintEngine::BuildBrushOutline(BrushShape shape, float radius, float angleDeg, float roundness01,
                                    float* xs, float* ys, int n) noexcept {
    const float ang = angleDeg * (3.14159265f / 180.0f);
    const float ca = std::cos(ang), sa = std::sin(ang);
    const float invRound = 1.0f / std::clamp(roundness01, 0.15f, 1.0f);
    for (int i = 0; i < n; ++i) {
        // March in *world* directions so the outline is evenly sampled after rotation/squash
        float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(n);
        float wx = std::cos(t), wy = std::sin(t);
        float lx = wx * ca + wy * sa;
        float ly = (-wx * sa + wy * ca) * invRound;
        float nrm = ShapeNormUnit(shape, lx, ly);
        float d = (nrm > 1e-6f) ? radius / nrm : radius;
        xs[i] = wx * d;
        ys[i] = wy * d;
    }
}

float PaintEngine::EvalBrushMask(float dx, float dy, float radius,
                                 float softness01, BrushShape shape,
                                 float angleDeg, float roundness01, bool hardTip) noexcept {
    if (radius <= 0.55f) {
        return (std::fabs(dx) <= 0.52f && std::fabs(dy) <= 0.52f) ? 1.0f : 0.0f;
    }

    // Rotate & apply roundness squeeze
    float ang = angleDeg * (3.14159265f / 180.0f);
    float ca = std::cos(ang), sa = std::sin(ang);
    float lx = dx * ca + dy * sa;
    float ly = (-dx * sa + dy * ca) / std::clamp(roundness01, 0.15f, 1.0f);

    float normDist = 1.0f;
    switch (shape) {
    case BrushShape::Round:
        normDist = std::sqrt(lx * lx + ly * ly) / radius;
        break;
    case BrushShape::Square:
        normDist = std::max(std::fabs(lx), std::fabs(ly)) / radius;
        break;
    case BrushShape::Calligraphy: {
        // Slanted 45-degree oval calligraphy nib
        const float c45 = 0.70710678f;
        float ux = (lx + ly) * c45;
        float uy = (-lx + ly) * c45 / 0.28f;
        normDist = std::sqrt(ux * ux + uy * uy) / radius;
        break;
    }
    case BrushShape::Star4: {
        float r = std::sqrt(lx * lx + ly * ly);
        float a = std::atan2(ly, lx);
        float spike = 0.38f + 0.62f * std::pow(std::fabs(std::cos(2.0f * a)), 1.6f);
        normDist = r / (radius * spike);
        break;
    }
    case BrushShape::Star6: {
        float r = std::sqrt(lx * lx + ly * ly);
        float a = std::atan2(ly, lx);
        float spike = 0.45f + 0.55f * std::pow(std::fabs(std::cos(3.0f * a)), 1.4f);
        normDist = r / (radius * spike);
        break;
    }
    case BrushShape::Cross: {
        float arm = radius * 0.34f;
        float d1 = std::max(std::fabs(lx) / radius, std::fabs(ly) / arm);
        float d2 = std::max(std::fabs(ly) / radius, std::fabs(lx) / arm);
        normDist = std::min(d1, d2);
        break;
    }
    case BrushShape::Hexagon: {
        float ax = std::fabs(lx);
        float ay = std::fabs(ly);
        float d = std::max(ay, ax * 0.8660254f + ay * 0.5f);
        normDist = d / (radius * 0.92f);
        break;
    }
    }

    if (normDist >= 1.0f) return 0.0f;
    if (hardTip) return 1.0f;

    float soft = std::clamp(softness01, 0.0f, 1.0f);
    // Keep at least a 1px anti-aliased edge even at 0% softness
    float aaBand = std::min(0.95f, 1.25f / std::max(1.5f, radius));
    float inner = std::max(0.0f, (1.0f - soft) * (1.0f - aaBand));
    if (normDist <= inner) return 1.0f;
    float t = (normDist - inner) / std::max(0.001f, 1.0f - inner);
    return 1.0f - Smoothstep(t);
}

void PaintEngine::RenderDabPreview(uint8_t* dib, int w, int h, int stride,
                                   const RECT& rc, const PaintState& st,
                                   uint32_t checkerA, uint32_t checkerB) noexcept {
    ui26::FillCheckerRect(dib, w, h, stride, rc.left, rc.top, rc.right, rc.bottom, checkerA, checkerB, 6);
    int rw = rc.right - rc.left;
    int rh = rc.bottom - rc.top;
    float cx = rc.left + rw * 0.5f;
    float cy = rc.top + rh * 0.5f;
    float maxR = std::min(rw, rh) * 0.42f;
    float dispR = std::clamp(st.brushSize * 0.5f, 1.5f, maxR);
    float soft01 = st.softness / 100.0f;
    float round01 = st.roundness / 100.0f;

    int x0 = std::max<int>(rc.left, static_cast<int>(std::floor(cx - dispR)) - 1);
    int y0 = std::max<int>(rc.top, static_cast<int>(std::floor(cy - dispR)) - 1);
    int x1 = std::min<int>(rc.right, static_cast<int>(std::ceil(cx + dispR)) + 1);
    int y1 = std::min<int>(rc.bottom, static_cast<int>(std::ceil(cy + dispR)) + 1);

    for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
            float m = EvalBrushMask((px + 0.5f) - cx, (py + 0.5f) - cy, dispR,
                                    soft01, st.brushShape, static_cast<float>(st.angleDeg),
                                    round01, st.hardTip);
            if (m > 0.002f) ui26::BlendPixel(dib, w, h, stride, px, py, 0xFFFFFFFFu, m);
        }
    }
}

void PaintEngine::RenderWavyStrokePreview(uint8_t* dib, int w, int h, int stride,
                                          const RECT& rc, const PaintState& st,
                                          uint32_t checkerA, uint32_t checkerB) noexcept {
    ui26::FillCheckerRect(dib, w, h, stride, rc.left, rc.top, rc.right, rc.bottom, checkerA, checkerB, 6);
    int rw = rc.right - rc.left;
    int rh = rc.bottom - rc.top;
    if (rw <= 8 || rh <= 8) return;

    float dispR = std::clamp(st.brushSize * 0.35f, 2.0f, rh * 0.28f);
    float soft01 = st.softness / 100.0f;
    float round01 = st.roundness / 100.0f;
    float stepPx = std::max(1.2f, dispR * 2.0f * (std::clamp(st.spacing, 1, 200) / 100.0f));

    float padX = dispR + 10.0f;
    float xStart = rc.left + padX;
    float xEnd = rc.right - padX;
    if (xEnd <= xStart) return;
    float midY = rc.top + rh * 0.5f;
    float amp = std::max(2.0f, rh * 0.22f);

    // Accumulate max dab coverage along the sine wave so the spacing (Шаг) is visibly accurate
    std::vector<float> cov(static_cast<size_t>(rw) * rh, 0.0f);
    auto stampAt = [&](float sx, float sy) {
        int ix0 = std::max<int>(rc.left, static_cast<int>(std::floor(sx - dispR)) - 1);
        int iy0 = std::max<int>(rc.top, static_cast<int>(std::floor(sy - dispR)) - 1);
        int ix1 = std::min<int>(rc.right, static_cast<int>(std::ceil(sx + dispR)) + 1);
        int iy1 = std::min<int>(rc.bottom, static_cast<int>(std::ceil(sy + dispR)) + 1);
        for (int py = iy0; py < iy1; ++py) {
            float* cRow = cov.data() + static_cast<size_t>(py - rc.top) * rw;
            for (int px = ix0; px < ix1; ++px) {
                float m = EvalBrushMask((px + 0.5f) - sx, (py + 0.5f) - sy, dispR,
                                        soft01, st.brushShape, static_cast<float>(st.angleDeg),
                                        round01, st.hardTip);
                float& dst = cRow[px - rc.left];
                if (m > dst) dst = m;
            }
        }
    };

    float prevX = xStart;
    float prevY = midY;
    stampAt(prevX, prevY);
    float accDist = 0.0f;
    const int samples = 240;
    for (int i = 1; i <= samples; ++i) {
        float t = static_cast<float>(i) / samples;
        float cx = xStart + (xEnd - xStart) * t;
        float cy = midY - std::sin(t * 6.2831853f) * amp;
        float seg = std::hypot(cx - prevX, cy - prevY);
        accDist += seg;
        if (accDist >= stepPx) {
            stampAt(cx, cy);
            accDist = std::fmod(accDist, stepPx);
        }
        prevX = cx;
        prevY = cy;
    }

    for (int y = 0; y < rh; ++y) {
        const float* cRow = cov.data() + static_cast<size_t>(y) * rw;
        for (int x = 0; x < rw; ++x) {
            if (cRow[x] > 0.002f) {
                ui26::BlendPixel(dib, w, h, stride, rc.left + x, rc.top + y, 0xFFFFFFFFu, cRow[x]);
            }
        }
    }
}

void PaintEngine::FlattenPaintLayer(ImageBuffer& baseImg, const ImageBuffer& paintLayer) noexcept {
    if (!baseImg.IsValid() || !paintLayer.IsValid()) return;
    if (baseImg.width != paintLayer.width || baseImg.height != paintLayer.height) return;
    const int32_t H = static_cast<int32_t>(baseImg.height);
    const uint32_t W = baseImg.width;
    const int32_t minRows = (static_cast<uint64_t>(W) * H >= 65536ULL) ? 32 : (H + 1);
    ParallelFor(0, H, minRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int32_t y = yBegin; y < yEnd; ++y) {
            uint8_t* d = baseImg.Row(static_cast<uint32_t>(y));
            const uint8_t* s = paintLayer.Row(static_cast<uint32_t>(y));
            for (uint32_t x = 0; x < W; ++x) {
                uint32_t a = s[x * 4 + 3];
                if (a == 0) continue;
                if (a == 255) {
                    d[x * 4 + 0] = s[x * 4 + 0];
                    d[x * 4 + 1] = s[x * 4 + 1];
                    d[x * 4 + 2] = s[x * 4 + 2];
                    d[x * 4 + 3] = 255;
                } else {
                    uint32_t inv = 255 - a;
                    d[x * 4 + 0] = static_cast<uint8_t>((s[x * 4 + 0] * a + d[x * 4 + 0] * inv + 127) / 255);
                    d[x * 4 + 1] = static_cast<uint8_t>((s[x * 4 + 1] * a + d[x * 4 + 1] * inv + 127) / 255);
                    d[x * 4 + 2] = static_cast<uint8_t>((s[x * 4 + 2] * a + d[x * 4 + 2] * inv + 127) / 255);
                    d[x * 4 + 3] = static_cast<uint8_t>(std::max<uint32_t>(d[x * 4 + 3], a));
                }
            }
        }
    });
}

void PaintEngine::BeginLazySnapshot(const ImageBuffer& target) {
    snapTarget_ = &target;
    snapshot_.Reset();
    strokeUndoTiles_.clear();
    if (!target.IsValid()) return;
    // VirtualAlloc'd pages are demand-zero: allocation is O(1), physical memory is only
    // committed for tiles we actually copy.
    if (!snapshot_.Allocate(target.width, target.height, target.bpp, target.hasAlpha, target.formatName)) return;
    tilesX_ = (target.width + kSnapTile - 1) / kSnapTile;
    tilesY_ = (target.height + kSnapTile - 1) / kSnapTile;
    tileCaptured_.assign(static_cast<size_t>(tilesX_) * tilesY_, 0);
    tileFullMask_.assign(static_cast<size_t>(tilesX_) * tilesY_, 0);
}

void PaintEngine::EnsureSnap(int32_t x0, int32_t y0, int32_t x1, int32_t y1) noexcept {
    if (!snapTarget_ || !snapshot_.IsValid()) return;
    const int32_t W = static_cast<int32_t>(snapshot_.width);
    const int32_t H = static_cast<int32_t>(snapshot_.height);
    x0 = std::clamp(x0, 0, W - 1); x1 = std::clamp(x1, 0, W - 1);
    y0 = std::clamp(y0, 0, H - 1); y1 = std::clamp(y1, 0, H - 1);
    if (x0 > x1 || y0 > y1) return;
    const int32_t tx0 = x0 / kSnapTile, tx1 = x1 / kSnapTile;
    const int32_t ty0 = y0 / kSnapTile, ty1 = y1 / kSnapTile;

    struct PendingTile { int32_t tx, ty; size_t undoIdx; };
    std::vector<PendingTile> pending;
    const bool saveUndoTile = strokeTargetsPaintLayer_;
    const size_t baseUndoSize = strokeUndoTiles_.size();

    for (int32_t ty = ty0; ty <= ty1; ++ty) {
        const size_t rowBase = static_cast<size_t>(ty) * tilesX_;
        for (int32_t tx = tx0; tx <= tx1; ++tx) {
            if (tileCaptured_[rowBase + tx]) continue;
            tileCaptured_[rowBase + tx] = 1; // claimed; refined to 1 (allZero) or 2 (nonZero) below
            size_t uIdx = saveUndoTile ? (baseUndoSize + pending.size()) : 0;
            pending.push_back({ tx, ty, uIdx });
        }
    }
    if (pending.empty()) return;

    if (saveUndoTile) {
        strokeUndoTiles_.resize(baseUndoSize + pending.size());
    }

    auto captureOne = [&](int32_t idx) {
        const PendingTile& pt = pending[static_cast<size_t>(idx)];
        const int32_t px = pt.tx * kSnapTile;
        const int32_t pw = std::min(kSnapTile, W - px);
        const int32_t py = pt.ty * kSnapTile;
        const int32_t ph = std::min(kSnapTile, H - py);
        const size_t rowBytes = static_cast<size_t>(pw) * 4;

        bool isZero = false;
        if (saveUndoTile) {
            // Fast 64-bit zero-tile check: completely empty paintLayer tiles need ZERO malloc & ZERO snapshot copy!
            uint64_t acc = 0;
            const size_t qwords = rowBytes / 8;
            for (int32_t y = py; y < py + ph && acc == 0; ++y) {
                const uint8_t* srcRow = snapTarget_->Row(static_cast<uint32_t>(y)) + static_cast<size_t>(px) * 4;
                const uint64_t* q = reinterpret_cast<const uint64_t*>(srcRow);
                for (size_t i = 0; i < qwords; ++i) acc |= q[i];
                if (rowBytes & 4) acc |= *reinterpret_cast<const uint32_t*>(srcRow + qwords * 8);
            }
            isZero = (acc == 0);
        }

        if (isZero) {
            tileCaptured_[static_cast<size_t>(pt.ty) * tilesX_ + pt.tx] = 1;
            PaintLayerTile& tile = strokeUndoTiles_[pt.undoIdx];
            tile.x = px; tile.y = py; tile.w = pw; tile.h = ph;
            tile.allZero = true;
            return;
        }

        tileCaptured_[static_cast<size_t>(pt.ty) * tilesX_ + pt.tx] = 2;
        PaintLayerTile* tilePtr = saveUndoTile ? &strokeUndoTiles_[pt.undoIdx] : nullptr;
        if (tilePtr) {
            tilePtr->x = px; tilePtr->y = py; tilePtr->w = pw; tilePtr->h = ph;
            tilePtr->allZero = false;
            tilePtr->beforePixels.resize(rowBytes * static_cast<size_t>(ph));
        }
        for (int32_t y = py; y < py + ph; ++y) {
            const uint8_t* srcRow = snapTarget_->Row(static_cast<uint32_t>(y)) + static_cast<size_t>(px) * 4;
            std::memcpy(snapshot_.Row(static_cast<uint32_t>(y)) + static_cast<size_t>(px) * 4,
                        srcRow, rowBytes);
            if (tilePtr) {
                std::memcpy(tilePtr->beforePixels.data() + static_cast<size_t>(y - py) * rowBytes,
                            srcRow, rowBytes);
            }
        }
    };

    const int32_t nPend = static_cast<int32_t>(pending.size());
    ParallelFor(0, nPend, 16, [&](int32_t b, int32_t e) {
        for (int32_t i = b; i < e; ++i) captureOne(i);
    });
}

void PaintEngine::RestoreSnapTiles(ImageBuffer& target) noexcept {
    if (!snapshot_.IsValid() || !target.IsValid() ||
        target.width != snapshot_.width || target.height != snapshot_.height) return;
    const int32_t W = static_cast<int32_t>(snapshot_.width);
    const int32_t H = static_cast<int32_t>(snapshot_.height);
    for (uint32_t ty = 0; ty < tilesY_; ++ty) {
        for (uint32_t tx = 0; tx < tilesX_; ++tx) {
            uint8_t fl = tileCaptured_[static_cast<size_t>(ty) * tilesX_ + tx];
            if (!fl) continue;
            const int32_t px = static_cast<int32_t>(tx) * kSnapTile;
            const int32_t pw = std::min(kSnapTile, W - px);
            const int32_t py = static_cast<int32_t>(ty) * kSnapTile;
            const int32_t ph = std::min(kSnapTile, H - py);
            for (int32_t y = py; y < py + ph; ++y) {
                uint8_t* dst = target.Row(static_cast<uint32_t>(y)) + static_cast<size_t>(px) * 4;
                if (fl == 1) {
                    std::memset(dst, 0, static_cast<size_t>(pw) * 4);
                } else {
                    std::memcpy(dst, snapshot_.Row(static_cast<uint32_t>(y)) + static_cast<size_t>(px) * 4,
                                static_cast<size_t>(pw) * 4);
                }
            }
        }
    }
}

void PaintEngine::EndLazySnapshot() noexcept {
    snapshot_.Reset();
    snapTarget_ = nullptr;
    tileCaptured_.clear();
    tileCaptured_.shrink_to_fit();
    tileFullMask_.clear();
    tileFullMask_.shrink_to_fit();
    strokeUndoTiles_.clear();
    strokeUndoTiles_.shrink_to_fit();
    tilesX_ = tilesY_ = 0;
    sampleAll_ = false;
    maskBuf_.Reset();
    mask_ = nullptr;
}

// Flattened (base + pre-stroke paint layer) pixel, identical math to FlattenPaintLayer.
// Caller must EnsureSnap() the source area first.
void PaintEngine::SampleAllSource(const ImageBuffer& baseImg, int32_t sx, int32_t sy, uint8_t out[4]) noexcept {
    const uint8_t* b = baseImg.Row(static_cast<uint32_t>(sy)) + static_cast<size_t>(sx) * 4;
    const uint8_t* l = snapshot_.Row(static_cast<uint32_t>(sy)) + static_cast<size_t>(sx) * 4;
    uint32_t a = l[3];
    if (a == 0) { std::memcpy(out, b, 4); return; }
    if (a == 255) { out[0] = l[0]; out[1] = l[1]; out[2] = l[2]; out[3] = 255; return; }
    uint32_t inv = 255 - a;
    out[0] = static_cast<uint8_t>((l[0] * a + b[0] * inv + 127) / 255);
    out[1] = static_cast<uint8_t>((l[1] * a + b[1] * inv + 127) / 255);
    out[2] = static_cast<uint8_t>((l[2] * a + b[2] * inv + 127) / 255);
    out[3] = static_cast<uint8_t>(std::max<uint32_t>(b[3], a));
}

void PaintEngine::ExpandDirty(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    if (!hasDirty_) {
        dirtyMinX_ = x0; dirtyMinY_ = y0;
        dirtyMaxX_ = x1; dirtyMaxY_ = y1;
        hasDirty_ = true;
    } else {
        dirtyMinX_ = std::min(dirtyMinX_, x0);
        dirtyMinY_ = std::min(dirtyMinY_, y0);
        dirtyMaxX_ = std::max(dirtyMaxX_, x1);
        dirtyMaxY_ = std::max(dirtyMaxY_, y1);
    }
}

bool PaintEngine::BeginStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                              PaintState& state, int32_t imgX, int32_t imgY) {
    if (!baseImg.IsValid() || !state.IsBrushLike()) return false;

    if (state.activeTool == PaintTool::Clone) {
        if (!state.hasCloneSource) return false;
        if (!state.cloneAligned || !state.cloneOffsetLocked) {
            state.cloneOffsetX = state.cloneSrcX - imgX;
            state.cloneOffsetY = state.cloneSrcY - imgY;
            state.cloneOffsetLocked = true;
        }
    } else if (state.activeTool == PaintTool::Heal && state.hasCloneSource) {
        state.cloneOffsetX = state.cloneSrcX - imgX;
        state.cloneOffsetY = state.cloneSrcY - imgY;
        state.cloneOffsetLocked = true;
    }

    // Brush, Clone, Heal & Eraser all operate on the single non-destructive paintLayer_
    // so Eraser can always erase every paint stroke, heal, clone, text, or paste back to
    // the original base image — even after Ctrl+Z history is exhausted!
    strokeTargetsPaintLayer_ = (state.activeTool == PaintTool::Brush ||
                                state.activeTool == PaintTool::Eraser ||
                                state.activeTool == PaintTool::Clone ||
                                state.activeTool == PaintTool::Heal);
    if (strokeTargetsPaintLayer_) {
        if (state.activeTool == PaintTool::Eraser && !paintLayer.IsValid()) {
            return false; // Nothing painted to erase!
        }
        EnsurePaintLayerAllocated(baseImg, paintLayer);
        BeginLazySnapshot(paintLayer);
        sampleAll_ = (state.activeTool == PaintTool::Clone && state.cloneSampleAll);
    } else {
        BeginLazySnapshot(baseImg);
        sampleAll_ = false;
    }
    if (!snapshot_.IsValid()) { EndLazySnapshot(); return false; }

    size_t pxCount = static_cast<size_t>(baseImg.width) * baseImg.height;
    if (!maskBuf_.Allocate(pxCount)) { EndLazySnapshot(); return false; } // zeroed pages
    mask_ = maskBuf_.Data();
    hasDirty_ = false;
    residualDist_ = 0.0f;
    active_ = true;

    if (state.ActiveSize() <= 1 && (state.activeTool == PaintTool::Brush || state.activeTool == PaintTool::Eraser || state.activeTool == PaintTool::Clone)) {
        Plot1px(baseImg, paintLayer, state, imgX, imgY);
    } else {
        ApplyDabPoint(baseImg, paintLayer, state, static_cast<float>(imgX) + 0.5f, static_cast<float>(imgY) + 0.5f);
    }
    state.hasLastStrokePt = true;
    state.lastStrokeX = imgX;
    state.lastStrokeY = imgY;
    return true;
}

void PaintEngine::Plot1px(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                          const PaintState& state, int32_t x, int32_t y) {
    const int32_t W = static_cast<int32_t>(baseImg.width);
    const int32_t H = static_cast<int32_t>(baseImg.height);

    auto plotOne = [&](int32_t px, int32_t py) {
        if (px < 0 || py < 0 || px >= W || py >= H) return;
        size_t idx = static_cast<size_t>(py) * W + px;
        if (mask_[idx] == 255) return;
        mask_[idx] = 255;
        ExpandDirty(px, py, px + 1, py + 1);
        EnsureSnap(px, py, px, py);

        float alpha = (std::clamp(state.opacity, 1, 100) / 100.0f) * (std::clamp(state.flow, 1, 100) / 100.0f);
        if (state.activeTool == PaintTool::Brush) {
            uint8_t pR = static_cast<uint8_t>((state.primaryColor >> 16) & 0xFF);
            uint8_t pG = static_cast<uint8_t>((state.primaryColor >> 8) & 0xFF);
            uint8_t pB = static_cast<uint8_t>(state.primaryColor & 0xFF);
            uint8_t* d = paintLayer.Row(static_cast<uint32_t>(py)) + px * 4;
            const uint8_t* o = snapshot_.Row(static_cast<uint32_t>(py)) + px * 4;
            float oa = o[3] / 255.0f;
            float outA = alpha + oa * (1.0f - alpha);
            if (outA > 0.001f) {
                d[0] = ClampU8((pB * alpha + o[0] * oa * (1.0f - alpha)) / outA);
                d[1] = ClampU8((pG * alpha + o[1] * oa * (1.0f - alpha)) / outA);
                d[2] = ClampU8((pR * alpha + o[2] * oa * (1.0f - alpha)) / outA);
                d[3] = ClampU8(outA * 255.0f);
            }
        } else if (state.activeTool == PaintTool::Eraser) {
            uint8_t* d = paintLayer.Row(static_cast<uint32_t>(py)) + px * 4;
            const uint8_t* o = snapshot_.Row(static_cast<uint32_t>(py)) + px * 4;
            d[0] = o[0]; d[1] = o[1]; d[2] = o[2];
            d[3] = ClampU8(o[3] * (1.0f - alpha));
        } else if (state.activeTool == PaintTool::Clone) {
            int32_t sx = px + state.cloneOffsetX;
            int32_t sy = py + state.cloneOffsetY;
            if (sx < 0 || sy < 0 || sx >= W || sy >= H) return;
            uint8_t sampled[4];
            const uint8_t* s = baseImg.Row(static_cast<uint32_t>(sy)) + sx * 4;
            if (sampleAll_) {
                EnsureSnap(sx, sy, sx, sy);
                SampleAllSource(baseImg, sx, sy, sampled);
                s = sampled;
            }
            const uint8_t* o = snapshot_.Row(static_cast<uint32_t>(py)) + px * 4;
            uint8_t* d = paintLayer.Row(static_cast<uint32_t>(py)) + px * 4;
            float oa = o[3] / 255.0f;
            float outA = alpha + oa * (1.0f - alpha);
            if (outA > 0.001f) {
                d[0] = ClampU8((s[0] * alpha + o[0] * oa * (1.0f - alpha)) / outA);
                d[1] = ClampU8((s[1] * alpha + o[1] * oa * (1.0f - alpha)) / outA);
                d[2] = ClampU8((s[2] * alpha + o[2] * oa * (1.0f - alpha)) / outA);
                d[3] = ClampU8(outA * 255.0f);
            }
        }
    };

    plotOne(x, y);
    if (state.activeTool == PaintTool::Brush && state.mirror != MirrorMode::None) {
        if (state.mirror == MirrorMode::Horizontal || state.mirror == MirrorMode::Both)
            plotOne(W - 1 - x, y);
        if (state.mirror == MirrorMode::Vertical || state.mirror == MirrorMode::Both)
            plotOne(x, H - 1 - y);
        if (state.mirror == MirrorMode::Both)
            plotOne(W - 1 - x, H - 1 - y);
    }
}

void PaintEngine::Apply1pxBresenham(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                                    const PaintState& state, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    int32_t dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int32_t dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int32_t err = dx + dy;
    for (;;) {
        Plot1px(baseImg, paintLayer, state, x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int32_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void PaintEngine::ContinueStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                                 const PaintState& state,
                                 int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    if (!active_ || !baseImg.IsValid() || !snapshot_.IsValid()) return;

    // 1px continuous pixel-perfect Bresenham path -> ZERO gaps / ZERO "оборвышей"!
    if (state.ActiveSize() <= 1 &&
        (state.activeTool == PaintTool::Brush || state.activeTool == PaintTool::Eraser || state.activeTool == PaintTool::Clone)) {
        Apply1pxBresenham(baseImg, paintLayer, state, x0, y0, x1, y1);
        return;
    }

    float fx0 = x0 + 0.5f, fy0 = y0 + 0.5f;
    float fx1 = x1 + 0.5f, fy1 = y1 + 0.5f;
    float dx = fx1 - fx0, dy = fy1 - fy0;
    float segLen = std::hypot(dx, dy);
    if (segLen < 0.001f) return;

    float diam = static_cast<float>(std::max(1, state.ActiveSize()));
    float spacingFrac = (state.activeTool == PaintTool::Heal)
        ? 0.25f
        : (std::clamp(state.spacing, 1, 200) / 100.0f);
    float step = std::max(0.75f, diam * spacingFrac);

    float dist = step - residualDist_;
    while (dist <= segLen) {
        float t = dist / segLen;
        ApplyDabPoint(baseImg, paintLayer, state, fx0 + dx * t, fy0 + dy * t);
        dist += step;
    }
    residualDist_ = segLen - (dist - step);
}

void PaintEngine::ApplyDabPoint(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                                const PaintState& state, float cx, float cy) {
    float sx = cx, sy = cy;
    if (state.activeTool == PaintTool::Brush && state.scatter) {
        float spread = std::max(2.0f, state.brushSize * 0.65f);
        float rx = ((FastRand(rngState_) & 0xFFFF) / 32767.5f - 1.0f) * spread;
        float ry = ((FastRand(rngState_) & 0xFFFF) / 32767.5f - 1.0f) * spread;
        sx += rx; sy += ry;
    }

    ApplyDabSingle(baseImg, paintLayer, state, sx, sy);

    if (state.activeTool == PaintTool::Brush && state.mirror != MirrorMode::None) {
        float W = static_cast<float>(baseImg.width);
        float H = static_cast<float>(baseImg.height);
        if (state.mirror == MirrorMode::Horizontal || state.mirror == MirrorMode::Both)
            ApplyDabSingle(baseImg, paintLayer, state, W - sx, sy);
        if (state.mirror == MirrorMode::Vertical || state.mirror == MirrorMode::Both)
            ApplyDabSingle(baseImg, paintLayer, state, sx, H - sy);
        if (state.mirror == MirrorMode::Both)
            ApplyDabSingle(baseImg, paintLayer, state, W - sx, H - sy);
    }
}

void PaintEngine::EnsureTipCache(const PaintState& state) noexcept {
    TipKey key{
        state.brushSize,
        state.softness,
        state.brushShape,
        state.angleDeg,
        state.roundness,
        state.hardTip
    };
    if (key == tipKey_ && !tipAlpha_.empty()) return;
    tipKey_ = key;

    const float radius = std::max(0.5f, state.brushSize * 0.5f);
    const float soft01 = std::clamp(state.softness, 0, 100) / 100.0f;
    const float round01 = std::clamp(state.roundness, 15, 100) / 100.0f;
    const float ext = (state.brushShape == BrushShape::Square) ? (radius * 1.42f)
                    : (state.brushShape == BrushShape::Hexagon || state.brushShape == BrushShape::Cross) ? (radius * 1.10f)
                    : radius;
    tipHalfExt_ = std::max(1, static_cast<int>(std::ceil(ext)) + 1);
    const int fullDim = tipHalfExt_ * 2 + 1;
    // Cap stamp resolution at 512x512 (256 KB, stays hot in L2 cache even for 5000px brushes!)
    constexpr int kMaxTipDim = 512;
    tipScaled_ = (fullDim > kMaxTipDim);
    tipDim_ = tipScaled_ ? kMaxTipDim : fullDim;
    tipAlpha_.resize(static_cast<size_t>(tipDim_) * static_cast<size_t>(tipDim_));
    tipSolidL_.assign(static_cast<size_t>(tipDim_), 1);
    tipSolidR_.assign(static_cast<size_t>(tipDim_), 0);
    tipNonZeroL_.assign(static_cast<size_t>(tipDim_), 1);
    tipNonZeroR_.assign(static_cast<size_t>(tipDim_), 0);

    const DabMask dm(radius, soft01, state.brushShape, static_cast<float>(state.angleDeg), round01, state.hardTip);
    const float halfCenter = (tipDim_ - 1) * 0.5f;
    const float pxScale = tipScaled_ ? (static_cast<float>(tipHalfExt_) / std::max(1.0f, halfCenter)) : 1.0f;

    ParallelFor(0, tipDim_, 96, [&](int32_t yBegin, int32_t yEnd) {
        for (int y = yBegin; y < yEnd; ++y) {
            const float dy = (y - halfCenter) * pxScale;
            uint8_t* row = tipAlpha_.data() + static_cast<size_t>(y) * tipDim_;
            int bestL = 1, bestR = 0, curL = -1;
            int nzL = tipDim_, nzR = -1;
            for (int x = 0; x < tipDim_; ++x) {
                const float dx = (x - halfCenter) * pxScale;
                float w = dm.Eval(dx, dy);
                uint8_t a8 = (w <= 0.002f) ? 0 : ClampU8(w * 255.0f);
                row[x] = a8;
                if (a8 > 0) {
                    if (nzL == tipDim_) nzL = x;
                    nzR = x;
                }
                if (a8 == 255) {
                    if (curL < 0) curL = x;
                } else if (curL >= 0) {
                    if ((x - 1) - curL > bestR - bestL) { bestL = curL; bestR = x - 1; }
                    curL = -1;
                }
            }
            if (curL >= 0 && (tipDim_ - 1) - curL > bestR - bestL) {
                bestL = curL; bestR = tipDim_ - 1;
            }
            tipSolidL_[static_cast<size_t>(y)] = static_cast<int16_t>(bestL);
            tipSolidR_[static_cast<size_t>(y)] = static_cast<int16_t>(bestR);
            tipNonZeroL_[static_cast<size_t>(y)] = static_cast<int16_t>(nzL <= nzR ? nzL : 1);
            tipNonZeroR_[static_cast<size_t>(y)] = static_cast<int16_t>(nzL <= nzR ? nzR : 0);
        }
    });
}

void PaintEngine::ApplyDabSingle(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                                 const PaintState& state, float cx, float cy) {
    if (state.activeTool == PaintTool::Heal) {
        if (state.hasCloneSource && state.cloneOffsetLocked) {
            ApplySourceHealDab(baseImg, paintLayer, state, cx, cy);
        } else {
            ApplySpotHealDab(baseImg, paintLayer, state, cx, cy);
        }
        return;
    }

    const float radius = std::max(0.5f, state.brushSize * 0.5f);
    const float soft01 = std::clamp(state.softness, 0, 100) / 100.0f;
    const float round01 = std::clamp(state.roundness, 15, 100) / 100.0f;
    const uint32_t opac255 = static_cast<uint32_t>((std::clamp(state.opacity, 1, 100) * 255 + 50) / 100);
    const uint32_t flow255 = static_cast<uint32_t>((std::clamp(state.flow, 1, 100) * 255 + 50) / 100);
    const bool fullFlow = (flow255 >= 253);

    const bool useCachedTip = (radius >= 3.5f);
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int icx = static_cast<int>(std::floor(cx));
    int icy = static_cast<int>(std::floor(cy));
    if (useCachedTip) {
        EnsureTipCache(state);
        x0 = std::max(0, icx - tipHalfExt_);
        y0 = std::max(0, icy - tipHalfExt_);
        x1 = std::min(static_cast<int>(baseImg.width) - 1, icx + tipHalfExt_);
        y1 = std::min(static_cast<int>(baseImg.height) - 1, icy + tipHalfExt_);
    } else {
        float ext = (state.brushShape == BrushShape::Square) ? (radius * 1.42f)
                  : (state.brushShape == BrushShape::Hexagon || state.brushShape == BrushShape::Cross) ? (radius * 1.10f)
                  : radius;
        x0 = std::max(0, static_cast<int>(std::floor(cx - ext)) - 1);
        y0 = std::max(0, static_cast<int>(std::floor(cy - ext)) - 1);
        x1 = std::min(static_cast<int>(baseImg.width) - 1, static_cast<int>(std::ceil(cx + ext)) + 1);
        y1 = std::min(static_cast<int>(baseImg.height) - 1, static_cast<int>(std::ceil(cy + ext)) + 1);
    }
    if (x0 > x1 || y0 > y1) return;

    ExpandDirty(x0, y0, x1 + 1, y1 + 1);
    EnsureSnap(x0, y0, x1, y1);
    const bool isClone = (state.activeTool == PaintTool::Clone);
    if (isClone && sampleAll_) {
        EnsureSnap(x0 + state.cloneOffsetX, y0 + state.cloneOffsetY,
                   x1 + state.cloneOffsetX, y1 + state.cloneOffsetY);
    }

    const DabMask dm(radius, soft01, state.brushShape, static_cast<float>(state.angleDeg), round01, state.hardTip);

    const uint32_t pR = (state.primaryColor >> 16) & 0xFFu;
    const uint32_t pG = (state.primaryColor >> 8) & 0xFFu;
    const uint32_t pB = state.primaryColor & 0xFFu;
    const uint32_t brushRgb24 = (pR << 16) | (pG << 8) | pB;
    const uint32_t brushOpaque32 = 0xFF000000u | brushRgb24;

    const uint32_t W = baseImg.width;
    const uint32_t H = baseImg.height;
    const PaintTool tool = state.activeTool;

    const int32_t mapStepFp = tipScaled_
        ? static_cast<int32_t>(((static_cast<int64_t>(tipDim_ - 1) << 16) / std::max(1, tipHalfExt_ * 2)))
        : (1 << 16);
    const int32_t tipOrgX = icx - tipHalfExt_;
    const int32_t tipOrgY = icy - tipHalfExt_;

    const int64_t dabArea = static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(y1 - y0 + 1);
    const int32_t minRows = (dabArea >= 32768) ? 32 : ((y1 - y0 + 1) + 1);

    ParallelFor(y0, y1 + 1, minRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int y = yBegin; y < yEnd; ++y) {
            const float dy = (y + 0.5f) - cy;
            const uint8_t* tipRow = nullptr;
            int rx0 = x0, rx1 = x1;
            if (useCachedTip) {
                int tyIdx = y - tipOrgY;
                int ty = tipScaled_ ? std::clamp((tyIdx * mapStepFp) >> 16, 0, tipDim_ - 1)
                                    : std::clamp(tyIdx, 0, tipDim_ - 1);
                const int nzL = tipNonZeroL_[static_cast<size_t>(ty)];
                const int nzR = tipNonZeroR_[static_cast<size_t>(ty)];
                if (nzL > nzR) continue; // Entire brush tip row is empty
                tipRow = tipAlpha_.data() + static_cast<size_t>(ty) * tipDim_;
                if (tipScaled_) {
                    int dxMin = (nzL <= 0) ? 0 : static_cast<int>((static_cast<int64_t>(nzL) << 16) / mapStepFp);
                    int dxMax = (nzR >= tipDim_ - 1) ? (tipHalfExt_ * 2)
                                                     : static_cast<int>(((static_cast<int64_t>(nzR + 1) << 16) / mapStepFp) + 1);
                    rx0 = std::max(x0, tipOrgX + dxMin);
                    rx1 = std::min(x1, tipOrgX + dxMax);
                } else {
                    rx0 = std::max(x0, tipOrgX + nzL);
                    rx1 = std::min(x1, tipOrgX + nzR);
                }
                if (rx0 > rx1) continue;
            }

            uint8_t* dstRow = strokeTargetsPaintLayer_
                ? paintLayer.Row(static_cast<uint32_t>(y))
                : baseImg.Row(static_cast<uint32_t>(y));
            uint32_t* dstRow32 = reinterpret_cast<uint32_t*>(dstRow);
            const uint8_t* snapRow = snapshot_.Row(static_cast<uint32_t>(y));
            uint8_t* mRow = mask_ + static_cast<size_t>(y) * W;

            const size_t tileRowOff = static_cast<size_t>(y >> 6) * tilesX_;
            int32_t txFp = (rx0 - tipOrgX) * mapStepFp;
            for (int x = rx0; x <= rx1; ++x) {
                const size_t tIdx = tileRowOff + static_cast<size_t>(x >> 6);
                // Fast 64x64 tile skip:
                // - tileFullMask_[tIdx]: every pixel in this tile already reached mask==255 in this stroke
                // - Eraser on all-zero pre-stroke tile: nothing to erase
                if (tileFullMask_[tIdx] || (tool == PaintTool::Eraser && tileCaptured_[tIdx] == 1)) {
                    int nextTileEnd = std::min(rx1, (x | 63));
                    txFp += mapStepFp * (nextTileEnd - x + 1);
                    x = nextTileEnd;
                    continue;
                }

                // Check L2-hot tip stamp FIRST before touching cold full-res maskBuf_ RAM!
                uint8_t w8 = 0;
                if (useCachedTip) {
                    int tx = tipScaled_ ? (txFp >> 16) : (x - tipOrgX);
                    if (tx < 0) tx = 0;
                    else if (tx >= tipDim_) tx = tipDim_ - 1;
                    w8 = tipRow[tx];
                    txFp += mapStepFp;
                } else {
                    float w = dm.Eval((x + 0.5f) - cx, dy);
                    w8 = (w <= 0.002f) ? 0 : ClampU8(w * 255.0f);
                }
                if (w8 == 0) continue;

                uint8_t prevM = mRow[x];
                if (prevM == 255) continue;

                uint8_t newM = 0;
                if (fullFlow) {
                    if (w8 <= prevM) continue;
                    newM = w8;
                } else {
                    uint32_t contrib = (static_cast<uint32_t>(w8) * flow255 + 127) / 255;
                    uint32_t added = (contrib * (255u - prevM) + 127) / 255;
                    uint32_t next = std::min<uint32_t>(255u, prevM + added);
                    if (next <= prevM) continue;
                    newM = static_cast<uint8_t>(next);
                }
                mRow[x] = newM;

                uint32_t alpha255 = (opac255 == 255) ? newM : ((static_cast<uint32_t>(newM) * opac255 + 127) / 255);
                if (alpha255 == 0) continue;

                if (tool == PaintTool::Brush) {
                    if (alpha255 == 255) {
                        dstRow32[x] = brushOpaque32;
                    } else if (tileCaptured_[tileRowOff + static_cast<size_t>(x >> 6)] == 1) {
                        // Tile was empty before stroke -> avoid faulting demand-zero snapshot_ pages!
                        dstRow32[x] = (alpha255 << 24) | brushRgb24;
                    } else {
                        const uint8_t* o = snapRow + static_cast<size_t>(x) * 4;
                        uint32_t oa = o[3];
                        if (oa == 0) {
                            dstRow32[x] = (alpha255 << 24) | brushRgb24;
                        } else {
                            uint32_t invA = 255u - alpha255;
                            uint32_t oaTerm = (oa * invA + 127u) / 255u;
                            uint32_t outA = alpha255 + oaTerm;
                            if (outA > 0) {
                                uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                                d[0] = static_cast<uint8_t>((pB * alpha255 + o[0] * oaTerm + (outA >> 1)) / outA);
                                d[1] = static_cast<uint8_t>((pG * alpha255 + o[1] * oaTerm + (outA >> 1)) / outA);
                                d[2] = static_cast<uint8_t>((pR * alpha255 + o[2] * oaTerm + (outA >> 1)) / outA);
                                d[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, outA));
                            }
                        }
                    }
                } else if (tool == PaintTool::Eraser) {
                    const uint8_t* o = snapRow + static_cast<size_t>(x) * 4;
                    if (o[3] == 0) continue;
                    uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                    d[0] = o[0]; d[1] = o[1]; d[2] = o[2];
                    d[3] = static_cast<uint8_t>((o[3] * (255u - alpha255) + 127u) / 255u);
                } else if (tool == PaintTool::Clone) {
                    int sx = x + state.cloneOffsetX;
                    int sy = y + state.cloneOffsetY;
                    if (sx < 0 || sy < 0 || sx >= static_cast<int>(W) || sy >= static_cast<int>(H)) continue;
                    uint8_t sampled[4];
                    const uint8_t* src = baseImg.Row(static_cast<uint32_t>(sy)) + static_cast<size_t>(sx) * 4;
                    if (sampleAll_) {
                        SampleAllSource(baseImg, sx, sy, sampled);
                        src = sampled;
                    }
                    if (alpha255 == 255) {
                        uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                        d[0] = src[0]; d[1] = src[1]; d[2] = src[2]; d[3] = 255;
                    } else {
                        const uint8_t* o = snapRow + static_cast<size_t>(x) * 4;
                        uint32_t oa = o[3];
                        if (oa == 0) {
                            uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                            d[0] = src[0]; d[1] = src[1]; d[2] = src[2]; d[3] = static_cast<uint8_t>(alpha255);
                        } else {
                            uint32_t invA = 255u - alpha255;
                            uint32_t oaTerm = (oa * invA + 127u) / 255u;
                            uint32_t outA = alpha255 + oaTerm;
                            if (outA > 0) {
                                uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                                d[0] = static_cast<uint8_t>((src[0] * alpha255 + o[0] * oaTerm + (outA >> 1)) / outA);
                                d[1] = static_cast<uint8_t>((src[1] * alpha255 + o[1] * oaTerm + (outA >> 1)) / outA);
                                d[2] = static_cast<uint8_t>((src[2] * alpha255 + o[2] * oaTerm + (outA >> 1)) / outA);
                                d[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, outA));
                            }
                        }
                    }
                }
            }
        }
    });

    // Mark 64x64 tiles completely covered by this dab's solid core (w8 == 255) so
    // subsequent overlapping dabs in the same stroke skip them without touching mask/pixel RAM!
    if (fullFlow && useCachedTip && !tipSolidL_.empty() && !tileFullMask_.empty()) {
        const int txTile0 = x0 >> 6;
        const int txTile1 = x1 >> 6;
        const int tyTile0 = y0 >> 6;
        const int tyTile1 = y1 >> 6;
        auto mapTipCoord = [&](int imgCoord, int tipOrg) noexcept -> int {
            int idx = imgCoord - tipOrg;
            return tipScaled_ ? std::clamp((idx * mapStepFp) >> 16, 0, tipDim_ - 1)
                              : std::clamp(idx, 0, tipDim_ - 1);
        };
        for (int tyTile = tyTile0; tyTile <= tyTile1; ++tyTile) {
            const int py0 = tyTile << 6;
            const int py1 = std::min(static_cast<int>(H) - 1, py0 + 63);
            if (py0 < y0 || py1 > y1) continue;
            const int rMin = mapTipCoord(py0, tipOrgY);
            const int rMax = mapTipCoord(py1, tipOrgY);
            int rowSolidL = 0;
            int rowSolidR = tipDim_ - 1;
            for (int r = rMin; r <= rMax; ++r) {
                rowSolidL = std::max(rowSolidL, static_cast<int>(tipSolidL_[static_cast<size_t>(r)]));
                rowSolidR = std::min(rowSolidR, static_cast<int>(tipSolidR_[static_cast<size_t>(r)]));
                if (rowSolidL > rowSolidR) break;
            }
            if (rowSolidL > rowSolidR) continue;

            const size_t rowOff = static_cast<size_t>(tyTile) * tilesX_;
            for (int txTile = txTile0; txTile <= txTile1; ++txTile) {
                if (tileFullMask_[rowOff + static_cast<size_t>(txTile)]) continue;
                const int px0 = txTile << 6;
                const int px1 = std::min(static_cast<int>(W) - 1, px0 + 63);
                if (px0 < x0 || px1 > x1) continue;
                const int cMin = mapTipCoord(px0, tipOrgX);
                const int cMax = mapTipCoord(px1, tipOrgX);
                if (cMin >= rowSolidL && cMax <= rowSolidR) {
                    tileFullMask_[rowOff + static_cast<size_t>(txTile)] = 1;
                }
            }
        }
    }
}

void PaintEngine::ApplySourceHealDab(const ImageBuffer& baseImg, ImageBuffer& paintLayer,
                                     const PaintState& state, float cx, float cy) {
    float radius = std::max(1.5f, state.healSize * 0.5f);
    float soft01 = (state.healMethod == HealMethod::Soft) ? 0.75f : 0.45f;

    const int W = static_cast<int>(baseImg.width), H = static_cast<int>(baseImg.height);
    int x0 = std::max(0, static_cast<int>(std::floor(cx - radius)) - 1);
    int y0 = std::max(0, static_cast<int>(std::floor(cy - radius)) - 1);
    int x1 = std::min(W - 1, static_cast<int>(std::ceil(cx + radius)) + 1);
    int y1 = std::min(H - 1, static_cast<int>(std::ceil(cy + radius)) + 1);
    if (x0 > x1 || y0 > y1) return;
    ExpandDirty(x0, y0, x1 + 1, y1 + 1);

    int icx = static_cast<int>(cx), icy = static_cast<int>(cy);
    int isx = icx + state.cloneOffsetX, isy = icy + state.cloneOffsetY;
    int meanRad = std::clamp(static_cast<int>(radius), 4, 48);
    EnsureSnap(x0, y0, x1, y1);
    EnsureSnap(x0 + state.cloneOffsetX, y0 + state.cloneOffsetY, x1 + state.cloneOffsetX, y1 + state.cloneOffsetY);
    EnsureSnap(icx - meanRad, icy - meanRad, icx + meanRad, icy + meanRad);
    EnsureSnap(isx - meanRad, isy - meanRad, isx + meanRad, isy + meanRad);
    const DabMask dm(radius, soft01, BrushShape::Round, 0.0f, 1.0f, false);

    auto sampleMeanComp = [&](int mcx, int mcy, float& mr, float& mg, float& mb) {
        double sr = 0.0, sg = 0.0, sb = 0.0;
        int cnt = 0;
        int mx0 = std::max(0, mcx - meanRad), mx1 = std::min(W - 1, mcx + meanRad);
        int my0 = std::max(0, mcy - meanRad), my1 = std::min(H - 1, mcy + meanRad);
        int step = std::max(1, meanRad / 6);
        for (int my = my0; my <= my1; my += step) {
            for (int mx = mx0; mx <= mx1; mx += step) {
                uint8_t px[4];
                SampleAllSource(baseImg, mx, my, px);
                sb += px[0]; sg += px[1]; sr += px[2];
                ++cnt;
            }
        }
        if (cnt > 0) {
            mr = static_cast<float>(sr / cnt);
            mg = static_cast<float>(sg / cnt);
            mb = static_cast<float>(sb / cnt);
        } else {
            mr = mg = mb = 128.0f;
        }
    };

    float dstMR, dstMG, dstMB, srcMR, srcMG, srcMB;
    sampleMeanComp(icx, icy, dstMR, dstMG, dstMB);
    sampleMeanComp(isx, isy, srcMR, srcMG, srcMB);

    float diffR = dstMR - srcMR, diffG = dstMG - srcMG, diffB = dstMB - srcMB;

    const int64_t healArea = static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(y1 - y0 + 1);
    const int32_t healMinRows = (healArea >= 16384) ? 16 : ((y1 - y0 + 1) + 1);

    ParallelFor(y0, y1 + 1, healMinRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int y = yBegin; y < yEnd; ++y) {
            float dy = (y + 0.5f) - cy;
            uint8_t* dstRow = paintLayer.Row(static_cast<uint32_t>(y));
            const uint8_t* snapRow = snapshot_.Row(static_cast<uint32_t>(y));
            uint8_t* mRow = mask_ + static_cast<size_t>(y) * baseImg.width;

            for (int x = x0; x <= x1; ++x) {
                float dx = (x + 0.5f) - cx;
                float w = dm.Eval(dx, dy);
                if (w <= 0.002f) continue;

                int sx = x + state.cloneOffsetX;
                int sy = y + state.cloneOffsetY;
                if (sx < 0 || sy < 0 || sx >= W || sy >= H) continue;

                uint8_t newM = ClampU8(w * 255.0f);
                if (newM <= mRow[x]) continue;
                mRow[x] = newM;

                uint8_t s[4];
                SampleAllSource(baseImg, sx, sy, s);
                uint8_t hr = ClampU8(s[2] + diffR);
                uint8_t hg = ClampU8(s[1] + diffG);
                uint8_t hb = ClampU8(s[0] + diffB);

                const uint8_t* o = snapRow + static_cast<size_t>(x) * 4;
                uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                uint32_t a = newM;
                uint32_t oa = o[3];
                if (a == 255 || oa == 0) {
                    d[0] = hb; d[1] = hg; d[2] = hr; d[3] = static_cast<uint8_t>(a);
                } else {
                    uint32_t oaTerm = (oa * (255u - a) + 127u) / 255u;
                    uint32_t outA = a + oaTerm;
                    d[0] = static_cast<uint8_t>((hb * a + o[0] * oaTerm + (outA >> 1)) / outA);
                    d[1] = static_cast<uint8_t>((hg * a + o[1] * oaTerm + (outA >> 1)) / outA);
                    d[2] = static_cast<uint8_t>((hr * a + o[2] * oaTerm + (outA >> 1)) / outA);
                    d[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, outA));
                }
            }
        }
    });
}

void PaintEngine::ApplySpotHealDab(const ImageBuffer& baseImg, ImageBuffer& paintLayer,
                                   const PaintState& state, float cx, float cy) {
    float radius = std::max(2.0f, state.healSize * 0.5f);
    const int W = static_cast<int>(baseImg.width), H = static_cast<int>(baseImg.height);
    int x0 = std::max(0, static_cast<int>(std::floor(cx - radius)) - 1);
    int y0 = std::max(0, static_cast<int>(std::floor(cy - radius)) - 1);
    int x1 = std::min(W - 1, static_cast<int>(std::ceil(cx + radius)) + 1);
    int y1 = std::min(H - 1, static_cast<int>(std::ceil(cy + radius)) + 1);
    if (x0 > x1 || y0 > y1) return;
    ExpandDirty(x0, y0, x1 + 1, y1 + 1);

    struct RingSample { float x, y, r, g, b; };
    RingSample ring[32];
    int ringCnt = 0;
    const float ringR = radius + (state.healMethod == HealMethod::Object ? 4.5f : 2.5f);
    int rx0 = std::clamp(static_cast<int>(std::floor(cx - ringR)) - 1, 0, W - 1);
    int ry0 = std::clamp(static_cast<int>(std::floor(cy - ringR)) - 1, 0, H - 1);
    int rx1 = std::clamp(static_cast<int>(std::ceil(cx + ringR)) + 1, 0, W - 1);
    int ry1 = std::clamp(static_cast<int>(std::ceil(cy + ringR)) + 1, 0, H - 1);
    EnsureSnap(rx0, ry0, rx1, ry1);

    for (int i = 0; i < 32; ++i) {
        float ang = i * (6.2831853f / 32.0f);
        int rx = std::clamp(static_cast<int>(std::round(cx + std::cos(ang) * ringR)), 0, W - 1);
        int ry = std::clamp(static_cast<int>(std::round(cy + std::sin(ang) * ringR)), 0, H - 1);
        uint8_t p[4];
        SampleAllSource(baseImg, rx, ry, p);
        ring[ringCnt++] = { static_cast<float>(rx), static_cast<float>(ry),
                            static_cast<float>(p[2]), static_cast<float>(p[1]), static_cast<float>(p[0]) };
    }
    if (ringCnt == 0) return;

    float soft01 = (state.healMethod == HealMethod::Soft) ? 0.85f : (state.healMethod == HealMethod::Object ? 0.35f : 0.55f);
    float power = (state.healMethod == HealMethod::Object) ? 1.5f : 1.0f;
    EnsureSnap(x0, y0, x1, y1);
    const DabMask dm(radius, soft01, BrushShape::Round, 0.0f, 1.0f, false);

    const int64_t spotArea = static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(y1 - y0 + 1);
    const int32_t spotMinRows = (spotArea >= 8192) ? 16 : ((y1 - y0 + 1) + 1);

    ParallelFor(y0, y1 + 1, spotMinRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int y = yBegin; y < yEnd; ++y) {
            float fy = y + 0.5f;
            float dy = fy - cy;
            uint8_t* dstRow = paintLayer.Row(static_cast<uint32_t>(y));
            const uint8_t* snapRow = snapshot_.Row(static_cast<uint32_t>(y));
            uint8_t* mRow = mask_ + static_cast<size_t>(y) * baseImg.width;

            for (int x = x0; x <= x1; ++x) {
                float fx = x + 0.5f;
                float dx = fx - cx;
                float w = dm.Eval(dx, dy);
                if (w <= 0.002f) continue;

                uint8_t newM = ClampU8(w * 255.0f);
                if (newM <= mRow[x]) continue;
                mRow[x] = newM;

                float sumW = 0.0f, accR = 0.0f, accG = 0.0f, accB = 0.0f;
                for (int i = 0; i < ringCnt; ++i) {
                    float ex = fx - ring[i].x, ey = fy - ring[i].y;
                    float d2 = ex * ex + ey * ey + 1.0f;
                    float wi = 1.0f / (power > 1.2f ? (d2 * std::sqrt(d2)) : d2);
                    sumW += wi;
                    accR += ring[i].r * wi;
                    accG += ring[i].g * wi;
                    accB += ring[i].b * wi;
                }
                uint8_t hr = ClampU8(accR / sumW);
                uint8_t hg = ClampU8(accG / sumW);
                uint8_t hb = ClampU8(accB / sumW);

                const uint8_t* o = snapRow + static_cast<size_t>(x) * 4;
                uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                uint32_t a = newM;
                uint32_t oa = o[3];
                if (a == 255 || oa == 0) {
                    d[0] = hb; d[1] = hg; d[2] = hr; d[3] = static_cast<uint8_t>(a);
                } else {
                    uint32_t oaTerm = (oa * (255u - a) + 127u) / 255u;
                    uint32_t outA = a + oaTerm;
                    d[0] = static_cast<uint8_t>((hb * a + o[0] * oaTerm + (outA >> 1)) / outA);
                    d[1] = static_cast<uint8_t>((hg * a + o[1] * oaTerm + (outA >> 1)) / outA);
                    d[2] = static_cast<uint8_t>((hr * a + o[2] * oaTerm + (outA >> 1)) / outA);
                    d[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, outA));
                }
            }
        }
    });
}

bool PaintEngine::EndStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                            UndoStack& baseUndoStack,
                            bool& outEditedPaintLayer, PaintLayerSnapshot& outLayerSnap) {
    outEditedPaintLayer = false;
    outLayerSnap.tiles.clear();
    if (!active_) return false;
    active_ = false;
    bool changed = false;

    if (hasDirty_ && snapshot_.IsValid()) {
        if (strokeTargetsPaintLayer_) {
            // Tiles were already captured incrementally during dragging -> O(1) move, 0ms release, tiny RAM!
            if (!strokeUndoTiles_.empty()) {
                outEditedPaintLayer = true;
                outLayerSnap.tiles = std::move(strokeUndoTiles_);
                changed = true;
            }
        } else if (baseImg.IsValid()) {
            PixelRect dirty{ dirtyMinX_, dirtyMinY_, dirtyMaxX_ - dirtyMinX_, dirtyMaxY_ - dirtyMinY_ };
            dirty = dirty.ClampedTo(static_cast<int32_t>(baseImg.width), static_cast<int32_t>(baseImg.height));
            if (!dirty.IsEmpty()) {
                EnsureSnap(dirty.x, dirty.y, dirty.x + dirty.w - 1, dirty.y + dirty.h - 1);
                baseUndoStack.PushRegion(snapshot_, dirty);
                changed = true;
            }
        }
    }

    EndLazySnapshot();
    hasDirty_ = false;
    return changed;
}

void PaintEngine::CancelStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer) {
    if (!active_) return;
    if (snapshot_.IsValid()) {
        RestoreSnapTiles(strokeTargetsPaintLayer_ ? paintLayer : baseImg);
    }
    active_ = false;
    EndLazySnapshot();
    hasDirty_ = false;
}

namespace {

// 1D squared Euclidean distance transform (Felzenszwalb & Huttenlocher)
void Edt1D(const float* f, float* d, int n, int* v, float* z) {
    int k = 0;
    v[0] = 0;
    z[0] = -1e30f;
    z[1] = 1e30f;
    auto inter = [&](int q, int p) {
        return ((f[q] + static_cast<float>(q) * q) - (f[p] + static_cast<float>(p) * p)) / (2.0f * (q - p));
    };
    for (int q = 1; q < n; ++q) {
        float sq = inter(q, v[k]);
        while (sq <= z[k]) {
            --k;
            sq = inter(q, v[k]);
        }
        ++k;
        v[k] = q;
        z[k] = sq;
        z[k + 1] = 1e30f;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < q) ++k;
        float dq = static_cast<float>(q - v[k]);
        d[q] = dq * dq + f[v[k]];
    }
}

// Euclidean distance (px) from every pixel to the nearest "inside" pixel (coverage >= 50%)
std::vector<float> DistanceToShape(const std::vector<uint8_t>& cov, int w, int h) {
    const float INF = 1e12f;
    std::vector<float> g(static_cast<size_t>(w) * h);
    for (size_t i = 0; i < g.size(); ++i) g[i] = cov[i] >= 128 ? 0.0f : INF;
    int n = std::max(w, h);
    std::vector<float> f(n), d(n), z(n + 1);
    std::vector<int> v(n);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) f[y] = g[static_cast<size_t>(y) * w + x];
        Edt1D(f.data(), d.data(), h, v.data(), z.data());
        for (int y = 0; y < h; ++y) g[static_cast<size_t>(y) * w + x] = d[y];
    }
    for (int y = 0; y < h; ++y) {
        float* row = g.data() + static_cast<size_t>(y) * w;
        Edt1D(row, d.data(), w, v.data(), z.data());
        for (int x = 0; x < w; ++x) row[x] = std::sqrt(d[x]);
    }
    return g;
}

// 3 x box blur ~= gaussian with sigma ~ radius
void BoxBlur3(std::vector<float>& a, int w, int h, int radius) {
    if (radius <= 0) return;
    std::vector<float> tmp(a.size());
    const int r = radius;
    const float inv = 1.0f / (2 * r + 1);
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y) { // horizontal a -> tmp
            const float* src = a.data() + static_cast<size_t>(y) * w;
            float* dst = tmp.data() + static_cast<size_t>(y) * w;
            float acc = 0.0f;
            for (int i = -r; i <= r; ++i) acc += src[std::clamp(i, 0, w - 1)];
            for (int x = 0; x < w; ++x) {
                dst[x] = acc * inv;
                acc += src[std::min(x + r + 1, w - 1)] - src[std::max(x - r, 0)];
            }
        }
        for (int x = 0; x < w; ++x) { // vertical tmp -> a
            float acc = 0.0f;
            for (int i = -r; i <= r; ++i) acc += tmp[static_cast<size_t>(std::clamp(i, 0, h - 1)) * w + x];
            for (int y = 0; y < h; ++y) {
                a[static_cast<size_t>(y) * w + x] = acc * inv;
                acc += tmp[static_cast<size_t>(std::min(y + r + 1, h - 1)) * w + x] -
                       tmp[static_cast<size_t>(std::max(y - r, 0)) * w + x];
            }
        }
    }
}

// Straight-alpha "over" of a solid colour with coverage a (0..1)
inline void OverSolid(uint8_t* d, uint32_t rgb, float a) noexcept {
    if (a <= 0.002f) return;
    if (a > 1.0f) a = 1.0f;
    const float sr = static_cast<float>((rgb >> 16) & 0xFF), sg = static_cast<float>((rgb >> 8) & 0xFF),
                sb = static_cast<float>(rgb & 0xFF);
    const float da = d[3] / 255.0f;
    const float outA = a + da * (1.0f - a);
    if (outA <= 0.0001f) return;
    const float k = da * (1.0f - a);
    d[0] = ClampU8((sb * a + d[0] * k) / outA);
    d[1] = ClampU8((sg * a + d[1] * k) / outA);
    d[2] = ClampU8((sr * a + d[2] * k) / outA);
    d[3] = ClampU8(outA * 255.0f);
}

} // namespace

bool PaintEngine::RenderTextImage(const std::wstring& rawText, const PaintState& state,
                                  ImageBuffer& outImg, int32_t& originX, int32_t& originY,
                                  size_t caretPos, TextCaretMetrics* outCaret,
                                  bool isPlaceholder, int32_t minBoxWidth) {
    outImg.Reset();
    originX = originY = 0;
    if (outCaret) *outCaret = {};
    if (rawText.empty()) return false;

    std::wstring text = rawText;
    if (state.textAllCaps && !isPlaceholder) CharUpperBuffW(&text[0], static_cast<DWORD>(text.size()));

    // ---- 1. Lines & metrics -------------------------------------------------------------
    std::vector<std::wstring> lines;
    std::vector<size_t> lineStarts;
    for (size_t pos = 0;;) {
        lineStarts.push_back(pos);
        size_t nl = text.find(L'\n', pos);
        std::wstring ln = text.substr(pos, (nl == std::wstring::npos ? text.size() : nl) - pos);
        if (!ln.empty() && ln.back() == L'\r') ln.pop_back();
        lines.push_back(std::move(ln));
        if (nl == std::wstring::npos) break;
        pos = nl + 1;
    }

    HDC mem = CreateCompatibleDC(nullptr);
    if (!mem) return false;
    const int fontPx = std::clamp(state.fontSize, 1, 1000);
    HFONT font = CreateFontW(-fontPx, 0, 0, 0,
                             (!isPlaceholder && state.textBold) ? FW_BOLD : FW_NORMAL,
                             (!isPlaceholder && state.textItalic) ? TRUE : FALSE,
                             (!isPlaceholder && state.textUnderline) ? TRUE : FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE,
                             state.fontFamily.empty() ? L"Segoe UI" : state.fontFamily.c_str());
    HGDIOBJ oldF = SelectObject(mem, font);
    TEXTMETRICW tm{};
    GetTextMetricsW(mem, &tm);
    const float baseLineH = static_cast<float>(std::max<LONG>(1, tm.tmHeight + tm.tmExternalLeading));
    const int lineStep = std::max(4, static_cast<int>(std::lround(baseLineH * (1.0f + std::clamp(state.lineSpacing, -50, 100) * 0.006f))));
    const int letterSp = static_cast<int>(std::lround(fontPx * (std::clamp(state.letterSpacing, -15, 50) * 0.0065f)));
    // Italic glyphs overhang their advance box: keep slack so nothing gets clipped
    const int overhang = std::max<int>(tm.tmOverhang, state.textItalic ? fontPx / 3 : std::max(2, fontPx / 10));

    auto lineWidth = [&](const std::wstring& ln) -> int {
        if (ln.empty()) return 0;
        if (letterSp == 0) {
            SIZE sz{};
            GetTextExtentPoint32W(mem, ln.c_str(), static_cast<int>(ln.size()), &sz);
            return sz.cx;
        }
        int acc = 0;
        for (wchar_t ch : ln) {
            SIZE sz{};
            GetTextExtentPoint32W(mem, &ch, 1, &sz);
            acc += sz.cx + letterSp;
        }
        return std::max(0, acc - letterSp);
    };
    std::vector<int> widths(lines.size());
    int maxW = std::max(1, minBoxWidth);
    for (size_t i = 0; i < lines.size(); ++i) { widths[i] = lineWidth(lines[i]); maxW = std::max(maxW, widths[i]); }
    const int textW = maxW + overhang;
    const int textH = std::max(1, static_cast<int>(lines.size() - 1) * lineStep + static_cast<int>(tm.tmHeight));

    // ---- 2. Effect extents -> canvas margins ---------------------------------------------
    const bool warpCurve = !isPlaceholder && state.styleCurve && state.curveAmount != 0;
    const bool warpDeform = !isPlaceholder && state.styleDeform &&
                            (state.deformEdge != 0 || state.deformCenter != 0 ||
                             state.deformHoriz != 0 || state.deformVert != 0);
    const float curveFactor = warpCurve ? (std::clamp(state.curveAmount, -100, 100) / 100.0f) : 0.0f;
    const int curvePad = warpCurve
        ? static_cast<int>(std::ceil(std::fabs(curveFactor) *
            (state.curveMode == CurveMode::Circle ? std::max<float>(textW * 0.45f, textH * 1.4f)
                                                  : std::max<float>(textW * 0.28f, textH * 1.1f)))) + 4
        : 0;
    const int deformPadX = warpDeform ? static_cast<int>(std::ceil(std::fabs(state.deformHoriz) / 100.0f * textW * 0.35f)) + 6 : 0;
    const int deformPadY = warpDeform
        ? static_cast<int>(std::ceil((std::fabs(state.deformEdge) + std::fabs(state.deformCenter) + std::fabs(state.deformVert)) / 100.0f * textH * 0.55f)) + 6
        : 0;
    const int warpPadX = deformPadX + (warpCurve && state.curveMode == CurveMode::Circle ? curvePad / 2 : 0);
    const int warpPadY = curvePad + deformPadY;

    const int outlineW = (!isPlaceholder && state.styleOutline) ? std::max(1, std::clamp(state.outlineWidth, 1, 100) * std::max(12, fontPx) / 180) : 0;
    const int outlineDistPx = (!isPlaceholder && state.styleOutline) ? (std::clamp(state.outlineDist, 0, 100) * std::max(16, fontPx) / 200) : 0;
    const int shOffPx = (!isPlaceholder && state.styleShadow) ? (std::clamp(state.shadowOffset, 0, 100) * std::max(16, fontPx) / 180) : 0;
    const int shBlurPx = (!isPlaceholder && state.styleShadow) ? std::min(36, std::clamp(state.shadowBlur, 0, 100) * std::max(12, fontPx) / 300) : 0;
    const int bgPad = (!isPlaceholder && state.styleBg)
        ? std::max(0, static_cast<int>(fontPx * 0.22f + (std::clamp(state.bgOffset, -100, 100) / 100.0f) * fontPx * 0.45f))
        : 0;

    const int marginX = std::max(10, 4 + outlineW + outlineDistPx + bgPad + shOffPx + shBlurPx * 2 + warpPadX);
    const int marginY = std::max(10, 4 + outlineW + outlineDistPx + bgPad + shOffPx + shBlurPx * 2 + warpPadY);
    const int ox = marginX;                  // text block origin inside the work canvas
    const int oy = marginY;
    const int W = textW + 2 * marginX;
    const int H = textH + 2 * marginY;
    if (static_cast<int64_t>(W) * H > 120ll * 1000 * 1000) { // sanity: ~480 MB
        SelectObject(mem, oldF); DeleteObject(font); DeleteDC(mem);
        return false;
    }

    // Compute exact caret pixel coordinates inside the bitmap before releasing GDI font
    if (outCaret && caretPos != static_cast<size_t>(-1)) {
        size_t clampedPos = std::min(caretPos, text.size());
        size_t cLine = 0;
        for (size_t i = 0; i < lineStarts.size(); ++i) {
            if (clampedPos >= lineStarts[i]) cLine = i;
            else break;
        }
        size_t col = std::min(clampedPos - lineStarts[cLine], lines[cLine].size());
        int lx = ox;
        if (state.textAlign == TextAlign::Center) lx += (maxW - widths[cLine]) / 2;
        else if (state.textAlign == TextAlign::Right) lx += maxW - widths[cLine];
        int prefW = isPlaceholder ? widths[cLine] : lineWidth(lines[cLine].substr(0, col));
        outCaret->x = lx + prefW;
        outCaret->y = oy + static_cast<int>(cLine) * lineStep;
        outCaret->h = std::max<int32_t>(12, tm.tmHeight);
        outCaret->valid = true;
    }

    // Also record per-line and per-word bounding boxes for Фон (Полный / Строка / Слово)
    struct BoxI { int x0, y0, x1, y1; };
    std::vector<BoxI> lineBoxes, wordBoxes;

    // ---- 3. Rasterize glyph coverage (white on black, grayscale AA) ----------------------
    std::vector<uint8_t> cov(static_cast<size_t>(W) * H, 0);
    {
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = W;
        bmi.bmiHeader.biHeight = -H;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp || !bits) {
            if (bmp) DeleteObject(bmp);
            SelectObject(mem, oldF); DeleteObject(font); DeleteDC(mem);
            return false;
        }
        HGDIOBJ oldB = SelectObject(mem, bmp);
        std::memset(bits, 0, static_cast<size_t>(W) * H * 4);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(255, 255, 255));
        for (size_t i = 0; i < lines.size(); ++i) {
            int lx = ox;
            if (state.textAlign == TextAlign::Center) lx += (maxW - widths[i]) / 2;
            else if (state.textAlign == TextAlign::Right) lx += maxW - widths[i];
            const int ly = oy + static_cast<int>(i) * lineStep;

            // Count spaces for Justify on non-last lines
            int spaceCount = 0;
            if (state.textAlign == TextAlign::Justify && i + 1 < lines.size()) {
                for (wchar_t ch : lines[i]) if (ch == L' ') ++spaceCount;
            }
            float extraPerSpace = (spaceCount > 0 && maxW > widths[i])
                ? static_cast<float>(maxW - widths[i]) / spaceCount : 0.0f;

            if (!lines[i].empty()) {
                int lineWDraw = (spaceCount > 0 && extraPerSpace > 0.0f) ? maxW : widths[i];
                lineBoxes.push_back({ lx, ly, lx + lineWDraw, ly + static_cast<int>(tm.tmHeight) });
            }

            if (letterSp == 0 && extraPerSpace <= 0.001f) {
                TextOutW(mem, lx, ly, lines[i].c_str(), static_cast<int>(lines[i].size()));
                // Track word boxes for TextBgScope::Word
                int wx = lx;
                size_t p = 0;
                while (p < lines[i].size()) {
                    while (p < lines[i].size() && lines[i][p] == L' ') {
                        SIZE spSz{}; GetTextExtentPoint32W(mem, L" ", 1, &spSz); wx += spSz.cx; ++p;
                    }
                    size_t ws = p;
                    while (p < lines[i].size() && lines[i][p] != L' ') ++p;
                    if (p > ws) {
                        std::wstring wd = lines[i].substr(ws, p - ws);
                        SIZE wsz{}; GetTextExtentPoint32W(mem, wd.c_str(), static_cast<int>(wd.size()), &wsz);
                        wordBoxes.push_back({ wx, ly, wx + wsz.cx, ly + static_cast<int>(tm.tmHeight) });
                        wx += wsz.cx;
                    }
                }
            } else {
                float cx = static_cast<float>(lx);
                int wordStart = -1;
                for (size_t k = 0; k < lines[i].size(); ++k) {
                    wchar_t ch = lines[i][k];
                    if (ch != L' ' && wordStart < 0) wordStart = static_cast<int>(cx);
                    TextOutW(mem, static_cast<int>(std::lround(cx)), ly, &ch, 1);
                    SIZE sz{};
                    GetTextExtentPoint32W(mem, &ch, 1, &sz);
                    float adv = static_cast<float>(sz.cx + letterSp) + ((ch == L' ') ? extraPerSpace : 0.0f);
                    if (ch == L' ' && wordStart >= 0) {
                        wordBoxes.push_back({ wordStart, ly, static_cast<int>(std::lround(cx)), ly + static_cast<int>(tm.tmHeight) });
                        wordStart = -1;
                    }
                    cx += adv;
                }
                if (wordStart >= 0) {
                    wordBoxes.push_back({ wordStart, ly, static_cast<int>(std::lround(cx)), ly + static_cast<int>(tm.tmHeight) });
                }
            }
        }
        GdiFlush();
        const auto* px = static_cast<const uint8_t*>(bits);
        for (size_t i = 0; i < cov.size(); ++i) {
            const uint8_t* p = px + i * 4;
            cov[i] = std::max(p[0], std::max(p[1], p[2]));
        }
        SelectObject(mem, oldB);
        DeleteObject(bmp);
    }
    SelectObject(mem, oldF);
    DeleteObject(font);
    DeleteDC(mem);

    // ---- 4. Warp: Кривая (Дуга/Круг/Половина) + Деформация (3 shapes × Круговая/Угловая) --
    if (warpCurve || warpDeform) {
        std::vector<uint8_t> src = cov;
        const float cx0 = ox + textW * 0.5f;
        const float cy0 = oy + textH * 0.5f;
        const float halfW = std::max(1.0f, textW * 0.5f);
        const float halfH = std::max(1.0f, textH * 0.5f);
        const float kPi = 3.14159265f;

        auto sampleBilinear = [&](float fx, float fy) -> uint8_t {
            int x0 = static_cast<int>(std::floor(fx));
            int y0 = static_cast<int>(std::floor(fy));
            if (x0 < -1 || y0 < -1 || x0 >= W || y0 >= H) return 0;
            float ax = fx - x0, ay = fy - y0;
            auto at = [&](int ix, int iy) -> float {
                if (ix < 0 || iy < 0 || ix >= W || iy >= H) return 0.0f;
                return static_cast<float>(src[static_cast<size_t>(iy) * W + ix]);
            };
            float v0 = at(x0, y0) * (1.0f - ax) + at(x0 + 1, y0) * ax;
            float v1 = at(x0, y0 + 1) * (1.0f - ax) + at(x0 + 1, y0 + 1) * ax;
            return static_cast<uint8_t>(std::clamp(v0 * (1.0f - ay) + v1 * ay + 0.5f, 0.0f, 255.0f));
        };

        const float dEdge = std::clamp(state.deformEdge, -100, 100) / 100.0f;
        const float dCent = std::clamp(state.deformCenter, -100, 100) / 100.0f;
        const float dHorz = std::clamp(state.deformHoriz, -100, 100) / 100.0f;
        const float dVert = std::clamp(state.deformVert, -100, 100) / 100.0f;

        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                float sx = static_cast<float>(x);
                float sy = static_cast<float>(y);

                // 4a. Inverse Curve mapping
                if (warpCurve) {
                    if (state.curveMode == CurveMode::Arc) {
                        float u = std::clamp((sx - cx0) / halfW, -1.5f, 1.5f);
                        float arch = curveFactor * std::max(14.0f, textH * 1.15f);
                        sy -= arch * (u * u - 0.5f);
                    } else {
                        // Circle or Half-circle polar text wrap
                        float maxSweep = (state.curveMode == CurveMode::Circle) ? (kPi * 0.95f) : (kPi * 0.48f);
                        float sweep = std::fabs(curveFactor) * maxSweep;
                        if (sweep > 0.02f) {
                            float R = std::max(halfH * 1.4f, halfW / sweep);
                            float sign = (curveFactor >= 0.0f) ? 1.0f : -1.0f;
                            float pcx = cx0;
                            float pcy = cy0 + sign * R;
                            float dx = sx - pcx;
                            float dy = sy - pcy;
                            float dist = std::sqrt(dx * dx + dy * dy);
                            float ang = std::atan2(dx, -sign * dy);
                            sx = cx0 + ang * R;
                            sy = cy0 + sign * (R - dist);
                        }
                    }
                }

                // 4b. Inverse Deform mapping
                if (warpDeform) {
                    float u = std::clamp((sx - cx0) / halfW, -1.2f, 1.2f);
                    float v = (sy - cy0) / halfH; // -1 (top) .. +1 (bottom)
                    float au = std::min(1.0f, std::fabs(u));
                    float shapeW = (state.deformCorner == DeformCorner::Round)
                        ? std::cos(au * kPi * 0.5f)
                        : (1.0f - au); // 1 at center, 0 at edges

                    float envScale = std::max(0.25f, 1.0f + dCent * 0.65f * shapeW + dEdge * 0.65f * (1.0f - shapeW));
                    float shiftY = dVert * halfH * 0.85f * shapeW;
                    float shiftX = dHorz * halfW * 0.35f * v;

                    float localY = sy - cy0;
                    if (state.deformShape == DeformShape::BottomDip) {
                        // Top stays flatter, bottom dips/arches strongly
                        float wBot = std::clamp((v + 1.0f) * 0.5f, 0.0f, 1.0f);
                        localY = (localY - shiftY * (0.3f + 0.7f * wBot)) / (1.0f + (envScale - 1.0f) * wBot);
                    } else if (state.deformShape == DeformShape::TopArch) {
                        // Bottom stays flatter, top arches strongly
                        float wTop = std::clamp((1.0f - v) * 0.5f, 0.0f, 1.0f);
                        localY = (localY + shiftY * (0.3f + 0.7f * wTop)) / (1.0f + (envScale - 1.0f) * wTop);
                    } else {
                        // Symmetric Bulge / Diamond
                        localY = (localY - shiftY) / envScale;
                    }
                    sx -= shiftX;
                    sy = cy0 + localY;
                }

                cov[static_cast<size_t>(y) * W + x] = sampleBilinear(sx, sy);
            }
        }
    }

    // Tight bounds of the (warped) glyphs
    int bx0 = W, by0 = H, bx1 = -1, by1 = -1;
    for (int y = 0; y < H; ++y) {
        const uint8_t* r = cov.data() + static_cast<size_t>(y) * W;
        for (int x = 0; x < W; ++x) {
            if (r[x] > 8) { bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y); }
        }
    }
    if (bx1 < 0) {
        if (!outCaret) return false;
        bx0 = ox; by0 = oy; bx1 = std::min(W - 1, ox + maxW); by1 = std::min(H - 1, oy + textH);
    }

    // ---- 5. Outline silhouette via exact distance transform (round joins, any width) -----
    std::vector<float> outlineA;
    if (outlineW > 0) {
        std::vector<float> dist = DistanceToShape(cov, W, H);
        outlineA.resize(cov.size());
        for (size_t i = 0; i < cov.size(); ++i) {
            float o = std::clamp(outlineW + 0.5f - dist[i], 0.0f, 1.0f);
            outlineA[i] = std::max(o, cov[i] / 255.0f);
        }
    }

    // ---- 6. Compose: background -> shadow -> outline -> fill -----------------------------
    if (!outImg.Allocate(static_cast<uint32_t>(W), static_cast<uint32_t>(H), 32, true, L"Text")) return false;

    const float kDeg2Rad = 3.14159265f / 180.0f;

    if (!isPlaceholder && state.styleBg) {
        std::vector<BoxI> boxes;
        if (state.bgScope == TextBgScope::Line && !warpCurve && !warpDeform && !lineBoxes.empty()) {
            boxes = lineBoxes;
        } else if (state.bgScope == TextBgScope::Word && !warpCurve && !warpDeform && !wordBoxes.empty()) {
            boxes = wordBoxes;
        } else {
            boxes.push_back({ bx0, by0, bx1 + 1, by1 + 1 });
        }
        for (const auto& b : boxes) {
            const float x0 = static_cast<float>(b.x0 - bgPad), y0 = static_cast<float>(b.y0 - bgPad);
            const float x1 = static_cast<float>(b.x1 + bgPad), y1 = static_cast<float>(b.y1 + bgPad);
            const float hx = std::max(1.0f, (x1 - x0) * 0.5f), hy = std::max(1.0f, (y1 - y0) * 0.5f);
            const float rad = std::min(hx, hy) * 0.18f;
            for (int y = std::max(0, static_cast<int>(y0) - 1); y < std::min(H, static_cast<int>(y1) + 1); ++y) {
                uint8_t* row = outImg.Row(static_cast<uint32_t>(y));
                const uint8_t* crow = cov.data() + static_cast<size_t>(y) * W;
                for (int x = std::max(0, static_cast<int>(x0) - 1); x < std::min(W, static_cast<int>(x1) + 1); ++x) {
                    float sd = ui26::SdfRoundedBox(x + 0.5f, y + 0.5f, x0 + hx, y0 + hy, hx, hy, rad);
                    float a = std::clamp(0.5f - sd, 0.0f, 1.0f) * (std::clamp(state.bgAlpha, 0, 100) / 100.0f);
                    if (state.bgPunch) a *= (1.0f - crow[x] / 255.0f); // Штамповка: punch text out of background
                    OverSolid(row + x * 4, state.bgColor, a);
                }
            }
        }
    }

    if (!isPlaceholder && state.styleShadow && state.shadowOpacity > 0) {
        std::vector<float> sh(cov.size());
        for (size_t i = 0; i < cov.size(); ++i) sh[i] = outlineW > 0 ? outlineA[i] : cov[i] / 255.0f;
        BoxBlur3(sh, W, H, (shBlurPx + 1) / 2);
        const float sAng = static_cast<float>(state.shadowAngle) * kDeg2Rad;
        const int sdx = static_cast<int>(std::lround(std::cos(sAng) * shOffPx));
        const int sdy = static_cast<int>(std::lround(std::sin(sAng) * shOffPx));
        const float op = std::clamp(state.shadowOpacity, 0, 100) / 100.0f;
        for (int y = 0; y < H; ++y) {
            int sy = y - sdy;
            if (sy < 0 || sy >= H) continue;
            uint8_t* row = outImg.Row(static_cast<uint32_t>(y));
            const float* srow = sh.data() + static_cast<size_t>(sy) * W;
            for (int x = 0; x < W; ++x) {
                int sx = x - sdx;
                if (sx < 0 || sx >= W) continue;
                OverSolid(row + x * 4, state.shadowColor, srow[sx] * op);
            }
        }
    }

    const int odx = (outlineDistPx > 0) ? static_cast<int>(std::lround(std::cos(state.outlineAngle * kDeg2Rad) * outlineDistPx)) : 0;
    const int ody = (outlineDistPx > 0) ? static_cast<int>(std::lround(std::sin(state.outlineAngle * kDeg2Rad) * outlineDistPx)) : 0;
    const uint32_t fillRgb = isPlaceholder ? 0x181C24u : state.textColor;
    const float fillAlphaScale = isPlaceholder ? 0.72f : (std::clamp(state.textAlpha, 0, 100) / 100.0f);
    const float outlineAlphaScale = std::clamp(state.outlineAlpha, 0, 100) / 100.0f;
    const bool suppressFill = !isPlaceholder && ((state.styleBg && state.bgPunch) || (state.styleOutline && state.outlinePunch));

    for (int y = 0; y < H; ++y) {
        uint8_t* row = outImg.Row(static_cast<uint32_t>(y));
        const uint8_t* crow = cov.data() + static_cast<size_t>(y) * W;
        for (int x = 0; x < W; ++x) {
            if (outlineW > 0) {
                int osx = x - odx, osy = y - ody;
                if (osx >= 0 && osy >= 0 && osx < W && osy < H) {
                    float oa = outlineA[static_cast<size_t>(osy) * W + osx] * outlineAlphaScale;
                    if (state.outlinePunch) oa = std::max(0.0f, oa - crow[x] / 255.0f);
                    if (oa > 0.002f) OverSolid(row + x * 4, state.outlineColor, oa);
                }
            }
            if (!suppressFill && crow[x]) {
                OverSolid(row + x * 4, fillRgb, (crow[x] / 255.0f) * fillAlphaScale);
            }
        }
    }

    originX = ox;
    originY = oy;
    return true;
}

bool PaintEngine::StampImageToLayer(ImageBuffer& baseImg, ImageBuffer& paintLayer, const ImageBuffer& srcIn,
                                    int32_t dstX, int32_t dstY, uint32_t dstW, uint32_t dstH,
                                    PaintLayerSnapshot& outLayerSnap) {
    if (!baseImg.IsValid() || !srcIn.IsValid() || dstW == 0 || dstH == 0) return false;
    ImageBuffer resized;
    const ImageBuffer* src = &srcIn;
    if (dstW != srcIn.width || dstH != srcIn.height) {
        if (!ImageOps::Resize(srcIn, dstW, dstH, ResampleFilter::Bilinear, resized)) return false;
        src = &resized;
    }
    EnsurePaintLayerAllocated(baseImg, paintLayer);
    if (!paintLayer.IsValid()) return false;
    PixelRect dirty = PixelRect{ dstX, dstY, static_cast<int32_t>(dstW), static_cast<int32_t>(dstH) }
                          .ClampedTo(static_cast<int32_t>(paintLayer.width), static_cast<int32_t>(paintLayer.height));
    if (dirty.IsEmpty()) return false;
    outLayerSnap.tiles.clear();
    {
        PaintLayerTile tile{ dirty.x, dirty.y, dirty.w, dirty.h, {} };
        CopyRegionPixels(paintLayer, dirty, tile.beforePixels);
        outLayerSnap.tiles.push_back(std::move(tile));
    }
    for (int32_t y = dirty.y; y < dirty.y + dirty.h; ++y) {
        uint8_t* d = paintLayer.Row(static_cast<uint32_t>(y));
        const uint8_t* srow = src->Row(static_cast<uint32_t>(y - dstY));
        for (int32_t x = dirty.x; x < dirty.x + dirty.w; ++x) {
            const uint8_t* sp = srow + (x - dstX) * 4;
            if (!sp[3]) continue;
            OverSolid(d + x * 4, (static_cast<uint32_t>(sp[2]) << 16) | (sp[1] << 8) | sp[0], sp[3] / 255.0f);
        }
    }
    return true;
}

bool PaintEngine::StampText(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                            int32_t imgX, int32_t imgY,
                            const std::wstring& rawText, const PaintState& state,
                            PaintLayerSnapshot& outLayerSnap) {
    if (!baseImg.IsValid() || rawText.empty()) return false;
    ImageBuffer txt;
    int32_t orgX = 0, orgY = 0;
    if (!RenderTextImage(rawText, state, txt, orgX, orgY)) return false;
    return StampImageToLayer(baseImg, paintLayer, txt, imgX - orgX, imgY - orgY, txt.width, txt.height, outLayerSnap);
}

bool PaintEngine::StampTextBox(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                               const std::wstring& text, const PixelRect& rect,
                               const std::wstring& fontName, int fontSize,
                               bool bold, bool italic, uint32_t textRgb,
                               bool transparentBg, uint32_t bgRgb,
                               PaintLayerSnapshot& outLayerSnap) {
    if (!baseImg.IsValid() || text.empty()) return false;
    EnsurePaintLayerAllocated(baseImg, paintLayer);
    if (!paintLayer.IsValid()) return false;

    PixelRect rawRect = rect.IsEmpty()
        ? PixelRect{ 0, 0, static_cast<int32_t>(baseImg.width), static_cast<int32_t>(baseImg.height) }
        : rect;
    PixelRect r = rawRect.ClampedTo(static_cast<int32_t>(baseImg.width), static_cast<int32_t>(baseImg.height));
    if (r.IsEmpty()) return false;

    HDC mem = CreateCompatibleDC(nullptr);
    if (!mem) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = r.w;
    bmi.bmiHeader.biHeight = -r.h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        return false;
    }

    HGDIOBJ oldB = SelectObject(mem, bmp);
    std::memset(bits, 0, static_cast<size_t>(r.w) * r.h * 4);

    HFONT font = CreateFontW(-std::clamp(fontSize, 1, 1000), 0, 0, 0,
                             bold ? FW_BOLD : FW_NORMAL,
                             italic ? TRUE : FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                             fontName.empty() ? L"Segoe UI" : fontName.c_str());
    HGDIOBJ oldF = SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));
    RECT drawRc{ 4, 4, std::max(5, r.w - 4), std::max(5, r.h - 4) };
    DrawTextW(mem, text.c_str(), static_cast<int>(text.size()), &drawRc, DT_LEFT | DT_TOP | DT_WORDBREAK);
    GdiFlush();

    outLayerSnap.tiles.clear();
    {
        PaintLayerTile tile{ r.x, r.y, r.w, r.h, {} };
        CopyRegionPixels(paintLayer, r, tile.beforePixels);
        outLayerSnap.tiles.push_back(std::move(tile));
    }

    auto blendOver = [&](int ix, int iy, uint8_t cr, uint8_t cg, uint8_t cb, float a) {
        if (a <= 0.002f) return;
        uint8_t* d = paintLayer.Row(static_cast<uint32_t>(iy)) + ix * 4;
        float oa = d[3] / 255.0f;
        float outA = a + oa * (1.0f - a);
        if (outA > 0.001f) {
            d[0] = ClampU8((cb * a + d[0] * oa * (1.0f - a)) / outA);
            d[1] = ClampU8((cg * a + d[1] * oa * (1.0f - a)) / outA);
            d[2] = ClampU8((cr * a + d[2] * oa * (1.0f - a)) / outA);
            d[3] = ClampU8(outA * 255.0f);
        }
    };

    if (!transparentBg) {
        uint8_t br = static_cast<uint8_t>((bgRgb >> 16) & 0xFF);
        uint8_t bg = static_cast<uint8_t>((bgRgb >> 8) & 0xFF);
        uint8_t bb = static_cast<uint8_t>(bgRgb & 0xFF);
        for (int32_t y = 0; y < r.h; ++y) {
            uint8_t* d = paintLayer.Row(static_cast<uint32_t>(r.y + y)) + static_cast<size_t>(r.x) * 4;
            for (int32_t x = 0; x < r.w; ++x) {
                d[x * 4 + 0] = bb;
                d[x * 4 + 1] = bg;
                d[x * 4 + 2] = br;
                d[x * 4 + 3] = 255;
            }
        }
    }

    uint8_t tr = static_cast<uint8_t>((textRgb >> 16) & 0xFF);
    uint8_t tg = static_cast<uint8_t>((textRgb >> 8) & 0xFF);
    uint8_t tb = static_cast<uint8_t>(textRgb & 0xFF);
    const auto* rawBits = static_cast<const uint8_t*>(bits);
    for (int32_t y = 0; y < r.h; ++y) {
        const uint8_t* sRow = rawBits + static_cast<size_t>(y) * r.w * 4;
        for (int32_t x = 0; x < r.w; ++x) {
            uint8_t ga = static_cast<uint8_t>((sRow[x * 4 + 0] + sRow[x * 4 + 1] + sRow[x * 4 + 2]) / 3u);
            if (ga > 0) {
                blendOver(r.x + x, r.y + y, tr, tg, tb, ga / 255.0f);
            }
        }
    }

    SelectObject(mem, oldF);
    SelectObject(mem, oldB);
    DeleteObject(font);
    DeleteObject(bmp);
    DeleteDC(mem);
    return true;
}

// ============================================================================
// Analytic Signed Distance Field (SDF) Studio Shape Engine (12 shapes)
// ============================================================================
namespace {

inline float SmoothStep01(float edge0, float edge1, float x) noexcept {
    float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float SdSegment(float px, float py, float ax, float ay, float bx, float by) noexcept {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = (denom > 1e-6f) ? std::clamp((pax * bax + pay * bay) / denom, 0.0f, 1.0f) : 0.0f;
    float dx = pax - bax * h;
    float dy = pay - bay * h;
    return std::sqrt(dx * dx + dy * dy);
}

// Tapered rounded capsule from (ax, ay) with radius r1 to (bx, by) with radius r2
inline float SdTaperedCapsule(float px, float py, float ax, float ay, float bx, float by,
                              float r1, float r2) noexcept {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = (denom > 1e-6f) ? std::clamp((pax * bax + pay * bay) / denom, 0.0f, 1.0f) : 0.0f;
    float dx = pax - bax * h;
    float dy = pay - bay * h;
    float r = r1 + (r2 - r1) * h;
    return std::sqrt(dx * dx + dy * dy) - r;
}

// Exact analytic signed distance to a simple closed polygon (negative inside, positive outside)
inline float SdPolygon(float px, float py, const float* vx, const float* vy, int n) noexcept {
    float d2 = 1e30f;
    float s = 1.0f;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        float ex = vx[j] - vx[i];
        float ey = vy[j] - vy[i];
        float wx = px - vx[i];
        float wy = py - vy[i];
        float denom = ex * ex + ey * ey;
        float t = (denom > 1e-6f) ? std::clamp((wx * ex + wy * ey) / denom, 0.0f, 1.0f) : 0.0f;
        float bx = wx - ex * t;
        float by = wy - ey * t;
        d2 = std::min(d2, bx * bx + by * by);

        bool c1 = (py >= vy[i]);
        bool c2 = (py < vy[j]);
        bool c3 = (ex * wy > ey * wx);
        if ((c1 && c2 && c3) || (!c1 && !c2 && !c3)) s = -s;
    }
    return s * std::sqrt(d2);
}

inline float SdRoundedBox(float px, float py, float cx, float cy, float hx, float hy, float r) noexcept {
    r = std::clamp(r, 0.0f, std::min(hx, hy));
    float qx = std::fabs(px - cx) - (hx - r);
    float qy = std::fabs(py - cy) - (hy - r);
    float ox = std::max(qx, 0.0f);
    float oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

// Exact gradient-normalized ellipse SDF -> 100% uniform stroke width even on skinny ovals
inline float SdEllipse(float px, float py, float cx, float cy, float rx, float ry) noexcept {
    rx = std::max(0.5f, rx);
    ry = std::max(0.5f, ry);
    float dx = (px - cx) / rx;
    float dy = (py - cy) / ry;
    float k0 = std::sqrt(dx * dx + dy * dy);
    if (k0 < 1e-5f) return -std::min(rx, ry);
    float gx = dx / rx;
    float gy = dy / ry;
    float k1 = std::sqrt(gx * gx + gy * gy);
    return k0 * (k0 - 1.0f) / std::max(1e-6f, k1);
}

// Iconic analytic heart SDF (Inigo Quilez exact formulation, smoothly mapped to bounding box)
inline float SdHeart(float px, float py, float minX, float minY, float maxX, float maxY) noexcept {
    float cx = 0.5f * (minX + maxX);
    float hx = std::max(1.0f, 0.5f * (maxX - minX));
    float hy = std::max(1.0f, 0.5f * (maxY - minY));
    // Exact unit-heart extents: |x| <= 0.6035534, y in [0 .. 1.1035534]
    float scaleX = hx / 0.6035534f;
    float scaleY = (hy * 2.0f) / 1.1035534f;
    float ax = std::fabs(px - cx) / scaleX;
    float y = (maxY - py) / scaleY;
    float du = 0.0f;
    if (y + ax > 1.0f) {
        float dx = ax - 0.25f;
        float dy = y - 0.75f;
        du = std::sqrt(dx * dx + dy * dy) - 0.35355339f;
    } else {
        float d1 = ax * ax + (y - 1.0f) * (y - 1.0f);
        float t = 0.5f * std::max(ax + y, 0.0f);
        float dx2 = ax - t;
        float dy2 = y - t;
        float d2 = dx2 * dx2 + dy2 * dy2;
        float sgn = (ax - y < 0.0f) ? -1.0f : 1.0f;
        du = std::sqrt(std::min(d1, d2)) * sgn;
    }
    return du * std::sqrt(scaleX * scaleY);
}

struct PreparedShape {
    ShapeKind kind = ShapeKind::Arrow;
    bool isLineLike = false;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float minX = 0, minY = 0, maxX = 0, maxY = 0;
    float cx = 0, cy = 0, hx = 0, hy = 0;
    float sw = 6.0f; // stroke width in target buffer pixels

    // Arrow local basis & precomputed dart head
    float ux = 1.0f, uy = 0.0f, len = 0.0f;
    float rTail = 2.0f, rNeck = 3.0f, headLen = 18.0f, neckX = 0.0f;
    float headVx[4]{}, headVy[4]{};
    float head2Vx[4]{}, head2Vy[4]{};

    // Polygon vertices for Triangle, Diamond, Hexagon, Star5, Callout tail
    float polyVx[12]{}, polyVy[12]{};
    int polyN = 0;

    // Callout body
    float bodyCy = 0, bodyHy = 0, bodyRad = 0;

    void Init(ShapeKind k, float ax, float ay, float bx, float by, float strokePx) noexcept {
        kind = k;
        isLineLike = (k == ShapeKind::Arrow || k == ShapeKind::DoubleArrow || k == ShapeKind::Line);
        x0 = ax; y0 = ay; x1 = bx; y1 = by;
        minX = std::min(ax, bx); maxX = std::max(ax, bx);
        minY = std::min(ay, by); maxY = std::max(ay, by);
        cx = 0.5f * (minX + maxX);
        cy = 0.5f * (minY + maxY);
        hx = std::max(0.5f, 0.5f * (maxX - minX));
        hy = std::max(0.5f, 0.5f * (maxY - minY));
        sw = std::max(1.0f, strokePx);

        if (isLineLike) {
            float dx = bx - ax, dy = by - ay;
            len = std::sqrt(dx * dx + dy * dy);
            if (len > 1e-4f) { ux = dx / len; uy = dy / len; }
            else { ux = 1.0f; uy = 0.0f; }

            if (k == ShapeKind::Arrow || k == ShapeKind::DoubleArrow) {
                const bool dbl = (k == ShapeKind::DoubleArrow);
                rNeck = sw * 0.50f;
                rTail = dbl ? (sw * 0.46f) : (sw * 0.34f);
                headLen = std::clamp(sw * 3.25f, 8.0f, std::max(8.0f, len * (dbl ? 0.42f : 0.62f)));
                float headHalfW = headLen * 0.58f;
                neckX = len - headLen * 0.76f;
                float wingBack = len - headLen;
                // Forward swept dart arrowhead in local coords
                headVx[0] = len;      headVy[0] = 0.0f;
                headVx[1] = wingBack; headVy[1] = -headHalfW;
                headVx[2] = neckX;    headVy[2] = 0.0f;
                headVx[3] = wingBack; headVy[3] = headHalfW;
                if (dbl) {
                    float neck2 = headLen * 0.76f;
                    head2Vx[0] = 0.0f;    head2Vy[0] = 0.0f;
                    head2Vx[1] = headLen; head2Vy[1] = headHalfW;
                    head2Vx[2] = neck2;   head2Vy[2] = 0.0f;
                    head2Vx[3] = headLen; head2Vy[3] = -headHalfW;
                }
            }
        } else if (k == ShapeKind::Triangle) {
            polyN = 3;
            polyVx[0] = cx;   polyVy[0] = minY;
            polyVx[1] = maxX; polyVy[1] = maxY;
            polyVx[2] = minX; polyVy[2] = maxY;
        } else if (k == ShapeKind::Diamond) {
            polyN = 4;
            polyVx[0] = cx;   polyVy[0] = minY;
            polyVx[1] = maxX; polyVy[1] = cy;
            polyVx[2] = cx;   polyVy[2] = maxY;
            polyVx[3] = minX; polyVy[3] = cy;
        } else if (k == ShapeKind::Hexagon) {
            polyN = 6;
            for (int i = 0; i < 6; ++i) {
                float a = -1.57079632f + i * (6.2831853f / 6.0f);
                polyVx[i] = cx + std::cos(a) * hx;
                polyVy[i] = cy + std::sin(a) * hy;
            }
        } else if (k == ShapeKind::Star5) {
            polyN = 10;
            // Golden-ratio 5-pointed star (outer=1.0, inner=0.40)
            for (int i = 0; i < 10; ++i) {
                float a = -1.57079632f + i * (3.14159265f / 5.0f);
                float rMul = (i & 1) ? 0.40f : 1.0f;
                polyVx[i] = cx + std::cos(a) * hx * rMul;
                polyVy[i] = cy + std::sin(a) * hy * rMul;
            }
        } else if (k == ShapeKind::Callout) {
            float H = maxY - minY;
            float W = maxX - minX;
            float bodyH = H * 0.78f;
            bodyCy = minY + bodyH * 0.5f;
            bodyHy = std::max(1.0f, bodyH * 0.5f);
            bodyRad = std::min(W, bodyH) * 0.24f;
            polyN = 3;
            float overlap = std::min(bodyH * 0.25f, std::max(2.0f, sw));
            polyVx[0] = minX + W * 0.22f; polyVy[0] = minY + bodyH - overlap;
            polyVx[1] = minX + W * 0.40f; polyVy[1] = minY + bodyH - overlap;
            polyVx[2] = minX + W * 0.14f; polyVy[2] = maxY;
        }
    }

    inline float Eval(float px, float py) const noexcept {
        switch (kind) {
        case ShapeKind::Line:
            return SdSegment(px, py, x0, y0, x1, y1) - sw * 0.5f;
        case ShapeKind::Arrow: {
            float lx = (px - x0) * ux + (py - y0) * uy;
            float ly = -(px - x0) * uy + (py - y0) * ux;
            float shaftStart = std::min(rTail, len * 0.5f);
            float shaftEnd = std::max(shaftStart, neckX + rNeck * 0.45f);
            float dShaft = SdTaperedCapsule(lx, ly, shaftStart, 0.0f, shaftEnd, 0.0f, rTail, rNeck);
            float dHead = SdPolygon(lx, ly, headVx, headVy, 4);
            return std::min(dShaft, dHead);
        }
        case ShapeKind::DoubleArrow: {
            float lx = (px - x0) * ux + (py - y0) * uy;
            float ly = -(px - x0) * uy + (py - y0) * ux;
            float s0 = std::min(len * 0.5f, headLen * 0.76f - rNeck * 0.45f);
            float s1 = std::max(s0, neckX + rNeck * 0.45f);
            float dShaft = SdTaperedCapsule(lx, ly, s0, 0.0f, s1, 0.0f, rTail, rNeck);
            float dHead1 = SdPolygon(lx, ly, headVx, headVy, 4);
            float dHead2 = SdPolygon(lx, ly, head2Vx, head2Vy, 4);
            return std::min(dShaft, std::min(dHead1, dHead2));
        }
        case ShapeKind::Rect:
            return SdRoundedBox(px, py, cx, cy, hx, hy, 0.0f);
        case ShapeKind::RoundedRect:
            return SdRoundedBox(px, py, cx, cy, hx, hy, std::min(hx, hy) * 0.34f);
        case ShapeKind::Ellipse:
            return SdEllipse(px, py, cx, cy, hx, hy);
        case ShapeKind::Triangle:
        case ShapeKind::Diamond:
        case ShapeKind::Hexagon:
        case ShapeKind::Star5:
            return SdPolygon(px, py, polyVx, polyVy, polyN);
        case ShapeKind::Heart:
            return SdHeart(px, py, minX, minY, maxX, maxY);
        case ShapeKind::Callout: {
            float dBody = SdRoundedBox(px, py, cx, bodyCy, hx, bodyHy, bodyRad);
            float dTail = SdPolygon(px, py, polyVx, polyVy, 3);
            return std::min(dBody, dTail);
        }
        }
        return 1e6f;
    }

    void ComputeBounds(float shOffX, float shOffY, float shBlur,
                       int& outX0, int& outY0, int& outX1, int& outY1) const noexcept {
        float pad = sw + 4.0f;
        if (kind == ShapeKind::Arrow || kind == ShapeKind::DoubleArrow) {
            pad = std::max(pad, headLen * 0.70f + sw + 4.0f);
        }
        float shPadL = std::max(0.0f, -shOffX) + shBlur + 2.0f;
        float shPadT = std::max(0.0f, -shOffY) + shBlur + 2.0f;
        float shPadR = std::max(0.0f,  shOffX) + shBlur + 2.0f;
        float shPadB = std::max(0.0f,  shOffY) + shBlur + 2.0f;
        outX0 = static_cast<int>(std::floor(minX - pad - shPadL));
        outY0 = static_cast<int>(std::floor(minY - pad - shPadT));
        outX1 = static_cast<int>(std::ceil(maxX + pad + shPadR));
        outY1 = static_cast<int>(std::ceil(maxY + pad + shPadB));
    }
};

// Evaluates final straight-alpha (r,g,b,a) [0..255] / [0..1] for one pixel of a prepared shape
inline void EvalShapePixel(const PreparedShape& ps, const PaintState& st,
                           float px, float py, float opac01,
                           float shOffX, float shOffY, float shBlur,
                           float sr, float sg, float sb,
                           float fr, float fg, float fb,
                           float& outR, float& outG, float& outB, float& outA) noexcept {
    const float d = ps.Eval(px, py);
    float shapeR = sr, shapeG = sg, shapeB = sb, shapeA = 0.0f;

    if (ps.isLineLike) {
        const float bodyCov = SmoothStep01(0.55f, -0.55f, d);
        if (bodyCov > 0.001f) {
            if (st.shapeStroke && st.shapeFill) {
                // Sleek 2-tone outlined arrow / line
                float borderT = std::max(1.5f, ps.sw * 0.24f);
                float innerCov = SmoothStep01(0.55f, -0.55f, d + borderT);
                float strokeCov = std::clamp(bodyCov - innerCov, 0.0f, 1.0f);
                // Composite stroke over inner fill
                float totA = bodyCov;
                if (totA > 1e-4f) {
                    float tFill = innerCov / totA;
                    float tStr  = 1.0f - tFill;
                    shapeR = fr * tFill + sr * tStr;
                    shapeG = fg * tFill + sg * tStr;
                    shapeB = fb * tFill + sb * tStr;
                    shapeA = totA * opac01;
                }
                (void)strokeCov;
            } else if (st.shapeFill && !st.shapeStroke) {
                shapeR = fr; shapeG = fg; shapeB = fb;
                shapeA = bodyCov * opac01;
            } else if (st.shapeStroke) {
                shapeR = sr; shapeG = sg; shapeB = sb;
                shapeA = bodyCov * opac01;
            }
        }
    } else {
        const float fillCov = st.shapeFill ? SmoothStep01(0.55f, -0.55f, d) : 0.0f;
        const float strokeCov = st.shapeStroke ? SmoothStep01(0.55f, -0.55f, std::fabs(d) - ps.sw * 0.5f) : 0.0f;
        if (strokeCov > 0.001f || fillCov > 0.001f) {
            float fTerm = fillCov * (1.0f - strokeCov);
            float totA = strokeCov + fTerm;
            if (totA > 1e-4f) {
                shapeR = (sr * strokeCov + fr * fTerm) / totA;
                shapeG = (sg * strokeCov + fg * fTerm) / totA;
                shapeB = (sb * strokeCov + fb * fTerm) / totA;
                shapeA = totA * opac01;
            }
        }
    }

    float shA = 0.0f;
    if (st.shapeShadow && shBlur > 0.5f && (st.shapeStroke || st.shapeFill)) {
        const float dSh = ps.Eval(px - shOffX, py - shOffY);
        float dEff = dSh;
        if (!ps.isLineLike) {
            if (!st.shapeFill && st.shapeStroke) {
                // Hollow frame casts a hollow frame shadow!
                dEff = std::fabs(dSh) - ps.sw * 0.5f;
            } else if (st.shapeStroke) {
                dEff = dSh - ps.sw * 0.5f;
            }
        }
        float shCov = SmoothStep01(shBlur, -shBlur * 0.45f, dEff);
        shA = shCov * 0.42f * opac01;
    }

    if (shapeA <= 0.001f && shA <= 0.001f) {
        outA = 0.0f;
        return;
    }
    // Composite shape over dark charcoal drop shadow RGB(4, 8, 16)
    float shTerm = shA * (1.0f - shapeA);
    outA = shapeA + shTerm;
    if (outA > 1e-4f) {
        outR = (shapeR * shapeA + 4.0f  * shTerm) / outA;
        outG = (shapeG * shapeA + 8.0f  * shTerm) / outA;
        outB = (shapeB * shapeA + 16.0f * shTerm) / outA;
    }
}

} // namespace

const wchar_t* PaintEngine::ShapeKindName(ShapeKind kind) noexcept {
    switch (kind) {
    case ShapeKind::Arrow:       return i18n::Tr(L"Стрелка",      L"Arrow");
    case ShapeKind::DoubleArrow: return i18n::Tr(L"Дв. стрелка",  L"Double Arrow");
    case ShapeKind::Line:        return i18n::Tr(L"Линия",        L"Line");
    case ShapeKind::Rect:        return i18n::Tr(L"Прямоуг.",     L"Rectangle");
    case ShapeKind::RoundedRect: return i18n::Tr(L"Скруглённый",  L"Rounded");
    case ShapeKind::Ellipse:     return i18n::Tr(L"Круг / Овал",  L"Ellipse");
    case ShapeKind::Triangle:    return i18n::Tr(L"Треугольник",  L"Triangle");
    case ShapeKind::Diamond:     return i18n::Tr(L"Ромб",         L"Diamond");
    case ShapeKind::Hexagon:     return i18n::Tr(L"Шестиуг.",     L"Hexagon");
    case ShapeKind::Star5:       return i18n::Tr(L"Звезда",       L"Star");
    case ShapeKind::Heart:       return i18n::Tr(L"Сердце",       L"Heart");
    case ShapeKind::Callout:     return i18n::Tr(L"Облачко",      L"Callout");
    }
    return i18n::Tr(L"Фигура", L"Shape");
}

void PaintEngine::ConstrainShapeDrag(ShapeKind kind, float x0, float y0, float& x1, float& y1) noexcept {
    float dx = x1 - x0;
    float dy = y1 - y0;
    if (kind == ShapeKind::Arrow || kind == ShapeKind::DoubleArrow || kind == ShapeKind::Line) {
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 0.5f) return;
        // Snap angle cleanly to 15-degree increments (0, 15, 30, 45, 60, 75, 90...)
        constexpr float kStep = 3.14159265f / 12.0f;
        float ang = std::round(std::atan2(dy, dx) / kStep) * kStep;
        x1 = x0 + std::cos(ang) * len;
        y1 = y0 + std::sin(ang) * len;
    } else {
        // Lock 1:1 aspect ratio (exact square, exact circle, exact star/heart)
        float side = std::max(std::fabs(dx), std::fabs(dy));
        x1 = x0 + (dx < 0.0f ? -side : side);
        y1 = y0 + (dy < 0.0f ? -side : side);
    }
}

void PaintEngine::RenderShapeOnDib(uint8_t* dib, int w, int h, int stride,
                                   float x0, float y0, float x1, float y1,
                                   const PaintState& state, float scalePx,
                                   const RECT* clipRect) noexcept {
    if (!dib || w <= 0 || h <= 0) return;
    if (!state.shapeStroke && !state.shapeFill) return;
    if (std::fabs(x1 - x0) < 1.0f && std::fabs(y1 - y0) < 1.0f) return;

    const float sw = std::max(1.0f, static_cast<float>(std::clamp(state.shapeStrokeWidth, 1, 200)) * scalePx);
    PreparedShape ps;
    ps.Init(state.shapeKind, x0, y0, x1, y1, sw);

    const float shBlur = state.shapeShadow ? std::clamp(sw * 1.15f, 3.0f, 32.0f) : 0.0f;
    const float shOffX = state.shapeShadow ? std::clamp(sw * 0.35f, 1.5f, 12.0f) : 0.0f;
    const float shOffY = state.shapeShadow ? std::clamp(sw * 0.55f, 2.0f, 16.0f) : 0.0f;

    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    ps.ComputeBounds(shOffX, shOffY, shBlur, bx0, by0, bx1, by1);
    int cx0 = clipRect ? std::max<int>(0, clipRect->left) : 0;
    int cy0 = clipRect ? std::max<int>(0, clipRect->top) : 0;
    int cx1 = clipRect ? std::min<int>(w, clipRect->right) : w;
    int cy1 = clipRect ? std::min<int>(h, clipRect->bottom) : h;

    bx0 = std::max(cx0, bx0);
    by0 = std::max(cy0, by0);
    bx1 = std::min(cx1, bx1);
    by1 = std::min(cy1, by1);
    if (bx0 >= bx1 || by0 >= by1) return;

    const float opac01 = std::clamp(state.shapeOpacity, 1, 100) / 100.0f;
    const float sr = static_cast<float>((state.primaryColor >> 16) & 0xFFu);
    const float sg = static_cast<float>((state.primaryColor >> 8) & 0xFFu);
    const float sb = static_cast<float>(state.primaryColor & 0xFFu);
    const float fr = static_cast<float>((state.shapeFillColor >> 16) & 0xFFu);
    const float fg = static_cast<float>((state.shapeFillColor >> 8) & 0xFFu);
    const float fb = static_cast<float>(state.shapeFillColor & 0xFFu);

    const int64_t area = static_cast<int64_t>(bx1 - bx0) * static_cast<int64_t>(by1 - by0);
    const int32_t minRows = (area >= 32768) ? 32 : ((by1 - by0) + 1);

    ParallelFor(by0, by1, minRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int y = yBegin; y < yEnd; ++y) {
            uint8_t* row = dib + static_cast<size_t>(y) * stride;
            const float fy = y + 0.5f;
            for (int x = bx0; x < bx1; ++x) {
                float outR = 0, outG = 0, outB = 0, outA = 0;
                EvalShapePixel(ps, state, x + 0.5f, fy, opac01, shOffX, shOffY, shBlur,
                               sr, sg, sb, fr, fg, fb, outR, outG, outB, outA);
                if (outA <= 0.002f) continue;
                uint8_t* p = row + static_cast<size_t>(x) * 4;
                if (outA >= 0.998f) {
                    p[0] = ClampU8(outB);
                    p[1] = ClampU8(outG);
                    p[2] = ClampU8(outR);
                    p[3] = 255;
                } else {
                    float inv = 1.0f - outA;
                    p[0] = ClampU8(outB * outA + p[0] * inv);
                    p[1] = ClampU8(outG * outA + p[1] * inv);
                    p[2] = ClampU8(outR * outA + p[2] * inv);
                    p[3] = 255;
                }
            }
        }
    });
}

bool PaintEngine::StampShape(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                             float x0, float y0, float x1, float y1,
                             const PaintState& state,
                             PaintLayerSnapshot& outLayerSnap,
                             PixelRect* outDirtyRect) {
    if (!baseImg.IsValid()) return false;
    if (!state.shapeStroke && !state.shapeFill) return false;
    if (std::fabs(x1 - x0) < 1.0f && std::fabs(y1 - y0) < 1.0f) return false;

    EnsurePaintLayerAllocated(baseImg, paintLayer);
    if (!paintLayer.IsValid()) return false;

    const float sw = static_cast<float>(std::clamp(state.shapeStrokeWidth, 1, 200));
    PreparedShape ps;
    ps.Init(state.shapeKind, x0, y0, x1, y1, sw);

    const float shBlur = state.shapeShadow ? std::clamp(sw * 1.15f, 3.0f, 48.0f) : 0.0f;
    const float shOffX = state.shapeShadow ? std::clamp(sw * 0.35f, 1.5f, 18.0f) : 0.0f;
    const float shOffY = state.shapeShadow ? std::clamp(sw * 0.55f, 2.0f, 24.0f) : 0.0f;

    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    ps.ComputeBounds(shOffX, shOffY, shBlur, bx0, by0, bx1, by1);
    const int W = static_cast<int>(baseImg.width);
    const int H = static_cast<int>(baseImg.height);
    bx0 = std::clamp(bx0, 0, W);
    by0 = std::clamp(by0, 0, H);
    bx1 = std::clamp(bx1, 0, W);
    by1 = std::clamp(by1, 0, H);
    if (bx0 >= bx1 || by0 >= by1) return false;

    // Capture sparse 64x64 Undo tiles covering the bounding box (zero-copy for empty tiles!)
    outLayerSnap.tiles.clear();
    const int tx0 = bx0 / kSnapTile, tx1 = (bx1 - 1) / kSnapTile;
    const int ty0 = by0 / kSnapTile, ty1 = (by1 - 1) / kSnapTile;
    outLayerSnap.tiles.reserve(static_cast<size_t>((tx1 - tx0 + 1) * (ty1 - ty0 + 1)));
    for (int ty = ty0; ty <= ty1; ++ty) {
        const int py = ty * kSnapTile;
        const int ph = std::min(kSnapTile, H - py);
        for (int tx = tx0; tx <= tx1; ++tx) {
            const int px = tx * kSnapTile;
            const int pw = std::min(kSnapTile, W - px);
            bool allZero = true;
            for (int y = py; y < py + ph && allZero; ++y) {
                const uint32_t* s32 = reinterpret_cast<const uint32_t*>(
                    paintLayer.Row(static_cast<uint32_t>(y)) + static_cast<size_t>(px) * 4);
                for (int i = 0; i < pw; ++i) {
                    if (s32[i] != 0) { allZero = false; break; }
                }
            }
            PaintLayerTile tile;
            tile.x = px; tile.y = py; tile.w = pw; tile.h = ph;
            tile.allZero = allZero;
            if (!allZero) {
                CopyRegionPixels(paintLayer, { px, py, pw, ph }, tile.beforePixels);
            }
            outLayerSnap.tiles.push_back(std::move(tile));
        }
    }

    const float opac01 = std::clamp(state.shapeOpacity, 1, 100) / 100.0f;
    const float sr = static_cast<float>((state.primaryColor >> 16) & 0xFFu);
    const float sg = static_cast<float>((state.primaryColor >> 8) & 0xFFu);
    const float sb = static_cast<float>(state.primaryColor & 0xFFu);
    const float fr = static_cast<float>((state.shapeFillColor >> 16) & 0xFFu);
    const float fg = static_cast<float>((state.shapeFillColor >> 8) & 0xFFu);
    const float fb = static_cast<float>(state.shapeFillColor & 0xFFu);

    const int64_t area = static_cast<int64_t>(bx1 - bx0) * static_cast<int64_t>(by1 - by0);
    const int32_t minRows = (area >= 32768) ? 32 : ((by1 - by0) + 1);

    ParallelFor(by0, by1, minRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int y = yBegin; y < yEnd; ++y) {
            uint8_t* row = paintLayer.Row(static_cast<uint32_t>(y));
            const float fy = y + 0.5f;
            for (int x = bx0; x < bx1; ++x) {
                float outR = 0, outG = 0, outB = 0, outA = 0;
                EvalShapePixel(ps, state, x + 0.5f, fy, opac01, shOffX, shOffY, shBlur,
                               sr, sg, sb, fr, fg, fb, outR, outG, outB, outA);
                if (outA <= 0.002f) continue;
                uint8_t* d = row + static_cast<size_t>(x) * 4;
                float oa = d[3] / 255.0f;
                float compA = outA + oa * (1.0f - outA);
                if (compA > 0.001f) {
                    float oaTerm = oa * (1.0f - outA);
                    d[0] = ClampU8((outB * outA + d[0] * oaTerm) / compA);
                    d[1] = ClampU8((outG * outA + d[1] * oaTerm) / compA);
                    d[2] = ClampU8((outR * outA + d[2] * oaTerm) / compA);
                    d[3] = ClampU8(compA * 255.0f);
                }
            }
        }
    });

    if (outDirtyRect) {
        *outDirtyRect = { bx0, by0, bx1 - bx0, by1 - by0 };
    }
    return true;
}

} // namespace pixpeek
