#include "EditorApi.h"
#include <algorithm>
#include <cstring>

namespace pixpeek {

namespace {

ImageBuffer ExtractRegion(const ImageBuffer& img, const PixelRect& rect) {
    ImageBuffer sub;
    if (!img.IsValid()) return sub;
    PixelRect r = rect.ClampedTo(static_cast<int32_t>(img.width), static_cast<int32_t>(img.height));
    if (r.IsEmpty()) return sub;
    if (!sub.Allocate(static_cast<uint32_t>(r.w), static_cast<uint32_t>(r.h), img.bpp, img.hasAlpha, img.formatName)) {
        return sub;
    }
    for (int32_t y = 0; y < r.h; ++y) {
        std::memcpy(sub.Row(static_cast<uint32_t>(y)),
                    img.Row(static_cast<uint32_t>(r.y + y)) + static_cast<size_t>(r.x) * 4,
                    static_cast<size_t>(r.w) * 4);
    }
    return sub;
}

void BlitRegion(ImageBuffer& dst, const PixelRect& rect, const ImageBuffer& patch) {
    if (!dst.IsValid() || !patch.IsValid()) return;
    int32_t copyW = std::min<int32_t>(rect.w, static_cast<int32_t>(patch.width));
    int32_t copyH = std::min<int32_t>(rect.h, static_cast<int32_t>(patch.height));
    for (int32_t y = 0; y < copyH; ++y) {
        int32_t dy = rect.y + y;
        if (dy < 0 || dy >= static_cast<int32_t>(dst.height)) continue;
        std::memcpy(dst.Row(static_cast<uint32_t>(dy)) + static_cast<size_t>(rect.x) * 4,
                    patch.Row(static_cast<uint32_t>(y)),
                    static_cast<size_t>(copyW) * 4);
    }
}

} // namespace

void UndoStack::Clear() noexcept {
    undo_.clear();
}

size_t UndoStack::TotalBytes() const noexcept {
    size_t total = 0;
    for (const auto& e : undo_) total += e.snapshot.buffer.Size();
    return total;
}

void UndoStack::EvictToBudget() noexcept {
    while (static_cast<int>(undo_.size()) > maxSteps_) {
        undo_.erase(undo_.begin());
    }
    while (undo_.size() > 1 && TotalBytes() > maxBytes_) {
        undo_.erase(undo_.begin());
    }
}

void UndoStack::PushRegion(const ImageBuffer& beforeImg, const PixelRect& rect) {
    if (maxSteps_ <= 0 || !beforeImg.IsValid()) return;
    PixelRect r = rect.ClampedTo(static_cast<int32_t>(beforeImg.width),
                                 static_cast<int32_t>(beforeImg.height));
    if (r.IsEmpty()) return;

    ImageBuffer patch = ExtractRegion(beforeImg, r);
    if (!patch.IsValid()) return;

    Entry e;
    e.isFull = false;
    e.region = r;
    e.snapshot = std::move(patch);
    undo_.push_back(std::move(e));
    EvictToBudget();
}

void UndoStack::PushFull(const ImageBuffer& beforeImg) {
    if (maxSteps_ <= 0 || !beforeImg.IsValid()) return;
    ImageBuffer snap = beforeImg.Clone();
    if (!snap.IsValid()) return;

    Entry e;
    e.isFull = true;
    e.snapshot = std::move(snap);
    undo_.push_back(std::move(e));
    EvictToBudget();
}

bool UndoStack::Undo(ImageBuffer& currentImg) {
    if (undo_.empty() || !currentImg.IsValid()) return false;
    Entry e = std::move(undo_.back());
    undo_.pop_back();

    if (e.isFull) {
        currentImg = std::move(e.snapshot);
    } else {
        BlitRegion(currentImg, e.region, e.snapshot);
    }
    return true;
}

} // namespace pixpeek
