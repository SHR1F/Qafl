/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */


#include "gui/TotpSetupDialog.h"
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
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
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
        bool Sidebar::restoreSidebarSearch()
        {
            if (m_sidebarQuery.isEmpty() || !m_database->isEntryViewActive()) {
                return false;
            }
            if (m_database->getCurrentSearch() != m_sidebarQuery) {
                m_database->search(m_sidebarQuery);
            }
            return true;
        }

        void Sidebar::refreshCounts()
        {
            m_countsTimer.stop();
            if (!m_database || m_database->isLocked() || !m_database->database()) {
                m_all->setCount(-1);
                m_codes->setCount(-1);
                m_recycle->setCount(-1);
                return;
            }
            const auto db = m_database->database();
            const auto* root = db->rootGroup();
            const auto* bin = recycleBin();
            m_all->setCount(countEntriesRecursive(root, bin));
            const int codes = countMatchingRecursive(root, bin, [](const Entry* entry) {
                return entry && entry->hasTotp();
            });
            m_codes->setCount(codes > 0 ? codes : -1);
            m_recycle->setCount(bin ? countEntriesRecursive(bin) : -1);
            m_groups->viewport()->update();
        }

        void Sidebar::rebuildPinnedSearches()
        {
            if (!m_pinnedListLayout || !m_pinnedListHost) {
                return;
            }
            for (auto* btn : m_pinnedButtons) {
                m_pinnedListLayout->removeWidget(btn);
                delete btn;
            }
            m_pinnedButtons.clear();
            const QStringList queries = Settings::pinnedSearches();
            for (int i = 0; i < queries.size(); ++i) {
                const QString query = queries.at(i).trimmed();
                if (query.isEmpty()) {
                    continue;
                }
                QString iconName = QStringLiteral("system-search");
                if (query.contains(QLatin1String("totp"), Qt::CaseInsensitive)) {
                    iconName = QStringLiteral("totp");
                } else if (query.contains(QLatin1String("weak"), Qt::CaseInsensitive)) {
                    iconName = QStringLiteral("shield-alert");
                }
                const QString label = sidebarSearchTitle(query).isEmpty() ? query : sidebarSearchTitle(query);
                const QByteArray objName = QByteArrayLiteral("qaflPinnedSearch_") + QByteArray::number(i);
                auto* btn = new SidebarButton(objName.constData(), label, icons()->icon(iconName), m_pinnedListHost);
                btn->setProperty("qaflPinnedQuery", query);
                btn->installEventFilter(this);
                btn->setProperty("qaflHoverTracked", true);
                btn->setContextMenuPolicy(Qt::CustomContextMenu);
                connect(btn, &QToolButton::clicked, this, [this, query] {
                    if (!m_database->isEntryViewActive()) {
                        m_database->switchToMainView();
                    }
                    showList();
                    Cards::resetTypeFilter(m_database->entryView());
                    activateSearch(query);
                });
                connect(btn, &QWidget::customContextMenuRequested, this, [this, btn, query](const QPoint& pos) {
                    QMenu ctx(btn);
                    auto* unpin = ctx.addAction(Text::tr("Unpin search"));
                    connect(unpin, &QAction::triggered, this, [query] {
                        auto list = Settings::pinnedSearches();
                        list.removeAll(query);
                        Settings::setPinnedSearches(list);
                    });
                    ctx.exec(btn->mapToGlobal(pos));
                });
                m_pinnedListLayout->addWidget(btn);
                m_pinnedButtons.append(btn);
            }
            applyRailState();
            refresh();
        }

        QWidget* Sidebar::createBrowserPlaceholder(QWidget* parent, QAction* settingsAction)
        {
            auto* page = new QWidget(parent);
            page->setObjectName(QStringLiteral("qaflBrowserHubPlaceholder"));
            auto* layout = new QVBoxLayout(page);
            layout->setContentsMargins(Metrics::margins(32, 32));
            layout->setSpacing(Metrics::s(Metrics::Space3));
            auto* title = new QLabel(Text::tr("Browser & passkeys"), page);
            title->setObjectName(QStringLiteral("qaflBrowserHubTitle"));
            Type::apply(title, Type::pageTitle);
            auto* desc = new QLabel(
                Text::tr("Connect your browser extension to autofill logins, verification codes, and passkeys from this vault."),
                page);
            desc->setWordWrap(true);
            desc->setProperty("qaflSecondary", true);
            Type::apply(desc, Type::body);
            layout->addWidget(title);
            layout->addWidget(desc);
            if (settingsAction) {
                auto* btn = new QPushButton(Text::tr("Open browser settings…"), page);
                btn->setProperty("qaflSecondaryButton", true);
                btn->setFixedHeight(Metrics::buttonHeight());
                connect(btn, &QPushButton::clicked, settingsAction, &QAction::trigger);
                layout->addWidget(btn, 0, Qt::AlignLeading);
            }
            layout->addStretch(1);
            return page;
        }

        void Sidebar::setBrowserHubWidget(QWidget* hubWidget)
        {
            if (!m_browserPageHost || !hubWidget) {
                return;
            }
            auto* layout = qobject_cast<QVBoxLayout*>(m_browserPageHost->layout());
            if (!layout) {
                return;
            }
            if (m_browserPlaceholder) {
                m_browserPlaceholder->hide();
            }
            if (m_browserHubWidget && m_browserHubWidget != hubWidget) {
                layout->removeWidget(m_browserHubWidget);
                m_browserHubWidget->deleteLater();
            }
            m_browserHubWidget = hubWidget;
            hubWidget->setParent(m_browserPageHost);
            layout->addWidget(hubWidget, 1);
            hubWidget->show();
        }

        bool Sidebar::isBrowserHubVisible() const
        {
            return m_contentStack && m_browserPageHost && m_contentStack->currentWidget() == m_browserPageHost;
        }

        void Sidebar::showBrowserHub()
        {
            if (!m_contentStack || !m_browserPageHost || m_database->isLocked() || !Edit::allowLeaving(m_database)) {
                refresh();
                return;
            }
            if (!m_database->isEntryViewActive()) {
                m_database->switchToMainView();
            }
            dismissSafetyReturn();
            m_contentStack->setCurrentWidget(m_browserPageHost);
            refresh();
        }

        void Sidebar::setRailCollapsed(bool collapsed)
        {
            if (m_collapsed == collapsed) {
                return;
            }
            if (collapsed && m_splitter) {
                m_expandedWidth = qBound(SidebarMinWidth, m_splitter->width(), SidebarMaxWidth);
            }
            m_collapsed = collapsed;
            if (m_railCollapse) {
                const QString tip = collapsed ? Text::tr("Expand sidebar") : Text::tr("Collapse sidebar");
                m_railCollapse->setToolTip(tooltip(tip, QKeySequence(QStringLiteral("Ctrl+\\"))));
                m_railCollapse->setAccessibleName(tip);
            }
            applySplitterBounds();
            if (m_splitter) {
                if (m_collapsed) {
                    if (m_mainSplitter && m_mainSplitter->count() >= 2) {
                        auto sizes = m_mainSplitter->sizes();
                        const int total = std::accumulate(sizes.cbegin(), sizes.cend(), 0);
                        if (total > SidebarCollapsedWidth && sizes.size() >= 2) {
                            sizes[0] = SidebarCollapsedWidth;
                            sizes[1] = total - SidebarCollapsedWidth;
                            m_mainSplitter->setSizes(sizes);
                        }
                    }
                } else {
                    if (m_mainSplitter && m_mainSplitter->count() >= 2) {
                        auto sizes = m_mainSplitter->sizes();
                        const int total = std::accumulate(sizes.cbegin(), sizes.cend(), 0);
                        const int restore = qBound(SidebarMinWidth, m_expandedWidth, SidebarMaxWidth);
                        if (total > restore && sizes.size() >= 2) {
                            sizes[0] = restore;
                            sizes[1] = total - restore;
                            m_mainSplitter->setSizes(sizes);
                        }
                    }
                }
            }
            applyRailState();
        }

        void Sidebar::applyResponsiveCollapse()
        {
            if (!m_railCollapse || !m_responsiveWindow || !m_railCollapse->isCheckable()) {
                return;
            }
            const bool narrow = m_responsiveWindow->width() < AutoCollapseWidth;
            if (!narrow) {
                m_userOverrodeAuto = false;
            }
            if (m_userOverrodeAuto) {
                return;
            }
            const QScopedValueRollback guard(m_applyingAutoCollapse, true);
            if (narrow && !m_collapsed) {
                m_autoCollapsed = true;
                m_railCollapse->setChecked(true);
            } else if (!narrow && m_collapsed && m_autoCollapsed) {
                m_autoCollapsed = false;
                m_railCollapse->setChecked(false);
            }
        }

        void Sidebar::applySplitterBounds()
        {
            const int minW = m_collapsed ? Metrics::s(SidebarCollapsedWidth) : Metrics::sidebarMinWidth();
            const int maxW = m_collapsed ? Metrics::s(SidebarCollapsedWidth) : Metrics::sidebarMaxWidth();
            setMinimumWidth(m_collapsed ? 0 : Metrics::sidebarMinWidth());
            setMaximumWidth(maxW);
            if (m_splitter) {
                m_splitter->setMinimumWidth(minW);
                m_splitter->setMaximumWidth(maxW);
            }
        }

        void Sidebar::applyRailState()
        {
            if (!m_scroll) {
                return;
            }
            if (auto* railLayout = qobject_cast<QHBoxLayout*>(m_railRow->layout())) {
                railLayout->setContentsMargins(m_collapsed ? 0 : Metrics::s(Metrics::Space2),
                                               Metrics::s(2),
                                               m_collapsed ? 0 : Metrics::s(Metrics::Space2),
                                               Metrics::s(Metrics::Space1));
                railLayout->setStretch(railLayout->count() - 1, m_collapsed ? 1 : 0);
            }
            if (m_footerRowLayout) {
                m_footerRowLayout->setDirection(m_collapsed ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
            }
            if (m_scroll) {
                m_scroll->setVerticalScrollBarPolicy(m_collapsed ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
            }
            if (m_pinnedSection) {
                const bool canPin = m_pinCurrentBtn && !m_pinCurrentBtn->isHidden();
                m_pinnedSection->setVisible(!m_collapsed && (!m_pinnedButtons.isEmpty() || canPin));
            }

            if (m_foldersHeaderRow) {
                m_foldersHeaderRow->setVisible(!m_collapsed);
            }
            m_groups->setVisible(!m_collapsed);
            if (!m_collapsed) {
                updateGroupHeight();
            }

            if (m_recycle) {
                m_recycle->setVisible(!m_collapsed && recycleBin() != nullptr);
            }

            if (m_tagsSection && m_tagsSection->parentWidget() == m_scrollContent) {
                const bool hidden = m_collapsed || !Settings::sidebarTags();
                m_tagsSection->setProperty("qaflRailHidden", hidden);
                if (hidden) {
                    if (m_tagsSection->minimumHeight() != 0
                        || m_tagsSection->maximumHeight() != QWIDGETSIZE_MAX) {
                        m_tagsSection->setMinimumHeight(0);
                        m_tagsSection->setMaximumHeight(QWIDGETSIZE_MAX);
                    }
                }
            }
            updateNewFolderReveal();
        }

        void Sidebar::updateNewFolderReveal()
        {
            if (!m_newFolderBtn) {
                return;
            }
            const QWidget* focused = QApplication::focusWidget();
            const bool sidebarFocused = focused && (focused == this || isAncestorOf(focused));
            const bool reveal = !m_collapsed && (m_sidebarHovered || sidebarFocused || m_newFolderBtn->underMouse());
            const QIcon icon = reveal ? icons()->icon(QStringLiteral("group-new")) : QIcon();
            if (m_newFolderBtn->icon().cacheKey() != icon.cacheKey()) {
                m_newFolderBtn->setIcon(icon);
            }
        }

        void Sidebar::refreshBrowserStatus()
        {
            if (!m_browserBtn) {
                return;
            }
            bool enabled = false;
            int proxies = 0;
            QString browserName;
#ifdef KPXC_FEATURE_BROWSER
            if (auto* settings = browserSettings()) {
                enabled = settings->isEnabled();
                const struct BrowserName
                {
                    BrowserShared::SupportedBrowsers id;
                    const char* name;
                } browsers[] = {{BrowserShared::CHROME, "Chrome"},
                                {BrowserShared::EDGE, "Edge"},
                                {BrowserShared::FIREFOX, "Firefox"},
                                {BrowserShared::BRAVE, "Brave"},
                                {BrowserShared::VIVALDI, "Vivaldi"},
                                {BrowserShared::CHROMIUM, "Chromium"},
                                {BrowserShared::TOR_BROWSER, "Tor Browser"}};
                for (const auto& browser : browsers) {
                    if (settings->browserSupport(browser.id)) {
                        browserName = QString::fromLatin1(browser.name);
                        break;
                    }
                }
            }
            if (auto* service = browserService()) {
                enabled = service->isEnabled();
                proxies = service->activeProxyCount();
            }
#endif
            m_browserBtn->setStatus(browserStatusInfo(enabled, proxies, browserName));
        }

        void Sidebar::updateFolderRootIndex()
        {
            if (!isActive() || !m_groups) {
                return;
            }
            auto* model = qobject_cast<GroupModel*>(m_groups->model());
            const auto db = m_database ? m_database->database() : QSharedPointer<Database>();
            if (!model || !db || !db->rootGroup()) {
                return;
            }
            const QModelIndex rootIndex = model->index(db->rootGroup());
            if (rootIndex.isValid() && m_groups->rootIndex() != rootIndex) {
                m_groups->setRootIndex(rootIndex);
            }
            if (rootIndex.isValid()) {
                m_groups->expand(rootIndex);
            }
            updateGroupHeight();
        }

        void Sidebar::updateGroupHeight()
        {
            if (!m_groups || m_groups->isHidden()) {
                return;
            }
            const auto* model = m_groups->model();
            if (!model) {
                return;
            }
            // Count shown rows straight from the model and the expanded state. indexBelow() forced
            // the tree to finish a delayed layout on every call, once per row.
            int visibleRows = 0;
            const auto countRows = [&](auto&& self, const QModelIndex& parent) -> void {
                const int rows = model->rowCount(parent);
                for (int row = 0; row < rows; ++row) {
                    if (m_groups->isRowHidden(row, parent)) {
                        continue;
                    }
                    ++visibleRows;
                    const QModelIndex child = model->index(row, 0, parent);
                    if (model->hasChildren(child) && m_groups->isExpanded(child)) {
                        self(self, child);
                    }
                }
            };
            countRows(countRows, m_groups->rootIndex());
            const int rowHeight = Metrics::s(32);
            const int height = visibleRows * rowHeight;
            if (m_groups->height() != height) {
                m_groups->setFixedHeight(height);
            }
        }

        void Sidebar::mountTagsSection(bool active)
        {
            if (!m_splitter || !m_tagsSection) {
                return;
            }
            if (active) {
                m_tagsSection->setProperty("qaflInSidebar", true);
                if (auto* scrollLayout = qobject_cast<QVBoxLayout*>(m_scrollContent->layout())) {
                    const int groupsIndex = scrollLayout->indexOf(m_groups);
                    scrollLayout->insertWidget(groupsIndex + 1, m_tagsSection);
                }
                // DynamicPropertyChange on the section drives the layout sizing pass.
                applyRailState();
            } else {
                m_tagsSection->setProperty("qaflInSidebar", false);
                m_splitter->insertWidget(1, m_tagsSection);
                m_splitter->setStretchFactor(1, 0);
                m_tagsSection->setProperty("qaflRailHidden", QVariant());
                m_tagsSection->show();
                m_groups->setRootIndex(QModelIndex());
            }
        }

        bool Sidebar::isHomeVisible() const
        {
            return m_homePage && m_contentStack && m_contentStack->currentWidget() == m_listPane
                   && m_homePage->isVisibleTo(m_listPane);
        }

        bool Sidebar::isSafetyVisible() const
        {
            return m_contentStack && m_contentStack->currentWidget() == m_safetyPage;
        }

        bool Sidebar::isCodesVisible() const
        {
            return m_codesPage && m_contentStack && m_contentStack->currentWidget() == m_codesPage;
        }

        void Sidebar::showCodes()
        {
            if (!m_contentStack || m_database->isLocked() || !Edit::allowLeaving(m_database) || m_database->isLocked()) {
                refresh();
                return;
            }
            if (!m_database->isEntryViewActive()) {
                m_database->switchToMainView();
            }
            dismissSafetyReturn();
            if (!m_codesPage) {
                m_codesPage = new Codes::Page(m_database, m_contentStack);
                m_contentStack->addWidget(m_codesPage);
                connect(m_codesPage, &Codes::Page::scanRequested, this, [this] {
                    if (auto* scan = window()->findChild<QAction*>(QStringLiteral("qaflActionScanQr"))) {
                        scan->trigger();
                    }
                });
                connect(m_codesPage, &Codes::Page::entryOpenRequested, this, [this](Entry* entry) {
                    if (reveal(entry)) {
                        m_database->entryView()->setFocus();
                    }
                });
            }
            m_contentStack->setCurrentWidget(m_codesPage);
            m_codesPage->focusCodes();
            refresh();
        }

        void Sidebar::showSafety()
        {
            if (!m_safetyPage || m_database->isLocked() || !m_database->database()->isInitialized()
                || !Edit::allowLeaving(m_database) || m_database->isLocked()) {
                refresh();
                return;
            }
            if (!m_database->isEntryViewActive()) {
                m_database->switchToMainView();
            }
            dismissSafetyReturn();
            m_safetyPage->load(m_database->database());
            m_contentStack->setCurrentWidget(m_safetyPage);
            m_safetyPage->restoreDetailFocus();
            refresh();
        }

        void Sidebar::clearSafety()
        {
            dismissSafetyReturn();
            if (m_safetyAnalysis) {
                disconnect(m_safetyAnalysis, nullptr, this, nullptr);
                m_safetyAnalysis->clear();
                m_safetyAnalysis.clear();
            }
            setSafetyAttention(-1);
            if (m_codesPage) {
                m_codesPage->clear();
                if (isCodesVisible()) {
                    showList();
                }
            }
            if (m_safetyPage) {
                m_safetyPage->clear();
                if (isSafetyVisible()) {
                    showList();
                }
            }
        }

        void Sidebar::openSafetyList(Watchtower::Category category)
        {
            if (m_database->isLocked() || !isSafetyVisible()) {
                return;
            }
            const auto issue = m_safetyPage->issueContext();
            showList();
            Cards::resetTypeFilter(m_database->entryView());
            activateSearch(Watchtower::listQuery(category));
            m_returnEntry.clear();
            if (m_returnBar) {
                m_returnContext->setText(issue);
                m_returnBar->show();
            }
            if (auto* view = m_database->entryView()) {
                view->setFocus();
            }
        }

        void Sidebar::openSafetyEntry(Entry* entry, bool change)
        {
            if (!entry || !entry->group() || m_database->isLocked() || !isSafetyVisible()) {
                return;
            }
            if (change) {
                // On top of the page: the pin sinks in front of the person when the site took the new password.
                Change::open(m_database, entry);
                return;
            }
            const auto issue = m_safetyPage->issueContext();
            if (!reveal(entry)) {
                return;
            }
            m_database->entryView()->setFocus();
            m_returnEntry = entry;
            if (m_returnBar) {
                m_returnContext->setText(issue);
                m_returnBar->show();
            }
        }

        void Sidebar::addCode(Entry* entry)
        {
            if (!entry || !entry->group() || m_database->isLocked()) {
                return;
            }
            auto* setup = new TotpSetupDialog(m_database, entry);
            connect(m_database, &DatabaseWidget::databaseLockRequested, setup, &TotpSetupDialog::close);
            setup->open();
        }

        void Sidebar::onDatabaseUnlocked()
        {
            bindSafetyAnalysis();
            if (!m_database->isLocked() && !m_database->isSearchActive()) {
                if (Settings::openTo() == Settings::OpenTo::Home) {
                    showVault();
                } else {
                    showList();
                    if (m_searchEdit && m_searchEdit->hasFocus()) {
                        m_database->entryView()->setFocus();
                    }
                    activateSearch(QStringLiteral("*"));
                }
            }
            refreshCounts();
            refresh();
        }

        void Sidebar::bindSafetyAnalysis()
        {
            if (m_database->isLocked() || !m_database->database()->isInitialized()) {
                return;
            }
            auto* analysis = Watchtower::Analysis::forDatabase(m_database->database().data());
            if (m_safetyAnalysis != analysis) {
                m_safetyAnalysis = analysis;
                const auto tell = [this] {
                    const auto* report = m_safetyAnalysis ? m_safetyAnalysis->shown() : nullptr;
                    setSafetyAttention(report ? report->uniqueAttention : -1);
                };
                connect(analysis, &Watchtower::Analysis::reportChanged, this, tell);
                tell();
                analysis->keepFresh();
            }
        }

        void Sidebar::setSafetyAttention(int count)
        {
            m_safety->setCount(count);
            m_database->entryView()->viewport()->update();
            m_safety->setAccessibleDescription(count < 0 ? QString() : Watchtower::attentionText(count));
        }

        QWidget* Sidebar::createSafetyReturnBar(QWidget* parent, QLabel** context)
        {
            auto* bar = new QWidget(parent);
            bar->setObjectName(QStringLiteral("qaflSafetyReturnBar"));
            auto* layout = new QHBoxLayout(bar);
            layout->setContentsMargins(Metrics::margins(8, 2));
            auto* back = new QPushButton(Text::tr("Back to Safety"), bar);
            back->setObjectName(QStringLiteral("qaflSafetyReturn"));
            back->setAutoDefault(false);
            back->setIconSize(Metrics::size(14, 14));
            const auto updateBackIcon = [back] {
                back->setIcon(icons()->icon(backArrowIconName(back)));
            };
            updateBackIcon();
            installThemeRefresh(back, updateBackIcon);
            back->installEventFilter(this);
            layout->addWidget(back);
            *context = new QLabel(bar);
            (*context)->setTextFormat(Qt::PlainText);
            (*context)->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            Type::apply(*context, Type::caption);
            layout->addWidget(*context, 1);
            auto* dismiss = new QToolButton(bar);
            dismiss->setObjectName(QStringLiteral("qaflSafetyReturnDismiss"));
            dismiss->setAutoRaise(true);
            dismiss->setFixedSize(Metrics::size(32, 32));
            dismiss->setIconSize(Metrics::size(16, 16));
            const auto updateDismissIcon = [dismiss] { dismiss->setIcon(icons()->icon(QStringLiteral("dialog-close"))); };
            updateDismissIcon();
            installThemeRefresh(dismiss, updateDismissIcon);
            dismiss->setAccessibleName(Text::tr("Close"));
            dismiss->setToolTip(dismiss->accessibleName());
            layout->addWidget(dismiss);
            connect(back, &QPushButton::clicked, this, &Sidebar::showSafety);
            connect(dismiss, &QToolButton::clicked, this, &Sidebar::dismissSafetyReturn);
            bar->hide();
            return bar;
        }

        void Sidebar::dismissSafetyReturn()
        {
            m_returnEntry.clear();
            if (m_returnBar) {
                m_returnBar->hide();
                m_returnContext->clear();
            }
        }

        void Sidebar::openBackupSettings(QAction* settingsAction)
        {
            auto* settings = window()->findChild<ApplicationSettingsWidget*>(QStringLiteral("settingsWidget"));
            if (!settings || !settingsAction || !settingsAction->isEnabled()) {
                return;
            }
            if (!settings->isVisible()) {
                settingsAction->trigger();
            }
            if (settings->isVisible()) {
                SettingsPages::openGeneralBackups(settings);
            }
        }

        // The whole vault in the list, nothing chosen in it, and Today beside it.
        void Sidebar::showVault()
        {
            if (!m_contentStack || !m_database || m_database->isLocked() || !Edit::allowLeaving(m_database)) {
                refresh();
                return;
            }
            if (!m_database->isEntryViewActive()) {
                m_database->switchToMainView();
            }
            dismissSafetyReturn();
            auto* view = m_database->entryView();
            Cards::resetTypeFilter(view);
            {
                const QScopedValueRollback opening(m_openingToday, true);
                activateSearch(QStringLiteral("*"));
            }
            view->setCurrentIndex({});
            view->clearSelection();
            showList();
        }

        bool Sidebar::isOpeningToday() const
        {
            return m_openingToday;
        }

        void Sidebar::setOpeningToday(bool opening)
        {
            m_openingToday = opening;
        }

        void Sidebar::showList()
        {
            if (m_contentStack && m_contentStack->currentWidget() != m_listPane) {
                m_contentStack->setCurrentWidget(m_listPane);
            }
            refresh();
        }

        // The list keeps what it shows while the item is in it, unless that is a search somebody typed, whose words are
        // gone from the box by now. Otherwise it goes to the whole vault, and to the item's own folder only for what
        // the vault leaves out, such as the recycle bin.
        bool Sidebar::reveal(Entry* entry)
        {
            const QPointer<Entry> item(entry);
            const auto usable = [&] { return item && item->group() && m_database && !m_database->isLocked(); };
            if (!usable()) {
                return false;
            }
            showList();
            auto* view = m_database->entryView();
            const auto listed = [&] { return usable() && view->indexFromEntry(item).isValid(); };
            const auto search = m_database->getCurrentSearch();
            const bool typed = m_database->isSearchActive() && !Layout::isSidebarQuery(search)
                               && !(m_tags && m_tags->selectionModel() && m_tags->selectionModel()->hasSelection())
                               && std::none_of(m_pinnedButtons.cbegin(), m_pinnedButtons.cend(), [&](const auto* pin) {
                                      return pin->property("qaflPinnedQuery").toString() == search;
                                  });
            if (typed || !listed()) {
                Cards::resetTypeFilter(view);
            }
            if (typed || !listed()) {
                if (config()->get(Config::SearchLimitGroup).toBool() && m_database->database()) {
                    m_groups->setCurrentGroup(m_database->database()->rootGroup());
                }
                activateSearch(QStringLiteral("*"));
            }
            if (usable() && !listed()) {
                m_database->endSearch();
                m_groups->setCurrentGroup(item->group());
            }
            if (!listed()) {
                return false;
            }
            view->setCurrentEntry(item);
            if (const auto index = view->indexFromEntry(item); index.isValid()) {
                view->scrollTo(index);
            }
            return m_database->currentSelectedEntry() == item;
        }

        void Sidebar::insertFocusOrder(QList<QWidget*>& sequence)
        {
            const int groupIndex = sequence.indexOf(m_groups);
            if (groupIndex < 0) {
                return;
            }
            int pos = groupIndex;
            sequence.insert(pos++, m_all);
            sequence.insert(pos++, m_codes);
            sequence.insert(pos++, m_safety);
            for (auto* btn : m_pinnedButtons) {
                if (btn && !btn->isHidden()) {
                    sequence.insert(pos++, btn);
                }
            }
            if (m_foldersHeaderRow && !m_foldersHeaderRow->isHidden() && m_newFolderBtn
                && !m_newFolderBtn->isHidden()) {
                sequence.insert(pos++, m_newFolderBtn);
            }
            const auto tagsIndex = sequence.indexOf(m_tags);
            const auto footerIndex = qMax(qsizetype(pos), tagsIndex) + 1;
            int footerPos = footerIndex;
            if (!m_recycle->isHidden()) {
                sequence.insert(footerPos++, m_recycle);
            }
            if (m_browserBtn && !m_browserBtn->isHidden()) {
                sequence.insert(footerPos++, m_browserBtn);
            }
            if (m_settingsBtn && !m_settingsBtn->isHidden()) {
                sequence.insert(footerPos++, m_settingsBtn);
            }
            if (m_railCollapse && !m_railCollapse->isHidden()) {
                sequence.insert(footerPos++, m_railCollapse);
            }
            if (m_returnBar && m_returnBar->isVisible()) {
                const auto entryIndex = sequence.indexOf(m_database->entryView());
                if (entryIndex >= 0) {
                    sequence.insert(entryIndex, m_returnBar->findChild<QPushButton*>("qaflSafetyReturn"));
                    sequence.insert(entryIndex + 1, m_returnBar->findChild<QToolButton*>("qaflSafetyReturnDismiss"));
                }
            }
        }
    } // namespace detail
} // namespace Qafl::Shell
