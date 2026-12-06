#pragma once
#include <windows.h>
#include <commctrl.h>

#include <memory>
#include <unordered_map>
#include <vector>

#include "core/enrichment_service.h"
#include "core/program_item.h"
#include "core/program_service.h"
#include "infra/enrich_cache.h"
#include "infra/settings.h"
#include "platform/program_enumerator.h"

namespace unst {

// Window message: background enumeration finished.
// WPARAM = generation, LPARAM = PendingResult* (heap, handler deletes).
constexpr UINT WM_UNST_ENUMDONE = WM_APP + 1;

// Command ids.
enum MenuId : UINT {
    IDM_REFRESH = 1001,
    IDM_EXPORT_HTML,
    IDM_EXIT,
    IDM_UNINSTALL,
    IDM_MODIFY,
    IDM_FORCE_REMOVAL,
    IDM_REMOVE_ENTRY,
    IDM_OPEN_REGISTRY,
    IDM_OPEN_FOLDER,
    IDM_OPEN_WEBSITE,
    IDM_VIEW_APPS,
    IDM_VIEW_SYSTEM,
    IDM_VIEW_HIDDEN,
    IDM_THEME_SYSTEM,
    IDM_THEME_LIGHT,
    IDM_THEME_DARK,
    IDM_LANG_ZH,
    IDM_LANG_EN,
    IDM_ABOUT,
    IDM_HOMEPAGE,
    IDM_PROPERTIES,
    IDM_CATEGORY_FIRST = 2000  // kept for compatibility; shell uses menus now
};

class MainWindow {
public:
    MainWindow() = default;
    ~MainWindow();

    bool Create(HINSTANCE hInstance, int showCmd);
    HWND Handle() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);

    void RegisterClass(HINSTANCE hInstance);
    void CreateControls();
    void BuildMenu();
    void UpdateMenuState();
    void ApplyTheme();
    void ApplyLanguage();
    void LayoutControls();
    void ApplyFont();
    void ApplyCategory(int category);
    void StartRefresh();
    void OnEnumDone(WPARAM wParam, LPARAM lParam);
    void OnEnrich(WPARAM wParam, LPARAM lParam);
    void Refilter();
    void SortItems();
    void RebuildList();
    void UpdateStatusBar();
    void UpdateHeaderArrows();
    void SaveSettingsOnExit();
    void OnSearchChanged();
    void OnColumnClick(int column);
    void OpenAboutDialog();
    void ShowContextMenu(int screenX, int screenY);
    void OpenSelectedFolder();
    void OpenSelectedRegistry();
    void OpenSelectedWebsite();
    void ExportHtml();
    void ShowSelectedProperties();
    int  IconIndexFor(const ProgramItem& item,
                       const EnrichInfo* enrich) const;
    void FlushProducedCache();

    const ProgramItem* SelectedItem() const;
    std::wstring CellText(const ProgramItem& item, int column) const;

    HWND hwnd_ = nullptr;
    HWND searchBox_ = nullptr;
    HWND listView_ = nullptr;
    HWND statusBar_ = nullptr;
    HFONT font_ = nullptr;
    HBRUSH darkBrush_ = nullptr;
    int dpi_ = 96;

    HINSTANCE instance_ = nullptr;
    Settings settings_;
    ProgramService service_;
    EnrichmentService enrichment_;
    EnrichCache enrichCache_;

    // Small-icon image list (16x16, 32-bit): program id -> image index.
    HIMAGELIST iconList_ = nullptr;
    int genericIconIndex_ = -1;
    std::unordered_map<std::wstring, int> iconIndices_;
    std::unordered_map<std::wstring, EnrichInfo> enrichInfo_;
    uint64_t lastEnrichGeneration_ = 0;
    int cacheSaveCounter_ = 0;

    std::shared_ptr<const EnumerationResult> result_;
    std::vector<const ProgramItem*> viewItems_;  // filtered + sorted
    int activeCategory_ = 0;
    std::wstring searchText_;
    uint64_t lastShownGeneration_ = 0;
};

} // namespace unst
