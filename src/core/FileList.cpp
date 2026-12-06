#include "FileList.h"
#include "UtfUtils.h"
#include <algorithm>
#include <random>
#include <shlwapi.h>
#include <unordered_set>
#include <windows.h>

namespace pixpeek {

namespace {

const std::unordered_set<std::wstring>& SupportedExtSet() {
    static const std::unordered_set<std::wstring> kExts = {
        L"jpg",  L"jpeg", L"jpe",  L"jfif",
        L"png",  L"apng",
        L"bmp",  L"dib",  L"rle",
        L"gif",
        L"webp",
        L"tif",  L"tiff",
        L"ico",  L"cur",  L"ani",
        L"svg",  L"svgz",
        L"avif", L"avifs",
        L"heic", L"heif", L"heix", L"hevc", L"hif",
        L"cr2",  L"cr3",  L"crw",  L"nef",  L"nrw",  L"arw",  L"sr2",  L"srf",
        L"dng",  L"orf",  L"rw2",  L"raf",  L"pef",  L"srw",  L"raw",  L"erf",
        L"mrw",  L"dcr",  L"kdc",  L"x3f",  L"3fr",  L"rwl",  L"iiq",
        L"emf",  L"qoi",  L"tga",  L"tpic", L"pcx",
        L"pbm",  L"pgm",  L"ppm",  L"pnm",
        L"pdf",  L"jp2",  L"j2k",  L"j2c",  L"jpc",
        L"jls",  L"jxl",  L"ecw"
    };
    return kExts;
}

uint64_t FileTimeToU64(const FILETIME& ft) {
    return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

} // namespace

bool FileList::IsSupportedExtension(const std::wstring& extLower) {
    return SupportedExtSet().count(extLower) > 0;
}

bool FileList::ScanDirectory(const std::wstring& fileOrDirPath, bool includeHidden,
                             SortOrder order, bool descending) {
    entries_.clear();
    currentIndex_ = -1;
    directory_.clear();

    if (fileOrDirPath.empty()) return false;

    std::wstring targetFile;
    if (DirectoryExists(fileOrDirPath)) {
        directory_ = fileOrDirPath;
    } else {
        directory_ = GetDirectoryName(fileOrDirPath);
        targetFile = ToLower(GetFileName(fileOrDirPath));
    }

    if (directory_.empty() || !DirectoryExists(directory_)) {
        return false;
    }

    std::wstring pattern = JoinPath(directory_, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                    FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (hFind == INVALID_HANDLE_VALUE) {
        return false;
    }

    size_t idxCounter = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!includeHidden && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) {
            // Still allow if user explicitly opened that exact file
            if (targetFile.empty() || ToLower(fd.cFileName) != targetFile) continue;
        }
        std::wstring ext = GetExtensionLower(fd.cFileName);
        if (!IsSupportedExtension(ext)) {
            if (targetFile.empty() || ToLower(fd.cFileName) != targetFile) continue;
        }
        FileEntry e;
        e.fileName = fd.cFileName;
        e.fullPath = JoinPath(directory_, e.fileName);
        e.extension = std::move(ext);
        e.sizeBytes = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        e.lastWriteTime = FileTimeToU64(fd.ftLastWriteTime);
        e.originalIndex = idxCounter++;
        entries_.push_back(std::move(e));
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    Sort(order, descending);

    if (!targetFile.empty()) {
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (ToLower(entries_[i].fileName) == targetFile) {
                currentIndex_ = static_cast<int>(i);
                break;
            }
        }
    } else if (!entries_.empty()) {
        currentIndex_ = 0;
    }

    return !entries_.empty();
}

void FileList::Sort(SortOrder order, bool descending) {
    std::wstring curPath;
    if (currentIndex_ >= 0 && static_cast<size_t>(currentIndex_) < entries_.size()) {
        curPath = ToLower(entries_[currentIndex_].fullPath);
    }

    std::sort(entries_.begin(), entries_.end(), [order, descending](const FileEntry& a, const FileEntry& b) {
        int cmp = 0;
        switch (order) {
        case SortOrder::Name:
            cmp = _wcsicmp(a.fileName.c_str(), b.fileName.c_str());
            break;
        case SortOrder::Natural:
            cmp = StrCmpLogicalW(a.fileName.c_str(), b.fileName.c_str());
            break;
        case SortOrder::Date:
            if (a.lastWriteTime != b.lastWriteTime)
                cmp = (a.lastWriteTime < b.lastWriteTime) ? -1 : 1;
            else
                cmp = StrCmpLogicalW(a.fileName.c_str(), b.fileName.c_str());
            break;
        case SortOrder::ExifDate: {
            uint64_t ka = a.exifDateKey ? a.exifDateKey : a.lastWriteTime;
            uint64_t kb = b.exifDateKey ? b.exifDateKey : b.lastWriteTime;
            if (ka != kb)
                cmp = (ka < kb) ? -1 : 1;
            else
                cmp = StrCmpLogicalW(a.fileName.c_str(), b.fileName.c_str());
            break;
        }
        case SortOrder::Size:
            if (a.sizeBytes != b.sizeBytes)
                cmp = (a.sizeBytes < b.sizeBytes) ? -1 : 1;
            else
                cmp = StrCmpLogicalW(a.fileName.c_str(), b.fileName.c_str());
            break;
        case SortOrder::Extension:
            cmp = _wcsicmp(a.extension.c_str(), b.extension.c_str());
            if (cmp == 0) cmp = StrCmpLogicalW(a.fileName.c_str(), b.fileName.c_str());
            break;
        case SortOrder::NoSort:
            cmp = (a.originalIndex < b.originalIndex) ? -1 : (a.originalIndex > b.originalIndex ? 1 : 0);
            break;
        }
        return descending ? (cmp > 0) : (cmp < 0);
    });

    if (!curPath.empty()) {
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (ToLower(entries_[i].fullPath) == curPath) {
                currentIndex_ = static_cast<int>(i);
                break;
            }
        }
    }
}

void FileList::SetCurrentIndex(int idx) noexcept {
    if (entries_.empty()) {
        currentIndex_ = -1;
        return;
    }
    if (idx < 0) idx = 0;
    if (idx >= static_cast<int>(entries_.size())) idx = static_cast<int>(entries_.size()) - 1;
    currentIndex_ = idx;
}

const FileEntry* FileList::Current() const noexcept {
    if (currentIndex_ < 0 || static_cast<size_t>(currentIndex_) >= entries_.size()) return nullptr;
    return &entries_[currentIndex_];
}

const FileEntry* FileList::At(size_t idx) const noexcept {
    if (idx >= entries_.size()) return nullptr;
    return &entries_[idx];
}

int FileList::FindByPath(const std::wstring& fullPath) const noexcept {
    std::wstring low = ToLower(fullPath);
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (ToLower(entries_[i].fullPath) == low) return static_cast<int>(i);
    }
    return -1;
}

int FileList::StepNext(bool loop) noexcept {
    return StepOffset(1, loop);
}

int FileList::StepPrev(bool loop) noexcept {
    return StepOffset(-1, loop);
}

int FileList::StepFirst() noexcept {
    if (entries_.empty()) return -1;
    currentIndex_ = 0;
    return currentIndex_;
}

int FileList::StepLast() noexcept {
    if (entries_.empty()) return -1;
    currentIndex_ = static_cast<int>(entries_.size()) - 1;
    return currentIndex_;
}

int FileList::StepRandom() noexcept {
    if (entries_.empty()) return -1;
    if (entries_.size() == 1) { currentIndex_ = 0; return 0; }
    static thread_local std::mt19937 rng{ std::random_device{}() };
    std::uniform_int_distribution<int> dist(0, static_cast<int>(entries_.size()) - 1);
    int next = dist(rng);
    if (next == currentIndex_) next = (next + 1) % static_cast<int>(entries_.size());
    currentIndex_ = next;
    return currentIndex_;
}

int FileList::StepOffset(int delta, bool loop) noexcept {
    if (entries_.empty()) return -1;
    int n = static_cast<int>(entries_.size());
    int cur = currentIndex_ < 0 ? 0 : currentIndex_;
    int next = cur + delta;
    if (loop) {
        next = ((next % n) + n) % n;
    } else {
        if (next < 0) next = 0;
        if (next >= n) next = n - 1;
    }
    currentIndex_ = next;
    return currentIndex_;
}

bool FileList::RemoveCurrentAndAdvance(bool loop) noexcept {
    if (currentIndex_ < 0 || static_cast<size_t>(currentIndex_) >= entries_.size()) return false;
    entries_.erase(entries_.begin() + currentIndex_);
    if (entries_.empty()) {
        currentIndex_ = -1;
        return false;
    }
    if (currentIndex_ >= static_cast<int>(entries_.size())) {
        currentIndex_ = loop ? 0 : static_cast<int>(entries_.size()) - 1;
    }
    return true;
}

void FileList::UpdateCurrentPath(const std::wstring& newPath) {
    if (currentIndex_ < 0 || static_cast<size_t>(currentIndex_) >= entries_.size()) return;
    entries_[currentIndex_].fullPath = newPath;
    entries_[currentIndex_].fileName = GetFileName(newPath);
    entries_[currentIndex_].extension = GetExtensionLower(newPath);
}

} // namespace pixpeek
