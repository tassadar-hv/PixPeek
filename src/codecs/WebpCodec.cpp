#include "WebpCodec.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <cstring>
#include <webp/decode.h>
#include <webp/demux.h>
#include <webp/encode.h>

namespace pixpeek {

bool WebpCodec::Decode(const std::wstring& path, AnimatedSequence& outSeq, std::wstring& outError) {
    outSeq.Clear();
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(path, bytes) || bytes.empty()) {
        outError = L"Не удалось прочитать файл WebP.";
        return false;
    }

    WebPData data{ bytes.data(), bytes.size() };
    WebPAnimDecoderOptions decOpts;
    WebPAnimDecoderOptionsInit(&decOpts);
    decOpts.color_mode = MODE_BGRA;
    decOpts.use_threads = 1;

    WebPAnimDecoder* dec = WebPAnimDecoderNew(&data, &decOpts);
    if (!dec) {
        outError = L"Некорректный или повреждённый файл WebP.";
        return false;
    }

    WebPAnimInfo info{};
    if (!WebPAnimDecoderGetInfo(dec, &info) || info.canvas_width == 0 || info.canvas_height == 0) {
        WebPAnimDecoderDelete(dec);
        outError = L"Не удалось получить параметры WebP.";
        return false;
    }

    outSeq.metadata.width = info.canvas_width;
    outSeq.metadata.height = info.canvas_height;
    outSeq.metadata.bpp = 32;
    outSeq.metadata.fileSize = bytes.size();
    outSeq.metadata.formatDesc = L"WebP";
    outSeq.loopCount = info.loop_count;
    outSeq.isAnimated = (info.frame_count > 1);
    outSeq.totalPages = info.frame_count;

    int prevTs = 0;
    while (WebPAnimDecoderHasMoreFrames(dec)) {
        uint8_t* rgba = nullptr;
        int ts = 0;
        if (!WebPAnimDecoderGetNext(dec, &rgba, &ts)) break;

        ImageBuffer buf;
        if (!buf.Allocate(info.canvas_width, info.canvas_height, 32, true, L"WebP")) {
            WebPAnimDecoderDelete(dec);
            outError = L"Недостаточно памяти для кадра WebP.";
            return false;
        }
        std::memcpy(buf.Pixels(), rgba, static_cast<size_t>(info.canvas_width) * info.canvas_height * 4);
        int delay = ts - prevTs;
        if (delay <= 0 && outSeq.isAnimated) delay = 100;
        prevTs = ts;

        outSeq.frames.push_back(std::move(buf));
        outSeq.delaysMs.push_back(outSeq.isAnimated ? static_cast<uint32_t>(std::max(10, delay)) : 0u);
    }

    WebPAnimDecoderDelete(dec);
    if (outSeq.frames.empty()) {
        outError = L"В файле WebP не найдено кадров.";
        return false;
    }
    return true;
}

bool WebpCodec::Encode(const std::wstring& path, const ImageBuffer& img,
                       const EncodeOptions& opts, std::wstring& outError) {
    if (!img.IsValid()) {
        outError = L"Некорректный буфер изображения.";
        return false;
    }
    uint8_t* outPtr = nullptr;
    size_t outSize = 0;
    if (opts.webpLossless) {
        outSize = WebPEncodeLosslessBGRA(img.Pixels(), static_cast<int>(img.width),
                                         static_cast<int>(img.height),
                                         static_cast<int>(img.strideBytes), &outPtr);
    } else {
        float q = static_cast<float>(std::clamp(opts.webpQuality, 1, 100));
        outSize = WebPEncodeBGRA(img.Pixels(), static_cast<int>(img.width),
                                 static_cast<int>(img.height),
                                 static_cast<int>(img.strideBytes), q, &outPtr);
    }
    if (!outPtr || outSize == 0) {
        outError = L"Ошибка кодирования WebP.";
        return false;
    }
    bool ok = WriteFileAtomic(path, outPtr, outSize);
    WebPFree(outPtr);
    if (!ok) {
        outError = L"Ошибка записи файла WebP.";
    }
    return ok;
}

} // namespace pixpeek
