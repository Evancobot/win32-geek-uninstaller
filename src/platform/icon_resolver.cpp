#include "platform/icon_resolver.h"

#include <shlobj.h>
#include <shlwapi.h>

#include <cwchar>
#include <string>
#include <vector>

#include "infra/string_utils.h"

namespace unst {

namespace {

constexpr wchar_t kNegative[] = L"-";

std::wstring ExpandEnv(const std::wstring& in) {
    if (in.find(L'%') == std::wstring::npos) return in;
    wchar_t buf[32768] = {};
    const DWORD n = ::ExpandEnvironmentStringsW(in.c_str(), buf,
                                                 static_cast<DWORD>(_countof(buf)));
    if (n == 0 || n >= _countof(buf)) return in;
    return buf;
}

// "C:\\dir\\app.exe,3" / "\"C:\\dir\\app.exe\"" / "C:\\x.dll,-1" -> split.
bool SplitIconSpec(std::wstring spec, std::wstring& path, int& index) {
    spec = strutil::Trim(spec);
    index = 0;
    if (spec.empty()) return false;

    if (spec.front() == L'"') {
        const auto end = spec.find(L'"', 1);
        if (end == std::wstring::npos) return false;
        path = spec.substr(1, end - 1);
        const auto comma = spec.find(L',', end);
        if (comma != std::wstring::npos) {
            index = std::wcstol(spec.c_str() + comma + 1, nullptr, 10);
        }
    } else {
        const auto comma = spec.rfind(L',');
        if (comma != std::wstring::npos) {
            const std::wstring tail =
                strutil::Trim(spec.substr(comma + 1));
            wchar_t* parseEnd = nullptr;
            const long parsed =
                std::wcstol(tail.c_str(), &parseEnd, 10);
            if (parseEnd && *parseEnd == L'\0') {
                index = static_cast<int>(parsed);
                spec = spec.substr(0, comma);
            }
        }
        path = strutil::Trim(spec);
    }
    path = ExpandEnv(path);
    return !path.empty();
}

// Extracts the executable path from an unquoted/quoted command line. Mirrors
// the size calculator's parser but stays local to this translation unit.
std::wstring CommandExe(const std::wstring& commandLine) {
    std::wstring s = strutil::Trim(commandLine);
    if (s.empty()) return {};
    if (s.front() == L'"') {
        const auto end = s.find(L'"', 1);
        return end == std::wstring::npos ? std::wstring{} : s.substr(1, end - 1);
    }
    const auto cut = s.find_first_of(L" \t");
    std::wstring candidate =
        cut == std::wstring::npos ? s : s.substr(0, cut);
    const auto dot = candidate.find_last_of(L'.');
    if (dot == std::wstring::npos) return {};
    const std::wstring ext = strutil::Lower(candidate.substr(dot));
    if (ext != L".exe" && ext != L".bat" && ext != L".com") return {};
    return candidate;
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    if (FAILED(::SHGetKnownFolderPath(id, 0, nullptr, &raw))) return {};
    std::wstring p(raw);
    ::CoTaskMemFree(raw);
    return p;
}

// Depth-limited recursive .lnk scan; returns target path of the first shortcut
// whose base name matches the wanted display name (case-insensitive).
std::wstring FindShortcutTarget(const std::wstring& dir,
                                const std::wstring& wanted, int depth) {
    if (depth > 8 || dir.empty()) return {};

    WIN32_FIND_DATAW fd;
    HANDLE h = ::FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return {};

    std::wstring hit;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        const std::wstring full = dir + L"\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            hit = FindShortcutTarget(full, wanted, depth + 1);
            if (!hit.empty()) break;
            continue;
        }
        const auto dot = name.find_last_of(L'.');
        if (dot == std::wstring::npos
            || strutil::Lower(name.substr(dot)) != L".lnk") {
            continue;
        }
        if (strutil::Lower(name.substr(0, dot)) != strutil::Lower(wanted)) {
            continue;
        }

        IShellLinkW* link = nullptr;
        IPersistFile* file = nullptr;
        if (FAILED(::CoCreateInstance(CLSID_ShellLink, nullptr,
                                      CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                      reinterpret_cast<void**>(&link)))) {
            continue;
        }
        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile,
                                           reinterpret_cast<void**>(&file)))
            && SUCCEEDED(file->Load(full.c_str(), STGM_READ))) {
            wchar_t target[MAX_PATH] = {};
            WIN32_FIND_DATAW unused;
            if (SUCCEEDED(link->GetPath(target, MAX_PATH, &unused, 0))
                && target[0]) {
                hit = target;
            }
        }
        if (file) file->Release();
        link->Release();
        if (!hit.empty()) break;
    } while (::FindNextFileW(h, &fd));
    ::FindClose(h);
    return hit;
}

// First *.exe directly inside dir (non-recursive). Prefers a name sharing a
// prefix with the display name; otherwise takes the first match.
std::wstring FirstExeIn(const std::wstring& dir,
                        const std::wstring& preferredName) {
    if (dir.empty()) return {};
    WIN32_FIND_DATAW fd;
    HANDLE h = ::FindFirstFileW((dir + L"\\*.exe").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return {};

    std::wstring first;
    std::wstring preferred;
    const std::wstring want = strutil::Lower(preferredName);
    do {
        const std::wstring name = fd.cFileName;
        if (first.empty()) first = name;
        if (preferred.empty() && !want.empty()) {
            const auto dot = name.find_last_of(L'.');
            const std::wstring base =
                strutil::Lower(dot == std::wstring::npos ? name
                                                          : name.substr(0, dot));
            if (base.find(want) != std::wstring::npos
                || want.find(base) != std::wstring::npos) {
                preferred = name;
            }
        }
    } while (::FindNextFileW(h, &fd));
    ::FindClose(h);

    const std::wstring chosen = preferred.empty() ? first : preferred;
    return chosen.empty() ? std::wstring{}
                          : dir + L"\\" + chosen;
}

} // namespace

bool IconResolver::Exists(const std::wstring& path) {
    return !path.empty()
        && ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

IconRef IconResolver::FromDisplayIcon(const std::wstring& displayIcon) const {
    std::wstring path;
    int index = 0;
    if (!SplitIconSpec(displayIcon, path, index)) return {};
    if (!Exists(path)) return {};
    return {path, index, true};
}

IconRef IconResolver::FromStartMenuShortcut(
    const std::wstring& displayName) const {
    if (displayName.empty()) return {};

    std::vector<std::wstring> roots;
    const std::wstring programData = KnownFolder(FOLDERID_ProgramData);
    if (!programData.empty()) {
        roots.push_back(
            programData + L"\\Microsoft\\Windows\\Start Menu\\Programs");
    }
    const std::wstring appData = KnownFolder(FOLDERID_RoamingAppData);
    if (!appData.empty()) {
        roots.push_back(
            appData + L"\\Microsoft\\Windows\\Start Menu\\Programs");
    }

    for (const auto& root : roots) {
        const std::wstring target =
            FindShortcutTarget(root, displayName, 0);
        if (Exists(target)) return {target, 0, true};
    }
    return {};
}

IconRef IconResolver::FromUninstallString(
    const std::wstring& uninstallString) const {
    const std::wstring exe = ExpandEnv(CommandExe(uninstallString));
    if (exe.empty()) return {};

    const std::wstring lower = strutil::Lower(exe);
    if (lower.find(L"msiexec") != std::wstring::npos) return {};  // MSI branch

    if (Exists(exe)) {
        // Inno Setup-style unins000.exe carries no application icon; walk back
        // to a sibling application executable instead.
        const auto slash = exe.find_last_of(L"\\/");
        if (slash != std::wstring::npos
            && lower.find(L"unins") != std::wstring::npos) {
            const std::wstring dir = exe.substr(0, slash);
            const std::wstring sibling = FirstExeIn(dir, L"");
            if (!sibling.empty()
                && strutil::Lower(sibling).find(L"unins")
                       == std::wstring::npos) {
                return {sibling, 0, true};
            }
        }
        return {exe, 0, true};
    }
    return {};
}

IconRef IconResolver::FromMsiProduct(
    const std::wstring& productKeyName) const {
    // Walk the component table once more; the first existing .exe registered
    // to this packed product GUID is a usable icon carrier.
    static const wchar_t kComponents[] =
        L"SOFTWARE\\Microsoft\\Windows\\Installer\\UserData"
        L"\\S-1-5-18\\Components";

    HKEY components = nullptr;
    if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, kComponents, 0,
                        KEY_READ | KEY_WOW64_64KEY, &components)
        != ERROR_SUCCESS) {
        return {};
    }
    const std::wstring needle = strutil::Lower(productKeyName);

    IconRef result;
    DWORD componentIndex = 0;
    for (;;) {
        wchar_t componentName[64] = {};
        DWORD nameLen = _countof(componentName);
        LSTATUS rc = ::RegEnumKeyExW(components, componentIndex++,
                                     componentName, &nameLen, nullptr,
                                     nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) {
            if (rc == ERROR_MORE_DATA) continue;
            break;
        }

        HKEY componentKey = nullptr;
        if (::RegOpenKeyExW(components, componentName, 0,
                            KEY_READ | KEY_WOW64_64KEY,
                            &componentKey) != ERROR_SUCCESS) {
            continue;
        }
        DWORD valueIndex = 0;
        for (;;) {
            wchar_t valueName[64] = {};
            DWORD valueNameLen = _countof(valueName);
            DWORD type = 0;
            DWORD dataBytes = 0;
            rc = ::RegEnumValueW(componentKey, valueIndex++, valueName,
                                 &valueNameLen, nullptr, &type, nullptr,
                                 &dataBytes);
            if (rc == ERROR_NO_MORE_ITEMS) break;
            if (rc != ERROR_SUCCESS) {
                if (rc == ERROR_MORE_DATA) continue;
                break;
            }
            if (type != REG_SZ && type != REG_EXPAND_SZ) continue;
            std::wstring packed(valueName, valueNameLen);
            if (strutil::Lower(packed).find(needle) == std::wstring::npos) {
                continue;
            }
            std::wstring data(dataBytes / sizeof(wchar_t) + 1, L'\0');
            DWORD fetched = dataBytes;
            if (::RegQueryValueExW(componentKey, valueName, nullptr, nullptr,
                                   reinterpret_cast<LPBYTE>(data.data()),
                                   &fetched) != ERROR_SUCCESS) {
                continue;
            }
            data.resize(fetched / sizeof(wchar_t));
            while (!data.empty() && data.back() == L'\0') data.pop_back();
            const std::wstring path = ExpandEnv(data);
            const auto dot = path.find_last_of(L'.');
            if (dot != std::wstring::npos
                && strutil::Lower(path.substr(dot)) == L".exe"
                && Exists(path)) {
                result = {path, 0, true};
            }
            if (result.ok) break;
        }
        ::RegCloseKey(componentKey);
        if (result.ok) break;
    }
    ::RegCloseKey(components);
    return result;
}

IconRef IconResolver::Resolve(const std::wstring& displayName,
                              const std::wstring& installLocation,
                              const std::wstring& uninstallString,
                              const std::wstring& displayIcon,
                              const std::wstring& productKeyName,
                              RegRoot regRoot) const {
    IconRef ref;

    ref = FromDisplayIcon(displayIcon);
    if (ref.ok) return ref;

    ref = FromStartMenuShortcut(displayName);
    if (ref.ok) return ref;

    if (!installLocation.empty()) {
        const std::wstring exe =
            FirstExeIn(strutil::Trim(installLocation), displayName);
        if (Exists(exe)) return {exe, 0, true};
    }

    if (regRoot == RegRoot::Msi) {
        ref = FromMsiProduct(productKeyName);
        if (ref.ok) return ref;
    } else {
        ref = FromUninstallString(uninstallString);
        if (ref.ok) return ref;
    }

    // Nothing found: caller records the negative marker so we do not repeat
    // the whole chain on every launch; UI falls back to the generic exe icon.
    return {std::wstring(kNegative), 0, false};
}

} // namespace unst
