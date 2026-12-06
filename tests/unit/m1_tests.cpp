#include "CliParser.h"
#include "FileList.h"
#include "IniConfig.h"
#include "PixPeekTypes.h"
#include "ResidentHost.h"
#include "core/UtfUtils.h"
#include <cassert>
#include <iostream>
#include <windows.h>

using namespace pixpeek;

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #cond << "\n"; \
        return 1; \
    } \
} while (0)

int main() {
    // 1. VirtualBuffer >= 256 KB uses VirtualAlloc
    {
        VirtualBuffer vb;
        CHECK(vb.Allocate(512 * 1024));
        CHECK(vb.IsVirtual());
        CHECK(vb.Data() != nullptr);
        vb.Data()[0] = 0xAA;
        vb.Data()[512 * 1024 - 1] = 0x55;
        VirtualBuffer moved = std::move(vb);
        CHECK(vb.Data() == nullptr);
        CHECK(moved.Data()[0] == 0xAA);
        CHECK(moved.Data()[512 * 1024 - 1] == 0x55);
    }

    // 2. IniConfig portable & Cyrillic round-trip + AppData fallback simulation
    {
        wchar_t tempDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tempDir);
        std::wstring testDir = JoinPath(tempDir, L"pixpeek_m1_ini_test");
        EnsureDirectoryExists(testDir);
        std::wstring iniPath = JoinPath(testDir, L"PixPeek.ini");
        DeleteFileW(iniPath.c_str());

        AppSettings s;
        s.fitMode = FitMode::FitAllToWindow;
        s.zoomStepPercent = 15;
        s.recentFiles = { L"E:\\Фото\\отпуск.jpg", L"D:\\Картинки\\кот.png" };
        IniConfig cfg;
        CHECK(cfg.Save(iniPath, s));

        IniResolution res;
        res.activePath = iniPath;
        AppSettings loaded;
        CHECK(cfg.Load(res, loaded));
        CHECK(loaded.fitMode == FitMode::FitAllToWindow);
        CHECK(loaded.zoomStepPercent == 15);
        CHECK(loaded.recentFiles.size() == 2);
        CHECK(loaded.recentFiles[0] == L"E:\\Фото\\отпуск.jpg");

        // Test read-only file attribute detection
        SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_READONLY);
        CHECK(!IniConfig::IsFileWritableOrCreatable(iniPath));
        SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(iniPath.c_str());
        RemoveDirectoryW(testDir.c_str());
    }

    // 3. CliParser lowercase slash options
    {
        auto opts = CliParser::ParseArgs({
            L"C:\\Фото\\снимок.heic",
            L"/fs",
            L"/page=3",
            L"/pos=(-100,50)",
            L"/convert=E:\\out\\$N.png",
            L"/resize=(800,600)",
            L"/resample",
            L"/aspectratio",
            L"/jpgq=85"
        });
        CHECK(opts.inputPath == L"C:\\Фото\\снимок.heic");
        CHECK(opts.fullscreen);
        CHECK(opts.pageNumber == 3);
        CHECK(opts.hasPos && opts.posX == -100 && opts.posY == 50);
        CHECK(opts.convertTarget == L"E:\\out\\$N.png");
        CHECK(opts.hasResize && opts.resizeW == 800 && opts.resizeH == 600);
        CHECK(opts.resample && opts.aspectRatio && opts.jpgQuality == 85);
    }

    // 4. Natural file sorting (img2 before img10)
    {
        wchar_t tempDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tempDir);
        std::wstring dir = JoinPath(tempDir, L"pixpeek_m1_sort_test");
        EnsureDirectoryExists(dir);
        for (const wchar_t* name : { L"img10.jpg", L"img2.jpg", L"img1.jpg" }) {
            std::wstring p = JoinPath(dir, name);
            HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
        FileList fl;
        CHECK(fl.ScanDirectory(JoinPath(dir, L"img2.jpg"), false, SortOrder::Natural, false));
        CHECK(fl.Count() == 3);
        CHECK(fl.At(0)->fileName == L"img1.jpg");
        CHECK(fl.At(1)->fileName == L"img2.jpg");
        CHECK(fl.At(2)->fileName == L"img10.jpg");
        CHECK(fl.CurrentIndex() == 1);

        for (const wchar_t* name : { L"img10.jpg", L"img2.jpg", L"img1.jpg" }) {
            DeleteFileW(JoinPath(dir, name).c_str());
        }
        RemoveDirectoryW(dir.c_str());
    }

    std::cout << "m1_tests PASSED\n";
    return 0;
}
