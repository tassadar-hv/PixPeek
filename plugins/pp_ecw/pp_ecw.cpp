#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <windows.h>

#include "NCSECWClient.h"
#include "NCSECWCompressClient.h"
#include "NCSUtil.h"

namespace {

struct EcwAllocCtx {
    uint8_t* pixels = nullptr;
    bool isVirtual = false;
};

std::mutex g_ecwMutex;
bool g_ecwInitialized = false;
std::atomic<uint32_t> g_tmpSeq{ 1 };

void EnsureEcwInitializedLocked() {
    if (!g_ecwInitialized) {
        NCSUtilInit();
        NCSecwInitInternal();
        g_ecwInitialized = true;
    }
}

uint8_t* AllocPixels(size_t bytes, bool& outIsVirtual) {
    if (bytes >= 256 * 1024) {
        outIsVirtual = true;
        return static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    }
    outIsVirtual = false;
    return static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), 0, bytes));
}

bool IsPureAscii(const wchar_t* s) {
    for (; *s; ++s) {
        if (*s < 0x20 || *s > 0x7E) return false;
    }
    return true;
}

std::string WideToAnsi(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, &out[0], needed, nullptr, nullptr);
    return out;
}

std::wstring MakeTempAsciiEcwPath() {
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    wchar_t shortDir[MAX_PATH]{};
    DWORD n = GetShortPathNameW(tmpDir, shortDir, MAX_PATH);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(shortDir) : std::wstring(tmpDir);
    if (!base.empty() && base.back() != L'\\' && base.back() != L'/') base.push_back(L'\\');
    uint32_t seq = g_tmpSeq.fetch_add(1);
    return base + L"pp_ecw_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(seq) + L".ecw";
}

// Prepares an ANSI path safe for libecwj2; if Unicode characters cannot map to 8.3/ACP, stages a temp copy.
bool PrepareInputPathAnsi(const wchar_t* widePath, std::string& outAnsi, std::wstring& outTempToDelete) {
    outTempToDelete.clear();
    if (!widePath || !*widePath) return false;
    if (IsPureAscii(widePath)) {
        outAnsi = WideToAnsi(widePath);
        return !outAnsi.empty();
    }
    wchar_t shortBuf[MAX_PATH * 2]{};
    DWORD n = GetShortPathNameW(widePath, shortBuf, static_cast<DWORD>(std::size(shortBuf)));
    if (n > 0 && n < std::size(shortBuf) && IsPureAscii(shortBuf)) {
        outAnsi = WideToAnsi(shortBuf);
        if (!outAnsi.empty()) return true;
    }
    std::wstring tmp = MakeTempAsciiEcwPath();
    if (!CopyFileW(widePath, tmp.c_str(), FALSE)) return false;
    outAnsi = WideToAnsi(tmp);
    if (outAnsi.empty()) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    outTempToDelete = tmp;
    return true;
}

struct EcwEncodeCtx {
    const uint8_t* bgra = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride = 0;
};

BOOLEAN EcwCompressReadCb(NCSEcwCompressClient* pClient, UINT32 nNextLine, IEEE4** ppInputArray) {
    if (!pClient || !pClient->pClientData || !ppInputArray) return FALSE;
    const auto* ctx = static_cast<const EcwEncodeCtx*>(pClient->pClientData);
    uint32_t sy = std::min<uint32_t>(nNextLine, ctx->height - 1u);
    uint32_t encW = pClient->nInOutSizeX;

    const uint8_t* row = ctx->bgra + static_cast<size_t>(sy) * ctx->stride;
    IEEE4* rBand = ppInputArray[0];
    IEEE4* gBand = ppInputArray[1];
    IEEE4* bBand = ppInputArray[2];
    for (uint32_t x = 0; x < encW; ++x) {
        uint32_t sx = std::min<uint32_t>(x, ctx->width - 1u);
        bBand[x] = static_cast<IEEE4>(row[sx * 4 + 0]);
        gBand[x] = static_cast<IEEE4>(row[sx * 4 + 1]);
        rBand[x] = static_cast<IEEE4>(row[sx * 4 + 2]);
    }
    return TRUE;
}

} // namespace

extern "C" {

PP_API uint32_t PP_CALL pp_get_api_version(void) {
    return PIXPEEK_PLUGIN_API_VERSION;
}

PP_API int32_t PP_CALL pp_decode_file(const wchar_t* path, uint32_t target_w, uint32_t target_h, PPImageResult* out_result) {
    if (!path || !out_result) return 1;
    std::memset(out_result, 0, sizeof(*out_result));

    std::string ansiPath;
    std::wstring tmpCleanup;
    if (!PrepareInputPathAnsi(path, ansiPath, tmpCleanup)) return 2;

    std::lock_guard<std::mutex> lock(g_ecwMutex);
    EnsureEcwInitializedLocked();

    NCSFileView* view = nullptr;
    NCSError err = NCScbmOpenFileView(const_cast<char*>(ansiPath.c_str()), &view, nullptr);
    if (err != NCS_SUCCESS || !view) {
        if (!tmpCleanup.empty()) DeleteFileW(tmpCleanup.c_str());
        return 3;
    }

    NCSFileViewFileInfo* info = nullptr;
    err = NCScbmGetViewFileInfo(view, &info);
    if (err != NCS_SUCCESS || !info || info->nSizeX == 0 || info->nSizeY == 0 || info->nBands == 0) {
        NCScbmCloseFileViewEx(view, TRUE);
        if (!tmpCleanup.empty()) DeleteFileW(tmpCleanup.c_str());
        return 4;
    }

    uint32_t srcW = info->nSizeX;
    uint32_t srcH = info->nSizeY;
    uint32_t outW = (target_w > 0 && target_w < srcW) ? target_w : srcW;
    uint32_t outH = (target_h > 0 && target_h < srcH) ? target_h : srcH;
    constexpr uint32_t kMaxDim = 16384u;
    if (outW > kMaxDim || outH > kMaxDim) {
        double s = std::min(static_cast<double>(kMaxDim) / outW, static_cast<double>(kMaxDim) / outH);
        outW = std::max<uint32_t>(1u, static_cast<uint32_t>(outW * s));
        outH = std::max<uint32_t>(1u, static_cast<uint32_t>(outH * s));
    }

    uint32_t numBands = info->nBands >= 3 ? 3u : 1u;
    UINT32 bandList[3] = { 0, 1, 2 };
    err = NCScbmSetFileView(view, numBands, bandList, 0, 0, srcW - 1, srcH - 1, outW, outH);
    if (err != NCS_SUCCESS) {
        NCScbmCloseFileViewEx(view, TRUE);
        if (!tmpCleanup.empty()) DeleteFileW(tmpCleanup.c_str());
        return 5;
    }

    uint32_t dstStride = outW * 4u;
    auto* ctx = new EcwAllocCtx();
    ctx->pixels = AllocPixels(static_cast<size_t>(dstStride) * outH, ctx->isVirtual);
    if (!ctx->pixels) {
        delete ctx;
        NCScbmCloseFileViewEx(view, TRUE);
        if (!tmpCleanup.empty()) DeleteFileW(tmpCleanup.c_str());
        return 6;
    }

    bool ok = true;
    if (numBands == 3) {
        std::vector<uint8_t> bgrLine(static_cast<size_t>(outW) * 3);
        for (uint32_t y = 0; y < outH; ++y) {
            if (NCScbmReadViewLineBGR(view, bgrLine.data()) != NCSECW_READ_OK) {
                ok = false;
                break;
            }
            uint8_t* dst = ctx->pixels + static_cast<size_t>(y) * dstStride;
            for (uint32_t x = 0; x < outW; ++x) {
                dst[x * 4 + 0] = bgrLine[x * 3 + 0];
                dst[x * 4 + 1] = bgrLine[x * 3 + 1];
                dst[x * 4 + 2] = bgrLine[x * 3 + 2];
                dst[x * 4 + 3] = 255;
            }
        }
    } else {
        std::vector<uint8_t> grayLine(outW);
        UINT8* bandPtrs[1] = { grayLine.data() };
        for (uint32_t y = 0; y < outH; ++y) {
            if (NCScbmReadViewLineBIL(view, bandPtrs) != NCSECW_READ_OK) {
                ok = false;
                break;
            }
            uint8_t* dst = ctx->pixels + static_cast<size_t>(y) * dstStride;
            for (uint32_t x = 0; x < outW; ++x) {
                uint8_t v = grayLine[x];
                dst[x * 4 + 0] = v;
                dst[x * 4 + 1] = v;
                dst[x * 4 + 2] = v;
                dst[x * 4 + 3] = 255;
            }
        }
    }

    NCScbmCloseFileViewEx(view, TRUE);
    if (!tmpCleanup.empty()) DeleteFileW(tmpCleanup.c_str());

    if (!ok) {
        if (ctx->isVirtual) VirtualFree(ctx->pixels, 0, MEM_RELEASE);
        else HeapFree(GetProcessHeap(), 0, ctx->pixels);
        delete ctx;
        return 7;
    }

    out_result->width = outW;
    out_result->height = outH;
    out_result->stride = dstStride;
    out_result->bpp = static_cast<uint16_t>(numBands * 8);
    out_result->has_alpha = 0;
    out_result->is_animated = 0;
    out_result->bgra_pixels = ctx->pixels;
    out_result->frame_count = 1;
    out_result->internal_ctx = ctx;
    wcscpy_s(out_result->format_name, L"ECW (libecwj2)");
    return 0;
}

PP_API int32_t PP_CALL pp_encode_file(const wchar_t* path,
                                      const uint8_t* bgra_pixels,
                                      uint32_t width,
                                      uint32_t height,
                                      uint32_t stride,
                                      uint8_t /*has_alpha*/,
                                      int32_t quality) {
    if (!path || !bgra_pixels || width == 0 || height == 0) return 1;

    // Stage through a pure-ASCII temp path so Unicode destination paths always work cleanly
    std::wstring tmpWide = MakeTempAsciiEcwPath();
    std::string tmpAnsi = WideToAnsi(tmpWide);
    if (tmpAnsi.empty() || tmpAnsi.size() >= MAX_PATH) return 2;

    std::lock_guard<std::mutex> lock(g_ecwMutex);
    EnsureEcwInitializedLocked();

    NCSEcwCompressClient* client = NCSEcwCompressAllocClient();
    if (!client) return 3;

    EcwEncodeCtx ectx{ bgra_pixels, width, height, stride };
    std::strncpy(client->szOutputFilename, tmpAnsi.c_str(), MAX_PATH - 1);
    client->szOutputFilename[MAX_PATH - 1] = '\0';
    client->eCompressFormat = COMPRESS_RGB;
    client->eCompressHint = COMPRESS_HINT_BEST;
    client->nBlockSizeX = X_BLOCK_SIZE;
    client->nBlockSizeY = Y_BLOCK_SIZE;
    // ECW wavelet pyramid requires >= 128x128 (MIN_QMF_SIZE * 2)
    client->nInOutSizeX = std::max<uint32_t>(width, 128u);
    client->nInOutSizeY = std::max<uint32_t>(height, 128u);
    client->nInputBands = 3;
    // Map quality 1..100 -> compression ratio 20.0 .. 1.0
    int q = std::clamp(quality, 1, 100);
    client->fTargetCompression = std::max(1.0f, 1.0f + (100 - q) * 0.2f);
    client->pReadCallback = EcwCompressReadCb;
    client->pClientData = &ectx;

    NCSError err = NCSEcwCompressOpen(client, FALSE);
    if (err == NCS_SUCCESS) {
        err = NCSEcwCompress(client);
    }
    NCSEcwCompressClose(client);
    NCSEcwCompressFreeClient(client);

    if (err != NCS_SUCCESS) {
        DeleteFileW(tmpWide.c_str());
        return 4;
    }
    if (!MoveFileExW(tmpWide.c_str(), path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        DeleteFileW(tmpWide.c_str());
        return 5;
    }
    return 0;
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<EcwAllocCtx*>(result->internal_ctx);
        if (ctx->pixels) {
            if (ctx->isVirtual) VirtualFree(ctx->pixels, 0, MEM_RELEASE);
            else HeapFree(GetProcessHeap(), 0, ctx->pixels);
        }
        delete ctx;
    }
    std::memset(result, 0, sizeof(*result));
}

PP_API void PP_CALL pp_trim_caches(void) {
    std::lock_guard<std::mutex> lock(g_ecwMutex);
    if (g_ecwInitialized) {
        NCSecwShutdownInternal();
        NCSUtilFini();
        g_ecwInitialized = false;
    }
}

} // extern "C"
