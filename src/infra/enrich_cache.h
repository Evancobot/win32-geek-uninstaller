#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <unordered_map>

namespace unst {

// One program's cached enrichment result, keyed by ProgramItem::id.
struct EnrichCacheEntry {
    std::wstring id;
    std::wstring location;        // measured directory (empty if unknown)
    std::wstring iconPath;        // L"-" marks a negative icon lookup
    int          iconIndex = 0;
    uint64_t     sizeBytes = 0;
    bool         sizeKnown = false;
    uint64_t     locationMtime = 0;  // FILETIME ticks of measured root
    int64_t      updatedAt = 0;      // unix seconds of last full enrichment
    int64_t      iconAt = 0;         // unix seconds the icon was resolved
};

// Flat hand-written XML cache next to prefs.xml (ConfigDir). Design choice:
// plain XML instead of gzip for transparency and trivial recovery — a corrupt
// file is discarded and rebuilt, never blocking the UI. Writes are atomic
// (temp file + MoveFileEx). All methods are called on the UI thread only.
class EnrichCache {
public:
    static std::wstring CachePath();

    // Loads cache.xml; a missing or malformed file yields an empty cache.
    static EnrichCache Load();

    // Full rewrite; safe to call repeatedly. Failures are silent.
    void Save() const;

    bool Has(const std::wstring& id) const;
    const EnrichCacheEntry* Get(const std::wstring& id) const;
    void Put(const EnrichCacheEntry& entry);
    void Remove(const std::wstring& id);

    // Freshness: 7-day TTL plus directory-mtime invalidation.
    static bool IsFresh(const EnrichCacheEntry& e, int64_t nowUnix);

private:
    std::unordered_map<std::wstring, EnrichCacheEntry> entries_;
};

} // namespace unst
