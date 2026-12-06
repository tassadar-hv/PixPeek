#pragma once

#include "CodecService.h"
#include <string>
#include <vector>

namespace pixpeek {

// Strictly restricted to built-in standard Windows formats (JPEG, static PNG, BMP, GIF, ICO, TIFF).
// NEVER used for HEIC, AVIF, WebP, SVG, or RAW!
class WicCoreCodec {
public:
    static bool Decode(const std::wstring& path,
                       ImageFormat fmt,
                       uint32_t pageIndex,
                       AnimatedSequence& outSeq,
                       std::wstring& outError);

    static bool ReadMetadata(const std::wstring& path, ImageFormat fmt, ImageMetadata& outMeta);

    static bool Encode(const std::wstring& path,
                       ImageFormat fmt,
                       const ImageBuffer& img,
                       const EncodeOptions& opts,
                       std::wstring& outError);

    static bool EncodeMultipageTiff(const std::wstring& path,
                                    const std::vector<const ImageBuffer*>& pages,
                                    std::wstring& outError);
};

} // namespace pixpeek
