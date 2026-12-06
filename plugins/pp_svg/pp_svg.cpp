#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <lunasvg.h>
#include <zlib.h>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
#include <windows.h>

namespace {

struct SvgAllocCtx {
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
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 128LL * 1024LL * 1024LL) {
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

bool Gunzip(const std::vector<uint8_t>& gz, std::string& outXml) {
    z_stream zs{};
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) return false;
    zs.next_in = const_cast<Bytef*>(gz.data());
    zs.avail_in = static_cast<uInt>(gz.size());
    std::vector<uint8_t> out(gz.size() * 4 + 4096);
    size_t total = 0;
    int ret = Z_OK;
    do {
        if (total >= out.size()) out.resize(out.size() * 2);
        zs.next_out = out.data() + total;
        zs.avail_out = static_cast<uInt>(out.size() - total);
        ret = inflate(&zs, Z_NO_FLUSH);
        total = out.size() - zs.avail_out;
        if (ret == Z_STREAM_ERROR || ret == Z_DATA_ERROR || ret == Z_MEM_ERROR) {
            inflateEnd(&zs);
            return false;
        }
    } while (ret != Z_STREAM_END && (zs.avail_in > 0 || zs.avail_out == 0));
    inflateEnd(&zs);
    outXml.assign(reinterpret_cast<const char*>(out.data()), total);
    return ret == Z_STREAM_END;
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

PP_API int32_t PP_CALL pp_decode_file(const wchar_t* path, uint32_t target_w, uint32_t target_h, PPImageResult* out_result) {
    if (!out_result) return 1;
    std::memset(out_result, 0, sizeof(*out_result));

    std::vector<uint8_t> fileBytes;
    if (!ReadFileUnicode(path, fileBytes)) return 2;

    std::string xml;
    bool isSvgz = (fileBytes.size() >= 2 && fileBytes[0] == 0x1F && fileBytes[1] == 0x8B);
    if (isSvgz) {
        if (!Gunzip(fileBytes, xml)) return 3;
    } else {
        xml.assign(reinterpret_cast<const char*>(fileBytes.data()), fileBytes.size());
    }

    auto doc = lunasvg::Document::loadFromData(xml.data(), xml.size());
    if (!doc) return 4;

    int w = target_w > 0 ? static_cast<int>(target_w) : std::max(1, static_cast<int>(doc->width() + 0.5));
    int h = target_h > 0 ? static_cast<int>(target_h) : std::max(1, static_cast<int>(doc->height() + 0.5));
    w = std::clamp(w, 1, 16384);
    h = std::clamp(h, 1, 16384);

    lunasvg::Bitmap bmp = doc->renderToBitmap(w, h, 0x00000000);
    if (bmp.isNull() || !bmp.data()) return 5;

    uint32_t dstStride = static_cast<uint32_t>(w) * 4u;
    size_t totalBytes = static_cast<size_t>(dstStride) * h;

    auto* ctx = new SvgAllocCtx();
    ctx->pixels = AllocPixels(totalBytes, ctx->isVirtual);
    if (!ctx->pixels) {
        delete ctx;
        return 6;
    }

    // lunasvg Bitmap is ARGB32_Premultiplied -> little-endian bytes [B, G, R, A] premultiplied.
    // Convert to straight BGRA for uniform PixPeek ImageBuffer compositing.
    int srcStride = bmp.stride();
    const uint8_t* srcData = bmp.data();
    for (int y = 0; y < h; ++y) {
        const uint8_t* s = srcData + static_cast<size_t>(y) * srcStride;
        uint8_t* d = ctx->pixels + static_cast<size_t>(y) * dstStride;
        for (int x = 0; x < w; ++x) {
            uint8_t b = s[x * 4 + 0];
            uint8_t g = s[x * 4 + 1];
            uint8_t r = s[x * 4 + 2];
            uint8_t a = s[x * 4 + 3];
            if (a > 0 && a < 255) {
                b = static_cast<uint8_t>(std::min(255, (static_cast<int>(b) * 255 + a / 2) / a));
                g = static_cast<uint8_t>(std::min(255, (static_cast<int>(g) * 255 + a / 2) / a));
                r = static_cast<uint8_t>(std::min(255, (static_cast<int>(r) * 255 + a / 2) / a));
            }
            d[x * 4 + 0] = b;
            d[x * 4 + 1] = g;
            d[x * 4 + 2] = r;
            d[x * 4 + 3] = a;
        }
    }

    out_result->width = static_cast<uint32_t>(w);
    out_result->height = static_cast<uint32_t>(h);
    out_result->stride = dstStride;
    out_result->bpp = 32;
    out_result->has_alpha = 1;
    out_result->is_animated = 0;
    out_result->bgra_pixels = ctx->pixels;
    out_result->frame_count = 1;
    out_result->internal_ctx = ctx;
    wcscpy_s(out_result->format_name, isSvgz ? L"SVGZ (lunasvg)" : L"SVG (lunasvg)");
    return 0;
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<SvgAllocCtx*>(result->internal_ctx);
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
