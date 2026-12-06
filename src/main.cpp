#include "CliParser.h"
#include "IniConfig.h"
#include "ResidentHost.h"
#include "WinIntegration.h"
#include "core/ParallelFor.h"
#include "core/UtfUtils.h"
#include <objbase.h>
#include <windows.h>

#ifdef PIXPEEK_HAS_UI
#include "ui/ViewerWindow.h"
#endif

#ifdef PIXPEEK_HAS_CODECS
#include "CodecService.h"
#endif

#ifdef PIXPEEK_HAS_TOOLS
#include "ToolsApi.h"
#endif

namespace {

int g_activeViewers = 0;

void OnViewerOpened() {
    ++g_activeViewers;
    pixpeek::ResidentHost::NotifyViewerCountChanged(g_activeViewers);
}

void OnViewerClosed() {
    if (g_activeViewers > 0) --g_activeViewers;
    pixpeek::ResidentHost::NotifyViewerCountChanged(g_activeViewers);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int) {
    // Ultra-fast zero-DLL empty-launch handoff: bypasses CLI parsing, COM, Shell32, INI completely!
    const wchar_t* argScan = lpCmdLine;
    while (argScan && (*argScan == L' ' || *argScan == L'\t')) ++argScan;
    if (!argScan || !*argScan) {
        pixpeek::CliOptions emptyOpts;
        if (pixpeek::ResidentHost::TryHandoffToExisting(emptyOpts)) {
            return 0;
        }
    }

    pixpeek::CliOptions opts = pixpeek::CliParser::ParseCommandLine(GetCommandLineW());

    if (opts.killResident) {
        pixpeek::ResidentHost::SendKillCommand();
        return 0;
    }

    // Ultra-fast zero-IO handoff path: BEFORE CoInitializeEx, BEFORE INI probe/parse!
    if (!opts.isResident && !opts.noResident && opts.convertTarget.empty() && opts.iniOverride.empty()) {
        if (pixpeek::ResidentHost::TryHandoffToExisting(opts)) {
            return 0;
        }
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

#ifdef PIXPEEK_HAS_TOOLS
    if (!opts.convertTarget.empty()) {
        int rc = pixpeek::ToolsApi::RunHeadlessBatchFromCli(opts);
        CoUninitialize();
        return rc;
    }
#endif

    pixpeek::IniResolution iniRes = pixpeek::IniConfig::ResolvePath(opts.iniOverride);
    pixpeek::AppSettings settings;
    pixpeek::IniConfig ini;
    ini.Load(iniRes, settings);

    if (opts.isResident) {
        if (pixpeek::ResidentHost::IsResidentRunning()) {
            CoUninitialize();
            return 0;
        }
#ifdef PIXPEEK_HAS_UI
        // Pre-warm 1 hidden parked viewer window at resident startup so even the
        // very first launch opens in ~10 ms (and idle trim keeps RAM at ~0.2 MB).
        pixpeek::ViewerWindow::PrewarmHiddenWindow(hInstance, iniRes);
#endif
        int rc = pixpeek::ResidentHost::RunResidentLoop(
            false,
            opts,
            [&](const pixpeek::CliOptions& req) {
#ifdef PIXPEEK_HAS_UI
                pixpeek::ViewerWindow::OpenNewWindow(hInstance, req, iniRes, &OnViewerOpened, &OnViewerClosed);
#else
                (void)req;
#endif
            },
            []() {
                pixpeek::ParallelPool::Shutdown();
#ifdef PIXPEEK_HAS_CODECS
                pixpeek::CodecService::TrimAndUnloadIdlePlugins();
#endif
            },
            &g_activeViewers,
            [](MSG* msg) -> bool {
#ifdef PIXPEEK_HAS_UI
                return pixpeek::ViewerWindow::TranslateActiveAccelerator(msg);
#else
                (void)msg;
                return false;
#endif
            });
#ifdef PIXPEEK_HAS_UI
        pixpeek::ViewerWindow::DestroyParkedWindow();
#endif
        pixpeek::ParallelPool::Shutdown();
#ifdef PIXPEEK_HAS_CODECS
        pixpeek::CodecService::TrimAndUnloadIdlePlugins();
#endif
        ExitProcess(static_cast<UINT>(rc));
    }

    // Single-instance / resident handoff when resident is alive
    if (!opts.noResident && (settings.residentMode || opts.oneInstance)) {
        if (pixpeek::ResidentHost::IsResidentRunning()) {
            if (pixpeek::ResidentHost::TryHandoffToExisting(opts)) {
                CoUninitialize();
                return 0;
            }
        }
    }

    // If resident mode is enabled by default and no resident is running yet,
    // become the resident directly so zero double-launch delay occurs.
    if (!opts.noResident && settings.residentMode) {
        int rc = pixpeek::ResidentHost::RunResidentLoop(
            true,
            opts,
            [&](const pixpeek::CliOptions& req) {
#ifdef PIXPEEK_HAS_UI
                pixpeek::ViewerWindow::OpenNewWindow(hInstance, req, iniRes, &OnViewerOpened, &OnViewerClosed);
#else
                (void)req;
#endif
            },
            []() {
                pixpeek::ParallelPool::Shutdown();
#ifdef PIXPEEK_HAS_CODECS
                pixpeek::CodecService::TrimAndUnloadIdlePlugins();
#endif
            },
            &g_activeViewers,
            [](MSG* msg) -> bool {
#ifdef PIXPEEK_HAS_UI
                return pixpeek::ViewerWindow::TranslateActiveAccelerator(msg);
#else
                (void)msg;
                return false;
#endif
            });
#ifdef PIXPEEK_HAS_UI
        pixpeek::ViewerWindow::DestroyParkedWindow();
#endif
        pixpeek::ParallelPool::Shutdown();
#ifdef PIXPEEK_HAS_CODECS
        pixpeek::CodecService::TrimAndUnloadIdlePlugins();
#endif
        ExitProcess(static_cast<UINT>(rc));
    }

#ifdef PIXPEEK_HAS_UI
    // Standalone non-resident mode
    pixpeek::ViewerWindow::OpenNewWindow(hInstance, opts, iniRes, &OnViewerOpened, &OnViewerClosed);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!pixpeek::ViewerWindow::TranslateActiveAccelerator(&msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
#endif

    pixpeek::ParallelPool::Shutdown();
#ifdef PIXPEEK_HAS_CODECS
    pixpeek::CodecService::TrimAndUnloadIdlePlugins();
#endif
    ExitProcess(0);
}
