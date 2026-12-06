#include "core/enrichment_service.h"

#include <objbase.h>

#include <chrono>
#include <ctime>

#include "platform/icon_resolver.h"
#include "platform/size_calculator.h"

namespace unst {

namespace {

constexpr size_t kWorkerCount = 4;

int64_t UnixNow() {
    return static_cast<int64_t>(::_time64(nullptr));
}

uint64_t FtimeToTicks(const FILETIME& ft) {
    ULARGE_INTEGER v;
    v.LowPart = ft.dwLowDateTime;
    v.HighPart = ft.dwHighDateTime;
    return v.QuadPart;
}

} // namespace

EnrichmentService::EnrichmentService() {
    workers_.reserve(kWorkerCount);
    for (size_t i = 0; i < kWorkerCount; ++i) {
        workers_.emplace_back([this] { WorkerLoop(); });
    }
}

EnrichmentService::~EnrichmentService() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.store(RunState::Shutdown);
        std::queue<Task> empty;
        queue_.swap(empty);
    }
    cv_.notify_all();
    for (auto& t : workers_) {
        if (t.joinable()) t.join();
    }
}

void EnrichmentService::Refresh(
    std::shared_ptr<const EnumerationResult> snapshot,
    const EnrichCache& cache,
    HWND notifyWnd, UINT notifyMsg) {

    // Cancel and drain anything from a previous generation. Workers may still
    // be finishing their current item, but the queue is emptied and the
    // generation check in the UI handler makes their results stale.
    const uint64_t generation = generation_.fetch_add(1) + 1;
    notifyWnd_ = notifyWnd;
    notifyMsg_ = notifyMsg;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::queue<Task> empty;
        queue_.swap(empty);
        for (const auto& item : snapshot->items) {
            queue_.push(Task{&item, cache.Get(item.id)});
        }
        // The previous run is fully superseded; workers either pick up the
        // new tasks directly or observe the new generation after finishing.
        state_.store(RunState::Running);
    }
    // Tasks hold raw pointers into this snapshot; keep it alive until the
    // next Refresh() replaces it or the service is destroyed.
    heldSnapshot_ = std::move(snapshot);
    (void)generation;
    cv_.notify_all();
}

std::vector<EnrichCacheEntry> EnrichmentService::TakeProducedEntries() {
    std::lock_guard<std::mutex> lock(producedMutex_);
    std::vector<EnrichCacheEntry> out;
    out.swap(produced_);
    return out;
}

void EnrichmentService::WorkerLoop() {
    // IShellLink resolution needs COM on every worker thread.
    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    for (;;) {
        Task task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] {
                return state_.load() == RunState::Shutdown
                    || state_.load() == RunState::Running;
            });
            if (state_.load() == RunState::Shutdown) {
                ::CoUninitialize();
                return;  // destructor already drained the queue
            }
            if (queue_.empty()) {
                // Spurious wake or a run that drained while we were busy:
                // stay Running and park until the next Refresh() notify.
                continue;
            }
            task = queue_.front();
            queue_.pop();
        }

        const uint64_t generation = generation_.load();
        Process(task, generation);
    }
}

void EnrichmentService::Process(const Task& task, uint64_t generation) {
    const ProgramItem& item = *task.item;
    const int64_t now = UnixNow();
    const auto cancelled = [this] {
        return state_.load() == RunState::Shutdown;
    };

    auto* pending = new PendingEnrich();
    pending->id = item.id;

    EnrichCacheEntry entry;
    entry.id = item.id;
    entry.updatedAt = now;

    // ---- Size -----------------------------------------------------------
    SizeCalculator sizeCalc;
    if (task.cached && EnrichCache::IsFresh(*task.cached, now)) {
        entry = *task.cached;
        entry.id = item.id;
        pending->sizeBytes = entry.sizeBytes;
        pending->sizeKnown = entry.sizeKnown;
        pending->sizeSource = SizeSource::Cached;
        pending->resolvedLocation = entry.location;
        pending->locationMtime = entry.locationMtime;
        pending->iconPath = entry.iconPath;
        pending->iconIndex = entry.iconIndex;
        pending->updatedAt = entry.updatedAt;
        pending->iconAt = entry.iconAt;
        pending->cacheHit = true;
    } else {
        SizeResult measured;
        std::wstring location = item.installLocation;
        if (item.regRoot == RegRoot::Msi) {
            measured = sizeCalc.MeasureMsiProduct(item.keyName, cancelled);
            location = item.installLocation;
        } else {
            if (location.empty()) {
                location =
                    SizeCalculator::InferInstallLocation(item.uninstallString);
            }
            if (!location.empty()) {
                measured = sizeCalc.MeasurePath(location, cancelled);
            }
        }

        if (cancelled()) {
            delete pending;
            return;
        }

        if (measured.known) {
            entry.location = location;
            entry.sizeBytes = measured.bytes;
            entry.sizeKnown = true;
            entry.locationMtime = FtimeToTicks(measured.directoryMtime);

            pending->sizeBytes = measured.bytes;
            pending->sizeKnown = true;
            pending->sizeSource = SizeSource::Measured;
        } else {
            // No measurable directory: fall back to the registry estimate.
            if (item.estimatedSizeKB != 0) {
                entry.sizeBytes =
                    static_cast<uint64_t>(item.estimatedSizeKB) * 1024ull;
                entry.sizeKnown = false;
                pending->sizeBytes = entry.sizeBytes;
                pending->sizeKnown = false;
                pending->sizeSource = SizeSource::Estimated;
            } else {
                pending->sizeSource = SizeSource::None;
            }
        }
        pending->resolvedLocation = entry.location;
        pending->locationMtime = entry.locationMtime;

        // ---- Icon (only when not freshly cached) ------------------------
        IconResolver resolver;
        const IconRef icon = resolver.Resolve(
            item.displayName, location, item.uninstallString,
            item.displayIcon, item.keyName, item.regRoot);
        entry.iconPath = icon.path;
        entry.iconIndex = icon.index;
        entry.iconAt = now;

        pending->iconPath = icon.path;
        pending->iconIndex = icon.index;
        pending->iconAt = now;
        pending->updatedAt = now;
    }

    if (cancelled()) {
        delete pending;
        return;
    }

    {
        std::lock_guard<std::mutex> lock(producedMutex_);
        produced_.push_back(entry);
    }

    if (notifyWnd_ && ::IsWindow(notifyWnd_)) {
        ::PostMessageW(notifyWnd_, notifyMsg_,
                       static_cast<WPARAM>(generation),
                       reinterpret_cast<LPARAM>(pending));
    } else {
        delete pending;
    }
}

} // namespace unst
