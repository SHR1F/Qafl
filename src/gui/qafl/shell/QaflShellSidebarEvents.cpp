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
        bool Sidebar::eventFilter(QObject* watched, QEvent* event)
        {
            if (watched == m_responsiveWindow.data() && event->type() == QEvent::Resize) {
                applyResponsiveCollapse();
                return false;
            }
            if (auto* watchedWidget = qobject_cast<QWidget*>(watched);
                watchedWidget && (watchedWidget == this || isAncestorOf(watchedWidget))) {
                if (event->type() == QEvent::Enter || event->type() == QEvent::MouseMove) {
                    m_sidebarHovered = true;
                    updateNewFolderReveal();
                } else if (event->type() == QEvent::Leave) {
                    if (!rect().contains(mapFromGlobal(QCursor::pos()))) {
                        m_sidebarHovered = false;
                    }
                    updateNewFolderReveal();
                } else if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) {
                    updateNewFolderReveal();
                }
            }
            if (event->type() == QEvent::LayoutDirectionChange) {
                if (auto* backBtn = qobject_cast<QPushButton*>(watched);
                    backBtn && backBtn->objectName() == u"qaflSafetyReturn") {
                    backBtn->setIcon(icons()->icon(backArrowIconName(backBtn)));
                }
            }
            if (watched == m_groups->viewport() && event->type() == QEvent::MouseButtonPress) {
                const auto* mouseEvent = static_cast<QMouseEvent*>(event);
                if (mouseEvent->button() == Qt::LeftButton) {
                    m_groupBeforePress = m_groups->currentIndex();
                    m_wasSuppressedBeforePress = m_groups->property("qaflShellSuppressSelection").toBool();
                }
            }
            if (watched == m_groups && event->type() == QEvent::KeyPress) {
                const auto* keyEvent = static_cast<QKeyEvent*>(event);
                if (keyEvent->modifiers() == Qt::NoModifier
                    && (keyEvent->key() == Qt::Key_Up || keyEvent->key() == Qt::Key_Down)) {
                    const int delta = keyEvent->key() == Qt::Key_Down ? 1 : -1;
                    const auto current = m_groups->currentIndex();
                    const bool atEdge = !current.isValid()
                                        || (delta < 0 && !m_groups->indexAbove(current).isValid())
                                        || (delta > 0 && !m_groups->indexBelow(current).isValid());
                    if (atEdge) {
                        moveSidebarFocus(m_groups, delta);
                        return true;
                    }
                }
            }
            if (event->type() == QEvent::KeyPress) {
                const auto* key = static_cast<QKeyEvent*>(event);
                const int delta = key->key() == Qt::Key_Down ? 1 : key->key() == Qt::Key_Up ? -1 : 0;
                if (delta && key->modifiers() == Qt::NoModifier) {
                    if (auto* list = qobject_cast<TagView*>(watched)) {
                        const auto current = list->currentIndex();
                        if (current.isValid()) {
                            int row = current.row() + delta;
                            while (row >= 0 && row < list->model()->rowCount() && list->isRowHidden(row)) {
                                row += delta;
                            }
                            if (row < 0 || row >= list->model()->rowCount()) {
                                moveSidebarFocus(list, delta);
                                return true;
                            }
                        }
                    } else if (auto* header = qobject_cast<QWidget*>(watched);
                               header && header->objectName() == u"qaflTagsHeader") {
                        moveSidebarFocus(header, delta);
                        return true;
                    }
                }
            }
            return QWidget::eventFilter(watched, event);
        }

        void Sidebar::changeEvent(QEvent* event)
        {
            QWidget::changeEvent(event);
            if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange
                || event->type() == QEvent::LayoutDirectionChange) {
                m_home->setIcon(IconTheme::homeIcon());
                m_favorites->setIcon(IconTheme::favoriteStar(false));
                if (m_railCollapse) {
                    m_railCollapse->setIcon(icons()->icon(panelIconName(this)));
                }
                for (int i = 0; i < NewItem::TypeCount; ++i) {
                    if (m_categoryButtons[i]) { // StyleChange can arrive before the rows are built
                        refreshCategoryIcon(i);
                    }
                }
            } else if (event->type() == QEvent::LanguageChange) {
                const QString homeLabel = Text::tr("Home");
                m_home->setText(homeLabel);
                m_home->setAccessibleName(homeLabel);
                m_home->setToolTip(homeLabel);
                if (m_pinnedHeader) {
                    m_pinnedHeader->setText(Text::tr("Pinned searches"));
                }
                if (m_pinCurrentBtn) {
                    m_pinCurrentBtn->setText(Text::tr("+ Pin"));
                    m_pinCurrentBtn->setToolTip(Text::tr("Pin current search to sidebar"));
                }
                if (m_newFolderBtn) {
                    m_newFolderBtn->setToolTip(Text::tr("New folder"));
                    m_newFolderBtn->setAccessibleName(Text::tr("New folder"));
                }
                if (m_codes) {
                    const QString codesLabel = Text::tr("One-time codes");
                    m_codes->setText(codesLabel);
                    m_codes->setAccessibleName(codesLabel);
                    m_codes->setToolTip(codesLabel);
                }
                if (m_passkeysBtn) {
                    const QString passkeysLabel = Text::tr("Passkeys");
                    m_passkeysBtn->setText(passkeysLabel);
                    m_passkeysBtn->setAccessibleName(passkeysLabel);
                    m_passkeysBtn->setToolTip(passkeysLabel);
                }
                refreshBrowserStatus();
                const QString catTitle = Text::tr("Categories");
                if (m_categoriesHeader) {
                    m_categoriesHeader->setText(catTitle);
                    m_categoriesHeader->setAccessibleName(catTitle);
                }
                m_foldersHeader->setText(Text::tr("Folders"));
                for (int i = 0; i < NewItem::TypeCount; ++i) {
                    updateCategoryButton(i);
                }
                if (m_railCollapse) {
                    const QString tip = m_collapsed ? Text::tr("Expand sidebar") : Text::tr("Collapse sidebar");
                    m_railCollapse->setToolTip(tooltip(tip, QKeySequence(QStringLiteral("Ctrl+\\"))));
                    m_railCollapse->setAccessibleName(tip);
                }
                if (m_settingsBtn) {
                    const QString lbl = Text::tr("Settings");
                    m_settingsBtn->setText(lbl);
                    m_settingsBtn->setAccessibleName(lbl);
                    m_settingsBtn->setToolTip(lbl);
                }
            }
        }

        QList<QWidget*> Sidebar::tagNavigation() const
        {
            QList<QWidget*> controls;
            for (const auto* name : {"qaflTagsHeader", "tagView", "qaflSavedSearches", "qaflClassicSearches"}) {
                if (auto* control = m_database->findChild<QWidget*>(QLatin1String(name))) {
                    controls.append(control);
                }
            }
            return controls;
        }

        QList<QWidget*> Sidebar::sidebarNavList() const
        {
            QList<QWidget*> list;
            list.append(m_home);
            list.append(m_all);
            list.append(m_favorites);
            list.append(m_codes);
            list.append(m_passkeysBtn);
            list.append(m_safety);
            if (!m_collapsed) {
                for (auto* btn : m_pinnedButtons) {
                    if (!btn->isHidden()) {
                        list.append(btn);
                    }
                }
                if (!m_categoriesContainer->isHidden()) {
                    for (auto* btn : m_categoryButtons) {
                        if (!btn->isHidden()) {
                            list.append(btn);
                        }
                    }
                }
                if (!m_groups->isHidden()) {
                    list.append(m_groups);
                }
            }
            if (m_tagsSection && m_tagsSection->isVisible() && m_tagsSection->parentWidget() == m_scrollContent) {
                // Static section headings are skipped; the Tags disclosure heading is
                // included so Enter/Space on it toggles the section.
                for (auto* control : tagNavigation()) {
                    if (control && !control->isHidden()) {
                        list.append(control);
                    }
                }
            }
            if (!m_recycle->isHidden()) {
                list.append(m_recycle);
            }
            if (m_browserBtn && !m_browserBtn->isHidden()) {
                list.append(m_browserBtn);
            }
            if (m_settingsBtn && !m_settingsBtn->isHidden()) {
                list.append(m_settingsBtn);
            }
            return list;
        }

        void Sidebar::moveSidebarFocus(QWidget* from, int delta)
        {
            const auto list = sidebarNavList();
            const int start = list.indexOf(from);
            if (start < 0) {
                return;
            }
            for (int idx = start + delta; idx >= 0 && idx < list.size(); idx += delta) {
                QWidget* target = list.at(idx);
                if (target && target->isVisible() && target->isEnabled()) {
                    target->setFocus(Qt::OtherFocusReason);
                    return;
                }
            }
        }

        void Sidebar::scheduleCategoriesRefresh()
        {
            m_categoriesTimer.start();
        }

        void Sidebar::refreshCategoryIcon(int index)
        {
            auto* button = m_categoryButtons[index];
            if (!button) {
                return;
            }
            const auto& type = NewItem::itemTypes()[index];
            button->setIcon(icons()->icon(QLatin1String(type.icon), true, QColor(current().textSecondary)));
        }

        void Sidebar::updateCategoryButton(int index)
        {
            const auto& type = NewItem::itemTypes()[index];
            auto* button = m_categoryButtons[index];
            if (!button) {
                return;
            }
            const int count = m_categoryCounts[index];
            const QString name = NewItem::typeName(type);
            button->setText(name);
            button->setCount(count);
            const QString accessible = Text::tr("%1, %n item(s)", nullptr, count).arg(name);
            button->setAccessibleName(accessible);
            button->setToolTip(accessible);
            button->setVisible(count > 0);
        }

        void Sidebar::activateSearch(const QString& query)
        {
            m_database->search(query);
            if (m_database->getCurrentSearch() != query) {
                return;
            }
            m_sidebarQuery = query;
            if (m_tags && m_tags->selectionModel()) {
                m_tags->selectionModel()->clearSelection();
            }
            if (m_searchEdit && m_tabs->currentDatabaseWidget() == m_database) {
                m_searchEdit->clear();
            }
        }

        Group* Sidebar::recycleBin() const
        {
            const auto db = m_database->database();
            auto* metadata = db ? db->metadata() : nullptr;
            return metadata && metadata->recycleBinEnabled() ? metadata->recycleBin() : nullptr;
        }

        void Sidebar::syncRecycleBinRow()
        {
            auto* model = qobject_cast<GroupModel*>(m_groups->model());
            if (!model) {
                return;
            }
            auto* bin = recycleBin();
            const QModelIndex target = bin ? model->index(bin) : QModelIndex();
            if (m_hiddenRecycleIndex.isValid() && m_hiddenRecycleIndex != target) {
                m_groups->setRowHidden(m_hiddenRecycleIndex.row(), m_hiddenRecycleIndex.parent(), false);
                m_hiddenRecycleIndex = QPersistentModelIndex();
            }
            if (target.isValid()) {
                if (!m_groups->isRowHidden(target.row(), target.parent())) {
                    m_groups->setRowHidden(target.row(), target.parent(), true);
                }
                m_hiddenRecycleIndex = target;
            }
        }

        void Sidebar::refresh()
        {
            syncRecycleBinRow();
            const auto search = m_database->getCurrentSearch();
            const bool inReports = m_database->currentMode() == DatabaseWidget::Mode::ReportsMode;
            const bool home = isHomeVisible() && !inReports;
            const bool safety = isSafetyVisible() && !inReports;
            const bool browser = isBrowserHubVisible() && !inReports;
            const bool entries = !home && !safety && !browser && !inReports;
            m_database->entryView()->setProperty("qaflHomeVisible", home);
            m_home->setChecked(home);
            m_all->setChecked(entries && search == u"*");
            m_favorites->setChecked(entries && Layout::isFavoritesQuery(search));
            m_codes->setChecked(entries && isCodesQuery(search));
            m_passkeysBtn->setChecked(entries && isPasskeysQuery(search));
            m_safety->setChecked(safety);
            refreshBrowserStatus();
            if (m_browserBtn) {
                m_browserBtn->setChecked(browser);
            }
            const auto* activeType = entries ? Layout::typeFromQuery(search) : nullptr;
            const auto& types = NewItem::itemTypes();
            for (int i = 0; i < NewItem::TypeCount; ++i) {
                m_categoryButtons[i]->setChecked(activeType == &types[i]);
            }
            bool pinnedActive = false;
            for (auto* btn : m_pinnedButtons) {
                const bool matched = entries && btn->property("qaflPinnedQuery").toString() == search;
                btn->setChecked(matched);
                pinnedActive = pinnedActive || matched;
            }
            if (m_pinCurrentBtn) {
                const QString trimmed = search.trimmed();
                const bool customSearch = entries && !trimmed.isEmpty() && trimmed != QLatin1String("*")
                                          && !Layout::isFavoritesQuery(trimmed) && !isCodesQuery(trimmed)
                                          && !isPasskeysQuery(trimmed) && activeType == nullptr
                                          && !Settings::pinnedSearches().contains(trimmed);
                m_pinCurrentBtn->setVisible(customSearch);
                if (m_pinnedSection) {
                    m_pinnedSection->setVisible(!m_collapsed && (!m_pinnedButtons.isEmpty() || customSearch));
                }
            }
            const auto* bin = recycleBin();
            m_recycle->setVisible(!m_collapsed && bin != nullptr);
            m_recycle->setChecked(entries && bin && search.isEmpty() && m_database->currentGroup() == bin);

            const bool suppressGroupSelection = m_home->isChecked() || m_all->isChecked()
                                                || m_favorites->isChecked() || m_codes->isChecked()
                                                || m_passkeysBtn->isChecked() || m_safety->isChecked() || browser
                                                || activeType != nullptr || pinnedActive || m_recycle->isChecked();
            if (m_groups->property("qaflShellSuppressSelection").toBool() != suppressGroupSelection) {
                m_groups->setProperty("qaflShellSuppressSelection", suppressGroupSelection);
                m_groups->viewport()->update();
            }
        }
    } // namespace detail
} // namespace Qafl::Shell
