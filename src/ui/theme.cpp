#include "ui/theme.h"

#include <dwmapi.h>

namespace unst {

namespace {

constexpr int DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1 = 19;
constexpr int DWMWA_USE_IMMERSIVE_DARK_MODE = 20;

UiTheme g_theme;

bool SystemUsesDarkTheme() {
    HKEY hk = nullptr;
    if (::RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hk) != ERROR_SUCCESS) {
        return false;
    }
    DWORD value = 1;
    DWORD size = sizeof(value);
    const LSTATUS rc = ::RegQueryValueExW(hk, L"AppsUseLightTheme", nullptr,
                                          nullptr,
                                          reinterpret_cast<LPBYTE>(&value),
                                          &size);
    ::RegCloseKey(hk);
    return rc == ERROR_SUCCESS && value == 0;
}

} // namespace

bool ResolveDark(int colorScheme) {
    if (colorScheme == 1) return false;  // forced light
    if (colorScheme == 2) return true;   // forced dark
    return SystemUsesDarkTheme();        // 0 = follow system
}

void SetDark(bool dark) {
    g_theme = UiTheme{};
    g_theme.dark = dark;
    if (dark) {
        g_theme.windowBg = RGB(32, 32, 32);
        g_theme.controlBg = RGB(43, 43, 43);
        g_theme.text = RGB(241, 241, 241);
        g_theme.mutedText = RGB(176, 176, 176);
        g_theme.selectedBg = RGB(59, 86, 117);
        g_theme.selectedText = RGB(255, 255, 255);
        g_theme.headerBg = RGB(43, 43, 43);
        g_theme.border = RGB(70, 70, 70);
        g_theme.accent = RGB(77, 166, 235);
    }
}

bool IsDark() { return g_theme.dark; }
const UiTheme& Theme() { return g_theme; }

void ApplyDarkFrame(HWND hwnd, bool dark) {
    if (!::IsWindow(hwnd)) return;
    const BOOL enabled = dark ? TRUE : FALSE;
    // Prefer the 20H1+ attribute; fall back to the pre-release id.
    HRESULT hr = ::DwmSetWindowAttribute(
        hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &enabled, sizeof(enabled));
    if (FAILED(hr)) {
        ::DwmSetWindowAttribute(
            hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1,
            &enabled, sizeof(enabled));
    }
    // Recompute the non-client area so the caption repaints immediately.
    ::SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                       | SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

} // namespace unst
