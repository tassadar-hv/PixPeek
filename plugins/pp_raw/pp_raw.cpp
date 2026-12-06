#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <libraw/libraw.h>
#include <algorithm>
#include <cstring>
#include <vector>
#include <windows.h>

namespace {

struct RawAllocCtx {
    uint8_t* pixels = nullptr;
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

    LibRaw raw;
    raw.imgdata.params.use_camera_wb = 1;
    raw.imgdata.params.output_bps = 8;
    raw.imgdata.params.no_auto_bright = 0;
    raw.imgdata.params.half_size = 0;

    if (raw.open_buffer(fileBytes.data(), fileBytes.size()) != LIBRAW_SUCCESS) {
        return 3;
    }
    if (raw.unpack() != LIBRAW_SUCCESS) {
        return 4;
    }
    if (raw.dcraw_process() != LIBRAW_SUCCESS) {
        return 5;
    }

    int errc = 0;
    libraw_processed_image_t* img = raw.dcraw_make_mem_image(&errc);
    if (!img || img->type != LIBRAW_IMAGE_BITMAP || img->width == 0 || img->height == 0) {
        if (img) LibRaw::dcraw_clear_mem(img);
        return 6;
    }

    uint32_t w = img->width;
    uint32_t h = img->height;
    uint32_t stride = w * 4u;
    size_t totalBytes = static_cast<size_t>(stride) * h;

    auto* ctx = new RawAllocCtx();
    ctx->pixels = AllocPixels(totalBytes, ctx->isVirtual);
    if (!ctx->pixels) {
        delete ctx;
        LibRaw::dcraw_clear_mem(img);
        return 7;
    }

    const uint8_t* src = img->data;
    if (img->colors == 3) {
        size_t n = static_cast<size_t>(w) * h;
        for (size_t i = 0; i < n; ++i) {
            ctx->pixels[i * 4 + 0] = src[i * 3 + 2]; // B
            ctx->pixels[i * 4 + 1] = src[i * 3 + 1]; // G
            ctx->pixels[i * 4 + 2] = src[i * 3 + 0]; // R
            ctx->pixels[i * 4 + 3] = 255;
        }
    } else if (img->colors == 1) {
        size_t n = static_cast<size_t>(w) * h;
        for (size_t i = 0; i < n; ++i) {
            uint8_t v = src[i];
            ctx->pixels[i * 4 + 0] = v;
            ctx->pixels[i * 4 + 1] = v;
            ctx->pixels[i * 4 + 2] = v;
            ctx->pixels[i * 4 + 3] = 255;
        }
    } else {
        delete ctx;
        LibRaw::dcraw_clear_mem(img);
        return 8;
    }

    LibRaw::dcraw_clear_mem(img);

    out_result->width = w;
    out_result->height = h;
    out_result->stride = stride;
    out_result->bpp = 24;
    out_result->has_alpha = 0;
    out_result->is_animated = 0;
    out_result->bgra_pixels = ctx->pixels;
    out_result->frame_count = 1;
    out_result->internal_ctx = ctx;
    wcscpy_s(out_result->format_name, L"RAW (LibRaw)");
    return 0;
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<RawAllocCtx*>(result->internal_ctx);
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
