#include "UtfUtils.h"
#include <algorithm>
#include <cwctype>
#include <shlobj.h>
#include <windows.h>

namespace pixpeek {

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                  nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                        &out[0], len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& u8) {
    if (u8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()),
                                  nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()),
                        &out[0], len);
    return out;
}

std::wstring ToLower(std::wstring s) {
    for (auto& ch : s) {
        ch = static_cast<wchar_t>(::towlower(ch));
    }
    return s;
}

std::wstring Trim(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && ::iswspace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && ::iswspace(s[end - 1])) --end;
    return s.substr(start, end - start);
}

std::string TrimUtf8(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n'))
        ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n'))
        --end;
    return s.substr(start, end - start);
}

std::wstring GetExePath() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, &buf[0], static_cast<DWORD>(buf.size()));
        if (n == 0) return {};
        if (n < buf.size()) {
            buf.resize(n);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
}

std::wstring GetExeDirectory() {
    return GetDirectoryName(GetExePath());
}

std::wstring GetAppDataDirectory() {
    PWSTR appData = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &appData)) && appData) {
        result = JoinPath(appData, L"PixPeek");
        CoTaskMemFree(appData);
    } else {
        wchar_t buf[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH) > 0) {
            result = JoinPath(buf, L"PixPeek");
        }
    }
    return result;
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L'\\' + b;
}

std::wstring GetDirectoryName(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return {};
    if (pos == 2 && path.size() >= 3 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, pos);
}

std::wstring GetFileName(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return path;
    return path.substr(pos + 1);
}

std::wstring GetFileStem(const std::wstring& path) {
    std::wstring name = GetFileName(path);
    size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot == 0) return name;
    return name.substr(0, dot);
}

std::wstring GetExtensionLower(const std::wstring& path) {
    std::wstring name = GetFileName(path);
    size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 >= name.size()) return {};
    return ToLower(name.substr(dot + 1));
}

std::wstring ResolveAbsolutePath(const std::wstring& path, const std::wstring& baseDir) {
    if (path.empty()) return {};
    std::wstring candidate = path;
    bool isRelative = true;
    if (candidate.size() >= 2 && (candidate[1] == L':' || (candidate[0] == L'\\' && candidate[1] == L'\\'))) {
        isRelative = false;
    } else if (!candidate.empty() && (candidate[0] == L'\\' || candidate[0] == L'/')) {
        isRelative = false;
    }
    if (isRelative && !baseDir.empty()) {
        candidate = JoinPath(baseDir, candidate);
    }
    DWORD needed = GetFullPathNameW(candidate.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return candidate;
    std::wstring out(needed, L'\0');
    DWORD len = GetFullPathNameW(candidate.c_str(), needed, &out[0], nullptr);
    if (len == 0) return candidate;
    out.resize(len);
    return out;
}

bool FileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirectoryExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool EnsureDirectoryExists(const std::wstring& path) {
    if (path.empty()) return false;
    if (DirectoryExists(path)) return true;
    int rc = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS;
}

bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 1024LL * 1024LL * 1024LL) {
        CloseHandle(h);
        return false;
    }
    outBytes.resize(static_cast<size_t>(sz.QuadPart));
    size_t offset = 0;
    while (offset < outBytes.size()) {
        DWORD toRead = static_cast<DWORD>(std::min<size_t>(outBytes.size() - offset, 16 * 1024 * 1024));
        DWORD read = 0;
        if (!ReadFile(h, outBytes.data() + offset, toRead, &read, nullptr) || read == 0) {
            CloseHandle(h);
            outBytes.clear();
            return false;
        }
        offset += read;
    }
    CloseHandle(h);
    return true;
}

bool WriteFileAtomic(const std::wstring& path, const void* data, size_t bytes) {
    std::wstring dir = GetDirectoryName(path);
    if (!dir.empty() && !EnsureDirectoryExists(dir)) {
        return false;
    }
    std::wstring tmpPath = path + L".tmp." + std::to_wstring(GetCurrentProcessId()) +
                           L"." + std::to_wstring(GetTickCount64());
    HANDLE h = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    const uint8_t* ptr = static_cast<const uint8_t*>(data);
    size_t offset = 0;
    bool ok = true;
    while (offset < bytes) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(bytes - offset, 16 * 1024 * 1024));
        DWORD written = 0;
        if (!WriteFile(h, ptr + offset, chunk, &written, nullptr) || written != chunk) {
            ok = false;
            break;
        }
        offset += written;
    }
    if (ok) {
        FlushFileBuffers(h);
    }
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

} // namespace pixpeek
