# Upstream touch points

Every place where Qafl changes a file that came from upstream KeePassXC. Code hooks are tagged
`// QAFL-HOOK: <reason>`, so `git grep QAFL-HOOK` must list the same places. When merging upstream,
re-apply any of these by hand if they conflict (DESIGN.md section 12).

Qafl theme logic lives in `src/gui/styles/qafl/`. Batch 11 also changes the theme-independent product identity and the approved config, startup, and packaging boundaries documented below.

| File | Hook | Why |
|---|---|---|
| `src/CMakeLists.txt` | adds `QaflPalette.cpp`, `QaflPainter.cpp`, `QaflMotion.cpp`, `QaflIcons.cpp` and `../share/icons/qaflicons.qrc` | build the Qafl styling, motion and icon theme |
| `src/CMakeLists.txt` | `gui/qafl/shell/QaflLayout.cpp # QAFL-HOOK: Qafl layout` | build the Qafl layout helpers |
| `src/CMakeLists.txt` | `gui/qafl/shell/QaflShell.cpp # QAFL-HOOK: Qafl main window shell` | build the Qafl main window shell |
| `src/CMakeLists.txt` | `gui/qafl/settings/QaflSettings.cpp # QAFL-HOOK: Qafl appearance settings` | build the Qafl INI store and settings control |
| `src/CMakeLists.txt` | `QaflLanguage.cpp` and `QaflSettingsImport.cpp` sources | build the GUI layout-direction helper and first-run settings import |
| `src/main.cpp` | `Qafl::applyUiLayoutDirection(); // QAFL-HOOK: layout direction from the UI language` immediately after `Application::bootstrap(...)` | set direction from the UI language selected at startup for all themes |
| `src/gui/Application.cpp` | `Qafl::resolveTheme(appTheme)` in the existing theme-state hook | resolve Qafl light, dark, and high contrast before creating the base style. The helper updates theme state and applies an appearance override only when Qafl is active. |
| `src/gui/Application.cpp` | `Qafl::Type::applyApplicationFont(font)` in `applyFontSize()` | apply the bundled Qafl font cascade or restore the system font while preserving the font-size offset |
| `src/main.cpp` | `Qafl::Trace::Scope` started before the main window and ended once the unlock screen is shown | `QAFL_TRACE=1` start-up timing; logs a fixed step name and milliseconds only |
| `src/gui/Application.cpp` | `Qafl::Trace::Scope trace("theme-apply")`; the theme switch no longer clears `QPixmapCache`, because every themed pixmap keys its cache entry by the colours it was drawn with | faster theme switch; `QAFL_TRACE=1` timing |
| `src/gui/DatabaseWidget.cpp` | `Qafl::Trace::Scope` for `database-unlock` and `search-filter-apply` | `QAFL_TRACE=1` timing; no vault data is logged |
| `src/gui/entry/EntryModel.cpp` | `Qafl::Trace::Scope trace("entry-list-model-reset")` | `QAFL_TRACE=1` timing of the item list rebuild |
| `src/gui/ActionCollection.cpp` | `connect(action, &QObject::destroyed, this, [this, action] { m_actions.removeAll(action); });` in `addAction` | drop destroyed actions from the process-wide list: a deleted MainWindow left dangling QAction pointers behind and the next window's `initActionCollection()`/`restoreShortcuts()` dereferenced freed memory (real upstream bug; this is what made MainWindow teardown crash in tests) |
| `src/gui/MainWindow.cpp` | `QaflTrace.h` include and `Qafl::Trace::Scope` blocks (`cold-setupui`, `cold-search-menus`, `cold-initview-actioncollection`, `cold-settings-pages`, `cold-icons`, `cold-restore-state`, `cold-palette-install`, `cold-emergency-watchtower-install`, `cold-onboarding-welcome-install`, `cold-shell-install`) around constructor sections | `QAFL_TRACE=1` cold-start breakdown; fixed step names and milliseconds only |
| `src/gui/Application.cpp` | `Qafl::Trace::Scope trace("cold-bootstrap")` in `bootstrap()` | `QAFL_TRACE=1` cold-start timing |
| `src/gui/DatabaseWidget.cpp` | `previewWidget()` with `// QAFL-HOOK: lazy m_previewView for cold start` and `cold-dbw-preview` trace scope | build `EntryPreviewWidget` on first use (from `switchToMainView`) instead of eagerly for a locked vault; inserted at index 1 of the preview splitter with the original connections. Exception: an already-initialized vault (new/imported, never locked) constructs it during member initialization, because the Qafl preview card's layout observers loop forever in a standalone `DatabaseWidget` when it is built later (verified by `testqaflcockpit` `passkeyStrip`) |
| `src/gui/DatabaseWidget.cpp` | `editEntryWidget()` with `// QAFL-HOOK: lazy m_editEntryWidget for cold start` and `cold-dbw-edit-entry` trace scope | build the entry editor on first use instead of at construction; replaces its cheap stacked placeholder at the original index with the original connections |
| `src/gui/DatabaseWidget.cpp` | `historyEditEntryWidget()` with `// QAFL-HOOK: lazy m_historyEditEntryWidget for cold start` and `cold-dbw-history-edit-entry` trace scope | build the history entry editor on first use instead of at construction; replaces its cheap stacked placeholder at the original index |
| `src/gui/DatabaseWidget.cpp` | `editGroupWidget()` with `// QAFL-HOOK: lazy m_editGroupWidget for cold start` and `cold-dbw-edit-group` trace scope | build the group editor on first use instead of at construction; replaces its cheap stacked placeholder at the original index |
| `src/gui/DatabaseWidget.cpp` | `reportsDialog()` with `// QAFL-HOOK: lazy m_reportsDialog for cold start` and `cold-dbw-reports` trace scope | build the reports dialog on first use instead of at construction; replaces its cheap stacked placeholder at the original index |
| `src/gui/DatabaseWidget.cpp` | `databaseSettingsDialog()` with `// QAFL-HOOK: lazy m_databaseSettingDialog for cold start` and `cold-dbw-dbsettings` trace scope | build the database settings dialog on first use (from `switchToMainView` at first unlock, or when vault settings are opened) instead of at construction for a locked vault; replaces its cheap stacked placeholder at the original index; the `editFinished` key-flush lambda moved verbatim into the accessor. Same already-initialized exception as the preview: such vaults construct it during member initialization (standalone-widget preview layout loop otherwise) |
| `tests/gui/TestGui.cpp` | `// QAFL-HOOK: grab the lazily built group/entry editor after its first use` in `testSearchEditEntry`, `testSortGroups` and `addCannedEntries` | the upstream editor widgets are now built on first use, so the tests grab them after the creating click/`createGroup()` instead of before it (previously `findChild` returned a widget that no longer exists at grab time) |
| `src/gui/styles/qafl/QaflPalette.cpp` | stamp `qaflPalGen` in `LiveStyle::polish(QWidget*)` when unset | newly created widgets are no longer repolished (unpolish+polish) on every first show by LazyThemeRepolish; theme-switch repolishes keep the next-generation stamp set by `applyApplicationStyle` |
| `src/CMakeLists.txt` | `../share/fonts/qaflfonts.qrc` alongside the Qafl icon and brand resources | embed the Qafl font files and their SIL OFL 1.1 license |
| `src/CMakeLists.txt` | `gui/styles/qafl/QaflCards.cpp # QAFL-HOOK: Qafl card list` | build the entry card delegate and column-state controller |
| `src/CMakeLists.txt` | `gui/qafl/shell/QaflCommandPalette.cpp # QAFL-HOOK: Qafl quick search` | build the command palette |
| `src/CMakeLists.txt` | `QaflShellCommands.cpp`, `QaflCommandPaletteCommands.cpp`, `QaflKeyboardLayout.cpp`, `QaflSearchRow.cpp` and `quick/QaflQuickParts.cpp` | build the list of every command, the other-keyboard search and the rows both searches share |
| `src/CMakeLists.txt` | `gui/qafl/shell/QaflShortcuts.cpp # QAFL-HOOK: Qafl keyboard shortcuts overlay` | build the keyboard shortcuts overlay |
| `src/CMakeLists.txt` | `gui/qafl/home/QaflNewItem.cpp # QAFL-HOOK: Qafl styling` | build the New item picker and entry templates |
| `src/CMakeLists.txt` | `QaflOnboarding.cpp` source and `SKIP_AUTOUIC` | build the Qafl screens using the existing generated unlock UI header |
| `src/CMakeLists.txt` | `set_source_files_properties(gui/qafl/shell/QaflLayout.cpp PROPERTIES SKIP_AUTOUIC ON) # QAFL-HOOK: reuse the generated entry preview header` | use the header generated by the existing entry preview source |
| `src/gui/ApplicationSettingsWidget.cpp` | `#include "gui/qafl/settings/QaflSettings.h"`, `addAppearanceControls`, `loadAppearanceControls`, `saveAppearanceControls` | add List style, Entry icons and Letter tiles to the Qafl User Interface settings, load them, and notify open views when they change |
| `src/gui/DatabaseIcons.cpp` | `#include "gui/styles/qafl/QaflIcons.h"`, `Qafl::IconTheme::databaseIcon` after index validation | render the approved outline artwork when Qafl Outline is active. The outline cache keys include the logical size, device pixel ratio, and palette color. Classic uses the original cache and renderer |
| `src/gui/IconModels.cpp` | `#include "gui/styles/qafl/QaflIcons.h"`, `watchDatabaseIconModel` in the default icon model constructor | refresh built-in icon decorations in the edit dialog and public icon picker |
| `src/gui/DatabaseTabWidget.cpp` | `#include "gui/styles/qafl/QaflIcons.h"`, `watchPublicTabIcons` in the constructor | refresh public database icons in tabs |
| `src/gui/DatabaseOpenWidget.cpp` | `#include "gui/styles/qafl/QaflIcons.h"`, `watchPublicUnlockIcon` after UI setup | refresh the public database icon on the unlock screen |
| `src/gui/DatabaseOpenWidget.cpp` | `QaflOnboarding.h` and `QaflPalette.h` includes, `installUnlock` at the end of construction, `setUnlockTitle` in `load`, and `showUnlockFailure` after the existing error banner | restyle and arrange the original unlock controls, display public vault information, and mark the failure visually |
| `src/gui/DatabaseOpenWidget.cpp` | `!Qafl::isActive()` beside the test for a public color in `refreshPublicHeaders` | a vault's own color is on the sign over its name, not a frame around the page |
| `src/gui/DatabaseOpenWidget.cpp` | `isFileTrouble` and `showFileTrouble` first thing after a failed opening | when the file is away or damaged the door says that instead of blaming the key, and Windows Hello keeps its key (DESIGN.md 17.6) |
| `src/gui/DatabaseTabWidget.cpp` | `isAway` in `addDatabaseTab` | a vault whose file is away gets its door, which opens once the file is back, instead of a message |
| `src/keeshare/SettingsWidgetKeeShare.cpp` | `setChecked` for `quietSuccessCheckBox` in `loadSettings` | the choice was saved but never read back |
| `src/keeshare/SettingsWidgetKeeShare.cpp` | `setVerificationExporter` no longer writes the name back | the cursor jumped to the end at every letter |
| `src/gui/DatabaseWidget.cpp` | `Qafl::Shell::keepNothingChosen` in `search` when it refreshes the list | the Today page stays open when the browser saves a login behind it |
| `src/gui/DatabaseWidget.cpp` | `QaflOnboarding.h` and `QaflPalette.h` includes, and `installEmptyState` beside the search banner setup | show empty vault, group, and search states in the Qafl cards view |
| `src/gui/dbsettings/DatabaseSettingsWidgetGeneral.cpp` | `#include "gui/styles/qafl/QaflIcons.h"`, `watchPublicIconButton` after UI setup | refresh the public icon button in database settings |
| `src/gui/DatabaseWidgetStateSync.cpp` | `#include "gui/styles/qafl/QaflCards.h" // QAFL-HOOK: card list state guard` | declare the Cards-mode guard |
| `src/gui/DatabaseWidgetStateSync.cpp` | `isEntryListActive` in `updateViewState` | skip capturing header changes in Cards mode |
| `src/gui/DatabaseWidgetStateSync.cpp` | `#include "gui/qafl/shell/QaflLayout.h" // QAFL-HOOK: splitter state guard` | declare the splitter state helper |
| `src/gui/DatabaseWidgetStateSync.cpp` | `updateSplitterSizes` in `updateSplitterSizes` | preserve the saved classic sidebar sizes while Qafl manages the tags height |
| `src/gui/DatabaseWidget.cpp` | `#include "gui/qafl/shell/QaflLayout.h" // QAFL-HOOK: Qafl layout` | declare the layout helpers |
| `src/gui/DatabaseWidget.cpp` | `#include "gui/qafl/home/QaflNewItem.h" // QAFL-HOOK: New item template` | declare the template hook |
| `src/gui/DatabaseWidget.cpp` | `Qafl::NewItem::applyPending(m_newEntry.data()); // QAFL-HOOK: apply New item template` | apply a pending Qafl picker template before the editor loads the entry |
| `src/gui/DatabaseWidget.cpp` | `Qafl::Layout::polishDatabaseWidget(m_mainSplitter, m_groupSplitter, m_previewSplitter, m_groupView, m_tagView, tagsTitle, m_entryView, mainLayout, hbox, m_messageWidget); // QAFL-HOOK: Qafl layout` | style the sidebar, entry list, splitter handles and banner spacing, and switch the preview layout live |
| `src/gui/DatabaseWidget.cpp` | `{Config::GUI_PreviewSplitterState, Qafl::Layout::previewSplitterSizes(m_previewSplitter)}, // QAFL-HOOK: persist preview height` | preserve the vertical preview height while the preview is hidden or horizontal |
| `src/gui/DatabaseWidget.cpp` | `Qafl::Layout::prepareSplitterSizes(itr.key(), value, m_mainSplitter, m_previewSplitter); // QAFL-HOOK: Qafl splitter defaults` | apply splitter defaults and keep the remembered width and height separate |
| `src/gui/DatabaseWidget.cpp` | `restoreGroupSplitterSizes` in `setSplitterSizes` | restore saved sidebar sizes in Classic while Qafl fits the tags section to its contents |
| `src/gui/DatabaseWidget.cpp` | `insertTagsHeaderInFocusOrder` in `focusNextPrevChild` | add the Qafl tags disclosure header to sidebar keyboard navigation |
| `src/gui/DatabaseWidget.cpp` | `searchEntries` and `emptySearchText` in `search` | use exact, case-insensitive matching across the vault for Favorites and supply its empty state |
| `src/gui/DatabaseWidget.cpp` | `QaflShell.h` include and `restoreSidebarSearch` in `search` | restore the selected sidebar view on empty search input |
| `src/gui/DatabaseWidget.cpp` | `isSidebarQuery` in `search` | hide the search banner for All items, Favorites, and Categories |
| `src/gui/DatabaseWidget.cpp` | `visibleCustomAttributes` in `customEntryAttributes` | omit item type metadata from the shared copy menu |
| `src/gui/DatabaseWidget.cpp` | `isEntrySectionHeader` in `emitEntryContextMenuRequested` and `insertSortInFocusOrder` in `focusNextPrevChild` | keep date headers inert and make the Cards sort control keyboard-accessible |
| `src/gui/DatabaseWidget.cpp` | `if (Qafl::isActive() && !isEntryViewActive()) return QStackedWidget::focusNextPrevChild(next); // QAFL-HOOK: let vault dialogs and reports use their own tab chains` | let each vault page use its own focus order |
| `src/gui/DatabaseWidget.cpp` | `if (Qafl::isActive()) return Qafl::Layout::moveFocus(sequence, next) \|\| QStackedWidget::focusNextPrevChild(next); // QAFL-HOOK: traverse Qafl controls with keyboard focus` | follow the visual order including the edit card and preserve the keyboard focus reason |
| `src/gui/EntryPreviewWidget.cpp` | `#include "gui/qafl/shell/QaflLayout.h" // QAFL-HOOK: Qafl layout` | declare the preview layout helper |
| `src/gui/EntryPreviewWidget.cpp` | `Qafl::Layout::polishEntryPreview` with the current entry, group and lock state | style the preview, add buttons that call the existing copy actions, and refresh the entry or group outline icon on appearance changes |
| `src/gui/EntryPreviewWidget.cpp` | `previewTags` and `refreshEntryDetails` in `updateEntryGeneralTab` | hide the reserved tag in the preview and refresh the favorite, copy buttons and Account safety section. Batch 22a reuses the existing hook. |
| `src/gui/EntryPreviewWidget.cpp` | `visibleCustomAttributes` in `updateEntryAdvancedTab` | omit item type metadata before creating preview rows |
| `src/gui/EntryPreviewWidget.cpp` | `setEntryPreviewTitle` in `updateEntryHeaderLine` | show the existing title and group path on separate lines in Cards mode |
| `src/gui/EntryPreviewWidget.cpp` | `Qafl::Layout::setEntryPreviewIcon` in `updateEntryHeaderLine` | resolve the details header icon with the Qafl letter tile rule |
| `src/gui/entry/EntryModel.cpp` | `QaflIcons.h` include and `Qafl::IconTheme::entryListIcon` in the title decoration role | resolve letter tiles for the main-window entry list and search results |
| `src/gui/entry/EntryView.cpp` | `Qafl::Cards::entryDragIcon` in `startDrag` | pass the entry's existing decoration to drag feedback, including the fixed-color tile icon |
| `src/gui/entry/EntryView.cpp` | `#include "gui/styles/qafl/QaflCards.h" // QAFL-HOOK: card list` | declare the entry list helpers |
| `src/gui/entry/EntryView.cpp` | `polishEntryList` in the constructor | switch styles live and finish deferred Columns sizing |
| `src/gui/entry/EntryView.cpp` | `isEntryListActive` in `displayGroup` | preserve the title-only header mask when changing groups |
| `src/gui/entry/EntryView.cpp` | `isEntryListActive` in `displaySearch` | keep the group column hidden while the delegate shows it in the subtitle |
| `src/gui/entry/EntryView.cpp` | `hasDateSections` in `keyPressEvent` and `firstEntryIndex` in `setFirstEntryActive` | skip disabled date section rows during keyboard and initial selection |
| `src/gui/entry/EntryView.cpp` | `isEntryListActive` around column sorting in `displaySearch` and in `isSorted` | preserve the chosen Cards sort in search and disable manual reordering of sorted cards |
| `src/gui/entry/EntryView.cpp` | `entryFromIndex`, `sourceIndex`, `viewIndex` and `isSectionHeader` in activation, selection and index lookup | route actions through the visible model and resolve real entries |
| `src/gui/entry/EntryView.cpp` | `model()->mimeData` and `index.data` in `startDrag` | drag entries and render their feedback through the active model |
| `src/gui/entry/EntryView.cpp` | `entryListState` in `viewState` | provide the parked Columns header when Cards is active |
| `src/gui/entry/EntryView.cpp` | `setEntryListState` in `setViewState` | retain incoming group or search header state for Columns |
| `src/gui/entry/EntryView.cpp` | `isEntryListActive` in `resetFixedColumns` | skip column resizing during Cards presentation and header restoration |
| `src/gui/entry/EntryView.cpp` | `isEntryListActive` in `fitColumnsToWindow` and `fitColumnsToContents` | skip table sizing and nested event processing in Cards mode |
| `src/gui/entry/EntryView.cpp` | `isEntryListActive` in `showEvent` | defer fitting default column widths until switching to Columns |
| `src/gui/Application.cpp` | `Qafl::setTheme(...)` in `applyTheme` and `Qafl::SettingsImport::importFromKeePassXC(...)` in `offerLegacySettingsImport` | select the active theme and dispatch the Windows first-run settings import while retaining the existing prompt |
| `src/gui/styles/light/LightStyle.cpp`, `dark/DarkStyle.cpp` | `Qafl::fillPalette`, `Qafl::styleSheet`, `Qafl::polishWidget` | Qafl color tokens, extra stylesheet, hover tracking |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawPrimitive` at the top of `drawPrimitive` | rounded controls, focus rings, row highlights, and tree chevrons |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::isActive()` guard in `PE_IndicatorHeaderArrow` | mirror the horizontal sort arrow's offset in RTL so it clears the header text |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawControl` + `adjustControlOption` at the top of `drawControl` | tab, splitter, and menu bar painting and control label colors |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawComplexControl` at the top of `drawComplexControl` | slim scrollbars |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::controlSize` at the end of `sizeFromContents` | one minimum height for buttons, fields and lists |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::numberBoxPart` for `CC_SpinBox` in `subControlRect` | a number box's field stays inside the frame, and its arrows clear the round corners |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::adjustAppStyleSheet` in `polish(QApplication*)` | skip upstream `QPushButton` QSS rules so Qafl can paint (and later animate) buttons |
| `src/gui/styles/StateColorPalette.cpp` | `Qafl::fillStateColors` | status colors from Qafl tokens |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::name()` in the two `setThemeName` calls | use the `qafl` icon theme (inherits `application`, so unreplaced icons stay upstream) |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::selectedIconColor` in `AdaptiveIconEngine::paint` | icons on selected rows use text.primary on the soft tint |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::disabledIconColor` in `AdaptiveIconEngine::paint` | disabled icons use icon.disabled (visible, still clearly lighter) |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::withBadge` in `Icons::icon` | two-tone `lock-open-alert` (badge in warning.icon) |
| `src/gui/MainWindow.cpp` | `// QAFL-HOOK: the logo counts the copied secret down; the bar stays for syncing` and `sender() == clipboard()` in `updateProgressBar` | the copied secret counts down once, beside the logo, where it can also be cleared; Classic theme is unchanged |
| `src/gui/MainWindow.cpp` | `QaflCards.h` include and `Qafl::Cards::entryCount` in `updateEntryCountLabel` | count entries in the status bar without the date headers |
| `src/gui/MainWindow.cpp` | `QaflCommandPalette.h` and `QaflPalette.h` includes, and `Qafl::QaflCommandPalette::install` in the constructor | register in-app Ctrl+K for Qafl windows |
| `src/gui/MainWindow.cpp` | `QaflOnboarding.h` include and `installWelcome` in the constructor | present the existing new, open, and import actions and recents in the Qafl welcome page |
| `src/gui/KMessageWidget.cpp` | `Qafl::styleMessageBanner` at the end of `setMessageType` | soft status-tinted banners, 8px radius |
| `src/gui/tag/TagsEdit.cpp` | `Qafl::chipBrush`, `chipCloseBackground`, `chipCloseGlyph` | tag chip color, calm delete x |
| `src/gui/tag/TagsEdit.cpp` | `auto cornerRadius = (Qafl::isActive() && !cross_deleter) ? i_r.height() / 2 : 4; // QAFL-HOOK: pill tags in preview` | render read-only preview tags as rounded pills in Qafl while leaving edit mode and Classic unchanged |
| `src/gui/tag/TagsEdit.cpp` | `#include "gui/qafl/shell/QaflLayout.h" // QAFL-HOOK: details card tag geometry` | declare the card tag layout helper |
| `src/gui/tag/TagsEdit.cpp` | `previewTagRect` in `calcRects` | mirror read-only tag chips and hit areas in the RTL details card |
| `src/gui/tag/TagModel.cpp` | `QaflLayout.h` and `QaflPalette.h` includes, `prependFavoritesSearch`, `sidebarSearchIcon`, and `isFavoriteTag` | put Favorites first, give it a star, and hide the reserved tag from the tag rows |
| `src/gui/tag/TagView.cpp` | `QaflPalette.h` include and initial row in `setDatabase` | keep Clear Search current when Favorites is first |
| `src/gui/styles/styles.qrc` | `qafl/qafl.qss` | ship the Qafl stylesheet |
| `tests/gui/CMakeLists.txt` | `testqaflnewvaultdefaults`, `testqaflmotion`, `testqaflicons` | guardrail test (new-vault defaults identical to upstream); motion engine test; icon theme test |
| `tests/gui/CMakeLists.txt` | `testqaflperf` and its `RUN_SERIAL` property | measure interactive paint latency against Classic in a 500-entry synthetic vault without parallel tests competing for CPU or focus |
| `tests/gui/CMakeLists.txt` | `add_unit_test(NAME testqafllayout SOURCES TestQaflLayout.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Qafl layout test` | verify Qafl layout in LTR and RTL and check the classic fallback |
| `tests/gui/CMakeLists.txt` | `add_dependencies(testqafllayout translations) # QAFL-HOOK: exercise installed UI languages in layout tests` | build the translation catalogs used by the layout tests |
| `tests/gui/CMakeLists.txt` | `testqaflcommandpalette` and its translation dependency | exercise Qafl quick search and Arabic localization |
| `tests/gui/CMakeLists.txt` | `testqaflwelcome` and its translation dependency | exercise onboarding, classic, and Arabic screenshots |
| `share/translations/keepassxc_ar.ts` | `Qafl::QaflCommandPalette` context | localize palette commands, labels, hints, and feedback |
| `share/translations/keepassxc_ar.ts` | `Qafl::WelcomePage`, `Qafl::UnlockCard`, and `Qafl::EmptyState` contexts | localize the Qafl welcome, unlock title, and empty states |
| `src/CMakeLists.txt` | `gui/qafl/vault/` `QaflNewVault.cpp`, `QaflNewVaultPlace.cpp`, `QaflVaultReady.cpp`, `QaflNewPassword.cpp`, `QaflCloudAccount.cpp`, `QaflKeyRows.cpp`, `QaflWizardParts.cpp` | build the Qafl new-vault flow and the parts it shares |
| `src/gui/wizard/NewDatabaseWizard.cpp` | `install`, `begin`, `mayLeave` and `finish` of `Qafl::NewVault` | Two steps instead of three pages (DESIGN.md 17.5). KeePassXC's pages and controls stay behind them and make the key; `begin` sets the values of the encryption page that is left out, `mayLeave` says what is missing beside the field, `finish` sets the time to open and writes the vault to its place. All four do nothing in the classic look |
| `src/gui/DatabaseTabWidget.cpp`, `.h` | `Qafl::NewVault::follow`, `keep` and `showReady`, `Qafl::Shell::arrive` | A new vault is written where the person chose, opens on the whole of it, and a sheet says that it is ready. The classic look still asks for a file |
| `src/gui/PasswordWidget.cpp` | one line in the check of the second field | a field whose line of words says it (`qaflSaysItself`) shows no sign inside as well |
| `src/gui/styles/qafl/QaflPalette.cpp`, `qafl.qss` | `banner.info` token and `QFrame[qaflNote="info"]` rules | calm information note |
| `tests/gui/CMakeLists.txt` | `testqaflnewvault` and its translation dependency | exercise the Qafl new-vault flow, backup checkbox, secret handling, classic fallback, and Arabic screenshots |
| `share/translations/keepassxc_ar.ts` | `Qafl::NewVault` context | localize the Qafl new-vault steps |
| `src/CMakeLists.txt` | `gui/qafl/entry/QaflEmergencySheet.cpp # QAFL-HOOK: Qafl emergency sheet` | build the emergency sheet |
| `src/gui/MainWindow.cpp` | `QaflEmergencySheet.h` include; `if (Qafl::isActive()) Qafl::EmergencySheet::install(this, m_ui->tabWidget); // QAFL-HOOK: Database menu emergency sheet action` | adds the "Emergency sheet…" action (object name `actionEmergencySheet`) to the Database menu before Reports, enabled only while the current vault is unlocked. The dialog reads only the vault file path, public name, file modified time, `BackupBeforeSave`, `BackupFilePathPattern` (resolved with `Tools::substituteBackupFilePath`) and whether the key holds a key file or challenge-response key. No entry, group, description or key data is read |
| `src/gui/qafl/shell/QaflCommandPalette.cpp` | `addAction(tr("Emergency sheet…"), "actionEmergencySheet")` | list the action in Ctrl+K when it is enabled (Qafl file, no upstream change) |
| `tests/gui/CMakeLists.txt` | `testqaflemergencysheet` and its translation dependency | exercise the sheet content, the no-secrets guarantee, the PDF, the action and Arabic screenshots |
| `share/translations/keepassxc_ar.ts` | `Qafl::EmergencySheet` context and "Emergency sheet…" in `Qafl::QaflCommandPalette` | localize the emergency sheet and palette action |
| `src/CMakeLists.txt` | `gui/qafl/safety/QaflWatchtower.cpp # QAFL-HOOK: Qafl Watchtower page` | build the Watchtower page |
| `src/gui/reports/ReportsDialog.cpp` | `QaflPalette.h` and `QaflWatchtower.h` includes; `if (Qafl::isActive()) Qafl::Watchtower::install(this); // QAFL-HOOK: Watchtower overview page, first` before the first `addPage` | inserts the Qafl Watchtower overview as the first Reports page (so it is selected by default) through the dialog's public `addPage`, and connects it to the dialog's existing `entryActivationSignalReceived` slot. Classic theme: the dialog is exactly upstream. The page reads entries only through `PasswordHealth`, entry metadata (title/username when not protected, group path, expiry, history passwords for comparison in memory, TOTP presence, URL presence) and `Entry::excludeFromReports`; no password, TOTP secret/code, notes or protected attribute is shown, stored or logged, and there is no network code |
| `src/gui/reports/ReportsDialog.cpp` | `Watchtower::styleNavigation` after the last `addPage` | use the compact Qafl category navigation from Settings |
| `src/gui/MainWindow.cpp` | `QaflWatchtower.h` include; `if (Qafl::isActive()) Qafl::Watchtower::installAction(this, m_ui->tabWidget); // QAFL-HOOK: Database menu Watchtower action` | adds the "Watchtower" action (object name `actionWatchtower`) to the Database menu directly before Reports, enabled only while the current vault is unlocked; it calls `DatabaseWidget::switchToDatabaseReports()` and selects the Watchtower page |
| `src/gui/MainWindow.cpp` | `if (Qafl::isActive()) Qafl::Shell::install(this, m_ui->tabWidget); // QAFL-HOOK: Qafl main window shell` | installs the vault switcher, search and command bar, New item, Lock, idle countdown, and More menu. Reuses the existing inactivity timer and installs the Qafl sidebar. |
| `src/gui/MainWindow.cpp` | `m_searchWidgetAction->setEnabled(inDatabase || Qafl::isActive()); // QAFL-HOOK: keep top-bar search enabled for commands when locked or on welcome screen` | keeps the top-bar search field enabled in Qafl so `Ctrl+F` / `Ctrl+K` commands work when the vault is locked or on the welcome screen; Classic theme is unchanged |
| `src/gui/MainWindow.cpp` | `if (Qafl::isActive()) return Qafl::Shell::moveFocus(this, dbWidget, next) \|\| QMainWindow::focusNextPrevChild(next); // QAFL-HOOK: include the Qafl toolbar in keyboard navigation` | traverse the redesigned toolbar and vault in visual order in both directions and use Qt's focus chain for other controls |
| `src/gui/SearchWidget.cpp` | `QaflPalette.h` include and `if (Qafl::isActive()) return;` in `startSearchTimer` | lets the Qafl live search popover handle keystrokes while "Show all" and saved searches still run the existing `SearchWidget` list search; Classic theme is unchanged |
| `src/gui/SearchWidget.cpp` | `QaflLayout.h` include and `isSidebarQuery` in `databaseChanged` | restore the search placeholder when a vault tab is showing a sidebar view |
| `src/gui/entry/EditEntryWidget.cpp` | `QaflLayout.h`, `QaflNewItem.h`, and `QaflPalette.h` includes, `hideTypeAttribute` and type-key suggestion filter in `setupAdvanced`, and `firstVisibleAttribute` when loading an entry | hide the internal type row and its autocomplete suggestion in the Qafl full editor |
| `src/gui/entry/EditEntryWidget.cpp` | `Qafl::Edit::styleFullEditor` in `loadEntry` | share the Settings navigation and action styling across the full editor; keep the URL direction left to right |
| `src/gui/qafl/shell/QaflCommandPalette.cpp` | `addAction(tr("Watchtower"), "actionWatchtower")` | list the action in Ctrl+K when it is enabled (Qafl file, no upstream change) |
| `tests/gui/CMakeLists.txt` | `testqaflwatchtower` and its translation dependency | exercise the category counts, the no-secrets guarantee, the page order, the action, the breach card and Arabic screenshots |
| `src/CMakeLists.txt` | `gui/qafl/safety/QaflSafetySummary.cpp # QAFL-HOOK: Qafl account safety summary` | build the Account safety section for Qafl cards |
| `src/CMakeLists.txt` | `gui/styles/qafl/QaflDialogs.cpp # QAFL-HOOK: Qafl generator and application settings` | build the two presentation adapters |
| `src/gui/PasswordGeneratorWidget.cpp` | `QaflDialogs.h` include, `installGenerator` before `loadSettings`, and `updateGeneratorStrength` after the existing strength update, both gated on `Qafl::isActive()` | style both presentations of the shared generator and pass its strength classification to the meter painter. The original generator, password field, copy, apply and settings paths keep ownership of their data and behavior |
| `src/gui/ApplicationSettingsWidget.cpp` | `QaflDialogs.h` include and `installSettings` after constructor setup, gated on `Qafl::isActive()` | style the existing settings pages, category list and footer. The adapter is local to Application Settings |
| `tests/gui/CMakeLists.txt` | `testqafldialogs` and its translation dependency | check theme parity, existing actions, password confinement, motion and capture localized fixtures |
| `share/translations/keepassxc_ar.ts` | `PasswordGeneratorWidget`, `ApplicationSettingsWidgetGeneral`, and `ShortcutSettingsPage` | complete existing Arabic strings used by the dialogs |
| `tests/gui/CMakeLists.txt` | `testqaflsafetysummary` and its translation dependency | test the status rows, Watchtower parity, cache lifetime, secret safety, classic theme, 5,000-entry selection timing and localized rendering |
| `share/translations/keepassxc_ar.ts`, `share/translations/keepassxc_en.ts` | `Qafl::SafetySummary` | translate the section into Arabic and provide all six Arabic and both English reuse plural forms |
| `share/translations/CMakeLists.txt` | build `keepassxc_en.qm` and copy it to `keepassxc_en_US.qm` | build and install the two locale names from a single catalog so the existing translator can load Qafl plurals |
| `share/translations/keepassxc_ar.ts` | `Qafl::Watchtower` context (with the two plural messages in all six Arabic forms) and "Watchtower" in `Qafl::QaflCommandPalette` | localize the Watchtower page and palette action |
| `tests/gui/CMakeLists.txt` | `testqaflshell` and its translation dependency | verify the Qafl main window shell toolbar, More menu action coverage, shortcut parity, vault switcher, sidebar navigation, keyboard order, RTL mirroring, Classic theme parity, and screenshots |
| `tests/gui/TestGui.cpp` | `config()->set(Config::GUI_ApplicationTheme, "classic"); kpxcApp->applyTheme(); kpxcApp->setStyleSheet(kpxcApp->styleSheet() + "\nQRadioButton { spacing: 4px; }"); // QAFL-HOOK: upstream GUI tests drive the classic toolbar` in `initTestCase` | keep upstream `TestGui` driving the classic toolbar (and keep `QRadioButton` clickable across its full rect as `basestyle.qss` does in upstream default theme) while `TestQaflShell` covers the same entry/vault flows in the Qafl shell |
| `tests/gui/TestGuiBrowser.cpp` | `config()->set(Config::GUI_ApplicationTheme, "classic"); kpxcApp->applyTheme(); // QAFL-HOOK: upstream GUI tests drive the classic toolbar` in `initTestCase` | keep upstream `TestGuiBrowser` driving the classic toolbar while Qafl hides those toolbar buttons |
| `share/translations/keepassxc_ar.ts` | `Qafl::Shell` context | localize the Qafl main window shell toolbar and sidebar strings |
| `share/translations/keepassxc_ar.ts` | Safety Check copy in `Qafl::Watchtower`, `Qafl::Home`, `Qafl::Shell`, and `Qafl::SafetySummary` | localize the attention counts, priority card, return bar, and verification code guidance |
| `src/gui/Application.cpp` | `ThemeApplyScope`, `Qafl::applyApplicationStyle()`, Classic platform style restoration, `Qafl::notifyThemeApplied()`, and unchanged-font guard in `applyFontSize()` | reuse a single Qafl style across live theme changes, restore the platform style in Classic mode, avoid redundant font relayouts, and publish theme updates once after style/palette installation |
| `src/gui/MainWindow.cpp` | `QaflSettings.h` include and `themeChanged` sync in `setupThemeMenu` | keep `menuTheme` checked state synced with the 1-click Appearance switchers and avoid stale startup theme capture |
| `src/gui/KMessageWidget.cpp` | `Qafl::installThemeRefresh` in `KMessageWidgetPrivate::init` | re-apply Qafl or Classic message banner colors live when the application theme changes |
| `tests/gui/CMakeLists.txt` | `testqafllivetheme` and its translation dependency | pixel-verify live `Light -> Dark -> System -> Classic -> Light` transitions across mixed panes, topbar/App Menu switcher sync, and narrow-width collapse |
| `share/translations/keepassxc_ar.ts` | `Qafl::NewItem` context | localize the New item picker strings |
| `tests/CMakeLists.txt` | `QAFL_NO_MOTION=1` in `add_unit_test`'s test environment | animations off in every test |
| `COPYING` | `share/icons/qafl/*` block (Lucide ISC, Feather MIT) | license for the Qafl icon theme |

The database icon mapping is defined in `docs/design/database-icon-map.json`. Entry lists,
cards, search results, the group tree, and previews reach `DatabaseIcons::icon()` through
`Icons::entryIconPixmap` or `Icons::groupIconPixmap`. Those functions keep handling custom
icons and database badges. The built-in icon picker uses `DefaultIconModel`, which calls
`DatabaseIcons::icon()` directly. The icon number remains the same in Outline and Classic.

The main-window entry icon resolver can also render a letter tile. Words without any
letter or digit are skipped. An eligible title without any usable letters or digits
shows the default key. Initials from separate words get a zero-width non-joiner when
both characters have the Arabic bidi class. Mixed Latin and Arabic initials use their
own bidi order without an inserted separator.

## Batch 11: Product identity and coexistence

| Upstream files | Why |
|---|---|
| `README.md` | Introduce Qafl, credit KeePassXC, and document shared browser ownership and other coexistence caveats. |
| `src/main.cpp`, `src/gui/Application.cpp`, `src/gui/Application.h` | Set Qafl identity before config and instance initialization, use a distinct instance lock and socket, and offer the Windows settings import through the Qafl helper. |
| `CMakeLists.txt`, `src/CMakeLists.txt`, `share/windows/icon.rc`, `share/windows/wix-patch.xml`, `share/windows/wix-template.xml`, `share/windows/KPXC_ExitDlg.wxs`, `share/windows/KPXC_InstallDirDlg.wxs` | Link brand assets, rebrand installer text, and separate the Windows product, install paths, upgrade family, shortcuts, association, and executable version information. The Windows GUI is built as `Qafl.exe` (`CMakeLists.txt` sets `PROGNAME` to `Qafl` on Windows; WiX ids `CM_FP_Qafl.exe`/`CM_CP_Qafl.exe`; installers close only `Qafl.exe`). `keepassxc-cli` and `keepassxc-proxy` keep their names. |
| `src/gui/Icons.cpp`, `src/gui/Icons.h`, `src/gui/MainWindow.cpp`, `src/gui/MainWindow.ui` | Use the approved small/large app icons and taskbar-contrast tray variants; rebrand window, menu, and tray text for every theme. |
| `src/gui/AboutDialog.cpp`, `src/gui/AboutDialog.ui`, `src/gui/WelcomeWidget.cpp`, `src/gui/WelcomeWidget.ui` | Show the approved palette-specific wordmark and Qafl welcome text while keeping KeePassXC attribution, contributors, and license. |
| `src/gui/ApplicationSettingsWidget.cpp`, `src/gui/ApplicationSettingsWidgetGeneral.ui` | Rebrand settings and describe the new tray appearance choices without renaming the preference key. |
| `src/gui/DatabaseOpenDialog.cpp`, `src/gui/DatabaseOpenWidget.cpp`, `src/gui/DatabaseOpenWidget.ui`, `src/gui/DatabaseWidget.cpp`, `src/gui/wizard/NewDatabaseWizard.cpp` | Rebrand dialogs and database messages without changing format names or vault behavior. |
| `src/gui/databasekey/KeyFileEditWidget.cpp`, `src/gui/databasekey/PasswordEditWidget.cpp`, `src/gui/dbsettings/DatabaseSettingsWidgetBrowser.cpp`, `src/gui/passkeys/PasskeyExportDialog.ui`, `src/gui/passkeys/PasskeyImportDialog.ui`, `src/gui/reports/ReportsWidgetHibp.ui` | Rebrand app references in key, password, browser settings, passkey, and HIBP text; keep extension names and IDs. |
| `src/gui/osutils/nixutils/GlobalShortcutsPortal.cpp`, `src/gui/osutils/nixutils/NixUtils.cpp` | Rebrand visible Linux desktop portal descriptions without changing IDs or behavior. |
| `share/translations/keepassxc_*.ts` (all 48) | Match updated source strings and translations without reformatting XML; preserve upstream-name exceptions; the Arabic catalog writes the brand as قفل in translations only. Apply via `docs/design/rebrand_translations.py`. |
| `tests/CMakeLists.txt`, `tests/gui/CMakeLists.txt` | Set per-test config paths under the test build tree and register the brand suite. |

Fork-owned additions: `share/icons/qaflbrand.qrc`, `share/windows/qafl-installer-banner.png`, `share/windows/qafl-installer-wizard.png`, `docs/design/rebrand_translations.py`, and `tests/gui/TestQaflBrand.cpp`. The installer artwork derives from the approved light app icon and wordmark. The title-centering fix and its regression test are in the existing fork files `src/gui/styles/qafl/QaflCards.cpp` and `tests/gui/TestQaflLayout.cpp`.

Windows configuration paths follow the application name, so the upstream settings upgrade runs
within Qafl's own roaming and local folders. The first-run Qafl importer reads KeePassXC's settings
files from separate folders. Linux folder separation is intentionally deferred until after the beta.
On Linux, Qafl uses upstream's `keepassxc` config and state paths and its existing cache migration.

## Batch 14: Quick search ranking

Each field uses a case- and diacritics-insensitive subsequence. Earlier positions, word starts,
and uninterrupted runs earn bonuses. Gaps and longer fields lower the score. The best field
determines the entry rank, with a bonus for title matches and most recently modified first on ties.
For example, `gh` ranks GitHub above Graph Hub because its first matching letters are closer together.
Favorites appear once in the empty-query view. Recent shows up to eight other entries by modification time.

## Batch DK: Windows branding, Help and About

| File | Hook | Why |
|---|---|---|
| `share/windows/icon.rc` | `IDI_KDBX` | Compile the Qafl document icon into the existing file association slot. |
| `src/CMakeLists.txt` | `CPACK_NSIS_MUI_WELCOMEFINISHPAGE_BITMAP` | Use the Qafl BMP on NSIS installer pages. |
| `src/CMakeLists.txt` | `CPACK_NSIS_MUI_UNWELCOMEFINISHPAGE_BITMAP` | Use the Qafl BMP on NSIS uninstaller pages. |
| `src/CMakeLists.txt` | `CPACK_WIX_UI_BANNER` | Use the Qafl WiX banner BMP. |
| `src/CMakeLists.txt` | `CPACK_WIX_UI_DIALOG` | Use the Qafl WiX dialog BMP. |
| `src/CMakeLists.txt` | `CPACK_NSIS_URL_INFO_ABOUT` | Point the NSIS product link to Qafl on GitHub. |
| `src/CMakeLists.txt` | `CPACK_WIX_PROPERTY_ARPURLINFOABOUT` | Point the MSI product link to Qafl on GitHub. |
| `share/windows/wix-template.xml` | `DesktopShortcut` component GUID | Give the Qafl desktop shortcut a different Windows Installer component identity from KeePassXC. |
| `CMakeLists.txt` | `KPXC_FEATURE_UPDATES` default | Disable the update checker while the beta has no Qafl feed. |
| `CMakeLists.txt` | `QAFL_VERSION` | Record the Qafl beta identifier. |
| `CMakeLists.txt` | `QAFL_VERSION_DISPLAY` | Record the Qafl version shown in About. |
| `src/config-keepassx.h.in` | `QAFL_VERSION` | Expose the Qafl beta identifier to C++. |
| `src/config-keepassx.h.in` | `QAFL_VERSION_DISPLAY` | Expose the About version label to C++. |
| `src/gui/MainWindow.cpp` | `QaflLinks.h` include | Declare the Qafl issue tracker URL. |
| `src/gui/MainWindow.cpp` | `openBugReportUrl` | Open the Qafl issue tracker in every theme. |
| `src/gui/AboutDialog.cpp` | `QaflDialogs.h` include | Declare the Qafl About tab helper. |
| `src/gui/AboutDialog.cpp` | `Qafl::Dialogs::polishAbout` | Present the Qafl About tab under the Qafl theme. |
| `src/CMakeLists.txt` | `gui/qafl/settings/QaflSettingsPages.cpp # QAFL-HOOK: Qafl 7-page application settings` | build the Qafl 7-page Application Settings adapter |
| `src/CMakeLists.txt` | `gui/qafl/vault/QaflVaultSettings.cpp` | build the Qafl Vault Settings adapter |
| `src/gui/dbsettings/DatabaseSettingsDialog.cpp` | `QaflDialogs.h` include, `installVaultSettings`, `showVaultSecurityPage`, and `showVaultRemoteSection` | arrange existing settings and route security and remote sync actions to the corresponding Qafl pages |
| `src/gui/dbsettings/DatabaseSettingsWidgetBrowser.cpp` | `QaflPalette.h` and `QaflVaultSettings.h` includes, `storedBrowserKeyItem` in `updateModel`, and `Qt::EditRole` in `editIndex` and `editFinished` | mask stored key values in the Qafl table and keep the existing edit and save paths |
| `share/translations/keepassxc_ar.ts` | `Qafl::VaultSettings` context | localize the Vault Settings pages and help text |
| `share/translations/keepassxc_ar.ts` | `Qafl::SettingsPages` context | localize the 7-page settings titles, section headings, option captions, Advanced intro, and About page |
| `src/CMakeLists.txt` | `gui/qafl/entry/QaflSiteLogos.cpp # QAFL-HOOK: Qafl automatic site logos` inside `if(KPXC_FEATURE_NETWORK)` | build the Qafl automatic site-logo fetcher (installed per `DatabaseWidget` through the existing `Qafl::Layout::polishDatabaseWidget` hook; no new upstream C++ hook) |
| `src/CMakeLists.txt` | `gui/qafl/vault/QaflImport.cpp # QAFL-HOOK: Qafl calm import wizard` | build the Qafl three-step import wizard |
| `src/gui/wizard/ImportWizard.cpp` | `QaflImport.h` and `QaflPalette.h` includes; `if (Qafl::isActive()) Qafl::Import::install(this); // QAFL-HOOK: present the import wizard as three calm steps` | restyle the existing import wizard into three calm steps (source tiles, export instructions + file picker, secret-safe review) without altering any importer or database logic; classic theme stays upstream |
| `src/gui/styles/qafl/QaflPalette.cpp`, `qafl.qss` | `banner.warning` token, `ImportWizardPageSelect QLineEdit`, `QFrame[qaflNote="warning"]`, `QGroupBox[qaflFlatGroup="true"]` | 40 px import inputs, calm warning banner, and flat review container |
| `tests/gui/TestQaflDialogs.cpp` | `importSourceTilesAndKeyboard`, `importContinueRequiresFileAndEscCancels`, `importCsvParityAndSecretSafety`, `importRtlMirroring`, and import screenshots | verify tile→format mapping, completion guard, CSV parity with classic, secret confinement, Esc cancel, RTL mirroring, and screenshots |
| `src/CMakeLists.txt` | Build `QaflEdit.cpp` beside the existing Qafl preview module. |
| `src/gui/DatabaseWidget.cpp` | Declare the edit helper. Route existing-item edits through `beginInPlace`. Use `isEditing` and `isModified` in the existing editor state queries. |
| `src/gui/DatabaseWidget.cpp` | Preserve the form when the folder tree receives focus. Guard item and group selection, search and search exit, item and folder creation, folder duplication and editing, reports, vault settings, and vault close. Preserve the edited row through the automatic search refresh. |
| `src/gui/DatabaseWidget.cpp` | Run `Edit::clear` after the upstream lock prompts succeed and before the vault model or page changes. |
| `src/gui/EntryPreviewWidget.cpp` | Clear retained preview values when the hidden preview is cleared on lock. |
| `src/gui/MainWindow.cpp` | Ask the active vault to resolve its edit draft before opening application Settings. |
| `tests/gui/TestQaflLayout.cpp` | Exercise the edit actions, transactions, draft navigation, masking and lock, and RTL in the existing GUI suite. The Arabic fixture reads the pending strings above until they are merged into the catalog. |
| `src/CMakeLists.txt` | `gui/qafl/home/QaflHome.cpp # QAFL-HOOK: Qafl Home view` | build the Qafl Home view page |

The English catalog maps the Help and A14 wording using the original source keys. Apply
`dk-arabic-strings.tsv` after merging the Arabic catalog work. Decode literal `\n` as line
breaks in the multiline TS entries and preserve the bidi isolates in the About caption.

### Qafl 2.0 Milestone 2

| Upstream file | Hook | Purpose |
| --- | --- | --- |
| `src/gui/MainWindow.cpp` | `QaflLayout.h` include and `updateSetTagsMenu` | Omit the reserved Favorites tag from the item Tags submenu. |
| `src/gui/MainWindow.cpp` | `updateMenuActionState` | Show Delete permanently when applicable and use Restore in Qafl item menus. |
| `src/gui/MainWindow.cpp` | `databaseSaved` connection, `databaseStatusChanged`, and `updateEntryCountLabel` | Report the current vault's save or lock state in the Qafl status bar. |
| `src/gui/MainWindow.cpp` | `updateTrayIcon` | Keep Lock available for a single open vault in the Qafl tray menu. |
| `src/gui/MainWindow.cpp` | `keyPressEvent` | Focus the Qafl sidebar with F6 when visible. |
| `src/gui/MainWindow.cpp` | `ActionCollection::setDefaultShortcut` | Give Close vault Ctrl+F4 and use Ctrl+, and Ctrl+Q for Qafl on Windows. |
| `src/gui/DatabaseWidget.cpp` | `QaflUndo.h` include, `deleteEntries` and `deleteGroup` | Offer ten seconds of Undo (in the logo's strip and with Ctrl+Z) for entries and folders moved to the recycle bin. Locking, replacing, closing or leaving the vault ends it. Permanent deletion still follows the upstream confirmation and reference handling path. |
| `src/gui/DatabaseWidget.cpp` | `restoreSelectedEntries` | Route Qafl restores to the original surviving folder, with fallback to the vault root. |
| `src/gui/entry/EditEntryWidget.cpp` | `loadEntry` and tag serialization | Hide Favorites in the Qafl tag editor and its suggestions. Preserve the saved tag on edit. |
| `src/gui/tag/TagView.cpp` | `QaflLayout.h` include and `contextMenuRequested` | Rename or remove Qafl tags and saved searches. Keep Favorites reserved and check that the vault is still current before applying an edit. |
| `src/gui/tag/TagModel.cpp` | `data`, display role | Use Qafl vocabulary for the optional classic searches in Qafl. |

### Qafl 2.0 Milestone 3

| Upstream file | Hook | Purpose |
| --- | --- | --- |
| `src/CMakeLists.txt` | `gui/qafl/shell/QaflCockpit.cpp # QAFL-HOOK: Qafl credential cockpit` | Build the Qafl 2.0 credential cockpit helpers (syntax-colored password HTML, Large Type modal, live clipboard-wipe countdown pill, inline Guided Rotation bar). |
| `src/gui/EntryPreviewWidget.cpp` | `QaflCockpit.h` include and `if (Qafl::isActive()) { Qafl::Cockpit::applySyntaxPassword(m_ui->entryPasswordLabel, password); } else // QAFL-HOOK: syntax-colored revealed passwords` in `setPasswordVisible` | Render revealed passwords with syntax-colored letters/digits/symbols in `Qafl Code` while keeping masked-by-default and Classic behavior untouched. |
| `tests/gui/CMakeLists.txt` | `testqaflcockpit` | Exercise syntax-colored password HTML, Large Type lock clearing, live clipboard countdown pill, TOTP next-code & amber ring, Passkey strip, Guided Rotation staging/history/cancel/lock wipe, website-first editor, More options cleanup, and calm generator labels. |

### Qafl 2.0 Milestone 4

| Upstream file | Hook | Purpose |
| --- | --- | --- |
| `src/CMakeLists.txt` | `gui/qafl/entry/QaflTypeCards.cpp # QAFL-HOOK: Qafl type-aware visual cards` | Build the Qafl type-aware visual detail cards (Payment Card, offline Wi-Fi QR card, API Key `.env` card, and non-login item templates). |
| `tests/gui/CMakeLists.txt` | `testqafltypecards` (`TestQaflTypeCards.cpp`) | Verify payment card masking/reveal/copy/deduplication, offline Wi-Fi QR payload escaping/rendering/clear-on-lock, API key `.env` snippet masking/copy, and non-login hiding of empty login fields. |

### Task 6 Unified Inline Create/Edit, Named Chips, Recovery Codes & Secret-in-Notes
| `src/gui/DatabaseWidget.cpp` | `// QAFL-HOOK: create and edit entries in place` in `switchToEntryEdit(Entry*, bool)` | Route both entry creation and editing in Qafl Cards mode into `Qafl::Edit::beginInPlace(..., create, finishCreate)` while leaving Classic theme on `EditEntryWidget`. |
| `share/translations/keepassxc_ar.ts` | `Qafl::SafetySummary`, `Qafl::Cockpit`, `Qafl::Edit::Card`, `EntryPreviewWidget` contexts | Localize interactive Recovery Codes, Secret-in-Notes detection, named password action chips, and `GuidedRotationBar` action labels. |

### Task 7 Real Logos, Luminance Plates, Privacy Cache, Arabic Search & Smart Offline
| `src/core/EntrySearcher.h`, `src/core/EntrySearcher.cpp` | `// QAFL-HOOK: Arabic text normalization for vault search` | Fast-path Arabic normalization (`أ/إ/آ/ٱ → ا`, `ة → ه`, `ى → ي`, strip diacritics + tatweel) in vault search for case-insensitive non-exact terms; pure ASCII and exact (`+`) queries unchanged. |
| `src/gui/styles/qafl/QaflIcons.cpp` | `customEntryIcon(...)` luminance-based dark/light plate selection | Use warm light plate (`logoPlate`) behind dark transparent marks in Dark mode (`luminance < 0.35`), and elevated dark plate behind bright marks. |
| `src/gui/qafl/entry/QaflSiteLogos.{h,cpp}` | Private/internal host block + 30-day SHA-256 disk cache (`qafl-logos/`) | Block RFC 1918, loopback, link-local, ULA, internal TLDs, single-label, and mixed-script IDN homographs; cache positive fetches on disk for 30 days and clear via Security settings. |

### Task 8 Sync/Mobile, Backup History, PQ Summary & Browser `enroll-totp`
| Upstream file | Hook | Purpose |
| --- | --- | --- |
| `src/browser/BrowserMessageBuilder.{h,cpp}` | `ERROR_KEEPASS_INVALID_TOTP_URI = 35` (`// QAFL-HOOK: browser TOTP enrollment IPC`) | Return an explicit error code and message when `enroll-totp` receives an empty, >64 KiB, `hotp://`, or invalid URI. |
| `src/browser/BrowserService.{h,cpp}` | `setEnrollTotpHandler(...)` / `showEnrollTotpPrompt(...)` (`// QAFL-HOOK: browser TOTP enrollment handler decoupled from keepassxc_gui`) | Keep `browser` static lib decoupled from `keepassxc_gui` for MinGW link order while routing matched entries into `Qafl::EnrollTotp::Dialog`. |
| `src/browser/BrowserAction.{h,cpp}` | `BROWSER_REQUEST_ENROLL_TOTP` / `handleEnrollTotp(...)` (`// QAFL-HOOK: browser TOTP enrollment IPC`) | Require active client association and unlocked vault, enforce 64 KiB + `otpauth://totp/` rules, and encrypt the `enrolled` / `uuid` response. |
| `src/CMakeLists.txt`, `tests/gui/CMakeLists.txt` | `gui/qafl/entry/QaflEnrollTotp.cpp`, `testqaflenrolltotp` under `if(KPXC_FEATURE_BROWSER)` | Build and test the 6-state browser TOTP enrollment dialog, secret wipe, and encrypted IPC error cases. |
| `src/browser/NativeMessageInstaller.{h,cpp}` | `getReal*Path(...)` + `redirect*ForTests(...)` (`// QAFL-HOOK: tests never rewrite the real browser registrations`) | With `QAFL_NATIVE_MESSAGING_TEST_ROOT` set, registry keys go under `HKCU\Software\QaflTests\` and manifests under that folder; unset, behaviour is upstream's. |
| `tests/CMakeLists.txt` | `QAFL_NATIVE_MESSAGING_TEST_ROOT` in `add_unit_test`'s test environment | every ctest run keeps browser registrations in the test build tree |

### Small windows (Windows step 10 of the v3 design)
| Upstream file | Hook | Purpose |
| --- | --- | --- |
| `src/gui/Application.cpp` | `Qafl::Windows::install()` after the theme is on | Dress every dialog of the app from outside. Dialogs in guarded folders need no hook of their own. |
| `src/gui/AboutDialog.cpp`, `src/gui/DatabaseOpenDialog.cpp`, `src/gui/PasswordGeneratorWidget.cpp`, `src/gui/TotpExportSettingsDialog.cpp` | `Qafl::Sheet::dress(...)` | These choose their own window flags, or are not dialogs, so they ask for the shape themselves. |
| `src/gui/MessageBox.cpp` | `setProperty("qaflAnswer", ...)` on each button | Tell which answer a button stands for, whatever its words are. |
| `src/gui/ShortcutSettingsPage.cpp`, `src/gui/dbsettings/DatabaseSettingsWidgetBrowser.cpp`, `src/gui/group/EditGroupWidget.cpp` | A window title | A window without a name cannot say what it is. |
| `src/gui/entry/EditEntryWidget.cpp` | "Remove Spaces in Password?" goes through `tr()`, and a yes changes what is saved | The question had no Arabic, and the spaces were saved anyway. |
| `src/gui/tag/TagView.cpp` | Reuse the title "Confirm Remove Tag" | One name for one question. |
| `src/gui/DatabaseWidget.cpp` | `Qafl::Folder::edit(...)` in `switchToGroupEdit` | A folder is edited in one small window. The classic look keeps `EditGroupWidget`. |
| `src/gui/MainWindow.cpp` | `Qafl::Tray::makeMenu(this)` in `updateTrayIcon` | Qafl's own tray menu. The classic look keeps upstream's. |
| `src/CMakeLists.txt`, `tests/gui/CMakeLists.txt` | `gui/styles/qafl/QaflSheet.cpp`, `gui/qafl/windows/*`, `gui/qafl/entry/QaflFolder.cpp`, `gui/qafl/entry/QaflPasskeys.cpp`, `gui/qafl/shell/QaflTray.cpp`, `gui/qafl/shell/QaflUndo.cpp`, `gui/qafl/home/QaflNewItemPicker.cpp`, `gui/qafl/home/QaflPaste.cpp`; `testqaflwindows`, `testqaflfolder`, `testqaflundo`, `testqaflpaste` | Build and test them. `gui/qafl/settings/QaflBrowserHub.cpp` is gone: the browser page of the settings does its work. |
