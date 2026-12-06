#include "PluginManager.h"
#include "UiLang.h"
#include "../core/UtfUtils.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <windows.h>
#include <zlib.h>

namespace pixpeek {

namespace {

struct LoadedPlugin {
    HMODULE hMod = nullptr;
    std::wstring dllName;
    PFN_pp_get_api_version fnVersion = nullptr;
    PFN_pp_decode_file fnDecode = nullptr;
    PFN_pp_decode_page fnDecodePage = nullptr;
    PFN_pp_encode_file fnEncode = nullptr;
    PFN_pp_free_result fnFree = nullptr;
    PFN_pp_trim_caches fnTrim = nullptr;
};

std::mutex g_pluginMutex;
std::unordered_map<int, LoadedPlugin> g_plugins;
int g_decodesInFlight = 0; // guarded by g_pluginMutex: never FreeLibrary under a running decode

struct InFlightGuard {
    ~InFlightGuard() {
        std::lock_guard<std::mutex> lock(g_pluginMutex);
        --g_decodesInFlight;
    }
};

const wchar_t* DllNameForFormat(ImageFormat fmt) {
    switch (fmt) {
    case ImageFormat::Heic: return L"pp_heif.dll";
    case ImageFormat::Avif: return L"pp_avif.dll";
    case ImageFormat::Raw:  return L"pp_raw.dll";
    case ImageFormat::Svg:
    case ImageFormat::Svgz: return L"pp_svg.dll";
    case ImageFormat::Jp2:  return L"pp_jp2.dll";
    case ImageFormat::Jls:  return L"pp_jls.dll";
    case ImageFormat::Jxl:  return L"pp_jxl.dll";
    case ImageFormat::Pdf:  return L"pp_pdf.dll";
    case ImageFormat::Ecw:  return L"pp_ecw.dll";
    default: return nullptr;
    }
}

int SlotForFormat(ImageFormat fmt) {
    if (fmt == ImageFormat::Svgz) return static_cast<int>(ImageFormat::Svg);
    return static_cast<int>(fmt);
}

std::wstring GetEmbeddedPluginCacheDir(bool createIfMissing) {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, static_cast<DWORD>(std::size(buf)));
    std::wstring base;
    if (n > 0 && n < std::size(buf)) {
        base = JoinPath(buf, L"PixPeek");
    } else {
        DWORD tn = GetTempPathW(static_cast<DWORD>(std::size(buf)), buf);
        base = (tn > 0 && tn < std::size(buf)) ? JoinPath(buf, L"PixPeek") : GetExeDirectory();
    }
    std::wstring dir = JoinPath(base, L"plugins_cache");
    if (createIfMissing) EnsureDirectoryExists(dir);
    return dir;
}

struct EmbeddedPluginMeta {
    WORD resId;
    const wchar_t* dllName;
};

constexpr EmbeddedPluginMeta kEmbeddedPlugins[] = {
    { 5001, L"pp_heif.dll" },
    { 5002, L"pp_avif.dll" },
    { 5003, L"pp_raw.dll"  },
    { 5004, L"pp_svg.dll"  },
    { 5005, L"pp_jp2.dll"  },
    { 5006, L"pp_jls.dll"  },
    { 5007, L"pp_jxl.dll"  },
    { 5008, L"pp_pdf.dll"  },
    { 5009, L"pp_ecw.dll"  },
};

WORD ResourceIdForFormat(ImageFormat fmt) noexcept {
    switch (fmt) {
    case ImageFormat::Heic: return 5001;
    case ImageFormat::Avif: return 5002;
    case ImageFormat::Raw:  return 5003;
    case ImageFormat::Svg:
    case ImageFormat::Svgz: return 5004;
    case ImageFormat::Jp2:  return 5005;
    case ImageFormat::Jls:  return 5006;
    case ImageFormat::Jxl:  return 5007;
    case ImageFormat::Pdf:  return 5008;
    case ImageFormat::Ecw:  return 5009;
    default: return 0;
    }
}

bool ReadEmbeddedHeader(HMODULE mod, WORD resId,
                        const uint8_t*& outBlob, DWORD& outResSize,
                        uint32_t& outOrigSize, uint32_t& outCrc) noexcept {
    HRSRC hr = FindResourceW(mod, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hr) return false;
    DWORD resSize = SizeofResource(mod, hr);
    if (resSize <= 12) return false;
    HGLOBAL hg = LoadResource(mod, hr);
    if (!hg) return false;
    const auto* blob = static_cast<const uint8_t*>(LockResource(hg));
    if (!blob) return false;

    uint32_t magic = 0, origSize = 0, expectedCrc = 0;
    std::memcpy(&magic, blob + 0, 4);
    std::memcpy(&origSize, blob + 4, 4);
    std::memcpy(&expectedCrc, blob + 8, 4);
    if (magic != 0x4C445A50u || origSize == 0 || origSize > 64u * 1024u * 1024u) {
        return false;
    }
    outBlob = blob;
    outResSize = resSize;
    outOrigSize = origSize;
    outCrc = expectedCrc;
    return true;
}

bool VerifyFileCrc32(const std::wstring& path, uint32_t expectedSize, uint32_t expectedCrc) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fsz{};
    if (!GetFileSizeEx(hf, &fsz) || fsz.QuadPart != static_cast<LONGLONG>(expectedSize)) {
        CloseHandle(hf);
        return false;
    }
    uint8_t chunk[65536];
    uLong crc = crc32(0u, Z_NULL, 0);
    DWORD rd = 0;
    uint64_t total = 0;
    while (ReadFile(hf, chunk, sizeof(chunk), &rd, nullptr) && rd > 0) {
        crc = crc32(crc, chunk, static_cast<uInt>(rd));
        total += rd;
    }
    CloseHandle(hf);
    return total == expectedSize && static_cast<uint32_t>(crc) == expectedCrc;
}

std::wstring MakeUniqueTempPath(const std::wstring& targetPath) {
    static std::atomic<uint32_t> s_seq{ 0 };
    LARGE_INTEGER qpc{};
    QueryPerformanceCounter(&qpc);
    uint32_t seq = ++s_seq;
    wchar_t suffix[96]{};
    swprintf_s(suffix, L".tmp.%lu_%lu_%llX_%u",
               static_cast<unsigned long>(GetCurrentProcessId()),
               static_cast<unsigned long>(GetCurrentThreadId()),
               static_cast<unsigned long long>(qpc.QuadPart),
               static_cast<unsigned>(seq));
    return targetPath + suffix;
}

bool ExtractEmbeddedPlugin(ImageFormat fmt, const wchar_t* dllName, std::wstring& outPath) {
    WORD resId = ResourceIdForFormat(fmt);
    if (resId == 0 || !dllName || !*dllName) return false;

    const uint8_t* blob = nullptr;
    DWORD resSize = 0;
    uint32_t origSize = 0, expectedCrc = 0;
    if (!ReadEmbeddedHeader(GetModuleHandleW(nullptr), resId, blob, resSize, origSize, expectedCrc)) {
        return false;
    }

    wchar_t prefix[16]{};
    swprintf_s(prefix, L"%08X_", expectedCrc);
    std::wstring cacheDir = GetEmbeddedPluginCacheDir(true);
    std::wstring targetPath = JoinPath(cacheDir, std::wstring(prefix) + dllName);

    // Fast hit if already extracted with matching size
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(targetPath.c_str(), GetFileExInfoStandard, &fad) &&
        !(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        uint64_t diskSize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        if (diskSize == origSize) {
            outPath = targetPath;
            return true;
        }
    }

    std::vector<uint8_t> raw(origSize);
    uLongf destLen = static_cast<uLongf>(origSize);
    int zrc = uncompress(raw.data(), &destLen, blob + 12, static_cast<uLong>(resSize - 12));
    if (zrc != Z_OK || destLen != origSize) {
        return false;
    }
    uint32_t actualCrc = static_cast<uint32_t>(crc32(0u, raw.data(), static_cast<uInt>(origSize)));
    if (actualCrc != expectedCrc) {
        return false;
    }

    std::wstring tmpPath = MakeUniqueTempPath(targetPath);
    HANDLE hf = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(hf, raw.data(), static_cast<DWORD>(origSize), &written, nullptr);
    CloseHandle(hf);
    if (!ok || written != origSize) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    if (!MoveFileExW(tmpPath.c_str(), targetPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmpPath.c_str());
        // If another concurrent PixPeek process already placed the exact same DLL (verified by CRC32), succeed!
        if (!VerifyFileCrc32(targetPath, origSize, expectedCrc)) {
            return false;
        }
    }

    outPath = targetPath;
    return true;
}

std::wstring NormalizeFullPath(const std::wstring& path) {
    if (path.empty()) return {};
    DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return path;
    std::wstring full(needed, L'\0');
    DWORD len = GetFullPathNameW(path.c_str(), needed, &full[0], nullptr);
    if (len == 0 || len >= needed) return path;
    full.resize(len);
    return full;
}

bool EnsurePluginLoaded(ImageFormat fmt, LoadedPlugin& outPlugin, std::wstring& outError) {
    const wchar_t* dllName = DllNameForFormat(fmt);
    if (!dllName) {
        outError = i18n::Tr(L"Нет плагина для данного формата.", L"No plugin for this format.");
        return false;
    }
    int slot = SlotForFormat(fmt);
    auto it = g_plugins.find(slot);
    if (it != g_plugins.end() && it->second.hMod) {
        outPlugin = it->second;
        return true;
    }

    // Priority: 1) <exe_dir>\plugins\<dllName> (allows LGPL user override + companion DLLs like libde265.dll)
    //           2) <exe_dir>\<dllName>
    //           3) On-demand extracted embedded RCDATA plugin in %LOCALAPPDATA%\PixPeek\plugins_cache
    std::wstring exeDir = GetExeDirectory();
    std::wstring dllPath = JoinPath(JoinPath(exeDir, L"plugins"), dllName);
    if (!FileExists(dllPath)) {
        std::wstring flat = JoinPath(exeDir, dllName);
        if (FileExists(flat)) {
            dllPath = flat;
        } else {
            std::wstring extracted;
            if (ExtractEmbeddedPlugin(fmt, dllName, extracted)) {
                dllPath = std::move(extracted);
            }
        }
    }

    std::wstring fullDllPath = NormalizeFullPath(dllPath);
    if (fullDllPath.empty() || !FileExists(fullDllPath)) {
        outError = std::wstring(i18n::Tr(L"Не удалось найти декодер ", L"Decoder not found: ")) + dllName;
        return false;
    }

    // Strictly hardened DLL load: only search the plugin's own directory (for companion DLLs like libde265)
    // and System32. Never fall back to unqualified LoadLibraryW (prevents CWD / PATH DLL hijacking).
    HMODULE hMod = LoadLibraryExW(fullDllPath.c_str(), nullptr,
                                  LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!hMod) {
        outError = std::wstring(i18n::Tr(L"Не удалось загрузить декодер ", L"Failed to load decoder ")) + dllName;
        return false;
    }

    LoadedPlugin lp;
    lp.hMod = hMod;
    lp.dllName = dllName;
    lp.fnVersion = reinterpret_cast<PFN_pp_get_api_version>(GetProcAddress(hMod, "pp_get_api_version"));
    lp.fnDecode = reinterpret_cast<PFN_pp_decode_file>(GetProcAddress(hMod, "pp_decode_file"));
    lp.fnDecodePage = reinterpret_cast<PFN_pp_decode_page>(GetProcAddress(hMod, "pp_decode_page"));
    lp.fnEncode = reinterpret_cast<PFN_pp_encode_file>(GetProcAddress(hMod, "pp_encode_file"));
    lp.fnFree = reinterpret_cast<PFN_pp_free_result>(GetProcAddress(hMod, "pp_free_result"));
    lp.fnTrim = reinterpret_cast<PFN_pp_trim_caches>(GetProcAddress(hMod, "pp_trim_caches"));

    if (!lp.fnVersion || !lp.fnDecode || !lp.fnFree || lp.fnVersion() != PIXPEEK_PLUGIN_API_VERSION) {
        FreeLibrary(hMod);
        outError = std::wstring(i18n::Tr(L"Несовместимая версия плагина ", L"Incompatible plugin version ")) + dllName;
        return false;
    }

    g_plugins[slot] = lp;
    outPlugin = lp;
    return true;
}

} // namespace

bool PluginManager::DecodeWithLazyPlugin(ImageFormat fmt,
                                         const std::wstring& path,
                                         uint32_t pageIndex,
                                         uint32_t targetW,
                                         uint32_t targetH,
                                         AnimatedSequence& outSeq,
                                         std::wstring& outError) {
    outSeq.Clear();
    LoadedPlugin lp;
    {
        std::lock_guard<std::mutex> lock(g_pluginMutex);
        if (!EnsurePluginLoaded(fmt, lp, outError)) {
            return false;
        }
        ++g_decodesInFlight; // background preloader may decode while UI trims plugins
    }
    InFlightGuard inFlight;

    PPImageResult res{};
    uint32_t totalPages = 0;
    int32_t rc = 0;
    if (lp.fnDecodePage) {
        rc = lp.fnDecodePage(path.c_str(), pageIndex, targetW, targetH, &res, &totalPages);
    } else {
        rc = lp.fnDecode(path.c_str(), targetW, targetH, &res);
    }
    if (rc != 0 || res.width == 0 || res.height == 0) {
        lp.fnFree(&res);
        outError = L"Ошибка декодирования файла плагином " + lp.dllName;
        return false;
    }

    std::wstring fmtLabel = res.format_name[0] ? std::wstring(res.format_name)
                                               : std::wstring(CodecService::FormatDisplayName(fmt));

    uint32_t frames = res.frame_count > 0 ? res.frame_count : 1u;
    outSeq.isAnimated = (res.is_animated != 0 && frames > 1);
    outSeq.loopCount = res.loop_count;
    if (totalPages > 1 && !outSeq.isAnimated) {
        outSeq.isMultipage = true;
        outSeq.totalPages = totalPages;
        outSeq.activePage = (pageIndex < totalPages) ? pageIndex : 0u;
    } else {
        outSeq.totalPages = frames;
        outSeq.activePage = 0;
    }
    outSeq.metadata.width = res.width;
    outSeq.metadata.height = res.height;
    outSeq.metadata.bpp = res.bpp ? res.bpp : 32;
    outSeq.metadata.formatDesc = fmtLabel;

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        outSeq.metadata.fileSize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    }

    for (uint32_t f = 0; f < frames; ++f) {
        const uint8_t* srcPtr = (frames > 1 && res.frame_buffers && res.frame_buffers[f])
            ? res.frame_buffers[f]
            : res.bgra_pixels;
        if (!srcPtr) break;

        ImageBuffer buf;
        if (!buf.Allocate(res.width, res.height, outSeq.metadata.bpp, res.has_alpha != 0, fmtLabel)) {
            lp.fnFree(&res);
            outError = L"Недостаточно памяти при копировании результата плагина.";
            return false;
        }
        uint32_t srcStride = res.stride ? res.stride : res.width * 4;
        for (uint32_t y = 0; y < res.height; ++y) {
            std::memcpy(buf.Row(y), srcPtr + static_cast<size_t>(y) * srcStride,
                        static_cast<size_t>(res.width) * 4);
        }
        uint32_t delay = (res.frame_delays_ms) ? res.frame_delays_ms[f] : 0u;
        if (outSeq.isAnimated && delay == 0) delay = 100;
        outSeq.frames.push_back(std::move(buf));
        outSeq.delaysMs.push_back(delay);
    }

    lp.fnFree(&res);
    return !outSeq.frames.empty();
}

bool PluginManager::EncodeWithLazyPlugin(ImageFormat fmt,
                                         const std::wstring& path,
                                         const ImageBuffer& img,
                                         int quality,
                                         std::wstring& outError) {
    if (!img.IsValid()) {
        outError = L"Некорректный буфер изображения.";
        return false;
    }
    LoadedPlugin lp;
    {
        std::lock_guard<std::mutex> lock(g_pluginMutex);
        if (!EnsurePluginLoaded(fmt, lp, outError)) {
            return false;
        }
        ++g_decodesInFlight;
    }
    InFlightGuard inFlight;

    if (!lp.fnEncode) {
        outError = L"Плагин " + lp.dllName + L" не поддерживает сохранение.";
        return false;
    }
    EnsureDirectoryExists(GetDirectoryName(path));
    int32_t rc = lp.fnEncode(path.c_str(), img.Pixels(), img.width, img.height,
                             img.strideBytes, img.hasAlpha ? 1u : 0u, quality);
    if (rc != 0) {
        outError = L"Ошибка сохранения файла плагином " + lp.dllName;
        return false;
    }
    return true;
}

void PluginManager::TrimAndUnloadAll() {
    std::lock_guard<std::mutex> lock(g_pluginMutex);
    if (g_decodesInFlight > 0) return; // a decode is running inside a plugin DLL right now
    for (auto& kv : g_plugins) {
        if (kv.second.hMod) {
            if (kv.second.fnTrim) kv.second.fnTrim();
            FreeLibrary(kv.second.hMod);
        }
    }
    g_plugins.clear();
}

void PluginManager::ScheduleStaleCacheCleanup() {
    static std::atomic<bool> s_scheduled{ false };
    if (s_scheduled.exchange(true, std::memory_order_acq_rel)) return;

    std::thread([]() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::wstring cacheDir = GetEmbeddedPluginCacheDir(false);
        if (!DirectoryExists(cacheDir)) return;

        // Collect currently active <CRC>_<dllName> filenames from the 12-byte RCDATA headers
        std::unordered_set<std::wstring> activeNames;
        HMODULE self = GetModuleHandleW(nullptr);
        for (const auto& ep : kEmbeddedPlugins) {
            const uint8_t* blob = nullptr;
            DWORD resSize = 0;
            uint32_t origSize = 0, expectedCrc = 0;
            if (ReadEmbeddedHeader(self, ep.resId, blob, resSize, origSize, expectedCrc)) {
                wchar_t prefix[16]{};
                swprintf_s(prefix, L"%08X_", expectedCrc);
                activeNames.insert(ToLower(std::wstring(prefix) + ep.dllName));
            }
        }
        // If this binary was built without embedded plugins (e.g. unit test exe), do not touch cache
        if (activeNames.empty()) return;

        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW(JoinPath(cacheDir, L"*").c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) return;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring name = fd.cFileName;
            std::wstring lower = ToLower(name);
            bool isDll = (lower.size() > 4 && lower.compare(lower.size() - 4, 4, L".dll") == 0);
            bool isTmp = (lower.find(L".tmp.") != std::wstring::npos);
            if ((isDll && activeNames.find(lower) == activeNames.end()) || isTmp) {
                DeleteFileW(JoinPath(cacheDir, name).c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }).detach();
}

bool PluginManager::IsLoadedForFormat(ImageFormat fmt) {
    std::lock_guard<std::mutex> lock(g_pluginMutex);
    auto it = g_plugins.find(SlotForFormat(fmt));
    return it != g_plugins.end() && it->second.hMod != nullptr;
}

std::vector<std::wstring> PluginManager::LoadedPluginNames() {
    std::lock_guard<std::mutex> lock(g_pluginMutex);
    std::vector<std::wstring> names;
    for (const auto& kv : g_plugins) {
        if (kv.second.hMod) names.push_back(kv.second.dllName);
    }
    return names;
}

} // namespace pixpeek
