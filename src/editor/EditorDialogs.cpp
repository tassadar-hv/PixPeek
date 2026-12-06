#include "CodecService.h"
#include "DpiLayout.h"
#include "EditorApi.h"
#include "UiLang.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <commctrl.h>
#include <commdlg.h>
#include <cstdio>
#include <cstring>
#include <shlobj.h>
#include <vector>

namespace pixpeek {

namespace {

struct DlgTpl {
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
        dt.cx = cx;
        dt.cy = cy;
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

HWND MakeCtrl(HWND dlg, const wchar_t* cls, const wchar_t* text, DWORD style,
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

std::wstring ReadCtrl(HWND hw) {
    int n = GetWindowTextLengthW(hw);
    std::wstring s(n, L'\0');
    if (n > 0) GetWindowTextW(hw, &s[0], n + 1);
    return s;
}

int ParseIntSafe(HWND hw, int def) {
    try { return std::stoi(ReadCtrl(hw)); } catch (...) { return def; }
}

double ParseDoubleSafe(HWND hw, double def) {
    try { return std::stod(ReadCtrl(hw)); } catch (...) { return def; }
}

bool PickColor(HWND owner, uint32_t& inOutRgb) {
    static COLORREF custom[16]{};
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = owner;
    cc.lpCustColors = custom;
    cc.rgbResult = RGB((inOutRgb >> 16) & 0xFF, (inOutRgb >> 8) & 0xFF, inOutRgb & 0xFF);
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        inOutRgb = (static_cast<uint32_t>(GetRValue(cc.rgbResult)) << 16) |
                   (static_cast<uint32_t>(GetGValue(cc.rgbResult)) << 8) |
                   static_cast<uint32_t>(GetBValue(cc.rgbResult));
        return true;
    }
    return false;
}

// ---------- Resize Dialog ----------
struct ResizeCtx {
    uint32_t origW, origH;
    uint32_t outW, outH;
    ResampleFilter filter;
    bool updating = false;
    HFONT font = nullptr;
    HWND edW = nullptr, edH = nullptr, chkAspect = nullptr, cbFilter = nullptr;
};

INT_PTR CALLBACK ResizeDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ResizeCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<ResizeCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        ctx->font = DpiLayout::CreateUiFont(DpiLayout::GetWindowDpi(dlg));
        HFONT f = ctx->font;

        std::wstring origLbl = std::wstring(i18n::Tr(L"Текущий размер: ", L"Current size: ")) + std::to_wstring(ctx->origW) + L" × " + std::to_wstring(ctx->origH) + L" px";
        MakeCtrl(dlg, L"Static", origLbl.c_str(), SS_LEFT, 12, 10, 320, 18, 0, f);
        MakeCtrl(dlg, L"Static", i18n::Tr(L"Ширина (px):", L"Width (px):"), SS_LEFT, 12, 36, 100, 18, 0, f);
        ctx->edW = MakeCtrl(dlg, L"Edit", std::to_wstring(ctx->outW).c_str(), ES_NUMBER | WS_BORDER | WS_TABSTOP, 120, 33, 90, 22, 6001, f);
        MakeCtrl(dlg, L"Static", i18n::Tr(L"Высота (px):", L"Height (px):"), SS_LEFT, 12, 64, 100, 18, 0, f);
        ctx->edH = MakeCtrl(dlg, L"Edit", std::to_wstring(ctx->outH).c_str(), ES_NUMBER | WS_BORDER | WS_TABSTOP, 120, 61, 90, 22, 6002, f);

        ctx->chkAspect = MakeCtrl(dlg, L"Button", i18n::Tr(L"Сохранять пропорции", L"Preserve aspect ratio"), BS_AUTOCHECKBOX | WS_TABSTOP, 12, 92, 220, 20, 6003, f);
        SendMessageW(ctx->chkAspect, BM_SETCHECK, BST_CHECKED, 0);

        MakeCtrl(dlg, L"Static", i18n::Tr(L"Фильтр:", L"Filter:"), SS_LEFT, 12, 120, 130, 18, 0, f);
        ctx->cbFilter = MakeCtrl(dlg, L"ComboBox", nullptr, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 148, 117, 185, 160, 6004, f);
        const wchar_t* filters[] = {
            i18n::Tr(L"Ближайший сосед", L"Nearest Neighbor"),
            i18n::Tr(L"Билинейный",      L"Bilinear"),
            L"Hermite",
            i18n::Tr(L"Треугольный",     L"Triangle"),
            L"Mitchell", L"Bell", L"B-Spline", L"Lanczos"
        };
        for (const auto* s : filters) SendMessageW(ctx->cbFilter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        SendMessageW(ctx->cbFilter, CB_SETCURSEL, static_cast<int>(ctx->filter), 0);

        MakeCtrl(dlg, L"Button", i18n::Tr(L"Применить", L"Apply"),  BS_DEFPUSHBUTTON | WS_TABSTOP, 145, 152, 90, 26, IDOK, f);
        MakeCtrl(dlg, L"Button", i18n::Tr(L"Отмена",    L"Cancel"), BS_PUSHBUTTON | WS_TABSTOP,    243, 152, 90, 26, IDCANCEL, f);
        DpiLayout::LayoutRussianDialog(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        if (!ctx) break;
        if (HIWORD(wParam) == EN_CHANGE && !ctx->updating &&
            SendMessageW(ctx->chkAspect, BM_GETCHECK, 0, 0) == BST_CHECKED) {
            ctx->updating = true;
            if (LOWORD(wParam) == 6001) {
                int w = ParseIntSafe(ctx->edW, 0);
                if (w > 0 && ctx->origW > 0) {
                    int h = std::max(1, static_cast<int>(static_cast<double>(w) * ctx->origH / ctx->origW + 0.5));
                    SetWindowTextW(ctx->edH, std::to_wstring(h).c_str());
                }
            } else if (LOWORD(wParam) == 6002) {
                int h = ParseIntSafe(ctx->edH, 0);
                if (h > 0 && ctx->origH > 0) {
                    int w = std::max(1, static_cast<int>(static_cast<double>(h) * ctx->origW / ctx->origH + 0.5));
                    SetWindowTextW(ctx->edW, std::to_wstring(w).c_str());
                }
            }
            ctx->updating = false;
        }
        if (LOWORD(wParam) == IDOK) {
            ctx->outW = static_cast<uint32_t>(std::clamp(ParseIntSafe(ctx->edW, static_cast<int>(ctx->origW)), 1, 32768));
            ctx->outH = static_cast<uint32_t>(std::clamp(ParseIntSafe(ctx->edH, static_cast<int>(ctx->origH)), 1, 32768));
            ctx->filter = static_cast<ResampleFilter>(std::clamp<int>(static_cast<int>(SendMessageW(ctx->cbFilter, CB_GETCURSEL, 0, 0)), 0, 7));
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) { EndDialog(dlg, IDCANCEL); return TRUE; }
        break;
    case WM_DESTROY:
        if (ctx && ctx->font) DeleteObject(ctx->font);
        break;
    }
    return FALSE;
}

// ---------- Color Corrections Dialog ----------
struct ColorCtx {
    ColorAdjustParams* params;
    std::function<void(const ColorAdjustParams&)> onPreview;
    HFONT font = nullptr;
    HWND sliders[7]{};
    HWND labels[7]{};
};

INT_PTR CALLBACK ColorDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ColorCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    auto updateFromSliders = [&]() {
        if (!ctx) return;
        ctx->params->brightness = static_cast<int>(SendMessageW(ctx->sliders[0], TBM_GETPOS, 0, 0));
        ctx->params->contrast = static_cast<int>(SendMessageW(ctx->sliders[1], TBM_GETPOS, 0, 0));
        ctx->params->gamma = SendMessageW(ctx->sliders[2], TBM_GETPOS, 0, 0) / 100.0;
        ctx->params->saturation = static_cast<int>(SendMessageW(ctx->sliders[3], TBM_GETPOS, 0, 0));
        ctx->params->red = static_cast<int>(SendMessageW(ctx->sliders[4], TBM_GETPOS, 0, 0));
        ctx->params->green = static_cast<int>(SendMessageW(ctx->sliders[5], TBM_GETPOS, 0, 0));
        ctx->params->blue = static_cast<int>(SendMessageW(ctx->sliders[6], TBM_GETPOS, 0, 0));

        wchar_t b[32];
        SetWindowTextW(ctx->labels[0], std::to_wstring(ctx->params->brightness).c_str());
        SetWindowTextW(ctx->labels[1], std::to_wstring(ctx->params->contrast).c_str());
        swprintf_s(b, L"%.2f", ctx->params->gamma);
        SetWindowTextW(ctx->labels[2], b);
        SetWindowTextW(ctx->labels[3], std::to_wstring(ctx->params->saturation).c_str());
        SetWindowTextW(ctx->labels[4], std::to_wstring(ctx->params->red).c_str());
        SetWindowTextW(ctx->labels[5], std::to_wstring(ctx->params->green).c_str());
        SetWindowTextW(ctx->labels[6], std::to_wstring(ctx->params->blue).c_str());
        if (ctx->onPreview) ctx->onPreview(*ctx->params);
    };

    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<ColorCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        ctx->font = DpiLayout::CreateUiFont(DpiLayout::GetWindowDpi(dlg));
        HFONT f = ctx->font;

        struct RowSpec { const wchar_t* name; int lo, hi, cur; };
        const RowSpec rows[7] = {
            { i18n::Tr(L"Яркость:",       L"Brightness:"), -150, 150, ctx->params->brightness },
            { i18n::Tr(L"Контрастность:", L"Contrast:"),   -100, 100, ctx->params->contrast },
            { i18n::Tr(L"Гамма:",         L"Gamma:"),        20, 300, static_cast<int>(ctx->params->gamma * 100.0 + 0.5) },
            { i18n::Tr(L"Насыщенность:",  L"Saturation:"), -128, 128, ctx->params->saturation },
            { i18n::Tr(L"Красный (R):",   L"Red (R):"),    -150, 150, ctx->params->red },
            { i18n::Tr(L"Зелёный (G):",   L"Green (G):"),  -150, 150, ctx->params->green },
            { i18n::Tr(L"Синий (B):",     L"Blue (B):"),   -150, 150, ctx->params->blue }
        };
        for (int i = 0; i < 7; ++i) {
            int y = 12 + i * 30;
            MakeCtrl(dlg, L"Static", rows[i].name, SS_LEFT, 12, y + 3, 110, 18, 0, f);
            ctx->sliders[i] = MakeCtrl(dlg, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP,
                                       128, y, 220, 24, 6100 + i, f);
            SendMessageW(ctx->sliders[i], TBM_SETRANGEMIN, FALSE, rows[i].lo);
            SendMessageW(ctx->sliders[i], TBM_SETRANGEMAX, FALSE, rows[i].hi);
            SendMessageW(ctx->sliders[i], TBM_SETPOS, TRUE, rows[i].cur);
            ctx->labels[i] = MakeCtrl(dlg, L"Static", L"0", SS_RIGHT, 354, y + 3, 46, 18, 0, f);
        }

        MakeCtrl(dlg, L"Button", i18n::Tr(L"Сбросить",  L"Reset"),  BS_PUSHBUTTON | WS_TABSTOP,    12,  232, 95, 26, 6199, f);
        MakeCtrl(dlg, L"Button", i18n::Tr(L"Применить", L"Apply"),  BS_DEFPUSHBUTTON | WS_TABSTOP, 210, 232, 92, 26, IDOK, f);
        MakeCtrl(dlg, L"Button", i18n::Tr(L"Отмена",    L"Cancel"), BS_PUSHBUTTON | WS_TABSTOP,    308, 232, 92, 26, IDCANCEL, f);
        DpiLayout::LayoutRussianDialog(dlg);
        updateFromSliders();
        return TRUE;
    }
    case WM_HSCROLL:
        updateFromSliders();
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == 6199 && ctx) {
            int defaults[7] = { 0, 0, 100, 0, 0, 0, 0 };
            for (int i = 0; i < 7; ++i) SendMessageW(ctx->sliders[i], TBM_SETPOS, TRUE, defaults[i]);
            updateFromSliders();
            return TRUE;
        }
        if (LOWORD(wParam) == IDOK) { EndDialog(dlg, IDOK); return TRUE; }
        if (LOWORD(wParam) == IDCANCEL) { EndDialog(dlg, IDCANCEL); return TRUE; }
        break;
    case WM_DESTROY:
        if (ctx && ctx->font) DeleteObject(ctx->font);
        break;
    }
    return FALSE;
}

// ---------- Histogram Dialog ----------
struct HistCtx {
    uint32_t r[256]{}, g[256]{}, b[256]{}, lum[256]{};
    HFONT font = nullptr;
};

INT_PTR CALLBACK HistDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<HistCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG:
        ctx = reinterpret_cast<HistCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        ctx->font = DpiLayout::CreateUiFont(DpiLayout::GetWindowDpi(dlg));
        MakeCtrl(dlg, L"Button", i18n::Tr(L"Закрыть", L"Close"), BS_DEFPUSHBUTTON | WS_TABSTOP, 210, 196, 90, 26, IDOK, ctx->font);
        DpiLayout::LayoutRussianDialog(dlg);
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(dlg, &ps);
        if (ctx) {
            UINT dpi = DpiLayout::GetWindowDpi(dlg);
            RECT box{ DpiLayout::Scale(12, dpi), DpiLayout::Scale(12, dpi),
                      DpiLayout::Scale(300, dpi), DpiLayout::Scale(184, dpi) };
            HBRUSH bg = CreateSolidBrush(RGB(24, 24, 28));
            FillRect(hdc, &box, bg);
            DeleteObject(bg);

            uint32_t maxV = 1;
            for (int i = 0; i < 256; ++i) maxV = std::max(maxV, ctx->lum[i]);
            int bw = box.right - box.left;
            int bh = box.bottom - box.top - 4;
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(120, 200, 255));
            HGDIOBJ old = SelectObject(hdc, pen);
            for (int i = 0; i < 256; ++i) {
                int x = box.left + (i * bw) / 256;
                int barH = static_cast<int>((static_cast<uint64_t>(ctx->lum[i]) * bh) / maxV);
                MoveToEx(hdc, x, box.bottom - 2, nullptr);
                LineTo(hdc, x, box.bottom - 2 - barH);
            }
            SelectObject(hdc, old);
            DeleteObject(pen);
        }
        EndPaint(dlg, &ps);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) { EndDialog(dlg, IDOK); return TRUE; }
        break;
    case WM_DESTROY:
        if (ctx && ctx->font) DeleteObject(ctx->font);
        break;
    }
    return FALSE;
}

// ---------- Generic Multi-Field Numeric/Text Dialog ----------
struct GenericFieldsCtx {
    struct Field {
        std::wstring label;
        std::wstring value;
        bool isColor = false;
        uint32_t colorRgb = 0;
        HWND editHwnd = nullptr;
    };
    std::vector<Field> fields;
    HFONT font = nullptr;
};

INT_PTR CALLBACK GenericFieldsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<GenericFieldsCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<GenericFieldsCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        ctx->font = DpiLayout::CreateUiFont(DpiLayout::GetWindowDpi(dlg));
        HFONT f = ctx->font;
        int y = 12;
        for (size_t i = 0; i < ctx->fields.size(); ++i) {
            auto& fld = ctx->fields[i];
            MakeCtrl(dlg, L"Static", fld.label.c_str(), SS_LEFT, 12, y + 3, 150, 18, 0, f);
            if (fld.isColor) {
                fld.editHwnd = MakeCtrl(dlg, L"Button", i18n::Tr(L"Выбрать цвет...", L"Choose Color..."), BS_PUSHBUTTON | WS_TABSTOP,
                                        168, y, 140, 24, 6500 + static_cast<int>(i), f);
            } else {
                fld.editHwnd = MakeCtrl(dlg, L"Edit", fld.value.c_str(), ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
                                        168, y, 140, 22, 6500 + static_cast<int>(i), f);
            }
            y += 30;
        }
        MakeCtrl(dlg, L"Button", i18n::Tr(L"Применить", L"Apply"),  BS_DEFPUSHBUTTON | WS_TABSTOP, 120, y + 8, 92, 26, IDOK, f);
        MakeCtrl(dlg, L"Button", i18n::Tr(L"Отмена",    L"Cancel"), BS_PUSHBUTTON | WS_TABSTOP,    218, y + 8, 92, 26, IDCANCEL, f);
        DpiLayout::LayoutRussianDialog(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        if (!ctx) break;
        if (LOWORD(wParam) >= 6500 && LOWORD(wParam) < 6500 + static_cast<int>(ctx->fields.size())) {
            auto& fld = ctx->fields[LOWORD(wParam) - 6500];
            if (fld.isColor) {
                PickColor(dlg, fld.colorRgb);
                return TRUE;
            }
        }
        if (LOWORD(wParam) == IDOK) {
            for (auto& fld : ctx->fields) {
                if (!fld.isColor && fld.editHwnd) fld.value = ReadCtrl(fld.editHwnd);
            }
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) { EndDialog(dlg, IDCANCEL); return TRUE; }
        break;
    case WM_DESTROY:
        if (ctx && ctx->font) DeleteObject(ctx->font);
        break;
    }
    return FALSE;
}

bool RunGenericFields(HWND parent, const std::wstring& title, GenericFieldsCtx& ctx) {
    short hDlu = static_cast<short>(48 + ctx.fields.size() * 20);
    DlgTpl tpl;
    tpl.Build(225, hDlu, title);
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                                   GenericFieldsDlgProc, reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

} // namespace

bool ShowResizeDialog(HWND parent, uint32_t curW, uint32_t curH,
                      uint32_t& outW, uint32_t& outH, ResampleFilter& outFilter) {
    ResizeCtx ctx{ curW, curH, outW ? outW : curW, outH ? outH : curH, outFilter };
    DlgTpl tpl;
    tpl.Build(235, 122, i18n::Tr(L"Изменить размер", L"Resize / Resample"));
    if (DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                                ResizeDlgProc, reinterpret_cast<LPARAM>(&ctx)) == IDOK) {
        outW = ctx.outW;
        outH = ctx.outH;
        outFilter = ctx.filter;
        return true;
    }
    return false;
}

bool ShowColorAdjustDialog(HWND parent, const ImageBuffer& /*previewSrc*/,
                           ColorAdjustParams& inOutParams,
                           std::function<void(const ColorAdjustParams&)> onPreview) {
    ColorCtx ctx{ &inOutParams, std::move(onPreview) };
    DlgTpl tpl;
    tpl.Build(280, 175, i18n::Tr(L"Цветокоррекция", L"Color Corrections"));
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                                   ColorDlgProc, reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

bool ShowFineRotateDialog(HWND parent, double& outAngleDeg, uint32_t& outBgRgb) {
    GenericFieldsCtx ctx;
    ctx.fields.push_back({ i18n::Tr(L"Угол поворота (°):", L"Angle (°):"), L"0.0", false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Цвет фона:", L"Background color:"), L"", true, outBgRgb });
    if (!RunGenericFields(parent, i18n::Tr(L"Точный поворот", L"Fine Rotation"), ctx)) return false;
    try { outAngleDeg = std::stod(ctx.fields[0].value); } catch (...) { outAngleDeg = 0.0; }
    outBgRgb = ctx.fields[1].colorRgb;
    return true;
}

bool ShowCanvasSizeDialog(HWND parent, uint32_t /*curW*/, uint32_t /*curH*/,
                          int& addL, int& addT, int& addR, int& addB, uint32_t& outBgRgb) {
    GenericFieldsCtx ctx;
    ctx.fields.push_back({ i18n::Tr(L"Слева (px):",   L"Left (px):"),   L"0", false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Сверху (px):",  L"Top (px):"),    L"0", false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Справа (px):",  L"Right (px):"),  L"0", false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Снизу (px):",   L"Bottom (px):"), L"0", false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Цвет заливки:", L"Fill color:"),  L"", true, outBgRgb });
    if (!RunGenericFields(parent, i18n::Tr(L"Размер холста", L"Canvas Size"), ctx)) return false;
    try { addL = std::stoi(ctx.fields[0].value); } catch (...) {}
    try { addT = std::stoi(ctx.fields[1].value); } catch (...) {}
    try { addR = std::stoi(ctx.fields[2].value); } catch (...) {}
    try { addB = std::stoi(ctx.fields[3].value); } catch (...) {}
    outBgRgb = ctx.fields[4].colorRgb;
    return true;
}

bool ShowBorderDialog(HWND parent, int& outThickness, uint32_t& outColorRgb) {
    GenericFieldsCtx ctx;
    ctx.fields.push_back({ i18n::Tr(L"Толщина (px):", L"Thickness (px):"), std::to_wstring(outThickness), false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Цвет рамки:",   L"Border color:"),   L"", true, outColorRgb });
    if (!RunGenericFields(parent, i18n::Tr(L"Добавить рамку", L"Add Border"), ctx)) return false;
    try { outThickness = std::clamp(std::stoi(ctx.fields[0].value), 1, 500); } catch (...) {}
    outColorRgb = ctx.fields[1].colorRgb;
    return true;
}

bool ShowInsertTextDialog(HWND parent, std::wstring& outText, std::wstring& outFont,
                          int& outSize, bool& outBold, bool& outItalic,
                          uint32_t& outTextRgb, bool& outTransp, uint32_t& outBgRgb) {
    GenericFieldsCtx ctx;
    ctx.fields.push_back({ i18n::Tr(L"Текст:",       L"Text:"),       outText, false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Шрифт:",       L"Font:"),       outFont.empty() ? L"Segoe UI" : outFont, false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Размер (px):", L"Size (px):"),  std::to_wstring(outSize), false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Цвет текста:", L"Text color:"), L"", true, outTextRgb });
    if (!RunGenericFields(parent, i18n::Tr(L"Вставить текст", L"Insert Text"), ctx)) return false;
    outText = ctx.fields[0].value;
    outFont = ctx.fields[1].value;
    try { outSize = std::clamp(std::stoi(ctx.fields[2].value), 8, 256); } catch (...) {}
    outTextRgb = ctx.fields[3].colorRgb;
    outBold = false;
    outItalic = false;
    outTransp = true;
    (void)outBgRgb;
    return !outText.empty();
}

void ShowHistogramDialog(HWND parent, const ImageBuffer& img) {
    HistCtx ctx;
    ImageOps::ComputeHistogram(img, ctx.r, ctx.g, ctx.b, ctx.lum);
    DlgTpl tpl;
    tpl.Build(215, 152, i18n::Tr(L"Гистограмма", L"Histogram"));
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                            HistDlgProc, reinterpret_cast<LPARAM>(&ctx));
}

bool ShowNewImageDialog(HWND parent, uint32_t& outW, uint32_t& outH, uint32_t& outBgRgb) {
    GenericFieldsCtx ctx;
    ctx.fields.push_back({ i18n::Tr(L"Ширина (px):", L"Width (px):"),  std::to_wstring(outW), false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Высота (px):", L"Height (px):"), std::to_wstring(outH), false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Цвет фона:",   L"Background:"),  L"", true, outBgRgb });
    if (!RunGenericFields(parent, i18n::Tr(L"Новое изображение", L"New Image"), ctx)) return false;
    try { outW = static_cast<uint32_t>(std::clamp(std::stoi(ctx.fields[0].value), 1, 16384)); } catch (...) {}
    try { outH = static_cast<uint32_t>(std::clamp(std::stoi(ctx.fields[1].value), 1, 16384)); } catch (...) {}
    outBgRgb = ctx.fields[2].colorRgb;
    return true;
}

bool ShowCustomSelectionDialog(HWND parent, uint32_t imgW, uint32_t imgH, PixelRect& inOutRect) {
    GenericFieldsCtx ctx;
    ctx.fields.push_back({ L"X:", std::to_wstring(inOutRect.x), false, 0 });
    ctx.fields.push_back({ L"Y:", std::to_wstring(inOutRect.y), false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Ширина (px):", L"Width (px):"),  std::to_wstring(inOutRect.w), false, 0 });
    ctx.fields.push_back({ i18n::Tr(L"Высота (px):", L"Height (px):"), std::to_wstring(inOutRect.h), false, 0 });
    if (!RunGenericFields(parent, i18n::Tr(L"Выделение по координатам", L"Custom Selection"), ctx)) return false;
    try { inOutRect.x = std::stoi(ctx.fields[0].value); } catch (...) {}
    try { inOutRect.y = std::stoi(ctx.fields[1].value); } catch (...) {}
    try { inOutRect.w = std::stoi(ctx.fields[2].value); } catch (...) {}
    try { inOutRect.h = std::stoi(ctx.fields[3].value); } catch (...) {}
    inOutRect = inOutRect.ClampedTo(static_cast<int32_t>(imgW), static_cast<int32_t>(imgH));
    return !inOutRect.IsEmpty();
}

bool ShowExtractFramesDialog(HWND parent, const std::wstring& srcPath, const AnimatedSequence& seq) {
    IFileOpenDialog* pfd = nullptr;
    std::wstring dstDir;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd))) && pfd) {
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        pfd->SetTitle(i18n::Tr(L"Папка для сохранения кадров", L"Select Output Folder"));
        if (SUCCEEDED(pfd->Show(parent))) {
            IShellItem* psi = nullptr;
            if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    dstDir = psz;
                    CoTaskMemFree(psz);
                }
                psi->Release();
            }
        }
        pfd->Release();
    }
    if (dstDir.empty()) return false;

    std::wstring stem = srcPath.empty() ? L"frame" : GetFileStem(srcPath);
    EncodeOptions opts;
    int saved = 0;
    for (size_t i = 0; i < seq.frames.size(); ++i) {
        wchar_t num[16];
        swprintf_s(num, L"_%03zu.png", i + 1);
        std::wstring outPath = JoinPath(dstDir, stem + num);
        std::wstring err;
        if (CodecService::EncodeFile(outPath, ImageFormat::Png, seq.frames[i], opts, err)) {
            ++saved;
        }
    }
    MessageBoxW(parent, (std::wstring(i18n::Tr(L"Извлечено кадров: ", L"Extracted frames: ")) + std::to_wstring(saved)).c_str(),
                i18n::Tr(L"Извлечение кадров", L"Extract Frames"), MB_OK | MB_ICONINFORMATION);
    return saved > 0;
}

} // namespace pixpeek
