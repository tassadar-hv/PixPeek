#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include <windows.h>

namespace pixpeek {

// Buffers >= 256 KB use VirtualAlloc/VirtualFree so closing windows returns
// committed pages immediately to the OS kernel rather than retaining CRT heap arenas.
class VirtualBuffer {
public:
    static constexpr size_t kVirtualAllocThreshold = 256 * 1024;

    VirtualBuffer() = default;
    ~VirtualBuffer() { Reset(); }

    VirtualBuffer(const VirtualBuffer&) = delete;
    VirtualBuffer& operator=(const VirtualBuffer&) = delete;

    VirtualBuffer(VirtualBuffer&& other) noexcept
        : data_(other.data_), size_(other.size_), isVirtual_(other.isVirtual_) {
        other.data_ = nullptr;
        other.size_ = 0;
        other.isVirtual_ = false;
    }

    VirtualBuffer& operator=(VirtualBuffer&& other) noexcept {
        if (this != &other) {
            Reset();
            data_ = other.data_;
            size_ = other.size_;
            isVirtual_ = other.isVirtual_;
            other.data_ = nullptr;
            other.size_ = 0;
            other.isVirtual_ = false;
        }
        return *this;
    }

    bool Allocate(size_t bytes) {
        Reset();
        if (bytes == 0) return true;
        if (bytes >= kVirtualAllocThreshold) {
            void* p = VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!p) return false;
            data_ = static_cast<uint8_t*>(p);
            size_ = bytes;
            isVirtual_ = true;
            return true;
        }
        void* p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes);
        if (!p) return false;
        data_ = static_cast<uint8_t*>(p);
        size_ = bytes;
        isVirtual_ = false;
        return true;
    }

    void Reset() noexcept {
        if (data_) {
            if (isVirtual_) {
                VirtualFree(data_, 0, MEM_RELEASE);
            } else {
                HeapFree(GetProcessHeap(), 0, data_);
            }
        }
        data_ = nullptr;
        size_ = 0;
        isVirtual_ = false;
    }

    VirtualBuffer Clone() const {
        VirtualBuffer copy;
        if (size_ > 0 && data_) {
            if (copy.Allocate(size_)) {
                std::memcpy(copy.data_, data_, size_);
            }
        }
        return copy;
    }

    uint8_t* Data() noexcept { return data_; }
    const uint8_t* Data() const noexcept { return data_; }
    size_t Size() const noexcept { return size_; }
    bool IsVirtual() const noexcept { return isVirtual_; }

private:
    uint8_t* data_ = nullptr;
    size_t size_ = 0;
    bool isVirtual_ = false;
};

struct PixelRect {
    int32_t x = 0;
    int32_t y = 0;
    int32_t w = 0;
    int32_t h = 0;

    bool IsEmpty() const noexcept { return w <= 0 || h <= 0; }

    PixelRect Normalized() const noexcept {
        PixelRect r = *this;
        if (r.w < 0) { r.x += r.w; r.w = -r.w; }
        if (r.h < 0) { r.y += r.h; r.h = -r.h; }
        return r;
    }

    PixelRect ClampedTo(int32_t maxW, int32_t maxH) const noexcept {
        PixelRect r = Normalized();
        if (maxW <= 0 || maxH <= 0) return {};
        if (r.x < 0) { r.w += r.x; r.x = 0; }
        if (r.y < 0) { r.h += r.y; r.y = 0; }
        if (r.x + r.w > maxW) r.w = maxW - r.x;
        if (r.y + r.h > maxH) r.h = maxH - r.y;
        if (r.w < 0) r.w = 0;
        if (r.h < 0) r.h = 0;
        return r;
    }
};

struct ImageBuffer {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t strideBytes = 0;
    uint16_t bpp = 32;
    bool hasAlpha = false;
    std::wstring formatName;
    VirtualBuffer buffer; // Always 32bpp BGRA (B, G, R, A) top-down

    bool IsValid() const noexcept {
        return width > 0 && height > 0 && strideBytes >= width * 4 && buffer.Data() != nullptr;
    }

    bool Allocate(uint32_t w, uint32_t h, uint16_t originalBpp = 32, bool alpha = false,
                  std::wstring fmt = L"") {
        if (w == 0 || h == 0) {
            Reset();
            return false;
        }
        uint64_t stride64 = static_cast<uint64_t>(w) * 4ULL;
        uint64_t total64 = stride64 * static_cast<uint64_t>(h);
        if (stride64 > 0xFFFFFFFFULL || total64 > static_cast<uint64_t>(SIZE_MAX)) {
            return false;
        }
        if (!buffer.Allocate(static_cast<size_t>(total64))) {
            Reset();
            return false;
        }
        width = w;
        height = h;
        strideBytes = static_cast<uint32_t>(stride64);
        bpp = originalBpp;
        hasAlpha = alpha;
        formatName = std::move(fmt);
        return true;
    }

    void Reset() noexcept {
        width = 0;
        height = 0;
        strideBytes = 0;
        bpp = 32;
        hasAlpha = false;
        formatName.clear();
        buffer.Reset();
    }

    ImageBuffer Clone() const {
        ImageBuffer copy;
        copy.width = width;
        copy.height = height;
        copy.strideBytes = strideBytes;
        copy.bpp = bpp;
        copy.hasAlpha = hasAlpha;
        copy.formatName = formatName;
        copy.buffer = buffer.Clone();
        return copy;
    }

    uint8_t* Pixels() noexcept { return buffer.Data(); }
    const uint8_t* Pixels() const noexcept { return buffer.Data(); }
    uint8_t* Row(uint32_t y) noexcept {
        return buffer.Data() + static_cast<size_t>(y) * strideBytes;
    }
    const uint8_t* Row(uint32_t y) const noexcept {
        return buffer.Data() + static_cast<size_t>(y) * strideBytes;
    }
};

struct ImageMetadata {
    uint32_t width = 0;
    uint32_t height = 0;
    uint16_t bpp = 24;
    uint64_t fileSize = 0;
    double dpiX = 96.0;
    double dpiY = 96.0;
    uint16_t orientation = 1; // EXIF orientation 1..8
    bool hasExif = false;
    std::wstring formatDesc;
    std::wstring compressionDesc;
    std::wstring cameraMake;
    std::wstring cameraModel;
    std::wstring dateTaken;
    std::wstring exposureTime;
    std::wstring fNumber;
    std::wstring isoSpeed;
    std::wstring focalLength;
    std::wstring comment;
    uint64_t exifDateSortKey = 0;
};

struct AnimatedSequence {
    std::vector<ImageBuffer> frames;
    std::vector<uint32_t> delaysMs; // per-frame delay in milliseconds
    uint32_t loopCount = 0;         // 0 = infinite loop
    bool isAnimated = false;
    bool isMultipage = false;
    uint32_t totalPages = 1;
    uint32_t activePage = 0;
    bool orientationApplied = false; // EXIF orientation already baked into frames[0]
    ImageMetadata metadata;

    bool IsValid() const noexcept {
        return !frames.empty() && frames[0].IsValid();
    }

    void Clear() noexcept {
        frames.clear();
        delaysMs.clear();
        loopCount = 0;
        isAnimated = false;
        isMultipage = false;
        totalPages = 1;
        activePage = 0;
        orientationApplied = false;
    }
};

enum class SortOrder : int {
    Name = 0,
    Natural = 1,
    Date = 2,
    ExifDate = 3,
    Size = 4,
    Extension = 5,
    NoSort = 6
};

// Window display/fit modes
enum class FitMode : int {
    FitWindowToImage1to1 = 0, // Shift+O
    FitAllToWindow = 1,       // Shift+W
    FitBigToWindow = 2,
    FitWidthToWindow = 3,
    FitHeightToWindow = 4,
    FitSmallToWindow = 5,
    FitAllToDesktop = 6,      // F
    FitBigToDesktop = 7,      // Default (Shift+F)
    FitWidthToDesktop = 8,
    FitHeightToDesktop = 9,
    FitSmallToDesktop = 10,
    NoFit = 11
};

// Fullscreen fit modes (keys 1..7)
enum class FullscreenFitMode : int {
    Original1to1 = 1,
    FitBigOnly = 2,
    FitAll = 3,
    Stretch = 4,
    FitWidth = 5,
    FitHeight = 6,
    FitSmallSide = 7
};

enum class AlphaMode : int {
    Checkerboard = 0,
    BlendBgColor = 1,
    IgnoreAlpha = 2
};

} // namespace pixpeek
