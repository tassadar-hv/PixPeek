#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <openjpeg.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include <windows.h>

namespace {

struct Jp2AllocCtx {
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

struct MemReadStream {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
};

OPJ_SIZE_T MemReadFn(void* buf, OPJ_SIZE_T nbBytes, void* userData) {
    auto* s = static_cast<MemReadStream*>(userData);
    if (!s || s->pos >= s->size) return static_cast<OPJ_SIZE_T>(-1);
    size_t avail = std::min<size_t>(nbBytes, s->size - s->pos);
    std::memcpy(buf, s->data + s->pos, avail);
    s->pos += avail;
    return avail;
}

OPJ_OFF_T MemSkipFn(OPJ_OFF_T nbBytes, void* userData) {
    auto* s = static_cast<MemReadStream*>(userData);
    if (!s) return -1;
    int64_t next = static_cast<int64_t>(s->pos) + nbBytes;
    if (next < 0) next = 0;
    if (next > static_cast<int64_t>(s->size)) next = static_cast<int64_t>(s->size);
    s->pos = static_cast<size_t>(next);
    return nbBytes;
}

OPJ_BOOL MemSeekFn(OPJ_OFF_T nbBytes, void* userData) {
    auto* s = static_cast<MemReadStream*>(userData);
    if (!s || nbBytes < 0 || static_cast<uint64_t>(nbBytes) > s->size) return OPJ_FALSE;
    s->pos = static_cast<size_t>(nbBytes);
    return OPJ_TRUE;
}

struct MemWriteStream {
    std::vector<uint8_t> buf;
    size_t pos = 0;
};

OPJ_SIZE_T MemWriteFn(void* buf, OPJ_SIZE_T nbBytes, void* userData) {
    auto* s = static_cast<MemWriteStream*>(userData);
    if (!s) return static_cast<OPJ_SIZE_T>(-1);
    if (s->pos + nbBytes > s->buf.size()) s->buf.resize(s->pos + nbBytes);
    std::memcpy(s->buf.data() + s->pos, buf, nbBytes);
    s->pos += nbBytes;
    return nbBytes;
}

OPJ_OFF_T MemWriteSkipFn(OPJ_OFF_T nbBytes, void* userData) {
    auto* s = static_cast<MemWriteStream*>(userData);
    if (!s) return -1;
    int64_t next = static_cast<int64_t>(s->pos) + nbBytes;
    if (next < 0) return -1;
    if (static_cast<size_t>(next) > s->buf.size()) s->buf.resize(static_cast<size_t>(next), 0);
    s->pos = static_cast<size_t>(next);
    return nbBytes;
}

OPJ_BOOL MemWriteSeekFn(OPJ_OFF_T nbBytes, void* userData) {
    auto* s = static_cast<MemWriteStream*>(userData);
    if (!s || nbBytes < 0) return OPJ_FALSE;
    if (static_cast<size_t>(nbBytes) > s->buf.size()) s->buf.resize(static_cast<size_t>(nbBytes), 0);
    s->pos = static_cast<size_t>(nbBytes);
    return OPJ_TRUE;
}

inline uint8_t CompSampleToU8(const opj_image_comp_t& c, uint32_t x, uint32_t y) {
    if (!c.data || c.w == 0 || c.h == 0) return 0;
    uint32_t cx = std::min<uint32_t>(c.w - 1, (c.dx > 1) ? (x / c.dx) : x);
    uint32_t cy = std::min<uint32_t>(c.h - 1, (c.dy > 1) ? (y / c.dy) : y);
    int32_t v = c.data[static_cast<size_t>(cy) * c.w + cx];
    if (c.sgnd) v += (1 << (c.prec - 1));
    if (c.prec > 8) v >>= (c.prec - 8);
    else if (c.prec < 8 && c.prec > 0) v <<= (8 - c.prec);
    return static_cast<uint8_t>(std::clamp(v, 0, 255));
}

bool EndsWithInsensitive(const wchar_t* path, const wchar_t* suffix) {
    size_t pl = std::wcslen(path);
    size_t sl = std::wcslen(suffix);
    if (pl < sl) return false;
    return _wcsicmp(path + (pl - sl), suffix) == 0;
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

    OPJ_CODEC_FORMAT codecFmt = OPJ_CODEC_JP2;
    if (bytes[0] == 0xFF && bytes[1] == 0x4F && bytes[2] == 0xFF && bytes[3] == 0x51) {
        codecFmt = OPJ_CODEC_J2K;
    }

    MemReadStream mrs{ bytes.data(), bytes.size(), 0 };
    opj_stream_t* stream = opj_stream_default_create(OPJ_TRUE);
    if (!stream) return 3;
    opj_stream_set_user_data(stream, &mrs, nullptr);
    opj_stream_set_user_data_length(stream, bytes.size());
    opj_stream_set_read_function(stream, MemReadFn);
    opj_stream_set_skip_function(stream, MemSkipFn);
    opj_stream_set_seek_function(stream, MemSeekFn);

    opj_codec_t* codec = opj_create_decompress(codecFmt);
    if (!codec) {
        opj_stream_destroy(stream);
        return 4;
    }

    opj_dparameters_t params{};
    opj_set_default_decoder_parameters(&params);
    if (!opj_setup_decoder(codec, &params)) {
        opj_destroy_codec(codec);
        opj_stream_destroy(stream);
        return 5;
    }

    opj_image_t* img = nullptr;
    if (!opj_read_header(stream, codec, &img) || !img ||
        !opj_decode(codec, stream, img) || !opj_end_decompress(codec, stream)) {
        if (img) opj_image_destroy(img);
        opj_destroy_codec(codec);
        opj_stream_destroy(stream);
        return 6;
    }

    opj_destroy_codec(codec);
    opj_stream_destroy(stream);

    if (img->numcomps == 0 || img->x1 <= img->x0 || img->y1 <= img->y0) {
        opj_image_destroy(img);
        return 7;
    }

    uint32_t w = img->x1 - img->x0;
    uint32_t h = img->y1 - img->y0;
    uint32_t stride = w * 4u;
    size_t totalBytes = static_cast<size_t>(stride) * h;

    auto* ctx = new Jp2AllocCtx();
    ctx->pixels = AllocPixels(totalBytes, ctx->isVirtual);
    if (!ctx->pixels) {
        delete ctx;
        opj_image_destroy(img);
        return 8;
    }

    bool hasAlpha = (img->numcomps == 2 || img->numcomps >= 4);
    bool isYcc = (img->color_space == OPJ_CLRSPC_SYCC && img->numcomps >= 3);

    for (uint32_t y = 0; y < h; ++y) {
        uint8_t* dst = ctx->pixels + static_cast<size_t>(y) * stride;
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (img->numcomps >= 3) {
                uint8_t c0 = CompSampleToU8(img->comps[0], x, y);
                uint8_t c1 = CompSampleToU8(img->comps[1], x, y);
                uint8_t c2 = CompSampleToU8(img->comps[2], x, y);
                if (isYcc) {
                    int Y = c0;
                    int Cb = static_cast<int>(c1) - 128;
                    int Cr = static_cast<int>(c2) - 128;
                    r = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(Y + 1.402 * Cr)), 0, 255));
                    g = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(Y - 0.344136 * Cb - 0.714136 * Cr)), 0, 255));
                    b = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(Y + 1.772 * Cb)), 0, 255));
                } else {
                    r = c0; g = c1; b = c2;
                }
                if (img->numcomps >= 4) a = CompSampleToU8(img->comps[3], x, y);
            } else {
                uint8_t gray = CompSampleToU8(img->comps[0], x, y);
                r = g = b = gray;
                if (img->numcomps == 2) a = CompSampleToU8(img->comps[1], x, y);
            }
            dst[x * 4 + 0] = b;
            dst[x * 4 + 1] = g;
            dst[x * 4 + 2] = r;
            dst[x * 4 + 3] = a;
        }
    }

    uint16_t bpp = static_cast<uint16_t>(img->numcomps * img->comps[0].prec);
    opj_image_destroy(img);

    out_result->width = w;
    out_result->height = h;
    out_result->stride = stride;
    out_result->bpp = bpp ? bpp : 24;
    out_result->has_alpha = hasAlpha ? 1u : 0u;
    out_result->is_animated = 0;
    out_result->bgra_pixels = ctx->pixels;
    out_result->frame_count = 1;
    out_result->internal_ctx = ctx;
    wcscpy_s(out_result->format_name, L"JPEG 2000 (OpenJPEG)");
    return 0;
}

PP_API int32_t PP_CALL pp_encode_file(const wchar_t* path,
                                      const uint8_t* bgra_pixels,
                                      uint32_t width,
                                      uint32_t height,
                                      uint32_t stride,
                                      uint8_t has_alpha,
                                      int32_t quality) {
    if (!path || !bgra_pixels || width == 0 || height == 0) return 1;

    uint32_t numComps = has_alpha ? 4u : 3u;
    opj_image_cmptparm_t cmptparm[4]{};
    for (uint32_t c = 0; c < numComps; ++c) {
        cmptparm[c].dx = 1;
        cmptparm[c].dy = 1;
        cmptparm[c].w = width;
        cmptparm[c].h = height;
        cmptparm[c].x0 = 0;
        cmptparm[c].y0 = 0;
        cmptparm[c].prec = 8;
        cmptparm[c].sgnd = 0;
    }

    opj_image_t* img = opj_image_create(numComps, cmptparm, OPJ_CLRSPC_SRGB);
    if (!img) return 2;
    img->x0 = 0; img->y0 = 0;
    img->x1 = width; img->y1 = height;
    if (has_alpha) img->comps[3].alpha = 1;

    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* src = bgra_pixels + static_cast<size_t>(y) * stride;
        size_t rowOff = static_cast<size_t>(y) * width;
        for (uint32_t x = 0; x < width; ++x) {
            img->comps[0].data[rowOff + x] = src[x * 4 + 2];
            img->comps[1].data[rowOff + x] = src[x * 4 + 1];
            img->comps[2].data[rowOff + x] = src[x * 4 + 0];
            if (has_alpha) img->comps[3].data[rowOff + x] = src[x * 4 + 3];
        }
    }

    OPJ_CODEC_FORMAT fmt = (EndsWithInsensitive(path, L".j2k") || EndsWithInsensitive(path, L".j2c") || EndsWithInsensitive(path, L".jpc"))
        ? OPJ_CODEC_J2K : OPJ_CODEC_JP2;

    opj_cparameters_t params{};
    opj_set_default_encoder_parameters(&params);
    params.tcp_numlayers = 1;
    params.cp_disto_alloc = 1;
    if (quality >= 98) {
        params.irreversible = 0; // lossless 5-3 wavelet
        params.tcp_rates[0] = 0.0f;
    } else {
        params.irreversible = 1; // 9-7 lossy wavelet
        int q = std::clamp(quality, 1, 97);
        params.tcp_rates[0] = std::max(1.0f, 100.0f / static_cast<float>(q) * 1.5f);
    }

    opj_codec_t* codec = opj_create_compress(fmt);
    if (!codec) {
        opj_image_destroy(img);
        return 3;
    }
    if (!opj_setup_encoder(codec, &params, img)) {
        opj_destroy_codec(codec);
        opj_image_destroy(img);
        return 4;
    }

    MemWriteStream mws;
    opj_stream_t* stream = opj_stream_default_create(OPJ_FALSE);
    if (!stream) {
        opj_destroy_codec(codec);
        opj_image_destroy(img);
        return 5;
    }
    opj_stream_set_user_data(stream, &mws, nullptr);
    opj_stream_set_write_function(stream, MemWriteFn);
    opj_stream_set_skip_function(stream, MemWriteSkipFn);
    opj_stream_set_seek_function(stream, MemWriteSeekFn);

    bool ok = opj_start_compress(codec, img, stream) &&
              opj_encode(codec, stream) &&
              opj_end_compress(codec, stream);

    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    opj_image_destroy(img);

    if (!ok || mws.buf.empty()) return 6;
    return WriteFileUnicode(path, mws.buf.data(), mws.buf.size()) ? 0 : 7;
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<Jp2AllocCtx*>(result->internal_ctx);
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
