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

#ifndef QAFL_WATCHTOWER_P_H
#define QAFL_WATCHTOWER_P_H

#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractListModel>
#include <QApplication>
#include <QPainter>
#include <QPersistentModelIndex>
#include <QStyleOptionButton>
#include <QStyledItemDelegate>

#include <array>

namespace Qafl::Watchtower
{
    namespace detail
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        struct Issue
        {
            const char* title;
            const char* description;
            const char* consequence;
            std::array<const char*, 3> steps;
        };

#define RADAR_TEXT(source) QT_TRANSLATE_NOOP("Qafl::Watchtower", source)
        constexpr std::array<Issue, CategoryCount> Issues{{
            {RADAR_TEXT("Reuse chains"),
             RADAR_TEXT("These accounts share the same password."),
             RADAR_TEXT("A leak at one site can give someone access to the other accounts in the chain."),
             {RADAR_TEXT("Pick an account in the chain."),
              RADAR_TEXT("Use Guided update to change its password."),
              RADAR_TEXT("Repeat until each account has a unique password.")}},
            {RADAR_TEXT("Weak passwords"),
             RADAR_TEXT("These passwords are easy to guess."),
             RADAR_TEXT("A guessable password can expose the account even without a data breach."),
             {RADAR_TEXT("Choose an affected account."),
              RADAR_TEXT("Generate a strong, unique replacement."),
              RADAR_TEXT("Change it at the site, then save it in the vault.")}},
            {RADAR_TEXT("Found in a breach"),
             RADAR_TEXT("The optional online check found these passwords in known breach data."),
             RADAR_TEXT("Someone may already know a password that appeared in a breach."),
             {RADAR_TEXT("Start a guided update for the affected account."),
              RADAR_TEXT("Set a unique password on the site and save it here."),
              RADAR_TEXT("Review recent sign-ins on the site.")}},
            {RADAR_TEXT("Expired"),
             RADAR_TEXT("These items have passed the expiry dates saved in the vault."),
             RADAR_TEXT("An expired credential can interrupt access to an account or service."),
             {RADAR_TEXT("Open an affected item."),
              RADAR_TEXT("Renew or replace the credential if needed."),
              RADAR_TEXT("Update the item and its expiry date.")}},
            {RADAR_TEXT("Expiring within 30 days"),
             RADAR_TEXT("These items have expiry dates within the next 30 days."),
             RADAR_TEXT("Renewing early gives you time to restore access if anything goes wrong."),
             {RADAR_TEXT("Check the upcoming expiry date."),
              RADAR_TEXT("Renew the credential before it expires."),
              RADAR_TEXT("Record the new expiry date in the vault.")}},
            {RADAR_TEXT("Sign-in upgrades"),
             RADAR_TEXT("These sites support 2FA or passkeys, or are saved with http:// instead of https://."),
             RADAR_TEXT("An additional factor or a passkey can protect access if a password is stolen."),
             {RADAR_TEXT("Open the site's security settings."),
              RADAR_TEXT("Turn on an available sign-in upgrade, or choose Use https on the item."),
              RADAR_TEXT("Save the authenticator or passkey with the login.")}},
            {RADAR_TEXT("Old passwords"),
             RADAR_TEXT("These passwords have been unchanged for more than a year."),
             RADAR_TEXT("An older password may still be known to someone who previously had access."),
             {RADAR_TEXT("Review whether the account still needs this password."),
              RADAR_TEXT("Use Guided update if you decide to replace it."),
              RADAR_TEXT("Save the replacement after the site accepts it.")}},
            {RADAR_TEXT("Ignored"),
             RADAR_TEXT("You excluded these items from reports."),
             RADAR_TEXT("Safety Check skips ignored items."),
             {RADAR_TEXT("Review an ignored item."),
              RADAR_TEXT("Choose Restore to include it again."),
              RADAR_TEXT("Check its issues in the categories above.")}},
        }};
#undef RADAR_TEXT

        inline std::size_t indexOf(Category category)
        {
            return static_cast<std::size_t>(category);
        }

        QString entryTitle(const Entry* entry, const Database& database);
        QString entryUsername(const Entry* entry, const Database& database);
        QByteArray saltedPasswordHash(const QByteArray& salt, QByteArrayView password);
        QByteArrayView passwordBytes(const QString& password);

        enum class RowAction
        {
            GuidedUpdate,
            Open,
            SecuritySettings,
            Ignore,
            Restore
        };

        inline bool canGuide(Category category)
        {
            return category == Category::Reused || category == Category::Weak || category == Category::Breached
                   || category == Category::Old;
        }

        inline QString actionText(RowAction action)
        {
            switch (action) {
            case RowAction::GuidedUpdate:
                return Text::tr("Update");
            case RowAction::Open:
                return Text::tr("Open");
            case RowAction::SecuritySettings:
                return Text::tr("Open security settings");
            case RowAction::Ignore:
                return Text::tr("Ignore");
            case RowAction::Restore:
                return Text::tr("Restore");
            }
            return {};
        }

        inline QString clusterText(int accounts)
        {
            return Text::tr("%n accounts share one password", nullptr, accounts);
        }
    } // namespace detail

    class DetailModel final : public QAbstractListModel
    {
    public:
        enum Role
        {
            TitleRole = Qt::UserRole + 1,
            UsernameRole,
            ReasonRole,
            StatusRole,
            ActionsRole,
            HeaderRole
        };

        explicit DetailModel(QObject* parent)
            : QAbstractListModel(parent)
        {
        }

        void setDetails(const Report* report, Category category, const QWeakPointer<Database>& database)
        {
            beginResetModel();
            m_items = report ? report->of(category) : QList<Item>();
            m_headers = report && category == Category::Reused ? report->reuseHeaders : QList<int>();
            m_category = category;
            m_database = database;
            endResetModel();
        }

        int rowCount(const QModelIndex& parent = {}) const override
        {
            return parent.isValid() ? 0 : static_cast<int>(m_items.size() + m_headers.size());
        }

        Item itemAt(const QModelIndex& index) const
        {
            if (!index.isValid() || index.model() != this || index.row() >= rowCount()) {
                return {};
            }
            const auto header = std::lower_bound(m_headers.cbegin(), m_headers.cend(), index.row());
            if (header != m_headers.cend() && *header == index.row()) {
                return {};
            }
            return m_items.at(index.row() - (header - m_headers.cbegin()));
        }

        Category category() const
        {
            return m_category;
        }

        Qt::ItemFlags flags(const QModelIndex& index) const override
        {
            return itemAt(index).entry ? Qt::ItemIsSelectable | Qt::ItemIsEnabled : Qt::NoItemFlags;
        }

        QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
        {
            if (!index.isValid() || index.model() != this || index.row() >= rowCount()) {
                return {};
            }
            const auto header = std::lower_bound(m_headers.cbegin(), m_headers.cend(), index.row());
            const auto& item = m_items.at(index.row() - (header - m_headers.cbegin()));
            if (header != m_headers.cend() && *header == index.row()) {
                if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole || role == TitleRole) {
                    return detail::clusterText(item.clusterSize);
                }
                return role == HeaderRole ? QVariant(true) : QVariant();
            }
            const auto database = m_database.toStrongRef();
            if (!database || !item.entry) {
                return {};
            }
            switch (role) {
            case Qt::DisplayRole:
            case Qt::AccessibleTextRole:
            case TitleRole:
                return detail::entryTitle(item.entry, *database);
            case UsernameRole:
                return detail::entryUsername(item.entry, *database);
            case ReasonRole: {
                QStringList reasons;
                if (!item.reason.isEmpty()) {
                    reasons.append(item.reason);
                }
                if (m_category == Category::Reused) {
                    reasons.append(reuseText(item.clusterSize));
                } else if (m_category == Category::Breached) {
                    reasons.append(Text::tr("Found in a breach"));
                }
                if (item.suggestTotp) {
                    reasons.append(Text::tr("No verification code saved in Qafl"));
                }
                if (item.suggestPasskey) {
                    reasons.append(Text::tr("Supports passkeys"));
                }
                return reasons.join(QStringLiteral(" · "));
            }
            case StatusRole: {
                if (m_category == Category::Ignored) {
                    return {};
                }
                if (m_category == Category::Reused) {
                    return Text::tr("Reused ×%1").arg(item.clusterSize);
                }
                const auto reason = data(index, ReasonRole).toString();
                return reason.split(QStringLiteral(" · ")).first();
            }
            case ActionsRole: {
                QStringList actions;
                for (const auto action : actionsFor(item)) {
                    actions.append(detail::actionText(action));
                }
                return actions;
            }
            case Qt::AccessibleDescriptionRole: {
                QStringList parts;
                for (const int part : {int(UsernameRole), int(ReasonRole)}) {
                    const auto text = data(index, part).toString();
                    if (!text.isEmpty()) {
                        parts.append(text);
                    }
                }
                parts.append(data(index, ActionsRole).toStringList());
                return parts.join(QStringLiteral(". "));
            }
            default:
                return {};
            }
        }

        QList<detail::RowAction> actionsFor(const Item& item) const
        {
            if (!item.entry) {
                return {};
            }
            if (m_category == Category::Ignored) {
                return {detail::RowAction::Restore};
            }
            QList<detail::RowAction> actions;
            if (detail::canGuide(m_category)) {
                actions.append(detail::RowAction::GuidedUpdate);
            }
            actions.append(detail::RowAction::Open);
            if (m_category == Category::Upgrades && !securityUrl(item).isEmpty()) {
                actions.append(detail::RowAction::SecuritySettings);
            }
            actions.append(detail::RowAction::Ignore);
            return actions;
        }

        static QUrl securityUrl(const Item& item)
        {
            const auto url = siteForWebsite(item.entry->attributes()->value(EntryAttributes::URLKey)).security;
            return url.isValid() && url.scheme() == u"https" ? url : QUrl();
        }

    private:
        using Text = detail::Text;

        QWeakPointer<Database> m_database;
        QList<Item> m_items;
        QList<int> m_headers;
        Category m_category = Category::Reused;
    };

    class DetailDelegate final : public QStyledItemDelegate
    {
    public:
        explicit DetailDelegate(QObject* parent)
            : QStyledItemDelegate(parent)
        {
        }

        QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            const bool header = index.data(DetailModel::HeaderRole).toBool();
            const int height = header ? Metrics::s(30) : Metrics::s(52);
            return {qMax(1, option.rect.width()), height};
        }

        static bool showsActions(const QStyleOptionViewItem& option)
        {
            return option.state.testFlag(QStyle::State_MouseOver) || option.state.testFlag(QStyle::State_HasFocus);
        }

        static QList<QRect> actionRects(const QRect& row, Qt::LayoutDirection direction, const QStringList& actions)
        {
            QList<QRect> rects;
            if (actions.isEmpty()) {
                return rects;
            }
            const QFontMetrics metrics(Type::controlLabelRegular());
            const int gap = Metrics::s(Metrics::Space2);
            const int pad = Metrics::s(Metrics::Space3);
            int total = 0;
            QList<int> widths;
            for (const auto& text : actions) {
                const int width = metrics.horizontalAdvance(text) + Metrics::s(Metrics::Space3);
                widths.append(width);
                total += width;
            }
            total += gap * (actions.size() - 1);
            int x = row.right() - pad - total + 1;
            const int y = row.top() + (row.height() - Metrics::s(28)) / 2;
            for (const int width : widths) {
                const QRect bounds(x, y, width, Metrics::s(28));
                rects.append(QStyle::visualRect(direction, row, bounds));
                x += width + gap;
            }
            return rects;
        }

        static int trailingReserve(const QStyleOptionViewItem& option,
                                   const QModelIndex& index,
                                   const QStringList& actions,
                                   bool forceActions = false)
        {
            if (forceActions || showsActions(option)) {
                const auto rects = actionRects(option.rect, option.direction, actions);
                if (!rects.isEmpty()) {
                    const bool rtl = option.direction == Qt::RightToLeft;
                    const int leading = rtl ? rects.last().right() : rects.first().left();
                    const int trailingEdge = rtl ? option.rect.left() : option.rect.right();
                    return rtl ? leading - trailingEdge + Metrics::s(Metrics::Space2)
                               : trailingEdge - leading + Metrics::s(Metrics::Space2);
                }
                return 0;
            }
            const auto status = index.data(DetailModel::StatusRole).toString();
            if (status.isEmpty()) {
                return Metrics::s(Metrics::Space3);
            }
            return QFontMetrics(Type::caption()).horizontalAdvance(status) + Metrics::s(Metrics::Space4);
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            painter->save();
            painter->setClipRect(option.rect);
            painter->setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            const bool header = index.data(DetailModel::HeaderRole).toBool();
            const bool selected = option.state.testFlag(QStyle::State_Selected);
            const bool hovered = option.state.testFlag(QStyle::State_MouseOver) || m_hoverIndex == index;
            const bool focused = option.state.testFlag(QStyle::State_HasFocus);
            const auto row = option.rect;

            painter->setPen(Qt::NoPen);
            if (header) {
                painter->setBrush(QColor(colors.bgSurfaceAlt));
            } else if (selected) {
                painter->setBrush(QColor(colors.accentSubtle));
            } else if (hovered) {
                painter->setBrush(QColor(colors.bgSurfaceAlt));
            } else {
                painter->setBrush(QColor(colors.bgSurface));
            }
            painter->fillRect(row, painter->brush());

            const auto drawText =
                [&](const QRect& bounds, const QString& text, const QFont& font, const QColor& color) {
                    painter->setFont(font);
                    painter->setPen(color);
                    painter->drawText(bounds,
                                      QStyle::visualAlignment(option.direction, Qt::AlignLeading | Qt::AlignVCenter)
                                          | Qt::TextSingleLine,
                                      QFontMetrics(font).elidedText(text, Qt::ElideRight, qMax(0, bounds.width())));
                };

            const auto titleFont = Type::bodyStrong();
            const auto captionFont = Type::caption();
            if (header) {
                const QRect bounds(row.left() + Metrics::s(Metrics::Space3),
                                   row.top(),
                                   qMax(0, row.width() - Metrics::s(2 * Metrics::Space3)),
                                   row.height());
                drawText(bounds,
                         index.data(DetailModel::TitleRole).toString(),
                         Type::captionStrong(),
                         QColor(colors.textSecondary));
            } else {
                const auto* model = static_cast<const DetailModel*>(index.model());
                const auto item = model ? model->itemAt(index) : Item{};
                const auto actions = index.data(DetailModel::ActionsRole).toStringList();
                const int reserve = trailingReserve(option, index, actions, hovered);
                const int tileSide = Metrics::s(32);
                const int tileX = Metrics::s(Metrics::Space3);
                const int textX = tileX + tileSide + Metrics::s(Metrics::Space2);
                const QRect tileRect = QStyle::visualRect(
                    option.direction,
                    row,
                    QRect(row.left() + tileX, row.top() + (row.height() - tileSide) / 2, tileSide, tileSide));
                if (item.entry && option.widget) {
                    const auto pixmap =
                        IconTheme::entryIconPixmap(item.entry.data(), IconSize::Default, option.widget, tileSide);
                    if (!pixmap.isNull()) {
                        painter->drawPixmap(tileRect, pixmap);
                    }
                }

                const int textWidth = qMax(0, row.width() - textX - reserve - Metrics::s(Metrics::Space3));
                const QRect textBounds = QStyle::visualRect(
                    option.direction, row, QRect(row.left() + textX, row.top(), textWidth, row.height()));
                const int titleHeight = QFontMetrics(titleFont).height();
                const int captionHeight = QFontMetrics(captionFont).height();
                const int blockTop = (row.height() - titleHeight - captionHeight) / 2;
                drawText(QRect(textBounds.left(), row.top() + blockTop, textBounds.width(), titleHeight),
                         index.data(DetailModel::TitleRole).toString(),
                         titleFont,
                         QColor(selected ? colors.accentSubtleText : colors.textPrimary));
                const auto user = index.data(DetailModel::UsernameRole).toString();
                if (!user.isEmpty()) {
                    drawText(
                        QRect(textBounds.left(), row.top() + blockTop + titleHeight, textBounds.width(), captionHeight),
                        user,
                        captionFont,
                        QColor(selected ? colors.accentSubtleText : colors.textSecondary));
                }

                if (hovered || showsActions(option)) {
                    const auto rects = actionRects(row, option.direction, actions);
                    const auto actionFont = Type::controlLabelRegular();
                    for (qsizetype i = 0; i < actions.size(); ++i) {
                        const QRect rect = rects.at(i);
                        const bool pressed = m_pressedIndex == index && m_pressedAction == i;
                        const bool activeAction = focused && i == m_action;
                        if (pressed || activeAction) {
                            painter->setPen(Qt::NoPen);
                            painter->setBrush(QColor(pressed ? colors.bgControlHover : colors.accentSubtle));
                            painter->drawRoundedRect(
                                QRectF(rect), Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
                        }
                        if (activeAction) {
                            painter->setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                            painter->setBrush(Qt::NoBrush);
                            painter->drawRoundedRect(QRectF(rect).adjusted(0.75, 0.75, -0.75, -0.75),
                                                     Metrics::sf(Metrics::RadiusControl),
                                                     Metrics::sf(Metrics::RadiusControl));
                        }
                        painter->setFont(actionFont);
                        painter->setPen(QColor(activeAction ? colors.accentSubtleText : colors.textPrimary));
                        painter->drawText(rect,
                                          Qt::AlignCenter | Qt::TextSingleLine,
                                          QFontMetrics(actionFont)
                                              .elidedText(actions.at(i),
                                                          Qt::ElideRight,
                                                          qMax(0, rect.width() - Metrics::s(Metrics::Space2))));
                    }
                } else {
                    const auto status = index.data(DetailModel::StatusRole).toString();
                    if (!status.isEmpty()) {
                        const int statusWidth = QFontMetrics(captionFont).horizontalAdvance(status);
                        const QRect statusLogical(row.left() + row.width() - Metrics::s(Metrics::Space3) - statusWidth,
                                                  row.top(),
                                                  statusWidth,
                                                  row.height());
                        const QRect statusRect = QStyle::visualRect(option.direction, row, statusLogical);
                        drawText(statusRect,
                                 status,
                                 captionFont,
                                 QColor(severityColor(model ? model->category() : Category::Reused, colors)));
                    }
                }
            }

            if (focused && !header) {
                painter->setPen(QPen(QColor(colors.accent), focusRingWidth(1.5)));
                painter->setBrush(Qt::NoBrush);
                painter->drawRoundedRect(QRectF(row).adjusted(1.0, 1.0, -1.0, -1.0),
                                         Metrics::sf(Metrics::RadiusControl),
                                         Metrics::sf(Metrics::RadiusControl));
            }
            painter->restore();

            if (index.row() + 1 < index.model()->rowCount()) {
                painter->save();
                painter->setPen(QPen(QColor(colors.borderSubtle), 1.0));
                const int y = row.bottom();
                painter->drawLine(
                    row.left() + Metrics::s(Metrics::Space3), y, row.right() - Metrics::s(Metrics::Space3), y);
                painter->restore();
            }
        }

        static QColor severityColor(Category category, const Tokens& colors)
        {
            switch (category) {
            case Category::Reused:
            case Category::Weak:
            case Category::Breached:
                return QColor(colors.danger);
            case Category::Expired:
            case Category::Expiring:
                return QColor(colors.warning);
            case Category::Upgrades:
            case Category::Old:
                return QColor(colors.info);
            case Category::Ignored:
            case Category::Count:
                return QColor(colors.textSecondary);
            }
            return QColor(colors.textSecondary);
        }

        qsizetype m_action = 0;
        QPersistentModelIndex m_pressedIndex;
        qsizetype m_pressedAction = -1;
        QPersistentModelIndex m_hoverIndex;
    };
} // namespace Qafl::Watchtower

#endif // QAFL_WATCHTOWER_P_H
