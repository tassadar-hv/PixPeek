#pragma once

#include "CodecService.h"
#include <cstdint>
#include <string>

namespace pixpeek {

ImageFormat SniffImageFormatFromBytes(const uint8_t* data, size_t size, const std::wstring& extLower);

} // namespace pixpeek
