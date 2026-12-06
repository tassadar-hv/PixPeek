#include "IniConfig.h"
#include "UtfUtils.h"
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <windows.h>

namespace pixpeek {

namespace {

std::wstring IntToW(int v) { return std::to_wstring(v); }
std::wstring BoolToW(bool v) { return v ? L"1" : L"0"; }

std::wstring HexColorToW(uint32_t rgb) {
    wchar_t buf[16];
    swprintf_s(buf, L"#%06X", rgb & 0x00FFFFFFu);
    return buf;
}

int ParseInt(const std::wstring& s, int def) {
    if (s.empty()) return def;
    try { return std::stoi(s); } catch (...) { return def; }
}

bool ParseBool(const std::wstring& s, bool def) {
    if (s.empty()) return def;
    return ParseInt(s, def ? 1 : 0) != 0;
}

double ParseDouble(const std::wstring& s, double def) {
    if (s.empty()) return def;
    try { return std::stod(s); } catch (...) { return def; }
}

uint32_t ParseColor(const std::wstring& s, uint32_t def) {
    if (s.empty()) return def;
    if (s[0] == L'#' && s.size() >= 7) {
        try { return static_cast<uint32_t>(std::stoul(s.substr(1, 6), nullptr, 16)) & 0x00FFFFFFu; }
        catch (...) { return def; }
    }
    try { return static_cast<uint32_t>(std::stoul(s)) & 0x00FFFFFFu; }
    catch (...) { return def; }
}

std::wstring GetVal(const std::map<std::wstring, std::map<std::wstring, std::wstring>>& sec,
                    const std::wstring& section, const std::wstring& key) {
    auto it = sec.find(section);
    if (it == sec.end()) return {};
    auto kit = it->second.find(key);
    if (kit == it->second.end()) return {};
    return kit->second;
}

std::vector<std::wstring> SplitPipeList(const std::wstring& s) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start < s.size()) {
        size_t pos = s.find(L'|', start);
        if (pos == std::wstring::npos) pos = s.size();
        std::wstring item = Trim(s.substr(start, pos - start));
        if (!item.empty()) out.push_back(item);
        start = pos + 1;
    }
    return out;
}

std::wstring JoinPipeList(const std::vector<std::wstring>& items, size_t maxItems = 15) {
    std::wstring out;
    size_t count = std::min(items.size(), maxItems);
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) out += L'|';
        out += items[i];
    }
    return out;
}

} // namespace

bool IniConfig::IsDirectoryWritable(const std::wstring& dirPath) {
    if (dirPath.empty() || !DirectoryExists(dirPath)) return false;
    std::wstring probe = JoinPath(dirPath, L".pixpeek_write_probe_" + std::to_wstring(GetCurrentProcessId()) + L".tmp");
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

bool IniConfig::IsFileWritableOrCreatable(const std::wstring& filePath) {
    if (FileExists(filePath)) {
        DWORD attrs = GetFileAttributesW(filePath.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) {
            return false;
        }
        HANDLE h = CreateFileW(filePath.c_str(), GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        CloseHandle(h);
        return true;
    }
    return IsDirectoryWritable(GetDirectoryName(filePath));
}

IniResolution IniConfig::ResolvePath(const std::wstring& cliIniOverride) {
    IniResolution res;
    if (!cliIniOverride.empty()) {
        std::wstring iniFile = cliIniOverride;
        if (DirectoryExists(iniFile) || iniFile.back() == L'\\' || iniFile.back() == L'/') {
            iniFile = JoinPath(iniFile, L"PixPeek.ini");
        } else if (GetExtensionLower(iniFile) != L"ini") {
            EnsureDirectoryExists(iniFile);
            iniFile = JoinPath(iniFile, L"PixPeek.ini");
        }
        res.activePath = ResolveAbsolutePath(iniFile, GetExeDirectory());
        res.usedCliOverride = true;
        return res;
    }

    std::wstring exeDir = GetExeDirectory();
    std::wstring portablePath = JoinPath(exeDir, L"PixPeek.ini");
    if (IsFileWritableOrCreatable(portablePath)) {
        res.activePath = portablePath;
        res.usedPortableExeDir = true;
        return res;
    }

    std::wstring appDataDir = GetAppDataDirectory();
    EnsureDirectoryExists(appDataDir);
    std::wstring fallbackPath = JoinPath(appDataDir, L"PixPeek.ini");
    res.activePath = fallbackPath;
    res.usedAppDataFallback = true;
    if (!FileExists(fallbackPath) && FileExists(portablePath)) {
        res.seedReadPath = portablePath;
    }
    return res;
}

bool IniConfig::ParseIniText(const std::string& rawBytes,
                             std::map<std::wstring, std::map<std::wstring, std::wstring>>& outSections) {
    outSections.clear();
    if (rawBytes.empty()) return true;

    std::wstring text;
    if (rawBytes.size() >= 2 && static_cast<uint8_t>(rawBytes[0]) == 0xFF &&
        static_cast<uint8_t>(rawBytes[1]) == 0xFE) {
        // UTF-16 LE BOM for full Unicode path support
        size_t wcharCount = (rawBytes.size() - 2) / 2;
        text.resize(wcharCount);
        std::memcpy(&text[0], rawBytes.data() + 2, wcharCount * 2);
    } else {
        size_t offset = 0;
        if (rawBytes.size() >= 3 && static_cast<uint8_t>(rawBytes[0]) == 0xEF &&
            static_cast<uint8_t>(rawBytes[1]) == 0xBB && static_cast<uint8_t>(rawBytes[2]) == 0xBF) {
            offset = 3;
        }
        text = Utf8ToWide(rawBytes.substr(offset));
    }

    std::wstring currentSection;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find(L'\n', pos);
        if (nl == std::wstring::npos) nl = text.size();
        std::wstring line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        pos = nl + 1;

        std::wstring trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == L';' || trimmed[0] == L'#') continue;

        if (trimmed.front() == L'[' && trimmed.back() == L']' && trimmed.size() >= 2) {
            currentSection = Trim(trimmed.substr(1, trimmed.size() - 2));
            outSections[currentSection]; // ensure section exists even if empty
            continue;
        }

        size_t eq = trimmed.find(L'=');
        if (eq != std::wstring::npos) {
            std::wstring key = Trim(trimmed.substr(0, eq));
            std::wstring val = Trim(trimmed.substr(eq + 1));
            if (!key.empty()) {
                outSections[currentSection][key] = val;
            }
        }
    }
    return true;
}

std::string IniConfig::SerializeIniText(
    const std::map<std::wstring, std::map<std::wstring, std::wstring>>& sections) {
    std::wstring out = L"; PixPeek INI configuration (UTF-8)\r\n";
    for (const auto& secPair : sections) {
        if (!secPair.first.empty()) {
            out += L"\r\n[";
            out += secPair.first;
            out += L"]\r\n";
        }
        for (const auto& kv : secPair.second) {
            out += kv.first;
            out += L'=';
            out += kv.second;
            out += L"\r\n";
        }
    }
    std::string utf8 = "\xEF\xBB\xBF";
    utf8 += WideToUtf8(out);
    return utf8;
}

void IniConfig::SyncToSections(const AppSettings& s,
                               std::map<std::wstring, std::map<std::wstring, std::wstring>>& sec) {
    sec[L"Language"][L"Lang"] = s.englishUi ? L"English" : L"Russian";

    auto& vw = sec[L"Viewing"];
    vw[L"FitMode"] = IntToW(static_cast<int>(s.fitMode));
    vw[L"Centered"] = BoolToW(s.centerImage);
    vw[L"UseResampleFit"] = BoolToW(s.useResampleFit);
    vw[L"UseResampleZoom"] = BoolToW(s.useResampleZoom);
    vw[L"SharpenAfterResample"] = BoolToW(s.sharpenAfterResample);
    vw[L"ZoomStep"] = IntToW(s.zoomStepPercent);
    vw[L"ZoomMethod"] = IntToW(s.zoomMethod);
    vw[L"AlphaMode"] = IntToW(static_cast<int>(s.alphaMode));
    vw[L"MainWindowColor"] = HexColorToW(s.mainBgColor);
    vw[L"DarkMode"] = BoolToW(s.darkMode);
    vw[L"AutoRotateEXIF"] = BoolToW(s.autoRotateExif);
    vw[L"PlayAnimation"] = BoolToW(s.playAnimation);
    vw[L"SortOrder"] = IntToW(s.sortOrder);
    vw[L"SortDescending"] = BoolToW(s.sortDescending);
    vw[L"EndFolderAction"] = IntToW(s.endFolderAction);
    vw[L"WheelBrowse"] = BoolToW(s.wheelBrowse);
    vw[L"PageKeyBrowse"] = BoolToW(s.pageKeyBrowse);
    vw[L"ShowHiddenFiles"] = BoolToW(s.showHiddenFiles);
    vw[L"RightClickContextMenu"] = BoolToW(s.rightClickContextMenu);
    vw[L"JumpNextAfterDelMove"] = BoolToW(s.jumpNextAfterDelMove);

    sec[L"Toolbar"][L"Active"] = BoolToW(s.showToolbar);
    sec[L"StatusBar"][L"Active"] = BoolToW(s.showStatusBar);
    sec[L"StatusBar"][L"Format"] = s.statusFormat;
    sec[L"Menu"][L"Active"] = BoolToW(s.showMenuBar);
    sec[L"Caption"][L"Active"] = BoolToW(s.showCaption);
    sec[L"Caption"][L"ShowFullPath"] = BoolToW(s.showFullPathInTitle);
    sec[L"FolderTree"][L"Active"] = BoolToW(s.showFolderTree);
    sec[L"FolderTree"][L"Width"] = IntToW(s.folderTreeWidth);

    auto& fs = sec[L"Fullscreen"];
    fs[L"FitMode"] = IntToW(static_cast<int>(s.fsFitMode));
    fs[L"BgColor"] = HexColorToW(s.fsBgColor);
    fs[L"Centered"] = BoolToW(s.fsCenter);
    fs[L"Resample"] = BoolToW(s.fsResample);
    fs[L"HideCursor"] = BoolToW(s.fsHideCursor);
    fs[L"ShowText"] = BoolToW(s.fsShowText);
    fs[L"AnyKeyExits"] = BoolToW(s.fsAnyKeyExits);

    auto& sl = sec[L"Slideshow"];
    sl[L"IntervalSec"] = std::to_wstring(s.slideIntervalSec);
    sl[L"Loop"] = BoolToW(s.slideLoop);
    sl[L"Random"] = BoolToW(s.slideRandom);

    auto& ed = sec[L"Edit"];
    ed[L"UndoSteps"] = IntToW(s.undoSteps);
    ed[L"PasteFit"] = BoolToW(s.pasteFitIntoSelection);
    ed[L"CutColor"] = HexColorToW(s.cutColor);
    ed[L"SelectionColor"] = HexColorToW(s.selectionColor);
    ed[L"AutoCropTol"] = IntToW(s.autoCropTolerance);

    auto& cm = sec[L"Copy-Move"];
    cm[L"DelToRecycle"] = BoolToW(s.delToRecycle);
    cm[L"AskDelete"] = BoolToW(s.askDelete);
    cm[L"AskOverwriteSave"] = BoolToW(s.askOverwriteSave);

    auto& ot = sec[L"Others"];
    ot[L"ResidentMode"] = BoolToW(s.residentMode);
    ot[L"OneInstance"] = BoolToW(s.oneInstance);
    ot[L"StartFullscreen"] = BoolToW(s.startFullscreen);
    ot[L"WarnEscExit"] = BoolToW(s.warnEscExit);
    ot[L"AskSaveChanges"] = BoolToW(s.askSaveChanges);
    ot[L"CheckExtensionMismatch"] = BoolToW(s.checkExtensionMismatch);
    ot[L"RecentFiles"] = JoinPipeList(s.recentFiles, 15);

    auto& wp = sec[L"WinPosition"];
    wp[L"xKoord"] = IntToW(s.winX);
    wp[L"yKoord"] = IntToW(s.winY);
    wp[L"Width"] = IntToW(s.winW);
    wp[L"Height"] = IntToW(s.winH);
    wp[L"Maximized"] = BoolToW(s.winMaximized);

    sec[L"JPEG"][L"Save Quality"] = IntToW(s.jpegQuality);
    sec[L"PNG"][L"Save Compression"] = IntToW(s.pngCompression);
    sec[L"WebP"][L"Save Quality"] = IntToW(s.webpQuality);
    sec[L"TIFF"][L"SaveAllPages"] = BoolToW(s.tiffSaveAllPages);

    auto& th = sec[L"Thumbnails"];
    th[L"Width"] = IntToW(s.thumbWidth);
    th[L"Height"] = IntToW(s.thumbHeight);
    th[L"Resample"] = BoolToW(s.thumbResample);
    sec[L"MRUD"][L"Dirs"] = JoinPipeList(s.mrudFolders, 20);
}

void IniConfig::SyncFromSections(const std::map<std::wstring, std::map<std::wstring, std::wstring>>& sec,
                                 AppSettings& s) {
    s.sections = sec;
    {
        std::wstring lang = ToLower(GetVal(sec, L"Language", L"Lang"));
        if (lang == L"english" || lang == L"en") s.englishUi = true;
        else if (lang == L"russian" || lang == L"ru") s.englishUi = false;
    }

    s.fitMode = static_cast<FitMode>(ParseInt(GetVal(sec, L"Viewing", L"FitMode"), static_cast<int>(s.fitMode)));
    s.centerImage = ParseBool(GetVal(sec, L"Viewing", L"Centered"), s.centerImage);
    s.useResampleFit = ParseBool(GetVal(sec, L"Viewing", L"UseResampleFit"), s.useResampleFit);
    s.useResampleZoom = ParseBool(GetVal(sec, L"Viewing", L"UseResampleZoom"), s.useResampleZoom);
    s.sharpenAfterResample = ParseBool(GetVal(sec, L"Viewing", L"SharpenAfterResample"), s.sharpenAfterResample);
    s.zoomStepPercent = ParseInt(GetVal(sec, L"Viewing", L"ZoomStep"), s.zoomStepPercent);
    s.zoomMethod = ParseInt(GetVal(sec, L"Viewing", L"ZoomMethod"), s.zoomMethod);
    s.alphaMode = static_cast<AlphaMode>(ParseInt(GetVal(sec, L"Viewing", L"AlphaMode"), static_cast<int>(s.alphaMode)));
    s.mainBgColor = ParseColor(GetVal(sec, L"Viewing", L"MainWindowColor"), s.mainBgColor);
    s.darkMode = ParseBool(GetVal(sec, L"Viewing", L"DarkMode"), s.darkMode);
    s.autoRotateExif = ParseBool(GetVal(sec, L"Viewing", L"AutoRotateEXIF"), s.autoRotateExif);
    s.playAnimation = ParseBool(GetVal(sec, L"Viewing", L"PlayAnimation"), s.playAnimation);
    s.sortOrder = ParseInt(GetVal(sec, L"Viewing", L"SortOrder"), s.sortOrder);
    s.sortDescending = ParseBool(GetVal(sec, L"Viewing", L"SortDescending"), s.sortDescending);
    s.endFolderAction = ParseInt(GetVal(sec, L"Viewing", L"EndFolderAction"), s.endFolderAction);
    s.wheelBrowse = ParseBool(GetVal(sec, L"Viewing", L"WheelBrowse"), s.wheelBrowse);
    s.pageKeyBrowse = ParseBool(GetVal(sec, L"Viewing", L"PageKeyBrowse"), s.pageKeyBrowse);
    s.showHiddenFiles = ParseBool(GetVal(sec, L"Viewing", L"ShowHiddenFiles"), s.showHiddenFiles);
    s.rightClickContextMenu = ParseBool(GetVal(sec, L"Viewing", L"RightClickContextMenu"), s.rightClickContextMenu);
    s.jumpNextAfterDelMove = ParseBool(GetVal(sec, L"Viewing", L"JumpNextAfterDelMove"), s.jumpNextAfterDelMove);

    s.showToolbar = ParseBool(GetVal(sec, L"Toolbar", L"Active"), s.showToolbar);
    s.showStatusBar = ParseBool(GetVal(sec, L"StatusBar", L"Active"), s.showStatusBar);
    if (!GetVal(sec, L"StatusBar", L"Format").empty()) {
        s.statusFormat = GetVal(sec, L"StatusBar", L"Format");
    }
    s.showMenuBar = ParseBool(GetVal(sec, L"Menu", L"Active"), s.showMenuBar);
    s.showCaption = ParseBool(GetVal(sec, L"Caption", L"Active"), s.showCaption);
    s.showFullPathInTitle = ParseBool(GetVal(sec, L"Caption", L"ShowFullPath"), s.showFullPathInTitle);
    s.showFolderTree = ParseBool(GetVal(sec, L"FolderTree", L"Active"), s.showFolderTree);
    s.folderTreeWidth = std::clamp(ParseInt(GetVal(sec, L"FolderTree", L"Width"), s.folderTreeWidth), 180, 560);

    s.fsFitMode = static_cast<FullscreenFitMode>(ParseInt(GetVal(sec, L"Fullscreen", L"FitMode"), static_cast<int>(s.fsFitMode)));
    s.fsBgColor = ParseColor(GetVal(sec, L"Fullscreen", L"BgColor"), s.fsBgColor);
    s.fsCenter = ParseBool(GetVal(sec, L"Fullscreen", L"Centered"), s.fsCenter);
    s.fsResample = ParseBool(GetVal(sec, L"Fullscreen", L"Resample"), s.fsResample);
    s.fsHideCursor = ParseBool(GetVal(sec, L"Fullscreen", L"HideCursor"), s.fsHideCursor);
    s.fsShowText = ParseBool(GetVal(sec, L"Fullscreen", L"ShowText"), s.fsShowText);
    s.fsAnyKeyExits = ParseBool(GetVal(sec, L"Fullscreen", L"AnyKeyExits"), s.fsAnyKeyExits);

    s.slideIntervalSec = ParseDouble(GetVal(sec, L"Slideshow", L"IntervalSec"), s.slideIntervalSec);
    s.slideLoop = ParseBool(GetVal(sec, L"Slideshow", L"Loop"), s.slideLoop);
    s.slideRandom = ParseBool(GetVal(sec, L"Slideshow", L"Random"), s.slideRandom);

    s.undoSteps = ParseInt(GetVal(sec, L"Edit", L"UndoSteps"), s.undoSteps);
    s.pasteFitIntoSelection = ParseBool(GetVal(sec, L"Edit", L"PasteFit"), s.pasteFitIntoSelection);
    s.cutColor = ParseColor(GetVal(sec, L"Edit", L"CutColor"), s.cutColor);
    s.selectionColor = ParseColor(GetVal(sec, L"Edit", L"SelectionColor"), s.selectionColor);
    s.autoCropTolerance = ParseInt(GetVal(sec, L"Edit", L"AutoCropTol"), s.autoCropTolerance);

    s.delToRecycle = ParseBool(GetVal(sec, L"Copy-Move", L"DelToRecycle"), s.delToRecycle);
    s.askDelete = ParseBool(GetVal(sec, L"Copy-Move", L"AskDelete"), s.askDelete);
    s.askOverwriteSave = ParseBool(GetVal(sec, L"Copy-Move", L"AskOverwriteSave"), s.askOverwriteSave);

    s.residentMode = ParseBool(GetVal(sec, L"Others", L"ResidentMode"), s.residentMode);
    s.oneInstance = ParseBool(GetVal(sec, L"Others", L"OneInstance"), s.oneInstance);
    s.startFullscreen = ParseBool(GetVal(sec, L"Others", L"StartFullscreen"), s.startFullscreen);
    s.warnEscExit = ParseBool(GetVal(sec, L"Others", L"WarnEscExit"), s.warnEscExit);
    s.askSaveChanges = ParseBool(GetVal(sec, L"Others", L"AskSaveChanges"), s.askSaveChanges);
    s.checkExtensionMismatch = ParseBool(GetVal(sec, L"Others", L"CheckExtensionMismatch"), s.checkExtensionMismatch);
    std::wstring rec = GetVal(sec, L"Others", L"RecentFiles");
    if (!rec.empty()) s.recentFiles = SplitPipeList(rec);

    s.winX = ParseInt(GetVal(sec, L"WinPosition", L"xKoord"), s.winX);
    s.winY = ParseInt(GetVal(sec, L"WinPosition", L"yKoord"), s.winY);
    s.winW = ParseInt(GetVal(sec, L"WinPosition", L"Width"), s.winW);
    s.winH = ParseInt(GetVal(sec, L"WinPosition", L"Height"), s.winH);
    s.winMaximized = ParseBool(GetVal(sec, L"WinPosition", L"Maximized"), s.winMaximized);

    s.jpegQuality = ParseInt(GetVal(sec, L"JPEG", L"Save Quality"), s.jpegQuality);
    s.pngCompression = ParseInt(GetVal(sec, L"PNG", L"Save Compression"), s.pngCompression);
    s.webpQuality = ParseInt(GetVal(sec, L"WebP", L"Save Quality"), s.webpQuality);
    s.tiffSaveAllPages = ParseBool(GetVal(sec, L"TIFF", L"SaveAllPages"), s.tiffSaveAllPages);

    s.thumbWidth = ParseInt(GetVal(sec, L"Thumbnails", L"Width"), s.thumbWidth);
    s.thumbHeight = ParseInt(GetVal(sec, L"Thumbnails", L"Height"), s.thumbHeight);
    s.thumbResample = ParseBool(GetVal(sec, L"Thumbnails", L"Resample"), s.thumbResample);
    std::wstring mrud = GetVal(sec, L"MRUD", L"Dirs");
    if (!mrud.empty()) s.mrudFolders = SplitPipeList(mrud);
}

bool IniConfig::Load(const IniResolution& res, AppSettings& outSettings) {
    std::wstring readTarget = FileExists(res.activePath) ? res.activePath : res.seedReadPath;
    if (readTarget.empty() || !FileExists(readTarget)) {
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(readTarget, bytes)) return false;
    std::string raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::map<std::wstring, std::map<std::wstring, std::wstring>> sec;
    if (!ParseIniText(raw, sec)) return false;
    SyncFromSections(sec, outSettings);
    return true;
}

bool IniConfig::Save(const std::wstring& path, const AppSettings& settings) const {
    auto sec = settings.sections;
    SyncToSections(settings, sec);
    std::string data = SerializeIniText(sec);
    return WriteFileAtomic(path, data.data(), data.size());
}

} // namespace pixpeek
