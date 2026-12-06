#include "ViewerWindow.h"
#include "DpiLayout.h"
#include "PaintPopups.h"
#include "ResidentHost.h"
#include "RussianStrings.h"
#include "ToolsApi.h"
#include "UiIds.h"
#include "ViewerDialogs.h"
#include "WinIntegration.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <commctrl.h>
#include <commdlg.h>
#include <cstdio>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

namespace pixpeek {

namespace {

constexpr int IDC_CANVAS = 5001;
constexpr int IDC_STATUSBAR = 5002;
constexpr int IDC_TOOLBAR = 5003;
constexpr int IDC_MENUSTRIP = 5004;
constexpr int IDC_PAINTSIDEBAR = 5005;
constexpr int IDC_TOOLOPTS = 5006;
constexpr int IDC_FOLDERTREE = 5007;
constexpr UINT WM_APP_DEFERRED_INIT = WM_APP + 42;
constexpr UINT WM_APP_FULLRES_READY = WM_APP + 43;
constexpr UINT_PTR kAnimTimerId = 2001;
constexpr UINT_PTR kAutoViewTimerId = 2002;
constexpr UINT_PTR kFsCursorTimerId = 2003;
constexpr UINT_PTR kHoverStatusTimerId = 2004;
constexpr UINT_PTR kTextCaretTimerId = 2005;
constexpr UINT_PTR kJumpListTimerId = 2006;

std::vector<ViewerWindow*> g_openViewers;
ViewerWindow* g_parkedViewer = nullptr;

const wchar_t* GetOpenFilter() noexcept {
    if (i18n::IsEnglish()) {
        return L"All Images\0"
            L"*.jpg;*.jpeg;*.jpe;*.jfif;*.png;*.apng;*.bmp;*.dib;*.ecw;*.emf;*.gif;*.webp;*.tif;*.tiff;*.ico;*.cur;*.svg;*.svgz;*.avif;*.heic;*.heif;*.jxl;*.jp2;*.j2k;*.j2c;*.jls;*.qoi;*.tga;*.pcx;*.pbm;*.pgm;*.ppm;*.pnm;*.pdf;*.raw;*.cr2;*.cr3;*.nef;*.arw;*.dng;*.orf;*.rw2;*.raf;*.pef;*.srw\0"
            L"JPEG / JPEG XL / JP2 / JLS / ECW\0*.jpg;*.jpeg;*.jpe;*.jfif;*.jxl;*.jp2;*.j2k;*.j2c;*.jls;*.ecw\0"
            L"PNG / APNG / QOI / WebP / GIF\0*.png;*.apng;*.qoi;*.webp;*.gif\0"
            L"BMP / TGA / PCX / Netpbm (PBM/PGM/PPM)\0*.bmp;*.dib;*.tga;*.pcx;*.pbm;*.pgm;*.ppm;*.pnm\0"
            L"HEIC / AVIF (*.heic;*.heif;*.avif)\0*.heic;*.heif;*.avif\0"
            L"PDF / EMF / SVG / TIFF / ICO\0*.pdf;*.emf;*.svg;*.svgz;*.tif;*.tiff;*.ico;*.cur\0"
            L"RAW (*.raw;*.cr2;*.cr3;*.nef;*.arw;*.dng;*.orf;*.rw2;*.raf)\0*.raw;*.cr2;*.cr3;*.nef;*.arw;*.dng;*.orf;*.rw2;*.raf;*.pef;*.srw\0"
            L"All Files (*.*)\0*.*\0\0";
    }
    return L"Все изображения\0"
        L"*.jpg;*.jpeg;*.jpe;*.jfif;*.png;*.apng;*.bmp;*.dib;*.ecw;*.emf;*.gif;*.webp;*.tif;*.tiff;*.ico;*.cur;*.svg;*.svgz;*.avif;*.heic;*.heif;*.jxl;*.jp2;*.j2k;*.j2c;*.jls;*.qoi;*.tga;*.pcx;*.pbm;*.pgm;*.ppm;*.pnm;*.pdf;*.raw;*.cr2;*.cr3;*.nef;*.arw;*.dng;*.orf;*.rw2;*.raf;*.pef;*.srw\0"
        L"JPEG / JPEG XL / JP2 / JLS / ECW\0*.jpg;*.jpeg;*.jpe;*.jfif;*.jxl;*.jp2;*.j2k;*.j2c;*.jls;*.ecw\0"
        L"PNG / APNG / QOI / WebP / GIF\0*.png;*.apng;*.qoi;*.webp;*.gif\0"
        L"BMP / TGA / PCX / Netpbm (PBM/PGM/PPM)\0*.bmp;*.dib;*.tga;*.pcx;*.pbm;*.pgm;*.ppm;*.pnm\0"
        L"HEIC / AVIF (*.heic;*.heif;*.avif)\0*.heic;*.heif;*.avif\0"
        L"PDF / EMF / SVG / TIFF / ICO\0*.pdf;*.emf;*.svg;*.svgz;*.tif;*.tiff;*.ico;*.cur\0"
        L"RAW (*.raw;*.cr2;*.cr3;*.nef;*.arw;*.dng;*.orf;*.rw2;*.raf)\0*.raw;*.cr2;*.cr3;*.nef;*.arw;*.dng;*.orf;*.rw2;*.raf;*.pef;*.srw\0"
        L"Все файлы (*.*)\0*.*\0\0";
}

const wchar_t* kSaveFilter =
    L"PNG — Portable Network Graphics (*.png)\0*.png\0"
    L"JPG — JPEG Format (*.jpg)\0*.jpg;*.jpeg\0"
    L"WEBP — WebP Format (*.webp)\0*.webp\0"
    L"BMP — Windows Bitmap (*.bmp)\0*.bmp\0"
    L"ECW — Enhanced Compressed Wavelet (*.ecw)\0*.ecw\0"
    L"EMF — Enhanced Windows Metafile (*.emf)\0*.emf\0"
    L"GIF — CompuServe GIF (*.gif)\0*.gif\0"
    L"ICO — Windows Icon (*.ico)\0*.ico\0"
    L"JLS — JPEG-LS Format (*.jls)\0*.jls\0"
    L"JP2 — JPEG 2000 Format (*.jp2)\0*.jp2;*.j2k\0"
    L"JXL — JPEG XL Format (*.jxl)\0*.jxl\0"
    L"PCX — Zsoft Paintbrush (*.pcx)\0*.pcx\0"
    L"PBM — Portable BitMap (*.pbm)\0*.pbm\0"
    L"PDF — Portable Document Format (*.pdf)\0*.pdf\0"
    L"PGM — Portable GrayMap (*.pgm)\0*.pgm\0"
    L"PPM — Portable PixelMap (*.ppm)\0*.ppm\0"
    L"QOI — Quite OK Image (*.qoi)\0*.qoi\0"
    L"RAW — RAW Image Data (*.raw)\0*.raw\0"
    L"TGA — Truevision Targa (*.tga)\0*.tga\0"
    L"TIF — Tagged Image File Format (*.tif)\0*.tif;*.tiff\0\0";

struct SaveFilterEntry {
    const wchar_t* ext;
    ImageFormat fmt;
};

constexpr SaveFilterEntry kSaveFilterEntries[] = {
    { L"png",  ImageFormat::Png  },
    { L"jpg",  ImageFormat::Jpeg },
    { L"webp", ImageFormat::Webp },
    { L"bmp",  ImageFormat::Bmp  },
    { L"ecw",  ImageFormat::Ecw  },
    { L"emf",  ImageFormat::Emf  },
    { L"gif",  ImageFormat::Gif  },
    { L"ico",  ImageFormat::Ico  },
    { L"jls",  ImageFormat::Jls  },
    { L"jp2",  ImageFormat::Jp2  },
    { L"jxl",  ImageFormat::Jxl  },
    { L"pcx",  ImageFormat::Pcx  },
    { L"pbm",  ImageFormat::Pbm  },
    { L"pdf",  ImageFormat::Pdf  },
    { L"pgm",  ImageFormat::Pgm  },
    { L"ppm",  ImageFormat::Ppm  },
    { L"qoi",  ImageFormat::Qoi  },
    { L"raw",  ImageFormat::Raw  },
    { L"tga",  ImageFormat::Tga  },
    { L"tif",  ImageFormat::Tiff },
};

std::wstring FormatSizeRu(uint64_t bytes) {
    wchar_t buf[64];
    if (bytes < 1024) {
        swprintf_s(buf, i18n::Tr(L"%llu Б", L"%llu B"), static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024 * 1024) {
        swprintf_s(buf, i18n::Tr(L"%.1f КБ", L"%.1f KB"), bytes / 1024.0);
    } else {
        swprintf_s(buf, i18n::Tr(L"%.2f МБ", L"%.2f MB"), bytes / (1024.0 * 1024.0));
    }
    return buf;
}

bool IsOnParentResizeBorder(HWND parent, LPARAM lParam) {
    if (!parent || IsZoomed(parent)) return false;
    POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
    RECT wr{};
    GetWindowRect(parent, &wr);
    const int bw = 7;
    return (pt.x < wr.left + bw || pt.x >= wr.right - bw ||
            pt.y < wr.top + bw  || pt.y >= wr.bottom - bw);
}

bool ChooseFolderDialog(HWND owner, const std::wstring& title, std::wstring& outFolder) {
    IFileOpenDialog* pfd = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd))) && pfd) {
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        pfd->SetTitle(title.c_str());
        bool ok = false;
        if (SUCCEEDED(pfd->Show(owner))) {
            IShellItem* psi = nullptr;
            if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    outFolder = psz;
                    CoTaskMemFree(psz);
                    ok = true;
                }
                psi->Release();
            }
        }
        pfd->Release();
        return ok;
    }
    return false;
}

} // namespace

ViewerWindow::ViewerWindow(HINSTANCE hInst, const IniResolution& iniRes,
                           LifecycleCallback onOpened, LifecycleCallback onClosed)
    : hInst_(hInst), iniRes_(iniRes), onOpened_(std::move(onOpened)), onClosed_(std::move(onClosed)) {
    iniCfg_.Load(iniRes_, settings_);
    i18n::SetEnglish(settings_.englishUi);
    undoStack_.SetMaxSteps(settings_.undoSteps);
}

ViewerWindow::~ViewerWindow() {
    ui::DestroyHoverTooltip();
    StopPreloaderThread();
    ClearPreloadCache();
    ReleaseSplashFrame();
    sequence_.Clear();
    ClearAllUndoAndPaintLayer();
    overlay_.ClearAll();
    if (uiFont_) { DeleteObject(uiFont_); uiFont_ = nullptr; }
    if (uiFontBold_) { DeleteObject(uiFontBold_); uiFontBold_ = nullptr; }
    if (uiFontSmall_) { DeleteObject(uiFontSmall_); uiFontSmall_ = nullptr; }
    if (menuBgBrush_) { DeleteObject(menuBgBrush_); menuBgBrush_ = nullptr; }
    if (optEditBgBrush_) { DeleteObject(optEditBgBrush_); optEditBgBrush_ = nullptr; }
    if (menuBar_) { DestroyMenu(menuBar_); menuBar_ = nullptr; }
}

void ViewerWindow::ReleaseSplashFrame() {
    if (splashDc_ && splashOldBmp_) {
        SelectObject(splashDc_, splashOldBmp_);
        splashOldBmp_ = nullptr;
    }
    if (splashBmp_) { DeleteObject(splashBmp_); splashBmp_ = nullptr; }
    if (splashDc_) { DeleteDC(splashDc_); splashDc_ = nullptr; }
    splashW_ = 0;
    splashH_ = 0;
    splashMode_ = false;
}

void ViewerWindow::RenderSplashFrameToRam(int w, int h) {
    if (!hwnd_ || w <= 0 || h <= 0) return;
    RECT cli{};
    GetClientRect(hwnd_, &cli);
    int cw = std::max(1, static_cast<int>(cli.right - cli.left));
    int ch = std::max(1, static_cast<int>(cli.bottom - cli.top));
    if (cw <= 1 || ch <= 1) { cw = w; ch = h; }

    ReleaseSplashFrame();
    splashDc_ = CreateCompatibleDC(nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = cw;
    bmi.bmiHeader.biHeight = -ch;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    splashBmp_ = CreateDIBSection(splashDc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!splashBmp_ || !bits) {
        ReleaseSplashFrame();
        return;
    }
    splashOldBmp_ = SelectObject(splashDc_, splashBmp_);
    splashW_ = cw;
    splashH_ = ch;

    // Make sure children are laid out for this exact size so every strip matches 1:1
    splashMode_ = false;
    LayoutChildren();

    auto paintChildAt = [&](HWND child, auto&& drawFn) {
        if (!child || !IsWindowVisible(child)) return;
        RECT r{};
        GetWindowRect(child, &r);
        MapWindowPoints(HWND_DESKTOP, hwnd_, reinterpret_cast<LPPOINT>(&r), 2);
        int rw = r.right - r.left, rh = r.bottom - r.top;
        if (rw <= 0 || rh <= 0) return;
        POINT oldOrg{};
        SetViewportOrgEx(splashDc_, r.left, r.top, &oldOrg);
        drawFn(splashDc_, rw, rh);
        SetViewportOrgEx(splashDc_, oldOrg.x, oldOrg.y, nullptr);
    };

    paintChildAt(menuStripHwnd_, [this](HDC dc, int rw, int rh) { PaintMenuStrip(dc, rw, rh); });
    paintChildAt(toolbarHwnd_,   [this](HDC dc, int rw, int rh) { PaintToolbarBg(dc, rw, rh); });
    paintChildAt(statusHwnd_,    [this](HDC dc, int rw, int rh) { PaintStatusBar(dc, rw, rh); });
    paintChildAt(canvas_.Hwnd(), [this](HDC dc, int, int) {
        SendMessageW(canvas_.Hwnd(), WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
    });

    // Free canvas's own backbuffer while parked so RAM stays ultra-low (~5 MB total!)
    canvas_.ReleaseBackbuffer();

    // Hide children while parked in splashMode_ so waking the window does ONE single BitBlt (< 0.3 ms!)
    if (menuStripHwnd_) ShowWindow(menuStripHwnd_, SW_HIDE);
    if (toolbarHwnd_) ShowWindow(toolbarHwnd_, SW_HIDE);
    if (statusHwnd_) ShowWindow(statusHwnd_, SW_HIDE);
    if (canvas_.Hwnd()) ShowWindow(canvas_.Hwnd(), SW_HIDE);
    splashMode_ = true;
}

void ViewerWindow::PrewarmHiddenWindow(HINSTANCE hInst, const IniResolution& iniRes) {
    if (g_parkedViewer || !g_openViewers.empty()) return;

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
        wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(101));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(9, 12, 17));
        wc.lpszClassName = L"PixPeekMainWindow";
        RegisterClassExW(&wc);
        reg = true;
    }

    auto* vw = new ViewerWindow(hInst, iniRes, nullptr, nullptr);
    int x = vw->settings_.winX;
    int y = vw->settings_.winY;
    int w = (vw->settings_.winW < 680) ? 1200 : std::clamp(vw->settings_.winW, 680, 3840);
    int h = (vw->settings_.winH < 480) ? 760  : std::clamp(vw->settings_.winH, 480, 2160);
    HWND hwnd = CreateWindowExW(
        WS_EX_ACCEPTFILES,
        L"PixPeekMainWindow",
        ru::kAppTitle,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        x, y, w, h,
        nullptr, nullptr, hInst, vw);
    if (!hwnd) {
        delete vw;
        return;
    }
    // Pre-render the complete empty UI bitmap into RAM for instant sub-millisecond display!
    vw->RenderSplashFrameToRam(w, h);
    g_parkedViewer = vw;
}

void ViewerWindow::DestroyParkedWindow() {
    if (g_parkedViewer) {
        ViewerWindow* vw = g_parkedViewer;
        g_parkedViewer = nullptr;
        if (vw->hwnd_ && IsWindow(vw->hwnd_)) {
            DestroyWindow(vw->hwnd_);
        } else {
            delete vw;
        }
    }
}

ViewerWindow* ViewerWindow::OpenNewWindow(HINSTANCE hInst,
                                          const CliOptions& opts,
                                          const IniResolution& iniRes,
                                          LifecycleCallback onOpened,
                                          LifecycleCallback onClosed) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
        wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(101));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(9, 12, 17));
        wc.lpszClassName = L"PixPeekMainWindow";
        RegisterClassExW(&wc);
        reg = true;
    }

    // Single-instance reuse if /one and an open viewer already exists
    if (opts.oneInstance && !g_openViewers.empty()) {
        ViewerWindow* existing = g_openViewers.back();
        existing->ApplyCliOptions(opts);
        ShowWindow(existing->hwnd_, SW_SHOWNORMAL);
        SetForegroundWindow(existing->hwnd_);
        return existing;
    }

    // ULTRA-FAST INSTANT RAM-SNAPSHOT WAKE from parked pre-warmed resident window!
    if (g_parkedViewer && g_parkedViewer->hwnd_ && IsWindow(g_parkedViewer->hwnd_)) {
        ViewerWindow* vw = g_parkedViewer;
        g_parkedViewer = nullptr;
        vw->onOpened_ = std::move(onOpened);
        vw->onClosed_ = std::move(onClosed);
        vw->iniRes_ = iniRes;

        const bool customGeom = (opts.hasPos || opts.hasDisplay || opts.fullscreen);
        if (customGeom) {
            vw->splashMode_ = false;
            if (opts.hasPos || opts.hasDisplay) {
                int x = opts.hasDisplay ? opts.dispX : opts.posX;
                int y = opts.hasDisplay ? opts.dispY : opts.posY;
                int w = (opts.hasDisplay && opts.dispW > 100) ? opts.dispW : std::clamp(vw->settings_.winW, 320, 3840);
                int h = (opts.hasDisplay && opts.dispH > 100) ? opts.dispH : std::clamp(vw->settings_.winH, 240, 2160);
                SetWindowPos(vw->hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            vw->LayoutChildren();
            g_openViewers.push_back(vw);
            if (vw->onOpened_) vw->onOpened_();
            vw->ApplyCliOptions(opts);
            vw->UpdateTitleAndStatus();
            DpiLayout::SetWindowCloaked(vw->hwnd_, true);
            ShowWindow(vw->hwnd_, vw->settings_.winMaximized && !opts.hasDisplay ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
            RedrawWindow(vw->hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
            DpiLayout::SetWindowCloaked(vw->hwnd_, false);
            SetForegroundWindow(vw->hwnd_);
            SetFocus(vw->hwnd_);
            if (!vw->chromeHydrated_ || vw->pendingDirScan_) {
                PostMessageW(vw->hwnd_, WM_APP_DEFERRED_INIT, 0, 0);
            }
            return vw;
        }

        // Phase 1: Instant single-BitBlt display of pre-rendered RAM UI bitmap (< 0.5 ms!)
        g_openViewers.push_back(vw);
        if (vw->onOpened_) vw->onOpened_();

        vw->deferredOpts_ = opts;
        vw->hasDeferredOpts_ = (!opts.inputPath.empty() || opts.clipPaste || opts.openThumbs ||
                                !opts.slideshowTarget.empty() || opts.hasHideMask || !opts.titleOverride.empty());

        DpiLayout::SetWindowCloaked(vw->hwnd_, true);
        ShowWindow(vw->hwnd_, vw->settings_.winMaximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
        UpdateWindow(vw->hwnd_); // Paints splashBmp_ in ONE BitBlt!
        DpiLayout::SetWindowCloaked(vw->hwnd_, false);
        SetForegroundWindow(vw->hwnd_);
        SetFocus(vw->hwnd_);

        // Phase 2: Hydrate interactive strips, menus, and any CLI file asynchronously AFTER pixels are on screen!
        PostMessageW(vw->hwnd_, WM_APP_DEFERRED_INIT, 0, 0);
        return vw;
    }

    auto* vw = new ViewerWindow(hInst, iniRes, std::move(onOpened), std::move(onClosed));
    vw->launchedWithDisplayGeom_ = opts.hasDisplay;
    int defW = (vw->settings_.winW < 680) ? 1200 : std::clamp(vw->settings_.winW, 680, 3840);
    int defH = (vw->settings_.winH < 480) ? 760  : std::clamp(vw->settings_.winH, 480, 2160);
    int x = opts.hasPos ? opts.posX : vw->settings_.winX;
    int y = opts.hasPos ? opts.posY : vw->settings_.winY;
    int w = opts.hasDisplay && opts.dispW > 100 ? opts.dispW : defW;
    int h = opts.hasDisplay && opts.dispH > 100 ? opts.dispH : defH;
    if (opts.hasDisplay) {
        x = opts.dispX;
        y = opts.dispY;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_ACCEPTFILES,
        L"PixPeekMainWindow",
        ru::kAppTitle,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        x, y, w, h,
        nullptr, nullptr, hInst, vw);
    if (!hwnd) {
        delete vw;
        return nullptr;
    }

    g_openViewers.push_back(vw);
    if (vw->onOpened_) vw->onOpened_();

    vw->ApplyCliOptions(opts);
    DpiLayout::SetWindowCloaked(hwnd, true);
    ShowWindow(hwnd, vw->settings_.winMaximized && !opts.hasDisplay ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    DpiLayout::SetWindowCloaked(hwnd, false);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    PostMessageW(hwnd, WM_APP_DEFERRED_INIT, 0, 0);
    return vw;
}

bool ViewerWindow::TranslateActiveAccelerator(MSG* msg) {
    if (!msg) return false;
    if (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) {
        HWND root = GetAncestor(msg->hwnd, GA_ROOT);
        for (ViewerWindow* vw : g_openViewers) {
            if (vw->hwnd_ == root) {
                // Only intercept if focus is not inside a numeric/text Win32 Edit control
                wchar_t cls[32]{};
                GetClassNameW(msg->hwnd, cls, 32);
                if (_wcsicmp(cls, L"Edit") == 0) return false;
                if (_wcsicmp(cls, L"PixPeekFolderTree") == 0) {
                    UINT vk = static_cast<UINT>(msg->wParam);
                    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    if (!ctrl && (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_RETURN || vk == VK_F5)) {
                        return false;
                    }
                }
                if (vw->textEditing_ && vw->textFloatActive_) {
                    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    // Handle control/editing keys directly; return false for printable keys so
                    // TranslateMessage produces localized WM_CHAR (Cyrillic + English + symbols)!
                    return vw->HandleInlineTextKey(static_cast<UINT>(msg->wParam), ctrl, shift);
                }
                if (vw->HandleKeyDown(static_cast<UINT>(msg->wParam), msg->lParam)) {
                    return true;
                }
            }
        }
    }
    return false;
}

void ViewerWindow::ApplyCliOptions(const CliOptions& opts) {
    if (opts.hasHideMask) {
        if (opts.hideMask & 1) settings_.showToolbar = false;
        if (opts.hideMask & 2) settings_.showStatusBar = false;
        if (opts.hideMask & 4) settings_.showMenuBar = false;
        if (opts.hideMask & 8) settings_.showCaption = false;
        ApplyThemeAndChrome();
    }
    if (opts.bestFitDesktop) {
        settings_.fitMode = FitMode::FitAllToDesktop;
    }
    if (!opts.inputPath.empty()) {
        uint32_t pg = opts.pageNumber > 0 ? static_cast<uint32_t>(opts.pageNumber - 1) : 0u;
        LoadFile(opts.inputPath, pg, true, !chromeHydrated_);
    } else if (opts.clipPaste) {
        CmdPaste(true);
    }
    if (opts.hasDisplay && opts.dispZoom > 0) {
        canvas_.SetZoom(opts.dispZoom / 100.0);
        canvas_.SetScrollOffsets(opts.dispScrollX, opts.dispScrollY);
    }
    if (!opts.titleOverride.empty()) {
        SetWindowTextW(hwnd_, opts.titleOverride.c_str());
        lastWindowTitle_ = opts.titleOverride;
    }
    if (opts.fullscreen || settings_.startFullscreen) {
        exitAppOnFsEscape_ = opts.fullscreenExit;
        EnterFullscreen();
    }
    if (opts.openThumbs) {
        std::wstring dir = !currentPath_.empty() ? GetDirectoryName(currentPath_) : opts.inputPath;
        if (dir.empty()) dir = GetExeDirectory();
        ToolsApi::ShowThumbnailsWindow(hwnd_, dir, settings_, [this](const std::wstring& p) {
            LoadFile(p, 0, true);
        });
    }
    if (!opts.slideshowTarget.empty()) {
        SlideshowConfig sc;
        sc.intervalSec = settings_.slideIntervalSec;
        sc.randomOrder = opts.slideshowRandom || settings_.slideRandom;
        sc.loop = !opts.closeSlideshow && settings_.slideLoop;
        sc.closeAfterLast = opts.closeSlideshow;
        sc.fullscreen = true;
        if (DirectoryExists(opts.slideshowTarget)) {
            FileList fl;
            fl.ScanDirectory(opts.slideshowTarget, settings_.showHiddenFiles,
                             static_cast<SortOrder>(settings_.sortOrder), settings_.sortDescending);
            for (const auto& e : fl.Entries()) sc.files.push_back(e.fullPath);
        } else if (FileExists(opts.slideshowTarget)) {
            std::vector<uint8_t> raw;
            if (ReadWholeFile(opts.slideshowTarget, raw)) {
                std::wstring txt = Utf8ToWide(std::string(reinterpret_cast<char*>(raw.data()), raw.size()));
                size_t p = 0;
                while (p < txt.size()) {
                    size_t nl = txt.find(L'\n', p);
                    if (nl == std::wstring::npos) nl = txt.size();
                    std::wstring line = Trim(txt.substr(p, nl - p));
                    if (!line.empty() && FileExists(line)) sc.files.push_back(line);
                    p = nl + 1;
                }
            }
        }
        if (!sc.files.empty()) {
            ToolsApi::RunSlideshowWindow(hwnd_, sc, settings_);
        }
    }
}

void ViewerWindow::CreateMenus() {
    using namespace ui;
    if (menuBar_) {
        DestroyMenu(menuBar_);
        menuBar_ = nullptr;
    }
    menuBar_ = CreateMenu();

    // Файл
    HMENU mFile = CreatePopupMenu();
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_OPEN, ru::kFileOpen);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_REOPEN, ru::kFileReopen);
    HMENU mRecent = CreatePopupMenu();
    if (settings_.recentFiles.empty()) {
        AppendMenuW(mRecent, MF_STRING | MF_GRAYED, 0, ru::kFileRecentEmpty);
    } else {
        for (size_t i = 0; i < std::min<size_t>(settings_.recentFiles.size(), 15); ++i) {
            AppendMenuW(mRecent, MF_STRING, ID_CMD_RECENT_BASE + i, settings_.recentFiles[i].c_str());
        }
        AppendMenuW(mRecent, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(mRecent, MF_STRING, ID_CMD_RECENT_CLEAR, ru::kFileRecentClear);
    }
    AppendMenuW(mFile, MF_POPUP, reinterpret_cast<UINT_PTR>(mRecent), ru::kFileRecent);
    AppendMenuW(mFile, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_THUMBS, ru::kFileThumbs);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_SLIDESHOW, ru::kFileSlideshow);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_SLIDESHOW_CUR, ru::kFileSlideshowCur);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_BATCH, ru::kFileBatch);
    AppendMenuW(mFile, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_RENAME, ru::kFileRename);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_MOVE, ru::kFileMove);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_COPY, ru::kFileCopy);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_DELETE, ru::kFileDelete);
    AppendMenuW(mFile, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_SAVE, ru::kFileSave);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_SAVE_AS, ru::kFileSaveAs);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_SAVE_SELECTION, ru::kFileSaveSel);
    AppendMenuW(mFile, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_PRINT, ru::kFilePrint);
    AppendMenuW(mFile, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFile, MF_STRING, ID_CMD_FILE_EXIT, ru::kFileExit);
    AppendMenuW(menuBar_, MF_POPUP, reinterpret_cast<UINT_PTR>(mFile), ru::kMenuFile);

    // Правка / Edit
    HMENU mEdit = CreatePopupMenu();
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_UNDO, ru::kEditUndo);
    AppendMenuW(mEdit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_CUSTOM_SEL, ru::kEditCustomSel);
    HMENU mRatio = CreatePopupMenu();
    AppendMenuW(mRatio, MF_STRING, ID_CMD_EDIT_SEL_RATIO_1_1, i18n::Tr(L"1:1 (квадрат)", L"1:1 (Square)"));
    AppendMenuW(mRatio, MF_STRING, ID_CMD_EDIT_SEL_RATIO_4_3, L"4:3");
    AppendMenuW(mRatio, MF_STRING, ID_CMD_EDIT_SEL_RATIO_3_2, L"3:2");
    AppendMenuW(mRatio, MF_STRING, ID_CMD_EDIT_SEL_RATIO_16_9, L"16:9");
    AppendMenuW(mEdit, MF_POPUP, reinterpret_cast<UINT_PTR>(mRatio), ru::kEditMaxSelRatio);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_SELECT_ALL, ru::kEditSelectAll);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_INSERT_TEXT, ru::kEditInsertText);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_PAINT_PANEL, ru::kEditPaintPanel);
    AppendMenuW(mEdit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_CUT, ru::kEditCut);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_CROP, ru::kEditCrop);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_AUTOCROP, ru::kEditAutoCrop);
    AppendMenuW(mEdit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_COPY, ru::kEditCopy);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_PASTE, ru::kEditPaste);
    AppendMenuW(mEdit, MF_STRING, ID_CMD_EDIT_PASTE_NATIVE_1TO1, ru::kEditPasteNative);
    HMENU mPasteSide = CreatePopupMenu();
    AppendMenuW(mPasteSide, MF_STRING, ID_CMD_EDIT_PASTE_RIGHT, ru::kEditPasteRight);
    AppendMenuW(mPasteSide, MF_STRING, ID_CMD_EDIT_PASTE_LEFT, ru::kEditPasteLeft);
    AppendMenuW(mPasteSide, MF_STRING, ID_CMD_EDIT_PASTE_BOTTOM, ru::kEditPasteBottom);
    AppendMenuW(mPasteSide, MF_STRING, ID_CMD_EDIT_PASTE_TOP, ru::kEditPasteTop);
    AppendMenuW(mEdit, MF_POPUP, reinterpret_cast<UINT_PTR>(mPasteSide), ru::kEditPasteSide);
    AppendMenuW(menuBar_, MF_POPUP, reinterpret_cast<UINT_PTR>(mEdit), ru::kMenuEdit);

    // Изображение / Image
    HMENU mImg = CreatePopupMenu();
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_INFO, ru::kImgInfo);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_NEW, ru::kImgNew);
    AppendMenuW(mImg, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_ROTATE_L, ru::kImgRotateL);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_ROTATE_R, ru::kImgRotateR);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_FINE_ROTATE, ru::kImgFineRotate);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_FLIP_V, ru::kImgFlipV);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_FLIP_H, ru::kImgFlipH);
    AppendMenuW(mImg, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_RESIZE, ru::kImgResize);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_CANVAS_SIZE, ru::kImgCanvas);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_ADD_BORDER, ru::kImgBorder);
    AppendMenuW(mImg, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_GRAYSCALE, ru::kImgGray);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_NEGATIVE, ru::kImgNegative);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_COLOR_ADJUST, ru::kImgColor);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_HISTOGRAM, ru::kImgHistogram);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_AUTO_ADJUST, ru::kImgAutoAdjust);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_SHARPEN, ru::kImgSharpen);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_BLUR, ru::kImgBlur);
    AppendMenuW(mImg, MF_STRING, ID_CMD_IMG_RED_EYE, ru::kImgRedEye);
    AppendMenuW(menuBar_, MF_POPUP, reinterpret_cast<UINT_PTR>(mImg), ru::kMenuImage);

    // Параметры / Options
    HMENU mOpt = CreatePopupMenu();
    AppendMenuW(mOpt, MF_STRING, ID_CMD_OPT_SETTINGS, ru::kOptSettings);
    AppendMenuW(mOpt, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mOpt, MF_STRING, ID_CMD_OPT_ANIM_TOGGLE, ru::kOptAnimToggle);
    AppendMenuW(mOpt, MF_STRING, ID_CMD_OPT_ANIM_FASTER, ru::kOptAnimFaster);
    AppendMenuW(mOpt, MF_STRING, ID_CMD_OPT_ANIM_SLOWER, ru::kOptAnimSlower);
    AppendMenuW(mOpt, MF_STRING, ID_CMD_OPT_EXTRACT_FRAMES, ru::kOptExtractFrames);
    AppendMenuW(mOpt, MF_SEPARATOR, 0, nullptr);
    HMENU mSort = CreatePopupMenu();
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_NAME, ru::kOptSortName);
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_NATURAL, ru::kOptSortNatural);
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_DATE, ru::kOptSortDate);
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_EXIF, ru::kOptSortExif);
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_SIZE, ru::kOptSortSize);
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_EXT, ru::kOptSortExt);
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_NONE, ru::kOptSortNone);
    AppendMenuW(mSort, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mSort, MF_STRING, ID_CMD_OPT_SORT_DESC, ru::kOptSortDesc);
    AppendMenuW(mOpt, MF_POPUP, reinterpret_cast<UINT_PTR>(mSort), ru::kOptSort);
    HMENU mWall = CreatePopupMenu();
    AppendMenuW(mWall, MF_STRING, ID_CMD_OPT_WALLPAPER_CENTER, ru::kOptWallCenter);
    AppendMenuW(mWall, MF_STRING, ID_CMD_OPT_WALLPAPER_FILL, ru::kOptWallFill);
    AppendMenuW(mWall, MF_STRING, ID_CMD_OPT_WALLPAPER_FIT, ru::kOptWallFit);
    AppendMenuW(mOpt, MF_POPUP, reinterpret_cast<UINT_PTR>(mWall), ru::kOptWallpaper);
    AppendMenuW(mOpt, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mOpt, MF_STRING, ID_CMD_OPT_ALWAYS_ON_TOP, ru::kOptAlwaysOnTop);
    AppendMenuW(menuBar_, MF_POPUP, reinterpret_cast<UINT_PTR>(mOpt), ru::kMenuOptions);

    // Вид / View
    HMENU mView = CreatePopupMenu();
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_TOOLBAR, ru::kViewToolbar);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_STATUSBAR, ru::kViewStatusBar);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_FOLDER_TREE, ru::kViewFolderTree);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_DARK_MODE, ru::kViewDarkMode);
    AppendMenuW(mView, MF_SEPARATOR, 0, nullptr);

    HMENU mFit = CreatePopupMenu();
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_WIN_1TO1, ru::kFitWin1to1);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_ALL_WIN, ru::kFitAllWin);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_BIG_WIN, ru::kFitBigWin);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_W_WIN, ru::kFitWidthWin);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_H_WIN, ru::kFitHeightWin);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_SMALL_WIN, ru::kFitSmallWin);
    AppendMenuW(mFit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_ALL_DESK, ru::kFitAllDesk);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_BIG_DESK, ru::kFitBigDesk);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_W_DESK, ru::kFitWidthDesk);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_H_DESK, ru::kFitHeightDesk);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_FIT_SMALL_DESK, ru::kFitSmallDesk);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_NO_FIT, ru::kFitNone);
    AppendMenuW(mFit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_RESAMPLE_FIT, ru::kFitResample);
    AppendMenuW(mFit, MF_STRING, ID_CMD_VIEW_CENTER, ru::kFitCenter);
    AppendMenuW(mView, MF_POPUP, reinterpret_cast<UINT_PTR>(mFit), ru::kViewDisplayOpts);

    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_FULLSCREEN, ru::kViewFullscreen);
    AppendMenuW(mView, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_NEXT_FILE, ru::kViewNext);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_PREV_FILE, ru::kViewPrev);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_FIRST_FILE, ru::kViewFirst);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_LAST_FILE, ru::kViewLast);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_RANDOM_FILE, ru::kViewRandom);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_REFRESH, ru::kViewRefresh);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_AUTO_SLIDE, ru::kViewAutoSlide);
    AppendMenuW(mView, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_ZOOM_IN, ru::kViewZoomIn);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_ZOOM_OUT, ru::kViewZoomOut);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_ZOOM_100, ru::kViewZoom100);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_LOCK_ZOOM, ru::kViewLockZoom);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_LOCK_SCROLL, ru::kViewLockScroll);
    AppendMenuW(mView, MF_SEPARATOR, 0, nullptr);
    HMENU mPages = CreatePopupMenu();
    AppendMenuW(mPages, MF_STRING, ID_CMD_VIEW_PAGE_NEXT, ru::kViewPageNext);
    AppendMenuW(mPages, MF_STRING, ID_CMD_VIEW_PAGE_PREV, ru::kViewPagePrev);
    AppendMenuW(mPages, MF_STRING, ID_CMD_VIEW_PAGE_FIRST, ru::kViewPageFirst);
    AppendMenuW(mPages, MF_STRING, ID_CMD_VIEW_PAGE_LAST, ru::kViewPageLast);
    AppendMenuW(mView, MF_POPUP, reinterpret_cast<UINT_PTR>(mPages), ru::kViewMultipage);
    AppendMenuW(mView, MF_STRING, ID_CMD_VIEW_HEX, ru::kViewHex);
    AppendMenuW(menuBar_, MF_POPUP, reinterpret_cast<UINT_PTR>(mView), ru::kMenuView);

    // Справка
    HMENU mHelp = CreatePopupMenu();
    AppendMenuW(mHelp, MF_STRING, ID_CMD_HELP_HOTKEYS, ru::kHelpHotkeys);
    AppendMenuW(mHelp, MF_STRING, ID_CMD_HELP_ABOUT, ru::kHelpAbout);
    AppendMenuW(menuBar_, MF_POPUP, reinterpret_cast<UINT_PTR>(mHelp), ru::kMenuHelp);

    // Strip native blinding-white Win32 menu bar; menuBar_ serves our custom 2026 MenuStrip
    SetMenu(hwnd_, nullptr);
    ownerMenuItems_.clear();
    int topCount = GetMenuItemCount(menuBar_);
    for (int i = 0; i < topCount; ++i) {
        HMENU sub = GetSubMenu(menuBar_, i);
        if (sub) ThemeMenuTree(sub);
    }
    UpdateMenuChecks();
}

void ViewerWindow::ThemeMenuTree(HMENU menu) {
    if (!menu) return;
    auto pal = ui26::GetPalette(settings_.darkMode);
    if (!menuBgBrush_) {
        menuBgBrush_ = CreateSolidBrush(ui26::ArgbToColorRef(pal.menuPopupBg));
    }
    MENUINFO mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    mi.hbrBack = menuBgBrush_;
    SetMenuInfo(menu, &mi);

    int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_FTYPE | MIIM_SUBMENU | MIIM_STRING | MIIM_DATA;
        wchar_t buf[256]{};
        mii.dwTypeData = buf;
        mii.cch = static_cast<UINT>(std::size(buf));
        if (!GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &mii)) continue;

        auto item = std::make_unique<OwnerMenuData>();
        item->isSeparator = (mii.fType & MFT_SEPARATOR) != 0;
        item->isPopup = (mii.hSubMenu != nullptr);
        if (!item->isSeparator) {
            std::wstring raw = buf;
            size_t tab = raw.find(L'\t');
            std::wstring left = (tab == std::wstring::npos) ? raw : raw.substr(0, tab);
            std::wstring right = (tab == std::wstring::npos) ? L"" : raw.substr(tab + 1);
            // Strip single '&' mnemonic markers
            std::wstring clean;
            clean.reserve(left.size());
            for (size_t k = 0; k < left.size(); ++k) {
                if (left[k] == L'&') {
                    if (k + 1 < left.size() && left[k + 1] == L'&') { clean += L'&'; ++k; }
                } else {
                    clean += left[k];
                }
            }
            item->label = std::move(clean);
            item->shortcut = std::move(right);
        }

        OwnerMenuData* rawPtr = item.get();
        ownerMenuItems_.push_back(std::move(item));

        MENUITEMINFOW upd{};
        upd.cbSize = sizeof(upd);
        upd.fMask = MIIM_FTYPE | MIIM_DATA;
        upd.fType = (mii.fType & ~MFT_STRING) | MFT_OWNERDRAW;
        upd.dwItemData = reinterpret_cast<ULONG_PTR>(rawPtr);
        SetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &upd);

        if (mii.hSubMenu) ThemeMenuTree(mii.hSubMenu);
    }
}

void ViewerWindow::MeasureOwnerMenuItem(MEASUREITEMSTRUCT* mis) {
    if (!mis || mis->CtlType != ODT_MENU) return;
    auto* data = reinterpret_cast<const OwnerMenuData*>(mis->itemData);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    if (!data || data->isSeparator) {
        mis->itemWidth = DpiLayout::Scale(120, dpi);
        mis->itemHeight = DpiLayout::Scale(9, dpi);
        return;
    }
    HDC hdc = GetDC(hwnd_);
    SIZE szL = DpiLayout::MeasureText(hdc, uiFont_, data->label);
    SIZE szR = data->shortcut.empty() ? SIZE{ 0, 0 } : DpiLayout::MeasureText(hdc, uiFontSmall_, data->shortcut);
    if (hdc) ReleaseDC(hwnd_, hdc);

    int padLeft = DpiLayout::Scale(28, dpi);
    int padMid = data->shortcut.empty() ? DpiLayout::Scale(12, dpi) : DpiLayout::Scale(28, dpi);
    int padRight = DpiLayout::Scale(22, dpi);
    mis->itemWidth = static_cast<UINT>(std::max<int>(DpiLayout::Scale(150, dpi), padLeft + szL.cx + padMid + szR.cx + padRight));
    mis->itemHeight = static_cast<UINT>(DpiLayout::Scale(28, dpi));
}

void ViewerWindow::DrawOwnerMenuItem(const DRAWITEMSTRUCT* dis) {
    if (!dis || dis->CtlType != ODT_MENU) return;
    auto* data = reinterpret_cast<const OwnerMenuData*>(dis->itemData);
    auto pal = ui26::GetPalette(settings_.darkMode);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HBRUSH bgBr = CreateSolidBrush(ui26::ArgbToColorRef(pal.menuPopupBg));
    FillRect(hdc, &rc, bgBr);
    DeleteObject(bgBr);

    if (!data || data->isSeparator) {
        int my = (rc.top + rc.bottom) / 2;
        RECT lineRc{ rc.left + DpiLayout::Scale(10, dpi), my, rc.right - DpiLayout::Scale(10, dpi), my + 1 };
        HBRUSH sepBr = CreateSolidBrush(ui26::ArgbToColorRef(pal.menuPopupBorder));
        FillRect(hdc, &lineRc, sepBr);
        DeleteObject(sepBr);
        return;
    }

    bool selected = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
    bool checked = (dis->itemState & ODS_CHECKED) != 0;

    if (selected && !disabled) {
        RECT hl{ rc.left + DpiLayout::Scale(4, dpi), rc.top + DpiLayout::Scale(2, dpi),
                 rc.right - DpiLayout::Scale(4, dpi), rc.bottom - DpiLayout::Scale(2, dpi) };
        HBRUSH hbr = CreateSolidBrush(ui26::ArgbToColorRef(pal.menuPopupHover));
        HPEN hp = CreatePen(PS_SOLID, 1, ui26::ArgbToColorRef(pal.hoverBorder));
        HGDIOBJ oldB = SelectObject(hdc, hbr);
        HGDIOBJ oldP = SelectObject(hdc, hp);
        int rad = DpiLayout::Scale(6, dpi);
        RoundRect(hdc, hl.left, hl.top, hl.right, hl.bottom, rad, rad);
        SelectObject(hdc, oldB);
        SelectObject(hdc, oldP);
        DeleteObject(hbr);
        DeleteObject(hp);
    }

    SetBkMode(hdc, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(hdc, uiFont_));

    if (checked) {
        SetTextColor(hdc, ui26::ArgbToColorRef(pal.accentText));
        RECT chkRc{ rc.left + DpiLayout::Scale(6, dpi), rc.top, rc.left + DpiLayout::Scale(26, dpi), rc.bottom };
        DrawTextW(hdc, L"✓", -1, &chkRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    SetTextColor(hdc, ui26::ArgbToColorRef(disabled ? pal.textMuted : pal.textPrimary));
    RECT lblRc{ rc.left + DpiLayout::Scale(28, dpi), rc.top, rc.right - DpiLayout::Scale(16, dpi), rc.bottom };
    DrawTextW(hdc, data->label.c_str(), -1, &lblRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    if (!data->shortcut.empty()) {
        SelectObject(hdc, uiFontSmall_);
        SetTextColor(hdc, ui26::ArgbToColorRef(pal.textMuted));
        RECT scRc{ rc.left + DpiLayout::Scale(28, dpi), rc.top, rc.right - DpiLayout::Scale(16, dpi), rc.bottom };
        DrawTextW(hdc, data->shortcut.c_str(), -1, &scRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    SelectObject(hdc, oldF);
}

LRESULT CALLBACK ViewerWindow::MenuStripWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ViewerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto hitWinBtn = [&](POINT pt) -> int {
        if (PtInRect(&self->winMinRect_, pt)) return 0;
        if (PtInRect(&self->winMaxRect_, pt)) return 1;
        if (PtInRect(&self->winCloseRect_, pt)) return 2;
        return -1;
    };

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST: {
        if (!self->isFullscreen_ && IsOnParentResizeBorder(self->hwnd_, lParam)) {
            return HTTRANSPARENT;
        }
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(hwnd, &pt);
        for (const auto& m : self->topMenus_) {
            if (PtInRect(&m.rect, pt)) return HTCLIENT;
        }
        if (hitWinBtn(pt) >= 0) return HTCLIENT;
        // Let parent ViewerWindow handle native HTCAPTION dragging, double-click maximize & top-edge resize!
        return HTTRANSPARENT;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        self->PaintMenuStrip(hdc, rc.right - rc.left, rc.bottom - rc.top);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int hit = -1;
        for (size_t i = 0; i < self->topMenus_.size(); ++i) {
            if (PtInRect(&self->topMenus_[i].rect, pt)) { hit = static_cast<int>(i); break; }
        }
        int wbtn = hitWinBtn(pt);
        if (hit != self->hoveredTopMenu_ || wbtn != self->hoveredWinBtn_) {
            self->hoveredTopMenu_ = hit;
            self->hoveredWinBtn_ = wbtn;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (wbtn >= 0) {
            RECT r = (wbtn == 0) ? self->winMinRect_ : (wbtn == 1 ? self->winMaxRect_ : self->winCloseRect_);
            MapWindowPoints(hwnd, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&r), 2);
            const wchar_t* tip = (wbtn == 0) ? i18n::Tr(L"Свернуть", L"Minimize")
                               : (wbtn == 1 ? (IsZoomed(self->hwnd_) ? i18n::Tr(L"Восстановить", L"Restore") : i18n::Tr(L"Развернуть", L"Maximize"))
                                            : i18n::Tr(L"Закрыть (Esc)", L"Close (Esc)"));
            ui::TrackHoverTooltip(self->hwnd_, r, tip, self->settings_.darkMode);
        } else {
            ui::HideHoverTooltip();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        ui::HideHoverTooltip();
        if (self->hoveredTopMenu_ != -1 || self->hoveredWinBtn_ != -1) {
            self->hoveredTopMenu_ = -1;
            self->hoveredWinBtn_ = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            bool over = (hitWinBtn(pt) >= 0);
            if (!over) {
                for (const auto& m : self->topMenus_) {
                    if (PtInRect(&m.rect, pt)) { over = true; break; }
                }
            }
            SetCursor(LoadCursorW(nullptr, over ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        ui::HideHoverTooltip();
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int wbtn = hitWinBtn(pt);
        if (wbtn == 0) { ShowWindow(self->hwnd_, SW_MINIMIZE); return 0; }
        if (wbtn == 1) { ShowWindow(self->hwnd_, IsZoomed(self->hwnd_) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
        if (wbtn == 2) { PostMessageW(self->hwnd_, WM_CLOSE, 0, 0); return 0; }
        for (size_t i = 0; i < self->topMenus_.size(); ++i) {
            if (PtInRect(&self->topMenus_[i].rect, pt)) {
                self->OpenTopMenu(static_cast<int>(i));
                return 0;
            }
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ViewerWindow::RefreshMenuStripTitles() {
    topMenus_.clear();
    const wchar_t* rawTitles[] = {
        ru::kMenuFile, ru::kMenuEdit, ru::kMenuImage,
        ru::kMenuOptions, ru::kMenuView, ru::kMenuHelp
    };
    for (const wchar_t* rt : rawTitles) {
        std::wstring clean;
        for (const wchar_t* p = rt; *p; ++p) {
            if (*p != L'&') clean += *p;
        }
        topMenus_.push_back({ clean, {} });
    }
    if (menuStripHwnd_) InvalidateRect(menuStripHwnd_, nullptr, FALSE);
}

void ViewerWindow::CreateMenuStrip() {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = MenuStripWndProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(12, 15, 20));
        wc.lpszClassName = L"PixPeekMenuStrip";
        RegisterClassExW(&wc);
        reg = true;
    }

    RefreshMenuStripTitles();

    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    menuStripHwnd_ = CreateWindowExW(
        0, L"PixPeekMenuStrip", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 100, DpiLayout::Scale(36, dpi),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_MENUSTRIP)),
        hInst_, this);
}

void ViewerWindow::PaintMenuStrip(HDC hdc, int w, int h) {
    if (w <= 0 || h <= 0) return;
    auto pal = ui26::GetPalette(settings_.darkMode);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);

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
    int stride = w * 4;

    ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.titleBg);
    ui26::FillRectSolid(dib, w, h, stride, 0, h - 1, w, h, pal.divider);

    // 1. Far left: crisp sky-cyan PixPeek emblem + bold "PixPeek" wordmark (1-to-1 with Image 1!)
    int x = DpiLayout::Scale(12, dpi);
    float logoSz = static_cast<float>(DpiLayout::Scale(20, dpi));
    ui26::DrawVectorIcon(dib, w, h, stride, ui26::IconId::AppLogo,
                         x + logoSz * 0.5f, h * 0.5f, logoSz, 0xFFFFFFFFu);
    x += static_cast<int>(logoSz) + DpiLayout::Scale(8, dpi);

    SetBkMode(mem, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(mem, uiFontBold_));
    SIZE brandSz = DpiLayout::MeasureText(mem, uiFontBold_, L"PixPeek");
    SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
    RECT brandRc{ x, 0, x + brandSz.cx + 2, h };
    DrawTextW(mem, L"PixPeek", -1, &brandRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    x += brandSz.cx + DpiLayout::Scale(14, dpi);

    // Compute window controls FIRST so menu items cleanly clip before them!
    int wbtnW = DpiLayout::Scale(42, dpi);
    winCloseRect_ = { w - wbtnW, 0, w, h - 1 };
    winMaxRect_   = { w - wbtnW * 2, 0, w - wbtnW, h - 1 };
    winMinRect_   = { w - wbtnW * 3, 0, w - wbtnW * 2, h - 1 };
    int menuRightLimit = winMinRect_.left - DpiLayout::Scale(8, dpi);

    // 2. Top menu strip items right next to brand (Файл Правка Изображение Параметры Вид Справка)
    SelectObject(mem, uiFont_);
    int padX = DpiLayout::Scale(10, dpi);
    int itemH = DpiLayout::Scale(24, dpi);
    int itemY = (h - itemH) / 2;
    float rad = static_cast<float>(DpiLayout::Scale(6, dpi));

    for (size_t i = 0; i < topMenus_.size(); ++i) {
        SIZE sz = DpiLayout::MeasureText(mem, uiFont_, topMenus_[i].title);
        int iw = sz.cx + padX * 2;
        if (x + iw > menuRightLimit) {
            topMenus_[i].rect = {};
            continue;
        }
        topMenus_[i].rect = { x, itemY, x + iw, itemY + itemH };
        bool isHot = (static_cast<int>(i) == hoveredTopMenu_ || static_cast<int>(i) == activeTopMenu_);
        if (isHot) {
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(x), static_cast<float>(itemY),
                                    static_cast<float>(iw), static_cast<float>(itemH),
                                    rad, pal.hoverFill);
        }
        SetTextColor(mem, ui26::ArgbToColorRef(isHot ? pal.textPrimary : pal.textSecondary));
        DrawTextW(mem, topMenus_[i].title.c_str(), -1, &topMenus_[i].rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        x += iw + DpiLayout::Scale(2, dpi);
    }

    // 3. Far right: sleek thin-line window controls (—  □  ×)
    const RECT wRects[3] = { winMinRect_, winMaxRect_, winCloseRect_ };
    const ui26::IconId wIcons[3] = {
        ui26::IconId::WinMin,
        IsZoomed(hwnd_) ? ui26::IconId::WinRestore : ui26::IconId::WinMax,
        ui26::IconId::WinClose
    };
    float wIconSz = static_cast<float>(DpiLayout::Scale(11, dpi));
    for (int i = 0; i < 3; ++i) {
        bool hov = (hoveredWinBtn_ == i);
        if (hov) {
            uint32_t bg = (i == 2) ? 0xFFDC2626u : pal.hoverFill;
            ui26::FillRectSolid(dib, w, h, stride, wRects[i].left, wRects[i].top, wRects[i].right, wRects[i].bottom, bg);
        }
        uint32_t fg = (hov && i == 2) ? 0xFFFFFFFFu : (hov ? pal.iconHover : pal.textSecondary);
        ui26::DrawVectorIcon(dib, w, h, stride, wIcons[i],
                             (wRects[i].left + wRects[i].right) * 0.5f,
                             (wRects[i].top + wRects[i].bottom) * 0.5f, wIconSz, fg);
    }

    // 4. Center subtle filename indicator when an image is open
    if (!currentPath_.empty() || (CurrentFrame() && CurrentFrame()->IsValid())) {
        std::wstring docTitle = !currentPath_.empty() ? GetFileName(currentPath_) : i18n::Tr(L"Буфер обмена", L"Clipboard");
        if (modified_) docTitle += L" *";
        int leftLimit = x + DpiLayout::Scale(16, dpi);
        int rightLimit = winMinRect_.left - DpiLayout::Scale(16, dpi);
        if (rightLimit - leftLimit > DpiLayout::Scale(80, dpi)) {
            SelectObject(mem, uiFontSmall_);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
            RECT midRc{ leftLimit, 0, rightLimit, h };
            DrawTextW(mem, docTitle.c_str(), -1, &midRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }

    SelectObject(mem, oldF);
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void ViewerWindow::OpenTopMenu(int index) {
    EnsureChromeHydrated();
    CodecService::ScheduleStalePluginCacheCleanup();
    if (!menuBar_ || index < 0 || index >= static_cast<int>(topMenus_.size())) return;
    HMENU sub = GetSubMenu(menuBar_, index);
    if (!sub) return;
    activeTopMenu_ = index;
    if (menuStripHwnd_) InvalidateRect(menuStripHwnd_, nullptr, FALSE);
    UpdateMenuChecks();

    POINT pt{ topMenus_[index].rect.left, topMenus_[index].rect.bottom + 2 };
    ClientToScreen(menuStripHwnd_, &pt);
    TrackPopupMenuEx(sub, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON, pt.x, pt.y, hwnd_, nullptr);

    activeTopMenu_ = -1;
    if (menuStripHwnd_) InvalidateRect(menuStripHwnd_, nullptr, FALSE);
}

LRESULT CALLBACK ViewerWindow::ToolbarBgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ViewerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto hitBtn = [&](POINT pt) -> int {
        for (size_t i = 0; i < self->toolbarBtns_.size(); ++i) {
            if (PtInRect(&self->toolbarBtns_[i].rect, pt)) return static_cast<int>(i);
        }
        return -1;
    };

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        if (!self->isFullscreen_ && IsOnParentResizeBorder(self->hwnd_, lParam)) return HTTRANSPARENT;
        break;
    case WM_SIZE:
        self->ComputeToolbarLayout(LOWORD(lParam), HIWORD(lParam));
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        self->PaintToolbarBg(hdc, rc.right - rc.left, rc.bottom - rc.top);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int hit = hitBtn(pt);
        if (hit != self->hoveredToolbarIdx_) {
            self->hoveredToolbarIdx_ = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (hit >= 0) {
            RECT sr = self->toolbarBtns_[hit].rect;
            MapWindowPoints(hwnd, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&sr), 2);
            ui::TrackHoverTooltip(self->hwnd_, sr, self->toolbarBtns_[hit].tip, self->settings_.darkMode);
        } else {
            ui::HideHoverTooltip();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        ui::HideHoverTooltip();
        if (self->hoveredToolbarIdx_ != -1 || self->pressedToolbarIdx_ != -1) {
            self->hoveredToolbarIdx_ = -1;
            self->pressedToolbarIdx_ = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            SetCursor(LoadCursorW(nullptr, hitBtn(pt) >= 0 ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        ui::HideHoverTooltip();
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int hit = hitBtn(pt);
        if (hit >= 0) {
            self->pressedToolbarIdx_ = hit;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        int wasPressed = self->pressedToolbarIdx_;
        self->pressedToolbarIdx_ = -1;
        if (GetCapture() == hwnd) ReleaseCapture();
        InvalidateRect(hwnd, nullptr, FALSE);
        if (wasPressed >= 0) {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (hitBtn(pt) == wasPressed) {
                self->HandleCommand(self->toolbarBtns_[wasPressed].id);
            }
        }
        SetFocus(self->hwnd_);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ViewerWindow::ComputeToolbarLayout(int w, int h) {
    if (w <= 0 || h <= 0) return;
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    HDC hdc = GetDC(hwnd_);

    int btnH = DpiLayout::Scale(30, dpi);
    int iconW = DpiLayout::Scale(30, dpi);
    int pillPadX = DpiLayout::Scale(4, dpi);
    int pillPadY = DpiLayout::Scale(3, dpi);
    int pillH = btnH + pillPadY * 2;
    int pillY = (h - pillH) / 2;
    int btnY = pillY + pillPadY;
    int innerGap = DpiLayout::Scale(2, dpi);
    int groupGap = DpiLayout::Scale(8, dpi);

    auto calcBtnW = [&](const ToolbarBtnInfo& b) -> int {
        if (b.label.empty()) return iconW;
        SIZE sz = DpiLayout::MeasureText(hdc, uiFontBold_, b.label);
        if (b.isAccent) return std::max(DpiLayout::Scale(116, dpi), static_cast<int>(sz.cx) + DpiLayout::Scale(40, dpi));
        if (b.icon != ui26::IconId::None) return std::max(DpiLayout::Scale(82, dpi), static_cast<int>(sz.cx) + DpiLayout::Scale(34, dpi));
        return std::max(DpiLayout::Scale(42, dpi), static_cast<int>(sz.cx) + DpiLayout::Scale(14, dpi));
    };

    toolbarGroupRects_.clear();

    // Left-aligned groups (0..4)
    int x = DpiLayout::Scale(12, dpi);
    for (int g = 0; g <= 4; ++g) {
        int gx0 = x;
        if (g > 0) x += pillPadX;
        int count = 0;
        for (auto& b : toolbarBtns_) {
            if (b.alignRight || b.group != g) continue;
            int bw = calcBtnW(b);
            int by = (g == 0) ? pillY : btnY;
            int bh = (g == 0) ? pillH : btnH;
            b.rect = { x, by, x + bw, by + bh };
            x += bw + innerGap;
            ++count;
        }
        if (count > 0) {
            x -= innerGap;
            if (g > 0) {
                x += pillPadX;
                toolbarGroupRects_.push_back({ gx0, pillY, x, pillY + pillH });
            }
            x += groupGap;
        }
    }

    // Right-aligned utility pill group (group 5: Thumbs, Batch, Info, Settings — 1-to-1 with Image 1!)
    int rightContentW = 0;
    int rCount = 0;
    for (const auto& b : toolbarBtns_) {
        if (!b.alignRight) continue;
        rightContentW += calcBtnW(b) + (rCount > 0 ? innerGap : 0);
        ++rCount;
    }
    if (rCount > 0) {
        int rPillW = rightContentW + pillPadX * 2;
        int rx0 = std::max(x + DpiLayout::Scale(4, dpi), w - DpiLayout::Scale(12, dpi) - rPillW);
        toolbarGroupRects_.push_back({ rx0, pillY, rx0 + rPillW, pillY + pillH });
        int rx = rx0 + pillPadX;
        for (auto& b : toolbarBtns_) {
            if (!b.alignRight) continue;
            int bw = calcBtnW(b);
            b.rect = { rx, btnY, rx + bw, btnY + btnH };
            rx += bw + innerGap;
        }
    }

    if (hdc) ReleaseDC(hwnd_, hdc);
}

void ViewerWindow::PaintToolbarBg(HDC hdc, int w, int h) {
    if (w <= 0 || h <= 0) return;
    ComputeToolbarLayout(w, h);
    auto pal = ui26::GetPalette(settings_.darkMode);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);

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
    int stride = w * 4;

    ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.toolbarBg);
    ui26::FillRectSolid(dib, w, h, stride, 0, h - 1, w, h, pal.divider);

    // 1. Grouped pill containers (exact match to Image 1!)
    float grpRad = static_cast<float>(DpiLayout::Scale(9, dpi));
    for (const auto& gr : toolbarGroupRects_) {
        ui26::FillRoundedRectAA(dib, w, h, stride,
                                static_cast<float>(gr.left), static_cast<float>(gr.top),
                                static_cast<float>(gr.right - gr.left), static_cast<float>(gr.bottom - gr.top),
                                grpRad, pal.popupBg);
        ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                  static_cast<float>(gr.left), static_cast<float>(gr.top),
                                  static_cast<float>(gr.right - gr.left), static_cast<float>(gr.bottom - gr.top),
                                  grpRad, 1.0f, pal.divider);
    }

    // 2. Render every toolbar button in a single ultra-fast pass (zero child HWNDs!)
    float btnRad = static_cast<float>(DpiLayout::Scale(7, dpi));
    float accentRad = static_cast<float>(DpiLayout::Scale(9, dpi));
    float iconSz = static_cast<float>(DpiLayout::Scale(14, dpi));
    SetBkMode(mem, TRANSPARENT);

    for (size_t i = 0; i < toolbarBtns_.size(); ++i) {
        const auto& b = toolbarBtns_[i];
        int bx = b.rect.left, by = b.rect.top;
        int bw = b.rect.right - b.rect.left, bh = b.rect.bottom - b.rect.top;
        if (bw <= 0 || bh <= 0) continue;

        bool hovered = (static_cast<int>(i) == hoveredToolbarIdx_);
        bool pressed = (static_cast<int>(i) == pressedToolbarIdx_);
        bool isActiveToggle = (b.id == ui::ID_CMD_EDIT_PAINT_PANEL && paintState_.panelOpen) ||
                              (b.id == ui::ID_CMD_VIEW_FOLDER_TREE && settings_.showFolderTree);

        uint32_t bgCol = pal.popupBg;
        if (b.isAccent) {
            uint32_t topC = pressed ? pal.accentPress : (hovered ? pal.accentHoverTop : pal.accentTop);
            uint32_t botC = pressed ? pal.accentPress : (hovered ? pal.accentHoverBot : pal.accentBot);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(by),
                                    static_cast<float>(bw), static_cast<float>(bh), accentRad, topC, botC);
            bgCol = botC;
        } else if (isActiveToggle) {
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(by),
                                    static_cast<float>(bw), static_cast<float>(bh), btnRad, pal.accentSoft);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(by),
                                      static_cast<float>(bw), static_cast<float>(bh), btnRad, 1.0f, pal.accentTop);
            bgCol = pal.accentSoft;
        } else if (pressed) {
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(by),
                                    static_cast<float>(bw), static_cast<float>(bh), btnRad, pal.pressFill);
            bgCol = pal.pressFill;
        } else if (hovered) {
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(bx), static_cast<float>(by),
                                    static_cast<float>(bw), static_cast<float>(bh), btnRad, pal.hoverFill);
            bgCol = pal.hoverFill;
        }

        // Dark ink (#07131E) inside bright sky-cyan primary pill (exact match to Image 1!)
        uint32_t fg = b.isAccent ? 0xFF07131Eu
                    : (isActiveToggle ? pal.accentText : (hovered ? pal.iconHover : pal.iconColor));

        if (b.icon != ui26::IconId::None && !b.label.empty()) {
            float icx = static_cast<float>(bx + DpiLayout::Scale(17, dpi));
            ui26::DrawVectorIcon(dib, w, h, stride, b.icon, icx, by + bh * 0.5f, iconSz, fg, bgCol);
            HFONT oldF = static_cast<HFONT>(SelectObject(mem, b.isAccent || isActiveToggle ? uiFontBold_ : uiFont_));
            SetTextColor(mem, ui26::ArgbToColorRef(b.isAccent ? 0xFF07131Eu : (isActiveToggle ? pal.textPrimary : (hovered ? pal.textPrimary : pal.textSecondary))));
            RECT tr{ bx + DpiLayout::Scale(28, dpi), by, bx + bw - DpiLayout::Scale(8, dpi), by + bh };
            DrawTextW(mem, b.label.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(mem, oldF);
        } else if (b.icon != ui26::IconId::None) {
            ui26::DrawVectorIcon(dib, w, h, stride, b.icon, bx + bw * 0.5f, by + bh * 0.5f, iconSz, fg, bgCol);
        } else if (!b.label.empty()) {
            HFONT oldF = static_cast<HFONT>(SelectObject(mem, uiFontBold_));
            SetTextColor(mem, ui26::ArgbToColorRef(hovered ? pal.iconHover : pal.textPrimary));
            RECT tr{ bx, by, bx + bw, by + bh };
            DrawTextW(mem, b.label.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(mem, oldF);
        }
    }

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void ViewerWindow::RefreshToolbarLabels() {
    using namespace ui;
    struct BtnSpec {
        UINT id;
        ui26::IconId icon;
        const wchar_t* label;
        const wchar_t* tip;
        int group;
        bool isAccent;
        bool alignRight;
    };

    const BtnSpec specs[] = {
        { ID_CMD_EDIT_PASTE_NATIVE_1TO1, ui26::IconId::Paste1to1, ru::kBtnPaste1to1,             ru::kTipPaste1to1,                              0, true,  false },
        { ID_CMD_FILE_OPEN,              ui26::IconId::Open,      L"",                          ru::kTipOpen,                                   1, false, false },
        { ID_CMD_FILE_SAVE_AS,           ui26::IconId::Save,      L"",                          ru::kTipSave,                                   1, false, false },
        { ID_CMD_VIEW_PREV_FILE,         ui26::IconId::Prev,      L"",                          ru::kTipPrev,                                   2, false, false },
        { ID_CMD_VIEW_NEXT_FILE,         ui26::IconId::Next,      L"",                          ru::kTipNext,                                   2, false, false },
        { ID_CMD_VIEW_ZOOM_OUT,          ui26::IconId::ZoomOut,   L"",                          ru::kTipZoomOut,                                3, false, false },
        { ID_CMD_VIEW_ZOOM_100,          ui26::IconId::None,      L"100%",                      ru::kTipZoom100,                                3, false, false },
        { ID_CMD_VIEW_ZOOM_IN,           ui26::IconId::ZoomIn,    L"",                          ru::kTipZoomIn,                                 3, false, false },
        { ID_CMD_VIEW_FIT_BIG_DESK,      ui26::IconId::Fit,       L"",                          ru::kTipFit,                                    3, false, false },
        { ID_CMD_VIEW_FULLSCREEN,        ui26::IconId::Fullscreen,L"",                          ru::kTipFullscreen,                             3, false, false },
        { ID_CMD_IMG_ROTATE_L,           ui26::IconId::RotateL,   L"",                          ru::kTipRotateL,                                4, false, false },
        { ID_CMD_IMG_ROTATE_R,           ui26::IconId::RotateR,   L"",                          ru::kTipRotateR,                                4, false, false },
        { ID_CMD_EDIT_CROP,              ui26::IconId::Crop,      L"",                          ru::kTipCrop,                                   4, false, false },
        { ID_CMD_EDIT_UNDO,              ui26::IconId::Undo,      L"",                          ru::kTipUndo,                                   4, false, false },
        { ID_CMD_EDIT_PAINT_PANEL,       ui26::IconId::ToolBrush, i18n::Tr(L"Ретушь", L"Edit"), ru::kTipPaintPanel,                             4, false, false },
        { ID_CMD_FILE_THUMBS,            ui26::IconId::Thumbs,    L"",                          ru::kTipThumbs,                                 5, false, true  },
        { ID_CMD_FILE_BATCH,             ui26::IconId::Batch,     L"",                          ru::kTipBatch,                                  5, false, true  },
        { ID_CMD_IMG_INFO,               ui26::IconId::Info,      L"",                          ru::kTipInfo,                                   5, false, true  },
        { ID_CMD_OPT_SETTINGS,           ui26::IconId::Settings,  L"",                          ru::kTipSettings,                                 5, false, true  },
        { ID_CMD_VIEW_FOLDER_TREE,       ui26::IconId::FolderTree,L"",                          i18n::Tr(L"Проводник (Ctrl+E)", L"Explorer (Ctrl+E)"), 5, false, true }
    };

    toolbarBtns_.clear();
    for (const auto& s : specs) {
        ToolbarBtnInfo info;
        info.id = s.id;
        info.icon = s.icon;
        info.label = s.label;
        info.tip = s.tip;
        info.group = s.group;
        info.isAccent = s.isAccent;
        info.alignRight = s.alignRight;
        toolbarBtns_.push_back(std::move(info));
    }
    if (toolbarHwnd_) InvalidateRect(toolbarHwnd_, nullptr, FALSE);
}

void ViewerWindow::CreateToolbar() {
    using namespace ui;
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ToolbarBgWndProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(14, 17, 23));
        wc.lpszClassName = L"PixPeekToolbar";
        RegisterClassExW(&wc);
        reg = true;
    }

    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    int tbH = DpiLayout::Scale(48, dpi);

    toolbarHwnd_ = CreateWindowExW(
        0, L"PixPeekToolbar", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 100, tbH,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TOOLBAR)),
        hInst_, this);

    RefreshToolbarLabels();
}

void ViewerWindow::EnsureChromeHydrated() {
    if (chromeHydrated_ || !hwnd_) return;
    chromeHydrated_ = true;
    if (!menuBar_) CreateMenus();
}

void ViewerWindow::HydrateDeferredInit() {
    if (!hwnd_) return;
    if (splashMode_) {
        splashMode_ = false;
        LayoutChildren();
    }
    EnsureChromeHydrated();
    CodecService::ScheduleStalePluginCacheCleanup();

    if (hasDeferredOpts_) {
        hasDeferredOpts_ = false;
        CliOptions opts = deferredOpts_;
        deferredOpts_ = CliOptions{};
        ApplyCliOptions(opts);
        UpdateTitleAndStatus();
    }

    if (pendingDirScan_) {
        pendingDirScan_ = false;
        std::wstring scanTarget = pendingDirScanPath_;
        pendingDirScanPath_.clear();
        if (!scanTarget.empty() && scanTarget == currentPath_) {
            fileList_.ScanDirectory(scanTarget, settings_.showHiddenFiles,
                                    static_cast<SortOrder>(settings_.sortOrder),
                                    settings_.sortDescending);
            UpdateTitleAndStatus();
            UpdateFolderTreeStatus();
        }
    }
    if (settings_.showFolderTree && !isFullscreen_) {
        EnsureFolderTreeCreated();
        LayoutChildren();
        if (!currentPath_.empty()) {
            folderTree_.SyncToPath(currentPath_);
            UpdateFolderTreeStatus();
        }
    }
    if (!settings_.recentFiles.empty()) {
        ScheduleJumpListSync();
    }
    if (!currentPath_.empty()) {
        QueueNeighborsForPreload();
    }
}

LRESULT CALLBACK ViewerWindow::StatusBarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ViewerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        if (!self->isFullscreen_ && IsOnParentResizeBorder(self->hwnd_, lParam)) return HTTRANSPARENT;
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        self->PaintStatusBar(hdc, rc.right - rc.left, rc.bottom - rc.top);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        bool hover = PtInRect(&self->stZoomPillRect_, pt) != FALSE;
        if (hover != self->stZoomHover_) {
            self->stZoomHover_ = hover;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (self->stZoomHover_) {
            self->stZoomHover_ = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            SetCursor(LoadCursorW(nullptr, PtInRect(&self->stZoomPillRect_, pt) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (PtInRect(&self->stZoomPillRect_, pt)) {
            if (std::abs(self->canvas_.Zoom() - 1.0) > 0.01) self->canvas_.Zoom100();
            else self->canvas_.ApplyFitMode(self->settings_.fitMode);
            return 0;
        }
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ViewerWindow::CreateStatusBar() {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = StatusBarWndProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(11, 14, 20));
        wc.lpszClassName = L"PixPeekStatusBar";
        RegisterClassExW(&wc);
        reg = true;
    }
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
    statusHwnd_ = CreateWindowExW(
        0, L"PixPeekStatusBar", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 100, DpiLayout::Scale(28, dpi),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUSBAR)),
        hInst_, this);
}

void ViewerWindow::PaintStatusBar(HDC hdc, int w, int h) {
    if (w <= 0 || h <= 0) return;
    auto pal = ui26::GetPalette(settings_.darkMode);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);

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
    int stride = w * 4;

    ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.statusBg);
    ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, 1, pal.divider);

    SetBkMode(mem, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(mem, uiFontSmall_));

    int lx = DpiLayout::Scale(10, dpi);
    int rx = w - DpiLayout::Scale(10, dpi);
    int pillH = DpiLayout::Scale(20, dpi);
    int pillY = (h - pillH) / 2;
    float rad = static_cast<float>(DpiLayout::Scale(5, dpi));

    stZoomPillRect_ = {};

    if (stFormat_.empty() && stDims_.empty()) {
        // Empty state status bar 1-to-1 with Image 1: emerald dot + crisp status message + far-right dash
        float dotR = static_cast<float>(DpiLayout::Scale(3, dpi));
        float dotCx = static_cast<float>(lx) + dotR + 2.0f;
        float dotCy = h * 0.5f;
        ui26::DrawCircleAA(dib, w, h, stride, dotCx, dotCy, dotR, 0.0f, true, 0xFF22C55Eu);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
        RECT hr{ lx + DpiLayout::Scale(14, dpi), 0, rx - DpiLayout::Scale(24, dpi), h };
        DrawTextW(mem, i18n::Tr(L"Готово", L"Ready"), -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
        RECT rr{ rx - DpiLayout::Scale(20, dpi), 0, rx, h };
        DrawTextW(mem, L"—", -1, &rr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    } else {
        // 1. Format badge pill (left)
        if (!stFormat_.empty()) {
            SelectObject(mem, uiFontBold_);
            SIZE fsz = DpiLayout::MeasureText(mem, uiFontBold_, stFormat_);
            int fw = fsz.cx + DpiLayout::Scale(14, dpi);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(lx), static_cast<float>(pillY),
                                    static_cast<float>(fw), static_cast<float>(pillH), rad, pal.accentSoft);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.accentText));
            RECT fr{ lx, pillY, lx + fw, pillY + pillH };
            DrawTextW(mem, stFormat_.c_str(), -1, &fr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            lx += fw + DpiLayout::Scale(10, dpi);
            SelectObject(mem, uiFontSmall_);
        }

        // 2. Dimensions & File Size
        if (!stDims_.empty()) {
            SIZE dsz = DpiLayout::MeasureText(mem, uiFontSmall_, stDims_);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT dr{ lx, 0, lx + dsz.cx + 4, h };
            DrawTextW(mem, stDims_.c_str(), -1, &dr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            lx += dsz.cx + DpiLayout::Scale(12, dpi);
        }
        if (!stFileSize_.empty()) {
            SIZE ssz = DpiLayout::MeasureText(mem, uiFontSmall_, stFileSize_);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
            RECT sr{ lx, 0, lx + ssz.cx + 4, h };
            DrawTextW(mem, stFileSize_.c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            lx += ssz.cx + DpiLayout::Scale(14, dpi);
        }

        // 3. Right side: clickable Zoom pill + File index
        if (!stZoom_.empty()) {
            SelectObject(mem, uiFontBold_);
            SIZE zsz = DpiLayout::MeasureText(mem, uiFontBold_, stZoom_);
            int zw = std::max(DpiLayout::Scale(48, dpi), static_cast<int>(zsz.cx) + DpiLayout::Scale(16, dpi));
            int zx = rx - zw;
            stZoomPillRect_ = { zx, pillY, zx + zw, pillY + pillH };
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(zx), static_cast<float>(pillY),
                                    static_cast<float>(zw), static_cast<float>(pillH), rad,
                                    stZoomHover_ ? pal.hoverFill : pal.chipFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(zx), static_cast<float>(pillY),
                                      static_cast<float>(zw), static_cast<float>(pillH), rad, 1.0f,
                                      stZoomHover_ ? pal.hoverBorder : pal.chipBorder);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            DrawTextW(mem, stZoom_.c_str(), -1, &stZoomPillRect_, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            rx = zx - DpiLayout::Scale(12, dpi);
            SelectObject(mem, uiFontSmall_);
        }

        if (!stIndex_.empty()) {
            SIZE isz = DpiLayout::MeasureText(mem, uiFontSmall_, stIndex_);
            int ix = rx - isz.cx;
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
            RECT ir{ ix, 0, rx, h };
            DrawTextW(mem, stIndex_.c_str(), -1, &ir, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            rx = ix - DpiLayout::Scale(14, dpi);
        }

        // 4. Center readout (selection / paste pill / live pixel color swatch)
        if (!stCenter_.empty() && rx > lx + DpiLayout::Scale(40, dpi)) {
            int cx = lx;
            if (stShowSwatch_) {
                int sw = DpiLayout::Scale(12, dpi);
                int sy = (h - sw) / 2;
                uint32_t swCol = (stSwatchBgra_ | 0xFF000000u);
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(cx), static_cast<float>(sy),
                                        static_cast<float>(sw), static_cast<float>(sw), 3.0f, swCol);
                ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(cx), static_cast<float>(sy),
                                          static_cast<float>(sw), static_cast<float>(sw), 3.0f, 1.0f, pal.borderSubtle);
                cx += sw + DpiLayout::Scale(7, dpi);
            } else if (stCenterAccent_) {
                SIZE csz = DpiLayout::MeasureText(mem, uiFontSmall_, stCenter_);
                int pw = std::min(rx - cx, static_cast<int>(csz.cx) + DpiLayout::Scale(16, dpi));
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(cx), static_cast<float>(pillY),
                                        static_cast<float>(pw), static_cast<float>(pillH), rad, pal.accentSoft);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.accentText));
                RECT cr{ cx + DpiLayout::Scale(8, dpi), pillY, cx + pw - DpiLayout::Scale(8, dpi), pillY + pillH };
                DrawTextW(mem, stCenter_.c_str(), -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                cx = rx; // done
            }
            if (cx < rx) {
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
                RECT cr{ cx, 0, rx, h };
                DrawTextW(mem, stCenter_.c_str(), -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        }
    }

    SelectObject(mem, oldF);
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void ViewerWindow::LayoutChildren() {
    if (!hwnd_ || splashMode_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);

    int topY = 0;

    bool showMenu = !isFullscreen_ && (settings_.showMenuBar || settings_.showCaption);
    int menuH = showMenu ? DpiLayout::Scale(36, dpi) : 0;
    if (menuStripHwnd_) {
        ShowWindow(menuStripHwnd_, showMenu ? SW_SHOW : SW_HIDE);
        if (showMenu) {
            MoveWindow(menuStripHwnd_, 0, topY, cw, menuH, TRUE);
            InvalidateRect(menuStripHwnd_, nullptr, FALSE);
        }
    }
    topY += menuH;

    bool showTb = !isFullscreen_ && settings_.showToolbar;
    int tbH = showTb ? DpiLayout::Scale(48, dpi) : 0;
    if (toolbarHwnd_) {
        ShowWindow(toolbarHwnd_, showTb ? SW_SHOW : SW_HIDE);
        if (showTb) {
            MoveWindow(toolbarHwnd_, 0, topY, cw, tbH, TRUE);
            ComputeToolbarLayout(cw, tbH);
            InvalidateRect(toolbarHwnd_, nullptr, FALSE);
        }
    }
    topY += tbH;

    bool showPaint = !isFullscreen_ && paintState_.panelOpen;
    int optsH = showPaint ? DpiLayout::Scale(38, dpi) : 0;
    if (toolOptsHwnd_) {
        ShowWindow(toolOptsHwnd_, showPaint ? SW_SHOW : SW_HIDE);
        if (showPaint) {
            MoveWindow(toolOptsHwnd_, 0, topY, cw, optsH, TRUE);
            InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
        }
    }
    topY += optsH;

    bool showSb = !isFullscreen_ && settings_.showStatusBar;
    int sbH = showSb ? DpiLayout::Scale(28, dpi) : 0;
    if (statusHwnd_) {
        ShowWindow(statusHwnd_, showSb ? SW_SHOW : SW_HIDE);
        if (showSb) {
            MoveWindow(statusHwnd_, 0, std::max(topY, ch - sbH), cw, sbH, TRUE);
            InvalidateRect(statusHwnd_, nullptr, FALSE);
        }
    }

    int sideW = showPaint ? DpiLayout::Scale(56, dpi) : 0;
    int workH = std::max(1, ch - topY - sbH);
    if (paintSidebarHwnd_) {
        ShowWindow(paintSidebarHwnd_, showPaint ? SW_SHOW : SW_HIDE);
        if (showPaint) {
            MoveWindow(paintSidebarHwnd_, 0, topY, sideW, workH, TRUE);
            InvalidateRect(paintSidebarHwnd_, nullptr, FALSE);
        }
    }

    bool showTree = !isFullscreen_ && settings_.showFolderTree && folderTree_.Hwnd() != nullptr;
    int treeW = 0;
    if (showTree) {
        int desired = DpiLayout::Scale(std::clamp(settings_.folderTreeWidth, 180, 560), dpi);
        int maxAllowed = std::max(DpiLayout::Scale(180, dpi), cw - sideW - DpiLayout::Scale(140, dpi));
        treeW = std::min(desired, maxAllowed);
        ShowWindow(folderTree_.Hwnd(), SW_SHOW);
        MoveWindow(folderTree_.Hwnd(), cw - treeW, topY, treeW, workH, TRUE);
        InvalidateRect(folderTree_.Hwnd(), nullptr, FALSE);
    } else if (folderTree_.Hwnd()) {
        ShowWindow(folderTree_.Hwnd(), SW_HIDE);
    }

    if (canvas_.Hwnd()) {
        ShowWindow(canvas_.Hwnd(), SW_SHOW);
        MoveWindow(canvas_.Hwnd(), sideW, topY, std::max(1, cw - sideW - treeW), workH, TRUE);
    }
}

void ViewerWindow::EnsureFolderTreeCreated() {
    if (folderTree_.Hwnd() || !hwnd_) return;
    folderTree_.Create(hwnd_, hInst_, IDC_FOLDERTREE, settings_.darkMode);
    folderTree_.SetFonts(uiFont_, uiFontBold_, uiFontSmall_);
    folderTree_.SetShowHidden(settings_.showHiddenFiles);
    folderTree_.SetCallbacks(
        [this](const std::wstring& filePath) { OpenFileFromTree(filePath); },
        [this](int newWidthPx, bool finished) {
            UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
            int logical = std::clamp(MulDiv(newWidthPx, 96, static_cast<int>(dpi)), 180, 560);
            if (logical != settings_.folderTreeWidth) {
                settings_.folderTreeWidth = logical;
                LayoutChildren();
            }
            if (finished) SaveSettings();
        },
        [this]() {
            if (!currentPath_.empty()) {
                folderTree_.SyncToPath(currentPath_);
                UpdateFolderTreeStatus();
            }
        },
        [this]() {
            if (settings_.showFolderTree) ToggleFolderTree();
        }
    );
    folderTree_.EnsurePopulated();
}

void ViewerWindow::ToggleFolderTree() {
    EnsureChromeHydrated();
    CodecService::ScheduleStalePluginCacheCleanup();
    settings_.showFolderTree = !settings_.showFolderTree;
    if (settings_.showFolderTree) {
        EnsureFolderTreeCreated();
        if (!currentPath_.empty()) {
            folderTree_.SyncToPath(currentPath_);
            UpdateFolderTreeStatus();
        }
    }
    LayoutChildren();
    UpdateMenuChecks();
    if (toolbarHwnd_) InvalidateRect(toolbarHwnd_, nullptr, FALSE);
    canvas_.Invalidate();
    SaveSettings();
}

void ViewerWindow::UpdateFolderTreeStatus() {
    if (!folderTree_.Hwnd()) return;
    if (fileList_.Count() > 0) {
        folderTree_.SetFolderStatus(std::to_wstring(fileList_.Count()) + i18n::Tr(L" изображений", L" images"));
    } else if (!currentPath_.empty()) {
        folderTree_.SetFolderStatus(GetDirectoryName(currentPath_));
    } else {
        folderTree_.SetFolderStatus(L"");
    }
}

void ViewerWindow::OpenFileFromTree(const std::wstring& filePath) {
    if (filePath.empty()) return;
    if (!currentPath_.empty() && _wcsicmp(currentPath_.c_str(), filePath.c_str()) == 0) return;
    if (!ConfirmDiscardModifiedBeforeNav()) return;
    LoadFile(filePath, 0, true, false);
    UpdateFolderTreeStatus();
}

void ViewerWindow::ScheduleJumpListSync() {
    jumpListDirty_ = true;
    if (hwnd_) {
        SetTimer(hwnd_, kJumpListTimerId, 250, nullptr);
    }
}

void ViewerWindow::FlushJumpListSync() {
    if (!jumpListDirty_) return;
    jumpListDirty_ = false;
    if (hwnd_) KillTimer(hwnd_, kJumpListTimerId);
    WinIntegration::UpdateTaskbarJumpList(settings_.recentFiles, L"", 5);
}

void ViewerWindow::TogglePaintPanel() {
    EnsureChromeHydrated();
    CodecService::ScheduleStalePluginCacheCleanup();
    paintState_.panelOpen = !paintState_.panelOpen;
    if (paintState_.panelOpen) {
        if (!paintSidebarHwnd_) CreatePaintSidebar();
        if (!toolOptsHwnd_) CreateToolOptsBar();
    } else {
        paintState_.activeTool = PaintTool::Pointer;
    }
    LayoutChildren();
    UpdateMenuChecks();
    UpdateTitleAndStatus();
    canvas_.Invalidate();
}

void ViewerWindow::SelectPaintTool(PaintTool tool) {
    CommitInlineNumEdit(true);
    if (tool != PaintTool::Text && textFloatActive_ && overlay_.HasFloatingPaste()) {
        CmdCommitFloatingPaste();
    }
    paintState_.activeTool = tool;
    paintState_.hasLastStrokePt = false;
    if (tool != PaintTool::Pointer && overlay_.HasSelection()) {
        overlay_.ClearAll();
    }
    if (paintSidebarHwnd_) InvalidateRect(paintSidebarHwnd_, nullptr, FALSE);
    if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
    UpdateTitleAndStatus();
    canvas_.Invalidate();
}

bool ViewerWindow::PickColorDialog(uint32_t& inOutRgb, POINT screenAnchor, int* inOutAlpha) {
    return ui::ShowColorPickerPopup(hwnd_, screenAnchor, inOutRgb, paintState_, settings_.darkMode,
        [this, &inOutRgb](uint32_t liveRgb) {
            inOutRgb = liveRgb;
            if (paintState_.opacity < 1) paintState_.opacity = 1;
            RefreshTextFloat();
            if (paintSidebarHwnd_) InvalidateRect(paintSidebarHwnd_, nullptr, FALSE);
            if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
            canvas_.Invalidate();
        }, inOutAlpha);
}

void ViewerWindow::ResetInlineCaretBlink() {
    textCaretVisible_ = true;
    if (hwnd_) {
        KillTimer(hwnd_, kTextCaretTimerId);
        if (textEditing_) SetTimer(hwnd_, kTextCaretTimerId, 530, nullptr);
    }
}

void ViewerWindow::CancelInlineText() {
    if (hwnd_) KillTimer(hwnd_, kTextCaretTimerId);
    textEditing_ = false;
    textFloatActive_ = false;
    textSelectAll_ = false;
    textFloatText_.clear();
    textCaret_ = 0;
    overlay_.ClearAll();
    canvas_.Invalidate();
    ScheduleStatusRefresh();
}

bool ViewerWindow::RenderTextFloat(const std::wstring& text, int32_t anchorX, int32_t anchorY) {
    ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid()) return false;
    const bool isPlaceholder = text.empty();
    if (isPlaceholder && !textEditing_) return false;
    const std::wstring& display = isPlaceholder ? std::wstring(i18n::Tr(L"Текст", L"Text")) : text;
    const int32_t minW = textEditing_
        ? std::clamp<int32_t>(paintState_.fontSize * 9, 220, std::max<int32_t>(220, static_cast<int32_t>(img->width) - 40))
        : 0;
    ImageBuffer buf;
    int32_t ox = 0, oy = 0;
    PaintEngine::TextCaretMetrics cm{};
    size_t cpos = isPlaceholder ? display.size() : std::min(textCaret_, display.size());
    if (!PaintEngine::RenderTextImage(display, paintState_, buf, ox, oy, cpos, &cm, isPlaceholder, minW)) return false;
    const int32_t iw = static_cast<int32_t>(img->width), ih = static_cast<int32_t>(img->height);
    int32_t placeX = anchorX - ox;
    if (paintState_.textAlign == TextAlign::Center) {
        placeX = anchorX - static_cast<int32_t>(buf.width) / 2;
    } else if (paintState_.textAlign == TextAlign::Right) {
        placeX = anchorX - static_cast<int32_t>(buf.width) + ox;
    }
    if (textEditing_ && static_cast<int32_t>(buf.width) <= iw) {
        placeX = std::clamp<int32_t>(placeX, 0, iw - static_cast<int32_t>(buf.width));
    }
    if (!overlay_.BeginFloatingAt(std::move(buf), placeX, anchorY - oy, iw, ih)) return false;
    textOrgX_ = ox;
    textOrgY_ = oy;
    if (cm.valid) {
        textCaretImgX_ = cm.x;
        textCaretImgY_ = cm.y;
        textCaretImgH_ = cm.h;
    }
    textFloatActive_ = true;
    canvas_.InvalidateOverlayOnly();
    ScheduleStatusRefresh();
    return true;
}

void ViewerWindow::RefreshTextFloat() {
    if (!overlay_.HasFloatingPaste()) {
        textFloatActive_ = false;
        textEditing_ = false;
        if (hwnd_) KillTimer(hwnd_, kTextCaretTimerId);
        return;
    }
    if (!textFloatActive_) return;
    // Keep the text anchor aligned cleanly as the user types or toggles effects
    const auto& fp = overlay_.FloatingPaste();
    int32_t ax = fp.imageX + textOrgX_;
    if (paintState_.textAlign == TextAlign::Center) {
        ax = fp.imageX + static_cast<int32_t>(fp.commitW) / 2;
    } else if (paintState_.textAlign == TextAlign::Right) {
        ax = fp.imageX + static_cast<int32_t>(fp.commitW) - textOrgX_;
    }
    RenderTextFloat(textFloatText_, ax, fp.imageY + textOrgY_);
}

void ViewerWindow::EditFloatingText() {
    if (!overlay_.HasFloatingPaste() || !textFloatActive_) {
        textFloatActive_ = false;
        textEditing_ = false;
        return;
    }
    textEditing_ = true;
    textCaret_ = std::min(textCaret_, textFloatText_.size());
    ResetInlineCaretBlink();
    RefreshTextFloat();
    SetFocus(hwnd_);
}

void ViewerWindow::HandleTextToolPlace(int32_t imgX, int32_t imgY) {
    ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid()) return;
    if (overlay_.HasFloatingPaste()) CmdCommitFloatingPaste(); // commit previous object cleanly

    // Direct inline on-canvas text box (no popup dialog!): click on photo -> start typing immediately
    textFloatText_.clear();
    textCaret_ = 0;
    textSelectAll_ = false;
    textEditing_ = true;
    ResetInlineCaretBlink();

    int32_t ax = std::clamp<int32_t>(imgX, 12, std::max<int32_t>(12, static_cast<int32_t>(img->width) - 12));
    int32_t ay = std::clamp<int32_t>(imgY - paintState_.fontSize / 2, 12, std::max<int32_t>(12, static_cast<int32_t>(img->height) - paintState_.fontSize - 12));
    RenderTextFloat(textFloatText_, ax, ay);
    SetFocus(hwnd_);
}

bool ViewerWindow::HandleInlineTextKey(UINT vk, bool ctrl, bool shift) {
    if (!textEditing_ || !textFloatActive_ || !overlay_.HasFloatingPaste()) return false;

    if (vk == VK_ESCAPE) {
        CancelInlineText();
        return true;
    }
    if (vk == VK_RETURN && ctrl) {
        CmdCommitFloatingPaste();
        return true;
    }
    if (vk == VK_RETURN && !ctrl) {
        if (textSelectAll_) { textFloatText_.clear(); textCaret_ = 0; textSelectAll_ = false; }
        textFloatText_.insert(textCaret_, 1, L'\n');
        ++textCaret_;
        ResetInlineCaretBlink();
        RefreshTextFloat();
        return true;
    }
    if (vk == VK_BACK) {
        if (textSelectAll_) {
            textFloatText_.clear();
            textCaret_ = 0;
            textSelectAll_ = false;
        } else if (textCaret_ > 0 && !textFloatText_.empty()) {
            textFloatText_.erase(textCaret_ - 1, 1);
            --textCaret_;
        }
        ResetInlineCaretBlink();
        RefreshTextFloat();
        return true;
    }
    if (vk == VK_DELETE) {
        if (textSelectAll_) {
            textFloatText_.clear();
            textCaret_ = 0;
            textSelectAll_ = false;
        } else if (textCaret_ < textFloatText_.size()) {
            textFloatText_.erase(textCaret_, 1);
        }
        ResetInlineCaretBlink();
        RefreshTextFloat();
        return true;
    }
    if (vk == VK_LEFT && !ctrl) {
        textSelectAll_ = false;
        if (textCaret_ > 0) --textCaret_;
        ResetInlineCaretBlink();
        RefreshTextFloat();
        return true;
    }
    if (vk == VK_RIGHT && !ctrl) {
        textSelectAll_ = false;
        if (textCaret_ < textFloatText_.size()) ++textCaret_;
        ResetInlineCaretBlink();
        RefreshTextFloat();
        return true;
    }
    if (vk == VK_HOME) {
        textSelectAll_ = false;
        size_t nl = textFloatText_.rfind(L'\n', textCaret_ > 0 ? textCaret_ - 1 : 0);
        textCaret_ = (nl == std::wstring::npos || textCaret_ == 0) ? 0 : (nl + 1);
        ResetInlineCaretBlink();
        RefreshTextFloat();
        return true;
    }
    if (vk == VK_END) {
        textSelectAll_ = false;
        size_t nl = textFloatText_.find(L'\n', textCaret_);
        textCaret_ = (nl == std::wstring::npos) ? textFloatText_.size() : nl;
        ResetInlineCaretBlink();
        RefreshTextFloat();
        return true;
    }
    if (ctrl && vk == 'A') {
        textSelectAll_ = !textFloatText_.empty();
        textCaret_ = textFloatText_.size();
        ResetInlineCaretBlink();
        canvas_.Invalidate();
        return true;
    }
    if (ctrl && vk == 'C') {
        if (!textFloatText_.empty() && OpenClipboard(hwnd_)) {
            EmptyClipboard();
            size_t bytes = (textFloatText_.size() + 1) * sizeof(wchar_t);
            if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
                if (void* p = GlobalLock(h)) { std::memcpy(p, textFloatText_.c_str(), bytes); GlobalUnlock(h); }
                SetClipboardData(CF_UNICODETEXT, h);
            }
            CloseClipboard();
        }
        return true;
    }
    if (ctrl && vk == 'V') {
        if (IsClipboardFormatAvailable(CF_UNICODETEXT) && OpenClipboard(hwnd_)) {
            if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                if (const wchar_t* s = static_cast<const wchar_t*>(GlobalLock(h))) {
                    std::wstring clip(s);
                    GlobalUnlock(h);
                    clip.erase(std::remove(clip.begin(), clip.end(), L'\r'), clip.end());
                    if (!clip.empty()) {
                        if (textSelectAll_) { textFloatText_.clear(); textCaret_ = 0; textSelectAll_ = false; }
                        textFloatText_.insert(textCaret_, clip);
                        textCaret_ += clip.size();
                        ResetInlineCaretBlink();
                        RefreshTextFloat();
                    }
                }
            }
            CloseClipboard();
        }
        return true;
    }
    // Alt+Arrows nudge the floating text box itself by 1px / 10px!
    if ((vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) && ctrl) {
        if (const ImageBuffer* img = CurrentFrame()) {
            overlay_.HandleNavigationKey(vk, shift, false, false, img->width, img->height);
            canvas_.Invalidate();
            ScheduleStatusRefresh();
        }
        return true;
    }
    // Let TranslateMessage convert all other keys into localized WM_CHAR!
    return false;
}

void ViewerWindow::HandleInlineTextChar(wchar_t ch) {
    if (!textEditing_ || !textFloatActive_ || !overlay_.HasFloatingPaste()) return;
    if (ch < 32) return; // control characters handled in HandleInlineTextKey
    if (textSelectAll_) {
        textFloatText_.clear();
        textCaret_ = 0;
        textSelectAll_ = false;
    }
    textFloatText_.insert(textCaret_, 1, ch);
    ++textCaret_;
    ResetInlineCaretBlink();
    RefreshTextFloat();
}

void ViewerWindow::RecordBaseUndo() {
    undoIsLayer_.push_back(false);
    if (undoIsLayer_.size() > 64) {
        undoIsLayer_.erase(undoIsLayer_.begin());
    }
}

void ViewerWindow::RecordPaintLayerUndo(PaintLayerSnapshot&& snap) {
    undoIsLayer_.push_back(true);
    layerUndo_.push_back(std::move(snap));
    constexpr size_t kMaxLayerUndoBytes = 192ull * 1024 * 1024;
    auto totalBytes = [&]() {
        size_t n = 0;
        for (const auto& s : layerUndo_) n += s.ByteSize();
        return n;
    };
    while (layerUndo_.size() > static_cast<size_t>(std::max(1, settings_.undoSteps)) ||
           (layerUndo_.size() > 1 && totalBytes() > kMaxLayerUndoBytes)) {
        layerUndo_.erase(layerUndo_.begin());
        for (auto it = undoIsLayer_.begin(); it != undoIsLayer_.end(); ++it) {
            if (*it) { undoIsLayer_.erase(it); break; }
        }
    }
}

void ViewerWindow::ClearAllUndoAndPaintLayer() {
    undoStack_.Clear();
    paintLayer_.Reset();
    undoIsLayer_.clear();
    layerUndo_.clear();
    layerUndo_.shrink_to_fit();
}

void ViewerWindow::CommitPaintLayerIfPresent() {
    ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid()) return;
    if (!paintLayer_.IsValid() || paintLayer_.width != img->width || paintLayer_.height != img->height) return;
    undoStack_.PushFull(*img);
    RecordBaseUndo();
    PaintEngine::FlattenPaintLayer(*img, paintLayer_);
    paintLayer_.Reset();
    layerUndo_.clear();
    layerUndo_.shrink_to_fit();
    undoIsLayer_.erase(std::remove(undoIsLayer_.begin(), undoIsLayer_.end(), true), undoIsLayer_.end());
}

LRESULT CALLBACK ViewerWindow::PaintSidebarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ViewerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    auto hitTest = [&](int x, int y) -> int {
        for (size_t i = 0; i < self->sidebarItems_.size(); ++i) {
            if (PtInRect(&self->sidebarItems_[i].rect, POINT{ x, y })) return static_cast<int>(i);
        }
        if (PtInRect(&self->swapBtnRect_, POINT{ x, y })) return 102;
        int dx1 = x - self->primCircleCenter_.x;
        int dy1 = y - self->primCircleCenter_.y;
        if (dx1 * dx1 + dy1 * dy1 <= self->primCircleRadius_ * self->primCircleRadius_) return 100;
        int dx2 = x - self->secCircleCenter_.x;
        int dy2 = y - self->secCircleCenter_.y;
        if (dx2 * dx2 + dy2 * dy2 <= self->secCircleRadius_ * self->secCircleRadius_) return 101;
        return -1;
    };

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        if (!self->isFullscreen_ && IsOnParentResizeBorder(self->hwnd_, lParam)) return HTTRANSPARENT;
        break;
    case WM_SIZE: {
        int w = LOWORD(lParam);
        UINT dpi = DpiLayout::GetWindowDpi(self->hwnd_);
        int btnW = DpiLayout::Scale(42, dpi);
        int btnH = DpiLayout::Scale(36, dpi);
        int bx = (w - btnW) / 2;
        int y = DpiLayout::Scale(10, dpi);
        int gap = DpiLayout::Scale(4, dpi);
        for (auto& item : self->sidebarItems_) {
            item.rect = { bx, y, bx + btnW, y + btnH };
            y += btnH + gap;
        }
        y += DpiLayout::Scale(20, dpi);
        int cx = w / 2;
        int cy = y + DpiLayout::Scale(18, dpi);
        self->primCircleRadius_ = DpiLayout::Scale(12, dpi);
        self->secCircleRadius_  = DpiLayout::Scale(11, dpi);
        self->primCircleCenter_ = { cx - DpiLayout::Scale(5, dpi), cy - DpiLayout::Scale(2, dpi) };
        self->secCircleCenter_  = { cx + DpiLayout::Scale(6, dpi), cy + DpiLayout::Scale(9, dpi) };
        int swSz = DpiLayout::Scale(22, dpi);
        self->swapBtnRect_ = { cx - swSz / 2, cy + DpiLayout::Scale(28, dpi),
                               cx + swSz / 2, cy + DpiLayout::Scale(28, dpi) + swSz };
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        self->PaintSidebar(hdc, rc.right - rc.left, rc.bottom - rc.top);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        int hit = hitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (hit != self->hoveredSidebarIdx_) {
            self->hoveredSidebarIdx_ = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (hit >= 0 && hit < static_cast<int>(self->sidebarItems_.size())) {
            RECT sr = self->sidebarItems_[hit].rect;
            MapWindowPoints(hwnd, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&sr), 2);
            ui::TrackHoverTooltip(self->hwnd_, sr, self->sidebarItems_[hit].tip, self->settings_.darkMode);
        } else if (hit == 100) {
            RECT sr{ self->primCircleCenter_.x - self->primCircleRadius_, self->primCircleCenter_.y - self->primCircleRadius_,
                     self->primCircleCenter_.x + self->primCircleRadius_, self->primCircleCenter_.y + self->primCircleRadius_ };
            MapWindowPoints(hwnd, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&sr), 2);
            ui::TrackHoverTooltip(self->hwnd_, sr, i18n::Tr(L"Основной цвет", L"Primary Color"), self->settings_.darkMode);
        } else if (hit == 101) {
            RECT sr{ self->secCircleCenter_.x - self->secCircleRadius_, self->secCircleCenter_.y - self->secCircleRadius_,
                     self->secCircleCenter_.x + self->secCircleRadius_, self->secCircleCenter_.y + self->secCircleRadius_ };
            MapWindowPoints(hwnd, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&sr), 2);
            ui::TrackHoverTooltip(self->hwnd_, sr, i18n::Tr(L"Фоновый цвет", L"Background Color"), self->settings_.darkMode);
        } else if (hit == 102) {
            RECT sr = self->swapBtnRect_;
            MapWindowPoints(hwnd, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&sr), 2);
            ui::TrackHoverTooltip(self->hwnd_, sr, i18n::Tr(L"Поменять цвета (X)", L"Swap Colors (X)"), self->settings_.darkMode);
        } else {
            ui::HideHoverTooltip();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        ui::HideHoverTooltip();
        if (self->hoveredSidebarIdx_ != -1) {
            self->hoveredSidebarIdx_ = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            SetCursor(LoadCursorW(nullptr, hitTest(pt.x, pt.y) >= 0 ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        ui::HideHoverTooltip();
        int hit = hitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (hit >= 0 && hit < static_cast<int>(self->sidebarItems_.size())) {
            self->SelectPaintTool(self->sidebarItems_[hit].tool);
        } else if (hit == 100) {
            POINT anc{ self->primCircleCenter_.x + self->primCircleRadius_ + 10, self->primCircleCenter_.y - 120 };
            ClientToScreen(hwnd, &anc);
            if (self->PickColorDialog(self->paintState_.primaryColor, anc, &self->paintState_.opacity)) {
                self->paintState_.opacity = std::clamp(self->paintState_.opacity, 1, 100);
                InvalidateRect(hwnd, nullptr, FALSE);
                if (self->toolOptsHwnd_) InvalidateRect(self->toolOptsHwnd_, nullptr, FALSE);
            }
        } else if (hit == 101) {
            POINT anc{ self->secCircleCenter_.x + self->secCircleRadius_ + 10, self->secCircleCenter_.y - 120 };
            ClientToScreen(hwnd, &anc);
            if (self->PickColorDialog(self->paintState_.secondaryColor, anc, &self->paintState_.opacity)) {
                self->paintState_.opacity = std::clamp(self->paintState_.opacity, 1, 100);
                InvalidateRect(hwnd, nullptr, FALSE);
                if (self->toolOptsHwnd_) InvalidateRect(self->toolOptsHwnd_, nullptr, FALSE);
            }
        } else if (hit == 102) {
            self->paintState_.SwapColors();
            InvalidateRect(hwnd, nullptr, FALSE);
            if (self->toolOptsHwnd_) InvalidateRect(self->toolOptsHwnd_, nullptr, FALSE);
        }
        SetFocus(self->hwnd_);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ViewerWindow::RefreshSidebarLabels() {
    sidebarItems_.clear();
    sidebarItems_.push_back({ PaintTool::Pointer,    ui26::IconId::ToolPointer,    i18n::Tr(L"Указатель", L"Pointer"), {} });
    sidebarItems_.push_back({ PaintTool::Heal,       ui26::IconId::ToolHeal,       i18n::Tr(L"Пластырь", L"Heal"), {} });
    sidebarItems_.push_back({ PaintTool::Clone,      ui26::IconId::ToolClone,      i18n::Tr(L"Штамп (Alt+ЛКМ — источник)", L"Clone Stamp (Alt+Click — source)"), {} });
    sidebarItems_.push_back({ PaintTool::Brush,      ui26::IconId::ToolBrush,      i18n::Tr(L"Кисть ([ / ] размер)", L"Brush ([ / ] size)"), {} });
    sidebarItems_.push_back({ PaintTool::Eraser,     ui26::IconId::ToolEraser,     i18n::Tr(L"Ластик", L"Eraser"), {} });
    sidebarItems_.push_back({ PaintTool::Text,       ui26::IconId::ToolText,       i18n::Tr(L"Текст", L"Text"), {} });
    sidebarItems_.push_back({ PaintTool::Shape,      ui26::IconId::ToolShape,      i18n::Tr(L"Фигуры (Shift — пропорции)", L"Shapes (Shift — constrain)"), {} });
    if (paintSidebarHwnd_) InvalidateRect(paintSidebarHwnd_, nullptr, FALSE);
}

void ViewerWindow::CreatePaintSidebar() {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PaintSidebarWndProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(14, 17, 23));
        wc.lpszClassName = L"PixPeekPaintSidebar";
        RegisterClassExW(&wc);
        reg = true;
    }

    RefreshSidebarLabels();

    paintSidebarHwnd_ = CreateWindowExW(
        0, L"PixPeekPaintSidebar", L"",
        WS_CHILD | WS_CLIPSIBLINGS,
        0, 0, 60, 400,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PAINTSIDEBAR)),
        hInst_, this);
}

void ViewerWindow::PaintSidebar(HDC hdc, int w, int h) {
    if (w <= 0 || h <= 0) return;
    auto pal = ui26::GetPalette(settings_.darkMode);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);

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
    int stride = w * 4;

    ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.toolbarBg);
    ui26::FillRectSolid(dib, w, h, stride, w - 1, 0, w, h, pal.divider);

    int btnW = DpiLayout::Scale(42, dpi);
    int btnH = DpiLayout::Scale(36, dpi);
    int bx = (w - btnW) / 2;
    int y = DpiLayout::Scale(10, dpi);
    int gap = DpiLayout::Scale(4, dpi);
    float rad = static_cast<float>(DpiLayout::Scale(8, dpi));
    float iconSz = static_cast<float>(DpiLayout::Scale(17, dpi));

    for (size_t i = 0; i < sidebarItems_.size(); ++i) {
        auto& item = sidebarItems_[i];
        item.rect = { bx, y, bx + btnW, y + btnH };
        bool active = (paintState_.activeTool == item.tool);
        bool hover = (hoveredSidebarIdx_ == static_cast<int>(i));

        if (active) {
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(bx), static_cast<float>(y),
                                    static_cast<float>(btnW), static_cast<float>(btnH),
                                    rad, pal.accentTop, pal.accentBot);
            ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                      static_cast<float>(bx), static_cast<float>(y),
                                      static_cast<float>(btnW), static_cast<float>(btnH),
                                      rad, 1.0f, 0x40FFFFFFu);
        } else if (hover) {
            ui26::FillRoundedRectAA(dib, w, h, stride,
                                    static_cast<float>(bx), static_cast<float>(y),
                                    static_cast<float>(btnW), static_cast<float>(btnH),
                                    rad, pal.hoverFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                      static_cast<float>(bx), static_cast<float>(y),
                                      static_cast<float>(btnW), static_cast<float>(btnH),
                                      rad, 1.0f, pal.hoverBorder);
        }

        uint32_t fg = active ? 0xFF07131Eu : (hover ? pal.iconHover : pal.iconColor);
        uint32_t ko = active ? pal.accentBot : (hover ? pal.hoverFill : pal.toolbarBg);
        ui26::DrawVectorIcon(dib, w, h, stride, item.icon,
                             bx + btnW * 0.5f, y + btnH * 0.5f, iconSz, fg, ko);
        y += btnH + gap;
    }

    // Subtle divider between tools and color circles
    y += DpiLayout::Scale(8, dpi);
    ui26::FillRectSolid(dib, w, h, stride, DpiLayout::Scale(12, dpi), y, w - DpiLayout::Scale(12, dpi), y + 1, pal.divider);
    y += DpiLayout::Scale(14, dpi);

    // Overlapping Primary (Foreground) + Secondary (Background) color circles + Swap arrow below (1-to-1 with Image 2!)
    int cx = w / 2;
    int cy = y + DpiLayout::Scale(18, dpi);
    primCircleRadius_ = DpiLayout::Scale(12, dpi);
    secCircleRadius_  = DpiLayout::Scale(11, dpi);
    primCircleCenter_ = { cx - DpiLayout::Scale(5, dpi), cy - DpiLayout::Scale(2, dpi) };
    secCircleCenter_  = { cx + DpiLayout::Scale(6, dpi), cy + DpiLayout::Scale(9, dpi) };

    int swSz = DpiLayout::Scale(22, dpi);
    swapBtnRect_ = { cx - swSz / 2, cy + DpiLayout::Scale(28, dpi),
                     cx + swSz / 2, cy + DpiLayout::Scale(28, dpi) + swSz };

    if (hoveredSidebarIdx_ == 102) {
        ui26::FillRoundedRectAA(dib, w, h, stride,
                                static_cast<float>(swapBtnRect_.left), static_cast<float>(swapBtnRect_.top),
                                static_cast<float>(swSz), static_cast<float>(swSz), 5.0f, pal.hoverFill);
    }
    ui26::DrawVectorIcon(dib, w, h, stride, ui26::IconId::ColorSwap,
                         (swapBtnRect_.left + swapBtnRect_.right) * 0.5f,
                         (swapBtnRect_.top + swapBtnRect_.bottom) * 0.5f,
                         static_cast<float>(DpiLayout::Scale(13, dpi)),
                         hoveredSidebarIdx_ == 102 ? pal.iconHover : pal.textSecondary);

    // Secondary (Background) circle behind
    uint32_t secArgb = 0xFF000000u | (paintState_.secondaryColor & 0x00FFFFFFu);
    ui26::DrawCircleAA(dib, w, h, stride,
                       static_cast<float>(secCircleCenter_.x), static_cast<float>(secCircleCenter_.y),
                       static_cast<float>(secCircleRadius_), 0.0f, true, secArgb);
    ui26::DrawCircleAA(dib, w, h, stride,
                       static_cast<float>(secCircleCenter_.x), static_cast<float>(secCircleCenter_.y),
                       static_cast<float>(secCircleRadius_), hoveredSidebarIdx_ == 101 ? 2.0f : 1.4f, false,
                       hoveredSidebarIdx_ == 101 ? 0xFFFFFFFFu : pal.borderSubtle);

    // Primary (Foreground) circle in front
    uint32_t primArgb = 0xFF000000u | (paintState_.primaryColor & 0x00FFFFFFu);
    ui26::DrawCircleAA(dib, w, h, stride,
                       static_cast<float>(primCircleCenter_.x), static_cast<float>(primCircleCenter_.y),
                       static_cast<float>(primCircleRadius_) + 1.8f, 0.0f, true, pal.toolbarBg);
    ui26::DrawCircleAA(dib, w, h, stride,
                       static_cast<float>(primCircleCenter_.x), static_cast<float>(primCircleCenter_.y),
                       static_cast<float>(primCircleRadius_), 0.0f, true, primArgb);
    ui26::DrawCircleAA(dib, w, h, stride,
                       static_cast<float>(primCircleCenter_.x), static_cast<float>(primCircleCenter_.y),
                       static_cast<float>(primCircleRadius_), hoveredSidebarIdx_ == 100 ? 2.2f : 1.5f, false,
                       hoveredSidebarIdx_ == 100 ? 0xFFFFFFFFu : 0xCCFFFFFFu);

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

namespace {
enum OptId : int {
    OPT_HEAL_SPOT = 10,
    OPT_HEAL_SOFT = 11,
    OPT_HEAL_OBJECT = 12,
    OPT_HEAL_SIZE = 13,
    OPT_CLONE_PAINT = 20,
    OPT_CLONE_SOURCE = 21,
    OPT_CLONE_ALIGNED = 22,
    OPT_CLONE_SAMPLE_ALL = 23,
    OPT_BRUSH_POPUP = 30,
    OPT_OPACITY = 31,
    OPT_FLOW = 32,
    OPT_MIRROR = 33,
    OPT_SCATTER = 34,
    OPT_HARD_TIP = 35,
    OPT_FONT_FAMILY = 41,
    OPT_TEXT_COLOR = 42,
    OPT_FONT_SIZE = 43,
    OPT_TEXT_FORMAT = 44,
    OPT_TEXT_STYLES = 45,
    OPT_SHAPE_KIND = 50,
    OPT_SHAPE_WIDTH = 51,
    OPT_SHAPE_STROKE = 52,
    OPT_SHAPE_STROKE_COLOR = 53,
    OPT_SHAPE_FILL = 54,
    OPT_SHAPE_FILL_COLOR = 55,
    OPT_SHAPE_OPACITY = 56,
    OPT_SHAPE_SHADOW = 57
};
} // namespace

LRESULT CALLBACK ViewerWindow::OptEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                                   UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<ViewerWindow*>(dwRefData);
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            if (self) self->CommitInlineNumEdit(true);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            if (self) self->CommitInlineNumEdit(false);
            return 0;
        }
    } else if (msg == WM_KILLFOCUS) {
        if (self) self->CommitInlineNumEdit(true);
        return 0;
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, OptEditSubclassProc, uIdSubclass);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void ViewerWindow::BeginInlineNumEdit(int fieldId, const RECT& boxRc, int curVal) {
    CommitInlineNumEdit(false);
    if (!toolOptsHwnd_) return;
    optEditFieldId_ = fieldId;
    UINT dpi = DpiLayout::GetWindowDpi(toolOptsHwnd_);
    int padL = DpiLayout::Scale(4, dpi);
    int ew = std::max(24, static_cast<int>(boxRc.right - boxRc.left) - padL);
    int boxH = static_cast<int>(boxRc.bottom - boxRc.top);

    // Measure exact font line height so Win32 Edit (top-aligned internally) sits pixel-locked on DT_VCENTER
    int textH = DpiLayout::Scale(14, dpi);
    if (HDC hdc = GetDC(toolOptsHwnd_)) {
        HFONT oldF = static_cast<HFONT>(SelectObject(hdc, uiFontSmall_));
        TEXTMETRICW tm{};
        if (GetTextMetricsW(hdc, &tm) && tm.tmHeight > 0) textH = tm.tmHeight;
        SelectObject(hdc, oldF);
        ReleaseDC(toolOptsHwnd_, hdc);
    }
    int eh = std::min(std::max(12, boxH - 2), textH + 1);
    int ey = boxRc.top + (boxH - eh) / 2;

    optEditHwnd_ = CreateWindowExW(
        0, L"Edit", std::to_wstring(curVal).c_str(),
        WS_CHILD | WS_VISIBLE | ES_RIGHT | ES_NUMBER | ES_AUTOHSCROLL,
        boxRc.left + padL, ey, ew, eh,
        toolOptsHwnd_, nullptr, hInst_, nullptr);
    if (optEditHwnd_) {
        SendMessageW(optEditHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFontSmall_), TRUE);
        SendMessageW(optEditHwnd_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        SetWindowSubclass(optEditHwnd_, OptEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
        InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
        SetFocus(optEditHwnd_);
        SendMessageW(optEditHwnd_, EM_SETSEL, 0, -1);
    }
}

void ViewerWindow::CommitInlineNumEdit(bool apply) {
    if (!optEditHwnd_) return;
    HWND ed = optEditHwnd_;
    int fid = optEditFieldId_;
    optEditHwnd_ = nullptr;
    optEditFieldId_ = 0;

    if (apply && IsWindow(ed)) {
        wchar_t buf[32]{};
        GetWindowTextW(ed, buf, static_cast<int>(std::size(buf)));
        int v = _wtoi(buf);
        if (fid == OPT_HEAL_SIZE) paintState_.healSize = std::clamp(v, 1, 5000);
        else if (fid == OPT_OPACITY) paintState_.opacity = std::clamp(v, 1, 100);
        else if (fid == OPT_FLOW) paintState_.flow = std::clamp(v, 1, 100);
        else if (fid == OPT_FONT_SIZE) paintState_.fontSize = std::clamp(v, 1, 1000);
        else if (fid == OPT_SHAPE_WIDTH) paintState_.shapeStrokeWidth = std::clamp(v, 1, 200);
        else if (fid == OPT_SHAPE_OPACITY) paintState_.shapeOpacity = std::clamp(v, 1, 100);
        RefreshTextFloat();
    }
    if (IsWindow(ed)) DestroyWindow(ed);
    if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
    canvas_.Invalidate();
    if (hwnd_) SetFocus(hwnd_);
}

LRESULT CALLBACK ViewerWindow::ToolOptsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ViewerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        if (!self->isFullscreen_ && IsOnParentResizeBorder(self->hwnd_, lParam)) return HTTRANSPARENT;
        break;
    case WM_CTLCOLOREDIT: {
        HDC ehdc = reinterpret_cast<HDC>(wParam);
        auto pal = ui26::GetPalette(self->settings_.darkMode);
        if (!self->optEditBgBrush_) {
            self->optEditBgBrush_ = CreateSolidBrush(ui26::ArgbToColorRef(pal.chipFill));
        }
        SetTextColor(ehdc, ui26::ArgbToColorRef(pal.textPrimary));
        SetBkColor(ehdc, ui26::ArgbToColorRef(pal.chipFill));
        return reinterpret_cast<LRESULT>(self->optEditBgBrush_);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        self->PaintToolOptsBar(hdc, rc.right - rc.left, rc.bottom - rc.top);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int hit = -1;
        for (size_t i = 0; i < self->optCtrls_.size(); ++i) {
            if (PtInRect(&self->optCtrls_[i].rect, pt)) { hit = static_cast<int>(i); break; }
        }
        if (hit != self->hoveredOptIdx_) {
            self->hoveredOptIdx_ = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (self->hoveredOptIdx_ != -1) {
            self->hoveredOptIdx_ = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            bool over = false;
            for (const auto& c : self->optCtrls_) {
                if (PtInRect(&c.rect, pt)) { over = true; break; }
            }
            SetCursor(LoadCursorW(nullptr, over ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        self->CommitInlineNumEdit(true);
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        for (const auto& c : self->optCtrls_) {
            if (!PtInRect(&c.rect, pt)) continue;

            POINT anchor{ c.rect.left, c.rect.bottom + 4 };
            ClientToScreen(hwnd, &anchor);
            auto liveRefresh = [self, hwnd]() {
                InvalidateRect(hwnd, nullptr, FALSE);
                if (self->paintSidebarHwnd_) InvalidateRect(self->paintSidebarHwnd_, nullptr, FALSE);
                self->RefreshTextFloat(); // live text follows font / colour / format / styles
                self->canvas_.Invalidate();
            };

            switch (c.id) {
            case OPT_HEAL_SPOT:   self->paintState_.healMethod = HealMethod::Spot;   liveRefresh(); break;
            case OPT_HEAL_SOFT:   self->paintState_.healMethod = HealMethod::Soft;   liveRefresh(); break;
            case OPT_HEAL_OBJECT: self->paintState_.healMethod = HealMethod::Object; liveRefresh(); break;
            case OPT_CLONE_PAINT:  self->paintState_.cloneMode = CloneMode::Paint;  liveRefresh(); break;
            case OPT_CLONE_SOURCE: self->paintState_.cloneMode = CloneMode::Source; liveRefresh(); break;
            case OPT_CLONE_ALIGNED:    self->paintState_.cloneAligned = !self->paintState_.cloneAligned; liveRefresh(); break;
            case OPT_CLONE_SAMPLE_ALL: self->paintState_.cloneSampleAll = !self->paintState_.cloneSampleAll; liveRefresh(); break;
            case OPT_SCATTER:          self->paintState_.scatter = !self->paintState_.scatter; liveRefresh(); break;
            case OPT_HARD_TIP:         self->paintState_.hardTip = !self->paintState_.hardTip; liveRefresh(); break;

            case OPT_BRUSH_POPUP:
                ui::ShowBrushSettingsPopup(self->hwnd_, anchor, self->paintState_, self->settings_.darkMode, liveRefresh);
                liveRefresh();
                break;

            case OPT_HEAL_SIZE:
            case OPT_OPACITY:
            case OPT_FLOW:
            case OPT_FONT_SIZE:
            case OPT_SHAPE_WIDTH:
            case OPT_SHAPE_OPACITY: {
                int* valPtr = (c.id == OPT_HEAL_SIZE)     ? &self->paintState_.healSize
                            : (c.id == OPT_OPACITY)       ? &self->paintState_.opacity
                            : (c.id == OPT_FLOW)          ? &self->paintState_.flow
                            : (c.id == OPT_FONT_SIZE)     ? &self->paintState_.fontSize
                            : (c.id == OPT_SHAPE_WIDTH)   ? &self->paintState_.shapeStrokeWidth
                            : &self->paintState_.shapeOpacity;
                int refVal = (c.id == OPT_HEAL_SIZE)      ? self->paintState_.lastUsed.healSize
                           : (c.id == OPT_OPACITY)        ? self->paintState_.lastUsed.opacity
                           : (c.id == OPT_FLOW)           ? self->paintState_.lastUsed.flow
                           : (c.id == OPT_FONT_SIZE)      ? self->paintState_.lastUsed.fontSize
                           : (c.id == OPT_SHAPE_WIDTH)    ? self->paintState_.lastUsed.shapeStrokeWidth
                           : self->paintState_.lastUsed.shapeOpacity;
                bool progressive = (c.id == OPT_HEAL_SIZE || c.id == OPT_FONT_SIZE || c.id == OPT_SHAPE_WIDTH);
                if (PtInRect(&c.arrowRect, pt)) {
                    ui::ShowSliderPopover(self->hwnd_, anchor, c.minVal, c.maxVal, *valPtr,
                                          self->settings_.darkMode,
                                          [valPtr, liveRefresh](int v) { *valPtr = v; liveRefresh(); },
                                          refVal, progressive);
                    liveRefresh();
                } else {
                    RECT editRc = c.rect;
                    editRc.right = c.arrowRect.left;
                    self->BeginInlineNumEdit(c.id, editRc, *valPtr);
                }
                return 0;
            }

            case OPT_MIRROR:
                ui::ShowMirrorModePopup(self->hwnd_, anchor, self->paintState_, self->settings_.darkMode, liveRefresh);
                liveRefresh();
                break;

            case OPT_FONT_FAMILY:
                ui::ShowFontFamilyPopup(self->hwnd_, anchor, self->paintState_, self->settings_.darkMode, liveRefresh);
                liveRefresh();
                break;

            case OPT_TEXT_COLOR:
                if (self->PickColorDialog(self->paintState_.textColor, anchor, &self->paintState_.textAlpha)) {
                    liveRefresh();
                }
                break;

            case OPT_TEXT_FORMAT:
                ui::ShowTextFormatPopup(self->hwnd_, anchor, self->paintState_, self->settings_.darkMode, liveRefresh);
                liveRefresh();
                break;

            case OPT_TEXT_STYLES:
                ui::ShowTextStylesPopup(self->hwnd_, anchor, self->paintState_, self->settings_.darkMode, liveRefresh);
                liveRefresh();
                break;

            case OPT_SHAPE_KIND:
                ui::ShowShapePickerPopup(self->hwnd_, anchor, self->paintState_, self->settings_.darkMode, liveRefresh);
                liveRefresh();
                break;

            case OPT_SHAPE_STROKE:
                self->paintState_.shapeStroke = !self->paintState_.shapeStroke;
                if (!self->paintState_.shapeStroke && !self->paintState_.shapeFill) self->paintState_.shapeFill = true;
                liveRefresh();
                break;

            case OPT_SHAPE_STROKE_COLOR:
                if (self->PickColorDialog(self->paintState_.primaryColor, anchor)) {
                    self->paintState_.shapeStroke = true;
                    liveRefresh();
                }
                break;

            case OPT_SHAPE_FILL:
                self->paintState_.shapeFill = !self->paintState_.shapeFill;
                if (!self->paintState_.shapeStroke && !self->paintState_.shapeFill) self->paintState_.shapeStroke = true;
                liveRefresh();
                break;

            case OPT_SHAPE_FILL_COLOR:
                if (self->PickColorDialog(self->paintState_.shapeFillColor, anchor)) {
                    self->paintState_.shapeFill = true;
                    liveRefresh();
                }
                break;

            case OPT_SHAPE_SHADOW:
                self->paintState_.shapeShadow = !self->paintState_.shapeShadow;
                liveRefresh();
                break;
            }
            SetFocus(self->hwnd_);
            return 0;
        }
        SetFocus(self->hwnd_);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ViewerWindow::CreateToolOptsBar() {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ToolOptsWndProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(27, 28, 32));
        wc.lpszClassName = L"PixPeekToolOptsBar";
        RegisterClassExW(&wc);
        reg = true;
    }
    toolOptsHwnd_ = CreateWindowExW(
        0, L"PixPeekToolOptsBar", L"",
        WS_CHILD | WS_CLIPSIBLINGS,
        0, 0, 400, 38,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TOOLOPTS)),
        hInst_, this);
}

void ViewerWindow::PaintToolOptsBar(HDC hdc, int w, int h) {
    if (w <= 0 || h <= 0) return;
    auto pal = ui26::GetPalette(settings_.darkMode);
    UINT dpi = DpiLayout::GetWindowDpi(hwnd_);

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
    int stride = w * 4;

    ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.toolbarBg);
    ui26::FillRectSolid(dib, w, h, stride, 0, h - 1, w, h, pal.divider);

    optCtrls_.clear();
    SetBkMode(mem, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(mem, uiFontSmall_));

    int x = DpiLayout::Scale(14, dpi);
    int ctrlH = DpiLayout::Scale(26, dpi);
    int ctrlY = (h - ctrlH) / 2;
    float rad = static_cast<float>(DpiLayout::Scale(5, dpi));

    // Leftmost active tool vector icon (matches Screenshots 2-6)
    ui26::IconId activeIcon = ui26::IconId::ToolPointer;
    switch (paintState_.activeTool) {
    case PaintTool::Pointer:    activeIcon = ui26::IconId::ToolPointer; break;
    case PaintTool::Heal:       activeIcon = ui26::IconId::ToolHeal; break;
    case PaintTool::Clone:      activeIcon = ui26::IconId::ToolClone; break;
    case PaintTool::Brush:      activeIcon = ui26::IconId::ToolBrush; break;
    case PaintTool::Eraser:     activeIcon = ui26::IconId::ToolEraser; break;
    case PaintTool::Text:       activeIcon = ui26::IconId::ToolText; break;
    case PaintTool::Shape:      activeIcon = ui26::IconId::ToolShape; break;
    }
    uint32_t barIconCol = (paintState_.activeTool == PaintTool::Pointer) ? pal.accentText : pal.iconColor;
    ui26::DrawVectorIcon(dib, w, h, stride, activeIcon,
                         static_cast<float>(x + DpiLayout::Scale(9, dpi)), h * 0.5f,
                         static_cast<float>(DpiLayout::Scale(16, dpi)), barIconCol, pal.toolbarBg);
    x += DpiLayout::Scale(30, dpi);

    auto drawLabel = [&](const wchar_t* text) {
        SelectObject(mem, uiFontBold_);
        SIZE sz = DpiLayout::MeasureText(mem, uiFontBold_, text);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
        RECT rc{ x, 0, x + sz.cx + 4, h };
        DrawTextW(mem, text, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        x += sz.cx + DpiLayout::Scale(8, dpi);
        SelectObject(mem, uiFontSmall_);
    };

    auto addSegBtn = [&](int id, const wchar_t* text, bool active) {
        SIZE sz = DpiLayout::MeasureText(mem, uiFontBold_, text);
        int bw = std::max(DpiLayout::Scale(64, dpi), static_cast<int>(sz.cx) + DpiLayout::Scale(22, dpi));
        RECT rc{ x, ctrlY, x + bw, ctrlY + ctrlH };
        int idx = static_cast<int>(optCtrls_.size());
        bool hov = (hoveredOptIdx_ == idx);
        optCtrls_.push_back({ OptCtrlKind::SegBtn, id, rc, {}, active, 0, 0 });

        if (active) {
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(bw), static_cast<float>(ctrlH), rad, pal.accentTop, pal.accentBot);
        } else {
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(bw), static_cast<float>(ctrlH), rad,
                                    hov ? pal.hoverFill : pal.chipFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                      static_cast<float>(bw), static_cast<float>(ctrlH), rad, 1.0f,
                                      hov ? pal.hoverBorder : pal.chipBorder);
        }
        SelectObject(mem, active ? uiFontBold_ : uiFontSmall_);
        SetTextColor(mem, ui26::ArgbToColorRef(active ? 0xFFFFFFFFu : pal.textSecondary));
        DrawTextW(mem, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        x += bw + DpiLayout::Scale(4, dpi);
    };

    auto addNumBox = [&](int id, const std::wstring& valStr, int minV, int maxV, int boxW) {
        RECT rc{ x, ctrlY, x + boxW, ctrlY + ctrlH };
        int arrowW = DpiLayout::Scale(18, dpi);
        RECT arc{ rc.right - arrowW, rc.top, rc.right, rc.bottom };
        int idx = static_cast<int>(optCtrls_.size());
        bool hov = (hoveredOptIdx_ == idx || optEditFieldId_ == id);
        optCtrls_.push_back({ OptCtrlKind::NumBox, id, rc, arc, false, minV, maxV });

        ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                static_cast<float>(boxW), static_cast<float>(ctrlH), rad, pal.chipFill);
        ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                  static_cast<float>(boxW), static_cast<float>(ctrlH), rad, 1.0f,
                                  hov ? pal.accentTop : pal.chipBorder);

        if (optEditFieldId_ != id) {
            SelectObject(mem, uiFontSmall_);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT tr{ rc.left + DpiLayout::Scale(4, dpi), rc.top, arc.left, rc.bottom };
            DrawTextW(mem, valStr.c_str(), -1, &tr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
        ui26::DrawDropdownArrowAA(dib, w, h, stride,
                                  (arc.left + arc.right) * 0.5f, (arc.top + arc.bottom) * 0.5f,
                                  static_cast<float>(DpiLayout::Scale(3, dpi)) + 0.5f, pal.textSecondary);
        x += boxW + DpiLayout::Scale(14, dpi);
    };

    auto addBrushBox = [&]() {
        int bw = DpiLayout::Scale(62, dpi);
        RECT rc{ x, ctrlY, x + bw, ctrlY + ctrlH };
        int idx = static_cast<int>(optCtrls_.size());
        bool hov = (hoveredOptIdx_ == idx);
        optCtrls_.push_back({ OptCtrlKind::BrushBox, OPT_BRUSH_POPUP, rc, rc, false, 1, 5000 });

        if (hov) {
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(bw), static_cast<float>(ctrlH), rad, pal.hoverFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                      static_cast<float>(bw), static_cast<float>(ctrlH), rad, 1.0f, pal.accentTop);
        }

        // Mini live feathered dab preview circle
        float dabCx = static_cast<float>(rc.left + DpiLayout::Scale(14, dpi));
        float dabCy = (rc.top + rc.bottom) * 0.5f;
        float dabR = std::clamp(3.0f + std::sqrt(static_cast<float>(paintState_.brushSize)) * 0.45f,
                                3.0f, static_cast<float>(DpiLayout::Scale(9, dpi)));
        float soft01 = paintState_.hardTip ? 0.0f : (paintState_.softness / 100.0f);
        int ir = static_cast<int>(std::ceil(dabR)) + 1;
        for (int dy = -ir; dy <= ir; ++dy) {
            for (int dx = -ir; dx <= ir; ++dx) {
                float a = PaintEngine::EvalBrushMask(static_cast<float>(dx), static_cast<float>(dy),
                                                     dabR, soft01, paintState_.brushShape,
                                                     static_cast<float>(paintState_.angleDeg),
                                                     paintState_.roundness / 100.0f, paintState_.hardTip);
                if (a > 0.01f) {
                    ui26::BlendPixel(dib, w, h, stride, static_cast<int>(dabCx) + dx, static_cast<int>(dabCy) + dy,
                                     0xFFFFFFFFu, a);
                }
            }
        }

        // Stacked numeric size + tiny ▾ arrow on right of dab
        std::wstring szTxt = std::to_wstring(paintState_.brushSize);
        SelectObject(mem, uiFontSmall_);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
        RECT nrc{ rc.left + DpiLayout::Scale(28, dpi), rc.top, rc.right - DpiLayout::Scale(4, dpi), rc.top + ctrlH / 2 + 2 };
        DrawTextW(mem, szTxt.c_str(), -1, &nrc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        ui26::DrawDropdownArrowAA(dib, w, h, stride,
                                  (nrc.left + nrc.right) * 0.5f, static_cast<float>(rc.bottom - DpiLayout::Scale(6, dpi)),
                                  static_cast<float>(DpiLayout::Scale(3, dpi)), pal.textSecondary);
        x += bw + DpiLayout::Scale(14, dpi);
    };

    auto addToggle = [&](int id, const wchar_t* label, bool on) {
        int tw = DpiLayout::Scale(32, dpi);
        int th = DpiLayout::Scale(17, dpi);
        int ty = (h - th) / 2;
        SIZE lsz = DpiLayout::MeasureText(mem, uiFontSmall_, label);
        int totalW = tw + DpiLayout::Scale(8, dpi) + lsz.cx + 4;
        RECT rc{ x, ctrlY, x + totalW, ctrlY + ctrlH };
        optCtrls_.push_back({ OptCtrlKind::Toggle, id, rc, {}, on, 0, 1 });

        ui26::DrawToggleSwitchAA(dib, w, h, stride, static_cast<float>(x), static_cast<float>(ty),
                                 static_cast<float>(tw), static_cast<float>(th), on, pal);
        SelectObject(mem, uiFontSmall_);
        SetTextColor(mem, ui26::ArgbToColorRef(on ? pal.textPrimary : pal.textSecondary));
        RECT lrc{ x + tw + DpiLayout::Scale(8, dpi), 0, x + totalW, h };
        DrawTextW(mem, label, -1, &lrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        x += totalW + DpiLayout::Scale(14, dpi);
    };

    auto addDropdown = [&](int id, const std::wstring& valStr, int boxW) {
        RECT rc{ x, ctrlY, x + boxW, ctrlY + ctrlH };
        int idx = static_cast<int>(optCtrls_.size());
        bool hov = (hoveredOptIdx_ == idx);
        optCtrls_.push_back({ OptCtrlKind::Dropdown, id, rc, rc, false, 0, 0 });

        ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                static_cast<float>(boxW), static_cast<float>(ctrlH), rad, pal.chipFill);
        ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                  static_cast<float>(boxW), static_cast<float>(ctrlH), rad, 1.0f,
                                  hov ? pal.accentTop : pal.chipBorder);

        SelectObject(mem, uiFontSmall_);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
        RECT tr{ rc.left + DpiLayout::Scale(8, dpi), rc.top, rc.right - DpiLayout::Scale(20, dpi), rc.bottom };
        DrawTextW(mem, valStr.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        ui26::DrawDropdownArrowAA(dib, w, h, stride,
                                  static_cast<float>(rc.right - DpiLayout::Scale(11, dpi)), (rc.top + rc.bottom) * 0.5f,
                                  static_cast<float>(DpiLayout::Scale(3, dpi)) + 0.5f, pal.textSecondary);
        x += boxW + DpiLayout::Scale(14, dpi);
    };

    if (paintState_.activeTool == PaintTool::Heal) {
        drawLabel(i18n::Tr(L"Метод:", L"Method:"));
        addSegBtn(OPT_HEAL_SPOT,   i18n::Tr(L"Пятно",  L"Spot"),   paintState_.healMethod == HealMethod::Spot);
        addSegBtn(OPT_HEAL_SOFT,   i18n::Tr(L"Мягкий", L"Soft"),   paintState_.healMethod == HealMethod::Soft);
        addSegBtn(OPT_HEAL_OBJECT, i18n::Tr(L"Объект", L"Object"), paintState_.healMethod == HealMethod::Object);
        x += DpiLayout::Scale(10, dpi);
        drawLabel(i18n::Tr(L"Размер:", L"Size:"));
        addNumBox(OPT_HEAL_SIZE, std::to_wstring(paintState_.healSize), 1, 5000, DpiLayout::Scale(70, dpi));
    } else if (paintState_.activeTool == PaintTool::Clone) {
        drawLabel(i18n::Tr(L"Режим:", L"Mode:"));
        addSegBtn(OPT_CLONE_PAINT,  i18n::Tr(L"Краска",   L"Paint"),  paintState_.cloneMode == CloneMode::Paint);
        addSegBtn(OPT_CLONE_SOURCE, i18n::Tr(L"Источник", L"Source"), paintState_.cloneMode == CloneMode::Source);
        x += DpiLayout::Scale(10, dpi);
        drawLabel(i18n::Tr(L"Кисть:", L"Brush:"));
        addBrushBox();
        drawLabel(i18n::Tr(L"Непрозрачность:", L"Opacity:"));
        addNumBox(OPT_OPACITY, std::to_wstring(paintState_.opacity) + L"%", 1, 100, DpiLayout::Scale(66, dpi));
        addToggle(OPT_CLONE_ALIGNED,    i18n::Tr(L"Выровнено", L"Aligned"), paintState_.cloneAligned);
        addToggle(OPT_CLONE_SAMPLE_ALL, i18n::Tr(L"Все слои",  L"Sample All"), paintState_.cloneSampleAll);
    } else if (paintState_.activeTool == PaintTool::Brush) {
        drawLabel(i18n::Tr(L"Кисть:", L"Brush:"));
        addBrushBox();
        drawLabel(i18n::Tr(L"Непрозрачность:", L"Opacity:"));
        addNumBox(OPT_OPACITY, std::to_wstring(paintState_.opacity) + L"%", 1, 100, DpiLayout::Scale(66, dpi));
        drawLabel(i18n::Tr(L"Поток:", L"Flow:"));
        addNumBox(OPT_FLOW, std::to_wstring(paintState_.flow) + L"%", 1, 100, DpiLayout::Scale(66, dpi));
        drawLabel(i18n::Tr(L"Зеркало:", L"Mirror:"));
        const wchar_t* mirLbl = i18n::Tr(L"Нет", L"Off");
        if (paintState_.mirror == MirrorMode::Horizontal) mirLbl = i18n::Tr(L"Гориз.", L"Horiz.");
        else if (paintState_.mirror == MirrorMode::Vertical) mirLbl = i18n::Tr(L"Верт.", L"Vert.");
        else if (paintState_.mirror == MirrorMode::Both) mirLbl = i18n::Tr(L"Обе оси", L"Both");
        addDropdown(OPT_MIRROR, mirLbl, DpiLayout::Scale(88, dpi));
        addToggle(OPT_SCATTER,  i18n::Tr(L"Разброс",        L"Scatter"),  paintState_.scatter);
        addToggle(OPT_HARD_TIP, i18n::Tr(L"Жёсткий кончик", L"Hard Tip"), paintState_.hardTip);
    } else if (paintState_.activeTool == PaintTool::Eraser) {
        drawLabel(i18n::Tr(L"Кисть:", L"Brush:"));
        addBrushBox();
        drawLabel(i18n::Tr(L"Непрозрачность:", L"Opacity:"));
        addNumBox(OPT_OPACITY, std::to_wstring(paintState_.opacity) + L"%", 1, 100, DpiLayout::Scale(66, dpi));
        drawLabel(i18n::Tr(L"Поток:", L"Flow:"));
        addNumBox(OPT_FLOW, std::to_wstring(paintState_.flow) + L"%", 1, 100, DpiLayout::Scale(66, dpi));
        addToggle(OPT_HARD_TIP, i18n::Tr(L"Жёсткий кончик", L"Hard Tip"), paintState_.hardTip);

        SelectObject(mem, uiFontSmall_);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
        RECT hrc{ x, 0, w - DpiLayout::Scale(10, dpi), h };
        DrawTextW(mem, i18n::Tr(L"Слой ретуши", L"Retouch layer"), -1, &hrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else if (paintState_.activeTool == PaintTool::Text) {
        drawLabel(i18n::Tr(L"Шрифт:", L"Font:"));
        addDropdown(OPT_FONT_FAMILY, paintState_.fontFamily, DpiLayout::Scale(128, dpi));

        drawLabel(i18n::Tr(L"Цвет:", L"Color:"));
        {
            int cw = DpiLayout::Scale(42, dpi);
            RECT rc{ x, ctrlY, x + cw, ctrlY + ctrlH };
            int idx = static_cast<int>(optCtrls_.size());
            bool hov = (hoveredOptIdx_ == idx);
            optCtrls_.push_back({ OptCtrlKind::ColorBox, OPT_TEXT_COLOR, rc, {}, false, 0, 0 });
            uint32_t txtAlpha = static_cast<uint32_t>(std::clamp(paintState_.textAlpha, 0, 100) * 255 / 100);
            if (txtAlpha < 255u) {
                for (int sy = rc.top + 1; sy < rc.bottom - 1; ++sy) {
                    uint32_t* srow = reinterpret_cast<uint32_t*>(dib + static_cast<size_t>(sy) * stride);
                    for (int sx = rc.left + 1; sx < rc.right - 1; ++sx) {
                        srow[sx] = (((sx >> 2) ^ (sy >> 2)) & 1) ? pal.checkerA : pal.checkerB;
                    }
                }
            }
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(cw), static_cast<float>(ctrlH), rad,
                                    (txtAlpha << 24) | (paintState_.textColor & 0x00FFFFFFu));
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                      static_cast<float>(cw), static_cast<float>(ctrlH), rad, 1.2f,
                                      hov ? 0xFFFFFFFFu : pal.chipBorder);
            x += cw + DpiLayout::Scale(14, dpi);
        }

        drawLabel(i18n::Tr(L"Размер:", L"Size:"));
        addNumBox(OPT_FONT_SIZE, std::to_wstring(paintState_.fontSize), 1, 1000, DpiLayout::Scale(66, dpi));

        drawLabel(i18n::Tr(L"Формат:", L"Format:"));
        {
            int bw = DpiLayout::Scale(56, dpi);
            RECT rc{ x, ctrlY, x + bw, ctrlY + ctrlH };
            int idx = static_cast<int>(optCtrls_.size());
            bool hov = (hoveredOptIdx_ == idx);
            optCtrls_.push_back({ OptCtrlKind::ActionBtn, OPT_TEXT_FORMAT, rc, {}, false, 0, 0 });
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(bw), static_cast<float>(ctrlH), rad,
                                    hov ? pal.hoverFill : pal.chipFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                      static_cast<float>(bw), static_cast<float>(ctrlH), rad, 1.0f,
                                      hov ? pal.accentTop : pal.chipBorder);
            SelectObject(mem, uiFontBold_);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT tr{ rc.left + DpiLayout::Scale(6, dpi), rc.top, rc.right - DpiLayout::Scale(16, dpi), rc.bottom };
            DrawTextW(mem, L"A≡", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            ui26::DrawDropdownArrowAA(dib, w, h, stride,
                                      static_cast<float>(rc.right - DpiLayout::Scale(10, dpi)), (rc.top + rc.bottom) * 0.5f,
                                      static_cast<float>(DpiLayout::Scale(3, dpi)) + 0.5f, pal.textSecondary);
            x += bw + DpiLayout::Scale(14, dpi);
        }

        drawLabel(i18n::Tr(L"Стили:", L"Styles:"));
        {
            int bw = DpiLayout::Scale(56, dpi);
            RECT rc{ x, ctrlY, x + bw, ctrlY + ctrlH };
            int idx = static_cast<int>(optCtrls_.size());
            bool hov = (hoveredOptIdx_ == idx);
            bool anyStyle = paintState_.styleCurve || paintState_.styleDeform || paintState_.styleBg ||
                            paintState_.styleOutline || paintState_.styleShadow;
            optCtrls_.push_back({ OptCtrlKind::ActionBtn, OPT_TEXT_STYLES, rc, {}, anyStyle, 0, 0 });
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(bw), static_cast<float>(ctrlH), rad,
                                    anyStyle ? pal.accentSoft : (hov ? pal.hoverFill : pal.chipFill));
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                      static_cast<float>(bw), static_cast<float>(ctrlH), rad, 1.0f,
                                      (hov || anyStyle) ? pal.accentTop : pal.chipBorder);
            SelectObject(mem, uiFontBold_);
            SetTextColor(mem, ui26::ArgbToColorRef(anyStyle ? pal.accentText : pal.textPrimary));
            RECT tr{ rc.left + DpiLayout::Scale(6, dpi), rc.top, rc.right - DpiLayout::Scale(16, dpi), rc.bottom };
            DrawTextW(mem, L"A★", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            ui26::DrawDropdownArrowAA(dib, w, h, stride,
                                      static_cast<float>(rc.right - DpiLayout::Scale(10, dpi)), (rc.top + rc.bottom) * 0.5f,
                                      static_cast<float>(DpiLayout::Scale(3, dpi)) + 0.5f, pal.textSecondary);
            x += bw + DpiLayout::Scale(14, dpi);
        }
    } else if (paintState_.activeTool == PaintTool::Shape) {
        drawLabel(i18n::Tr(L"Фигура:", L"Shape:"));
        {
            int bw = DpiLayout::Scale(136, dpi);
            RECT rc{ x, ctrlY, x + bw, ctrlY + ctrlH };
            int idx = static_cast<int>(optCtrls_.size());
            bool hov = (hoveredOptIdx_ == idx);
            optCtrls_.push_back({ OptCtrlKind::Dropdown, OPT_SHAPE_KIND, rc, rc, false, 0, 0 });

            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(bw), static_cast<float>(ctrlH), rad,
                                    hov ? pal.hoverFill : pal.chipFill);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                      static_cast<float>(bw), static_cast<float>(ctrlH), rad, 1.0f,
                                      hov ? pal.accentTop : pal.chipBorder);

            // Live miniature SDF preview of the selected shape on the left side of the button
            PaintState mini{};
            mini.shapeKind = paintState_.shapeKind;
            mini.shapeStrokeWidth = (paintState_.shapeKind == ShapeKind::Arrow || paintState_.shapeKind == ShapeKind::DoubleArrow) ? 2 : 2;
            mini.shapeStroke = true;
            mini.shapeFill = false;
            mini.primaryColor = pal.accentText & 0x00FFFFFFu;
            mini.shapeOpacity = 100;
            mini.shapeShadow = false;
            float icx = static_cast<float>(rc.left + DpiLayout::Scale(15, dpi));
            float icy = (rc.top + rc.bottom) * 0.5f;
            float r = static_cast<float>(DpiLayout::Scale(6, dpi));
            float sx0 = icx - r, sy0 = icy - r, sx1 = icx + r, sy1 = icy + r;
            if (mini.shapeKind == ShapeKind::Arrow || mini.shapeKind == ShapeKind::DoubleArrow || mini.shapeKind == ShapeKind::Line) {
                sx0 = icx - r; sy0 = icy + r * 0.85f; sx1 = icx + r; sy1 = icy - r * 0.85f;
            }
            PaintEngine::RenderShapeOnDib(dib, w, h, stride, sx0, sy0, sx1, sy1, mini, 1.0f, &rc);

            SelectObject(mem, uiFontBold_);
            SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
            RECT tr{ rc.left + DpiLayout::Scale(28, dpi), rc.top, rc.right - DpiLayout::Scale(18, dpi), rc.bottom };
            DrawTextW(mem, PaintEngine::ShapeKindName(paintState_.shapeKind), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            ui26::DrawDropdownArrowAA(dib, w, h, stride,
                                      static_cast<float>(rc.right - DpiLayout::Scale(10, dpi)), icy,
                                      static_cast<float>(DpiLayout::Scale(3, dpi)) + 0.5f, pal.textSecondary);
            x += bw + DpiLayout::Scale(12, dpi);
        }

        drawLabel(i18n::Tr(L"Толщина:", L"Stroke:"));
        addNumBox(OPT_SHAPE_WIDTH, std::to_wstring(paintState_.shapeStrokeWidth), 1, 200, DpiLayout::Scale(56, dpi));

        auto addColorSwatch = [&](int id, uint32_t rgb, bool enabled) {
            int cw = DpiLayout::Scale(28, dpi);
            RECT rc{ x - DpiLayout::Scale(6, dpi), ctrlY, x - DpiLayout::Scale(6, dpi) + cw, ctrlY + ctrlH };
            int idx = static_cast<int>(optCtrls_.size());
            bool hov = (hoveredOptIdx_ == idx);
            optCtrls_.push_back({ OptCtrlKind::ColorBox, id, rc, {}, enabled, 0, 0 });
            uint32_t col = (enabled ? 0xFF000000u : 0x55000000u) | (rgb & 0x00FFFFFFu);
            ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                    static_cast<float>(cw), static_cast<float>(ctrlH), rad, col);
            ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(rc.left), static_cast<float>(rc.top),
                                      static_cast<float>(cw), static_cast<float>(ctrlH), rad, 1.2f,
                                      hov ? 0xFFFFFFFFu : (enabled ? pal.hoverBorder : pal.chipBorder));
            x = rc.right + DpiLayout::Scale(12, dpi);
        };

        addToggle(OPT_SHAPE_STROKE, i18n::Tr(L"Контур", L"Outline"), paintState_.shapeStroke);
        addColorSwatch(OPT_SHAPE_STROKE_COLOR, paintState_.primaryColor, paintState_.shapeStroke);

        addToggle(OPT_SHAPE_FILL, i18n::Tr(L"Заливка", L"Fill"), paintState_.shapeFill);
        addColorSwatch(OPT_SHAPE_FILL_COLOR, paintState_.shapeFillColor, paintState_.shapeFill);

        drawLabel(i18n::Tr(L"Прозр.:", L"Opacity:"));
        addNumBox(OPT_SHAPE_OPACITY, std::to_wstring(paintState_.shapeOpacity) + L"%", 1, 100, DpiLayout::Scale(62, dpi));

        addToggle(OPT_SHAPE_SHADOW, i18n::Tr(L"Тень", L"Shadow"), paintState_.shapeShadow);
    } else {
        const wchar_t* ptrLbl = i18n::Tr(L"Указатель", L"Pointer");
        SelectObject(mem, uiFontBold_);
        SIZE bsz = DpiLayout::MeasureText(mem, uiFontBold_, ptrLbl);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
        RECT brc{ x, 0, x + bsz.cx + 4, h };
        DrawTextW(mem, ptrLbl, -1, &brc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        x += bsz.cx + DpiLayout::Scale(12, dpi);

        SelectObject(mem, uiFontSmall_);
        SetTextColor(mem, ui26::ArgbToColorRef(pal.textMuted));
        int rightW = DpiLayout::Scale(120, dpi);
        RECT rrc{ std::max(x, w - rightW - DpiLayout::Scale(14, dpi)), 0, w - DpiLayout::Scale(14, dpi), h };
        DrawTextW(mem, i18n::Tr(L"F12 — скрыть", L"F12 — hide"), -1, &rrc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(mem, oldF);
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void ViewerWindow::ApplyThemeAndChrome() {
    if (!hwnd_) return;
    DpiLayout::SetImmersiveDarkMode(hwnd_, settings_.darkMode);

    // Refresh popup menu background brush for current dark/light theme
    auto pal = ui26::GetPalette(settings_.darkMode);
    if (menuBgBrush_) { DeleteObject(menuBgBrush_); menuBgBrush_ = nullptr; }
    if (optEditBgBrush_) { DeleteObject(optEditBgBrush_); optEditBgBrush_ = nullptr; }
    menuBgBrush_ = CreateSolidBrush(ui26::ArgbToColorRef(pal.menuPopupBg));
    if (menuBar_) {
        MENUINFO mi{};
        mi.cbSize = sizeof(mi);
        mi.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
        mi.hbrBack = menuBgBrush_;
        int cnt = GetMenuItemCount(menuBar_);
        for (int i = 0; i < cnt; ++i) {
            HMENU sub = GetSubMenu(menuBar_, i);
            if (sub) SetMenuInfo(sub, &mi);
        }
    }

    if (!isFullscreen_) {
        SetMenu(hwnd_, nullptr); // Always use our custom 2026 MenuStrip
        DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
        if (settings_.showCaption) style |= WS_CAPTION;
        else style &= ~WS_CAPTION;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, style);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    if (folderTree_.Hwnd()) {
        folderTree_.SetDarkMode(settings_.darkMode);
        folderTree_.SetFonts(uiFont_, uiFontBold_, uiFontSmall_);
        folderTree_.SetShowHidden(settings_.showHiddenFiles);
    }
    LayoutChildren();
    UpdateMenuChecks();
    canvas_.Invalidate();
}

void ViewerWindow::RebuildLocalizedUi() {
    if (!hwnd_) return;
    if (menuBar_) CreateMenus();
    RefreshMenuStripTitles();
    RefreshToolbarLabels();
    if (paintSidebarHwnd_) RefreshSidebarLabels();
    if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
    if (folderTree_.Hwnd()) {
        folderTree_.Refresh();
        UpdateFolderTreeStatus();
    }
    lastWindowTitle_.clear();
    UpdateTitleAndStatus();
    canvas_.Invalidate();
}

void ViewerWindow::UpdateMenuChecks() {
    if (!menuBar_) return;
    using namespace ui;
    auto chk = [&](UINT id, bool on) {
        CheckMenuItem(menuBar_, id, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
    };
    chk(ID_CMD_VIEW_STATUSBAR, settings_.showStatusBar);
    chk(ID_CMD_VIEW_TOOLBAR, settings_.showToolbar);
    chk(ID_CMD_EDIT_PAINT_PANEL, paintState_.panelOpen);
    chk(ID_CMD_VIEW_FOLDER_TREE, settings_.showFolderTree);
    chk(ID_CMD_VIEW_MENUBAR, settings_.showMenuBar);
    chk(ID_CMD_VIEW_CAPTION, settings_.showCaption);
    chk(ID_CMD_VIEW_DARK_MODE, settings_.darkMode);
    chk(ID_CMD_VIEW_RESAMPLE_FIT, settings_.useResampleFit);
    chk(ID_CMD_VIEW_CENTER, settings_.centerImage);
    chk(ID_CMD_VIEW_LOCK_ZOOM, canvas_.LockZoom());
    chk(ID_CMD_VIEW_LOCK_SCROLL, canvas_.LockScroll());
    chk(ID_CMD_OPT_ALWAYS_ON_TOP, alwaysOnTop_);
    chk(ID_CMD_OPT_SORT_DESC, settings_.sortDescending);

    UINT fitIds[12] = {
        ID_CMD_VIEW_FIT_WIN_1TO1, ID_CMD_VIEW_FIT_ALL_WIN, ID_CMD_VIEW_FIT_BIG_WIN,
        ID_CMD_VIEW_FIT_W_WIN, ID_CMD_VIEW_FIT_H_WIN, ID_CMD_VIEW_FIT_SMALL_WIN,
        ID_CMD_VIEW_FIT_ALL_DESK, ID_CMD_VIEW_FIT_BIG_DESK, ID_CMD_VIEW_FIT_W_DESK,
        ID_CMD_VIEW_FIT_H_DESK, ID_CMD_VIEW_FIT_SMALL_DESK, ID_CMD_VIEW_NO_FIT
    };
    for (int i = 0; i < 12; ++i) {
        chk(fitIds[i], static_cast<int>(settings_.fitMode) == i);
    }

    UINT sortIds[7] = {
        ID_CMD_OPT_SORT_NAME, ID_CMD_OPT_SORT_NATURAL, ID_CMD_OPT_SORT_DATE,
        ID_CMD_OPT_SORT_EXIF, ID_CMD_OPT_SORT_SIZE, ID_CMD_OPT_SORT_EXT, ID_CMD_OPT_SORT_NONE
    };
    for (int i = 0; i < 7; ++i) {
        chk(sortIds[i], settings_.sortOrder == i);
    }
}

void ViewerWindow::ScheduleStatusRefresh() {
    // Coalesce: WM_MOUSEMOVE can fire at 500-1000 Hz with gaming mice
    if (hoverStatusPending_ || !hwnd_) return;
    hoverStatusPending_ = true;
    SetTimer(hwnd_, kHoverStatusTimerId, 16, nullptr);
}

void ViewerWindow::UpdateTitleAndStatus() {
    if (!hwnd_) return;
    const ImageBuffer* img = CurrentFrame();

    std::wstring title;
    if (!currentPath_.empty()) {
        title = settings_.showFullPathInTitle ? currentPath_ : GetFileName(currentPath_);
        if (modified_) title += L" *";
        title += L" — PixPeek";
    } else if (img && img->IsValid()) {
        title = i18n::Tr(L"Буфер обмена — PixPeek", L"Clipboard — PixPeek");
    } else {
        title = ru::kAppTitle;
    }

    if (img && img->IsValid()) {
        title += std::wstring(i18n::Tr(L"  [Масштаб: ", L"  [Zoom: ")) + std::to_wstring(canvas_.ZoomPercent()) + L"%]";
        // Include paste coordinates in title when NOT actively dragging (zero DWM overhead while dragging!)
        if (overlay_.HasFloatingPaste() && !canvas_.IsDragging()) {
            const auto& fp = overlay_.FloatingPaste();
            title += std::wstring(i18n::Tr(L"  [Вставка: ", L"  [Paste: ")) + std::to_wstring(fp.imageX) + L", " + std::to_wstring(fp.imageY) +
                     L" (" + std::to_wstring(fp.commitW) + L"×" + std::to_wstring(fp.commitH) + L")]";
        }
    }
    if (title != lastWindowTitle_) {
        // SetWindowTextW forces a non-client/DWM caption update: only pay for it on real changes
        SetWindowTextW(hwnd_, title.c_str());
        lastWindowTitle_ = std::move(title);
        if (menuStripHwnd_ && !splashMode_) InvalidateRect(menuStripHwnd_, nullptr, FALSE);
    }

    // Fullscreen top-left green status overlay: "<full_path> [index/total]"
    {
        std::wstring fsText;
        if (!currentPath_.empty()) {
            fsText = currentPath_;
            if (fileList_.Count() > 0 && fileList_.CurrentIndex() >= 0) {
                fsText += L" [" + std::to_wstring(fileList_.CurrentIndex() + 1) +
                          L"/" + std::to_wstring(fileList_.Count()) + L"]";
            }
        } else if (img && img->IsValid()) {
            fsText = i18n::Tr(L"Буфер обмена", L"Clipboard");
        }
        canvas_.SetFullscreenOverlayText(fsText);
    }

    if (!statusHwnd_) return;
    stShowSwatch_ = false;
    stCenterAccent_ = false;
    if (!img || !img->IsValid()) {
        stFormat_.clear();
        stDims_.clear();
        stFileSize_.clear();
        stCenter_.clear();
        stIndex_.clear();
        stZoom_.clear();
        InvalidateRect(statusHwnd_, nullptr, FALSE);
        return;
    }

    stFormat_ = img->formatName.empty() ? L"IMG" : img->formatName;
    stDims_ = std::to_wstring(img->width) + L" × " + std::to_wstring(img->height) +
              i18n::Tr(L" · ", L" · ") + std::to_wstring(img->bpp) + i18n::Tr(L" бит", L" bpp");
    stFileSize_ = sequence_.metadata.fileSize > 0 ? FormatSizeRu(sequence_.metadata.fileSize) : L"";
    stIndex_ = (fileList_.Count() > 0 && fileList_.CurrentIndex() >= 0)
        ? (std::to_wstring(fileList_.CurrentIndex() + 1) + L" / " + std::to_wstring(fileList_.Count()))
        : L"1 / 1";
    stZoom_ = std::to_wstring(canvas_.ZoomPercent()) + L"%";

    if (overlay_.HasFloatingPaste()) {
        const auto& fp = overlay_.FloatingPaste();
        stCenterAccent_ = true;
        if (textFloatActive_) {
            stCenter_ = i18n::Tr(L"Текст · Enter: перенос · Ctrl+Enter: применить · Esc: отмена",
                                 L"Text · Enter: newline · Ctrl+Enter: apply · Esc: cancel");
        } else {
            stCenter_ = std::wstring(i18n::Tr(L"Вставка: ", L"Paste: ")) + std::to_wstring(fp.imageX) + L", " + std::to_wstring(fp.imageY) +
                        L" (" + std::to_wstring(fp.commitW) + L"×" + std::to_wstring(fp.commitH) +
                        i18n::Tr(L") · Стрелки: сдвиг · ЛКМ: применить · Esc: отмена",
                                 L") · Arrows: nudge · Click: apply · Esc: cancel");
        }
    } else if (overlay_.HasSelection()) {
        const auto& sr = overlay_.SelectionRect();
        stCenterAccent_ = true;
        stCenter_ = std::wstring(i18n::Tr(L"Выделение: ", L"Selection: ")) + std::to_wstring(sr.x) + L", " + std::to_wstring(sr.y) +
                    L" (" + std::to_wstring(sr.w) + L"×" + std::to_wstring(sr.h) +
                    i18n::Tr(L") · ЛКМ: зум · Стрелки: 1/10 px",
                             L") · Click: zoom · Arrows: 1/10 px");
    } else if (sequence_.isAnimated) {
        stCenterAccent_ = true;
        stCenter_ = std::wstring(i18n::Tr(L"Кадр ", L"Frame ")) + std::to_wstring(animFrameIdx_ + 1) + L" / " +
                    std::to_wstring(sequence_.frames.size()) + (animPaused_ ? i18n::Tr(L"  [Пауза]", L"  [Paused]") : L"");
    } else if (sequence_.isMultipage) {
        stCenterAccent_ = true;
        stCenter_ = std::wstring(i18n::Tr(L"Страница ", L"Page ")) + std::to_wstring(sequence_.activePage + 1) + L" / " +
                    std::to_wstring(sequence_.totalPages);
    } else if (hoverValid_) {
        wchar_t pxBuf[96];
        uint8_t b = hoverBgra_ & 0xFF;
        uint8_t g = (hoverBgra_ >> 8) & 0xFF;
        uint8_t r = (hoverBgra_ >> 16) & 0xFF;
        swprintf_s(pxBuf, L"(%d, %d)   RGB(%u, %u, %u)   #%02X%02X%02X",
                   hoverX_, hoverY_, r, g, b, r, g, b);
        stCenter_ = pxBuf;
        stShowSwatch_ = true;
        stSwatchBgra_ = hoverBgra_;
    } else {
        stCenter_.clear();
    }

    InvalidateRect(statusHwnd_, nullptr, FALSE);
}

ImageBuffer* ViewerWindow::CurrentFrame() noexcept {
    if (sequence_.frames.empty()) return nullptr;
    if (animFrameIdx_ >= sequence_.frames.size()) animFrameIdx_ = 0;
    return &sequence_.frames[animFrameIdx_];
}

const ImageBuffer* ViewerWindow::CurrentFrame() const noexcept {
    if (sequence_.frames.empty()) return nullptr;
    size_t idx = animFrameIdx_ < sequence_.frames.size() ? animFrameIdx_ : 0;
    return &sequence_.frames[idx];
}

void ViewerWindow::MarkModified() {
    modified_ = true;
    UpdateTitleAndStatus();
}

void ViewerWindow::AddToRecentFiles(const std::wstring& path) {
    if (path.empty()) return;
    auto it = std::remove_if(settings_.recentFiles.begin(), settings_.recentFiles.end(),
                             [&](const std::wstring& s) { return _wcsicmp(s.c_str(), path.c_str()) == 0; });
    settings_.recentFiles.erase(it, settings_.recentFiles.end());
    settings_.recentFiles.insert(settings_.recentFiles.begin(), path);
    if (settings_.recentFiles.size() > 15) settings_.recentFiles.resize(15);
    ScheduleJumpListSync();
}

void ViewerWindow::SaveSettings() {
    if (hwnd_ && !isFullscreen_ && !launchedWithDisplayGeom_) {
        WINDOWPLACEMENT wp{ sizeof(wp) };
        if (GetWindowPlacement(hwnd_, &wp)) {
            int nw = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
            int nh = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
            if (nw >= 640 && nh >= 440) {
                settings_.winMaximized = (wp.showCmd == SW_SHOWMAXIMIZED);
                settings_.winX = wp.rcNormalPosition.left;
                settings_.winY = wp.rcNormalPosition.top;
                settings_.winW = nw;
                settings_.winH = nh;
            }
        }
    }
    iniCfg_.Save(iniRes_.activePath, settings_);
}

bool ViewerWindow::LoadFile(const std::wstring& path, uint32_t pageIndex, bool scanDir, bool deferDirScan) {
    if (path.empty()) return false;
    // Unmodified page-0 image we are leaving can be kept warm for instant "back" navigation
    const bool canStashPrev = !modified_ && !currentPath_.empty() &&
                              _wcsicmp(currentPath_.c_str(), path.c_str()) != 0 &&
                              sequence_.IsValid() && sequence_.activePage == 0 && !sequence_.isMultipage;
    StopAnimationTimer();
    overlay_.ClearAll();
    ClearAllUndoAndPaintLayer();
    paintState_.hasCloneSource = false;
    paintState_.hasLastStrokePt = false;
    modified_ = false;

    const bool prevWasHalfRes = showingHalfRes_;
    showingHalfRes_ = false;

    AnimatedSequence seq;
    std::wstring err;
    bool loaded = false;
    bool loadedHalfRes = false;

    if (pageIndex == 0 && TryTakePreloaded(path, seq, loadedHalfRes)) {
        loaded = true;
    } else {
        loaded = CodecService::DecodeFile(path, pageIndex, 0, 0, seq, err);
    }

    if (!loaded || !seq.IsValid()) {
        if (!err.empty()) {
            MessageBoxW(hwnd_, (std::wstring(i18n::Tr(L"Не удалось открыть файл:\n", L"Failed to open file:\n")) + path + L"\n\n" + err).c_str(),
                        ru::kAppTitle, MB_OK | MB_ICONWARNING);
        }
        return false;
    }

    if (settings_.autoRotateExif && seq.metadata.orientation > 1 && !seq.isAnimated && !seq.orientationApplied) {
        CodecService::ApplyExifOrientation(seq.frames[0], seq.metadata.orientation);
        seq.orientationApplied = true;
    }

    if (canStashPrev && (sequence_.metadata.orientation <= 1 || sequence_.isAnimated ||
                         sequence_.orientationApplied == settings_.autoRotateExif)) {
        animFrameIdx_ = 0;
        StashToPreloadCache(currentPath_, std::move(sequence_), prevWasHalfRes);
    }
    currentPath_ = path;
    sequence_ = std::move(seq);
    showingHalfRes_ = loadedHalfRes;
    animFrameIdx_ = 0;
    animPaused_ = !settings_.playAnimation;
    animSpeedMult_ = 1.0;

    if (scanDir) {
        if (deferDirScan) {
            pendingDirScan_ = true;
            pendingDirScanPath_ = path;
        } else {
            pendingDirScan_ = false;
            pendingDirScanPath_.clear();
            fileList_.ScanDirectory(path, settings_.showHiddenFiles,
                                    static_cast<SortOrder>(settings_.sortOrder),
                                    settings_.sortDescending);
        }
    } else {
        int idx = fileList_.FindByPath(path);
        if (idx >= 0) fileList_.SetCurrentIndex(idx);
    }

    AddToRecentFiles(path);
    canvas_.SetImage(CurrentFrame(), true);
    UpdateTitleAndStatus();
    if (settings_.showFolderTree && folderTree_.Hwnd()) {
        folderTree_.SyncToPath(path);
        UpdateFolderTreeStatus();
    }

    if (sequence_.isAnimated && !animPaused_) {
        StartAnimationTimer();
    }
    if (!deferDirScan) {
        QueueNeighborsForPreload();
    }
    return true;
}

void ViewerWindow::StartAnimationTimer() {
    StopAnimationTimer();
    if (!sequence_.isAnimated || animPaused_ || sequence_.frames.size() <= 1) return;
    uint32_t delay = animFrameIdx_ < sequence_.delaysMs.size() ? sequence_.delaysMs[animFrameIdx_] : 100u;
    if (delay == 0) delay = 100u;
    UINT scaled = static_cast<UINT>(std::clamp(delay / animSpeedMult_, 10.0, 10000.0));
    SetTimer(hwnd_, kAnimTimerId, scaled, nullptr);
}

void ViewerWindow::StopAnimationTimer() {
    if (hwnd_) KillTimer(hwnd_, kAnimTimerId);
}

void ViewerWindow::StepAnimationFrame(int delta) {
    if (!sequence_.isAnimated || sequence_.frames.size() <= 1) return;
    int n = static_cast<int>(sequence_.frames.size());
    int next = (static_cast<int>(animFrameIdx_) + delta) % n;
    if (next < 0) next += n;
    animFrameIdx_ = static_cast<size_t>(next);
    canvas_.SetImage(CurrentFrame(), false);
    UpdateTitleAndStatus();
}

void ViewerWindow::SwitchPage(int targetPage) {
    if (currentPath_.empty() || sequence_.totalPages <= 1) return;
    int tp = std::clamp(targetPage, 0, static_cast<int>(sequence_.totalPages) - 1);
    if (tp == static_cast<int>(sequence_.activePage)) return;
    LoadFile(currentPath_, static_cast<uint32_t>(tp), false);
}

void ViewerWindow::ToggleFullscreen() {
    if (isFullscreen_) ExitFullscreen();
    else EnterFullscreen();
}

void ViewerWindow::EnterFullscreen() {
    if (isFullscreen_ || !hwnd_) return;
    isFullscreen_ = true;
    savedStyle_ = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
    savedExStyle_ = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_EXSTYLE));
    GetWindowRect(hwnd_, &savedWindowRect_);
    savedMenu_ = GetMenu(hwnd_);

    SetMenu(hwnd_, nullptr);
    SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN);
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, savedExStyle_ & ~WS_EX_WINDOWEDGE);

    HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    SetWindowPos(hwnd_, HWND_TOP,
                 mi.rcMonitor.left, mi.rcMonitor.top,
                 mi.rcMonitor.right - mi.rcMonitor.left,
                 mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW);

    canvas_.SetFullscreen(true);
    LayoutChildren();
    UpdateTitleAndStatus();

    if (settings_.fsHideCursor) {
        SetTimer(hwnd_, kFsCursorTimerId, 2000, nullptr);
    }
}

void ViewerWindow::ExitFullscreen() {
    if (!isFullscreen_ || !hwnd_) return;
    isFullscreen_ = false;
    KillTimer(hwnd_, kFsCursorTimerId);
    if (fsCursorHidden_) {
        ShowCursor(TRUE);
        fsCursorHidden_ = false;
    }

    SetWindowLongPtrW(hwnd_, GWL_STYLE, savedStyle_);
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, savedExStyle_);
    SetMenu(hwnd_, nullptr);
    SetWindowPos(hwnd_, alwaysOnTop_ ? HWND_TOPMOST : HWND_NOTOPMOST,
                 savedWindowRect_.left, savedWindowRect_.top,
                 savedWindowRect_.right - savedWindowRect_.left,
                 savedWindowRect_.bottom - savedWindowRect_.top,
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW);

    canvas_.SetFullscreen(false);
    LayoutChildren();
    UpdateTitleAndStatus();
}

namespace {
// Fast 2x2 box-filter 50% downsampler for +2 / -2 neighbor previews (uses 25% of full RAM)
void DownsampleHalfBox(ImageBuffer& img) {
    if (!img.IsValid() || img.width < 4 || img.height < 4) return;
    const uint32_t nw = img.width / 2;
    const uint32_t nh = img.height / 2;
    ImageBuffer half;
    if (!half.Allocate(nw, nh, img.bpp, img.hasAlpha, img.formatName)) return;
    for (uint32_t y = 0; y < nh; ++y) {
        const uint8_t* r0 = img.Row(y * 2);
        const uint8_t* r1 = img.Row(y * 2 + 1);
        uint8_t* dst = half.Row(y);
        for (uint32_t x = 0; x < nw; ++x) {
            const uint8_t* a = r0 + (x * 2) * 4;
            const uint8_t* b = a + 4;
            const uint8_t* c = r1 + (x * 2) * 4;
            const uint8_t* d = c + 4;
            uint8_t* o = dst + x * 4;
            o[0] = static_cast<uint8_t>((a[0] + b[0] + c[0] + d[0] + 2u) >> 2);
            o[1] = static_cast<uint8_t>((a[1] + b[1] + c[1] + d[1] + 2u) >> 2);
            o[2] = static_cast<uint8_t>((a[2] + b[2] + c[2] + d[2] + 2u) >> 2);
            o[3] = static_cast<uint8_t>((a[3] + b[3] + c[3] + d[3] + 2u) >> 2);
        }
    }
    img = std::move(half);
}
} // namespace

void ViewerWindow::StartPreloaderThread() {
    preloadStop_ = false;
    preloadThread_ = std::thread([this]() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        // Background decode must never steal time from painting / UI input
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        for (;;) {
            PreloadJob job;
            uint64_t gen = 0;
            bool autoRotate = true;
            {
                std::unique_lock<std::mutex> lk(preloadMutex_);
                preloadCv_.wait(lk, [&]() { return preloadStop_ || !preloadQueue_.empty(); });
                if (preloadStop_) break;
                job = std::move(preloadQueue_.front());
                preloadQueue_.erase(preloadQueue_.begin());
                gen = preloadGen_;
                autoRotate = preloadAutoRotate_;
                std::wstring key = ToLower(job.path);
                auto it = preloadCache_.find(key);
                if (it != preloadCache_.end() && (!it->second.halfRes || job.halfRes)) {
                    continue; // already cached at equal or higher quality
                }
            }

            AnimatedSequence seq;
            std::wstring err;
            if (CodecService::DecodeFile(job.path, 0, 0, 0, seq, err) && seq.IsValid()) {
                if (autoRotate && seq.metadata.orientation > 1 && !seq.isAnimated) {
                    CodecService::ApplyExifOrientation(seq.frames[0], seq.metadata.orientation);
                    seq.orientationApplied = true;
                }
                if (job.halfRes && !seq.isAnimated && !seq.frames.empty()) {
                    DownsampleHalfBox(seq.frames[0]);
                }
                bool notifyUpgrade = false;
                {
                    std::lock_guard<std::mutex> lk(preloadMutex_);
                    std::wstring key = ToLower(job.path);
                    const bool stillWanted = (gen == preloadGen_) || (preloadWantedKeys_.count(key) > 0);
                    if (!preloadStop_ && stillWanted) {
                        auto it = preloadCache_.find(key);
                        // Never overwrite a 100% entry with a 50% one
                        if (it == preloadCache_.end() || it->second.halfRes || !job.halfRes) {
                            preloadCache_[key] = { std::move(seq), job.halfRes };
                            notifyUpgrade = (job.isCurrentUpgrade || (!job.halfRes && key == preloadCurrentKey_));
                        }
                    }
                }
                if (notifyUpgrade && hwnd_) {
                    PostMessageW(hwnd_, WM_APP_FULLRES_READY, 0, 0);
                }
            }
        }
        CoUninitialize();
    });
}

void ViewerWindow::StopPreloaderThread() {
    {
        std::lock_guard<std::mutex> lk(preloadMutex_);
        preloadStop_ = true;
        preloadQueue_.clear();
    }
    preloadCv_.notify_all();
    if (preloadThread_.joinable()) preloadThread_.join();
}

void ViewerWindow::QueueNeighborsForPreload() {
    if (fileList_.Count() <= 1 || fileList_.CurrentIndex() < 0) {
        if (!showingHalfRes_) ClearPreloadCache();
        return;
    }
    if (!preloaderStarted_) {
        preloaderStarted_ = true;
        StartPreloaderThread();
    }
    const int cur = fileList_.CurrentIndex();
    const int n = static_cast<int>(fileList_.Count());

    // Direction of travel: going backwards -> prioritize previous files
    int dir = +1;
    if (lastPreloadIdx_ >= 0 && lastPreloadIdx_ != cur) {
        int fwd = (cur - lastPreloadIdx_ + n) % n;
        dir = (fwd <= n / 2) ? +1 : -1;
    }
    lastPreloadIdx_ = cur;

    auto pathAt = [&](int delta) -> std::wstring {
        if (n <= std::abs(delta)) return {};
        int idx = ((cur + delta) % n + n) % n;
        if (idx == cur) return {};
        const auto* e = fileList_.At(static_cast<size_t>(idx));
        return e ? e->fullPath : std::wstring{};
    };

    // +1 / -1 at 100% full resolution; +2 / -2 at 50% resolution (25% RAM); evict everything else immediately!
    std::vector<std::wstring> fullWanted;
    for (int d : { dir, -dir }) {
        std::wstring p = pathAt(d);
        if (!p.empty() && std::find(fullWanted.begin(), fullWanted.end(), p) == fullWanted.end()) {
            fullWanted.push_back(std::move(p));
        }
    }
    std::vector<std::wstring> halfWanted;
    for (int d : { 2 * dir, -2 * dir }) {
        std::wstring p = pathAt(d);
        if (!p.empty() &&
            std::find(fullWanted.begin(), fullWanted.end(), p) == fullWanted.end() &&
            std::find(halfWanted.begin(), halfWanted.end(), p) == halfWanted.end()) {
            halfWanted.push_back(std::move(p));
        }
    }

    std::unordered_set<std::wstring> wantedKeys;
    if (showingHalfRes_ && !currentPath_.empty()) wantedKeys.insert(ToLower(currentPath_));
    for (const auto& p : fullWanted) wantedKeys.insert(ToLower(p));
    for (const auto& p : halfWanted) wantedKeys.insert(ToLower(p));

    std::lock_guard<std::mutex> lk(preloadMutex_);
    ++preloadGen_;
    preloadAutoRotate_ = settings_.autoRotateExif;
    preloadWantedKeys_ = std::move(wantedKeys);
    preloadCurrentKey_ = currentPath_.empty() ? std::wstring{} : ToLower(currentPath_);

    // Evict anything outside [-2, -1, +1, +2] immediately — NEVER run synchronous DownsampleHalfBox on UI thread!
    for (auto it = preloadCache_.begin(); it != preloadCache_.end();) {
        if (preloadWantedKeys_.count(it->first) == 0) {
            it = preloadCache_.erase(it);
        } else {
            ++it;
        }
    }

    preloadQueue_.clear();
    // Priority 0: if currently displaying a 50% preview (rapid arrow mash), upgrade it to 100% first!
    if (showingHalfRes_ && !currentPath_.empty()) {
        preloadQueue_.push_back({ currentPath_, false, true });
    }
    // Priority 1: +1 and -1 at 100% (upgrade any cached 50% entry seamlessly)
    for (const auto& p : fullWanted) {
        auto it = preloadCache_.find(ToLower(p));
        if (it == preloadCache_.end() || it->second.halfRes) {
            preloadQueue_.push_back({ p, false, false });
        }
    }
    // Priority 2: +2 and -2 at 50%
    for (const auto& p : halfWanted) {
        if (preloadCache_.count(ToLower(p)) == 0) {
            preloadQueue_.push_back({ p, true, false });
        }
    }
    preloadCv_.notify_one();
}

void ViewerWindow::StashToPreloadCache(const std::wstring& path, AnimatedSequence&& seq, bool halfRes) {
    std::lock_guard<std::mutex> lk(preloadMutex_);
    if (preloadStop_) return;
    preloadCache_[ToLower(path)] = { std::move(seq), halfRes };
}

bool ViewerWindow::TryTakePreloaded(const std::wstring& path, AnimatedSequence& outSeq, bool& outHalfRes) {
    std::lock_guard<std::mutex> lk(preloadMutex_);
    auto it = preloadCache_.find(ToLower(path));
    if (it == preloadCache_.end()) return false;
    outSeq = std::move(it->second.seq);
    outHalfRes = it->second.halfRes;
    preloadCache_.erase(it);
    return outSeq.IsValid();
}

void ViewerWindow::ApplyFullResUpgradeIfReady() {
    if (!showingHalfRes_ || modified_ || currentPath_.empty()) return;
    AnimatedSequence fullSeq;
    bool halfFlag = true;
    if (!TryTakePreloaded(currentPath_, fullSeq, halfFlag) || halfFlag || !fullSeq.IsValid()) return;
    sequence_ = std::move(fullSeq);
    showingHalfRes_ = false;
    animFrameIdx_ = 0;
    canvas_.SetImage(CurrentFrame(), true);
    UpdateTitleAndStatus();
}

void ViewerWindow::EnsureFullResLoaded() {
    if (!showingHalfRes_ || currentPath_.empty()) return;
    ApplyFullResUpgradeIfReady();
    if (!showingHalfRes_) return;
    AnimatedSequence fullSeq;
    std::wstring err;
    if (CodecService::DecodeFile(currentPath_, 0, 0, 0, fullSeq, err) && fullSeq.IsValid()) {
        if (settings_.autoRotateExif && fullSeq.metadata.orientation > 1 && !fullSeq.isAnimated && !fullSeq.orientationApplied) {
            CodecService::ApplyExifOrientation(fullSeq.frames[0], fullSeq.metadata.orientation);
            fullSeq.orientationApplied = true;
        }
        sequence_ = std::move(fullSeq);
        showingHalfRes_ = false;
        animFrameIdx_ = 0;
        canvas_.SetImage(CurrentFrame(), true);
        UpdateTitleAndStatus();
    }
}

void ViewerWindow::ClearPreloadCache() {
    std::lock_guard<std::mutex> lk(preloadMutex_);
    ++preloadGen_; // in-flight decode results are discarded
    preloadQueue_.clear();
    preloadCache_.clear();
    preloadWantedKeys_.clear();
    preloadCurrentKey_.clear();
    lastPreloadIdx_ = -1;
}

void ViewerWindow::CmdOpenFile() {
    wchar_t fileBuf[MAX_PATH * 4]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = GetOpenFilter();
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
    ofn.lpstrTitle = i18n::Tr(L"Открыть изображение — PixPeek", L"Open Image — PixPeek");
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (GetOpenFileNameW(&ofn)) {
        LoadFile(fileBuf, 0, true);
    }
}

void ViewerWindow::CmdSaveFile(bool saveAs, bool selectionOnly) {
    const ImageBuffer* cur = CurrentFrame();
    if (!cur || !cur->IsValid()) return;

    ImageBuffer composed;
    const ImageBuffer* srcImg = cur;
    if (paintLayer_.IsValid() && paintLayer_.width == cur->width && paintLayer_.height == cur->height) {
        composed = cur->Clone();
        PaintEngine::FlattenPaintLayer(composed, paintLayer_);
        srcImg = &composed;
    }

    ImageBuffer cropped;
    const ImageBuffer* toSave = srcImg;
    if (selectionOnly) {
        if (!overlay_.HasSelection()) return;
        if (!ImageOps::Crop(*srcImg, overlay_.SelectionRect(), cropped)) return;
        toSave = &cropped;
        saveAs = true;
    }

    std::wstring dstPath = currentPath_;
    DWORD chosenFilterIdx = 1;
    if (saveAs || dstPath.empty()) {
        wchar_t fileBuf[MAX_PATH * 4]{};
        if (!dstPath.empty()) {
            wcscpy_s(fileBuf, dstPath.c_str());
            ImageFormat curFmt = CodecService::FormatFromExtension(GetExtensionLower(dstPath));
            for (size_t i = 0; i < std::size(kSaveFilterEntries); ++i) {
                if (kSaveFilterEntries[i].fmt == curFmt) {
                    chosenFilterIdx = static_cast<DWORD>(i + 1);
                    break;
                }
            }
        }
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd_;
        ofn.lpstrFilter = kSaveFilter;
        ofn.nFilterIndex = chosenFilterIdx;
        ofn.lpstrFile = fileBuf;
        ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
        ofn.lpstrTitle = selectionOnly
            ? i18n::Tr(L"Сохранить выделение как...", L"Save Selection As...")
            : i18n::Tr(L"Сохранить изображение как...", L"Save Image As...");
        ofn.lpstrDefExt = L"";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
        if (!GetSaveFileNameW(&ofn)) return;
        dstPath = fileBuf;
        chosenFilterIdx = ofn.nFilterIndex;
    }

    EncodeOptions opts;
    opts.jpegQuality = settings_.jpegQuality;
    opts.pngCompression = settings_.pngCompression;
    opts.webpQuality = settings_.webpQuality;

    ImageFormat fmt = CodecService::FormatFromExtension(GetExtensionLower(dstPath));
    if (fmt == ImageFormat::Unknown) {
        size_t idx = (chosenFilterIdx >= 1 && chosenFilterIdx <= std::size(kSaveFilterEntries))
            ? static_cast<size_t>(chosenFilterIdx - 1) : 0u;
        fmt = kSaveFilterEntries[idx].fmt;
        dstPath += L".";
        dstPath += kSaveFilterEntries[idx].ext;
    }

    std::wstring err;
    if (!CodecService::EncodeFile(dstPath, fmt, *toSave, opts, err)) {
        MessageBoxW(hwnd_, (std::wstring(i18n::Tr(L"Ошибка сохранения файла:\n", L"Failed to save file:\n")) + err).c_str(), ru::kAppTitle, MB_OK | MB_ICONERROR);
        return;
    }
    if (!selectionOnly) {
        currentPath_ = dstPath;
        modified_ = false;
        UpdateTitleAndStatus();
    }
}

bool ViewerWindow::ConfirmDiscardModifiedBeforeNav() {
    if (!modified_) return true;
    int res = MessageBoxW(
        hwnd_,
        i18n::Tr(L"Изображение изменено.\nПерейти к другому файлу без сохранения?",
                 L"Image has been modified.\nSwitch to another file without saving?"),
        ru::kAppTitle,
        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    return res == IDYES;
}

void ViewerWindow::CmdNavigateDelta(int delta) {
    if (fileList_.Count() <= 1) return;
    int cur = fileList_.CurrentIndex();
    int n = static_cast<int>(fileList_.Count());
    int next = (cur < 0 ? 0 : cur) + delta;
    bool loop = (settings_.endFolderAction == 1);
    if (loop) {
        next = ((next % n) + n) % n;
    } else {
        next = std::clamp(next, 0, n - 1);
    }
    if (next == cur) return;
    CmdNavigateIndex(next);
}

void ViewerWindow::CmdNavigateIndex(int idx) {
    if (idx == fileList_.CurrentIndex()) return;
    if (!ConfirmDiscardModifiedBeforeNav()) return;
    if (const auto* entry = fileList_.At(static_cast<size_t>(idx))) {
        fileList_.SetCurrentIndex(idx);
        LoadFile(entry->fullPath, 0, false);
    }
}

void ViewerWindow::CmdRenameCurrent() {
    if (currentPath_.empty()) return;
    std::wstring newName = GetFileName(currentPath_);
    if (!ui::ShowTextInputDialog(hwnd_, i18n::Tr(L"Переименовать", L"Rename"),
                                 i18n::Tr(L"Новое имя файла:", L"New file name:"), newName, settings_.darkMode) || newName.empty()) {
        return;
    }
    std::wstring newPath = JoinPath(GetDirectoryName(currentPath_), newName);
    if (MoveFileW(currentPath_.c_str(), newPath.c_str())) {
        currentPath_ = newPath;
        fileList_.UpdateCurrentPath(newPath);
        UpdateTitleAndStatus();
    } else {
        MessageBoxW(hwnd_, i18n::Tr(L"Не удалось переименовать файл.", L"Failed to rename file."), ru::kAppTitle, MB_OK | MB_ICONERROR);
    }
}

void ViewerWindow::CmdMoveOrCopyCurrent(bool move) {
    if (currentPath_.empty()) return;
    std::wstring targetDir;
    if (!ChooseFolderDialog(hwnd_, move ? i18n::Tr(L"Переместить в папку", L"Move to Folder")
                                        : i18n::Tr(L"Копировать в папку", L"Copy to Folder"), targetDir)) {
        return;
    }
    std::wstring dst = JoinPath(targetDir, GetFileName(currentPath_));
    BOOL ok = move ? MoveFileExW(currentPath_.c_str(), dst.c_str(), MOVEFILE_COPY_ALLOWED)
                   : CopyFileW(currentPath_.c_str(), dst.c_str(), FALSE);
    if (!ok) {
        MessageBoxW(hwnd_, move ? i18n::Tr(L"Ошибка перемещения файла.", L"Failed to move file.")
                                : i18n::Tr(L"Ошибка копирования файла.", L"Failed to copy file."),
                    ru::kAppTitle, MB_OK | MB_ICONERROR);
        return;
    }
    if (move && settings_.jumpNextAfterDelMove) {
        if (fileList_.RemoveCurrentAndAdvance(settings_.endFolderAction == 1)) {
            if (const auto* cur = fileList_.Current()) LoadFile(cur->fullPath, 0, false);
        } else {
            sequence_.Clear();
            currentPath_.clear();
            canvas_.SetImage(nullptr);
            UpdateTitleAndStatus();
        }
    }
}

void ViewerWindow::CmdDeleteCurrent(bool permanent) {
    if (currentPath_.empty()) return;
    if (settings_.askDelete) {
        const wchar_t* msg = permanent ? ru::kConfirmPermDel : ru::kConfirmDelete;
        if (MessageBoxW(hwnd_, (std::wstring(msg) + L"\n\n" + currentPath_).c_str(),
                        ru::kAppTitle, MB_YESNO | MB_ICONQUESTION) != IDYES) {
            return;
        }
    }

    bool ok = false;
    if (permanent || !settings_.delToRecycle) {
        ok = DeleteFileW(currentPath_.c_str()) != FALSE;
    } else {
        std::wstring dblNull = currentPath_ + L'\0';
        SHFILEOPSTRUCTW op{};
        op.hwnd = hwnd_;
        op.wFunc = FO_DELETE;
        op.pFrom = dblNull.c_str();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
        ok = (SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted);
    }

    if (ok) {
        if (fileList_.RemoveCurrentAndAdvance(settings_.endFolderAction == 1)) {
            if (const auto* cur = fileList_.Current()) LoadFile(cur->fullPath, 0, false);
        } else {
            sequence_.Clear();
            currentPath_.clear();
            canvas_.SetImage(nullptr);
            UpdateTitleAndStatus();
        }
    }
}

void ViewerWindow::CmdPrintCurrent() {
    const ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid()) return;
    PRINTDLGW pd{};
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = hwnd_;
    pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION;
    if (!PrintDlgW(&pd) || !pd.hDC) return;

    DOCINFOW di{ sizeof(di), L"PixPeek" };
    if (StartDocW(pd.hDC, &di) > 0) {
        if (StartPage(pd.hDC) > 0) {
            int pageW = GetDeviceCaps(pd.hDC, HORZRES);
            int pageH = GetDeviceCaps(pd.hDC, VERTRES);
            double scale = std::min(static_cast<double>(pageW) / img->width,
                                    static_cast<double>(pageH) / img->height);
            int dw = static_cast<int>(img->width * scale);
            int dh = static_cast<int>(img->height * scale);
            int ox = (pageW - dw) / 2;
            int oy = (pageH - dh) / 2;

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = static_cast<LONG>(img->width);
            bmi.bmiHeader.biHeight = -static_cast<LONG>(img->height);
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            SetStretchBltMode(pd.hDC, HALFTONE);
            StretchDIBits(pd.hDC, ox, oy, dw, dh, 0, 0, img->width, img->height,
                          img->Pixels(), &bmi, DIB_RGB_COLORS, SRCCOPY);
            EndPage(pd.hDC);
        }
        EndDoc(pd.hDC);
    }
    DeleteDC(pd.hDC);
}

void ViewerWindow::CmdSetWallpaper(int style) {
    const ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid()) return;
    std::wstring wallPath = JoinPath(GetAppDataDirectory(), L"PixPeek_Wallpaper.bmp");
    EnsureDirectoryExists(GetDirectoryName(wallPath));
    EncodeOptions opts;
    std::wstring err;
    if (!CodecService::EncodeFile(wallPath, ImageFormat::Bmp, *img, opts, err)) return;

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        const wchar_t* ws = (style == 0) ? L"0" : (style == 1 ? L"10" : L"6");
        RegSetValueExW(hKey, L"WallpaperStyle", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(ws), static_cast<DWORD>((std::wcslen(ws) + 1) * 2));
        const wchar_t* tile = L"0";
        RegSetValueExW(hKey, L"TileWallpaper", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(tile), 4);
        RegCloseKey(hKey);
    }
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, const_cast<LPWSTR>(wallPath.c_str()),
                          SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

void ViewerWindow::CmdCopy() {
    const ImageBuffer* cur = CurrentFrame();
    if (!cur || !cur->IsValid()) return;
    ImageBuffer composed;
    const ImageBuffer* img = cur;
    if (paintLayer_.IsValid() && paintLayer_.width == cur->width && paintLayer_.height == cur->height) {
        composed = cur->Clone();
        PaintEngine::FlattenPaintLayer(composed, paintLayer_);
        img = &composed;
    }
    if (overlay_.HasSelection()) {
        ImageBuffer sub;
        if (ImageOps::Crop(*img, overlay_.SelectionRect(), sub)) {
            SelectionPasteController::WriteClipboardImage(hwnd_, sub);
        }
    } else {
        SelectionPasteController::WriteClipboardImage(hwnd_, *img);
    }
}

void ViewerWindow::CmdCut(bool outside) {
    ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid() || !overlay_.HasSelection()) return;
    CommitPaintLayerIfPresent();
    PixelRect sel = overlay_.SelectionRect();
    if (!outside) {
        ImageBuffer sub;
        if (ImageOps::Crop(*img, sel, sub)) {
            SelectionPasteController::WriteClipboardImage(hwnd_, sub);
        }
        undoStack_.PushRegion(*img, sel);
        RecordBaseUndo();
        uint8_t b = static_cast<uint8_t>(settings_.cutColor & 0xFF);
        uint8_t g = static_cast<uint8_t>((settings_.cutColor >> 8) & 0xFF);
        uint8_t r = static_cast<uint8_t>((settings_.cutColor >> 16) & 0xFF);
        for (int32_t y = sel.y; y < sel.y + sel.h; ++y) {
            uint8_t* row = img->Row(static_cast<uint32_t>(y));
            for (int32_t x = sel.x; x < sel.x + sel.w; ++x) {
                row[x * 4 + 0] = b; row[x * 4 + 1] = g; row[x * 4 + 2] = r; row[x * 4 + 3] = 255;
            }
        }
    } else {
        undoStack_.PushFull(*img);
        RecordBaseUndo();
        uint8_t b = static_cast<uint8_t>(settings_.cutColor & 0xFF);
        uint8_t g = static_cast<uint8_t>((settings_.cutColor >> 8) & 0xFF);
        uint8_t r = static_cast<uint8_t>((settings_.cutColor >> 16) & 0xFF);
        for (uint32_t y = 0; y < img->height; ++y) {
            uint8_t* row = img->Row(y);
            for (uint32_t x = 0; x < img->width; ++x) {
                bool inside = (static_cast<int32_t>(x) >= sel.x && static_cast<int32_t>(x) < sel.x + sel.w &&
                               static_cast<int32_t>(y) >= sel.y && static_cast<int32_t>(y) < sel.y + sel.h);
                if (!inside) {
                    row[x * 4 + 0] = b; row[x * 4 + 1] = g; row[x * 4 + 2] = r; row[x * 4 + 3] = 255;
                }
            }
        }
    }
    MarkModified();
    canvas_.Invalidate();
}

void ViewerWindow::CmdPaste(bool forceNative1to1) {
    ImageBuffer* img = CurrentFrame();

    // Second Ctrl+V commits an active FloatingPaste preview (unless user clicked Native 1:1 button)
    if (!forceNative1to1 && overlay_.HasFloatingPaste()) {
        CmdCommitFloatingPaste();
        return;
    }

    ImageBuffer clip;
    if (!SelectionPasteController::ReadClipboardImage(hwnd_, clip)) return;
    if (textFloatActive_ && overlay_.HasFloatingPaste()) CmdCommitFloatingPaste(); // finish live text first
    textFloatActive_ = false;

    // Case 1: Empty canvas -> paste clipboard as new displayed image
    if (!img || !img->IsValid()) {
        sequence_.Clear();
        ClearAllUndoAndPaintLayer();
        sequence_.frames.push_back(std::move(clip));
        sequence_.delaysMs.push_back(0);
        sequence_.metadata.width = sequence_.frames[0].width;
        sequence_.metadata.height = sequence_.frames[0].height;
        sequence_.metadata.bpp = sequence_.frames[0].bpp;
        sequence_.metadata.formatDesc = i18n::Tr(L"Буфер обмена", L"Clipboard");
        currentPath_.clear();
        animFrameIdx_ = 0;
        canvas_.SetImage(CurrentFrame(), false);
        canvas_.ApplyFitMode(FitMode::FitBigToWindow, false);
        MarkModified();
        return;
    }

    // Case 2: Normal Ctrl+V with NO active selection -> replaces displayed image (with full Undo; NEVER modifies file on disk!)
    // Always fit safely to the new image dimensions (shrink if larger than viewport, 100% if smaller — never carry over old zoom or upscale to 580%!)
    if (!forceNative1to1 && !overlay_.HasSelection()) {
        CommitPaintLayerIfPresent();
        undoStack_.PushFull(*img);
        RecordBaseUndo();
        *img = std::move(clip);
        sequence_.metadata.width = img->width;
        sequence_.metadata.height = img->height;
        sequence_.metadata.bpp = img->bpp;
        overlay_.ClearAll();
        canvas_.SetImage(img, false);
        canvas_.ApplyFitMode(FitMode::FitBigToWindow, false);
        MarkModified();
        return;
    }

    // Case 3: Selection active + Ctrl+V -> movable/resizable floating piece in selection;
    // Case 4: Dedicated "Вставить 1:1" button (or Ctrl+Shift+V) -> exact 1:1 native pixel floating piece!
    int32_t cx = 0, cy = 0;
    canvas_.GetViewportCenterImageCoord(cx, cy);
    if (overlay_.BeginPasteFromBuffer(std::move(clip), forceNative1to1,
                                      img->width, img->height, cx, cy)) {
        canvas_.Invalidate();
        UpdateTitleAndStatus();
    }
}

void ViewerWindow::CmdCommitFloatingPaste() {
    ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid() || !overlay_.HasFloatingPaste()) {
        if (hwnd_) KillTimer(hwnd_, kTextCaretTimerId);
        textFloatActive_ = false;
        textEditing_ = false;
        return;
    }
    if (textFloatActive_) {
        if (hwnd_) KillTimer(hwnd_, kTextCaretTimerId);
        textEditing_ = false;
        textSelectAll_ = false;
        if (!textFloatText_.empty()) {
            // Live text lands cleanly on the non-destructive paint layer (Eraser can erase it!)
            const auto& fp = overlay_.FloatingPaste();
            PaintLayerSnapshot snap;
            if (PaintEngine::StampImageToLayer(*img, paintLayer_, fp.clipNative, fp.imageX, fp.imageY,
                                               fp.commitW, fp.commitH, snap)) {
                paintState_.CommitLastUsedText();
                RecordPaintLayerUndo(std::move(snap));
                MarkModified();
            }
        }
        overlay_.ClearAll();
        textFloatActive_ = false;
        textFloatText_.clear();
        textCaret_ = 0;
        canvas_.Invalidate();
        ScheduleStatusRefresh();
        return;
    }
    // Pasted floating patches also land on the unified non-destructive paintLayer_ so Eraser
    // can erase them back to the base photo even if Ctrl+Z history has already run out!
    const auto& fp = overlay_.FloatingPaste();
    PaintLayerSnapshot snap;
    if (PaintEngine::StampImageToLayer(*img, paintLayer_, fp.clipNative, fp.imageX, fp.imageY,
                                       fp.commitW, fp.commitH, snap)) {
        overlay_.ClearAll();
        RecordPaintLayerUndo(std::move(snap));
        MarkModified();
        canvas_.Invalidate();
        UpdateTitleAndStatus();
    }
}

void ViewerWindow::CmdPasteSpecialSide(int side) {
    ImageBuffer* img = CurrentFrame();
    if (!img || !img->IsValid()) return;
    ImageBuffer clip;
    if (!SelectionPasteController::ReadClipboardImage(hwnd_, clip)) return;

    CommitPaintLayerIfPresent();
    undoStack_.PushFull(*img);
    RecordBaseUndo();
    uint32_t nw = img->width, nh = img->height;
    int32_t ix = 0, iy = 0, cx = 0, cy = 0;
    if (side == 0) { // Right
        nw = img->width + clip.width;
        nh = std::max(img->height, clip.height);
        cx = static_cast<int32_t>(img->width);
    } else if (side == 1) { // Left
        nw = img->width + clip.width;
        nh = std::max(img->height, clip.height);
        ix = static_cast<int32_t>(clip.width);
    } else if (side == 2) { // Bottom
        nw = std::max(img->width, clip.width);
        nh = img->height + clip.height;
        cy = static_cast<int32_t>(img->height);
    } else { // Top
        nw = std::max(img->width, clip.width);
        nh = img->height + clip.height;
        iy = static_cast<int32_t>(clip.height);
    }

    ImageBuffer merged;
    if (ImageOps::CreateNew(nw, nh, settings_.mainBgColor, img->hasAlpha || clip.hasAlpha, merged)) {
        ImageOps::CompositeBgra(merged, *img, ix, iy, img->width, img->height, false);
        ImageOps::CompositeBgra(merged, clip, cx, cy, clip.width, clip.height, clip.hasAlpha);
        *img = std::move(merged);
        canvas_.SetImage(img, false);
        MarkModified();
    }
}

namespace {
void ApplyPaintLayerUndo(ImageBuffer& paintLayer, const ImageBuffer& baseImg,
                         const PaintLayerSnapshot& snap) {
    if (snap.tiles.empty()) return;
    if (!paintLayer.IsValid() || paintLayer.width != baseImg.width || paintLayer.height != baseImg.height) {
        paintLayer.Allocate(baseImg.width, baseImg.height, 32, true, L"PAINT");
        if (paintLayer.Pixels()) std::memset(paintLayer.Pixels(), 0, paintLayer.buffer.Size());
    }
    for (const auto& t : snap.tiles) {
        if (t.w <= 0 || t.h <= 0) continue;
        if (t.allZero) {
            for (int32_t row = 0; row < t.h; ++row) {
                int32_t py = t.y + row;
                if (py < 0 || py >= static_cast<int32_t>(paintLayer.height)) continue;
                std::memset(paintLayer.Row(static_cast<uint32_t>(py)) + static_cast<size_t>(t.x) * 4,
                            0, static_cast<size_t>(t.w) * 4);
            }
            continue;
        }
        if (t.beforePixels.size() < static_cast<size_t>(t.w) * t.h * 4) continue;
        for (int32_t row = 0; row < t.h; ++row) {
            int32_t py = t.y + row;
            if (py < 0 || py >= static_cast<int32_t>(paintLayer.height)) continue;
            std::memcpy(paintLayer.Row(static_cast<uint32_t>(py)) + static_cast<size_t>(t.x) * 4,
                        t.beforePixels.data() + static_cast<size_t>(row) * t.w * 4,
                        static_cast<size_t>(t.w) * 4);
        }
    }
}
} // namespace

void ViewerWindow::CmdUndo() {
    if (overlay_.HasFloatingPaste()) {
        overlay_.HandleEscape();
        canvas_.Invalidate();
        UpdateTitleAndStatus();
        return;
    }
    ImageBuffer* img = CurrentFrame();
    if (!img) return;
    if (!undoIsLayer_.empty() && undoIsLayer_.back() && !layerUndo_.empty()) {
        PaintLayerSnapshot snap = std::move(layerUndo_.back());
        layerUndo_.pop_back();
        undoIsLayer_.pop_back();
        ApplyPaintLayerUndo(paintLayer_, *img, snap);
        canvas_.Invalidate();
        UpdateTitleAndStatus();
        return;
    }
    if (!undoStack_.CanUndo()) return;
    if (undoStack_.Undo(*img)) {
        if (!undoIsLayer_.empty() && !undoIsLayer_.back()) undoIsLayer_.pop_back();
        canvas_.SetImage(img, false);
        UpdateTitleAndStatus();
    }
}

void ViewerWindow::RefreshSvgIfZoomed() {
    if (currentPath_.empty()) return;
    ImageFormat fmt = CodecService::DetectFormat(currentPath_);
    if (fmt != ImageFormat::Svg && fmt != ImageFormat::Svgz) return;
    const ImageBuffer* cur = CurrentFrame();
    if (!cur || !cur->IsValid()) return;
    // Re-rasterize only when zoomed notably above 150% for sharp vector edges
    if (canvas_.Zoom() >= 1.5 && sequence_.metadata.width > 0) {
        uint32_t tw = std::clamp<uint32_t>(static_cast<uint32_t>(sequence_.metadata.width * canvas_.Zoom()), 1, 4096);
        uint32_t th = std::clamp<uint32_t>(static_cast<uint32_t>(sequence_.metadata.height * canvas_.Zoom()), 1, 4096);
        AnimatedSequence rerast;
        std::wstring err;
        if (CodecService::DecodeFile(currentPath_, 0, tw, th, rerast, err) && rerast.IsValid()) {
            sequence_.frames[0] = std::move(rerast.frames[0]);
            canvas_.SetImage(CurrentFrame(), false);
        }
    }
}

bool ViewerWindow::HandleKeyDown(UINT vk, LPARAM /*lParam*/) {
    using namespace ui;
    bool ctrl = ((GetKeyState(VK_CONTROL) | GetAsyncKeyState(VK_CONTROL)) & 0x8000) != 0;
    bool shift = ((GetKeyState(VK_SHIFT) | GetAsyncKeyState(VK_SHIFT)) & 0x8000) != 0;
    bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

    const ImageBuffer* curImg = CurrentFrame();

    // 1. CRITICAL R2.1 & R2.2 PRECEDENCE:
    // Arrow keys MUST move active Selection or FloatingPaste by 1 px (Shift+Arrow 10 px)
    // BEFORE viewport scrolling or file navigation — even when zoomed larger than window!
    if ((vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) &&
        curImg && curImg->IsValid() && overlay_.HasActiveOverlay()) {
        if (overlay_.HandleNavigationKey(vk, shift, ctrl, alt, curImg->width, curImg->height)) {
            canvas_.Invalidate();
            UpdateTitleAndStatus();
            return true;
        }
    }

    // 1b. Fullscreen: Left/Right arrows flip photos; keep Space/Back/Home/End/PgUp/PgDn view-only
    if (isFullscreen_ && !(sequence_.isAnimated && animPaused_ && (vk == VK_NEXT || vk == VK_PRIOR))) {
        if (vk == VK_SPACE || vk == VK_BACK ||
            vk == VK_HOME || vk == VK_END || vk == VK_NEXT || vk == VK_PRIOR) {
            return true;
        }
    }

    // 1c. Enter applies a floating paste / live text (instead of toggling fullscreen)
    if (vk == VK_RETURN && !ctrl && !alt && overlay_.HasFloatingPaste()) {
        CmdCommitFloatingPaste();
        return true;
    }

    // 2. ESC precedence: cancel FloatingPaste / Selection -> reset active Paint tool -> exit Fullscreen -> close viewer
    if (vk == VK_ESCAPE) {
        if (overlay_.HandleEscape()) {
            canvas_.Invalidate();
            UpdateTitleAndStatus();
            return true;
        }
        if (paintState_.panelOpen && paintState_.activeTool != PaintTool::Pointer) {
            SelectPaintTool(PaintTool::Pointer);
            return true;
        }
        if (isFullscreen_) {
            if (exitAppOnFsEscape_) {
                ExitFullscreen();
                PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            } else {
                ExitFullscreen();
            }
            return true;
        }
        if (!settings_.warnEscExit ||
            MessageBoxW(hwnd_, i18n::Tr(L"Закрыть PixPeek?", L"Close PixPeek?"), ru::kAppTitle, MB_YESNO | MB_ICONQUESTION) == IDYES) {
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        }
        return true;
    }

    // 3. Alt+Shift chrome toggles
    if (alt && shift && !ctrl) {
        if (vk == 'S') { HandleCommand(ID_CMD_VIEW_STATUSBAR); return true; }
        if (vk == 'T') { HandleCommand(ID_CMD_VIEW_TOOLBAR); return true; }
        if (vk == 'M') { HandleCommand(ID_CMD_VIEW_MENUBAR); return true; }
        if (vk == 'C') { HandleCommand(ID_CMD_VIEW_CAPTION); return true; }
    }

    // 4. Ctrl+Shift combinations (Ctrl+Shift+Z / Redo intentionally removed!)
    if (ctrl && shift && !alt) {
        switch (vk) {
        case 'V': HandleCommand(ID_CMD_EDIT_PASTE_NATIVE_1TO1); return true;
        case 'Y': HandleCommand(ID_CMD_EDIT_AUTOCROP); return true;
        case 'N': HandleCommand(ID_CMD_IMG_NEGATIVE); return true;
        case 'B': HandleCommand(ID_CMD_FILE_SAVE_SELECTION); return true;
        case 'K': HandleCommand(ID_CMD_VIEW_LOCK_SCROLL); return true;
        case 'O': HandleCommand(ID_CMD_EDIT_CUT_OUTSIDE); return true;
        case VK_OEM_PLUS:
        case VK_ADD: HandleCommand(ID_CMD_OPT_ANIM_FASTER); return true;
        case VK_OEM_MINUS:
        case VK_SUBTRACT: HandleCommand(ID_CMD_OPT_ANIM_SLOWER); return true;
        default: break;
        }
    }

    // 5. Ctrl combinations
    if (ctrl && !shift && !alt) {
        switch (vk) {
        case 'Z': HandleCommand(ID_CMD_EDIT_UNDO); return true;
        case 'C': case VK_INSERT: HandleCommand(ID_CMD_EDIT_COPY); return true;
        case 'X': HandleCommand(ID_CMD_EDIT_CUT); return true;
        case 'V': HandleCommand(ID_CMD_EDIT_PASTE); return true;
        case 'A': HandleCommand(ID_CMD_EDIT_SELECT_ALL); return true;
        case 'Y': HandleCommand(ID_CMD_EDIT_CROP); return true;
        case 'S': HandleCommand(ID_CMD_FILE_SAVE); return true;
        case 'P': HandleCommand(ID_CMD_FILE_PRINT); return true;
        case 'H': HandleCommand(ID_CMD_VIEW_ZOOM_100); return true;
        case 'R': HandleCommand(ID_CMD_IMG_RESIZE); return true;
        case 'U': HandleCommand(ID_CMD_IMG_FINE_ROTATE); return true;
        case 'D': HandleCommand(ID_CMD_IMG_ADD_BORDER); return true;
        case 'G': HandleCommand(ID_CMD_IMG_GRAYSCALE); return true;
        case 'E': HandleCommand(ID_CMD_VIEW_FOLDER_TREE); return true;
        case 'T': HandleCommand(ID_CMD_EDIT_INSERT_TEXT); return true;
        case 'W': HandleCommand(ID_CMD_FILE_SLIDESHOW_CUR); return true;
        case 'M': HandleCommand(ID_CMD_VIEW_RANDOM_FILE); return true;
        case VK_HOME: HandleCommand(ID_CMD_VIEW_FIRST_FILE); return true;
        case VK_END:  HandleCommand(ID_CMD_VIEW_LAST_FILE); return true;
        case VK_NEXT: HandleCommand(ID_CMD_VIEW_PAGE_NEXT); return true;
        case VK_PRIOR: HandleCommand(ID_CMD_VIEW_PAGE_PREV); return true;
        case VK_RIGHT: CmdNavigateDelta(5); return true;
        case VK_LEFT:  CmdNavigateDelta(-5); return true;
        default: break;
        }
    }

    // 6. Shift combinations
    if (shift && !ctrl && !alt) {
        switch (vk) {
        case VK_INSERT: HandleCommand(ID_CMD_EDIT_PASTE); return true;
        case VK_DELETE: CmdDeleteCurrent(true); return true;
        case VK_HOME: HandleCommand(ID_CMD_VIEW_PAGE_FIRST); return true;
        case VK_END:  HandleCommand(ID_CMD_VIEW_PAGE_LAST); return true;
        case 'R': HandleCommand(ID_CMD_FILE_REOPEN); return true;
        case 'F': HandleCommand(ID_CMD_VIEW_FIT_BIG_DESK); return true;
        case 'W': HandleCommand(ID_CMD_VIEW_FIT_ALL_WIN); return true;
        case 'O': HandleCommand(ID_CMD_VIEW_FIT_WIN_1TO1); return true;
        case 'L': HandleCommand(ID_CMD_VIEW_LOCK_ZOOM); return true;
        case 'A': HandleCommand(ID_CMD_VIEW_AUTO_SLIDE); return true;
        case 'V': HandleCommand(ID_CMD_IMG_CANVAS_SIZE); return true;
        case 'G': HandleCommand(ID_CMD_IMG_COLOR_ADJUST); return true;
        case 'U': HandleCommand(ID_CMD_IMG_AUTO_ADJUST); return true;
        case 'S': HandleCommand(ID_CMD_IMG_SHARPEN); return true;
        case 'H': HandleCommand(ID_CMD_IMG_HISTOGRAM); return true;
        case 'Y': HandleCommand(ID_CMD_IMG_RED_EYE); return true;
        case 'N': HandleCommand(ID_CMD_IMG_NEW); return true;
        case 'C': HandleCommand(ID_CMD_EDIT_CUSTOM_SEL); return true;
        default: break;
        }
    }

    // 7. Plain single-key shortcuts
    if (!ctrl && !shift && !alt) {
        if (isFullscreen_ && vk >= '1' && vk <= '7') {
            settings_.fsFitMode = static_cast<FullscreenFitMode>(vk - '0');
            canvas_.ApplyFullscreenFitMode(settings_.fsFitMode);
            return true;
        }
        if (isFullscreen_ && vk == VK_F11) {
            fsCursorHidden_ = !fsCursorHidden_;
            ShowCursor(fsCursorHidden_ ? FALSE : TRUE);
            return true;
        }
        if (vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9) {
            canvas_.ScrollToCorner(static_cast<int>(vk - VK_NUMPAD0));
            return true;
        }

        switch (vk) {
        case VK_SPACE:
        case VK_BACK:
            return true; // intentionally no file navigation (only Left / Right arrows flip files)
        case VK_RETURN: HandleCommand(ID_CMD_VIEW_FULLSCREEN); return true;
        case VK_ADD:
        case VK_OEM_PLUS:  HandleCommand(ID_CMD_VIEW_ZOOM_IN); return true;
        case VK_SUBTRACT:
        case VK_OEM_MINUS: HandleCommand(ID_CMD_VIEW_ZOOM_OUT); return true;
        case VK_NEXT: // PgDn
            if (sequence_.isAnimated && animPaused_) { StepAnimationFrame(+1); return true; }
            return true;
        case VK_PRIOR: // PgUp
            if (sequence_.isAnimated && animPaused_) { StepAnimationFrame(-1); return true; }
            return true;
        case VK_RIGHT:
        case VK_LEFT:
            // In fullscreen: Left/Right arrows flip prev/next photo.
            // In windowed mode: if zoomed wide with horizontal scrollbar -> scroll horizontally, else flip prev/next.
            if (!overlay_.HasActiveOverlay()) {
                if (!isFullscreen_ && canvas_.HasHorzScroll()) {
                    canvas_.ScrollBy(vk == VK_LEFT ? -48 : 48, 0);
                } else {
                    HandleCommand(vk == VK_RIGHT ? ID_CMD_VIEW_NEXT_FILE : ID_CMD_VIEW_PREV_FILE);
                }
            }
            return true;
        case VK_UP:
        case VK_DOWN: {
            if (!isFullscreen_ && canvas_.HasVertScroll()) {
                canvas_.ScrollBy(0, vk == VK_UP ? -48 : 48);
            }
            return true; // scroll only, never file navigation
        }
        case VK_HOME: HandleCommand(ID_CMD_VIEW_FIRST_FILE); return true;
        case VK_END:  HandleCommand(ID_CMD_VIEW_LAST_FILE); return true;
        case VK_DELETE: CmdDeleteCurrent(false); return true;
        case VK_F1: HandleCommand(ID_CMD_HELP_HOTKEYS); return true;
        case VK_F2:
        case VK_F6: HandleCommand(ID_CMD_FILE_RENAME); return true;
        case VK_F3: HandleCommand(ID_CMD_VIEW_HEX); return true;
        case VK_F5:
        case 'U': HandleCommand(ID_CMD_VIEW_REFRESH); return true;
        case VK_F7: HandleCommand(ID_CMD_FILE_MOVE); return true;
        case VK_F8: HandleCommand(ID_CMD_FILE_COPY); return true;
        case VK_F12: HandleCommand(ID_CMD_EDIT_PAINT_PANEL); return true;
        case VK_OEM_4: // '[' (Russian 'Х') shrink brush / font / shape stroke
            if (paintState_.panelOpen) {
                if (paintState_.activeTool == PaintTool::Text) {
                    paintState_.fontSize = std::max(1, paintState_.fontSize - (paintState_.fontSize > 100 ? 10 : 4));
                } else if (paintState_.activeTool == PaintTool::Shape) {
                    int sw = paintState_.shapeStrokeWidth;
                    paintState_.shapeStrokeWidth = std::max(1, sw - (sw > 40 ? 5 : (sw > 10 ? 2 : 1)));
                } else {
                    int sz = paintState_.ActiveSize();
                    int step = (sz > 1000) ? 100 : (sz > 250) ? 25 : (sz > 50) ? 5 : (sz > 5 ? 2 : 1);
                    paintState_.SetActiveSize(sz - step);
                }
                if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
                canvas_.InvalidateOverlayOnly();
                return true;
            }
            break;
        case VK_OEM_6: // ']' (Russian 'Ъ') grow brush / font / shape stroke
            if (paintState_.panelOpen) {
                if (paintState_.activeTool == PaintTool::Text) {
                    paintState_.fontSize = std::min(1000, paintState_.fontSize + (paintState_.fontSize >= 100 ? 10 : 4));
                } else if (paintState_.activeTool == PaintTool::Shape) {
                    int sw = paintState_.shapeStrokeWidth;
                    paintState_.shapeStrokeWidth = std::min(200, sw + (sw >= 40 ? 5 : (sw >= 10 ? 2 : 1)));
                } else {
                    int sz = paintState_.ActiveSize();
                    int step = (sz >= 1000) ? 100 : (sz >= 250) ? 25 : (sz >= 50) ? 5 : (sz >= 5 ? 2 : 1);
                    paintState_.SetActiveSize(sz + step);
                }
                if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
                canvas_.InvalidateOverlayOnly();
                return true;
            }
            break;
        case 'X':
            if (paintState_.panelOpen) {
                paintState_.SwapColors();
                if (paintSidebarHwnd_) InvalidateRect(paintSidebarHwnd_, nullptr, FALSE);
                if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
                return true;
            }
            break;
        case 'O': HandleCommand(ID_CMD_FILE_OPEN); return true;
        case 'S': HandleCommand(ID_CMD_FILE_SAVE_AS); return true;
        case 'T': HandleCommand(ID_CMD_FILE_THUMBS); return true;
        case 'W': HandleCommand(ID_CMD_FILE_SLIDESHOW); return true;
        case 'B': HandleCommand(ID_CMD_FILE_BATCH); return true;
        case 'F': {
            FitMode next = (settings_.fitMode == FitMode::FitBigToDesktop)
                ? FitMode::FitWindowToImage1to1
                : FitMode::FitBigToDesktop;
            settings_.fitMode = next;
            canvas_.ApplyFitMode(next);
            UpdateMenuChecks();
            return true;
        }
        case 'L': HandleCommand(ID_CMD_IMG_ROTATE_L); return true;
        case 'R': HandleCommand(ID_CMD_IMG_ROTATE_R); return true;
        case 'H': HandleCommand(ID_CMD_IMG_FLIP_H); return true;
        case 'V': HandleCommand(ID_CMD_IMG_FLIP_V); return true;
        case 'G': HandleCommand(ID_CMD_OPT_ANIM_TOGGLE); return true;
        case 'I': HandleCommand(ID_CMD_IMG_INFO); return true;
        case 'E': HandleCommand(ID_CMD_IMG_EXIF); return true;
        case 'P': HandleCommand(ID_CMD_OPT_SETTINGS); return true;
        case 'M': HandleCommand(ID_CMD_OPT_MINIMIZE); return true;
        case 'D': HandleCommand(ID_CMD_EDIT_CLEAR_DISPLAY); return true;
        case 'A': HandleCommand(ID_CMD_HELP_ABOUT); return true;
        default: break;
        }
    }

    return false;
}

void ViewerWindow::HandleCommand(UINT cmdId) {
    using namespace ui;
    if (!chromeHydrated_ || pendingDirScan_) {
        HydrateDeferredInit();
    }
    // Guarantee full-res image before any edit/save/copy command if a 50% +2/-2 preview is briefly showing
    if (showingHalfRes_ && cmdId != ID_CMD_VIEW_NEXT_FILE && cmdId != ID_CMD_VIEW_PREV_FILE &&
        cmdId != ID_CMD_VIEW_FIRST_FILE && cmdId != ID_CMD_VIEW_LAST_FILE &&
        cmdId != ID_CMD_VIEW_RANDOM_FILE && cmdId != ID_CMD_FILE_EXIT) {
        EnsureFullResLoaded();
    }
    if (cmdId >= ID_CMD_RECENT_BASE && cmdId < ID_CMD_RECENT_BASE + 15) {
        size_t idx = cmdId - ID_CMD_RECENT_BASE;
        if (idx < settings_.recentFiles.size()) {
            LoadFile(settings_.recentFiles[idx], 0, true);
        }
        return;
    }

    ImageBuffer* img = CurrentFrame();

    switch (cmdId) {
    case ID_CMD_FILE_OPEN: CmdOpenFile(); break;
    case ID_CMD_FILE_REOPEN: if (!currentPath_.empty()) LoadFile(currentPath_, sequence_.activePage, false); break;
    case ID_CMD_RECENT_CLEAR:
        settings_.recentFiles.clear();
        SaveSettings();
        ScheduleJumpListSync();
        break;
    case ID_CMD_FILE_THUMBS: {
        std::wstring dir = !currentPath_.empty() ? GetDirectoryName(currentPath_) : GetExeDirectory();
        ToolsApi::ShowThumbnailsWindow(hwnd_, dir, settings_, [this](const std::wstring& p) {
            LoadFile(p, 0, true);
        });
        break;
    }
    case ID_CMD_FILE_SLIDESHOW: {
        std::vector<std::wstring> curFiles;
        for (const auto& e : fileList_.Entries()) curFiles.push_back(e.fullPath);
        SlideshowConfig sc;
        if (ToolsApi::ShowSlideshowDialog(hwnd_, fileList_.Directory(), curFiles, settings_, sc)) {
            ToolsApi::RunSlideshowWindow(hwnd_, sc, settings_);
        }
        break;
    }
    case ID_CMD_FILE_SLIDESHOW_CUR: {
        if (fileList_.Count() == 0) break;
        SlideshowConfig sc;
        for (const auto& e : fileList_.Entries()) sc.files.push_back(e.fullPath);
        sc.intervalSec = settings_.slideIntervalSec;
        sc.loop = settings_.slideLoop;
        sc.randomOrder = settings_.slideRandom;
        sc.startIndex = std::max(0, fileList_.CurrentIndex());
        ToolsApi::RunSlideshowWindow(hwnd_, sc, settings_);
        break;
    }
    case ID_CMD_FILE_BATCH: {
        std::vector<std::wstring> curFiles;
        for (const auto& e : fileList_.Entries()) curFiles.push_back(e.fullPath);
        ToolsApi::ShowBatchDialog(hwnd_, curFiles, settings_);
        break;
    }
    case ID_CMD_FILE_RENAME: CmdRenameCurrent(); break;
    case ID_CMD_FILE_MOVE: CmdMoveOrCopyCurrent(true); break;
    case ID_CMD_FILE_COPY: CmdMoveOrCopyCurrent(false); break;
    case ID_CMD_FILE_DELETE: CmdDeleteCurrent(false); break;
    case ID_CMD_FILE_SAVE: CmdSaveFile(false, false); break;
    case ID_CMD_FILE_SAVE_AS: CmdSaveFile(true, false); break;
    case ID_CMD_FILE_SAVE_SELECTION: CmdSaveFile(true, true); break;
    case ID_CMD_FILE_PRINT: CmdPrintCurrent(); break;
    case ID_CMD_FILE_EXIT: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;

    // Edit & R2 Paste
    case ID_CMD_EDIT_UNDO: CmdUndo(); break;
    case ID_CMD_EDIT_COPY: CmdCopy(); break;
    case ID_CMD_EDIT_CUT: CmdCut(false); break;
    case ID_CMD_EDIT_CUT_OUTSIDE: CmdCut(true); break;
    case ID_CMD_EDIT_PASTE: CmdPaste(false); break;
    case ID_CMD_EDIT_PASTE_NATIVE_1TO1: CmdPaste(true); break;
    case ID_CMD_EDIT_PASTE_RIGHT: CmdPasteSpecialSide(0); break;
    case ID_CMD_EDIT_PASTE_LEFT: CmdPasteSpecialSide(1); break;
    case ID_CMD_EDIT_PASTE_BOTTOM: CmdPasteSpecialSide(2); break;
    case ID_CMD_EDIT_PASTE_TOP: CmdPasteSpecialSide(3); break;
    case ID_CMD_EDIT_PAINT_PANEL: TogglePaintPanel(); break;
    case ID_CMD_VIEW_FOLDER_TREE: ToggleFolderTree(); break;
    case ID_CMD_EDIT_SELECT_ALL:
        if (img && img->IsValid()) {
            if (overlay_.HasSelection() && overlay_.SelectionRect().w == static_cast<int32_t>(img->width) &&
                overlay_.SelectionRect().h == static_cast<int32_t>(img->height)) {
                overlay_.ClearAll();
            } else {
                overlay_.SetSelection({ 0, 0, static_cast<int32_t>(img->width), static_cast<int32_t>(img->height) },
                                      img->width, img->height);
            }
            canvas_.Invalidate();
            UpdateTitleAndStatus();
        }
        break;
    case ID_CMD_EDIT_CUSTOM_SEL:
        if (img && img->IsValid()) {
            PixelRect r = overlay_.HasSelection() ? overlay_.SelectionRect()
                : PixelRect{ 0, 0, static_cast<int32_t>(img->width / 2), static_cast<int32_t>(img->height / 2) };
            if (ShowCustomSelectionDialog(hwnd_, img->width, img->height, r)) {
                overlay_.SetSelection(r, img->width, img->height);
                canvas_.Invalidate();
                UpdateTitleAndStatus();
            }
        }
        break;
    case ID_CMD_EDIT_SEL_RATIO_1_1:
    case ID_CMD_EDIT_SEL_RATIO_4_3:
    case ID_CMD_EDIT_SEL_RATIO_3_2:
    case ID_CMD_EDIT_SEL_RATIO_16_9:
        if (img && img->IsValid()) {
            double ratio = (cmdId == ID_CMD_EDIT_SEL_RATIO_1_1) ? 1.0 :
                           (cmdId == ID_CMD_EDIT_SEL_RATIO_4_3) ? (4.0 / 3.0) :
                           (cmdId == ID_CMD_EDIT_SEL_RATIO_3_2) ? 1.5 : (16.0 / 9.0);
            int32_t w = static_cast<int32_t>(img->width);
            int32_t h = static_cast<int32_t>(img->height);
            int32_t sw = w, sh = static_cast<int32_t>(w / ratio);
            if (sh > h) { sh = h; sw = static_cast<int32_t>(h * ratio); }
            overlay_.SetSelection({ (w - sw) / 2, (h - sh) / 2, sw, sh }, img->width, img->height);
            canvas_.Invalidate();
            UpdateTitleAndStatus();
        }
        break;
    case ID_CMD_EDIT_INSERT_TEXT:
        if (img && img->IsValid()) {
            std::wstring text, font = L"Segoe UI";
            int size = 28; bool bold = false, italic = false, transp = true;
            uint32_t fg = 0xFFFFFF, bg = 0x000000;
            if (ShowInsertTextDialog(hwnd_, text, font, size, bold, italic, fg, transp, bg) && !text.empty()) {
                PixelRect r = overlay_.HasSelection() ? overlay_.SelectionRect()
                    : PixelRect{ 10, 10, static_cast<int32_t>(img->width) - 20, static_cast<int32_t>(img->height) - 20 };
                PaintLayerSnapshot snap;
                if (PaintEngine::StampTextBox(*img, paintLayer_, text, r, font, size, bold, italic, fg, transp, bg, snap)) {
                    RecordPaintLayerUndo(std::move(snap));
                    MarkModified();
                    canvas_.Invalidate();
                }
            }
        }
        break;
    case ID_CMD_EDIT_CROP:
        if (img && img->IsValid() && overlay_.HasSelection()) {
            const PixelRect sel = overlay_.SelectionRect();
            ImageBuffer dst;
            if (ImageOps::Crop(*img, sel, dst)) {
                undoStack_.PushFull(*img);
                RecordBaseUndo();
                if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                    ImageBuffer pDst;
                    if (ImageOps::Crop(paintLayer_, sel, pDst)) {
                        paintLayer_ = std::move(pDst);
                        layerUndo_.clear();
                        layerUndo_.shrink_to_fit();
                        undoIsLayer_.erase(std::remove(undoIsLayer_.begin(), undoIsLayer_.end(), true), undoIsLayer_.end());
                    }
                }
                *img = std::move(dst);
                overlay_.ClearAll();
                canvas_.SetImage(img, false);
                MarkModified();
            }
        }
        break;
    case ID_CMD_EDIT_AUTOCROP:
        if (img && img->IsValid()) {
            CommitPaintLayerIfPresent();
            ImageBuffer dst;
            if (ImageOps::AutoCropBorders(*img, settings_.autoCropTolerance, dst)) {
                undoStack_.PushFull(*img);
                RecordBaseUndo();
                *img = std::move(dst);
                overlay_.ClearAll();
                canvas_.SetImage(img, false);
                MarkModified();
            }
        }
        break;
    case ID_CMD_EDIT_CLEAR_DISPLAY:
        StopAnimationTimer();
        overlay_.ClearAll();
        ClearAllUndoAndPaintLayer();
        sequence_.Clear();
        currentPath_.clear();
        canvas_.SetImage(nullptr);
        UpdateTitleAndStatus();
        break;
    case ID_CMD_EDIT_CLEAR_CLIPBOARD:
        if (OpenClipboard(hwnd_)) { EmptyClipboard(); CloseClipboard(); }
        break;

    // Image ops
    case ID_CMD_IMG_INFO:
    case ID_CMD_IMG_EXIF:
        if (img && img->IsValid()) {
            ui::ShowImageInfoDialog(hwnd_, currentPath_, *img, sequence_.metadata, settings_.darkMode, &sequence_);
        }
        break;
    case ID_CMD_IMG_NEW: {
        uint32_t nw = 800, nh = 600, bg = 0xFFFFFF;
        if (ShowNewImageDialog(hwnd_, nw, nh, bg)) {
            ImageBuffer nb;
            if (ImageOps::CreateNew(nw, nh, bg, false, nb)) {
                StopAnimationTimer();
                overlay_.ClearAll();
                ClearAllUndoAndPaintLayer();
                sequence_.Clear();
                sequence_.frames.push_back(std::move(nb));
                sequence_.delaysMs.push_back(0);
                currentPath_.clear();
                canvas_.SetImage(CurrentFrame(), true);
                MarkModified();
            }
        }
        break;
    }
    case ID_CMD_IMG_ROTATE_L:
    case ID_CMD_IMG_ROTATE_R:
        if (img && img->IsValid()) {
            // Rotation intentionally does NOT enter Ctrl+Z undo history (saves RAM!)
            ImageBuffer dst;
            bool ok = (cmdId == ID_CMD_IMG_ROTATE_L) ? ImageOps::Rotate90CCW(*img, dst)
                                                     : ImageOps::Rotate90CW(*img, dst);
            if (ok) {
                if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                    ImageBuffer pDst;
                    bool pOk = (cmdId == ID_CMD_IMG_ROTATE_L) ? ImageOps::Rotate90CCW(paintLayer_, pDst)
                                                              : ImageOps::Rotate90CW(paintLayer_, pDst);
                    if (pOk) paintLayer_ = std::move(pDst);
                }
                *img = std::move(dst);
                overlay_.ClearAll();
                canvas_.SetImage(img, false);
                MarkModified();
            }
        }
        break;
    case ID_CMD_IMG_FINE_ROTATE:
        if (img && img->IsValid()) {
            double ang = 0.0; uint32_t bg = settings_.mainBgColor;
            if (ShowFineRotateDialog(hwnd_, ang, bg) && std::abs(ang) > 1e-4) {
                if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                    PaintEngine::FlattenPaintLayer(*img, paintLayer_);
                    paintLayer_.Reset();
                }
                ImageBuffer dst;
                if (ImageOps::FineRotate(*img, ang, bg, dst)) {
                    *img = std::move(dst);
                    overlay_.ClearAll();
                    canvas_.SetImage(img, false);
                    MarkModified();
                }
            }
        }
        break;
    case ID_CMD_IMG_FLIP_H:
        if (img && img->IsValid()) {
            // Flip intentionally does NOT enter Ctrl+Z undo history (saves RAM!)
            ImageOps::FlipHorizontal(*img);
            if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                ImageOps::FlipHorizontal(paintLayer_);
            }
            canvas_.Invalidate();
            MarkModified();
        }
        break;
    case ID_CMD_IMG_FLIP_V:
        if (img && img->IsValid()) {
            // Flip intentionally does NOT enter Ctrl+Z undo history (saves RAM!)
            ImageOps::FlipVertical(*img);
            if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                ImageOps::FlipVertical(paintLayer_);
            }
            canvas_.Invalidate();
            MarkModified();
        }
        break;
    case ID_CMD_IMG_RESIZE:
        if (img && img->IsValid()) {
            uint32_t nw = img->width, nh = img->height;
            ResampleFilter flt = ResampleFilter::Lanczos;
            if (ShowResizeDialog(hwnd_, img->width, img->height, nw, nh, flt)) {
                ImageBuffer dst;
                if (ImageOps::Resize(*img, nw, nh, flt, dst)) {
                    undoStack_.PushFull(*img);
                    RecordBaseUndo();
                    if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                        ImageBuffer pDst;
                        if (ImageOps::Resize(paintLayer_, nw, nh, flt, pDst)) {
                            paintLayer_ = std::move(pDst);
                            layerUndo_.clear();
                            layerUndo_.shrink_to_fit();
                            undoIsLayer_.erase(std::remove(undoIsLayer_.begin(), undoIsLayer_.end(), true), undoIsLayer_.end());
                        }
                    }
                    *img = std::move(dst);
                    overlay_.ClearAll();
                    canvas_.SetImage(img, false);
                    MarkModified();
                }
            }
        }
        break;
    case ID_CMD_IMG_CANVAS_SIZE:
        if (img && img->IsValid()) {
            int l = 0, t = 0, r = 0, b = 0; uint32_t bg = settings_.mainBgColor;
            if (ShowCanvasSizeDialog(hwnd_, img->width, img->height, l, t, r, b, bg)) {
                ImageBuffer dst;
                if (ImageOps::CanvasSize(*img, l, t, r, b, bg, dst)) {
                    undoStack_.PushFull(*img);
                    RecordBaseUndo();
                    if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                        ImageBuffer pDst;
                        if (pDst.Allocate(dst.width, dst.height, 32, true, L"PAINT")) {
                            std::memset(pDst.Pixels(), 0, pDst.buffer.Size());
                            ImageOps::CompositeBgra(pDst, paintLayer_, l, t, paintLayer_.width, paintLayer_.height, false);
                            paintLayer_ = std::move(pDst);
                            layerUndo_.clear();
                            layerUndo_.shrink_to_fit();
                            undoIsLayer_.erase(std::remove(undoIsLayer_.begin(), undoIsLayer_.end(), true), undoIsLayer_.end());
                        }
                    }
                    *img = std::move(dst);
                    overlay_.ClearAll();
                    canvas_.SetImage(img, false);
                    MarkModified();
                }
            }
        }
        break;
    case ID_CMD_IMG_ADD_BORDER:
        if (img && img->IsValid()) {
            int th = 8; uint32_t col = 0xFFFFFF;
            if (ShowBorderDialog(hwnd_, th, col) && th > 0) {
                ImageBuffer dst;
                if (ImageOps::AddBorder(*img, th, col, dst)) {
                    undoStack_.PushFull(*img);
                    RecordBaseUndo();
                    if (paintLayer_.IsValid() && paintLayer_.width == img->width && paintLayer_.height == img->height) {
                        ImageBuffer pDst;
                        if (pDst.Allocate(dst.width, dst.height, 32, true, L"PAINT")) {
                            std::memset(pDst.Pixels(), 0, pDst.buffer.Size());
                            ImageOps::CompositeBgra(pDst, paintLayer_, th, th, paintLayer_.width, paintLayer_.height, false);
                            paintLayer_ = std::move(pDst);
                            layerUndo_.clear();
                            layerUndo_.shrink_to_fit();
                            undoIsLayer_.erase(std::remove(undoIsLayer_.begin(), undoIsLayer_.end(), true), undoIsLayer_.end());
                        }
                    }
                    *img = std::move(dst);
                    overlay_.ClearAll();
                    canvas_.SetImage(img, false);
                    MarkModified();
                }
            }
        }
        break;
    case ID_CMD_IMG_GRAYSCALE:
        if (img && img->IsValid()) {
            const PixelRect* sel = overlay_.HasSelection() ? &overlay_.SelectionRect() : nullptr;
            if (sel) undoStack_.PushRegion(*img, *sel); else undoStack_.PushFull(*img);
            RecordBaseUndo();
            ImageOps::ToGrayscale(*img, sel);
            canvas_.Invalidate();
            MarkModified();
        }
        break;
    case ID_CMD_IMG_NEGATIVE:
        if (img && img->IsValid()) {
            const PixelRect* sel = overlay_.HasSelection() ? &overlay_.SelectionRect() : nullptr;
            if (sel) undoStack_.PushRegion(*img, *sel); else undoStack_.PushFull(*img);
            RecordBaseUndo();
            ImageOps::InvertColors(*img, sel);
            canvas_.Invalidate();
            MarkModified();
        }
        break;
    case ID_CMD_IMG_COLOR_ADJUST:
        if (img && img->IsValid()) {
            ColorAdjustParams cp;
            ImageBuffer orig = img->Clone();
            const PixelRect* sel = overlay_.HasSelection() ? &overlay_.SelectionRect() : nullptr;
            bool ok = ShowColorAdjustDialog(hwnd_, orig, cp, [&](const ColorAdjustParams& live) {
                ImageBuffer preview = orig.Clone();
                ImageOps::ApplyColorAdjust(preview, live, sel);
                *img = std::move(preview);
                canvas_.Invalidate();
            });
            if (ok) {
                ImageBuffer finalImg = orig.Clone();
                ImageOps::ApplyColorAdjust(finalImg, cp, sel);
                *img = std::move(orig);
                if (sel) undoStack_.PushRegion(*img, *sel); else undoStack_.PushFull(*img);
                RecordBaseUndo();
                *img = std::move(finalImg);
                MarkModified();
            } else {
                *img = std::move(orig);
            }
            canvas_.Invalidate();
        }
        break;
    case ID_CMD_IMG_HISTOGRAM:
        if (img && img->IsValid()) ShowHistogramDialog(hwnd_, *img);
        break;
    case ID_CMD_IMG_AUTO_ADJUST:
        if (img && img->IsValid()) {
            const PixelRect* sel = overlay_.HasSelection() ? &overlay_.SelectionRect() : nullptr;
            if (sel) undoStack_.PushRegion(*img, *sel); else undoStack_.PushFull(*img);
            RecordBaseUndo();
            ImageOps::AutoAdjustColors(*img, sel);
            canvas_.Invalidate();
            MarkModified();
        }
        break;
    case ID_CMD_IMG_SHARPEN:
        if (img && img->IsValid()) {
            const PixelRect* sel = overlay_.HasSelection() ? &overlay_.SelectionRect() : nullptr;
            if (sel) undoStack_.PushRegion(*img, *sel); else undoStack_.PushFull(*img);
            RecordBaseUndo();
            ImageOps::Sharpen(*img, 32, sel);
            canvas_.Invalidate();
            MarkModified();
        }
        break;
    case ID_CMD_IMG_BLUR:
        if (img && img->IsValid()) {
            const PixelRect* sel = overlay_.HasSelection() ? &overlay_.SelectionRect() : nullptr;
            if (sel) undoStack_.PushRegion(*img, *sel); else undoStack_.PushFull(*img);
            RecordBaseUndo();
            ImageOps::Blur(*img, 2, sel);
            canvas_.Invalidate();
            MarkModified();
        }
        break;
    case ID_CMD_IMG_RED_EYE:
        if (img && img->IsValid() && overlay_.HasSelection()) {
            undoStack_.PushRegion(*img, overlay_.SelectionRect());
            RecordBaseUndo();
            ImageOps::RedEyeReduction(*img, overlay_.SelectionRect());
            canvas_.Invalidate();
            MarkModified();
        }
        break;

    // Options
    case ID_CMD_OPT_SETTINGS:
    case ID_CMD_OPT_ASSOC: {
        bool prevLang = settings_.englishUi;
        if (ui::ShowSettingsDialog(hwnd_, settings_, iniRes_, cmdId == ID_CMD_OPT_ASSOC ? 1 : 0)) {
            i18n::SetEnglish(settings_.englishUi);
            undoStack_.SetMaxSteps(settings_.undoSteps);
            fileList_.Sort(static_cast<SortOrder>(settings_.sortOrder), settings_.sortDescending);
            SaveSettings();
            if (prevLang != settings_.englishUi) {
                RebuildLocalizedUi();
            }
            ApplyThemeAndChrome();
            if (img && img->IsValid()) canvas_.ApplyFitMode(settings_.fitMode);
        }
        break;
    }
    case ID_CMD_OPT_ANIM_TOGGLE:
        if (sequence_.isAnimated) {
            animPaused_ = !animPaused_;
            if (animPaused_) StopAnimationTimer();
            else StartAnimationTimer();
            UpdateTitleAndStatus();
        }
        break;
    case ID_CMD_OPT_ANIM_FASTER:
        animSpeedMult_ = std::min(8.0, animSpeedMult_ * 1.25);
        if (!animPaused_) StartAnimationTimer();
        break;
    case ID_CMD_OPT_ANIM_SLOWER:
        animSpeedMult_ = std::max(0.125, animSpeedMult_ / 1.25);
        if (!animPaused_) StartAnimationTimer();
        break;
    case ID_CMD_OPT_EXTRACT_FRAMES:
        if (sequence_.IsValid()) ShowExtractFramesDialog(hwnd_, currentPath_, sequence_);
        break;
    case ID_CMD_OPT_SORT_NAME:    settings_.sortOrder = 0; fileList_.Sort(SortOrder::Name, settings_.sortDescending); UpdateMenuChecks(); break;
    case ID_CMD_OPT_SORT_NATURAL: settings_.sortOrder = 1; fileList_.Sort(SortOrder::Natural, settings_.sortDescending); UpdateMenuChecks(); break;
    case ID_CMD_OPT_SORT_DATE:    settings_.sortOrder = 2; fileList_.Sort(SortOrder::Date, settings_.sortDescending); UpdateMenuChecks(); break;
    case ID_CMD_OPT_SORT_EXIF:    settings_.sortOrder = 3; fileList_.Sort(SortOrder::ExifDate, settings_.sortDescending); UpdateMenuChecks(); break;
    case ID_CMD_OPT_SORT_SIZE:    settings_.sortOrder = 4; fileList_.Sort(SortOrder::Size, settings_.sortDescending); UpdateMenuChecks(); break;
    case ID_CMD_OPT_SORT_EXT:     settings_.sortOrder = 5; fileList_.Sort(SortOrder::Extension, settings_.sortDescending); UpdateMenuChecks(); break;
    case ID_CMD_OPT_SORT_NONE:    settings_.sortOrder = 6; fileList_.Sort(SortOrder::NoSort, settings_.sortDescending); UpdateMenuChecks(); break;
    case ID_CMD_OPT_SORT_DESC:
        settings_.sortDescending = !settings_.sortDescending;
        fileList_.Sort(static_cast<SortOrder>(settings_.sortOrder), settings_.sortDescending);
        UpdateMenuChecks();
        break;
    case ID_CMD_OPT_WALLPAPER_CENTER: CmdSetWallpaper(0); break;
    case ID_CMD_OPT_WALLPAPER_FILL:   CmdSetWallpaper(1); break;
    case ID_CMD_OPT_WALLPAPER_FIT:    CmdSetWallpaper(2); break;
    case ID_CMD_OPT_MINIMIZE: ShowWindow(hwnd_, SW_MINIMIZE); break;
    case ID_CMD_OPT_ALWAYS_ON_TOP:
        alwaysOnTop_ = !alwaysOnTop_;
        SetWindowPos(hwnd_, alwaysOnTop_ ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        UpdateMenuChecks();
        break;

    // View
    case ID_CMD_VIEW_STATUSBAR: settings_.showStatusBar = !settings_.showStatusBar; ApplyThemeAndChrome(); break;
    case ID_CMD_VIEW_TOOLBAR:   settings_.showToolbar = !settings_.showToolbar; ApplyThemeAndChrome(); break;
    case ID_CMD_VIEW_MENUBAR:   settings_.showMenuBar = !settings_.showMenuBar; ApplyThemeAndChrome(); break;
    case ID_CMD_VIEW_CAPTION:   settings_.showCaption = !settings_.showCaption; ApplyThemeAndChrome(); break;
    case ID_CMD_VIEW_DARK_MODE:
        settings_.darkMode = !settings_.darkMode;
        settings_.mainBgColor = settings_.darkMode ? 0x000E1014u : 0x00E8ECF2u;
        ApplyThemeAndChrome();
        break;
    case ID_CMD_VIEW_FIT_WIN_1TO1:   settings_.fitMode = FitMode::FitWindowToImage1to1; canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_ALL_WIN:    settings_.fitMode = FitMode::FitAllToWindow;       canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_BIG_WIN:    settings_.fitMode = FitMode::FitBigToWindow;       canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_W_WIN:      settings_.fitMode = FitMode::FitWidthToWindow;     canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_H_WIN:      settings_.fitMode = FitMode::FitHeightToWindow;    canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_SMALL_WIN:  settings_.fitMode = FitMode::FitSmallToWindow;     canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_ALL_DESK:   settings_.fitMode = FitMode::FitAllToDesktop;      canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_BIG_DESK:   settings_.fitMode = FitMode::FitBigToDesktop;      canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_W_DESK:     settings_.fitMode = FitMode::FitWidthToDesktop;    canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_H_DESK:     settings_.fitMode = FitMode::FitHeightToDesktop;   canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FIT_SMALL_DESK: settings_.fitMode = FitMode::FitSmallToDesktop;    canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_NO_FIT:         settings_.fitMode = FitMode::NoFit;                canvas_.ApplyFitMode(settings_.fitMode); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_RESAMPLE_FIT:   settings_.useResampleFit = !settings_.useResampleFit; canvas_.Invalidate(); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_CENTER:         settings_.centerImage = !settings_.centerImage; canvas_.Invalidate(); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_FULLSCREEN:     ToggleFullscreen(); break;
    case ID_CMD_VIEW_NEXT_FILE:      CmdNavigateDelta(+1); break;
    case ID_CMD_VIEW_PREV_FILE:      CmdNavigateDelta(-1); break;
    case ID_CMD_VIEW_FIRST_FILE:     CmdNavigateIndex(fileList_.StepFirst()); break;
    case ID_CMD_VIEW_LAST_FILE:      CmdNavigateIndex(fileList_.StepLast()); break;
    case ID_CMD_VIEW_RANDOM_FILE:    CmdNavigateIndex(fileList_.StepRandom()); break;
    case ID_CMD_VIEW_REFRESH:
        ClearPreloadCache();
        if (!currentPath_.empty()) LoadFile(currentPath_, sequence_.activePage, true);
        break;
    case ID_CMD_VIEW_AUTO_SLIDE:
        autoViewing_ = !autoViewing_;
        if (autoViewing_) SetTimer(hwnd_, kAutoViewTimerId, static_cast<UINT>(settings_.slideIntervalSec * 1000.0), nullptr);
        else KillTimer(hwnd_, kAutoViewTimerId);
        break;
    case ID_CMD_VIEW_ZOOM_IN:    canvas_.ZoomIn(); RefreshSvgIfZoomed(); break;
    case ID_CMD_VIEW_ZOOM_OUT:   canvas_.ZoomOut(); break;
    case ID_CMD_VIEW_ZOOM_100:   canvas_.Zoom100(); break;
    case ID_CMD_VIEW_LOCK_ZOOM:  canvas_.SetLockZoom(!canvas_.LockZoom()); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_LOCK_SCROLL: canvas_.SetLockScroll(!canvas_.LockScroll()); UpdateMenuChecks(); break;
    case ID_CMD_VIEW_HEX:        if (!currentPath_.empty()) ui::ShowHexViewerDialog(hwnd_, currentPath_, settings_.darkMode); break;
    case ID_CMD_VIEW_PAGE_NEXT:
        if (sequence_.totalPages > 1) SwitchPage(static_cast<int>(sequence_.activePage) + 1);
        else CmdNavigateDelta(+1);
        break;
    case ID_CMD_VIEW_PAGE_PREV:
        if (sequence_.totalPages > 1) SwitchPage(static_cast<int>(sequence_.activePage) - 1);
        else CmdNavigateDelta(-1);
        break;
    case ID_CMD_VIEW_PAGE_FIRST: SwitchPage(0); break;
    case ID_CMD_VIEW_PAGE_LAST:  SwitchPage(static_cast<int>(sequence_.totalPages) - 1); break;

    // Help
    case ID_CMD_HELP_HOTKEYS: ui::ShowHotkeysDialog(hwnd_, settings_.darkMode); break;
    case ID_CMD_HELP_ABOUT:   ui::ShowAboutDialog(hwnd_, settings_.darkMode); break;
    default: break;
    }
}

void ViewerWindow::ShowContextMenu(POINT screenPt) {
    using namespace ui;
    size_t savedCount = ownerMenuItems_.size();
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ID_CMD_EDIT_COPY, ru::kEditCopy);
    AppendMenuW(m, MF_STRING, ID_CMD_EDIT_PASTE, ru::kEditPaste);
    AppendMenuW(m, MF_STRING, ID_CMD_EDIT_PASTE_NATIVE_1TO1, ru::kEditPasteNative);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_CMD_EDIT_CROP, ru::kEditCrop);
    AppendMenuW(m, MF_STRING, ID_CMD_IMG_ROTATE_L, ru::kImgRotateL);
    AppendMenuW(m, MF_STRING, ID_CMD_IMG_ROTATE_R, ru::kImgRotateR);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_CMD_VIEW_FULLSCREEN, ru::kViewFullscreen);
    AppendMenuW(m, MF_STRING, ID_CMD_IMG_INFO, ru::kImgInfo);
    AppendMenuW(m, MF_STRING, ID_CMD_OPT_SETTINGS, ru::kOptSettings);
    ThemeMenuTree(m);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
    DestroyMenu(m);
    if (ownerMenuItems_.size() > savedCount) {
        ownerMenuItems_.resize(savedCount);
    }
}

LRESULT CALLBACK ViewerWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ViewerWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ViewerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT ViewerWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
        uiFont_ = DpiLayout::CreateUiFont(dpi, 9, false);
        uiFontBold_ = DpiLayout::CreateUiFont(dpi, 9, true);
        uiFontSmall_ = DpiLayout::CreateUiFont(dpi, 8, false);
        // Phase-1 Instant First-Paint: only create the 4 lightweight visual strips + canvas.
        // Menus, 19 toolbar Button HWNDs, tooltips, paint sidebar, directory scan, and preloader
        // hydrate in Phase 2 (WM_APP_DEFERRED_INIT) right after pixels are already on screen!
        CreateMenuStrip();
        CreateToolbar();
        CreateStatusBar();
        canvas_.Create(hwnd_, hInst_, IDC_CANVAS, &overlay_, &settings_);
        canvas_.SetPaintContext(&paintState_, &paintLayer_, &undoStack_);
        canvas_.onChanged = [this]() { ScheduleStatusRefresh(); };
        canvas_.onCommitPaste = [this]() { CmdCommitFloatingPaste(); };
        canvas_.isTextFloating = [this]() { return textFloatActive_ && overlay_.HasFloatingPaste(); };
        canvas_.getInlineTextOverlay = [this]() {
            ImageCanvas::InlineTextOverlayInfo info;
            if (textFloatActive_ && overlay_.HasFloatingPaste()) {
                info.active = true;
                info.caretVisible = textEditing_ && textCaretVisible_;
                info.selectAll = textEditing_ && textSelectAll_;
                info.caretX = textCaretImgX_;
                info.caretY = textCaretImgY_;
                info.caretH = textCaretImgH_;
            }
            return info;
        };
        canvas_.onEditFloatingText = [this]() { EditFloatingText(); };
        canvas_.onToggleFullscreen = [this]() { ToggleFullscreen(); };
        canvas_.onEmptyOpenClick = [this]() { CmdOpenFile(); };
        canvas_.onEmptyPasteClick = [this]() { CmdPaste(false); };
        canvas_.onImageEdited = [this]() {
            paintState_.CommitLastUsedStroke();
            RecordBaseUndo();
            MarkModified();
        };
        canvas_.onPaintLayerEdited = [this](PaintLayerSnapshot&& snap) {
            paintState_.CommitLastUsedStroke();
            RecordPaintLayerUndo(std::move(snap));
            MarkModified();
        };
        canvas_.onPaintStateChanged = [this]() {
            if (paintSidebarHwnd_) InvalidateRect(paintSidebarHwnd_, nullptr, FALSE);
            if (toolOptsHwnd_) InvalidateRect(toolOptsHwnd_, nullptr, FALSE);
            UpdateTitleAndStatus();
        };
        canvas_.onTextPlace = [this](int32_t ix, int32_t iy) { HandleTextToolPlace(ix, iy); };
        canvas_.onWheelBrowse = [this](int dir) {
            if (pendingDirScan_) HydrateDeferredInit();
            CmdNavigateDelta(dir);
        };
        canvas_.onFullscreenClick = [this](int dir) {
            if (pendingDirScan_) HydrateDeferredInit();
            CmdNavigateDelta(dir);
        };
        canvas_.onContextMenu = [this]() {
            EnsureChromeHydrated();
    CodecService::ScheduleStalePluginCacheCleanup();
            POINT pt{}; GetCursorPos(&pt);
            ShowContextMenu(pt);
        };
        canvas_.onPixelHover = [this](int x, int y, uint32_t bgra, bool valid) {
            if (x == hoverX_ && y == hoverY_ && bgra == hoverBgra_ && valid == hoverValid_) return;
            hoverX_ = x; hoverY_ = y; hoverBgra_ = bgra; hoverValid_ = valid;
            if (!overlay_.HasActiveOverlay() && !sequence_.isAnimated && !sequence_.isMultipage) {
                ScheduleStatusRefresh();
            }
        };
        ApplyThemeAndChrome();
        DpiLayout::EnableFramelessShadow(hwnd_);
        UpdateTitleAndStatus();
        return 0;
    }

    case WM_NCCALCSIZE: {
        if (wParam == TRUE && !isFullscreen_) {
            if (IsZoomed(hwnd_)) {
                auto* ncp = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                int pad = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                ncp->rgrc[0].left   += pad;
                ncp->rgrc[0].top    += pad;
                ncp->rgrc[0].right  -= pad;
                ncp->rgrc[0].bottom -= pad;
            }
            return 0;
        }
        break;
    }

    case WM_GETMINMAXINFO: {
        if (!isFullscreen_ && !launchedWithDisplayGeom_) {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            UINT dpi = hwnd_ ? DpiLayout::GetWindowDpi(hwnd_) : 96u;
            mmi->ptMinTrackSize.x = DpiLayout::Scale(740, dpi);
            mmi->ptMinTrackSize.y = DpiLayout::Scale(480, dpi);
            return 0;
        }
        break;
    }

    case WM_NCHITTEST: {
        if (!isFullscreen_) {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT wr{};
            GetWindowRect(hwnd_, &wr);
            const int bw = 7;
            if (!IsZoomed(hwnd_)) {
                bool onL = pt.x < wr.left + bw;
                bool onR = pt.x >= wr.right - bw;
                bool onT = pt.y < wr.top + bw;
                bool onB = pt.y >= wr.bottom - bw;
                if (onT && onL) return HTTOPLEFT;
                if (onT && onR) return HTTOPRIGHT;
                if (onB && onL) return HTBOTTOMLEFT;
                if (onB && onR) return HTBOTTOMRIGHT;
                if (onL) return HTLEFT;
                if (onR) return HTRIGHT;
                if (onT) return HTTOP;
                if (onB) return HTBOTTOM;
            }
            UINT dpi = DpiLayout::GetWindowDpi(hwnd_);
            int capH = DpiLayout::Scale(36, dpi);
            if (pt.y < wr.top + capH) return HTCAPTION;
        }
        break;
    }

    case WM_APP_DEFERRED_INIT:
        HydrateDeferredInit();
        return 0;

    case WM_APP_FULLRES_READY:
        ApplyFullResUpgradeIfReady();
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd_, &ps);
        if (splashMode_ && splashDc_ && splashW_ > 0 && splashH_ > 0) {
            // Instant sub-millisecond single-BitBlt of pre-rendered RAM menu snapshot!
            BitBlt(hdc, 0, 0, splashW_, splashH_, splashDc_, 0, 0, SRCCOPY);
        } else {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            HBRUSH bg = CreateSolidBrush(RGB(9, 12, 17));
            FillRect(hdc, &rc, bg);
            DeleteObject(bg);
        }
        EndPaint(hwnd_, &ps);
        return 0;
    }

    case WM_MEASUREITEM: {
        auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (mis && mis->CtlType == ODT_MENU) {
            MeasureOwnerMenuItem(mis);
            return TRUE;
        }
        break;
    }

    case WM_DRAWITEM: {
        auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (dis && dis->CtlType == ODT_MENU) {
            DrawOwnerMenuItem(dis);
            return TRUE;
        }
        break;
    }

    case WM_SIZE:
        LayoutChildren();
        return 0;

    case WM_DPICHANGED: {
        UINT dpi = HIWORD(wParam);
        if (uiFont_) DeleteObject(uiFont_);
        if (uiFontBold_) DeleteObject(uiFontBold_);
        if (uiFontSmall_) DeleteObject(uiFontSmall_);
        uiFont_ = DpiLayout::CreateUiFont(dpi, 9, false);
        uiFontBold_ = DpiLayout::CreateUiFont(dpi, 9, true);
        uiFontSmall_ = DpiLayout::CreateUiFont(dpi, 8, false);
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        LayoutChildren();
        return 0;
    }

    case WM_COMMAND:
        HandleCommand(LOWORD(wParam));
        SetFocus(hwnd_);
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (textEditing_ && textFloatActive_) return 0;
        if (HandleKeyDown(static_cast<UINT>(wParam), lParam)) return 0;
        break;

    case WM_CHAR:
        if (textEditing_ && textFloatActive_) {
            HandleInlineTextChar(static_cast<wchar_t>(wParam));
            return 0;
        }
        break;

    case WM_TIMER:
        if (wParam == kTextCaretTimerId) {
            if (textEditing_ && textFloatActive_ && overlay_.HasFloatingPaste()) {
                textCaretVisible_ = !textCaretVisible_;
                canvas_.InvalidateOverlayOnly();
            } else {
                KillTimer(hwnd_, kTextCaretTimerId);
            }
            return 0;
        }
        if (wParam == kHoverStatusTimerId) {
            KillTimer(hwnd_, kHoverStatusTimerId);
            hoverStatusPending_ = false;
            UpdateTitleAndStatus();
            return 0;
        }
        if (wParam == kAnimTimerId) {
            StepAnimationFrame(+1);
            StartAnimationTimer();
            return 0;
        }
        if (wParam == kAutoViewTimerId) {
            CmdNavigateDelta(+1);
            return 0;
        }
        if (wParam == kFsCursorTimerId && isFullscreen_) {
            KillTimer(hwnd_, kFsCursorTimerId);
            if (!fsCursorHidden_) {
                ShowCursor(FALSE);
                fsCursorHidden_ = true;
            }
            return 0;
        }
        if (wParam == kJumpListTimerId) {
            FlushJumpListSync();
            return 0;
        }
        break;

    case WM_MOUSEMOVE:
        if (isFullscreen_ && fsCursorHidden_) {
            ShowCursor(TRUE);
            fsCursorHidden_ = false;
            if (settings_.fsHideCursor) SetTimer(hwnd_, kFsCursorTimerId, 2000, nullptr);
        }
        break;

    case WM_MOUSEWHEEL:
        if (folderTree_.Hwnd() && IsWindowVisible(folderTree_.Hwnd())) {
            POINT spt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT trc{};
            GetWindowRect(folderTree_.Hwnd(), &trc);
            if (PtInRect(&trc, spt)) {
                return SendMessageW(folderTree_.Hwnd(), msg, wParam, lParam);
            }
        }
        if (canvas_.Hwnd()) {
            return SendMessageW(canvas_.Hwnd(), msg, wParam, lParam);
        }
        return 0;

    case WM_DROPFILES: {
        HDROP hDrop = reinterpret_cast<HDROP>(wParam);
        wchar_t pathBuf[MAX_PATH * 4]{};
        if (DragQueryFileW(hDrop, 0, pathBuf, static_cast<UINT>(std::size(pathBuf))) > 0) {
            LoadFile(pathBuf, 0, true);
        }
        DragFinish(hDrop);
        return 0;
    }

    case WM_CLOSE:
        if (modified_ && settings_.askSaveChanges) {
            int ans = MessageBoxW(hwnd_, ru::kConfirmSave, ru::kAppTitle, MB_YESNOCANCEL | MB_ICONQUESTION);
            if (ans == IDCANCEL) return 0;
            if (ans == IDYES) CmdSaveFile(currentPath_.empty(), false);
        }
        SaveSettings();
        FlushJumpListSync();
        // In resident mode, park this window hidden for ~1 ms instant re-open while freeing all image RAM!
        CommitInlineNumEdit(false);
        if (ResidentHost::IsThisProcessResident() && !g_parkedViewer && !isFullscreen_) {
            StopAnimationTimer();
            KillTimer(hwnd_, kAutoViewTimerId);
            KillTimer(hwnd_, kFsCursorTimerId);
            KillTimer(hwnd_, kJumpListTimerId);
            ClearPreloadCache();
            sequence_.Clear();
            ClearAllUndoAndPaintLayer();
            overlay_.ClearAll();
            fileList_ = FileList{};
            currentPath_.clear();
            pendingDirScan_ = false;
            pendingDirScanPath_.clear();
            modified_ = false;
            paintState_.panelOpen = false;
            paintState_.activeTool = PaintTool::Pointer;
            paintState_.hasCloneSource = false;
            paintState_.hasLastStrokePt = false;
            hoverValid_ = false;
            folderTree_.Destroy();
            canvas_.SetImage(nullptr, true);
            UpdateTitleAndStatus();
            ShowWindow(hwnd_, SW_HIDE);
            // Re-render pre-warmed RAM snapshot so next open is an instant sub-millisecond BitBlt!
            RECT wr{};
            GetWindowRect(hwnd_, &wr);
            RenderSplashFrameToRam(std::max<int>(320, wr.right - wr.left),
                                   std::max<int>(240, wr.bottom - wr.top));
            auto it = std::find(g_openViewers.begin(), g_openViewers.end(), this);
            if (it != g_openViewers.end()) g_openViewers.erase(it);
            g_parkedViewer = this;
            auto closedCb = std::move(onClosed_);
            onOpened_ = nullptr;
            if (closedCb) closedCb();
            return 0;
        }
        DestroyWindow(hwnd_);
        return 0;

    case WM_DESTROY: {
        StopAnimationTimer();
        KillTimer(hwnd_, kAutoViewTimerId);
        KillTimer(hwnd_, kFsCursorTimerId);
        KillTimer(hwnd_, kJumpListTimerId);
        if (fsCursorHidden_) { ShowCursor(TRUE); fsCursorHidden_ = false; }

        auto it = std::find(g_openViewers.begin(), g_openViewers.end(), this);
        if (it != g_openViewers.end()) g_openViewers.erase(it);

        auto closedCb = std::move(onClosed_);
        if (closedCb) closedCb();
        if (g_openViewers.empty() && !ResidentHost::IsThisProcessResident()) {
            PostQuitMessage(0);
        }
        return 0;
    }

    case WM_NCDESTROY: {
        // Delete ViewerWindow ONLY in WM_NCDESTROY (after all child windows including ImageCanvas
        // have finished WM_DESTROY/WM_NCDESTROY) — prevents use-after-free 0xC000041D!
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        delete this;
        return 0;
    }
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace pixpeek
