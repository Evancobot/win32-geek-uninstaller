#pragma once
#include <string>

namespace unst {

struct Settings {
    int colorScheme = 0;          // 0=system 1=light 2=dark
    int sortColumn = 0;           // 0=name 1=size 2=date
    bool sortAscending = true;
    int language = 0;             // 0=zh-CN 1=en-US
    int lastCategory = 0;         // 0=Apps 1=System 2=Hidden
    int colWidthName = 380;
    int colWidthSize = 110;
    int colWidthDate = 140;
    int windowX = -1;
    int windowY = -1;
    // Geek-like compact default; logical pixels, scaled by DPI at use time.
    int windowW = 780;
    int windowH = 520;
    bool maximized = false;
    int uiRevision = 0;           // UI layout generation; old geometry reset on bump
    bool geometryPhysical = false; // windowW/H already stored as physical pixels
};

// Bumped when the shell layout changes so stale/huge saved geometry is dropped.
constexpr int kCurrentUiRevision = 1;

// prefs.xml under %APPDATA%\Unst; if portable.flag exists next to the exe,
// prefs.xml is stored next to the exe instead. Read failures fall back to
// defaults and never block startup.
class SettingsStore {
public:
    static std::wstring ConfigDir();
    static std::wstring PrefsPath();

    static Settings Load();
    static void Save(const Settings& s);
};

} // namespace unst
