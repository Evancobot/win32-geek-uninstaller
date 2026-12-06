#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

namespace unst {

enum class RegRoot {
    Hklm64,   // HKLM 64-bit view, KEY_WOW64_64KEY
    Hklm32,   // HKLM 32-bit view, KEY_WOW64_32KEY
    Hkcu,     // per-user
    Msi,      // MSI product InstallProperties
    Store     // Microsoft Store package (W6)
};

enum class Category {
    Apps,     // ordinary desktop programs
    System,   // SystemComponent=1 or ParentKeyName present
    Hidden    // no DisplayName / ReleaseType / explicit hidden
};

enum class SizeSource {
    None,       // nothing measured yet
    Estimated,  // registry EstimatedSize only
    Measured,   // live filesystem / MSI component walk
    Cached      // reused from cache.xml
};

struct ProgramItem {
    std::wstring id;                 // FNV-1a hash of source + key name
    std::wstring keyName;            // registry subkey name under Uninstall
    RegRoot      regRoot = RegRoot::Hklm64;
    Category     category = Category::Apps;

    std::wstring displayName;
    std::wstring displayVersion;
    std::wstring publisher;
    std::wstring installDate;        // raw YYYYMMDD, may be empty
    std::wstring installLocation;
    std::wstring uninstallString;
    std::wstring quietUninstallString;
    std::wstring modifyPath;
    std::wstring displayIcon;
    std::wstring urlInfoAbout;

    uint32_t estimatedSizeKB = 0;    // 0 = not provided
    bool     systemComponent = false;
    bool     windowsInstaller = false;

    // Filled by W3 enrichment (worker threads; GUI consumes via messages).
    uint64_t   sizeBytes = 0;        // 0 = unknown
    bool       sizeKnown = false;
    SizeSource sizeSource = SizeSource::None;
    std::wstring iconPath;           // exe/dll holding the icon; L"-" = negative cache
    int        iconIndex = 0;
};

// UI-thread mirror of enrichment results keyed by ProgramItem::id. The
// virtual list view reads this when supplying size/icon cells.
struct EnrichInfo {
    uint64_t   sizeBytes = 0;
    bool       sizeKnown = false;
    SizeSource sizeSource = SizeSource::None;
    std::wstring resolvedLocation;
    uint64_t   locationMtime = 0;
    std::wstring iconPath;           // L"-" = negative icon lookup
    int        iconIndex = 0;
};

} // namespace unst
