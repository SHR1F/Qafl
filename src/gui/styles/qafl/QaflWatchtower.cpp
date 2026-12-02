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

#include "QaflWatchtower.h"

#include "QaflType.h"

#include "QaflIcons.h"
#include "QaflPalette.h"

#include "core/AsyncTask.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PasswordHealth.h"
#include "gui/CategoryListWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/reports/ReportsDialog.h"
#include "gui/reports/ReportsWidgetHibp.h"

#include <QAbstractButton>
#include <QAction>
#include <QCoreApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace Qafl::Watchtower
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        constexpr int RowHeight = 44;
        constexpr int PageMargin = 28;
        constexpr int TileGap = 10;
        constexpr int MinimumTileWidth = 116;
        constexpr int TileHeight = 90;

        enum Role
        {
            SubtitleRole = Qt::UserRole + 1,
            ReasonRole,
        };

        QString categoryLabel(Category category)
        {
            switch (category) {
            case Category::Weak: return Text::tr("Weak passwords");
            case Category::Reused: return Text::tr("Reused passwords");
            case Category::Old: return Text::tr("Old passwords");
            case Category::Expiring: return Text::tr("Expiring soon");
            case Category::MissingTotp: return Text::tr("Missing 2FA");
            }
            return {};
        }

        QString categoryDescription(Category category)
        {
            switch (category) {
            case Category::Weak: return Text::tr("Passwords that are easy to guess. Replace them with stronger ones.");
            case Category::Reused: return Text::tr("The same password is used in more than one item.");
            case Category::Old: return Text::tr("Passwords that have not been changed for more than a year.");
            case Category::Expiring: return Text::tr("Items that have expired or expire within 30 days.");
            case Category::MissingTotp:
                return Text::tr("Logins with a website but no one-time code. Many sites offer two-factor sign-in.");
            }
            return {};
        }

        const char* categoryIcon(Category category)
        {
            switch (category) {
            case Category::Weak: return "lock-open-alert";
            case Category::Reused: return "entry-clone";
            case Category::Old: return "view-history";
            case Category::Expiring: return "entry-expire";
            case Category::MissingTotp: return "fingerprint";
            }
            return "health";
        }

        enum class Severity
        {
            Danger,
            Warning,
            Info,
        };

        Severity categorySeverity(Category category)
        {
            switch (category) {
            case Category::Weak: return Severity::Danger;
            case Category::Reused:
            case Category::Expiring: return Severity::Warning;
            default: return Severity::Info;
            }
        }

        // The same rule as the command palette: protected values are never shown.
        QString publicValue(const Entry* entry, const QString& key, bool vaultProtected)
        {
            const auto attributes = entry->attributes();
            return vaultProtected || attributes->isProtected(key) ? QString{} : attributes->value(key);
        }

        QString isolated(const QString& text)
        {
            return text.isEmpty() ? text : QStringLiteral("⁨%1⁩").arg(text);
        }

        QString shortDate(const QDateTime& time)
        {
            return QLocale().toString(time.date(), QLocale::ShortFormat);
        }

        QString subtitleOf(const Item& item)
        {
            const auto group = isolated(item.group);
            return item.username.isEmpty() ? group : QStringLiteral("%1 · %2").arg(isolated(item.username), group);
        }

        void drawText(QPainter* painter,
                      const QRect& rect,
                      const QString& text,
                      const QFont& font,
                      const QColor& color,
                      Qt::LayoutDirection direction,
                      bool alignEnd = false)
        {
            if (rect.width() <= 0 || text.isEmpty()) {
                return;
            }
            const auto visible = QFontMetrics(font).elidedText(text, Qt::ElideRight, rect.width());
            QTextLayout layout(visible, font);
            QTextOption option;
            option.setTextDirection(direction);
            // Left/right here are absolute; the caller already mirrored the rectangle for right-to-left.
            const bool rtl = direction == Qt::RightToLeft;
            option.setAlignment(Qt::AlignAbsolute | ((alignEnd != rtl) ? Qt::AlignRight : Qt::AlignLeft));
            layout.setTextOption(option);
            layout.beginLayout();
            auto line = layout.createLine();
            if (line.isValid()) {
                line.setLineWidth(rect.width());
                painter->setPen(color);
                line.draw(painter, QPointF(rect.left(), rect.top() + (rect.height() - line.height()) / 2));
            }
            layout.endLayout();
        }

        class RowDelegate final : public QStyledItemDelegate
        {
        public:
            using QStyledItemDelegate::QStyledItemDelegate;

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
            {
                return {0, qMax(RowHeight, QFontMetrics(Type::bodyStrong()).height()
                                              + QFontMetrics(Type::caption()).height() + 8)};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                painter->save();
                painter->setClipRect(option.rect);
                painter->setRenderHint(QPainter::Antialiasing);
                const auto colors = Qafl::current();
                const auto rect = option.rect.adjusted(2, 1, -2, -1);
                const auto visual = [&option, &rect](const QRect& logical) {
                    return QStyle::visualRect(option.direction, rect, logical);
                };

                const bool selected = option.state.testFlag(QStyle::State_Selected);
                const QColor secondary(selected ? colors.textSelectedSecondary : colors.textSecondary);
                if (selected || option.state.testFlag(QStyle::State_MouseOver)) {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(selected ? colors.accentSelected : colors.bgControlHover));
                    painter->drawRoundedRect(rect, 7, 7);
                }

                constexpr int iconSize = Qafl::IconTheme::CardTileSize;
                const QRect iconRect(rect.left() + 10, rect.center().y() - iconSize / 2, iconSize, iconSize);
                const auto pixmap = index.data(Qt::DecorationRole).value<QPixmap>();
                if (!pixmap.isNull()) {
                    const auto area = visual(iconRect);
                    const auto size = pixmap.deviceIndependentSize();
                    painter->drawPixmap(QPointF(area.center()) - QPointF(size.width(), size.height()) / 2, pixmap);
                }

                auto textRect = rect.adjusted(10 + iconSize + 10, 0, -12, 0);

                // The reason sits at the end of the row. It may take at most 45% of the text width.
                const auto reason = index.data(ReasonRole).toString();
                if (!reason.isEmpty()) {
                    const int maximum = textRect.width() * 45 / 100;
                    const auto reasonFont = Type::caption();
                    const int width = qMin(maximum, QFontMetrics(reasonFont).horizontalAdvance(reason) + 2);
                    const QRect reasonRect(textRect.right() - width + 1, rect.top(), width, rect.height());
                    drawText(painter, visual(reasonRect), reason, reasonFont, secondary, option.direction, true);
                    textRect.adjust(0, 0, -width - 16, 0);
                }

                const auto titleFont = Type::bodyStrong();
                const auto subtitleFont = Type::caption();
                const int titleHeight = QFontMetrics(titleFont).height();
                const int captionHeight = QFontMetrics(subtitleFont).height();
                const int top = textRect.top() + (textRect.height() - titleHeight - captionHeight) / 2;
                const QRect titleRect(textRect.left(), top, textRect.width(), titleHeight);
                const QRect subtitleRect(textRect.left(), titleRect.bottom() + 1, textRect.width(), captionHeight);
                drawText(painter, visual(titleRect), index.data().toString(), titleFont,
                         QColor(colors.textPrimary), option.direction);
                drawText(painter, visual(subtitleRect), index.data(SubtitleRole).toString(),
                         subtitleFont, secondary, option.direction);
                painter->restore();
            }
        };
    } // namespace

    // ---------------------------------------------------------------------------------------------------------------
    // Analysis

    Strength strengthOf(const PasswordHealth& health)
    {
        switch (health.quality()) {
        case PasswordHealth::Quality::Bad:
        case PasswordHealth::Quality::Poor: return Strength::VeryWeak;
        case PasswordHealth::Quality::Weak: return Strength::Weak;
        case PasswordHealth::Quality::Good: return Strength::Good;
        case PasswordHealth::Quality::Excellent: return Strength::Excellent;
        }
        return Strength::VeryWeak;
    }

    bool countsForReuse(const Entry* entry, const QString& password)
    {
        // Password references always start with an opening brace. Skip matching ordinary passwords.
        return !password.isEmpty() && !entry->isRecycled()
               && (!password.contains(QLatin1Char('{')) || !entry->isAttributeReference(EntryAttributes::PasswordKey));
    }

    QString reuseText(int count)
    {
        return Text::tr("Used in %n item(s)", nullptr, count);
    }

    QDateTime passwordChangedAt(const Entry* entry)
    {
        const auto current = entry->password();
        const auto& history = entry->historyItems(); // oldest to newest
        for (qsizetype i = history.size() - 1; i >= 0; --i) {
            if (history[i]->password() != current) {
                // The version after this one is the first that carries the current password.
                const auto changed = i + 1 < history.size() ? history[i + 1]->timeInfo().lastModificationTime()
                                                            : entry->timeInfo().lastModificationTime();
                return changed.isValid() ? changed : entry->timeInfo().creationTime();
            }
        }
        return entry->timeInfo().creationTime();
    }

    Report analyze(const QSharedPointer<Database>& database, const QDateTime& now)
    {
        Report report;
        if (!database || !database->rootGroup()) {
            return report;
        }
        const auto root = database->rootGroup();
        const auto metadata = database->metadata();
        const bool protectTitle = metadata->protectTitle();
        const bool protectUsername = metadata->protectUsername();

        // Password re-use, counted like HealthChecker does: every entry outside the Recycle Bin that does not
        // reference another entry's password. Excluded entries count as users too, as they do there.
        QHash<QString, int> uses;
        for (const auto entry : root->entriesRecursive()) {
            const auto password = entry->password();
            if (countsForReuse(entry, password)) {
                ++uses[password];
            }
        }

        struct Pending
        {
            Item item;
            qint64 key = 0;
            int cluster = 0;
        };
        std::array<QList<Pending>, CategoryCount> pending;
        QHash<QString, int> clusters;
        QSet<const Entry*> flagged;

        const auto add = [&](Category category,
                             const Entry* entry,
                             const Item& base,
                             const QString& reason,
                             qint64 key,
                             int cluster = 0) {
            Item item = base;
            item.reason = reason;
            pending[static_cast<size_t>(category)].append({item, key, cluster});
            flagged.insert(entry);
        };

        for (const auto group : root->groupsRecursive(true)) {
            if (group->isRecycled()) {
                continue;
            }
            const auto path = group->hierarchy().join(QStringLiteral(" / "));
            for (const auto entry : group->entries()) {
                if (entry->isRecycled() || entry->excludeFromReports()) {
                    continue;
                }

                Item base;
                base.entry = entry;
                base.title = publicValue(entry, EntryAttributes::TitleKey, protectTitle);
                if (base.title.isEmpty()) {
                    base.title = Text::tr("Untitled");
                }
                base.username = publicValue(entry, EntryAttributes::UserNameKey, protectUsername);
                base.group = path;

                // Expiry does not need a password.
                const auto& time = entry->timeInfo();
                if (time.expires() && time.expiryTime() <= now.addDays(ExpiringWithinDays)) {
                    const auto expiry = time.expiryTime();
                    add(Category::Expiring,
                        entry,
                        base,
                        expiry <= now ? Text::tr("Expired %1").arg(shortDate(expiry))
                                      : Text::tr("Expires on %1").arg(shortDate(expiry)),
                        expiry.toMSecsSinceEpoch());
                }

                const auto password = entry->password();
                if (password.isEmpty()) {
                    continue;
                }

                // Weak: the same test and threshold as the Health Check page (quality below "good").
                const PasswordHealth health(password);
                const auto strength = strengthOf(health);
                if (strength <= Strength::Weak) {
                    add(Category::Weak,
                        entry,
                        base,
                        strength == Strength::Weak ? Text::tr("Weak") : Text::tr("Very weak"),
                        health.score());
                }

                if (!entry->isAttributeReference(EntryAttributes::PasswordKey)) {
                    const int count = uses.value(password);
                    if (count > 1) {
                        if (!clusters.contains(password)) {
                            clusters.insert(password, static_cast<int>(clusters.size()));
                        }
                        add(Category::Reused, entry, base, reuseText(count), 0,
                            clusters.value(password));
                    }

                    const auto changed = passwordChangedAt(entry);
                    if (changed.isValid() && changed.addDays(OldAfterDays) < now) {
                        add(Category::Old,
                            entry,
                            base,
                            Text::tr("Not changed since %1").arg(shortDate(changed)),
                            changed.toMSecsSinceEpoch());
                    }
                }

                if (!entry->hasTotp() && !entry->attributes()->value(EntryAttributes::URLKey).trimmed().isEmpty()) {
                    add(Category::MissingTotp, entry, base, Text::tr("Site may support 2FA"), 0);
                }
            }
        }

        for (size_t i = 0; i < pending.size(); ++i) {
            auto& list = pending[i];
            std::stable_sort(list.begin(), list.end(), [](const Pending& a, const Pending& b) {
                if (a.cluster != b.cluster) {
                    return a.cluster < b.cluster;
                }
                if (a.key != b.key) {
                    return a.key < b.key;
                }
                return QString::localeAwareCompare(a.item.title, b.item.title) < 0;
            });
            for (const auto& entry : std::as_const(list)) {
                report.items[i].append(entry.item);
            }
        }
        report.attention = static_cast<int>(flagged.size());
        return report;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Widgets

    class Widget::Card : public QFrame
    {
    public:
        enum class Kind
        {
            Surface,
            Info,
        };

        Card(Kind kind, QWidget* parent)
            : QFrame(parent)
            , m_kind(kind)
        {
            setFrameShape(QFrame::NoFrame);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = Qafl::current();
            painter.setBrush(QColor(m_kind == Kind::Info ? colors.bannerInfo : colors.bgSurface));
            painter.setPen(QPen(QColor(colors.borderSubtle), 1));
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
        }

    private:
        Kind m_kind;
    };

    class Widget::Tile : public QAbstractButton
    {
    public:
        Tile(Category category, QWidget* parent)
            : QAbstractButton(parent)
            , m_category(category)
        {
            setCheckable(true);
            setAutoExclusive(true);
            setCursor(Qt::PointingHandCursor);
            setFocusPolicy(Qt::StrongFocus);
            setMinimumSize(MinimumTileWidth, TileHeight);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            setAttribute(Qt::WA_Hover);
            setObjectName(QStringLiteral("qaflWatchtowerTile%1").arg(static_cast<int>(category)));
            setCount(0);
        }

        int countRowHeight() const
        {
            return qMax(32, QFontMetrics(Type::display()).height());
        }

        Category category() const
        {
            return m_category;
        }

        int count() const
        {
            return m_count;
        }

        void setCount(int count)
        {
            m_count = count;
            const auto label = categoryLabel(m_category);
            setAccessibleName(QStringLiteral("%1: %2").arg(label).arg(count));
            setAccessibleDescription(categoryDescription(m_category));
            setToolTip(categoryDescription(m_category));
            update();
        }

        QSize sizeHint() const override
        {
            return {150, qMax(TileHeight, 28 + countRowHeight() + 2 * fontMetrics().height())};
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setRenderHint(QPainter::TextAntialiasing);
            const auto colors = Qafl::current();
            const bool zero = m_count == 0;

            QColor background(colors.bgSurface);
            QColor iconColor(colors.healthOk);
            if (!zero) {
                switch (categorySeverity(m_category)) {
                case Severity::Danger:
                    background = QColor(colors.bannerDanger);
                    iconColor = QColor(colors.danger);
                    break;
                case Severity::Warning:
                    background = QColor(colors.bannerWarning);
                    iconColor = QColor(colors.warningIcon);
                    break;
                case Severity::Info:
                    background = QColor(colors.bannerInfo);
                    iconColor = QColor(colors.info);
                    break;
                }
            }

            const bool emphasized = isChecked() || hasFocus();
            const QColor border(emphasized ? colors.accent : (underMouse() ? colors.borderStrong : colors.borderSubtle));
            painter.setBrush(background);
            painter.setPen(QPen(border, emphasized ? 2 : 1));
            const qreal inset = emphasized ? 1.0 : 0.5;
            painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 10, 10);

            const auto inner = rect().adjusted(14, 12, -14, -12);
            const auto direction = layoutDirection();
            const auto visual = [&](const QRect& logical) { return QStyle::visualRect(direction, inner, logical); };

            constexpr int iconSize = 20;
            const auto iconName = zero ? QStringLiteral("dialog-ok") : QString::fromLatin1(categoryIcon(m_category));
            const auto pixmap = icons()->icon(iconName, true, iconColor).pixmap(QSize(iconSize, iconSize), devicePixelRatioF());
            painter.drawPixmap(visual(QRect(inner.left(), inner.top(), iconSize, iconSize)).topLeft(), pixmap);

            const auto countFont = Type::display();
            const int countHeight = countRowHeight();
            const auto number = QLocale().toString(m_count);
            drawText(&painter,
                     visual(QRect(inner.left() + iconSize + 6, inner.top() - 4, inner.width() - iconSize - 6, countHeight)),
                     number,
                     countFont,
                     QColor(colors.textPrimary),
                     direction,
                     true);

            // Label: up to two lines under the icon.
            const QRect labelRect = visual(inner.adjusted(0, countHeight - 2, 0, 0));
            painter.setPen(QColor(colors.textPrimary));
            painter.setFont(Type::body());
            QTextOption option(Qt::AlignAbsolute | (direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft));
            option.setTextDirection(direction);
            option.setWrapMode(QTextOption::WordWrap);
            painter.setClipRect(labelRect);
            painter.drawText(QRectF(labelRect), categoryLabel(m_category), option);
        }

        void keyPressEvent(QKeyEvent* event) override
        {
            if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                click();
                return;
            }
            QAbstractButton::keyPressEvent(event);
        }

        void focusInEvent(QFocusEvent* event) override
        {
            QAbstractButton::focusInEvent(event);
            update();
        }

        void focusOutEvent(QFocusEvent* event) override
        {
            QAbstractButton::focusOutEvent(event);
            update();
        }

    private:
        Category m_category;
        int m_count = 0;
    };

    Widget::Widget(QWidget* parent)
        : QWidget(parent)
        , m_model(new QStandardItemModel(this))
    {
        setObjectName(QStringLiteral("qaflWatchtower"));

        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(PageMargin, 22, PageMargin, 22);
        layout->setSpacing(14);

        setAccessibleName(Text::tr("Safety check"));
        m_heading = new QLabel(Text::tr("Safety check"), this);
        m_heading->setObjectName(QStringLiteral("qaflWatchtowerHeading"));
        m_heading->setTextFormat(Qt::PlainText);
        Type::apply(m_heading, Type::title);
        layout->addWidget(m_heading);

        auto summaryRow = new QHBoxLayout;
        summaryRow->setSpacing(8);
        m_statusIcon = new QLabel(this);
        m_statusIcon->setObjectName(QStringLiteral("qaflWatchtowerStatusIcon"));
        m_statusIcon->setFixedSize(20, 20);
        m_summary = new QLabel(this);
        m_summary->setObjectName(QStringLiteral("qaflWatchtowerSummary"));
        m_summary->setTextFormat(Qt::PlainText);
        m_summary->setWordWrap(true);
        summaryRow->addWidget(m_statusIcon);
        summaryRow->addWidget(m_summary, 1);
        layout->addLayout(summaryRow);

        m_tileHost = new QWidget(this);
        m_tileHost->setObjectName(QStringLiteral("qaflWatchtowerTiles"));
        auto grid = new QGridLayout(m_tileHost);
        grid->setContentsMargins(0, 2, 0, 2);
        grid->setSpacing(TileGap);
        for (int i = 0; i < CategoryCount; ++i) {
            const auto category = static_cast<Category>(i);
            auto tile = new Tile(category, m_tileHost);
            m_tiles[static_cast<size_t>(i)] = tile;
            connect(tile, &QAbstractButton::clicked, this, [this, category] { selectCategory(category); });
        }
        layout->addWidget(m_tileHost);

        // The list of affected entries.
        m_listSection = new QWidget(this);
        m_listSection->setObjectName(QStringLiteral("qaflWatchtowerListSection"));
        auto listLayout = new QVBoxLayout(m_listSection);
        listLayout->setContentsMargins(0, 4, 0, 0);
        listLayout->setSpacing(4);
        m_listHeading = new QLabel(m_listSection);
        m_listHeading->setObjectName(QStringLiteral("qaflWatchtowerListHeading"));
        m_listHeading->setTextFormat(Qt::PlainText);
        Type::apply(m_listHeading, Type::subtitle);
        m_listDescription = new QLabel(m_listSection);
        m_listDescription->setObjectName(QStringLiteral("qaflWatchtowerListDescription"));
        m_listDescription->setTextFormat(Qt::PlainText);
        m_listDescription->setWordWrap(true);
        m_listDescription->setProperty("qaflSecondary", true);
        listLayout->addWidget(m_listHeading);
        listLayout->addWidget(m_listDescription);
        listLayout->addSpacing(4);

        auto listCard = new Card(Card::Kind::Surface, m_listSection);
        listCard->setObjectName(QStringLiteral("qaflWatchtowerListCard"));
        auto cardLayout = new QVBoxLayout(listCard);
        cardLayout->setContentsMargins(4, 4, 4, 4);
        m_list = new QListView(listCard);
        m_list->setObjectName(QStringLiteral("qaflWatchtowerList"));
        m_list->setModel(m_model);
        m_list->setItemDelegate(new RowDelegate(m_list));
        m_list->setFrameShape(QFrame::NoFrame);
        m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_list->setSelectionMode(QAbstractItemView::SingleSelection);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_list->setContextMenuPolicy(Qt::CustomContextMenu);
        m_list->setUniformItemSizes(true);
        m_list->setMouseTracking(true);
        m_list->setMinimumHeight(RowHeight * 3);
        m_list->viewport()->setAutoFillBackground(false);
        cardLayout->addWidget(m_list);
        m_empty = new QLabel(Text::tr("Nothing to fix here."), listCard);
        m_empty->setObjectName(QStringLiteral("qaflWatchtowerEmpty"));
        m_empty->setTextFormat(Qt::PlainText);
        m_empty->setAlignment(Qt::AlignCenter);
        m_empty->setProperty("qaflSecondary", true);
        cardLayout->addWidget(m_empty, 1);
        listLayout->addWidget(listCard, 1);
        layout->addWidget(m_listSection, 1);

        // Breached passwords stay opt-in: this card only explains and opens the existing page.
        m_breachCard = new Card(Card::Kind::Info, this);
        m_breachCard->setObjectName(QStringLiteral("qaflWatchtowerBreachCard"));
        auto breachLayout = new QHBoxLayout(m_breachCard);
        breachLayout->setContentsMargins(16, 14, 16, 14);
        breachLayout->setSpacing(12);
        m_breachIcon = new QLabel(m_breachCard);
        m_breachIcon->setObjectName(QStringLiteral("qaflWatchtowerBreachIcon"));
        m_breachIcon->setFixedSize(24, 24);
        auto breachText = new QVBoxLayout;
        breachText->setSpacing(2);
        auto breachHeading = new QLabel(Text::tr("Check for breached passwords"), m_breachCard);
        breachHeading->setObjectName(QStringLiteral("qaflWatchtowerBreachHeading"));
        breachHeading->setTextFormat(Qt::PlainText);
        Type::apply(breachHeading, Type::subtitle);
        auto breachBody = new QLabel(Text::tr("Compare your passwords with known data breaches. This sends a partial "
                                              "hash of each password online, so it is optional and only runs when you "
                                              "start it."),
                                     m_breachCard);
        breachBody->setObjectName(QStringLiteral("qaflWatchtowerBreachBody"));
        breachBody->setTextFormat(Qt::PlainText);
        breachBody->setWordWrap(true);
        breachText->addWidget(breachHeading);
        breachText->addWidget(breachBody);
        m_breachButton = new QPushButton(Text::tr("Open breach check"), m_breachCard);
        m_breachButton->setObjectName(QStringLiteral("qaflWatchtowerBreachButton"));
        breachLayout->addWidget(m_breachIcon, 0, Qt::AlignTop);
        breachLayout->addLayout(breachText, 1);
        breachLayout->addWidget(m_breachButton, 0, Qt::AlignVCenter);
        layout->addWidget(m_breachCard);
        // With nothing to fix there is no list; this keeps the card under the tiles instead of at the bottom.
        m_filler = new QWidget(this);
        m_filler->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        layout->addWidget(m_filler, 1);

        m_list->setAccessibleName(Text::tr("Items that need attention"));
        connect(m_breachButton, &QPushButton::clicked, this, &Widget::breachCheckRequested);
        connect(m_list, &QListView::activated, this, &Widget::activateRow);
        m_list->installEventFilter(this);
        connect(m_list, &QListView::customContextMenuRequested, this, &Widget::showContextMenu);

        relayoutTiles();
        populate();
    }

    Widget::~Widget() = default;

    void Widget::load(const QSharedPointer<Database>& database)
    {
        m_database = database;
        m_report = {};
        m_loaded = false;
        m_userSelected = false;
        populate();
        if (isVisible() && !m_queued) {
            m_queued = true;
            QTimer::singleShot(0, this, [this] {
                m_queued = false;
                if (!m_loaded && isVisible()) {
                    reload();
                }
            });
        }
    }

    void Widget::reload()
    {
        if (m_loading) {
            return;
        }
        const auto database = m_database.toStrongRef();
        Report report;
        if (database && database->rootGroup()) {
            m_loading = true;
            QPointer<Widget> self(this);
            report = AsyncTask::runAndWaitForFuture([database] { return analyze(database); });
            if (!self) {
                return;
            }
            m_loading = false;
        }
        m_report = std::move(report);
        m_loaded = true;
        populate();
    }

    bool Widget::isLoaded() const
    {
        return m_loaded;
    }

    const Report& Widget::report() const
    {
        return m_report;
    }

    Category Widget::currentCategory() const
    {
        return m_category;
    }

    void Widget::selectCategory(Category category)
    {
        m_category = category;
        m_userSelected = true;
        populate();
    }

    void Widget::populate()
    {
        for (const auto tile : m_tiles) {
            tile->setCount(m_report.count(tile->category()));
        }
        if (!m_userSelected) {
            m_category = Category::Weak;
            for (const auto tile : m_tiles) {
                if (tile->count() > 0) {
                    m_category = tile->category();
                    break;
                }
            }
        }
        // The selected tile shows which list is below. With nothing to fix there is no list, so no tile is selected.
        const bool good = m_report.attention == 0;
        for (const auto tile : m_tiles) {
            const QSignalBlocker blocker(tile);
            tile->setAutoExclusive(false);
            tile->setChecked(!good && tile->category() == m_category);
            tile->setAutoExclusive(true);
        }

        m_summary->setText(good ? Text::tr("Everything looks good")
                                : Text::tr("%n item(s) need attention", "", m_report.attention));

        // The list. Everything on a row is derived text; the entry itself is looked up by row when it is opened.
        m_model->clear();
        const auto& items = m_report.of(m_category);
        for (const auto& item : items) {
            if (!item.entry) {
                continue;
            }
            auto row = new QStandardItem;
            const auto subtitle = subtitleOf(item);
            row->setData(item.title, Qt::DisplayRole);
            row->setData(subtitle, SubtitleRole);
            row->setData(item.reason, ReasonRole);
            row->setData(QStringLiteral("%1, %2, %3").arg(item.title, item.reason, subtitle), Qt::AccessibleTextRole);
            row->setData(subtitle, Qt::ToolTipRole);
            const auto database = item.entry->database();
            const bool protectedTitle = !database || database->metadata()->protectTitle()
                                        || item.entry->attributes()->isProtected(EntryAttributes::TitleKey);
            row->setData(protectedTitle ? Icons::entryIconPixmap(item.entry, IconSize::Medium)
                                        : IconTheme::entryIconPixmap(
                                              item.entry, IconSize::Medium, this, IconTheme::CardTileSize),
                         Qt::DecorationRole);
            m_model->appendRow(row);
        }
        m_listHeading->setText(
            QStringLiteral("%1 · %2").arg(categoryLabel(m_category), QLocale().toString(m_model->rowCount())));
        m_listDescription->setText(categoryDescription(m_category));
        m_list->setVisible(m_model->rowCount() > 0);
        m_empty->setVisible(m_model->rowCount() == 0);
        m_listSection->setVisible(!good);
        m_filler->setVisible(good);
        if (m_model->rowCount() > 0) {
            // Enter works on the first row without drawing it as selected.
            m_list->selectionModel()->setCurrentIndex(m_model->index(0, 0), QItemSelectionModel::NoUpdate);
        }
        refreshIcons();
    }

    void Widget::refreshIcons()
    {
        const auto colors = Qafl::current();
        const bool good = m_report.attention == 0;
        const auto status = icons()->icon(good ? QStringLiteral("dialog-ok") : QStringLiteral("shield-alert"),
                                          true,
                                          QColor(good ? colors.healthOk : colors.warningIcon));
        m_statusIcon->setPixmap(status.pixmap(QSize(20, 20), devicePixelRatioF()));
        m_breachIcon->setPixmap(
            icons()->icon(QStringLiteral("hibp"), true, QColor(colors.info)).pixmap(QSize(24, 24), devicePixelRatioF()));
    }

    void Widget::relayoutTiles()
    {
        const int available = qMax(MinimumTileWidth, width() - 2 * PageMargin);
        const int columns = qBound(1, (available + TileGap) / (MinimumTileWidth + TileGap), CategoryCount);
        if (columns == m_tileColumns) {
            return;
        }
        m_tileColumns = columns;
        auto grid = static_cast<QGridLayout*>(m_tileHost->layout());
        for (const auto tile : m_tiles) {
            grid->removeWidget(tile);
        }
        for (int column = 0; column < CategoryCount; ++column) {
            grid->setColumnStretch(column, column < columns ? 1 : 0);
        }
        for (int i = 0; i < CategoryCount; ++i) {
            grid->addWidget(m_tiles[static_cast<size_t>(i)], i / columns, i % columns);
        }
    }

    Entry* Widget::entryAt(const QModelIndex& index) const
    {
        if (!index.isValid() || index.row() < 0) {
            return nullptr;
        }
        // Rows were added in the order of the report, skipping items whose entry is gone.
        int row = 0;
        for (const auto& item : m_report.of(m_category)) {
            if (!item.entry) {
                continue;
            }
            if (row == index.row()) {
                return item.entry;
            }
            ++row;
        }
        return nullptr;
    }

    void Widget::activateRow(const QModelIndex& index)
    {
        // Same flow as the Health Check page: the dialog opens the entry in its edit widget.
        if (const auto entry = entryAt(index)) {
            emit entryActivated(entry);
        }
    }

    void Widget::showContextMenu(const QPoint& position)
    {
        const auto index = m_list->indexAt(position);
        const auto entry = entryAt(index);
        if (!entry) {
            return;
        }
        QMenu menu(this);
        const auto edit = menu.addAction(icons()->icon(QStringLiteral("entry-edit")), Text::tr("Edit item…"));
        connect(edit, &QAction::triggered, this, [this, index] { activateRow(index); });
        // The same switch the Health Check page offers, through the same Entry setter.
        const auto exclude =
            menu.addAction(icons()->icon(QStringLiteral("reports-exclude")), Text::tr("Exclude from reports"));
        connect(exclude, &QAction::triggered, this, [this, pointer = QPointer<Entry>(entry)] {
            if (pointer) {
                pointer->setExcludeFromReports(true);
                reload();
            }
        });
        menu.exec(m_list->viewport()->mapToGlobal(position));
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        if (!m_loaded && !m_queued) {
            // Let the page appear first, as the Health Check page does.
            m_queued = true;
            QTimer::singleShot(0, this, [this] {
                m_queued = false;
                if (!m_loaded && isVisible()) {
                    reload();
                }
            });
        }
    }

    void Widget::hideEvent(QHideEvent* event)
    {
        QWidget::hideEvent(event);
        // Do not keep titles and paths around while the page is not in use. It is recomputed when shown again.
        if (!m_loading) {
            m_report = {};
            m_loaded = false;
            populate();
        }
    }

    void Widget::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        relayoutTiles();
    }

    void Widget::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
            refreshIcons();
        }
    }

    bool Widget::eventFilter(QObject* watched, QEvent* event)
    {
        // Enter opens the row. The key is consumed here: the dialog around this page would otherwise see the same
        // key press after the edit page opened and click that page's OK button.
        if (watched == m_list && event->type() == QEvent::KeyPress) {
            const auto key = static_cast<QKeyEvent*>(event);
            if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
                && !(key->modifiers() & ~Qt::KeypadModifier)) {
                if (m_list->currentIndex().isValid()) {
                    activateRow(m_list->currentIndex());
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Reports dialog and menu integration

    namespace
    {
        class Page : public IReportsPage
        {
        public:
            QString name() override
            {
                return Text::tr("Safety check");
            }

            QIcon icon() override
            {
                return icons()->icon(QStringLiteral("shield-alert"));
            }

            QWidget* createWidget() override
            {
                m_widget = new Widget;
                return m_widget;
            }

            void loadSettings(QWidget* widget, QSharedPointer<Database> database) override
            {
                static_cast<Widget*>(widget)->load(database);
            }

            void saveSettings(QWidget*) override
            {
                // nothing to do - the page is passive
            }

            QPointer<Widget> m_widget;
        };

        void selectPage(ReportsDialog* dialog, QWidget* page)
        {
            const auto stack = dialog->findChild<QStackedWidget*>(QStringLiteral("stackedWidget"));
            const auto categories = dialog->findChild<CategoryListWidget*>(QStringLiteral("categoryList"));
            if (!stack || !categories || !page) {
                return;
            }
            const int index = stack->indexOf(page);
            if (index >= 0) {
                categories->setCurrentCategory(index);
                stack->setCurrentIndex(index);
            }
        }
    } // namespace

    Widget* install(ReportsDialog* dialog)
    {
        const auto page = QSharedPointer<Page>::create();
        dialog->addPage(page);
        const auto widget = page->m_widget.data();
        // Opening an entry uses the dialog's existing flow, the same slot the Health Check page is connected to.
        QObject::connect(widget, SIGNAL(entryActivated(Entry*)), dialog, SLOT(entryActivationSignalReceived(Entry*)));
        QObject::connect(widget, &Widget::breachCheckRequested, dialog, [dialog] {
            // Only switches to the existing page. Nothing is checked until the user starts it there.
            selectPage(dialog, dialog->findChild<ReportsWidgetHibp*>());
        });
        return widget;
    }

    void showPage(ReportsDialog* dialog)
    {
        selectPage(dialog, dialog->findChild<Widget*>(QStringLiteral("qaflWatchtower")));
    }

    void installAction(MainWindow* window, DatabaseTabWidget* tabs)
    {
        auto action = new QAction(icons()->icon(QStringLiteral("shield-alert")), Text::tr("Safety check"), window);
        action->setObjectName(QStringLiteral("actionWatchtower"));
        action->setEnabled(false);
        if (auto menu = window->findChild<QMenu*>(QStringLiteral("menuFile"))) {
            if (auto before = window->findChild<QAction*>(QStringLiteral("actionReports"))) {
                menu->insertAction(before, action);
            } else {
                menu->addAction(action);
            }
        }

        const auto refresh = [action, tabs] {
            const auto current = tabs->currentDatabaseWidget();
            action->setEnabled(current && !current->isLocked() && current->database()
                               && current->database()->isInitialized());
        };
        QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseUnlocked, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, action, refresh);
        QObject::connect(tabs, &DatabaseTabWidget::databaseClosed, action, refresh);

        QObject::connect(action, &QAction::triggered, window, [tabs] {
            const auto current = tabs->currentDatabaseWidget();
            if (!isActive() || !current || current->isLocked()) {
                return;
            }
            current->switchToDatabaseReports();
            if (const auto dialog = current->findChild<ReportsDialog*>(QStringLiteral("reportsDialog"))) {
                showPage(dialog);
            }
        });
    }
} // namespace Qafl::Watchtower
