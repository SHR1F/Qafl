/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#include "gui/qafl/shell/QaflCommandPalette.h"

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

namespace
{
    constexpr int PopoverTileSize = 22;
    constexpr int MaximumQueryItems = 6;
    constexpr int MaximumVisibleRows = 10;
    constexpr int MaximumRecent = 8;

    enum class RowKind { Heading, Entry, Action, FooterAction };
    enum class Command { None, SwitchStyle, Unlock, NewItemNamed, ShowAll, ToggleTheme, Language, Website, Choose2fa, Zoom };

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

    enum Role { UsernameRole = Qt::UserRole, HostRole, HighlightsRole, ShortcutRole, KindRole, HintRole, CopyCapabilitiesRole };

    enum CopyCapability { PasswordCopy = 1, TotpCopy = 2 };

    struct QuickAction
    {
        CopyCapability capability;
        const char* label;
        const char* icon;
    };

    constexpr QuickAction quickActions[] = {
        {TotpCopy, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy 2FA"), "totp-copy"},
        {PasswordCopy, QT_TRANSLATE_NOOP("Qafl::QaflCommandPalette", "Copy Password"), "password-copy"},
    };

    QRect quickActionRect(QRect row, CopyCapability capability, int capabilities)
    {
        constexpr int ButtonWidth = 28;
        constexpr int Gap = 4;
        const int offset = capability == PasswordCopy && (capabilities & TotpCopy) ? ButtonWidth + Gap : 0;
        return QRect(row.right() - 10 - ButtonWidth - offset, row.center().y() - ButtonWidth / 2,
                     ButtonWidth, ButtonWidth);
    }

    const QuickAction* hitQuickAction(QListView* view, const QModelIndex& index, const QPoint& point)
    {
        if (!index.isValid()) {
            return nullptr;
        }
        const auto rect = view->visualRect(index).adjusted(6, 1, -6, -1);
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

    void drawTintedIcon(QPainter* painter, const QIcon& icon, const QRect& rect, const QColor& color)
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

    QString formatTotpCode(const QString& code)
    {
        if (code.size() == 6) {
            return code.left(3) + QLatin1Char(' ') + code.mid(3);
        }
        if (code.size() == 8) {
            return code.left(4) + QLatin1Char(' ') + code.mid(4);
        }
        return code;
    }

    void drawLiveTotpChip(QPainter* painter,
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
        const QColor trackColor = selected ? QColor(255, 255, 255, 64) : QColor(colors.borderSubtle);
        const QColor textColor(selected ? colors.accentOn : (urgent ? colors.danger : colors.textSecondary));

        constexpr int RingSize = 12;
        constexpr int PadX = 6;
        constexpr int Gap = 5;
        const QRectF pillRect(rect.left(), rect.center().y() - 10, rect.width(), 20);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? QColor(255, 255, 255, 32) : QColor(colors.bgControl));
        painter->drawRoundedRect(pillRect, 6.0, 6.0);

        const QRectF ringRect(pillRect.left() + PadX, pillRect.center().y() - RingSize / 2.0, RingSize, RingSize);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(trackColor, 1.8));
        painter->drawEllipse(ringRect.adjusted(1.0, 1.0, -1.0, -1.0));

        const qreal fraction = stepSec > 0 ? qBound(0.0, qreal(remainingSec) / qreal(stepSec), 1.0) : 1.0;
        painter->setPen(QPen(ringColor, 1.8, Qt::SolidLine, Qt::RoundCap));
        // Start at 12 o'clock (90 deg * 16) and sweep clockwise.
        painter->drawArc(ringRect.adjusted(1.0, 1.0, -1.0, -1.0), 90 * 16, -qRound(fraction * 360.0 * 16.0));

        const QRectF codeRect(ringRect.right() + Gap, pillRect.top(),
                              pillRect.right() - PadX - (ringRect.right() + Gap), pillRect.height());
        painter->setFont(monoFont);
        painter->setPen(textColor);
        painter->drawText(codeRect, Qt::AlignLeft | Qt::AlignVCenter, formatted);
        painter->restore();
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
        explicit PaletteDelegate(QObject* parent, std::function<Entry*(const QModelIndex&)> entryResolver)
            : QStyledItemDelegate(parent)
            , m_entryResolver(std::move(entryResolver))
        {
        }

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
            const int capabilities = kind == RowKind::Entry ? index.data(CopyCapabilitiesRole).toInt() : 0;
            if (kind == RowKind::Entry && (selected || hovered)) {
                const auto* view = static_cast<const QListView*>(parent());
                const auto mouse = view->viewport()->mapFromGlobal(QCursor::pos());
                for (const auto& action : quickActions) {
                    if (!(capabilities & action.capability)) {
                        continue;
                    }
                    const auto button = visual(quickActionRect(rect, action.capability, capabilities));
                    painter->setPen(QPen(primary));
                    painter->setBrush(button.contains(mouse) ? QColor(selected ? colors.accentHover : colors.bgSurface)
                                                            : Qt::NoBrush);
                    painter->drawRoundedRect(button.adjusted(0, 0, -1, -1), 6, 6);
                    drawTintedIcon(painter, icons()->icon(QLatin1String(action.icon)), button.adjusted(6, 6, -6, -6), primary);
                    textRect.adjust(0, 0, -32, 0);
                }
            }

            // Paint live TOTP code + mini countdown ring directly from Entry* (never stored in model roles).
            if (kind == RowKind::Entry && (capabilities & TotpCopy) && m_entryResolver) {
                if (Entry* entry = m_entryResolver(index); entry && entry->hasValidTotp()) {
                    const QString code = entry->totp();
                    const auto settings = entry->totpSettings();
                    const int step = (settings && settings->step > 0) ? int(settings->step) : 30;
                    const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
                    const int remaining = step - int(nowSec % step);
                    const int codeW = QFontMetrics(Qafl::Type::mono()).horizontalAdvance(formatTotpCode(code));
                    const int chipW = 6 + 12 + 5 + codeW + 6;
                    if (textRect.width() >= chipW + 120) {
                        const QRect chipLogical(textRect.right() - chipW + 1, rect.top(), chipW, rect.height());
                        drawLiveTotpChip(painter, visual(chipLogical), code, remaining, step, selected, colors);
                        textRect.adjust(0, 0, -chipW - 8, 0);
                    }
                }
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

        std::function<Entry*(const QModelIndex&)> m_entryResolver;
    };
} // namespace

namespace Qafl
{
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
                return item.action ? item.action->shortcut().toString(QKeySequence::NativeText) : QString{};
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

    void QaflCommandPalette::openFor(MainWindow* window)
    {
        if (!window || !isActive() || QApplication::activeModalWidget()) {
            return;
        }
        if (auto* palette = window->findChild<QaflCommandPalette*>(QStringLiteral("qaflCommandPalette"))) {
            if (!palette->isVisible()) {
                palette->toggleFromShortcut();
            }
        }
    }

    void QaflCommandPalette::dismissFor(MainWindow* window)
    {
        if (!window) {
            return;
        }
        if (auto* palette = window->findChild<QaflCommandPalette*>(QStringLiteral("qaflCommandPalette"))) {
            palette->dismiss();
        }
    }

    QaflCommandPalette::QaflCommandPalette(MainWindow* window,
                                           DatabaseTabWidget* tabs,
                                           SearchWidget* searchWidget,
                                           QLineEdit* searchEdit)
        : QWidget(window, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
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
        m_results->setItemDelegate(new PaletteDelegate(m_results, [this](const QModelIndex& idx) {
            return m_model->entryForIndex(idx);
        }));

        auto* debounce = new QTimer(this);
        debounce->setSingleShot(true);
        debounce->setInterval(35);
        connect(debounce, &QTimer::timeout, this, [this] {
            if (isVisible()) {
                updateResults();
            }
        });
        m_snapshot->debounceTimer = debounce;

        auto* totpTimer = new QTimer(this);
        totpTimer->setInterval(1000);
        connect(totpTimer, &QTimer::timeout, this, [this] {
            if (!isVisible()) {
                return;
            }
            for (int r = 0; r < m_model->rowCount(); ++r) {
                const QModelIndex idx = m_model->index(r);
                if (Entry* e = m_model->entryForIndex(idx); e && e->hasValidTotp()) {
                    m_results->viewport()->update(m_results->visualRect(idx));
                }
            }
        });
        m_snapshot->totpTimer = totpTimer;

        auto* layout = new QVBoxLayout(m_card);
        layout->setContentsMargins(1, 7, 1, 7);
        layout->setSpacing(2);
        layout->addWidget(m_hint);
        layout->addWidget(m_results);
        layout->addWidget(m_footer);

        hide();

        connect(m_search, &QLineEdit::textEdited, this, [this] {
            m_snapshot->userEditedInput = true;
            if (isActive() && !m_suppressInput && !isVisible() && !m_search->text().isEmpty()) {
                open();
            }
        });
        connect(m_search, &QLineEdit::textChanged, this, &QaflCommandPalette::handleSearchInput);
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
                // The palette popover is a Tool window that does not accept focus; the
                // search field keeps focus while it is open. A change to another widget
                // inside the main window (e.g. the Safety page taking focus) must not
                // dismiss it — only a change outside the main window should.
                if (m_window && focused->window() == m_window) {
                    if (m_search->isVisible() && m_search->isEnabled()) {
                        m_search->setFocus(Qt::OtherFocusReason);
                    }
                    return;
                }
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
        if (m_snapshot) {
            m_snapshot->clearCacheConnections();
        }
    }

    QAction* QaflCommandPalette::action(const char* name) const
    {
        if (!m_window || !name) {
            return nullptr;
        }
        const QByteArray key(name);
        auto it = m_snapshot->actionCache.constFind(key);
        if (it != m_snapshot->actionCache.constEnd()) {
            if (!it.value().isNull()) {
                return it.value().data();
            }
        }
        auto* found = m_window->findChild<QAction*>(QLatin1String(name));
        if (found) {
            m_snapshot->actionCache.insert(key, found);
        }
        return found;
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
            Home::hideFor(database);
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
            m_snapshot->pastedTotp.clear();
            return;
        }
        if (m_database) {
            auto* database = m_database.data();
            m_databaseConnections = {
                connect(database, &DatabaseWidget::databaseLockRequested, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseLocked, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseReplaced, this, &QaflCommandPalette::dismiss),
                connect(database, &DatabaseWidget::databaseModified, this, &QaflCommandPalette::dismiss)
            };
            if (!database->isLocked()) {
                const auto db = database->database();
                const bool cacheMatches = !m_snapshot->dirty && m_snapshot->indexedWidget == database
                                          && m_snapshot->indexedDb == db.data();
                if (!cacheMatches) {
                    m_snapshot->clearCacheConnections();
                    m_snapshot->entries.clear();
                    indexGroup(db->rootGroup(), db->metadata(), m_snapshot->entries);
                    std::stable_sort(m_snapshot->entries.begin(), m_snapshot->entries.end(),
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
            } else {
                m_snapshot->invalidate(true);
            }
        } else {
            m_snapshot->invalidate(true);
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

        const QRect cardRect(fieldBottomLeft, QSize(cardWidth, chrome + resultsHeight));
        const auto windowRect = cardRect.marginsAdded(Painter::popoverShadowMargins);
        m_card->setGeometry(cardRect.translated(-windowRect.topLeft()));
        setGeometry(windowRect);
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
        const bool commandMode = !m_snapshot->pastedTotp && rawQuery.startsWith(QLatin1Char('>'));
        const QString effectiveRaw = commandMode ? rawQuery.mid(1).trimmed() : rawQuery;
        const QString query = normalized(effectiveRaw);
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
                    // Only the displayed matches need a map back to the original title.
                    QList<int> offsets;
                    offsets.reserve(item.title.size());
                    normalized(item.title, &offsets);
                    for (const int position : positions) {
                        row.highlights.append(offsets.at(position));
                    }
                    row.highlights.erase(std::unique(row.highlights.begin(), row.highlights.end()),
                                         row.highlights.end());
                }
            }
            rows.append(std::move(row));
        };

        const auto& entries = m_snapshot->entries;
        if (m_snapshot->pastedTotp) {
            m_footer->hide();
            if (m_snapshot->choosingTotpTarget) {
                for (const auto& item : entries) {
                    if (query.isEmpty() || fuzzyScore(item.titleKey, query) != NoMatch
                        || fuzzyScore(item.usernameKey, query) != NoMatch || fuzzyScore(item.hostKey, query) != NoMatch) {
                        addItem(item);
                    }
                }
                m_hint->setText(rows.isEmpty() ? tr("No matching items.") : tr("Choose an item for the 2FA code."));
            } else {
                Row attach;
                attach.kind = RowKind::Action;
                attach.title = tr("Attach 2FA code to an item…");
                attach.icon = icons()->icon("totp");
                attach.command = Command::Choose2fa;
                rows.append(std::move(attach));
                m_hint->hide();
            }
            m_hint->setVisible(m_snapshot->choosingTotpTarget);
            m_model->replace(std::move(rows));
            updateGeometryForWindow();
            moveSelection(1);
            return;
        }

        const QUrl website(rawQuery, QUrl::StrictMode);
        const bool websitePaste = website.isValid() && !website.host().isEmpty()
                                  && (website.scheme() == u"https" || website.scheme() == u"http");
        if (auto* create = action("actionEntryNew"); websitePaste && create && create->isEnabled()) {
            Row login;
            login.kind = RowKind::Action;
            login.title = tr("Create login for %1").arg(website.host());
            login.prefillTitle = website.host();
            login.icon = icons()->icon("web");
            login.command = Command::Website;
            rows.append(std::move(login));
        }

        int totalMatches = 0;
        if (!commandMode) {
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
        addAction(tr("New item"), "actionEntryNew", {QStringLiteral("جديد"), QStringLiteral("عنصر جديد")});
        addAction(tr("Lock vault"), "actionLockDatabase", {QStringLiteral("lock"), QStringLiteral("قفل"), QStringLiteral("قفل الخزنه")});
        addAction(tr("Password generator"), "actionPasswordGenerator",
                  {QStringLiteral("gen"), QStringLiteral("توليد"), QStringLiteral("كلمه مرور")});
        addAction(tr("Settings"), "actionSettings", {QStringLiteral("الاعدادات"), QStringLiteral("اعدادات")});
        addAction(tr("Safety check"), "actionWatchtower",
                  {QStringLiteral("safety"), QStringLiteral("watchtower"), QStringLiteral("الامان"), QStringLiteral("فحص الامان")},
                  "shield-alert");
        addAction(tr("Back up vault"), "actionDatabaseSaveBackup",
                  {QStringLiteral("backup"), QStringLiteral("back up now"), QStringLiteral("نسخ احتياطي"), QStringLiteral("نسخه احتياطيه")});
        addAction(tr("Emergency sheet…"), "actionEmergencySheet",
                  {QStringLiteral("طوارئ"), QStringLiteral("ورقه الطوارئ")}, "document-export");
        addAction(tr("Open vault"), "actionDatabaseOpen", {QStringLiteral("فتح"), QStringLiteral("فتح خزنه")});
        addAction(tr("Import…"), "actionImport", {QStringLiteral("استيراد")}, "document-import");
        addAction(tr("Keyboard shortcuts"), "actionKeyboardShortcuts",
                  {QStringLiteral("shortcuts"), QStringLiteral("اختصارات")},
                  "keyboard-shortcuts");
        addAction(tr("Focus mode"), "qaflFocusMode",
                  {QStringLiteral("focus"), QStringLiteral("zen"), QStringLiteral("hide sidebar"),
                   QStringLiteral("تركيز"), QStringLiteral("وضع التركيز")},
                  "panel-left");
        addAction(tr("Allow screen capture"), "actionAllowScreenCapture",
                  {QStringLiteral("screenshot"), QStringLiteral("capture"), QStringLiteral("privacy"),
                   QStringLiteral("تصوير الشاشه")},
                  "monitor");
        if (commandMode || !query.isEmpty()) {
            const bool dark = kpxcApp->isDarkTheme();
            Row theme;
            theme.kind = RowKind::Action;
            theme.title = dark ? tr("Switch to light theme") : tr("Switch to dark theme");
            // Avoid matching "gh" (from "light") while in light mode.
            theme.keywords = dark ? QStringList{QStringLiteral("theme"), QStringLiteral("light"), QStringLiteral("toggle dark mode"),
                                                QStringLiteral("مظهر"), QStringLiteral("فاتح")}
                                  : QStringList{QStringLiteral("theme"), QStringLiteral("dark"), QStringLiteral("toggle dark mode"),
                                                QStringLiteral("مظهر"), QStringLiteral("داكن"), QStringLiteral("الوضع الليلي")};
            theme.icon = icons()->icon("preferences-desktop-icons");
            theme.command = Command::ToggleTheme;
            commands.append(std::move(theme));

            const int zoomTarget = Settings::uiZoomPercent() == 110 ? 100 : 110;
            Row zoom;
            zoom.kind = RowKind::Action;
            zoom.title = zoomTarget == 110 ? tr("Zoom 110%") : tr("Reset zoom to 100%");
            zoom.keywords = {QStringLiteral("zoom"), QStringLiteral("110"), QStringLiteral("scale"),
                             QStringLiteral("تكبير"), QStringLiteral("حجم")};
            zoom.icon = icons()->icon(QStringLiteral("configure"));
            zoom.command = Command::Zoom;
            commands.append(std::move(zoom));

            Row language;
            language.kind = RowKind::Action;
            const bool isArabic = Settings::uiLocale().language() == QLocale::Arabic;
            language.title = isArabic ? tr("Switch to English") : tr("Switch to Arabic");
            language.keywords = isArabic ? QStringList{QStringLiteral("english"), QStringLiteral("language"),
                                                       QStringLiteral("انجليزي"), QStringLiteral("لغه")}
                                         : QStringList{QStringLiteral("arabic"), QStringLiteral("language"),
                                                       QStringLiteral("عربي"), QStringLiteral("العربيه"), QStringLiteral("لغه")};
            language.icon = icons()->icon("configure");
            language.command = Command::Language;
            commands.append(std::move(language));
        }
        Row style;
        style.kind = RowKind::Action;
        style.title = Settings::listStyle() == Settings::ListStyle::Cards
            ? tr("Switch list style to Columns")
            : tr("Switch list style to Cards");
        style.keywords = {QStringLiteral("بطاقات"), QStringLiteral("اعمده")};
        style.command = Command::SwitchStyle;
        style.icon = icons()->icon(QStringLiteral("list"));
        commands.append(std::move(style));

        const bool locked = m_database && m_database->isLocked();
        if (locked) {
            Row unlock;
            unlock.kind = RowKind::Action;
            unlock.title = tr("Unlock vault");
            unlock.keywords = {QStringLiteral("فتح القفل")};
            unlock.command = Command::Unlock;
            unlock.icon = icons()->icon(QStringLiteral("lock-open"));
            commands.prepend(std::move(unlock));
        }
        if (!query.isEmpty()) {
            const auto score = [&query](const Row& row) {
                auto best = fuzzyScore(normalized(row.title), query);
                for (const auto& keyword : row.keywords) {
                    best = qMax(best, fuzzyScore(normalized(keyword), query));
                }
                return best;
            };
            commands.removeIf([&score](const Row& row) { return score(row) == NoMatch; });
            std::stable_sort(commands.begin(), commands.end(),
                             [&score](const Row& a, const Row& b) { return score(a) > score(b); });
            if (auto* entryNew = action("actionEntryNew"); !commandMode && !websitePaste && entryNew && entryNew->isEnabled()) {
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
            hint = tr("Unlock this vault to search its items.");
        } else if (!m_database) {
            hint = tr("Open a vault to search its items.");
        } else if (rows.isEmpty()) {
            hint = tr("No matching items or actions.");
        }
        m_hint->setText(hint);
        m_hint->setVisible(!hint.isEmpty());

        m_model->replace(std::move(rows));
        if (m_snapshot->totpTimer) {
            if (m_model->hasAnyTotpEntry()) {
                if (!m_snapshot->totpTimer->isActive()) {
                    m_snapshot->totpTimer->start();
                }
            } else {
                m_snapshot->totpTimer->stop();
            }
        }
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
        if (object == m_results->viewport()) {
            if (type == QEvent::MouseMove) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                const QPoint point = mouse->position().toPoint();
                const QModelIndex idx = m_results->indexAt(point);
                const auto* quick = hitQuickAction(m_results, idx, point);
                const int quickCap = quick ? int(quick->capability) : 0;
                if (idx != m_snapshot->hoveredIndex || quickCap != m_snapshot->hoveredQuickCap) {
                    if (m_snapshot->hoveredIndex.isValid()) {
                        m_results->viewport()->update(m_results->visualRect(m_snapshot->hoveredIndex));
                    }
                    if (idx.isValid()) {
                        m_results->viewport()->update(m_results->visualRect(idx));
                    }
                    m_snapshot->hoveredIndex = idx;
                    m_snapshot->hoveredQuickCap = quickCap;
                }
            } else if (type == QEvent::Leave) {
                if (m_snapshot->hoveredIndex.isValid()) {
                    m_results->viewport()->update(m_results->visualRect(m_snapshot->hoveredIndex));
                    m_snapshot->hoveredIndex = QPersistentModelIndex();
                    m_snapshot->hoveredQuickCap = 0;
                }
            } else if (type == QEvent::ToolTip) {
                const auto* help = static_cast<QHelpEvent*>(event);
                if (const auto* quick = hitQuickAction(m_results, m_results->indexAt(help->pos()), help->pos())) {
                    QToolTip::showText(help->globalPos(), tr(quick->label), m_results);
                    return true;
                }
            } else if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease
                       || type == QEvent::MouseButtonDblClick) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton) {
                    const auto point = mouse->position().toPoint();
                    const auto index = m_results->indexAt(point);
                    const auto* quick = hitQuickAction(m_results, index, point);
                    if (type != QEvent::MouseButtonRelease) {
                        m_pressedQuickAction = quick ? int(quick->capability) : 0;
                        m_pressedQuickIndex = quick ? index : QModelIndex();
                        return quick != nullptr;
                    }
                    if (const int pressed = std::exchange(m_pressedQuickAction, 0)) {
                        if (quick && std::exchange(m_pressedQuickIndex, QPersistentModelIndex()) == index
                            && int(quick->capability) == pressed) {
                            activateResult(index, quick->capability == PasswordCopy ? Operation::CopyPassword
                                                                                  : Operation::CopyTotp);
                        }
                        return true;
                    }
                }
            }
        }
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
            if (row.command == Command::Choose2fa) {
                m_snapshot->choosingTotpTarget = true;
                updateResults();
                return;
            }
            const auto query = m_search->text().trimmed();
            dismiss();
            clearSearchSilently();
            if (row.command == Command::Website) {
                showDatabasePage();
                NewItem::createLoginForWebsite(action("actionEntryNew"), row.prefillTitle, query);
            } else if (row.command == Command::ToggleTheme) {
                if (auto* theme = action(kpxcApp->isDarkTheme() ? "actionThemeLight" : "actionThemeDark")) {
                    theme->trigger();
                }
            } else if (row.command == Command::Zoom) {
                const int target = Settings::uiZoomPercent() == 110 ? 100 : 110;
                Settings::setUiZoomPercent(target);
                Application::applyFontSize();
            } else if (row.command == Command::Language) {
                const bool arabic = Settings::uiLocale().language() == QLocale::Arabic;
                config()->set(Config::GUI_Language, arabic ? QStringLiteral("en_US") : QStringLiteral("ar"));
                m_window->restartApp(tr("Restart Qafl to apply the new language?"));
            } else if (row.command == Command::NewItemNamed) {
                const QString title = row.prefillTitle;
                showDatabasePage();
                if (auto* entryNew = action("actionEntryNew"); entryNew && entryNew->isEnabled()) {
                    entryNew->trigger();
                    if (database && database->isEntryEditActive()) {
                        auto* titleEdit = database->findChild<QLineEdit*>(QStringLiteral("qaflEditTitle"));
                        if (!titleEdit) {
                            titleEdit = database->currentWidget()->findChild<QLineEdit*>(QStringLiteral("titleEdit"));
                        }
                        if (titleEdit) {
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
            || (operation == Operation::CopyPassword && row.entry->password().isEmpty())
            || (operation == Operation::CopyTotp && !row.entry->hasValidTotp())) {
            return;
        }
        if (m_snapshot->choosingTotpTarget) {
            if (operation != Operation::Select) {
                return;
            }
            const auto settings = m_snapshot->pastedTotp;
            dismiss();
            clearSearchSilently();
            if (row.entry->hasTotp()
                && MessageBox::question(m_window, tr("Replace 2FA code?"), tr("This item already has a 2FA code."),
                                        MessageBox::Yes | MessageBox::Cancel, MessageBox::Cancel) != MessageBox::Yes) {
                return;
            }
            if (database && database == m_tabs->currentDatabaseWidget() && !database->isLocked()
                && row.entry && !row.entry->isRecycled()) {
                row.entry->setTotp(settings);
                Motion::showToast(m_window, tr("2FA code attached"));
            }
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
        Home::hideFor(database);
        {
            const QScopedValueRollback suppress(m_suppressInput, true);
            database->endSearch();
        }
        database->groupView()->setCurrentGroup(row.entry->group());
        auto* view = database->entryView();
        Cards::resetTypeFilter(view);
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
