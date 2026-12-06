#pragma once

#include <string>
#include <windows.h>

namespace pixpeek {

class DpiLayout {
public:
    static UINT GetWindowDpi(HWND hwnd);
    static int Scale(int px96, UINT dpi);
    static HFONT CreateUiFont(UINT dpi, int pointSize = 9, bool bold = false);

    // Measures text extent using DrawTextW(..., DT_CALCRECT)
    static SIZE MeasureText(HDC hdc, HFONT font, const std::wstring& text, int maxWidth = 0);

    // Iterates all child controls of a dialog on WM_INITDIALOG / WM_DPICHANGED,
    // widens clipped Russian labels/checkboxes/buttons/groupboxes, and expands dialog width if needed.
    static void LayoutRussianDialog(HWND dlg);

    // Enables Windows 11 dark titlebar if available
    static void SetImmersiveDarkMode(HWND hwnd, bool enable);

    // Cloaks/uncloaks a top-level window via DWMWA_CLOAK so first paint completes with ZERO white flash
    static void SetWindowCloaked(HWND hwnd, bool cloak);

    // Enables native DWM drop shadow + Windows 11 rounded corners for custom frameless titlebar
    static void EnableFramelessShadow(HWND hwnd);
};

} // namespace pixpeek
