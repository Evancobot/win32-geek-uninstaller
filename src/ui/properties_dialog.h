#pragma once
#include <windows.h>

#include "core/program_item.h"

namespace unst {

// Read-only modal properties dialog, hand-built like the main window (no
// Win32 dialog resource). ShowModal() runs its own message loop and returns
// when the user closes it.
class PropertiesDialog {
public:
    // enrich may be null when no enrichment result has arrived yet.
    static void ShowModal(HINSTANCE instance, HWND owner,
                          const ProgramItem& item,
                          const EnrichInfo* enrich);
};

} // namespace unst
