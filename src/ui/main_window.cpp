#include "ui/main_window.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>

#include "app/single_instance.h"
#include "infra/string_utils.h"
#include "platform/size_calculator.h"
#include "ui/properties_dialog.h"

namespace unst {

namespace {

constexpr wchar_t kClassName[] = L"UnstMainWindow";
constexpr int kSearchId = 3001;

int ScaleX(int v, int dpi) { return ::MulDiv(v, dpi, 96); }
int ScaleY(int v, int dpi) { return ::MulDiv(v, dpi, 96); }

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
    if (iconList_) ImageList_Destroy(iconList_);
}

void MainWindow::RegisterClass(HINSTANCE hInstance) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = &MainWindow::WndProcThunk;
    wc.hInstance = hInstance;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kClassName;
    wc.hIcon = ::LoadIconW(nullptr, IDI_APPLICATION);
    ::RegisterClassExW(&wc);
}

bool MainWindow::Create(HINSTANCE hInstance, int showCmd) {
    instance_ = hInstance;
    settings_ = SettingsStore::Load();
    enrichCache_ = EnrichCache::Load();
    activeCategory_ = settings_.lastCategory;
    dpi_ = static_cast<int>(
        ::GetDpiForWindow(::GetDesktopWindow()));

    RegisterClass(hInstance);
    ApplyFont();

    const int x = settings_.windowX >= 0 ? settings_.windowX
                                         : CW_USEDEFAULT;
    const int y = settings_.windowY >= 0 ? settings_.windowY
                                         : CW_USEDEFAULT;

    hwnd_ = ::CreateWindowExW(
        0, kClassName, L"Unst",
        WS_OVERLAPPEDWINDOW, x, y,
        ScaleX(settings_.windowW, dpi_), ScaleY(settings_.windowH, dpi_),
        nullptr, nullptr, hInstance, this);
    if (!hwnd_) return false;

    CreateControls();
    BuildMenu();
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

void MainWindow::CreateControls() {
    INITCOMMONCONTROLSEX icc = {sizeof(icc)};
    icc.dwICC = ICC_WIN95_CLASSES | ICC_BAR_CLASSES;
    ::InitCommonControlsEx(&icc);

    btnUninstall_ = ::CreateWindowExW(
        0, L"BUTTON", L"\x5378\x8F7D",  // 卸载
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
        0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDM_UNINSTALL)),
        instance_, nullptr);

    btnRefresh_ = ::CreateWindowExW(
        0, L"BUTTON", L"\x5237\x65B0",  // 刷新
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
        0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDM_REFRESH)),
        instance_, nullptr);

    searchBox_ = ::CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kSearchId)),
        instance_, nullptr);
    ::SetWindowSubclass(searchBox_, &SearchSubclass, 0,
                        reinterpret_cast<DWORD_PTR>(this));

    categoryBar_ = ::CreateWindowExW(
        0, WC_BUTTONW, L"",
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        0, 0, 10, 10, hwnd_, nullptr, instance_, nullptr);

    static const wchar_t* const cats[] = {
        L"\x5E94\x7528\x7A0B\x5E8F",      // 应用程序
        L"\x7CFB\x7EDF\x7EC4\x4EF6",      // 系统组件
        L"\x9690\x85CF\x6761\x76EE"       // 隐藏条目
    };
    for (int i = 0; i < 3; ++i) {
        HWND b = ::CreateWindowExW(
            0, WC_BUTTONW, cats[i],
            WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON
                | (i == 0 ? WS_GROUP : 0),
            0, 0, 10, 10, hwnd_,
            reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDM_CATEGORY_FIRST + i)),
            instance_, nullptr);
        ::SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }

    listView_ = ::CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA
            | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP,
        0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(4001)),
        instance_, nullptr);
    ListView_SetExtendedListViewStyle(
        listView_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER
                       | LVS_EX_LABELTIP);

    // Real 16x16 32-bit icon list; the extra vertical span keeps the row
    // height comfortable with the scaled font.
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
    col.pszText = const_cast<LPWSTR>(
        L"\x7A0B\x5E8F\x540D\x79F0");  // 程序名称
    ListView_InsertColumn(listView_, 0, &col);
    col.cx = settings_.colWidthSize;
    col.pszText = const_cast<LPWSTR>(L"\x5927\x5C0F");  // 大小
    ListView_InsertColumn(listView_, 1, &col);
    col.cx = settings_.colWidthDate;
    col.pszText = const_cast<LPWSTR>(
        L"\x5B89\x88C5\x65E5\x671F");  // 安装日期
    ListView_InsertColumn(listView_, 2, &col);

    statusBar_ = ::CreateWindowExW(
        0, STATUSCLASSNAMEW, L"",
        WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(4002)),
        instance_, nullptr);
    int parts[] = {ScaleX(360, dpi_), -1};
    ::SendMessageW(statusBar_, SB_SETPARTS, 2,
                   reinterpret_cast<LPARAM>(parts));

    for (HWND h : {btnUninstall_, btnRefresh_, searchBox_, categoryBar_,
                   listView_, statusBar_}) {
        ::SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
}

void MainWindow::BuildMenu() {
    HMENU bar = ::CreateMenu();

    HMENU fileMenu = ::CreatePopupMenu();
    ::AppendMenuW(fileMenu, MF_STRING, IDM_EXPORT_HTML,
                  L"\x5BFC\x51FA\x4E3A HTML\x2026");  // 导出为 HTML…
    ::AppendMenuW(fileMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(fileMenu, MF_STRING, IDM_EXIT,
                  L"\x9000\x51FA");  // 退出
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(fileMenu),
                  L"\x6587\x4EF6(&F)");  // 文件(&F)

    HMENU actionMenu = ::CreatePopupMenu();
    ::AppendMenuW(actionMenu, MF_STRING, IDM_UNINSTALL,
                  L"\x5378\x8F7D\x2026\tEnter");  // 卸载…
    ::AppendMenuW(actionMenu, MF_STRING, IDM_MODIFY,
                  L"\x4FEE\x6539\x2026");  // 修改…
    ::AppendMenuW(actionMenu, MF_STRING, IDM_FORCE_REMOVAL,
                  L"\x5F3A\x5236\x5378\x8F7D\tShift+Del");  // 强制卸载
    ::AppendMenuW(actionMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(actionMenu, MF_STRING, IDM_REMOVE_ENTRY,
                  L"\x5220\x9664\x6761\x76EE");  // 删除条目
    ::AppendMenuW(actionMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(actionMenu, MF_STRING, IDM_OPEN_REGISTRY,
                  L"\x6253\x5F00\x6CE8\x518C\x8868\x9879");  // 打开注册表项
    ::AppendMenuW(actionMenu, MF_STRING, IDM_OPEN_FOLDER,
                  L"\x6253\x5F00\x5B89\x88C5\x4F4D\x7F6E");  // 打开安装位置
    ::AppendMenuW(actionMenu, MF_STRING, IDM_OPEN_WEBSITE,
                  L"\x7A0B\x5E8F\x4E3B\x9875");  // 程序主页
    ::AppendMenuW(actionMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(actionMenu, MF_STRING, IDM_PROPERTIES,
                  L"\x5C5E\x6027\x2026\tAlt+Enter");  // 属性…
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(actionMenu),
                  L"\x64CD\x4F5C(&A)");  // 操作(&A)

    HMENU viewMenu = ::CreatePopupMenu();
    ::AppendMenuW(viewMenu, MF_STRING, IDM_VIEW_APPS,
                  L"\x684C\x9762\x5E94\x7528");  // 桌面应用
    ::AppendMenuW(viewMenu, MF_STRING, IDM_VIEW_SYSTEM,
                  L"\x7CFB\x7EDF\x7EC4\x4EF6");  // 系统组件
    ::AppendMenuW(viewMenu, MF_STRING, IDM_VIEW_HIDDEN,
                  L"\x9690\x85CF\x6761\x76EE");  // 隐藏条目
    ::AppendMenuW(viewMenu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(viewMenu, MF_STRING, IDM_REFRESH,
                  L"\x5237\x65B0\tF5");  // 刷新
    ::AppendMenuW(viewMenu, MF_STRING, IDM_THEME,
                  L"\x914D\x8272\x65B9\x6848");  // 配色方案
    ::AppendMenuW(viewMenu, MF_STRING, IDM_LANGUAGE,
                  L"\x754C\x9762\x8BED\x8A00");  // 界面语言
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(viewMenu),
                  L"\x89C6\x56FE(&V)");  // 视图(&V)

    HMENU helpMenu = ::CreatePopupMenu();
    ::AppendMenuW(helpMenu, MF_STRING, IDM_ABOUT,
                  L"\x5173\x4E8E Unst\x2026");  // 关于 Unst…
    ::AppendMenuW(helpMenu, MF_STRING, IDM_HOMEPAGE,
                  L"\x9879\x76EE\x4E3B\x9875");  // 项目主页
    ::AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(helpMenu),
                  L"\x5E2E\x52A9(&H)");  // 帮助(&H)

    ::SetMenu(hwnd_, bar);
}

void MainWindow::LayoutControls() {
    RECT rc;
    ::GetClientRect(hwnd_, &rc);
    const int pad = ScaleX(8, dpi_);
    const int rowH = ScaleY(30, dpi_);
    const int btnW = ScaleX(88, dpi_);
    const int searchW = ScaleX(240, dpi_);
    int y = pad;

    ::MoveWindow(btnUninstall_, pad, y, btnW, rowH, TRUE);
    ::MoveWindow(btnRefresh_, pad + btnW + ScaleX(8, dpi_), y,
                 btnW, rowH, TRUE);
    ::MoveWindow(searchBox_, rc.right - searchW - pad, y + 2,
                 searchW, rowH - 4, TRUE);

    const int catY = y + rowH + ScaleY(6, dpi_);
    const int catH = ScaleY(34, dpi_);
    ::MoveWindow(categoryBar_, pad, catY,
                 rc.right - pad * 2, catH, TRUE);

    int bx = pad + ScaleX(10, dpi_);
    const int bw = ScaleX(110, dpi_);
    for (int i = 0; i < 3; ++i) {
        HWND b = ::GetDlgItem(hwnd_, IDM_CATEGORY_FIRST + i);
        ::MoveWindow(b, bx, catY + ScaleY(7, dpi_), bw,
                     catH - ScaleY(10, dpi_), TRUE);
        bx += bw + ScaleX(12, dpi_);
    }

    const int listTop = catY + catH + ScaleY(6, dpi_);
    RECT sbRect = {};
    ::GetWindowRect(statusBar_, &sbRect);
    int sbH = sbRect.bottom - sbRect.top;
    if (sbH <= 0) sbH = ScaleY(22, dpi_);
    ::MoveWindow(listView_, pad, listTop,
                 rc.right - pad * 2,
                 rc.bottom - listTop - sbH - ScaleY(8, dpi_), TRUE);
    ::SendMessageW(statusBar_, WM_SIZE, 0, 0);
}

void MainWindow::ApplyCategory(int category) {
    activeCategory_ = category;
    HWND b = ::GetDlgItem(hwnd_, IDM_CATEGORY_FIRST + category);
    if (b) ::SendMessageW(b, BM_SETCHECK, BST_CHECKED, 0);
    settings_.lastCategory = category;
    Refilter();
}

void MainWindow::StartRefresh() {
    ::SetWindowTextW(
        statusBar_,
        L"\x6B63\x5728\x679A\x4E3E\x5DF2\x5B89\x88C5\x7A0B\x5E8F\x2026");  // 正在枚举已安装程序…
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
    ListView_RedrawItems(listView_, top,
                         top + perPage - 1);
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
        HICON small = nullptr;
        HICON large = nullptr;
        if (::ExtractIconExW(path.c_str(), index, &large, &small, 1) >= 1) {
            hIcon = small ? small : large;
            if (small && large && small != large) ::DestroyIcon(large);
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
                && !strutil::ContainsIgnoreCase(item.displayName,
                                                searchText_)
                && !strutil::ContainsIgnoreCase(item.publisher,
                                                searchText_)) {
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
    std::swprintf(
        left, 256,
        (searchText_.empty()
             ? L"\x5171 %zu \x4E2A\x7A0B\x5E8F\xFF0C\x603B\x8BA1 %ls"
             : L"\x7B5B\x9009\x51FA %zu \x4E2A\x7A0B\x5E8F\xFF0C\x603B\x8BA1 %ls"),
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
    ListView_RedrawItems(listView_, 0,
                         static_cast<int>(viewItems_.size()) - 1);
}

void MainWindow::OpenSelectedFolder() {
    const ProgramItem* item = SelectedItem();
    if (!item) return;
    std::wstring location = item->installLocation;
    if (location.empty()) {
        const auto it = enrichInfo_.find(item->id);
        if (it != enrichInfo_.end()) location = it->second.resolvedLocation;
    }
    if (location.empty()) {
        location =
            SizeCalculator::InferInstallLocation(item->uninstallString);
    }
    if (location.empty()
        || ::GetFileAttributesW(location.c_str())
               == INVALID_FILE_ATTRIBUTES) {
        ::MessageBoxW(hwnd_,
                      L"\x6CA1\x6709\x53EF\x7528\x7684\x5B89\x88C5\x4F4D\x7F6E\x3002",  // 没有可用的安装位置。
                      L"Unst", MB_OK | MB_ICONINFORMATION);
        return;
    }
    ::ShellExecuteW(hwnd_, L"explore", location.c_str(), nullptr, nullptr,
                    SW_SHOWNORMAL);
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
    const UINT flags = item ? MF_STRING : MF_STRING | MF_GRAYED;
    ::AppendMenuW(menu, flags, IDM_UNINSTALL,
                  L"\x5378\x8F7D\x2026");  // 卸载…
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, item ? MF_STRING : MF_STRING | MF_GRAYED,
                  IDM_OPEN_FOLDER,
                  L"\x6253\x5F00\x5B89\x88C5\x4F4D\x7F6E");  // 打开安装位置
    ::AppendMenuW(menu, item ? MF_STRING : MF_STRING | MF_GRAYED,
                  IDM_PROPERTIES,
                  L"\x5C5E\x6027\x2026\tAlt+Enter");  // 属性…
    ::TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD,
                     screenX, screenY, 0, hwnd_, nullptr);
    ::DestroyMenu(menu);
}

void MainWindow::OpenAboutDialog() {
    std::wstring text =
        L"Unst 0.1\n\n"
        L"\x900F\x660E\x3001\x79BB\x7EBF\x3001\x53EF\x56DE\x6EDA\x7684\x7A0B\x5E8F\x5378\x8F7D\x5DE5\x5177\x3002\n"  // 透明、离线、可回滚的程序卸载工具。
        L"\x6E05\x6D01\x5BA4\x81\x72EC\x7ACB\x5B9E\x73B0\xFF0C\x672A\x4F7F\x7528\x4EFB\x4F55\x7B2C\x4E09\x65B9\x5546\x4E1A\x4EE3\x7801\x3002\n"  // 清洁室独立实现，未使用任何第三方商业代码。
        L"\x5F53\x524D\x9636\x6BB6\xFF1A\x53EA\x8BFB\x679A\x4E3E\xFF08W1/W2\xFF09";  // 当前阶段：只读枚举（W1/W2）
    ::MessageBoxW(hwnd_, text.c_str(),
                  L"\x5173\x4E8E Unst", MB_OK | MB_ICONINFORMATION);
}

void MainWindow::SaveSettingsOnExit() {
    WINDOWPLACEMENT wp = {sizeof(wp)};
    ::GetWindowPlacement(hwnd_, &wp);
    settings_.maximized = (wp.showCmd == SW_MAXIMIZE);
    RECT r = wp.rcNormalPosition;
    settings_.windowX = r.left;
    settings_.windowY = r.top;
    settings_.windowW = r.right - r.left;
    settings_.windowH = r.bottom - r.top;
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
        mmi->ptMinTrackSize.x = ScaleX(640, dpi_);
        mmi->ptMinTrackSize.y = ScaleY(420, dpi_);
        return 0;
    }

    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm->idFrom == 4001) {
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
            if (nm->code == LVN_ODCACHEHINT || nm->code == LVN_GETEMPTYMARKUP) {
                if (nm->code == LVN_GETEMPTYMARKUP) {
                    auto* em = reinterpret_cast<NMLVEMPTYMARKUP*>(lp);
                    const wchar_t* hint = searchText_.empty()
                        ? L"\x6B64\x5206\x7C7B\x4E0B\x6682\x65E0\x7A0B\x5E8F"
                        : L"\x6CA1\x6709\x5339\x914D\x9879\xFF0C\x6309 ESC \x91CD\x7F6E";
                    ::wcsncpy_s(em->szMarkup, _countof(em->szMarkup),
                                hint, _TRUNCATE);
                    em->dwFlags = EMF_CENTERED;
                    return TRUE;
                }
                return 0;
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
        if (id >= IDM_CATEGORY_FIRST && id < IDM_CATEGORY_FIRST + 3) {
            ApplyCategory(static_cast<int>(id - IDM_CATEGORY_FIRST));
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
        case IDM_PROPERTIES:
            ShowSelectedProperties();
            return 0;
        case IDM_UNINSTALL:
        case IDM_MODIFY:
        case IDM_FORCE_REMOVAL:
        case IDM_REMOVE_ENTRY:
        case IDM_OPEN_REGISTRY:
        case IDM_OPEN_WEBSITE:
        case IDM_EXPORT_HTML:
        case IDM_THEME:
        case IDM_LANGUAGE:
        case IDM_HOMEPAGE:
            ::MessageBoxW(
                hwnd,
                L"\x8BE5\x529F\x80FD\x5C06\x5728 W4\x2D W6 \x9636\x6BB5\x5B9E\x73B0\x3002",  // 该功能将在 W4–W6 阶段实现。
                L"Unst", MB_OK | MB_ICONINFORMATION);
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
