#include "infra/settings.h"

#include <shlobj.h>
#include <windows.h>

#include <fstream>
#include <ostream>
#include <sstream>
#include <string>

namespace unst {

namespace {

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH] = {};
    ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf);
    const auto pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : p.substr(0, pos);
}

std::wstring AppDataDir() {
    PWSTR raw = nullptr;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &raw))) {
        std::wstring p(raw);
        ::CoTaskMemFree(raw);
        return p + L"\\Unst";
    }
    return ExeDir();
}

std::string Narrow(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n - 1 : 0, '\0');
    if (n > 0) ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    return out;
}

// Tiny element reader: <Name>value</Name> inside a flat XML document.
std::string ReadTag(const std::string& xml, const std::string& tag) {
    const std::string open = "<" + tag + ">";
    const std::string close = "</" + tag + ">";
    const auto a = xml.find(open);
    if (a == std::string::npos) return {};
    const auto b = xml.find(close, a + open.size());
    if (b == std::string::npos) return {};
    return xml.substr(a + open.size(), b - (a + open.size()));
}

int ReadInt(const std::string& xml, const std::string& tag, int def) {
    const auto v = ReadTag(xml, tag);
    if (v.empty()) return def;
    try { return std::stoi(v); } catch (...) { return def; }
}

} // namespace

std::wstring SettingsStore::ConfigDir() {
    const std::wstring exe = ExeDir();
    const DWORD attr = ::GetFileAttributesW((exe + L"\\portable.flag").c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return exe;
    const std::wstring dir = AppDataDir();
    ::CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring SettingsStore::PrefsPath() {
    return ConfigDir() + L"\\prefs.xml";
}

Settings SettingsStore::Load() {
    Settings s;
    std::ifstream f(PrefsPath(), std::ios::binary);
    if (!f) return s;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string xml = ss.str();

    s.colorScheme   = ReadInt(xml, "ColorScheme", s.colorScheme);
    s.sortColumn    = ReadInt(xml, "SortColumn", s.sortColumn);
    s.sortAscending = ReadInt(xml, "SortAsc", s.sortAscending ? 1 : 0) != 0;
    s.language      = ReadInt(xml, "Language", s.language);
    s.lastCategory  = ReadInt(xml, "LastCategory", s.lastCategory);
    s.colWidthName  = ReadInt(xml, "ColWidthName", s.colWidthName);
    s.colWidthSize  = ReadInt(xml, "ColWidthSize", s.colWidthSize);
    s.colWidthDate  = ReadInt(xml, "ColWidthDate", s.colWidthDate);
    s.windowX       = ReadInt(xml, "WindowX", s.windowX);
    s.windowY       = ReadInt(xml, "WindowY", s.windowY);
    s.windowW       = ReadInt(xml, "WindowW", s.windowW);
    s.windowH       = ReadInt(xml, "WindowH", s.windowH);
    s.maximized     = ReadInt(xml, "Maximized", s.maximized ? 1 : 0) != 0;
    s.uiRevision    = ReadInt(xml, "UIRevision", 0);
    s.geometryPhysical =
        ReadInt(xml, "GeometryPhysical", 0) != 0;

    // Pre-revision builds (W1-W3) saved oversized window rects; drop their
    // geometry so the new compact Geek-like default applies once.
    if (s.uiRevision < kCurrentUiRevision) {
        s.windowX = -1;
        s.windowY = -1;
        s.windowW = 780;
        s.windowH = 520;
        s.maximized = false;
        s.uiRevision = kCurrentUiRevision;
        s.geometryPhysical = false;  // defaults above are logical pixels
    }
    return s;
}

void SettingsStore::Save(const Settings& s) {
    std::ostringstream xml;
    xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<UnstPrefs version=\"1\">\n"
        << "  <ColorScheme>" << s.colorScheme << "</ColorScheme>\n"
        << "  <SortColumn>" << s.sortColumn << "</SortColumn>\n"
        << "  <SortAsc>" << (s.sortAscending ? 1 : 0) << "</SortAsc>\n"
        << "  <Language>" << s.language << "</Language>\n"
        << "  <LastCategory>" << s.lastCategory << "</LastCategory>\n"
        << "  <ColWidthName>" << s.colWidthName << "</ColWidthName>\n"
        << "  <ColWidthSize>" << s.colWidthSize << "</ColWidthSize>\n"
        << "  <ColWidthDate>" << s.colWidthDate << "</ColWidthDate>\n"
        << "  <WindowX>" << s.windowX << "</WindowX>\n"
        << "  <WindowY>" << s.windowY << "</WindowY>\n"
        << "  <WindowW>" << s.windowW << "</WindowW>\n"
        << "  <WindowH>" << s.windowH << "</WindowH>\n"
        << "  <Maximized>" << (s.maximized ? 1 : 0) << "</Maximized>\n"
        << "  <UIRevision>" << s.uiRevision << "</UIRevision>\n"
        << "  <GeometryPhysical>" << (s.geometryPhysical ? 1 : 0)
        << "</GeometryPhysical>\n"
        << "</UnstPrefs>\n";

    const std::wstring path = PrefsPath();
    const std::wstring tmp = path + L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (out) {
            out << xml.str();
            out.close();
            ::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }
}

} // namespace unst
