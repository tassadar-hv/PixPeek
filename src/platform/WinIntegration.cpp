#include "WinIntegration.h"
#include "../core/UtfUtils.h"
#include <cstring>
#include <windows.h>
#include <objbase.h>
#include <propsys.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace pixpeek {

namespace {

const wchar_t* kRunSubkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kStartupApprovedSubkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
const wchar_t* kAppNameValue = L"PixPeek";
const wchar_t* kCapabilitiesSubkey = L"Software\\PixPeek\\Capabilities";
const wchar_t* kRegisteredAppsSubkey = L"Software\\RegisteredApplications";

bool WriteRegString(HKEY root, const std::wstring& subkey, const wchar_t* valueName, const std::wstring& val) {
    HKEY hKey = nullptr;
    LSTATUS st = RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                                 KEY_WRITE, nullptr, &hKey, nullptr);
    if (st != ERROR_SUCCESS) return false;
    DWORD bytes = static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t));
    st = RegSetValueExW(hKey, valueName, 0, REG_SZ,
                        reinterpret_cast<const BYTE*>(val.c_str()), bytes);
    RegCloseKey(hKey);
    return st == ERROR_SUCCESS;
}

bool WriteRegNone(HKEY root, const std::wstring& subkey, const wchar_t* valueName) {
    HKEY hKey = nullptr;
    LSTATUS st = RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                                 KEY_WRITE, nullptr, &hKey, nullptr);
    if (st != ERROR_SUCCESS) return false;
    st = RegSetValueExW(hKey, valueName, 0, REG_NONE, nullptr, 0);
    RegCloseKey(hKey);
    return st == ERROR_SUCCESS;
}

bool ReadRegString(HKEY root, const std::wstring& subkey, const wchar_t* valueName, std::wstring& outVal) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD bytes = 0;
    if (RegQueryValueExW(hKey, valueName, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) {
        RegCloseKey(hKey);
        return false;
    }
    outVal.resize(bytes / sizeof(wchar_t));
    if (RegQueryValueExW(hKey, valueName, nullptr, &type,
                         reinterpret_cast<BYTE*>(&outVal[0]), &bytes) != ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return false;
    }
    RegCloseKey(hKey);
    while (!outVal.empty() && outVal.back() == L'\0') outVal.pop_back();
    return true;
}

} // namespace

std::vector<std::wstring> WinIntegration::DefaultSupportedExtensions() {
    return {
        L"jpg", L"jpeg", L"jpe", L"jfif",
        L"png", L"apng",
        L"bmp", L"dib",
        L"gif",
        L"webp",
        L"tif", L"tiff",
        L"ico",
        L"svg", L"svgz",
        L"avif",
        L"heic", L"heif",
        L"cr2", L"cr3", L"nef", L"arw", L"dng", L"orf", L"rw2", L"raf", L"pef", L"srw"
    };
}

bool WinIntegration::IsAutostartEnabled() {
    std::wstring val;
    if (!ReadRegString(HKEY_CURRENT_USER, kRunSubkey, kAppNameValue, val) || val.empty()) {
        return false;
    }
    HKEY hApp = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupApprovedSubkey, 0, KEY_READ, &hApp) == ERROR_SUCCESS) {
        BYTE data[12]{};
        DWORD sz = sizeof(data);
        DWORD type = 0;
        if (RegQueryValueExW(hApp, kAppNameValue, nullptr, &type, data, &sz) == ERROR_SUCCESS && sz >= 1) {
            if (data[0] != 0x02 && data[0] != 0x00) {
                // Disabled in Windows Task Manager Startup
                RegCloseKey(hApp);
                return false;
            }
        }
        RegCloseKey(hApp);
    }
    return true;
}

bool WinIntegration::SetAutostartEnabled(bool enable, const std::wstring& exePath) {
    if (enable) {
        std::wstring cmd = L"\"" + exePath + L"\" --resident";
        if (!WriteRegString(HKEY_CURRENT_USER, kRunSubkey, kAppNameValue, cmd)) {
            return false;
        }
        HKEY hApp = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupApprovedSubkey, 0, KEY_WRITE, &hApp) == ERROR_SUCCESS) {
            RegDeleteValueW(hApp, kAppNameValue);
            RegCloseKey(hApp);
        }
        return true;
    }

    HKEY hRun = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunSubkey, 0, KEY_SET_VALUE, &hRun) == ERROR_SUCCESS) {
        LSTATUS st = RegDeleteValueW(hRun, kAppNameValue);
        RegCloseKey(hRun);
        return st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND;
    }
    return true;
}

bool WinIntegration::RegisterFileAssociations(const std::vector<std::wstring>& exts,
                                              const std::wstring& exePath) {
    std::wstring openCmd = L"\"" + exePath + L"\" \"%1\"";
    std::wstring iconVal = L"\"" + exePath + L"\",0";

    // 1. Open With ("Открыть с помощью"): HKCU\Software\Classes\Applications\PixPeek.exe
    const std::wstring appKey = L"Software\\Classes\\Applications\\PixPeek.exe";
    bool ok = true;
    ok &= WriteRegString(HKEY_CURRENT_USER, appKey, L"FriendlyAppName", L"PixPeek");
    ok &= WriteRegString(HKEY_CURRENT_USER, appKey + L"\\DefaultIcon", nullptr, iconVal);
    ok &= WriteRegString(HKEY_CURRENT_USER, appKey + L"\\shell\\open", L"FriendlyAppName", L"Открыть в PixPeek");
    ok &= WriteRegString(HKEY_CURRENT_USER, appKey + L"\\shell\\open\\command", nullptr, openCmd);

    // 2. RegisteredApplications + Capabilities
    ok &= WriteRegString(HKEY_CURRENT_USER, kCapabilitiesSubkey, L"ApplicationName", L"PixPeek");
    ok &= WriteRegString(HKEY_CURRENT_USER, kCapabilitiesSubkey, L"ApplicationDescription",
                         L"PixPeek");
    ok &= WriteRegString(HKEY_CURRENT_USER, kRegisteredAppsSubkey, L"PixPeek", kCapabilitiesSubkey);

    for (const auto& rawExt : exts) {
        std::wstring ext = ToLower(rawExt);
        if (!ext.empty() && ext[0] == L'.') ext.erase(ext.begin());
        if (ext.empty()) continue;

        std::wstring dotExt = L"." + ext;
        std::wstring upperExt = ext;
        for (auto& ch : upperExt) ch = static_cast<wchar_t>(towupper(ch));

        std::wstring progId = L"PixPeek." + ext;
        std::wstring progKey = L"Software\\Classes\\" + progId;

        ok &= WriteRegString(HKEY_CURRENT_USER, progKey, nullptr, L"Изображение " + upperExt + L" (PixPeek)");
        ok &= WriteRegString(HKEY_CURRENT_USER, progKey + L"\\DefaultIcon", nullptr, iconVal);
        ok &= WriteRegString(HKEY_CURRENT_USER, progKey + L"\\shell\\open\\command", nullptr, openCmd);

        ok &= WriteRegString(HKEY_CURRENT_USER, appKey + L"\\SupportedTypes", dotExt.c_str(), L"");
        ok &= WriteRegNone(HKEY_CURRENT_USER, L"Software\\Classes\\" + dotExt + L"\\OpenWithProgids", progId.c_str());
        ok &= WriteRegString(HKEY_CURRENT_USER, std::wstring(kCapabilitiesSubkey) + L"\\FileAssociations", dotExt.c_str(), progId);

        // If no existing default ProgID in HKCU\Software\Classes\.ext, associate directly as default too
        std::wstring curDefault;
        if (!ReadRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + dotExt, nullptr, curDefault) || curDefault.empty()) {
            WriteRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + dotExt, nullptr, progId);
        }
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

bool WinIntegration::UnregisterFileAssociations(const std::vector<std::wstring>& exts) {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\PixPeek.exe");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\PixPeek");

    HKEY hRegApps = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegisteredAppsSubkey, 0, KEY_SET_VALUE, &hRegApps) == ERROR_SUCCESS) {
        RegDeleteValueW(hRegApps, L"PixPeek");
        RegCloseKey(hRegApps);
    }

    for (const auto& rawExt : exts) {
        std::wstring ext = ToLower(rawExt);
        if (!ext.empty() && ext[0] == L'.') ext.erase(ext.begin());
        if (ext.empty()) continue;

        std::wstring dotExt = L"." + ext;
        std::wstring progId = L"PixPeek." + ext;
        RegDeleteTreeW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + progId).c_str());

        HKEY hOwp = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + dotExt + L"\\OpenWithProgids").c_str(),
                          0, KEY_SET_VALUE, &hOwp) == ERROR_SUCCESS) {
            RegDeleteValueW(hOwp, progId.c_str());
            RegCloseKey(hOwp);
        }

        std::wstring curDef;
        if (ReadRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + dotExt, nullptr, curDef) && curDef == progId) {
            HKEY hDot = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + dotExt).c_str(), 0, KEY_SET_VALUE, &hDot) == ERROR_SUCCESS) {
                RegDeleteValueW(hDot, nullptr);
                RegCloseKey(hDot);
            }
        }
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}

bool WinIntegration::AreFileAssociationsRegistered() {
    std::wstring val;
    return ReadRegString(HKEY_CURRENT_USER, kRegisteredAppsSubkey, L"PixPeek", val) && !val.empty();
}

bool WinIntegration::OpenWindowsDefaultAppsSettings() {
    HINSTANCE res = ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=PixPeek",
                                  nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

bool WinIntegration::UpdateTaskbarJumpList(const std::vector<std::wstring>& recentFiles,
                                           const std::wstring& exePathIn,
                                           size_t maxItems) {
    if (maxItems == 0) maxItems = 5;

    std::wstring exePath = exePathIn;
    if (exePath.empty()) {
        wchar_t modBuf[MAX_PATH * 4]{};
        DWORD n = GetModuleFileNameW(nullptr, modBuf, static_cast<DWORD>(std::size(modBuf)));
        if (n == 0 || n >= std::size(modBuf)) return false;
        exePath.assign(modBuf, n);
    }

    HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(coHr);
    auto uninitGuard = [&]() {
        if (needUninit) CoUninitialize();
    };

    ICustomDestinationList* cdl = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&cdl));
    if (FAILED(hr) || !cdl) {
        uninitGuard();
        return false;
    }

    // Filter to up to maxItems existing unique files
    std::vector<std::wstring> validFiles;
    validFiles.reserve(maxItems);
    for (const auto& f : recentFiles) {
        if (f.empty()) continue;
        DWORD attr = GetFileAttributesW(f.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) continue;
        bool dup = false;
        for (const auto& ex : validFiles) {
            if (_wcsicmp(ex.c_str(), f.c_str()) == 0) { dup = true; break; }
        }
        if (dup) continue;
        validFiles.push_back(f);
        if (validFiles.size() >= maxItems) break;
    }

    if (validFiles.empty()) {
        cdl->DeleteList(nullptr);
        cdl->Release();
        uninitGuard();
        return true;
    }

    UINT minSlots = 0;
    IObjectArray* removed = nullptr;
    hr = cdl->BeginList(&minSlots, IID_PPV_ARGS(&removed));
    if (FAILED(hr)) {
        cdl->Release();
        uninitGuard();
        return false;
    }

    // Collect any paths the user explicitly removed from the Jump List
    std::vector<std::wstring> removedArgs;
    if (removed) {
        UINT remCount = 0;
        if (SUCCEEDED(removed->GetCount(&remCount))) {
            for (UINT i = 0; i < remCount; ++i) {
                IShellLinkW* rLink = nullptr;
                if (SUCCEEDED(removed->GetAt(i, IID_PPV_ARGS(&rLink))) && rLink) {
                    wchar_t argBuf[2048]{};
                    if (SUCCEEDED(rLink->GetArguments(argBuf, static_cast<int>(std::size(argBuf)))) && argBuf[0]) {
                        removedArgs.emplace_back(argBuf);
                    }
                    rLink->Release();
                }
            }
        }
        removed->Release();
        removed = nullptr;
    }

    IObjectCollection* coll = nullptr;
    hr = CoCreateInstance(CLSID_EnumerableObjectCollection, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&coll));
    if (FAILED(hr) || !coll) {
        cdl->AbortList();
        cdl->Release();
        uninitGuard();
        return false;
    }

    // PKEY_Title = {F29F85E0-4FF9-1068-AB91-08002B27B3D9}, 2 (defined inline to avoid propsys.dll IAT!)
    static constexpr PROPERTYKEY kPkeyTitle = {
        { 0xF29F85E0u, 0x4FF9u, 0x1068u, { 0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9 } },
        2u
    };

    auto getFileName = [](const std::wstring& p) -> std::wstring {
        size_t pos = p.find_last_of(L"\\/");
        return (pos == std::wstring::npos) ? p : p.substr(pos + 1);
    };
    auto getParentName = [](const std::wstring& p) -> std::wstring {
        size_t pos = p.find_last_of(L"\\/");
        if (pos == std::wstring::npos || pos == 0) return L"";
        size_t prev = p.find_last_of(L"\\/", pos - 1);
        return (prev == std::wstring::npos) ? p.substr(0, pos) : p.substr(prev + 1, pos - prev - 1);
    };

    UINT addedCount = 0;
    for (size_t idx = 0; idx < validFiles.size(); ++idx) {
        const std::wstring& path = validFiles[idx];
        std::wstring quotedArg = L"\"" + path + L"\"";
        bool wasRemoved = false;
        for (const auto& ra : removedArgs) {
            if (_wcsicmp(ra.c_str(), quotedArg.c_str()) == 0) { wasRemoved = true; break; }
        }
        if (wasRemoved) continue;

        IShellLinkW* link = nullptr;
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) || !link) {
            continue;
        }
        link->SetPath(exePath.c_str());
        link->SetArguments(quotedArg.c_str());
        link->SetDescription(path.c_str());
        link->SetIconLocation(exePath.c_str(), 0);

        std::wstring title = getFileName(path);
        // Disambiguate duplicate filenames in different folders
        for (size_t j = 0; j < validFiles.size(); ++j) {
            if (j != idx && _wcsicmp(getFileName(validFiles[j]).c_str(), title.c_str()) == 0) {
                std::wstring parent = getParentName(path);
                if (!parent.empty()) title += L" (" + parent + L")";
                break;
            }
        }

        IPropertyStore* ps = nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&ps))) && ps) {
            PROPVARIANT pv{};
            pv.vt = VT_LPWSTR;
            size_t bytes = (title.size() + 1) * sizeof(wchar_t);
            pv.pwszVal = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
            if (pv.pwszVal) {
                std::memcpy(pv.pwszVal, title.c_str(), bytes);
                ps->SetValue(kPkeyTitle, pv);
                ps->Commit();
                CoTaskMemFree(pv.pwszVal);
            }
            ps->Release();
        }

        if (SUCCEEDED(coll->AddObject(link))) {
            ++addedCount;
        }
        link->Release();
    }

    bool ok = false;
    if (addedCount > 0) {
        IObjectArray* arr = nullptr;
        if (SUCCEEDED(coll->QueryInterface(IID_PPV_ARGS(&arr))) && arr) {
            // AddUserTasks accepts IShellLinkW -> PixPeek.exe "<photo>" reliably on Windows 10/11
            // even for portable binaries without registered file associations (AppendCategory returns E_ACCESSDENIED).
            hr = cdl->AddUserTasks(arr);
            arr->Release();
            if (SUCCEEDED(hr)) {
                ok = SUCCEEDED(cdl->CommitList());
            } else {
                cdl->AbortList();
            }
        } else {
            cdl->AbortList();
        }
    } else {
        cdl->AbortList();
        cdl->DeleteList(nullptr);
        ok = true;
    }

    coll->Release();
    cdl->Release();
    uninitGuard();
    return ok;
}

} // namespace pixpeek
