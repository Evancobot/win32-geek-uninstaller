#pragma once
#include <string>

namespace unst {

// UI languages; values are persisted in Settings::language.
enum class AppLanguage {
    ZhCN = 0,
    EnUS = 1
};

// Every user-visible shell string. Keep the enum and the two tables in
// app_strings.cpp in sync.
enum class Sid {
    AppTitle,
    // Top-level menus.
    MenuFile,
    MenuAction,
    MenuView,
    MenuHelp,
    // File menu.
    FileExportHtml,
    FileExit,
    // Action menu.
    ActionUninstall,
    ActionModify,
    ActionForce,
    ActionDeleteEntry,
    ActionOpenRegistry,
    ActionOpenFolder,
    ActionOpenWebsite,
    ActionProperties,
    // View menu.
    ViewApps,
    ViewSystem,
    ViewHidden,
    ViewRefresh,
    ViewTheme,
    ViewLanguage,
    ThemeSystem,
    ThemeLight,
    ThemeDark,
    LangZh,
    LangEn,
    // Help menu.
    HelpAbout,
    HelpHomepage,
    // Columns / search / empty state.
    ColName,
    ColSize,
    ColDate,
    SearchHint,
    EmptyNoPrograms,
    EmptyNoMatch,
    // Status bar.
    StatusTotal,
    StatusFiltered,
    StatusEnumerating,
    // Common buttons / messages.
    BtnClose,
    BtnOk,
    BtnYes,
    BtnNo,
    BtnBrowse,
    PlaceholderDash,
    MsgNoSelection,
    MsgNoFolder,
    MsgNoRegistry,
    MsgNoWebsite,
    MsgComingSoon,
    // Export.
    ExportDialogTitle,
    ExportHtmlFilter,
    ExportDefaultName,
    ExportDoneTitle,
    ExportDonePrompt,
    ExportFailed,
    // About dialog.
    AboutTitle,
    AboutVersion,
    AboutDescription,
    AboutCleanRoom,
    AboutStage,
    AboutHomepage,
    // Properties dialog.
    PropsTitle,
    PropName,
    PropVersion,
    PropPublisher,
    PropInstallDate,
    PropLocation,
    PropUninstallCmd,
    PropSize,
    PropSizeSource,
    PropRegRoot,
    PropKeyName,
    PropIconFile,
    SourceMeasured,
    SourceCached,
    SourceEstimated,
    SourceUnknown,
    RootHklm64,
    RootHklm32,
    RootHkcu,
    RootMsi,
    RootStore,
    Count
};

// Process-wide UI language; the main window sets it on startup and on switch.
void SetLanguage(AppLanguage lang);
AppLanguage GetLanguage();

// Localized lookup; returns English text if an id is somehow missing.
const wchar_t* T(Sid id);
inline const wchar_t* t(Sid id) { return T(id); }

} // namespace unst
