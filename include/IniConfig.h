#pragma once

#include "PixPeekTypes.h"
#include <map>
#include <string>
#include <vector>

namespace pixpeek {

struct AppSettings {
    // [Viewing]
    FitMode fitMode = FitMode::FitBigToDesktop;
    bool centerImage = true;
    bool useResampleFit = true;
    bool useResampleZoom = true;
    bool sharpenAfterResample = false;
    int zoomStepPercent = 10;
    int zoomMethod = 0; // 0 = Relative, 1 = Absolute, 2 = FixedTable
    AlphaMode alphaMode = AlphaMode::BlendBgColor;
    uint32_t mainBgColor = 0x000E1014; // 2026 Studio dark charcoal RGB (0x00RRGGBB)
    bool darkMode = true;
    bool englishUi = true;
    bool autoRotateExif = true;
    bool playAnimation = true;
    int sortOrder = static_cast<int>(SortOrder::Natural);
    bool sortDescending = false;
    int endFolderAction = 1; // 0 = Prompt, 1 = Loop, 2 = Stop
    bool wheelBrowse = true;
    bool pageKeyBrowse = true;
    bool showHiddenFiles = false;
    bool rightClickContextMenu = false; // false = Right-drag pans image by default
    bool jumpNextAfterDelMove = true;

    // [Toolbar] / [StatusBar] / [Menu] / [Caption] / [FolderTree]
    bool showToolbar = true;
    bool showStatusBar = true;
    bool showMenuBar = true;
    bool showCaption = true;
    bool showFullPathInTitle = false;
    bool showFolderTree = false;
    int folderTreeWidth = 260;
    std::wstring statusFormat = L""; // empty = default Russian layout

    // [Fullscreen] / [Slideshow]
    FullscreenFitMode fsFitMode = FullscreenFitMode::FitBigOnly;
    uint32_t fsBgColor = 0x00000000;
    bool fsCenter = true;
    bool fsResample = true;
    bool fsHideCursor = true;
    bool fsShowText = false;
    bool fsAnyKeyExits = false;
    double slideIntervalSec = 5.0;
    bool slideLoop = true;
    bool slideRandom = false;

    // [Edit]
    int undoSteps = 20;
    bool pasteFitIntoSelection = true;
    uint32_t cutColor = 0x00000000;
    uint32_t selectionColor = 0x0038A0FF;
    int autoCropTolerance = 10;

    // [Copy-Move]
    bool delToRecycle = true;
    bool askDelete = true;
    bool askOverwriteSave = true;
    std::vector<std::wstring> copyDirs;
    std::vector<std::wstring> moveDirs;

    // [Others]
    bool residentMode = true;
    bool oneInstance = true;
    bool startFullscreen = false;
    bool warnEscExit = false;
    bool askSaveChanges = true;
    bool checkExtensionMismatch = false;
    std::vector<std::wstring> recentFiles;

    // [WinPosition]
    int winX = CW_USEDEFAULT;
    int winY = CW_USEDEFAULT;
    int winW = 1080;
    int winH = 740;
    bool winMaximized = false;

    // [JPEG] / [PNG] / [TIFF] / [WebP]
    int jpegQuality = 90;
    int pngCompression = 6;
    int webpQuality = 90;
    bool tiffSaveAllPages = true;

    // [Thumbnails]
    int thumbWidth = 128;
    int thumbHeight = 128;
    bool thumbResample = true;
    std::vector<std::wstring> mrudFolders;

    // Raw extra keys preserved across roundtrips
    std::map<std::wstring, std::map<std::wstring, std::wstring>> sections;
};

struct IniResolution {
    std::wstring activePath;
    std::wstring seedReadPath; // non-empty if exe dir had read-only INI and AppData doesn't exist yet
    bool usedPortableExeDir = false;
    bool usedAppDataFallback = false;
    bool usedCliOverride = false;
};

class IniConfig {
public:
    // Resolves INI path: /ini override -> writable <exe_dir>\PixPeek.ini -> %APPDATA%\PixPeek\PixPeek.ini
    static IniResolution ResolvePath(const std::wstring& cliIniOverride = L"");

    // Probes whether directory allows creating/writing files (handles ACLs, not just FILE_ATTRIBUTE_READONLY)
    static bool IsDirectoryWritable(const std::wstring& dirPath);
    static bool IsFileWritableOrCreatable(const std::wstring& filePath);

    bool Load(const IniResolution& res, AppSettings& outSettings);
    bool Save(const std::wstring& path, const AppSettings& settings) const;

    static void SyncToSections(const AppSettings& s,
                               std::map<std::wstring, std::map<std::wstring, std::wstring>>& sec);
    static void SyncFromSections(const std::map<std::wstring, std::map<std::wstring, std::wstring>>& sec,
                                 AppSettings& s);

    static bool ParseIniText(const std::string& utf8Text,
                             std::map<std::wstring, std::map<std::wstring, std::wstring>>& outSections);
    static std::string SerializeIniText(const std::map<std::wstring, std::map<std::wstring, std::wstring>>& sections);
};

} // namespace pixpeek
