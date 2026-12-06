#include "core/program_service.h"

namespace unst {

ProgramService::~ProgramService() {
    // Joining at destruction keeps object lifetime simple and avoids touching
    // UI state on a worker thread. Enumeration is a short, read-only scan.
    if (worker_.joinable()) worker_.join();
}

void ProgramService::Refresh(HWND notifyWnd, UINT notifyMsg) {
    if (worker_.joinable()) worker_.join();
    const uint64_t gen = generation_.fetch_add(1) + 1;

    worker_ = std::thread([notifyWnd, notifyMsg, gen]() {
        auto* pending = new PendingResult{
            gen, std::make_shared<EnumerationResult>(
                     ProgramEnumerator{}.Enumerate())};
        if (!::PostMessageW(notifyWnd, notifyMsg,
                            static_cast<WPARAM>(gen),
                            reinterpret_cast<LPARAM>(pending))) {
            delete pending;
        }
    });
}

} // namespace unst
