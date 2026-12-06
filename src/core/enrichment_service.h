#pragma once
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

#include "core/program_item.h"
#include "infra/enrich_cache.h"
#include "platform/program_enumerator.h"

namespace unst {

// Window message: one program finished background enrichment.
// WPARAM = generation, LPARAM = PendingEnrich* (heap, UI deletes).
constexpr UINT WM_UNST_ENRICH = WM_APP + 2;

// Per-item result shipped to the UI thread. The service never touches the
// list view itself; all GDI/ListView work stays in the window.
struct PendingEnrich {
    std::wstring id;
    uint64_t     sizeBytes = 0;
    bool         sizeKnown = false;
    SizeSource   sizeSource = SizeSource::None;
    std::wstring resolvedLocation;  // directory actually measured
    uint64_t     locationMtime = 0;
    std::wstring iconPath;         // L"-" = negative cache
    int          iconIndex = 0;
    int64_t      updatedAt = 0;
    int64_t      iconAt = 0;
    bool         cacheHit = false;
};

// Thread pool that measures real install sizes and resolves icon references
// for a frozen enumeration snapshot. Refresh() cancels and joins any previous
// run before starting a new generation; the destructor joins outside of any
// message handler.
class EnrichmentService {
public:
    EnrichmentService();
    ~EnrichmentService();
    EnrichmentService(const EnrichmentService&) = delete;
    EnrichmentService& operator=(const EnrichmentService&) = delete;

    // Snapshot is shared with the UI; cache provides cached entries and is
    // updated through TakeCacheEntries() back on the UI thread.
    void Refresh(std::shared_ptr<const EnumerationResult> snapshot,
                 const EnrichCache& cache,
                 HWND notifyWnd, UINT notifyMsg);

    uint64_t CurrentGeneration() const { return generation_.load(); }

    // Drains entries produced by the finished/ongoing run so the UI can merge
    // them into its own cache and persist.
    std::vector<EnrichCacheEntry> TakeProducedEntries();

private:
    struct Task {
        const ProgramItem* item;
        const EnrichCacheEntry* cached;
    };

    void WorkerLoop();
    void Process(const Task& task, uint64_t generation);

    enum class RunState { Idle, Running, Shutdown };

    std::vector<std::thread> workers_;
    std::queue<Task> queue_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<RunState> state_{RunState::Idle};
    std::atomic<uint64_t> generation_{0};

    std::mutex producedMutex_;
    std::vector<EnrichCacheEntry> produced_;

    // Tasks hold raw pointers into this snapshot; keep it alive until the
    // next Refresh() replaces it or the service is destroyed.
    std::shared_ptr<const EnumerationResult> heldSnapshot_;

    HWND notifyWnd_ = nullptr;
    UINT notifyMsg_ = WM_UNST_ENRICH;
};

} // namespace unst
