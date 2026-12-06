#include "CodecService.h"
#include "core/UtfUtils.h"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <objbase.h>
#include <psapi.h>
#include <string>
#include <vector>
#include <windows.h>

using namespace pixpeek;

namespace {

std::vector<std::wstring> GetProcessModulePaths() {
    std::vector<std::wstring> paths;
    HMODULE mods[512]{};
    DWORD needed = 0;
    if (EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        DWORD count = std::min<DWORD>(needed / sizeof(HMODULE), 512);
        for (DWORD i = 0; i < count; ++i) {
            wchar_t buf[MAX_PATH * 2]{};
            if (GetModuleFileNameExW(GetCurrentProcess(), mods[i], buf, MAX_PATH * 2) > 0) {
                paths.emplace_back(buf);
            }
        }
    }
    return paths;
}

bool HasForbiddenStoreCodecDll(std::wstring& outHit) {
    auto mods = GetProcessModulePaths();
    for (const auto& m : mods) {
        std::wstring low = ToLower(m);
        if (low.find(L"windowsapps") != std::wstring::npos ||
            low.find(L"heifdecoder") != std::wstring::npos ||
            low.find(L"av1videoextension") != std::wstring::npos ||
            low.find(L"webpimageextension") != std::wstring::npos ||
            low.find(L"rawimageextension") != std::wstring::npos ||
            low.find(L"windows.graphics.imaging") != std::wstring::npos) {
            outHit = m;
            return true;
        }
    }
    return false;
}

bool HasNonBlankPixels(const ImageBuffer& buf) {
    if (!buf.IsValid()) return false;
    const uint8_t* p = buf.Pixels();
    size_t totalPx = static_cast<size_t>(buf.width) * buf.height;
    size_t step = std::max<size_t>(1, totalPx / 4096);
    for (size_t i = 0; i < totalPx; i += step) {
        if (p[i * 4 + 0] != 0 || p[i * 4 + 1] != 0 || p[i * 4 + 2] != 0 || p[i * 4 + 3] != 0) {
            return true;
        }
    }
    return false;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    // Verify lazy plugins start UNLOADED before decoding any specialized format
    if (CodecService::IsLazyPluginLoaded(ImageFormat::Heic) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Avif) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Raw) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Svg) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Jp2) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Jls) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Jxl) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Pdf) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Ecw)) {
        std::cerr << "FAIL: lazy plugins loaded before first format request!\n";
        CoUninitialize();
        return 1;
    }

    std::vector<std::wstring> files;
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--dir" && i + 1 < argc) {
            std::wstring dir = argv[++i];
            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                        files.push_back(JoinPath(dir, fd.cFileName));
                    }
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
        } else {
            files.push_back(arg);
        }
    }

    if (files.empty()) {
        // Roundtrip self-test for all 20 supported save/load formats
        ImageBuffer src;
        if (!src.Allocate(128, 128, 32, true, L"TEST")) {
            std::cerr << "FAIL: allocate test image\n";
            CoUninitialize();
            return 1;
        }
        for (uint32_t y = 0; y < 128; ++y) {
            uint8_t* row = src.Row(y);
            for (uint32_t x = 0; x < 128; ++x) {
                uint8_t r = (x < 64 && y < 64) ? 220 : ((x >= 64 && y >= 64) ? 240 : 30);
                uint8_t g = (x >= 64 && y < 64) ? 210 : ((x >= 64 && y >= 64) ? 240 : 40);
                uint8_t b = (x < 64 && y >= 64) ? 230 : ((x >= 64 && y >= 64) ? 240 : 35);
                row[x * 4 + 0] = b;
                row[x * 4 + 1] = g;
                row[x * 4 + 2] = r;
                row[x * 4 + 3] = 255;
            }
        }

        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        std::wstring workDir = JoinPath(tmpDir, L"PixPeekFormatRoundtrip");
        EnsureDirectoryExists(workDir);

        struct FmtCase { const wchar_t* ext; ImageFormat fmt; bool checkColors; };
        const FmtCase cases[] = {
            { L"bmp",  ImageFormat::Bmp,  true  },
            { L"ecw",  ImageFormat::Ecw,  true  },
            { L"emf",  ImageFormat::Emf,  true  },
            { L"gif",  ImageFormat::Gif,  true  },
            { L"ico",  ImageFormat::Ico,  true  },
            { L"jls",  ImageFormat::Jls,  true  },
            { L"jp2",  ImageFormat::Jp2,  true  },
            { L"jpg",  ImageFormat::Jpeg, true  },
            { L"jxl",  ImageFormat::Jxl,  true  },
            { L"pcx",  ImageFormat::Pcx,  true  },
            { L"pbm",  ImageFormat::Pbm,  false },
            { L"pdf",  ImageFormat::Pdf,  true  },
            { L"pgm",  ImageFormat::Pgm,  false },
            { L"png",  ImageFormat::Png,  true  },
            { L"ppm",  ImageFormat::Ppm,  true  },
            { L"qoi",  ImageFormat::Qoi,  true  },
            { L"raw",  ImageFormat::Raw,  true  },
            { L"tga",  ImageFormat::Tga,  true  },
            { L"tif",  ImageFormat::Tiff, true  },
            { L"webp", ImageFormat::Webp, true  },
        };

        int rtFail = 0;
        EncodeOptions opts;
        opts.jpegQuality = 95;
        for (const auto& c : cases) {
            std::wstring p = JoinPath(workDir, std::wstring(L"rt.") + c.ext);
            std::wstring err;
            if (!CodecService::EncodeFile(p, c.fmt, src, opts, err)) {
                std::cerr << "FAIL encode " << WideToUtf8(c.ext) << ": " << WideToUtf8(err) << "\n";
                ++rtFail;
                continue;
            }
            ImageFormat det = CodecService::DetectFormat(p);
            if (det != c.fmt) {
                std::cerr << "FAIL sniff " << WideToUtf8(c.ext)
                          << ": expected=" << WideToUtf8(CodecService::FormatDisplayName(c.fmt))
                          << " got=" << WideToUtf8(CodecService::FormatDisplayName(det)) << "\n";
                ++rtFail;
            }
            AnimatedSequence dec;
            if (!CodecService::DecodeFile(p, 0, 0, 0, dec, err) || !dec.IsValid() || !HasNonBlankPixels(dec.frames[0])) {
                std::cerr << "FAIL decode " << WideToUtf8(c.ext) << ": " << WideToUtf8(err) << "\n";
                ++rtFail;
                continue;
            }
            const auto& f0 = dec.frames[0];
            if (f0.width < 32 || f0.height < 32) {
                std::cerr << "FAIL dims " << WideToUtf8(c.ext) << ": " << f0.width << "x" << f0.height << "\n";
                ++rtFail;
            } else if (c.checkColors) {
                // Check red quadrant (top-left center) has R > B + 60
                const uint8_t* px = f0.Row(f0.height / 4) + (f0.width / 4) * 4;
                if (static_cast<int>(px[2]) <= static_cast<int>(px[0]) + 60) {
                    std::cerr << "FAIL color check " << WideToUtf8(c.ext)
                              << ": R=" << int(px[2]) << " G=" << int(px[1]) << " B=" << int(px[0]) << "\n";
                    ++rtFail;
                }
            }
            std::cout << "ROUNDTRIP OK " << WideToUtf8(c.ext) << " -> " << f0.width << "x" << f0.height << "\n";
            DeleteFileW(p.c_str());
        }
        RemoveDirectoryW(workDir.c_str());

        std::wstring forbidden;
        if (HasForbiddenStoreCodecDll(forbidden)) {
            std::cerr << "FAIL: Windows Store AppX codec DLL loaded: " << WideToUtf8(forbidden) << "\n";
            ++rtFail;
        }
        CodecService::TrimAndUnloadIdlePlugins();
        if (CodecService::IsLazyPluginLoaded(ImageFormat::Jp2) ||
            CodecService::IsLazyPluginLoaded(ImageFormat::Jls) ||
            CodecService::IsLazyPluginLoaded(ImageFormat::Jxl) ||
            CodecService::IsLazyPluginLoaded(ImageFormat::Pdf) ||
            CodecService::IsLazyPluginLoaded(ImageFormat::Ecw) ||
            CodecService::IsLazyPluginLoaded(ImageFormat::Raw)) {
            std::cerr << "FAIL: lazy plugins did not unload after roundtrip!\n";
            ++rtFail;
        }

        CoUninitialize();
        if (rtFail > 0) return 1;
        std::cout << "m2_codec_tests 20-format roundtrip & lazy-unload PASSED\n";
        return 0;
    }

    int failures = 0;
    for (const auto& f : files) {
        ImageFormat fmt = CodecService::DetectFormat(f);
        AnimatedSequence seq;
        std::wstring err;
        bool ok = CodecService::DecodeFile(f, 0, 0, 0, seq, err);
        std::string u8Name = WideToUtf8(GetFileName(f));
        if (!ok || !seq.IsValid() || !HasNonBlankPixels(seq.frames[0])) {
            std::cerr << "FAIL decode: " << u8Name << " err=" << WideToUtf8(err) << "\n";
            ++failures;
            continue;
        }
        std::cout << "OK " << u8Name
                  << " fmt=" << WideToUtf8(CodecService::FormatDisplayName(fmt))
                  << " " << seq.frames[0].width << "x" << seq.frames[0].height
                  << " frames=" << seq.frames.size()
                  << " pages=" << seq.totalPages;
        if (!seq.delaysMs.empty() && seq.isAnimated) {
            std::cout << " delays=[";
            for (size_t k = 0; k < seq.delaysMs.size(); ++k) {
                if (k) std::cout << ",";
                std::cout << seq.delaysMs[k];
            }
            std::cout << "]";
        }
        std::cout << "\n";

        std::wstring forbidden;
        if (HasForbiddenStoreCodecDll(forbidden)) {
            std::cerr << "FAIL: Windows Store AppX codec DLL loaded: " << WideToUtf8(forbidden) << "\n";
            ++failures;
        }
    }

    // Verify SVG zoom-aware re-rasterization
    for (const auto& f : files) {
        ImageFormat fmt = CodecService::DetectFormat(f);
        if (fmt == ImageFormat::Svg || fmt == ImageFormat::Svgz) {
            AnimatedSequence zoomed;
            std::wstring err;
            if (!CodecService::DecodeFile(f, 0, 512, 512, zoomed, err) ||
                !zoomed.IsValid() || zoomed.frames[0].width != 512 || zoomed.frames[0].height != 512) {
                std::cerr << "FAIL SVG zoom rasterize: " << WideToUtf8(GetFileName(f)) << "\n";
                ++failures;
            }
        }
    }

    // Verify lazy unload works cleanly
    CodecService::TrimAndUnloadIdlePlugins();
    if (CodecService::IsLazyPluginLoaded(ImageFormat::Heic) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Avif) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Raw) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Svg) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Jp2) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Jls) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Jxl) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Pdf) ||
        CodecService::IsLazyPluginLoaded(ImageFormat::Ecw)) {
        std::cerr << "FAIL: lazy plugins did not unload on TrimAndUnloadIdlePlugins!\n";
        ++failures;
    }

    CoUninitialize();
    if (failures > 0) return 1;
    std::cout << "m2_codec_tests PASSED (" << files.size() << " files)\n";
    return 0;
}
