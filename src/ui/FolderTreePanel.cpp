#include "FolderTreePanel.h"
#include "DpiLayout.h"
#include "FileList.h"
#include "UiLang.h"
#include <algorithm>
#include <cwctype>
#include <shlobj.h>
#include <windowsx.h>

namespace pixpeek {

namespace {

// Natural case-insensitive comparator for folder and file names (e.g. "img2.png" < "img10.png")
bool NaturalNameLess(const std::wstring& a, const std::wstring& b) noexcept {
    size_t i = 0, j = 0;
    const size_t na = a.size(), nb = b.size();
    while (i < na && j < nb) {
        if (iswdigit(a[i]) && iswdigit(b[j])) {
            size_t i0 = i, j0 = j;
            while (i < na && a[i] == L'0') ++i;
            while (j < nb && b[j] == L'0') ++j;
            size_t di = i, dj = j;
            while (di < na && iswdigit(a[di])) ++di;
            while (dj < nb && iswdigit(b[dj])) ++dj;
            size_t lenA = di - i, lenB = dj - j;
            if (lenA != lenB) return lenA < lenB;
            for (size_t k = 0; k < lenA; ++k) {
                if (a[i + k] != b[j + k]) return a[i + k] < b[j + k];
            }
            if ((di - i0) != (dj - j0)) return (di - i0) < (dj - j0);
            i = di; j = dj;
        } else {
            wchar_t ca = static_cast<wchar_t>(towlower(a[i]));
            wchar_t cb = static_cast<wchar_t>(towlower(b[j]));
            if (ca != cb) return ca < cb;
            ++i; ++j;
        }
    }
    return na < nb;
}

std::wstring NormalizeDirPath(std::wstring p) {
    for (auto& ch : p) {
        if (ch == L'/') ch = L'\\';
    }
    while (p.size() > 3 && p.back() == L'\\') {
        p.pop_back();
    }
    if (p.size() == 2 && p[1] == L':') {
        p.push_back(L'\\');
    }
    return p;
}

std::wstring ExtractExtLower(const wchar_t* fileName) {
    if (!fileName) return {};
    const wchar_t* dot = wcsrchr(fileName, L'.');
    if (!dot || dot == fileName || dot[1] == L'\0') return {};
    std::wstring ext(dot + 1);
    for (auto& ch : ext) ch = static_cast<wchar_t>(towlower(ch));
    return ext;
}

std::wstring ToUpperAscii(const std::wstring& s) {
    std::wstring out = s;
    for (auto& ch : out) ch = static_cast<wchar_t>(towupper(ch));
    return out;
}

std::wstring QueryKnownFolder(REFKNOWNFOLDERID rfid) {
    PWSTR raw = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(rfid, KF_FLAG_DEFAULT, nullptr, &raw)) && raw) {
        std::wstring res(raw);
        CoTaskMemFree(raw);
        return NormalizeDirPath(res);
    }
    return {};
}

std::wstring ExtractLeafName(const std::wstring& p) {
    if (p.empty()) return L"";
    size_t end = p.size();
    while (end > 3 && (p[end - 1] == L'\\' || p[end - 1] == L'/')) --end;
    size_t pos = p.find_last_of(L"\\/", end - 1);
    if (pos == std::wstring::npos) return p.substr(0, end);
    return p.substr(pos + 1, end - pos - 1);
}

bool PathsEqualI(const std::wstring& a, const std::wstring& b) noexcept {
    if (a.empty() || b.empty()) return false;
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

} // namespace

FolderTreePanel::~FolderTreePanel() {
    Destroy();
}

bool FolderTreePanel::Create(HWND parent, HINSTANCE hInst, int controlId, bool darkMode) {
    parent_ = parent;
    darkMode_ = darkMode;

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"PixPeekFolderTree";
        RegisterClassExW(&wc);
        reg = true;
    }

    hwnd_ = CreateWindowExW(
        0, L"PixPeekFolderTree", L"",
        WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP,
        0, 0, 260, 400,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(controlId)),
        hInst, this);
    return hwnd_ != nullptr;
}

void FolderTreePanel::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    roots_.clear();
    flatRows_.clear();
    selectedNode_ = nullptr;
    populated_ = false;
}

void FolderTreePanel::SetDarkMode(bool darkMode) {
    darkMode_ = darkMode;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FolderTreePanel::SetShowHidden(bool showHidden) {
    if (showHidden_ == showHidden) return;
    showHidden_ = showHidden;
    if (populated_) Refresh();
}

void FolderTreePanel::SetFonts(HFONT regular, HFONT bold, HFONT smallFont) {
    fontRegular_ = regular;
    fontBold_ = bold;
    fontSmall_ = smallFont;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FolderTreePanel::SetCallbacks(FileSelectCallback onFileSelect,
                                   WidthChangedCallback onWidthChanged,
                                   ActionCallback onSyncCurrent,
                                   ActionCallback onCloseRequest) {
    onFileSelect_ = std::move(onFileSelect);
    onWidthChanged_ = std::move(onWidthChanged);
    onSyncCurrent_ = std::move(onSyncCurrent);
    onCloseRequest_ = std::move(onCloseRequest);
}

void FolderTreePanel::EnsurePopulated() {
    if (populated_) return;
    populated_ = true;
    PopulateRoots();
    RebuildFlatList();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FolderTreePanel::Refresh() {
    std::wstring prevSelPath = selectedNode_ ? selectedNode_->path : L"";
    populated_ = false;
    roots_.clear();
    flatRows_.clear();
    selectedNode_ = nullptr;
    hoveredRow_ = -1;
    EnsurePopulated();
    if (!prevSelPath.empty()) {
        SyncToPath(prevSelPath);
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FolderTreePanel::SetFolderStatus(const std::wstring& statusText) {
    footerStatus_ = statusText;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FolderTreePanel::PopulateRoots() {
    roots_.clear();

    // 1. "Этот компьютер" / "This PC"
    auto pc = std::make_unique<Node>();
    pc->kind = NodeKind::ThisPc;
    pc->label = i18n::Tr(L"Этот компьютер", L"This PC");
    pc->expanded = true;
    pc->childrenLoaded = true;
    pc->hasChildrenProbed = true;
    PopulateDrives(pc.get());
    pc->hasChildren = !pc->children.empty();
    roots_.push_back(std::move(pc));

    // 2. Subtle section divider before Quick Access folders
    auto sep = std::make_unique<Node>();
    sep->kind = NodeKind::Separator;
    sep->label = i18n::Tr(L"Быстрый доступ", L"Quick Access");
    roots_.push_back(std::move(sep));

    // 3. Quick Access known folders
    struct QuickSpec {
        REFKNOWNFOLDERID rfid;
        NodeKind kind;
        const wchar_t* label;
    };
    const QuickSpec quickSpecs[] = {
        { FOLDERID_Desktop,   NodeKind::QuickDesktop,   i18n::Tr(L"Рабочий стол", L"Desktop")   },
        { FOLDERID_Pictures,  NodeKind::QuickPictures,  i18n::Tr(L"Изображения",  L"Pictures")  },
        { FOLDERID_Downloads, NodeKind::QuickDownloads, i18n::Tr(L"Загрузки",     L"Downloads") },
        { FOLDERID_Documents, NodeKind::QuickDocuments, i18n::Tr(L"Документы",    L"Documents") },
        { FOLDERID_Videos,    NodeKind::QuickVideo,     i18n::Tr(L"Видео",        L"Videos")    },
        { FOLDERID_Music,     NodeKind::QuickMusic,     i18n::Tr(L"Музыка",       L"Music")     },
        { FOLDERID_Profile,   NodeKind::QuickUser,      nullptr                                 }
    };

    for (const auto& qs : quickSpecs) {
        std::wstring p = QueryKnownFolder(qs.rfid);
        if (p.empty()) continue;
        DWORD attr = GetFileAttributesW(p.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) continue;

        auto qn = std::make_unique<Node>();
        qn->kind = qs.kind;
        qn->path = p;
        qn->label = qs.label ? qs.label : ExtractLeafName(p);
        if (qn->label.empty()) qn->label = i18n::Tr(L"Пользователь", L"User");
        roots_.push_back(std::move(qn));
    }
}

void FolderTreePanel::PopulateDrives(Node* pcNode) {
    wchar_t buf[512]{};
    DWORD len = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(buf) - 1), buf);
    if (len == 0) return;

    UINT oldErrMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    for (const wchar_t* p = buf; *p; p += wcslen(p) + 1) {
        std::wstring root(p);
        UINT dt = GetDriveTypeW(root.c_str());
        if (dt == DRIVE_UNKNOWN || dt == DRIVE_NO_ROOT_DIR) continue;

        std::wstring driveLetter = root.substr(0, 2); // e.g. "C:"
        std::wstring label;
        if (dt == DRIVE_FIXED || dt == DRIVE_REMOVABLE || dt == DRIVE_RAMDISK) {
            wchar_t volName[MAX_PATH]{};
            if (GetVolumeInformationW(root.c_str(), volName, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0) && volName[0]) {
                label = std::wstring(volName) + L" (" + driveLetter + L")";
            }
        }
        if (label.empty()) {
            if (dt == DRIVE_REMOVABLE)      label = std::wstring(i18n::Tr(L"Съёмный диск (",   L"Removable Disk (")) + driveLetter + L")";
            else if (dt == DRIVE_REMOTE)    label = std::wstring(i18n::Tr(L"Сетевой диск (",   L"Network Drive ("))  + driveLetter + L")";
            else if (dt == DRIVE_CDROM)     label = std::wstring(i18n::Tr(L"Дисковод (",       L"CD/DVD Drive ("))   + driveLetter + L")";
            else                            label = std::wstring(i18n::Tr(L"Локальный диск (", L"Local Disk ("))     + driveLetter + L")";
        }

        auto dn = std::make_unique<Node>();
        dn->kind = NodeKind::Drive;
        dn->label = std::move(label);
        dn->path = NormalizeDirPath(root);
        dn->parent = pcNode;
        dn->hasChildrenProbed = true;
        dn->hasChildren = (dt == DRIVE_FIXED || dt == DRIVE_REMOVABLE || dt == DRIVE_REMOTE);
        pcNode->children.push_back(std::move(dn));
    }
    SetErrorMode(oldErrMode);
}

void FolderTreePanel::ProbeHasChildren(Node* node) const {
    if (!node || !IsContainer(node->kind) || node->hasChildrenProbed || node->path.empty()) return;
    node->hasChildrenProbed = true;
    node->hasChildren = false;

    std::wstring pattern = node->path;
    if (pattern.back() != L'\\') pattern.push_back(L'\\');
    pattern.push_back(L'*');

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                    FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))) {
            continue;
        }
        if (!showHidden_ && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) {
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            node->hasChildren = true;
            break;
        }
        std::wstring ext = ExtractExtLower(fd.cFileName);
        if (!ext.empty() && FileList::IsSupportedExtension(ext)) {
            node->hasChildren = true;
            break;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

void FolderTreePanel::LoadChildren(Node* node) {
    if (!node || !IsContainer(node->kind) || node->childrenLoaded || node->path.empty()) return;
    node->childrenLoaded = true;
    node->children.clear();

    std::wstring base = node->path;
    if (base.back() != L'\\') base.push_back(L'\\');
    std::wstring pattern = base + L"*";

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                    FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (hFind == INVALID_HANDLE_VALUE) {
        node->hasChildrenProbed = true;
        node->hasChildren = false;
        return;
    }

    std::vector<std::wstring> dirNames;
    struct FoundImg {
        std::wstring name;
        std::wstring extUpper;
    };
    std::vector<FoundImg> imgFiles;

    do {
        if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))) {
            continue;
        }
        if (!showHidden_ && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) {
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            dirNames.emplace_back(fd.cFileName);
        } else {
            std::wstring ext = ExtractExtLower(fd.cFileName);
            if (!ext.empty() && FileList::IsSupportedExtension(ext)) {
                imgFiles.push_back({ fd.cFileName, ToUpperAscii(ext) });
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    std::sort(dirNames.begin(), dirNames.end(), NaturalNameLess);
    std::sort(imgFiles.begin(), imgFiles.end(), [](const FoundImg& a, const FoundImg& b) {
        return NaturalNameLess(a.name, b.name);
    });

    node->children.reserve(dirNames.size() + imgFiles.size());
    for (auto& name : dirNames) {
        auto child = std::make_unique<Node>();
        child->kind = NodeKind::Folder;
        child->path = base + name;
        child->label = std::move(name);
        child->parent = node;
        node->children.push_back(std::move(child));
    }
    for (auto& img : imgFiles) {
        auto child = std::make_unique<Node>();
        child->kind = NodeKind::ImageFile;
        child->path = base + img.name;
        child->label = std::move(img.name);
        child->extUpper = std::move(img.extUpper);
        child->parent = node;
        child->hasChildrenProbed = true;
        child->hasChildren = false;
        node->children.push_back(std::move(child));
    }

    node->hasChildrenProbed = true;
    node->hasChildren = !node->children.empty();
}

void FolderTreePanel::RebuildFlatList() {
    flatRows_.clear();
    auto walk = [&](auto&& self, Node* n, int depth) -> void {
        flatRows_.push_back({ n, depth });
        if (n->expanded) {
            for (const auto& ch : n->children) {
                self(self, ch.get(), depth + 1);
            }
        }
    };
    for (const auto& r : roots_) {
        walk(walk, r.get(), 0);
    }
    ClampScroll();
}

void FolderTreePanel::ClampScroll() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int viewH = std::max(1, static_cast<int>(rc.bottom - rc.top) - headerH_ - footerH_);
    int contentH = static_cast<int>(flatRows_.size()) * rowH_ + 8;
    maxScrollY_ = std::max(0, contentH - viewH);
    scrollY_ = std::clamp(scrollY_, 0, maxScrollY_);
}

void FolderTreePanel::EnsureRowVisible(int rowIdx) {
    if (!hwnd_ || rowIdx < 0 || rowIdx >= static_cast<int>(flatRows_.size())) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int viewH = std::max(1, static_cast<int>(rc.bottom - rc.top) - headerH_ - footerH_);
    int top = rowIdx * rowH_;
    int bot = top + rowH_;
    if (top < scrollY_) {
        scrollY_ = top;
    } else if (bot > scrollY_ + viewH) {
        scrollY_ = bot - viewH;
    }
    ClampScroll();
}

void FolderTreePanel::ToggleExpand(Node* node) {
    if (!node || !IsContainer(node->kind)) return;
    if (node->expanded) {
        node->expanded = false;
    } else {
        if (!node->childrenLoaded) LoadChildren(node);
        if (!node->children.empty()) node->expanded = true;
    }
    RebuildFlatList();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FolderTreePanel::ActivateNode(Node* node) {
    if (!node || node->kind == NodeKind::Separator) return;
    selectedNode_ = node;
    if (node->kind == NodeKind::ImageFile) {
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        if (!node->path.empty() && onFileSelect_) {
            onFileSelect_(node->path);
        }
    } else {
        ToggleExpand(node);
    }
}

void FolderTreePanel::SyncToPath(const std::wstring& fileOrFolderPath) {
    if (fileOrFolderPath.empty()) return;
    EnsurePopulated();

    std::wstring norm = fileOrFolderPath;
    for (auto& ch : norm) {
        if (ch == L'/') ch = L'\\';
    }
    if (selectedNode_ && PathsEqualI(selectedNode_->path, norm)) {
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    DWORD attr = GetFileAttributesW(norm.c_str());
    const bool isFile = (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));

    std::wstring dir = norm;
    std::wstring fileName;
    if (isFile) {
        size_t pos = norm.find_last_of(L'\\');
        if (pos == std::wstring::npos) return;
        fileName = norm.substr(pos + 1);
        dir = norm.substr(0, pos);
    }
    dir = NormalizeDirPath(dir);
    if (dir.size() < 2 || dir[1] != L':') return;

    Node* pc = (!roots_.empty() && roots_[0]->kind == NodeKind::ThisPc) ? roots_[0].get() : nullptr;
    if (!pc) return;
    pc->expanded = true;

    std::wstring driveRoot = dir.substr(0, 2) + L"\\";
    Node* cur = nullptr;
    for (const auto& ch : pc->children) {
        if (PathsEqualI(ch->path, driveRoot)) {
            cur = ch.get();
            break;
        }
    }
    if (!cur) return;

    // Walk folder segments lazily
    size_t pos = 3;
    while (pos < dir.size()) {
        size_t next = dir.find(L'\\', pos);
        std::wstring seg = (next == std::wstring::npos) ? dir.substr(pos) : dir.substr(pos, next - pos);
        pos = (next == std::wstring::npos) ? dir.size() : (next + 1);
        if (seg.empty()) continue;

        if (!cur->childrenLoaded) LoadChildren(cur);
        cur->expanded = true;

        Node* found = nullptr;
        for (const auto& ch : cur->children) {
            if (ch->kind == NodeKind::Folder && _wcsicmp(ch->label.c_str(), seg.c_str()) == 0) {
                found = ch.get();
                break;
            }
        }
        if (!found) {
            std::wstring fullSeg = cur->path;
            if (fullSeg.back() != L'\\') fullSeg.push_back(L'\\');
            fullSeg += seg;
            DWORD sAttr = GetFileAttributesW(fullSeg.c_str());
            if (sAttr != INVALID_FILE_ATTRIBUTES && (sAttr & FILE_ATTRIBUTE_DIRECTORY)) {
                auto syn = std::make_unique<Node>();
                syn->kind = NodeKind::Folder;
                syn->label = seg;
                syn->path = fullSeg;
                syn->parent = cur;
                found = syn.get();
                cur->children.push_back(std::move(syn));
                cur->hasChildren = true;
            } else {
                break;
            }
        }
        cur = found;
    }

    // Expand target directory and select exact file node inside it!
    if (isFile && !fileName.empty()) {
        if (!cur->childrenLoaded) LoadChildren(cur);
        cur->expanded = true;
        Node* fileNode = nullptr;
        for (const auto& ch : cur->children) {
            if (ch->kind == NodeKind::ImageFile && _wcsicmp(ch->label.c_str(), fileName.c_str()) == 0) {
                fileNode = ch.get();
                break;
            }
        }
        selectedNode_ = fileNode ? fileNode : cur;
    } else {
        selectedNode_ = cur;
    }

    RebuildFlatList();
    for (int i = 0; i < static_cast<int>(flatRows_.size()); ++i) {
        if (flatRows_[i].node == selectedNode_) {
            EnsureRowVisible(i);
            break;
        }
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

ui26::IconId FolderTreePanel::IconForNode(const Node* node) noexcept {
    if (!node) return ui26::IconId::TreeFolder;
    switch (node->kind) {
    case NodeKind::ThisPc:         return ui26::IconId::TreePc;
    case NodeKind::Drive:          return ui26::IconId::TreeDrive;
    case NodeKind::ImageFile:      return ui26::IconId::TreePictures;
    case NodeKind::QuickDesktop:   return ui26::IconId::TreeDesktop;
    case NodeKind::QuickPictures:  return ui26::IconId::TreePictures;
    case NodeKind::QuickDownloads: return ui26::IconId::TreeDownloads;
    case NodeKind::QuickDocuments: return ui26::IconId::TreeDocuments;
    case NodeKind::QuickVideo:     return ui26::IconId::TreeVideo;
    case NodeKind::QuickMusic:     return ui26::IconId::TreeMusic;
    case NodeKind::QuickUser:      return ui26::IconId::TreeUser;
    case NodeKind::Folder:
    default:
        return node->expanded ? ui26::IconId::TreeFolderOpen : ui26::IconId::TreeFolder;
    }
}

uint32_t FolderTreePanel::IconColorForNode(const Node* node, const ui26::Palette& pal, bool selected) noexcept {
    if (selected) return pal.accentText;
    if (!node) return pal.iconColor;
    const bool dk = pal.isDark;
    switch (node->kind) {
    case NodeKind::ThisPc:         return pal.accentText;
    case NodeKind::Drive:          return dk ? 0xFF60A5FAu : 0xFF2563EBu;
    case NodeKind::ImageFile:      return dk ? 0xFF34D399u : 0xFF059669u;
    case NodeKind::QuickDesktop:   return dk ? 0xFF38BDF8u : 0xFF0284C7u;
    case NodeKind::QuickPictures:  return dk ? 0xFF34D399u : 0xFF059669u;
    case NodeKind::QuickDownloads: return dk ? 0xFF60A5FAu : 0xFF2563EBu;
    case NodeKind::QuickDocuments: return dk ? 0xFFA78BFAu : 0xFF7C3AEDu;
    case NodeKind::QuickVideo:     return dk ? 0xFFF472B6u : 0xFFDB2777u;
    case NodeKind::QuickMusic:     return dk ? 0xFFFB923Cu : 0xFFEA580Cu;
    case NodeKind::QuickUser:      return pal.textSecondary;
    case NodeKind::Folder:
    default:                       return dk ? 0xFFEAB308u : 0xFFCA8A04u;
    }
}

void FolderTreePanel::UpdateScrollThumbRect(int w, int h) {
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    int sbW = DpiLayout::Scale(8, dpi);
    int pad = DpiLayout::Scale(2, dpi);
    scrollTrackRc_ = { w - sbW - pad, headerH_ + pad, w - pad, std::max(headerH_ + pad, h - footerH_ - pad) };
    if (maxScrollY_ <= 0) {
        scrollThumbRc_ = {};
        return;
    }
    int trackH = scrollTrackRc_.bottom - scrollTrackRc_.top;
    int viewH = std::max(1, h - headerH_ - footerH_);
    int totalH = viewH + maxScrollY_;
    int thumbH = std::clamp((trackH * viewH) / std::max(1, totalH), DpiLayout::Scale(24, dpi), trackH);
    int thumbTop = scrollTrackRc_.top + static_cast<int>((static_cast<int64_t>(scrollY_) * (trackH - thumbH)) / maxScrollY_);
    scrollThumbRc_ = { scrollTrackRc_.left + 1, thumbTop, scrollTrackRc_.right - 1, thumbTop + thumbH };
}

int FolderTreePanel::HitTestHeaderBtn(int x, int y) const noexcept {
    POINT pt{ x, y };
    for (int i = 0; i < 3; ++i) {
        if (PtInRect(&headerBtnRc_[i], pt)) return i;
    }
    return -1;
}

int FolderTreePanel::HitTestRow(int y) const noexcept {
    if (y < headerH_) return -1;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (y >= rc.bottom - footerH_) return -1;
    int idx = (y - headerH_ - 4 + scrollY_) / std::max(1, rowH_);
    if (idx < 0 || idx >= static_cast<int>(flatRows_.size())) return -1;
    return idx;
}

bool FolderTreePanel::IsPointOnChevron(int x, int rowIdx) const noexcept {
    if (rowIdx < 0 || rowIdx >= static_cast<int>(flatRows_.size())) return false;
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    int indent = DpiLayout::Scale(15, dpi);
    int baseLeft = DpiLayout::Scale(10, dpi) + flatRows_[rowIdx].depth * indent;
    int chevW = DpiLayout::Scale(18, dpi);
    return (x >= baseLeft - 4 && x <= baseLeft + chevW);
}

bool FolderTreePanel::IsPointOnSplitter(int x) const noexcept {
    return x >= 0 && x <= splitterW_;
}

bool FolderTreePanel::IsPointOnScrollbar(int x, int y) const noexcept {
    if (maxScrollY_ <= 0) return false;
    POINT pt{ x, y };
    return PtInRect(&scrollTrackRc_, pt) != FALSE;
}

void FolderTreePanel::Paint(HDC hdc, int w, int h) {
    if (w <= 0 || h <= 0) return;
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    headerH_ = DpiLayout::Scale(34, dpi);
    footerH_ = DpiLayout::Scale(26, dpi);
    rowH_    = DpiLayout::Scale(27, dpi);
    splitterW_ = DpiLayout::Scale(5, dpi);
    ClampScroll();
    UpdateScrollThumbRect(w, h);

    const auto pal = ui26::GetPalette(darkMode_);

    HDC mem = CreateCompatibleDC(hdc);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    auto* dib = static_cast<uint8_t*>(bits);
    const int stride = w * 4;

    // 1. Panel background + crisp left structural border
    ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.toolbarBg);
    ui26::FillRectSolid(dib, w, h, stride, 0, 0, 1, h, pal.divider);

    SetBkMode(mem, TRANSPARENT);

    // 2. Tree viewport rows
    const int listTop = headerH_;
    const int listBot = std::max(listTop, h - footerH_);
    const int indent = DpiLayout::Scale(15, dpi);
    const int padLeft = DpiLayout::Scale(10, dpi);
    const int chevBoxW = DpiLayout::Scale(16, dpi);
    const int iconGap = DpiLayout::Scale(20, dpi);
    const int rightReserve = (maxScrollY_ > 0) ? DpiLayout::Scale(14, dpi) : DpiLayout::Scale(8, dpi);
    const float iconSz = static_cast<float>(DpiLayout::Scale(14, dpi));
    const float pillRad = static_cast<float>(DpiLayout::Scale(6, dpi));

    int firstVis = std::max(0, (scrollY_ - 4) / std::max(1, rowH_));
    int lastVis = std::min(static_cast<int>(flatRows_.size()) - 1,
                           (scrollY_ + (listBot - listTop)) / std::max(1, rowH_) + 1);

    for (int i = firstVis; i <= lastVis; ++i) {
        Node* n = flatRows_[i].node;
        const int depth = flatRows_[i].depth;
        const int ry = listTop + 4 + i * rowH_ - scrollY_;
        if (ry + rowH_ <= listTop || ry >= listBot) continue;

        if (n->kind == NodeKind::Separator) {
            ui26::FillRectSolid(dib, w, h, stride, DpiLayout::Scale(12, dpi), ry + DpiLayout::Scale(4, dpi),
                                w - rightReserve, ry + DpiLayout::Scale(5, dpi), pal.divider);
            if (!n->label.empty()) {
                HFONT oldF = static_cast<HFONT>(SelectObject(mem, fontSmall_ ? fontSmall_ : fontRegular_));
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
                RECT tr{ DpiLayout::Scale(12, dpi), ry + DpiLayout::Scale(8, dpi), w - rightReserve, ry + rowH_ };
                DrawTextW(mem, n->label.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(mem, oldF);
            }
            continue;
        }

        if (IsContainer(n->kind) && !n->hasChildrenProbed && !n->path.empty()) {
            ProbeHasChildren(n);
        }

        const bool isSel = (n == selectedNode_);
        const bool isHov = (i == hoveredRow_);

        const int px0 = DpiLayout::Scale(6, dpi);
        const int px1 = std::max(px0 + 4, w - rightReserve);
        if (isSel) {
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(px0), static_cast<float>(ry + 1),
                                    static_cast<float>(px1 - px0), static_cast<float>(rowH_ - 2),
                                    pillRad, pal.accentSoft);
            float barW = static_cast<float>(DpiLayout::Scale(3, dpi));
            float barH = static_cast<float>(rowH_ - DpiLayout::Scale(10, dpi));
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(px0 + 1), static_cast<float>(ry) + (rowH_ - barH) * 0.5f,
                                    barW, barH, barW * 0.5f, pal.accentTop);
        } else if (isHov) {
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(px0), static_cast<float>(ry + 1),
                                    static_cast<float>(px1 - px0), static_cast<float>(rowH_ - 2),
                                    pillRad, pal.hoverFill);
        }

        // Subtle vertical tree indentation guides for depth >= 1
        for (int g = 1; g <= depth; ++g) {
            int gx = padLeft + (g - 1) * indent + chevBoxW / 2;
            ui26::FillRectSolid(dib, w, h, stride, gx, ry, gx + 1, ry + rowH_,
                                (pal.divider & 0x00FFFFFFu) | 0x80000000u);
        }

        const int xBase = padLeft + depth * indent;
        const float cy = ry + rowH_ * 0.5f;

        // Expand/collapse chevron (only for container nodes that have subfolders or images)
        if (IsContainer(n->kind) && n->hasChildren) {
            float ccx = static_cast<float>(xBase + chevBoxW / 2);
            float arm = static_cast<float>(DpiLayout::Scale(3, dpi));
            float ct = std::max(1.2f, DpiLayout::Scale(13, dpi) / 10.0f);
            uint32_t chevCol = isSel ? pal.accentText : (isHov ? pal.textPrimary : pal.textMuted);
            if (n->expanded) {
                ui26::DrawLineAA(dib, w, h, stride, ccx - arm, cy - arm * 0.45f, ccx, cy + arm * 0.55f, ct, chevCol);
                ui26::DrawLineAA(dib, w, h, stride, ccx + arm, cy - arm * 0.45f, ccx, cy + arm * 0.55f, ct, chevCol);
            } else {
                ui26::DrawLineAA(dib, w, h, stride, ccx - arm * 0.45f, cy - arm, ccx + arm * 0.55f, cy, ct, chevCol);
                ui26::DrawLineAA(dib, w, h, stride, ccx - arm * 0.45f, cy + arm, ccx + arm * 0.55f, cy, ct, chevCol);
            }
        }

        // Vector icon
        float icx = static_cast<float>(xBase + chevBoxW + DpiLayout::Scale(7, dpi));
        uint32_t iCol = IconColorForNode(n, pal, isSel);
        ui26::DrawVectorIcon(dib, w, h, stride, IconForNode(n), icx, cy, iconSz, iCol, pal.toolbarBg);

        // Optional compact format badge on the right for ImageFile nodes
        int textRight = px1 - DpiLayout::Scale(6, dpi);
        if (n->kind == NodeKind::ImageFile && !n->extUpper.empty() && (px1 - (xBase + chevBoxW + iconGap)) > DpiLayout::Scale(85, dpi)) {
            HFONT badgeF = fontSmall_ ? fontSmall_ : fontRegular_;
            SIZE bSz = DpiLayout::MeasureText(mem, badgeF, n->extUpper);
            int bw = static_cast<int>(bSz.cx) + DpiLayout::Scale(8, dpi);
            int bh = DpiLayout::Scale(16, dpi);
            int bx = px1 - DpiLayout::Scale(6, dpi) - bw;
            int by = ry + (rowH_ - bh) / 2;
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(bx), static_cast<float>(by),
                                    static_cast<float>(bw), static_cast<float>(bh),
                                    static_cast<float>(DpiLayout::Scale(4, dpi)),
                                    isSel ? pal.popupBg : pal.chipFill);
            HFONT oldF = static_cast<HFONT>(SelectObject(mem, badgeF));
            SetTextColor(mem, ui26::ArgbToColorRef(isSel ? pal.accentText : pal.textMuted));
            RECT br{ bx, by, bx + bw, by + bh };
            DrawTextW(mem, n->extUpper.c_str(), -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(mem, oldF);
            textRight = bx - DpiLayout::Scale(6, dpi);
        }

        // Label text
        int textX = xBase + chevBoxW + iconGap;
        if (textX < textRight) {
            HFONT useFont = (isSel || n->kind == NodeKind::ThisPc)
                ? (fontBold_ ? fontBold_ : fontRegular_)
                : fontRegular_;
            HFONT oldF = static_cast<HFONT>(SelectObject(mem, useFont));
            uint32_t txtCol = isSel ? pal.textPrimary
                            : (isHov ? pal.textPrimary
                            : (n->kind == NodeKind::ImageFile ? pal.textPrimary : pal.textSecondary));
            SetTextColor(mem, ui26::ArgbToColorRef(txtCol));
            RECT tr{ textX, ry, textRight, ry + rowH_ };
            DrawTextW(mem, n->label.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(mem, oldF);
        }
    }

    // 3. Thin custom overlay scrollbar
    if (maxScrollY_ > 0 && scrollThumbRc_.bottom > scrollThumbRc_.top) {
        uint32_t thumbCol = (scrollDragging_ || scrollHovered_) ? pal.accentText : pal.borderSubtle;
        float tw = static_cast<float>(scrollThumbRc_.right - scrollThumbRc_.left);
        float th = static_cast<float>(scrollThumbRc_.bottom - scrollThumbRc_.top);
        ui26::FillRoundedRectAA(dib, w, h, stride,
                                static_cast<float>(scrollThumbRc_.left), static_cast<float>(scrollThumbRc_.top),
                                tw, th, tw * 0.5f, thumbCol);
    }

    // 4. Header bar
    ui26::FillRectSolid(dib, w, h, stride, 1, 0, w, headerH_, pal.popupBg);
    ui26::FillRectSolid(dib, w, h, stride, 1, headerH_ - 1, w, headerH_, pal.divider);

    const int hBtnSz = DpiLayout::Scale(24, dpi);
    const int hBtnGap = DpiLayout::Scale(2, dpi);
    const int hBtnY = (headerH_ - hBtnSz) / 2;
    int hbx = w - DpiLayout::Scale(8, dpi) - hBtnSz;
    headerBtnRc_[2] = { hbx, hBtnY, hbx + hBtnSz, hBtnY + hBtnSz };
    hbx -= hBtnSz + hBtnGap;
    headerBtnRc_[1] = { hbx, hBtnY, hbx + hBtnSz, hBtnY + hBtnSz };
    hbx -= hBtnSz + hBtnGap;
    headerBtnRc_[0] = { hbx, hBtnY, hbx + hBtnSz, hBtnY + hBtnSz };

    {
        HFONT oldF = static_cast<HFONT>(SelectObject(mem, fontBold_ ? fontBold_ : fontRegular_));
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
        RECT tr{ DpiLayout::Scale(12, dpi), 0, std::max<int>(DpiLayout::Scale(20, dpi), static_cast<int>(headerBtnRc_[0].left) - 6), headerH_ };
        DrawTextW(mem, i18n::Tr(L"Проводник", L"Explorer"), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(mem, oldF);
    }

    const ui26::IconId hdrIcons[3] = { ui26::IconId::TreeSync, ui26::IconId::TreeRefresh, ui26::IconId::WinClose };
    const float hIconSz = static_cast<float>(DpiLayout::Scale(13, dpi));
    for (int i = 0; i < 3; ++i) {
        const RECT& r = headerBtnRc_[i];
        bool hov = (hoveredHeaderBtn_ == i);
        if (hov) {
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(r.left), static_cast<float>(r.top),
                                    static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top),
                                    static_cast<float>(DpiLayout::Scale(6, dpi)), pal.hoverFill);
        }
        uint32_t fg = hov ? (i == 2 ? 0xFFF87171u : pal.iconHover) : pal.iconColor;
        ui26::DrawVectorIcon(dib, w, h, stride, hdrIcons[i],
                             (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f,
                             hIconSz, fg, hov ? pal.hoverFill : pal.popupBg);
    }

    // 5. Compact footer bar
    if (footerH_ > 0 && h > headerH_ + footerH_) {
        const int fy = h - footerH_;
        ui26::FillRectSolid(dib, w, h, stride, 1, fy, w, h, pal.statusBg);
        ui26::FillRectSolid(dib, w, h, stride, 1, fy, w, fy + 1, pal.divider);
        std::wstring fText = footerStatus_;
        if (fText.empty() && selectedNode_ && !selectedNode_->path.empty()) {
            fText = selectedNode_->path;
        }
        if (!fText.empty()) {
            HFONT oldF = static_cast<HFONT>(SelectObject(mem, fontSmall_ ? fontSmall_ : fontRegular_));
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
            RECT tr{ DpiLayout::Scale(12, dpi), fy + 1, w - DpiLayout::Scale(10, dpi), h };
            DrawTextW(mem, fText.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_NOPREFIX);
            SelectObject(mem, oldF);
        }
    }

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK FolderTreePanel::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    FolderTreePanel* self = reinterpret_cast<FolderTreePanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<FolderTreePanel*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->HandleMessage(msg, wParam, lParam);
}

LRESULT FolderTreePanel::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        if (parent_ && !IsZoomed(parent_)) {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT wr{};
            GetWindowRect(parent_, &wr);
            if (pt.x >= wr.right - 6 || pt.y >= wr.bottom - 6) return HTTRANSPARENT;
        }
        break;
    case WM_SIZE:
        ClampScroll();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd_, &ps);
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        Paint(hdc, rc.right - rc.left, rc.bottom - rc.top);
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd_, &pt);
            if (splitterDragging_ || IsPointOnSplitter(pt.x)) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                return TRUE;
            }
            if (HitTestHeaderBtn(pt.x, pt.y) >= 0) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        if (!mouseTracked_) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            mouseTracked_ = true;
        }
        if (splitterDragging_) {
            POINT spt{};
            GetCursorPos(&spt);
            int delta = splitterStartScreenX_ - spt.x;
            int newW = std::clamp(splitterStartWidth_ + delta, 180, 560);
            if (onWidthChanged_) onWidthChanged_(newW, false);
            return 0;
        }
        if (scrollDragging_ && maxScrollY_ > 0) {
            int trackH = std::max<int>(1, static_cast<int>((scrollTrackRc_.bottom - scrollTrackRc_.top) - (scrollThumbRc_.bottom - scrollThumbRc_.top)));
            int dy = y - scrollDragStartY_;
            scrollY_ = std::clamp(scrollDragStartOffset_ + static_cast<int>((static_cast<int64_t>(dy) * maxScrollY_) / trackH),
                                  0, maxScrollY_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        int newHBtn = HitTestHeaderBtn(x, y);
        bool newSbHov = IsPointOnScrollbar(x, y);
        int newRow = (newHBtn >= 0 || newSbHov || IsPointOnSplitter(x)) ? -1 : HitTestRow(y);
        if (newRow >= 0 && flatRows_[newRow].node->kind == NodeKind::Separator) newRow = -1;

        if (newHBtn != hoveredHeaderBtn_ || newRow != hoveredRow_ || newSbHov != scrollHovered_) {
            hoveredHeaderBtn_ = newHBtn;
            hoveredRow_ = newRow;
            scrollHovered_ = newSbHov;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        mouseTracked_ = false;
        if (hoveredHeaderBtn_ != -1 || hoveredRow_ != -1 || scrollHovered_) {
            hoveredHeaderBtn_ = -1;
            hoveredRow_ = -1;
            scrollHovered_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        SetFocus(hwnd_);

        if (IsPointOnSplitter(x)) {
            splitterDragging_ = true;
            POINT spt{};
            GetCursorPos(&spt);
            splitterStartScreenX_ = spt.x;
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            splitterStartWidth_ = rc.right - rc.left;
            SetCapture(hwnd_);
            return 0;
        }

        int hBtn = HitTestHeaderBtn(x, y);
        if (hBtn == 0) { if (onSyncCurrent_) onSyncCurrent_(); return 0; }
        if (hBtn == 1) { Refresh(); return 0; }
        if (hBtn == 2) { if (onCloseRequest_) onCloseRequest_(); return 0; }

        if (IsPointOnScrollbar(x, y)) {
            POINT pt{ x, y };
            if (PtInRect(&scrollThumbRc_, pt)) {
                scrollDragging_ = true;
                scrollDragStartY_ = y;
                scrollDragStartOffset_ = scrollY_;
                SetCapture(hwnd_);
            } else if (maxScrollY_ > 0) {
                int trackH = std::max<int>(1, static_cast<int>(scrollTrackRc_.bottom - scrollTrackRc_.top));
                float frac = std::clamp(static_cast<float>(y - scrollTrackRc_.top) / trackH, 0.0f, 1.0f);
                scrollY_ = static_cast<int>(frac * maxScrollY_);
                ClampScroll();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        int row = HitTestRow(y);
        if (row >= 0 && row < static_cast<int>(flatRows_.size())) {
            Node* n = flatRows_[row].node;
            if (n->kind == NodeKind::Separator) return 0;
            if (IsContainer(n->kind) && IsPointOnChevron(x, row)) {
                ToggleExpand(n);
            } else {
                ActivateNode(n);
            }
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        if (IsPointOnSplitter(x) || HitTestHeaderBtn(x, y) >= 0 || IsPointOnScrollbar(x, y)) return 0;
        int row = HitTestRow(y);
        if (row >= 0 && row < static_cast<int>(flatRows_.size())) {
            Node* n = flatRows_[row].node;
            if (n->kind == NodeKind::ImageFile) {
                ActivateNode(n);
            } else if (IsContainer(n->kind)) {
                ToggleExpand(n);
            }
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (splitterDragging_) {
            splitterDragging_ = false;
            ReleaseCapture();
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            if (onWidthChanged_) onWidthChanged_(rc.right - rc.left, true);
            return 0;
        }
        if (scrollDragging_) {
            scrollDragging_ = false;
            ReleaseCapture();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        return 0;
    case WM_CAPTURECHANGED:
        splitterDragging_ = false;
        scrollDragging_ = false;
        return 0;
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        int step = rowH_ * 3;
        scrollY_ -= (delta > 0 ? step : -step);
        ClampScroll();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_KEYDOWN: {
        int curIdx = -1;
        for (int i = 0; i < static_cast<int>(flatRows_.size()); ++i) {
            if (flatRows_[i].node == selectedNode_) { curIdx = i; break; }
        }
        switch (wParam) {
        case VK_DOWN: {
            int next = curIdx + 1;
            while (next < static_cast<int>(flatRows_.size()) && flatRows_[next].node->kind == NodeKind::Separator) ++next;
            if (next < static_cast<int>(flatRows_.size())) {
                selectedNode_ = flatRows_[next].node;
                EnsureRowVisible(next);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case VK_UP: {
            int prev = curIdx - 1;
            while (prev >= 0 && flatRows_[prev].node->kind == NodeKind::Separator) --prev;
            if (prev >= 0) {
                selectedNode_ = flatRows_[prev].node;
                EnsureRowVisible(prev);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case VK_RIGHT:
            if (selectedNode_ && IsContainer(selectedNode_->kind)) {
                if (!selectedNode_->expanded) {
                    ToggleExpand(selectedNode_);
                } else if (!selectedNode_->children.empty()) {
                    selectedNode_ = selectedNode_->children[0].get();
                    if (curIdx + 1 < static_cast<int>(flatRows_.size())) EnsureRowVisible(curIdx + 1);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            return 0;
        case VK_LEFT:
            if (selectedNode_) {
                if (IsContainer(selectedNode_->kind) && selectedNode_->expanded) {
                    ToggleExpand(selectedNode_);
                } else if (selectedNode_->parent) {
                    selectedNode_ = selectedNode_->parent;
                    for (int i = 0; i < static_cast<int>(flatRows_.size()); ++i) {
                        if (flatRows_[i].node == selectedNode_) { EnsureRowVisible(i); break; }
                    }
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            return 0;
        case VK_RETURN:
            if (selectedNode_) {
                ActivateNode(selectedNode_);
            }
            return 0;
        case VK_F5:
            Refresh();
            return 0;
        default:
            break;
        }
        break;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace pixpeek
