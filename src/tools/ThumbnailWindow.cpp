#include "CodecService.h"
#include "DpiLayout.h"
#include "EditorApi.h"
#include "FileList.h"
#include "ToolsApi.h"
#include "UiLang.h"
#include "../core/UtfUtils.h"
#include "../ui/StudioDialogKit.h"
#include <algorithm>
#include <atomic>
#include <commctrl.h>
#include <shlobj.h>
#include <thread>
#include <vector>

namespace pixpeek {

namespace {

constexpr UINT WM_THUMB_READY = WM_APP + 50;

struct ThumbReadyPayload {
    int index = 0;
    uint64_t generation = 0;
    HBITMAP hBmp = nullptr;
};

struct ThumbWindowState {
    HWND hwnd = nullptr;
    HWND edPath = nullptr;
    HWND btnBrowse = nullptr;
    HWND btnRefresh = nullptr;
    HWND btnBatch = nullptr;
    HWND btnSlide = nullptr;
    HWND lv = nullptr;
    HIMAGELIST imgList = nullptr;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    ui26::StudioDialogTheme theme;

    std::wstring folder;
    AppSettings settings;
    ToolsApi::OpenFileCallback onOpen;
    FileList fileList;

    int thumbW = 128;
    int thumbH = 128;

    std::atomic<uint64_t> gen{ 0 };
    std::atomic<bool> stopFlag{ false };
    std::thread worker;

    void StopWorker() {
        stopFlag.store(true);
        ++gen;
        if (worker.joinable()) worker.join();
    }

    static HBITMAP MakeThumbBitmap(const ImageBuffer& src, int tw, int th) {
        ImageBuffer scaled;
        double scale = std::min(static_cast<double>(tw) / src.width, static_cast<double>(th) / src.height);
        uint32_t nw = std::max(1u, static_cast<uint32_t>(src.width * scale + 0.5));
        uint32_t nh = std::max(1u, static_cast<uint32_t>(src.height * scale + 0.5));
        if (!ImageOps::Resize(src, nw, nh, ResampleFilter::Bilinear, scaled)) return nullptr;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = tw;
        bmi.bmiHeader.biHeight = -th;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP hBmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!hBmp || !bits) return nullptr;

        uint32_t* dst = static_cast<uint32_t*>(bits);
        for (int i = 0; i < tw * th; ++i) dst[i] = 0xFF28282Cu;

        int ox = (tw - static_cast<int>(nw)) / 2;
        int oy = (th - static_cast<int>(nh)) / 2;
        for (uint32_t y = 0; y < nh; ++y) {
            const uint8_t* sr = scaled.Row(y);
            uint8_t* dr = reinterpret_cast<uint8_t*>(dst + (oy + y) * tw + ox);
            std::memcpy(dr, sr, static_cast<size_t>(nw) * 4);
        }
        return hBmp;
    }

    void LoadFolder(const std::wstring& dir) {
        StopWorker();
        folder = dir;
        SetWindowTextW(edPath, dir.c_str());

        fileList.ScanDirectory(dir, settings.showHiddenFiles,
                               static_cast<SortOrder>(settings.sortOrder),
                               settings.sortDescending);

        ListView_DeleteAllItems(lv);
        if (imgList) ImageList_Destroy(imgList);
        imgList = ImageList_Create(thumbW, thumbH, ILC_COLOR32 | ILC_MASK,
                                   static_cast<int>(std::max<size_t>(1, fileList.Count())), 16);

        // Index 0 = placeholder icon
        ImageBuffer ph;
        ImageOps::CreateNew(thumbW, thumbH, 0x2A2A30, false, ph);
        HBITMAP phBmp = MakeThumbBitmap(ph, thumbW, thumbH);
        if (phBmp) {
            ImageList_Add(imgList, phBmp, nullptr);
            DeleteObject(phBmp);
        }
        ListView_SetImageList(lv, imgList, LVSIL_NORMAL);

        for (size_t i = 0; i < fileList.Count(); ++i) {
            const auto& e = fileList.Entries()[i];
            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_IMAGE;
            item.iItem = static_cast<int>(i);
            item.pszText = const_cast<LPWSTR>(e.fileName.c_str());
            item.iImage = 0;
            ListView_InsertItem(lv, &item);
        }

        stopFlag.store(false);
        uint64_t myGen = ++gen;
        std::vector<std::wstring> paths;
        paths.reserve(fileList.Count());
        for (const auto& e : fileList.Entries()) paths.push_back(e.fullPath);
        HWND targetHwnd = hwnd;
        int tw = thumbW, th = thumbH;

        worker = std::thread([this, paths = std::move(paths), myGen, targetHwnd, tw, th]() {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            for (size_t i = 0; i < paths.size(); ++i) {
                if (stopFlag.load() || gen.load() != myGen) break;
                AnimatedSequence seq;
                std::wstring err;
                if (CodecService::DecodeFile(paths[i], 0, tw, th, seq, err) && seq.IsValid()) {
                    HBITMAP hb = MakeThumbBitmap(seq.frames[0], tw, th);
                    if (hb) {
                        auto* p = new ThumbReadyPayload{ static_cast<int>(i), myGen, hb };
                        if (!PostMessageW(targetHwnd, WM_THUMB_READY, 0, reinterpret_cast<LPARAM>(p))) {
                            DeleteObject(hb);
                            delete p;
                            break;
                        }
                    }
                }
            }
            CoUninitialize();
        });
    }

    std::vector<std::wstring> SelectedPaths() const {
        std::vector<std::wstring> out;
        int idx = -1;
        while ((idx = ListView_GetNextItem(lv, idx, LVNI_SELECTED)) != -1) {
            if (const auto* e = fileList.At(static_cast<size_t>(idx))) {
                out.push_back(e->fullPath);
            }
        }
        return out;
    }
};

LRESULT CALLBACK ThumbWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ThumbWindowState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = static_cast<ThumbWindowState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;
        return TRUE;
    }
    case WM_CREATE: {
        UINT dpi = DpiLayout::GetWindowDpi(hwnd);
        st->theme.Init(st->settings.darkMode);
        st->font = DpiLayout::CreateUiFont(dpi, 9, false);
        st->fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
        DpiLayout::SetImmersiveDarkMode(hwnd, st->settings.darkMode);
        ui26::ApplyPixPeekWindowIcon(hwnd);

        auto addBtn = [&](const wchar_t* text, int id) {
            HWND b = CreateWindowExW(0, L"Button", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                                     0, 0, 80, 28,
                                     hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                     GetModuleHandleW(nullptr), nullptr);
            SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), FALSE);
            ui26::AttachStudioHover(b);
            return b;
        };

        st->edPath = CreateWindowExW(0, L"Edit", L"",
                                     WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                     0, 0, 420, 20,
                                     hwnd, reinterpret_cast<HMENU>(7001), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(st->edPath, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), FALSE);
        ui26::AttachStudioInputFocus(st->edPath);

        st->btnBrowse  = addBtn(i18n::Tr(L"Обзор папки...", L"Browse..."),  7002);
        st->btnRefresh = addBtn(i18n::Tr(L"Обновить",       L"Refresh"),    7003);
        st->btnBatch   = addBtn(i18n::Tr(L"В пакет",        L"Batch"),      7004);
        st->btnSlide   = addBtn(i18n::Tr(L"Слайд-шоу",      L"Slideshow"),  7005);

        st->lv = CreateWindowExW(0, WC_LISTVIEWW, L"",
                                 WS_CHILD | WS_VISIBLE | LVS_ICON | LVS_SHOWSELALWAYS | LVS_AUTOARRANGE,
                                 0, DpiLayout::Scale(46, dpi), 800, 500,
                                 hwnd, reinterpret_cast<HMENU>(7010), GetModuleHandleW(nullptr), nullptr);
        COLORREF lvBg = ui26::ArgbToColorRef(st->theme.pal.canvasBg);
        COLORREF lvFg = ui26::ArgbToColorRef(st->theme.pal.textPrimary);
        ListView_SetBkColor(st->lv, lvBg);
        ListView_SetTextBkColor(st->lv, lvBg);
        ListView_SetTextColor(st->lv, lvFg);
        SendMessageW(st->lv, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), FALSE);
        ui26::ApplyChildExplorerTheme(st->lv, st->settings.darkMode);

        st->LoadFolder(st->folder);
        return 0;
    }
    case WM_ERASEBKGND:
        if (st) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            RECT rc{}; GetClientRect(hwnd, &rc);
            UINT dpi = DpiLayout::GetWindowDpi(hwnd);
            int topH = DpiLayout::Scale(46, dpi);
            RECT topRc{ 0, 0, rc.right, topH };
            FillRect(hdc, &topRc, st->theme.bgBrush);
            HBRUSH divBr = CreateSolidBrush(ui26::ArgbToColorRef(st->theme.pal.divider));
            RECT divRc{ 0, topH - 1, rc.right, topH };
            FillRect(hdc, &divRc, divBr);
            DeleteObject(divBr);
            ui26::DrawStudioControlFrame(hdc, hwnd, st->edPath, st->theme.pal, dpi, st->theme.pal.toolbarBg);
            return 1;
        }
        break;
    case WM_PAINT:
        if (st) {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            UINT dpi = DpiLayout::GetWindowDpi(hwnd);
            ui26::DrawStudioControlFrame(hdc, hwnd, st->edPath, st->theme.pal, dpi, st->theme.pal.toolbarBg);
            EndPaint(hwnd, &ps);
            return 0;
        }
        break;
    case WM_CTLCOLOREDIT:
        if (st) return st->theme.HandleCtlColor(msg, reinterpret_cast<HDC>(wParam), false);
        break;
    case WM_DRAWITEM:
        if (st) {
            auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            ui26::DrawStudioOwnerButton(dis, st->theme.pal, dis->CtlID == 7005, st->font, st->fontBold, st->theme.pal.toolbarBg);
            return TRUE;
        }
        break;
    case WM_SIZE:
        if (st && st->lv) {
            UINT dpi = DpiLayout::GetWindowDpi(hwnd);
            auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };
            int topH = S(46);
            int bh = S(28), by = (topH - bh) / 2;
            int gap = S(6), pad = S(10);
            RECT rc{}; GetClientRect(hwnd, &rc);
            int cw = std::max(1, static_cast<int>(rc.right));
            int wSlide = S(96), wBatch = S(82), wRef = S(86), wBrowse = S(116);
            int rx = cw - pad;
            rx -= wSlide;  MoveWindow(st->btnSlide,   rx, by, wSlide,  bh, TRUE); rx -= gap;
            rx -= wBatch;  MoveWindow(st->btnBatch,   rx, by, wBatch,  bh, TRUE); rx -= gap;
            rx -= wRef;    MoveWindow(st->btnRefresh, rx, by, wRef,    bh, TRUE); rx -= gap;
            rx -= wBrowse; MoveWindow(st->btnBrowse,  rx, by, wBrowse, bh, TRUE); rx -= gap + S(4);
            int edW = std::max(S(120), rx - (pad + S(6)));
            MoveWindow(st->edPath, pad + S(6), by + S(5), edW, bh - S(10), TRUE);
            MoveWindow(st->lv, 0, topH, cw, std::max(1, static_cast<int>(rc.bottom) - topH), TRUE);
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        return 0;

    case WM_THUMB_READY: {
        auto* p = reinterpret_cast<ThumbReadyPayload*>(lParam);
        if (p) {
            if (st && p->generation == st->gen.load() && st->imgList && p->hBmp) {
                int imgIdx = ImageList_Add(st->imgList, p->hBmp, nullptr);
                if (imgIdx >= 0) {
                    LVITEMW item{};
                    item.mask = LVIF_IMAGE;
                    item.iItem = p->index;
                    item.iImage = imgIdx;
                    ListView_SetItem(st->lv, &item);
                }
            }
            if (p->hBmp) DeleteObject(p->hBmp);
            delete p;
        }
        return 0;
    }

    case WM_NOTIFY:
        if (st && reinterpret_cast<NMHDR*>(lParam)->idFrom == 7010) {
            auto* nm = reinterpret_cast<NMHDR*>(lParam);
            if (nm->code == NM_DBLCLK || nm->code == LVN_ITEMACTIVATE) {
                int sel = ListView_GetNextItem(st->lv, -1, LVNI_SELECTED);
                if (sel >= 0) {
                    if (const auto* e = st->fileList.At(static_cast<size_t>(sel))) {
                        if (st->onOpen) st->onOpen(e->fullPath);
                    }
                }
            }
        }
        return 0;

    case WM_COMMAND:
        if (!st) break;
        switch (LOWORD(wParam)) {
        case 7002: {
            IFileOpenDialog* pfd = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd))) && pfd) {
                DWORD o = 0; pfd->GetOptions(&o);
                pfd->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
                pfd->SetTitle(i18n::Tr(L"Выберите папку", L"Select Folder"));
                if (SUCCEEDED(pfd->Show(hwnd))) {
                    IShellItem* psi = nullptr;
                    if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                        PWSTR psz = nullptr;
                        if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                            st->LoadFolder(psz);
                            CoTaskMemFree(psz);
                        }
                        psi->Release();
                    }
                }
                pfd->Release();
            }
            return 0;
        }
        case 7003: {
            int len = GetWindowTextLengthW(st->edPath);
            std::wstring p(len, L'\0');
            if (len > 0) GetWindowTextW(st->edPath, &p[0], len + 1);
            if (DirectoryExists(p)) st->LoadFolder(p);
            return 0;
        }
        case 7004: {
            auto files = st->SelectedPaths();
            if (files.empty()) {
                for (const auto& e : st->fileList.Entries()) files.push_back(e.fullPath);
            }
            ToolsApi::ShowBatchDialog(hwnd, files, st->settings);
            return 0;
        }
        case 7005: {
            auto files = st->SelectedPaths();
            if (files.empty()) {
                for (const auto& e : st->fileList.Entries()) files.push_back(e.fullPath);
            }
            SlideshowConfig sc;
            sc.files = std::move(files);
            sc.intervalSec = st->settings.slideIntervalSec;
            sc.loop = st->settings.slideLoop;
            if (!sc.files.empty()) ToolsApi::RunSlideshowWindow(hwnd, sc, st->settings);
            return 0;
        }
        }
        break;

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_DESTROY:
        if (st) {
            st->StopWorker();
            if (st->imgList) ImageList_Destroy(st->imgList);
            if (st->font) DeleteObject(st->font);
            if (st->fontBold) DeleteObject(st->fontBold);
            st->theme.Destroy();
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete st;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

void ToolsApi::ShowThumbnailsWindow(HWND parent, const std::wstring& initialFolder,
                                    const AppSettings& settings,
                                    OpenFileCallback onOpenFile) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ThumbWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"PixPeekThumbnailsWindow";
        RegisterClassExW(&wc);
        reg = true;
    }

    auto* st = new ThumbWindowState();
    st->folder = initialFolder.empty() ? GetExeDirectory() : initialFolder;
    st->settings = settings;
    st->onOpen = std::move(onOpenFile);
    st->thumbW = std::clamp(settings.thumbWidth, 64, 256);
    st->thumbH = std::clamp(settings.thumbHeight, 64, 256);

    HWND hw = CreateWindowExW(
        0, L"PixPeekThumbnailsWindow", i18n::Tr(L"Миниатюры — PixPeek", L"Thumbnails — PixPeek"),
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 900, 640,
        parent, nullptr, GetModuleHandleW(nullptr), st);
    if (!hw) delete st;
}

} // namespace pixpeek
