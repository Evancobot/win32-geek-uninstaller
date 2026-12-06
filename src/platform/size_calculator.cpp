#include "platform/size_calculator.h"

#include <cwctype>
#include <string>

#include "infra/string_utils.h"

namespace unst {

namespace {

// FindFirstFileExW accepts up to MAX_PATH without the prefix; anything longer
// needs the extended-length form. UNC paths get the \\?\UNC\ variant.
std::wstring ToLongPath(const std::wstring& path) {
    if (path.rfind(L"\\\\?\\", 0) == 0) return path;
    if (path.rfind(L"\\\\", 0) == 0) {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    if (path.size() >= MAX_PATH) return L"\\\\?\\" + path;
    return path;
}

bool IsReparsePoint(const WIN32_FIND_DATAW& fd) {
    return (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

uint64_t FileSize(const WIN32_FIND_DATAW& fd) {
    ULARGE_INTEGER v;
    v.LowPart = fd.nFileSizeLow;
    v.HighPart = fd.nFileSizeHigh;
    return v.QuadPart;
}

bool IsSystemRoot(const std::wstring& path) {
    // Never treat C:\Windows itself as an application install location.
    wchar_t winDir[MAX_PATH] = {};
    if (::GetWindowsDirectoryW(winDir, MAX_PATH) == 0) return false;
    std::wstring a = strutil::Lower(strutil::Trim(path));
    std::wstring b = strutil::Lower(winDir);
    while (!a.empty() && (a.back() == L'\\' || a.back() == L'/')) a.pop_back();
    while (!b.empty() && (b.back() == L'\\' || b.back() == L'/')) b.pop_back();
    return a == b;
}

// Splits "C:\Tools\app.exe", "\"C:\Tools\app.exe\" /S" or
// "C:\Tools\app.exe,1" into the executable path (quotes removed).
std::wstring ExtractExePath(const std::wstring& commandLine) {
    std::wstring s = strutil::Trim(commandLine);
    if (s.empty()) return {};
    if (s.front() == L'"') {
        const auto end = s.find(L'"', 1);
        if (end == std::wstring::npos) return {};
        return s.substr(1, end - 1);
    }
    // Unquoted: take up to the first space or icon-index comma, then verify
    // the tail actually looks executable (".exe"/".bat"/".com"/".msi").
    size_t cut = s.size();
    const auto space = s.find_first_of(L" \t");
    if (space != std::wstring::npos) cut = space;
    const auto comma = s.find(L',');
    if (comma != std::wstring::npos && comma < cut) cut = comma;
    std::wstring candidate = s.substr(0, cut);
    const auto dot = candidate.find_last_of(L'.');
    if (dot == std::wstring::npos) return {};
    std::wstring ext = strutil::Lower(candidate.substr(dot));
    if (ext != L".exe" && ext != L".bat" && ext != L".com" && ext != L".msi") {
        return {};
    }
    return candidate;
}

} // namespace

void SizeCalculator::Walk(const std::wstring& longPath, int depth,
                          const CancelToken& cancelled,
                          uint64_t& total) const {
    if (depth > kMaxDepth) return;
    if (cancelled && cancelled()) return;

    WIN32_FIND_DATAW fd;
    HANDLE h = ::FindFirstFileExW((longPath + L"\\*").c_str(),
                                  FindExInfoBasic, &fd,
                                  FindExSearchNameMatch, nullptr,
                                  FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;

        if (IsReparsePoint(fd)) continue;  // no symlink/junction/mount follow

        const std::wstring child = longPath + L"\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            Walk(child, depth + 1, cancelled, total);
        } else {
            total += FileSize(fd);
        }
    } while (::FindNextFileW(h, &fd));

    ::FindClose(h);
}

SizeResult SizeCalculator::MeasurePath(const std::wstring& rawPath,
                                       const CancelToken& cancelled) const {
    SizeResult result;
    const std::wstring trimmed = strutil::Trim(rawPath);
    if (trimmed.empty()) return result;

    const std::wstring path = ToLongPath(trimmed);
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return result;
    }
    result.directoryMtime = fad.ftLastWriteTime;

    if (fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        return result;  // do not measure through links
    }

    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        Walk(path, 0, cancelled, result.bytes);
    } else {
        ULARGE_INTEGER v;
        v.LowPart = fad.nFileSizeLow;
        v.HighPart = fad.nFileSizeHigh;
        result.bytes = v.QuadPart;
    }
    result.known = true;
    return result;
}

SizeResult SizeCalculator::MeasureMsiProduct(
    const std::wstring& productKeyName,
    const CancelToken& cancelled) const {
    SizeResult result;

    // Every component installed by the local-machine MSI service lives under
    // this 64-bit view; each component GUID subkey stores value pairs
    // "packedProductGuid" -> "C:\local\file\path". We match the values whose
    // name ends with the target product's packed GUID and sum the files.
    static const wchar_t kComponents[] =
        L"SOFTWARE\\Microsoft\\Windows\\Installer\\UserData"
        L"\\S-1-5-18\\Components";

    HKEY components = nullptr;
    if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, kComponents, 0,
                        KEY_READ | KEY_WOW64_64KEY, &components) != ERROR_SUCCESS) {
        return result;
    }

    const std::wstring needle = strutil::Lower(productKeyName);
    uint64_t total = 0;
    bool foundAny = false;
    DWORD componentIndex = 0;

    for (;;) {
        if ((componentIndex & 0x3F) == 0 && cancelled && cancelled()) break;

        wchar_t componentName[64] = {};
        DWORD nameLen = _countof(componentName);
        LSTATUS rc = ::RegEnumKeyExW(components, componentIndex++, componentName,
                                     &nameLen, nullptr, nullptr, nullptr,
                                     nullptr);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) {
            if (rc == ERROR_MORE_DATA) continue;  // GUID names are 38 chars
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
            if (data.empty()) continue;

            const SizeResult one = MeasurePath(data, cancelled);
            if (one.known) {
                total += one.bytes;
                foundAny = true;
            }
        }
        ::RegCloseKey(componentKey);
    }

    ::RegCloseKey(components);

    if (foundAny) {
        result.bytes = total;
        result.known = true;
    }
    return result;
}

// static
std::wstring SizeCalculator::InferInstallLocation(
    const std::wstring& uninstallString) {
    const std::wstring exe = ExtractExePath(uninstallString);
    if (exe.empty()) return {};

    const auto slash = exe.find_last_of(L"\\/");
    if (slash == std::wstring::npos || slash == 0) return {};
    const std::wstring dir = exe.substr(0, slash);
    if (IsSystemRoot(dir)) return {};
    return dir;
}

} // namespace unst
