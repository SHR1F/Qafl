/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#include "QaflCommandPalette.h"

#include "QaflIcons.h"
#include "QaflLayout.h"
#include "QaflMotion.h"
#include "QaflPalette.h"
#include "QaflEdit.h"
#include "QaflSettings.h"
#include "QaflType.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"

#include <QAbstractListModel>
#include <QAction>
#include <QApplication>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPainterPath>
#include <QScopedValueRollback>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace
{
    constexpr int PopoverTileSize = 22;
    constexpr int MaximumQueryItems = 6;
    constexpr int MaximumVisibleRows = 10;
    constexpr int MaximumRecent = 8;
    constexpr int ShadowLeft = 14;
    constexpr int ShadowRight = 14;
    constexpr int ShadowTop = 4;
    constexpr int ShadowBottom = 20;
    constexpr qreal CardRadius = 12.0;

    enum class RowKind { Heading, Entry, Action, FooterAction };
    enum class Command { None, SwitchStyle, Unlock, NewItemNamed, ShowAll };

    int rowHeight(RowKind kind)
    {
        switch (kind) {
        case RowKind::Heading:
            return qMax(26, QFontMetrics(Qafl::Type::caption()).height() + 10);
        case RowKind::Entry:
            return qMax(40, QFontMetrics(Qafl::Type::bodyStrong()).height() + 16);
        case RowKind::Action:
            return qMax(36, QFontMetrics(Qafl::Type::body()).height() + 14);
        case RowKind::FooterAction:
            return qMax(40, QFontMetrics(Qafl::Type::caption()).height() + 22);
        }
        return 40;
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
        Command command = Command::None;
    };

    enum Role { UsernameRole = Qt::UserRole, HostRole, HighlightsRole, ShortcutRole, KindRole, HintRole };

    struct SearchItem
    {
        QPointer<Entry> entry;
        QString title;
        QString username;
        QString host;
        QString titleKey;
        QList<int> titleOffsets;
        QString usernameKey;
        QString hostKey;
        QStringList tagKeys;
        qint64 modified;
        bool favorite;
    };

    // Keep a map back to UTF-16 positions in the original title for the delegate.
    QString normalized(const QString& text, QList<int>* offsets = nullptr)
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

    int fuzzyScore(const QString& text, const QString& query, QList<int>* positions = nullptr)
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

    QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected)
    {
        // The raw attribute is deliberate. Resolving a reference could read a password or another secret.
        const auto attributes = entry->attributes();
        return vaultProtected || attributes->isProtected(key) ? QString{} : attributes->value(key);
    }

    QString urlHost(const QString& url)
    {
        if (url.isEmpty()) {
            return {};
        }
        if (!url.contains(QStringLiteral("://")) && !url.startsWith(QStringLiteral("//"))) {
            return QUrl(QStringLiteral("//") + url, QUrl::StrictMode).host();
        }
        return QUrl(url, QUrl::StrictMode).host();
    }

    void indexGroup(const Group* group, const Metadata* metadata, std::vector<SearchItem>& items)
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
            item.titleKey = normalized(item.title, &item.titleOffsets);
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

    void drawTintedIcon(QPainter* painter, const QIcon& icon, const QRect& rect, const QColor& color)
    {
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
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
        QPixmap colored = QPixmap::fromImage(tinted);
        colored.setDevicePixelRatio(pm.devicePixelRatio());
        painter->drawPixmap(rect, colored);
    }

    bool isPopoverShortcut(const QKeyEvent* event)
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

    class PaletteDelegate final : public QStyledItemDelegate
    {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
        {
            const auto kind = static_cast<RowKind>(index.data(KindRole).toInt());
            return {0, rowHeight(kind)};
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            painter->save();
            painter->setClipRect(option.rect);
            painter->setRenderHint(QPainter::Antialiasing);
            const auto colors = Qafl::current();
            const auto kind = static_cast<RowKind>(index.data(KindRole).toInt());
            const auto title = index.data().toString();

            if (kind == RowKind::Heading) {
                const QRect rect = option.rect.adjusted(16, 2, -16, 0);
                drawText(painter, QStyle::visualRect(option.direction, option.rect, rect), title,
                         Qafl::Type::caption(), QColor(colors.textSecondary), option.direction);
                painter->restore();
                return;
            }

            const bool selected = option.state.testFlag(QStyle::State_Selected);
            const bool hovered = !selected && option.state.testFlag(QStyle::State_MouseOver);

            if (kind == RowKind::FooterAction) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(colors.borderSubtle));
                painter->drawRect(QRect(option.rect.left() + 1, option.rect.top() + 2, option.rect.width() - 2, 1));

                const QRect rect = option.rect.adjusted(6, 5, -6, -1);
                const auto visual = [&option, &rect](const QRect& logical) {
                    return QStyle::visualRect(option.direction, rect, logical);
                };
                if (selected || hovered) {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(selected ? colors.accent : colors.bgControlHover));
                    painter->drawRoundedRect(rect, 7, 7);
                }
                const QColor fg(selected ? colors.accentOn : colors.textSecondary);
                const QRect iconRect = visual(QRect(rect.left() + 10, rect.center().y() - 7, 14, 14));
                drawTintedIcon(painter, index.data(Qt::DecorationRole).value<QIcon>(), iconRect, fg);

                const auto font = Qafl::Type::caption();
                const auto hint = index.data(HintRole).toString();
                QRect labelRect = rect.adjusted(32, 0, -10, 0);
                if (!hint.isEmpty()) {
                    const int labelNeed = QFontMetrics(font).horizontalAdvance(title) + 12;
                    const int availableForHint = labelRect.width() - labelNeed;
                    if (availableForHint >= 80) {
                        const int hintW = qMin(availableForHint, QFontMetrics(font).horizontalAdvance(hint) + 4);
                        const QRect hintLogical(labelRect.right() - hintW + 1, labelRect.top(), hintW, labelRect.height());
                        drawText(painter, visual(hintLogical), hint, font, fg, option.direction);
                        labelRect.adjust(0, 0, -hintW - 10, 0);
                    }
                }
                drawText(painter, visual(labelRect), title, font, fg, option.direction);
                painter->restore();
                return;
            }

            const QRect rect = option.rect.adjusted(6, 1, -6, -1);
            const auto visual = [&option, &rect](const QRect& logical) {
                return QStyle::visualRect(option.direction, rect, logical);
            };
            if (selected || hovered) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(selected ? colors.accent : colors.bgControlHover));
                painter->drawRoundedRect(rect, 7, 7);
            }

            const QColor primary(selected ? colors.accentOn : colors.textPrimary);
            const QColor secondary(selected ? colors.accentOn : colors.textSecondary);

            const QRect iconSlot(rect.left() + 10, rect.center().y() - PopoverTileSize / 2,
                                 PopoverTileSize, PopoverTileSize);
            const auto decoration = index.data(Qt::DecorationRole);
            if (decoration.metaType().id() == QMetaType::QPixmap) {
                const auto pixmap = decoration.value<QPixmap>();
                const auto area = visual(iconSlot);
                const auto size = pixmap.deviceIndependentSize();
                if (size.width() <= PopoverTileSize && size.height() <= PopoverTileSize) {
                    painter->drawPixmap(QPointF(area.center()) - QPointF(size.width(), size.height()) / 2.0, pixmap);
                } else {
                    painter->drawPixmap(area, pixmap);
                }
            } else {
                const auto area = visual(iconSlot).adjusted(3, 3, -3, -3);
                const auto icon = decoration.value<QIcon>();
                if (selected) {
                    drawTintedIcon(painter, icon, area, QColor(colors.accentOn));
                } else {
                    icon.paint(painter, area);
                }
            }

            QRect textRect = rect.adjusted(42, 0, -10, 0);
            if (selected && kind == RowKind::Entry) {
                const QRect arrowRect = visual(QRect(rect.right() - 24, rect.center().y() - 7, 14, 14));
                const bool rtl = option.direction == Qt::RightToLeft;
                auto pt = [&arrowRect, rtl](qreal x, qreal y) {
                    const qreal rx = rtl ? (16.0 - x) : x;
                    return QPointF(arrowRect.left() + rx * arrowRect.width() / 16.0,
                                   arrowRect.top() + y * arrowRect.height() / 16.0);
                };
                QPainterPath arrow;
                arrow.moveTo(pt(13.0, 3.5));
                arrow.lineTo(pt(13.0, 8.0));
                arrow.quadTo(pt(13.0, 10.0), pt(11.0, 10.0));
                arrow.lineTo(pt(3.5, 10.0));
                arrow.moveTo(pt(6.0, 7.5));
                arrow.lineTo(pt(3.5, 10.0));
                arrow.lineTo(pt(6.0, 12.5));
                painter->setPen(QPen(QColor(colors.accentOn), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->setBrush(Qt::NoBrush);
                painter->drawPath(arrow);
                textRect.adjust(0, 0, -24, 0);
            }

            const auto shortcut = index.data(ShortcutRole).toString();
            if (!shortcut.isEmpty()) {
                const auto shortcutFont = Qafl::Type::caption();
                const int width = QFontMetrics(shortcutFont).horizontalAdvance(shortcut) + 2;
                const auto shortcutRect = QRect(textRect.right() - width + 1, rect.top(), width, rect.height());
                drawText(painter, visual(shortcutRect), shortcut, shortcutFont, secondary, Qt::LeftToRight);
                textRect.adjust(0, 0, -width - 12, 0);
            }

            const auto highlights = index.data(HighlightsRole).value<QList<int>>();
            if (kind == RowKind::Entry) {
                const auto titleFont = Qafl::Type::bodyStrong();
                const auto username = index.data(UsernameRole).toString();
                const auto host = index.data(HostRole).toString();
                QString metadata;
                if (!username.isEmpty() && !host.isEmpty()) {
                    // Keep emails/usernames and domains left-to-right inside RTL text.
                    metadata = QStringLiteral(" — \u2068%1\u2069 · \u2066%2\u2069").arg(username, host);
                } else if (!username.isEmpty()) {
                    metadata = QStringLiteral(" — \u2068%1\u2069").arg(username);
                } else if (!host.isEmpty()) {
                    metadata = QStringLiteral(" — \u2066%1\u2069").arg(host);
                }
                if (metadata.isEmpty()) {
                    drawText(painter, visual(textRect), title, titleFont, primary, option.direction,
                             highlights, selected);
                } else {
                    const auto metaFont = Qafl::Type::caption();
                    const int fullTitleW = QFontMetrics(titleFont).horizontalAdvance(title) + 2;
                    const int metaW = QFontMetrics(metaFont).horizontalAdvance(metadata) + 4;
                    const int maxTitleW = qMax(textRect.width() * 3 / 5, textRect.width() - metaW);
                    const int titleW = qMin(textRect.width(), qMin(fullTitleW, maxTitleW));
                    const QRect titleLogical(textRect.left(), textRect.top(), titleW, textRect.height());
                    const QRect metaLogical(textRect.left() + titleW, textRect.top(),
                                            qMax(0, textRect.width() - titleW), textRect.height());
                    drawText(painter, visual(titleLogical), title, titleFont, primary, option.direction,
                             highlights, selected);
                    drawText(painter, visual(metaLogical), metadata, metaFont, secondary, option.direction);
                }
            } else {
                drawText(painter, visual(textRect), title, Qafl::Type::body(), primary, option.direction,
                         highlights, selected);
            }
            painter->restore();
        }

    private:
        static void drawText(QPainter* painter,
                             const QRect& rect,
                             const QString& text,
                             const QFont& font,
                             const QColor& color,
                             Qt::LayoutDirection direction,
                             const QList<int>& highlights = {},
                             bool selected = false)
        {
            if (rect.width() <= 0 || text.isEmpty()) {
                return;
            }
            const auto visibleText = QFontMetrics(font).elidedText(text, Qt::ElideRight, rect.width());
            QTextLayout layout(visibleText, font);
            QTextOption textOption;
            textOption.setTextDirection(direction);
            textOption.setAlignment(direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);
            layout.setTextOption(textOption);

            QList<QTextLayout::FormatRange> formats;
            for (int position : highlights) {
                if (position >= visibleText.size() || visibleText.at(position) != text.at(position)) {
                    break;
                }
                const int length = text.at(position).isHighSurrogate() ? 2 : 1;
                QTextCharFormat format;
                if (selected) {
                    format.setFontUnderline(true);
                } else {
                    format.setForeground(QColor(Qafl::current().accentSubtleText));
                }
                formats.append({position, length, format});
            }
            layout.setFormats(formats);
            layout.beginLayout();
            auto line = layout.createLine();
            if (line.isValid()) {
                line.setLineWidth(rect.width());
                painter->setPen(color);
                line.draw(painter, QPointF(rect.left(), rect.top() + (rect.height() - line.height()) / 2.0));
            }
            layout.endLayout();
        }
    };
} // namespace

namespace Qafl
{
    struct QaflCommandPalette::Snapshot
    {
        std::vector<SearchItem> entries;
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
                return item.action ? item.action->shortcut().toString(QKeySequence::NativeText) : QString{};
            case KindRole: return static_cast<int>(item.kind);
            case HintRole: return item.hint;
            default: return {};
            }
        }

        const Row& row(const QModelIndex& index) const
        {
            return m_rows.at(index.row());
        }

        void replace(QList<Row> rows)
        {
            beginResetModel();
            m_rows = std::move(rows);
            endResetModel();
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

    void QaflCommandPalette::install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        auto* searchWidget = window->findChild<SearchWidget*>();
        auto* searchEdit = searchWidget ? searchWidget->findChild<QLineEdit*>(QStringLiteral("searchEdit")) : nullptr;
        if (!searchWidget || !searchEdit) {
            return;
        }
        auto* palette = new QaflCommandPalette(window, tabs, searchWidget, searchEdit);

        const auto key = QKeySequence(Qt::CTRL | Qt::Key_K);
        auto* shortcut = new QShortcut(key, window);
        shortcut->setObjectName(QStringLiteral("qaflCommandPaletteShortcut"));
        shortcut->setContext(Qt::ApplicationShortcut);
        shortcut->setAutoRepeat(false);

        const auto actions = window->findChildren<QAction*>();
        const auto conflicts = std::make_shared<QSet<const QAction*>>();
        for (const auto other : actions) {
            const auto updateShortcut = [other, shortcut, key, conflicts] {
                const auto assigned = other->shortcuts();
                const bool conflictsWithPalette = std::any_of(assigned.cbegin(), assigned.cend(), [&key](const auto& sequence) {
                    return key.matches(sequence) != QKeySequence::NoMatch;
                });
                if (conflictsWithPalette) {
                    conflicts->insert(other);
                } else {
                    conflicts->remove(other);
                }
                shortcut->setEnabled(conflicts->isEmpty());
            };
            connect(other, &QAction::changed, shortcut, updateShortcut);
            connect(other, &QObject::destroyed, shortcut, [other, shortcut, conflicts] {
                if (conflicts->remove(other)) {
                    shortcut->setEnabled(conflicts->isEmpty());
                }
            });
            updateShortcut();
        }

        connect(shortcut, &QShortcut::activated, window, [window, palette] {
            if (!isActive() || !window->isActiveWindow() || QApplication::activePopupWidget()
                || QApplication::activeModalWidget()) {
                return;
            }
            palette->toggleFromShortcut();
        });
    }

    QaflCommandPalette::QaflCommandPalette(MainWindow* window,
                                           DatabaseTabWidget* tabs,
                                           SearchWidget* searchWidget,
                                           QLineEdit* searchEdit)
        : QWidget(window, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus)
        , m_window(window)
        , m_tabs(tabs)
        , m_searchWidget(searchWidget)
        , m_search(searchEdit)
        , m_card(new QFrame(this))
        , m_hint(new QLabel(m_card))
        , m_results(new QListView(m_card))
        , m_footer(new QLabel(m_card))
        , m_model(new Model(this))
        , m_snapshot(std::make_unique<Snapshot>())
    {
        setObjectName(QStringLiteral("qaflCommandPalette"));
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);

        m_card->setObjectName(QStringLiteral("qaflCommandCard"));
        m_results->setObjectName(QStringLiteral("qaflCommandResults"));
        m_hint->setObjectName(QStringLiteral("qaflCommandHint"));
        m_footer->setObjectName(QStringLiteral("qaflCommandFooter"));
        Type::apply(m_hint, Type::caption);
        Type::apply(m_footer, Type::caption);
        m_hint->setWordWrap(true);
        m_footer->setWordWrap(true);
        m_results->setFocusPolicy(Qt::NoFocus);
        m_results->setFrameShape(QFrame::NoFrame);
        m_results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_results->setMouseTracking(true);
        m_results->viewport()->setAutoFillBackground(false);
        m_results->setModel(m_model);
        m_results->setItemDelegate(new PaletteDelegate(m_results));

        auto* layout = new QVBoxLayout(m_card);
        layout->setContentsMargins(1, 7, 1, 7);
        layout->setSpacing(2);
        layout->addWidget(m_hint);
        layout->addWidget(m_results);
        layout->addWidget(m_footer);

        hide();

        connect(m_search, &QLineEdit::textChanged, this, &QaflCommandPalette::handleSearchInput);
        connect(m_search, &QLineEdit::textEdited, this, [this] {
            if (isActive() && !m_suppressInput && !isVisible() && !m_search->text().isEmpty()) {
                open();
            }
        });
        connect(m_results, &QListView::clicked, this, [this](const QModelIndex& index) {
            activateResult(index, Operation::Select);
        });
        connect(m_tabs, &DatabaseTabWidget::currentChanged, this, &QaflCommandPalette::dismiss);
        connect(m_tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &QaflCommandPalette::dismiss);
        connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* focused) {
            if (!isVisible() || !m_search) {
                return;
            }
            if (focused && focused != m_search && !m_search->isAncestorOf(focused)
                && focused != this && !isAncestorOf(focused)) {
                dismissWith(DismissReason::KeepWindowActive);
            }
        });
        connect(qApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* focused) {
            if (!isVisible() || !m_window || !m_search) {
                return;
            }
            if (focused && focused == windowHandle()) {
                m_window->activateWindow();
                m_search->setFocus(Qt::OtherFocusReason);
            }
        });
        new ReturnFilter(this, m_search);
    }

    QaflCommandPalette::~QaflCommandPalette()
    {
        if (qApp) {
            qApp->removeEventFilter(this);
        }
        for (const auto& connection : m_databaseConnections) {
            disconnect(connection);
        }
    }

    QAction* QaflCommandPalette::action(const char* name) const
    {
        return m_window ? m_window->findChild<QAction*>(QLatin1String(name)) : nullptr;
    }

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
        if (auto* database = m_tabs->currentDatabaseWidget(); database && Edit::isEditing(database)) {
            if (!Edit::allowLeaving(database)) {
                const QSignalBlocker blocker(m_search);
                m_search->setText(database->getCurrentSearch());
                return;
            }
        }
        if (m_search->text().isEmpty()) {
            if (auto* database = m_tabs->currentDatabaseWidget(); database && database->isSearchActive()) {
                const QScopedValueRollback suppress(m_suppressInput, true);
                database->endSearch();
            }
        }
        if (isVisible()) {
            updateResults();
            return;
        }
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
            if (!database->isEntryViewActive()) {
                database->switchToMainView();
            }
            const QScopedValueRollback suppress(m_suppressInput, true);
            QMetaObject::invokeMethod(m_searchWidget,
                                      "performRequestedSearch",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, trimmed));
        }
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
            return;
        }
        if (m_database) {
            auto* database = m_database.data();
            m_databaseConnections = {
                connect(database, &DatabaseWidget::databaseLockRequested, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseLocked, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseReplaced, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseModified, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::currentModeChanged, this, &QaflCommandPalette::dismiss)
            };
            if (!database->isLocked()) {
                const auto db = database->database();
                indexGroup(db->rootGroup(), db->metadata(), m_snapshot->entries);
                std::stable_sort(m_snapshot->entries.begin(), m_snapshot->entries.end(),
                                 [](const SearchItem& a, const SearchItem& b) { return a.modified > b.modified; });
            }
        }

        m_results->setAccessibleName(tr("Quick search results"));
        auto viewportPalette = m_results->viewport()->palette();
        viewportPalette.setColor(QPalette::Base, QColor(current().bgElevated));
        m_results->viewport()->setPalette(viewportPalette);
        setLayoutDirection(m_window->layoutDirection());
        updateResults();
        qApp->installEventFilter(this);
        show();
        if (QGuiApplication::focusWindow() == windowHandle()) {
            m_window->activateWindow();
            m_search->setFocus(Qt::OtherFocusReason);
        }
    }

    void QaflCommandPalette::dismiss()
    {
        dismissWith(DismissReason::KeepWindowActive);
    }

    void QaflCommandPalette::dismissWith(DismissReason reason)
    {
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
        for (const auto& connection : m_databaseConnections) {
            disconnect(connection);
        }
        m_databaseConnections.clear();
        m_database.clear();
        m_snapshot->entries.clear();
        m_model->replace({});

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
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF cardRect = m_card->geometry();
        const auto colors = current();
        const bool dark = isDark();

        // Soft shadow painted directly by Qafl (no QGraphicsDropShadowEffect).
        painter.setPen(Qt::NoPen);
        const QColor shadowBase = dark ? QColor(0, 0, 0) : QColor(20, 30, 30);
        constexpr int Layers = 6;
        for (int i = Layers; i >= 1; --i) {
            const qreal spread = i * 2.0;
            const qreal yOffset = i * 1.5;
            const int alpha = dark ? qRound((Layers - i + 1) * 7.0) : qRound((Layers - i + 1) * 4.5);
            QColor layerColor = shadowBase;
            layerColor.setAlpha(alpha);
            painter.setBrush(layerColor);
            const QRectF r = cardRect.adjusted(-spread, -spread * 0.25 + yOffset, spread, spread * 0.75 + yOffset);
            painter.drawRoundedRect(r, CardRadius + spread * 0.5, CardRadius + spread * 0.5);
        }

        painter.setBrush(QColor(colors.bgElevated));
        painter.setPen(QPen(QColor(colors.borderStrong), 1.0));
        painter.drawRoundedRect(cardRect.adjusted(0.5, 0.5, -0.5, -0.5), CardRadius, CardRadius);
    }

    void QaflCommandPalette::updateGeometryForWindow()
    {
        if (!m_window || !m_search) {
            return;
        }
        const int cardWidth = qMax(240, m_search->width());
        m_card->resize(cardWidth, m_card->height());

        int bodyHeight = 0;
        int items = 0;
        for (int row = 0; row < m_model->rowCount() && items < MaximumVisibleRows; ++row) {
            const auto kind = m_model->row(m_model->index(row)).kind;
            bodyHeight += rowHeight(kind);
            if (kind != RowKind::Heading) {
                ++items;
            }
        }
        const auto* layout = m_card->layout();
        const auto margins = layout->contentsMargins();
        const int contentWidth = qMax(0, cardWidth - margins.left() - margins.right());
        const int hintHeight = m_hint->isHidden() ? 0 : m_hint->heightForWidth(contentWidth) + layout->spacing();
        const int footerHeight = m_footer->isHidden() ? 0 : m_footer->heightForWidth(contentWidth) + layout->spacing();
        const int chrome = margins.top() + margins.bottom() + hintHeight + footerHeight;

        const QPoint fieldBottomLeft = m_search->mapToGlobal(QPoint(0, m_search->height() + 4));
        const int windowBottom = m_window->mapToGlobal(QPoint(0, m_window->height())).y();
        const int maxCardHeight = qMax(120, windowBottom - fieldBottomLeft.y() - 12);
        const int resultsHeight = qMin(bodyHeight, qMax(0, maxCardHeight - chrome));
        m_results->setFixedHeight(resultsHeight);

        const QSize cardSize(cardWidth, chrome + resultsHeight);
        const QSize windowSize(cardSize.width() + ShadowLeft + ShadowRight,
                               cardSize.height() + ShadowTop + ShadowBottom);
        const QPoint windowOrigin(fieldBottomLeft.x() - ShadowLeft, fieldBottomLeft.y() - ShadowTop);
        m_card->setGeometry(QRect(QPoint(ShadowLeft, ShadowTop), cardSize));
        setGeometry(QRect(windowOrigin, windowSize));
        update();
    }

    void QaflCommandPalette::updateResults()
    {
        struct Match
        {
            const SearchItem* item;
            int score;
            size_t order;
        };
        const QString rawQuery = m_search->text().trimmed();
        const QString query = normalized(rawQuery);
        QList<Row> rows;
        const auto addHeading = [&rows](const QString& name) {
            Row row;
            row.kind = RowKind::Heading;
            row.title = name;
            rows.append(std::move(row));
        };
        const auto addItem = [&](const SearchItem& item) {
            Row row;
            row.kind = RowKind::Entry;
            row.title = item.title.isEmpty() ? tr("(Untitled)") : item.title;
            row.username = item.username;
            row.host = item.host;
            row.entry = item.entry;
            if (!query.isEmpty()) {
                QList<int> positions;
                if (fuzzyScore(item.titleKey, query, &positions) != NoMatch) {
                    for (const int position : positions) {
                        row.highlights.append(item.titleOffsets.at(position));
                    }
                    row.highlights.erase(std::unique(row.highlights.begin(), row.highlights.end()),
                                         row.highlights.end());
                }
            }
            rows.append(std::move(row));
        };

        const auto& entries = m_snapshot->entries;
        int totalMatches = 0;
        if (query.isEmpty()) {
            for (const auto& item : entries) {
                if (item.favorite) {
                    if (rows.isEmpty()) {
                        addHeading(tr("Favorites"));
                    }
                    addItem(item);
                }
            }
            int recent = 0;
            for (const auto& item : entries) {
                if (!item.favorite) {
                    if (recent++ == 0) {
                        addHeading(tr("Recent"));
                    }
                    addItem(item);
                    if (recent == MaximumRecent) {
                        break;
                    }
                }
            }
        } else {
            std::vector<Match> matches;
            matches.reserve(entries.size());
            for (size_t i = 0; i < entries.size(); ++i) {
                const auto& item = entries[i];
                const int title = fuzzyScore(item.titleKey, query);
                int other = qMax(fuzzyScore(item.usernameKey, query), fuzzyScore(item.hostKey, query));
                for (const auto& tag : item.tagKeys) {
                    other = qMax(other, fuzzyScore(tag, query));
                }
                if (title != NoMatch || other != NoMatch) {
                    matches.push_back({&item, qMax(title == NoMatch ? NoMatch : title + 12, other), i});
                }
            }
            totalMatches = static_cast<int>(matches.size());
            const size_t shown = std::min<size_t>(matches.size(), MaximumQueryItems);
            std::partial_sort(matches.begin(), matches.begin() + static_cast<std::ptrdiff_t>(shown), matches.end(),
                              [](const Match& a, const Match& b) {
                                  return a.score != b.score ? a.score > b.score : a.order < b.order;
                              });
            if (shown > 0) {
                addHeading(tr("Items"));
                for (size_t i = 0; i < shown; ++i) {
                    addItem(*matches[i].item);
                }
            }
        }

        QList<Row> commands;
        const auto addAction = [&](const QString& name,
                                   const char* actionName,
                                   const QStringList& keywords = {},
                                   const char* fallbackIcon = nullptr) {
            auto* existing = action(actionName);
            if (existing && existing->isEnabled()) {
                Row row;
                row.kind = RowKind::Action;
                row.title = name;
                row.keywords = keywords;
                row.action = existing;
                if (existing->icon().isNull() && fallbackIcon) {
                    row.icon = icons()->icon(QLatin1String(fallbackIcon));
                }
                commands.append(std::move(row));
            }
        };
        addAction(tr("New item"), "actionEntryNew");
        addAction(tr("Lock database"), "actionLockDatabase");
        addAction(tr("Password generator"), "actionPasswordGenerator");
        addAction(tr("Settings"), "actionSettings");
        addAction(tr("Safety check"), "actionWatchtower", {QStringLiteral("watchtower")}, "shield-alert");
        addAction(tr("Emergency sheet…"), "actionEmergencySheet", {}, "document-export");
        addAction(tr("Open database"), "actionDatabaseOpen");
        Row style;
        style.kind = RowKind::Action;
        style.title = Settings::listStyle() == Settings::ListStyle::Cards
            ? tr("Switch list style to Columns")
            : tr("Switch list style to Cards");
        style.command = Command::SwitchStyle;
        style.icon = icons()->icon(QStringLiteral("list"));
        commands.append(std::move(style));

        const bool locked = m_database && m_database->isLocked();
        if (locked) {
            Row unlock;
            unlock.kind = RowKind::Action;
            unlock.title = tr("Unlock database");
            unlock.command = Command::Unlock;
            unlock.icon = icons()->icon(QStringLiteral("lock-open"));
            commands.prepend(std::move(unlock));
        }
        if (!query.isEmpty()) {
            const auto score = [&query](const Row& row) {
                auto best = fuzzyScore(normalized(row.title), query);
                for (const auto& keyword : row.keywords) {
                    best = qMax(best, fuzzyScore(keyword, query));
                }
                return best;
            };
            commands.removeIf([&score](const Row& row) { return score(row) == NoMatch; });
            std::stable_sort(commands.begin(), commands.end(),
                             [&score](const Row& a, const Row& b) { return score(a) > score(b); });
            if (auto* entryNew = action("actionEntryNew"); entryNew && entryNew->isEnabled()) {
                Row createNamed;
                createNamed.kind = RowKind::Action;
                createNamed.title = tr("New item named “%1”").arg(rawQuery);
                createNamed.prefillTitle = rawQuery;
                createNamed.command = Command::NewItemNamed;
                createNamed.icon = entryNew->icon();
                commands.append(std::move(createNamed));
            }
        }
        if (!commands.isEmpty()) {
            addHeading(tr("Actions"));
            rows.append(std::move(commands));
        }

        const QString navHint = m_database && !locked
            ? tr("↑↓ to move · Enter to open · Ctrl C to copy password")
            : tr("↑↓ to move · Enter to open");
        const bool showAllRow = !rawQuery.isEmpty() && totalMatches > 0;
        if (showAllRow) {
            Row footerRow;
            footerRow.kind = RowKind::FooterAction;
            footerRow.title = tr("Show all %n matching items", nullptr, totalMatches);
            footerRow.hint = navHint;
            footerRow.command = Command::ShowAll;
            footerRow.icon = icons()->icon(QStringLiteral("system-search"));
            rows.append(std::move(footerRow));
            m_footer->hide();
        } else {
            m_footer->setText(navHint);
            m_footer->show();
        }

        QString hint;
        if (locked) {
            hint = tr("Unlock this database to search its items.");
        } else if (!m_database) {
            hint = tr("Open a database to search its items.");
        } else if (rows.isEmpty()) {
            hint = tr("No matching items or actions.");
        }
        m_hint->setText(hint);
        m_hint->setVisible(!hint.isEmpty());

        m_model->replace(std::move(rows));
        updateGeometryForWindow();
        moveSelection(1);
    }

    void QaflCommandPalette::moveSelection(int offset)
    {
        const int step = offset > 0 ? 1 : -1;
        auto index = m_results->currentIndex();
        int position = index.isValid() ? index.row() : (step > 0 ? -1 : m_model->rowCount());
        for (int remaining = qAbs(offset); remaining > 0; --remaining) {
            do {
                position += step;
            } while (position >= 0 && position < m_model->rowCount()
                     && m_model->row(m_model->index(position)).kind == RowKind::Heading);
            if (position < 0 || position >= m_model->rowCount()) {
                break;
            }
            index = m_model->index(position);
        }
        if (index.isValid()) {
            m_results->setCurrentIndex(index);
            m_results->scrollTo(index);
        }
    }

    bool QaflCommandPalette::eventFilter(QObject* object, QEvent* event)
    {
        if (!isVisible() || !m_window || !m_search) {
            return false;
        }
        const auto type = event->type();
        if (object == m_window) {
            switch (type) {
            case QEvent::Move:
            case QEvent::Resize:
                updateGeometryForWindow();
                return false;
            case QEvent::Hide:
            case QEvent::StyleChange:
                dismissWith(DismissReason::External);
                return false;
            case QEvent::WindowDeactivate:
                if (QGuiApplication::focusWindow() == windowHandle() || QApplication::activeWindow() == this) {
                    m_window->activateWindow();
                    m_search->setFocus(Qt::OtherFocusReason);
                } else {
                    dismissWith(DismissReason::External);
                }
                return false;
            default: break;
            }
        }
        if (object == m_search) {
            switch (type) {
            case QEvent::Move:
            case QEvent::Resize:
                updateGeometryForWindow();
                return false;
            case QEvent::ShortcutOverride: {
                auto* keyEvent = static_cast<QKeyEvent*>(event);
                if (isPopoverShortcut(keyEvent)) {
                    event->accept();
                    return true;
                }
                return false;
            }
            case QEvent::KeyPress:
                return handleKey(static_cast<QKeyEvent*>(event));
            default: break;
            }
        }
        if (object == this) {
            if (type == QEvent::Close) {
                dismissWith(DismissReason::External);
                return false;
            }
            if (type == QEvent::WindowActivate || type == QEvent::FocusIn) {
                m_window->activateWindow();
                m_search->setFocus(Qt::OtherFocusReason);
                return false;
            }
        }
        if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress && type != QEvent::MouseButtonPress) {
            return false;
        }
        if (const auto* widget = qobject_cast<QWidget*>(object)) {
            if (widget == this || isAncestorOf(widget)) {
                if (type == QEvent::ShortcutOverride) {
                    auto* keyEvent = static_cast<QKeyEvent*>(event);
                    if (isPopoverShortcut(keyEvent)) {
                        event->accept();
                        return true;
                    }
                    return false;
                }
                return type == QEvent::KeyPress && handleKey(static_cast<QKeyEvent*>(event));
            }
            if (type == QEvent::MouseButtonPress && widget != m_search && !m_search->isAncestorOf(widget)
                && widget->window() == m_window) {
                dismissWith(DismissReason::KeepWindowActive);
                return false;
            }
        }
        return false;
    }

    bool QaflCommandPalette::handleKey(QKeyEvent* event)
    {
        const auto key = event->key();
        const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
        if (modifiers == Qt::ControlModifier) {
            if (key == Qt::Key_K) {
                dismissWith(DismissReason::RestoreSearchFocus);
                return true;
            }
            const auto copy = [this, event](Operation operation) {
                if (!event->isAutoRepeat()) {
                    activateResult(m_results->currentIndex(), operation);
                }
                return true;
            };
            switch (key) {
            case Qt::Key_B: return copy(Operation::CopyUsername);
            case Qt::Key_C: return copy(Operation::CopyPassword);
            case Qt::Key_U: return copy(Operation::CopyUrl);
            case Qt::Key_T: return copy(Operation::CopyTotp);
            default: return false;
            }
        }
        if (modifiers == Qt::ShiftModifier && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
            activateResult(m_results->currentIndex(), Operation::OpenUrl);
            return true;
        }
        if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
            dismissWith(DismissReason::KeepWindowActive);
            return false;
        }
        if (modifiers != Qt::NoModifier) {
            return false;
        }
        switch (key) {
        case Qt::Key_Escape: dismissWith(DismissReason::RestoreSearchFocus); return true;
        case Qt::Key_Up: moveSelection(-1); return true;
        case Qt::Key_Down: moveSelection(1); return true;
        case Qt::Key_PageUp:
        case Qt::Key_PageDown: {
            const int page = qBound(1, m_results->viewport()->height() / rowHeight(RowKind::Entry), MaximumVisibleRows);
            moveSelection(key == Qt::Key_PageUp ? -page : page);
            return true;
        }
        case Qt::Key_Home: moveSelection(-m_model->rowCount() - 1); return true;
        case Qt::Key_End: moveSelection(m_model->rowCount() + 1); return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (!m_results->currentIndex().isValid()) {
                if (!m_search->text().trimmed().isEmpty()) {
                    applyListSearch(m_search->text());
                    return true;
                }
                return false;
            }
            activateResult(m_results->currentIndex(), Operation::Select);
            return true;
        default: return false;
        }
    }

    void QaflCommandPalette::showDatabasePage()
    {
        for (const auto* name : {"actionSettings", "actionPasswordGenerator"}) {
            if (auto* existing = action(name); existing && existing->isChecked()) {
                existing->trigger();
                break;
            }
        }
    }

    void QaflCommandPalette::activateResult(const QModelIndex& index, Operation operation)
    {
        if (!index.isValid() || !isActive()) {
            return;
        }
        const auto row = m_model->row(index);
        if (row.kind == RowKind::Heading) {
            return;
        }
        const auto database = m_database;
        if (!row.entry) {
            if (operation != Operation::Select) {
                return;
            }
            if (row.command == Command::ShowAll) {
                applyListSearch(m_search->text());
                return;
            }
            dismiss();
            clearSearchSilently();
            if (row.command == Command::NewItemNamed) {
                const QString title = row.prefillTitle;
                showDatabasePage();
                if (auto* entryNew = action("actionEntryNew"); entryNew && entryNew->isEnabled()) {
                    entryNew->trigger();
                    if (database && database->isEntryEditActive()) {
                        if (auto* titleEdit = database->currentWidget()->findChild<QLineEdit*>(QStringLiteral("titleEdit"))) {
                            const QSignalBlocker blocker(titleEdit);
                            titleEdit->setText(title);
                            titleEdit->setCursorPosition(title.size());
                        }
                    }
                }
            } else if (row.action && row.action->isEnabled()) {
                row.action->trigger();
            } else if (row.command == Command::SwitchStyle) {
                using Settings::ListStyle;
                Settings::setListStyle(Settings::listStyle() == ListStyle::Cards ? ListStyle::Columns
                                                                                 : ListStyle::Cards);
            } else if (row.command == Command::Unlock && database && database->isLocked()) {
                showDatabasePage();
                auto* page = database->currentWidget();
                auto* field = page->findChild<PasswordWidget*>(QStringLiteral("editPassword"));
                if (field && field->isVisible()) {
                    field->setFocus(Qt::ShortcutFocusReason);
                } else if (auto* quickUnlock = page->findChild<QWidget*>(QStringLiteral("quickUnlockButton"))) {
                    quickUnlock->setFocus(Qt::ShortcutFocusReason);
                }
            }
            return;
        }

        if (!database || database != m_tabs->currentDatabaseWidget() || database->isLocked()
            || !row.entry->group() || row.entry->isRecycled()
            || (operation == Operation::CopyTotp && !row.entry->hasValidTotp())) {
            return;
        }
        dismiss();
        clearSearchSilently();
        showDatabasePage();
        if (!database || database->isLocked() || !row.entry) {
            return;
        }
        if (database->isEntryEditActive() || database->isGroupEditActive()) {
            // Use the editor's Cancel path, including its Save/Discard/Cancel prompt for unsaved changes.
            QMetaObject::invokeMethod(database->currentWidget(), "cancel", Qt::DirectConnection);
            if (!database || !database->isEntryViewActive() || !row.entry || !row.entry->group()) {
                return;
            }
        }
        if (!database->isEntryViewActive()) {
            database->switchToMainView();
        }
        {
            const QScopedValueRollback suppress(m_suppressInput, true);
            database->endSearch();
        }
        database->groupView()->setCurrentGroup(row.entry->group());
        auto* view = database->entryView();
        view->setCurrentEntry(row.entry);
        if (database->currentSelectedEntry() != row.entry) {
            return;
        }
        view->scrollTo(view->indexFromEntry(row.entry));
        view->setFocus(Qt::ShortcutFocusReason);

        switch (operation) {
        case Operation::CopyUsername: database->copyUsername(); break;
        case Operation::CopyPassword: database->copyPassword(); break;
        case Operation::CopyUrl: database->copyURL(); break;
        case Operation::CopyTotp: database->copyTotp(); break;
        case Operation::OpenUrl:
            if (auto* existing = action("actionEntryOpenUrl"); existing && existing->isEnabled()) {
                existing->trigger();
            }
            return;
        case Operation::Select: return;
        }
        Motion::showToast(m_window, tr("Copied to clipboard"));
    }
} // namespace Qafl
