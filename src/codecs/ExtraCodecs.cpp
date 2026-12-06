#include "ExtraCodecs.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <objbase.h>
#include <string>
#include <vector>
#include <wincodec.h>
#include <windows.h>
#include <zlib.h>

namespace pixpeek {

namespace {

constexpr uint32_t kMaxImageDim = 32768u;
constexpr size_t kMaxFileBytes = 512ULL * 1024ULL * 1024ULL;

bool ReadAllBytes(const std::wstring& path, std::vector<uint8_t>& out, uint64_t& outSize) {
    out.clear();
    outSize = 0;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || static_cast<uint64_t>(sz.QuadPart) > kMaxFileBytes) {
        CloseHandle(h);
        return false;
    }
    outSize = static_cast<uint64_t>(sz.QuadPart);
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t off = 0;
    while (off < out.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(out.size() - off, 16ULL * 1024ULL * 1024ULL));
        DWORD got = 0;
        if (!ReadFile(h, out.data() + off, chunk, &got, nullptr) || got == 0) {
            CloseHandle(h);
            out.clear();
            return false;
        }
        off += got;
    }
    CloseHandle(h);
    return true;
}

bool WriteAllBytes(const std::wstring& path, const uint8_t* data, size_t size, std::wstring& outError) {
    EnsureDirectoryExists(GetDirectoryName(path));
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        outError = L"Не удалось открыть файл для записи.";
        return false;
    }
    size_t off = 0;
    while (off < size) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(size - off, 16ULL * 1024ULL * 1024ULL));
        DWORD written = 0;
        if (!WriteFile(h, data + off, chunk, &written, nullptr) || written != chunk) {
            CloseHandle(h);
            outError = L"Ошибка записи данных в файл.";
            return false;
        }
        off += written;
    }
    CloseHandle(h);
    return true;
}

uint16_t ReadLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t ReadBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

void WriteLE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void WriteLE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void WriteBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void FillSeqSingle(AnimatedSequence& outSeq, ImageBuffer&& buf, uint64_t fileSize, const wchar_t* desc) {
    outSeq.Clear();
    outSeq.metadata.width = buf.width;
    outSeq.metadata.height = buf.height;
    outSeq.metadata.bpp = buf.bpp;
    outSeq.metadata.fileSize = fileSize;
    outSeq.metadata.formatDesc = desc;
    outSeq.totalPages = 1;
    outSeq.activePage = 0;
    outSeq.frames.push_back(std::move(buf));
    outSeq.delaysMs.push_back(0);
}

// ============================================================================
// 1. QOI (Quite OK Image) — MIT specification
// ============================================================================

struct QoiPx { uint8_t r = 0, g = 0, b = 0, a = 255; };

inline uint8_t QoiHash(const QoiPx& p) {
    return static_cast<uint8_t>((p.r * 3u + p.g * 5u + p.b * 7u + p.a * 11u) & 63u);
}

bool DecodeQoi(const std::vector<uint8_t>& data, uint64_t fileSize, AnimatedSequence& outSeq, std::wstring& outError) {
    if (data.size() < 22 || std::memcmp(data.data(), "qoif", 4) != 0) {
        outError = L"Повреждённый заголовок QOI.";
        return false;
    }
    uint32_t w = ReadBE32(data.data() + 4);
    uint32_t h = ReadBE32(data.data() + 8);
    uint8_t channels = data[12];
    if (w == 0 || h == 0 || w > kMaxImageDim || h > kMaxImageDim || (channels != 3 && channels != 4)) {
        outError = L"Недопустимые параметры изображения QOI.";
        return false;
    }

    ImageBuffer buf;
    if (!buf.Allocate(w, h, static_cast<uint16_t>(channels * 8), channels == 4, L"QOI")) {
        outError = L"Недостаточно памяти для декодирования QOI.";
        return false;
    }

    QoiPx index[64]{};
    for (auto& c : index) c = { 0, 0, 0, 0 };
    QoiPx px{ 0, 0, 0, 255 };
    size_t pos = 14;
    const size_t endLimit = data.size() - 8;
    int run = 0;

    uint8_t* dst = buf.Pixels();
    const uint64_t totalPx = static_cast<uint64_t>(w) * h;
    for (uint64_t i = 0; i < totalPx; ++i) {
        if (run > 0) {
            --run;
        } else if (pos < endLimit) {
            uint8_t b1 = data[pos++];
            if (b1 == 0xFE) {
                if (pos + 3 > data.size()) break;
                px.r = data[pos++];
                px.g = data[pos++];
                px.b = data[pos++];
            } else if (b1 == 0xFF) {
                if (pos + 4 > data.size()) break;
                px.r = data[pos++];
                px.g = data[pos++];
                px.b = data[pos++];
                px.a = data[pos++];
            } else if ((b1 & 0xC0u) == 0x00u) {
                px = index[b1 & 0x3Fu];
            } else if ((b1 & 0xC0u) == 0x40u) {
                px.r = static_cast<uint8_t>(px.r + ((b1 >> 4) & 3) - 2);
                px.g = static_cast<uint8_t>(px.g + ((b1 >> 2) & 3) - 2);
                px.b = static_cast<uint8_t>(px.b + (b1 & 3) - 2);
            } else if ((b1 & 0xC0u) == 0x80u) {
                if (pos >= data.size()) break;
                uint8_t b2 = data[pos++];
                int vg = static_cast<int>(b1 & 0x3Fu) - 32;
                px.r = static_cast<uint8_t>(px.r + vg - 8 + ((b2 >> 4) & 0x0F));
                px.g = static_cast<uint8_t>(px.g + vg);
                px.b = static_cast<uint8_t>(px.b + vg - 8 + (b2 & 0x0F));
            } else {
                run = static_cast<int>(b1 & 0x3Fu);
            }
            index[QoiHash(px)] = px;
        }
        dst[i * 4 + 0] = px.b;
        dst[i * 4 + 1] = px.g;
        dst[i * 4 + 2] = px.r;
        dst[i * 4 + 3] = (channels == 4) ? px.a : 255u;
    }

    FillSeqSingle(outSeq, std::move(buf), fileSize, L"QOI");
    return true;
}

bool EncodeQoi(const std::wstring& path, const ImageBuffer& img, std::wstring& outError) {
    uint8_t channels = img.hasAlpha ? 4u : 3u;
    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(img.width) * img.height * channels / 2 + 64);

    out.push_back('q'); out.push_back('o'); out.push_back('i'); out.push_back('f');
    WriteBE32(out, img.width);
    WriteBE32(out, img.height);
    out.push_back(channels);
    out.push_back(0); // sRGB with linear alpha

    QoiPx index[64]{};
    for (auto& c : index) c = { 0, 0, 0, 0 };
    QoiPx prev{ 0, 0, 0, 255 };
    int run = 0;

    const uint64_t totalPx = static_cast<uint64_t>(img.width) * img.height;
    uint64_t idxPx = 0;
    for (uint32_t y = 0; y < img.height; ++y) {
        const uint8_t* row = img.Row(y);
        for (uint32_t x = 0; x < img.width; ++x, ++idxPx) {
            QoiPx px{ row[x * 4 + 2], row[x * 4 + 1], row[x * 4 + 0],
                      channels == 4 ? row[x * 4 + 3] : static_cast<uint8_t>(255) };
            if (px.r == prev.r && px.g == prev.g && px.b == prev.b && px.a == prev.a) {
                ++run;
                if (run == 62 || idxPx + 1 == totalPx) {
                    out.push_back(static_cast<uint8_t>(0xC0u | static_cast<uint8_t>(run - 1)));
                    run = 0;
                }
            } else {
                if (run > 0) {
                    out.push_back(static_cast<uint8_t>(0xC0u | static_cast<uint8_t>(run - 1)));
                    run = 0;
                }
                uint8_t h = QoiHash(px);
                if (index[h].r == px.r && index[h].g == px.g && index[h].b == px.b && index[h].a == px.a) {
                    out.push_back(h);
                } else {
                    index[h] = px;
                    if (px.a == prev.a) {
                        int8_t vr = static_cast<int8_t>(px.r - prev.r);
                        int8_t vg = static_cast<int8_t>(px.g - prev.g);
                        int8_t vb = static_cast<int8_t>(px.b - prev.b);
                        int8_t vgr = static_cast<int8_t>(vr - vg);
                        int8_t vgb = static_cast<int8_t>(vb - vg);
                        if (vr > -3 && vr < 2 && vg > -3 && vg < 2 && vb > -3 && vb < 2) {
                            out.push_back(static_cast<uint8_t>(0x40u | ((vr + 2) << 4) | ((vg + 2) << 2) | (vb + 2)));
                        } else if (vgr > -9 && vgr < 8 && vg > -33 && vg < 32 && vgb > -9 && vgb < 8) {
                            out.push_back(static_cast<uint8_t>(0x80u | (vg + 32)));
                            out.push_back(static_cast<uint8_t>(((vgr + 8) << 4) | (vgb + 8)));
                        } else {
                            out.push_back(0xFE);
                            out.push_back(px.r);
                            out.push_back(px.g);
                            out.push_back(px.b);
                        }
                    } else {
                        out.push_back(0xFF);
                        out.push_back(px.r);
                        out.push_back(px.g);
                        out.push_back(px.b);
                        out.push_back(px.a);
                    }
                }
            }
            prev = px;
        }
    }
    for (int i = 0; i < 7; ++i) out.push_back(0);
    out.push_back(1);
    return WriteAllBytes(path, out.data(), out.size(), outError);
}

// ============================================================================
// 2. TGA (Truevision Targa)
// ============================================================================

void DecodeTgaSample(const uint8_t* p, uint8_t bpp, bool isGray,
                     const std::vector<uint32_t>& palette, uint16_t cmapFirst,
                     uint8_t outBgra[4]) {
    if (!palette.empty()) {
        uint32_t idx = (bpp == 16) ? ReadLE16(p) : p[0];
        if (idx >= cmapFirst && (idx - cmapFirst) < palette.size()) {
            uint32_t c = palette[idx - cmapFirst];
            outBgra[0] = static_cast<uint8_t>(c & 0xFFu);
            outBgra[1] = static_cast<uint8_t>((c >> 8) & 0xFFu);
            outBgra[2] = static_cast<uint8_t>((c >> 16) & 0xFFu);
            outBgra[3] = static_cast<uint8_t>((c >> 24) & 0xFFu);
        } else {
            outBgra[0] = outBgra[1] = outBgra[2] = 0; outBgra[3] = 255;
        }
        return;
    }
    if (isGray) {
        uint8_t g = p[0];
        outBgra[0] = g; outBgra[1] = g; outBgra[2] = g;
        outBgra[3] = (bpp == 16) ? p[1] : 255u;
        return;
    }
    if (bpp == 15 || bpp == 16) {
        uint16_t v = ReadLE16(p);
        uint8_t b = static_cast<uint8_t>(((v & 0x1Fu) * 255u) / 31u);
        uint8_t g = static_cast<uint8_t>((((v >> 5) & 0x1Fu) * 255u) / 31u);
        uint8_t r = static_cast<uint8_t>((((v >> 10) & 0x1Fu) * 255u) / 31u);
        outBgra[0] = b; outBgra[1] = g; outBgra[2] = r; outBgra[3] = 255;
    } else if (bpp == 24) {
        outBgra[0] = p[0]; outBgra[1] = p[1]; outBgra[2] = p[2]; outBgra[3] = 255;
    } else {
        outBgra[0] = p[0]; outBgra[1] = p[1]; outBgra[2] = p[2]; outBgra[3] = p[3];
    }
}

bool DecodeTga(const std::vector<uint8_t>& data, uint64_t fileSize, AnimatedSequence& outSeq, std::wstring& outError) {
    if (data.size() < 18) {
        outError = L"Файл TGA слишком мал.";
        return false;
    }
    uint8_t idLen = data[0];
    uint8_t cmapType = data[1];
    uint8_t imgType = data[2];
    uint16_t cmapFirst = ReadLE16(data.data() + 3);
    uint16_t cmapLen = ReadLE16(data.data() + 5);
    uint8_t cmapBits = data[7];
    uint16_t w = ReadLE16(data.data() + 12);
    uint16_t h = ReadLE16(data.data() + 14);
    uint8_t bpp = data[16];
    uint8_t desc = data[17];

    bool rle = (imgType == 9 || imgType == 10 || imgType == 11);
    uint8_t baseType = rle ? static_cast<uint8_t>(imgType - 8) : imgType;
    if ((baseType != 1 && baseType != 2 && baseType != 3) || w == 0 || h == 0) {
        outError = L"Неподдерживаемый тип файла TGA.";
        return false;
    }
    uint8_t bytesPerPx = static_cast<uint8_t>((bpp + 7) / 8);
    if (bytesPerPx == 0 || bytesPerPx > 4) {
        outError = L"Неподдерживаемая глубина цвета TGA.";
        return false;
    }

    size_t pos = 18ULL + idLen;
    if (pos > data.size()) {
        outError = L"Повреждённый заголовок TGA.";
        return false;
    }

    std::vector<uint32_t> palette;
    if (cmapType == 1 && cmapLen > 0) {
        uint8_t cmBytes = static_cast<uint8_t>((cmapBits + 7) / 8);
        size_t cmSize = static_cast<size_t>(cmapLen) * cmBytes;
        if (pos + cmSize > data.size()) {
            outError = L"Повреждена палитра TGA.";
            return false;
        }
        palette.resize(cmapLen);
        for (uint16_t i = 0; i < cmapLen; ++i) {
            uint8_t c[4]{};
            DecodeTgaSample(data.data() + pos + static_cast<size_t>(i) * cmBytes, cmapBits, false, {}, 0, c);
            palette[i] = static_cast<uint32_t>(c[0]) | (static_cast<uint32_t>(c[1]) << 8) |
                         (static_cast<uint32_t>(c[2]) << 16) | (static_cast<uint32_t>(c[3]) << 24);
        }
        pos += cmSize;
    }

    bool topDown = (desc & 0x20u) != 0;
    bool rightToLeft = (desc & 0x10u) != 0;
    bool hasAlpha = (bpp == 32) || (baseType == 3 && bpp == 16) || ((desc & 0x0Fu) > 0 && bpp >= 16);

    ImageBuffer buf;
    if (!buf.Allocate(w, h, bpp, hasAlpha, L"TGA")) {
        outError = L"Недостаточно памяти для декодирования TGA.";
        return false;
    }

    const uint64_t totalPx = static_cast<uint64_t>(w) * h;
    uint64_t written = 0;
    bool anyNonZeroAlpha = false;
    auto writePx = [&](const uint8_t bgra[4]) {
        uint32_t sy = static_cast<uint32_t>(written / w);
        uint32_t sx = static_cast<uint32_t>(written % w);
        uint32_t dy = topDown ? sy : (h - 1u - sy);
        uint32_t dx = rightToLeft ? (w - 1u - sx) : sx;
        uint8_t* dp = buf.Row(dy) + static_cast<size_t>(dx) * 4;
        dp[0] = bgra[0]; dp[1] = bgra[1]; dp[2] = bgra[2]; dp[3] = bgra[3];
        if (bgra[3] != 0) anyNonZeroAlpha = true;
        ++written;
    };

    if (!rle) {
        for (uint64_t i = 0; i < totalPx && pos + bytesPerPx <= data.size(); ++i) {
            uint8_t bgra[4]{};
            DecodeTgaSample(data.data() + pos, bpp, baseType == 3, palette, cmapFirst, bgra);
            pos += bytesPerPx;
            writePx(bgra);
        }
    } else {
        while (written < totalPx && pos < data.size()) {
            uint8_t hdr = data[pos++];
            uint32_t count = static_cast<uint32_t>(hdr & 0x7Fu) + 1u;
            if (hdr & 0x80u) {
                if (pos + bytesPerPx > data.size()) break;
                uint8_t bgra[4]{};
                DecodeTgaSample(data.data() + pos, bpp, baseType == 3, palette, cmapFirst, bgra);
                pos += bytesPerPx;
                for (uint32_t k = 0; k < count && written < totalPx; ++k) writePx(bgra);
            } else {
                for (uint32_t k = 0; k < count && written < totalPx; ++k) {
                    if (pos + bytesPerPx > data.size()) break;
                    uint8_t bgra[4]{};
                    DecodeTgaSample(data.data() + pos, bpp, baseType == 3, palette, cmapFirst, bgra);
                    pos += bytesPerPx;
                    writePx(bgra);
                }
            }
        }
    }

    if (bpp == 32 && !anyNonZeroAlpha && (desc & 0x0Fu) == 0) {
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* r = buf.Row(y);
            for (uint32_t x = 0; x < w; ++x) r[x * 4 + 3] = 255;
        }
        buf.hasAlpha = false;
    }

    FillSeqSingle(outSeq, std::move(buf), fileSize, L"TGA");
    return true;
}

bool EncodeTga(const std::wstring& path, const ImageBuffer& img, std::wstring& outError) {
    if (img.width > 65535u || img.height > 65535u) {
        outError = L"Размер изображения превышает лимит формата TGA (65535x65535).";
        return false;
    }
    const bool alpha = img.hasAlpha;
    const uint8_t bpp = alpha ? 32u : 24u;
    const uint8_t bytesPerPx = alpha ? 4u : 3u;

    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(img.width) * img.height * bytesPerPx / 2 + 64);
    out.resize(18, 0);
    out[2] = 10; // RLE Truecolor
    out[12] = static_cast<uint8_t>(img.width & 0xFFu);
    out[13] = static_cast<uint8_t>((img.width >> 8) & 0xFFu);
    out[14] = static_cast<uint8_t>(img.height & 0xFFu);
    out[15] = static_cast<uint8_t>((img.height >> 8) & 0xFFu);
    out[16] = bpp;
    out[17] = static_cast<uint8_t>(0x20u | (alpha ? 8u : 0u)); // Top-down

    auto samePx = [alpha](const uint8_t* a, const uint8_t* b) -> bool {
        return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && (!alpha || a[3] == b[3]);
    };

    for (uint32_t y = 0; y < img.height; ++y) {
        const uint8_t* row = img.Row(y);
        uint32_t x = 0;
        while (x < img.width) {
            uint32_t run = 1;
            while (x + run < img.width && run < 128 && samePx(row + x * 4, row + (x + run) * 4)) {
                ++run;
            }
            if (run >= 2) {
                out.push_back(static_cast<uint8_t>(0x80u | (run - 1)));
                out.insert(out.end(), row + x * 4, row + x * 4 + bytesPerPx);
                x += run;
            } else {
                uint32_t raw = 1;
                while (x + raw < img.width && raw < 128) {
                    if (x + raw + 1 < img.width && samePx(row + (x + raw) * 4, row + (x + raw + 1) * 4)) break;
                    ++raw;
                }
                out.push_back(static_cast<uint8_t>(raw - 1));
                for (uint32_t k = 0; k < raw; ++k) {
                    const uint8_t* p = row + (x + k) * 4;
                    out.insert(out.end(), p, p + bytesPerPx);
                }
                x += raw;
            }
        }
    }

    // Standard TGA v2 footer
    static const uint8_t kFooter[26] = {
        0,0,0,0, 0,0,0,0,
        'T','R','U','E','V','I','S','I','O','N','-','X','F','I','L','E','.','\0'
    };
    out.insert(out.end(), kFooter, kFooter + sizeof(kFooter));
    return WriteAllBytes(path, out.data(), out.size(), outError);
}

// ============================================================================
// 3. PCX (Zsoft Paintbrush)
// ============================================================================

bool DecodePcx(const std::vector<uint8_t>& data, uint64_t fileSize, AnimatedSequence& outSeq, std::wstring& outError) {
    if (data.size() < 128 || data[0] != 0x0A) {
        outError = L"Повреждённый заголовок PCX.";
        return false;
    }
    uint8_t encoding = data[2];
    uint8_t bpp = data[3];
    uint16_t xmin = ReadLE16(data.data() + 4);
    uint16_t ymin = ReadLE16(data.data() + 6);
    uint16_t xmax = ReadLE16(data.data() + 8);
    uint16_t ymax = ReadLE16(data.data() + 10);
    uint8_t nplanes = data[65];
    uint16_t bpl = ReadLE16(data.data() + 66);

    if (xmax < xmin || ymax < ymin || bpl == 0 || nplanes == 0 || nplanes > 4) {
        outError = L"Недопустимые размеры или плоскости PCX.";
        return false;
    }
    uint32_t w = static_cast<uint32_t>(xmax - xmin) + 1u;
    uint32_t h = static_cast<uint32_t>(ymax - ymin) + 1u;
    if (w > kMaxImageDim || h > kMaxImageDim) {
        outError = L"Слишком большое изображение PCX.";
        return false;
    }

    // VGA 256-color palette at end of file (0x0C + 768 bytes)
    uint8_t pal256[768]{};
    bool hasPal256 = false;
    if (data.size() >= 128 + 769 && data[data.size() - 769] == 0x0C) {
        std::memcpy(pal256, data.data() + data.size() - 768, 768);
        hasPal256 = true;
    } else {
        for (int i = 0; i < 256; ++i) {
            pal256[i * 3 + 0] = pal256[i * 3 + 1] = pal256[i * 3 + 2] = static_cast<uint8_t>(i);
        }
    }

    const uint8_t* egaPal = data.data() + 16; // 16 * 3 bytes
    const size_t scanLen = static_cast<size_t>(bpl) * nplanes;
    std::vector<uint8_t> scan(scanLen, 0);

    bool hasAlpha = (bpp == 8 && nplanes == 4);
    ImageBuffer buf;
    if (!buf.Allocate(w, h, static_cast<uint16_t>(bpp * nplanes), hasAlpha, L"PCX")) {
        outError = L"Недостаточно памяти для декодирования PCX.";
        return false;
    }

    size_t pos = 128;
    const size_t endLimit = hasPal256 ? (data.size() - 769) : data.size();

    for (uint32_t y = 0; y < h; ++y) {
        std::fill(scan.begin(), scan.end(), 0);
        size_t s = 0;
        if (encoding == 1) {
            while (s < scanLen && pos < endLimit) {
                uint8_t b = data[pos++];
                if ((b & 0xC0u) == 0xC0u) {
                    uint8_t count = b & 0x3Fu;
                    if (pos >= endLimit) break;
                    uint8_t val = data[pos++];
                    for (uint8_t k = 0; k < count && s < scanLen; ++k) scan[s++] = val;
                } else {
                    scan[s++] = b;
                }
            }
        } else {
            size_t avail = std::min(scanLen, endLimit > pos ? endLimit - pos : 0);
            if (avail > 0) std::memcpy(scan.data(), data.data() + pos, avail);
            pos += avail;
        }

        uint8_t* dst = buf.Row(y);
        if (bpp == 8 && nplanes >= 3) {
            const uint8_t* pR = scan.data();
            const uint8_t* pG = scan.data() + bpl;
            const uint8_t* pB = scan.data() + static_cast<size_t>(bpl) * 2;
            const uint8_t* pA = (nplanes == 4) ? (scan.data() + static_cast<size_t>(bpl) * 3) : nullptr;
            for (uint32_t x = 0; x < w && x < bpl; ++x) {
                dst[x * 4 + 0] = pB[x];
                dst[x * 4 + 1] = pG[x];
                dst[x * 4 + 2] = pR[x];
                dst[x * 4 + 3] = pA ? pA[x] : 255u;
            }
        } else if (bpp == 8 && nplanes == 1) {
            for (uint32_t x = 0; x < w && x < bpl; ++x) {
                uint8_t idx = scan[x];
                dst[x * 4 + 0] = pal256[idx * 3 + 2];
                dst[x * 4 + 1] = pal256[idx * 3 + 1];
                dst[x * 4 + 2] = pal256[idx * 3 + 0];
                dst[x * 4 + 3] = 255;
            }
        } else if (bpp == 1 && nplanes == 1) {
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t byteIdx = x >> 3;
                uint8_t bit = (byteIdx < bpl) ? ((scan[byteIdx] >> (7 - (x & 7))) & 1u) : 0u;
                uint8_t v = bit ? 255u : 0u;
                dst[x * 4 + 0] = v; dst[x * 4 + 1] = v; dst[x * 4 + 2] = v; dst[x * 4 + 3] = 255;
            }
        } else if (bpp == 1 && nplanes == 4) {
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t byteIdx = x >> 3;
                uint8_t shift = static_cast<uint8_t>(7 - (x & 7));
                uint8_t idx = 0;
                if (byteIdx < bpl) {
                    for (uint8_t pl = 0; pl < 4; ++pl) {
                        uint8_t bit = (scan[static_cast<size_t>(pl) * bpl + byteIdx] >> shift) & 1u;
                        idx |= static_cast<uint8_t>(bit << pl);
                    }
                }
                dst[x * 4 + 0] = egaPal[idx * 3 + 2];
                dst[x * 4 + 1] = egaPal[idx * 3 + 1];
                dst[x * 4 + 2] = egaPal[idx * 3 + 0];
                dst[x * 4 + 3] = 255;
            }
        } else if (bpp == 4 && nplanes == 1) {
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t byteIdx = x >> 1;
                uint8_t idx = 0;
                if (byteIdx < bpl) {
                    idx = (x & 1) ? (scan[byteIdx] & 0x0Fu) : ((scan[byteIdx] >> 4) & 0x0Fu);
                }
                dst[x * 4 + 0] = egaPal[idx * 3 + 2];
                dst[x * 4 + 1] = egaPal[idx * 3 + 1];
                dst[x * 4 + 2] = egaPal[idx * 3 + 0];
                dst[x * 4 + 3] = 255;
            }
        } else {
            outError = L"Неподдерживаемый режим цветности PCX.";
            return false;
        }
    }

    FillSeqSingle(outSeq, std::move(buf), fileSize, L"PCX");
    return true;
}

bool EncodePcx(const std::wstring& path, const ImageBuffer& img, std::wstring& outError) {
    if (img.width > 65535u || img.height > 65535u) {
        outError = L"Размер изображения превышает лимит формата PCX (65535x65535).";
        return false;
    }
    uint16_t bpl = static_cast<uint16_t>((img.width + 1u) & ~1u);
    std::vector<uint8_t> out(128, 0);
    out[0] = 0x0A; // ZSoft
    out[1] = 5;    // Version 5 (24-bit RGB)
    out[2] = 1;    // RLE
    out[3] = 8;    // 8 bits per plane
    uint16_t xmax = static_cast<uint16_t>(img.width - 1u);
    uint16_t ymax = static_cast<uint16_t>(img.height - 1u);
    out[8]  = static_cast<uint8_t>(xmax & 0xFFu);
    out[9]  = static_cast<uint8_t>((xmax >> 8) & 0xFFu);
    out[10] = static_cast<uint8_t>(ymax & 0xFFu);
    out[11] = static_cast<uint8_t>((ymax >> 8) & 0xFFu);
    out[12] = 96; out[14] = 96; // DPI
    out[65] = 3;                // RGB planes
    out[66] = static_cast<uint8_t>(bpl & 0xFFu);
    out[67] = static_cast<uint8_t>((bpl >> 8) & 0xFFu);
    out[68] = 1;                // Color/BW palette info

    std::vector<uint8_t> plane(bpl, 0);
    auto writeRlePlane = [&](const uint8_t* p, size_t len) {
        size_t i = 0;
        while (i < len) {
            uint8_t v = p[i];
            size_t run = 1;
            while (i + run < len && run < 63 && p[i + run] == v) ++run;
            if (run > 1 || (v & 0xC0u) == 0xC0u) {
                out.push_back(static_cast<uint8_t>(0xC0u | run));
                out.push_back(v);
            } else {
                out.push_back(v);
            }
            i += run;
        }
    };

    for (uint32_t y = 0; y < img.height; ++y) {
        const uint8_t* row = img.Row(y);
        // Plane 0: R, Plane 1: G, Plane 2: B
        for (int ch = 2; ch >= 0; --ch) {
            for (uint32_t x = 0; x < img.width; ++x) plane[x] = row[x * 4 + ch];
            if (bpl > img.width) plane[img.width] = 0;
            writeRlePlane(plane.data(), bpl);
        }
    }
    return WriteAllBytes(path, out.data(), out.size(), outError);
}

// ============================================================================
// 4. Netpbm: PBM (P1/P4), PGM (P2/P5), PPM (P3/P6)
// ============================================================================

bool ReadPnmToken(const std::vector<uint8_t>& data, size_t& pos, std::string& tok) {
    tok.clear();
    const size_t n = data.size();
    while (pos < n) {
        uint8_t c = data[pos];
        if (c == '#') {
            while (pos < n && data[pos] != '\n') ++pos;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++pos;
        } else {
            break;
        }
    }
    if (pos >= n) return false;
    while (pos < n) {
        uint8_t c = data[pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '#') break;
        tok.push_back(static_cast<char>(c));
        ++pos;
    }
    return !tok.empty();
}

bool DecodePnm(const std::vector<uint8_t>& data, uint64_t fileSize, AnimatedSequence& outSeq, std::wstring& outError) {
    size_t pos = 0;
    std::string magic, sw, sh, smax;
    if (!ReadPnmToken(data, pos, magic) || magic.size() != 2 || magic[0] != 'P' ||
        magic[1] < '1' || magic[1] > '6') {
        outError = L"Повреждённый заголовок PBM/PGM/PPM.";
        return false;
    }
    char kind = magic[1];
    if (!ReadPnmToken(data, pos, sw) || !ReadPnmToken(data, pos, sh)) {
        outError = L"Отсутствуют размеры PBM/PGM/PPM.";
        return false;
    }
    uint32_t w = static_cast<uint32_t>(std::strtoul(sw.c_str(), nullptr, 10));
    uint32_t h = static_cast<uint32_t>(std::strtoul(sh.c_str(), nullptr, 10));
    if (w == 0 || h == 0 || w > kMaxImageDim || h > kMaxImageDim) {
        outError = L"Недопустимые размеры PBM/PGM/PPM.";
        return false;
    }

    uint32_t maxVal = 1;
    if (kind != '1' && kind != '4') {
        if (!ReadPnmToken(data, pos, smax)) {
            outError = L"Отсутствует maxval в PGM/PPM.";
            return false;
        }
        maxVal = static_cast<uint32_t>(std::strtoul(smax.c_str(), nullptr, 10));
        if (maxVal == 0 || maxVal > 65535u) {
            outError = L"Недопустимый maxval в PGM/PPM.";
            return false;
        }
    }
    // For binary P4/P5/P6, skip exactly ONE whitespace byte after header token
    if (kind == '4' || kind == '5' || kind == '6') {
        if (pos < data.size() && (data[pos] == ' ' || data[pos] == '\t' || data[pos] == '\r' || data[pos] == '\n')) {
            if (data[pos] == '\r' && pos + 1 < data.size() && data[pos + 1] == '\n') pos += 2;
            else ++pos;
        }
    }

    const wchar_t* fmtName = (kind == '1' || kind == '4') ? L"PBM"
                           : (kind == '2' || kind == '5') ? L"PGM" : L"PPM";
    uint16_t bpp = (kind == '1' || kind == '4') ? 1 : ((kind == '2' || kind == '5') ? 8 : 24);
    ImageBuffer buf;
    if (!buf.Allocate(w, h, bpp, false, fmtName)) {
        outError = L"Недостаточно памяти для декодирования PBM/PGM/PPM.";
        return false;
    }

    auto scaleTo8 = [maxVal](uint32_t v) -> uint8_t {
        if (maxVal == 255u) return static_cast<uint8_t>(std::min<uint32_t>(255u, v));
        return static_cast<uint8_t>(std::min<uint32_t>(255u, (v * 255u + maxVal / 2u) / maxVal));
    };

    if (kind == '1') {
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = buf.Row(y);
            for (uint32_t x = 0; x < w; ++x) {
                while (pos < data.size() && data[pos] != '0' && data[pos] != '1') {
                    if (data[pos] == '#') { while (pos < data.size() && data[pos] != '\n') ++pos; }
                    else ++pos;
                }
                uint8_t bit = (pos < data.size() && data[pos++] == '1') ? 1u : 0u;
                uint8_t v = bit ? 0u : 255u; // PBM: 1 = black, 0 = white
                dst[x * 4 + 0] = v; dst[x * 4 + 1] = v; dst[x * 4 + 2] = v; dst[x * 4 + 3] = 255;
            }
        }
    } else if (kind == '4') {
        uint32_t rowBytes = (w + 7u) / 8u;
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = buf.Row(y);
            for (uint32_t x = 0; x < w; ++x) {
                size_t bi = pos + static_cast<size_t>(y) * rowBytes + (x >> 3);
                uint8_t bit = (bi < data.size()) ? ((data[bi] >> (7 - (x & 7))) & 1u) : 0u;
                uint8_t v = bit ? 0u : 255u;
                dst[x * 4 + 0] = v; dst[x * 4 + 1] = v; dst[x * 4 + 2] = v; dst[x * 4 + 3] = 255;
            }
        }
    } else if (kind == '2') {
        std::string t;
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = buf.Row(y);
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t v = ReadPnmToken(data, pos, t) ? scaleTo8(std::strtoul(t.c_str(), nullptr, 10)) : 0u;
                dst[x * 4 + 0] = v; dst[x * 4 + 1] = v; dst[x * 4 + 2] = v; dst[x * 4 + 3] = 255;
            }
        }
    } else if (kind == '3') {
        std::string tr, tg, tb;
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = buf.Row(y);
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t r = ReadPnmToken(data, pos, tr) ? scaleTo8(std::strtoul(tr.c_str(), nullptr, 10)) : 0u;
                uint8_t g = ReadPnmToken(data, pos, tg) ? scaleTo8(std::strtoul(tg.c_str(), nullptr, 10)) : 0u;
                uint8_t b = ReadPnmToken(data, pos, tb) ? scaleTo8(std::strtoul(tb.c_str(), nullptr, 10)) : 0u;
                dst[x * 4 + 0] = b; dst[x * 4 + 1] = g; dst[x * 4 + 2] = r; dst[x * 4 + 3] = 255;
            }
        }
    } else if (kind == '5') {
        bool twoByte = (maxVal > 255u);
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = buf.Row(y);
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t raw = 0;
                if (twoByte) {
                    if (pos + 2 <= data.size()) { raw = (static_cast<uint32_t>(data[pos]) << 8) | data[pos + 1]; pos += 2; }
                } else {
                    if (pos < data.size()) raw = data[pos++];
                }
                uint8_t v = scaleTo8(raw);
                dst[x * 4 + 0] = v; dst[x * 4 + 1] = v; dst[x * 4 + 2] = v; dst[x * 4 + 3] = 255;
            }
        }
    } else if (kind == '6') {
        bool twoByte = (maxVal > 255u);
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = buf.Row(y);
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t r = 0, g = 0, b = 0;
                if (twoByte) {
                    if (pos + 6 <= data.size()) {
                        r = (static_cast<uint32_t>(data[pos + 0]) << 8) | data[pos + 1];
                        g = (static_cast<uint32_t>(data[pos + 2]) << 8) | data[pos + 3];
                        b = (static_cast<uint32_t>(data[pos + 4]) << 8) | data[pos + 5];
                        pos += 6;
                    }
                } else {
                    if (pos + 3 <= data.size()) {
                        r = data[pos++]; g = data[pos++]; b = data[pos++];
                    }
                }
                dst[x * 4 + 0] = scaleTo8(b);
                dst[x * 4 + 1] = scaleTo8(g);
                dst[x * 4 + 2] = scaleTo8(r);
                dst[x * 4 + 3] = 255;
            }
        }
    }

    FillSeqSingle(outSeq, std::move(buf), fileSize, fmtName);
    return true;
}

bool EncodePnm(const std::wstring& path, ImageFormat fmt, const ImageBuffer& img, std::wstring& outError) {
    std::string hdr;
    if (fmt == ImageFormat::Pbm) {
        hdr = "P4\n" + std::to_string(img.width) + " " + std::to_string(img.height) + "\n";
    } else if (fmt == ImageFormat::Pgm) {
        hdr = "P5\n" + std::to_string(img.width) + " " + std::to_string(img.height) + "\n255\n";
    } else {
        hdr = "P6\n" + std::to_string(img.width) + " " + std::to_string(img.height) + "\n255\n";
    }

    std::vector<uint8_t> out(hdr.begin(), hdr.end());
    if (fmt == ImageFormat::Pbm) {
        uint32_t rowBytes = (img.width + 7u) / 8u;
        size_t base = out.size();
        out.resize(base + static_cast<size_t>(rowBytes) * img.height, 0);
        for (uint32_t y = 0; y < img.height; ++y) {
            const uint8_t* src = img.Row(y);
            uint8_t* dst = out.data() + base + static_cast<size_t>(y) * rowBytes;
            for (uint32_t x = 0; x < img.width; ++x) {
                uint32_t lum = (src[x * 4 + 2] * 77u + src[x * 4 + 1] * 150u + src[x * 4 + 0] * 29u) >> 8;
                if (lum < 128u) {
                    dst[x >> 3] |= static_cast<uint8_t>(1u << (7 - (x & 7)));
                }
            }
        }
    } else if (fmt == ImageFormat::Pgm) {
        size_t base = out.size();
        out.resize(base + static_cast<size_t>(img.width) * img.height);
        uint8_t* dst = out.data() + base;
        for (uint32_t y = 0; y < img.height; ++y) {
            const uint8_t* src = img.Row(y);
            for (uint32_t x = 0; x < img.width; ++x) {
                *dst++ = static_cast<uint8_t>((src[x * 4 + 2] * 77u + src[x * 4 + 1] * 150u + src[x * 4 + 0] * 29u) >> 8);
            }
        }
    } else {
        size_t base = out.size();
        out.resize(base + static_cast<size_t>(img.width) * img.height * 3);
        uint8_t* dst = out.data() + base;
        for (uint32_t y = 0; y < img.height; ++y) {
            const uint8_t* src = img.Row(y);
            for (uint32_t x = 0; x < img.width; ++x) {
                *dst++ = src[x * 4 + 2];
                *dst++ = src[x * 4 + 1];
                *dst++ = src[x * 4 + 0];
            }
        }
    }
    return WriteAllBytes(path, out.data(), out.size(), outError);
}

// ============================================================================
// 5. EMF (Enhanced Windows Metafile — pure GDI32)
// ============================================================================

bool DecodeEmf(const std::wstring& path, AnimatedSequence& outSeq, std::wstring& outError) {
    HENHMETAFILE hemf = GetEnhMetaFileW(path.c_str());
    if (!hemf) {
        outError = L"Не удалось открыть метафайл EMF.";
        return false;
    }

    ENHMETAHEADER hdr{};
    if (GetEnhMetaFileHeader(hemf, sizeof(hdr), &hdr) == 0) {
        DeleteEnhMetaFile(hemf);
        outError = L"Не удалось прочитать заголовок EMF.";
        return false;
    }

    double fw = static_cast<double>(hdr.rclFrame.right - hdr.rclFrame.left) * 96.0 / 2540.0;
    double fh = static_cast<double>(hdr.rclFrame.bottom - hdr.rclFrame.top) * 96.0 / 2540.0;
    if (fw < 1.0 || fh < 1.0) {
        fw = static_cast<double>(hdr.rclBounds.right - hdr.rclBounds.left);
        fh = static_cast<double>(hdr.rclBounds.bottom - hdr.rclBounds.top);
    }
    if (fw < 1.0 || fh < 1.0) { fw = 512.0; fh = 512.0; }

    constexpr double kMaxEmfDim = 8192.0;
    if (fw > kMaxEmfDim || fh > kMaxEmfDim) {
        double s = std::min(kMaxEmfDim / fw, kMaxEmfDim / fh);
        fw *= s;
        fh *= s;
    }
    uint32_t w = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(fw)));
    uint32_t h = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(fh)));

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(w);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(h); // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC memDC = CreateCompatibleDC(nullptr);
    HBITMAP hbm = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!memDC || !hbm || !bits) {
        if (hbm) DeleteObject(hbm);
        if (memDC) DeleteDC(memDC);
        DeleteEnhMetaFile(hemf);
        outError = L"Не удалось создать буфер рендеринга EMF.";
        return false;
    }

    HGDIOBJ oldObj = SelectObject(memDC, hbm);
    std::memset(bits, 0xFF, static_cast<size_t>(w) * h * 4);
    RECT rc{ 0, 0, static_cast<LONG>(w), static_cast<LONG>(h) };
    PlayEnhMetaFile(memDC, hemf, &rc);
    GdiFlush();

    ImageBuffer buf;
    bool ok = buf.Allocate(w, h, 32, false, L"EMF");
    if (ok) {
        const uint8_t* src = static_cast<const uint8_t*>(bits);
        uint8_t* dst = buf.Pixels();
        const size_t n = static_cast<size_t>(w) * h;
        for (size_t i = 0; i < n; ++i) {
            dst[i * 4 + 0] = src[i * 4 + 0];
            dst[i * 4 + 1] = src[i * 4 + 1];
            dst[i * 4 + 2] = src[i * 4 + 2];
            dst[i * 4 + 3] = 255;
        }
    }

    SelectObject(memDC, oldObj);
    DeleteObject(hbm);
    DeleteDC(memDC);
    DeleteEnhMetaFile(hemf);

    if (!ok) {
        outError = L"Недостаточно памяти для EMF.";
        return false;
    }

    uint64_t fsz = 0;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        fsz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    }
    FillSeqSingle(outSeq, std::move(buf), fsz, L"EMF");
    return true;
}

bool EncodeEmf(const std::wstring& path, const ImageBuffer& img, std::wstring& outError) {
    EnsureDirectoryExists(GetDirectoryName(path));
    HDC refDC = GetDC(nullptr);
    int logX = refDC ? GetDeviceCaps(refDC, LOGPIXELSX) : 96;
    int logY = refDC ? GetDeviceCaps(refDC, LOGPIXELSY) : 96;
    if (logX <= 0) logX = 96;
    if (logY <= 0) logY = 96;

    RECT rcFrame{
        0, 0,
        static_cast<LONG>(std::lround(static_cast<double>(img.width) * 2540.0 / 96.0)),
        static_cast<LONG>(std::lround(static_cast<double>(img.height) * 2540.0 / 96.0))
    };

    HDC emfDC = CreateEnhMetaFileW(refDC, path.c_str(), &rcFrame, L"PixPeek\0EMF Image\0");
    if (refDC) ReleaseDC(nullptr, refDC);
    if (!emfDC) {
        outError = L"Не удалось создать файл EMF.";
        return false;
    }

    // Flatten onto white background into top-down 32bpp DIB for StretchDIBits
    std::vector<uint8_t> flat(static_cast<size_t>(img.width) * img.height * 4);
    for (uint32_t y = 0; y < img.height; ++y) {
        const uint8_t* src = img.Row(y);
        uint8_t* dst = flat.data() + static_cast<size_t>(y) * img.width * 4;
        for (uint32_t x = 0; x < img.width; ++x) {
            uint8_t a = img.hasAlpha ? src[x * 4 + 3] : 255u;
            uint8_t inv = static_cast<uint8_t>(255u - a);
            dst[x * 4 + 0] = static_cast<uint8_t>((src[x * 4 + 0] * a + 255u * inv) / 255u);
            dst[x * 4 + 1] = static_cast<uint8_t>((src[x * 4 + 1] * a + 255u * inv) / 255u);
            dst[x * 4 + 2] = static_cast<uint8_t>((src[x * 4 + 2] * a + 255u * inv) / 255u);
            dst[x * 4 + 3] = 255;
        }
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(img.width);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(img.height);
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    int dstW = MulDiv(static_cast<int>(img.width), logX, 96);
    int dstH = MulDiv(static_cast<int>(img.height), logY, 96);
    SetStretchBltMode(emfDC, HALFTONE);
    StretchDIBits(emfDC, 0, 0, std::max(1, dstW), std::max(1, dstH),
                  0, 0, static_cast<int>(img.width), static_cast<int>(img.height),
                  flat.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);

    HENHMETAFILE hemf = CloseEnhMetaFile(emfDC);
    if (!hemf) {
        outError = L"Ошибка финализации файла EMF.";
        return false;
    }
    DeleteEnhMetaFile(hemf);
    return true;
}

// ============================================================================
// 6. ICO Encode (PNG-in-ICO, auto-fit <= 256x256 with full 32-bit alpha)
// ============================================================================

ImageBuffer ScaleForIco(const ImageBuffer& src) {
    if (src.width <= 256u && src.height <= 256u) return src.Clone();
    double s = std::min(256.0 / src.width, 256.0 / src.height);
    uint32_t nw = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(src.width * s)));
    uint32_t nh = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(src.height * s)));
    ImageBuffer dst;
    if (!dst.Allocate(nw, nh, 32, src.hasAlpha, L"ICO")) return {};
    for (uint32_t y = 0; y < nh; ++y) {
        double sy = (y + 0.5) * src.height / nh - 0.5;
        int y0 = std::clamp<int>(static_cast<int>(std::floor(sy)), 0, static_cast<int>(src.height) - 1);
        int y1 = std::min<int>(y0 + 1, static_cast<int>(src.height) - 1);
        double fy = std::clamp(sy - y0, 0.0, 1.0);
        uint8_t* outRow = dst.Row(y);
        for (uint32_t x = 0; x < nw; ++x) {
            double sx = (x + 0.5) * src.width / nw - 0.5;
            int x0 = std::clamp<int>(static_cast<int>(std::floor(sx)), 0, static_cast<int>(src.width) - 1);
            int x1 = std::min<int>(x0 + 1, static_cast<int>(src.width) - 1);
            double fx = std::clamp(sx - x0, 0.0, 1.0);
            const uint8_t* p00 = src.Row(y0) + x0 * 4;
            const uint8_t* p10 = src.Row(y0) + x1 * 4;
            const uint8_t* p01 = src.Row(y1) + x0 * 4;
            const uint8_t* p11 = src.Row(y1) + x1 * 4;
            for (int c = 0; c < 4; ++c) {
                double top = p00[c] * (1.0 - fx) + p10[c] * fx;
                double bot = p01[c] * (1.0 - fx) + p11[c] * fx;
                outRow[x * 4 + c] = static_cast<uint8_t>(std::clamp(std::lround(top * (1.0 - fy) + bot * fy), 0L, 255L));
            }
        }
    }
    return dst;
}

bool EncodePngToMemory(const ImageBuffer& img, std::vector<uint8_t>& outPng) {
    outPng.clear();
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) || !factory) {
        return false;
    }
    IStream* memStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream)) || !memStream) {
        factory->Release();
        return false;
    }
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = false;
    if (SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && enc &&
        SUCCEEDED(enc->Initialize(memStream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && frame &&
        SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(img.width, img.height))) {
        WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
        frame->SetPixelFormat(&pf);
        if (SUCCEEDED(frame->WritePixels(img.height, img.strideBytes,
                                         static_cast<UINT>(img.buffer.Size()),
                                         const_cast<BYTE*>(img.Pixels()))) &&
            SUCCEEDED(frame->Commit()) &&
            SUCCEEDED(enc->Commit())) {
            HGLOBAL hg = nullptr;
            if (SUCCEEDED(GetHGlobalFromStream(memStream, &hg)) && hg) {
                SIZE_T sz = GlobalSize(hg);
                void* p = GlobalLock(hg);
                if (p && sz > 0) {
                    outPng.resize(sz);
                    std::memcpy(outPng.data(), p, sz);
                    ok = true;
                }
                if (p) GlobalUnlock(hg);
            }
        }
    }
    if (frame) frame->Release();
    if (enc) enc->Release();
    memStream->Release();
    factory->Release();
    return ok;
}

bool EncodeIco(const std::wstring& path, const ImageBuffer& img, std::wstring& outError) {
    ImageBuffer scaled = ScaleForIco(img);
    if (!scaled.IsValid()) {
        outError = L"Не удалось масштабировать изображение для ICO.";
        return false;
    }
    std::vector<uint8_t> png;
    if (!EncodePngToMemory(scaled, png) || png.empty()) {
        outError = L"Не удалось закодировать PNG-поток для ICO.";
        return false;
    }
    std::vector<uint8_t> out;
    out.reserve(22 + png.size());
    // ICONDIR (6 bytes)
    WriteLE16(out, 0); // reserved
    WriteLE16(out, 1); // type 1 = ICO
    WriteLE16(out, 1); // count = 1
    // ICONDIRENTRY (16 bytes)
    out.push_back(scaled.width >= 256u ? 0u : static_cast<uint8_t>(scaled.width));
    out.push_back(scaled.height >= 256u ? 0u : static_cast<uint8_t>(scaled.height));
    out.push_back(0); // color count
    out.push_back(0); // reserved
    WriteLE16(out, 1);  // planes
    WriteLE16(out, 32); // bpp
    WriteLE32(out, static_cast<uint32_t>(png.size()));
    WriteLE32(out, 22u); // offset
    out.insert(out.end(), png.begin(), png.end());
    return WriteAllBytes(path, out.data(), out.size(), outError);
}

// ============================================================================
// 7. PDF Encode (PDF 1.4 with FlateDecode RGB + optional SMask alpha via zlib)
// ============================================================================

bool ZlibCompress(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out) {
    uLongf dstLen = compressBound(static_cast<uLong>(srcLen));
    out.resize(dstLen);
    if (compress2(out.data(), &dstLen, src, static_cast<uLong>(srcLen), Z_DEFAULT_COMPRESSION) != Z_OK) {
        out.clear();
        return false;
    }
    out.resize(dstLen);
    return true;
}

bool EncodePdf(const std::wstring& path, const ImageBuffer& img, std::wstring& outError) {
    const size_t pxCount = static_cast<size_t>(img.width) * img.height;
    std::vector<uint8_t> rgb(pxCount * 3);
    std::vector<uint8_t> alpha;
    bool hasRealAlpha = false;
    if (img.hasAlpha) {
        alpha.resize(pxCount);
    }

    size_t idx = 0;
    for (uint32_t y = 0; y < img.height; ++y) {
        const uint8_t* row = img.Row(y);
        for (uint32_t x = 0; x < img.width; ++x, ++idx) {
            rgb[idx * 3 + 0] = row[x * 4 + 2];
            rgb[idx * 3 + 1] = row[x * 4 + 1];
            rgb[idx * 3 + 2] = row[x * 4 + 0];
            if (img.hasAlpha) {
                uint8_t a = row[x * 4 + 3];
                alpha[idx] = a;
                if (a != 255) hasRealAlpha = true;
            }
        }
    }

    std::vector<uint8_t> zRgb, zAlpha;
    if (!ZlibCompress(rgb.data(), rgb.size(), zRgb)) {
        outError = L"Ошибка сжатия RGB-потока PDF.";
        return false;
    }
    if (hasRealAlpha && !ZlibCompress(alpha.data(), alpha.size(), zAlpha)) {
        outError = L"Ошибка сжатия альфа-канала PDF.";
        return false;
    }

    // 96 DPI -> 72 pt/in => 0.75 pt per pixel (renders back at exact W x H at 96 DPI)
    char wStr[32], hStr[32];
    std::snprintf(wStr, sizeof(wStr), "%.2f", img.width * 0.75);
    std::snprintf(hStr, sizeof(hStr), "%.2f", img.height * 0.75);

    std::vector<uint8_t> pdf;
    pdf.reserve(zRgb.size() + zAlpha.size() + 2048);
    auto appendStr = [&](const std::string& s) {
        pdf.insert(pdf.end(), s.begin(), s.end());
    };

    appendStr("%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
    std::vector<size_t> offsets;
    offsets.push_back(0); // obj 0

    // Obj 1: Catalog
    offsets.push_back(pdf.size());
    appendStr("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

    // Obj 2: Pages
    offsets.push_back(pdf.size());
    appendStr("2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n");

    // Obj 3: Page
    offsets.push_back(pdf.size());
    appendStr(std::string("3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ") +
              wStr + " " + hStr +
              "] /Resources << /XObject << /Im0 4 0 R >> >> /Contents 5 0 R >>\nendobj\n");

    // Obj 4: Image XObject
    offsets.push_back(pdf.size());
    std::string imDict = "4 0 obj\n<< /Type /XObject /Subtype /Image /Width " +
        std::to_string(img.width) + " /Height " + std::to_string(img.height) +
        " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /Length " +
        std::to_string(zRgb.size());
    if (hasRealAlpha) imDict += " /SMask 6 0 R";
    imDict += " >>\nstream\n";
    appendStr(imDict);
    pdf.insert(pdf.end(), zRgb.begin(), zRgb.end());
    appendStr("\nendstream\nendobj\n");

    // Obj 5: Content stream
    std::string content = std::string("q ") + wStr + " 0 0 " + hStr + " 0 0 cm /Im0 Do Q\n";
    offsets.push_back(pdf.size());
    appendStr("5 0 obj\n<< /Length " + std::to_string(content.size()) + " >>\nstream\n" +
              content + "endstream\nendobj\n");

    // Obj 6: Optional SMask
    if (hasRealAlpha) {
        offsets.push_back(pdf.size());
        appendStr("6 0 obj\n<< /Type /XObject /Subtype /Image /Width " +
                  std::to_string(img.width) + " /Height " + std::to_string(img.height) +
                  " /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /FlateDecode /Length " +
                  std::to_string(zAlpha.size()) + " >>\nstream\n");
        pdf.insert(pdf.end(), zAlpha.begin(), zAlpha.end());
        appendStr("\nendstream\nendobj\n");
    }

    size_t xrefPos = pdf.size();
    appendStr("xref\n0 " + std::to_string(offsets.size()) + "\n");
    appendStr("0000000000 65535 f \n");
    for (size_t i = 1; i < offsets.size(); ++i) {
        char line[32];
        std::snprintf(line, sizeof(line), "%010zu 00000 n \n", offsets[i]);
        appendStr(line);
    }
    appendStr("trailer\n<< /Size " + std::to_string(offsets.size()) + " /Root 1 0 R >>\nstartxref\n" +
              std::to_string(xrefPos) + "\n%%EOF\n");

    return WriteAllBytes(path, pdf.data(), pdf.size(), outError);
}

// ============================================================================
// 8. RAW (uncompressed interleaved RGB24 dump encode + fallback decode)
// ============================================================================

bool EncodeRawRgb24(const std::wstring& path, const ImageBuffer& img, std::wstring& outError) {
    std::vector<uint8_t> out(static_cast<size_t>(img.width) * img.height * 3);
    uint8_t* dst = out.data();
    for (uint32_t y = 0; y < img.height; ++y) {
        const uint8_t* src = img.Row(y);
        for (uint32_t x = 0; x < img.width; ++x) {
            *dst++ = src[x * 4 + 2];
            *dst++ = src[x * 4 + 1];
            *dst++ = src[x * 4 + 0];
        }
    }
    return WriteAllBytes(path, out.data(), out.size(), outError);
}

} // namespace

bool ExtraCodecs::Decode(const std::wstring& path,
                         ImageFormat fmt,
                         AnimatedSequence& outSeq,
                         std::wstring& outError) {
    if (fmt == ImageFormat::Emf) {
        return DecodeEmf(path, outSeq, outError);
    }
    std::vector<uint8_t> data;
    uint64_t fsz = 0;
    if (!ReadAllBytes(path, data, fsz)) {
        outError = L"Не удалось прочитать файл изображения.";
        return false;
    }
    switch (fmt) {
    case ImageFormat::Qoi: return DecodeQoi(data, fsz, outSeq, outError);
    case ImageFormat::Tga: return DecodeTga(data, fsz, outSeq, outError);
    case ImageFormat::Pcx: return DecodePcx(data, fsz, outSeq, outError);
    case ImageFormat::Pbm:
    case ImageFormat::Pgm:
    case ImageFormat::Ppm: return DecodePnm(data, fsz, outSeq, outError);
    default:
        outError = L"Формат не поддерживается встроенным декодером.";
        return false;
    }
}

bool ExtraCodecs::Encode(const std::wstring& path,
                         ImageFormat fmt,
                         const ImageBuffer& img,
                         const EncodeOptions& /*opts*/,
                         std::wstring& outError) {
    if (!img.IsValid()) {
        outError = L"Некорректный буфер изображения.";
        return false;
    }
    switch (fmt) {
    case ImageFormat::Qoi: return EncodeQoi(path, img, outError);
    case ImageFormat::Tga: return EncodeTga(path, img, outError);
    case ImageFormat::Pcx: return EncodePcx(path, img, outError);
    case ImageFormat::Pbm:
    case ImageFormat::Pgm:
    case ImageFormat::Ppm: return EncodePnm(path, fmt, img, outError);
    case ImageFormat::Emf: return EncodeEmf(path, img, outError);
    case ImageFormat::Ico: return EncodeIco(path, img, outError);
    case ImageFormat::Pdf: return EncodePdf(path, img, outError);
    case ImageFormat::Raw: return EncodeRawRgb24(path, img, outError);
    default:
        outError = L"Формат не поддерживается встроенным кодировщиком.";
        return false;
    }
}

bool ExtraCodecs::DecodeRawFallback(const std::wstring& path,
                                    AnimatedSequence& outSeq,
                                    std::wstring& outError) {
    std::vector<uint8_t> data;
    uint64_t fsz = 0;
    if (!ReadAllBytes(path, data, fsz) || data.size() < 3) {
        outError = L"Не удалось прочитать файл RAW.";
        return false;
    }

    uint32_t channels = 3;
    if (data.size() % 3 != 0) {
        if (data.size() % 4 == 0) channels = 4;
        else {
            outError = L"Неподдерживаемый или нераспознанный формат RAW.";
            return false;
        }
    }

    uint64_t totalPx = data.size() / channels;
    uint32_t w = 0, h = 0;

    // Try exact square, then common aspect ratios (4:3, 3:2, 16:9, 3:4, 2:3, 9:16), then closest divisor
    uint64_t sq = static_cast<uint64_t>(std::llround(std::sqrt(static_cast<double>(totalPx))));
    if (sq > 0 && sq * sq == totalPx) {
        w = static_cast<uint32_t>(sq);
        h = static_cast<uint32_t>(sq);
    } else {
        static const std::pair<uint32_t, uint32_t> kAspects[] = {
            {4, 3}, {3, 2}, {16, 9}, {16, 10}, {3, 4}, {2, 3}, {9, 16}, {2, 1}, {1, 2}
        };
        for (const auto& ar : kAspects) {
            uint64_t unit = static_cast<uint64_t>(ar.first) * ar.second;
            if (totalPx % unit == 0) {
                uint64_t k2 = totalPx / unit;
                uint64_t k = static_cast<uint64_t>(std::llround(std::sqrt(static_cast<double>(k2))));
                if (k > 0 && k * k == k2) {
                    w = static_cast<uint32_t>(k * ar.first);
                    h = static_cast<uint32_t>(k * ar.second);
                    break;
                }
            }
        }
        if (w == 0) {
            for (uint64_t d = std::max<uint64_t>(1, sq); d >= 1; --d) {
                if (totalPx % d == 0) {
                    w = static_cast<uint32_t>(totalPx / d);
                    h = static_cast<uint32_t>(d);
                    break;
                }
            }
        }
    }

    if (w == 0 || h == 0 || w > kMaxImageDim || h > kMaxImageDim) {
        outError = L"Не удалось определить размеры RAW-данных.";
        return false;
    }

    ImageBuffer buf;
    if (!buf.Allocate(w, h, static_cast<uint16_t>(channels * 8), channels == 4, L"RAW (RGB)")) {
        outError = L"Недостаточно памяти для RAW.";
        return false;
    }
    const uint8_t* src = data.data();
    for (uint32_t y = 0; y < h; ++y) {
        uint8_t* dst = buf.Row(y);
        for (uint32_t x = 0; x < w; ++x) {
            dst[x * 4 + 2] = src[0];
            dst[x * 4 + 1] = src[1];
            dst[x * 4 + 0] = src[2];
            dst[x * 4 + 3] = (channels == 4) ? src[3] : 255u;
            src += channels;
        }
    }
    FillSeqSingle(outSeq, std::move(buf), fsz, L"RAW (RGB)");
    return true;
}

} // namespace pixpeek
