/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflCommandPalette_p.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Totp.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/PasswordWidget.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"

#include <QAbstractListModel>
#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDateTime>
#include <QHash>
#include <QHelpEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QScopedValueRollback>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QScrollBar>
#include <QTimer>
#include <QToolBar>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

namespace Qafl
{
    using namespace detail;

    void QaflCommandPalette::toggleFromShortcut()
    {
        if (!m_window || !m_search) {
            return;
        }
        if (isVisible()) {
            dismissWith(DismissReason::RestoreSearchFocus);
            return;
        }
        if (auto* toolbar = m_window->findChild<QToolBar*>(QStringLiteral("toolBar"))) {
            toolbar->setVisible(true);
        }
        if (!m_window->isActiveWindow()) {
            m_window->activateWindow();
        }
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
        open();
        if (!m_search->hasFocus()) {
            m_search->setFocus(Qt::ShortcutFocusReason);
            m_search->selectAll();
        }
    }

    void QaflCommandPalette::handleSearchInput()
    {
        if (!isActive() || m_suppressInput || !m_search || !m_tabs) {
            return;
        }
        const auto input = m_search->text().trimmed();
        if (input.startsWith(QLatin1String("otpauth:"), Qt::CaseInsensitive)) {
            const QUrl uri(input, QUrl::StrictMode);
            auto settings = uri.isValid() && uri.scheme() == u"otpauth" && uri.host() == u"totp" && uri.path().size() > 1
                                ? Totp::parseSettings(input)
                                : QSharedPointer<Totp::Settings>();
            {
                // Replace the pasted secret before the shared search box paints or can save it.
                const QScopedValueRollback suppress(m_suppressInput, true);
                m_search->setText(QString());
            }
            m_snapshot->pastedTotp.clear();
            m_snapshot->choosingTotpTarget = false;
            auto* database = m_tabs->currentDatabaseWidget();
            if (database && !database->isLocked() && Totp::checkValidSettings(settings).isEmpty()) {
                m_snapshot->pastedTotp = std::move(settings);
                open();
            } else if (isVisible()) {
                updateResults();
            }
            return;
        }
        if (!m_snapshot->choosingTotpTarget) {
            m_snapshot->pastedTotp.clear();
        }
        if (auto* database = m_tabs->currentDatabaseWidget(); database && Edit::isEditing(database)) {
            if (!Edit::allowLeaving(database)) {
                const QSignalBlocker blocker(m_search);
                const auto query = database->getCurrentSearch();
                m_search->setText(Layout::isSidebarQuery(query) ? QString() : query);
                return;
            }
        }
        if (m_search->text().isEmpty() && !m_snapshot->choosingTotpTarget) {
            if (auto* database = m_tabs->currentDatabaseWidget(); database && database->isSearchActive()) {
                const QScopedValueRollback suppress(m_suppressInput, true);
                if (!Shell::restoreSidebarSearch(database)) {
                    database->endSearch();
                }
            }
        }
        if (isVisible()) {
            const bool fromUserEdit = std::exchange(m_snapshot->userEditedInput, false);
            if (fromUserEdit && m_snapshot->entries.size() >= 200 && m_snapshot->debounceTimer) {
                m_snapshot->debounceTimer->start();
            } else {
                if (m_snapshot->debounceTimer) {
                    m_snapshot->debounceTimer->stop();
                }
                updateResults();
            }
            return;
        }
        m_snapshot->userEditedInput = false;
        if (!m_search->text().isEmpty() && m_search->hasFocus()) {
            open();
        }
    }

    void QaflCommandPalette::applyListSearch(const QString& query)
    {
        const QString trimmed = query.trimmed();
        if (trimmed.isEmpty() || !m_tabs || !m_searchWidget) {
            return;
        }
        dismiss();
        showDatabasePage();
        auto* database = m_tabs->currentDatabaseWidget();
        if (database && !database->isLocked()) {
            Shell::showList(database);
            if (!database->isEntryViewActive()) {
                database->switchToMainView();
            }
            const QScopedValueRollback suppress(m_suppressInput, true);
            QMetaObject::invokeMethod(m_searchWidget,
                                      "performRequestedSearch",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, trimmed));
            offerToKeepSearch();
        }
    }

    // A search can be kept in the sidebar once the list shows it. While words are only being typed there is
    // nothing to keep, and the button would stand in the way.
    void QaflCommandPalette::offerToKeepSearch()
    {
        auto* save = m_searchWidget ? m_searchWidget->findChild<QAction*>(QStringLiteral("saveIcon")) : nullptr;
        if (!save || !isActive() || !m_tabs) {
            return;
        }
        auto* database = m_tabs->currentDatabaseWidget();
        save->setVisible(database && database->isSearchActive() && !m_search->text().isEmpty()
                         && database->getCurrentSearch() == m_search->text());
    }

    bool QaflCommandPalette::applyListSearchIfNeeded(const QString& query)
    {
        if (!m_tabs) {
            return false;
        }
        auto* database = m_tabs->currentDatabaseWidget();
        if (!database || database->isLocked()) {
            return false;
        }
        if (database->isSearchActive() && database->getCurrentSearch() == query) {
            return false;
        }
        applyListSearch(query);
        return true;
    }

    void QaflCommandPalette::open()
    {
        if (!isActive() || !m_window || !m_tabs || !m_search) {
            return;
        }
        if (isVisible()) {
            updateResults();
            return;
        }
        m_database = m_tabs->currentDatabaseWidget();
        if (!Edit::allowLeaving(m_database)) {
            m_snapshot->pastedTotp.clear();
            return;
        }
        if (m_database) {
            auto* database = m_database.data();
            m_databaseConnections = {
                connect(database, &DatabaseWidget::databaseLockRequested, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseLocked, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseReplaced, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseModified, this, &QaflCommandPalette::followVault)
            };
            if (database->isLocked()) {
                m_snapshot->invalidate(true);
            } else {
                indexVault();
            }
        } else {
            m_snapshot->invalidate(true);
        }

        m_results->setAccessibleName(QaflCommandPalette::tr("Quick search results"));
        auto viewportPalette = m_results->viewport()->palette();
        viewportPalette.setColor(QPalette::Base, QColor(current().bgElevated));
        m_results->viewport()->setPalette(viewportPalette);
        setLayoutDirection(m_window->layoutDirection());
        collectCommands();
        if (m_snapshot->browsing) {
            browse();
        }
        updateResults();
        qApp->installEventFilter(this);
        show();
        if (QGuiApplication::focusWindow() == windowHandle()) {
            m_window->activateWindow();
            m_search->setFocus(Qt::OtherFocusReason);
        }
    }

    void QaflCommandPalette::indexVault()
    {
        auto* database = m_database.data();
        const auto db = database->database();
        if (!m_snapshot->dirty && m_snapshot->indexedWidget == database && m_snapshot->indexedDb == db.data()) {
            return;
        }
        m_snapshot->clearCacheConnections();
        m_snapshot->entries.clear();
        indexGroup(db->rootGroup(), db->metadata(), m_snapshot->entries);
        std::stable_sort(m_snapshot->entries.begin(),
                         m_snapshot->entries.end(),
                         [](const SearchItem& a, const SearchItem& b) { return a.modified > b.modified; });
        m_snapshot->indexedWidget = database;
        m_snapshot->indexedDb = db.data();
        m_snapshot->dirty = false;

        const auto markDirty = [this] { m_snapshot->dirty = true; };
        const auto clearOnLock = [this] { m_snapshot->invalidate(true); };
        m_snapshot->cacheConnections = {
            connect(database, &DatabaseWidget::databaseLocked, this, clearOnLock),
            connect(database, &DatabaseWidget::databaseLockRequested, this, clearOnLock),
            connect(database, &DatabaseWidget::databaseReplaced, this, clearOnLock),
            connect(database, &DatabaseWidget::databaseModified, this, markDirty),
            connect(db.data(), &ModifiableObject::modified, this, markDirty),
            connect(db.data(), &Database::databaseDiscarded, this, clearOnLock),
            connect(db.data(), &Database::groupAdded, this, markDirty),
            connect(db.data(), &Database::groupRemoved, this, markDirty),
            connect(db.data(), &Database::groupMoved, this, markDirty),
            connect(db->metadata(), &ModifiableObject::modified, this, markDirty),
        };
    }

    // The browser can save a login while someone searches. The list takes the change in and keeps its place.
    void QaflCommandPalette::followVault()
    {
        if (!isVisible() || !m_database || m_database->isLocked()) {
            return;
        }
        const auto before = m_results->currentIndex();
        const auto chosen = before.isValid() ? m_model->row(before) : Row();
        const int offset = m_results->verticalScrollBar()->value();
        m_snapshot->dirty = true;
        indexVault();
        updateResults();
        for (int i = 0; before.isValid() && i < m_model->rowCount(); ++i) {
            const auto& row = m_model->row(m_model->index(i));
            if (row.kind == chosen.kind && row.entry == chosen.entry && (row.entry || row.title == chosen.title)) {
                m_results->setCurrentIndex(m_model->index(i));
                m_results->verticalScrollBar()->setValue(offset);
                break;
            }
        }
    }

    // The field says that it takes commands now; it goes back to its own words when the list closes.
    void QaflCommandPalette::browse()
    {
        m_snapshot->browsing = true;
        if (m_snapshot->placeholder.isEmpty()) {
            m_snapshot->placeholder = m_search->placeholderText();
            m_search->setPlaceholderText(tr("Type a command"));
        }
    }

    void QaflCommandPalette::dismiss()
    {
        dismissWith(DismissReason::KeepWindowActive);
    }

    void QaflCommandPalette::dismissWith(DismissReason reason)
    {
        m_snapshot->browsing = false;
        m_snapshot->everything = false;
        if (const auto own = std::exchange(m_snapshot->placeholder, {}); !own.isEmpty() && m_search) {
            m_search->setPlaceholderText(own);
        }
        if (isHidden()) {
            return;
        }
        const bool hadWindowFocus = m_window
            && (m_window->isActiveWindow() || QApplication::activeWindow() == this
                || QGuiApplication::focusWindow() == windowHandle());
        if (qApp) {
            qApp->removeEventFilter(this);
        }
        hide();
        if (m_snapshot->debounceTimer) {
            m_snapshot->debounceTimer->stop();
        }
        if (m_snapshot->totpTimer) {
            m_snapshot->totpTimer->stop();
        }
        for (const auto& connection : m_databaseConnections) {
            disconnect(connection);
        }
        m_databaseConnections.clear();
        const bool wasLocked = !m_database || m_database->isLocked();
        m_database.clear();
        if (wasLocked) {
            m_snapshot->invalidate(true);
        }
        m_snapshot->pastedTotp.clear();
        m_snapshot->choosingTotpTarget = false;
        m_snapshot->hoveredIndex = QPersistentModelIndex();
        m_snapshot->hoveredQuickCap = 0;
        m_pressedQuickAction = 0;
        m_pressedQuickIndex = QPersistentModelIndex();
        m_model->replace({});
        m_snapshot->commands.clear();
        m_snapshot->reading.clear();

        if (reason != DismissReason::External && hadWindowFocus && m_window && m_window->isVisible()
            && !QApplication::activeModalWidget()) {
            m_window->activateWindow();
            if (reason == DismissReason::RestoreSearchFocus && m_search && m_search->isVisible()
                && m_search->isEnabled()) {
                m_search->setFocus(Qt::OtherFocusReason);
            }
        }
    }

    void QaflCommandPalette::clearSearchSilently()
    {
        if (!m_search) {
            return;
        }
        const QScopedValueRollback suppress(m_suppressInput, true);
        m_search->clear();
    }

    void QaflCommandPalette::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        Painter::drawPopoverCard(painter, m_card->geometry());
    }

    void QaflCommandPalette::updateGeometryForWindow()
    {
        if (!m_window || !m_search) {
            return;
        }
        const int cardWidth = qMax(Metrics::s(240), m_search->width());
        m_card->resize(cardWidth, m_card->height());

        const auto* layout = m_card->layout();
        if (!layout) {
            return;
        }
        const auto margins = layout->contentsMargins();
        const int contentWidth = qMax(0, cardWidth - margins.left() - margins.right());
        int bodyHeight = 0;
        int items = 0;
        for (int at = 0; at < m_model->rowCount() && items < MaximumVisibleRows; ++at) {
            const auto& row = m_model->row(m_model->index(at));
            bodyHeight += rowHeight(row.kind, row.title, row.detail, contentWidth);
            if (isPickable(row.kind)) {
                ++items;
            }
        }
        const int hintHeight = m_hint->isHidden() ? 0 : m_hint->heightForWidth(contentWidth) + layout->spacing();
        const int chrome = margins.top() + margins.bottom() + hintHeight;

        const QPoint fieldBottomLeft = m_search->mapToGlobal(QPoint(0, m_search->height() + Metrics::s(4)));
        const int windowBottom = m_window->mapToGlobal(QPoint(0, m_window->height())).y();
        const int maxCardHeight = qMax(Metrics::s(120), windowBottom - fieldBottomLeft.y() - Metrics::s(12));
        const int resultsHeight = qMin(bodyHeight, qMax(0, maxCardHeight - chrome));
        m_results->setFixedHeight(resultsHeight);

        const QRect cardRect(fieldBottomLeft, QSize(cardWidth, chrome + resultsHeight));
        const auto windowRect = cardRect.marginsAdded(Painter::popoverShadowMargins);
        m_card->setGeometry(cardRect.translated(-windowRect.topLeft()));
        setGeometry(windowRect);
        update();
    }

} // namespace Qafl
