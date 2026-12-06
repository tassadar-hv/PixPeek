#pragma once

#include "PixPeekTypes.h"
#include <string>
#include <vector>

namespace pixpeek {

enum class ImageFormat {
    Unknown = 0,
    Jpeg,
    Png,
    Apng,
    Bmp,
    Gif,
    Webp,
    Tiff,
    Ico,
    Svg,
    Svgz,
    Avif,
    Heic,
    Raw,
    Emf,
    Qoi,
    Tga,
    Pcx,
    Pbm,
    Pgm,
    Ppm,
    Pdf,
    Jp2,
    Jls,
    Jxl,
    Ecw
};

struct EncodeOptions {
    int jpegQuality = 90;     // 1..100
    int pngCompression = 6;   // 0..9
    int webpQuality = 90;     // 1..100
    bool webpLossless = false;
    bool tiffLzw = true;
};

class CodecService {
public:
    // Magic-byte sniffer first; extension fallback only for headerless/RAW variants
    static ImageFormat DetectFormat(const std::wstring& path);
    static ImageFormat FormatFromExtension(const std::wstring& extLower);
    static const wchar_t* FormatDisplayName(ImageFormat fmt);

    // Decodes image, multipage file, or animated sequence into 32bpp BGRA buffers.
    // targetW/targetH == 0 decodes native dimensions; non-zero hints SVG rasterization size.
    static bool DecodeFile(const std::wstring& path,
                           uint32_t pageIndex,
                           uint32_t targetW,
                           uint32_t targetH,
                           AnimatedSequence& outSeq,
                           std::wstring& outError);

    // Fast metadata-only reader (dimensions, EXIF, compression, filesize)
    static bool ReadMetadata(const std::wstring& path, ImageMetadata& outMeta);

    // Encodes ImageBuffer to target path/format
    static bool EncodeFile(const std::wstring& path,
                           ImageFormat fmt,
                           const ImageBuffer& img,
                           const EncodeOptions& opts,
                           std::wstring& outError);

    // Encodes multipage TIFF
    static bool EncodeMultipageTiff(const std::wstring& path,
                                    const std::vector<const ImageBuffer*>& pages,
                                    std::wstring& outError);

    // Applies EXIF orientation tag (1..8) to pixel buffer
    static void ApplyExifOrientation(ImageBuffer& img, uint16_t orientation);

    // Never loads lazy plugins during resident idle startup.
    // Unloads any loaded lazy plugin DLLs (pp_heif/pp_avif/pp_raw/pp_svg) when idle.
    static void TrimAndUnloadIdlePlugins();
    // Background cleanup of stale CRC-versioned DLLs in %LOCALAPPDATA%\PixPeek\plugins_cache
    static void ScheduleStalePluginCacheCleanup();

    // Diagnostic/test inspection helpers
    static bool IsLazyPluginLoaded(ImageFormat fmt);
    static std::vector<std::wstring> GetLoadedPluginNames();
};

} // namespace pixpeek
