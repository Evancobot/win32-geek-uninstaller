#pragma once
#include <windows.h>

#include <atomic>
#include <memory>
#include <thread>

#include "platform/program_enumerator.h"

namespace unst {

// Heap-carried enumeration result delivered to the UI through PostMessage.
// The window deletes it after handling.
struct PendingResult {
    uint64_t generation = 0;
    std::shared_ptr<EnumerationResult> result;
};

// Owns background enumeration. The UI posts a refresh; stale results from an
// older generation are discarded so a slow scan can never overwrite a newer
// one. The worker is joined at destruction (short read-only scan), never from
// a message handler mid-flight.
class ProgramService {
public:
    ProgramService() = default;
    ~ProgramService();
    ProgramService(const ProgramService&) = delete;
    ProgramService& operator=(const ProgramService&) = delete;

    // Bumps the generation and starts a scan. On completion posts notifyMsg
    // with WPARAM=generation and LPARAM=PendingResult* (heap, UI owns delete).
    void Refresh(HWND notifyWnd, UINT notifyMsg);

    uint64_t CurrentGeneration() const { return generation_.load(); }

private:
    std::thread worker_;
    std::atomic<uint64_t> generation_{0};
};

} // namespace unst
