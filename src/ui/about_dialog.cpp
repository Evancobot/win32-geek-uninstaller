#include "ui/about_dialog.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include "infra/app_strings.h"
#include "ui/theme.h"

namespace unst {

namespace {

constexpr wchar_t kDlgClass[] = L"UnstAboutDialog";
constexpr int kCloseId = 5101;
const wchar_t kHomepageUrl[] =
    L"https://github.com/Evancobot/win32-geek-uninstaller";

struct AboutState {
    HINSTANCE instance;
    HWND owner;
    HFONT titleFont;
    HFONT bodyFont;
    HICON icon;
    bool done;
    bool linkHover;
};

void PaintContent(HWND hwnd, const AboutState& st) {
    PAINTSTRUCT ps;
    HDC hdc = ::BeginPaint(hwnd, &ps);

    const UiTheme& th = Theme();
    RECT rc;
    ::GetClientRect(hwnd, &rc);
    HBRUSH bg = ::CreateSolidBrush(th.windowBg);
    ::FillRect(hdc, &rc, bg);
    ::DeleteObject(bg);

    const int dpi = ::GetDpiForWindow(hwnd);
    auto sx = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
    auto sy = [dpi](int v) { return ::MulDiv(v, dpi, 96); };

    ::SetBkMode(hdc, TRANSPARENT);

    // Large generic application icon on the left.
    if (st.icon) {
        ::DrawIconEx(hdc, sx(22), sy(20), st.icon,
                     sx(48), sy(48), 0, nullptr, DI_NORMAL);
    }

    const int textX = sx(88);
    ::SetTextColor(hdc, th.text);
    ::SelectObject(hdc, st.titleFont);
    RECT titleRc = rc;
    titleRc.left = textX;
    titleRc.top = sy(20);
    titleRc.right = rc.right - sx(20);
    titleRc.bottom = sy(52);
    ::DrawTextW(hdc, T(Sid::AboutVersion), -1, &titleRc,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    ::SelectObject(hdc, st.bodyFont);
    ::SetTextColor(hdc, th.mutedText);
    RECT bodyRc = rc;
    bodyRc.left = textX;
    bodyRc.top = sy(54);
    bodyRc.right = rc.right - sx(22);
    bodyRc.bottom = sy(128);
    const std::wstring body =
        std::wstring(T(Sid::AboutDescription)) + L"\r\n"
        + T(Sid::AboutCleanRoom) + L"\r\n" + T(Sid::AboutStage);
    ::DrawTextW(hdc, body.c_str(), -1, &bodyRc, DT_LEFT | DT_WORDBREAK);

    // Homepage link, drawn in accent color with an underline on hover.
    ::SetTextColor(hdc, th.accent);
    RECT linkRc = rc;
    linkRc.left = sx(22);
    linkRc.top = sy(132);
    linkRc.right = rc.right - sx(22);
    linkRc.bottom = sy(158);
    UINT linkFormat = DT_LEFT | DT_SINGLELINE;
    if (st.linkHover) linkFormat |= DT_MODIFYSTRING;
    ::DrawTextW(hdc, T(Sid::AboutHomepage), -1, &linkRc, linkFormat);
    if (st.linkHover) {
        SIZE ext = {};
        ::GetTextExtentPoint32W(hdc, T(Sid::AboutHomepage),
                                static_cast<int>(::wcslen(T(Sid::AboutHomepage))),
                                &ext);
        ::MoveToEx(hdc, linkRc.left, linkRc.top + sy(18), nullptr);
        ::LineTo(hdc, linkRc.left + ext.cx, linkRc.top + sy(18));
    }

    ::EndPaint(hwnd, &ps);
}

INT_PTR CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<AboutState*>(
        ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        st = static_cast<AboutState*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                            reinterpret_cast<LONG_PTR>(st));

        const int dpi = ::GetDpiForWindow(hwnd);
        auto sy = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
        st->titleFont = ::CreateFontW(-sy(18), 0, 0, 0, FW_SEMIBOLD, FALSE,
                                      FALSE, FALSE, DEFAULT_CHARSET,
                                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      CLEARTYPE_QUALITY,
                                      DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        st->bodyFont = ::CreateFontW(-sy(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                     FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                     CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                     DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

        st->icon = reinterpret_cast<HICON>(::LoadImageW(
            nullptr, IDI_APPLICATION, IMAGE_ICON,
            ::GetSystemMetricsForDpi(SM_CXICON, dpi),
            ::GetSystemMetricsForDpi(SM_CYICON, dpi), LR_SHARED));

        HWND closeBtn = ::CreateWindowExW(
            0, L"BUTTON", T(Sid::BtnClose),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            cs->cx - ::MulDiv(110, dpi, 96) - ::MulDiv(18, dpi, 96),
            cs->cy - ::MulDiv(44, dpi, 96),
            ::MulDiv(96, dpi, 96), ::MulDiv(28, dpi, 96),
            hwnd, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCloseId)),
            st->instance, nullptr);
        ::SendMessageW(closeBtn, WM_SETFONT,
                       reinterpret_cast<WPARAM>(st->bodyFont), TRUE);
        return 0;
    }

    case WM_CTLCOLORBTN:
    case WM_CTLCOLORSTATIC: {
        if (!IsDark()) break;
        HDC hdc = reinterpret_cast<HDC>(wp);
        ::SetBkColor(hdc, Theme().controlBg);
        ::SetTextColor(hdc, Theme().text);
        return reinterpret_cast<LRESULT>(::GetStockObject(NULL_BRUSH));
    }

    case WM_MOUSEMOVE: {
        const int dpi = ::GetDpiForWindow(hwnd);
        auto sy = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
        RECT link = {::MulDiv(18, dpi, 96), sy(130),
                     ::MulDiv(400, dpi, 96), sy(160)};
        const POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        const bool hover = ::PtInRect(&link, pt) != 0;
        if (hover != st->linkHover) {
            st->linkHover = hover;
            ::SetCursor(::LoadCursorW(nullptr,
                                      hover ? IDC_HAND : IDC_ARROW));
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        const int dpi = ::GetDpiForWindow(hwnd);
        auto sy = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
        RECT link = {::MulDiv(18, dpi, 96), sy(130),
                     ::MulDiv(400, dpi, 96), sy(160)};
        const POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (::PtInRect(&link, pt)) {
            ::ShellExecuteW(hwnd, L"open", kHomepageUrl, nullptr, nullptr,
                            SW_SHOWNORMAL);
        }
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
            if (st->titleFont) ::DeleteObject(st->titleFont);
            if (st->bodyFont) ::DeleteObject(st->bodyFont);
            st->done = true;
        }
        ::PostQuitMessage(0);
        return 0;

    case WM_ERASEBKGND:
        return 1;  // WM_PAINT fills the whole client area

    case WM_PAINT:
        if (st) PaintContent(hwnd, *st);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void RegisterAboutClass(HINSTANCE instance) {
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
void AboutDialog::ShowModal(HINSTANCE instance, HWND owner) {
    RegisterAboutClass(instance);

    AboutState st;
    st.instance = instance;
    st.owner = owner;
    st.titleFont = nullptr;
    st.bodyFont = nullptr;
    st.icon = nullptr;
    st.done = false;
    st.linkHover = false;

    const int dpi = owner ? ::GetDpiForWindow(owner) : 96;
    auto sx = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
    auto sy = [dpi](int v) { return ::MulDiv(v, dpi, 96); };
    const int width = sx(440);
    const int height = sy(230);

    RECT rcOwner;
    ::GetWindowRect(owner, &rcOwner);
    const int x = rcOwner.left
        + ((rcOwner.right - rcOwner.left) - width) / 2;
    const int y = rcOwner.top
        + ((rcOwner.bottom - rcOwner.top) - height) / 4;

    HWND hwnd = ::CreateWindowExW(
        WS_EX_DLGMODALFRAME, kDlgClass, T(Sid::AboutTitle),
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
