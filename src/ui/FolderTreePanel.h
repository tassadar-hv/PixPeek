#pragma once

#include "Theme2026.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <windows.h>

namespace pixpeek {

// Modern, theme-aware right-side Explorer tree (2026 Studio style).
// Displays "Этот компьютер" (all drives with volume labels) and Quick Access folders.
// Expanding any drive/folder lists its subfolders first, followed directly by supported image files.
class FolderTreePanel {
public:
    using FileSelectCallback   = std::function<void(const std::wstring& filePath)>;
    using WidthChangedCallback = std::function<void(int newWidthPx, bool finished)>;
    using ActionCallback       = std::function<void()>;

    FolderTreePanel() = default;
    ~FolderTreePanel();

    bool Create(HWND parent, HINSTANCE hInst, int controlId, bool darkMode);
    void Destroy();

    HWND Hwnd() const noexcept { return hwnd_; }
    void SetDarkMode(bool darkMode);
    void SetShowHidden(bool showHidden);
    void SetFonts(HFONT regular, HFONT bold, HFONT smallFont);

    void SetCallbacks(FileSelectCallback onFileSelect,
                      WidthChangedCallback onWidthChanged,
                      ActionCallback onSyncCurrent,
                      ActionCallback onCloseRequest);

    // Populates root ("Этот компьютер" + Quick Access) if not yet initialized
    void EnsurePopulated();
    // Re-scans drives and currently expanded folders
    void Refresh();
    // Expands tree along the path to fileOrFolderPath and highlights the exact file (or folder) node
    void SyncToPath(const std::wstring& fileOrFolderPath);
    // Updates the compact footer status (e.g. "14 изображений")
    void SetFolderStatus(const std::wstring& statusText);

private:
    enum class NodeKind {
        ThisPc,
        Drive,
        Folder,
        ImageFile,
        QuickDesktop,
        QuickPictures,
        QuickDownloads,
        QuickDocuments,
        QuickVideo,
        QuickMusic,
        QuickUser,
        Separator
    };

    struct Node {
        NodeKind kind = NodeKind::Folder;
        std::wstring label;
        std::wstring extUpper; // uppercase extension tag for ImageFile (e.g. "PNG", "JPG")
        std::wstring path;     // full filesystem path (empty for ThisPc / Separator)
        Node* parent = nullptr;
        bool expanded = false;
        bool childrenLoaded = false;
        bool hasChildrenProbed = false;
        bool hasChildren = false;
        std::vector<std::unique_ptr<Node>> children;
    };

    struct FlatRow {
        Node* node = nullptr;
        int depth = 0;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void PopulateRoots();
    void PopulateDrives(Node* pcNode);
    void ProbeHasChildren(Node* node) const;
    void LoadChildren(Node* node);
    void RebuildFlatList();
    void ClampScroll();
    void EnsureRowVisible(int rowIdx);

    void Paint(HDC hdc, int w, int h);
    int HitTestHeaderBtn(int x, int y) const noexcept;
    int HitTestRow(int y) const noexcept;
    bool IsPointOnChevron(int x, int rowIdx) const noexcept;
    bool IsPointOnSplitter(int x) const noexcept;
    bool IsPointOnScrollbar(int x, int y) const noexcept;
    void UpdateScrollThumbRect(int w, int h);

    void ToggleExpand(Node* node);
    void ActivateNode(Node* node);

    static bool IsContainer(NodeKind k) noexcept {
        return k != NodeKind::ImageFile && k != NodeKind::Separator;
    }
    static ui26::IconId IconForNode(const Node* node) noexcept;
    static uint32_t IconColorForNode(const Node* node, const ui26::Palette& pal, bool selected) noexcept;

    HWND hwnd_ = nullptr;
    HWND parent_ = nullptr;
    bool darkMode_ = true;
    bool showHidden_ = false;
    bool populated_ = false;

    HFONT fontRegular_ = nullptr;
    HFONT fontBold_ = nullptr;
    HFONT fontSmall_ = nullptr;

    std::vector<std::unique_ptr<Node>> roots_;
    std::vector<FlatRow> flatRows_;
    Node* selectedNode_ = nullptr;
    int hoveredRow_ = -1;
    int hoveredHeaderBtn_ = -1; // 0=sync, 1=refresh, 2=close
    bool mouseTracked_ = false;

    int scrollY_ = 0;
    int maxScrollY_ = 0;
    int headerH_ = 34;
    int footerH_ = 26;
    int rowH_ = 27;
    int splitterW_ = 5;

    RECT headerBtnRc_[3]{};
    RECT scrollTrackRc_{};
    RECT scrollThumbRc_{};
    bool scrollHovered_ = false;
    bool scrollDragging_ = false;
    int scrollDragStartY_ = 0;
    int scrollDragStartOffset_ = 0;

    bool splitterDragging_ = false;
    int splitterStartScreenX_ = 0;
    int splitterStartWidth_ = 260;

    std::wstring footerStatus_;

    FileSelectCallback onFileSelect_;
    WidthChangedCallback onWidthChanged_;
    ActionCallback onSyncCurrent_;
    ActionCallback onCloseRequest_;
};

} // namespace pixpeek
