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
#include <commdlg.h>
#include <cstdio>
#include <mutex>
#include <shlobj.h>
#include <thread>
#include <vector>

namespace pixpeek {

namespace {

std::wstring ApplyRenamePattern(const std::wstring& pattern, const std::wstring& srcPath,
                                int counter, const std::wstring& search1, const std::wstring& replace1) {
    std::wstring stem = GetFileStem(srcPath);
    std::wstring res = pattern.empty() ? L"$N" : pattern;

    // Replace $N with original file stem
    size_t pos = 0;
    while ((pos = res.find(L"$N", pos)) != std::wstring::npos) {
        res.replace(pos, 2, stem);
        pos += stem.size();
    }

    // Replace runs of '#' with zero-padded counter
    pos = res.find(L'#');
    if (pos != std::wstring::npos) {
        size_t end = pos;
        while (end < res.size() && res[end] == L'#') ++end;
        size_t width = end - pos;
        wchar_t numBuf[32];
        swprintf_s(numBuf, L"%0*d", static_cast<int>(width), counter);
        res.replace(pos, width, numBuf);
    }

    if (!search1.empty()) {
        pos = 0;
        while ((pos = res.find(search1, pos)) != std::wstring::npos) {
            res.replace(pos, search1.size(), replace1);
            pos += replace1.size();
        }
    }
    return res;
}

bool ProcessSingleBatchFile(const BatchConfig& cfg, const std::wstring& srcPath, int counter,
                            std::wstring& outErr) {
    std::wstring dstDir = cfg.outputDir.empty() ? GetDirectoryName(srcPath) : cfg.outputDir;
    EnsureDirectoryExists(dstDir);

    std::wstring outStem = (cfg.mode == BatchConfig::Mode::Convert)
        ? GetFileStem(srcPath)
        : ApplyRenamePattern(cfg.renamePattern, srcPath, counter, cfg.search1, cfg.replace1);

    if (cfg.mode == BatchConfig::Mode::Rename) {
        std::wstring ext = GetExtensionLower(srcPath);
        std::wstring dstPath = JoinPath(dstDir, outStem + (ext.empty() ? L"" : (L"." + ext)));
        if (FileExists(dstPath) && !cfg.overwriteExisting && _wcsicmp(srcPath.c_str(), dstPath.c_str()) != 0) {
            outErr = L"Файл уже существует: " + dstPath;
            return false;
        }
        BOOL ok = cfg.deleteOriginals
            ? MoveFileExW(srcPath.c_str(), dstPath.c_str(), MOVEFILE_COPY_ALLOWED | (cfg.overwriteExisting ? MOVEFILE_REPLACE_EXISTING : 0))
            : CopyFileW(srcPath.c_str(), dstPath.c_str(), cfg.overwriteExisting ? FALSE : TRUE);
        if (!ok) {
            outErr = L"Ошибка переименования: " + srcPath;
            return false;
        }
        return true;
    }

    AnimatedSequence seq;
    if (!CodecService::DecodeFile(srcPath, 0, 0, 0, seq, outErr) || !seq.IsValid()) {
        return false;
    }
    ImageBuffer img = std::move(seq.frames[0]);

    if (cfg.useAdvanced) {
        if (cfg.hasCrop && cfg.cropW > 0 && cfg.cropH > 0) {
            ImageBuffer cropped;
            if (ImageOps::Crop(img, { cfg.cropX, cfg.cropY, cfg.cropW, cfg.cropH }, cropped)) {
                img = std::move(cropped);
            }
        }
        if (cfg.hasResize) {
            uint32_t nw = img.width, nh = img.height;
            if (cfg.resizeLong > 0) {
                if (img.width >= img.height) {
                    nw = static_cast<uint32_t>(cfg.resizeLong);
                    nh = std::max(1u, static_cast<uint32_t>(img.height * (static_cast<double>(nw) / img.width) + 0.5));
                } else {
                    nh = static_cast<uint32_t>(cfg.resizeLong);
                    nw = std::max(1u, static_cast<uint32_t>(img.width * (static_cast<double>(nh) / img.height) + 0.5));
                }
            } else if (cfg.resizeShort > 0) {
                if (img.width <= img.height) {
                    nw = static_cast<uint32_t>(cfg.resizeShort);
                    nh = std::max(1u, static_cast<uint32_t>(img.height * (static_cast<double>(nw) / img.width) + 0.5));
                } else {
                    nh = static_cast<uint32_t>(cfg.resizeShort);
                    nw = std::max(1u, static_cast<uint32_t>(img.width * (static_cast<double>(nh) / img.height) + 0.5));
                }
            } else if (cfg.resizeW > 0 || cfg.resizeH > 0) {
                if (cfg.preserveAspect) {
                    if (cfg.resizeW > 0 && cfg.resizeH > 0) {
                        double sc = std::min(static_cast<double>(cfg.resizeW) / img.width,
                                             static_cast<double>(cfg.resizeH) / img.height);
                        nw = std::max(1u, static_cast<uint32_t>(img.width * sc + 0.5));
                        nh = std::max(1u, static_cast<uint32_t>(img.height * sc + 0.5));
                    } else if (cfg.resizeW > 0) {
                        nw = static_cast<uint32_t>(cfg.resizeW);
                        nh = std::max(1u, static_cast<uint32_t>(img.height * (static_cast<double>(nw) / img.width) + 0.5));
                    } else {
                        nh = static_cast<uint32_t>(cfg.resizeH);
                        nw = std::max(1u, static_cast<uint32_t>(img.width * (static_cast<double>(nh) / img.height) + 0.5));
                    }
                } else {
                    nw = cfg.resizeW > 0 ? static_cast<uint32_t>(cfg.resizeW) : img.width;
                    nh = cfg.resizeH > 0 ? static_cast<uint32_t>(cfg.resizeH) : img.height;
                }
            }
            if (nw != img.width || nh != img.height) {
                ImageBuffer resized;
                if (ImageOps::Resize(img, nw, nh, cfg.resample ? ResampleFilter::Lanczos : ResampleFilter::Nearest, resized)) {
                    img = std::move(resized);
                }
            }
        }
        if (cfg.rotateRight) { ImageBuffer r; if (ImageOps::Rotate90CW(img, r)) img = std::move(r); }
        if (cfg.rotateLeft)  { ImageBuffer r; if (ImageOps::Rotate90CCW(img, r)) img = std::move(r); }
        if (cfg.flipH) ImageOps::FlipHorizontal(img);
        if (cfg.flipV) ImageOps::FlipVertical(img);
        if (cfg.grayscale) ImageOps::ToGrayscale(img);
        if (cfg.invert) ImageOps::InvertColors(img);
        if (cfg.autoAdjust) ImageOps::AutoAdjustColors(img);
        if (cfg.sharpen > 0) ImageOps::Sharpen(img, cfg.sharpen);
        if (cfg.colorParams.brightness != 0 || cfg.colorParams.contrast != 0 ||
            std::abs(cfg.colorParams.gamma - 1.0) > 1e-3 || cfg.colorParams.saturation != 0) {
            ImageOps::ApplyColorAdjust(img, cfg.colorParams);
        }
    }

    std::wstring ext = ToLower(cfg.outputExt);
    if (!ext.empty() && ext[0] == L'.') ext.erase(ext.begin());
    if (ext.empty()) ext = L"jpg";

    std::wstring dstPath = JoinPath(dstDir, outStem + L"." + ext);
    if (FileExists(dstPath) && !cfg.overwriteExisting && _wcsicmp(srcPath.c_str(), dstPath.c_str()) != 0) {
        outErr = L"Файл уже существует: " + dstPath;
        return false;
    }

    EncodeOptions eopts;
    eopts.jpegQuality = cfg.jpegQuality;
    eopts.pngCompression = cfg.pngCompression;
    eopts.webpQuality = cfg.webpQuality;

    ImageFormat fmt = CodecService::FormatFromExtension(ext);
    if (fmt == ImageFormat::Unknown) fmt = ImageFormat::Jpeg;
    if (!CodecService::EncodeFile(dstPath, fmt, img, eopts, outErr)) {
        return false;
    }
    if (cfg.deleteOriginals && _wcsicmp(srcPath.c_str(), dstPath.c_str()) != 0) {
        DeleteFileW(srcPath.c_str());
    }
    return true;
}

struct BatchDlgTpl {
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

HWND AddBatchCtrl(HWND dlg, const wchar_t* cls, const wchar_t* text, DWORD style,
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

std::wstring GetBatchText(HWND hw) {
    int n = GetWindowTextLengthW(hw);
    std::wstring s(n, L'\0');
    if (n > 0) GetWindowTextW(hw, &s[0], n + 1);
    return s;
}

struct BatchDlgCtx {
    BatchConfig cfg;
    bool darkMode = true;
    ui26::StudioDialogTheme theme;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    RECT card1Rc{}, card2Rc{};

    HWND lbFiles = nullptr;
    HWND cbMode = nullptr;
    HWND cbFmt = nullptr;
    int modeIdx = 0;
    int fmtIdx = 0;
    std::vector<std::wstring> modeItems;
    std::vector<std::wstring> fmtItems;

    HWND edOutDir = nullptr;
    HWND edPattern = nullptr;
    HWND edResizeW = nullptr;
    HWND edResizeH = nullptr;
    HWND chkGray = nullptr;
    HWND chkRotR = nullptr;
    HWND chkOverwrite = nullptr;
    bool grayChecked = false;
    bool rotRChecked = false;
    bool overwriteChecked = true;
    HWND lblStatus = nullptr;
    HWND lblPatternHint = nullptr;
};

INT_PTR CALLBACK BatchDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<BatchDlgCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<BatchDlgCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        UINT dpi = DpiLayout::GetWindowDpi(dlg);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

        ctx->theme.Init(ctx->darkMode);
        ctx->font = DpiLayout::CreateUiFont(dpi, 9, false);
        ctx->fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
        DpiLayout::SetImmersiveDarkMode(dlg, ctx->darkMode);
        ui26::ApplyPixPeekWindowIcon(dlg);

        int dlgW = S(616), dlgH = S(448);
        RECT wr{ 0, 0, dlgW, dlgH };
        AdjustWindowRectEx(&wr, static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                           static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        RECT pr{};
        HWND par = GetParent(dlg);
        if (par && GetWindowRect(par, &pr)) {
            SetWindowPos(dlg, nullptr, pr.left + (pr.right - pr.left - ww) / 2,
                         pr.top + (pr.bottom - pr.top - wh) / 2, ww, wh, SWP_NOZORDER);
        } else {
            SetWindowPos(dlg, nullptr, 0, 0, ww, wh, SWP_NOMOVE | SWP_NOZORDER);
        }

        ctx->card1Rc = { S(14), S(12), S(602), S(238) };
        ctx->card2Rc = { S(14), S(250), S(602), S(392) };

        HFONT f = ctx->font;
        auto addBtn = [&](const wchar_t* text, int x, int y, int w, int h, int id) {
            HWND b = AddBatchCtrl(dlg, L"Button", text, BS_OWNERDRAW | WS_TABSTOP, x, y, w, h, id, f);
            ui26::AttachStudioHover(b);
            return b;
        };

        ctx->modeItems = {
            i18n::Tr(L"Пакетное преобразование",          L"Batch Convert"),
            i18n::Tr(L"Пакетное переименование",          L"Batch Rename"),
            i18n::Tr(L"Преобразование + переименование",  L"Convert + Rename")
        };
        ctx->fmtItems = {
            L"jpg", L"png", L"webp", L"bmp", L"ecw", L"emf", L"gif", L"ico",
            L"jls", L"jp2", L"jxl", L"pcx", L"pbm", L"pdf", L"pgm",
            L"ppm", L"qoi", L"raw", L"tga", L"tif"
        };

        AddBatchCtrl(dlg, L"Static", i18n::Tr(L"Режим:", L"Mode:"), SS_LEFT, 28, 53, 62, 18, 0, f);
        ctx->cbMode = addBtn(ctx->modeItems[0].c_str(), 94, 48, 314, 26, 7401);

        AddBatchCtrl(dlg, L"Static", i18n::Tr(L"Формат:", L"Format:"), SS_LEFT, 422, 53, 58, 18, 0, f);
        ctx->cbFmt = addBtn(ctx->fmtItems[0].c_str(), 486, 48, 102, 26, 7402);

        ctx->lbFiles = AddBatchCtrl(dlg, L"ListBox", nullptr,
                                    LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_VSCROLL,
                                    33, 86, 424, 132, 7403, f);
        SendMessageW(ctx->lbFiles, LB_SETITEMHEIGHT, 0, S(22));
        for (const auto& p : ctx->cfg.inputFiles) {
            SendMessageW(ctx->lbFiles, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p.c_str()));
        }
        ui26::ApplyChildExplorerTheme(ctx->lbFiles, ctx->darkMode);
        ui26::AttachStudioInputFocus(ctx->lbFiles);

        addBtn(i18n::Tr(L"Добавить...", L"Add..."),  472, 83,  116, 28, 7404);
        addBtn(i18n::Tr(L"Удалить",     L"Remove"),  472, 119, 116, 28, 7405);
        addBtn(i18n::Tr(L"Очистить",    L"Clear"),   472, 155, 116, 28, 7406);

        // Card 2: Output & Transforms (borderless Edits wrapped in crisp rounded Studio frames!)
        AddBatchCtrl(dlg, L"Static", i18n::Tr(L"Папка вывода:", L"Output folder:"), SS_LEFT, 28, 291, 108, 18, 0, f);
        ctx->edOutDir = AddBatchCtrl(dlg, L"Edit", ctx->cfg.outputDir.c_str(), ES_AUTOHSCROLL | WS_TABSTOP,
                                     147, 291, 334, 18, 7407, f);
        ui26::AttachStudioInputFocus(ctx->edOutDir);
        addBtn(i18n::Tr(L"Обзор...", L"Browse..."), 494, 287, 94, 26, 7408);

        AddBatchCtrl(dlg, L"Static", i18n::Tr(L"Шаблон имени:", L"Name pattern:"), SS_LEFT, 28, 324, 108, 18, 0, f);
        ctx->edPattern = AddBatchCtrl(dlg, L"Edit", ctx->cfg.renamePattern.c_str(), ES_AUTOHSCROLL | WS_TABSTOP,
                                      147, 324, 170, 18, 7409, f);
        ui26::AttachStudioInputFocus(ctx->edPattern);
        ctx->lblPatternHint = AddBatchCtrl(dlg, L"Static", i18n::Tr(L"($N — имя, ### — номер)", L"($N — name, ### — number)"), SS_LEFT, 332, 324, 240, 18, 0, f);

        AddBatchCtrl(dlg, L"Static", i18n::Tr(L"Ресайз (Ш × В):", L"Resize (W × H):"), SS_LEFT, 28, 357, 108, 18, 0, f);
        ctx->edResizeW = AddBatchCtrl(dlg, L"Edit", L"0", ES_NUMBER | ES_RIGHT | WS_TABSTOP, 147, 357, 52, 18, 7410, f);
        ctx->edResizeH = AddBatchCtrl(dlg, L"Edit", L"0", ES_NUMBER | ES_RIGHT | WS_TABSTOP, 217, 357, 52, 18, 7411, f);
        ui26::AttachStudioInputFocus(ctx->edResizeW);
        ui26::AttachStudioInputFocus(ctx->edResizeH);

        ctx->chkGray = addBtn(i18n::Tr(L"Ч/Б",         L"Gray"),       288, 355, 62,  22, 7412);
        ctx->chkRotR = addBtn(i18n::Tr(L"Поворот 90°", L"Rotate 90°"), 358, 355, 114, 22, 7413);
        ctx->chkOverwrite = addBtn(i18n::Tr(L"Перезапись", L"Overwrite"), 478, 355, 110, 22, 7414);

        ctx->lblStatus = AddBatchCtrl(dlg, L"Static", i18n::Tr(L"Готово.", L"Ready."), SS_LEFT | SS_ENDELLIPSIS, 16, 408, 370, 20, 7415, f);
        addBtn(i18n::Tr(L"Старт",   L"Start"), 396, 404, 100, 30, IDOK);
        addBtn(i18n::Tr(L"Закрыть", L"Close"), 502, 404, 100, 30, IDCANCEL);
        return TRUE;
    }
    case WM_ERASEBKGND:
        if (ctx) {
            RECT rc{}; GetClientRect(dlg, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, ctx->theme.bgBrush);
            return TRUE;
        }
        break;
    case WM_PAINT:
        if (ctx) {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(dlg, &ps);
            UINT dpi = DpiLayout::GetWindowDpi(dlg);
            ui26::DrawStudioCard(hdc, ctx->card1Rc.left, ctx->card1Rc.top,
                                 ctx->card1Rc.right - ctx->card1Rc.left, ctx->card1Rc.bottom - ctx->card1Rc.top,
                                 i18n::Tr(L"Режим, формат и входные файлы", L"Mode, Format & Input Files"), ctx->theme.pal, ctx->fontBold, dpi);
            ui26::DrawStudioCard(hdc, ctx->card2Rc.left, ctx->card2Rc.top,
                                 ctx->card2Rc.right - ctx->card2Rc.left, ctx->card2Rc.bottom - ctx->card2Rc.top,
                                 i18n::Tr(L"Вывод, переименование и обработка", L"Output, Rename & Processing"), ctx->theme.pal, ctx->fontBold, dpi);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->lbFiles,   ctx->theme.pal, dpi, ctx->theme.pal.popupBg);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->edOutDir,  ctx->theme.pal, dpi, ctx->theme.pal.popupBg);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->edPattern, ctx->theme.pal, dpi, ctx->theme.pal.popupBg);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->edResizeW, ctx->theme.pal, dpi, ctx->theme.pal.popupBg);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->edResizeH, ctx->theme.pal, dpi, ctx->theme.pal.popupBg);
            EndPaint(dlg, &ps);
            return TRUE;
        }
        break;
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORBTN:
        if (ctx) {
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            HDC hdc = reinterpret_cast<HDC>(wParam);
            if (ctrl == ctx->lblStatus && msg == WM_CTLCOLORSTATIC) {
                SetTextColor(hdc, ui26::ArgbToColorRef(ctx->theme.pal.textSecondary));
                SetBkMode(hdc, TRANSPARENT);
                return reinterpret_cast<INT_PTR>(ctx->theme.bgBrush);
            }
            if (ctrl == ctx->lblPatternHint && msg == WM_CTLCOLORSTATIC) {
                SetTextColor(hdc, ui26::ArgbToColorRef(ctx->theme.pal.textMuted));
                SetBkMode(hdc, TRANSPARENT);
                return reinterpret_cast<INT_PTR>(ctx->theme.cardBrush);
            }
            return ctx->theme.HandleCtlColor(msg, hdc, ctrl != ctx->lblStatus);
        }
        break;
    case WM_DRAWITEM:
        if (ctx) {
            auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            if (dis->CtlType == ODT_LISTBOX && dis->CtlID == 7403) {
                ui26::DrawStudioListBoxItem(dis, ctx->theme.pal, ctx->font);
                return TRUE;
            }
            if (dis->CtlID == 7401 || dis->CtlID == 7402) {
                ui26::DrawStudioOwnerDropdown(dis, ctx->theme.pal, ctx->font, ctx->theme.pal.popupBg);
                return TRUE;
            }
            if (dis->CtlID == 7412 || dis->CtlID == 7413 || dis->CtlID == 7414) {
                bool on = (dis->CtlID == 7412) ? ctx->grayChecked : (dis->CtlID == 7413 ? ctx->rotRChecked : ctx->overwriteChecked);
                ui26::DrawStudioOwnerCheckbox(dis, ctx->theme.pal, on, ctx->font, ctx->theme.pal.popupBg);
                return TRUE;
            }
            bool primary = (dis->CtlID == IDOK);
            bool inCard = (dis->CtlID >= 7404 && dis->CtlID <= 7408);
            ui26::DrawStudioOwnerButton(dis, ctx->theme.pal, primary, ctx->font, ctx->fontBold,
                                        inCard ? ctx->theme.pal.popupBg : ctx->theme.pal.toolbarBg);
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (!ctx) break;
        switch (LOWORD(wParam)) {
        case 7401: ui26::ShowStudioSelectPopup(dlg, ctx->cbMode, ctx->modeItems, ctx->modeIdx, ctx->darkMode); return TRUE;
        case 7402: ui26::ShowStudioSelectPopup(dlg, ctx->cbFmt,  ctx->fmtItems,  ctx->fmtIdx,  ctx->darkMode); return TRUE;
        case 7412: ctx->grayChecked = !ctx->grayChecked; InvalidateRect(ctx->chkGray, nullptr, FALSE); return TRUE;
        case 7413: ctx->rotRChecked = !ctx->rotRChecked; InvalidateRect(ctx->chkRotR, nullptr, FALSE); return TRUE;
        case 7414: ctx->overwriteChecked = !ctx->overwriteChecked; InvalidateRect(ctx->chkOverwrite, nullptr, FALSE); return TRUE;
        case 7404: {
            wchar_t buf[MAX_PATH * 4]{};
            OPENFILENAMEW ofn{ sizeof(ofn) };
            ofn.hwndOwner = dlg;
            ofn.lpstrFilter = L"Изображения\0*.jpg;*.jpeg;*.png;*.bmp;*.ecw;*.emf;*.gif;*.ico;*.webp;*.tif;*.tiff;*.avif;*.heic;*.svg;*.jxl;*.jp2;*.j2k;*.jls;*.qoi;*.tga;*.pcx;*.pbm;*.pgm;*.ppm;*.pdf;*.raw;*.dng\0Все файлы\0*.*\0\0";
            ofn.lpstrFile = buf;
            ofn.nMaxFile = static_cast<DWORD>(std::size(buf));
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_EXPLORER;
            if (GetOpenFileNameW(&ofn)) {
                ctx->cfg.inputFiles.emplace_back(buf);
                SendMessageW(ctx->lbFiles, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(buf));
            }
            return TRUE;
        }
        case 7405: {
            int sel = static_cast<int>(SendMessageW(ctx->lbFiles, LB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < static_cast<int>(ctx->cfg.inputFiles.size())) {
                ctx->cfg.inputFiles.erase(ctx->cfg.inputFiles.begin() + sel);
                SendMessageW(ctx->lbFiles, LB_DELETESTRING, sel, 0);
            }
            return TRUE;
        }
        case 7406:
            ctx->cfg.inputFiles.clear();
            SendMessageW(ctx->lbFiles, LB_RESETCONTENT, 0, 0);
            return TRUE;
        case 7408: {
            IFileOpenDialog* pfd = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd))) && pfd) {
                DWORD o = 0; pfd->GetOptions(&o);
                pfd->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
                if (SUCCEEDED(pfd->Show(dlg))) {
                    IShellItem* psi = nullptr;
                    if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                        PWSTR psz = nullptr;
                        if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                            SetWindowTextW(ctx->edOutDir, psz);
                            CoTaskMemFree(psz);
                        }
                        psi->Release();
                    }
                }
                pfd->Release();
            }
            return TRUE;
        }
        case IDOK: {
            ctx->cfg.mode = static_cast<BatchConfig::Mode>(std::clamp(ctx->modeIdx, 0, 2));
            int fi = std::clamp(ctx->fmtIdx, 0, static_cast<int>(ctx->fmtItems.size()) - 1);
            ctx->cfg.outputExt = ctx->fmtItems[static_cast<size_t>(fi)];
            ctx->cfg.outputDir = GetBatchText(ctx->edOutDir);
            ctx->cfg.renamePattern = GetBatchText(ctx->edPattern);
            try { ctx->cfg.resizeW = std::stoi(GetBatchText(ctx->edResizeW)); } catch (...) { ctx->cfg.resizeW = 0; }
            try { ctx->cfg.resizeH = std::stoi(GetBatchText(ctx->edResizeH)); } catch (...) { ctx->cfg.resizeH = 0; }
            ctx->cfg.hasResize = (ctx->cfg.resizeW > 0 || ctx->cfg.resizeH > 0);
            ctx->cfg.grayscale = ctx->grayChecked;
            ctx->cfg.rotateRight = ctx->rotRChecked;
            ctx->cfg.overwriteExisting = ctx->overwriteChecked;
            ctx->cfg.useAdvanced = ctx->cfg.hasResize || ctx->cfg.grayscale || ctx->cfg.rotateRight;

            SetWindowTextW(ctx->lblStatus, i18n::Tr(L"Обработка...", L"Processing..."));
            BatchReport rep = ToolsApi::RunBatchJob(ctx->cfg);
            std::wstring summary = std::wstring(i18n::Tr(L"Готово: ", L"Done: ")) + std::to_wstring(rep.succeeded) +
                                   i18n::Tr(L" из ", L" of ") + std::to_wstring(rep.total) +
                                   i18n::Tr(L" (ошибок: ", L" (errors: ") + std::to_wstring(rep.failed) + L")";
            SetWindowTextW(ctx->lblStatus, summary.c_str());
            MessageBoxW(dlg, summary.c_str(), i18n::Tr(L"Пакетная обработка — PixPeek", L"Batch Processing — PixPeek"), MB_OK | MB_ICONINFORMATION);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (ctx) {
            if (ctx->font) DeleteObject(ctx->font);
            if (ctx->fontBold) DeleteObject(ctx->fontBold);
            ctx->theme.Destroy();
        }
        break;
    }
    return FALSE;
}

} // namespace

BatchReport ToolsApi::RunBatchJob(const BatchConfig& config,
                                  std::function<void(int done, int total, const std::wstring& cur)> progressCb) {
    BatchReport rep;
    rep.total = static_cast<int>(config.inputFiles.size());
    if (rep.total == 0) return rep;

    int hw = static_cast<int>(std::thread::hardware_concurrency());
    int threads = config.maxThreads > 0 ? config.maxThreads : std::max(1, hw - 1);
    threads = std::min(threads, rep.total);

    std::atomic<int> nextIdx{ 0 };
    std::atomic<int> doneCount{ 0 };
    std::mutex repMutex;

    auto workerFn = [&]() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (;;) {
            int i = nextIdx.fetch_add(1);
            if (i >= rep.total) break;
            std::wstring err;
            int counter = config.renameStart + i * config.renameIncrement;
            bool ok = ProcessSingleBatchFile(config, config.inputFiles[i], counter, err);
            int curDone = doneCount.fetch_add(1) + 1;
            {
                std::lock_guard<std::mutex> lk(repMutex);
                if (ok) ++rep.succeeded;
                else {
                    ++rep.failed;
                    if (!err.empty()) rep.errors.push_back(err);
                }
                if (progressCb) progressCb(curDone, rep.total, config.inputFiles[i]);
            }
        }
        CoUninitialize();
    };

    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) pool.emplace_back(workerFn);
    for (auto& th : pool) if (th.joinable()) th.join();
    return rep;
}

void ToolsApi::ShowBatchDialog(HWND parent, const std::vector<std::wstring>& initialFiles,
                               const AppSettings& settings) {
    BatchDlgCtx ctx;
    ctx.darkMode = settings.darkMode;
    ctx.cfg.inputFiles = initialFiles;
    ctx.cfg.jpegQuality = settings.jpegQuality;
    ctx.cfg.pngCompression = settings.pngCompression;
    ctx.cfg.webpQuality = settings.webpQuality;
    if (!initialFiles.empty()) {
        ctx.cfg.outputDir = JoinPath(GetDirectoryName(initialFiles[0]), L"PixPeek_Out");
    }

    BatchDlgTpl tpl;
    tpl.Build(372, 222, i18n::Tr(L"Пакетная обработка — PixPeek", L"Batch Convert & Rename — PixPeek"));
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                            BatchDlgProc, reinterpret_cast<LPARAM>(&ctx));
}

int ToolsApi::RunHeadlessBatchFromCli(const CliOptions& opts) {
    if (opts.inputPath.empty() || opts.convertTarget.empty()) return 1;

    std::vector<std::wstring> inputs;
    if (opts.inputPath.find(L'*') != std::wstring::npos || opts.inputPath.find(L'?') != std::wstring::npos) {
        std::wstring dir = GetDirectoryName(opts.inputPath);
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(opts.inputPath.c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    inputs.push_back(JoinPath(dir, fd.cFileName));
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    } else if (FileExists(opts.inputPath)) {
        inputs.push_back(opts.inputPath);
    }
    for (const auto& ef : opts.extraFiles) {
        if (FileExists(ef)) inputs.push_back(ef);
    }
    if (inputs.empty()) return 1;

    BatchConfig cfg;
    cfg.inputFiles = std::move(inputs);
    cfg.outputDir = GetDirectoryName(opts.convertTarget);
    cfg.outputExt = GetExtensionLower(opts.convertTarget);
    std::wstring targetStem = GetFileStem(opts.convertTarget);
    if (targetStem.find(L"$N") != std::wstring::npos || targetStem.find(L'#') != std::wstring::npos) {
        cfg.mode = BatchConfig::Mode::ConvertAndRename;
        cfg.renamePattern = targetStem;
    } else if (cfg.inputFiles.size() == 1) {
        cfg.mode = BatchConfig::Mode::ConvertAndRename;
        cfg.renamePattern = targetStem;
    } else {
        cfg.mode = BatchConfig::Mode::Convert;
    }

    cfg.overwriteExisting = true;
    cfg.hasCrop = opts.hasCrop;
    cfg.cropX = opts.cropX; cfg.cropY = opts.cropY; cfg.cropW = opts.cropW; cfg.cropH = opts.cropH;
    cfg.hasResize = opts.hasResize;
    cfg.resizeW = opts.resizeW; cfg.resizeH = opts.resizeH;
    cfg.resizeLong = opts.resizeLong; cfg.resizeShort = opts.resizeShort;
    cfg.resample = opts.resample;
    cfg.preserveAspect = opts.aspectRatio;
    cfg.rotateRight = opts.rotateRight;
    cfg.rotateLeft = opts.rotateLeft;
    cfg.flipH = opts.hFlip;
    cfg.flipV = opts.vFlip;
    cfg.grayscale = opts.grayscale;
    cfg.invert = opts.invert;
    if (opts.jpgQuality > 0) cfg.jpegQuality = opts.jpgQuality;
    cfg.sharpen = opts.sharpen;
    cfg.colorParams.brightness = opts.brightness;
    cfg.colorParams.contrast = opts.contrast;
    if (opts.gamma > 0.05) cfg.colorParams.gamma = opts.gamma;
    cfg.useAdvanced = cfg.hasCrop || cfg.hasResize || cfg.rotateRight || cfg.rotateLeft ||
                      cfg.flipH || cfg.flipV || cfg.grayscale || cfg.invert ||
                      cfg.sharpen > 0 || cfg.colorParams.brightness != 0 ||
                      cfg.colorParams.contrast != 0 || std::abs(cfg.colorParams.gamma - 1.0) > 1e-3;

    BatchReport rep = RunBatchJob(cfg);
    return (rep.failed == 0 && rep.succeeded > 0) ? 0 : 2;
}

} // namespace pixpeek
