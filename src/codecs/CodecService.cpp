#include "CodecService.h"
#include "ApngDecoder.h"
#include "ExtraCodecs.h"
#include "FormatSniffer.h"
#include "PluginManager.h"
#include "WebpCodec.h"
#include "WicCoreCodec.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <cstring>
#include <windows.h>

namespace pixpeek {

ImageFormat CodecService::FormatFromExtension(const std::wstring& extLower) {
    if (extLower == L"jpg" || extLower == L"jpeg" || extLower == L"jpe" || extLower == L"jfif") return ImageFormat::Jpeg;
    if (extLower == L"png") return ImageFormat::Png;
    if (extLower == L"apng") return ImageFormat::Apng;
    if (extLower == L"bmp" || extLower == L"dib" || extLower == L"rle") return ImageFormat::Bmp;
    if (extLower == L"gif") return ImageFormat::Gif;
    if (extLower == L"webp") return ImageFormat::Webp;
    if (extLower == L"tif" || extLower == L"tiff") return ImageFormat::Tiff;
    if (extLower == L"ico" || extLower == L"cur" || extLower == L"ani") return ImageFormat::Ico;
    if (extLower == L"svg") return ImageFormat::Svg;
    if (extLower == L"svgz") return ImageFormat::Svgz;
    if (extLower == L"avif" || extLower == L"avifs") return ImageFormat::Avif;
    if (extLower == L"heic" || extLower == L"heif" || extLower == L"heix" || extLower == L"hevc" || extLower == L"hif") return ImageFormat::Heic;
    if (extLower == L"cr2" || extLower == L"cr3" || extLower == L"crw" || extLower == L"nef" ||
        extLower == L"nrw" || extLower == L"arw" || extLower == L"sr2" || extLower == L"srf" ||
        extLower == L"dng" || extLower == L"orf" || extLower == L"rw2" || extLower == L"raf" ||
        extLower == L"pef" || extLower == L"srw" || extLower == L"raw" || extLower == L"erf" ||
        extLower == L"mrw" || extLower == L"dcr" || extLower == L"kdc" || extLower == L"x3f" ||
        extLower == L"3fr" || extLower == L"rwl" || extLower == L"iiq") return ImageFormat::Raw;
    if (extLower == L"emf") return ImageFormat::Emf;
    if (extLower == L"qoi") return ImageFormat::Qoi;
    if (extLower == L"tga" || extLower == L"tpic") return ImageFormat::Tga;
    if (extLower == L"pcx") return ImageFormat::Pcx;
    if (extLower == L"pbm") return ImageFormat::Pbm;
    if (extLower == L"pgm") return ImageFormat::Pgm;
    if (extLower == L"ppm" || extLower == L"pnm") return ImageFormat::Ppm;
    if (extLower == L"pdf") return ImageFormat::Pdf;
    if (extLower == L"jp2" || extLower == L"j2k" || extLower == L"j2c" || extLower == L"jpc") return ImageFormat::Jp2;
    if (extLower == L"jls") return ImageFormat::Jls;
    if (extLower == L"jxl") return ImageFormat::Jxl;
    if (extLower == L"ecw") return ImageFormat::Ecw;
    return ImageFormat::Unknown;
}

const wchar_t* CodecService::FormatDisplayName(ImageFormat fmt) {
    switch (fmt) {
    case ImageFormat::Jpeg: return L"JPEG";
    case ImageFormat::Png:  return L"PNG";
    case ImageFormat::Apng: return L"APNG";
    case ImageFormat::Bmp:  return L"BMP";
    case ImageFormat::Gif:  return L"GIF";
    case ImageFormat::Webp: return L"WebP";
    case ImageFormat::Tiff: return L"TIFF";
    case ImageFormat::Ico:  return L"ICO";
    case ImageFormat::Svg:  return L"SVG";
    case ImageFormat::Svgz: return L"SVGZ";
    case ImageFormat::Avif: return L"AVIF";
    case ImageFormat::Heic: return L"HEIC";
    case ImageFormat::Raw:  return L"RAW";
    case ImageFormat::Emf:  return L"EMF";
    case ImageFormat::Qoi:  return L"QOI";
    case ImageFormat::Tga:  return L"TGA";
    case ImageFormat::Pcx:  return L"PCX";
    case ImageFormat::Pbm:  return L"PBM";
    case ImageFormat::Pgm:  return L"PGM";
    case ImageFormat::Ppm:  return L"PPM";
    case ImageFormat::Pdf:  return L"PDF";
    case ImageFormat::Jp2:  return L"JP2";
    case ImageFormat::Jls:  return L"JLS";
    case ImageFormat::Jxl:  return L"JXL";
    case ImageFormat::Ecw:  return L"ECW";
    default: return L"Неизвестно";
    }
}

ImageFormat CodecService::DetectFormat(const std::wstring& path) {
    std::wstring ext = GetExtensionLower(path);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return FormatFromExtension(ext);
    }
    uint8_t header[4096]{};
    DWORD got = 0;
    ReadFile(h, header, sizeof(header), &got, nullptr);
    CloseHandle(h);
    return SniffImageFormatFromBytes(header, got, ext);
}

void CodecService::ApplyExifOrientation(ImageBuffer& img, uint16_t orientation) {
    if (!img.IsValid() || orientation <= 1 || orientation > 8) return;
    const uint32_t w = img.width;
    const uint32_t h = img.height;

    // 3 (180°) and 4 (vertical flip) / 2 (horizontal flip) can be done in place, row-wise
    if (orientation == 2 || orientation == 3 || orientation == 4) {
        auto reverseRow = [](uint32_t* row, uint32_t n) noexcept { std::reverse(row, row + n); };
        if (orientation == 2) {
            for (uint32_t y = 0; y < h; ++y) reverseRow(reinterpret_cast<uint32_t*>(img.Row(y)), w);
            return;
        }
        for (uint32_t y = 0; y < h / 2; ++y) {
            uint32_t* a = reinterpret_cast<uint32_t*>(img.Row(y));
            uint32_t* b = reinterpret_cast<uint32_t*>(img.Row(h - 1 - y));
            std::swap_ranges(a, a + w, b);
            if (orientation == 3) { reverseRow(a, w); reverseRow(b, w); }
        }
        if (orientation == 3 && (h & 1)) reverseRow(reinterpret_cast<uint32_t*>(img.Row(h / 2)), w);
        return;
    }

    // 5..8 swap axes: cache-blocked transpose (32x32 tiles) instead of a strided per-pixel loop
    const uint32_t nw = h;
    const uint32_t nh = w;
    ImageBuffer out;
    if (!out.Allocate(nw, nh, img.bpp, img.hasAlpha, img.formatName)) return;

    constexpr uint32_t B = 32;
    for (uint32_t by = 0; by < h; by += B) {
        const uint32_t yEnd = std::min(h, by + B);
        for (uint32_t bx = 0; bx < w; bx += B) {
            const uint32_t xEnd = std::min(w, bx + B);
            for (uint32_t y = by; y < yEnd; ++y) {
                const uint32_t* src = reinterpret_cast<const uint32_t*>(img.Row(y));
                for (uint32_t x = bx; x < xEnd; ++x) {
                    uint32_t dx, dy;
                    switch (orientation) {
                    case 5: dx = y;         dy = x;         break; // transpose
                    case 6: dx = h - 1 - y; dy = x;         break; // 90° CW
                    case 7: dx = h - 1 - y; dy = w - 1 - x; break; // transverse
                    default: dx = y;        dy = w - 1 - x; break; // 8: 90° CCW
                    }
                    reinterpret_cast<uint32_t*>(out.Row(dy))[dx] = src[x];
                }
            }
        }
    }
    img = std::move(out);
}

bool CodecService::DecodeFile(const std::wstring& path,
                              uint32_t pageIndex,
                              uint32_t targetW,
                              uint32_t targetH,
                              AnimatedSequence& outSeq,
                              std::wstring& outError) {
    ImageFormat fmt = DetectFormat(path);
    switch (fmt) {
    case ImageFormat::Jpeg:
    case ImageFormat::Png:
    case ImageFormat::Bmp:
    case ImageFormat::Gif:
    case ImageFormat::Ico:
    case ImageFormat::Tiff:
        return WicCoreCodec::Decode(path, fmt, pageIndex, outSeq, outError);

    case ImageFormat::Apng:
        return ApngDecoder::Decode(path, outSeq, outError);

    case ImageFormat::Webp:
        return WebpCodec::Decode(path, outSeq, outError);

    case ImageFormat::Emf:
    case ImageFormat::Qoi:
    case ImageFormat::Tga:
    case ImageFormat::Pcx:
    case ImageFormat::Pbm:
    case ImageFormat::Pgm:
    case ImageFormat::Ppm:
        return ExtraCodecs::Decode(path, fmt, outSeq, outError);

    case ImageFormat::Raw: {
        if (PluginManager::DecodeWithLazyPlugin(fmt, path, pageIndex, targetW, targetH, outSeq, outError)) {
            return true;
        }
        if (GetExtensionLower(path) == L"raw") {
            return ExtraCodecs::DecodeRawFallback(path, outSeq, outError);
        }
        return false;
    }

    case ImageFormat::Heic:
    case ImageFormat::Avif:
    case ImageFormat::Svg:
    case ImageFormat::Svgz:
    case ImageFormat::Jp2:
    case ImageFormat::Jls:
    case ImageFormat::Jxl:
    case ImageFormat::Pdf:
    case ImageFormat::Ecw:
        return PluginManager::DecodeWithLazyPlugin(fmt, path, pageIndex, targetW, targetH, outSeq, outError);

    default:
        outError = L"Неподдерживаемый или неизвестный формат изображения.";
        return false;
    }
}

bool CodecService::ReadMetadata(const std::wstring& path, ImageMetadata& outMeta) {
    ImageFormat fmt = DetectFormat(path);
    if (WicCoreCodec::ReadMetadata(path, fmt, outMeta)) {
        return true;
    }
    AnimatedSequence seq;
    std::wstring err;
    if (!DecodeFile(path, 0, 0, 0, seq, err)) return false;
    outMeta = seq.metadata;
    return true;
}

bool CodecService::EncodeFile(const std::wstring& path,
                              ImageFormat fmt,
                              const ImageBuffer& img,
                              const EncodeOptions& opts,
                              std::wstring& outError) {
    if (fmt == ImageFormat::Unknown) {
        fmt = FormatFromExtension(GetExtensionLower(path));
    }
    switch (fmt) {
    case ImageFormat::Webp:
        return WebpCodec::Encode(path, img, opts, outError);
    case ImageFormat::Emf:
    case ImageFormat::Qoi:
    case ImageFormat::Tga:
    case ImageFormat::Pcx:
    case ImageFormat::Pbm:
    case ImageFormat::Pgm:
    case ImageFormat::Ppm:
    case ImageFormat::Ico:
    case ImageFormat::Pdf:
    case ImageFormat::Raw:
        return ExtraCodecs::Encode(path, fmt, img, opts, outError);
    case ImageFormat::Jp2:
    case ImageFormat::Jls:
    case ImageFormat::Jxl:
    case ImageFormat::Ecw:
        return PluginManager::EncodeWithLazyPlugin(fmt, path, img, opts.jpegQuality, outError);
    default:
        return WicCoreCodec::Encode(path, fmt, img, opts, outError);
    }
}

bool CodecService::EncodeMultipageTiff(const std::wstring& path,
                                       const std::vector<const ImageBuffer*>& pages,
                                       std::wstring& outError) {
    return WicCoreCodec::EncodeMultipageTiff(path, pages, outError);
}

void CodecService::TrimAndUnloadIdlePlugins() {
    PluginManager::TrimAndUnloadAll();
}

void CodecService::ScheduleStalePluginCacheCleanup() {
    PluginManager::ScheduleStaleCacheCleanup();
}

bool CodecService::IsLazyPluginLoaded(ImageFormat fmt) {
    return PluginManager::IsLoadedForFormat(fmt);
}

std::vector<std::wstring> CodecService::GetLoadedPluginNames() {
    return PluginManager::LoadedPluginNames();
}

} // namespace pixpeek
