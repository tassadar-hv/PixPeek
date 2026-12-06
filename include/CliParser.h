#pragma once

#include "PixPeekTypes.h"
#include <string>
#include <vector>

namespace pixpeek {

struct CliOptions {
    bool isResident = false;       // --resident / --prewarm
    bool noResident = false;       // --no-resident
    bool oneInstance = false;      // /one
    bool fullscreen = false;       // /fs
    bool fullscreenExit = false;   // /fs_exit
    bool bestFitDesktop = false;   // /bf
    bool openThumbs = false;       // /thumbs
    bool killResident = false;     // /killmesoftly
    bool cmdExit = false;          // /cmdexit
    bool silent = false;           // /silent
    bool clipPaste = false;        // /clippaste
    bool clipCopy = false;         // /clipcopy

    int pageNumber = 0;            // /page=X (1-based in CLI)
    int hideMask = 0;              // /hide=X (1=Toolbar,2=Status,4=Menu,8=Caption)
    bool hasHideMask = false;

    bool hasPos = false;
    int posX = 0, posY = 0;        // /pos=(x,y)

    bool hasDisplay = false;
    int dispX = 0, dispY = 0, dispW = 0, dispH = 0;
    int dispZoom = 0, dispScrollX = 0, dispScrollY = 0;

    std::wstring iniOverride;      // /ini or /ini="Folder"
    std::wstring titleOverride;    // /title=...
    std::wstring slideshowTarget;  // /slideshow=...
    bool slideshowRandom = false;  // /random
    bool closeSlideshow = false;   // /closeslideshow
    std::wstring infoOutputPath;   // /info=txtfile
    bool fullInfo = false;         // /fullinfo

    // Batch / Headless transforms
    std::wstring convertTarget;    // /convert=pattern
    bool makeCopy = false;         // /makecopy
    bool hasCrop = false;
    int cropX = 0, cropY = 0, cropW = 0, cropH = 0, cropCorner = 0;
    bool hasResize = false;
    int resizeW = 0, resizeH = 0;
    int resizeLong = 0;
    int resizeShort = 0;
    bool resample = false;
    bool aspectRatio = false;
    bool rotateRight = false;      // /rotate_r
    bool rotateLeft = false;       // /rotate_l
    bool hFlip = false;            // /hflip
    bool vFlip = false;            // /vflip
    bool grayscale = false;        // /gray
    bool invert = false;           // /invert
    int jpgQuality = -1;           // /jpgq=X
    int sharpen = 0;               // /sharpen=X
    int contrast = 0;              // /contrast=X
    int brightness = 0;            // /bright=X
    double gamma = 0.0;            // /gamma=X
    bool advancedBatch = false;    // /advancedbatch

    std::wstring inputPath;        // primary file or folder
    std::vector<std::wstring> extraFiles;
    std::wstring workingDir;
    bool hasUiFlags = false;
};

class CliParser {
public:
    static CliOptions ParseCommandLine(const wchar_t* cmdLine, const std::wstring& cwd = L"");
    static CliOptions ParseArgs(const std::vector<std::wstring>& args, const std::wstring& cwd = L"");
    static std::vector<std::wstring> SplitCommandLine(const wchar_t* cmdLine);
};

} // namespace pixpeek
