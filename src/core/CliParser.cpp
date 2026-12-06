#include "CliParser.h"
#include "UtfUtils.h"
#include <cstdio>
#include <cwchar>
#include <shellapi.h>

namespace pixpeek {

namespace {

bool ParseTupleInts(const std::wstring& val, std::vector<int>& outInts) {
    outInts.clear();
    std::wstring s = Trim(val);
    if (s.size() >= 2 && s.front() == L'(' && s.back() == L')') {
        s = s.substr(1, s.size() - 2);
    }
    size_t start = 0;
    while (start <= s.size()) {
        size_t comma = s.find(L',', start);
        if (comma == std::wstring::npos) comma = s.size();
        std::wstring part = Trim(s.substr(start, comma - start));
        if (!part.empty()) {
            try { outInts.push_back(std::stoi(part)); } catch (...) { return false; }
        }
        if (comma == s.size()) break;
        start = comma + 1;
    }
    return !outInts.empty();
}

std::wstring Unquote(std::wstring s) {
    s = Trim(s);
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

} // namespace

std::vector<std::wstring> CliParser::SplitCommandLine(const wchar_t* cmdLine) {
    // Pure Win32-compatible argv tokenizer — avoids delay-loading shell32.dll on launch!
    std::vector<std::wstring> out;
    if (!cmdLine || !*cmdLine) return out;
    const wchar_t* p = cmdLine;
    while (*p) {
        while (*p == L' ' || *p == L'\t') ++p;
        if (!*p) break;
        std::wstring arg;
        bool inQuotes = false;
        while (*p) {
            if (*p == L'\\') {
                size_t bs = 0;
                while (*p == L'\\') { ++bs; ++p; }
                if (*p == L'"') {
                    arg.append(bs / 2, L'\\');
                    if (bs % 2 == 1) {
                        arg.push_back(L'"');
                        ++p;
                    }
                } else {
                    arg.append(bs, L'\\');
                }
            } else if (*p == L'"') {
                if (inQuotes && p[1] == L'"') {
                    arg.push_back(L'"');
                    p += 2;
                } else {
                    inQuotes = !inQuotes;
                    ++p;
                }
            } else if (!inQuotes && (*p == L' ' || *p == L'\t')) {
                break;
            } else {
                arg.push_back(*p++);
            }
        }
        out.push_back(std::move(arg));
    }
    return out;
}

CliOptions CliParser::ParseCommandLine(const wchar_t* cmdLine, const std::wstring& cwd) {
    auto args = SplitCommandLine(cmdLine);
    if (!args.empty()) {
        args.erase(args.begin()); // drop exe path
    }
    return ParseArgs(args, cwd);
}

CliOptions CliParser::ParseArgs(const std::vector<std::wstring>& args, const std::wstring& cwd) {
    CliOptions opts;
    if (!cwd.empty()) {
        opts.workingDir = cwd;
    } else {
        wchar_t buf[MAX_PATH]{};
        DWORD len = GetCurrentDirectoryW(MAX_PATH, buf);
        if (len > 0) opts.workingDir.assign(buf, len);
    }

    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& arg = args[i];
        if (arg.empty()) continue;

        if (arg[0] == L'-' || arg[0] == L'/') {
            std::wstring key = arg;
            std::wstring val;
            size_t eq = arg.find(L'=');
            if (eq != std::wstring::npos) {
                key = arg.substr(0, eq);
                val = Unquote(arg.substr(eq + 1));
            }
            std::wstring keyLower = ToLower(key);

            if (keyLower == L"--resident" || keyLower == L"--prewarm" || keyLower == L"/resident") {
                opts.isResident = true;
            } else if (keyLower == L"--no-resident") {
                opts.noResident = true;
            } else if (keyLower == L"/one") {
                opts.oneInstance = true;
            } else if (keyLower == L"/fs") {
                opts.fullscreen = true;
                opts.hasUiFlags = true;
            } else if (keyLower == L"/fs_exit") {
                opts.fullscreen = true;
                opts.fullscreenExit = true;
                opts.hasUiFlags = true;
            } else if (keyLower == L"/bf") {
                opts.bestFitDesktop = true;
                opts.hasUiFlags = true;
            } else if (keyLower == L"/thumbs") {
                opts.openThumbs = true;
                opts.hasUiFlags = true;
            } else if (keyLower == L"/killmesoftly") {
                opts.killResident = true;
            } else if (keyLower == L"/cmdexit") {
                opts.cmdExit = true;
            } else if (keyLower == L"/silent") {
                opts.silent = true;
            } else if (keyLower == L"/clippaste") {
                opts.clipPaste = true;
                opts.hasUiFlags = true;
            } else if (keyLower == L"/clipcopy") {
                opts.clipCopy = true;
            } else if (keyLower == L"/page") {
                try { opts.pageNumber = std::stoi(val); } catch (...) {}
            } else if (keyLower == L"/hide") {
                opts.hasHideMask = true;
                try { opts.hideMask = std::stoi(val); } catch (...) {}
                opts.hasUiFlags = true;
            } else if (keyLower == L"/pos") {
                std::vector<int> ints;
                if (ParseTupleInts(val, ints) && ints.size() >= 2) {
                    opts.hasPos = true;
                    opts.posX = ints[0];
                    opts.posY = ints[1];
                }
            } else if (keyLower == L"/display") {
                std::vector<int> ints;
                if (ParseTupleInts(val, ints) && ints.size() >= 4) {
                    opts.hasDisplay = true;
                    opts.dispX = ints[0];
                    opts.dispY = ints[1];
                    opts.dispW = ints[2];
                    opts.dispH = ints[3];
                    if (ints.size() >= 5) opts.dispZoom = ints[4];
                    if (ints.size() >= 6) opts.dispScrollX = ints[5];
                    if (ints.size() >= 7) opts.dispScrollY = ints[6];
                }
            } else if (keyLower == L"/ini") {
                opts.iniOverride = val.empty() ? L"." : val;
            } else if (keyLower == L"/title") {
                opts.titleOverride = val;
            } else if (keyLower == L"/slideshow") {
                opts.slideshowTarget = val;
                opts.hasUiFlags = true;
            } else if (keyLower == L"/random") {
                opts.slideshowRandom = true;
            } else if (keyLower == L"/closeslideshow") {
                opts.closeSlideshow = true;
            } else if (keyLower == L"/info") {
                opts.infoOutputPath = ResolveAbsolutePath(val, opts.workingDir);
            } else if (keyLower == L"/fullinfo") {
                opts.fullInfo = true;
            } else if (keyLower == L"/convert") {
                opts.convertTarget = ResolveAbsolutePath(val, opts.workingDir);
            } else if (keyLower == L"/makecopy") {
                opts.makeCopy = true;
            } else if (keyLower == L"/crop") {
                std::vector<int> ints;
                if (ParseTupleInts(val, ints) && ints.size() >= 4) {
                    opts.hasCrop = true;
                    opts.cropX = ints[0];
                    opts.cropY = ints[1];
                    opts.cropW = ints[2];
                    opts.cropH = ints[3];
                    if (ints.size() >= 5) opts.cropCorner = ints[4];
                }
            } else if (keyLower == L"/resize") {
                std::vector<int> ints;
                if (ParseTupleInts(val, ints) && ints.size() >= 2) {
                    opts.hasResize = true;
                    opts.resizeW = ints[0];
                    opts.resizeH = ints[1];
                }
            } else if (keyLower == L"/resize_long") {
                try { opts.resizeLong = std::stoi(val); opts.hasResize = true; } catch (...) {}
            } else if (keyLower == L"/resize_short") {
                try { opts.resizeShort = std::stoi(val); opts.hasResize = true; } catch (...) {}
            } else if (keyLower == L"/resample") {
                opts.resample = true;
            } else if (keyLower == L"/aspectratio") {
                opts.aspectRatio = true;
            } else if (keyLower == L"/rotate_r") {
                opts.rotateRight = true;
            } else if (keyLower == L"/rotate_l") {
                opts.rotateLeft = true;
            } else if (keyLower == L"/hflip") {
                opts.hFlip = true;
            } else if (keyLower == L"/vflip") {
                opts.vFlip = true;
            } else if (keyLower == L"/gray") {
                opts.grayscale = true;
            } else if (keyLower == L"/invert") {
                opts.invert = true;
            } else if (keyLower == L"/jpgq") {
                try { opts.jpgQuality = std::stoi(val); } catch (...) {}
            } else if (keyLower == L"/sharpen") {
                try { opts.sharpen = std::stoi(val); } catch (...) {}
            } else if (keyLower == L"/contrast") {
                try { opts.contrast = std::stoi(val); } catch (...) {}
            } else if (keyLower == L"/bright") {
                try { opts.brightness = std::stoi(val); } catch (...) {}
            } else if (keyLower == L"/gamma") {
                try { opts.gamma = std::stod(val); } catch (...) {}
            } else if (keyLower == L"/advancedbatch") {
                opts.advancedBatch = true;
            }
        } else {
            std::wstring resolved = ResolveAbsolutePath(Unquote(arg), opts.workingDir);
            if (opts.inputPath.empty()) {
                opts.inputPath = resolved;
            } else {
                opts.extraFiles.push_back(resolved);
            }
        }
    }

    return opts;
}

} // namespace pixpeek
