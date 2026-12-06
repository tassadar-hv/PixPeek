#pragma once

#include "IniConfig.h"
#include "PaintTools.h"
#include "PixPeekTypes.h"
#include "SelectionPasteController.h"
#include <functional>
#include <windows.h>

namespace pixpeek {

class ImageCanvas {
public:
    using Callback = std::function<void()>;
    using WheelBrowseCallback = std::function<void(int dir)>; // -1 prev, +1 next
    using PixelHoverCallback = std::function<void(int imgX, int imgY, uint32_t bgra, bool valid)>;
    using TextPlaceCallback = std::function<void(int32_t imgX, int32_t imgY)>;
    using PaintLayerEditedCallback = std::function<void(PaintLayerSnapshot&&)>;

    ImageCanvas() = default;
    ~ImageCanvas();

    bool Create(HWND parent, HINSTANCE hInst, int controlId,
                SelectionPasteController* overlay, const AppSettings* settings);
    HWND Hwnd() const noexcept { return hwnd_; }
    void SetSettings(const AppSettings* settings) noexcept { settings_ = settings; }
    void SetPaintContext(PaintState* paintState, ImageBuffer* paintLayer, UndoStack* undoStack) noexcept {
        paintState_ = paintState;
        paintLayer_ = paintLayer;
        undoStack_ = undoStack;
    }

    // Attaches current image pointer (owned by ViewerWindow)
    void SetImage(ImageBuffer* img, bool resetView = true);
    void SetFullscreen(bool fs) noexcept;
    bool IsFullscreen() const noexcept { return isFullscreen_; }
    void SetFullscreenOverlayText(const std::wstring& text);

    // Fit & Zoom controls
    void ApplyFitMode(FitMode mode, bool allowResizeParent = false);
    void ApplyFullscreenFitMode(FullscreenFitMode mode);
    void SetZoom(double newZoom, int anchorClientX = -1, int anchorClientY = -1);
    void ZoomIn(int anchorClientX = -1, int anchorClientY = -1);
    void ZoomOut(int anchorClientX = -1, int anchorClientY = -1);
    void Zoom100();
    double Zoom() const noexcept { return zoom_; }
    int ZoomPercent() const noexcept { return static_cast<int>(zoom_ * 100.0 + 0.5); }

    bool LockZoom() const noexcept { return lockZoom_; }
    void SetLockZoom(bool v) noexcept { lockZoom_ = v; }
    bool LockScroll() const noexcept { return lockScroll_; }
    void SetLockScroll(bool v) noexcept { lockScroll_ = v; }
    bool IsDragging() const noexcept { return dragMode_ != DragMode::None; }

    void ScrollBy(int dx, int dy);
    void ScrollToCorner(int numpadKey1to9);
    void GetScrollOffsets(int& outX, int& outY) const noexcept { outX = scrollX_; outY = scrollY_; }
    void SetScrollOffsets(int x, int y);
    bool HasHorzScroll() const noexcept { return hasHScroll_; }
    bool HasVertScroll() const noexcept { return hasVScroll_; }

    // Coordinate conversions
    void ImageRectToClient(const PixelRect& r, RECT& outRc) const noexcept;
    void ClientToImage(int cx, int cy, int32_t& outIx, int32_t& outIy) const noexcept;
    void GetViewportCenterImageCoord(int32_t& outIx, int32_t& outIy) const noexcept;

    void Invalidate();
    void InvalidateOverlayOnly();
    void ReleaseBackbuffer();

    // Callbacks
    struct InlineTextOverlayInfo {
        bool active = false;
        bool caretVisible = false;
        bool selectAll = false;
        int32_t caretX = 0;
        int32_t caretY = 0;
        int32_t caretH = 24;
    };

    Callback onChanged;           // Zoom, scroll, selection changed -> refresh status bar
    Callback onCommitPaste;       // Outside click while FloatingPaste active
    std::function<bool()> isTextFloating;      // floating object is live text (Text tool)
    std::function<InlineTextOverlayInfo()> getInlineTextOverlay; // live on-canvas text box + caret
    Callback onEditFloatingText;               // plain click on live text -> focus inline edit
    bool lmbPasteDrag_ = false;                // MovePaste started with the left button
    Callback onToggleFullscreen;  // Left double-click
    Callback onContextMenu;       // Right click when context menu enabled
    Callback onEmptyOpenClick;    // Click on empty-state "Открыть изображение" action
    Callback onEmptyPasteClick;   // Click on empty-state "Из буфера" action
    Callback onImageEdited;       // Fired after a paint stroke modifies the base image (Heal/Clone)
    PaintLayerEditedCallback onPaintLayerEdited; // Fired after Brush/Eraser modifies paintLayer
    Callback onPaintStateChanged; // Fired after eyedropper / clone source updates paintState_
    TextPlaceCallback onTextPlace;// Fired when clicking image with Text tool
    WheelBrowseCallback onWheelBrowse;
    WheelBrowseCallback onFullscreenClick;
    PixelHoverCallback onPixelHover;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void EnsureBackbuffer(int w, int h);
    void UpdateScrollbars();
    void ClampScroll();
    void GetImageOffset(int& outOx, int& outOy) const noexcept;
    void Render(HDC hdc, const RECT* clip = nullptr);
    void RenderImgToCache(int cw, int ch, const RECT& r);
    void CompositePaintLayerRegion(int cw, int ch, const RECT& r);
    void MarkBaseCacheDirty(const RECT& clientRc, bool paintLayerOnly);
    // Partial-invalidation helpers (avoid full-viewport recomposite on every mouse move)
    void InvalidateClient(const RECT& rc);
    RECT BrushRingClientRect(POINT pt) const noexcept;
    void InvalidateHoverOverlays(POINT newPt);
    void InvalidateImageSpan(int32_t x0, int32_t y0, int32_t x1, int32_t y1, bool paintLayerOnly);
    void InvalidateSelectionOutline(const PixelRect& imgRect);   // 4 thin edge strips only
    void InvalidatePasteArea(const PixelRect& imgRect);          // whole preview + frame
    void RenderEmptyState(HDC hdc, int cw, int ch);
    void DrawOverlay(uint8_t* dibBits, int clientW, int clientH, int strideBytes);
    void DrawOverlayScrollbars(uint8_t* dibBits, int clientW, int clientH, int strideBytes);
    void InvalidateScrollbarStrips();
    int HitTestScrollbar(int cx, int cy) const noexcept; // 0=none, 1=H, 2=V
    void DrawSolidSelectionRect(uint8_t* dibBits, int clientW, int clientH, int strideBytes,
                                const RECT& rc, uint32_t mainCol, bool isPaste);
    int HitTestRectEdge(const RECT& rc, int cx, int cy) const noexcept;
    int HitTestSelectionEdge(int cx, int cy) const noexcept;
    int HitTestPasteEdge(int cx, int cy) const noexcept;
    HCURSOR CursorForEdgeMask(int mask) const noexcept;
    HCURSOR GetZoomCursor() noexcept;
    void ZoomToSelection(PixelRect sr);
    uint32_t SampleCompositePixel(int32_t ix, int32_t iy) const noexcept;

    HWND hwnd_ = nullptr;
    HCURSOR zoomCursor_ = nullptr;
    ImageBuffer* image_ = nullptr;
    ImageBuffer* paintLayer_ = nullptr;
    SelectionPasteController* overlay_ = nullptr;
    const AppSettings* settings_ = nullptr;
    PaintState* paintState_ = nullptr;
    UndoStack* undoStack_ = nullptr;
    PaintEngine paintEngine_;
    bool hoverInCanvas_ = false;
    POINT hoverClientPt_{};

    bool isFullscreen_ = false;
    std::wstring fsOverlayText_;
    HFONT fsOverlayFont_ = nullptr;
    UINT fsOverlayFontDpi_ = 0;
    bool lockZoom_ = false;
    bool lockScroll_ = false;
    double zoom_ = 1.0;
    int scrollX_ = 0;
    int scrollY_ = 0;

    // Backbuffer DIBSection (client viewport size only)
    HDC memDc_ = nullptr;
    HBITMAP dibBmp_ = nullptr;
    HGDIOBJ dibOldBmp_ = nullptr;
    uint8_t* dibBits_ = nullptr;
    int dibW_ = 0;
    int dibH_ = 0;

    // Split caches: imgCache_ (static resampled base image, never rebuilt during Brush/Eraser/Clone!)
    // + baseCache_ (imgCache_ composited with paintLayer_). Eliminates base image resampling lag completely!
    std::vector<uint8_t> imgCache_;
    std::vector<uint8_t> baseCache_;
    int baseCacheW_ = 0;
    int baseCacheH_ = 0;
    bool baseCacheValid_ = false;
    bool imgCachePartial_ = false;
    RECT imgCacheDirtyRc_{};
    std::vector<RECT> paintDirtyRects_;
    const ImageBuffer* baseCacheImg_ = nullptr;
    double baseCacheZoom_ = 0.0;
    int baseCacheScrollX_ = 0;
    int baseCacheScrollY_ = 0;
    bool baseCacheDark_ = true;
    bool baseCacheFs_ = false;

    // Draft selection drawn live during LMB drag, committed on LMB release
    bool hasDraftSel_ = false;
    PixelRect draftSel_{};

    // Empty-state interactive button rects
    RECT emptyBtnRect_{};
    RECT emptyPasteBtnRect_{};
    bool emptyBtnHover_ = false;
    bool emptyPasteBtnHover_ = false;

    // Mouse drag state
    enum class DragMode { None, DrawSelection, ClickZoomSelection, MoveSelection, ResizeSelection, MovePaste, ResizePaste, Pan, PaintStroke, DrawShape, ScrollH, ScrollV };
    DragMode dragMode_ = DragMode::None;
    float shapeStartImgX_ = 0.0f, shapeStartImgY_ = 0.0f;
    float shapeCurImgX_ = 0.0f, shapeCurImgY_ = 0.0f;

    // Custom sleek dark overlay scrollbar geometry (replaces classic Win32 gray scrollbars)
    bool hasHScroll_ = false;
    bool hasVScroll_ = false;
    int maxScrollX_ = 0;
    int maxScrollY_ = 0;
    RECT hScrollHit_{};
    RECT hScrollTrack_{};
    RECT hScrollThumb_{};
    RECT vScrollHit_{};
    RECT vScrollTrack_{};
    RECT vScrollThumb_{};
    int hoverScrollBar_ = 0; // 0=none, 1=H, 2=V
    int scrollDragGrabOff_ = 0;
    int32_t lastPaintImgX_ = 0;
    int32_t lastPaintImgY_ = 0;
    POINT dragStartClient_{};
    int32_t dragStartImgX_ = 0;
    int32_t dragStartImgY_ = 0;
    int dragStartScrollX_ = 0;
    int dragStartScrollY_ = 0;
    PixelRect dragStartSel_{};
    int resizeEdgeMask_ = 0; // 1=L, 2=T, 4=R, 8=B
    bool movedDuringDrag_ = false;
    bool loupeActive_ = false;
    RECT lastRingRc_{};       // last drawn brush preview ring (client coords)
    RECT lastCloneMarkRc_{};  // last drawn clone/heal source crosshair (client coords)
    RECT paintClip_{};        // active clip during Render
    POINT loupeClient_{};
};

} // namespace pixpeek
