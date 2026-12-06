#pragma once

#include "CodecService.h"
#include <string>

namespace pixpeek {

class ExtraCodecs {
public:
    static bool Decode(const std::wstring& path,
                       ImageFormat fmt,
                       AnimatedSequence& outSeq,
                       std::wstring& outError);

    static bool Encode(const std::wstring& path,
                       ImageFormat fmt,
                       const ImageBuffer& img,
                       const EncodeOptions& opts,
                       std::wstring& outError);

    // Fallback decoder for headerless RGB24/RGBA32 .raw dumps when LibRaw cannot identify camera RAW
    static bool DecodeRawFallback(const std::wstring& path,
                                  AnimatedSequence& outSeq,
                                  std::wstring& outError);
};

} // namespace pixpeek
