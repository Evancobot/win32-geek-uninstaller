#pragma once
#include <windows.h>

#include <string>

#include "core/program_item.h"

namespace unst {

struct IconRef {
    std::wstring path;   // exe/dll containing the icon; L"-" = negative cache
    int          index = 0;
    bool         ok = false;
};

// Resolves an icon *reference* (path + resource index) on a worker thread.
// HICON extraction stays on the UI thread (ExtractIconExW); this class only
// discovers where the icon lives. Every call may use COM, so the calling
// thread must CoInitializeEx first (it does, inside the enrichment workers).
class IconResolver {
public:
    // displayName/installLocation/uninstallString/displayIcon come straight
    // from a ProgramItem; productKeyName/regRoot drive the MSI branch.
    IconRef Resolve(const std::wstring& displayName,
                    const std::wstring& installLocation,
                    const std::wstring& uninstallString,
                    const std::wstring& displayIcon,
                    const std::wstring& productKeyName,
                    RegRoot regRoot) const;

private:
    IconRef FromDisplayIcon(const std::wstring& displayIcon) const;
    IconRef FromStartMenuShortcut(const std::wstring& displayName) const;
    IconRef FromUninstallString(const std::wstring& uninstallString) const;
    IconRef FromMsiProduct(const std::wstring& productKeyName) const;

    static bool Exists(const std::wstring& path);
};

} // namespace unst
