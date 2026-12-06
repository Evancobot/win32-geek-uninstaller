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
    int windowW = 900;
    int windowH = 600;
    bool maximized = false;
};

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
