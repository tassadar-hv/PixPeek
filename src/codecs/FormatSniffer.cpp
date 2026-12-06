#include "FormatSniffer.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <windows.h>

namespace pixpeek {

namespace {

uint32_t ReadBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

uint16_t ReadBE16(const uint8_t* p) {
    return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

uint16_t ReadLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t ReadLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

bool IsRawExtension(const std::wstring& extLower) {
    static const std::unordered_set<std::wstring> kRawExts = {
        L"cr2", L"cr3", L"crw", L"nef", L"nrw", L"arw", L"sr2", L"srf",
        L"dng", L"orf", L"rw2", L"raf", L"pef", L"srw", L"raw", L"erf",
        L"mrw", L"dcr", L"kdc", L"x3f", L"3fr", L"rwl", L"iiq"
    };
    return kRawExts.count(extLower) > 0;
}

bool CheckTiffHasDngTag(const uint8_t* data, size_t size, bool littleEndian) {
    if (size < 8) return false;
    uint32_t ifdOffset = littleEndian ? ReadLE32(data + 4) : ReadBE32(data + 4);
    if (ifdOffset + 2 > size) return false;
    uint16_t count = littleEndian ? ReadLE16(data + ifdOffset) : ReadBE16(data + ifdOffset);
    size_t pos = static_cast<size_t>(ifdOffset) + 2;
    for (uint16_t i = 0; i < count && pos + 12 <= size; ++i, pos += 12) {
        uint16_t tag = littleEndian ? ReadLE16(data + pos) : ReadBE16(data + pos);
        if (tag == 0xC612) { // DNGVersion
            return true;
        }
    }
    return false;
}

bool MatchesAscii4(const uint8_t* p, const char* fourcc) {
    return std::memcmp(p, fourcc, 4) == 0;
}

bool ContainsCaseInsensitive(const char* buf, size_t len, const char* needle) {
    size_t nlen = std::strlen(needle);
    if (nlen == 0 || len < nlen) return false;
    for (size_t i = 0; i <= len - nlen; ++i) {
        bool match = true;
        for (size_t j = 0; j < nlen; ++j) {
            char a = buf[i + j];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (a != needle[j]) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
}

} // namespace

ImageFormat SniffImageFormatFromBytes(const uint8_t* data, size_t size, const std::wstring& extLower) {
    if (!data || size < 4) {
        return CodecService::FormatFromExtension(extLower);
    }

    // 1. JPEG-LS (FF D8 ... FF F7) vs standard JPEG (FF D8 FF)
    if (size >= 4 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        if (data[3] == 0xF7 || extLower == L"jls") {
            return ImageFormat::Jls;
        }
        // Scan JPEG markers in header buffer for SOF55 (0xF7) before standard SOF/SOS
        size_t pos = 2;
        while (pos + 4 <= size && data[pos] == 0xFF) {
            while (pos < size && data[pos] == 0xFF) ++pos;
            if (pos >= size) break;
            uint8_t marker = data[pos++];
            if (marker == 0xF7) return ImageFormat::Jls;
            if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2 || marker == 0xDA || marker == 0xD9) break;
            if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) continue;
            if (pos + 2 > size) break;
            uint16_t segLen = ReadBE16(data + pos);
            if (segLen < 2 || pos + segLen > size) break;
            pos += segLen;
        }
        return ImageFormat::Jpeg;
    }

    // 1b. JPEG XL (bare codestream FF 0A or ISOBMFF JXL container)
    if (size >= 2 && data[0] == 0xFF && data[1] == 0x0A) {
        return ImageFormat::Jxl;
    }
    static const uint8_t kJxlContainer[12] = {
        0x00, 0x00, 0x00, 0x0C, 'J', 'X', 'L', ' ', 0x0D, 0x0A, 0x87, 0x0A
    };
    if (size >= 12 && std::memcmp(data, kJxlContainer, 12) == 0) {
        return ImageFormat::Jxl;
    }

    // 1c. JPEG 2000 (JP2 container or J2K codestream FF 4F FF 51)
    static const uint8_t kJp2Container[12] = {
        0x00, 0x00, 0x00, 0x0C, 0x6A, 0x50, 0x20, 0x20, 0x0D, 0x0A, 0x87, 0x0A
    };
    if ((size >= 12 && std::memcmp(data, kJp2Container, 12) == 0) ||
        (size >= 4 && data[0] == 0xFF && data[1] == 0x4F && data[2] == 0xFF && data[3] == 0x51)) {
        return ImageFormat::Jp2;
    }

    // 1d. QOI ("qoif")
    if (size >= 14 && MatchesAscii4(data, "qoif")) {
        return ImageFormat::Qoi;
    }

    // 1e. PDF ("%PDF-")
    if (size >= 5 && std::memcmp(data, "%PDF-", 5) == 0) {
        return ImageFormat::Pdf;
    }

    // 1f. EMF (record type 1 + " EMF" signature at offset 40)
    if (size >= 44 && ReadLE32(data) == 1u &&
        data[40] == 0x20 && data[41] == 'E' && data[42] == 'M' && data[43] == 'F') {
        return ImageFormat::Emf;
    }

    // 1g. ECW (Enhanced Compressed Wavelet: 'e' + version 2/3)
    if (size >= 16 && data[0] == 0x65 && (data[1] == 0x02 || data[1] == 0x03) &&
        (extLower == L"ecw" || (data[2] <= 4 && data[3] <= 4 && data[4] <= 16))) {
        return ImageFormat::Ecw;
    }

    // 2. PNG vs APNG
    static const uint8_t kPngSig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (size >= 8 && std::memcmp(data, kPngSig, 8) == 0) {
        size_t pos = 8;
        while (pos + 12 <= size) {
            uint32_t chunkLen = ReadBE32(data + pos);
            const uint8_t* type = data + pos + 4;
            if (MatchesAscii4(type, "acTL")) return ImageFormat::Apng;
            if (MatchesAscii4(type, "IDAT") || MatchesAscii4(type, "IEND")) break;
            size_t next = pos + 12 + static_cast<size_t>(chunkLen);
            if (next <= pos || next > size) break;
            pos = next;
        }
        return ImageFormat::Png;
    }

    // 3. BMP
    if (data[0] == 'B' && data[1] == 'M') {
        return ImageFormat::Bmp;
    }

    // 4. GIF
    if (size >= 6 && std::memcmp(data, "GIF8", 4) == 0 && (data[4] == '7' || data[4] == '9') && data[5] == 'a') {
        return ImageFormat::Gif;
    }

    // 5. RIFF / WEBP (or ANI cursor)
    if (size >= 12 && MatchesAscii4(data, "RIFF")) {
        if (MatchesAscii4(data + 8, "WEBP")) return ImageFormat::Webp;
        if (MatchesAscii4(data + 8, "ACON")) return ImageFormat::Ico;
    }

    // 6. ICO / CUR
    if (data[0] == 0 && data[1] == 0 && (data[2] == 1 || data[2] == 2) && data[3] == 0) {
        return ImageFormat::Ico;
    }

    // 7. ISO BMFF (HEIC / AVIF / CR3)
    if (size >= 12 && MatchesAscii4(data + 4, "ftyp")) {
        uint32_t boxSize = ReadBE32(data);
        size_t limit = std::min<size_t>(size, boxSize >= 12 ? boxSize : 64);
        bool sawAvif = false;
        bool sawHeic = false;
        bool sawCrx = false;

        auto classifyBrand = [&](const uint8_t* b) {
            if (MatchesAscii4(b, "avif") || MatchesAscii4(b, "avis")) sawAvif = true;
            else if (MatchesAscii4(b, "heic") || MatchesAscii4(b, "heix") ||
                     MatchesAscii4(b, "hevc") || MatchesAscii4(b, "hevx") ||
                     MatchesAscii4(b, "mif1") || MatchesAscii4(b, "msf1")) sawHeic = true;
            else if (MatchesAscii4(b, "crx ")) sawCrx = true;
        };

        classifyBrand(data + 8);
        for (size_t off = 16; off + 4 <= limit; off += 4) {
            classifyBrand(data + off);
        }

        if (sawCrx) return ImageFormat::Raw;
        if (sawAvif) return ImageFormat::Avif;
        if (sawHeic) return ImageFormat::Heic;
    }

    // 8. Camera RAW special magic (Fuji, Panasonic RW2, Olympus ORF)
    if (size >= 15 && std::memcmp(data, "FUJIFILMCCD-RAW", 15) == 0) {
        return ImageFormat::Raw;
    }
    if (data[0] == 0x49 && data[1] == 0x49 && data[2] == 0x55 && data[3] == 0x00) {
        return ImageFormat::Raw; // Panasonic RW2
    }
    if (data[0] == 0x49 && data[1] == 0x49 && (data[2] == 0x52 && (data[3] == 0x4F || data[3] == 0x53))) {
        return ImageFormat::Raw; // Olympus ORF
    }

    // 9. TIFF vs TIFF-based RAW (CR2 / DNG / NEF / ARW / PEF / SRW...)
    if ((data[0] == 'I' && data[1] == 'I' && data[2] == 0x2A && data[3] == 0x00) ||
        (data[0] == 'M' && data[1] == 'M' && data[2] == 0x00 && data[3] == 0x2A)) {
        if (size >= 10 && data[8] == 'C' && data[9] == 'R') {
            return ImageFormat::Raw; // Canon CR2
        }
        bool le = (data[0] == 'I');
        if (CheckTiffHasDngTag(data, size, le) || IsRawExtension(extLower)) {
            return ImageFormat::Raw;
        }
        return ImageFormat::Tiff;
    }

    // 10. Netpbm (PBM / PGM / PPM)
    if (size >= 3 && data[0] == 'P' &&
        (data[2] == ' ' || data[2] == '\t' || data[2] == '\r' || data[2] == '\n' || data[2] == '#')) {
        if (data[1] == '1' || data[1] == '4') return ImageFormat::Pbm;
        if (data[1] == '2' || data[1] == '5') return ImageFormat::Pgm;
        if (data[1] == '3' || data[1] == '6') return ImageFormat::Ppm;
    }

    // 10b. PCX (Zsoft Paintbrush)
    if (size >= 128 && data[0] == 0x0A && data[1] <= 5 && data[2] <= 1 &&
        (data[3] == 1 || data[3] == 2 || data[3] == 4 || data[3] == 8) &&
        data[64] == 0 && data[65] >= 1 && data[65] <= 4) {
        uint16_t xmin = ReadLE16(data + 4);
        uint16_t ymin = ReadLE16(data + 6);
        uint16_t xmax = ReadLE16(data + 8);
        uint16_t ymax = ReadLE16(data + 10);
        uint16_t bpl = ReadLE16(data + 66);
        if (xmin <= xmax && ymin <= ymax && bpl > 0) {
            return ImageFormat::Pcx;
        }
    }

    // 11. SVGZ (gzipped SVG)
    if (data[0] == 0x1F && data[1] == 0x8B) {
        if (extLower == L"svgz" || extLower == L"svg") return ImageFormat::Svgz;
    }

    // 12. SVG XML text
    {
        size_t probeLen = std::min<size_t>(size, 1024);
        const char* txt = reinterpret_cast<const char*>(data);
        if (ContainsCaseInsensitive(txt, probeLen, "<svg")) {
            return ImageFormat::Svg;
        }
    }

    return CodecService::FormatFromExtension(extLower);
}

} // namespace pixpeek
