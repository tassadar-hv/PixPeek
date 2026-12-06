#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#ifdef HAVE_VISIBILITY
#undef HAVE_VISIBILITY
#endif
#ifdef LIBHEIF_EXPORTS
#undef LIBHEIF_EXPORTS
#endif
#include <libheif/heif.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <windows.h>

namespace {

struct HeifAllocCtx {
    uint8_t* pixels = nullptr;
    size_t bytes = 0;
    bool isVirtual = false;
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

    heif_context* ctx = heif_context_alloc();
    if (!ctx) return 3;
    {
        // iPhone HEIC = grid of 512x512 HEVC tiles: decode tiles on all logical cores
        DWORD cores = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        heif_context_set_max_decoding_threads(ctx, static_cast<int>(cores >= 2 ? cores : 2));
    }

    heif_error err = heif_context_read_from_memory_without_copy(ctx, fileBytes.data(), fileBytes.size(), nullptr);
    if (err.code != heif_error_Ok) {
        heif_context_free(ctx);
        return 4;
    }

    heif_image_handle* handle = nullptr;
    err = heif_context_get_primary_image_handle(ctx, &handle);
    if (err.code != heif_error_Ok || !handle) {
        heif_context_free(ctx);
        return 5;
    }

    bool hasAlpha = heif_image_handle_has_alpha_channel(handle) != 0;
    heif_image* img = nullptr;
    err = heif_decode_image(handle, &img, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, nullptr);
    if (err.code != heif_error_Ok || !img) {
        heif_image_handle_release(handle);
        heif_context_free(ctx);
        return 6;
    }

    int w = heif_image_get_width(img, heif_channel_interleaved);
    int h = heif_image_get_height(img, heif_channel_interleaved);
    int srcStride = 0;
    const uint8_t* srcData = heif_image_get_plane_readonly(img, heif_channel_interleaved, &srcStride);

    if (w <= 0 || h <= 0 || !srcData) {
        heif_image_release(img);
        heif_image_handle_release(handle);
        heif_context_free(ctx);
        return 7;
    }

    uint32_t dstStride = static_cast<uint32_t>(w) * 4u;
    size_t totalBytes = static_cast<size_t>(dstStride) * static_cast<size_t>(h);
    auto* allocCtx = new HeifAllocCtx();
    allocCtx->bytes = totalBytes;
    allocCtx->pixels = AllocPixels(totalBytes, allocCtx->isVirtual);
    if (!allocCtx->pixels) {
        delete allocCtx;
        heif_image_release(img);
        heif_image_handle_release(handle);
        heif_context_free(ctx);
        return 8;
    }

    for (int y = 0; y < h; ++y) {
        const uint8_t* s = srcData + static_cast<size_t>(y) * srcStride;
        uint8_t* d = allocCtx->pixels + static_cast<size_t>(y) * dstStride;
        for (int x = 0; x < w; ++x) {
            d[x * 4 + 0] = s[x * 4 + 2]; // B
            d[x * 4 + 1] = s[x * 4 + 1]; // G
            d[x * 4 + 2] = s[x * 4 + 0]; // R
            d[x * 4 + 3] = hasAlpha ? s[x * 4 + 3] : 255;
        }
    }

    heif_image_release(img);
    heif_image_handle_release(handle);
    heif_context_free(ctx);

    out_result->width = static_cast<uint32_t>(w);
    out_result->height = static_cast<uint32_t>(h);
    out_result->stride = dstStride;
    out_result->bpp = hasAlpha ? 32 : 24;
    out_result->has_alpha = hasAlpha ? 1 : 0;
    out_result->is_animated = 0;
    out_result->bgra_pixels = allocCtx->pixels;
    out_result->frame_count = 1;
    out_result->internal_ctx = allocCtx;
    wcscpy_s(out_result->format_name, L"HEIC (libheif)");
    return 0;
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<HeifAllocCtx*>(result->internal_ctx);
        if (ctx->pixels) {
            if (ctx->isVirtual) VirtualFree(ctx->pixels, 0, MEM_RELEASE);
            else HeapFree(GetProcessHeap(), 0, ctx->pixels);
        }
        delete ctx;
    }
    std::memset(result, 0, sizeof(*result));
}

PP_API void PP_CALL pp_trim_caches(void) {
}

} // extern "C"
