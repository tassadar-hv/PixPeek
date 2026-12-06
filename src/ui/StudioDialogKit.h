#pragma once

#include "DpiLayout.h"
#include "Theme2026.h"
#include <algorithm>
#include <commctrl.h>
#include <string>
#include <vector>
#include <windows.h>
#include <windowsx.h>

namespace pixpeek::ui26 {

// Sets PixPeek's real resource icon (IDI_PIXPEEK = 101) on any dialog or tool window
inline void ApplyPixPeekWindowIcon(HWND hwnd) noexcept {
    if (!hwnd) return;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    HICON hBig = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, LR_SHARED));
    HICON hSm  = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, LR_SHARED));
    if (hBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hBig));
    if (hSm)  SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hSm));
}

// Dynamically invokes uxtheme!SetWindowTheme without adding uxtheme.dll to static IAT!
inline void ApplyChildExplorerTheme(HWND child, bool dark, const wchar_t* darkClass = L"DarkMode_Explorer") noexcept {
    if (!child) return;
    using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    static SetWindowThemeFn fn = []() -> SetWindowThemeFn {
        HMODULE hm = LoadLibraryW(L"uxtheme.dll");
        return hm ? reinterpret_cast<SetWindowThemeFn>(GetProcAddress(hm, "SetWindowTheme")) : nullptr;
    }();
    if (fn) {
        fn(child, dark ? darkClass : L"Explorer", nullptr);
    }
}

// Reusable 2026 Studio brush & theme state for Win32 dialogs / tool windows
struct StudioDialogTheme {
    bool dark = true;
    Palette pal{};
    HBRUSH bgBrush = nullptr;
    HBRUSH cardBrush = nullptr;
    HBRUSH inputBrush = nullptr;

    void Init(bool isDark) noexcept {
        Destroy();
        dark = isDark;
        pal = GetPalette(isDark);
        bgBrush    = CreateSolidBrush(ArgbToColorRef(pal.toolbarBg));
        cardBrush  = CreateSolidBrush(ArgbToColorRef(pal.popupBg));
        inputBrush = CreateSolidBrush(ArgbToColorRef(pal.chipFill));
    }

    void Destroy() noexcept {
        if (bgBrush)    { DeleteObject(bgBrush);    bgBrush = nullptr; }
        if (cardBrush)  { DeleteObject(cardBrush);  cardBrush = nullptr; }
        if (inputBrush) { DeleteObject(inputBrush); inputBrush = nullptr; }
    }

    ~StudioDialogTheme() { Destroy(); }

    // Handles WM_CTLCOLORDLG / STATIC / EDIT / LISTBOX / BTN cleanly
    INT_PTR HandleCtlColor(UINT msg, HDC hdc, bool onCard = false) const noexcept {
        if (msg == WM_CTLCOLORDLG) {
            return reinterpret_cast<INT_PTR>(bgBrush);
        }
        if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
            SetTextColor(hdc, ArgbToColorRef(pal.textPrimary));
            SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<INT_PTR>(onCard ? cardBrush : bgBrush);
        }
        if (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX) {
            SetTextColor(hdc, ArgbToColorRef(pal.textPrimary));
            SetBkColor(hdc, ArgbToColorRef(pal.chipFill));
            return reinterpret_cast<INT_PTR>(inputBrush);
        }
        return 0;
    }
};

// Draws a crisp elevated 2026 Studio rounded section card (replaces legacy BS_GROUPBOX)
inline void DrawStudioCard(HDC hdc, int x, int y, int w, int h, const wchar_t* title,
                           const Palette& pal, HFONT fontBold, UINT dpi) noexcept {
    if (w <= 2 || h <= 2) return;
    HDC mem = CreateCompatibleDC(hdc);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldB = SelectObject(mem, bmp);
    auto* dib = static_cast<uint8_t*>(bits);
    int stride = w * 4;
    FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.toolbarBg);
    float rad = static_cast<float>(DpiLayout::Scale(10, dpi));
    FillRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, pal.popupBg);
    StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, 1.0f, pal.divider);
    if (title && title[0]) {
        int hdrH = DpiLayout::Scale(30, dpi);
        FillRectSolid(dib, w, h, stride, DpiLayout::Scale(14, dpi), hdrH, w - DpiLayout::Scale(14, dpi), hdrH + 1, pal.divider);
        SetBkMode(mem, TRANSPARENT);
        HFONT oldF = static_cast<HFONT>(SelectObject(mem, fontBold));
        SetTextColor(mem, ArgbToColorRef(pal.accentText));
        RECT tr{ DpiLayout::Scale(14, dpi), DpiLayout::Scale(4, dpi), w - DpiLayout::Scale(14, dpi), hdrH };
        DrawTextW(mem, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, oldF);
    }
    BitBlt(hdc, x, y, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldB);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// Owner-drawn anti-aliased 2026 Studio pill button (for BS_OWNERDRAW push buttons)
inline void DrawStudioOwnerButton(const DRAWITEMSTRUCT* dis, const Palette& pal,
                                  bool isPrimary, HFONT font, HFONT fontBold,
                                  uint32_t parentBgArgb = 0) noexcept {
    if (!dis) return;
    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    UINT dpi = DpiLayout::GetWindowDpi(dis->hwndItem);
    bool pressed  = (dis->itemState & ODS_SELECTED) != 0;
    bool focused  = (dis->itemState & ODS_FOCUS) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    POINT pt{};
    GetCursorPos(&pt);
    RECT wr{};
    GetWindowRect(dis->hwndItem, &wr);
    bool hovered = !disabled && PtInRect(&wr, pt) != FALSE;

    HDC mem = CreateCompatibleDC(dis->hDC);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldB = SelectObject(mem, bmp);
    auto* dib = static_cast<uint8_t*>(bits);
    int stride = w * 4;
    uint32_t bgClear = (parentBgArgb != 0) ? parentBgArgb : pal.toolbarBg;
    FillRectSolid(dib, w, h, stride, 0, 0, w, h, bgClear);

    float rad = static_cast<float>(DpiLayout::Scale(7, dpi));
    if (isPrimary) {
        uint32_t topC = pressed ? pal.accentPress : (hovered ? pal.accentHoverTop : pal.accentTop);
        uint32_t botC = pressed ? pal.accentPress : (hovered ? pal.accentHoverBot : pal.accentBot);
        FillRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, topC, botC);
        if (focused) {
            StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, 1.2f, 0xCCFFFFFFu);
        }
    } else {
        uint32_t fillC = pressed ? pal.pressFill : (hovered ? pal.hoverFill : pal.controlFill);
        uint32_t bordC = (hovered || focused) ? pal.accentTop : pal.borderSubtle;
        FillRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, fillC);
        StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, 1.0f, bordC);
    }

    wchar_t text[256]{};
    GetWindowTextW(dis->hwndItem, text, 255);
    SetBkMode(mem, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(mem, isPrimary ? (fontBold ? fontBold : font) : font));
    uint32_t fg = isPrimary ? 0xFF07131Eu : (disabled ? pal.textMuted : (hovered ? pal.iconHover : pal.textPrimary));
    SetTextColor(mem, ArgbToColorRef(fg));
    RECT tr{ 6, 0, w - 6, h };
    DrawTextW(mem, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(mem, oldF);

    BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldB);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// Owner-drawn crisp 2026 Studio checkbox (BS_OWNERDRAW, state stored externally or in GWLP_USERDATA)
inline void DrawStudioOwnerCheckbox(const DRAWITEMSTRUCT* dis, const Palette& pal,
                                    bool checked, HFONT font, uint32_t parentBgArgb = 0) noexcept {
    if (!dis) return;
    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    UINT dpi = DpiLayout::GetWindowDpi(dis->hwndItem);
    POINT pt{}; GetCursorPos(&pt);
    RECT wr{}; GetWindowRect(dis->hwndItem, &wr);
    bool hovered = PtInRect(&wr, pt) != FALSE;

    HDC mem = CreateCompatibleDC(dis->hDC);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldB = SelectObject(mem, bmp);
    auto* dib = static_cast<uint8_t*>(bits);
    int stride = w * 4;
    FillRectSolid(dib, w, h, stride, 0, 0, w, h, (parentBgArgb != 0) ? parentBgArgb : pal.popupBg);

    int box = DpiLayout::Scale(16, dpi);
    float bx = 1.0f;
    float by = (h - box) * 0.5f;
    float rad = static_cast<float>(DpiLayout::Scale(4, dpi));
    if (checked) {
        FillRoundedRectAA(dib, w, h, stride, bx, by, static_cast<float>(box), static_cast<float>(box),
                          rad, pal.accentTop, pal.accentBot);
        // Crisp dark ink checkmark
        float u = box / 16.0f;
        DrawLineAA(dib, w, h, stride, bx + 3.6f * u, by + 8.4f * u, bx + 6.6f * u, by + 11.4f * u, std::max(1.5f, 1.8f * u), 0xFF07131Eu);
        DrawLineAA(dib, w, h, stride, bx + 6.6f * u, by + 11.4f * u, bx + 12.6f * u, by + 4.8f * u, std::max(1.5f, 1.8f * u), 0xFF07131Eu);
    } else {
        FillRoundedRectAA(dib, w, h, stride, bx, by, static_cast<float>(box), static_cast<float>(box),
                          rad, hovered ? pal.hoverFill : pal.chipFill);
        StrokeRoundedRectAA(dib, w, h, stride, bx, by, static_cast<float>(box), static_cast<float>(box),
                            rad, 1.1f, hovered ? pal.accentTop : pal.borderSubtle);
    }

    wchar_t text[256]{};
    GetWindowTextW(dis->hwndItem, text, 255);
    SetBkMode(mem, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(mem, font));
    SetTextColor(mem, ArgbToColorRef(checked || hovered ? pal.textPrimary : pal.textSecondary));
    RECT tr{ box + DpiLayout::Scale(8, dpi), 0, w, h };
    DrawTextW(mem, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(mem, oldF);

    BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldB);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// Subclass proc to force immediate hover repaint on BS_OWNERDRAW buttons/checkboxes
inline LRESULT CALLBACK StudioHoverBtnSubclass(HWND hw, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR uid, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE) {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hw, 0 };
        TrackMouseEvent(&tme);
        InvalidateRect(hw, nullptr, FALSE);
    } else if (msg == WM_MOUSELEAVE) {
        InvalidateRect(hw, nullptr, FALSE);
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hw, StudioHoverBtnSubclass, uid);
    }
    return DefSubclassProc(hw, msg, wp, lp);
}

inline void AttachStudioHover(HWND btn) noexcept {
    if (btn) SetWindowSubclass(btn, StudioHoverBtnSubclass, 91, 0);
}

// Draws a crisp rounded 2026 Studio frame behind a borderless Edit / ListBox child control
// (eliminates ugly Win98 white/gray WS_BORDER edges completely!)
inline void DrawStudioControlFrame(HDC hdc, HWND parent, HWND ctrl, const Palette& pal,
                                   UINT dpi, uint32_t parentBgArgb = 0) noexcept {
    if (!hdc || !parent || !ctrl || !IsWindowVisible(ctrl)) return;
    RECT rc{};
    GetWindowRect(ctrl, &rc);
    MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&rc), 2);
    int padX = DpiLayout::Scale(5, dpi);
    int padY = DpiLayout::Scale(3, dpi);
    int x = rc.left - padX;
    int y = rc.top - padY;
    int w = (rc.right - rc.left) + padX * 2;
    int h = (rc.bottom - rc.top) + padY * 2;
    if (w <= 4 || h <= 4) return;

    bool focused = (GetFocus() == ctrl);
    HDC mem = CreateCompatibleDC(hdc);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) {
        HGDIOBJ oldB = SelectObject(mem, bmp);
        auto* dib = static_cast<uint8_t*>(bits);
        int stride = w * 4;
        FillRectSolid(dib, w, h, stride, 0, 0, w, h, (parentBgArgb != 0) ? parentBgArgb : pal.popupBg);
        float rad = static_cast<float>(DpiLayout::Scale(6, dpi));
        FillRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, pal.chipFill);
        StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad,
                            focused ? 1.2f : 1.0f, focused ? pal.accentTop : pal.chipBorder);
        BitBlt(hdc, x, y, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldB);
        DeleteObject(bmp);
    }
    DeleteDC(mem);
}

// Subclass for borderless Edit / ListBox so focus gain/loss repaints its parent Studio frame border
inline LRESULT CALLBACK StudioFocusFrameSubclass(HWND hw, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR uid, DWORD_PTR) {
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        if (HWND p = GetParent(hw)) InvalidateRect(p, nullptr, FALSE);
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hw, StudioFocusFrameSubclass, uid);
    }
    return DefSubclassProc(hw, msg, wp, lp);
}

inline void AttachStudioInputFocus(HWND ctrl) noexcept {
    if (ctrl) SetWindowSubclass(ctrl, StudioFocusFrameSubclass, 92, 0);
}

// Owner-drawn 2026 Studio Dropdown button (replaces ugly Win98 ComboBox with white arrow & blue highlight!)
inline void DrawStudioOwnerDropdown(const DRAWITEMSTRUCT* dis, const Palette& pal,
                                    HFONT font, uint32_t parentBgArgb = 0) noexcept {
    if (!dis) return;
    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    UINT dpi = DpiLayout::GetWindowDpi(dis->hwndItem);
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool focused = (dis->itemState & ODS_FOCUS) != 0;
    POINT pt{}; GetCursorPos(&pt);
    RECT wr{}; GetWindowRect(dis->hwndItem, &wr);
    bool hovered = PtInRect(&wr, pt) != FALSE;

    HDC mem = CreateCompatibleDC(dis->hDC);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldB = SelectObject(mem, bmp);
    auto* dib = static_cast<uint8_t*>(bits);
    int stride = w * 4;
    FillRectSolid(dib, w, h, stride, 0, 0, w, h, (parentBgArgb != 0) ? parentBgArgb : pal.popupBg);

    float rad = static_cast<float>(DpiLayout::Scale(6, dpi));
    uint32_t fillC = pressed ? pal.pressFill : (hovered ? pal.hoverFill : pal.chipFill);
    uint32_t bordC = (hovered || focused) ? pal.accentTop : pal.chipBorder;
    FillRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, fillC);
    StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, rad, 1.0f, bordC);

    wchar_t text[256]{};
    GetWindowTextW(dis->hwndItem, text, 255);
    SetBkMode(mem, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(mem, font));
    SetTextColor(mem, ArgbToColorRef(pal.textPrimary));
    int chevW = DpiLayout::Scale(22, dpi);
    RECT tr{ DpiLayout::Scale(9, dpi), 0, std::max<int>(DpiLayout::Scale(12, dpi), w - chevW), h };
    DrawTextW(mem, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(mem, oldF);

    float cx = static_cast<float>(w - chevW / 2);
    float cy = h * 0.5f;
    float arm = static_cast<float>(DpiLayout::Scale(3, dpi));
    uint32_t chevCol = hovered ? pal.accentText : pal.textSecondary;
    DrawLineAA(dib, w, h, stride, cx - arm, cy - arm * 0.4f, cx, cy + arm * 0.6f, 1.4f, chevCol);
    DrawLineAA(dib, w, h, stride, cx + arm, cy - arm * 0.4f, cx, cy + arm * 0.6f, 1.4f, chevCol);

    BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldB);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// Owner-drawn 2026 Studio ListBox item (sleek sky-cyan accentSoft selection instead of Win95 blue!)
inline void DrawStudioListBoxItem(const DRAWITEMSTRUCT* dis, const Palette& pal, HFONT font) noexcept {
    if (!dis || dis->itemID == static_cast<UINT>(-1)) return;
    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    bool sel = (dis->itemState & ODS_SELECTED) != 0;
    HDC mem = CreateCompatibleDC(dis->hDC);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldB = SelectObject(mem, bmp);
    auto* dib = static_cast<uint8_t*>(bits);
    int stride = w * 4;
    FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.chipFill);
    if (sel) {
        FillRoundedRectAA(dib, w, h, stride, 2.0f, 1.0f, w - 4.0f, h - 2.0f, 5.0f, pal.accentSoft);
        FillRoundedRectAA(dib, w, h, stride, 3.0f, 3.0f, 3.0f, h - 6.0f, 1.5f, pal.accentTop);
    }

    int len = static_cast<int>(SendMessageW(dis->hwndItem, LB_GETTEXTLEN, dis->itemID, 0));
    std::wstring txt;
    if (len > 0 && len < 2048) {
        txt.resize(static_cast<size_t>(len));
        SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID, reinterpret_cast<LPARAM>(&txt[0]));
    }
    SetBkMode(mem, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(mem, font));
    SetTextColor(mem, ArgbToColorRef(sel ? pal.accentText : pal.textPrimary));
    RECT tr{ 10, 0, w - 8, h };
    DrawTextW(mem, txt.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(mem, oldF);

    BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldB);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// Custom 2026 Studio Dropdown Popup Menu (scrollable, theme-aware, zero Win98 chrome!)
inline bool ShowStudioSelectPopup(HWND owner, HWND anchorCtrl,
                                  const std::vector<std::wstring>& items,
                                  int& inOutIdx, bool dark) {
    if (items.empty() || !anchorCtrl) return false;
    struct Ctx {
        const std::vector<std::wstring>* items = nullptr;
        int cur = 0;
        int hovered = -1;
        int scrollY = 0;
        int maxScroll = 0;
        int rowH = 28;
        bool dark = true;
        bool done = false;
        bool picked = false;
        HFONT font = nullptr;
        HFONT fontBold = nullptr;
    };

    auto proc = [](HWND hw, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        auto* ctx = reinterpret_cast<Ctx*>(GetWindowLongPtrW(hw, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            ctx = static_cast<Ctx*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hw, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
            return TRUE;
        }
        if (!ctx) return DefWindowProcW(hw, msg, wp, lp);

        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) ctx->done = true;
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { ctx->done = true; return 0; }
            if (wp == VK_RETURN && ctx->hovered >= 0) { ctx->cur = ctx->hovered; ctx->picked = true; ctx->done = true; return 0; }
            break;
        case WM_MOUSEWHEEL: {
            int d = GET_WHEEL_DELTA_WPARAM(wp);
            ctx->scrollY = std::clamp(ctx->scrollY - (d > 0 ? ctx->rowH * 2 : -ctx->rowH * 2), 0, ctx->maxScroll);
            InvalidateRect(hw, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            int y = GET_Y_LPARAM(lp);
            int idx = (y - 5 + ctx->scrollY) / std::max(1, ctx->rowH);
            if (idx < 0 || idx >= static_cast<int>(ctx->items->size())) idx = -1;
            if (idx != ctx->hovered) { ctx->hovered = idx; InvalidateRect(hw, nullptr, FALSE); }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int y = GET_Y_LPARAM(lp);
            int idx = (y - 5 + ctx->scrollY) / std::max(1, ctx->rowH);
            if (idx >= 0 && idx < static_cast<int>(ctx->items->size())) {
                ctx->cur = idx;
                ctx->picked = true;
            }
            ctx->done = true;
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hw, &ps);
            RECT rc{}; GetClientRect(hw, &rc);
            int w = rc.right, h = rc.bottom;
            auto pal = GetPalette(ctx->dark);
            HDC mem = CreateCompatibleDC(hdc);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
            void* bits = nullptr;
            HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bmp && bits) {
                HGDIOBJ oldB = SelectObject(mem, bmp);
                auto* dib = static_cast<uint8_t*>(bits);
                int stride = w * 4;
                FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.menuPopupBg);
                SetBkMode(mem, TRANSPARENT);
                int sbReserve = (ctx->maxScroll > 0) ? 10 : 5;
                for (int i = 0; i < static_cast<int>(ctx->items->size()); ++i) {
                    int ry = 5 + i * ctx->rowH - ctx->scrollY;
                    if (ry + ctx->rowH <= 2 || ry >= h - 2) continue;
                    bool sel = (i == ctx->cur);
                    bool hov = (i == ctx->hovered);
                    if (sel || hov) {
                        FillRoundedRectAA(dib, w, h, stride, 5.0f, static_cast<float>(ry + 1),
                                          static_cast<float>(w - 5 - sbReserve), static_cast<float>(ctx->rowH - 2),
                                          5.0f, sel ? pal.accentSoft : pal.menuPopupHover);
                    }
                    HFONT oldF = static_cast<HFONT>(SelectObject(mem, sel ? ctx->fontBold : ctx->font));
                    SetTextColor(mem, ArgbToColorRef(sel ? pal.accentText : (hov ? pal.iconHover : pal.textPrimary)));
                    RECT tr{ 12, ry, w - sbReserve - 4, ry + ctx->rowH };
                    DrawTextW(mem, (*ctx->items)[static_cast<size_t>(i)].c_str(), -1, &tr,
                              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    SelectObject(mem, oldF);
                }
                if (ctx->maxScroll > 0) {
                    int trackH = std::max(1, h - 12);
                    int totalH = static_cast<int>(ctx->items->size()) * ctx->rowH + 10;
                    int thumbH = std::clamp((trackH * h) / std::max(1, totalH), 22, trackH);
                    int thumbY = 6 + static_cast<int>((static_cast<int64_t>(ctx->scrollY) * (trackH - thumbH)) / ctx->maxScroll);
                    FillRoundedRectAA(dib, w, h, stride, static_cast<float>(w - 7), static_cast<float>(thumbY),
                                      4.0f, static_cast<float>(thumbH), 2.0f, pal.borderSubtle);
                }
                StrokeRoundedRectAA(dib, w, h, stride, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f, 1.0f, pal.borderSubtle);
                BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
                SelectObject(mem, oldB);
                DeleteObject(bmp);
            }
            DeleteDC(mem);
            EndPaint(hw, &ps);
            return 0;
        }
        }
        return DefWindowProcW(hw, msg, wp, lp);
    };

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        wc.lpszClassName = L"PixPeekStudioDropPop";
        RegisterClassExW(&wc);
        reg = true;
    }

    UINT dpi = DpiLayout::GetWindowDpi(anchorCtrl);
    RECT arc{}; GetWindowRect(anchorCtrl, &arc);
    Ctx ctx;
    ctx.items = &items;
    ctx.cur = std::clamp(inOutIdx, 0, static_cast<int>(items.size()) - 1);
    ctx.rowH = DpiLayout::Scale(28, dpi);
    ctx.dark = dark;
    ctx.font = DpiLayout::CreateUiFont(dpi, 9, false);
    ctx.fontBold = DpiLayout::CreateUiFont(dpi, 9, true);

    int maxVis = std::min<int>(static_cast<int>(items.size()), 9);
    int w = std::max<int>(static_cast<int>(arc.right - arc.left), DpiLayout::Scale(110, dpi));
    int h = maxVis * ctx.rowH + 10;
    int totalH = static_cast<int>(items.size()) * ctx.rowH + 10;
    ctx.maxScroll = std::max(0, totalH - h);
    if (ctx.maxScroll > 0) {
        ctx.scrollY = std::clamp(ctx.cur * ctx.rowH - h / 2 + ctx.rowH / 2, 0, ctx.maxScroll);
    }

    int px = arc.left;
    int py = arc.bottom + 3;
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(MonitorFromRect(&arc, MONITOR_DEFAULTTONEAREST), &mi)) {
        if (py + h > mi.rcWork.bottom) py = std::max<int>(mi.rcWork.top, arc.top - h - 3);
        if (px + w > mi.rcWork.right)  px = std::max<int>(mi.rcWork.left, mi.rcWork.right - w);
    }

    HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PixPeekStudioDropPop", L"",
                              WS_POPUP | WS_VISIBLE, px, py, w, h, owner, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, dark);
        SetForegroundWindow(hw);
        MSG m{};
        while (!ctx.done && IsWindow(hw) && GetMessageW(&m, nullptr, 0, 0) > 0) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (IsWindow(hw)) DestroyWindow(hw);
    }
    DeleteObject(ctx.font);
    DeleteObject(ctx.fontBold);

    if (ctx.picked) {
        inOutIdx = ctx.cur;
        SetWindowTextW(anchorCtrl, items[static_cast<size_t>(ctx.cur)].c_str());
        InvalidateRect(anchorCtrl, nullptr, FALSE);
        return true;
    }
    return false;
}

} // namespace pixpeek::ui26
