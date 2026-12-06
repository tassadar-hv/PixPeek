#pragma once

#include "CliParser.h"
#include <functional>
#include <string>

namespace pixpeek {

class ResidentHost {
public:
    using OpenRequestCallback = std::function<void(const CliOptions& opts)>;
    using IdleTrimCallback = std::function<void()>;
    using MessageFilterCallback = std::function<bool(MSG* msg)>;

    // Computes per-user session mutex and named pipe names
    static std::wstring GetMutexName();
    static std::wstring GetPipeName();

    // Returns true if another resident instance is already alive
    static bool IsResidentRunning();
    static bool IsThisProcessResident() noexcept;

    // Connects to the running resident process, passes AllowSetForegroundWindow(residentPid),
    // sends serialized CliOptions, waits for ACK, and returns true on success.
    static bool TryHandoffToExisting(const CliOptions& opts, DWORD timeoutMs = 1500);

    // Sends /killmesoftly command over named pipe to running resident
    static bool SendKillCommand(DWORD timeoutMs = 1500);

    // Runs the trayless hidden resident event loop (zero Shell_NotifyIconW, zero visible UI).
    // Returns exit code when WM_QUIT / kill command is received.
    static int RunResidentLoop(bool initiallyOpenViewer,
                               const CliOptions& initialOpts,
                               OpenRequestCallback onOpen,
                               IdleTrimCallback onIdleTrim,
                               int* activeViewerCounter,
                               MessageFilterCallback msgFilter = nullptr);

    // Should be called by main loop when active viewer count transitions to 0
    static void NotifyViewerCountChanged(int count);
};

} // namespace pixpeek
