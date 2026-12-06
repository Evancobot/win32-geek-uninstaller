#include "app/single_instance.h"

namespace unst {

namespace {
constexpr wchar_t kMutexName[] = L"Local\\Unst.SingleInstance.Mutex";
HANDLE g_mutex = nullptr;
}

UINT SingleInstanceMessage() {
    static const UINT msg = ::RegisterWindowMessageW(L"Unst.SingleInstance.Activate");
    return msg;
}

bool AcquireSingleInstance() {
    g_mutex = ::CreateMutexW(nullptr, FALSE, kMutexName);
    // A handle is still returned for an existing mutex; distinguish via last error.
    if (g_mutex && ::GetLastError() == ERROR_ALREADY_EXISTS) {
        ::CloseHandle(g_mutex);
        g_mutex = nullptr;
        return false;
    }
    return g_mutex != nullptr;
}

void SignalExistingInstance() {
    const UINT msg = SingleInstanceMessage();
    if (msg == 0) return;
    HWND hwnd = ::FindWindowW(nullptr, L"Unst");
    if (hwnd) {
        ::PostMessageW(hwnd, msg, 0, 0);
    }
}

} // namespace unst
