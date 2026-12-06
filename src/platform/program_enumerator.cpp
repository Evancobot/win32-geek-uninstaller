#include "platform/program_enumerator.h"

#include <algorithm>
#include <cwchar>
#include <unordered_set>

#include "core/classifier.h"
#include "infra/string_utils.h"
#include "platform/registry.h"

namespace unst {

namespace {

constexpr wchar_t kUninstallTail[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
constexpr wchar_t kMsiProducts[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Installer\\UserData"
    L"\\S-1-5-18\\Products";

std::wstring MakeId(RegRoot root, const std::wstring& keyName) {
    static const wchar_t* const marker[] = {
        L"HKLM64\\", L"HKLM32\\", L"HKCU\\", L"MSI\\", L"STORE\\"};
    const std::wstring seed = marker[static_cast<int>(root)] + keyName;

    // FNV-1a 64-bit over UTF-16 code units.
    uint64_t hash = 1469598103934665603ull;
    for (wchar_t c : seed) {
        hash ^= static_cast<uint64_t>(c);
        hash *= 1099511628211ull;
    }
    wchar_t buf[24] = {};
    std::swprintf(buf, 24, L"%016llx",
                  static_cast<unsigned long long>(hash));
    return buf;
}

// Same-name entries appear in both WOW64 views; first occurrence wins because
// roots are enumerated in priority order (64-bit before 32-bit before user).
void Deduplicate(std::vector<ProgramItem>& items) {
    std::unordered_set<std::wstring> seen;
    std::vector<ProgramItem> kept;
    kept.reserve(items.size());

    for (auto& item : items) {
        if (strutil::Trim(item.displayName).empty()) {
            // Hidden entries without a name never collapse together.
            kept.push_back(std::move(item));
            continue;
        }
        std::wstring key = strutil::Lower(strutil::Trim(item.displayName))
                         + L"|"
                         + strutil::Lower(strutil::Trim(item.publisher));
        if (seen.insert(key).second) {
            kept.push_back(std::move(item));
        }
    }
    items.swap(kept);
}

} // namespace

void ProgramEnumerator::EnumerateUninstallRoot(
    RegRoot root, HKEY hive, const std::wstring& basePath,
    REGSAM wowFlags, std::vector<ProgramItem>& out,
    EnumerationResult& stats) const {

    reg::RegKey parent;
    if (!parent.Open(hive, basePath, wowFlags)) return;

    for (const auto& name : parent.SubKeys()) {
        reg::RegKey key;
        if (!key.Open(hive, basePath + L"\\" + name, wowFlags)) continue;

        ProgramItem item;
        item.keyName = name;
        item.regRoot = root;
        item.id = MakeId(root, name);

        key.ReadString(L"DisplayName", item.displayName);
        key.ReadString(L"DisplayVersion", item.displayVersion);
        key.ReadString(L"Publisher", item.publisher);
        key.ReadString(L"InstallDate", item.installDate);
        key.ReadString(L"InstallLocation", item.installLocation);
        key.ReadString(L"UninstallString", item.uninstallString);
        key.ReadString(L"QuietUninstallString", item.quietUninstallString);
        key.ReadString(L"ModifyPath", item.modifyPath);
        key.ReadString(L"DisplayIcon", item.displayIcon);
        key.ReadString(L"URLInfoAbout", item.urlInfoAbout);

        uint32_t estimated = 0;
        if (key.ReadUInt32(L"EstimatedSize", estimated)
            && estimated != 0xFFFFFFFFu) {
            item.estimatedSizeKB = estimated;
        }
        item.systemComponent = key.ReadFlag(L"SystemComponent");
        item.windowsInstaller = key.ReadFlag(L"WindowsInstaller");

        std::wstring tmp;
        const bool hasParentKeyName = key.ReadString(L"ParentKeyName", tmp);
        const bool hasReleaseType = key.ReadString(L"ReleaseType", tmp);
        item.category = Classify(item, hasParentKeyName, hasReleaseType);

        ++stats.rawCount;
        switch (root) {
        case RegRoot::Hklm64: ++stats.countHklm64; break;
        case RegRoot::Hklm32: ++stats.countHklm32; break;
        case RegRoot::Hkcu:   ++stats.countHkcu;   break;
        default: break;
        }
        out.push_back(std::move(item));
    }
}

void ProgramEnumerator::EnumerateMsiProducts(
    std::vector<ProgramItem>& out, EnumerationResult& stats) const {

    reg::RegKey products;
    if (!products.Open(HKEY_LOCAL_MACHINE, kMsiProducts, KEY_WOW64_64KEY))
        return;

    for (const auto& compressedGuid : products.SubKeys()) {
        const std::wstring propsPath =
            std::wstring(kMsiProducts) + L"\\" + compressedGuid
            + L"\\InstallProperties";

        reg::RegKey key;
        if (!key.Open(HKEY_LOCAL_MACHINE, propsPath, KEY_WOW64_64KEY))
            continue;

        ProgramItem item;
        item.keyName = compressedGuid;
        item.regRoot = RegRoot::Msi;
        item.id = MakeId(RegRoot::Msi, compressedGuid);
        item.windowsInstaller = true;

        key.ReadString(L"DisplayName", item.displayName);
        key.ReadString(L"DisplayVersion", item.displayVersion);
        key.ReadString(L"Publisher", item.publisher);
        key.ReadString(L"InstallDate", item.installDate);
        key.ReadString(L"InstallLocation", item.installLocation);
        key.ReadString(L"DisplayIcon", item.displayIcon);
        key.ReadString(L"UninstallString", item.uninstallString);

        uint32_t estimated = 0;
        if (key.ReadUInt32(L"EstimatedSize", estimated)
            && estimated != 0xFFFFFFFFu) {
            item.estimatedSizeKB = estimated;
        }

        std::wstring tmp;
        const bool hasParentKeyName = key.ReadString(L"ParentKeyName", tmp);
        const bool hasReleaseType = key.ReadString(L"ReleaseType", tmp);
        item.category = Classify(item, hasParentKeyName, hasReleaseType);

        ++stats.rawCount;
        ++stats.countMsi;
        out.push_back(std::move(item));
    }
}

EnumerationResult ProgramEnumerator::Enumerate() const {
    EnumerationResult stats;
    std::vector<ProgramItem> all;

    // Priority order matters for Deduplicate(): 64-bit view first.
    EnumerateUninstallRoot(RegRoot::Hklm64, HKEY_LOCAL_MACHINE,
                           kUninstallTail, KEY_WOW64_64KEY, all, stats);
    EnumerateUninstallRoot(RegRoot::Hklm32, HKEY_LOCAL_MACHINE,
                           kUninstallTail, KEY_WOW64_32KEY, all, stats);
    EnumerateUninstallRoot(RegRoot::Hkcu, HKEY_CURRENT_USER,
                           kUninstallTail, 0, all, stats);
    EnumerateMsiProducts(all, stats);

    Deduplicate(all);

    std::sort(all.begin(), all.end(),
              [](const ProgramItem& a, const ProgramItem& b) {
                  return ::CompareStringOrdinal(
                             a.displayName.c_str(), -1,
                             b.displayName.c_str(), -1, TRUE)
                         == CSTR_LESS_THAN;
              });

    stats.items = std::move(all);
    return stats;
}

} // namespace unst
