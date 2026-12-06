#include <windows.h>
#include <shellapi.h>
#include <objbase.h>

#include <io.h>
#include <fcntl.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#include "app/single_instance.h"
#include "ui/main_window.h"
#include "core/program_item.h"
#include "infra/string_utils.h"
#include "platform/program_enumerator.h"

namespace {

using unst::EnumerationResult;
using unst::ProgramEnumerator;
using unst::ProgramItem;
using unst::RegRoot;

const wchar_t* RootName(RegRoot root) {
    switch (root) {
    case RegRoot::Hklm64: return L"HKLM64";
    case RegRoot::Hklm32: return L"HKLM32";
    case RegRoot::Hkcu:   return L"HKCU";
    case RegRoot::Msi:    return L"MSI";
    case RegRoot::Store:  return L"STORE";
    }
    return L"?";
}

const wchar_t* CategoryName(unst::Category c) {
    switch (c) {
    case unst::Category::Apps:   return L"Apps";
    case unst::Category::System: return L"System";
    case unst::Category::Hidden: return L"Hidden";
    }
    return L"?";
}

void WriteLine(const std::wstring& line) {
    // Emit UTF-8 directly through the OS stdout handle. This avoids iostream
    // state differences between an attached console and a redirected pipe.
    std::string bytes;
    if (!line.empty()) {
        const int n = ::WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1,
                                            nullptr, 0, nullptr, nullptr);
        bytes.resize(n > 0 ? n - 1 : 0);
        if (n > 0) {
            ::WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1,
                                  bytes.data(), n, nullptr, nullptr);
        }
    }
    bytes.push_back('\n');
    HANDLE h = ::GetStdHandle(STD_OUTPUT_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        ::WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()),
                    &written, nullptr);
    }
}

// unst --list [--json] : headless, read-only enumeration for scripts/CI.
int RunList(bool json) {
    const EnumerationResult r = ProgramEnumerator{}.Enumerate();

    if (json) {
        WriteLine(L"{");
        WriteLine(L"  \"stats\": {");
        wchar_t buf[256] = {};
        std::swprintf(buf, 256,
                      L"    \"raw\": %d,\n    \"hklm64\": %d,\n"
                      L"    \"hklm32\": %d,\n    \"hkcu\": %d,\n"
                      L"    \"msi\": %d,\n    \"deduped\": %zu",
                      r.rawCount, r.countHklm64, r.countHklm32,
                      r.countHkcu, r.countMsi, r.items.size());
        WriteLine(buf);
        WriteLine(L"  },");
        WriteLine(L"  \"items\": [");
        for (size_t i = 0; i < r.items.size(); ++i) {
            const ProgramItem& it = r.items[i];
            const wchar_t* sourceName = L"None";
            switch (it.sizeSource) {
            case unst::SizeSource::Estimated: sourceName = L"Estimated"; break;
            case unst::SizeSource::Measured:  sourceName = L"Measured";  break;
            case unst::SizeSource::Cached:    sourceName = L"Cached";    break;
            case unst::SizeSource::None:      break;
            }
            std::wstring line =
                L"    {\"id\":\"" + unst::strutil::EscapeJson(it.id)
                + L"\",\"root\":\"" + RootName(it.regRoot)
                + L"\",\"category\":\"" + CategoryName(it.category)
                + L"\",\"name\":\""
                + unst::strutil::EscapeJson(it.displayName)
                + L"\",\"version\":\""
                + unst::strutil::EscapeJson(it.displayVersion)
                + L"\",\"publisher\":\""
                + unst::strutil::EscapeJson(it.publisher)
                + L"\",\"estimatedSizeKB\":"
                + std::to_wstring(it.estimatedSizeKB)
                + L",\"sizeBytes\":"
                + std::to_wstring(it.sizeBytes)
                + L",\"sizeKnown\":"
                + (it.sizeKnown ? L"true" : L"false")
                + L",\"sizeSource\":\"" + sourceName
                + L"\",\"iconPath\":\""
                + unst::strutil::EscapeJson(it.iconPath)
                + L"\",\"installDate\":\""
                + unst::strutil::EscapeJson(it.installDate)
                + L"\",\"installLocation\":\""
                + unst::strutil::EscapeJson(it.installLocation)
                + L"\"}" + (i + 1 < r.items.size() ? L"," : L"");
            WriteLine(line);
        }
        WriteLine(L"  ]");
        WriteLine(L"}");
        return 0;
    }

    wchar_t head[256] = {};
    std::swprintf(
        head, 256,
        L"raw=%d  hklm64=%d  hklm32=%d  hkcu=%d  msi=%d  deduped=%zu",
        r.rawCount, r.countHklm64, r.countHklm32, r.countHkcu,
        r.countMsi, r.items.size());
    WriteLine(head);
    WriteLine(L"-----------------------------------------------------------");
    for (const auto& it : r.items) {
        std::wstring row;
        row.reserve(256);
        wchar_t prefix[64] = {};
        std::swprintf(prefix, 64, L"[%-7s][%-6s] ",
                      RootName(it.regRoot), CategoryName(it.category));
        row += prefix;
        row += it.displayName;
        wchar_t tail[256] = {};
        std::swprintf(tail, 256, L"  %8u KB  %ls  %ls",
                      it.estimatedSizeKB,
                      it.displayVersion.c_str(),
                      it.publisher.c_str());
        row += tail;
        WriteLine(row);
    }
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR cmdLine,
                    int showCmd) {
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(cmdLine, &argc);
    std::vector<std::wstring> args;
    if (argv) {
        args.assign(argv, argv + argc);
        ::LocalFree(argv);
    }

    bool wantJson = false;
    bool readOnly = false;
    for (const auto& a : args) {
        if (a == L"--json") wantJson = true;
        else if (a == L"--readonly") readOnly = true;
    }
    (void)readOnly;  // whole build is read-only until W4

    // Either --list or --json enters the headless CLI path; --json implies
    // JSON formatting, plain --list uses the human-readable table.
    const bool wantCli = wantJson
        || std::find(args.begin(), args.end(), L"--list") != args.end();
    if (wantCli) {
        return RunList(wantJson);
    }

    if (!unst::AcquireSingleInstance()) {
        unst::SignalExistingInstance();
        return 0;
    }

    // STA on the UI thread for shell icon/link APIs; workers initialize
    // their own COM apartments.
    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int exitCode = 0;
    {
        unst::MainWindow window;
        if (!window.Create(hInstance, showCmd)) {
            ::CoUninitialize();
            return 1;
        }

        ACCEL accels[] = {
            {FVIRTKEY, VK_F5, static_cast<WORD>(unst::IDM_REFRESH)}
        };
        HACCEL hAccel = ::CreateAcceleratorTableW(accels, 1);

        MSG msg;
        while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!::TranslateAcceleratorW(window.Handle(), hAccel, &msg)) {
                ::TranslateMessage(&msg);
                ::DispatchMessageW(&msg);
            }
        }
        exitCode = static_cast<int>(msg.wParam);
    }
    ::CoUninitialize();
    return exitCode;
}
