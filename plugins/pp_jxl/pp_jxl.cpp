#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <jxl/decode.h>
#include <jxl/decode_cxx.h>
#include <jxl/encode.h>
#include <jxl/encode_cxx.h>
#include <jxl/thread_parallel_runner.h>
#include <jxl/thread_parallel_runner_cxx.h>
#include <algorithm>
#include <cstring>
#include <vector>
#include <windows.h>

namespace {

struct JxlAllocCtx {
    std::vector<uint8_t*> buffers;
    std::vector<bool> isVirtual;
    std::vector<uint32_t> delays;
};

uint8_t* AllocPixels(size_t bytes, bool& outIsVirtual) {
    if (bytes >= 256 * 1024) {
        outIsVirtual = true;
        return static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    }
    outIsVirtual = false;
    return static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), 0, bytes));
}

void FreePixels(uint8_t* p, bool isVirtual) {
    if (!p) return;
    if (isVirtual) VirtualFree(p, 0, MEM_RELEASE);
    else HeapFree(GetProcessHeap(), 0, p);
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

} // namespace

extern "C" {

PP_API uint32_t PP_CALL pp_get_api_version(void) {
    return PIXPEEK_PLUGIN_API_VERSION;
}

PP_API int32_t PP_CALL pp_decode_file(const wchar_t* path, uint32_t /*target_w*/, uint32_t /*target_h*/, PPImageResult* out_result) {
    if (!out_result) return 1;
    std::memset(out_result, 0, sizeof(*out_result));

    std::vector<uint8_t> bytes;
    if (!ReadFileUnicode(path, bytes) || bytes.size() < 2) return 2;

    auto runner = JxlThreadParallelRunnerMake(nullptr, JxlThreadParallelRunnerDefaultNumWorkerThreads());
    auto dec = JxlDecoderMake(nullptr);
    if (!dec) return 3;

    if (JxlDecoderSubscribeEvents(dec.get(),
                                  JXL_DEC_BASIC_INFO | JXL_DEC_FRAME | JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS) {
        return 4;
    }
    if (runner) {
        JxlDecoderSetParallelRunner(dec.get(), JxlThreadParallelRunner, runner.get());
    }
    if (JxlDecoderSetInput(dec.get(), bytes.data(), bytes.size()) != JXL_DEC_SUCCESS) {
        return 5;
    }
    JxlDecoderCloseInput(dec.get());

    JxlBasicInfo info{};
    JxlPixelFormat pixFmt{ 4, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0 };
    auto* ctx = new JxlAllocCtx();
    uint32_t curDelayMs = 100;
    bool gotInfo = false;
    uint32_t w = 0, h = 0;

    for (;;) {
        JxlDecoderStatus status = JxlDecoderProcessInput(dec.get());
        if (status == JXL_DEC_ERROR || status == JXL_DEC_NEED_MORE_INPUT) {
            break;
        } else if (status == JXL_DEC_BASIC_INFO) {
            if (JxlDecoderGetBasicInfo(dec.get(), &info) != JXL_DEC_SUCCESS ||
                info.xsize == 0 || info.ysize == 0) {
                break;
            }
            w = info.xsize;
            h = info.ysize;
            gotInfo = true;
        } else if (status == JXL_DEC_FRAME) {
            JxlFrameHeader fh{};
            if (JxlDecoderGetFrameHeader(dec.get(), &fh) == JXL_DEC_SUCCESS && info.have_animation) {
                uint32_t num = info.animation.tps_numerator ? info.animation.tps_numerator : 1000u;
                uint32_t den = info.animation.tps_denominator ? info.animation.tps_denominator : 1u;
                curDelayMs = static_cast<uint32_t>((static_cast<uint64_t>(fh.duration) * den * 1000ULL) / num);
                if (curDelayMs == 0) curDelayMs = 100;
            }
        } else if (status == JXL_DEC_NEED_IMAGE_OUT_BUFFER) {
            if (!gotInfo) break;
            size_t needed = 0;
            if (JxlDecoderImageOutBufferSize(dec.get(), &pixFmt, &needed) != JXL_DEC_SUCCESS) break;
            bool isVirt = false;
            uint8_t* buf = AllocPixels(needed, isVirt);
            if (!buf) break;
            ctx->buffers.push_back(buf);
            ctx->isVirtual.push_back(isVirt);
            ctx->delays.push_back(curDelayMs);
            if (JxlDecoderSetImageOutBuffer(dec.get(), &pixFmt, buf, needed) != JXL_DEC_SUCCESS) break;
        } else if (status == JXL_DEC_FULL_IMAGE) {
            // Convert RGBA -> BGRA in place for the latest frame
            if (!ctx->buffers.empty()) {
                uint8_t* p = ctx->buffers.back();
                size_t totalPx = static_cast<size_t>(w) * h;
                for (size_t i = 0; i < totalPx; ++i) {
                    std::swap(p[i * 4 + 0], p[i * 4 + 2]);
                }
            }
        } else if (status == JXL_DEC_SUCCESS) {
            break;
        }
    }

    if (!gotInfo || ctx->buffers.empty()) {
        for (size_t i = 0; i < ctx->buffers.size(); ++i) FreePixels(ctx->buffers[i], ctx->isVirtual[i]);
        delete ctx;
        return 6;
    }

    out_result->width = w;
    out_result->height = h;
    out_result->stride = w * 4u;
    out_result->bpp = static_cast<uint16_t>((info.num_color_channels + (info.alpha_bits > 0 ? 1 : 0)) *
                                            (info.bits_per_sample ? info.bits_per_sample : 8));
    out_result->has_alpha = info.alpha_bits > 0 ? 1u : 0u;
    out_result->is_animated = (info.have_animation && ctx->buffers.size() > 1) ? 1u : 0u;
    out_result->bgra_pixels = ctx->buffers[0];
    out_result->frame_count = static_cast<uint32_t>(ctx->buffers.size());
    if (ctx->buffers.size() > 1) {
        out_result->frame_buffers = ctx->buffers.data();
        out_result->frame_delays_ms = ctx->delays.data();
        out_result->loop_count = info.animation.num_loops;
    }
    out_result->internal_ctx = ctx;
    wcscpy_s(out_result->format_name, L"JPEG XL (libjxl)");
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

    auto runner = JxlThreadParallelRunnerMake(nullptr, JxlThreadParallelRunnerDefaultNumWorkerThreads());
    auto enc = JxlEncoderMake(nullptr);
    if (!enc) return 2;
    if (runner) {
        JxlEncoderSetParallelRunner(enc.get(), JxlThreadParallelRunner, runner.get());
    }

    uint32_t channels = has_alpha ? 4u : 3u;
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * channels);
    uint8_t* dst = rgb.data();
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* row = bgra_pixels + static_cast<size_t>(y) * stride;
        for (uint32_t x = 0; x < width; ++x) {
            *dst++ = row[x * 4 + 2];
            *dst++ = row[x * 4 + 1];
            *dst++ = row[x * 4 + 0];
            if (has_alpha) *dst++ = row[x * 4 + 3];
        }
    }

    bool lossless = (quality >= 100);
    JxlBasicInfo info{};
    JxlEncoderInitBasicInfo(&info);
    info.xsize = width;
    info.ysize = height;
    info.bits_per_sample = 8;
    info.num_color_channels = 3;
    info.num_extra_channels = has_alpha ? 1u : 0u;
    info.alpha_bits = has_alpha ? 8u : 0u;
    info.uses_original_profile = lossless ? JXL_TRUE : JXL_FALSE;
    if (JxlEncoderSetBasicInfo(enc.get(), &info) != JXL_ENC_SUCCESS) return 3;

    JxlColorEncoding color{};
    JxlColorEncodingSetToSRGB(&color, JXL_FALSE);
    if (JxlEncoderSetColorEncoding(enc.get(), &color) != JXL_ENC_SUCCESS) return 4;

    JxlEncoderFrameSettings* settings = JxlEncoderFrameSettingsCreate(enc.get(), nullptr);
    if (!settings) return 5;
    if (lossless) {
        JxlEncoderSetFrameLossless(settings, JXL_TRUE);
    } else {
        float dist = JxlEncoderDistanceFromQuality(static_cast<float>(std::clamp(quality, 1, 99)));
        JxlEncoderSetFrameDistance(settings, dist);
    }
    JxlEncoderFrameSettingsSetOption(settings, JXL_ENC_FRAME_SETTING_EFFORT, 5);

    JxlPixelFormat pixFmt{ channels, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0 };
    if (JxlEncoderAddImageFrame(settings, &pixFmt, rgb.data(), rgb.size()) != JXL_ENC_SUCCESS) {
        return 6;
    }
    JxlEncoderCloseInput(enc.get());

    std::vector<uint8_t> compressed(65536);
    uint8_t* nextOut = compressed.data();
    size_t availOut = compressed.size();
    JxlEncoderStatus status = JXL_ENC_NEED_MORE_OUTPUT;
    while (status == JXL_ENC_NEED_MORE_OUTPUT) {
        status = JxlEncoderProcessOutput(enc.get(), &nextOut, &availOut);
        if (status == JXL_ENC_NEED_MORE_OUTPUT) {
            size_t offset = static_cast<size_t>(nextOut - compressed.data());
            compressed.resize(compressed.size() * 2);
            nextOut = compressed.data() + offset;
            availOut = compressed.size() - offset;
        }
    }
    if (status != JXL_ENC_SUCCESS) return 7;
    compressed.resize(static_cast<size_t>(nextOut - compressed.data()));
    return WriteFileUnicode(path, compressed.data(), compressed.size()) ? 0 : 8;
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<JxlAllocCtx*>(result->internal_ctx);
        for (size_t i = 0; i < ctx->buffers.size(); ++i) {
            FreePixels(ctx->buffers[i], ctx->isVirtual[i]);
        }
        delete ctx;
    }
    std::memset(result, 0, sizeof(*result));
}

PP_API void PP_CALL pp_trim_caches(void) {}

} // extern "C"
