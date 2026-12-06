#include "ui/properties_dialog.h"

#include <commctrl.h>

#include <string>
#include <vector>

#include "infra/string_utils.h"

namespace unst {

namespace {

constexpr wchar_t kDlgClass[] = L"UnstPropertiesDialog";
constexpr int kCloseId = 5001;

struct Row {
    const wchar_t* label;
    std::wstring value;
};

const wchar_t* RootLabel(RegRoot root) {
    switch (root) {
    case RegRoot::Hklm64:
        return L"HKLM 64\x4F4D";  // HKLM 64位
    case RegRoot::Hklm32:
        return L"HKLM 32\x4F4D (WOW64)";  // HKLM 32位 (WOW64)
    case RegRoot::Hkcu:
        return L"HKCU \x7528\x6237";  // HKCU 用户
    case RegRoot::Msi:
        return L"MSI \x4EA7\x54C1";  // MSI 产品
    case RegRoot::Store:
        return L"Microsoft Store";
    }
    return L"?";
}

const wchar_t* SourceLabel(SizeSource s) {
    switch (s) {
    case SizeSource::Measured:
        return L"\x5B9E\x65F6\x6D4B\x91CF";  // 实时测量
    case SizeSource::Cached:
        return L"\x7F13\x5B58";  // 缓存
    case SizeSource::Estimated:
        return L"\x6CE8\x518C\x8868\x4F30\x8BA1";  // 注册表估计
    case SizeSource::None:
        break;
    }
    return L"\x672A\x77E5";  // 未知
}

std::wstring OrPlaceholder(const std::wstring& s) {
    return s.empty() ? std::wstring(L"-") : s;
}

struct DialogState {
    HINSTANCE instance;
    HWND owner;
    std::vector<Row> rows;
    HFONT font;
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

        const int labelW = sx(108);
        const int pad = sx(14);
        const int rowH = sy(26);
        const int top = sy(12);
        int y = top;

        for (const auto& row : st->rows) {
            HWND label = ::CreateWindowExW(
                0, L"STATIC", row.label,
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
            0, L"BUTTON",
            L"\x5173\x95ED",  // 关闭
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            cs->cx - pad - sx(96), y + sy(6), sx(96), sy(28),
            hwnd, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCloseId)),
            st->instance, nullptr);
        ::SendMessageW(closeBtn, WM_SETFONT,
                       reinterpret_cast<WPARAM>(st->font), TRUE);
        return 0;
    }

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

    auto add = [&st](const wchar_t* label, std::wstring value) {
        st.rows.push_back(Row{label, std::move(value)});
    };

    add(L"\x540D\x79F0",  // 名称
        OrPlaceholder(item.displayName));
    add(L"\x7248\x672C",  // 版本
        OrPlaceholder(item.displayVersion));
    add(L"\x53D1\x884C\x5546",  // 发行商
        OrPlaceholder(item.publisher));
    add(L"\x5B89\x88C5\x65E5\x671F",  // 安装日期
        OrPlaceholder(strutil::FormatInstallDate(item.installDate)));

    std::wstring location = item.installLocation;
    if (location.empty() && enrich && !enrich->resolvedLocation.empty()) {
        location = enrich->resolvedLocation;
    }
    add(L"\x5B89\x88C5\x4F4D\x7F6E", OrPlaceholder(location));  // 安装位置

    add(L"\x5378\x8F7D\x547D\x4EE4",  // 卸载命令
        OrPlaceholder(item.uninstallString));

    std::wstring sizeText;
    if (enrich && enrich->sizeKnown) {
        sizeText = strutil::FormatSizeBytes(enrich->sizeBytes, true);
    } else if (enrich && enrich->sizeSource == SizeSource::Estimated
               && enrich->sizeBytes > 0) {
        sizeText = strutil::FormatSizeBytes(enrich->sizeBytes, false);
    } else if (item.estimatedSizeKB != 0) {
        sizeText = strutil::FormatSizeKB(item.estimatedSizeKB);
    } else {
        sizeText = L"-";
    }
    add(L"\x5927\x5C0F", sizeText);  // 大小

    SizeSource source = enrich ? enrich->sizeSource : SizeSource::None;
    if (source == SizeSource::None && item.estimatedSizeKB != 0) {
        source = SizeSource::Estimated;
    }
    add(L"\x6570\x636E\x6765\x6E90", SourceLabel(source));  // 数据来源

    add(L"\x6CE8\x518C\x8868\x6839", RootLabel(item.regRoot));  // 注册表根
    add(L"\x6761\x76EE\x952E\x540D", OrPlaceholder(item.keyName));  // 条目键名

    if (enrich && !enrich->iconPath.empty() && enrich->iconPath != L"-") {
        add(L"\x56FE\x6807\x6587\x4EF6",  // 图标文件
            enrich->iconPath);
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
        WS_EX_DLGMODALFRAME, kDlgClass,
        L"\x5C5E\x6027",  // 属性
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, width, height, owner, nullptr, instance, &st);
    if (!hwnd) return;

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
