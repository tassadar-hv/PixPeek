#pragma once

#include "CodecService.h"
#include <string>

namespace pixpeek {

// Self-contained static & animated WebP decoder/encoder via libwebp + libwebpdemux
class WebpCodec {
public:
    static bool Decode(const std::wstring& path, AnimatedSequence& outSeq, std::wstring& outError);
    static bool Encode(const std::wstring& path, const ImageBuffer& img,
                       const EncodeOptions& opts, std::wstring& outError);
};

} // namespace pixpeek
