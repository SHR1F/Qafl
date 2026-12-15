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
    constexpr int PopoverTileSize = 22;
    constexpr int MaximumQueryItems = 6;
    constexpr int MaximumVisibleRows = 10;
    constexpr int MaximumRecent = 8;

    enum class RowKind { Heading, Entry, Action, FooterAction };
    enum class Command { None, SwitchStyle, Unlock, NewItemNamed, ShowAll, ToggleTheme, Language, Website, Choose2fa, Zoom, ToggleSidebar };

    inline int rowHeight(RowKind kind)
    {
        switch (kind) {
        case RowKind::Heading:
            return qMax(Metrics::s(26), QFontMetrics(Qafl::Type::caption()).height() + Metrics::s(10));
        case RowKind::Entry:
            return qMax(Metrics::s(40), QFontMetrics(Qafl::Type::bodyStrong()).height() + Metrics::s(16));
        case RowKind::Action:
            return qMax(Metrics::s(36), QFontMetrics(Qafl::Type::body()).height() + Metrics::s(14));
        case RowKind::FooterAction:
            return qMax(Metrics::s(40), QFontMetrics(Qafl::Type::caption()).height() + Metrics::s(22));
        }
        return Metrics::s(40);
    }

    struct Row
    {
        RowKind kind = RowKind::Entry;
        QString title;
        QString username;
        QString host;
        QString hint;
        QString prefillTitle;
        QStringList keywords;
        QList<int> highlights;
        QPointer<Entry> entry;
        QPointer<QAction> action;
        QIcon icon;
        // Shown for synthetic rows backed by a QShortcut rather than a QAction.
        QKeySequence shortcut;
        Command command = Command::None;
        // Long-tail actions only match a plain search at the start of a word, so typing an
        // item name does not fill the list with loose subsequence hits. Command mode (">")
        // still matches them loosely.
        bool wordStartOnly = false;
    };

    enum Role { UsernameRole = Qt::UserRole, HostRole, HighlightsRole, ShortcutRole, KindRole, HintRole, CopyCapabilitiesRole };

    enum CopyCapability { PasswordCopy = 1, TotpCopy = 2 };

    struct QuickAction
    {
        CopyCapability capability;
        const char* label;
        const char* icon;
    };

    constexpr QuickAction quickActions[] = {
        {TotpCopy, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy one-time code"), "totp-copy"},
        {PasswordCopy, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy Password"), "password-copy"},
    };

    inline QRect quickActionRect(QRect row, CopyCapability capability, int capabilities)
    {
        // Follow the app zoom like every other palette measurement.
        const int buttonWidth = Metrics::s(28);
        const int gap = Metrics::s(4);
        const int offset = capability == PasswordCopy && (capabilities & TotpCopy) ? buttonWidth + gap : 0;
        return QRect(row.right() - Metrics::s(10) - buttonWidth - offset, row.center().y() - buttonWidth / 2,
                     buttonWidth, buttonWidth);
    }

    inline const QuickAction* hitQuickAction(QListView* view, const QModelIndex& index, const QPoint& point)
    {
        if (!index.isValid()) {
            return nullptr;
        }
        const auto rect = view->visualRect(index).adjusted(Metrics::s(6), 1, Metrics::s(-6), -1);
        const int capabilities = index.data(CopyCapabilitiesRole).toInt();
        for (const auto& action : quickActions) {
            if ((capabilities & action.capability)
                && QStyle::visualRect(view->layoutDirection(), rect,
                                      quickActionRect(rect, action.capability, capabilities)).contains(point)) {
                return &action;
            }
        }
        return nullptr;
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

    // Keep a map back to UTF-16 positions in the original title for the delegate.
    inline QString normalized(const QString& text, QList<int>* offsets = nullptr)
    {
        QString result;
        result.reserve(text.size());
        for (int i = 0; i < text.size();) {
            const auto character = text.at(i);
            const int length = character.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()
                ? 2
                : 1;
            if (character.unicode() < 128) {
                result += character.toLower();
                if (offsets) {
                    offsets->append(i);
                }
                ++i;
                continue;
            }

            const auto folded = text.mid(i, length).normalized(QString::NormalizationForm_D).toCaseFolded();
            for (auto part : folded) {
                const auto category = part.category();
                if (category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining
                    || category == QChar::Mark_Enclosing) {
                    continue;
                }
                switch (part.unicode()) {
                case 0x0629: part = QChar(0x0647); break;
                case 0x0649: part = QChar(0x064A); break;
                case 0x0671: part = QChar(0x0627); break;
                case 0x0640: continue; // Tatweel is decorative.
                default: break;
                }
                result += part;
                if (offsets) {
                    offsets->append(i);
                }
            }
            i += length;
        }
        return result;
    }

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

    inline QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected)
    {
        // The raw attribute is deliberate. Resolving a reference could read a password or another secret.
        const auto attributes = entry->attributes();
        return vaultProtected || attributes->isProtected(key) ? QString{} : attributes->value(key);
    }

    inline QString urlHost(const QString& url)
    {
        if (url.isEmpty()) {
            return {};
        }
        if (!url.contains(QStringLiteral("://")) && !url.startsWith(QStringLiteral("//"))) {
            return QUrl(QStringLiteral("//") + url, QUrl::StrictMode).host();
        }
        return QUrl(url, QUrl::StrictMode).host();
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
            item.username = publicAttribute(entry, EntryAttributes::UserNameKey, metadata->protectUsername());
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

    inline void drawTintedIcon(QPainter* painter, const QIcon& icon, const QRect& rect, const QColor& color)
    {
        if (icon.isNull() || rect.isEmpty()) {
            return;
        }
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const int physW = qMax(1, qRound(rect.width() * dpr));
        const int physH = qMax(1, qRound(rect.height() * dpr));
        const QString cacheKey = QStringLiteral("qafl-cp-icon:%1:%2x%3:%4")
                                     .arg(icon.cacheKey())
                                     .arg(physW)
                                     .arg(physH)
                                     .arg(color.rgba(), 0, 16);
        QPixmap colored;
        if (!QPixmapCache::find(cacheKey, &colored)) {
            QPixmap pm = icon.pixmap(rect.size(), dpr, QIcon::Normal);
            if (pm.isNull()) {
                return;
            }
            QImage tinted = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            {
                QPainter tp(&tinted);
                tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tp.fillRect(tinted.rect(), color);
            }
            colored = QPixmap::fromImage(tinted);
            colored.setDevicePixelRatio(pm.devicePixelRatio());
            QPixmapCache::insert(cacheKey, colored);
        }
        painter->drawPixmap(rect, colored);
    }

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

    inline void drawLiveTotpChip(QPainter* painter,
                          const QRect& rect,
                          const QString& code,
                          int remainingSec,
                          int stepSec,
                          bool selected,
                          const Qafl::Tokens& colors)
    {
        if (code.isEmpty() || rect.width() < 24) {
            return;
        }
        const QString formatted = formatTotpCode(code);
        const QFont monoFont = Qafl::Type::mono();
        const bool urgent = remainingSec <= 5;
        const QColor ringColor(selected ? colors.accentOn : (urgent ? colors.danger : colors.accent));
        // On the selected (accent) row, tint from accentOn so the chip keeps contrast in light
        // and dark themes alike (dark teal rows take dark text, light teal rows take white).
        QColor selectedTrack(colors.accentOn);
        selectedTrack.setAlpha(64);
        QColor selectedFill(colors.accentOn);
        selectedFill.setAlpha(32);
        const QColor trackColor = selected ? selectedTrack : QColor(colors.borderSubtle);
        const QColor textColor(selected ? colors.accentOn : (urgent ? colors.danger : colors.textSecondary));

        // Scale with the app zoom so the chip keeps its proportions at 90-150%.
        const qreal RingSize = Metrics::sf(12);
        const qreal PadX = Metrics::sf(6);
        const qreal Gap = Metrics::sf(5);
        const qreal pillHeight = Metrics::sf(20);
        const QRectF pillRect(rect.left(), rect.center().y() - pillHeight / 2.0, rect.width(), pillHeight);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? selectedFill : QColor(colors.bgControl));
        painter->drawRoundedRect(pillRect, Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));

        const QRectF ringRect(pillRect.left() + PadX, pillRect.center().y() - RingSize / 2.0, RingSize, RingSize);
        painter->setBrush(Qt::NoBrush);
        const qreal ringStroke = Metrics::sf(1.8);
        painter->setPen(QPen(trackColor, ringStroke));
        painter->drawEllipse(ringRect.adjusted(1.0, 1.0, -1.0, -1.0));

        const qreal fraction = stepSec > 0 ? qBound(0.0, qreal(remainingSec) / qreal(stepSec), 1.0) : 1.0;
        painter->setPen(QPen(ringColor, ringStroke, Qt::SolidLine, Qt::RoundCap));
        // Start at 12 o'clock (90 deg * 16) and sweep clockwise.
        painter->drawArc(ringRect.adjusted(1.0, 1.0, -1.0, -1.0), 90 * 16, -qRound(fraction * 360.0 * 16.0));

        const QRectF codeRect(ringRect.right() + Gap, pillRect.top(),
                              pillRect.right() - PadX - (ringRect.right() + Gap), pillRect.height());
        painter->setFont(monoFont);
        painter->setPen(textColor);
        // Codes keep Latin digit order in Arabic.
        painter->drawText(codeRect, Qt::AlignAbsolute | Qt::AlignLeft | Qt::AlignVCenter | Qt::TextForceLeftToRight,
                          formatted);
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
            return row(index).kind == RowKind::Heading ? Qt::ItemIsEnabled : Qt::ItemIsEnabled | Qt::ItemIsSelectable;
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
                return item.title;
            case Qt::DecorationRole:
                if (item.entry) {
                    const auto database = item.entry->database();
                    if (!database || database->metadata()->protectTitle()
                        || item.entry->attributes()->isProtected(EntryAttributes::TitleKey)) {
                        // The regular resolver reads the title for its letter tile.
                        return Icons::entryIconPixmap(item.entry, IconSize::Medium);
                    }
                    return IconTheme::entryIconPixmap(item.entry, IconSize::Medium, m_palette, PopoverTileSize);
                }
                return (item.action && !item.action->icon().isNull()) ? item.action->icon() : item.icon;
            case UsernameRole: return item.username;
            case HostRole: return item.host;
            case HighlightsRole: return QVariant::fromValue(item.highlights);
            case ShortcutRole:
                return item.action ? item.action->shortcut().toString(QKeySequence::NativeText)
                                   : item.shortcut.toString(QKeySequence::NativeText);
            case KindRole: return static_cast<int>(item.kind);
            case HintRole: return item.hint;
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
