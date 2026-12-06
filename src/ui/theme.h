#pragma once
#include <windows.h>

namespace unst {

// Resolved palette for the active color scheme. Classic Win32 controls are
// owner-colored against these values so the whole shell shares one look.
struct UiTheme {
    bool dark = false;
    COLORREF windowBg = RGB(255, 255, 255);
    COLORREF controlBg = RGB(255, 255, 255);
    COLORREF text = RGB(23, 23, 23);
    COLORREF mutedText = RGB(110, 110, 110);
    COLORREF selectedBg = RGB(204, 228, 247);
    COLORREF selectedText = RGB(23, 23, 23);
    COLORREF headerBg = RGB(243, 243, 243);
    COLORREF border = RGB(218, 218, 218);
    COLORREF accent = RGB(0, 120, 215);
};

// Settings::colorScheme -> effective mode; "system" follows the AppsUseLightTheme
// registry value under HKCU.
bool ResolveDark(int colorScheme);

// Process-wide active palette; main window refreshes it on scheme switch.
void SetDark(bool dark);
bool IsDark();
const UiTheme& Theme();

// Dark immersive title bar (DWM attribute 20/19; no-op on older builds).
void ApplyDarkFrame(HWND hwnd, bool dark);

} // namespace unst
