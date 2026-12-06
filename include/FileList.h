#pragma once

#include "PixPeekTypes.h"
#include <cstdint>
#include <string>
#include <vector>

namespace pixpeek {

struct FileEntry {
    std::wstring fullPath;
    std::wstring fileName;
    std::wstring extension; // lowercase without dot, e.g. L"jpg"
    uint64_t sizeBytes = 0;
    uint64_t lastWriteTime = 0;
    uint64_t exifDateKey = 0;
    size_t originalIndex = 0;
};

class FileList {
public:
    static bool IsSupportedExtension(const std::wstring& extLower);

    // Fast FindFirstFileExW scan of directory containing fileOrDirPath
    bool ScanDirectory(const std::wstring& fileOrDirPath, bool includeHidden,
                       SortOrder order, bool descending);

    void Sort(SortOrder order, bool descending);

    size_t Count() const noexcept { return entries_.size(); }
    int CurrentIndex() const noexcept { return currentIndex_; }
    void SetCurrentIndex(int idx) noexcept;

    const FileEntry* Current() const noexcept;
    const FileEntry* At(size_t idx) const noexcept;
    int FindByPath(const std::wstring& fullPath) const noexcept;

    int StepNext(bool loop) noexcept;
    int StepPrev(bool loop) noexcept;
    int StepFirst() noexcept;
    int StepLast() noexcept;
    int StepRandom() noexcept;
    int StepOffset(int delta, bool loop) noexcept;

    bool RemoveCurrentAndAdvance(bool loop) noexcept;
    void UpdateCurrentPath(const std::wstring& newPath);

    const std::wstring& Directory() const noexcept { return directory_; }
    const std::vector<FileEntry>& Entries() const noexcept { return entries_; }

private:
    std::wstring directory_;
    std::vector<FileEntry> entries_;
    int currentIndex_ = -1;
};

} // namespace pixpeek
