#include "ApngDecoder.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <zlib.h>

namespace pixpeek {

namespace {

uint32_t BE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

uint16_t BE16(const uint8_t* p) {
    return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

struct FrameCtrl {
    uint32_t seqNum = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t xOffset = 0;
    uint32_t yOffset = 0;
    uint16_t delayNum = 0;
    uint16_t delayDen = 100;
    uint8_t disposeOp = 0;
    uint8_t blendOp = 0;
    std::vector<uint8_t> compressed;
};

int Paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a);
    int pb = std::abs(p - b);
    int pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

bool ZlibInflate(const uint8_t* src, size_t srcLen, size_t expectedSize, std::vector<uint8_t>& out) {
    out.clear();
    if (srcLen == 0) return false;
    z_stream zs{};
    if (inflateInit(&zs) != Z_OK) return false;
    zs.next_in = const_cast<Bytef*>(src);
    zs.avail_in = static_cast<uInt>(srcLen);

    out.resize(expectedSize > 0 ? expectedSize : 65536);
    size_t totalOut = 0;
    int ret = Z_OK;
    do {
        if (totalOut >= out.size()) {
            out.resize(out.size() * 2);
        }
        zs.next_out = out.data() + totalOut;
        zs.avail_out = static_cast<uInt>(out.size() - totalOut);
        ret = inflate(&zs, Z_NO_FLUSH);
        totalOut = out.size() - zs.avail_out;
        if (ret == Z_STREAM_ERROR || ret == Z_DATA_ERROR || ret == Z_MEM_ERROR || ret == Z_NEED_DICT) {
            inflateEnd(&zs);
            return false;
        }
    } while (ret != Z_STREAM_END && (zs.avail_in > 0 || zs.avail_out == 0));

    inflateEnd(&zs);
    out.resize(totalOut);
    return ret == Z_STREAM_END;
}

bool UnfilterSubImage(const std::vector<uint8_t>& raw, uint32_t w, uint32_t h,
                      uint8_t bitDepth, uint8_t colorType,
                      const std::vector<uint8_t>& palette,
                      const std::vector<uint8_t>& trns,
                      ImageBuffer& outImg) {
    int channels = 1;
    switch (colorType) {
    case 0: channels = 1; break;
    case 2: channels = 3; break;
    case 3: channels = 1; break;
    case 4: channels = 2; break;
    case 6: channels = 4; break;
    default: return false;
    }

    size_t bppBits = static_cast<size_t>(channels) * bitDepth;
    size_t bppBytes = std::max<size_t>(1, (bppBits + 7) / 8);
    size_t rowBytes = (static_cast<size_t>(w) * bppBits + 7) / 8;
    size_t expected = static_cast<size_t>(h) * (1 + rowBytes);
    if (raw.size() < expected) return false;

    std::vector<uint8_t> prevRow(rowBytes, 0);
    std::vector<uint8_t> curRow(rowBytes, 0);

    bool hasAlpha = (colorType == 4 || colorType == 6 || !trns.empty());
    if (!outImg.Allocate(w, h, static_cast<uint16_t>(bppBits), hasAlpha, L"APNG")) return false;

    auto readSample = [&](uint32_t x, int ch) -> uint8_t {
        if (bitDepth == 8) {
            return curRow[static_cast<size_t>(x) * channels + ch];
        } else if (bitDepth == 16) {
            return curRow[(static_cast<size_t>(x) * channels + ch) * 2];
        } else {
            uint32_t perByte = 8 / bitDepth;
            uint8_t byte = curRow[x / perByte];
            uint32_t shift = (perByte - 1 - (x % perByte)) * bitDepth;
            uint8_t val = (byte >> shift) & ((1u << bitDepth) - 1u);
            if (colorType == 3) return val;
            return static_cast<uint8_t>(val * 255u / ((1u << bitDepth) - 1u));
        }
    };

    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srcLine = raw.data() + static_cast<size_t>(y) * (1 + rowBytes);
        uint8_t filter = srcLine[0];
        const uint8_t* fdata = srcLine + 1;

        for (size_t i = 0; i < rowBytes; ++i) {
            int x = fdata[i];
            int a = (i >= bppBytes) ? curRow[i - bppBytes] : 0;
            int b = prevRow[i];
            int c = (i >= bppBytes) ? prevRow[i - bppBytes] : 0;
            int val = 0;
            switch (filter) {
            case 0: val = x; break;
            case 1: val = x + a; break;
            case 2: val = x + b; break;
            case 3: val = x + ((a + b) >> 1); break;
            case 4: val = x + Paeth(a, b, c); break;
            default: return false;
            }
            curRow[i] = static_cast<uint8_t>(val & 0xFF);
        }

        uint8_t* dst = outImg.Row(y);
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (colorType == 0) {
                uint8_t v = readSample(x, 0);
                r = g = b = v;
                if (trns.size() >= 2 && bitDepth == 8 && v == trns[1]) a = 0;
            } else if (colorType == 2) {
                r = readSample(x, 0);
                g = readSample(x, 1);
                b = readSample(x, 2);
                if (trns.size() >= 6 && bitDepth == 8 && r == trns[1] && g == trns[3] && b == trns[5]) a = 0;
            } else if (colorType == 3) {
                uint8_t idx = readSample(x, 0);
                if (static_cast<size_t>(idx) * 3 + 2 < palette.size()) {
                    r = palette[idx * 3 + 0];
                    g = palette[idx * 3 + 1];
                    b = palette[idx * 3 + 2];
                }
                if (idx < trns.size()) a = trns[idx];
            } else if (colorType == 4) {
                uint8_t v = readSample(x, 0);
                a = readSample(x, 1);
                r = g = b = v;
            } else if (colorType == 6) {
                r = readSample(x, 0);
                g = readSample(x, 1);
                b = readSample(x, 2);
                a = readSample(x, 3);
            }
            dst[x * 4 + 0] = b;
            dst[x * 4 + 1] = g;
            dst[x * 4 + 2] = r;
            dst[x * 4 + 3] = a;
        }
        prevRow.swap(curRow);
    }
    return true;
}

} // namespace

bool ApngDecoder::Decode(const std::wstring& path, AnimatedSequence& outSeq, std::wstring& outError) {
    outSeq.Clear();
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(path, bytes) || bytes.size() < 33) {
        outError = L"Не удалось прочитать файл APNG/PNG.";
        return false;
    }

    static const uint8_t kSig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (std::memcmp(bytes.data(), kSig, 8) != 0) {
        outError = L"Некорректная сигнатура PNG/APNG.";
        return false;
    }

    uint32_t imgW = 0, imgH = 0;
    uint8_t bitDepth = 8, colorType = 6, interlace = 0;
    std::vector<uint8_t> palette;
    std::vector<uint8_t> trns;

    bool hasActl = false;
    uint32_t numFrames = 0;
    uint32_t numPlays = 0;

    std::vector<FrameCtrl> frames;
    std::vector<uint8_t> defaultIdat;
    bool sawFctlBeforeIdat = false;
    bool collectingIntoFrame = false;

    size_t pos = 8;
    while (pos + 12 <= bytes.size()) {
        uint32_t len = BE32(bytes.data() + pos);
        const char* type = reinterpret_cast<const char*>(bytes.data() + pos + 4);
        if (pos + 12 + static_cast<size_t>(len) > bytes.size()) break;
        const uint8_t* payload = bytes.data() + pos + 8;

        if (std::memcmp(type, "IHDR", 4) == 0 && len >= 13) {
            imgW = BE32(payload);
            imgH = BE32(payload + 4);
            bitDepth = payload[8];
            colorType = payload[9];
            interlace = payload[12];
            if (interlace != 0) {
                outError = L"Чересстрочный APNG не поддерживается.";
                return false;
            }
        } else if (std::memcmp(type, "PLTE", 4) == 0) {
            palette.assign(payload, payload + len);
        } else if (std::memcmp(type, "tRNS", 4) == 0) {
            trns.assign(payload, payload + len);
        } else if (std::memcmp(type, "acTL", 4) == 0 && len >= 8) {
            hasActl = true;
            numFrames = BE32(payload);
            numPlays = BE32(payload + 4);
        } else if (std::memcmp(type, "fcTL", 4) == 0 && len >= 26) {
            FrameCtrl fc;
            fc.seqNum = BE32(payload);
            fc.width = BE32(payload + 4);
            fc.height = BE32(payload + 8);
            fc.xOffset = BE32(payload + 12);
            fc.yOffset = BE32(payload + 16);
            fc.delayNum = BE16(payload + 20);
            fc.delayDen = BE16(payload + 22);
            fc.disposeOp = payload[24];
            fc.blendOp = payload[25];
            frames.push_back(std::move(fc));
            collectingIntoFrame = true;
        } else if (std::memcmp(type, "IDAT", 4) == 0) {
            if (collectingIntoFrame && !frames.empty()) {
                sawFctlBeforeIdat = true;
                frames.back().compressed.insert(frames.back().compressed.end(), payload, payload + len);
            } else {
                defaultIdat.insert(defaultIdat.end(), payload, payload + len);
            }
        } else if (std::memcmp(type, "fdAT", 4) == 0 && len > 4) {
            if (!frames.empty()) {
                frames.back().compressed.insert(frames.back().compressed.end(), payload + 4, payload + len);
            }
        } else if (std::memcmp(type, "IEND", 4) == 0) {
            break;
        }

        pos += 12 + static_cast<size_t>(len);
    }

    if (imgW == 0 || imgH == 0) {
        outError = L"Некорректный заголовок PNG/APNG.";
        return false;
    }

    outSeq.metadata.width = imgW;
    outSeq.metadata.height = imgH;
    outSeq.metadata.fileSize = bytes.size();
    outSeq.metadata.formatDesc = hasActl ? L"APNG" : L"PNG";

    if (!hasActl || frames.empty()) {
        std::vector<uint8_t> raw;
        if (!ZlibInflate(defaultIdat.data(), defaultIdat.size(), 0, raw)) {
            outError = L"Ошибка распаковки zlib PNG.";
            return false;
        }
        ImageBuffer img;
        if (!UnfilterSubImage(raw, imgW, imgH, bitDepth, colorType, palette, trns, img)) {
            outError = L"Ошибка декодирования PNG.";
            return false;
        }
        img.formatName = L"PNG";
        outSeq.frames.push_back(std::move(img));
        outSeq.delaysMs.push_back(0);
        return true;
    }

    ImageBuffer canvas;
    if (!canvas.Allocate(imgW, imgH, 32, true, L"APNG")) {
        outError = L"Недостаточно памяти для APNG.";
        return false;
    }
    std::memset(canvas.Pixels(), 0, canvas.buffer.Size());
    ImageBuffer prevCanvas;

    outSeq.isAnimated = (frames.size() > 1);
    outSeq.loopCount = numPlays;
    outSeq.totalPages = static_cast<uint32_t>(frames.size());

    for (size_t i = 0; i < frames.size(); ++i) {
        const FrameCtrl& fc = frames[i];
        if (fc.compressed.empty() || fc.width == 0 || fc.height == 0) continue;

        std::vector<uint8_t> raw;
        if (!ZlibInflate(fc.compressed.data(), fc.compressed.size(), 0, raw)) {
            continue;
        }
        ImageBuffer patch;
        if (!UnfilterSubImage(raw, fc.width, fc.height, bitDepth, colorType, palette, trns, patch)) {
            continue;
        }

        if (fc.disposeOp == 2) {
            prevCanvas = canvas.Clone();
        }

        for (uint32_t py = 0; py < patch.height; ++py) {
            uint32_t cy = fc.yOffset + py;
            if (cy >= canvas.height) break;
            const uint8_t* srcRow = patch.Row(py);
            uint8_t* dstRow = canvas.Row(cy);
            for (uint32_t px = 0; px < patch.width; ++px) {
                uint32_t cx = fc.xOffset + px;
                if (cx >= canvas.width) break;
                const uint8_t* sp = srcRow + px * 4;
                uint8_t* dp = dstRow + cx * 4;
                if (fc.blendOp == 0) {
                    std::memcpy(dp, sp, 4);
                } else {
                    uint8_t a = sp[3];
                    if (a == 255) {
                        std::memcpy(dp, sp, 4);
                    } else if (a > 0) {
                        uint32_t inv = 255 - a;
                        dp[0] = static_cast<uint8_t>((sp[0] * a + dp[0] * inv) / 255);
                        dp[1] = static_cast<uint8_t>((sp[1] * a + dp[1] * inv) / 255);
                        dp[2] = static_cast<uint8_t>((sp[2] * a + dp[2] * inv) / 255);
                        dp[3] = static_cast<uint8_t>(std::min<uint32_t>(255, a + (dp[3] * inv) / 255));
                    }
                }
            }
        }

        uint32_t den = fc.delayDen == 0 ? 100u : fc.delayDen;
        uint32_t delayMs = (static_cast<uint32_t>(fc.delayNum) * 1000u) / den;
        if (delayMs == 0 && outSeq.isAnimated) delayMs = 100;

        outSeq.frames.push_back(canvas.Clone());
        outSeq.delaysMs.push_back(delayMs);

        if (fc.disposeOp == 1) {
            for (uint32_t py = 0; py < patch.height; ++py) {
                uint32_t cy = fc.yOffset + py;
                if (cy >= canvas.height) break;
                uint8_t* dstRow = canvas.Row(cy);
                for (uint32_t px = 0; px < patch.width; ++px) {
                    uint32_t cx = fc.xOffset + px;
                    if (cx >= canvas.width) break;
                    std::memset(dstRow + cx * 4, 0, 4);
                }
            }
        } else if (fc.disposeOp == 2 && prevCanvas.IsValid()) {
            canvas = std::move(prevCanvas);
        }
    }

    if (outSeq.frames.empty()) {
        outError = L"В файле APNG не найдено декодируемых кадров.";
        return false;
    }
    (void)sawFctlBeforeIdat;
    (void)numFrames;
    return true;
}

} // namespace pixpeek
