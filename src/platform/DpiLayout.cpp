#include "DpiLayout.h"
#include <algorithm>
#include <dwmapi.h>
#include <vector>

namespace pixpeek {

UINT DpiLayout::GetWindowDpi(HWND hwnd) {
    static auto pGetDpiForWindow = reinterpret_cast<UINT(WINAPI*)(HWND)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (pGetDpiForWindow && hwnd) {
        UINT d = pGetDpiForWindow(hwnd);
        if (d > 0) return d;
    }
    HDC hdc = GetDC(hwnd);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);
    return dpi > 0 ? static_cast<UINT>(dpi) : 96u;
}

int DpiLayout::Scale(int px96, UINT dpi) {
    return MulDiv(px96, static_cast<int>(dpi), 96);
}

HFONT DpiLayout::CreateUiFont(UINT dpi, int pointSize, bool bold) {
    int height = -MulDiv(pointSize, static_cast<int>(dpi), 72);
    return CreateFontW(height, 0, 0, 0,
                       bold ? FW_SEMIBOLD : FW_NORMAL,
                       FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE,
                       L"Segoe UI");
}

SIZE DpiLayout::MeasureText(HDC hdc, HFONT font, const std::wstring& text, int maxWidth) {
    SIZE sz{};
    if (text.empty()) return sz;
    HFONT oldFont = font ? static_cast<HFONT>(SelectObject(hdc, font)) : nullptr;
    RECT rc{ 0, 0, maxWidth > 0 ? maxWidth : 0, 0 };
    UINT fmt = DT_CALCRECT | (maxWidth > 0 ? DT_WORDBREAK : DT_SINGLELINE);
    DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc, fmt);
    if (oldFont) SelectObject(hdc, oldFont);
    sz.cx = rc.right - rc.left;
    sz.cy = rc.bottom - rc.top;
    return sz;
}

void DpiLayout::LayoutRussianDialog(HWND dlg) {
    if (!dlg || !IsWindow(dlg)) return;
    UINT dpi = GetWindowDpi(dlg);
    HDC hdc = GetDC(dlg);
    if (!hdc) return;

    HFONT dlgFont = reinterpret_cast<HFONT>(SendMessageW(dlg, WM_GETFONT, 0, 0));
    struct ChildInfo {
        HWND hwnd;
        RECT rcClient; // in dlg client coords
        int neededW;
        int extraW;
    };
    std::vector<ChildInfo> children;

    HWND child = GetWindow(dlg, GW_CHILD);
    while (child) {
        wchar_t cls[64]{};
        GetClassNameW(child, cls, 64);
        int len = GetWindowTextLengthW(child);
        std::wstring text(len, L'\0');
        if (len > 0) GetWindowTextW(child, &text[0], len + 1);

        HFONT childFont = reinterpret_cast<HFONT>(SendMessageW(child, WM_GETFONT, 0, 0));
        HFONT useFont = childFont ? childFont : dlgFont;

        RECT wr{};
        GetWindowRect(child, &wr);
        MapWindowPoints(HWND_DESKTOP, dlg, reinterpret_cast<LPPOINT>(&wr), 2);
        int curW = wr.right - wr.left;
        int curH = wr.bottom - wr.top;

        DWORD style = static_cast<DWORD>(GetWindowLongPtrW(child, GWL_STYLE));
        bool checkMeasure = false;
        int pad = Scale(10, dpi);

        if (_wcsicmp(cls, L"Static") == 0 && (style & SS_TYPEMASK) <= SS_RIGHT &&
            (style & SS_ELLIPSISMASK) == 0) {
            checkMeasure = true;
            pad = Scale(8, dpi);
        } else if (_wcsicmp(cls, L"Button") == 0) {
            DWORD btype = style & BS_TYPEMASK;
            if (btype == BS_CHECKBOX || btype == BS_AUTOCHECKBOX ||
                btype == BS_RADIOBUTTON || btype == BS_AUTORADIOBUTTON) {
                checkMeasure = true;
                pad = Scale(26, dpi); // checkbox glyph + spacing
            } else if (btype == BS_GROUPBOX) {
                checkMeasure = true;
                pad = Scale(24, dpi);
            } else if (btype == BS_PUSHBUTTON || btype == BS_DEFPUSHBUTTON) {
                checkMeasure = true;
                pad = Scale(24, dpi);
            }
        }

        int neededW = curW;
        if (checkMeasure && !text.empty()) {
            // Only enforce single-line expansion if height accommodates ~1 line
            SIZE m = MeasureText(hdc, useFont, text, 0);
            if (curH <= m.cy * 2 + Scale(8, dpi)) {
                neededW = std::max(curW, static_cast<int>(m.cx) + pad);
            }
        }

        children.push_back({ child, wr, neededW, neededW - curW });
        child = GetWindow(child, GW_HWNDNEXT);
    }
    ReleaseDC(dlg, hdc);

    RECT dlgClient{};
    GetClientRect(dlg, &dlgClient);
    int margin = Scale(12, dpi);
    int maxRightNeeded = dlgClient.right;
    for (const auto& c : children) {
        if (c.extraW > 0) {
            int newRight = c.rcClient.left + c.neededW + margin;
            if (newRight > maxRightNeeded) maxRightNeeded = newRight;
        }
    }

    if (maxRightNeeded > dlgClient.right) {
        RECT dlgWin{};
        GetWindowRect(dlg, &dlgWin);
        int delta = maxRightNeeded - dlgClient.right;
        SetWindowPos(dlg, nullptr, 0, 0,
                     (dlgWin.right - dlgWin.left) + delta,
                     dlgWin.bottom - dlgWin.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    for (const auto& c : children) {
        if (c.extraW > 0) {
            SetWindowPos(c.hwnd, nullptr, 0, 0,
                         c.neededW, c.rcClient.bottom - c.rcClient.top,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
}

void DpiLayout::SetImmersiveDarkMode(HWND hwnd, bool enable) {
    if (!hwnd) return;
    static HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    static auto pDwmSetAttr = reinterpret_cast<HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD)>(
        GetProcAddress(hDwm, "DwmSetWindowAttribute"));
    if (!pDwmSetAttr) return;
    BOOL val = enable ? TRUE : FALSE;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (Win10 20H1+ / Win11), fallback 19
    if (FAILED(pDwmSetAttr(hwnd, 20, &val, sizeof(val)))) {
        pDwmSetAttr(hwnd, 19, &val, sizeof(val));
    }
    // 33 = DWMWA_WINDOW_CORNER_PREFERENCE (2 = DWMWCP_ROUND on Windows 11)
    DWORD cornerPref = 2;
    pDwmSetAttr(hwnd, 33, &cornerPref, sizeof(cornerPref));
    // 35 = DWMWA_CAPTION_COLOR, 36 = DWMWA_TEXT_COLOR, 34 = DWMWA_BORDER_COLOR (Win11 22000+)
    COLORREF captionCol = enable ? RGB(12, 15, 20) : RGB(245, 246, 250);
    COLORREF textCol    = enable ? RGB(241, 245, 249) : RGB(15, 23, 42);
    COLORREF borderCol  = enable ? RGB(30, 38, 52) : RGB(212, 218, 230);
    pDwmSetAttr(hwnd, 35, &captionCol, sizeof(captionCol));
    pDwmSetAttr(hwnd, 36, &textCol, sizeof(textCol));
    pDwmSetAttr(hwnd, 34, &borderCol, sizeof(borderCol));
}

void DpiLayout::SetWindowCloaked(HWND hwnd, bool cloak) {
    if (!hwnd) return;
    static HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    static auto pDwmSetAttr = reinterpret_cast<HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD)>(
        GetProcAddress(hDwm, "DwmSetWindowAttribute"));
    if (!pDwmSetAttr) return;
    BOOL val = cloak ? TRUE : FALSE;
    // 13 = DWMWA_CLOAK
    pDwmSetAttr(hwnd, 13, &val, sizeof(val));
}

void DpiLayout::EnableFramelessShadow(HWND hwnd) {
    if (!hwnd) return;
    MARGINS m{ 0, 0, 0, 1 };
    DwmExtendFrameIntoClientArea(hwnd, &m);
}

} // namespace pixpeek
