/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */


#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/shell/QaflShell_p.h"
#include "config-keepassx.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/settings/QaflBrowserHub.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/entry/QaflQrScanner.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/qafl/shell/QaflShortcuts.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagView.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPixmapCache>
#include <QPushButton>
#include <QPointer>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <numeric>

namespace Qafl::Shell
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Shell)
        };
    }
} // namespace Qafl::Shell

namespace Qafl::Shell
{
    namespace detail
    {
        Sidebar::Sidebar(DatabaseWidget* database,
                DatabaseTabWidget* tabs,
                QAction* safetyCheck,
                QAction* settingsAction,
                QAction* autoTypeAction,
                QLineEdit* searchEdit)
            : m_database(database)
            , m_tabs(tabs)
            , m_searchEdit(searchEdit)
            , m_groups(database->groupView())
            , m_tags(database->findChild<TagView*>(QStringLiteral("tagView")))
            , m_home(new SidebarButton("qaflHome", Text::tr("Home"), IconTheme::homeIcon(), this))
            , m_all(new SidebarButton("qaflAllItems", Text::tr("All items"), icons()->icon("list"), this))
            , m_favorites(new SidebarButton("qaflFavorites", Text::tr("Favorites"), IconTheme::favoriteStar(false), this))
            , m_codes(new SidebarButton("qaflOneTimeCodes", Text::tr("One-time codes"), icons()->icon("totp"), this))
            , m_passkeysBtn(new SidebarButton("qaflPasskeys", Text::tr("Passkeys"), icons()->icon("passkey"), this))
            , m_safety(new SidebarButton("qaflSafetyCheck", Text::tr("Safety Check"), icons()->icon("security-high"), this))
            , m_categoriesHeader(new CollapsibleHeading("qaflCategoriesHeader", Text::tr("Categories"), this, Metrics::Space3))
            , m_categoriesContainer(new QWidget(this))
            , m_foldersHeader(new QLabel(Text::tr("Folders"), this))
            , m_footerDivider(new RailDivider(this))
            , m_recycle(new SidebarButton("qaflRecycleBin", Text::tr("Recently deleted"), icons()->icon("trash"), this))
            , m_browserBtn(new BrowserStatusButton(this))
            , m_settingsBtn(new SidebarButton("qaflRailSettings", Text::tr("Settings"), icons()->icon("configure"), this))
        {
            const Qafl::Trace::Scope trace("cold-sidebar-ctor");
            m_safety->setWarningBadge(true);
            auto* splitter = qobject_cast<QSplitter*>(m_groups->parentWidget());
            auto* mainSplitter = splitter ? qobject_cast<QSplitter*>(splitter->parentWidget()) : nullptr;
            m_splitter = splitter;
            m_mainSplitter = mainSplitter;
            if (splitter->count() >= 2) {
                m_tagsSection = splitter->widget(1);
            }
            splitter->replaceWidget(0, this);
            splitter->setCollapsible(0, false);
            applySplitterBounds();

            // Always-visible Pinned Searches section (between Safety Check and the browse block).
            m_pinnedSection = new QWidget(this);
            m_pinnedSection->setObjectName(QStringLiteral("qaflPinnedSection"));
            auto* pinnedLayout = new QVBoxLayout(m_pinnedSection);
            pinnedLayout->setContentsMargins(0, Metrics::s(6), 0, Metrics::s(2));
            pinnedLayout->setSpacing(0);
            auto* pinnedHeaderRow = new QHBoxLayout;
            pinnedHeaderRow->setContentsMargins(
                Metrics::s(Metrics::Space3), Metrics::s(2), Metrics::s(Metrics::Space2), Metrics::s(2));
            pinnedHeaderRow->setSpacing(Metrics::s(Metrics::Space1));
            m_pinnedHeader = new QLabel(Text::tr("Pinned searches"), m_pinnedSection);
            m_pinnedHeader->setObjectName(QStringLiteral("qaflPinnedHeader"));
            m_pinnedHeader->setProperty("qaflSecondary", true);
            m_pinnedHeader->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(m_pinnedHeader, Type::listSection);
            m_pinCurrentBtn = new QToolButton(m_pinnedSection);
            m_pinCurrentBtn->setObjectName(QStringLiteral("qaflPinCurrentSearch"));
            m_pinCurrentBtn->setAutoRaise(true);
            m_pinCurrentBtn->setCursor(Qt::PointingHandCursor);
            m_pinCurrentBtn->setFocusPolicy(Qt::StrongFocus);
            m_pinCurrentBtn->setText(Text::tr("+ Pin"));
            m_pinCurrentBtn->setToolTip(Text::tr("Pin current search to sidebar"));
            m_pinCurrentBtn->setAccessibleName(Text::tr("Pin current search to sidebar"));
            Type::apply(m_pinCurrentBtn, Type::captionStrong);
            m_pinCurrentBtn->hide();
            connect(m_pinCurrentBtn, &QToolButton::clicked, this, [this] {
                const QString q = m_database ? m_database->getCurrentSearch().trimmed() : QString();
                if (q.isEmpty() || q == QLatin1String("*")) {
                    return;
                }
                auto pinned = Settings::pinnedSearches();
                if (!pinned.contains(q)) {
                    pinned.append(q);
                    Settings::setPinnedSearches(pinned);
                }
            });
            pinnedHeaderRow->addWidget(m_pinnedHeader, 1);
            pinnedHeaderRow->addWidget(m_pinCurrentBtn, 0);
            pinnedLayout->addLayout(pinnedHeaderRow);
            m_pinnedListHost = new QWidget(m_pinnedSection);
            m_pinnedListLayout = new QVBoxLayout(m_pinnedListHost);
            m_pinnedListLayout->setContentsMargins(0, 0, 0, 0);
            m_pinnedListLayout->setSpacing(0);
            pinnedLayout->addWidget(m_pinnedListHost);
            m_pinnedSection->hide();

            // Slim row holding only the collapse toggle (the segmented Folders/Types/Tags
            // control is gone in D1: every section lives in the one scrolling column).
            m_railRow = new QWidget(this);
            m_railRow->setObjectName(QStringLiteral("qaflRailControls"));
            auto* railRowLayout = new QHBoxLayout(m_railRow);
            railRowLayout->setContentsMargins(
                Metrics::s(Metrics::Space2), Metrics::s(2), Metrics::s(Metrics::Space2), Metrics::s(Metrics::Space1));
            railRowLayout->setSpacing(0);
            railRowLayout->addStretch(1);

            m_railCollapse = new QToolButton(m_railRow);
            m_railCollapse->setObjectName(QStringLiteral("qaflRailCollapse"));
            m_railCollapse->setCheckable(true);
            m_railCollapse->setAutoRaise(true);
            m_railCollapse->setFocusPolicy(Qt::StrongFocus);
            m_railCollapse->setCursor(Qt::PointingHandCursor);
            m_railCollapse->setFixedSize(Metrics::s(24), Metrics::s(24));
            m_railCollapse->setIconSize(Metrics::size(14, 14));
            m_railCollapse->setIcon(icons()->icon(panelIconName(this)));
            m_railCollapse->setToolTip(tooltip(Text::tr("Collapse sidebar"), QKeySequence(QStringLiteral("Ctrl+\\"))));
            m_railCollapse->setAccessibleName(Text::tr("Collapse sidebar"));
            railRowLayout->addWidget(m_railCollapse, 0, Qt::AlignVCenter);

            auto* collapseShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Backslash), this, [this] {
                if (m_railCollapse && m_railCollapse->isVisible()) {
                    m_railCollapse->click();
                }
            });
            Shortcuts::describe(collapseShortcut, Text::tr("Collapse or expand sidebar"));

            connect(m_railCollapse, &QToolButton::toggled, this, [this](bool collapsed) {
                if (!m_applyingAutoCollapse && m_responsiveWindow) {
                    // A manual toggle wins until the window crosses the breakpoint again.
                    m_userOverrodeAuto = m_responsiveWindow->width() < AutoCollapseWidth;
                    m_autoCollapsed = false;
                }
                setRailCollapsed(collapsed);
            });
            QTimer::singleShot(0, this, [this] {
                if (auto* topLevel = window(); topLevel && topLevel != this) {
                    m_responsiveWindow = topLevel;
                    topLevel->installEventFilter(this);
                    applyResponsiveCollapse();
                }
            });

            if (mainSplitter && mainSplitter->count() >= 2) {
                m_listPane = mainSplitter->widget(1);
                // Wrap the content stack inside SheetFrame + SheetHost for the Windows 11 framed sheet.
                auto* sheetHost = new SheetHost;
                auto* sheetHostLayout = new QVBoxLayout(sheetHost);
                sheetHostLayout->setContentsMargins(0, 0, 0, 0);
                sheetHostLayout->setSpacing(0);
                auto* sheetFrame = new SheetFrame(sheetHost);
                auto* sheetFrameLayout = new QVBoxLayout(sheetFrame);
                sheetFrameLayout->setContentsMargins(0, 0, 0, 0);
                sheetFrameLayout->setSpacing(0);
                m_contentStack = new QStackedWidget(sheetFrame);
                m_contentStack->setObjectName(QStringLiteral("qaflContentStack"));
                sheetFrameLayout->addWidget(m_contentStack, 1);
                sheetHostLayout->addWidget(sheetFrame, 1);
                mainSplitter->replaceWidget(1, sheetHost);
                {
                    const Qafl::Trace::Scope homepageTrace("cold-sidebar-homepage");
                    m_homePage = new Home::Widget(database, m_contentStack);
                }
                {
                    const Qafl::Trace::Scope safetypageTrace("cold-sidebar-safetypage");
                    m_safetyPage = new Watchtower::Widget(m_contentStack);
                }
                if (auto* layout = qobject_cast<QVBoxLayout*>(m_listPane->layout())) {
                    m_returnBar = createSafetyReturnBar(m_listPane, &m_returnContext);
                    layout->insertWidget(0, m_returnBar);
                }
                connect(m_safetyPage, &Watchtower::Widget::attentionChanged,
                        this, &Sidebar::setSafetyAttention);
                m_contentStack->addWidget(m_listPane);
                m_contentStack->addWidget(m_homePage);
                m_contentStack->addWidget(m_safetyPage);
                m_browserPageHost = new QWidget(m_contentStack);
                m_browserPageHost->setObjectName(QStringLiteral("qaflBrowserHubHost"));
                auto* browserHostLayout = new QVBoxLayout(m_browserPageHost);
                browserHostLayout->setContentsMargins(0, 0, 0, 0);
                browserHostLayout->setSpacing(0);
                m_browserPlaceholder = createBrowserPlaceholder(m_browserPageHost, settingsAction);
                browserHostLayout->addWidget(m_browserPlaceholder, 1);
                m_contentStack->addWidget(m_browserPageHost);
#ifdef KPXC_FEATURE_BROWSER
                BrowserHub::Widget* browserHub = nullptr;
                {
                    const Qafl::Trace::Scope browserhubTrace("cold-sidebar-browserhub");
                    browserHub = new BrowserHub::Widget(database, m_browserPageHost);
                }
                setBrowserHubWidget(browserHub);
                connect(browserHub, &BrowserHub::Widget::entryOpenRequested, this, [this](Entry* entry) {
                    if (!entry || !entry->group() || !m_database || m_database->isLocked()) {
                        return;
                    }
                    hideHome();
                    Cards::resetTypeFilter(m_database->entryView());
                    m_database->endSearch();
                    m_groups->setCurrentGroup(entry->group());
                    auto* view = m_database->entryView();
                    view->setCurrentEntry(entry);
                    const auto idx = view->indexFromEntry(entry);
                    if (idx.isValid()) {
                        view->scrollTo(idx);
                    }
                    if (auto* preview = m_database->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"))) {
                        if (!config()->get(Config::GUI_HidePreviewPanel).toBool()) {
                            preview->show();
                        }
                    }
                    view->setFocus();
                });
                connect(browserHub, &BrowserHub::Widget::browserSettingsRequested, this, [this, settingsAction] {
                    auto* settings = window()->findChild<ApplicationSettingsWidget*>(QStringLiteral("settingsWidget"));
                    if (!settings || !settingsAction || !settingsAction->isEnabled()) {
                        return;
                    }
                    if (!settings->isVisible()) {
                        settingsAction->trigger();
                    }
                    if (settings->isVisible()) {
                        SettingsPages::openSection(settings, QStringLiteral("browser"));
                    }
                });
#endif
                connect(m_safetyPage, &Watchtower::Widget::entryActivated, this, &Sidebar::openSafetyEntry);
                connect(m_safetyPage, &Watchtower::Widget::showItemsRequested, this, &Sidebar::openSafetyList);
                connect(m_safetyPage, &Watchtower::Widget::advancedReportsRequested,
                        database, &DatabaseWidget::switchToDatabaseReports);
                connect(m_safetyPage, &Watchtower::Widget::backupSettingsRequested,
                        this, [this, settingsAction] { openBackupSettings(settingsAction); });
                connect(m_safetyPage, &Watchtower::Widget::emergencySheetRequested, this, [this] {
                    if (!m_database->isLocked()) {
                        EmergencySheet::showDialog(window(), EmergencySheet::readFacts(m_database->database().data()));
                    }
                });
                m_listPane->show();
                m_contentStack->setCurrentWidget(m_listPane);
                mainSplitter->setStretchFactor(1, 100);
                mainSplitter->setCollapsible(1, false);
            }

            m_categoriesContainer->setObjectName(QStringLiteral("qaflCategoriesList"));
            m_categoriesHeader->setChecked(Settings::categoriesExpanded());
            connect(m_categoriesHeader, &QToolButton::toggled, this, [this](bool expanded) {
                Settings::setCategoriesExpanded(expanded);
                applyRailState();
            });
            auto* categoriesLayout = new QVBoxLayout(m_categoriesContainer);
            categoriesLayout->setContentsMargins(0, 0, 0, 0);
            categoriesLayout->setSpacing(0);
            m_categoriesContainer->hide();

            const auto& types = NewItem::itemTypes();
            for (int i = 0; i < NewItem::TypeCount; ++i) {
                const auto& type = types[i];
                const QByteArray objName = QByteArrayLiteral("qaflCategory_") + type.id;
                auto* btn = new SidebarButton(objName.constData(),
                                              NewItem::typeName(type),
                                              icons()->icon(QLatin1String(type.icon),
                                                            true,
                                                            QColor(current().textSecondary)),
                                              m_categoriesContainer);
                btn->setCountRevealOnHover(true);
                btn->setProperty("qaflCategoryType", QString::fromLatin1(type.id));
                btn->hide();
                categoriesLayout->addWidget(btn);
                m_categoryButtons[i] = btn;
                btn->setArrowHandler([this, btn](int delta) { moveSidebarFocus(btn, delta); });
                connect(btn, &QToolButton::clicked, this, [this, id = type.id] {
                    if (!m_database->isEntryViewActive()) {
                        m_database->switchToMainView();
                    }
                    hideHome();
                    Cards::resetTypeFilter(m_database->entryView());
                    activateSearch(Layout::typeQuery(id));
                });
            }

            m_foldersHeaderRow = new QWidget(this);
            m_foldersHeaderRow->setObjectName(QStringLiteral("qaflFoldersHeaderRow"));
            auto* foldersHeaderLayout = new QHBoxLayout(m_foldersHeaderRow);
            foldersHeaderLayout->setContentsMargins(
                Metrics::margins(Metrics::Space3, Metrics::Space2, Metrics::Space2, Metrics::Space2));
            foldersHeaderLayout->setSpacing(Metrics::s(Metrics::Space1));
            m_foldersHeader->setObjectName(QStringLiteral("qaflFoldersHeader"));
            m_foldersHeader->setProperty("qaflSecondary", true);
            m_foldersHeader->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            m_foldersHeader->setFixedHeight(Metrics::s(28));
            Type::apply(m_foldersHeader, Type::captionStrong);
            const auto applyFoldersMuted = [this] {
                auto pal = m_foldersHeader->palette();
                pal.setColor(QPalette::All,
                             QPalette::WindowText,
                             isActive() ? QColor(current().textSecondary)
                                        : QPalette().color(QPalette::WindowText));
                m_foldersHeader->setPalette(pal);
            };
            applyFoldersMuted();
            installThemeRefresh(m_foldersHeader, applyFoldersMuted);
            foldersHeaderLayout->addWidget(m_foldersHeader, 1);

            m_newFolderBtn = new QToolButton(m_foldersHeaderRow);
            m_newFolderBtn->setObjectName(QStringLiteral("qaflNewFolderBtn"));
            m_newFolderBtn->setAutoRaise(true);
            m_newFolderBtn->setCursor(Qt::PointingHandCursor);
            m_newFolderBtn->setFocusPolicy(Qt::StrongFocus);
            m_newFolderBtn->setFixedSize(Metrics::size(24, 24));
            m_newFolderBtn->setIconSize(Metrics::size(14, 14));
            m_newFolderBtn->setToolTip(Text::tr("New folder"));
            m_newFolderBtn->setAccessibleName(Text::tr("New folder"));
            connect(m_newFolderBtn, &QToolButton::clicked, this, [this] {
                if (auto* top = window()) {
                    if (auto* act = top->findChild<QAction*>(QStringLiteral("actionGroupNew"))) {
                        act->trigger();
                    }
                }
            });
            foldersHeaderLayout->addWidget(m_newFolderBtn, 0, Qt::AlignTrailing | Qt::AlignVCenter);
            m_groups->setProperty("qaflShellFolders", true);
            const auto applyFolderTreeStyle = [this](bool active) {
                m_groups->setRootIsDecorated(!active);
                m_groups->setIndentation(active ? Metrics::s(16) : 20);
            };
            applyFolderTreeStyle(isActive());
            connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, applyFolderTreeStyle);
            auto* folderHover = new FolderHoverAnimator(m_groups);
            m_groups->setItemDelegate(new FolderDelegate(m_groups, folderHover));
            m_groups->installEventFilter(this);
            m_groups->viewport()->installEventFilter(this);

            auto* layout = new QVBoxLayout(this);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(0);

            // D1: one scrolling column (nav, pinned searches, Categories, Folders, Tags)
            // with the footer pinned below it (divider, Recycle bin, browser status, Settings).
            m_scroll = new QScrollArea(this);
            m_scroll->setObjectName(QStringLiteral("qaflSidebarScroll"));
            m_scroll->setFrameShape(QFrame::NoFrame);
            m_scroll->setWidgetResizable(true);
            m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            m_scrollContent = new QWidget(m_scroll);
            m_scrollContent->setObjectName(QStringLiteral("qaflSidebarScrollContent"));
            auto* scrollLayout = new QVBoxLayout(m_scrollContent);
            scrollLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, Metrics::s(Metrics::Space2));
            scrollLayout->setSpacing(0);
            m_scroll->setWidget(m_scrollContent);
            const auto applyScrollColors = [this] {
                if (!isActive()) {
                    m_scroll->setPalette(QPalette());
                    m_scrollContent->setPalette(QPalette());
                    if (m_scroll->viewport()) {
                        m_scroll->viewport()->setPalette(QPalette());
                    }
                    return;
                }
                const auto colors = current();
                QPalette pal = m_scroll->palette();
                pal.setColor(QPalette::All, QPalette::Window, QColor(colors.bgWindow));
                pal.setColor(QPalette::All, QPalette::Base, QColor(colors.bgWindow));
                m_scroll->setPalette(pal);
                m_scrollContent->setPalette(pal);
                if (m_scroll->viewport()) {
                    m_scroll->viewport()->setPalette(pal);
                }
            };
            applyScrollColors();
            installThemeRefresh(m_scroll, applyScrollColors);

            scrollLayout->addWidget(m_home);
            scrollLayout->addWidget(m_all);
            scrollLayout->addWidget(m_favorites);
            scrollLayout->addWidget(m_codes);
            scrollLayout->addWidget(m_passkeysBtn);
            scrollLayout->addWidget(m_safety);
            scrollLayout->addWidget(m_pinnedSection);
            scrollLayout->addWidget(m_categoriesHeader);
            scrollLayout->addWidget(m_categoriesContainer);
            scrollLayout->addWidget(m_foldersHeaderRow);
            m_groups->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            scrollLayout->addWidget(m_groups);
            scrollLayout->addStretch(1);

            layout->addWidget(m_scroll, 1);
            layout->addSpacing(Metrics::s(Metrics::Space2));
            layout->addWidget(m_footerDivider);
            layout->addWidget(m_recycle);
            layout->addWidget(m_browserBtn);
            // The collapse toggle shares the Settings row: beside it when expanded,
            // stacked under the Settings icon in the collapsed rail.
            auto* footerRow = new QWidget(this);
            footerRow->setObjectName(QStringLiteral("qaflSidebarFooterRow"));
            m_footerRowLayout = new QBoxLayout(QBoxLayout::LeftToRight, footerRow);
            m_footerRowLayout->setContentsMargins(0, 0, 0, 0);
            m_footerRowLayout->setSpacing(0);
            m_footerRowLayout->addWidget(m_settingsBtn, 1);
            m_footerRowLayout->addWidget(m_railRow, 0);
            layout->addWidget(footerRow);
            installEventFilter(this);
            for (auto* descendant : findChildren<QWidget*>()) {
                if (descendant != m_groups && !descendant->property("qaflHoverTracked").toBool()) {
                    descendant->installEventFilter(this);
                    descendant->setProperty("qaflHoverTracked", true);
                }
            }
            if (m_tagsSection) {
                mountTagsSection(true);
                m_tagsSection->installEventFilter(this);
                connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, &Sidebar::mountTagsSection);
            }
            connect(m_browserBtn, &QToolButton::clicked, this, [this] { showBrowserHub(); });
            m_settingsBtn->setVisible(settingsAction != nullptr);
            if (settingsAction) {
                connect(m_settingsBtn, &QToolButton::clicked, settingsAction, &QAction::trigger);
            }
            m_groups->show();

            const auto wireDynamicArrow = [this](auto* button) {
                button->setArrowHandler([this, button](int delta) { moveSidebarFocus(button, delta); });
            };
            wireDynamicArrow(m_home);
            wireDynamicArrow(m_all);
            wireDynamicArrow(m_favorites);
            wireDynamicArrow(m_codes);
            wireDynamicArrow(m_passkeysBtn);
            wireDynamicArrow(m_safety);
            wireDynamicArrow(m_recycle);
            wireDynamicArrow(m_browserBtn);
            wireDynamicArrow(m_settingsBtn);

            connect(m_home, &QToolButton::clicked, this, [this] {
                if (!m_database->isEntryViewActive()) {
                    m_database->switchToMainView();
                }
                Cards::resetTypeFilter(m_database->entryView());
                showHome();
            });
            connect(m_all, &QToolButton::clicked, this, [this] {
                if (!m_database->isEntryViewActive()) {
                    m_database->switchToMainView();
                }
                hideHome();
                Cards::resetTypeFilter(m_database->entryView());
                activateSearch(QStringLiteral("*"));
            });
            connect(m_favorites, &QToolButton::clicked, this, [this] {
                if (!m_database->isEntryViewActive()) {
                    m_database->switchToMainView();
                }
                hideHome();
                Cards::resetTypeFilter(m_database->entryView());
                activateSearch(Layout::favoritesQuery());
            });
            connect(m_codes, &QToolButton::clicked, this, [this] {
                if (!m_database->isEntryViewActive()) {
                    m_database->switchToMainView();
                }
                hideHome();
                Cards::resetTypeFilter(m_database->entryView());
                activateSearch(codesQuery());
            });
            connect(m_passkeysBtn, &QToolButton::clicked, this, [this] {
                if (!m_database->isEntryViewActive()) {
                    m_database->switchToMainView();
                }
                hideHome();
                Cards::resetTypeFilter(m_database->entryView());
                activateSearch(passkeysQuery());
            });
            bindButton(m_safety, safetyCheck, m_safety->text());
            connect(m_recycle, &QToolButton::clicked, this, [this] {
                if (auto* bin = recycleBin(); bin && Edit::allowLeaving(m_database)) {
                    if (!m_database->isEntryViewActive()) {
                        m_database->switchToMainView();
                    }
                    hideHome();
                    Cards::resetTypeFilter(m_database->entryView());
                    m_database->endSearch();
                    m_groups->setCurrentGroup(bin);
                }
            });
            connect(m_groups, &QAbstractItemView::clicked, this, [this](const QModelIndex& clicked) {
                const QPersistentModelIndex prevSelected = m_groupBeforePress;
                const bool wasSuppressed = m_wasSuppressedBeforePress;
                m_groupBeforePress = QPersistentModelIndex();
                m_wasSuppressedBeforePress = false;
                m_sidebarQuery.clear();
                if (!m_suppressLeaveHome) {
                    hideHome();
                }
                Cards::resetTypeFilter(m_database->entryView());
                if (clicked == m_groups->currentIndex() && m_database->isSearchActive()
                    && !config()->get(Config::SearchLimitGroup).toBool()) {
                    m_database->endSearch();
                }
                // Click-anywhere-on-folder expand/collapse (no left disclosure arrow needed).
                if (isActive() && m_groups->model() && m_groups->model()->hasChildren(clicked)) {
                    if (!m_groups->isExpanded(clicked)) {
                        m_groups->expand(clicked);
                    } else if (prevSelected == clicked && !wasSuppressed) {
                        m_groups->collapse(clicked);
                    }
                }
            });
            connect(m_groups, &QAbstractItemView::activated, this, [this](const QModelIndex&) {
                m_sidebarQuery.clear();
                if (!m_suppressLeaveHome) {
                    hideHome();
                }
                Cards::resetTypeFilter(m_database->entryView());
            });
            for (auto* control : tagNavigation()) {
                control->installEventFilter(this);
                if (auto* view = qobject_cast<TagView*>(control)) {
                    const auto enterList = [this](const QModelIndex&) {
                        m_sidebarQuery.clear();
                        if (!m_suppressLeaveHome) {
                            hideHome();
                        }
                        Cards::resetTypeFilter(m_database->entryView());
                    };
                    connect(view, &QAbstractItemView::clicked, this, enterList);
                    connect(view, &QAbstractItemView::activated, this, enterList);
                }
            }
            if (searchEdit) {
                connect(searchEdit, &QLineEdit::textEdited, this, [this, tabs](const QString& text) {
                    if (!text.isEmpty() && tabs && tabs->currentDatabaseWidget() == m_database && (isHomeVisible() || isSafetyVisible())) {
                        hideHome();
                    }
                });
            }
            if (m_homePage) {
                connect(m_homePage, &Home::Widget::entryOpenRequested, this, [this, searchEdit](Entry* entry) {
                    if (!entry || !entry->group() || entry->isRecycled() || !m_database || m_database->isLocked()) {
                        return;
                    }
                    hideHome();
                    if (searchEdit && searchEdit->hasFocus()) {
                        m_database->entryView()->setFocus();
                    }
                    if (config()->get(Config::SearchLimitGroup).toBool() && m_database->database()) {
                        m_groups->setCurrentGroup(m_database->database()->rootGroup());
                    }
                    activateSearch(QStringLiteral("*"));
                    auto* view = m_database->entryView();
                    if (!view->indexFromEntry(entry).isValid()) {
                        m_database->endSearch();
                        m_groups->setCurrentGroup(entry->group());
                    }
                    view->setCurrentEntry(entry);
                    const auto idx = view->indexFromEntry(entry);
                    if (idx.isValid()) {
                        view->scrollTo(idx);
                    }
                    if (auto* preview = m_database->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"))) {
                        if (!config()->get(Config::GUI_HidePreviewPanel).toBool()) {
                            preview->show();
                        }
                    }
                    view->setFocus();
                });
                connect(m_homePage, &Home::Widget::entryFillRequested, this, [this, autoTypeAction](Entry* entry) {
                    if (!entry || !entry->group() || entry->isRecycled() || !m_database || m_database->isLocked()) {
                        return;
                    }
                    {
                        const QScopedValueRollback suppress(m_suppressLeaveHome, true);
                        if (m_database->isSearchActive()) {
                            m_database->endSearch();
                        }
                        m_groups->setCurrentGroup(entry->group());
                        auto* view = m_database->entryView();
                        view->clearSelection();
                        view->setCurrentEntry(entry);
                    }
                    if (m_database->currentSelectedEntry() != entry) {
                        return;
                    }
                    if (autoTypeAction && autoTypeAction->isEnabled()) {
                        autoTypeAction->trigger();
                    }
                });
                connect(m_homePage, &Home::Widget::safetyCheckRequested, this, &Sidebar::showSafety);
                connect(m_homePage, &Home::Widget::backupSettingsRequested,
                        this, [this, settingsAction] { openBackupSettings(settingsAction); });
                connect(m_homePage, &Home::Widget::settingsRequested, this, [settingsAction] {
                    if (settingsAction && settingsAction->isEnabled() && !settingsAction->isChecked()) {
                        settingsAction->trigger();
                    }
                });
            }

            connect(database, &DatabaseWidget::searchModeActivated, this, [this] {
                if (!m_suppressLeaveHome) {
                    hideHome();
                }
                refresh();
            });
            // listModeActivated is emitted before the current search text is cleared.
            connect(database, &DatabaseWidget::listModeActivated, this, [this] { m_sidebarQuery.clear(); });
            connect(database, &DatabaseWidget::listModeActivated, this, &Sidebar::refresh, Qt::QueuedConnection);
            connect(database, &DatabaseWidget::groupChanged, this, [this] {
                m_sidebarQuery.clear();
                if (!m_suppressLeaveHome) {
                    hideHome();
                }
                refresh();
            });
            m_categoriesTimer.setSingleShot(true);
            m_categoriesTimer.setInterval(CategoriesDebounceMs);
            connect(&m_categoriesTimer, &QTimer::timeout, this, &Sidebar::refreshCategoriesNow);

            connect(database, &DatabaseWidget::databaseModified, this, &Sidebar::refresh);
            connect(database, &DatabaseWidget::databaseModified, this, &Sidebar::scheduleCategoriesRefresh);
            connect(database, &DatabaseWidget::databaseReplaced, this, [this] {
                clearSafety();
                bindSafetyAnalysis();
                m_sidebarQuery.clear();
                refresh();
            });
            connect(database, &DatabaseWidget::databaseReplaced, this, &Sidebar::refreshCategoriesNow);
            connect(database, &DatabaseWidget::databaseUnlocked, this, [this] { onDatabaseUnlocked(); });
            connect(database, &DatabaseWidget::databaseLocked, this, [this] {
                clearSafety();
                m_sidebarQuery.clear();
                if (m_homePage) {
                    m_homePage->clear();
                }
                hideHome();
                refreshCategoriesNow();
            });
            connect(tabs, &DatabaseTabWidget::databaseClosed, this, [this] {
                if (m_tabs->indexOf(m_database) < 0) {
                    clearSafety();
                }
            });
            connect(database, &DatabaseWidget::currentModeChanged, this, &Sidebar::refresh);
            connect(database->entryView(), &EntryView::entrySelectionChanged, this, [this](Entry* entry) {
                if (m_returnEntry != entry) {
                    dismissSafetyReturn();
                }
            });
            bindSafetyAnalysis();
            connect(m_groups->model(), &QAbstractItemModel::rowsInserted, this, &Sidebar::syncRecycleBinRow);
            connect(m_groups->model(), &QAbstractItemModel::rowsRemoved, this, &Sidebar::syncRecycleBinRow);
            connect(m_groups->model(), &QAbstractItemModel::rowsMoved, this, &Sidebar::syncRecycleBinRow);
            connect(m_groups->model(), &QAbstractItemModel::modelReset, this, &Sidebar::syncRecycleBinRow);
            connect(m_groups->model(), &QAbstractItemModel::rowsInserted, this, &Sidebar::refresh,
                    Qt::QueuedConnection);
            connect(m_groups->model(), &QAbstractItemModel::rowsRemoved, this, &Sidebar::refresh,
                    Qt::QueuedConnection);
            connect(m_groups->model(), &QAbstractItemModel::modelReset, this, &Sidebar::refresh,
                    Qt::QueuedConnection);
            connect(m_groups->model(), &QAbstractItemModel::modelReset, this, [this] { updateFolderRootIndex(); },
                    Qt::QueuedConnection);
            connect(m_groups->model(), &QAbstractItemModel::rowsInserted, this, [this] { updateGroupHeight(); },
                    Qt::QueuedConnection);
            connect(m_groups->model(), &QAbstractItemModel::rowsRemoved, this, [this] { updateGroupHeight(); },
                    Qt::QueuedConnection);
            connect(m_groups->model(), &QAbstractItemModel::rowsMoved, this, [this] { updateGroupHeight(); },
                    Qt::QueuedConnection);
            connect(m_groups, &QTreeView::expanded, this, [this](const QModelIndex&) { updateGroupHeight(); });
            connect(m_groups, &QTreeView::collapsed, this, [this](const QModelIndex&) { updateGroupHeight(); });
#ifdef KPXC_FEATURE_BROWSER
            if (auto* service = browserService()) {
                connect(service, &BrowserService::connectionStatusChanged, this, [this] { refreshBrowserStatus(); });
            }
#endif
            updateFolderRootIndex();
            refreshCategoriesNow();
            rebuildPinnedSearches();
            refresh();
            connect(&Settings::changes(), &Settings::Changes::pinnedSearchesChanged, this, &Sidebar::rebuildPinnedSearches);
            connect(&Settings::changes(), &Settings::Changes::folderIconsChanged, this, [this] {
                m_groups->viewport()->update();
            });
            const auto refreshMetrics = [this] {
                applySplitterBounds();
                for (auto* btn : {m_home, m_all, m_favorites, m_codes, m_passkeysBtn, m_safety, m_recycle, m_settingsBtn}) {
                    if (btn) {
                        btn->updateMetrics();
                    }
                }
                if (m_browserBtn) {
                    m_browserBtn->updateMetrics();
                }
                for (auto* btn : m_categoryButtons) {
                    if (btn) {
                        btn->updateMetrics();
                    }
                }
                for (auto* btn : m_pinnedButtons) {
                    if (btn) {
                        btn->updateMetrics();
                    }
                }
                m_foldersHeader->setFixedHeight(Metrics::s(28));
                if (isActive()) {
                    m_groups->setIndentation(Metrics::s(16));
                }
                m_groups->doItemsLayout();
                m_groups->viewport()->update();
                update();
            };
            connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, refreshMetrics);
            connect(&Settings::changes(), &Settings::Changes::densityChanged, this, refreshMetrics);
            installThemeRefresh(this, [this] {
                if (!isActive()) {
                    setPalette(QPalette());
                    return;
                }
                m_home->setIcon(IconTheme::homeIcon());
                m_all->setIcon(icons()->icon(QStringLiteral("list")));
                m_favorites->setIcon(IconTheme::favoriteStar(false));
                m_codes->setIcon(icons()->icon(QStringLiteral("totp")));
                m_passkeysBtn->setIcon(icons()->icon(QStringLiteral("passkey")));
                m_safety->setIcon(icons()->icon(QStringLiteral("security-high")));
                m_recycle->setIcon(icons()->icon(QStringLiteral("trash")));
                m_settingsBtn->setIcon(icons()->icon(QStringLiteral("configure")));
                updateNewFolderReveal();
                m_railCollapse->setIcon(icons()->icon(panelIconName(this)));
                for (int i = 0; i < NewItem::TypeCount; ++i) {
                    refreshCategoryIcon(i);
                }
                refreshBrowserStatus();
                m_groups->viewport()->update();
                update();
            });
        }
    } // namespace detail
} // namespace Qafl::Shell
