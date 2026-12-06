#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <avif/avif.h>
#include <algorithm>
#include <cstring>
#include <vector>
#include <windows.h>

namespace {

struct AvifAllocCtx {
    std::vector<uint8_t*> frameBufs;
    std::vector<bool> isVirtual;
    std::vector<uint32_t> delays;
};

bool ReadFileUnicode(const wchar_t* path, std::vector<uint8_t>& out) {
    out.clear();
    if (!path || !*path) return false;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 512LL * 1024LL * 1024LL) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t off = 0;
    while (off < out.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(out.size() - off, 16 * 1024 * 1024));
        DWORD read = 0;
        if (!ReadFile(h, out.data() + off, chunk, &read, nullptr) || read == 0) {
            CloseHandle(h);
            out.clear();
            return false;
        }
        off += read;
    }
    CloseHandle(h);
    return true;
}

uint8_t* AllocPixels(size_t bytes, bool& outIsVirtual) {
    if (bytes >= 256 * 1024) {
        outIsVirtual = true;
        return static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    }
    outIsVirtual = false;
    return static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), 0, bytes));
}

} // namespace

extern "C" {

PP_API uint32_t PP_CALL pp_get_api_version(void) {
    return PIXPEEK_PLUGIN_API_VERSION;
}

PP_API int32_t PP_CALL pp_decode_file(const wchar_t* path, uint32_t /*target_w*/, uint32_t /*target_h*/, PPImageResult* out_result) {
    if (!out_result) return 1;
    std::memset(out_result, 0, sizeof(*out_result));

    std::vector<uint8_t> fileBytes;
    if (!ReadFileUnicode(path, fileBytes)) return 2;

    avifDecoder* dec = avifDecoderCreate();
    if (!dec) return 3;
    {
        // Use all available logical cores instead of a fixed thread count
        DWORD cores = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        dec->maxThreads = static_cast<int>(cores >= 2 ? cores : 2);
    }

    if (avifDecoderSetIOMemory(dec, fileBytes.data(), fileBytes.size()) != AVIF_RESULT_OK ||
        avifDecoderParse(dec) != AVIF_RESULT_OK) {
        avifDecoderDestroy(dec);
        return 4;
    }

    auto* ctx = new AvifAllocCtx();
    uint32_t width = dec->image->width;
    uint32_t height = dec->image->height;
    bool hasAlpha = dec->alphaPresent != AVIF_FALSE;
    uint32_t stride = width * 4u;

    while (avifDecoderNextImage(dec) == AVIF_RESULT_OK) {
        avifRGBImage rgb;
        avifRGBImageSetDefaults(&rgb, dec->image);
        rgb.format = AVIF_RGB_FORMAT_BGRA;
        rgb.depth = 8;

        bool virt = false;
        uint8_t* px = AllocPixels(static_cast<size_t>(stride) * height, virt);
        if (!px) break;
        rgb.pixels = px;
        rgb.rowBytes = stride;

        if (avifImageYUVToRGB(dec->image, &rgb) != AVIF_RESULT_OK) {
            if (virt) VirtualFree(px, 0, MEM_RELEASE);
            else HeapFree(GetProcessHeap(), 0, px);
            break;
        }

        uint32_t delayMs = static_cast<uint32_t>(dec->imageTiming.duration * 1000.0 + 0.5);
        ctx->frameBufs.push_back(px);
        ctx->isVirtual.push_back(virt);
        ctx->delays.push_back(delayMs);
    }

    uint32_t loopCount = (dec->repetitionCount == AVIF_REPETITION_COUNT_INFINITE ||
                          dec->repetitionCount == AVIF_REPETITION_COUNT_UNKNOWN)
        ? 0u
        : static_cast<uint32_t>(std::max(0, dec->repetitionCount));
    avifDecoderDestroy(dec);

    if (ctx->frameBufs.empty()) {
        delete ctx;
        return 5;
    }

    out_result->width = width;
    out_result->height = height;
    out_result->stride = stride;
    out_result->bpp = hasAlpha ? 32 : 24;
    out_result->has_alpha = hasAlpha ? 1 : 0;
    out_result->frame_count = static_cast<uint32_t>(ctx->frameBufs.size());
    out_result->is_animated = (out_result->frame_count > 1) ? 1 : 0;
    out_result->bgra_pixels = ctx->frameBufs[0];
    out_result->frame_buffers = ctx->frameBufs.data();
    out_result->frame_delays_ms = ctx->delays.data();
    out_result->loop_count = loopCount;
    out_result->internal_ctx = ctx;
    wcscpy_s(out_result->format_name, L"AVIF (libavif)");
    return 0;
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<AvifAllocCtx*>(result->internal_ctx);
        for (size_t i = 0; i < ctx->frameBufs.size(); ++i) {
            if (ctx->frameBufs[i]) {
                if (ctx->isVirtual[i]) VirtualFree(ctx->frameBufs[i], 0, MEM_RELEASE);
                else HeapFree(GetProcessHeap(), 0, ctx->frameBufs[i]);
            }
        }
        delete ctx;
    }
    std::memset(result, 0, sizeof(*result));
}

PP_API void PP_CALL pp_trim_caches(void) {
}

} // extern "C"
