#pragma once

#include "PixPeekTypes.h"
#include <cstdint>
#include <functional>
#include <vector>
#include <windows.h>

namespace pixpeek {

enum class ResampleFilter : int {
    Nearest = 0,
    Bilinear = 1,
    Hermite = 2,
    Triangle = 3,
    Mitchell = 4,
    Bell = 5,
    BSpline = 6,
    Lanczos = 7
};

struct ColorAdjustParams {
    int brightness = 0;   // -255 .. +255
    int contrast = 0;     // -127 .. +127
    double gamma = 1.0;   // 0.10 .. 6.99
    int saturation = 0;   // -255 .. +255
    int red = 0;          // -255 .. +255
    int green = 0;        // -255 .. +255
    int blue = 0;         // -255 .. +255
};

class UndoStack {
public:
    void SetMaxSteps(int steps) noexcept { maxSteps_ = steps < 0 ? 0 : (steps > 50 ? 50 : steps); }
    int MaxSteps() const noexcept { return maxSteps_; }
    void SetMaxBytes(size_t bytes) noexcept { maxBytes_ = bytes; }

    void Clear() noexcept;
    bool CanUndo() const noexcept { return !undo_.empty(); }
    size_t TotalBytes() const noexcept;

    // Pushes region-scoped snapshot before mutating rect in current image
    void PushRegion(const ImageBuffer& beforeImg, const PixelRect& rect);
    // Pushes full-image snapshot before size-changing operations (crop, resize)
    void PushFull(const ImageBuffer& beforeImg);

    bool Undo(ImageBuffer& currentImg);

private:
    struct Entry {
        bool isFull = false;
        PixelRect region;
        ImageBuffer snapshot; // VirtualAlloc-backed for large snapshots
    };

    void EvictToBudget() noexcept;

    int maxSteps_ = 20;
    size_t maxBytes_ = 256ull * 1024 * 1024;
    std::vector<Entry> undo_;
};

class ImageOps {
public:
    static bool Rotate90CW(const ImageBuffer& src, ImageBuffer& dst);
    static bool Rotate90CCW(const ImageBuffer& src, ImageBuffer& dst);
    static bool Rotate180(const ImageBuffer& src, ImageBuffer& dst);
    static bool FineRotate(const ImageBuffer& src, double angleDeg, uint32_t bgRgb, ImageBuffer& dst);

    static void FlipHorizontal(ImageBuffer& img);
    static void FlipVertical(ImageBuffer& img);

    static bool Crop(const ImageBuffer& src, const PixelRect& rect, ImageBuffer& dst);
    static bool AutoCropBorders(const ImageBuffer& src, int tolerance, ImageBuffer& dst);

    static bool Resize(const ImageBuffer& src, uint32_t newW, uint32_t newH,
                       ResampleFilter filter, ImageBuffer& dst);

    static bool CanvasSize(const ImageBuffer& src, int addLeft, int addTop,
                           int addRight, int addBottom, uint32_t bgRgb, ImageBuffer& dst);
    static bool AddBorder(const ImageBuffer& src, int thickness, uint32_t borderRgb, ImageBuffer& dst);

    static void ToGrayscale(ImageBuffer& img, const PixelRect* region = nullptr);
    static void InvertColors(ImageBuffer& img, const PixelRect* region = nullptr);
    static void ApplyColorAdjust(ImageBuffer& img, const ColorAdjustParams& params, const PixelRect* region = nullptr);
    static void AutoAdjustColors(ImageBuffer& img, const PixelRect* region = nullptr);
    static void Sharpen(ImageBuffer& img, int amount = 32, const PixelRect* region = nullptr);
    static void Blur(ImageBuffer& img, int radius = 2, const PixelRect* region = nullptr);
    static void RedEyeReduction(ImageBuffer& img, const PixelRect& selection);

    static bool DrawTextOverlay(ImageBuffer& img, const std::wstring& text, const PixelRect& rect,
                                const std::wstring& fontName, int fontSize, bool bold, bool italic,
                                uint32_t textRgb, bool transparentBg, uint32_t bgRgb);

    // Exact 1:1 native pixel composite (or resampled composite when dstW/dstH differ)
    static void CompositeBgra(ImageBuffer& dst, const ImageBuffer& src,
                              int32_t dstX, int32_t dstY,
                              uint32_t dstW, uint32_t dstH,
                              bool blendAlpha = true);

    static bool CreateNew(uint32_t w, uint32_t h, uint32_t fillRgb, bool withAlpha, ImageBuffer& dst);
    static void ComputeHistogram(const ImageBuffer& img, uint32_t r[256], uint32_t g[256],
                                 uint32_t b[256], uint32_t lum[256]);
};

// Russian modal editor dialogs (implemented in src/editor/EditorDialogs.cpp)
bool ShowResizeDialog(HWND parent, uint32_t curW, uint32_t curH,
                      uint32_t& outW, uint32_t& outH, ResampleFilter& outFilter);
bool ShowColorAdjustDialog(HWND parent, const ImageBuffer& previewSrc,
                           ColorAdjustParams& inOutParams,
                           std::function<void(const ColorAdjustParams&)> onPreview = nullptr);
bool ShowFineRotateDialog(HWND parent, double& outAngleDeg, uint32_t& outBgRgb);
bool ShowCanvasSizeDialog(HWND parent, uint32_t curW, uint32_t curH,
                          int& addL, int& addT, int& addR, int& addB, uint32_t& outBgRgb);
bool ShowBorderDialog(HWND parent, int& outThickness, uint32_t& outColorRgb);
bool ShowInsertTextDialog(HWND parent, std::wstring& outText, std::wstring& outFont,
                          int& outSize, bool& outBold, bool& outItalic,
                          uint32_t& outTextRgb, bool& outTransp, uint32_t& outBgRgb);
void ShowHistogramDialog(HWND parent, const ImageBuffer& img);
bool ShowNewImageDialog(HWND parent, uint32_t& outW, uint32_t& outH, uint32_t& outBgRgb);
bool ShowCustomSelectionDialog(HWND parent, uint32_t imgW, uint32_t imgH, PixelRect& inOutRect);
bool ShowExtractFramesDialog(HWND parent, const std::wstring& srcPath, const AnimatedSequence& seq);

} // namespace pixpeek
