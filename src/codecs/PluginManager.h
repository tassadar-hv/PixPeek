#pragma once

#include "CodecService.h"
#include "PixPeekPlugin.h"
#include <string>
#include <vector>

namespace pixpeek {

class PluginManager {
public:
    static bool DecodeWithLazyPlugin(ImageFormat fmt,
                                     const std::wstring& path,
                                     uint32_t pageIndex,
                                     uint32_t targetW,
                                     uint32_t targetH,
                                     AnimatedSequence& outSeq,
                                     std::wstring& outError);

    static bool EncodeWithLazyPlugin(ImageFormat fmt,
                                     const std::wstring& path,
                                     const ImageBuffer& img,
                                     int quality,
                                     std::wstring& outError);

    static void TrimAndUnloadAll();
    static void ScheduleStaleCacheCleanup();
    static bool IsLoadedForFormat(ImageFormat fmt);
    static std::vector<std::wstring> LoadedPluginNames();
};

} // namespace pixpeek
