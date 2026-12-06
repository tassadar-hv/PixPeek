#include "CodecService.h"
#include "DpiLayout.h"
#include "FileList.h"
#include "ToolsApi.h"
#include "UiLang.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <commdlg.h>
#include <random>
#include <vector>

namespace pixpeek {

namespace {

struct SlideDlgTpl {
    std::vector<uint8_t> data;
    void Build(short cx, short cy, const std::wstring& title) {
        data.clear();
        auto push = [&](const void* p, size_t n) {
            const auto* b = static_cast<const uint8_t*>(p);
            data.insert(data.end(), b, b + n);
        };
        auto u16 = [&](uint16_t v) { push(&v, 2); };
        DLGTEMPLATE dt{};
        dt.style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT;
        dt.cx = cx; dt.cy = cy;
        push(&dt, sizeof(dt));
        u16(0); u16(0);
        push(title.c_str(), (title.size() + 1) * sizeof(wchar_t));
        u16(9);
        const wchar_t* fn = L"Segoe UI";
        push(fn, (std::wcslen(fn) + 1) * sizeof(wchar_t));
        while (data.size() % 4 != 0) data.push_back(0);
    }
    const DLGTEMPLATE* Ptr() const { return reinterpret_cast<const DLGTEMPLATE*>(data.data()); }
};

HWND AddSlideCtrl(HWND dlg, const wchar_t* cls, const wchar_t* text, DWORD style,
                  int x, int y, int w, int h, int id, HFONT font) {
    UINT dpi = DpiLayout::GetWindowDpi(dlg);
    HWND hw = CreateWindowExW(
        0, cls, text ? text : L"",
        WS_CHILD | WS_VISIBLE | style,
        DpiLayout::Scale(x, dpi), DpiLayout::Scale(y, dpi),
        DpiLayout::Scale(w, dpi), DpiLayout::Scale(h, dpi),
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
    if (hw && font) SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    return hw;
}

struct SlideCfgCtx {
    SlideshowConfig* cfg;
    HFONT font = nullptr;
    HWND lbFiles = nullptr;
    HWND edSec = nullptr;
    HWND chkRand = nullptr;
    HWND chkLoop = nullptr;
    HWND chkFs = nullptr;
    HWND chkText = nullptr;
};

INT_PTR CALLBACK SlideshowDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<SlideCfgCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<SlideCfgCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        ctx->font = DpiLayout::CreateUiFont(DpiLayout::GetWindowDpi(dlg));
        HFONT f = ctx->font;

        AddSlideCtrl(dlg, L"Static", i18n::Tr(L"Список файлов:", L"File list:"), SS_LEFT, 12, 10, 260, 18, 0, f);
        ctx->lbFiles = AddSlideCtrl(dlg, L"ListBox", nullptr,
                                    LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_HSCROLL | WS_BORDER | WS_TABSTOP,
                                    12, 30, 360, 175, 7201, f);
        for (const auto& p : ctx->cfg->files) {
            SendMessageW(ctx->lbFiles, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p.c_str()));
        }

        AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Добавить...",       L"Add File..."),  BS_PUSHBUTTON | WS_TABSTOP, 382, 30, 130, 26, 7202, f);
        AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Удалить",           L"Remove"),       BS_PUSHBUTTON | WS_TABSTOP, 382, 62, 130, 26, 7203, f);
        AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Загрузить .lst...", L"Load .lst..."), BS_PUSHBUTTON | WS_TABSTOP, 382, 96, 130, 26, 7204, f);
        AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Сохранить .lst...", L"Save .lst..."), BS_PUSHBUTTON | WS_TABSTOP, 382, 128, 130, 26, 7205, f);

        AddSlideCtrl(dlg, L"Static", i18n::Tr(L"Интервал (с):", L"Interval (s):"), SS_LEFT, 12, 218, 110, 18, 0, f);
        wchar_t sbuf[32];
        swprintf_s(sbuf, L"%.1f", ctx->cfg->intervalSec);
        ctx->edSec = AddSlideCtrl(dlg, L"Edit", sbuf, WS_BORDER | WS_TABSTOP, 126, 215, 65, 22, 7206, f);

        ctx->chkRand = AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Случайный порядок",  L"Random order"),  BS_AUTOCHECKBOX | WS_TABSTOP, 205, 217, 150, 20, 7207, f);
        ctx->chkLoop = AddSlideCtrl(dlg, L"Button", i18n::Tr(L"По кругу",           L"Loop"),          BS_AUTOCHECKBOX | WS_TABSTOP, 12,  244, 175, 20, 7208, f);
        ctx->chkFs   = AddSlideCtrl(dlg, L"Button", i18n::Tr(L"На весь экран",      L"Fullscreen"),    BS_AUTOCHECKBOX | WS_TABSTOP, 205, 244, 140, 20, 7209, f);
        ctx->chkText = AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Показывать имя",     L"Show filename"), BS_AUTOCHECKBOX | WS_TABSTOP, 350, 244, 165, 20, 7210, f);

        SendMessageW(ctx->chkRand, BM_SETCHECK, ctx->cfg->randomOrder ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(ctx->chkLoop, BM_SETCHECK, ctx->cfg->loop ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(ctx->chkFs, BM_SETCHECK, ctx->cfg->fullscreen ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(ctx->chkText, BM_SETCHECK, ctx->cfg->showOverlayText ? BST_CHECKED : BST_UNCHECKED, 0);

        AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Старт",  L"Start"),  BS_DEFPUSHBUTTON | WS_TABSTOP, 316, 276, 95, 26, IDOK, f);
        AddSlideCtrl(dlg, L"Button", i18n::Tr(L"Отмена", L"Cancel"), BS_PUSHBUTTON | WS_TABSTOP,    417, 276, 95, 26, IDCANCEL, f);
        DpiLayout::LayoutRussianDialog(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        if (!ctx) break;
        switch (LOWORD(wParam)) {
        case 7202: {
            wchar_t buf[MAX_PATH * 4]{};
            OPENFILENAMEW ofn{ sizeof(ofn) };
            ofn.hwndOwner = dlg;
            ofn.lpstrFilter = L"Изображения\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.webp;*.tif;*.avif;*.heic;*.svg\0Все файлы\0*.*\0\0";
            ofn.lpstrFile = buf;
            ofn.nMaxFile = static_cast<DWORD>(std::size(buf));
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_EXPLORER;
            if (GetOpenFileNameW(&ofn)) {
                ctx->cfg->files.emplace_back(buf);
                SendMessageW(ctx->lbFiles, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(buf));
            }
            return TRUE;
        }
        case 7203: {
            int sel = static_cast<int>(SendMessageW(ctx->lbFiles, LB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < static_cast<int>(ctx->cfg->files.size())) {
                ctx->cfg->files.erase(ctx->cfg->files.begin() + sel);
                SendMessageW(ctx->lbFiles, LB_DELETESTRING, sel, 0);
            }
            return TRUE;
        }
        case 7204: {
            wchar_t buf[MAX_PATH]{};
            OPENFILENAMEW ofn{ sizeof(ofn) };
            ofn.hwndOwner = dlg;
            ofn.lpstrFilter = L"Списки слайд-шоу (*.lst;*.txt)\0*.lst;*.txt\0\0";
            ofn.lpstrFile = buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                std::vector<uint8_t> raw;
                if (ReadWholeFile(buf, raw)) {
                    std::wstring txt = Utf8ToWide(std::string(reinterpret_cast<char*>(raw.data()), raw.size()));
                    ctx->cfg->files.clear();
                    SendMessageW(ctx->lbFiles, LB_RESETCONTENT, 0, 0);
                    size_t p = 0;
                    while (p < txt.size()) {
                        size_t nl = txt.find(L'\n', p);
                        if (nl == std::wstring::npos) nl = txt.size();
                        std::wstring line = Trim(txt.substr(p, nl - p));
                        if (!line.empty()) {
                            ctx->cfg->files.push_back(line);
                            SendMessageW(ctx->lbFiles, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
                        }
                        p = nl + 1;
                    }
                }
            }
            return TRUE;
        }
        case 7205: {
            wchar_t buf[MAX_PATH] = L"Slideshow.lst";
            OPENFILENAMEW ofn{ sizeof(ofn) };
            ofn.hwndOwner = dlg;
            ofn.lpstrFilter = L"Список слайд-шоу (*.lst)\0*.lst\0Текст (*.txt)\0*.txt\0\0";
            ofn.lpstrFile = buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrDefExt = L"lst";
            ofn.Flags = OFN_OVERWRITEPROMPT;
            if (GetSaveFileNameW(&ofn)) {
                std::wstring joined;
                for (const auto& f : ctx->cfg->files) joined += f + L"\r\n";
                std::string u8 = WideToUtf8(joined);
                WriteFileAtomic(buf, u8.data(), u8.size());
            }
            return TRUE;
        }
        case IDOK: {
            int len = GetWindowTextLengthW(ctx->edSec);
            std::wstring s(len, L'\0');
            if (len > 0) GetWindowTextW(ctx->edSec, &s[0], len + 1);
            try { ctx->cfg->intervalSec = std::clamp(std::stod(s), 0.2, 3600.0); } catch (...) {}
            ctx->cfg->randomOrder = SendMessageW(ctx->chkRand, BM_GETCHECK, 0, 0) == BST_CHECKED;
            ctx->cfg->loop = SendMessageW(ctx->chkLoop, BM_GETCHECK, 0, 0) == BST_CHECKED;
            ctx->cfg->fullscreen = SendMessageW(ctx->chkFs, BM_GETCHECK, 0, 0) == BST_CHECKED;
            ctx->cfg->showOverlayText = SendMessageW(ctx->chkText, BM_GETCHECK, 0, 0) == BST_CHECKED;
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (ctx && ctx->font) DeleteObject(ctx->font);
        break;
    }
    return FALSE;
}

// ---------- Runtime Slideshow Player Window ----------
struct SlidePlayerState {
    HWND hwnd = nullptr;
    SlideshowConfig cfg;
    AppSettings settings;
    int index = 0;
    bool paused = false;
    AnimatedSequence seq;
    std::wstring currentFile;
    HFONT font = nullptr;

    void LoadCurrent() {
        if (cfg.files.empty()) return;
        index = std::clamp(index, 0, static_cast<int>(cfg.files.size()) - 1);
        currentFile = cfg.files[index];
        std::wstring err;
        CodecService::DecodeFile(currentFile, 0, 0, 0, seq, err);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void Next(int delta) {
        if (cfg.files.empty()) return;
        if (cfg.randomOrder && delta > 0) {
            static thread_local std::mt19937 rng{ std::random_device{}() };
            std::uniform_int_distribution<int> d(0, static_cast<int>(cfg.files.size()) - 1);
            index = d(rng);
        } else {
            int n = static_cast<int>(cfg.files.size());
            int nx = index + delta;
            if (nx >= n) {
                if (cfg.loop) nx = 0;
                else {
                    if (cfg.closeAfterLast) DestroyWindow(hwnd);
                    return;
                }
            } else if (nx < 0) {
                nx = cfg.loop ? (n - 1) : 0;
            }
            index = nx;
        }
        LoadCurrent();
    }

    void ArmTimer() {
        KillTimer(hwnd, 7301);
        if (!paused) {
            SetTimer(hwnd, 7301, static_cast<UINT>(std::clamp(cfg.intervalSec * 1000.0, 200.0, 3600000.0)), nullptr);
        }
    }
};

LRESULT CALLBACK SlidePlayerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<SlidePlayerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = static_cast<SlidePlayerState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;
        return TRUE;
    }
    case WM_CREATE:
        st->font = DpiLayout::CreateUiFont(DpiLayout::GetWindowDpi(hwnd), 11, true);
        st->index = st->cfg.startIndex;
        st->LoadCurrent();
        st->ArmTimer();
        return 0;
    case WM_TIMER:
        if (wParam == 7301 && st && !st->paused) {
            st->Next(+1);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(RGB(0, 0, 0));
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);

        if (st && st->seq.IsValid()) {
            const ImageBuffer& img = st->seq.frames[0];
            double scale = std::min(static_cast<double>(rc.right) / img.width,
                                    static_cast<double>(rc.bottom) / img.height);
            int dw = std::max(1, static_cast<int>(img.width * scale));
            int dh = std::max(1, static_cast<int>(img.height * scale));
            int ox = (rc.right - dw) / 2;
            int oy = (rc.bottom - dh) / 2;

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = static_cast<LONG>(img.width);
            bmi.bmiHeader.biHeight = -static_cast<LONG>(img.height);
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            SetStretchBltMode(hdc, HALFTONE);
            StretchDIBits(hdc, ox, oy, dw, dh, 0, 0, img.width, img.height,
                          img.Pixels(), &bmi, DIB_RGB_COLORS, SRCCOPY);

            if (st->cfg.showOverlayText) {
                std::wstring overlay = GetFileName(st->currentFile) + L"  (" +
                    std::to_wstring(st->index + 1) + L"/" + std::to_wstring(st->cfg.files.size()) + L")" +
                    (st->paused ? i18n::Tr(L" [Пауза]", L" [Paused]") : L"");
                HGDIOBJ old = SelectObject(hdc, st->font);
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB(255, 255, 255));
                RECT tr{ 16, 12, rc.right - 16, 48 };
                DrawTextW(hdc, overlay.c_str(), static_cast<int>(overlay.size()), &tr, DT_LEFT | DT_SINGLELINE);
                SelectObject(hdc, old);
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_KEYDOWN:
        if (!st) break;
        if (wParam == VK_ESCAPE || wParam == VK_RETURN) { DestroyWindow(hwnd); return 0; }
        if (wParam == VK_PAUSE || wParam == 'Q') {
            st->paused = !st->paused;
            st->ArmTimer();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_RIGHT || wParam == VK_SPACE) { st->Next(+1); return 0; }
        if (wParam == VK_LEFT || wParam == VK_BACK) { st->Next(-1); return 0; }
        if ((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000)) {
            if (wParam == VK_OEM_PERIOD) { st->cfg.intervalSec = std::min(3600.0, st->cfg.intervalSec + 0.5); st->ArmTimer(); }
            if (wParam == VK_OEM_COMMA)  { st->cfg.intervalSec = std::max(0.5, st->cfg.intervalSec - 0.5); st->ArmTimer(); }
        }
        return 0;
    case WM_LBUTTONDOWN: if (st) st->Next(-1); return 0;
    case WM_RBUTTONDOWN: if (st) st->Next(+1); return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 7301);
        if (st) {
            if (st->font) DeleteObject(st->font);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete st;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

bool ToolsApi::ShowSlideshowDialog(HWND parent, const std::wstring& /*initialFolder*/,
                                   const std::vector<std::wstring>& currentFiles,
                                   const AppSettings& settings,
                                   SlideshowConfig& outConfig) {
    outConfig.files = currentFiles;
    outConfig.intervalSec = settings.slideIntervalSec;
    outConfig.randomOrder = settings.slideRandom;
    outConfig.loop = settings.slideLoop;
    outConfig.fullscreen = true;
    outConfig.showOverlayText = true;

    SlideCfgCtx ctx{ &outConfig };
    SlideDlgTpl tpl;
    tpl.Build(355, 200, i18n::Tr(L"Слайд-шоу — PixPeek", L"Slideshow — PixPeek"));
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                                   SlideshowDlgProc, reinterpret_cast<LPARAM>(&ctx)) == IDOK &&
           !outConfig.files.empty();
}

void ToolsApi::RunSlideshowWindow(HWND parent, const SlideshowConfig& config,
                                  const AppSettings& settings) {
    if (config.files.empty()) return;
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = SlidePlayerProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PixPeekSlideshowPlayer";
        RegisterClassExW(&wc);
        reg = true;
    }

    auto* st = new SlidePlayerState();
    st->cfg = config;
    st->settings = settings;

    HMONITOR mon = MonitorFromWindow(parent ? parent : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);

    DWORD style = config.fullscreen ? (WS_POPUP | WS_VISIBLE) : (WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    int x = config.fullscreen ? mi.rcMonitor.left : CW_USEDEFAULT;
    int y = config.fullscreen ? mi.rcMonitor.top : CW_USEDEFAULT;
    int w = config.fullscreen ? (mi.rcMonitor.right - mi.rcMonitor.left) : 960;
    int h = config.fullscreen ? (mi.rcMonitor.bottom - mi.rcMonitor.top) : 640;

    HWND hw = CreateWindowExW(config.fullscreen ? WS_EX_TOPMOST : 0,
                              L"PixPeekSlideshowPlayer", i18n::Tr(L"Слайд-шоу — PixPeek", L"Slideshow — PixPeek"),
                              style, x, y, w, h, parent, nullptr, GetModuleHandleW(nullptr), st);
    if (hw) {
        SetForegroundWindow(hw);
        SetFocus(hw);
    } else {
        delete st;
    }
}

} // namespace pixpeek
