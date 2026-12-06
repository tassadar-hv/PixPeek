#pragma once

#include "CliParser.h"
#include "EditorApi.h"
#include "IniConfig.h"
#include "PixPeekTypes.h"
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace pixpeek {

struct SlideshowConfig {
    std::vector<std::wstring> files;
    double intervalSec = 5.0;
    bool randomOrder = false;
    bool loop = true;
    bool fullscreen = true;
    bool hideCursor = true;
    bool showOverlayText = true;
    bool closeAfterLast = false;
    int startIndex = 0;
};

struct BatchConfig {
    enum class Mode { Convert = 0, Rename = 1, ConvertAndRename = 2 };
    Mode mode = Mode::Convert;
    std::vector<std::wstring> inputFiles;
    std::wstring outputDir;
    std::wstring outputExt = L"jpg"; // jpg, png, bmp, tif, webp
    int jpegQuality = 90;
    int pngCompression = 6;
    int webpQuality = 90;

    // Rename options
    std::wstring renamePattern = L"$N_###";
    int renameStart = 1;
    int renameIncrement = 1;
    std::wstring search1, replace1;
    bool overwriteExisting = false;
    bool deleteOriginals = false;
    bool keepTimestamps = true;

    // Advanced batch transform options
    bool useAdvanced = false;
    bool hasCrop = false;
    int cropX = 0, cropY = 0, cropW = 0, cropH = 0, cropCorner = 0;
    bool hasResize = false;
    int resizeW = 0, resizeH = 0;
    int resizeLong = 0, resizeShort = 0;
    bool resample = true;
    bool preserveAspect = true;
    bool rotateRight = false;
    bool rotateLeft = false;
    bool flipH = false;
    bool flipV = false;
    bool grayscale = false;
    bool invert = false;
    bool autoAdjust = false;
    int sharpen = 0;
    ColorAdjustParams colorParams;

    int maxThreads = 0; // 0 = auto hardware_concurrency
};

struct BatchReport {
    int total = 0;
    int succeeded = 0;
    int failed = 0;
    std::vector<std::wstring> errors;
};

class ToolsApi {
public:
    using OpenFileCallback = std::function<void(const std::wstring& path)>;

    static void ShowThumbnailsWindow(HWND parent, const std::wstring& initialFolder,
                                     const AppSettings& settings,
                                     OpenFileCallback onOpenFile);

    static bool ShowSlideshowDialog(HWND parent, const std::wstring& initialFolder,
                                    const std::vector<std::wstring>& currentFiles,
                                    const AppSettings& settings,
                                    SlideshowConfig& outConfig);

    static void RunSlideshowWindow(HWND parent, const SlideshowConfig& config,
                                   const AppSettings& settings);

    static void ShowBatchDialog(HWND parent, const std::vector<std::wstring>& initialFiles,
                                const AppSettings& settings);

    static BatchReport RunBatchJob(const BatchConfig& config,
                                   std::function<void(int done, int total, const std::wstring& cur)> progressCb = nullptr);

    static int RunHeadlessBatchFromCli(const CliOptions& opts);
};

} // namespace pixpeek
