/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#ifndef QAFL_COMMAND_PALETTE_P_H
#define QAFL_COMMAND_PALETTE_P_H

#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflSearchRow.h"
#include "gui/styles/qafl/QaflMetrics.h"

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
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QHelpEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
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
    namespace detail
    {
    constexpr int MaximumQueryItems = 6;
    constexpr int MaximumQueryCommands = 6;
    constexpr int MaximumVisibleRows = 10;
    constexpr int MaximumOften = 8; // favorites, then the newest, before anything is typed
    constexpr int MaximumOftenFavorites = 6;

    enum class RowKind { Heading, Entry, Action, Note, Nothing };
    enum class Command { None, SwitchStyle, Unlock, NewItemNamed, ShowAll, ToggleTheme, Language, Website, Choose2fa, Zoom, ToggleSidebar, AllCommands, OpenMenu };
    // What a command is about, in the order the list shows them.
    enum class Area { Item, Vault, Folder, Tools, Look, App };

    inline bool isPickable(RowKind kind)
    {
        return kind == RowKind::Entry || kind == RowKind::Action;
    }

    // The room around the text of a note: the strip's own edge, then its padding.
    inline int noteSide()
    {
        return Metrics::s(6 + 12);
    }

    inline int rowHeight(RowKind kind, const QString& title = {}, const QString& detail = {}, int width = 0)
    {
        switch (kind) {
        case RowKind::Heading:
            return qMax(Metrics::s(30), QFontMetrics(Type::captionStrong()).height() + Metrics::s(14));
        case RowKind::Entry:
            return itemRowHeight();
        case RowKind::Action:
            return qMax(Metrics::s(40), QFontMetrics(Type::body()).height() + Metrics::s(16));
        case RowKind::Note:
            return noteHeight(title, width);
        case RowKind::Nothing:
            return wrappedHeight(Type::subtitle(), title, width - 2 * noteSide())
                   + wrappedHeight(Type::caption(), detail, width - 2 * noteSide()) + Metrics::s(18 + 6 + 14);
        }
        return Metrics::s(40);
    }

    // A menu's own text, without its mnemonic and its tab.
    inline QString plainText(const QString& text)
    {
        QString out;
        for (qsizetype i = 0; i < text.size(); ++i) {
            if (text.at(i) == QLatin1Char('\t')) {
                break;
            }
            if (text.at(i) == QLatin1Char('&') && (++i >= text.size())) {
                break;
            }
            out += text.at(i);
        }
        return out;
    }

    struct Row
    {
        RowKind kind = RowKind::Entry;
        QString title;
        QString username;
        QString host;
        QString hint; // shown where a shortcut would be
        QString detail; // the sentence under a title that says nothing was found
        QString prefillTitle;
        QStringList keys; // what finds a command, already folded for searching
        QList<int> highlights;
        QPointer<Entry> entry;
        QPointer<QAction> action;
        QPointer<QMenu> menu;
        QIcon icon;
        // Shown for synthetic rows backed by a QShortcut rather than a QAction.
        QKeySequence shortcut;
        Command command = Command::None;
        Area area = Area::App;
        bool common = false;
        // Most commands only match a plain search at the start of a word, so typing an item name does not
        // fill the list with loose subsequence hits. Command mode (">") still matches them loosely.
        bool loose = false;
    };

    enum Role { UsernameRole = Qt::UserRole, HostRole, HighlightsRole, ShortcutRole, KindRole, DetailRole, CopyCapabilitiesRole, SourceRole };

    enum CopyCapability { PasswordCopy = 1, TotpCopy = 2 };

    inline QString formatTotpCode(const QString& code)
    {
        if (code.size() == 6) {
            return code.left(3) + QLatin1Char(' ') + code.mid(3);
        }
        if (code.size() == 8) {
            return code.left(4) + QLatin1Char(' ') + code.mid(4);
        }
        return code;
    }

    // The two things an item under the mouse or the selection can do from its end: copy the code, copy the
    // password. Measured as if the text ran left to right; painting and clicking mirror the same rectangles.
    struct RowEnds
    {
        QRect code;
        QRect copy;
        bool words = false; // "Copy password" fits beside its keys
        int textRight = 0;
    };

    inline RowEnds rowEnds(const QRect& row, int capabilities, const Entry* entry)
    {
        RowEnds ends;
        const int height = Metrics::s(28);
        const int top = row.center().y() - height / 2;
        int right = row.right() - Metrics::s(8);
        if (capabilities & PasswordCopy) {
            const int words = QFontMetrics(Type::caption())
                                  .horizontalAdvance(QCoreApplication::translate("Qafl::QaflCommandPalette", "Copy password"));
            ends.words = row.width() >= Metrics::s(capabilities & TotpCopy ? 480 : 380);
            const int width = Metrics::s(8)
                              + (ends.words ? words + Metrics::s(8) + keycapWidth(copyPasswordKeys()) : Metrics::s(16))
                              + Metrics::s(ends.words ? 4 : 8);
            ends.copy = QRect(right - width + 1, top, width, height);
            right = ends.copy.left() - Metrics::s(6);
        }
        if ((capabilities & TotpCopy) && entry) {
            // The width of a code is the width of its digits, so the button never moves as the code changes.
            const auto settings = entry->totpSettings();
            const QString digits(settings ? int(settings->digits) : 6, QLatin1Char('0'));
            const int width = Metrics::s(8 + 12 + 6) + QFontMetrics(Type::mono()).horizontalAdvance(formatTotpCode(digits))
                              + Metrics::s(10);
            if (right - width - row.left() >= Metrics::s(170)) {
                ends.code = QRect(right - width + 1, top, width, height);
                right = ends.code.left() - Metrics::s(6);
            }
        }
        ends.textRight = right;
        return ends;
    }

    inline int copyUnder(QListView* view, const QModelIndex& index, const Entry* entry, const QPoint& point)
    {
        if (!index.isValid() || !entry) {
            return 0;
        }
        const auto row = rowBody(view->visualRect(index));
        const auto ends = rowEnds(row, index.data(CopyCapabilitiesRole).toInt(), entry);
        const auto holds = [&](const QRect& logical) {
            return !logical.isNull() && QStyle::visualRect(view->layoutDirection(), row, logical).contains(point);
        };
        return holds(ends.copy) ? PasswordCopy : holds(ends.code) ? TotpCopy : 0;
    }

    struct SearchItem
    {
        QPointer<Entry> entry;
        QString title;
        QString username;
        QString host;
        QString titleKey;
        QString usernameKey;
        QString hostKey;
        QStringList tagKeys;
        qint64 modified;
        bool favorite;
    };

    constexpr int NoMatch = -1;

    inline int fuzzyScore(const QString& text, const QString& query, QList<int>* positions = nullptr)
    {
        if (text.size() < query.size()) {
            return NoMatch;
        }
        int previous = -1;
        int bonus = 0;
        for (const auto character : query) {
            const int current = text.indexOf(character, previous + 1);
            if (current < 0) {
                return NoMatch;
            }
            if (current == 0) {
                bonus += 24;
            } else if (!text.at(current - 1).isLetterOrNumber()) {
                bonus += 12;
            }
            if (previous >= 0 && current == previous + 1) {
                bonus += 16;
            }
            bonus -= qMin(8, current - previous - 1);
            if (positions) {
                positions->append(current);
            }
            previous = current;
        }
        // Keep every successful subsequence above NoMatch, including long, sparse matches.
        return qMax(0, 40 + bonus - qMin(16, static_cast<int>(text.size() - query.size())));
    }

    inline bool matchesAtWordStart(const QString& text, const QString& query)
    {
        if (query.isEmpty()) {
            return false;
        }
        for (int at = text.indexOf(query); at >= 0; at = text.indexOf(query, at + 1)) {
            if (at == 0 || !text.at(at - 1).isLetterOrNumber()) {
                return true;
            }
        }
        return false;
    }

    inline void indexGroup(const Group* group, const Metadata* metadata, std::vector<SearchItem>& items)
    {
        if (group == metadata->recycleBin()) {
            return;
        }
        for (auto entry : group->entries()) {
            SearchItem item;
            item.entry = entry;
            item.title = publicAttribute(entry, EntryAttributes::TitleKey, metadata->protectTitle());
            item.username = publicUsername(entry, metadata->protectUsername());
            item.host = urlHost(publicAttribute(entry, EntryAttributes::URLKey, metadata->protectUrl()));
            item.titleKey = normalized(item.title);
            item.usernameKey = normalized(item.username);
            item.hostKey = normalized(item.host);
            item.modified = entry->timeInfo().lastModificationTime().toMSecsSinceEpoch();
            item.favorite = false;
            for (const auto& tag : entry->tagList()) {
                if (Qafl::Layout::isFavoriteTag(tag)) {
                    item.favorite = true;
                } else {
                    item.tagKeys.append(normalized(tag));
                }
            }
            items.push_back(std::move(item));
        }
        for (const auto child : group->children()) {
            indexGroup(child, metadata, items);
        }
    }

    // A code with the ring that counts it down. Painted straight from the item, never kept in the model.
    inline void drawLiveCode(QPainter* painter, const QRectF& chip, const QString& code, int remaining, int step, bool hovered)
    {
        const auto colors = current();
        const bool urgent = remaining <= 5;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(hovered ? colors.bgControlHover : colors.bgSurface));
        painter->drawRoundedRect(chip, Metrics::sf(Metrics::RadiusSmall + 2), Metrics::sf(Metrics::RadiusSmall + 2));

        const qreal side = Metrics::sf(12);
        const qreal stroke = Metrics::sf(2);
        const QRectF ring = QRectF(chip.left() + Metrics::sf(8), chip.center().y() - side / 2, side, side)
                                .adjusted(stroke / 2, stroke / 2, -stroke / 2, -stroke / 2);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(QColor(colors.borderSubtle), stroke));
        painter->drawEllipse(ring);
        const qreal left = step > 0 ? qBound(0.0, qreal(remaining) / step, 1.0) : 1.0;
        painter->setPen(QPen(QColor(urgent ? colors.danger : colors.accent), stroke, Qt::SolidLine, Qt::RoundCap));
        painter->drawArc(ring, 90 * 16, -qRound(left * 360.0 * 16.0));

        painter->setFont(Type::mono());
        painter->setPen(QColor(urgent ? colors.danger : colors.textPrimary));
        // Codes keep their order in Arabic.
        painter->drawText(QRectF(chip.left() + Metrics::sf(8 + 12 + 6), chip.top(), chip.width(), chip.height()),
                          Qt::AlignAbsolute | Qt::AlignLeft | Qt::AlignVCenter | Qt::TextForceLeftToRight,
                          formatTotpCode(code));
        painter->restore();
    }

    inline bool isPopoverShortcut(const QKeyEvent* event)
    {
        const auto key = event->key();
        const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
        if (modifiers == Qt::ControlModifier) {
            return key == Qt::Key_K || key == Qt::Key_B || key == Qt::Key_C
                || key == Qt::Key_U || key == Qt::Key_T;
        }
        if (modifiers == Qt::ShiftModifier) {
            return key == Qt::Key_Return || key == Qt::Key_Enter;
        }
        if (modifiers == Qt::NoModifier) {
            switch (key) {
            case Qt::Key_Escape:
            case Qt::Key_Up:
            case Qt::Key_Down:
            case Qt::Key_PageUp:
            case Qt::Key_PageDown:
            case Qt::Key_Home:
            case Qt::Key_End:
            case Qt::Key_Return:
            case Qt::Key_Enter:
                return true;
            default:
                return false;
            }
        }
        return false;
    }
    } // namespace detail

    using namespace detail;

    struct QaflCommandPalette::Snapshot
    {
        std::vector<SearchItem> entries;
        QList<Row> commands; // what can be done now, collected when the list opens
        QString reading; // the text on the other keyboard, while the results are for that
        bool browsing = false; // opened to look through the commands
        bool everything = false; // all of them, not the short list
        QString placeholder; // the field's own, while it says something else
        QElapsedTimer pressedAway; // since a press on the button that opened the commands closed them
        QSharedPointer<Totp::Settings> pastedTotp;
        bool choosingTotpTarget = false;
        // Warm snapshot tracking: reused across palette opens until database modifies/locks/changes.
        QPointer<DatabaseWidget> indexedWidget;
        QPointer<Database> indexedDb;
        bool dirty = true;
        QList<QMetaObject::Connection> cacheConnections;
        QHash<QByteArray, QPointer<QAction>> actionCache;
        QPointer<QTimer> debounceTimer;
        QPointer<QTimer> totpTimer;
        QPersistentModelIndex hoveredIndex;
        int hoveredQuickCap = 0;
        bool userEditedInput = false;

        void clearCacheConnections()
        {
            for (const auto& conn : cacheConnections) {
                QObject::disconnect(conn);
            }
            cacheConnections.clear();
        }

        void invalidate(bool clearEntries)
        {
            dirty = true;
            if (clearEntries) {
                entries.clear();
                indexedWidget.clear();
                indexedDb.clear();
                clearCacheConnections();
            }
        }
    };

    class QaflCommandPalette::Model final : public QAbstractListModel
    {
    public:
        explicit Model(QaflCommandPalette* palette)
            : QAbstractListModel(palette)
            , m_palette(palette)
        {
        }

        int rowCount(const QModelIndex& parent = {}) const override
        {
            return parent.isValid() ? 0 : m_rows.size();
        }

        Qt::ItemFlags flags(const QModelIndex& index) const override
        {
            if (!index.isValid()) {
                return Qt::NoItemFlags;
            }
            return isPickable(row(index).kind) ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::ItemFlags(Qt::ItemIsEnabled);
        }

        QVariant data(const QModelIndex& index, int role) const override
        {
            if (!index.isValid()) {
                return {};
            }
            const auto& item = row(index);
            switch (role) {
            case Qt::DisplayRole: return item.title;
            case Qt::AccessibleTextRole:
                if (item.entry) {
                    if (!item.username.isEmpty() && !item.host.isEmpty()) {
                        return QaflCommandPalette::tr("%1, %2, %3").arg(item.title, item.username, item.host);
                    }
                    if (!item.username.isEmpty()) {
                        return QaflCommandPalette::tr("%1, %2").arg(item.title, item.username);
                    }
                    if (!item.host.isEmpty()) {
                        return QaflCommandPalette::tr("%1, %2").arg(item.title, item.host);
                    }
                }
                return item.detail.isEmpty() ? item.title : item.title + QLatin1Char(' ') + item.detail;
            case Qt::DecorationRole:
                if (item.entry) {
                    return itemPicture(item.entry, m_palette);
                }
                return (item.action && !item.action->icon().isNull()) ? item.action->icon() : item.icon;
            case UsernameRole: return item.username;
            case HostRole: return item.host;
            case HighlightsRole: return QVariant::fromValue(item.highlights);
            case ShortcutRole:
                if (!item.hint.isEmpty()) {
                    return item.hint;
                }
                return item.action ? item.action->shortcut().toString(QKeySequence::NativeText)
                                   : item.shortcut.toString(QKeySequence::NativeText);
            case KindRole: return static_cast<int>(item.kind);
            case DetailRole: return item.detail;
            case SourceRole: return item.action ? item.action->objectName() : item.menu ? item.menu->objectName() : QString();
            case CopyCapabilitiesRole:
                return item.entry && !m_palette->m_snapshot->choosingTotpTarget
                           ? ((!item.entry->password().isEmpty() ? PasswordCopy : 0)
                              | (item.entry->hasValidTotp() ? TotpCopy : 0))
                           : 0;
            default: return {};
            }
        }

        const Row& row(const QModelIndex& index) const
        {
            return m_rows.at(index.row());
        }

        Entry* entryForIndex(const QModelIndex& index) const
        {
            return index.isValid() && index.row() < m_rows.size() ? m_rows.at(index.row()).entry.data() : nullptr;
        }

        void replace(QList<Row> rows)
        {
            beginResetModel();
            m_rows = std::move(rows);
            endResetModel();
        }

        bool hasAnyTotpEntry() const
        {
            return std::any_of(m_rows.cbegin(), m_rows.cend(), [](const Row& r) {
                return r.kind == RowKind::Entry && r.entry && r.entry->hasValidTotp();
            });
        }

    private:
        QaflCommandPalette* const m_palette;
        QList<Row> m_rows;
    };

    class QaflCommandPalette::ReturnFilter final : public QObject
    {
    public:
        ReturnFilter(QaflCommandPalette* palette, QLineEdit* search)
            : QObject(palette)
            , m_palette(palette)
            , m_search(search)
        {
            m_search->installEventFilter(this);
        }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (!m_palette || !m_search || watched != m_search || !isActive() || m_palette->isVisible()
                || event->type() != QEvent::KeyPress) {
                return false;
            }
            const auto* keyEvent = static_cast<QKeyEvent*>(event);
            const auto modifiers = keyEvent->modifiers() & ~Qt::KeypadModifier;
            if (modifiers == Qt::NoModifier && (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter)) {
                const QString query = m_search->text().trimmed();
                if (!query.isEmpty()) {
                    return m_palette->applyListSearchIfNeeded(query);
                }
            }
            return false;
        }

    private:
        QPointer<QaflCommandPalette> m_palette;
        QPointer<QLineEdit> m_search;
    };

} // namespace Qafl

#endif // QAFL_COMMAND_PALETTE_P_H
