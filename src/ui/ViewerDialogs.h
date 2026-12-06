#pragma once

#include "IniConfig.h"
#include "PixPeekTypes.h"
#include <functional>
#include <string>
#include <windows.h>

namespace pixpeek::ui {

bool ShowSettingsDialog(HWND parent, AppSettings& inOutSettings, const IniResolution& iniRes, int initialTab = 0);

void ShowImageInfoDialog(HWND parent, const std::wstring& filePath,
                         const ImageBuffer& img, const ImageMetadata& meta,
                         bool darkMode = true, const AnimatedSequence* seq = nullptr);

void ShowHexViewerDialog(HWND parent, const std::wstring& filePath, bool darkMode = true);

// Multi-line text entry for the Text tool; onLive fires on every edit (live canvas preview)
bool ShowTextEditDialog(HWND parent, const std::wstring& title, std::wstring& inOutText,
                        std::function<void(const std::wstring&)> onLive, bool darkMode = true);

bool ShowTextInputDialog(HWND parent, const std::wstring& title,
                         const std::wstring& label, std::wstring& inOutValue, bool darkMode = true);

void ShowHotkeysDialog(HWND parent, bool darkMode = true);

void ShowAboutDialog(HWND parent, bool darkMode = true);

} // namespace pixpeek::ui
