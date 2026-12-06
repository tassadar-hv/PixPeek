#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pixpeek {

std::string WideToUtf8(const std::wstring& w);
std::wstring Utf8ToWide(const std::string& u8);
std::wstring ToLower(std::wstring s);
std::wstring Trim(const std::wstring& s);
std::string TrimUtf8(const std::string& s);

std::wstring GetExePath();
std::wstring GetExeDirectory();
std::wstring GetAppDataDirectory(); // %APPDATA%\PixPeek
std::wstring JoinPath(const std::wstring& a, const std::wstring& b);
std::wstring GetDirectoryName(const std::wstring& path);
std::wstring GetFileName(const std::wstring& path);
std::wstring GetFileStem(const std::wstring& path);
std::wstring GetExtensionLower(const std::wstring& path); // without dot, lowercase
std::wstring ResolveAbsolutePath(const std::wstring& path, const std::wstring& baseDir);

bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
bool EnsureDirectoryExists(const std::wstring& path);
bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& outBytes);
bool WriteFileAtomic(const std::wstring& path, const void* data, size_t bytes);

} // namespace pixpeek
