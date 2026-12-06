#pragma once

#include "CliParser.h"
#include "CodecService.h"
#include "EditorApi.h"
#include "FileList.h"
#include "FolderTreePanel.h"
#include "ImageCanvas.h"
#include "IniConfig.h"
#include "PaintTools.h"
#include "SelectionPasteController.h"
#include "Theme2026.h"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <windows.h>

namespace pixpeek {

class ViewerWindow {
public:
    using LifecycleCallback = std::function<void()>;

    static ViewerWindow* OpenNewWindow(HINSTANCE hInst,
                                       const CliOptions& opts,
                                       const IniResolution& iniRes,
                                       LifecycleCallback onOpened,
                                       LifecycleCallback onClosed);

    // Pre-creates 1 hidden parked window inside --resident for ~1 ms instant empty/file show
    static void PrewarmHiddenWindow(HINSTANCE hInst, const IniResolution& iniRes);
    static void DestroyParkedWindow();

    // Must be called from the main Win32 message loop so hotkeys work reliably
    static bool TranslateActiveAccelerator(MSG* msg);

    HWND Hwnd() const noexcept { return hwnd_; }
    bool LoadFile(const std::wstring& path, uint32_t pageIndex = 0, bool scanDir = true, bool deferDirScan = false);
    void ApplyCliOptions(const CliOptions& opts);

private:
    ViewerWindow(HINSTANCE hInst, const IniResolution& iniRes,
                 LifecycleCallback onOpened, LifecycleCallback onClosed);
    ~ViewerWindow();

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void CreateMenus();
    void CreateMenuStrip();
    void CreateToolbar();
    void CreatePaintSidebar();
    void CreateToolOptsBar();
    void CreateStatusBar();
    void EnsureChromeHydrated();
    void HydrateDeferredInit();
    void RenderSplashFrameToRam(int w, int h);
    void ReleaseSplashFrame();
    void ComputeToolbarLayout(int w, int h);
    void LayoutChildren();
    void UpdateTitleAndStatus();
    void ScheduleStatusRefresh();
    // Live text object (Text tool): direct on-canvas inline editing with blinking caret & live styles
    bool RenderTextFloat(const std::wstring& text, int32_t anchorX, int32_t anchorY);
    void RefreshTextFloat();
    void EditFloatingText();
    void CancelInlineText();
    void ResetInlineCaretBlink();
    bool HandleInlineTextKey(UINT vk, bool ctrl, bool shift);
    void HandleInlineTextChar(wchar_t ch);
    void UpdateMenuChecks();
    void ApplyThemeAndChrome();
    void RefreshMenuStripTitles();
    void RefreshToolbarLabels();
    void RefreshSidebarLabels();
    void RebuildLocalizedUi();
    void TogglePaintPanel();
    void ToggleFolderTree();
    void EnsureFolderTreeCreated();
    void OpenFileFromTree(const std::wstring& filePath);
    void UpdateFolderTreeStatus();
    void ScheduleJumpListSync();
    void FlushJumpListSync();
    void SelectPaintTool(PaintTool tool);
    bool PickColorDialog(uint32_t& inOutRgb, POINT screenAnchor, int* inOutAlpha = nullptr);
    void HandleTextToolPlace(int32_t imgX, int32_t imgY);
    void RecordBaseUndo();
    void RecordPaintLayerUndo(PaintLayerSnapshot&& snap);
    void ClearAllUndoAndPaintLayer();
    void CommitPaintLayerIfPresent();
    void BeginInlineNumEdit(int fieldId, const RECT& boxRc, int curVal);
    void CommitInlineNumEdit(bool apply);
    void ThemeMenuTree(HMENU menu);
    void OpenTopMenu(int index);
    void PaintMenuStrip(HDC hdc, int w, int h);
    void PaintToolbarBg(HDC hdc, int w, int h);
    void PaintSidebar(HDC hdc, int w, int h);
    void PaintToolOptsBar(HDC hdc, int w, int h);
    void PaintStatusBar(HDC hdc, int w, int h);
    void MeasureOwnerMenuItem(MEASUREITEMSTRUCT* mis);
    void DrawOwnerMenuItem(const DRAWITEMSTRUCT* dis);

    static LRESULT CALLBACK MenuStripWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK ToolbarBgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK PaintSidebarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK ToolOptsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK StatusBarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK OptEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                                UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    bool HandleKeyDown(UINT vk, LPARAM lParam);
    void HandleCommand(UINT cmdId);
    void ShowContextMenu(POINT screenPt);

    // File & Navigation actions
    void CmdOpenFile();
    void CmdSaveFile(bool saveAs, bool selectionOnly = false);
    bool ConfirmDiscardModifiedBeforeNav();
    void CmdNavigateDelta(int delta);
    void CmdNavigateIndex(int idx);
    void CmdRenameCurrent();
    void CmdMoveOrCopyCurrent(bool move);
    void CmdDeleteCurrent(bool permanent);
    void CmdPrintCurrent();
    void CmdSetWallpaper(int style);

    // Edit & Selection/Paste actions
    void CmdCopy();
    void CmdCut(bool outside = false);
    void CmdPaste(bool forceNative1to1);
    void CmdCommitFloatingPaste();
    void CmdPasteSpecialSide(int side); // 0=R,1=L,2=B,3=T
    void CmdUndo();

    // Animation & Multipage
    void StartAnimationTimer();
    void StopAnimationTimer();
    void StepAnimationFrame(int delta);
    void SwitchPage(int targetPage);

    // Fullscreen
    void ToggleFullscreen();
    void EnterFullscreen();
    void ExitFullscreen();
    void DrawFullscreenOverlayText(HDC hdc);

    // Async neighbor preloader (+1/-1 at 100%, +2/-2 at 50%; evicts everything else immediately)
    void StartPreloaderThread();
    void StopPreloaderThread();
    void QueueNeighborsForPreload();
    bool TryTakePreloaded(const std::wstring& path, AnimatedSequence& outSeq, bool& outHalfRes);
    void ApplyFullResUpgradeIfReady();
    void EnsureFullResLoaded();
    void ClearPreloadCache();
    void StashToPreloadCache(const std::wstring& path, AnimatedSequence&& seq, bool halfRes);

    ImageBuffer* CurrentFrame() noexcept;
    const ImageBuffer* CurrentFrame() const noexcept;
    void MarkModified();
    void AddToRecentFiles(const std::wstring& path);
    void SaveSettings();
    void RefreshSvgIfZoomed();

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND menuStripHwnd_ = nullptr;
    HWND toolbarHwnd_ = nullptr;
    HWND paintSidebarHwnd_ = nullptr;
    HWND toolOptsHwnd_ = nullptr;
    HWND statusHwnd_ = nullptr;
    HMENU menuBar_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT uiFontBold_ = nullptr;
    HFONT uiFontSmall_ = nullptr;
    HBRUSH menuBgBrush_ = nullptr;
    bool chromeHydrated_ = false;
    bool preloaderStarted_ = false;
    bool pendingDirScan_ = false;
    std::wstring pendingDirScanPath_;

    // Pre-rendered instant splash frame held in RAM for sub-millisecond resident wake
    HDC splashDc_ = nullptr;
    HBITMAP splashBmp_ = nullptr;
    HGDIOBJ splashOldBmp_ = nullptr;
    int splashW_ = 0;
    int splashH_ = 0;
    bool splashMode_ = false;
    bool hasDeferredOpts_ = false;
    CliOptions deferredOpts_{};

    struct ToolbarBtnInfo {
        UINT id = 0;
        ui26::IconId icon = ui26::IconId::None;
        std::wstring label;      // Visible text on button (empty for icon-only pills)
        std::wstring tip;
        RECT rect{};             // Local hit-test rect inside toolbar strip
        int group = 0;           // Pill group id (0=standalone cyan, 1..4=left pills, 5=right-aligned pill)
        bool isAccent = false;
        bool alignRight = false;
    };
    std::vector<ToolbarBtnInfo> toolbarBtns_;
    std::vector<RECT> toolbarGroupRects_;
    int hoveredToolbarIdx_ = -1;
    int pressedToolbarIdx_ = -1;

    struct TopMenuItem {
        std::wstring title;
        RECT rect{};
    };
    std::vector<TopMenuItem> topMenus_;
    int hoveredTopMenu_ = -1;
    int activeTopMenu_ = -1;
    RECT winMinRect_{};
    RECT winMaxRect_{};
    RECT winCloseRect_{};
    int hoveredWinBtn_ = -1; // 0=min, 1=max, 2=close

    struct OwnerMenuData {
        std::wstring label;
        std::wstring shortcut;
        bool isSeparator = false;
        bool isPopup = false;
    };
    std::vector<std::unique_ptr<OwnerMenuData>> ownerMenuItems_;

    // Modern status bar cached strings
    std::wstring stFormat_;
    std::wstring stDims_;
    std::wstring stFileSize_;
    std::wstring stCenter_;
    std::wstring stIndex_;
    std::wstring stZoom_;
    std::wstring lastWindowTitle_;
    bool textFloatActive_ = false;   // floating overlay content is live text
    bool textEditing_ = false;       // actively accepting direct keyboard typing on canvas
    std::wstring textFloatText_;
    size_t textCaret_ = 0;
    bool textSelectAll_ = false;
    bool textCaretVisible_ = true;
    int32_t textOrgX_ = 0, textOrgY_ = 0; // text origin inside the rendered bitmap
    int32_t textCaretImgX_ = 0, textCaretImgY_ = 0, textCaretImgH_ = 24;
    bool hoverStatusPending_ = false; // pixel-hover status refresh coalesced to ~60 Hz
    bool stCenterAccent_ = false;
    bool stShowSwatch_ = false;
    uint32_t stSwatchBgra_ = 0;
    RECT stZoomPillRect_{};
    bool stZoomHover_ = false;

    IniResolution iniRes_;
    IniConfig iniCfg_;
    AppSettings settings_;
    LifecycleCallback onOpened_;
    LifecycleCallback onClosed_;

    FileList fileList_;
    std::wstring currentPath_;
    AnimatedSequence sequence_;
    size_t animFrameIdx_ = 0;
    bool animPaused_ = false;
    double animSpeedMult_ = 1.0;
    bool autoViewing_ = false;
    bool modified_ = false;

    UndoStack undoStack_;
    ImageBuffer paintLayer_; // Non-destructive overlay for Brush, Clone & Text; Eraser erases ONLY this layer!
    std::vector<bool> undoIsLayer_;
    std::vector<PaintLayerSnapshot> layerUndo_;
    SelectionPasteController overlay_;
    PaintState paintState_;
    ImageCanvas canvas_;
    FolderTreePanel folderTree_;
    bool jumpListDirty_ = false;

    // Left Paint Sidebar hit-test state
    struct SidebarItem {
        PaintTool tool;
        ui26::IconId icon;
        std::wstring tip;
        RECT rect{};
    };
    std::vector<SidebarItem> sidebarItems_;
    int hoveredSidebarIdx_ = -1; // 0..6 = tools, 100 = primary circle, 101 = secondary circle, 102 = swap
    POINT primCircleCenter_{};
    int primCircleRadius_ = 14;
    POINT secCircleCenter_{};
    int secCircleRadius_ = 13;
    RECT swapBtnRect_{};

    // Tool Options Bar interactive controls (1-to-1 Pixlr E layout + inline manual numeric Edit)
    enum class OptCtrlKind {
        SegBtn,
        BrushBox,
        NumBox,
        Toggle,
        Dropdown,
        ColorBox,
        ActionBtn
    };
    struct OptCtrl {
        OptCtrlKind kind = OptCtrlKind::ActionBtn;
        int id = 0;
        RECT rect{};
        RECT arrowRect{};
        bool active = false;
        int minVal = 0;
        int maxVal = 100;
    };
    std::vector<OptCtrl> optCtrls_;
    int hoveredOptIdx_ = -1;
    HWND optEditHwnd_ = nullptr;
    int optEditFieldId_ = 0;
    HBRUSH optEditBgBrush_ = nullptr;

    // Hover pixel readout
    bool hoverValid_ = false;
    int hoverX_ = 0, hoverY_ = 0;
    uint32_t hoverBgra_ = 0;

    // Fullscreen saved placement
    bool isFullscreen_ = false;
    bool launchedWithDisplayGeom_ = false;
    bool exitAppOnFsEscape_ = false;
    bool fsCursorHidden_ = false;
    bool alwaysOnTop_ = false;
    DWORD savedStyle_ = 0;
    DWORD savedExStyle_ = 0;
    RECT savedWindowRect_{};
    HMENU savedMenu_ = nullptr;

    // Async preloader state (+1/-1 at 100%, +2/-2 at 50%)
    struct PreloadJob {
        std::wstring path;
        bool halfRes = false;
        bool isCurrentUpgrade = false;
    };
    struct PreloadEntry {
        AnimatedSequence seq;
        bool halfRes = false;
    };
    std::thread preloadThread_;
    std::mutex preloadMutex_;
    std::condition_variable preloadCv_;
    bool preloadStop_ = false;
    uint64_t preloadGen_ = 0;
    std::vector<PreloadJob> preloadQueue_;     // processed front-first (priority order)
    std::unordered_map<std::wstring, PreloadEntry> preloadCache_;
    std::unordered_set<std::wstring> preloadWantedKeys_; // normalized lowercase keys still wanted across gen bumps
    std::wstring preloadCurrentKey_;
    bool preloadAutoRotate_ = true;            // snapshot of settings_.autoRotateExif for worker
    int lastPreloadIdx_ = -1;                  // to detect navigation direction
    bool showingHalfRes_ = false;              // true briefly if user jumped straight onto a 50% +2/-2 preview
};

} // namespace pixpeek
