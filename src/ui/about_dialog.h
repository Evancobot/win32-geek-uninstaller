#pragma once
#include <windows.h>

namespace unst {

// Self-drawn modal About dialog (Geek-style: icon, version, description,
// clickable project homepage, Close button).
class AboutDialog {
public:
    static void ShowModal(HINSTANCE instance, HWND owner);
};

} // namespace unst
