#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <charls/charls.h>
#include <algorithm>
#include <cstring>
#include <vector>
#include <windows.h>

namespace {

struct JlsAllocCtx {
    uint8_t* pixels = nullptr;
    bool isVirtual = false;
};

uint8_t* AllocPixels(size_t bytes, bool& outIsVirtual) {
    if (bytes >= 256 * 1024) {
        outIsVirtual = true;
        return static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    }
    outIsVirtual = false;
    return static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), 0, bytes));
}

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
        DWORD got = 0;
        if (!ReadFile(h, out.data() + off, chunk, &got, nullptr) || got == 0) {
            CloseHandle(h);
            out.clear();
            return false;
        }
        off += got;
    }
    CloseHandle(h);
    return true;
}

bool WriteFileUnicode(const wchar_t* path, const uint8_t* data, size_t size) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    size_t off = 0;
    while (off < size) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(size - off, 16 * 1024 * 1024));
        DWORD written = 0;
        if (!WriteFile(h, data + off, chunk, &written, nullptr) || written != chunk) {
            CloseHandle(h);
            return false;
        }
        off += written;
    }
    CloseHandle(h);
    return true;
}

inline uint8_t SampleToU8(const uint8_t* buf, size_t idx, int32_t bits) {
    if (bits <= 8) {
        uint8_t v = buf[idx];
        return (bits < 8 && bits > 0) ? static_cast<uint8_t>((v * 255u) / ((1u << bits) - 1u)) : v;
    }
    uint16_t v = 0;
    std::memcpy(&v, buf + idx * 2, 2);
    return static_cast<uint8_t>(std::min<uint32_t>(255u, v >> (bits - 8)));
}

} // namespace

extern "C" {

PP_API uint32_t PP_CALL pp_get_api_version(void) {
    return PIXPEEK_PLUGIN_API_VERSION;
}

PP_API int32_t PP_CALL pp_decode_file(const wchar_t* path, uint32_t /*target_w*/, uint32_t /*target_h*/, PPImageResult* out_result) {
    if (!out_result) return 1;
    std::memset(out_result, 0, sizeof(*out_result));

    std::vector<uint8_t> bytes;
    if (!ReadFileUnicode(path, bytes) || bytes.size() < 4) return 2;

    try {
        charls::jpegls_decoder dec;
        dec.source(bytes);
        dec.read_header();
        auto info = dec.frame_info();
        auto ilv = dec.interleave_mode();

        if (info.width == 0 || info.height == 0 || info.component_count < 1 || info.component_count > 4) {
            return 3;
        }

        std::vector<uint8_t> raw(dec.destination_size());
        dec.decode(raw);

        uint32_t w = info.width;
        uint32_t h = info.height;
        uint32_t stride = w * 4u;
        size_t totalBytes = static_cast<size_t>(stride) * h;

        auto* ctx = new JlsAllocCtx();
        ctx->pixels = AllocPixels(totalBytes, ctx->isVirtual);
        if (!ctx->pixels) {
            delete ctx;
            return 4;
        }

        const size_t pxCount = static_cast<size_t>(w) * h;
        const bool planar = (ilv == charls::interleave_mode::none && info.component_count > 1);
        const bool hasAlpha = (info.component_count == 2 || info.component_count == 4);

        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = ctx->pixels + static_cast<size_t>(y) * stride;
            for (uint32_t x = 0; x < w; ++x) {
                size_t pIdx = static_cast<size_t>(y) * w + x;
                uint8_t r = 0, g = 0, b = 0, a = 255;
                if (info.component_count >= 3) {
                    if (planar) {
                        r = SampleToU8(raw.data(), pIdx, info.bits_per_sample);
                        g = SampleToU8(raw.data(), pxCount + pIdx, info.bits_per_sample);
                        b = SampleToU8(raw.data(), pxCount * 2 + pIdx, info.bits_per_sample);
                        if (info.component_count == 4) a = SampleToU8(raw.data(), pxCount * 3 + pIdx, info.bits_per_sample);
                    } else {
                        size_t base = pIdx * static_cast<size_t>(info.component_count);
                        r = SampleToU8(raw.data(), base + 0, info.bits_per_sample);
                        g = SampleToU8(raw.data(), base + 1, info.bits_per_sample);
                        b = SampleToU8(raw.data(), base + 2, info.bits_per_sample);
                        if (info.component_count == 4) a = SampleToU8(raw.data(), base + 3, info.bits_per_sample);
                    }
                } else {
                    if (planar) {
                        r = g = b = SampleToU8(raw.data(), pIdx, info.bits_per_sample);
                        if (info.component_count == 2) a = SampleToU8(raw.data(), pxCount + pIdx, info.bits_per_sample);
                    } else {
                        size_t base = pIdx * static_cast<size_t>(info.component_count);
                        r = g = b = SampleToU8(raw.data(), base, info.bits_per_sample);
                        if (info.component_count == 2) a = SampleToU8(raw.data(), base + 1, info.bits_per_sample);
                    }
                }
                dst[x * 4 + 0] = b;
                dst[x * 4 + 1] = g;
                dst[x * 4 + 2] = r;
                dst[x * 4 + 3] = a;
            }
        }

        out_result->width = w;
        out_result->height = h;
        out_result->stride = stride;
        out_result->bpp = static_cast<uint16_t>(info.component_count * info.bits_per_sample);
        out_result->has_alpha = hasAlpha ? 1u : 0u;
        out_result->is_animated = 0;
        out_result->bgra_pixels = ctx->pixels;
        out_result->frame_count = 1;
        out_result->internal_ctx = ctx;
        wcscpy_s(out_result->format_name, L"JPEG-LS (CharLS)");
        return 0;
    } catch (...) {
        return 5;
    }
}

PP_API int32_t PP_CALL pp_encode_file(const wchar_t* path,
                                      const uint8_t* bgra_pixels,
                                      uint32_t width,
                                      uint32_t height,
                                      uint32_t stride,
                                      uint8_t has_alpha,
                                      int32_t quality) {
    if (!path || !bgra_pixels || width == 0 || height == 0) return 1;
    try {
        int32_t comps = has_alpha ? 4 : 3;
        std::vector<uint8_t> src(static_cast<size_t>(width) * height * static_cast<size_t>(comps));
        uint8_t* d = src.data();
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* row = bgra_pixels + static_cast<size_t>(y) * stride;
            for (uint32_t x = 0; x < width; ++x) {
                *d++ = row[x * 4 + 2];
                *d++ = row[x * 4 + 1];
                *d++ = row[x * 4 + 0];
                if (has_alpha) *d++ = row[x * 4 + 3];
            }
        }

        charls::jpegls_encoder enc;
        enc.frame_info({ width, height, 8, comps });
        enc.interleave_mode(charls::interleave_mode::sample);
        int32_t nearLossless = (quality >= 95) ? 0 : std::clamp((100 - quality) / 12, 0, 8);
        enc.near_lossless(nearLossless);

        std::vector<uint8_t> dst(enc.estimated_destination_size());
        enc.destination(dst);
        size_t written = enc.encode(src);
        dst.resize(written);
        return WriteFileUnicode(path, dst.data(), dst.size()) ? 0 : 3;
    } catch (...) {
        return 2;
    }
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<JlsAllocCtx*>(result->internal_ctx);
        if (ctx->pixels) {
            if (ctx->isVirtual) VirtualFree(ctx->pixels, 0, MEM_RELEASE);
            else HeapFree(GetProcessHeap(), 0, ctx->pixels);
        }
        delete ctx;
    }
    std::memset(result, 0, sizeof(*result));
}

PP_API void PP_CALL pp_trim_caches(void) {}

} // extern "C"
