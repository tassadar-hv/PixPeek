#pragma once

#include <string>
#include <vector>

namespace pixpeek {

class WinIntegration {
public:
    static std::vector<std::wstring> DefaultSupportedExtensions();

    // Non-elevated HKCU\Software\Microsoft\Windows\CurrentVersion\Run\PixPeek
    static bool IsAutostartEnabled();
    static bool SetAutostartEnabled(bool enable, const std::wstring& exePath);

    // Non-elevated HKCU registration: Applications\PixPeek.exe ("Открыть с помощью"),
    // ProgIDs PixPeek.<ext>, OpenWithProgids, Capabilities\FileAssociations, RegisteredApplications
    static bool RegisterFileAssociations(const std::vector<std::wstring>& exts,
                                         const std::wstring& exePath);
    static bool UnregisterFileAssociations(const std::vector<std::wstring>& exts);
    static bool AreFileAssociationsRegistered();

    // Launches Windows Default Apps settings page for PixPeek
    static bool OpenWindowsDefaultAppsSettings();

    // Updates Windows Taskbar Jump List ("Недавние файлы") with up to maxItems (default 5)
    // recently opened photos so they can be launched directly by right-clicking the taskbar icon.
    static bool UpdateTaskbarJumpList(const std::vector<std::wstring>& recentFiles,
                                      const std::wstring& exePath = L"",
                                      size_t maxItems = 5);
};

} // namespace pixpeek
