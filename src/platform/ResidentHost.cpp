#include "ResidentHost.h"
#include "../core/UtfUtils.h"
#include <cstring>
#include <windows.h>

namespace pixpeek {

namespace {

constexpr uint32_t kPipeMagic = 0x50495850u; // 'PIXP'
constexpr uint32_t kCmdOpen = 1u;
constexpr uint32_t kCmdKill = 2u;
constexpr UINT_PTR kIdleTrimTimerId = 1001;
constexpr UINT kIdleTrimDelayMs = 3000;
constexpr UINT WM_PIXPEEK_TRIM_CHECK = WM_APP + 10;
constexpr UINT WM_PIXPEEK_FAST_OPEN_EMPTY = WM_APP + 11;
constexpr ULONG_PTR kCopyDataOpenMagic = 0x50495850u;

HWND g_anchorHwnd = nullptr;
int* g_activeViewerCounter = nullptr;
ResidentHost::IdleTrimCallback g_idleTrimCb;
ResidentHost::OpenRequestCallback g_onOpenCb;
bool g_thisProcessIsResident = false;

DWORD GetCurrentSessionId() {
    DWORD sid = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &sid);
    return sid;
}

std::wstring GetAnchorWindowTitle() {
    return L"PixPeekResident_" + std::to_wstring(GetCurrentSessionId());
}

void AppendU32(std::vector<uint8_t>& buf, uint32_t v) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    buf.insert(buf.end(), p, p + 4);
}

void AppendI32(std::vector<uint8_t>& buf, int32_t v) {
    AppendU32(buf, static_cast<uint32_t>(v));
}

void AppendBool(std::vector<uint8_t>& buf, bool v) {
    buf.push_back(v ? 1 : 0);
}

void AppendWStr(std::vector<uint8_t>& buf, const std::wstring& s) {
    uint32_t len = static_cast<uint32_t>(s.size());
    AppendU32(buf, len);
    if (len > 0) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(s.data());
        buf.insert(buf.end(), p, p + len * sizeof(wchar_t));
    }
}

bool ReadU32(const uint8_t*& cur, const uint8_t* end, uint32_t& out) {
    if (static_cast<size_t>(end - cur) < 4) return false;
    std::memcpy(&out, cur, 4);
    cur += 4;
    return true;
}

bool ReadI32(const uint8_t*& cur, const uint8_t* end, int32_t& out) {
    uint32_t u = 0;
    if (!ReadU32(cur, end, u)) return false;
    out = static_cast<int32_t>(u);
    return true;
}

bool ReadBool(const uint8_t*& cur, const uint8_t* end, bool& out) {
    if (cur >= end) return false;
    out = (*cur != 0);
    ++cur;
    return true;
}

bool ReadWStr(const uint8_t*& cur, const uint8_t* end, std::wstring& out) {
    uint32_t len = 0;
    if (!ReadU32(cur, end, len)) return false;
    if (len > 32768u || static_cast<size_t>(end - cur) < static_cast<size_t>(len) * sizeof(wchar_t)) {
        return false;
    }
    out.resize(len);
    if (len > 0) {
        std::memcpy(&out[0], cur, len * sizeof(wchar_t));
        cur += len * sizeof(wchar_t);
    }
    return true;
}

std::vector<uint8_t> SerializeCommand(uint32_t cmdType, const CliOptions& opts) {
    std::vector<uint8_t> body;
    body.reserve(512);
    AppendU32(body, kPipeMagic);
    AppendU32(body, cmdType);
    AppendBool(body, opts.fullscreen);
    AppendBool(body, opts.fullscreenExit);
    AppendBool(body, opts.bestFitDesktop);
    AppendBool(body, opts.openThumbs);
    AppendBool(body, opts.clipPaste);
    AppendBool(body, opts.hasHideMask);
    AppendI32(body, opts.hideMask);
    AppendBool(body, opts.hasPos);
    AppendI32(body, opts.posX);
    AppendI32(body, opts.posY);
    AppendI32(body, opts.pageNumber);
    AppendWStr(body, opts.workingDir);
    AppendWStr(body, opts.inputPath);
    AppendWStr(body, opts.iniOverride);
    AppendWStr(body, opts.titleOverride);
    AppendWStr(body, opts.slideshowTarget);
    AppendBool(body, opts.slideshowRandom);
    AppendU32(body, static_cast<uint32_t>(opts.extraFiles.size()));
    for (const auto& f : opts.extraFiles) {
        AppendWStr(body, f);
    }

    std::vector<uint8_t> frame;
    frame.reserve(4 + body.size());
    AppendU32(frame, static_cast<uint32_t>(body.size()));
    frame.insert(frame.end(), body.begin(), body.end());
    return frame;
}

bool DeserializeCommand(const uint8_t* data, size_t size, uint32_t& outCmdType, CliOptions& outOpts) {
    const uint8_t* cur = data;
    const uint8_t* end = data + size;
    uint32_t magic = 0;
    if (!ReadU32(cur, end, magic) || magic != kPipeMagic) return false;
    if (!ReadU32(cur, end, outCmdType)) return false;
    if (!ReadBool(cur, end, outOpts.fullscreen)) return false;
    if (!ReadBool(cur, end, outOpts.fullscreenExit)) return false;
    if (!ReadBool(cur, end, outOpts.bestFitDesktop)) return false;
    if (!ReadBool(cur, end, outOpts.openThumbs)) return false;
    if (!ReadBool(cur, end, outOpts.clipPaste)) return false;
    if (!ReadBool(cur, end, outOpts.hasHideMask)) return false;
    if (!ReadI32(cur, end, outOpts.hideMask)) return false;
    if (!ReadBool(cur, end, outOpts.hasPos)) return false;
    if (!ReadI32(cur, end, outOpts.posX)) return false;
    if (!ReadI32(cur, end, outOpts.posY)) return false;
    if (!ReadI32(cur, end, outOpts.pageNumber)) return false;
    if (!ReadWStr(cur, end, outOpts.workingDir)) return false;
    if (!ReadWStr(cur, end, outOpts.inputPath)) return false;
    if (!ReadWStr(cur, end, outOpts.iniOverride)) return false;
    if (!ReadWStr(cur, end, outOpts.titleOverride)) return false;
    if (!ReadWStr(cur, end, outOpts.slideshowTarget)) return false;
    if (!ReadBool(cur, end, outOpts.slideshowRandom)) return false;
    uint32_t extraCount = 0;
    if (!ReadU32(cur, end, extraCount) || extraCount > 1024) return false;
    outOpts.extraFiles.clear();
    for (uint32_t i = 0; i < extraCount; ++i) {
        std::wstring s;
        if (!ReadWStr(cur, end, s)) return false;
        outOpts.extraFiles.push_back(std::move(s));
    }
    return true;
}

bool WriteExact(HANDLE hPipe, const void* data, DWORD bytes) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    DWORD sent = 0;
    while (sent < bytes) {
        DWORD chunk = 0;
        if (!WriteFile(hPipe, p + sent, bytes - sent, &chunk, nullptr) || chunk == 0) {
            return false;
        }
        sent += chunk;
    }
    return true;
}

bool ReadExact(HANDLE hPipe, void* data, DWORD bytes) {
    uint8_t* p = static_cast<uint8_t*>(data);
    DWORD got = 0;
    while (got < bytes) {
        DWORD chunk = 0;
        if (!ReadFile(hPipe, p + got, bytes - got, &chunk, nullptr) || chunk == 0) {
            return false;
        }
        got += chunk;
    }
    return true;
}

HANDLE CreateListeningPipe(const std::wstring& pipeName, OVERLAPPED& ov, bool& outConnectedImmediately) {
    outConnectedImmediately = false;
    HANDLE hPipe = CreateNamedPipeW(
        pipeName.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        PIPE_UNLIMITED_INSTANCES,
        4096,
        65536,
        0,
        nullptr);
    if (hPipe == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    ResetEvent(ov.hEvent);
    BOOL ok = ConnectNamedPipe(hPipe, &ov);
    if (ok) {
        outConnectedImmediately = true;
    } else {
        DWORD err = GetLastError();
        if (err == ERROR_PIPE_CONNECTED) {
            outConnectedImmediately = true;
        } else if (err != ERROR_IO_PENDING) {
            CloseHandle(hPipe);
            return INVALID_HANDLE_VALUE;
        }
    }
    return hPipe;
}

bool HandleConnectedPipe(HANDLE hPipe,
                         const ResidentHost::OpenRequestCallback& onOpen,
                         bool& outShouldQuit) {
    outShouldQuit = false;
    // Send greeting { magic, residentPid } so launcher can AllowSetForegroundWindow
    uint32_t greeting[2] = { kPipeMagic, GetCurrentProcessId() };
    OVERLAPPED ovW{};
    ovW.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD written = 0;
    if (!WriteFile(hPipe, greeting, sizeof(greeting), &written, &ovW)) {
        if (GetLastError() == ERROR_IO_PENDING) {
            WaitForSingleObject(ovW.hEvent, 1000);
            GetOverlappedResult(hPipe, &ovW, &written, FALSE);
        }
    }
    FlushFileBuffers(hPipe);
    CloseHandle(ovW.hEvent);

    // Read 4-byte payload size using overlapped read with 1000ms timeout
    auto readOverlappedExact = [hPipe](void* buf, DWORD len) -> bool {
        uint8_t* dst = static_cast<uint8_t*>(buf);
        DWORD total = 0;
        while (total < len) {
            OVERLAPPED ovR{};
            ovR.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            DWORD got = 0;
            BOOL ok = ReadFile(hPipe, dst + total, len - total, &got, &ovR);
            if (!ok) {
                DWORD err = GetLastError();
                if (err == ERROR_IO_PENDING) {
                    if (WaitForSingleObject(ovR.hEvent, 1500) != WAIT_OBJECT_0 ||
                        !GetOverlappedResult(hPipe, &ovR, &got, FALSE)) {
                        CancelIo(hPipe);
                        CloseHandle(ovR.hEvent);
                        return false;
                    }
                } else {
                    CloseHandle(ovR.hEvent);
                    return false;
                }
            }
            CloseHandle(ovR.hEvent);
            if (got == 0) return false;
            total += got;
        }
        return true;
    };

    uint32_t msgLen = 0;
    if (!readOverlappedExact(&msgLen, sizeof(msgLen)) || msgLen == 0 || msgLen > 256 * 1024) {
        return false;
    }

    std::vector<uint8_t> payload(msgLen);
    if (!readOverlappedExact(payload.data(), msgLen)) {
        return false;
    }

    uint32_t cmdType = 0;
    CliOptions opts;
    if (!DeserializeCommand(payload.data(), payload.size(), cmdType, opts)) {
        return false;
    }

    // Send ACK immediately before invoking UI handler so launcher exits fast
    uint32_t ack = kPipeMagic;
    OVERLAPPED ovAck{};
    ovAck.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD ackWritten = 0;
    if (!WriteFile(hPipe, &ack, sizeof(ack), &ackWritten, &ovAck)) {
        if (GetLastError() == ERROR_IO_PENDING) {
            WaitForSingleObject(ovAck.hEvent, 500);
        }
    }
    FlushFileBuffers(hPipe);
    CloseHandle(ovAck.hEvent);

    if (cmdType == kCmdKill) {
        outShouldQuit = true;
    } else if (cmdType == kCmdOpen && onOpen) {
        if (g_anchorHwnd) {
            KillTimer(g_anchorHwnd, kIdleTrimTimerId);
        }
        onOpen(opts);
    }
    return true;
}

LRESULT CALLBACK AnchorWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_TIMER:
        if (wParam == kIdleTrimTimerId) {
            KillTimer(hwnd, kIdleTrimTimerId);
            if (!g_activeViewerCounter || *g_activeViewerCounter <= 0) {
                if (g_idleTrimCb) g_idleTrimCb();
                HeapCompact(GetProcessHeap(), 0);
                SetProcessWorkingSetSizeEx(GetCurrentProcess(),
                                           static_cast<SIZE_T>(-1),
                                           static_cast<SIZE_T>(-1),
                                           0);
            }
            return 0;
        }
        break;
    case WM_PIXPEEK_TRIM_CHECK:
        if (!g_activeViewerCounter || *g_activeViewerCounter <= 0) {
            SetTimer(hwnd, kIdleTrimTimerId, kIdleTrimDelayMs, nullptr);
        } else {
            KillTimer(hwnd, kIdleTrimTimerId);
        }
        return 0;
    case WM_PIXPEEK_FAST_OPEN_EMPTY:
        KillTimer(hwnd, kIdleTrimTimerId);
        if (g_onOpenCb) {
            CliOptions emptyOpts;
            g_onOpenCb(emptyOpts);
        }
        return 1;
    case WM_COPYDATA: {
        const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
        if (cds && cds->dwData == kCopyDataOpenMagic && cds->lpData && cds->cbData > 4) {
            const auto* bytes = static_cast<const uint8_t*>(cds->lpData);
            uint32_t cmdType = 0;
            CliOptions opts;
            if (DeserializeCommand(bytes + 4, cds->cbData - 4, cmdType, opts)) {
                ReplyMessage(TRUE);
                if (cmdType == kCmdOpen && g_onOpenCb) {
                    KillTimer(hwnd, kIdleTrimTimerId);
                    g_onOpenCb(opts);
                } else if (cmdType == kCmdKill) {
                    PostQuitMessage(0);
                }
                return TRUE;
            }
        }
        return FALSE;
    }
    case WM_CLOSE:
        PostQuitMessage(0);
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wParam) {
            PostQuitMessage(0);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool SendPipeCommand(uint32_t cmdType, const CliOptions& opts, DWORD timeoutMs) {
    std::wstring pipeName = ResidentHost::GetPipeName();
    ULONGLONG startTick = GetTickCount64();
    HANDLE hPipe = INVALID_HANDLE_VALUE;

    for (;;) {
        hPipe = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_EXISTING, 0, nullptr);
        if (hPipe != INVALID_HANDLE_VALUE) break;

        DWORD err = GetLastError();
        if (err != ERROR_PIPE_BUSY) {
            return false;
        }
        ULONGLONG elapsed = GetTickCount64() - startTick;
        if (elapsed >= timeoutMs) return false;
        WaitNamedPipeW(pipeName.c_str(), static_cast<DWORD>(timeoutMs - elapsed));
    }

    uint32_t greeting[2]{};
    if (!ReadExact(hPipe, greeting, sizeof(greeting)) || greeting[0] != kPipeMagic) {
        CloseHandle(hPipe);
        return false;
    }

    // Grant foreground activation rights to the resident process before waking a viewer window
    if (greeting[1] != 0) {
        AllowSetForegroundWindow(greeting[1]);
    }

    std::vector<uint8_t> packet = SerializeCommand(cmdType, opts);
    if (!WriteExact(hPipe, packet.data(), static_cast<DWORD>(packet.size()))) {
        CloseHandle(hPipe);
        return false;
    }

    uint32_t ack = 0;
    bool ok = ReadExact(hPipe, &ack, sizeof(ack)) && ack == kPipeMagic;
    CloseHandle(hPipe);
    return ok;
}

} // namespace

std::wstring ResidentHost::GetMutexName() {
    return L"Local\\PixPeek_Resident_" + std::to_wstring(GetCurrentSessionId());
}

std::wstring ResidentHost::GetPipeName() {
    return L"\\\\.\\pipe\\PixPeek_" + std::to_wstring(GetCurrentSessionId()) + L"_Cmd";
}

bool ResidentHost::IsResidentRunning() {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, GetMutexName().c_str());
    if (h) {
        CloseHandle(h);
        return true;
    }
    return false;
}

bool ResidentHost::IsThisProcessResident() noexcept {
    return g_thisProcessIsResident;
}

bool ResidentHost::TryHandoffToExisting(const CliOptions& opts, DWORD timeoutMs) {
    // Ultra-fast zero-pipe handoff via HWND_MESSAGE anchor (< 0.1 ms IPC!)
    std::wstring title = GetAnchorWindowTitle();
    HWND anchor = FindWindowExW(HWND_MESSAGE, nullptr, L"PixPeekResidentAnchor", title.c_str());
    if (anchor) {
        DWORD resPid = 0;
        GetWindowThreadProcessId(anchor, &resPid);
        if (resPid != 0) {
            AllowSetForegroundWindow(resPid);
        }
        const bool isPlainEmpty = opts.inputPath.empty() && opts.extraFiles.empty() &&
                                  opts.iniOverride.empty() && opts.titleOverride.empty() &&
                                  opts.slideshowTarget.empty() && !opts.fullscreen &&
                                  !opts.bestFitDesktop && !opts.openThumbs && !opts.clipPaste &&
                                  !opts.hasHideMask && !opts.hasPos && !opts.hasDisplay;
        if (isPlainEmpty) {
            if (PostMessageW(anchor, WM_PIXPEEK_FAST_OPEN_EMPTY, 0, 0)) {
                return true;
            }
        } else {
            std::vector<uint8_t> packet = SerializeCommand(kCmdOpen, opts);
            COPYDATASTRUCT cds{};
            cds.dwData = kCopyDataOpenMagic;
            cds.cbData = static_cast<DWORD>(packet.size());
            cds.lpData = packet.data();
            DWORD_PTR res = 0;
            if (SendMessageTimeoutW(anchor, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                                    SMTO_ABORTIFHUNG | SMTO_NORMAL, timeoutMs, &res) && res != 0) {
                return true;
            }
        }
    }
    return SendPipeCommand(kCmdOpen, opts, timeoutMs);
}

bool ResidentHost::SendKillCommand(DWORD timeoutMs) {
    std::wstring title = GetAnchorWindowTitle();
    HWND anchor = FindWindowExW(HWND_MESSAGE, nullptr, L"PixPeekResidentAnchor", title.c_str());
    if (anchor) {
        if (PostMessageW(anchor, WM_CLOSE, 0, 0)) {
            return true;
        }
    }
    CliOptions empty;
    return SendPipeCommand(kCmdKill, empty, timeoutMs);
}

void ResidentHost::NotifyViewerCountChanged(int count) {
    if (!g_anchorHwnd) return;
    if (count <= 0) {
        PostMessageW(g_anchorHwnd, WM_PIXPEEK_TRIM_CHECK, 0, 0);
    } else {
        KillTimer(g_anchorHwnd, kIdleTrimTimerId);
    }
}

int ResidentHost::RunResidentLoop(bool initiallyOpenViewer,
                                  const CliOptions& initialOpts,
                                  OpenRequestCallback onOpen,
                                  IdleTrimCallback onIdleTrim,
                                  int* activeViewerCounter,
                                  MessageFilterCallback msgFilter) {
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, GetMutexName().c_str());
    if (!hMutex) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

    g_thisProcessIsResident = true;
    g_activeViewerCounter = activeViewerCounter;
    g_idleTrimCb = std::move(onIdleTrim);
    g_onOpenCb = onOpen;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = AnchorWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PixPeekResidentAnchor";
    RegisterClassExW(&wc);

    // Hidden message-only anchor window: zero taskbar entry, zero tray icon, 0% CPU.
    std::wstring anchorTitle = GetAnchorWindowTitle();
    g_anchorHwnd = CreateWindowExW(0, wc.lpszClassName, anchorTitle.c_str(), 0,
                                   0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);

    HANDLE hConnectEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    OVERLAPPED ov{};
    ov.hEvent = hConnectEvent;

    std::wstring pipeName = GetPipeName();
    bool connectedNow = false;
    HANDLE hPipe = CreateListeningPipe(pipeName, ov, connectedNow);

    if (initiallyOpenViewer && onOpen) {
        onOpen(initialOpts);
    } else {
        // Trim initial process startup working set gently once message-only anchor is ready
        SetTimer(g_anchorHwnd, kIdleTrimTimerId, 1500, nullptr);
    }

    int exitCode = 0;
    bool running = true;
    while (running) {
        if (connectedNow && hPipe != INVALID_HANDLE_VALUE) {
            connectedNow = false;
            bool nextConnected = false;
            HANDLE hNext = CreateListeningPipe(pipeName, ov, nextConnected);
            bool shouldQuit = false;
            HandleConnectedPipe(hPipe, onOpen, shouldQuit);
            DisconnectNamedPipe(hPipe);
            CloseHandle(hPipe);
            hPipe = hNext;
            connectedNow = nextConnected;
            if (shouldQuit) {
                running = false;
                break;
            }
            continue;
        }

        // Process any queued Win32 messages first
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                exitCode = static_cast<int>(msg.wParam);
                running = false;
                break;
            }
            if (msgFilter && msgFilter(&msg)) {
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        DWORD waitCount = (hConnectEvent != nullptr && hPipe != INVALID_HANDLE_VALUE) ? 1u : 0u;
        DWORD res = MsgWaitForMultipleObjectsEx(waitCount,
                                                waitCount ? &hConnectEvent : nullptr,
                                                INFINITE,
                                                QS_ALLINPUT,
                                                MWMO_INPUTAVAILABLE);
        if (waitCount == 1 && res == WAIT_OBJECT_0) {
            DWORD dummy = 0;
            if (GetOverlappedResult(hPipe, &ov, &dummy, FALSE)) {
                connectedNow = true;
            } else {
                CloseHandle(hPipe);
                hPipe = CreateListeningPipe(pipeName, ov, connectedNow);
            }
        }
    }

    if (hPipe != INVALID_HANDLE_VALUE) {
        CancelIo(hPipe);
        CloseHandle(hPipe);
    }
    if (hConnectEvent) CloseHandle(hConnectEvent);
    if (g_anchorHwnd) {
        DestroyWindow(g_anchorHwnd);
        g_anchorHwnd = nullptr;
    }
    g_activeViewerCounter = nullptr;
    g_idleTrimCb = nullptr;
    g_onOpenCb = nullptr;
    g_thisProcessIsResident = false;
    ReleaseMutex(hMutex);
    CloseHandle(hMutex);
    return exitCode;
}

} // namespace pixpeek
