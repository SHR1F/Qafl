/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/shell/QaflLayout_p.h"

#include "config-keepassx.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/entry/QaflEdit.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/EntrySearcher.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagModel.h"
#include "gui/tag/TagView.h"
#include "ui_EntryPreviewWidget.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QHeaderView>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QScopedValueRollback>
#include <QSet>
#include <QTimer>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <array>
#include <functional>
#include <iterator>
#include <memory>
#include <vector>
#include <utility>

namespace Qafl::Layout
{
    using namespace detail;

    bool isFavoriteTag(QStringView tag)
    {
        return tag.compare(FavoriteTag, Qt::CaseInsensitive) == 0;
    }

    void preserveFavoriteTag(const Entry* entry, QStringList& tags)
    {
        tags.removeIf([](const QString& tag) { return isFavoriteTag(tag); });
        for (const auto& tag : entry->tagList()) {
            if (isFavoriteTag(tag)) {
                tags.append(tag);
            }
        }
    }

    bool isFavorite(const Entry* entry)
    {
        if (!entry) {
            return false;
        }
        const auto tags = entry->tagList();
        return std::any_of(tags.cbegin(), tags.cend(), [](const QString& tag) { return isFavoriteTag(tag); });
    }

    const QString& favoritesQuery()
    {
        return FavoritesQuery;
    }

    bool isFavoritesQuery(const QString& query)
    {
        return isActive() && query == FavoritesQuery;
    }

    QString typeQuery(const char* typeId)
    {
        return QString(TypeQueryPrefix) + QLatin1String(typeId);
    }

    const NewItem::TypeInfo* typeFromQuery(const QString& query)
    {
        if (!isActive() || !query.startsWith(TypeQueryPrefix)) {
            return nullptr;
        }
        return NewItem::findType(QStringView(query).mid(TypeQueryPrefix.size()));
    }

    bool isSidebarQuery(const QString& query)
    {
        return isActive()
               && (query == u"*" || isFavoritesQuery(query) || typeFromQuery(query) || Shell::isCodesQuery(query)
                   || Shell::isPasskeysQuery(query) || Watchtower::isListQuery(query));
    }

    void prependFavoritesSearch(QList<QPair<QString, QString>>& searches)
    {
        if (isActive()) {
            const auto label = DatabaseWidget::tr("Favorites");
            searches.prepend({label, FavoritesQuery});
        }
    }

    QIcon sidebarSearchIcon(bool firstRow, const QString& query)
    {
        return firstRow && isFavoritesQuery(query) ? IconTheme::favoriteStar(false) : icons()->icon("database-search");
    }

    QList<Entry*> searchEntries(EntrySearcher* searcher, const QString& query, Group* searchGroup, Group* root)
    {
        const auto* db = root ? root->database() : nullptr;
        const auto* metadata = db ? db->metadata() : nullptr;
        const auto* recycleBin = metadata ? metadata->recycleBin() : nullptr;
        QList<Entry*> results;
        if (isFavoritesQuery(query)) {
            collectMatchingEntries(root, recycleBin, isFavorite, results);
            return results;
        }
        if (const auto* type = typeFromQuery(query)) {
            const auto* bin = metadata && metadata->recycleBinEnabled() ? recycleBin : nullptr;
            collectMatchingEntries(
                root, bin, [type](const Entry* entry) { return &NewItem::detectType(entry) == type; }, results);
            return results;
        }
        if (Shell::isCodesQuery(query)) {
            const auto* bin = metadata && metadata->recycleBinEnabled() ? recycleBin : nullptr;
            collectMatchingEntries(
                root, bin, [](const Entry* entry) { return entry && entry->hasTotp(); }, results);
            return results;
        }
        if (Watchtower::isListQuery(query)) {
            return Watchtower::listEntries(db, query);
        }
        if (Shell::isPasskeysQuery(query)) {
            const auto* bin = metadata && metadata->recycleBinEnabled() ? recycleBin : nullptr;
            collectMatchingEntries(
                root, bin, [](const Entry* entry) { return entry && entry->hasPasskey(); }, results);
            return results;
        }
        if (Qafl::isActive() && query.trimmed() == u"*") {
            // A bare wildcard has no terms. Preserve the selected scope and each
            // group's search setting without loading every entry's custom fields.
            if (searchGroup && !searchGroup->isRecycled()) {
                collectSearchableEntries(searchGroup, recycleBin, searchGroup->resolveSearchingEnabled(), results);
            }
            return results;
        }
        return searcher->search(query, searchGroup);
    }

    QString emptySearchText(const QString& query, const QString& defaultText)
    {
        if (isFavoritesQuery(query)) {
            return DatabaseWidget::tr("No favorites yet. Use the star in an item's details to add one.");
        }
        if (typeFromQuery(query)) {
            return DatabaseWidget::tr("No items in this category.");
        }
        if (Shell::isCodesQuery(query)) {
            return DatabaseWidget::tr("No one-time codes yet. Open a login and choose Add one-time code to set one up.");
        }
        if (Watchtower::isListQuery(query)) {
            return DatabaseWidget::tr("Nothing left in this list. Safety Check updates after you save.");
        }
        if (Shell::isPasskeysQuery(query)) {
            return DatabaseWidget::tr("No passkeys yet. When a website offers to make a passkey, the Qafl browser extension can save it here.");
        }
        return defaultText;
    }

    QStringList visibleCustomAttributes(const EntryAttributes* attributes)
    {
        auto keys = attributes->customKeys();
        keys.removeAll(NewItem::TypeAttribute);
        keys.removeAll(QString::fromLatin1(Change::NewPasswordAttribute));
        return keys;
    }

    void hideTypeAttribute(QListView* view)
    {
        const auto* model = view->model();
        const auto updateRows = [view, model] {
            for (int row = 0; row < model->rowCount(); ++row) {
                const auto key = model->index(row, 0).data().toString();
                view->setRowHidden(
                    row, isActive() && (key == NewItem::TypeAttribute || key == QLatin1String(Change::NewPasswordAttribute)));
            }
        };
        QObject::connect(model, &QAbstractItemModel::modelReset, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::rowsInserted, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::rowsRemoved, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::rowsMoved, view, updateRows);
        QObject::connect(model, &QAbstractItemModel::dataChanged, view, updateRows);
        updateRows();
    }

    QModelIndex firstVisibleAttribute(const QListView* view)
    {
        const auto* model = view->model();
        for (int row = 0; row < model->rowCount(); ++row) {
            if (!view->isRowHidden(row)) {
                return model->index(row, 0);
            }
        }
        return {};
    }
} // namespace Qafl::Layout
