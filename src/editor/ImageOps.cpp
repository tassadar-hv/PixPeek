#include "EditorApi.h"
#include "../core/ParallelFor.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace pixpeek {

namespace {

constexpr double kPi = 3.14159265358979323846;

uint8_t ClampU8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

uint8_t ClampU8D(double v) {
    int iv = static_cast<int>(v + 0.5);
    return ClampU8(iv);
}

void FillSolidRgb(ImageBuffer& img, uint32_t rgb, uint8_t alpha = 255) {
    uint8_t r = static_cast<uint8_t>((rgb >> 16) & 0xFF);
    uint8_t g = static_cast<uint8_t>((rgb >> 8) & 0xFF);
    uint8_t b = static_cast<uint8_t>(rgb & 0xFF);
    for (uint32_t y = 0; y < img.height; ++y) {
        uint8_t* row = img.Row(y);
        for (uint32_t x = 0; x < img.width; ++x) {
            row[x * 4 + 0] = b;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = r;
            row[x * 4 + 3] = alpha;
        }
    }
}

PixelRect ResolveRegion(const ImageBuffer& img, const PixelRect* region) {
    if (!region) {
        return { 0, 0, static_cast<int32_t>(img.width), static_cast<int32_t>(img.height) };
    }
    return region->ClampedTo(static_cast<int32_t>(img.width), static_cast<int32_t>(img.height));
}

double KernelWeight(double x, ResampleFilter filter, double& outRadius) {
    x = std::abs(x);
    switch (filter) {
    case ResampleFilter::Nearest:
        outRadius = 0.5;
        return (x < 0.5) ? 1.0 : 0.0;
    case ResampleFilter::Bilinear:
    case ResampleFilter::Triangle:
        outRadius = 1.0;
        return (x < 1.0) ? (1.0 - x) : 0.0;
    case ResampleFilter::Hermite:
        outRadius = 1.0;
        return (x < 1.0) ? ((2.0 * x - 3.0) * x * x + 1.0) : 0.0;
    case ResampleFilter::Bell:
        outRadius = 1.5;
        if (x < 0.5) return 0.75 - x * x;
        if (x < 1.5) { double t = x - 1.5; return 0.5 * t * t; }
        return 0.0;
    case ResampleFilter::BSpline:
        outRadius = 2.0;
        if (x < 1.0) return (4.0 + x * x * (-6.0 + 3.0 * x)) / 6.0;
        if (x < 2.0) { double t = 2.0 - x; return (t * t * t) / 6.0; }
        return 0.0;
    case ResampleFilter::Mitchell: {
        outRadius = 2.0;
        constexpr double B = 1.0 / 3.0, C = 1.0 / 3.0;
        if (x < 1.0) {
            return ((12.0 - 9.0 * B - 6.0 * C) * x * x * x +
                    (-18.0 + 12.0 * B + 6.0 * C) * x * x +
                    (6.0 - 2.0 * B)) / 6.0;
        }
        if (x < 2.0) {
            return ((-B - 6.0 * C) * x * x * x +
                    (6.0 * B + 30.0 * C) * x * x +
                    (-12.0 * B - 48.0 * C) * x +
                    (8.0 * B + 24.0 * C)) / 6.0;
        }
        return 0.0;
    }
    case ResampleFilter::Lanczos:
        outRadius = 3.0;
        if (x < 1e-7) return 1.0;
        if (x >= 3.0) return 0.0;
        {
            double px = kPi * x;
            return (std::sin(px) / px) * (std::sin(px / 3.0) / (px / 3.0));
        }
    }
    outRadius = 1.0;
    return 0.0;
}

double FilterRadius(ResampleFilter filter) {
    double r = 1.0;
    KernelWeight(0.0, filter, r);
    return r;
}

} // namespace

bool ImageOps::Rotate90CW(const ImageBuffer& src, ImageBuffer& dst) {
    if (!src.IsValid()) return false;
    if (!dst.Allocate(src.height, src.width, src.bpp, src.hasAlpha, src.formatName)) return false;
    for (uint32_t y = 0; y < src.height; ++y) {
        const uint32_t* sRow = reinterpret_cast<const uint32_t*>(src.Row(y));
        uint32_t dx = src.height - 1 - y;
        for (uint32_t x = 0; x < src.width; ++x) {
            reinterpret_cast<uint32_t*>(dst.Row(x))[dx] = sRow[x];
        }
    }
    return true;
}

bool ImageOps::Rotate90CCW(const ImageBuffer& src, ImageBuffer& dst) {
    if (!src.IsValid()) return false;
    if (!dst.Allocate(src.height, src.width, src.bpp, src.hasAlpha, src.formatName)) return false;
    for (uint32_t y = 0; y < src.height; ++y) {
        const uint32_t* sRow = reinterpret_cast<const uint32_t*>(src.Row(y));
        for (uint32_t x = 0; x < src.width; ++x) {
            uint32_t dy = src.width - 1 - x;
            reinterpret_cast<uint32_t*>(dst.Row(dy))[y] = sRow[x];
        }
    }
    return true;
}

bool ImageOps::Rotate180(const ImageBuffer& src, ImageBuffer& dst) {
    if (!src.IsValid()) return false;
    if (!dst.Allocate(src.width, src.height, src.bpp, src.hasAlpha, src.formatName)) return false;
    for (uint32_t y = 0; y < src.height; ++y) {
        const uint32_t* sRow = reinterpret_cast<const uint32_t*>(src.Row(y));
        uint32_t* dRow = reinterpret_cast<uint32_t*>(dst.Row(src.height - 1 - y));
        for (uint32_t x = 0; x < src.width; ++x) {
            dRow[src.width - 1 - x] = sRow[x];
        }
    }
    return true;
}

bool ImageOps::FineRotate(const ImageBuffer& src, double angleDeg, uint32_t bgRgb, ImageBuffer& dst) {
    if (!src.IsValid()) return false;
    double rad = angleDeg * kPi / 180.0;
    double cosA = std::cos(rad);
    double sinA = std::sin(rad);

    double absC = std::abs(cosA), absS = std::abs(sinA);
    uint32_t nw = std::max(1u, static_cast<uint32_t>(std::ceil(src.width * absC + src.height * absS)));
    uint32_t nh = std::max(1u, static_cast<uint32_t>(std::ceil(src.width * absS + src.height * absC)));
    if (nw > 16384 || nh > 16384) return false;
    if (!dst.Allocate(nw, nh, src.bpp, src.hasAlpha, src.formatName)) return false;

    uint8_t bgB = static_cast<uint8_t>(bgRgb & 0xFF);
    uint8_t bgG = static_cast<uint8_t>((bgRgb >> 8) & 0xFF);
    uint8_t bgR = static_cast<uint8_t>((bgRgb >> 16) & 0xFF);

    double cxS = (src.width - 1) * 0.5;
    double cyS = (src.height - 1) * 0.5;
    double cxD = (nw - 1) * 0.5;
    double cyD = (nh - 1) * 0.5;

    for (uint32_t y = 0; y < nh; ++y) {
        uint8_t* dRow = dst.Row(y);
        double dy = y - cyD;
        for (uint32_t x = 0; x < nw; ++x) {
            double dx = x - cxD;
            double sx = dx * cosA + dy * sinA + cxS;
            double sy = -dx * sinA + dy * cosA + cyS;
            int ix = static_cast<int>(std::floor(sx));
            int iy = static_cast<int>(std::floor(sy));

            if (ix < 0 || iy < 0 || ix >= static_cast<int>(src.width) || iy >= static_cast<int>(src.height)) {
                dRow[x * 4 + 0] = bgB;
                dRow[x * 4 + 1] = bgG;
                dRow[x * 4 + 2] = bgR;
                dRow[x * 4 + 3] = src.hasAlpha ? 0 : 255;
                continue;
            }
            int ix1 = std::min(ix + 1, static_cast<int>(src.width) - 1);
            int iy1 = std::min(iy + 1, static_cast<int>(src.height) - 1);
            double fx = sx - ix;
            double fy = sy - iy;
            double w00 = (1.0 - fx) * (1.0 - fy);
            double w10 = fx * (1.0 - fy);
            double w01 = (1.0 - fx) * fy;
            double w11 = fx * fy;

            const uint8_t* p00 = src.Row(iy) + ix * 4;
            const uint8_t* p10 = src.Row(iy) + ix1 * 4;
            const uint8_t* p01 = src.Row(iy1) + ix * 4;
            const uint8_t* p11 = src.Row(iy1) + ix1 * 4;

            for (int c = 0; c < 4; ++c) {
                dRow[x * 4 + c] = ClampU8D(p00[c] * w00 + p10[c] * w10 + p01[c] * w01 + p11[c] * w11);
            }
        }
    }
    return true;
}

void ImageOps::FlipHorizontal(ImageBuffer& img) {
    if (!img.IsValid()) return;
    for (uint32_t y = 0; y < img.height; ++y) {
        uint32_t* row = reinterpret_cast<uint32_t*>(img.Row(y));
        std::reverse(row, row + img.width);
    }
}

void ImageOps::FlipVertical(ImageBuffer& img) {
    if (!img.IsValid()) return;
    std::vector<uint8_t> tmp(img.strideBytes);
    for (uint32_t y = 0; y < img.height / 2; ++y) {
        uint8_t* r1 = img.Row(y);
        uint8_t* r2 = img.Row(img.height - 1 - y);
        std::memcpy(tmp.data(), r1, img.strideBytes);
        std::memcpy(r1, r2, img.strideBytes);
        std::memcpy(r2, tmp.data(), img.strideBytes);
    }
}

bool ImageOps::Crop(const ImageBuffer& src, const PixelRect& rect, ImageBuffer& dst) {
    if (!src.IsValid()) return false;
    PixelRect r = rect.ClampedTo(static_cast<int32_t>(src.width), static_cast<int32_t>(src.height));
    if (r.IsEmpty()) return false;
    if (!dst.Allocate(static_cast<uint32_t>(r.w), static_cast<uint32_t>(r.h), src.bpp, src.hasAlpha, src.formatName)) {
        return false;
    }
    for (int32_t y = 0; y < r.h; ++y) {
        std::memcpy(dst.Row(static_cast<uint32_t>(y)),
                    src.Row(static_cast<uint32_t>(r.y + y)) + static_cast<size_t>(r.x) * 4,
                    static_cast<size_t>(r.w) * 4);
    }
    return true;
}

bool ImageOps::AutoCropBorders(const ImageBuffer& src, int tolerance, ImageBuffer& dst) {
    if (!src.IsValid()) return false;
    const uint8_t* ref = src.Row(0);
    auto matchesRef = [&](const uint8_t* px) {
        return std::abs(static_cast<int>(px[0]) - static_cast<int>(ref[0])) <= tolerance &&
               std::abs(static_cast<int>(px[1]) - static_cast<int>(ref[1])) <= tolerance &&
               std::abs(static_cast<int>(px[2]) - static_cast<int>(ref[2])) <= tolerance;
    };

    uint32_t top = 0, bottom = src.height - 1, left = 0, right = src.width - 1;
    while (top < bottom) {
        const uint8_t* r = src.Row(top);
        bool all = true;
        for (uint32_t x = 0; x < src.width; ++x) { if (!matchesRef(r + x * 4)) { all = false; break; } }
        if (!all) break;
        ++top;
    }
    while (bottom > top) {
        const uint8_t* r = src.Row(bottom);
        bool all = true;
        for (uint32_t x = 0; x < src.width; ++x) { if (!matchesRef(r + x * 4)) { all = false; break; } }
        if (!all) break;
        --bottom;
    }
    while (left < right) {
        bool all = true;
        for (uint32_t y = top; y <= bottom; ++y) {
            if (!matchesRef(src.Row(y) + left * 4)) { all = false; break; }
        }
        if (!all) break;
        ++left;
    }
    while (right > left) {
        bool all = true;
        for (uint32_t y = top; y <= bottom; ++y) {
            if (!matchesRef(src.Row(y) + right * 4)) { all = false; break; }
        }
        if (!all) break;
        --right;
    }
    return Crop(src, { static_cast<int32_t>(left), static_cast<int32_t>(top),
                       static_cast<int32_t>(right - left + 1), static_cast<int32_t>(bottom - top + 1) }, dst);
}

bool ImageOps::Resize(const ImageBuffer& src, uint32_t newW, uint32_t newH,
                      ResampleFilter filter, ImageBuffer& dst) {
    if (!src.IsValid() || newW == 0 || newH == 0) return false;
    if (newW == src.width && newH == src.height) {
        dst = src.Clone();
        return dst.IsValid();
    }

    if (filter == ResampleFilter::Nearest) {
        if (!dst.Allocate(newW, newH, src.bpp, src.hasAlpha, src.formatName)) return false;
        for (uint32_t y = 0; y < newH; ++y) {
            uint32_t sy = static_cast<uint32_t>((static_cast<uint64_t>(y) * src.height) / newH);
            const uint32_t* sRow = reinterpret_cast<const uint32_t*>(src.Row(sy));
            uint32_t* dRow = reinterpret_cast<uint32_t*>(dst.Row(y));
            for (uint32_t x = 0; x < newW; ++x) {
                uint32_t sx = static_cast<uint32_t>((static_cast<uint64_t>(x) * src.width) / newW);
                dRow[x] = sRow[sx];
            }
        }
        return true;
    }

    // Separable horizontal -> intermediate -> vertical pass
    ImageBuffer tmp;
    if (!tmp.Allocate(newW, src.height, src.bpp, src.hasAlpha, src.formatName)) return false;
    if (!dst.Allocate(newW, newH, src.bpp, src.hasAlpha, src.formatName)) return false;

    double baseR = FilterRadius(filter);
    double dummyR = 0.0;

    // Horizontal weights
    double scaleX = static_cast<double>(newW) / src.width;
    double supportX = (scaleX < 1.0) ? (baseR / scaleX) : baseR;
    double invScaleX = (scaleX < 1.0) ? scaleX : 1.0;

    struct Tap { int idx; double w; };
    std::vector<std::vector<Tap>> xTaps(newW);
    for (uint32_t dx = 0; dx < newW; ++dx) {
        double center = (dx + 0.5) / scaleX - 0.5;
        int left = static_cast<int>(std::ceil(center - supportX));
        int right = static_cast<int>(std::floor(center + supportX));
        double sum = 0.0;
        for (int s = left; s <= right; ++s) {
            int cs = std::clamp(s, 0, static_cast<int>(src.width) - 1);
            double w = KernelWeight((center - s) * invScaleX, filter, dummyR);
            if (std::abs(w) > 1e-8) {
                xTaps[dx].push_back({ cs, w });
                sum += w;
            }
        }
        if (sum != 0.0) {
            for (auto& t : xTaps[dx]) t.w /= sum;
        } else {
            xTaps[dx].push_back({ std::clamp(static_cast<int>(center + 0.5), 0, static_cast<int>(src.width) - 1), 1.0 });
        }
    }

    const int32_t hMinRows = (static_cast<uint64_t>(newW) * src.height >= 32768ULL) ? 32 : (static_cast<int32_t>(src.height) + 1);
    ParallelFor(0, static_cast<int32_t>(src.height), hMinRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int32_t y = yBegin; y < yEnd; ++y) {
            const uint8_t* sRow = src.Row(static_cast<uint32_t>(y));
            uint8_t* dRow = tmp.Row(static_cast<uint32_t>(y));
            for (uint32_t dx = 0; dx < newW; ++dx) {
                double c0 = 0, c1 = 0, c2 = 0, c3 = 0;
                for (const auto& t : xTaps[dx]) {
                    const uint8_t* sp = sRow + t.idx * 4;
                    c0 += sp[0] * t.w;
                    c1 += sp[1] * t.w;
                    c2 += sp[2] * t.w;
                    c3 += sp[3] * t.w;
                }
                dRow[dx * 4 + 0] = ClampU8D(c0);
                dRow[dx * 4 + 1] = ClampU8D(c1);
                dRow[dx * 4 + 2] = ClampU8D(c2);
                dRow[dx * 4 + 3] = ClampU8D(c3);
            }
        }
    });

    // Vertical pass
    double scaleY = static_cast<double>(newH) / src.height;
    double supportY = (scaleY < 1.0) ? (baseR / scaleY) : baseR;
    double invScaleY = (scaleY < 1.0) ? scaleY : 1.0;

    const int32_t vMinRows = (static_cast<uint64_t>(newW) * newH >= 32768ULL) ? 32 : (static_cast<int32_t>(newH) + 1);
    ParallelFor(0, static_cast<int32_t>(newH), vMinRows, [&](int32_t yBegin, int32_t yEnd) {
        double localDummyR = 0.0;
        std::vector<Tap> yTaps;
        for (int32_t dy = yBegin; dy < yEnd; ++dy) {
            double center = (dy + 0.5) / scaleY - 0.5;
            int top = static_cast<int>(std::ceil(center - supportY));
            int bot = static_cast<int>(std::floor(center + supportY));
            yTaps.clear();
            double sum = 0.0;
            for (int s = top; s <= bot; ++s) {
                int cs = std::clamp(s, 0, static_cast<int>(src.height) - 1);
                double w = KernelWeight((center - s) * invScaleY, filter, localDummyR);
                if (std::abs(w) > 1e-8) {
                    yTaps.push_back({ cs, w });
                    sum += w;
                }
            }
            if (sum != 0.0) {
                for (auto& t : yTaps) t.w /= sum;
            } else {
                yTaps.push_back({ std::clamp(static_cast<int>(center + 0.5), 0, static_cast<int>(src.height) - 1), 1.0 });
            }

            uint8_t* dRow = dst.Row(static_cast<uint32_t>(dy));
            for (uint32_t x = 0; x < newW; ++x) {
                double c0 = 0, c1 = 0, c2 = 0, c3 = 0;
                for (const auto& t : yTaps) {
                    const uint8_t* sp = tmp.Row(static_cast<uint32_t>(t.idx)) + x * 4;
                    c0 += sp[0] * t.w;
                    c1 += sp[1] * t.w;
                    c2 += sp[2] * t.w;
                    c3 += sp[3] * t.w;
                }
                dRow[x * 4 + 0] = ClampU8D(c0);
                dRow[x * 4 + 1] = ClampU8D(c1);
                dRow[x * 4 + 2] = ClampU8D(c2);
                dRow[x * 4 + 3] = ClampU8D(c3);
            }
        }
    });
    return true;
}

bool ImageOps::CanvasSize(const ImageBuffer& src, int addLeft, int addTop,
                          int addRight, int addBottom, uint32_t bgRgb, ImageBuffer& dst) {
    if (!src.IsValid()) return false;
    int64_t nw = static_cast<int64_t>(src.width) + addLeft + addRight;
    int64_t nh = static_cast<int64_t>(src.height) + addTop + addBottom;
    if (nw <= 0 || nh <= 0 || nw > 32768 || nh > 32768) return false;
    if (!dst.Allocate(static_cast<uint32_t>(nw), static_cast<uint32_t>(nh), src.bpp, src.hasAlpha, src.formatName)) {
        return false;
    }
    FillSolidRgb(dst, bgRgb, 255);
    CompositeBgra(dst, src, addLeft, addTop, src.width, src.height, false);
    return true;
}

bool ImageOps::AddBorder(const ImageBuffer& src, int thickness, uint32_t borderRgb, ImageBuffer& dst) {
    if (thickness <= 0) {
        dst = src.Clone();
        return dst.IsValid();
    }
    return CanvasSize(src, thickness, thickness, thickness, thickness, borderRgb, dst);
}

void ImageOps::ToGrayscale(ImageBuffer& img, const PixelRect* region) {
    if (!img.IsValid()) return;
    PixelRect r = ResolveRegion(img, region);
    for (int32_t y = r.y; y < r.y + r.h; ++y) {
        uint8_t* row = img.Row(static_cast<uint32_t>(y));
        for (int32_t x = r.x; x < r.x + r.w; ++x) {
            uint8_t* p = row + x * 4;
            uint8_t gray = static_cast<uint8_t>((77 * p[2] + 150 * p[1] + 29 * p[0]) >> 8);
            p[0] = p[1] = p[2] = gray;
        }
    }
}

void ImageOps::InvertColors(ImageBuffer& img, const PixelRect* region) {
    if (!img.IsValid()) return;
    PixelRect r = ResolveRegion(img, region);
    for (int32_t y = r.y; y < r.y + r.h; ++y) {
        uint8_t* row = img.Row(static_cast<uint32_t>(y));
        for (int32_t x = r.x; x < r.x + r.w; ++x) {
            uint8_t* p = row + x * 4;
            p[0] = 255 - p[0];
            p[1] = 255 - p[1];
            p[2] = 255 - p[2];
        }
    }
}

void ImageOps::ApplyColorAdjust(ImageBuffer& img, const ColorAdjustParams& params, const PixelRect* region) {
    if (!img.IsValid()) return;
    PixelRect r = ResolveRegion(img, region);

    double contrastFactor = (259.0 * (params.contrast + 255.0)) / (255.0 * (259.0 - params.contrast));
    double invGamma = (params.gamma > 0.05) ? (1.0 / params.gamma) : 1.0;

    uint8_t gammaLut[256];
    for (int i = 0; i < 256; ++i) {
        double v = std::pow(i / 255.0, invGamma) * 255.0;
        gammaLut[i] = ClampU8D(v);
    }

    double satFactor = 1.0 + params.saturation / 128.0;
    const int32_t minRows = (static_cast<int64_t>(r.w) * r.h >= 65536) ? 32 : (r.h + 1);
    ParallelFor(r.y, r.y + r.h, minRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int32_t y = yBegin; y < yEnd; ++y) {
            uint8_t* row = img.Row(static_cast<uint32_t>(y));
            for (int32_t x = r.x; x < r.x + r.w; ++x) {
                uint8_t* p = row + x * 4;
                double b = gammaLut[p[0]] + params.brightness + params.blue;
                double g = gammaLut[p[1]] + params.brightness + params.green;
                double rr = gammaLut[p[2]] + params.brightness + params.red;

                if (params.contrast != 0) {
                    b = contrastFactor * (b - 128.0) + 128.0;
                    g = contrastFactor * (g - 128.0) + 128.0;
                    rr = contrastFactor * (rr - 128.0) + 128.0;
                }
                if (params.saturation != 0) {
                    double lum = 0.299 * rr + 0.587 * g + 0.114 * b;
                    rr = lum + (rr - lum) * satFactor;
                    g = lum + (g - lum) * satFactor;
                    b = lum + (b - lum) * satFactor;
                }
                p[0] = ClampU8D(b);
                p[1] = ClampU8D(g);
                p[2] = ClampU8D(rr);
            }
        }
    });
}

void ImageOps::AutoAdjustColors(ImageBuffer& img, const PixelRect* region) {
    if (!img.IsValid()) return;
    PixelRect r = ResolveRegion(img, region);
    uint32_t histB[256]{}, histG[256]{}, histR[256]{};
    uint64_t total = static_cast<uint64_t>(r.w) * r.h;
    if (total == 0) return;

    for (int32_t y = r.y; y < r.y + r.h; ++y) {
        const uint8_t* row = img.Row(static_cast<uint32_t>(y));
        for (int32_t x = r.x; x < r.x + r.w; ++x) {
            const uint8_t* p = row + x * 4;
            histB[p[0]]++; histG[p[1]]++; histR[p[2]]++;
        }
    }

    auto findBounds = [&](const uint32_t h[256], uint8_t& lo, uint8_t& hi) {
        uint64_t thresh = std::max<uint64_t>(1, total / 200); // 0.5% clip
        uint64_t acc = 0;
        lo = 0;
        for (int i = 0; i < 256; ++i) {
            acc += h[i];
            if (acc >= thresh) { lo = static_cast<uint8_t>(i); break; }
        }
        acc = 0;
        hi = 255;
        for (int i = 255; i >= 0; --i) {
            acc += h[i];
            if (acc >= thresh) { hi = static_cast<uint8_t>(i); break; }
        }
        if (hi <= lo) { lo = 0; hi = 255; }
    };

    uint8_t loB, hiB, loG, hiG, loR, hiR;
    findBounds(histB, loB, hiB);
    findBounds(histG, loG, hiG);
    findBounds(histR, loR, hiR);

    for (int32_t y = r.y; y < r.y + r.h; ++y) {
        uint8_t* row = img.Row(static_cast<uint32_t>(y));
        for (int32_t x = r.x; x < r.x + r.w; ++x) {
            uint8_t* p = row + x * 4;
            p[0] = ClampU8((p[0] - loB) * 255 / (hiB - loB));
            p[1] = ClampU8((p[1] - loG) * 255 / (hiG - loG));
            p[2] = ClampU8((p[2] - loR) * 255 / (hiR - loR));
        }
    }
}

void ImageOps::Sharpen(ImageBuffer& img, int amount, const PixelRect* region) {
    if (!img.IsValid() || amount <= 0) return;
    PixelRect r = ResolveRegion(img, region);
    ImageBuffer copy = img.Clone();
    if (!copy.IsValid()) return;

    double k = std::clamp(amount, 1, 100) / 32.0;
    const int32_t minRows = (static_cast<int64_t>(r.w) * r.h >= 32768) ? 32 : (r.h + 1);
    ParallelFor(r.y, r.y + r.h, minRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int32_t y = yBegin; y < yEnd; ++y) {
            int32_t ym = std::max(0, y - 1);
            int32_t yp = std::min(static_cast<int32_t>(img.height) - 1, y + 1);
            uint8_t* dRow = img.Row(static_cast<uint32_t>(y));
            const uint8_t* rM = copy.Row(static_cast<uint32_t>(ym));
            const uint8_t* r0 = copy.Row(static_cast<uint32_t>(y));
            const uint8_t* rP = copy.Row(static_cast<uint32_t>(yp));

            for (int32_t x = r.x; x < r.x + r.w; ++x) {
                int32_t xm = std::max(0, x - 1);
                int32_t xp = std::min(static_cast<int32_t>(img.width) - 1, x + 1);
                for (int c = 0; c < 3; ++c) {
                    int center = r0[x * 4 + c];
                    double blur = (rM[x * 4 + c] + rP[x * 4 + c] + r0[xm * 4 + c] + r0[xp * 4 + c]) * 0.25;
                    dRow[x * 4 + c] = ClampU8D(center + k * (center - blur));
                }
            }
        }
    });
}

void ImageOps::Blur(ImageBuffer& img, int radius, const PixelRect* region) {
    if (!img.IsValid() || radius <= 0) return;
    radius = std::clamp(radius, 1, 16);
    PixelRect r = ResolveRegion(img, region);
    ImageBuffer copy = img.Clone();
    if (!copy.IsValid()) return;

    const int32_t minRows = (static_cast<int64_t>(r.w) * r.h >= 16384) ? 16 : (r.h + 1);
    ParallelFor(r.y, r.y + r.h, minRows, [&](int32_t yBegin, int32_t yEnd) {
        for (int32_t y = yBegin; y < yEnd; ++y) {
            uint8_t* dRow = img.Row(static_cast<uint32_t>(y));
            for (int32_t x = r.x; x < r.x + r.w; ++x) {
                int s0 = 0, s1 = 0, s2 = 0, cnt = 0;
                int y0 = std::max(0, y - radius), y1 = std::min(static_cast<int>(img.height) - 1, y + radius);
                int x0 = std::max(0, x - radius), x1 = std::min(static_cast<int>(img.width) - 1, x + radius);
                for (int yy = y0; yy <= y1; ++yy) {
                    const uint8_t* sr = copy.Row(static_cast<uint32_t>(yy));
                    for (int xx = x0; xx <= x1; ++xx) {
                        s0 += sr[xx * 4 + 0];
                        s1 += sr[xx * 4 + 1];
                        s2 += sr[xx * 4 + 2];
                        ++cnt;
                    }
                }
                dRow[x * 4 + 0] = static_cast<uint8_t>(s0 / cnt);
                dRow[x * 4 + 1] = static_cast<uint8_t>(s1 / cnt);
                dRow[x * 4 + 2] = static_cast<uint8_t>(s2 / cnt);
            }
        }
    });
}

void ImageOps::RedEyeReduction(ImageBuffer& img, const PixelRect& selection) {
    if (!img.IsValid()) return;
    PixelRect r = ResolveRegion(img, &selection);
    for (int32_t y = r.y; y < r.y + r.h; ++y) {
        uint8_t* row = img.Row(static_cast<uint32_t>(y));
        for (int32_t x = r.x; x < r.x + r.w; ++x) {
            uint8_t* p = row + x * 4;
            int b = p[0], g = p[1], red = p[2];
            double redIntensity = static_cast<double>(red) / std::max(1, (g + b) / 2);
            if (redIntensity > 1.5 && red > 60) {
                p[2] = static_cast<uint8_t>((g + b) / 2);
            }
        }
    }
}

bool ImageOps::DrawTextOverlay(ImageBuffer& img, const std::wstring& text, const PixelRect& rect,
                               const std::wstring& fontName, int fontSize, bool bold, bool italic,
                               uint32_t textRgb, bool transparentBg, uint32_t bgRgb) {
    if (!img.IsValid() || text.empty()) return false;
    PixelRect r = ResolveRegion(img, rect.IsEmpty() ? nullptr : &rect);
    if (r.IsEmpty()) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = r.w;
    bmi.bmiHeader.biHeight = -r.h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* dibBits = nullptr;
    HDC memDc = CreateCompatibleDC(nullptr);
    HBITMAP hBmp = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
    if (!hBmp || !dibBits) {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(memDc);
        return false;
    }

    HGDIOBJ oldBmp = SelectObject(memDc, hBmp);

    // Copy target region into DIB so text anti-aliasing blends cleanly onto existing pixels
    uint8_t* bits = static_cast<uint8_t*>(dibBits);
    for (int32_t y = 0; y < r.h; ++y) {
        std::memcpy(bits + static_cast<size_t>(y) * r.w * 4,
                    img.Row(static_cast<uint32_t>(r.y + y)) + static_cast<size_t>(r.x) * 4,
                    static_cast<size_t>(r.w) * 4);
    }

    if (!transparentBg) {
        HBRUSH br = CreateSolidBrush(RGB((bgRgb >> 16) & 0xFF, (bgRgb >> 8) & 0xFF, bgRgb & 0xFF));
        RECT fillRc{ 0, 0, r.w, r.h };
        FillRect(memDc, &fillRc, br);
        DeleteObject(br);
    }

    HFONT font = CreateFontW(-fontSize, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                             italic ? TRUE : FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                             fontName.empty() ? L"Segoe UI" : fontName.c_str());
    HGDIOBJ oldFont = SelectObject(memDc, font);
    SetBkMode(memDc, TRANSPARENT);
    SetTextColor(memDc, RGB((textRgb >> 16) & 0xFF, (textRgb >> 8) & 0xFF, textRgb & 0xFF));
    RECT drawRc{ 4, 4, r.w - 4, r.h - 4 };
    DrawTextW(memDc, text.c_str(), static_cast<int>(text.size()), &drawRc, DT_LEFT | DT_TOP | DT_WORDBREAK);

    SelectObject(memDc, oldFont);
    DeleteObject(font);
    GdiFlush();

    for (int32_t y = 0; y < r.h; ++y) {
        const uint8_t* sRow = bits + static_cast<size_t>(y) * r.w * 4;
        uint8_t* dRow = img.Row(static_cast<uint32_t>(r.y + y)) + static_cast<size_t>(r.x) * 4;
        for (int32_t x = 0; x < r.w; ++x) {
            dRow[x * 4 + 0] = sRow[x * 4 + 0];
            dRow[x * 4 + 1] = sRow[x * 4 + 1];
            dRow[x * 4 + 2] = sRow[x * 4 + 2];
            dRow[x * 4 + 3] = 255;
        }
    }

    SelectObject(memDc, oldBmp);
    DeleteObject(hBmp);
    DeleteDC(memDc);
    return true;
}

void ImageOps::CompositeBgra(ImageBuffer& dst, const ImageBuffer& src,
                             int32_t dstX, int32_t dstY,
                             uint32_t dstW, uint32_t dstH,
                             bool blendAlpha) {
    if (!dst.IsValid() || !src.IsValid() || dstW == 0 || dstH == 0) return;

    int32_t xStart = std::max<int32_t>(0, dstX);
    int32_t yStart = std::max<int32_t>(0, dstY);
    int32_t xEnd = std::min<int32_t>(static_cast<int32_t>(dst.width), dstX + static_cast<int32_t>(dstW));
    int32_t yEnd = std::min<int32_t>(static_cast<int32_t>(dst.height), dstY + static_cast<int32_t>(dstH));
    if (xStart >= xEnd || yStart >= yEnd) return;

    // Exact 1:1 native pixel composite path (zero resampling!)
    if (dstW == src.width && dstH == src.height) {
        for (int32_t y = yStart; y < yEnd; ++y) {
            uint32_t sy = static_cast<uint32_t>(y - dstY);
            const uint8_t* sRow = src.Row(sy);
            uint8_t* dRow = dst.Row(static_cast<uint32_t>(y));
            if (!blendAlpha) {
                uint32_t sx0 = static_cast<uint32_t>(xStart - dstX);
                std::memcpy(dRow + static_cast<size_t>(xStart) * 4,
                            sRow + static_cast<size_t>(sx0) * 4,
                            static_cast<size_t>(xEnd - xStart) * 4);
            } else {
                for (int32_t x = xStart; x < xEnd; ++x) {
                    const uint8_t* sp = sRow + static_cast<size_t>(x - dstX) * 4;
                    uint8_t* dp = dRow + static_cast<size_t>(x) * 4;
                    uint8_t a = sp[3];
                    if (a == 255) {
                        dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
                    } else if (a > 0) {
                        uint32_t inv = 255 - a;
                        dp[0] = static_cast<uint8_t>((sp[0] * a + dp[0] * inv) / 255);
                        dp[1] = static_cast<uint8_t>((sp[1] * a + dp[1] * inv) / 255);
                        dp[2] = static_cast<uint8_t>((sp[2] * a + dp[2] * inv) / 255);
                        dp[3] = static_cast<uint8_t>(std::min<uint32_t>(255, a + (dp[3] * inv) / 255));
                    }
                }
            }
        }
        return;
    }

    // Resampled composite when pasting into a differently sized selection rectangle
    ImageBuffer resampled;
    if (!Resize(src, dstW, dstH, ResampleFilter::Bilinear, resampled)) return;
    CompositeBgra(dst, resampled, dstX, dstY, dstW, dstH, blendAlpha);
}

bool ImageOps::CreateNew(uint32_t w, uint32_t h, uint32_t fillRgb, bool withAlpha, ImageBuffer& dst) {
    if (!dst.Allocate(w, h, withAlpha ? 32 : 24, withAlpha, L"New")) return false;
    FillSolidRgb(dst, fillRgb, withAlpha ? 0 : 255);
    return true;
}

void ImageOps::ComputeHistogram(const ImageBuffer& img, uint32_t r[256], uint32_t g[256],
                                uint32_t b[256], uint32_t lum[256]) {
    std::memset(r, 0, 256 * sizeof(uint32_t));
    std::memset(g, 0, 256 * sizeof(uint32_t));
    std::memset(b, 0, 256 * sizeof(uint32_t));
    std::memset(lum, 0, 256 * sizeof(uint32_t));
    if (!img.IsValid()) return;

    for (uint32_t y = 0; y < img.height; ++y) {
        const uint8_t* row = img.Row(y);
        for (uint32_t x = 0; x < img.width; ++x) {
            const uint8_t* p = row + x * 4;
            b[p[0]]++;
            g[p[1]]++;
            r[p[2]]++;
            uint8_t l = static_cast<uint8_t>((77 * p[2] + 150 * p[1] + 29 * p[0]) >> 8);
            lum[l]++;
        }
    }
}

} // namespace pixpeek
