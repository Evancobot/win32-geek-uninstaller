#include "ui/properties_dialog.h"

#include <commctrl.h>

#include <string>
#include <vector>

#include "infra/app_strings.h"
#include "infra/string_utils.h"
#include "ui/theme.h"

namespace unst {

namespace {

constexpr wchar_t kDlgClass[] = L"UnstPropertiesDialog";
constexpr int kCloseId = 5001;

struct Row {
    Sid label;
    std::wstring value;
};

Sid RootSid(RegRoot root) {
    switch (root) {
    case RegRoot::Hklm64: return Sid::RootHklm64;
    case RegRoot::Hklm32: return Sid::RootHklm32;
    case RegRoot::Hkcu:   return Sid::RootHkcu;
    case RegRoot::Msi:    return Sid::RootMsi;
    case RegRoot::Store:  return Sid::RootStore;
    }
    return Sid::PlaceholderDash;
}

Sid SourceSid(SizeSource s) {
    switch (s) {
    case SizeSource::Measured:  return Sid::SourceMeasured;
    case SizeSource::Cached:    return Sid::SourceCached;
    case SizeSource::Estimated: return Sid::SourceEstimated;
    case SizeSource::None:      break;
    }
    return Sid::SourceUnknown;
}

std::wstring OrPlaceholder(const std::wstring& s) {
    return s.empty() ? std::wstring(T(Sid::PlaceholderDash)) : s;
}

struct DialogState {
    HINSTANCE instance;
    HWND owner;
    std::vector<Row> rows;
    HFONT font;
    HBRUSH brush;
    bool done;
};

INT_PTR CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<DialogState*>(
        ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        st = static_cast<DialogState*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                            reinterpret_cast<LONG_PTR>(st));

        const int dpi = ::GetDpiForWindow(hwnd);
        auto sx = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
        auto sy = [dpi](int v) { return ::MulDiv(v, dpi, 96); };

        st->font = ::CreateFontW(-sy(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                 FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        st->brush = ::CreateSolidBrush(
            IsDark() ? Theme().controlBg : Theme().windowBg);

        const int labelW = sx(108);
        const int pad = sx(14);
        const int rowH = sy(26);
        const int top = sy(12);
        int y = top;

        for (const auto& row : st->rows) {
            HWND label = ::CreateWindowExW(
                0, L"STATIC", T(row.label),
                WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE,
                pad, y, labelW, sy(22), hwnd, nullptr, st->instance, nullptr);
            ::SendMessageW(label, WM_SETFONT,
                           reinterpret_cast<WPARAM>(st->font), TRUE);

            HWND value = ::CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", row.value.c_str(),
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_READONLY,
                pad + labelW + sx(8), y,
                cs->cx - pad * 2 - labelW - sx(8), sy(22),
                hwnd, nullptr, st->instance, nullptr);
            ::SendMessageW(value, WM_SETFONT,
                           reinterpret_cast<WPARAM>(st->font), TRUE);
            y += rowH;
        }

        HWND closeBtn = ::CreateWindowExW(
            0, L"BUTTON", T(Sid::BtnClose),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            cs->cx - pad - sx(96), y + sy(6), sx(96), sy(28),
            hwnd, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCloseId)),
            st->instance, nullptr);
        ::SendMessageW(closeBtn, WM_SETFONT,
                       reinterpret_cast<WPARAM>(st->font), TRUE);
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        if (IsDark()) {
            ::SetBkColor(hdc, Theme().controlBg);
            ::SetTextColor(hdc, Theme().text);
        } else {
            ::SetBkColor(hdc, Theme().windowBg);
            ::SetTextColor(hdc, Theme().text);
        }
        return reinterpret_cast<LRESULT>(st ? st->brush
                                            : ::GetStockObject(WHITE_BRUSH));
    }

    case WM_ERASEBKGND:
        if (!IsDark()) break;
        {
            RECT rc;
            ::GetClientRect(hwnd, &rc);
            HBRUSH b = ::CreateSolidBrush(Theme().windowBg);
            ::FillRect(reinterpret_cast<HDC>(wp), &rc, b);
            ::DeleteObject(b);
        }
        return 1;

    case WM_COMMAND:
        if (LOWORD(wp) == kCloseId) {
            ::DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_CLOSE:
        ::DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (st) {
            if (st->font) ::DeleteObject(st->font);
            if (st->brush) ::DeleteObject(st->brush);
            st->done = true;
        }
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void RegisterDialogClass(HINSTANCE instance) {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = &DlgProc;
    wc.hInstance = instance;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kDlgClass;
    ::RegisterClassExW(&wc);
    registered = true;
}

} // namespace

// static
void PropertiesDialog::ShowModal(HINSTANCE instance, HWND owner,
                                 const ProgramItem& item,
                                 const EnrichInfo* enrich) {
    RegisterDialogClass(instance);

    DialogState st;
    st.instance = instance;
    st.owner = owner;
    st.done = false;
    st.font = nullptr;
    st.brush = nullptr;

    auto add = [&st](Sid label, std::wstring value) {
        st.rows.push_back(Row{label, std::move(value)});
    };

    add(Sid::PropName, OrPlaceholder(item.displayName));
    add(Sid::PropVersion, OrPlaceholder(item.displayVersion));
    add(Sid::PropPublisher, OrPlaceholder(item.publisher));
    add(Sid::PropInstallDate,
        OrPlaceholder(strutil::FormatInstallDate(item.installDate)));

    std::wstring location = item.installLocation;
    if (location.empty() && enrich && !enrich->resolvedLocation.empty()) {
        location = enrich->resolvedLocation;
    }
    add(Sid::PropLocation, OrPlaceholder(location));
    add(Sid::PropUninstallCmd, OrPlaceholder(item.uninstallString));

    std::wstring sizeText;
    if (enrich && enrich->sizeKnown) {
        sizeText = strutil::FormatSizeBytes(enrich->sizeBytes, true);
    } else if (enrich && enrich->sizeSource == SizeSource::Estimated
               && enrich->sizeBytes > 0) {
        sizeText = strutil::FormatSizeBytes(enrich->sizeBytes, false);
    } else if (item.estimatedSizeKB != 0) {
        sizeText = strutil::FormatSizeKB(item.estimatedSizeKB);
    } else {
        sizeText = T(Sid::PlaceholderDash);
    }
    add(Sid::PropSize, sizeText);

    SizeSource source = enrich ? enrich->sizeSource : SizeSource::None;
    if (source == SizeSource::None && item.estimatedSizeKB != 0) {
        source = SizeSource::Estimated;
    }
    add(Sid::PropSizeSource, std::wstring(T(SourceSid(source))));
    add(Sid::PropRegRoot, std::wstring(T(RootSid(item.regRoot))));
    add(Sid::PropKeyName, OrPlaceholder(item.keyName));

    if (enrich && !enrich->iconPath.empty() && enrich->iconPath != L"-") {
        add(Sid::PropIconFile, enrich->iconPath);
    }

    const int dpi = owner ? ::GetDpiForWindow(owner) : 96;
    auto sx = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
    auto sy = [dpi](int v) { return ::MulDiv(v, dpi, 96); };

    const int width = sx(560);
    const int height = sy(70 + static_cast<int>(st.rows.size()) * 26 + 56);

    RECT rcOwner;
    ::GetWindowRect(owner, &rcOwner);
    const int x = rcOwner.left
        + ((rcOwner.right - rcOwner.left) - width) / 2;
    const int y = rcOwner.top
        + ((rcOwner.bottom - rcOwner.top) - height) / 4;

    HWND hwnd = ::CreateWindowExW(
        WS_EX_DLGMODALFRAME, kDlgClass, T(Sid::PropsTitle),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, width, height, owner, nullptr, instance, &st);
    if (!hwnd) return;
    ApplyDarkFrame(hwnd, IsDark());

    ::EnableWindow(owner, FALSE);
    MSG msg;
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!::IsDialogMessageW(hwnd, &msg)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
        }
        if (st.done) break;
    }
    ::EnableWindow(owner, TRUE);
    ::SetForegroundWindow(owner);
}

} // namespace unst
