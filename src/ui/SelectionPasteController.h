#pragma once

#include "EditorApi.h"
#include "PixPeekTypes.h"
#include <windows.h>

namespace pixpeek {

enum class OverlayMode {
    None = 0,
    Selection = 1,
    FloatingPaste = 2
};

struct FloatingPasteState {
    ImageBuffer clipNative; // Immutable exact clipboard BGRA pixels (clipW x clipH)
    int32_t imageX = 0;     // Native image-space X
    int32_t imageY = 0;     // Native image-space Y
    uint32_t commitW = 0;   // Native image-space target width
    uint32_t commitH = 0;   // Native image-space target height
    bool isNative1to1 = true;

    PixelRect Rect() const noexcept {
        return { imageX, imageY, static_cast<int32_t>(commitW), static_cast<int32_t>(commitH) };
    }
};

// Manages both R2.1 (arrow keys move active selection/pasted preview by 1px / Shift+Arrow 10px
// even when zoomed/larger than viewport; Esc cancels; 2nd Ctrl+V or outside click commits;
// Ctrl+Z undoes) and R2.2 (toolbar button spawns 1:1 native pixel preview scaled to canvas zoom).
class SelectionPasteController {
public:
    OverlayMode Mode() const noexcept { return mode_; }
    bool HasSelection() const noexcept { return mode_ == OverlayMode::Selection && !selRect_.IsEmpty(); }
    bool HasFloatingPaste() const noexcept { return mode_ == OverlayMode::FloatingPaste && paste_.clipNative.IsValid(); }
    bool HasActiveOverlay() const noexcept { return HasSelection() || HasFloatingPaste(); }

    const PixelRect& SelectionRect() const noexcept { return selRect_; }
    const FloatingPasteState& FloatingPaste() const noexcept { return paste_; }

    void ClearAll() noexcept;
    void SetSelection(const PixelRect& rect, uint32_t imgW, uint32_t imgH) noexcept;
    void MoveSelectionBy(int32_t dx, int32_t dy, uint32_t imgW, uint32_t imgH) noexcept;
    void ResizeSelectionBy(int32_t dw, int32_t dh, uint32_t imgW, uint32_t imgH) noexcept;

    // Reads clipboard image (PNG / CF_DIBV5 / CF_DIB) into ImageBuffer (32bpp BGRA)
    static bool ReadClipboardImage(HWND owner, ImageBuffer& outImg);
    static bool WriteClipboardImage(HWND owner, const ImageBuffer& img);
    static bool ClipboardHasImage();

    // R2.1: Standard Ctrl+V behavior (fits into active selection if present, else spawns 1:1 preview)
    bool BeginPasteFromClipboard(HWND owner, uint32_t imgW, uint32_t imgH,
                                 int32_t centerImgX, int32_t centerImgY);

    // R2.2: Dedicated 1:1 native pixel preview (ignores any selection box, spawns exact clipW x clipH)
    bool BeginNative1to1PasteFromClipboard(HWND owner, uint32_t imgW, uint32_t imgH,
                                           int32_t centerImgX, int32_t centerImgY);

    // Spawns from an already decoded buffer (helpful for automated tests / /clippaste)
    bool BeginPasteFromBuffer(ImageBuffer&& clip, bool forceNative1to1,
                              uint32_t imgW, uint32_t imgH,
                              int32_t centerImgX, int32_t centerImgY);

    // Floating object at an explicit native position (used by the Text tool: live, movable text)
    bool BeginFloatingAt(ImageBuffer&& content, int32_t imgX, int32_t imgY, int32_t imgW, int32_t imgH);
    // Swap the floating pixels (re-rendered text) keeping it floating; resets to native 1:1 size
    bool ReplaceFloatingContent(ImageBuffer&& content, int32_t imgX, int32_t imgY, int32_t imgW, int32_t imgH);

    void MoveFloatingPasteBy(int32_t dx, int32_t dy, int32_t imgW, int32_t imgH) noexcept;
    void SetFloatingPastePos(int32_t imgX, int32_t imgY, int32_t imgW, int32_t imgH) noexcept;
    void SetFloatingPasteRect(const PixelRect& rect, int32_t imgW, int32_t imgH) noexcept;

    // Commits FloatingPaste onto target image, pushing region-scoped Undo entry onto undoStack
    bool CommitFloatingPaste(ImageBuffer& targetImg, UndoStack& undoStack);

    // Cancels FloatingPaste or clears Selection (called on Esc)
    bool HandleEscape() noexcept;

    // Handles Arrow / Shift+Arrow / Ctrl+Arrow before viewport scrolling or file navigation!
    // Returns true if key was consumed.
    bool HandleNavigationKey(UINT vk, bool shiftDown, bool ctrlDown, bool altDown,
                             uint32_t imgW, uint32_t imgH);

private:
    OverlayMode mode_ = OverlayMode::None;
    PixelRect selRect_{};
    FloatingPasteState paste_{};
};

} // namespace pixpeek
