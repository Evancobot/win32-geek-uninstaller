#pragma once
#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>

namespace unst {

// Cancellation token polled periodically during deep walks; return true to
// abort as soon as possible. Empty token means "never cancelled".
using CancelToken = std::function<bool()>;

struct SizeResult {
    uint64_t          bytes = 0;
    bool              known = false;   // false when no usable location existed
    FILETIME          directoryMtime{}; // of the measured root; cache invalidation key
};

// Read-only on-disk size measurement. All walks are defensive: reparse points
// are skipped, depth is capped, long paths get the \\?\ prefix, and every
// failing subtree simply contributes nothing instead of throwing.
class SizeCalculator {
public:
    // Recursively sums a directory tree (or a single file).
    SizeResult MeasurePath(const std::wstring& path,
                           const CancelToken& cancelled = {}) const;

    // Sums the local files registered to an MSI product. productKeyName is the
    // compressed product GUID used under ...\Installer\UserData\...\Products.
    SizeResult MeasureMsiProduct(const std::wstring& productKeyName,
                                 const CancelToken& cancelled = {}) const;

    // Best-effort InstallLocation fallback: the parent directory of the exe
    // referenced by UninstallString. Returns empty when nothing trustworthy is
    // available; never guesses (no edit-distance heuristics), and never returns
    // a Windows system directory.
    static std::wstring InferInstallLocation(
        const std::wstring& uninstallString);

private:
    static constexpr int kMaxDepth = 64;

    void Walk(const std::wstring& longPath, int depth,
              const CancelToken& cancelled, uint64_t& total) const;
};

} // namespace unst
