/*
 * Copyright (C) 2022 KeePassXC Team <team@keepassxc.org>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 or (at your option)
 * version 3 of the License.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "TagView.h"

#include "TagModel.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/Application.h"
#include "gui/Icons.h"
#include "gui/MessageBox.h"
#include "gui/styles/qafl/QaflPalette.h" // QAFL-HOOK: gate sidebar defaults
#include "gui/qafl/shell/QaflLayout.h" // QAFL-HOOK: protect the reserved Favorites tag during rename

#include <QInputDialog>
#include <QMenu>
#include <QRegularExpression>
#include <QPainter>
#include <QStyledItemDelegate>

class TagItemDelegate : public QStyledItemDelegate
{
public:
    explicit TagItemDelegate(QObject* parent)
        : QStyledItemDelegate(parent) {};

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);
        if (index.data(Qt::UserRole + 1).toBool()) {
            QRect bounds = option.rect;
            bounds.setY(bounds.bottom());
            if (kpxcApp->isDarkTheme()) {
                painter->fillRect(bounds, option.palette.mid().color().lighter(185));
            } else {
                painter->fillRect(bounds, option.palette.mid());
            }
        }
    }
};

TagView::TagView(QWidget* parent)
    : QListView(parent)
    , m_model(new TagModel(this))
{
    setModel(m_model);
    setFrameStyle(QFrame::NoFrame);
    setSelectionMode(QListView::ExtendedSelection);
    setSelectionBehavior(QListView::SelectRows);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setItemDelegate(new TagItemDelegate(this));

    connect(this, &QListView::customContextMenuRequested, this, &TagView::contextMenuRequested);
}

void TagView::setDatabase(QSharedPointer<Database> db)
{
    m_db = db;
    m_model->setDatabase(db);
    // Qafl splits this model across lists that hide different rows.
    if (!Qafl::isActive()) {
        setCurrentIndex(m_model->index(0));
    }
}

void TagView::contextMenuRequested(const QPoint& pos)
{
    auto index = indexAt(pos);
    if (!index.isValid()) {
        return;
    }

    auto type = m_model->itemType(index);
    if (Qafl::isActive() && type != TagModel::DEFAULT_SEARCH) { // QAFL-HOOK: rename or remove Qafl tags and saved searches
        const bool savedSearch = type == TagModel::SAVED_SEARCH;
        const auto name = index.data().toString();
        const auto database = m_db.toWeakRef();
        QMenu menu;
        auto* rename = menu.addAction(icons()->icon("entry-edit"), savedSearch ? tr("Rename saved search…") : tr("Rename tag…"));
        auto* remove = menu.addAction(icons()->icon("trash"), savedSearch ? tr("Remove saved search") : tr("Remove tag"));
        const auto* selected = menu.exec(viewport()->mapToGlobal(pos));
        if (!selected || !m_db || m_db.toWeakRef() != database) {
            return;
        }
        if (selected == rename) {
            bool accepted = false;
            const auto replacement = QInputDialog::getText(this, rename->text(), tr("Name"), QLineEdit::Normal,
                                                           name, &accepted).trimmed();
            if (!accepted || replacement.isEmpty() || replacement == name || m_db.toWeakRef() != database) {
                return;
            }
            if (savedSearch) {
                const auto saved = m_db->metadata()->savedSearches();
                if (saved.contains(name) && !saved.contains(replacement)) {
                    m_db->metadata()->addSavedSearch(replacement, saved.value(name).toString());
                    m_db->metadata()->deleteSavedSearch(name);
                }
            } else {
                static const QRegularExpression delimiter(QStringLiteral("[,;\\t\\r\\n]"));
                if (Qafl::Layout::isFavoriteTag(replacement) || replacement.contains(delimiter)) {
                    return;
                }
                for (auto* entry : m_db->rootGroup()->entriesRecursive()) {
                    auto tags = entry->tagList();
                    if (tags.removeAll(name)) {
                        tags.append(replacement);
                        entry->setTags(tags.join(u';'));
                    }
                }
            }
        } else if (selected == remove) {
            if (savedSearch) {
                m_db->metadata()->deleteSavedSearch(name);
            } else if (MessageBox::question(this, tr("Confirm Remove Tag"), tr("Remove '%1' from every item in this vault?").arg(name),
                                            MessageBox::Remove | MessageBox::Cancel) == MessageBox::Remove
                       && m_db.toWeakRef() == database) {
                m_db->removeTag(name);
            }
        }
        return;
    }
    if (type == TagModel::SAVED_SEARCH) {
        // Allow deleting saved searches
        QMenu menu;
        auto action = menu.exec({new QAction(icons()->icon("trash"), tr("Remove Search"), nullptr)}, mapToGlobal(pos));
        if (action) {
            m_db->metadata()->deleteSavedSearch(index.data(Qt::DisplayRole).toString());
        }
    } else if (type == TagModel::TAG) {
        // Allow removing tags from all entries in a database
        QMenu menu;
        auto action = menu.exec({new QAction(icons()->icon("trash"), tr("Remove Tag"), nullptr)}, mapToGlobal(pos));
        if (action) {
            auto tag = index.data(Qt::DisplayRole).toString();
            auto ans = MessageBox::question(this,
                                            tr("Confirm Remove Tag"),
                                            tr("Remove tag \"%1\" from all entries in this database?").arg(tag),
                                            MessageBox::Remove | MessageBox::Cancel);
            if (ans == MessageBox::Remove) {
                m_db->removeTag(tag);
            }
        }
    }
}
