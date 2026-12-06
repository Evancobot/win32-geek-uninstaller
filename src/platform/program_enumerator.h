#pragma once
#include <vector>

#include "core/program_item.h"

namespace unst {

struct EnumerationResult {
    std::vector<ProgramItem> items;   // deduplicated, sorted by display name
    int rawCount = 0;                 // entries before dedup
    int countHklm64 = 0;
    int countHklm32 = 0;
    int countHkcu = 0;
    int countMsi = 0;
};

class ProgramEnumerator {
public:
    // Reads the three Uninstall views plus MSI InstallProperties and
    // deduplicates. Read-only; never writes to the registry.
    EnumerationResult Enumerate() const;

private:
    void EnumerateUninstallRoot(RegRoot root,
                                HKEY hive,
                                const std::wstring& basePath,
                                REGSAM wowFlags,
                                std::vector<ProgramItem>& out,
                                EnumerationResult& stats) const;
    void EnumerateMsiProducts(std::vector<ProgramItem>& out,
                              EnumerationResult& stats) const;
};

} // namespace unst
