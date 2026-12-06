#include "ViewerDialogs.h"
#include "CodecService.h"
#include "DpiLayout.h"
#include "StudioDialogKit.h"
#include "UiLang.h"
#include "WinIntegration.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <shellapi.h>
#include <vector>
#include <windowsx.h>

namespace pixpeek::ui {

namespace {

// Builds a minimal empty Win32 modal DLGTEMPLATE in memory
struct MemDlgTemplate {
    std::vector<uint8_t> data;

    void Build(short cxDlu, short cyDlu, const std::wstring& title, DWORD extraStyle = 0) {
        data.clear();
        auto pushBytes = [&](const void* p, size_t n) {
            const uint8_t* b = static_cast<const uint8_t*>(p);
            data.insert(data.end(), b, b + n);
        };
        auto pushU16 = [&](uint16_t v) { pushBytes(&v, 2); };

        DLGTEMPLATE dt{};
        dt.style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | extraStyle;
        dt.cx = cxDlu;
        dt.cy = cyDlu;
        pushBytes(&dt, sizeof(dt));
        pushU16(0);
        pushU16(0);
        pushBytes(title.c_str(), (title.size() + 1) * sizeof(wchar_t));
        pushU16(9);
        const wchar_t* fontName = L"Segoe UI";
        pushBytes(fontName, (std::wcslen(fontName) + 1) * sizeof(wchar_t));
        while (data.size() % 4 != 0) data.push_back(0);
    }

    const DLGTEMPLATE* Ptr() const { return reinterpret_cast<const DLGTEMPLATE*>(data.data()); }
};

HWND AddCtrl(HWND dlg, const wchar_t* cls, const wchar_t* text, DWORD style,
             int x, int y, int w, int h, int id, HFONT font, DWORD exStyle = 0) {
    UINT dpi = DpiLayout::GetWindowDpi(dlg);
    HWND hw = CreateWindowExW(
        exStyle, cls, text ? text : L"",
        WS_CHILD | WS_VISIBLE | style,
        DpiLayout::Scale(x, dpi), DpiLayout::Scale(y, dpi),
        DpiLayout::Scale(w, dpi), DpiLayout::Scale(h, dpi),
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
    if (hw && font) SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    return hw;
}

std::wstring GetCtrlText(HWND ctrl) {
    int len = GetWindowTextLengthW(ctrl);
    std::wstring s(len, L'\0');
    if (len > 0) GetWindowTextW(ctrl, &s[0], len + 1);
    return s;
}

void CopyTextToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hg) {
        void* p = GlobalLock(hg);
        if (p) {
            std::memcpy(p, text.c_str(), bytes);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
}

// ============================================================================
// Rich Pure-C++ EXIF / TIFF / GPS / File / Pixel Statistics Extractor
// ============================================================================
struct InfoRow {
    std::wstring key;
    std::wstring val;
    bool hasSwatch = false;
    uint32_t swatchRgb = 0;
};

struct InfoSection {
    std::wstring title;
    std::vector<InfoRow> rows;
};

std::wstring FormatBytesPretty(uint64_t bytes) {
    wchar_t buf[96]{};
    if (bytes < 1024) {
        swprintf_s(buf, i18n::Tr(L"%llu байт", L"%llu B"), static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ull * 1024ull) {
        swprintf_s(buf, i18n::Tr(L"%.2f КБ (%llu байт)", L"%.2f KB (%llu B)"), bytes / 1024.0, static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ull * 1024ull * 1024ull) {
        swprintf_s(buf, i18n::Tr(L"%.2f МБ (%llu байт)", L"%.2f MB (%llu B)"), bytes / (1024.0 * 1024.0), static_cast<unsigned long long>(bytes));
    } else {
        swprintf_s(buf, i18n::Tr(L"%.2f ГБ (%llu байт)", L"%.2f GB (%llu B)"), bytes / (1024.0 * 1024.0 * 1024.0), static_cast<unsigned long long>(bytes));
    }
    return buf;
}

std::wstring FormatFileTimeLocal(const FILETIME& ft) {
    if (ft.dwLowDateTime == 0 && ft.dwHighDateTime == 0) return L"—";
    FILETIME local{};
    SYSTEMTIME st{};
    if (!FileTimeToLocalFileTime(&ft, &local) || !FileTimeToSystemTime(&local, &st)) return L"—";
    wchar_t buf[64]{};
    swprintf_s(buf, L"%02u.%02u.%04u %02u:%02u:%02u",
               st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::wstring FormatAspectRatio(uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return L"—";
    uint32_t g = std::gcd(w, h);
    uint32_t rw = w / g, rh = h / g;
    double r = static_cast<double>(w) / static_cast<double>(h);
    struct StdRatio { double val; const wchar_t* name; };
    static constexpr StdRatio kStd[] = {
        { 1.0, L"1:1" }, { 4.0/3.0, L"4:3" }, { 3.0/4.0, L"3:4" },
        { 3.0/2.0, L"3:2" }, { 2.0/3.0, L"2:3" }, { 16.0/9.0, L"16:9" },
        { 9.0/16.0, L"9:16" }, { 16.0/10.0, L"16:10" }, { 21.0/9.0, L"21:9" },
        { 5.0/4.0, L"5:4" }, { 2.0, L"2:1" }
    };
    const wchar_t* nearName = nullptr;
    for (const auto& s : kStd) {
        if (std::fabs(r - s.val) < 0.015) { nearName = s.name; break; }
    }
    wchar_t buf[96]{};
    if (rw <= 64 && rh <= 64) {
        swprintf_s(buf, L"%u:%u (%.3f:1)", rw, rh, r);
    } else if (nearName) {
        swprintf_s(buf, L"≈ %s (%.3f:1)", nearName, r);
    } else {
        swprintf_s(buf, L"%.3f:1", r);
    }
    return buf;
}

std::wstring OrientationText(uint16_t o) {
    switch (o) {
    case 1: return i18n::Tr(L"1 — Нормальная (0°)",            L"1 — Normal (0°)");
    case 2: return i18n::Tr(L"2 — Отражено по горизонтали",    L"2 — Flipped Horizontal");
    case 3: return i18n::Tr(L"3 — Повёрнуто на 180°",          L"3 — Rotated 180°");
    case 4: return i18n::Tr(L"4 — Отражено по вертикали",      L"4 — Flipped Vertical");
    case 5: return i18n::Tr(L"5 — Транспонировано",            L"5 — Transposed");
    case 6: return i18n::Tr(L"6 — Поворот 90° по часовой",     L"6 — Rotated 90° CW");
    case 7: return i18n::Tr(L"7 — Поперечное отражение",       L"7 — Transverse");
    case 8: return i18n::Tr(L"8 — Поворот 90° против часовой", L"8 — Rotated 90° CCW");
    default: return std::to_wstring(o);
    }
}

struct ParsedExifDetails {
    std::wstring make, model, lens, software, artist, copyrightStr, desc, userComment;
    std::wstring dateOriginal, dateDigitized, dateModify;
    std::wstring exposureTime, fNumber, iso, exposureBias, focalLength, focal35mm;
    std::wstring exposureProg, meteringMode, whiteBalance, flash, colorSpace, sceneType;
    std::wstring gpsCoords, gpsAlt;
    uint16_t orientation = 0;
};

void ParseTiffExifBlock(const uint8_t* data, size_t len, ParsedExifDetails& out) {
    if (!data || len < 16) return;
    bool le = (data[0] == 'I' && data[1] == 'I');
    bool be = (data[0] == 'M' && data[1] == 'M');
    if (!le && !be) return;

    auto rd16 = [&](size_t off) -> uint16_t {
        if (off + 2 > len) return 0;
        return le ? static_cast<uint16_t>(data[off] | (data[off + 1] << 8))
                  : static_cast<uint16_t>((data[off] << 8) | data[off + 1]);
    };
    auto rd32 = [&](size_t off) -> uint32_t {
        if (off + 4 > len) return 0;
        return le ? (static_cast<uint32_t>(data[off]) | (static_cast<uint32_t>(data[off + 1]) << 8) |
                     (static_cast<uint32_t>(data[off + 2]) << 16) | (static_cast<uint32_t>(data[off + 3]) << 24))
                  : ((static_cast<uint32_t>(data[off]) << 24) | (static_cast<uint32_t>(data[off + 1]) << 16) |
                     (static_cast<uint32_t>(data[off + 2]) << 8) | static_cast<uint32_t>(data[off + 3]));
    };
    if (rd16(2) != 42) return;

    auto readAscii = [&](size_t valOff, uint32_t count) -> std::wstring {
        if (count == 0 || valOff >= len) return {};
        size_t avail = std::min<size_t>(count, len - valOff);
        while (avail > 0 && (data[valOff + avail - 1] == 0 || data[valOff + avail - 1] == ' ')) --avail;
        if (avail == 0) return {};
        std::string s(reinterpret_cast<const char*>(data + valOff), avail);
        // Trim leading spaces
        size_t start = s.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) return {};
        s = s.substr(start);
        return Utf8ToWide(s);
    };

    auto readURat = [&](size_t off, uint32_t& num, uint32_t& den) -> bool {
        if (off + 8 > len) return false;
        num = rd32(off); den = rd32(off + 4);
        return den != 0;
    };
    auto readSRat = [&](size_t off, int32_t& num, int32_t& den) -> bool {
        if (off + 8 > len) return false;
        num = static_cast<int32_t>(rd32(off));
        den = static_cast<int32_t>(rd32(off + 4));
        return den != 0;
    };

    uint32_t exifIfdOff = 0, gpsIfdOff = 0;

    auto walkIfd = [&](uint32_t ifdOff, int which) {
        if (ifdOff == 0 || static_cast<size_t>(ifdOff) + 2 > len) return;
        uint16_t count = rd16(ifdOff);
        size_t pos = static_cast<size_t>(ifdOff) + 2;
        if (count > 256) count = 256;

        wchar_t gpsLatRef = 0, gpsLonRef = 0;
        double gpsLat = 0, gpsLon = 0;
        bool hasLat = false, hasLon = false;
        uint8_t gpsAltRef = 0;
        double gpsAltVal = 0;
        bool hasAlt = false;

        for (uint16_t i = 0; i < count; ++i, pos += 12) {
            if (pos + 12 > len) break;
            uint16_t tag = rd16(pos);
            uint16_t typ = rd16(pos + 2);
            uint32_t cnt = rd32(pos + 4);
            static const size_t kTypeSz[13] = { 0,1,1,2,4,8,1,1,2,4,8,4,8 };
            size_t tSz = (typ < 13) ? kTypeSz[typ] : 1;
            size_t totalBytes = tSz * cnt;
            size_t valOff = (totalBytes <= 4) ? (pos + 8) : static_cast<size_t>(rd32(pos + 8));

            auto getIntVal = [&]() -> uint32_t {
                if (typ == 3) return rd16(valOff);
                if (typ == 4) return rd32(valOff);
                if (typ == 1 && valOff < len) return data[valOff];
                return 0;
            };

            if (which == 0) { // IFD0
                if (tag == 0x010F && typ == 2) out.make = readAscii(valOff, cnt);
                else if (tag == 0x0110 && typ == 2) out.model = readAscii(valOff, cnt);
                else if (tag == 0x0131 && typ == 2) out.software = readAscii(valOff, cnt);
                else if (tag == 0x0132 && typ == 2) out.dateModify = readAscii(valOff, cnt);
                else if (tag == 0x013B && typ == 2) out.artist = readAscii(valOff, cnt);
                else if (tag == 0x8298 && typ == 2) out.copyrightStr = readAscii(valOff, cnt);
                else if (tag == 0x010E && typ == 2) out.desc = readAscii(valOff, cnt);
                else if (tag == 0x0112) out.orientation = static_cast<uint16_t>(getIntVal());
                else if (tag == 0x8769) exifIfdOff = getIntVal();
                else if (tag == 0x8825) gpsIfdOff = getIntVal();
            } else if (which == 1) { // ExifIFD
                if (tag == 0x9003 && typ == 2) out.dateOriginal = readAscii(valOff, cnt);
                else if (tag == 0x9004 && typ == 2) out.dateDigitized = readAscii(valOff, cnt);
                else if (tag == 0xA434 && typ == 2) out.lens = readAscii(valOff, cnt);
                else if (tag == 0x8827) {
                    uint32_t isoV = getIntVal();
                    if (isoV > 0) out.iso = L"ISO " + std::to_wstring(isoV);
                } else if (tag == 0x829A && typ == 5) {
                    uint32_t n = 0, d = 0;
                    if (readURat(valOff, n, d) && n > 0) {
                        wchar_t b[48]{};
                        double sec = static_cast<double>(n) / d;
                        if (sec < 0.5) swprintf_s(b, i18n::Tr(L"1/%u с", L"1/%u s"), static_cast<unsigned>(std::lround(1.0 / sec)));
                        else swprintf_s(b, i18n::Tr(L"%.2f с", L"%.2f s"), sec);
                        out.exposureTime = b;
                    }
                } else if (tag == 0x829D && typ == 5) {
                    uint32_t n = 0, d = 0;
                    if (readURat(valOff, n, d)) {
                        wchar_t b[32]{};
                        swprintf_s(b, L"f/%.1f", static_cast<double>(n) / d);
                        out.fNumber = b;
                    }
                } else if (tag == 0x9204 && typ == 10) {
                    int32_t n = 0, d = 0;
                    if (readSRat(valOff, n, d)) {
                        wchar_t b[32]{};
                        swprintf_s(b, L"%+.2f EV", static_cast<double>(n) / d);
                        out.exposureBias = b;
                    }
                } else if (tag == 0x920A && typ == 5) {
                    uint32_t n = 0, d = 0;
                    if (readURat(valOff, n, d)) {
                        wchar_t b[32]{};
                        swprintf_s(b, i18n::Tr(L"%.1f мм", L"%.1f mm"), static_cast<double>(n) / d);
                        out.focalLength = b;
                    }
                } else if (tag == 0xA405) {
                    uint32_t f35 = getIntVal();
                    if (f35 > 0) out.focal35mm = std::to_wstring(f35) + i18n::Tr(L" мм (35мм экв.)", L" mm (35mm eq.)");
                } else if (tag == 0x8822) {
                    static const wchar_t* kProgRu[] = { L"Не задана", L"Ручной (M)", L"Программный (P)",
                        L"Приоритет диафрагмы (A/Av)", L"Приоритет выдержки (S/Tv)", L"Творческий", L"Спорт", L"Портрет", L"Пейзаж" };
                    static const wchar_t* kProgEn[] = { L"Not Defined", L"Manual (M)", L"Program (P)",
                        L"Aperture Priority (A/Av)", L"Shutter Priority (S/Tv)", L"Creative", L"Action", L"Portrait", L"Landscape" };
                    uint32_t v = getIntVal();
                    if (v < std::size(kProgRu)) out.exposureProg = i18n::IsEnglish() ? kProgEn[v] : kProgRu[v];
                } else if (tag == 0x9207) {
                    static const wchar_t* kMetRu[] = { L"Неизвестно", L"Усреднённый", L"Центровзвешенный",
                        L"Точечный", L"Мультиточечный", L"Матричный", L"Частичный" };
                    static const wchar_t* kMetEn[] = { L"Unknown", L"Average", L"Center-Weighted",
                        L"Spot", L"Multi-Spot", L"Pattern", L"Partial" };
                    uint32_t v = getIntVal();
                    if (v < std::size(kMetRu)) out.meteringMode = i18n::IsEnglish() ? kMetEn[v] : kMetRu[v];
                } else if (tag == 0xA403) {
                    out.whiteBalance = (getIntVal() == 0) ? i18n::Tr(L"Авто", L"Auto") : i18n::Tr(L"Ручной", L"Manual");
                } else if (tag == 0x9209) {
                    uint32_t v = getIntVal();
                    out.flash = (v & 1) ? i18n::Tr(L"Сработала", L"Fired") : i18n::Tr(L"Не сработала", L"Did not fire");
                } else if (tag == 0xA001) {
                    uint32_t v = getIntVal();
                    if (v == 1) out.colorSpace = L"sRGB";
                    else if (v == 2) out.colorSpace = L"Adobe RGB";
                    else out.colorSpace = std::wstring(i18n::Tr(L"Некалиброванное (", L"Uncalibrated (")) + std::to_wstring(v) + L")";
                } else if (tag == 0xA406) {
                    static const wchar_t* kScRu[] = { L"Стандартная", L"Пейзаж", L"Портрет", L"Ночная сцена" };
                    static const wchar_t* kScEn[] = { L"Standard", L"Landscape", L"Portrait", L"Night Scene" };
                    uint32_t v = getIntVal();
                    if (v < std::size(kScRu)) out.sceneType = i18n::IsEnglish() ? kScEn[v] : kScRu[v];
                } else if (tag == 0x9286 && cnt > 8 && valOff + 8 < len) {
                    if (std::memcmp(data + valOff, "ASCII\0\0\0", 8) == 0) {
                        out.userComment = readAscii(valOff + 8, cnt - 8);
                    }
                }
            } else if (which == 2) { // GPS IFD
                auto readDms = [&](size_t off, double& degOut) -> bool {
                    uint32_t n0, d0, n1, d1, n2, d2;
                    if (!readURat(off, n0, d0) || !readURat(off + 8, n1, d1) || !readURat(off + 16, n2, d2)) return false;
                    degOut = (static_cast<double>(n0) / d0) + (static_cast<double>(n1) / d1) / 60.0 + (static_cast<double>(n2) / d2) / 3600.0;
                    return true;
                };
                if (tag == 0x0001 && valOff < len) gpsLatRef = static_cast<wchar_t>(data[valOff]);
                else if (tag == 0x0002 && typ == 5 && cnt >= 3) hasLat = readDms(valOff, gpsLat);
                else if (tag == 0x0003 && valOff < len) gpsLonRef = static_cast<wchar_t>(data[valOff]);
                else if (tag == 0x0004 && typ == 5 && cnt >= 3) hasLon = readDms(valOff, gpsLon);
                else if (tag == 0x0005 && valOff < len) gpsAltRef = data[valOff];
                else if (tag == 0x0006 && typ == 5) {
                    uint32_t n = 0, d = 0;
                    if (readURat(valOff, n, d)) { gpsAltVal = static_cast<double>(n) / d; hasAlt = true; }
                }
            }
        }

        if (which == 2 && hasLat && hasLon) {
            if (gpsLatRef == L'S' || gpsLatRef == L's') gpsLat = -gpsLat;
            if (gpsLonRef == L'W' || gpsLonRef == L'w') gpsLon = -gpsLon;
            wchar_t b[96]{};
            swprintf_s(b, L"%.6f°, %.6f°", gpsLat, gpsLon);
            out.gpsCoords = b;
        }
        if (which == 2 && hasAlt) {
            if (gpsAltRef == 1) gpsAltVal = -gpsAltVal;
            wchar_t b[48]{};
            swprintf_s(b, i18n::Tr(L"%.1f м", L"%.1f m"), gpsAltVal);
            out.gpsAlt = b;
        }
    };

    uint32_t firstIfd = rd32(4);
    walkIfd(firstIfd, 0);
    if (exifIfdOff) walkIfd(exifIfdOff, 1);
    if (gpsIfdOff) walkIfd(gpsIfdOff, 2);
}

void ExtractExifFromFile(const std::wstring& filePath, ParsedExifDetails& out) {
    if (filePath.empty()) return;
    HANDLE hf = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return;
    std::vector<uint8_t> head(512 * 1024);
    DWORD rd = 0;
    BOOL ok = ReadFile(hf, head.data(), static_cast<DWORD>(head.size()), &rd, nullptr);
    CloseHandle(hf);
    if (!ok || rd < 16) return;
    head.resize(rd);

    // 1. Direct TIFF header (II* / MM*)
    if ((head[0] == 'I' && head[1] == 'I' && head[2] == 42 && head[3] == 0) ||
        (head[0] == 'M' && head[1] == 'M' && head[2] == 0 && head[3] == 42)) {
        ParseTiffExifBlock(head.data(), head.size(), out);
        return;
    }

    // 2. JPEG APP1 Exif\0\0 marker scan
    if (head[0] == 0xFF && head[1] == 0xD8) {
        size_t pos = 2;
        while (pos + 4 < head.size()) {
            if (head[pos] != 0xFF) break;
            while (pos < head.size() && head[pos] == 0xFF) ++pos;
            if (pos >= head.size()) break;
            uint8_t marker = head[pos++];
            if (marker == 0xD9 || marker == 0xDA) break; // EOI / SOS
            if (pos + 2 > head.size()) break;
            uint16_t segLen = static_cast<uint16_t>((head[pos] << 8) | head[pos + 1]);
            if (segLen < 2 || pos + segLen > head.size()) break;
            if (marker == 0xE1 && segLen > 8 && std::memcmp(head.data() + pos + 2, "Exif\0\0", 6) == 0) {
                ParseTiffExifBlock(head.data() + pos + 8, segLen - 8, out);
                return;
            }
            pos += segLen;
        }
    }

    // 3. Generic fallback scan for "Exif\0\0" inside PNG eXIf / WebP EXIF / HEIC
    for (size_t i = 0; i + 14 < head.size(); ++i) {
        if (head[i] == 'E' && std::memcmp(head.data() + i, "Exif\0\0", 6) == 0) {
            ParseTiffExifBlock(head.data() + i + 6, head.size() - (i + 6), out);
            return;
        }
    }
}

struct ImagePixelStats {
    uint8_t avgR = 0, avgG = 0, avgB = 0;
    double avgLuma = 0.0;
    double contrastLuma = 0.0;
    uint8_t minR = 255, maxR = 0, minG = 255, maxG = 0, minB = 255, maxB = 0;
    bool hasRealAlpha = false;
    double transparentPct = 0.0;
    bool valid = false;
};

ImagePixelStats ComputeFastPixelStats(const ImageBuffer& img) {
    ImagePixelStats st{};
    if (!img.IsValid() || img.width == 0 || img.height == 0) return st;
    uint64_t totalPx = static_cast<uint64_t>(img.width) * img.height;
    uint32_t step = static_cast<uint32_t>(std::max<uint64_t>(1, static_cast<uint64_t>(std::sqrt(totalPx / 160000.0))));

    double sumR = 0, sumG = 0, sumB = 0, sumY = 0, sumY2 = 0;
    uint64_t cnt = 0, transpCnt = 0;
    for (uint32_t y = 0; y < img.height; y += step) {
        const uint8_t* row = img.Row(y);
        for (uint32_t x = 0; x < img.width; x += step) {
            uint8_t b = row[x * 4 + 0];
            uint8_t g = row[x * 4 + 1];
            uint8_t r = row[x * 4 + 2];
            uint8_t a = row[x * 4 + 3];
            sumR += r; sumG += g; sumB += b;
            double lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            sumY += lum; sumY2 += lum * lum;
            if (r < st.minR) st.minR = r; if (r > st.maxR) st.maxR = r;
            if (g < st.minG) st.minG = g; if (g > st.maxG) st.maxG = g;
            if (b < st.minB) st.minB = b; if (b > st.maxB) st.maxB = b;
            if (a < 255) { st.hasRealAlpha = true; ++transpCnt; }
            ++cnt;
        }
    }
    if (cnt > 0) {
        st.avgR = static_cast<uint8_t>(std::lround(sumR / cnt));
        st.avgG = static_cast<uint8_t>(std::lround(sumG / cnt));
        st.avgB = static_cast<uint8_t>(std::lround(sumB / cnt));
        st.avgLuma = sumY / cnt;
        double var = std::max(0.0, (sumY2 / cnt) - st.avgLuma * st.avgLuma);
        st.contrastLuma = std::sqrt(var);
        st.transparentPct = (transpCnt * 100.0) / cnt;
        st.valid = true;
    }
    return st;
}

// ============================================================================
// 2026 Studio Scrollable Image Properties & EXIF Dialog
// ============================================================================
struct ImageInfoCtx {
    bool dark = true;
    std::wstring filePath;
    std::wstring heroFileName;
    std::wstring heroSubtitle;
    std::wstring heroFmtBadge;
    std::wstring heroSizeBadge;
    uint32_t heroSwatchRgb = 0;
    bool hasHeroSwatch = false;
    std::vector<InfoSection> sections;
    std::wstring plainTextReport;

    HFONT fontReg = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontTitle = nullptr;
    HFONT fontSmall = nullptr;

    int scrollY = 0;
    int maxScrollY = 0;
    int contentH = 0;
    int hoveredBtn = -1; // 0=copy, 1=explorer, 2=close
    bool copiedFlash = false;
    bool sbDragging = false;
    int sbDragStartY = 0;
    int sbDragStartOff = 0;

    RECT btnRc[3]{};
    RECT sbTrackRc_{};
    RECT sbThumbRc_{};
    bool done = false;
};

LRESULT CALLBACK ImageInfoWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ImageInfoCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        ctx = static_cast<ImageInfoCtx*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return TRUE;
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    UINT dpi = DpiLayout::GetWindowDpi(hwnd);
    auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

    auto computeContentHeight = [&]() -> int {
        int y = S(12);
        for (const auto& sec : ctx->sections) {
            y += S(32) + static_cast<int>(sec.rows.size()) * S(26) + S(12) + S(10);
        }
        return y;
    };

    auto clampScroll = [&]() {
        RECT rc{}; GetClientRect(hwnd, &rc);
        int viewH = std::max(1, static_cast<int>(rc.bottom - rc.top) - S(72) - S(52));
        ctx->contentH = computeContentHeight();
        ctx->maxScrollY = std::max(0, ctx->contentH - viewH);
        ctx->scrollY = std::clamp(ctx->scrollY, 0, ctx->maxScrollY);
    };

    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        clampScroll();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) { DestroyWindow(hwnd); return 0; }
        if (wParam == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            CopyTextToClipboard(hwnd, ctx->plainTextReport);
            ctx->copiedFlash = true;
            SetTimer(hwnd, 9101, 1400, nullptr);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_TIMER:
        if (wParam == 9101) {
            KillTimer(hwnd, 9101);
            ctx->copiedFlash = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(wParam);
        ctx->scrollY -= (d > 0 ? S(56) : -S(56));
        clampScroll();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, ctx->hoveredBtn >= 0 ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (ctx->sbDragging && ctx->maxScrollY > 0) {
            int trackH = std::max<int>(1, static_cast<int>((ctx->sbTrackRc_.bottom - ctx->sbTrackRc_.top) - (ctx->sbThumbRc_.bottom - ctx->sbThumbRc_.top)));
            int dy = pt.y - ctx->sbDragStartY;
            ctx->scrollY = std::clamp(ctx->sbDragStartOff + static_cast<int>((static_cast<int64_t>(dy) * ctx->maxScrollY) / trackH), 0, ctx->maxScrollY);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        int hit = -1;
        for (int i = 0; i < 3; ++i) {
            if (PtInRect(&ctx->btnRc[i], pt)) { hit = i; break; }
        }
        if (hit != ctx->hoveredBtn) {
            ctx->hoveredBtn = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (ctx->maxScrollY > 0 && PtInRect(&ctx->sbThumbRc_, pt)) {
            ctx->sbDragging = true;
            ctx->sbDragStartY = pt.y;
            ctx->sbDragStartOff = ctx->scrollY;
            SetCapture(hwnd);
            return 0;
        }
        if (PtInRect(&ctx->btnRc[0], pt)) {
            CopyTextToClipboard(hwnd, ctx->plainTextReport);
            ctx->copiedFlash = true;
            SetTimer(hwnd, 9101, 1400, nullptr);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (PtInRect(&ctx->btnRc[1], pt) && !ctx->filePath.empty()) {
            std::wstring arg = L"/select,\"" + ctx->filePath + L"\"";
            ShellExecuteW(hwnd, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (PtInRect(&ctx->btnRc[2], pt)) {
            DestroyWindow(hwnd);
            return 0;
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (ctx->sbDragging) { ctx->sbDragging = false; ReleaseCapture(); }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        clampScroll();

        const auto pal = ui26::GetPalette(ctx->dark);
        HDC mem = CreateCompatibleDC(hdc);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ oldB = SelectObject(mem, bmp);
            auto* dib = static_cast<uint8_t*>(bits);
            const int stride = w * 4;

            const int heroH = S(72);
            const int footH = S(52);
            const int bodyTop = heroH;
            const int bodyBot = std::max(bodyTop, h - footH);

            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, h, pal.toolbarBg);
            SetBkMode(mem, TRANSPARENT);

            // Scrollable cards body
            HRGN clip = CreateRectRgn(0, bodyTop, w, bodyBot);
            SelectClipRgn(mem, clip);

            const int padX = S(16);
            const int rightPad = (ctx->maxScrollY > 0) ? S(22) : S(16);
            const int cardW = std::max(100, w - padX - rightPad);
            const int keyColW = std::min(S(210), cardW * 42 / 100);
            int y = bodyTop + S(12) - ctx->scrollY;

            for (const auto& sec : ctx->sections) {
                int cardH = S(32) + static_cast<int>(sec.rows.size()) * S(26) + S(8);
                if (y + cardH >= bodyTop && y <= bodyBot) {
                    ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(padX), static_cast<float>(y),
                                            static_cast<float>(cardW), static_cast<float>(cardH),
                                            static_cast<float>(S(10)), pal.popupBg);
                    ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(padX), static_cast<float>(y),
                                              static_cast<float>(cardW), static_cast<float>(cardH),
                                              static_cast<float>(S(10)), 1.0f, pal.divider);
                    ui26::FillRectSolid(dib, w, h, stride, padX + S(14), y + S(31), padX + cardW - S(14), y + S(32), pal.divider);

                    HFONT oldF = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));
                    SetTextColor(mem, ui26::ArgbToColorRef(pal.accentText));
                    RECT tr{ padX + S(14), y + S(4), padX + cardW - S(14), y + S(31) };
                    DrawTextW(mem, sec.title.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                    int ry = y + S(34);
                    for (size_t ri = 0; ri < sec.rows.size(); ++ri) {
                        const auto& row = sec.rows[ri];
                        if (ri % 2 == 1) {
                            ui26::FillRoundedRectAA(dib, w, h, stride,
                                                    static_cast<float>(padX + S(6)), static_cast<float>(ry),
                                                    static_cast<float>(cardW - S(12)), static_cast<float>(S(25)),
                                                    static_cast<float>(S(5)), (pal.controlFill & 0x00FFFFFFu) | 0x99000000u);
                        }
                        SelectObject(mem, ctx->fontReg);
                        SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
                        RECT kr{ padX + S(14), ry, padX + S(14) + keyColW, ry + S(26) };
                        DrawTextW(mem, row.key.c_str(), -1, &kr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                        int vx = padX + S(18) + keyColW;
                        if (row.hasSwatch) {
                            int sw = S(14);
                            ui26::FillRoundedRectAA(dib, w, h, stride,
                                                    static_cast<float>(vx), static_cast<float>(ry + (S(26) - sw) / 2),
                                                    static_cast<float>(sw), static_cast<float>(sw),
                                                    3.5f, 0xFF000000u | (row.swatchRgb & 0x00FFFFFFu));
                            ui26::StrokeRoundedRectAA(dib, w, h, stride,
                                                      static_cast<float>(vx), static_cast<float>(ry + (S(26) - sw) / 2),
                                                      static_cast<float>(sw), static_cast<float>(sw),
                                                      3.5f, 1.0f, pal.borderSubtle);
                            vx += sw + S(8);
                        }
                        SelectObject(mem, ctx->fontReg);
                        SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                        RECT vr{ vx, ry, padX + cardW - S(14), ry + S(26) };
                        DrawTextW(mem, row.val.c_str(), -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                        ry += S(26);
                    }
                    SelectObject(mem, oldF);
                }
                y += cardH + S(10);
            }
            SelectClipRgn(mem, nullptr);
            DeleteObject(clip);

            // Overlay thin scrollbar
            if (ctx->maxScrollY > 0) {
                int sbW = S(7);
                ctx->sbTrackRc_ = { w - sbW - S(5), bodyTop + S(6), w - S(5), bodyBot - S(6) };
                int trackH = std::max<int>(1, static_cast<int>(ctx->sbTrackRc_.bottom - ctx->sbTrackRc_.top));
                int viewH = std::max(1, bodyBot - bodyTop);
                int thumbH = std::clamp((trackH * viewH) / std::max(1, ctx->contentH), S(28), trackH);
                int thumbY = ctx->sbTrackRc_.top + static_cast<int>((static_cast<int64_t>(ctx->scrollY) * (trackH - thumbH)) / ctx->maxScrollY);
                ctx->sbThumbRc_ = { ctx->sbTrackRc_.left, thumbY, ctx->sbTrackRc_.right, thumbY + thumbH };
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(ctx->sbThumbRc_.left), static_cast<float>(ctx->sbThumbRc_.top),
                                        static_cast<float>(sbW), static_cast<float>(thumbH), sbW * 0.5f,
                                        ctx->sbDragging ? pal.accentText : pal.borderSubtle);
            }

            // Hero Header Bar
            ui26::FillRectSolid(dib, w, h, stride, 0, 0, w, heroH, pal.titleBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, heroH - 1, w, heroH, pal.divider);

            int titleX = S(16);
            if (ctx->hasHeroSwatch) {
                int box = S(40);
                int by = (heroH - box) / 2;
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(titleX), static_cast<float>(by),
                                        static_cast<float>(box), static_cast<float>(box), static_cast<float>(S(9)),
                                        0xFF000000u | (ctx->heroSwatchRgb & 0x00FFFFFFu));
                ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(titleX), static_cast<float>(by),
                                          static_cast<float>(box), static_cast<float>(box), static_cast<float>(S(9)),
                                          1.2f, pal.borderSubtle);
                ui26::DrawVectorIcon(dib, w, h, stride, ui26::IconId::TreePictures,
                                     titleX + box * 0.5f, by + box * 0.5f, static_cast<float>(S(18)),
                                     0xEEFFFFFFu, 0xFF000000u | ctx->heroSwatchRgb);
                titleX += box + S(12);
            }

            // Right-side format & size badges
            int badgeR = w - S(16);
            auto drawPill = [&](const std::wstring& txt, bool accent) {
                if (txt.empty()) return;
                HFONT oldF = static_cast<HFONT>(SelectObject(mem, ctx->fontBold));
                SIZE sz = DpiLayout::MeasureText(mem, ctx->fontBold, txt);
                int pw = static_cast<int>(sz.cx) + S(16);
                int ph = S(24);
                int px = badgeR - pw;
                int py = (heroH - ph) / 2;
                ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(px), static_cast<float>(py),
                                        static_cast<float>(pw), static_cast<float>(ph), static_cast<float>(S(6)),
                                        accent ? pal.accentSoft : pal.chipFill);
                ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(px), static_cast<float>(py),
                                          static_cast<float>(pw), static_cast<float>(ph), static_cast<float>(S(6)),
                                          1.0f, accent ? pal.accentTop : pal.chipBorder);
                SetTextColor(mem, ui26::ArgbToColorRef(accent ? pal.accentText : pal.textSecondary));
                RECT pr{ px, py, px + pw, py + ph };
                DrawTextW(mem, txt.c_str(), -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(mem, oldF);
                badgeR = px - S(6);
            };
            drawPill(ctx->heroSizeBadge, false);
            drawPill(ctx->heroFmtBadge, true);

            {
                HFONT oldF = static_cast<HFONT>(SelectObject(mem, ctx->fontTitle));
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textPrimary));
                RECT fnR{ titleX, S(12), std::max(titleX + 40, badgeR - S(8)), S(38) };
                DrawTextW(mem, ctx->heroFileName.c_str(), -1, &fnR, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(mem, ctx->fontReg);
                SetTextColor(mem, ui26::ArgbToColorRef(pal.textSecondary));
                RECT subR{ titleX, S(38), std::max(titleX + 40, badgeR - S(8)), S(60) };
                DrawTextW(mem, ctx->heroSubtitle.c_str(), -1, &subR, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(mem, oldF);
            }

            // Footer action bar
            ui26::FillRectSolid(dib, w, h, stride, 0, bodyBot, w, h, pal.statusBg);
            ui26::FillRectSolid(dib, w, h, stride, 0, bodyBot, w, bodyBot + 1, pal.divider);

            const int bh = S(30);
            const int by = bodyBot + (footH - bh) / 2;
            const int closeW = S(96), expW = S(168), copyW = S(140);
            ctx->btnRc[2] = { w - S(16) - closeW, by, w - S(16), by + bh };
            ctx->btnRc[1] = { S(16), by, S(16) + expW, by + bh };
            ctx->btnRc[0] = { ctx->btnRc[2].left - S(8) - copyW, by, ctx->btnRc[2].left - S(8), by + bh };

            const wchar_t* btnLabels[3] = {
                ctx->copiedFlash ? i18n::Tr(L"Скопировано ✓", L"Copied ✓") : i18n::Tr(L"Копировать всё", L"Copy All"),
                i18n::Tr(L"Показать в папке", L"Show in Folder"),
                i18n::Tr(L"Закрыть", L"Close")
            };
            for (int i = 0; i < 3; ++i) {
                const RECT& br = ctx->btnRc[i];
                bool primary = (i == 0);
                bool hov = (ctx->hoveredBtn == i);
                float rad = static_cast<float>(S(7));
                if (primary) {
                    ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(br.left), static_cast<float>(br.top),
                                            static_cast<float>(br.right - br.left), static_cast<float>(bh),
                                            rad, hov ? pal.accentHoverTop : pal.accentTop, hov ? pal.accentHoverBot : pal.accentBot);
                } else {
                    ui26::FillRoundedRectAA(dib, w, h, stride, static_cast<float>(br.left), static_cast<float>(br.top),
                                            static_cast<float>(br.right - br.left), static_cast<float>(bh),
                                            rad, hov ? pal.hoverFill : pal.controlFill);
                    ui26::StrokeRoundedRectAA(dib, w, h, stride, static_cast<float>(br.left), static_cast<float>(br.top),
                                              static_cast<float>(br.right - br.left), static_cast<float>(bh),
                                              rad, 1.0f, hov ? pal.accentTop : pal.borderSubtle);
                }
                HFONT oldF = static_cast<HFONT>(SelectObject(mem, primary ? ctx->fontBold : ctx->fontReg));
                SetTextColor(mem, ui26::ArgbToColorRef(primary ? 0xFF07131Eu : (hov ? pal.iconHover : pal.textPrimary)));
                RECT tr = br;
                DrawTextW(mem, btnLabels[i], -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                SelectObject(mem, oldF);
            }

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, oldB);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        ctx->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================================================================
// 2026 Studio Settings Dialog (preserves all IDC_SET_* IDs & INI behavior!)
// ============================================================================
struct SettingsCtx {
    AppSettings* settings = nullptr;
    const IniResolution* iniRes = nullptr;
    int initialTab = 0;
    ui26::StudioDialogTheme theme;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    RECT card1Rc{}, card2Rc{};

    HWND cbFitMode = nullptr;
    HWND cbAlphaMode = nullptr;
    HWND cbSortOrder = nullptr;
    HWND cbLanguage = nullptr;
    int fitIdx = 0;
    int alphaIdx = 0;
    int sortIdx = 0;
    int langIdx = 0;
    std::vector<std::wstring> fitItems;
    std::vector<std::wstring> alphaItems;
    std::vector<std::wstring> sortItems;
    std::vector<std::wstring> langItems;
    HWND edZoomStep = nullptr;
    HWND edUndoSteps = nullptr;
    HWND lblAssocStatus = nullptr;

    // 11 Studio custom-drawn checkbox states (aligned with IDC_SET_CENTER..IDC_SET_AUTOSTART)
    bool chkState[11]{};
    HWND chkHwnd[11]{};
};

enum SettingsCtrlIds {
    IDC_SET_FIT = 3001,
    IDC_SET_ALPHA,
    IDC_SET_SORT,
    IDC_SET_LANG,
    IDC_SET_ZOOMSTEP,
    IDC_SET_UNDOSTEPS,
    IDC_SET_CENTER,
    IDC_SET_RESAMPLE_FIT,
    IDC_SET_RESAMPLE_ZOOM,
    IDC_SET_AUTO_EXIF,
    IDC_SET_PLAY_ANIM,
    IDC_SET_WHEEL_BROWSE,
    IDC_SET_RECYCLE,
    IDC_SET_DARK,
    IDC_SET_RIGHT_MENU,
    IDC_SET_RESIDENT,
    IDC_SET_AUTOSTART,
    IDC_SET_REG_ASSOC,
    IDC_SET_UNREG_ASSOC,
    IDC_SET_WIN_DEFAULT_APPS,
    IDC_SET_ASSOC_STATUS
};

INT_PTR CALLBACK SettingsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<SettingsCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<SettingsCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        UINT dpi = DpiLayout::GetWindowDpi(dlg);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

        ctx->theme.Init(ctx->settings->darkMode);
        ctx->font = DpiLayout::CreateUiFont(dpi, 9, false);
        ctx->fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
        SendMessageW(dlg, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->font), FALSE);
        DpiLayout::SetImmersiveDarkMode(dlg, ctx->theme.dark);
        ui26::ApplyPixPeekWindowIcon(dlg);

        // Size dialog cleanly to 680 x 486 logical px
        int dlgW = S(680), dlgH = S(488);
        RECT wr{ 0, 0, dlgW, dlgH };
        AdjustWindowRectEx(&wr, static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                           static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        RECT pr{};
        HWND par = GetParent(dlg);
        if (par && GetWindowRect(par, &pr)) {
            SetWindowPos(dlg, nullptr, pr.left + (pr.right - pr.left - ww) / 2,
                         pr.top + (pr.bottom - pr.top - wh) / 2, ww, wh, SWP_NOZORDER);
        } else {
            SetWindowPos(dlg, nullptr, 0, 0, ww, wh, SWP_NOMOVE | SWP_NOZORDER);
        }

        ctx->card1Rc = { S(14), S(12), S(666), S(234) };
        ctx->card2Rc = { S(14), S(246), S(666), S(432) };

        HFONT f = ctx->font;
        auto addDrop = [&](const std::wstring& txt, int id, int x, int y, int w) {
            HWND b = AddCtrl(dlg, L"Button", txt.c_str(), BS_OWNERDRAW | WS_TABSTOP, x, y, w, 26, id, f);
            ui26::AttachStudioHover(b);
            return b;
        };

        ctx->fitItems = {
            i18n::Tr(L"Подогнать окно под фото (1:1)",         L"Fit window to image (1:1)"),
            i18n::Tr(L"Вписать в окно",                        L"Fit image to window"),
            i18n::Tr(L"Вписывать в окно только большие",       L"Fit only big images to window"),
            i18n::Tr(L"По ширине окна",                        L"Fit to window width"),
            i18n::Tr(L"По высоте окна",                        L"Fit to window height"),
            i18n::Tr(L"По меньшей стороне окна",               L"Fit to short side of window"),
            i18n::Tr(L"Вписать в экран (F)",                   L"Fit image to desktop (F)"),
            i18n::Tr(L"Вписывать в экран только большие",      L"Fit only big images to desktop"),
            i18n::Tr(L"По ширине экрана",                      L"Fit to desktop width"),
            i18n::Tr(L"По высоте экрана",                      L"Fit to desktop height"),
            i18n::Tr(L"По меньшей стороне экрана",             L"Fit to short side of desktop"),
            i18n::Tr(L"Не масштабировать",                     L"Do not scale")
        };
        ctx->fitIdx = std::clamp(static_cast<int>(ctx->settings->fitMode), 0, 11);
        AddCtrl(dlg, L"Static", i18n::Tr(L"Режим отображения:", L"Display fit mode:"), SS_LEFT, 28, 53, 195, 18, 0, f);
        ctx->cbFitMode = addDrop(ctx->fitItems[static_cast<size_t>(ctx->fitIdx)], IDC_SET_FIT, 228, 48, 422);

        ctx->alphaItems = {
            i18n::Tr(L"Шахматный фон",             L"Checkerboard background"),
            i18n::Tr(L"Цвет фона окна",            L"Blend with window background"),
            i18n::Tr(L"Игнорировать альфа-канал",  L"Ignore alpha channel")
        };
        ctx->alphaIdx = std::clamp(static_cast<int>(ctx->settings->alphaMode), 0, 2);
        AddCtrl(dlg, L"Static", i18n::Tr(L"Прозрачность:", L"Transparency:"), SS_LEFT, 28, 83, 195, 18, 0, f);
        ctx->cbAlphaMode = addDrop(ctx->alphaItems[static_cast<size_t>(ctx->alphaIdx)], IDC_SET_ALPHA, 228, 78, 422);

        ctx->sortItems = {
            i18n::Tr(L"По имени",        L"By Name"),
            i18n::Tr(L"Естественная",    L"Natural"),
            i18n::Tr(L"По дате",         L"By Date"),
            i18n::Tr(L"По дате EXIF",    L"By EXIF Date"),
            i18n::Tr(L"По размеру",      L"By Size"),
            i18n::Tr(L"По типу",         L"By Type"),
            i18n::Tr(L"Без сортировки",  L"Unsorted")
        };
        ctx->sortIdx = std::clamp(ctx->settings->sortOrder, 0, 6);
        AddCtrl(dlg, L"Static", i18n::Tr(L"Сортировка в папке:", L"Folder sort order:"), SS_LEFT, 28, 113, 195, 18, 0, f);
        ctx->cbSortOrder = addDrop(ctx->sortItems[static_cast<size_t>(ctx->sortIdx)], IDC_SET_SORT, 228, 108, 214);

        AddCtrl(dlg, L"Static", i18n::Tr(L"Шаг зума (%):", L"Zoom step (%):"), SS_LEFT, 460, 113, 120, 18, 0, f);
        ctx->edZoomStep = AddCtrl(dlg, L"Edit", std::to_wstring(ctx->settings->zoomStepPercent).c_str(),
                                  ES_NUMBER | ES_RIGHT | WS_TABSTOP, 598, 112, 48, 18, IDC_SET_ZOOMSTEP, f);
        ui26::AttachStudioInputFocus(ctx->edZoomStep);

        auto addChk = [&](int idx, int id, const wchar_t* txt, int x, int y, int w, bool initVal) {
            ctx->chkState[idx] = initVal;
            HWND b = AddCtrl(dlg, L"Button", txt, BS_OWNERDRAW | WS_TABSTOP, x, y, w, 22, id, f);
            ui26::AttachStudioHover(b);
            ctx->chkHwnd[idx] = b;
        };

        addChk(0, IDC_SET_CENTER,        i18n::Tr(L"Центрировать изображение",       L"Center image in window"),         28, 142, 290, ctx->settings->centerImage);
        addChk(1, IDC_SET_RESAMPLE_FIT,  i18n::Tr(L"Сглаживание при вписывании",     L"Smooth resampling on fit"),      344, 142, 306, ctx->settings->useResampleFit);
        addChk(2, IDC_SET_RESAMPLE_ZOOM, i18n::Tr(L"Сглаживание при увеличении",     L"Smooth resampling on zoom"),      28, 168, 290, ctx->settings->useResampleZoom);
        addChk(3, IDC_SET_AUTO_EXIF,     i18n::Tr(L"Автоповорот по EXIF",            L"Auto-rotate by EXIF"),           344, 168, 306, ctx->settings->autoRotateExif);
        addChk(4, IDC_SET_PLAY_ANIM,     i18n::Tr(L"Воспроизводить GIF/WebP/APNG",   L"Play GIF / WebP / APNG"),         28, 194, 290, ctx->settings->playAnimation);
        addChk(5, IDC_SET_WHEEL_BROWSE,  i18n::Tr(L"Колёсико листает файлы",         L"Mouse wheel browses files"),     344, 194, 306, ctx->settings->wheelBrowse);

        // Card 2: System, Interface & Associations
        addChk(6, IDC_SET_RECYCLE, i18n::Tr(L"Удалять в корзину", L"Delete to Recycle Bin"), 28,  284, 178, ctx->settings->delToRecycle);
        addChk(7, IDC_SET_DARK,    i18n::Tr(L"Тёмная тема",       L"Dark theme"),            210, 284, 134, ctx->settings->darkMode);

        ctx->langItems = { L"Русский", L"English" };
        ctx->langIdx = ctx->settings->englishUi ? 1 : 0;
        AddCtrl(dlg, L"Static", i18n::Tr(L"Язык:", L"Lang:"), SS_LEFT, 352, 286, 46, 18, 0, f);
        ctx->cbLanguage = addDrop(ctx->langItems[static_cast<size_t>(ctx->langIdx)], IDC_SET_LANG, 400, 281, 118);

        AddCtrl(dlg, L"Static", i18n::Tr(L"Отмен:", L"Undo:"), SS_LEFT, 534, 286, 54, 18, 0, f);
        ctx->edUndoSteps = AddCtrl(dlg, L"Edit", std::to_wstring(ctx->settings->undoSteps).c_str(),
                                   ES_NUMBER | ES_RIGHT | WS_TABSTOP, 598, 286, 48, 18, IDC_SET_UNDOSTEPS, f);
        ui26::AttachStudioInputFocus(ctx->edUndoSteps);

        addChk(8,  IDC_SET_RIGHT_MENU, i18n::Tr(L"ПКМ открывает контекстное меню",            L"Right-click opens context menu"),             28, 312, 620, ctx->settings->rightClickContextMenu);
        addChk(9,  IDC_SET_RESIDENT,   i18n::Tr(L"Держать процесс в фоне для быстрого запуска",L"Keep background process for instant launch"),  28, 338, 620, ctx->settings->residentMode);
        addChk(10, IDC_SET_AUTOSTART,  i18n::Tr(L"Запускать вместе с Windows",                L"Launch at Windows startup"),                  28, 364, 620, WinIntegration::IsAutostartEnabled());

        auto addBtn = [&](const wchar_t* txt, int id, int x, int y, int w, int h) {
            HWND b = AddCtrl(dlg, L"Button", txt, BS_OWNERDRAW | WS_TABSTOP, x, y, w, h, id, f);
            ui26::AttachStudioHover(b);
            return b;
        };
        addBtn(i18n::Tr(L"Зарегистрировать ассоциации", L"Register File Associations"), IDC_SET_REG_ASSOC,        28, 394, 238, 28);
        addBtn(i18n::Tr(L"Убрать ассоциации",           L"Remove Associations"),        IDC_SET_UNREG_ASSOC,     274, 394, 152, 28);
        addBtn(i18n::Tr(L"Приложения по умолчанию",     L"Windows Default Apps"),       IDC_SET_WIN_DEFAULT_APPS,434, 394, 216, 28);

        ctx->lblAssocStatus = AddCtrl(dlg, L"Static", L"", SS_LEFT | SS_PATHELLIPSIS, 16, 448, 434, 20, IDC_SET_ASSOC_STATUS, f);

        addBtn(i18n::Tr(L"Сохранить", L"Save"),   IDOK,     460, 444, 100, 30);
        addBtn(i18n::Tr(L"Отмена",    L"Cancel"), IDCANCEL, 566, 444, 100, 30);
        return TRUE;
    }

    case WM_ERASEBKGND:
        if (ctx) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            RECT rc{}; GetClientRect(dlg, &rc);
            FillRect(hdc, &rc, ctx->theme.bgBrush);
            return TRUE;
        }
        break;

    case WM_PAINT:
        if (ctx) {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(dlg, &ps);
            UINT dpi = DpiLayout::GetWindowDpi(dlg);
            ui26::DrawStudioCard(hdc, ctx->card1Rc.left, ctx->card1Rc.top,
                                 ctx->card1Rc.right - ctx->card1Rc.left, ctx->card1Rc.bottom - ctx->card1Rc.top,
                                 i18n::Tr(L"Просмотр и управление", L"Viewing & Controls"), ctx->theme.pal, ctx->fontBold, dpi);
            ui26::DrawStudioCard(hdc, ctx->card2Rc.left, ctx->card2Rc.top,
                                 ctx->card2Rc.right - ctx->card2Rc.left, ctx->card2Rc.bottom - ctx->card2Rc.top,
                                 i18n::Tr(L"Система, интерфейс и ассоциации", L"System, Interface & Associations"), ctx->theme.pal, ctx->fontBold, dpi);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->edZoomStep,  ctx->theme.pal, dpi, ctx->theme.pal.popupBg);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->edUndoSteps, ctx->theme.pal, dpi, ctx->theme.pal.popupBg);
            EndPaint(dlg, &ps);
            return TRUE;
        }
        break;

    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORBTN:
        if (ctx) {
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            bool onCard = (ctrl != ctx->lblAssocStatus);
            if (ctrl == ctx->lblAssocStatus && msg == WM_CTLCOLORSTATIC) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, ui26::ArgbToColorRef(ctx->theme.pal.textMuted));
                SetBkMode(hdc, TRANSPARENT);
                return reinterpret_cast<INT_PTR>(ctx->theme.bgBrush);
            }
            return ctx->theme.HandleCtlColor(msg, reinterpret_cast<HDC>(wParam), onCard);
        }
        break;

    case WM_DRAWITEM:
        if (ctx) {
            auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            if (dis->CtlID == IDC_SET_FIT || dis->CtlID == IDC_SET_ALPHA || dis->CtlID == IDC_SET_SORT || dis->CtlID == IDC_SET_LANG) {
                ui26::DrawStudioOwnerDropdown(dis, ctx->theme.pal, ctx->font, ctx->theme.pal.popupBg);
                return TRUE;
            }
            if (dis->CtlID >= IDC_SET_CENTER && dis->CtlID <= IDC_SET_AUTOSTART) {
                int idx = static_cast<int>(dis->CtlID - IDC_SET_CENTER);
                ui26::DrawStudioOwnerCheckbox(dis, ctx->theme.pal, ctx->chkState[idx], ctx->font, ctx->theme.pal.popupBg);
                return TRUE;
            }
            bool isPrimary = (dis->CtlID == IDOK);
            bool insideCard = (dis->CtlID == IDC_SET_REG_ASSOC || dis->CtlID == IDC_SET_UNREG_ASSOC || dis->CtlID == IDC_SET_WIN_DEFAULT_APPS);
            ui26::DrawStudioOwnerButton(dis, ctx->theme.pal, isPrimary, ctx->font, ctx->fontBold,
                                        insideCard ? ctx->theme.pal.popupBg : ctx->theme.pal.toolbarBg);
            return TRUE;
        }
        break;

    case WM_COMMAND:
        if (!ctx) break;
        {
            UINT id = LOWORD(wParam);
            if (id >= IDC_SET_CENTER && id <= IDC_SET_AUTOSTART) {
                int idx = static_cast<int>(id - IDC_SET_CENTER);
                ctx->chkState[idx] = !ctx->chkState[idx];
                InvalidateRect(ctx->chkHwnd[idx], nullptr, FALSE);
                return TRUE;
            }
            switch (id) {
            case IDC_SET_FIT:   ui26::ShowStudioSelectPopup(dlg, ctx->cbFitMode,   ctx->fitItems,   ctx->fitIdx,   ctx->theme.dark); return TRUE;
            case IDC_SET_ALPHA: ui26::ShowStudioSelectPopup(dlg, ctx->cbAlphaMode, ctx->alphaItems, ctx->alphaIdx, ctx->theme.dark); return TRUE;
            case IDC_SET_SORT:  ui26::ShowStudioSelectPopup(dlg, ctx->cbSortOrder, ctx->sortItems,  ctx->sortIdx,  ctx->theme.dark); return TRUE;
            case IDC_SET_LANG:  ui26::ShowStudioSelectPopup(dlg, ctx->cbLanguage,  ctx->langItems,  ctx->langIdx,  ctx->theme.dark); return TRUE;
            case IDC_SET_REG_ASSOC: {
                bool ok = WinIntegration::RegisterFileAssociations(
                    WinIntegration::DefaultSupportedExtensions(), GetExePath());
                SetWindowTextW(ctx->lblAssocStatus,
                               ok ? i18n::Tr(L"Ассоциации файлов зарегистрированы.", L"File associations registered.")
                                  : i18n::Tr(L"Не удалось записать ассоциации.",     L"Failed to write registry associations."));
                return TRUE;
            }
            case IDC_SET_UNREG_ASSOC:
                WinIntegration::UnregisterFileAssociations(WinIntegration::DefaultSupportedExtensions());
                SetWindowTextW(ctx->lblAssocStatus, i18n::Tr(L"Ассоциации файлов удалены.", L"File associations removed."));
                return TRUE;
            case IDC_SET_WIN_DEFAULT_APPS:
                WinIntegration::OpenWindowsDefaultAppsSettings();
                return TRUE;
            case IDOK: {
                ctx->settings->fitMode = static_cast<FitMode>(std::clamp(ctx->fitIdx, 0, 11));
                ctx->settings->alphaMode = static_cast<AlphaMode>(std::clamp(ctx->alphaIdx, 0, 2));
                ctx->settings->sortOrder = std::clamp(ctx->sortIdx, 0, 6);
                ctx->settings->englishUi = (ctx->langIdx == 1);
                try {
                    int z = std::stoi(GetCtrlText(ctx->edZoomStep));
                    ctx->settings->zoomStepPercent = std::clamp(z, 1, 200);
                } catch (...) {}
                try {
                    int u = std::stoi(GetCtrlText(ctx->edUndoSteps));
                    ctx->settings->undoSteps = std::clamp(u, 1, 100);
                } catch (...) {}

                ctx->settings->centerImage           = ctx->chkState[0];
                ctx->settings->useResampleFit        = ctx->chkState[1];
                ctx->settings->useResampleZoom       = ctx->chkState[2];
                ctx->settings->autoRotateExif        = ctx->chkState[3];
                ctx->settings->playAnimation         = ctx->chkState[4];
                ctx->settings->wheelBrowse           = ctx->chkState[5];
                ctx->settings->delToRecycle          = ctx->chkState[6];
                ctx->settings->darkMode              = ctx->chkState[7];
                ctx->settings->rightClickContextMenu = ctx->chkState[8];
                ctx->settings->residentMode          = ctx->chkState[9];
                WinIntegration::SetAutostartEnabled(ctx->chkState[10], GetExePath());

                EndDialog(dlg, IDOK);
                return TRUE;
            }
            case IDCANCEL:
                EndDialog(dlg, IDCANCEL);
                return TRUE;
            }
        }
        break;

    case WM_DESTROY:
        if (ctx) {
            if (ctx->font) { DeleteObject(ctx->font); ctx->font = nullptr; }
            if (ctx->fontBold) { DeleteObject(ctx->fontBold); ctx->fontBold = nullptr; }
            ctx->theme.Destroy();
        }
        break;
    }
    return FALSE;
}

// ============================================================================
// 2026 Studio Read-Only Text Dialog (HEX viewer, Hotkeys, About)
// ============================================================================
struct ReadOnlyTextCtx {
    std::wstring text;
    bool monospace = false;
    bool dark = true;
    bool showLicensesBtn = false;
    ui26::StudioDialogTheme theme;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    HWND ed = nullptr;
};

static std::wstring LoadEmbeddedNoticesText() {
    HMODULE self = GetModuleHandleW(nullptr);
    if (HRSRC hr = FindResourceW(self, MAKEINTRESOURCEW(5010), RT_RCDATA)) {
        DWORD sz = SizeofResource(self, hr);
        if (sz > 0) {
            if (HGLOBAL hg = LoadResource(self, hr)) {
                if (const char* raw = static_cast<const char*>(LockResource(hg))) {
                    std::wstring w = Utf8ToWide(std::string(raw, sz));
                    std::wstring crlf;
                    crlf.reserve(w.size() + 256);
                    for (size_t i = 0; i < w.size(); ++i) {
                        if (w[i] == L'\n' && (i == 0 || w[i - 1] != L'\r')) crlf += L'\r';
                        crlf += w[i];
                    }
                    return crlf;
                }
            }
        }
    }
    // Fallback: try reading THIRD_PARTY_NOTICES.txt next to exe
    std::vector<uint8_t> bytes;
    if (ReadWholeFile(JoinPath(GetExeDirectory(), L"THIRD_PARTY_NOTICES.txt"), bytes) && !bytes.empty()) {
        std::wstring w = Utf8ToWide(std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        std::wstring crlf;
        for (size_t i = 0; i < w.size(); ++i) {
            if (w[i] == L'\n' && (i == 0 || w[i - 1] != L'\r')) crlf += L'\r';
            crlf += w[i];
        }
        return crlf;
    }
    return i18n::Tr(
        L"PixPeek — MIT License.\r\nПодробности см. в файле THIRD_PARTY_NOTICES.txt.",
        L"PixPeek — MIT License.\r\nSee THIRD_PARTY_NOTICES.txt for third-party notices.");
}

INT_PTR CALLBACK ReadOnlyTextDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam);

static void ShowLicensesDialog(HWND parent, bool darkMode) {
    ReadOnlyTextCtx ctx;
    ctx.text = LoadEmbeddedNoticesText();
    ctx.monospace = true;
    ctx.dark = darkMode;
    MemDlgTemplate tpl;
    tpl.Build(370, 240, i18n::Tr(L"Лицензии — PixPeek", L"Licenses — PixPeek"));
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                            ReadOnlyTextDlgProc, reinterpret_cast<LPARAM>(&ctx));
}

INT_PTR CALLBACK ReadOnlyTextDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ReadOnlyTextCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<ReadOnlyTextCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        UINT dpi = DpiLayout::GetWindowDpi(dlg);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

        ctx->theme.Init(ctx->dark);
        ctx->font = ctx->monospace
            ? CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                          FIXED_PITCH | FF_MODERN, L"Consolas")
            : DpiLayout::CreateUiFont(dpi, 9, false);
        ctx->fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
        DpiLayout::SetImmersiveDarkMode(dlg, ctx->dark);
        ui26::ApplyPixPeekWindowIcon(dlg);

        int dlgW = S(620), dlgH = S(420);
        RECT wr{ 0, 0, dlgW, dlgH };
        AdjustWindowRectEx(&wr, static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                           static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        RECT pr{};
        HWND par = GetParent(dlg);
        if (par && GetWindowRect(par, &pr)) {
            SetWindowPos(dlg, nullptr, pr.left + (pr.right - pr.left - ww) / 2,
                         pr.top + (pr.bottom - pr.top - wh) / 2, ww, wh, SWP_NOZORDER);
        }

        ctx->ed = AddCtrl(dlg, L"Edit", ctx->text.c_str(),
                          ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_HSCROLL,
                          18, 18, 584, 344, 4001, ctx->font);
        ui26::ApplyChildExplorerTheme(ctx->ed, ctx->dark);
        ui26::AttachStudioInputFocus(ctx->ed);

        if (ctx->showLicensesBtn) {
            HWND bLic = AddCtrl(dlg, L"Button", i18n::Tr(L"Лицензии...", L"Licenses..."), BS_OWNERDRAW | WS_TABSTOP, 14, 378, 128, 30, 4003, ctx->font);
            ui26::AttachStudioHover(bLic);
        }
        HWND bCopy = AddCtrl(dlg, L"Button", i18n::Tr(L"Копировать текст", L"Copy Text"), BS_OWNERDRAW | WS_TABSTOP, 356, 378, 146, 30, 4002, ctx->font);
        HWND bClose = AddCtrl(dlg, L"Button", i18n::Tr(L"Закрыть", L"Close"), BS_OWNERDRAW | WS_TABSTOP, 510, 378, 96, 30, IDCANCEL, ctx->font);
        ui26::AttachStudioHover(bCopy);
        ui26::AttachStudioHover(bClose);
        return TRUE;
    }
    case WM_ERASEBKGND:
        if (ctx) {
            RECT rc{}; GetClientRect(dlg, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, ctx->theme.bgBrush);
            return TRUE;
        }
        break;
    case WM_PAINT:
        if (ctx) {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(dlg, &ps);
            UINT dpi = DpiLayout::GetWindowDpi(dlg);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->ed, ctx->theme.pal, dpi, ctx->theme.pal.toolbarBg);
            EndPaint(dlg, &ps);
            return TRUE;
        }
        break;
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        if (ctx) {
            // Read-only Edit triggers WM_CTLCOLORSTATIC!
            HDC hdc = reinterpret_cast<HDC>(wParam);
            if (reinterpret_cast<HWND>(lParam) == ctx->ed) {
                SetTextColor(hdc, ui26::ArgbToColorRef(ctx->theme.pal.textPrimary));
                SetBkColor(hdc, ui26::ArgbToColorRef(ctx->theme.pal.chipFill));
                return reinterpret_cast<INT_PTR>(ctx->theme.inputBrush);
            }
            return ctx->theme.HandleCtlColor(msg, hdc, false);
        }
        break;
    case WM_DRAWITEM:
        if (ctx) {
            auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            ui26::DrawStudioOwnerButton(dis, ctx->theme.pal, dis->CtlID == 4002, ctx->font, ctx->fontBold, ctx->theme.pal.toolbarBg);
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wParam) == 4003 && ctx) {
            ShowLicensesDialog(dlg, ctx->dark);
            return TRUE;
        }
        if (LOWORD(wParam) == 4002 && ctx) {
            CopyTextToClipboard(dlg, ctx->text);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL || LOWORD(wParam) == IDOK) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (ctx) {
            if (ctx->font) DeleteObject(ctx->font);
            if (ctx->fontBold) DeleteObject(ctx->fontBold);
            ctx->theme.Destroy();
        }
        break;
    }
    return FALSE;
}

// ============================================================================
// 2026 Studio Text Input Dialog
// ============================================================================
struct InputPromptCtx {
    std::wstring label;
    std::wstring value;
    bool multiline = false;
    bool dark = true;
    std::function<void(const std::wstring&)> onLive;
    ui26::StudioDialogTheme theme;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    HWND ed = nullptr;
};

INT_PTR CALLBACK InputPromptDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<InputPromptCtx*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<InputPromptCtx*>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        UINT dpi = DpiLayout::GetWindowDpi(dlg);
        auto S = [&](int v) { return DpiLayout::Scale(v, dpi); };

        ctx->theme.Init(ctx->dark);
        ctx->font = DpiLayout::CreateUiFont(dpi, 9, false);
        ctx->fontBold = DpiLayout::CreateUiFont(dpi, 9, true);
        DpiLayout::SetImmersiveDarkMode(dlg, ctx->dark);
        ui26::ApplyPixPeekWindowIcon(dlg);

        int dlgW = S(460), dlgH = S(ctx->multiline ? 210 : 126);
        RECT wr{ 0, 0, dlgW, dlgH };
        AdjustWindowRectEx(&wr, static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                           static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        RECT pr{};
        HWND par = GetParent(dlg);
        if (par && GetWindowRect(par, &pr)) {
            SetWindowPos(dlg, nullptr, pr.left + (pr.right - pr.left - ww) / 2,
                         pr.top + (pr.bottom - pr.top - wh) / 2, ww, wh, SWP_NOZORDER);
        }

        AddCtrl(dlg, L"Static", ctx->label.c_str(), SS_LEFT, 16, 14, 428, 20, 0, ctx->font);
        if (ctx->multiline) {
            std::wstring crlf;
            for (wchar_t ch : ctx->value) { if (ch == L'\n') crlf += L'\r'; crlf += ch; }
            ctx->ed = AddCtrl(dlg, L"Edit", crlf.c_str(),
                              ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
                              20, 42, 420, 106, 4101, ctx->font);
            ui26::ApplyChildExplorerTheme(ctx->ed, ctx->dark);
            ui26::AttachStudioInputFocus(ctx->ed);
            HWND bOk = AddCtrl(dlg, L"Button", i18n::Tr(L"ОК", L"OK"), BS_OWNERDRAW | WS_TABSTOP, 252, 166, 92, 30, IDOK, ctx->font);
            HWND bCn = AddCtrl(dlg, L"Button", i18n::Tr(L"Отмена", L"Cancel"), BS_OWNERDRAW | WS_TABSTOP, 352, 166, 92, 30, IDCANCEL, ctx->font);
            ui26::AttachStudioHover(bOk); ui26::AttachStudioHover(bCn);
        } else {
            ctx->ed = AddCtrl(dlg, L"Edit", ctx->value.c_str(),
                              ES_AUTOHSCROLL | WS_TABSTOP, 20, 44, 420, 18, 4101, ctx->font);
            ui26::AttachStudioInputFocus(ctx->ed);
            HWND bOk = AddCtrl(dlg, L"Button", i18n::Tr(L"ОК", L"OK"), BS_OWNERDRAW | WS_TABSTOP, 252, 82, 92, 30, IDOK, ctx->font);
            HWND bCn = AddCtrl(dlg, L"Button", i18n::Tr(L"Отмена", L"Cancel"), BS_OWNERDRAW | WS_TABSTOP, 352, 82, 92, 30, IDCANCEL, ctx->font);
            ui26::AttachStudioHover(bOk); ui26::AttachStudioHover(bCn);
        }
        SetFocus(ctx->ed);
        SendMessageW(ctx->ed, EM_SETSEL, 0, -1);
        return FALSE;
    }
    case WM_ERASEBKGND:
        if (ctx) {
            RECT rc{}; GetClientRect(dlg, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, ctx->theme.bgBrush);
            return TRUE;
        }
        break;
    case WM_PAINT:
        if (ctx) {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(dlg, &ps);
            UINT dpi = DpiLayout::GetWindowDpi(dlg);
            ui26::DrawStudioControlFrame(hdc, dlg, ctx->ed, ctx->theme.pal, dpi, ctx->theme.pal.toolbarBg);
            EndPaint(dlg, &ps);
            return TRUE;
        }
        break;
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        if (ctx) return ctx->theme.HandleCtlColor(msg, reinterpret_cast<HDC>(wParam), false);
        break;
    case WM_DRAWITEM:
        if (ctx) {
            auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            ui26::DrawStudioOwnerButton(dis, ctx->theme.pal, dis->CtlID == IDOK, ctx->font, ctx->fontBold, ctx->theme.pal.toolbarBg);
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wParam) == 4101 && HIWORD(wParam) == EN_CHANGE && ctx && ctx->onLive) {
            std::wstring raw = GetCtrlText(ctx->ed);
            std::wstring clean;
            for (wchar_t ch : raw) if (ch != L'\r') clean += ch;
            ctx->onLive(clean);
            return TRUE;
        }
        if (LOWORD(wParam) == IDOK && ctx) {
            std::wstring raw = GetCtrlText(ctx->ed);
            ctx->value.clear();
            for (wchar_t ch : raw) if (ch != L'\r') ctx->value += ch;
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (ctx) {
            if (ctx->font) DeleteObject(ctx->font);
            if (ctx->fontBold) DeleteObject(ctx->fontBold);
            ctx->theme.Destroy();
        }
        break;
    }
    return FALSE;
}

} // namespace

bool ShowSettingsDialog(HWND parent, AppSettings& inOutSettings, const IniResolution& iniRes, int initialTab) {
    SettingsCtx ctx;
    ctx.settings = &inOutSettings;
    ctx.iniRes = &iniRes;
    ctx.initialTab = initialTab;

    MemDlgTemplate tpl;
    tpl.Build(440, 290, i18n::Tr(L"Настройки — PixPeek", L"Settings — PixPeek"));
    INT_PTR rc = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                                         SettingsDlgProc, reinterpret_cast<LPARAM>(&ctx));
    return rc == IDOK;
}

void ShowImageInfoDialog(HWND parent, const std::wstring& filePath,
                         const ImageBuffer& img, const ImageMetadata& meta,
                         bool darkMode, const AnimatedSequence* seq) {
    ImageInfoCtx ctx;
    ctx.dark = darkMode;
    ctx.filePath = filePath;
    ctx.heroFileName = filePath.empty() ? i18n::Tr(L"Без имени", L"Untitled") : GetFileName(filePath);

    std::wstring fmtStr = !meta.formatDesc.empty() ? meta.formatDesc : img.formatName;
    if (fmtStr.empty()) fmtStr = i18n::Tr(L"Изображение", L"Image");
    ctx.heroFmtBadge = fmtStr;

    double mp = (static_cast<double>(img.width) * img.height) / 1e6;
    wchar_t subBuf[160]{};
    swprintf_s(subBuf, i18n::Tr(L"%u × %u px  ·  %.2f Мп  ·  %s", L"%u × %u px  ·  %.2f MP  ·  %s"),
               img.width, img.height, mp, FormatAspectRatio(img.width, img.height).c_str());
    ctx.heroSubtitle = subBuf;

    // 1. File & Disk metadata
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    bool hasFad = !filePath.empty() && GetFileAttributesExW(filePath.c_str(), GetFileExInfoStandard, &fad);
    uint64_t diskSize = meta.fileSize;
    if (hasFad && diskSize == 0) {
        diskSize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    }
    if (diskSize > 0) {
        wchar_t sb[48]{};
        if (diskSize >= 1024ull * 1024ull) swprintf_s(sb, i18n::Tr(L"%.2f МБ", L"%.2f MB"), diskSize / (1024.0 * 1024.0));
        else swprintf_s(sb, i18n::Tr(L"%.1f КБ", L"%.1f KB"), diskSize / 1024.0);
        ctx.heroSizeBadge = sb;
    }

    InfoSection secFile{ i18n::Tr(L"Файл и диск", L"File & Disk"), {} };
    secFile.rows.push_back({ i18n::Tr(L"Имя файла", L"File Name"), ctx.heroFileName });
    if (!filePath.empty()) {
        secFile.rows.push_back({ i18n::Tr(L"Папка", L"Folder"), GetDirectoryName(filePath) });
        secFile.rows.push_back({ i18n::Tr(L"Полный путь", L"Full Path"), filePath });
        std::wstring ext = GetExtensionLower(filePath);
        if (!ext.empty()) {
            std::wstring up = ext;
            for (auto& c : up) c = static_cast<wchar_t>(towupper(c));
            secFile.rows.push_back({ i18n::Tr(L"Расширение", L"Extension"), L"." + up });
        }
    }
    if (diskSize > 0) secFile.rows.push_back({ i18n::Tr(L"Размер на диске", L"Disk Size"), FormatBytesPretty(diskSize) });
    if (hasFad) {
        secFile.rows.push_back({ i18n::Tr(L"Создан", L"Created"), FormatFileTimeLocal(fad.ftCreationTime) });
        secFile.rows.push_back({ i18n::Tr(L"Изменён", L"Modified"), FormatFileTimeLocal(fad.ftLastWriteTime) });
        secFile.rows.push_back({ i18n::Tr(L"Открыт", L"Accessed"), FormatFileTimeLocal(fad.ftLastAccessTime) });
        std::wstring attrs;
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_READONLY) attrs += i18n::Tr(L"Только чтение, ", L"Read-Only, ");
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)   attrs += i18n::Tr(L"Скрытый, ",       L"Hidden, ");
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM)   attrs += i18n::Tr(L"Системный, ",     L"System, ");
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_ARCHIVE)  attrs += i18n::Tr(L"Архивный, ",      L"Archive, ");
        if (attrs.size() >= 2) attrs.resize(attrs.size() - 2);
        else attrs = i18n::Tr(L"Обычный", L"Normal");
        secFile.rows.push_back({ i18n::Tr(L"Атрибуты", L"Attributes"), attrs });
    }
    ctx.sections.push_back(std::move(secFile));

    // 2. Image technical details
    InfoSection secImg{ i18n::Tr(L"Параметры изображения", L"Image Properties"), {} };
    secImg.rows.push_back({ i18n::Tr(L"Формат / кодек", L"Format / Codec"), fmtStr });
    secImg.rows.push_back({ i18n::Tr(L"Разрешение", L"Dimensions"), std::to_wstring(img.width) + L" × " + std::to_wstring(img.height) + L" px" });
    {
        wchar_t b[64]{};
        swprintf_s(b, i18n::Tr(L"%.2f Мп (%llu пикселей)", L"%.2f MP (%llu pixels)"), mp, static_cast<unsigned long long>(img.width) * img.height);
        secImg.rows.push_back({ i18n::Tr(L"Мегапиксели", L"Megapixels"), b });
    }
    secImg.rows.push_back({ i18n::Tr(L"Соотношение сторон", L"Aspect Ratio"), FormatAspectRatio(img.width, img.height) });
    secImg.rows.push_back({ i18n::Tr(L"Глубина цвета", L"Bit Depth"), std::to_wstring(img.bpp) + i18n::Tr(L" бит", L" bit") });

    double dpiX = (meta.dpiX > 1.0) ? meta.dpiX : 96.0;
    double dpiY = (meta.dpiY > 1.0) ? meta.dpiY : 96.0;
    {
        wchar_t b[96]{};
        double cmW = (img.width / dpiX) * 2.54;
        double cmH = (img.height / dpiY) * 2.54;
        double inW = img.width / dpiX;
        double inH = img.height / dpiY;
        swprintf_s(b, L"%.0f × %.0f DPI", dpiX, dpiY);
        secImg.rows.push_back({ i18n::Tr(L"Разрешение печати", L"Print DPI"), b });
        swprintf_s(b, i18n::Tr(L"%.1f × %.1f см  (%.1f × %.1f дюйм.)", L"%.1f × %.1f cm  (%.1f × %.1f in)"), cmW, cmH, inW, inH);
        secImg.rows.push_back({ i18n::Tr(L"Размер печати", L"Print Size"), b });
    }
    uint64_t ramBytes = img.buffer.Size();
    secImg.rows.push_back({ i18n::Tr(L"В памяти (BGRA)", L"Memory (BGRA)"), FormatBytesPretty(ramBytes) });
    if (diskSize > 0 && ramBytes > 0) {
        wchar_t b[64]{};
        double ratio = static_cast<double>(ramBytes) / static_cast<double>(diskSize);
        swprintf_s(b, i18n::Tr(L"%.1f : 1  (%.1f%% от несжатого)", L"%.1f : 1  (%.1f%% of raw)"), ratio, (diskSize * 100.0) / ramBytes);
        secImg.rows.push_back({ i18n::Tr(L"Сжатие", L"Compression"), b });
    }
    if (seq) {
        if (seq->isAnimated && seq->frames.size() > 1) {
            uint64_t totalMs = 0;
            for (uint32_t d : seq->delaysMs) totalMs += (d > 0 ? d : 100);
            wchar_t b[64]{};
            swprintf_s(b, i18n::Tr(L"%zu кадров (%.2f с)", L"%zu frames (%.2f s)"), seq->frames.size(), totalMs / 1000.0);
            secImg.rows.push_back({ i18n::Tr(L"Анимация", L"Animation"), b });
        } else if (seq->totalPages > 1) {
            secImg.rows.push_back({ i18n::Tr(L"Страниц", L"Pages"), std::to_wstring(seq->totalPages) + i18n::Tr(L" (активна ", L" (active ") + std::to_wstring(seq->activePage + 1) + L")" });
        }
    }
    ctx.sections.push_back(std::move(secImg));

    // 3. Pixel & Color Statistics
    ImagePixelStats pstat = ComputeFastPixelStats(img);
    if (pstat.valid) {
        ctx.hasHeroSwatch = true;
        ctx.heroSwatchRgb = (static_cast<uint32_t>(pstat.avgR) << 16) |
                            (static_cast<uint32_t>(pstat.avgG) << 8) | pstat.avgB;

        InfoSection secCol{ i18n::Tr(L"Цвет и статистика", L"Color & Statistics"), {} };
        wchar_t hexBuf[64]{};
        swprintf_s(hexBuf, L"#%02X%02X%02X  ·  RGB(%u, %u, %u)",
                   pstat.avgR, pstat.avgG, pstat.avgB, pstat.avgR, pstat.avgG, pstat.avgB);
        secCol.rows.push_back({ i18n::Tr(L"Средний цвет", L"Average Color"), hexBuf, true, ctx.heroSwatchRgb });

        wchar_t lumBuf[64]{};
        swprintf_s(lumBuf, L"%.1f / 255  (%.1f%%)", pstat.avgLuma, (pstat.avgLuma * 100.0) / 255.0);
        secCol.rows.push_back({ i18n::Tr(L"Средняя яркость", L"Average Brightness"), lumBuf });

        wchar_t conBuf[64]{};
        swprintf_s(conBuf, i18n::Tr(L"%.1f  (σ яркости)", L"%.1f  (luma σ)"), pstat.contrastLuma);
        secCol.rows.push_back({ i18n::Tr(L"Контрастность", L"Contrast"), conBuf });

        wchar_t rngBuf[80]{};
        swprintf_s(rngBuf, L"R: %u..%u   G: %u..%u   B: %u..%u",
                   pstat.minR, pstat.maxR, pstat.minG, pstat.maxG, pstat.minB, pstat.maxB);
        secCol.rows.push_back({ i18n::Tr(L"Диапазон каналов", L"Channel Range"), rngBuf });

        if (pstat.hasRealAlpha) {
            wchar_t ab[64]{};
            swprintf_s(ab, i18n::Tr(L"Есть (%.1f%% прозрачных)", L"Active (%.1f%% transparent)"), pstat.transparentPct);
            secCol.rows.push_back({ i18n::Tr(L"Альфа-канал", L"Alpha Channel"), ab });
        } else {
            secCol.rows.push_back({ i18n::Tr(L"Альфа-канал", L"Alpha Channel"),
                                    img.hasAlpha ? i18n::Tr(L"Есть (непрозрачное)", L"Present (opaque)")
                                                 : i18n::Tr(L"Нет", L"None") });
        }
        ctx.sections.push_back(std::move(secCol));
    }

    // 4. Exhaustive EXIF / Camera / Optics / GPS
    ParsedExifDetails ex;
    ExtractExifFromFile(filePath, ex);
    if (ex.make.empty()) ex.make = meta.cameraMake;
    if (ex.model.empty()) ex.model = meta.cameraModel;
    if (ex.dateOriginal.empty()) ex.dateOriginal = meta.dateTaken;
    if (ex.iso.empty() && !meta.isoSpeed.empty()) ex.iso = meta.isoSpeed;
    if (ex.orientation == 0 && meta.orientation > 0) ex.orientation = meta.orientation;
    if (ex.userComment.empty()) ex.userComment = meta.comment;

    InfoSection secExif{ i18n::Tr(L"EXIF — камера и съёмка", L"EXIF — Camera & Metadata"), {} };
    auto addIf = [&](const wchar_t* k, const std::wstring& v) {
        if (!v.empty()) secExif.rows.push_back({ k, v });
    };
    addIf(i18n::Tr(L"Производитель",        L"Camera Make"),      ex.make);
    addIf(i18n::Tr(L"Модель камеры",        L"Camera Model"),     ex.model);
    addIf(i18n::Tr(L"Объектив",             L"Lens"),             ex.lens);
    addIf(i18n::Tr(L"Дата съёмки",          L"Date Taken"),       ex.dateOriginal);
    addIf(i18n::Tr(L"Дата оцифровки",       L"Date Digitized"),   ex.dateDigitized);
    addIf(i18n::Tr(L"Дата в EXIF",          L"EXIF Modify Date"), ex.dateModify);
    addIf(i18n::Tr(L"Выдержка",             L"Exposure Time"),    ex.exposureTime);
    addIf(i18n::Tr(L"Диафрагма",            L"Aperture"),         ex.fNumber);
    addIf(i18n::Tr(L"ISO",                  L"ISO"),              ex.iso);
    addIf(i18n::Tr(L"Фокусное расстояние",  L"Focal Length"),     ex.focalLength);
    addIf(i18n::Tr(L"Фокусное (35 мм экв.)",L"35mm Equivalent"),  ex.focal35mm);
    addIf(i18n::Tr(L"Экспокоррекция",       L"Exposure Bias"),    ex.exposureBias);
    addIf(i18n::Tr(L"Программа экспозиции", L"Exposure Program"), ex.exposureProg);
    addIf(i18n::Tr(L"Режим замера",         L"Metering Mode"),    ex.meteringMode);
    addIf(i18n::Tr(L"Баланс белого",        L"White Balance"),    ex.whiteBalance);
    addIf(i18n::Tr(L"Вспышка",              L"Flash"),            ex.flash);
    addIf(i18n::Tr(L"Тип сцены",            L"Scene Type"),       ex.sceneType);
    addIf(i18n::Tr(L"Цветовое пространство",L"Color Space"),      ex.colorSpace);
    if (ex.orientation > 0) secExif.rows.push_back({ i18n::Tr(L"Ориентация EXIF", L"Orientation"), OrientationText(ex.orientation) });
    addIf(i18n::Tr(L"Редактор / ПО",        L"Software"),         ex.software);
    addIf(i18n::Tr(L"Автор",                L"Artist"),           ex.artist);
    addIf(i18n::Tr(L"Копирайт",             L"Copyright"),        ex.copyrightStr);
    addIf(i18n::Tr(L"Описание",             L"Description"),      ex.desc);
    addIf(i18n::Tr(L"Комментарий",          L"Comment"),          ex.userComment);
    addIf(i18n::Tr(L"GPS координаты",       L"GPS Coordinates"),  ex.gpsCoords);
    addIf(i18n::Tr(L"GPS высота",           L"GPS Altitude"),     ex.gpsAlt);

    if (secExif.rows.empty()) {
        secExif.rows.push_back({ L"EXIF", i18n::Tr(L"Отсутствует", L"None") });
    }
    ctx.sections.push_back(std::move(secExif));

    // Build full plain-text clipboard report
    for (const auto& s : ctx.sections) {
        ctx.plainTextReport += L"=== " + s.title + L" ===\r\n";
        for (const auto& r : s.rows) {
            ctx.plainTextReport += r.key + L": " + r.val + L"\r\n";
        }
        ctx.plainTextReport += L"\r\n";
    }

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ImageInfoWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PixPeekImageInfoDlg";
        RegisterClassExW(&wc);
        reg = true;
    }

    UINT dpi = DpiLayout::GetWindowDpi(parent);
    ctx.fontReg   = DpiLayout::CreateUiFont(dpi, 9, false);
    ctx.fontBold  = DpiLayout::CreateUiFont(dpi, 9, true);
    ctx.fontTitle = DpiLayout::CreateUiFont(dpi, 12, true);
    ctx.fontSmall = DpiLayout::CreateUiFont(dpi, 8, false);

    int w = DpiLayout::Scale(650, dpi), h = DpiLayout::Scale(580, dpi);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    RECT pr{};
    if (parent && GetWindowRect(parent, &pr)) {
        x = pr.left + (pr.right - pr.left - w) / 2;
        y = pr.top + (pr.bottom - pr.top - h) / 2;
    }

    if (parent) EnableWindow(parent, FALSE);
    HWND hw = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"PixPeekImageInfoDlg",
        i18n::Tr(L"Свойства и EXIF — PixPeek", L"Properties & EXIF — PixPeek"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_VISIBLE,
        x, y, w, h, parent, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (hw) {
        DpiLayout::SetImmersiveDarkMode(hw, darkMode);
        ui26::ApplyPixPeekWindowIcon(hw);
        SetForegroundWindow(hw);
        MSG msg{};
        while (!ctx.done && IsWindow(hw) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (parent) {
        EnableWindow(parent, TRUE);
        SetForegroundWindow(parent);
    }
    DeleteObject(ctx.fontReg);
    DeleteObject(ctx.fontBold);
    DeleteObject(ctx.fontTitle);
    DeleteObject(ctx.fontSmall);
}

void ShowHexViewerDialog(HWND parent, const std::wstring& filePath, bool darkMode) {
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(filePath, bytes)) return;
    size_t limit = std::min<size_t>(bytes.size(), 32 * 1024);

    std::wstring dump;
    dump.reserve(limit * 4);
    wchar_t line[128]{};
    for (size_t off = 0; off < limit; off += 16) {
        std::wstring hex, ascii;
        for (size_t i = 0; i < 16; ++i) {
            if (off + i < limit) {
                uint8_t b = bytes[off + i];
                swprintf_s(line, L"%02X ", b);
                hex += line;
                ascii += (b >= 32 && b < 127) ? static_cast<wchar_t>(b) : L'.';
            } else {
                hex += L"   ";
                ascii += L' ';
            }
            if (i == 7) hex += L' ';
        }
        swprintf_s(line, L"%08zX: ", off);
        dump += line + hex + L" | " + ascii + L"\r\n";
    }
    if (bytes.size() > limit) {
        dump += std::wstring(i18n::Tr(L"\r\n... (первые 32 КБ из ", L"\r\n... (first 32 KB of ")) +
                std::to_wstring(bytes.size()) + i18n::Tr(L" байт)", L" bytes)");
    }

    ReadOnlyTextCtx ctx;
    ctx.text = std::move(dump);
    ctx.monospace = true;
    ctx.dark = darkMode;
    MemDlgTemplate tpl;
    tpl.Build(355, 225, std::wstring(i18n::Tr(L"HEX — ", L"HEX — ")) + GetFileName(filePath));
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                            ReadOnlyTextDlgProc, reinterpret_cast<LPARAM>(&ctx));
}

bool ShowTextInputDialog(HWND parent, const std::wstring& title,
                         const std::wstring& label, std::wstring& inOutValue, bool darkMode) {
    InputPromptCtx ctx;
    ctx.label = label;
    ctx.value = inOutValue;
    ctx.dark = darkMode;
    MemDlgTemplate tpl;
    tpl.Build(280, 72, title);
    INT_PTR rc = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                                         InputPromptDlgProc, reinterpret_cast<LPARAM>(&ctx));
    if (rc == IDOK) {
        inOutValue = ctx.value;
        return true;
    }
    return false;
}

bool ShowTextEditDialog(HWND parent, const std::wstring& title, std::wstring& inOutText,
                        std::function<void(const std::wstring&)> onLive, bool darkMode) {
    InputPromptCtx ctx;
    ctx.label = i18n::Tr(L"Текст:", L"Text:");
    ctx.value = inOutText;
    ctx.multiline = true;
    ctx.dark = darkMode;
    ctx.onLive = std::move(onLive);
    MemDlgTemplate tpl;
    tpl.Build(280, 132, title);
    INT_PTR rc = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                                         InputPromptDlgProc, reinterpret_cast<LPARAM>(&ctx));
    if (rc == IDOK) {
        inOutText = ctx.value;
        return true;
    }
    return false;
}

void ShowHotkeysDialog(HWND parent, bool darkMode) {
    const std::wstring text = i18n::IsEnglish() ?
        L"PIXPEEK KEYBOARD SHORTCUTS:\r\n\r\n"
        L"Navigation & Files:\r\n"
        L"  ← / →                     Previous / Next image in folder\r\n"
        L"  Ctrl+Home / Ctrl+End      First / Last image\r\n"
        L"  Ctrl+M                    Random image\r\n"
        L"  Ctrl+E                    Toggle Explorer panel\r\n"
        L"  O / S / Ctrl+S            Open / Save As / Save\r\n"
        L"  F2 / F7 / F8              Rename / Move / Copy\r\n"
        L"  Del / Shift+Del           Delete to Recycle Bin / Permanent delete\r\n"
        L"  T / W / Ctrl+W / B        Thumbnails / Slideshow / Batch process\r\n\r\n"
        L"View & Zoom:\r\n"
        L"  Enter / Double-click      Fullscreen (1–7: fit modes, ←/→: browse)\r\n"
        L"  + / - / Ctrl+Wheel        Zoom in / Zoom out\r\n"
        L"  Ctrl+H                    Original size 100% (1:1)\r\n"
        L"  F / Shift+W / Shift+O     Fit desktop / Fit window / Window 1:1\r\n"
        L"  Shift+L / Ctrl+Shift+K    Lock zoom / Lock scroll\r\n"
        L"  Right-drag                Pan image\r\n\r\n"
        L"Retouch, Shapes & Paste:\r\n"
        L"  F12                       Toggle Retouch & Shapes panel\r\n"
        L"  [ / ]                     Decrease / Increase brush, text or stroke size\r\n"
        L"  X                         Swap primary & background colors\r\n"
        L"  Shift (while drawing)     Straight line / 1:1 aspect / 15° snap\r\n"
        L"  Ctrl+V / Ctrl+Shift+V     Paste / Paste 1:1\r\n"
        L"  Arrows / Shift+Arrows     Nudge selection or paste by 1 px / 10 px\r\n"
        L"  Ctrl+Z / Ctrl+J           Undo / Redo\r\n\r\n"
        L"Editing, Animation & Pages:\r\n"
        L"  L / R / Ctrl+U / H / V    Rotate 90° / Fine rotate / Flip\r\n"
        L"  Ctrl+Y / Ctrl+Shift+Y     Crop selection / Auto-crop borders\r\n"
        L"  Ctrl+R / Shift+V / Ctrl+D Resize / Canvas size / Border\r\n"
        L"  Shift+G / Shift+U / Shift+S Color corrections / Auto-adjust / Sharpen\r\n"
        L"  G                         Pause / Resume animation (PgUp/PgDn: step)\r\n"
        L"  Ctrl+PgDn / Ctrl+PgUp     Next / Previous page (PDF/TIFF/ICO)\r\n"
        L"  I / F3 / P / Esc          Properties & EXIF / HEX / Settings / Exit\r\n"
    :
        L"ГОРЯЧИЕ КЛАВИШИ PIXPEEK:\r\n\r\n"
        L"Навигация и файлы:\r\n"
        L"  ← / →                     Предыдущий / Следующий файл\r\n"
        L"  Ctrl+Home / Ctrl+End      Первый / Последний файл\r\n"
        L"  Ctrl+M                    Случайный файл\r\n"
        L"  Ctrl+E                    Показать / скрыть панель «Проводник»\r\n"
        L"  O / S / Ctrl+S            Открыть / Сохранить как / Сохранить\r\n"
        L"  F2 / F7 / F8              Переименовать / Переместить / Копировать\r\n"
        L"  Del / Shift+Del           В корзину / Удалить навсегда\r\n"
        L"  T / W / Ctrl+W / B        Миниатюры / Слайд-шоу / Пакетная обработка\r\n\r\n"
        L"Масштаб и вид:\r\n"
        L"  Enter / Двойной клик      Полноэкранный режим (1–7: режимы, ←/→: листание)\r\n"
        L"  + / - / Ctrl+Колесо       Увеличить / Уменьшить\r\n"
        L"  Ctrl+H                    Исходный размер 100% (1:1)\r\n"
        L"  F / Shift+W / Shift+O     Вписать в экран / В окно / Окно 1:1\r\n"
        L"  Shift+L / Ctrl+Shift+K    Зафиксировать масштаб / прокрутку\r\n"
        L"  ПКМ + перетаскивание      Панорамирование\r\n\r\n"
        L"Ретушь, фигуры и вставка:\r\n"
        L"  F12                       Открыть / скрыть панель ретуши и фигур\r\n"
        L"  [ / ]                     Уменьшить / увеличить размер кисти, текста или фигуры\r\n"
        L"  X                         Поменять цвета\r\n"
        L"  Shift (при рисовании)     Прямая линия / пропорции 1:1 / углы 15°\r\n"
        L"  Ctrl+V / Ctrl+Shift+V     Вставить / Вставить 1:1\r\n"
        L"  Стрелки / Shift+Стрелки   Сдвиг выделения или вставки на 1 px / 10 px\r\n"
        L"  Ctrl+Z / Ctrl+J           Отменить / Повторить\r\n\r\n"
        L"Редактирование, анимация и страницы:\r\n"
        L"  L / R / Ctrl+U / H / V    Поворот 90° / Точный поворот / Отражение\r\n"
        L"  Ctrl+Y / Ctrl+Shift+Y     Обрезать по выделению / Автообрезка полей\r\n"
        L"  Ctrl+R / Shift+V / Ctrl+D Размер / Холст / Рамка\r\n"
        L"  Shift+G / Shift+U / Shift+S Цветокоррекция / Авто / Резкость\r\n"
        L"  G                         Пауза / продолжить анимацию (PgUp/PgDn — шаг)\r\n"
        L"  Ctrl+PgDn / Ctrl+PgUp     Следующая / Предыдущая страница (PDF/TIFF/ICO)\r\n"
        L"  I / F3 / P / Esc          Свойства и EXIF / HEX / Настройки / Выход\r\n";

    ReadOnlyTextCtx ctx;
    ctx.text = text;
    ctx.monospace = false;
    ctx.dark = darkMode;
    MemDlgTemplate tpl;
    tpl.Build(355, 225, i18n::Tr(L"Горячие клавиши — PixPeek", L"Keyboard Shortcuts — PixPeek"));
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                            ReadOnlyTextDlgProc, reinterpret_cast<LPARAM>(&ctx));
}

void ShowAboutDialog(HWND parent, bool darkMode) {
    const std::wstring text = i18n::IsEnglish() ?
        L"PixPeek 1.0 (Windows x64)\r\n\r\n"
        L"Native C++17 / Win32 image viewer and editor.\r\n\r\n"
        L"• Formats: PNG, JPG, WebP, GIF, BMP, TIFF, ICO, QOI, TGA, PCX, Netpbm, EMF, HEIC, AVIF, Camera RAW, SVG, JPEG 2000, JPEG-LS, JPEG XL, PDF, ECW.\r\n"
        L"• Editor: brushes, eraser, clone stamp, healing, styled text, 12 vector shapes, 1:1 paste, crop, resize, color adjustments and batch processing.\r\n"
        L"• Plugins (LGPL notice): pp_heif.dll (libheif / libde265), pp_raw.dll (LibRaw) and any other codec plugin can be overridden by placing your own DLL build into a \"plugins\\\" folder next to PixPeek.exe.\r\n\r\n"
        L"License: MIT. Click \"Licenses...\" for full third-party library notices."
    :
        L"PixPeek 1.0 (Windows x64)\r\n\r\n"
        L"Нативный просмотрщик и редактор изображений на C++17 / Win32.\r\n\r\n"
        L"• Форматы: PNG, JPG, WebP, GIF, BMP, TIFF, ICO, QOI, TGA, PCX, Netpbm, EMF, HEIC, AVIF, Camera RAW, SVG, JPEG 2000, JPEG-LS, JPEG XL, PDF, ECW.\r\n"
        L"• Редактор: кисти, ластик, штамп, пластырь, текст, 12 фигур, вставка 1:1, обрезка, ресайз, цветокоррекция и пакетная обработка.\r\n"
        L"• Плагины (LGPL): любой плагин, включая pp_heif.dll (libheif / libde265) и pp_raw.dll (LibRaw), можно подменить своей сборкой, положив DLL в папку «plugins\\» рядом с PixPeek.exe.\r\n\r\n"
        L"Лицензия: MIT. Нажмите «Лицензии...», чтобы открыть полный список лицензий сторонних библиотек.";

    ReadOnlyTextCtx ctx;
    ctx.text = text;
    ctx.monospace = false;
    ctx.dark = darkMode;
    ctx.showLicensesBtn = true;
    MemDlgTemplate tpl;
    tpl.Build(320, 175, i18n::Tr(L"О программе — PixPeek", L"About — PixPeek"));
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), tpl.Ptr(), parent,
                            ReadOnlyTextDlgProc, reinterpret_cast<LPARAM>(&ctx));
}

} // namespace pixpeek::ui
