#include "ui/main_window.h"

#include <commdlg.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <fstream>
#include <string>

#include "app/single_instance.h"
#include "infra/app_strings.h"
#include "infra/string_utils.h"
#include "platform/size_calculator.h"
#include "ui/about_dialog.h"
#include "ui/properties_dialog.h"
#include "ui/theme.h"

namespace unst {

namespace {

constexpr wchar_t kClassName[] = L"UnstMainWindow";
constexpr int kSearchId = 3001;
constexpr int kListId = 4001;
constexpr int kStatusId = 4002;
const wchar_t kHomepageUrl[] =
    L"https://github.com/Evancobot/win32-geek-uninstaller";
const wchar_t kUninstallTail[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";

int ScaleX(int v, int dpi) { return ::MulDiv(v, dpi, 96); }
int ScaleY(int v, int dpi) { return ::MulDiv(v, dpi, 96); }

// Registry path for an entry's "Open in Registry Editor" action.
std::wstring RegistryPathFor(const ProgramItem& item) {
    switch (item.regRoot) {
    case RegRoot::Hklm64:
        return std::wstring(L"HKLM\\") + kUninstallTail + L"\\" + item.keyName;
    case RegRoot::Hklm32:
        return std::wstring(L"HKLM\\") + kUninstallTail + L"\\" + item.keyName;
    case RegRoot::Hkcu:
        return std::wstring(L"HKCU\\") + kUninstallTail + L"\\" + item.keyName;
    case RegRoot::Msi:
        return L"HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
               L"\\Installer\\UserData\\S-1-5-18\\Products\\" + item.keyName
               + L"\\InstallProperties";
    case RegRoot::Store:
        break;
    }
    return {};
}

LRESULT CALLBACK SearchSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                UINT_PTR /*subclassId*/,
                                DWORD_PTR /*refData*/) {
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        ::SetWindowTextW(h, L"");
        ::SendMessageW(::GetParent(h), WM_COMMAND,
                       MAKEWPARAM(kSearchId, EN_CHANGE), 0);
        return 0;
    }
    if (msg == WM_CHAR && wp == VK_TAB) {
        ::SetFocus(::GetParent(h));
        return 0;
    }
    return ::DefSubclassProc(h, msg, wp, lp);
}

} // namespace

MainWindow::~MainWindow() {
    if (font_) ::DeleteObject(font_);
    if (darkBrush_) ::DeleteObject(darkBrush_);
    if (iconList_) ImageList_Destroy(iconList_);
}

void MainWindow::RegisterClass(HINSTANCE hInstance) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = &MainWindow::WndProcThunk;
    wc.hInstance = hInstance;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = ::CreateSolidBrush(Theme().windowBg);
    wc.lpszClassName = kClassName;
    wc.hIcon = ::LoadIconW(nullptr, IDI_APPLICATION);
    ::RegisterClassExW(&wc);
}

bool MainWindow::Create(HINSTANCE hInstance, int showCmd) {
    instance_ = hInstance;
    settings_ = SettingsStore::Load();
    // Load() may migrate stale geometry in place; keep the in-memory revision
    // current so the first graceful exit persists it instead of reverting to 0.
    settings_.uiRevision = kCurrentUiRevision;
    enrichCache_ = EnrichCache::Load();
    activeCategory_ = settings_.lastCategory;
    dpi_ = static_cast<int>(::GetDpiForWindow(::GetDesktopWindow()));

    SetLanguage(static_cast<AppLanguage>(settings_.language));
    SetDark(ResolveDark(settings_.colorScheme));

    RegisterClass(hInstance);
    ApplyFont();

    // First run / migration defaults describe the desired CLIENT size in
    // logical pixels; grow them to a window rect so the usable area is compact
    // regardless of DPI/caption thickness. Restored geometry is already a
    // physical outer rect and is reused verbatim.
    int x = settings_.windowX;
    int y = settings_.windowY;
    int w = settings_.windowW;
    int h = settings_.windowH;
    if (!settings_.geometryPhysical) {
        const int clientW = ScaleX(w, dpi_);
        const int clientH = ScaleY(h, dpi_);
        RECT rc{0, 0, clientW, clientH};
        ::AdjustWindowRectEx(&rc, WS_OVERLAPPEDWINDOW, FALSE, 0);
        w = rc.right - rc.left;
        h = rc.bottom - rc.top;
    }
    if (x < 0 || y < 0) {
        RECT work = {};
        ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        x = work.left + ((work.right - work.left) - w) / 2;
        y = work.top + ((work.bottom - work.top) - h) / 3;
    } else {
        // Keep the title bar reachable even if the saved monitor is gone.
        RECT work = {};
        ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        x = std::max<int>(work.left, std::min<int>(x, work.right - 120));
        y = std::max<int>(work.top, std::min<int>(y, work.bottom - 80));
    }

    hwnd_ = ::CreateWindowExW(
        0, kClassName, T(Sid::AppTitle),
        WS_OVERLAPPEDWINDOW, x, y, w, h,
        nullptr, nullptr, hInstance, this);
    if (!hwnd_) return false;

    ApplyDarkFrame(hwnd_, IsDark());
    CreateControls();
    BuildMenu();
    UpdateMenuState();
    LayoutControls();
    ApplyCategory(activeCategory_);

    if (settings_.maximized) {
        ::ShowWindow(hwnd_, SW_MAXIMIZE);
    } else {
        ::ShowWindow(hwnd_, showCmd);
    }
    ::UpdateWindow(hwnd_);
    StartRefresh();
    return true;
}

LRESULT CALLBACK MainWindow::WndProcThunk(HWND hwnd, UINT msg,
                                          WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCT*>(lp);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                            reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(
            ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(hwnd, msg, wp, lp);
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void MainWindow::ApplyFont() {
    if (font_) ::DeleteObject(font_);
    const int px = -::MulDiv(9, dpi_, 72);
    font_ = ::CreateFontW(px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                          DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void MainWindow::ApplyTheme() {
    SetDark(ResolveDark(settings_.colorScheme));
    ApplyDarkFrame(hwnd_, IsDark());

    if (darkBrush_) {
        ::DeleteObject(darkBrush_);
        darkBrush_ = nullptr;
    }

    // Status bar: dark panel background (text color follows via SB_SETTEXT redraw).
    if (IsDark()) {
        ::SendMessageW(statusBar_, SB_SETBKCOLOR, 0,
                       static_cast<LPARAM>(Theme().headerBg));
    } else {
        ::SendMessageW(statusBar_, SB_SETBKCOLOR, 0,
                       static_cast<LPARAM>(CLR_DEFAULT));
    }
    UpdateStatusBar();
    // Re-register the window background brush; owner-draw controls read
    // Theme() directly on their color/custom-draw messages.
    ::SetClassLongPtrW(hwnd_, GCLP_HBRBACKGROUND,
                       reinterpret_cast<LONG_PTR>(
                           ::CreateSolidBrush(Theme().windowBg)));
    ::InvalidateRect(hwnd_, nullptr, TRUE);
    ::InvalidateRect(listView_, nullptr, TRUE);
    ::InvalidateRect(statusBar_, nullptr, TRUE);
    ::InvalidateRect(searchBox_, nullptr, TRUE);
    UpdateHeaderArrows();
}

void MainWindow::ApplyLanguage() {
    SetLanguage(static_cast<AppLanguage>(settings_.language));
    ::SetWindowTextW(hwnd_, T(Sid::AppTitle));

    // Rebuild columns with localized headers (widths are preserved).
    const int w0 = ListView_GetColumnWidth(listView_, 0);
    const int w1 = ListView_GetColumnWidth(listView_, 1);
    const int w2 = ListView_GetColumnWidth(listView_, 2);
    const Sid ids[3] = {Sid::ColName, Sid::ColSize, Sid::ColDate};
    for (int i = 0; i < 3; ++i) {
        LVCOLUMNW col = {LVCF_TEXT};
        col.pszText = const_cast<LPWSTR>(T(ids[i]));
        ListView_SetColumn(listView_, i, &col);
    }
    ListView_SetColumnWidth(listView_, 0, w0);
    ListView_SetColumnWidth(listView_, 1, w1);
    ListView_SetColumnWidth(listView_, 2, w2);

    ::DestroyMenu(::GetMenu(hwnd_));
    BuildMenu();
    UpdateMenuState();
    ::DrawMenuBar(hwnd_);
    UpdateStatusBar();
    UpdateHeaderArrows();
    ::InvalidateRect(hwnd_, nullptr, TRUE);
}

void MainWindow::CreateControls() {
    INITCOMMONCONTROLSEX icc = {sizeof(icc)};
    icc.dwICC = ICC_WIN95_CLASSES | ICC_BAR_CLASSES;
    ::InitCommonControlsEx(&icc);

    searchBox_ = ::CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        0, 0, 10, 10, hwnd_,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kSearchId)),
        instance_, nullptr);
    ::SetWindowSubclass(searchBox_, &SearchSubclass, 0,
                        reinterpret_cast<DWORD_PTR>(this));

    listView_ = ::CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA
            | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP,
        0, 0, 10, 10, hwnd_,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kListId)),
        instance_, nullptr);
    ListView_SetExtendedListViewStyle(
        listView_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER
                       | LVS_EX_LABELTIP);

    iconList_ = ImageList_Create(ScaleX(16, dpi_), ScaleY(18, dpi_),
                                 ILC_COLOR32, 64, 32);
    ListView_SetImageList(listView_, iconList_, LVSIL_SMALL);

    SHFILEINFOW sfi = {};
    if (::SHGetFileInfoW(L"x.exe", FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
                         SHGFI_USEFILEATTRIBUTES | SHGFI_ICON
                             | SHGFI_SMALLICON) && sfi.hIcon) {
        genericIconIndex_ = ImageList_AddIcon(iconList_, sfi.hIcon);
        ::DestroyIcon(sfi.hIcon);
    }

    LVCOLUMNW col = {LVCF_FMT | LVCF_WIDTH | LVCF_TEXT};
    col.fmt = LVCFMT_LEFT;
    col.cx = settings_.colWidthName;
    col.pszText = const_cast<LPWSTR>(T(Sid::ColName));
    ListView_InsertColumn(listView_, 0, &col);
    col.cx = settings_.colWidthSize;
    col.pszText = const_cast<LPWSTR>(T(Sid::ColSize));
    ListView_InsertColumn(listView_, 1, &col);
    col.cx = settings_.colWidthDate;
    col.pszText = const_cast<LPWSTR>(T(Sid::ColDate));
    ListView_InsertColumn(listView_, 2, &col);

    statusBar_ = ::CreateWindowExW(
        0, STATUSCLASSNAMEW, L"",
        WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
        0, 0, 0, 0, hwnd_,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kStatusId)),
        instance_, nullptr);
    if (IsDark()) {
        ::SendMessageW(statusBar_, SB_SETBKCOLOR, 0,
                       static_cast<LPARAM>(Theme().headerBg));
    }

    for (HWND ctl : {searchBox_, listView_, statusBar_}) {
        ::SendMessageW(ctl, WM_SETFONT,
                       reinterpret_cast<WPARAM>(font_), TRUE);
    }
}

void MainWindow::BuildMenu() {
    HMENU bar = ::CreateMenu();

    // --- File -------------------------------------------------------------
    HMENU fileMenu = ::CreatePopupMenu();
    ::AppendMenuW(fileMenu, MF_STRING, IDM_EXPORT_HTML, T(Sid::FileExportHtml));
    ::AppendMenuW(fileMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(fileMenu, MF_STRING, IDM_EXIT, T(Sid::FileExit));
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(fileMenu),
                  T(Sid::MenuFile));

    // --- Action -----------------------------------------------------------
    HMENU actionMenu = ::CreatePopupMenu();
    ::AppendMenuW(actionMenu, MF_STRING, IDM_UNINSTALL, T(Sid::ActionUninstall));
    ::AppendMenuW(actionMenu, MF_STRING, IDM_MODIFY, T(Sid::ActionModify));
    ::AppendMenuW(actionMenu, MF_STRING, IDM_FORCE_REMOVAL, T(Sid::ActionForce));
    ::AppendMenuW(actionMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(actionMenu, MF_STRING, IDM_REMOVE_ENTRY, T(Sid::ActionDeleteEntry));
    ::AppendMenuW(actionMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(actionMenu, MF_STRING, IDM_OPEN_REGISTRY, T(Sid::ActionOpenRegistry));
    ::AppendMenuW(actionMenu, MF_STRING, IDM_OPEN_FOLDER, T(Sid::ActionOpenFolder));
    ::AppendMenuW(actionMenu, MF_STRING, IDM_OPEN_WEBSITE, T(Sid::ActionOpenWebsite));
    ::AppendMenuW(actionMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(actionMenu, MF_STRING, IDM_PROPERTIES, T(Sid::ActionProperties));
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(actionMenu),
                  T(Sid::MenuAction));

    // --- View -------------------------------------------------------------
    HMENU viewMenu = ::CreatePopupMenu();
    ::AppendMenuW(viewMenu, MF_STRING, IDM_VIEW_APPS, T(Sid::ViewApps));
    ::AppendMenuW(viewMenu, MF_STRING, IDM_VIEW_SYSTEM, T(Sid::ViewSystem));
    ::AppendMenuW(viewMenu, MF_STRING, IDM_VIEW_HIDDEN, T(Sid::ViewHidden));
    ::AppendMenuW(viewMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(viewMenu, MF_STRING, IDM_REFRESH, T(Sid::ViewRefresh));
    ::AppendMenuW(viewMenu, MF_SEPARATOR, 0, nullptr);

    HMENU themeMenu = ::CreatePopupMenu();
    ::AppendMenuW(themeMenu, MF_STRING, IDM_THEME_SYSTEM, T(Sid::ThemeSystem));
    ::AppendMenuW(themeMenu, MF_STRING, IDM_THEME_LIGHT, T(Sid::ThemeLight));
    ::AppendMenuW(themeMenu, MF_STRING, IDM_THEME_DARK, T(Sid::ThemeDark));
    ::AppendMenuW(viewMenu, MF_POPUP | MF_STRING,
                  reinterpret_cast<UINT_PTR>(themeMenu), T(Sid::ViewTheme));

    HMENU langMenu = ::CreatePopupMenu();
    ::AppendMenuW(langMenu, MF_STRING, IDM_LANG_ZH, T(Sid::LangZh));
    ::AppendMenuW(langMenu, MF_STRING, IDM_LANG_EN, T(Sid::LangEn));
    ::AppendMenuW(viewMenu, MF_POPUP | MF_STRING,
                  reinterpret_cast<UINT_PTR>(langMenu), T(Sid::ViewLanguage));
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(viewMenu),
                  T(Sid::MenuView));

    // --- Help -------------------------------------------------------------
    HMENU helpMenu = ::CreatePopupMenu();
    ::AppendMenuW(helpMenu, MF_STRING, IDM_ABOUT, T(Sid::HelpAbout));
    ::AppendMenuW(helpMenu, MF_STRING, IDM_HOMEPAGE, T(Sid::HelpHomepage));
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(helpMenu),
                  T(Sid::MenuHelp));

    ::SetMenu(hwnd_, bar);
}

void MainWindow::UpdateMenuState() {
    HMENU bar = ::GetMenu(hwnd_);
    if (!bar) return;

    // Radio marks for category (submenu index 1 = Action, 2 = View).
    HMENU viewMenu = ::GetSubMenu(bar, 2);
    if (viewMenu) {
        ::CheckMenuRadioItem(viewMenu, IDM_VIEW_APPS, IDM_VIEW_HIDDEN,
                             IDM_VIEW_APPS + activeCategory_, MF_BYCOMMAND);
        ::CheckMenuItem(viewMenu,
                        IDM_THEME_SYSTEM + settings_.colorScheme,
                        MF_BYCOMMAND | MF_CHECKED);
        const UINT langId =
            settings_.language == static_cast<int>(AppLanguage::EnUS)
                ? IDM_LANG_EN : IDM_LANG_ZH;
        ::CheckMenuItem(viewMenu, langId, MF_BYCOMMAND | MF_CHECKED);
    }

    // Action items that operate on a selection get disabled without one.
    HMENU actionMenu = ::GetSubMenu(bar, 1);
    if (actionMenu) {
        const bool hasSel = SelectedItem() != nullptr;
        const UINT selItems[] = {
            IDM_UNINSTALL, IDM_MODIFY, IDM_FORCE_REMOVAL, IDM_REMOVE_ENTRY,
            IDM_OPEN_REGISTRY, IDM_OPEN_FOLDER, IDM_OPEN_WEBSITE,
            IDM_PROPERTIES};
        for (UINT id : selItems) {
            ::EnableMenuItem(actionMenu, id,
                             MF_BYCOMMAND | (hasSel ? MF_ENABLED : MF_GRAYED));
        }
    }
}

void MainWindow::LayoutControls() {
    RECT rc;
    ::GetClientRect(hwnd_, &rc);
    const int pad = ScaleX(10, dpi_);
    const int editH = ScaleY(24, dpi_);
    const int searchW = ScaleX(230, dpi_);

    // Geek layout: only a search box on top, list fills the rest.
    ::MoveWindow(searchBox_, rc.right - searchW - pad, pad,
                 searchW, editH, TRUE);

    RECT sbRect = {};
    ::GetWindowRect(statusBar_, &sbRect);
    int sbH = sbRect.bottom - sbRect.top;
    if (sbH <= 0) sbH = ScaleY(22, dpi_);
    ::SendMessageW(statusBar_, WM_SIZE, 0, 0);

    const int listTop = pad;
    ::MoveWindow(listView_, pad, listTop,
                 rc.right - pad * 2,
                 rc.bottom - listTop - sbH - ScaleY(6, dpi_), TRUE);

    int parts[] = {static_cast<int>((rc.right - pad * 2) * 0.55), -1};
    ::SendMessageW(statusBar_, SB_SETPARTS, 2,
                   reinterpret_cast<LPARAM>(parts));
}

void MainWindow::ApplyCategory(int category) {
    activeCategory_ = category;
    settings_.lastCategory = category;
    UpdateMenuState();
    Refilter();
}

void MainWindow::StartRefresh() {
    ::SetWindowTextW(statusBar_, T(Sid::StatusEnumerating));
    service_.Refresh(hwnd_, WM_UNST_ENUMDONE);
}

void MainWindow::OnEnumDone(WPARAM wp, LPARAM lp) {
    auto* pending = reinterpret_cast<PendingResult*>(lp);
    if (!pending) return;
    if (wp != service_.CurrentGeneration()) {
        delete pending;  // stale scan, generation moved on
        return;
    }
    lastShownGeneration_ = pending->generation;
    result_ = pending->result;
    delete pending;
    Refilter();

    // Kick off size measurement + icon resolution on the worker pool.
    enrichInfo_.clear();
    enrichment_.Refresh(result_, enrichCache_, hwnd_, WM_UNST_ENRICH);
    lastEnrichGeneration_ = enrichment_.CurrentGeneration();
}

void MainWindow::OnEnrich(WPARAM wp, LPARAM lp) {
    auto* p = reinterpret_cast<PendingEnrich*>(lp);
    if (!p) return;
    if (wp != lastEnrichGeneration_) {
        delete p;  // superseded by a newer enumeration
        return;
    }

    EnrichInfo info;
    info.sizeBytes = p->sizeBytes;
    info.sizeKnown = p->sizeKnown;
    info.sizeSource = p->sizeSource;
    info.resolvedLocation = p->resolvedLocation;
    info.locationMtime = p->locationMtime;
    info.iconPath = p->iconPath;
    info.iconIndex = p->iconIndex;
    enrichInfo_[p->id] = info;
    delete p;

    // Redraw only currently visible rows; virtual list keeps this O(visible).
    const int top = ListView_GetTopIndex(listView_);
    int perPage = ListView_GetCountPerPage(listView_);
    if (perPage <= 0) perPage = 1;
    ListView_RedrawItems(listView_, top, top + perPage - 1);
    UpdateStatusBar();
    FlushProducedCache();
}

void MainWindow::FlushProducedCache() {
    auto produced = enrichment_.TakeProducedEntries();
    if (produced.empty()) return;
    for (const auto& e : produced) enrichCache_.Put(e);
    // Persist in batches rather than once per item (hundreds of items).
    if (++cacheSaveCounter_ >= 16) {
        enrichCache_.Save();
        cacheSaveCounter_ = 0;
    }
}

int MainWindow::IconIndexFor(const ProgramItem& item,
                             const EnrichInfo* enrich) const {
    const auto cached = iconIndices_.find(item.id);
    if (cached != iconIndices_.end()) return cached->second;

    HICON hIcon = nullptr;
    const std::wstring& path =
        enrich ? enrich->iconPath : item.iconPath;
    const int index = enrich ? enrich->iconIndex : item.iconIndex;
    if (!path.empty() && path != L"-") {
        HICON hSmall = nullptr;
        HICON hLarge = nullptr;
        if (::ExtractIconExW(path.c_str(), index, &hLarge, &hSmall, 1) >= 1) {
            hIcon = hSmall ? hSmall : hLarge;
            if (hSmall && hLarge && hSmall != hLarge) ::DestroyIcon(hLarge);
        }
    }

    int imageIndex = genericIconIndex_;
    if (hIcon) {
        imageIndex = ImageList_AddIcon(iconList_, hIcon);
        ::DestroyIcon(hIcon);
        if (imageIndex < 0) imageIndex = genericIconIndex_;
    }
    // const_cast: the lookup map is a memo, logically immutable per item.
    const_cast<MainWindow*>(this)->iconIndices_[item.id] = imageIndex;
    return imageIndex;
}

void MainWindow::Refilter() {
    viewItems_.clear();
    if (result_) {
        const Category wanted = static_cast<Category>(activeCategory_);
        for (const auto& item : result_->items) {
            if (item.category != wanted) continue;
            if (!searchText_.empty()
                && !strutil::ContainsIgnoreCase(item.displayName, searchText_)
                && !strutil::ContainsIgnoreCase(item.publisher, searchText_)) {
                continue;
            }
            viewItems_.push_back(&item);
        }
    }
    SortItems();
    RebuildList();
    UpdateStatusBar();
}

void MainWindow::SortItems() {
    const bool asc = settings_.sortAscending;
    const int col = settings_.sortColumn;
    auto effectiveKB = [this](const ProgramItem* p) -> uint64_t {
        const auto it = enrichInfo_.find(p->id);
        if (it != enrichInfo_.end() && it->second.sizeBytes > 0) {
            return it->second.sizeBytes / 1024ull;
        }
        return p->estimatedSizeKB;
    };
    std::sort(viewItems_.begin(), viewItems_.end(),
              [col, asc, this, effectiveKB](const ProgramItem* a,
                                            const ProgramItem* b) {
                  int cmp = 0;
                  if (col == 1) {
                      const uint64_t sa = effectiveKB(a);
                      const uint64_t sb = effectiveKB(b);
                      cmp = sa < sb ? -1 : sa > sb ? 1 : 0;
                  } else if (col == 2) {
                      cmp = ::CompareStringOrdinal(
                                a->installDate.c_str(), -1,
                                b->installDate.c_str(), -1, FALSE);
                      if (cmp == CSTR_LESS_THAN) cmp = -1;
                      else if (cmp == CSTR_GREATER_THAN) cmp = 1;
                      else cmp = 0;
                  } else {
                      cmp = ::CompareStringOrdinal(
                                a->displayName.c_str(), -1,
                                b->displayName.c_str(), -1, TRUE);
                      if (cmp == CSTR_LESS_THAN) cmp = -1;
                      else if (cmp == CSTR_GREATER_THAN) cmp = 1;
                      else cmp = 0;
                  }
                  return asc ? cmp < 0 : cmp > 0;
              });
}

void MainWindow::RebuildList() {
    // With LVS_OWNERDATA the count is the only state; LVN_GETEMPTYMARKUP
    // supplies the centered empty-state markup automatically.
    ListView_SetItemCountEx(listView_,
                            static_cast<int>(viewItems_.size()), 0);
    ::InvalidateRect(listView_, nullptr, TRUE);
}

std::wstring MainWindow::CellText(const ProgramItem& item,
                                  int column) const {
    switch (column) {
    case 0: return item.displayName;
    case 1: {
        const auto it = enrichInfo_.find(item.id);
        if (it != enrichInfo_.end()
            && (it->second.sizeKnown || it->second.sizeBytes > 0)) {
            return strutil::FormatSizeBytes(it->second.sizeBytes,
                                            it->second.sizeKnown);
        }
        return strutil::FormatSizeKB(item.estimatedSizeKB);
    }
    case 2: return strutil::FormatInstallDate(item.installDate);
    default: return {};
    }
}

void MainWindow::UpdateStatusBar() {
    if (!result_) return;
    const auto n = viewItems_.size();
    uint64_t totalBytes = 0;
    bool anyKnown = false;
    for (const auto* p : viewItems_) {
        const auto it = enrichInfo_.find(p->id);
        if (it != enrichInfo_.end() && it->second.sizeBytes > 0) {
            totalBytes += it->second.sizeBytes;
            anyKnown = true;
        } else {
            totalBytes += static_cast<uint64_t>(p->estimatedSizeKB) * 1024ull;
        }
    }
    const std::wstring sizeText =
        strutil::FormatSizeBytes(totalBytes, anyKnown);

    wchar_t left[256] = {};
    std::swprintf(left, 256,
                  searchText_.empty() ? T(Sid::StatusTotal)
                                      : T(Sid::StatusFiltered),
                  n, sizeText.c_str());
    ::SendMessageW(statusBar_, SB_SETTEXTW, 0,
                   reinterpret_cast<LPARAM>(left));

    wchar_t right[256] = {};
    std::swprintf(
        right, 256,
        L"64\x4F4D %d  |  32\x4F4D %d  |  \x7528\x6237 %d  |  MSI %d  |  \x53BB\x91CD\x540E %d",
        result_->countHklm64, result_->countHklm32, result_->countHkcu,
        result_->countMsi, static_cast<int>(result_->items.size()));
    ::SendMessageW(statusBar_, SB_SETTEXTW, 1,
                   reinterpret_cast<LPARAM>(right));
}

void MainWindow::UpdateHeaderArrows() {
    HWND header = ListView_GetHeader(listView_);
    if (!header) return;
    const wchar_t up = 0x25B2;    // black up-pointing triangle
    const wchar_t down = 0x25BC;  // black down-pointing triangle
    const Sid base[3] = {Sid::ColName, Sid::ColSize, Sid::ColDate};
    for (int i = 0; i < 3; ++i) {
        std::wstring label = T(base[i]);
        if (i == settings_.sortColumn) {
            label += settings_.sortAscending ? std::wstring(L"  ") + up
                                             : std::wstring(L"  ") + down;
        }
        LVCOLUMNW col = {LVCF_TEXT};
        col.pszText = label.data();
        ListView_SetColumn(listView_, i, &col);
    }
    ::InvalidateRect(header, nullptr, TRUE);
}

const ProgramItem* MainWindow::SelectedItem() const {
    const int sel = ListView_GetNextItem(listView_, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= static_cast<int>(viewItems_.size()))
        return nullptr;
    return viewItems_[sel];
}

void MainWindow::OnSearchChanged() {
    wchar_t buf[256] = {};
    ::GetWindowTextW(searchBox_, buf, 256);
    searchText_ = strutil::Trim(buf);
    Refilter();
}

void MainWindow::OnColumnClick(int column) {
    if (settings_.sortColumn == column) {
        settings_.sortAscending = !settings_.sortAscending;
    } else {
        settings_.sortColumn = column;
        settings_.sortAscending = true;
    }
    SortItems();
    UpdateHeaderArrows();
    ListView_RedrawItems(listView_, 0,
                         static_cast<int>(viewItems_.size()) - 1);
}

void MainWindow::OpenSelectedFolder() {
    const ProgramItem* item = SelectedItem();
    if (!item) {
        ::MessageBoxW(hwnd_, T(Sid::MsgNoSelection), T(Sid::AppTitle),
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::wstring location = item->installLocation;
    if (location.empty()) {
        const auto it = enrichInfo_.find(item->id);
        if (it != enrichInfo_.end()) location = it->second.resolvedLocation;
    }
    if (location.empty()) {
        location = SizeCalculator::InferInstallLocation(item->uninstallString);
    }
    if (location.empty()
        || ::GetFileAttributesW(location.c_str()) == INVALID_FILE_ATTRIBUTES) {
        ::MessageBoxW(hwnd_, T(Sid::MsgNoFolder), T(Sid::AppTitle),
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    ::ShellExecuteW(hwnd_, L"explore", location.c_str(), nullptr, nullptr,
                    SW_SHOWNORMAL);
}

void MainWindow::OpenSelectedRegistry() {
    const ProgramItem* item = SelectedItem();
    if (!item) {
        ::MessageBoxW(hwnd_, T(Sid::MsgNoSelection), T(Sid::AppTitle),
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    const std::wstring target = RegistryPathFor(*item);
    if (target.empty()) {
        ::MessageBoxW(hwnd_, T(Sid::MsgNoRegistry), T(Sid::AppTitle),
                      MB_OK | MB_ICONWARNING);
        return;
    }
    // regedit understands a "Computer\<path>" argument and selects the key
    // when the last-used key is remembered; passing the full path is enough.
    const std::wstring arg = L"\"" + target + L"\"";
    HINSTANCE rc = ::ShellExecuteW(hwnd_, L"open", L"regedit.exe",
                                   arg.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(rc) <= 32) {
        ::MessageBoxW(hwnd_, T(Sid::MsgNoRegistry), T(Sid::AppTitle),
                      MB_OK | MB_ICONWARNING);
    }
}

void MainWindow::OpenSelectedWebsite() {
    const ProgramItem* item = SelectedItem();
    if (!item) {
        ::MessageBoxW(hwnd_, T(Sid::MsgNoSelection), T(Sid::AppTitle),
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (item->urlInfoAbout.empty()) {
        ::MessageBoxW(hwnd_, T(Sid::MsgNoWebsite), T(Sid::AppTitle),
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    ::ShellExecuteW(hwnd_, L"open", item->urlInfoAbout.c_str(), nullptr,
                    nullptr, SW_SHOWNORMAL);
}

void MainWindow::ExportHtml() {
    wchar_t pathBuf[MAX_PATH] = {};
    OPENFILENAMEW ofn = {sizeof(ofn)};
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = T(Sid::ExportHtmlFilter);
    ofn.lpstrFile = pathBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = T(Sid::ExportDialogTitle);
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrDefExt = L"html";
    ::wcscpy_s(pathBuf, MAX_PATH, T(Sid::ExportDefaultName));
    if (!::GetSaveFileNameW(&ofn)) return;

    std::ofstream out(pathBuf, std::ios::binary | std::ios::trunc);
    if (!out) {
        ::MessageBoxW(hwnd_, T(Sid::ExportFailed), T(Sid::AppTitle),
                      MB_OK | MB_ICONERROR);
        return;
    }

    auto esc = [](const std::wstring& s) -> std::string {
        std::string u8 = strutil::WidenToUtf8(s);
        std::string out8;
        out8.reserve(u8.size() + 16);
        for (char c : u8) {
            switch (c) {
            case '&': out8 += "&amp;"; break;
            case '<': out8 += "&lt;"; break;
            case '>': out8 += "&gt;"; break;
            case '"': out8 += "&quot;"; break;
            default: out8.push_back(c); break;
            }
        }
        return out8;
    };

    out << "<!DOCTYPE html>\n<html lang=\""
        << (GetLanguage() == AppLanguage::EnUS ? "en" : "zh-CN")
        << "\">\n<head>\n<meta charset=\"utf-8\">\n"
        << "<title>Unst export</title>\n"
        << "<style>body{font-family:'Segoe UI',sans-serif;margin:24px;color:#222}"
        << "table{border-collapse:collapse;width:100%}"
        << "th,td{border:1px solid #ddd;padding:6px 10px;text-align:left;font-size:13px}"
        << "th{background:#f3f3f3}</style>\n</head>\n<body>\n"
        << "<h2>Unst</h2>\n<table>\n<tr><th>"
        << (GetLanguage() == AppLanguage::EnUS ? "Program" : "程序名称")
        << "</th><th>"
        << (GetLanguage() == AppLanguage::EnUS ? "Version" : "版本")
        << "</th><th>"
        << (GetLanguage() == AppLanguage::EnUS ? "Publisher" : "发行商")
        << "</th><th>"
        << (GetLanguage() == AppLanguage::EnUS ? "Size" : "大小")
        << "</th><th>"
        << (GetLanguage() == AppLanguage::EnUS ? "Installed On" : "安装日期")
        << "</th></tr>\n";

    for (const auto* p : viewItems_) {
        const auto it = enrichInfo_.find(p->id);
        std::wstring size;
        if (it != enrichInfo_.end()
            && (it->second.sizeKnown || it->second.sizeBytes > 0)) {
            size = strutil::FormatSizeBytes(it->second.sizeBytes,
                                            it->second.sizeKnown);
        } else {
            size = strutil::FormatSizeKB(p->estimatedSizeKB);
        }
        out << "<tr><td>" << esc(p->displayName)
            << "</td><td>" << esc(p->displayVersion)
            << "</td><td>" << esc(p->publisher)
            << "</td><td>" << esc(size)
            << "</td><td>" << esc(strutil::FormatInstallDate(p->installDate))
            << "</td></tr>\n";
    }
    out << "</table>\n</body>\n</html>\n";
    out.close();

    wchar_t prompt[1024] = {};
    std::swprintf(prompt, 1024, T(Sid::ExportDonePrompt), viewItems_.size(),
                  pathBuf);
    if (::MessageBoxW(hwnd_, prompt, T(Sid::ExportDoneTitle),
                      MB_YESNO | MB_ICONQUESTION) == IDYES) {
        ::ShellExecuteW(hwnd_, L"open", pathBuf, nullptr, nullptr,
                        SW_SHOWNORMAL);
    }
}

void MainWindow::ShowSelectedProperties() {
    const ProgramItem* item = SelectedItem();
    if (!item) return;
    const auto it = enrichInfo_.find(item->id);
    const EnrichInfo* enrich =
        it == enrichInfo_.end() ? nullptr : &it->second;
    PropertiesDialog::ShowModal(instance_, hwnd_, *item, enrich);
}

void MainWindow::ShowContextMenu(int screenX, int screenY) {
    const ProgramItem* item = SelectedItem();
    HMENU menu = ::CreatePopupMenu();
    const UINT on = MF_STRING;
    const UINT off = MF_STRING | MF_GRAYED;
    const UINT st = item ? on : off;
    ::AppendMenuW(menu, st, IDM_UNINSTALL, T(Sid::ActionUninstall));
    ::AppendMenuW(menu, st, IDM_MODIFY, T(Sid::ActionModify));
    ::AppendMenuW(menu, st, IDM_FORCE_REMOVAL, T(Sid::ActionForce));
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, st, IDM_REMOVE_ENTRY, T(Sid::ActionDeleteEntry));
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, st, IDM_OPEN_REGISTRY, T(Sid::ActionOpenRegistry));
    ::AppendMenuW(menu, st, IDM_OPEN_FOLDER, T(Sid::ActionOpenFolder));
    ::AppendMenuW(menu, st, IDM_OPEN_WEBSITE, T(Sid::ActionOpenWebsite));
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, st, IDM_PROPERTIES, T(Sid::ActionProperties));
    const int cmd = ::TrackPopupMenu(
        menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        screenX, screenY, 0, hwnd_, nullptr);
    ::DestroyMenu(menu);
    if (cmd) ::SendMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
}

void MainWindow::OpenAboutDialog() {
    AboutDialog::ShowModal(instance_, hwnd_);
}

void MainWindow::SaveSettingsOnExit() {
    WINDOWPLACEMENT wp = {sizeof(wp)};
    ::GetWindowPlacement(hwnd_, &wp);
    settings_.maximized = (wp.showCmd == SW_MAXIMIZE);

    // Under PerMonitorV2, GetWindowRect may report DPI-virtualized bounds.
    // DWM extended-frame bounds return the true physical outer rectangle.
    RECT r;
    if (FAILED(::DwmGetWindowAttribute(hwnd_, DWMWA_EXTENDED_FRAME_BOUNDS,
                                       &r, sizeof(r)))) {
        ::GetWindowRect(hwnd_, &r);
    }
    settings_.windowX = r.left;
    settings_.windowY = r.top;
    settings_.windowW = r.right - r.left;
    settings_.windowH = r.bottom - r.top;
    settings_.geometryPhysical = true;
    settings_.colWidthName = ListView_GetColumnWidth(listView_, 0);
    settings_.colWidthSize = ListView_GetColumnWidth(listView_, 1);
    settings_.colWidthDate = ListView_GetColumnWidth(listView_, 2);
    SettingsStore::Save(settings_);
}

LRESULT MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        if (statusBar_ && listView_) LayoutControls();
        return 0;

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize.x = ScaleX(560, dpi_);
        mmi->ptMinTrackSize.y = ScaleY(380, dpi_);
        return 0;
    }

    case WM_DPICHANGED: {
        const int newDpi = HIWORD(wp);
        dpi_ = newDpi;
        ApplyFont();
        for (HWND ctl : {searchBox_, listView_, statusBar_}) {
            ::SendMessageW(ctl, WM_SETFONT,
                           reinterpret_cast<WPARAM>(font_), TRUE);
        }
        auto* suggested = reinterpret_cast<RECT*>(lp);
        ::SetWindowPos(hwnd, nullptr,
                       suggested->left, suggested->top,
                       suggested->right - suggested->left,
                       suggested->bottom - suggested->top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
        LayoutControls();
        return 0;
    }

    // Dark theme for classic controls.
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        if (!IsDark()) break;
        HDC hdc = reinterpret_cast<HDC>(wp);
        ::SetBkColor(hdc, Theme().controlBg);
        ::SetTextColor(hdc, Theme().text);
        if (!darkBrush_) darkBrush_ = ::CreateSolidBrush(Theme().controlBg);
        return reinterpret_cast<LRESULT>(darkBrush_);
    }

    case WM_ERASEBKGND: {
        if (!IsDark()) break;
        RECT rc;
        ::GetClientRect(hwnd, &rc);
        HBRUSH b = ::CreateSolidBrush(Theme().windowBg);
        ::FillRect(reinterpret_cast<HDC>(wp), &rc, b);
        ::DeleteObject(b);
        return 1;
    }

    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm->idFrom == kListId) {
            if (nm->code == NM_CUSTOMDRAW) {
                auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lp);
                switch (cd->nmcd.dwDrawStage) {
                case CDDS_PREPAINT:
                    return CDRF_NOTIFYITEMDRAW;
                case CDDS_ITEMPREPAINT: {
                    const bool selected =
                        (cd->nmcd.uItemState & CDIS_SELECTED) != 0;
                    if (IsDark()) {
                        cd->clrTextBk = selected ? Theme().selectedBg
                                                 : Theme().windowBg;
                        cd->clrText = selected ? Theme().selectedText
                                               : Theme().text;
                    } else if (selected) {
                        cd->clrTextBk = Theme().selectedBg;
                        cd->clrText = Theme().selectedText;
                    }
                    return CDRF_DODEFAULT;
                }
                default:
                    return CDRF_DODEFAULT;
                }
            }
            if (nm->code == LVN_GETDISPINFOW) {
                auto* di = reinterpret_cast<NMLVDISPINFOW*>(lp);
                const int idx = di->item.iItem;
                if (idx >= 0 && idx < static_cast<int>(viewItems_.size())) {
                    const ProgramItem& item = *viewItems_[idx];
                    if (di->item.mask & LVIF_TEXT) {
                        const std::wstring text =
                            CellText(item, di->item.iSubItem);
                        ::wcsncpy_s(di->item.pszText, di->item.cchTextMax,
                                    text.c_str(), _TRUNCATE);
                    }
                    if (di->item.mask & LVIF_IMAGE) {
                        const auto it = enrichInfo_.find(item.id);
                        const EnrichInfo* enrich =
                            it == enrichInfo_.end() ? nullptr : &it->second;
                        di->item.iImage = IconIndexFor(item, enrich);
                    }
                }
                return 0;
            }
            if (nm->code == LVN_COLUMNCLICK) {
                auto* cc = reinterpret_cast<NMLISTVIEW*>(lp);
                OnColumnClick(cc->iSubItem);
                return 0;
            }
            if (nm->code == NM_DBLCLK) {
                ShowSelectedProperties();
                return 0;
            }
            if (nm->code == LVN_ITEMCHANGED) {
                UpdateMenuState();
                return 0;
            }
            if (nm->code == LVN_ODCACHEHINT) {
                return 0;
            }
            if (nm->code == LVN_GETEMPTYMARKUP) {
                auto* em = reinterpret_cast<NMLVEMPTYMARKUP*>(lp);
                const wchar_t* hint = searchText_.empty()
                    ? T(Sid::EmptyNoPrograms)
                    : T(Sid::EmptyNoMatch);
                ::wcsncpy_s(em->szMarkup, _countof(em->szMarkup),
                            hint, _TRUNCATE);
                em->dwFlags = EMF_CENTERED;
                return TRUE;
            }
        }
        // Header custom draw: dark background + light text.
        if (nm->idFrom == 0 && nm->code == NM_CUSTOMDRAW && IsDark()) {
            auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lp);
            if (cd->dwDrawStage == CDDS_PREPAINT) {
                RECT rc = cd->rc;
                HBRUSH b = ::CreateSolidBrush(Theme().headerBg);
                ::FillRect(cd->hdc, &rc, b);
                ::DeleteObject(b);
                ::SetTextColor(cd->hdc, Theme().text);
                ::SetBkMode(cd->hdc, TRANSPARENT);
                return CDRF_DODEFAULT;
            }
        }
        break;
    }

    case WM_COMMAND: {
        const UINT id = LOWORD(wp);
        if (id == kSearchId && HIWORD(wp) == EN_CHANGE) {
            OnSearchChanged();
            return 0;
        }
        switch (id) {
        case IDM_REFRESH:
            StartRefresh();
            return 0;
        case IDM_EXIT:
            ::DestroyWindow(hwnd);
            return 0;
        case IDM_ABOUT:
            OpenAboutDialog();
            return 0;
        case IDM_HOMEPAGE:
            ::ShellExecuteW(hwnd, L"open", kHomepageUrl, nullptr, nullptr,
                            SW_SHOWNORMAL);
            return 0;
        case IDM_EXPORT_HTML:
            ExportHtml();
            return 0;
        case IDM_VIEW_APPS:
            ApplyCategory(0);
            return 0;
        case IDM_VIEW_SYSTEM:
            ApplyCategory(1);
            return 0;
        case IDM_VIEW_HIDDEN:
            ApplyCategory(2);
            return 0;
        case IDM_OPEN_FOLDER:
            OpenSelectedFolder();
            return 0;
        case IDM_OPEN_REGISTRY:
            OpenSelectedRegistry();
            return 0;
        case IDM_OPEN_WEBSITE:
            OpenSelectedWebsite();
            return 0;
        case IDM_PROPERTIES:
            ShowSelectedProperties();
            return 0;
        case IDM_THEME_SYSTEM:
        case IDM_THEME_LIGHT:
        case IDM_THEME_DARK:
            settings_.colorScheme =
                static_cast<int>(id - IDM_THEME_SYSTEM);
            SettingsStore::Save(settings_);
            ApplyTheme();
            UpdateMenuState();
            return 0;
        case IDM_LANG_ZH:
        case IDM_LANG_EN:
            settings_.language = (id == IDM_LANG_EN) ? 1 : 0;
            SettingsStore::Save(settings_);
            ApplyLanguage();
            return 0;
        case IDM_UNINSTALL:
        case IDM_MODIFY:
        case IDM_FORCE_REMOVAL:
        case IDM_REMOVE_ENTRY:
            ::MessageBoxW(hwnd, T(Sid::MsgComingSoon), T(Sid::AppTitle),
                          MB_OK | MB_ICONINFORMATION);
            return 0;
        default:
            break;
        }
        break;
    }

    case WM_UNST_ENUMDONE:
        OnEnumDone(wp, lp);
        return 0;

    case WM_UNST_ENRICH:
        OnEnrich(wp, lp);
        return 0;

    case WM_CONTEXTMENU: {
        const auto menuHwnd = reinterpret_cast<HWND>(wp);
        if (menuHwnd == listView_) {
            const int sx = GET_X_LPARAM(lp);
            const int sy = GET_Y_LPARAM(lp);
            if (sx == -1 && sy == -1) {
                // Keyboard invocation: anchor at the selected row's center.
                const int sel =
                    ListView_GetNextItem(listView_, -1, LVNI_SELECTED);
                if (sel < 0) break;
                RECT rc;
                ListView_GetItemRect(listView_, sel, &rc, LVIR_BOUNDS);
                POINT pt{(rc.left + rc.right) / 2,
                         (rc.top + rc.bottom) / 2};
                ::ClientToScreen(listView_, &pt);
                ShowContextMenu(pt.x, pt.y);
            } else {
                ShowContextMenu(sx, sy);
            }
        }
        return 0;
    }

    case WM_SYSKEYDOWN:
        if (wp == VK_RETURN && (::GetKeyState(VK_MENU) & 0x8000)) {
            ShowSelectedProperties();
            return 0;
        }
        break;

    case WM_KEYDOWN:
        if (wp == VK_F5) {
            StartRefresh();
            return 0;
        }
        if (wp == VK_DELETE && (::GetKeyState(VK_SHIFT) & 0x8000)) {
            ::MessageBeep(MB_OK);
            return 0;
        }
        break;

    case WM_DESTROY:
        SaveSettingsOnExit();
        FlushProducedCache();
        enrichCache_.Save();
        ::PostQuitMessage(0);
        return 0;

    default:
        if (msg == SingleInstanceMessage()) {
            ::ShowWindow(hwnd, SW_RESTORE);
            ::SetForegroundWindow(hwnd);
            return 0;
        }
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace unst
