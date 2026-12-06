#pragma once

#include "CodecService.h"
#include <string>

namespace pixpeek {

class ApngDecoder {
public:
    static bool Decode(const std::wstring& path, AnimatedSequence& outSeq, std::wstring& outError);
};

} // namespace pixpeek
