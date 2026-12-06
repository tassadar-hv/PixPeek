#pragma once

#include "PaintTools.h"
#include <functional>
#include <string>
#include <windows.h>

namespace pixpeek::ui {

// Floating horizontal slider popover under any [ 50 ▾ ] numeric box.
// refVal = last-used value (draws sky-cyan delta highlight between refVal and current val);
// progressive = true uses non-linear increasing step (1 -> 5 -> 25 -> 100) for large size ranges!
bool ShowSliderPopover(HWND parent, POINT screenAnchor, int minVal, int maxVal,
                       int& inOutVal, bool dark,
                       std::function<void(int)> onLiveChange = nullptr,
                       int refVal = -999999, bool progressive = false);

// Screenshots 3, 4, 5: Full Brush Settings Popup (Size, Softness, Spacing, Dab Preview,
// Angle/Roundness wheel, Wavy Spacing Stroke Preview, Round & Shape presets)
void ShowBrushSettingsPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                            std::function<void()> onLiveChange = nullptr);

// Screenshots 7, 10, 11: Custom Dark "Палитра цветов" with 2D SV square, Hue bar,
// editable H/S/B, R/G/B, HEX, swatch circles, and live outside-palette teardrop eyedropper cursor!
bool ShowColorPickerPopup(HWND parent, POINT screenAnchor, uint32_t& inOutRgb,
                          PaintState& state, bool dark,
                          std::function<void(uint32_t)> onLiveChange = nullptr,
                          int* inOutAlpha = nullptr);

// Screenshot 8: Text Format Popup (Line spacing, Letter spacing, 4 Align buttons, TT/I/B/U styles)
void ShowTextFormatPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange = nullptr);

// Screenshot 9: Text Styles Popup (Кривая, Деформация, Фон, Контур, Тень toggle cards)
void ShowTextStylesPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange = nullptr);

// Font family dropdown popup for Text tool (Screenshot 6)
void ShowFontFamilyPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange = nullptr);

// Mirror mode dropdown popup for Brush tool (Screenshot 4)
void ShowMirrorModePopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                         std::function<void()> onLiveChange = nullptr);

// Visual 4x3 Shape Picker Popup (12 studio SDF shapes: Arrow, DoubleArrow, Line, Rect, RoundedRect,
// Ellipse, Triangle, Diamond, Hexagon, Star5, Heart, Callout)
void ShowShapePickerPopup(HWND parent, POINT screenAnchor, PaintState& state, bool dark,
                          std::function<void()> onLiveChange = nullptr);

// Sleek custom dark hover tooltip appearing after 500 ms (0.5 s) delay on any button
void TrackHoverTooltip(HWND owner, const RECT& screenAnchorRect, const std::wstring& text, bool dark);
void HideHoverTooltip();
void DestroyHoverTooltip();

// Sleek custom dark floating multiline text editor (replaces system gray modal dialog)
bool ShowDarkTextInputPopup(HWND parent, POINT screenAnchor, const std::wstring& title,
                            std::wstring& inOutText, bool dark,
                            std::function<void(const std::wstring&)> onLive = nullptr);

} // namespace pixpeek::ui
