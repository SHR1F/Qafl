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

#include "gui/qafl/home/QaflHome.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QAbstractButton>
#include <QAction>
#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>
#include <QRegion>
#include <QScrollArea>
#include <QStyle>
#include <QTextLayout>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

namespace Qafl::Home
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Home)
        };

        constexpr int MaxColumnWidth = 1040;
        constexpr int RecentRowHeight = 56;
        constexpr int TileIconSize = IconTheme::ListRowTileSize;
        constexpr int FavoriteTileHeight = 64;
        constexpr int FavoriteMinWidth = 220;
        constexpr int FavoriteGap = 10;
        constexpr int RefreshDebounceMs = 150;
        constexpr int SafetyDebounceMs = 500;

        struct QuickAction
        {
            const char* command;
            const char* objectName;
            const char* label;
            const char* icon;
        };

        constexpr std::array<QuickAction, 4> QuickActions{{
            {"actionEntryNew", "qaflHomeQuickNewItem", QT_TRANSLATE_NOOP("Qafl::Home", "New item"), "entry-new"},
            {"actionPasswordGenerator", "qaflHomeQuickGenerate", QT_TRANSLATE_NOOP("Qafl::Home", "Generate password"),
             "password-generator"},
            {"actionImport", "qaflHomeQuickImport", QT_TRANSLATE_NOOP("Qafl::Home", "Import"), "document-import"},
            {"actionSettings", "qaflHomeQuickSettings", QT_TRANSLATE_NOOP("Qafl::Home", "Settings"), "configure"},
        }};

        bool hasRtl(QStringView text)
        {
            for (const QChar ch : text) {
                const auto dir = ch.direction();
                if (dir == QChar::DirR || dir == QChar::DirAL) {
                    return true;
                }
            }
            return false;
        }

        // Never resolves placeholders and never reads protected values.
        QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected)
        {
            if (!entry) {
                return {};
            }
            const auto* attributes = entry->attributes();
            return vaultProtected || attributes->isProtected(key) ? QString{} : attributes->value(key);
        }

        struct SafeEntryDisplay
        {
            QString title;
            QString username;
            QString accessibleUsername;
            QPixmap icon;
            bool hasCustomIcon = false;
            bool autoTypeAllowed = false;
        };

        SafeEntryDisplay readSafeDisplay(const Entry* entry, const QWidget* widget)
        {
            SafeEntryDisplay info;
            if (!entry) {
                return info;
            }
            const auto* database = entry->database();
            const auto* metadata = database ? database->metadata() : nullptr;
            const bool protectTitle = !metadata || metadata->protectTitle()
                                      || entry->attributes()->isProtected(EntryAttributes::TitleKey);
            const bool protectUsername = !metadata || metadata->protectUsername()
                                         || entry->attributes()->isProtected(EntryAttributes::UserNameKey);

            info.title = protectTitle ? QString{} : publicAttribute(entry, EntryAttributes::TitleKey, false);
            if (info.title.isEmpty()) {
                info.title = Text::tr("Untitled");
            }

            const QString rawUsername =
                protectUsername ? QString{} : publicAttribute(entry, EntryAttributes::UserNameKey, false);
            const bool hideUsernames = config()->get(Config::GUI_HideUsernames).toBool();
            if (!rawUsername.isEmpty()) {
                if (hideUsernames) {
                    info.username = QString(QChar(0x25cf)).repeated(6);
                } else {
                    info.username = rawUsername;
                    info.accessibleUsername = rawUsername;
                }
            }

            info.hasCustomIcon = !entry->iconUuid().isNull();
            info.icon = protectTitle
                            ? Icons::entryIconPixmap(entry, IconSize::Default)
                            : IconTheme::entryIconPixmap(entry, IconSize::Default, widget, TileIconSize);
            info.autoTypeAllowed = entry->autoTypeEnabled() && entry->groupAutoTypeEnabled();
            return info;
        }

        void drawSingleLine(QPainter* painter,
                            const QRect& rect,
                            const QString& text,
                            const QFont& font,
                            const QColor& color,
                            Qt::LayoutDirection uiDirection,
                            Qt::LayoutDirection textDirection)
        {
            if (rect.width() <= 0 || text.isEmpty()) {
                return;
            }
            const QString visible = QFontMetrics(font).elidedText(text, Qt::ElideRight, rect.width());
            QTextLayout layout(visible, font);
            QTextOption option;
            option.setTextDirection(textDirection);
            option.setAlignment(Qt::AlignAbsolute
                                | (uiDirection == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft));
            layout.setTextOption(option);
            layout.beginLayout();
            auto line = layout.createLine();
            if (line.isValid()) {
                line.setLineWidth(rect.width());
                painter->setPen(color);
                line.draw(painter, QPointF(rect.left(), rect.top() + (rect.height() - line.height()) / 2.0));
            }
            layout.endLayout();
        }

        class HomePushButton final : public QPushButton
        {
        public:
            using QPushButton::QPushButton;

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                QPushButton::keyPressEvent(event);
            }
        };

        void applyBgWindow(QWidget* widget)
        {
            auto palette = widget->palette();
            const QColor bg(current().bgWindow);
            palette.setColor(QPalette::All, QPalette::Window, bg);
            palette.setColor(QPalette::All, QPalette::Base, bg);
            if (widget->palette() != palette) {
                widget->setPalette(palette);
            }
        }

        DatabaseWidget* findDatabaseWidget(QWidget* widget)
        {
            for (auto* parent = widget; parent; parent = parent->parentWidget()) {
                if (auto* database = qobject_cast<DatabaseWidget*>(parent)) {
                    return database;
                }
            }
            return nullptr;
        }
    } // namespace

    // ---------------------------------------------------------------------------------------------------------------
    // Pure helpers

    QString greetingText(const QTime& time, const QString& name)
    {
        const QString trimmed = name.trimmed();
        const int hour = time.isValid() ? time.hour() : 18;
        if (hour >= 5 && hour < 12) {
            return trimmed.isEmpty() ? Text::tr("Good morning") : Text::tr("Good morning, %1").arg(trimmed);
        }
        if (hour >= 12 && hour < 18) {
            return trimmed.isEmpty() ? Text::tr("Good afternoon") : Text::tr("Good afternoon, %1").arg(trimmed);
        }
        return trimmed.isEmpty() ? Text::tr("Good evening") : Text::tr("Good evening, %1").arg(trimmed);
    }

    QList<Entry*> recentEntries(const QSharedPointer<Database>& database, int limit)
    {
        if (!database || !database->rootGroup() || limit <= 0) {
            return {};
        }
        const auto* metadata = database->metadata();
        const bool protectTitle = !metadata || metadata->protectTitle();
        struct RankedEntry
        {
            Entry* entry;
            qsizetype order;
            QDateTime access;
            QDateTime modified;
        };
        QList<RankedEntry> entries;
        const auto all = database->rootGroup()->entriesRecursive();
        entries.reserve(all.size());
        qsizetype idx = 0;
        for (auto* entry : all) {
            if (!entry || entry->isRecycled()) {
                continue;
            }
            const auto& ti = entry->timeInfo();
            entries.append({entry, idx++, ti.lastAccessTime(), ti.lastModificationTime()});
        }
        const auto cmp = [protectTitle](const RankedEntry& a, const RankedEntry& b) {
            if (a.access.isValid() != b.access.isValid()) {
                return a.access.isValid();
            }
            if (a.access != b.access) {
                return a.access > b.access;
            }
            if (a.modified != b.modified) {
                return a.modified > b.modified;
            }
            const QString aTitle = publicAttribute(a.entry, EntryAttributes::TitleKey, protectTitle);
            const QString bTitle = publicAttribute(b.entry, EntryAttributes::TitleKey, protectTitle);
            const int titleCmp = QString::localeAwareCompare(aTitle, bTitle);
            if (titleCmp != 0) {
                return titleCmp < 0;
            }
            return a.order < b.order;
        };
        const qsizetype keep = qMin<qsizetype>(entries.size(), limit);
        std::partial_sort(entries.begin(), entries.begin() + keep, entries.end(), cmp);
        QList<Entry*> result;
        result.reserve(keep);
        for (qsizetype i = 0; i < keep; ++i) {
            result.append(entries[i].entry);
        }
        return result;
    }

    QList<Entry*> favoriteEntries(const QSharedPointer<Database>& database, int limit)
    {
        if (!database || !database->rootGroup() || limit <= 0) {
            return {};
        }
        const auto* metadata = database->metadata();
        const bool protectTitle = !metadata || metadata->protectTitle();
        struct RankedFav
        {
            Entry* entry;
            qsizetype order;
            QString title;
        };
        QList<RankedFav> entries;
        qsizetype idx = 0;
        for (auto* entry : database->rootGroup()->entriesRecursive()) {
            if (!entry || entry->isRecycled() || !Layout::isFavorite(entry)) {
                continue;
            }
            entries.append({entry, idx++, publicAttribute(entry, EntryAttributes::TitleKey, protectTitle)});
        }
        const auto cmp = [](const RankedFav& a, const RankedFav& b) {
            const int titleCmp = QString::localeAwareCompare(a.title, b.title);
            if (titleCmp != 0) {
                return titleCmp < 0;
            }
            return a.order < b.order;
        };
        const qsizetype keep = qMin<qsizetype>(entries.size(), limit);
        std::partial_sort(entries.begin(), entries.begin() + keep, entries.end(), cmp);
        QList<Entry*> result;
        result.reserve(keep);
        for (qsizetype i = 0; i < keep; ++i) {
            result.append(entries[i].entry);
        }
        return result;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Local presentation widgets

    class Widget::CardFrame : public QFrame
    {
    public:
        explicit CardFrame(QWidget* parent)
            : QFrame(parent)
        {
            setFrameShape(QFrame::NoFrame);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            painter.setBrush(QColor(colors.bgSurface));
            painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0, 10.0);
        }
    };

    class Widget::GreetingHeader final : public QWidget
    {
    public:
        explicit GreetingHeader(QWidget* parent)
            : QWidget(parent)
        {
            setObjectName(QStringLiteral("qaflHomeGreetingHeader"));
            setMinimumHeight(72);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

            auto* layout = new QVBoxLayout(this);
            layout->setContentsMargins(0, 12, 0, 8);
            layout->setSpacing(4);

            m_date = new QLabel(this);
            m_date->setObjectName(QStringLiteral("qaflHomeDate"));
            m_date->setTextFormat(Qt::PlainText);
            m_date->setProperty("qaflSecondary", true);
            Type::apply(m_date, Type::caption);
            layout->addWidget(m_date, 0, Qt::AlignLeading);

            m_label = new QLabel(this);
            m_label->setObjectName(QStringLiteral("qaflHomeGreeting"));
            m_label->setTextFormat(Qt::PlainText);
            m_label->setWordWrap(true);
            m_label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            m_label->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
            Type::apply(m_label, Type::display);
            layout->addWidget(m_label, 0, Qt::AlignLeading);
        }

        void setGreeting(const QDateTime& now, const QString& name)
        {
            m_date->setText(Settings::uiLocale().toString(now.date(), Text::tr("dddd, d MMMM")));
            const auto text = greetingText(now.time(), name);
            m_label->setText(text);
            m_label->setAccessibleName(text);
            update();
        }

        QLabel* label() const
        {
            return m_label;
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            if (!isActive()) {
                return;
            }
            const QRect bounds = rect();
            if (bounds.width() < 280 || bounds.height() < 32) {
                return;
            }

            // Mashrabiya lattice L1 in the trailing greeting corner only, faded toward the content,
            // never behind text (DESIGN.md section 18: 14% light / 20% dark of accent).
            if (isHighContrast()) {
                return;
            }
            const int cornerWidth = qMin(260, bounds.width() / 2);
            const QRect cornerRect = QStyle::visualRect(
                layoutDirection(), bounds, QRect(bounds.width() - cornerWidth, 0, cornerWidth, bounds.height()));
            const QRect textExclusion = m_label->geometry().united(m_date->geometry()).adjusted(-24, -12, 24, 12);
            const QRegion clip = QRegion(cornerRect).subtracted(textExclusion);
            if (clip.isEmpty()) {
                return;
            }

            const auto colors = current();
            const qreal dpr = devicePixelRatioF();
            const bool rtl = layoutDirection() == Qt::RightToLeft;
            const bool dark = isDark();

            if (m_latticeCache.isNull() || m_latticeSize != cornerRect.size() || !qFuzzyCompare(m_latticeDpr, dpr)
                || m_latticeAccent != colors.accent || m_latticeDark != dark || m_latticeRtl != rtl) {
                m_latticeSize = cornerRect.size();
                m_latticeDpr = dpr;
                m_latticeAccent = colors.accent;
                m_latticeDark = dark;
                m_latticeRtl = rtl;

                const QSize phys(qMax(1, qRound(m_latticeSize.width() * dpr)),
                                 qMax(1, qRound(m_latticeSize.height() * dpr)));
                QPixmap baked(phys);
                baked.setDevicePixelRatio(dpr);
                baked.fill(Qt::transparent);

                const qreal opacity = dark ? 0.20 : 0.14;
                const QPointF origin = rtl ? QPointF(0.0, 0.0) : QPointF(m_latticeSize.width(), 0.0);
                const qreal radius = qMax<qreal>(m_latticeSize.width(), m_latticeSize.height() * 1.4);

                QColor accent(colors.accent);
                QRadialGradient fade(origin, radius);
                accent.setAlphaF(opacity);
                fade.setColorAt(0.0, accent);
                accent.setAlphaF(opacity * 0.45);
                fade.setColorAt(0.55, accent);
                accent.setAlphaF(0.0);
                fade.setColorAt(1.0, accent);

                QPainter cachePainter(&baked);
                cachePainter.setRenderHint(QPainter::Antialiasing);
                cachePainter.fillPath(Onboarding::latticeStrokes(m_latticeSize), fade);
                m_latticeCache = std::move(baked);
            }

            QPainter painter(this);
            painter.setClipRegion(clip);
            painter.drawPixmap(cornerRect.topLeft(), m_latticeCache);
        }

    private:
        QLabel* m_date = nullptr;
        QLabel* m_label = nullptr;
        QPixmap m_latticeCache;
        QSize m_latticeSize;
        qreal m_latticeDpr = 0.0;
        QRgb m_latticeAccent = 0;
        bool m_latticeDark = false;
        bool m_latticeRtl = false;
    };

    class Widget::StatusChip final : public QAbstractButton
    {
    public:
        enum class Tone
        {
            Ok,
            Warning,
            Info,
            Neutral,
        };

        StatusChip(const char* name, QWidget* parent)
            : QAbstractButton(parent)
        {
            setObjectName(QLatin1String(name));
            setCursor(Qt::PointingHandCursor);
            setFocusPolicy(Qt::StrongFocus);
            setAttribute(Qt::WA_Hover);
            setFixedHeight(38);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            Type::apply(this, Type::controlLabelRegular);
        }

        void setState(const QString& label, const QString& iconName, Tone tone)
        {
            m_iconName = iconName;
            m_tone = tone;
            setText(label);
            setAccessibleName(label);
            setToolTip(label);
            updateGeometry();
            update();
        }

        QSize sizeHint() const override
        {
            const int textW = QFontMetrics(Type::controlLabelRegular()).horizontalAdvance(text());
            return {12 + 16 + 8 + textW + 12, 38};
        }

        QSize minimumSizeHint() const override
        {
            return {110, 38};
        }

    protected:
        void keyPressEvent(QKeyEvent* event) override
        {
            if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                click();
                event->accept();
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

        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            const QColor bg = isDown() ? QColor(colors.accentSubtle)
                                       : (underMouse() ? QColor(colors.bgControlHover) : QColor(colors.bgSurface));
            const bool focused = hasFocus();
            const QColor border = focused ? QColor(colors.accent)
                                          : (underMouse() ? QColor(colors.borderStrong) : QColor(colors.borderSubtle));
            const qreal borderWidth = focused ? focusRingWidth() : 1;
            const qreal inset = borderWidth / 2.0;
            painter.setBrush(bg);
            painter.setPen(QPen(border, borderWidth));
            painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 8.0, 8.0);

            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            constexpr int Pad = 12;
            constexpr int IconSide = 16;
            constexpr int Gap = 8;

            QColor iconColor(colors.textSecondary);
            switch (m_tone) {
            case Tone::Ok: iconColor = QColor(colors.healthOk); break;
            case Tone::Warning: iconColor = QColor(colors.warningIcon); break;
            case Tone::Info: iconColor = QColor(colors.info); break;
            case Tone::Neutral: iconColor = QColor(colors.textSecondary); break;
            }
            if (!m_iconName.isEmpty()) {
                const QRect iconRect = visual(QRect(Pad, (height() - IconSide) / 2, IconSide, IconSide));
                const auto pm =
                    icons()->icon(m_iconName, true, iconColor).pixmap(QSize(IconSide, IconSide), devicePixelRatioF());
                painter.drawPixmap(iconRect, pm);
            }

            const QRect textRect = visual(QRect(Pad + IconSide + Gap, 0, qMax(0, width() - Pad * 2 - IconSide - Gap), height()));
            drawSingleLine(&painter,
                           textRect,
                           text(),
                           Type::controlLabelRegular(),
                           QColor(colors.textPrimary),
                           layoutDirection(),
                           layoutDirection());
        }

    private:
        QString m_iconName;
        Tone m_tone = Tone::Neutral;
    };

    class Widget::RecentRow final : public CardFrame
    {
    public:
        class ItemButton final : public QAbstractButton
        {
        public:
            explicit ItemButton(QWidget* parent)
                : QAbstractButton(parent)
            {
                setObjectName(QStringLiteral("qaflHomeRecentItem"));
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::StrongFocus);
                setAttribute(Qt::WA_Hover);
                setFixedHeight(RecentRowHeight);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            }

            void setDisplay(const SafeEntryDisplay& info)
            {
                m_title = info.title;
                m_username = info.username;
                m_icon = info.icon;
                m_hasCustomIcon = info.hasCustomIcon;
                setText(m_title);
                setToolTip(m_title);
                setAccessibleName(info.accessibleUsername.isEmpty()
                                      ? m_title
                                      : QStringLiteral("%1, %2").arg(m_title, info.accessibleUsername));
                update();
            }

            QString displayTitle() const
            {
                return m_title;
            }

            QString displayUsername() const
            {
                return m_username;
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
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

            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                const QRectF pill = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
                if (isDown() || underMouse()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(isDown() ? colors.accentSubtle : colors.bgControlHover));
                    painter.drawRoundedRect(pill, 8.0, 8.0);
                }
                if (hasFocus()) {
                    const qreal width = focusRingWidth(1.5);
                    const qreal inset = width / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), width));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(pill.adjusted(inset, inset, -inset, -inset), 8.0, 8.0);
                }

                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };
                constexpr int LeadingPad = 12;
                constexpr int TextGap = 12;
                constexpr int TrailingPad = 8;

                if (!m_icon.isNull()) {
                    const QRect iconRect = visual(QRect(LeadingPad, (height() - TileIconSize) / 2, TileIconSize, TileIconSize));
                    painter.save();
                    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
                    if (m_hasCustomIcon) {
                        QPainterPath clip;
                        clip.addRoundedRect(QRectF(iconRect), 8.0, 8.0);
                        painter.setClipPath(clip, Qt::IntersectClip);
                    }
                    painter.drawPixmap(iconRect, m_icon);
                    painter.restore();
                }

                const int textLeading = LeadingPad + TileIconSize + TextGap;
                const int textWidth = qMax(0, width() - textLeading - TrailingPad);
                const QFont titleFont = Type::listTitle();
                const QFont userFont = Type::listSecondary();
                const int titleH = QFontMetrics(titleFont).height();
                const int userH = m_username.isEmpty() ? 0 : QFontMetrics(userFont).height();
                const int top = (height() - titleH - userH) / 2;

                drawSingleLine(&painter,
                               visual(QRect(textLeading, top, textWidth, titleH)),
                               m_title,
                               titleFont,
                               QColor(colors.textPrimary),
                               layoutDirection(),
                               hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
                if (!m_username.isEmpty()) {
                    // Usernames always stay LTR even in RTL layouts.
                    drawSingleLine(&painter,
                                   visual(QRect(textLeading, top + titleH, textWidth, userH)),
                                   m_username,
                                   userFont,
                                   QColor(colors.textSecondary),
                                   layoutDirection(),
                                   Qt::LeftToRight);
                }
            }

        private:
            QString m_title;
            QString m_username;
            QPixmap m_icon;
            bool m_hasCustomIcon = false;
        };

        RecentRow(Entry* entry, bool autoTypeVisible, QWidget* parent)
            : CardFrame(parent)
            , m_entry(entry)
            , m_item(new ItemButton(this))
            , m_fill(new HomePushButton(this))
        {
            setObjectName(QStringLiteral("qaflHomeRecentRow"));
            setFixedHeight(RecentRowHeight);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

            auto* layout = new QHBoxLayout(this);
            layout->setContentsMargins(6, 0, 6, 0);
            layout->setSpacing(8);
            layout->addWidget(m_item, 1);

            m_fill->setObjectName(QStringLiteral("qaflHomeRecentFill"));
            m_fill->setProperty("qaflSecondaryButton", true);
            m_fill->setAutoDefault(false);
            m_fill->setDefault(false);
            m_fill->setFocusPolicy(Qt::StrongFocus);
            m_fill->setFixedHeight(32);
            m_fill->setIconSize({15, 15});
            m_fill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            Type::apply(m_fill, Type::controlLabelRegular);
            layout->addWidget(m_fill, 0, Qt::AlignVCenter);

            refresh(autoTypeVisible);
        }

        void refresh(bool autoTypeVisible)
        {
            const auto info = readSafeDisplay(m_entry.data(), this);
            m_item->setDisplay(info);
            const QString fillLabel = Text::tr("Fill");
            m_fill->setText(fillLabel);
            m_fill->setAccessibleName(Text::tr("Fill %1").arg(info.title));
            m_fill->setToolTip(fillLabel);
            m_fill->setIcon(icons()->icon(QStringLiteral("auto-type"), true, QColor(current().textPrimary)));
            const int minWidth = QFontMetrics(Type::controlLabelRegular()).horizontalAdvance(fillLabel) + 40;
            m_fill->setMinimumWidth(qMax(68, minWidth));
            m_fill->setVisible(autoTypeVisible);
            m_fill->setEnabled(autoTypeVisible && info.autoTypeAllowed);
        }

        Entry* entry() const
        {
            return m_entry.data();
        }

        ItemButton* itemButton() const
        {
            return m_item;
        }

        QPushButton* fillButton() const
        {
            return m_fill;
        }

    private:
        QPointer<Entry> m_entry;
        ItemButton* m_item;
        HomePushButton* m_fill;
    };

    class Widget::FavoriteTile final : public QAbstractButton
    {
    public:
        FavoriteTile(Entry* entry, QWidget* parent)
            : QAbstractButton(parent)
            , m_entry(entry)
        {
            setObjectName(QStringLiteral("qaflHomeFavoriteTile"));
            setCursor(Qt::PointingHandCursor);
            setFocusPolicy(Qt::StrongFocus);
            setAttribute(Qt::WA_Hover);
            setMinimumWidth(FavoriteMinWidth);
            setFixedHeight(FavoriteTileHeight);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            refresh();
        }

        void refresh()
        {
            const auto info = readSafeDisplay(m_entry.data(), this);
            m_title = info.title;
            m_username = info.username;
            m_icon = info.icon;
            m_hasCustomIcon = info.hasCustomIcon;
            setText(m_title);
            setToolTip(m_title);
            setAccessibleName(info.accessibleUsername.isEmpty()
                                  ? m_title
                                  : QStringLiteral("%1, %2").arg(m_title, info.accessibleUsername));
            update();
        }

        Entry* entry() const
        {
            return m_entry.data();
        }

        QSize sizeHint() const override
        {
            return {200, FavoriteTileHeight};
        }

    protected:
        void keyPressEvent(QKeyEvent* event) override
        {
            if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                click();
                event->accept();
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

        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            const QColor bg = isDown() ? QColor(colors.accentSubtle)
                                       : (underMouse() ? QColor(colors.bgControlHover) : QColor(colors.bgSurface));
            const bool focused = hasFocus();
            const QColor border = focused ? QColor(colors.accent)
                                          : (underMouse() ? QColor(colors.borderStrong) : QColor(colors.borderSubtle));
            const qreal borderWidth = focused ? focusRingWidth() : 1;
            const qreal inset = borderWidth / 2.0;
            painter.setBrush(bg);
            painter.setPen(QPen(border, borderWidth));
            painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 10.0, 10.0);

            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            constexpr int Pad = 12;
            constexpr int Gap = 10;
            constexpr int StarSide = 12;

            if (!m_icon.isNull()) {
                const QRect iconRect = visual(QRect(Pad, (height() - TileIconSize) / 2, TileIconSize, TileIconSize));
                painter.save();
                painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
                if (m_hasCustomIcon) {
                    QPainterPath clip;
                    clip.addRoundedRect(QRectF(iconRect), 8.0, 8.0);
                    painter.setClipPath(clip, Qt::IntersectClip);
                }
                painter.drawPixmap(iconRect, m_icon);
                painter.restore();
            }

            const QRect starRect = visual(QRect(width() - Pad - StarSide, 12, StarSide, StarSide));
            IconTheme::favoriteStar(true).paint(&painter, starRect);

            const int textLeading = Pad + TileIconSize + Gap;
            const int textWidth = qMax(0, width() - textLeading - Pad - StarSide - 6);
            const QFont titleFont = Type::listTitle();
            const QFont userFont = Type::listSecondary();
            const int titleH = QFontMetrics(titleFont).height();
            const int userH = m_username.isEmpty() ? 0 : QFontMetrics(userFont).height();
            const int top = (height() - titleH - userH) / 2;

            drawSingleLine(&painter,
                           visual(QRect(textLeading, top, textWidth, titleH)),
                           m_title,
                           titleFont,
                           QColor(colors.textPrimary),
                           layoutDirection(),
                           hasRtl(m_title) ? Qt::RightToLeft : Qt::LeftToRight);
            if (!m_username.isEmpty()) {
                drawSingleLine(&painter,
                               visual(QRect(textLeading, top + titleH, textWidth, userH)),
                               m_username,
                               userFont,
                               QColor(colors.textSecondary),
                               layoutDirection(),
                               Qt::LeftToRight);
            }
        }

    private:
        QPointer<Entry> m_entry;
        QString m_title;
        QString m_username;
        QPixmap m_icon;
        bool m_hasCustomIcon = false;
    };

    // ---------------------------------------------------------------------------------------------------------------
    // Home Widget

    Widget::Widget(DatabaseWidget* database, QWidget* parent)
        : QWidget(parent)
        , m_database(database)
    {
        setObjectName(QStringLiteral("qaflHomePage"));
        setAccessibleName(Text::tr("Home"));
        setAutoFillBackground(true);

        auto* rootLayout = new QVBoxLayout(this);
        rootLayout->setContentsMargins(0, 0, 0, 0);
        rootLayout->setSpacing(0);

        m_scroll = new QScrollArea(this);
        m_scroll->setObjectName(QStringLiteral("qaflHomeScroll"));
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setWidgetResizable(true);
        m_scroll->setFocusPolicy(Qt::NoFocus);

        m_body = new QWidget(m_scroll);
        m_body->setObjectName(QStringLiteral("qaflHomeBody"));
        m_body->setAutoFillBackground(true);
        m_scroll->setWidget(m_body);
        rootLayout->addWidget(m_scroll);

        auto* bodyLayout = new QHBoxLayout(m_body);
        bodyLayout->setContentsMargins(28, 20, 28, 28);
        bodyLayout->setSpacing(0);
        bodyLayout->addStretch(1);

        m_column = new QWidget(m_body);
        m_column->setObjectName(QStringLiteral("qaflHomeColumn"));
        m_column->setMaximumWidth(MaxColumnWidth);
        m_column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        bodyLayout->addWidget(m_column, 100);
        bodyLayout->addStretch(1);

        auto* col = new QVBoxLayout(m_column);
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(16);

        // 1. Greeting header with trailing-corner mashrabiya lattice L1.
        m_greetingHeader = new GreetingHeader(m_column);
        col->addWidget(m_greetingHeader);

        // 2. One-time name prompt card (stored only in QaflSettings, never in the vault).
        m_nameCard = new CardFrame(m_column);
        m_nameCard->setObjectName(QStringLiteral("qaflHomeNameCard"));
        auto* nameLayout = new QVBoxLayout(m_nameCard);
        nameLayout->setContentsMargins(20, 16, 20, 16);
        nameLayout->setSpacing(10);

        auto* nameTextCol = new QVBoxLayout;
        nameTextCol->setContentsMargins(0, 0, 0, 0);
        nameTextCol->setSpacing(2);
        m_namePrompt = new QLabel(m_nameCard);
        m_namePrompt->setObjectName(QStringLiteral("qaflHomeNamePrompt"));
        m_namePrompt->setTextFormat(Qt::PlainText);
        m_namePrompt->setWordWrap(true);
        m_namePrompt->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_namePrompt, Type::subtitle);
        m_nameHint = new QLabel(m_nameCard);
        m_nameHint->setObjectName(QStringLiteral("qaflHomeNameHint"));
        m_nameHint->setTextFormat(Qt::PlainText);
        m_nameHint->setWordWrap(true);
        m_nameHint->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_nameHint->setProperty("qaflSecondary", true);
        Type::apply(m_nameHint, Type::caption);
        nameTextCol->addWidget(m_namePrompt);
        nameTextCol->addWidget(m_nameHint);
        nameLayout->addLayout(nameTextCol);

        auto* nameInputRow = new QHBoxLayout;
        nameInputRow->setContentsMargins(0, 0, 0, 0);
        nameInputRow->setSpacing(8);
        m_nameEdit = new QLineEdit(m_nameCard);
        m_nameEdit->setObjectName(QStringLiteral("qaflHomeNameEdit"));
        m_nameEdit->setFixedHeight(34);
        m_nameEdit->setMaxLength(64);
        m_namePrompt->setBuddy(m_nameEdit);

        m_nameSave = new HomePushButton(m_nameCard);
        m_nameSave->setObjectName(QStringLiteral("qaflHomeNameSave"));
        m_nameSave->setProperty("qaflPrimaryButton", true);
        m_nameSave->setAutoDefault(false);
        m_nameSave->setDefault(false);
        m_nameSave->setFocusPolicy(Qt::StrongFocus);
        m_nameSave->setFixedHeight(34);
        m_nameSave->setEnabled(false);
        Type::apply(m_nameSave, Type::controlLabel);

        m_nameDismiss = new HomePushButton(m_nameCard);
        m_nameDismiss->setObjectName(QStringLiteral("qaflHomeNameDismiss"));
        m_nameDismiss->setProperty("qaflSecondaryButton", true);
        m_nameDismiss->setAutoDefault(false);
        m_nameDismiss->setDefault(false);
        m_nameDismiss->setFocusPolicy(Qt::StrongFocus);
        m_nameDismiss->setFixedHeight(34);
        Type::apply(m_nameDismiss, Type::controlLabelRegular);

        nameInputRow->addWidget(m_nameEdit, 1);
        nameInputRow->addWidget(m_nameSave, 0);
        nameInputRow->addWidget(m_nameDismiss, 0);
        nameLayout->addLayout(nameInputRow);
        col->addWidget(m_nameCard);

        connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& value) {
            m_nameSave->setEnabled(!value.trimmed().isEmpty());
        });
        connect(m_nameEdit, &QLineEdit::returnPressed, this, [this] {
            if (m_nameSave->isEnabled()) {
                saveName();
            }
        });
        connect(m_nameSave, &QPushButton::clicked, this, &Widget::saveName);
        connect(m_nameDismiss, &QPushButton::clicked, this, &Widget::dismissName);

        // Safety Check attention card.
        m_safetyCard = new CardFrame(m_column);
        m_safetyCard->setObjectName(QStringLiteral("qaflHomeSafetyCard"));
        auto* safetyLayout = new QHBoxLayout(m_safetyCard);
        safetyLayout->setContentsMargins(20, 16, 20, 16);
        safetyLayout->setSpacing(14);


        auto* safetyTextCol = new QVBoxLayout;
        safetyTextCol->setContentsMargins(0, 0, 0, 0);
        safetyTextCol->setSpacing(2);
        m_safetyHeading = new QLabel(m_safetyCard);
        m_safetyHeading->setObjectName(QStringLiteral("qaflHomeSafetyHeading"));
        m_safetyHeading->setTextFormat(Qt::PlainText);
        m_safetyHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_safetyHeading, Type::subtitle);
        m_safetySummary = new QLabel(m_safetyCard);
        m_safetySummary->setObjectName(QStringLiteral("qaflHomeSafetySummary"));
        m_safetySummary->setTextFormat(Qt::PlainText);
        m_safetySummary->setWordWrap(true);
        m_safetySummary->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_safetySummary->setProperty("qaflSecondary", true);
        Type::apply(m_safetySummary, Type::body);
        safetyTextCol->addWidget(m_safetyHeading);
        safetyTextCol->addWidget(m_safetySummary);
        safetyLayout->addLayout(safetyTextCol, 1);

        m_openSafetyButton = new HomePushButton(m_safetyCard);
        m_openSafetyButton->setObjectName(QStringLiteral("qaflHomeOpenSafety"));
        m_openSafetyButton->setProperty("qaflSecondaryButton", true);
        m_openSafetyButton->setAutoDefault(false);
        m_openSafetyButton->setDefault(false);
        m_openSafetyButton->setFocusPolicy(Qt::StrongFocus);
        m_openSafetyButton->setFixedHeight(34);
        Type::apply(m_openSafetyButton, Type::controlLabelRegular);
        safetyLayout->addWidget(m_openSafetyButton, 0, Qt::AlignVCenter);
        col->addWidget(m_safetyCard);
        connect(m_openSafetyButton, &QPushButton::clicked, this, &Widget::safetyCheckRequested);

        // 4. Status row of three chips.
        auto* statusRow = new QHBoxLayout;
        statusRow->setContentsMargins(0, 0, 0, 0);
        statusRow->setSpacing(10);
        m_backupChip = new StatusChip("qaflHomeChipBackup", m_column);
        m_totpChip = new StatusChip("qaflHomeChipTotp", m_column);
        m_autoLockChip = new StatusChip("qaflHomeChipAutoLock", m_column);
        for (auto* chip : {m_backupChip, m_totpChip, m_autoLockChip}) {
            statusRow->addWidget(chip, 1);
            connect(chip, &QAbstractButton::clicked, this,
                    chip == m_backupChip ? &Widget::backupSettingsRequested : &Widget::settingsRequested);
            chip->installEventFilter(this);
        }
        col->addLayout(statusRow);

        // 5. Recently used section (up to 6 rows, 56 px each).
        auto* recentSection = new QWidget(m_column);
        recentSection->setObjectName(QStringLiteral("qaflHomeRecentSection"));
        auto* recentSectionLayout = new QVBoxLayout(recentSection);
        recentSectionLayout->setContentsMargins(0, 4, 0, 0);
        recentSectionLayout->setSpacing(8);

        m_recentHeading = new QLabel(recentSection);
        m_recentHeading->setObjectName(QStringLiteral("qaflHomeRecentHeading"));
        m_recentHeading->setTextFormat(Qt::PlainText);
        m_recentHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_recentHeading, Type::subtitle);
        recentSectionLayout->addWidget(m_recentHeading);

        m_recentGridHost = new QWidget(recentSection);
        m_recentGridHost->setObjectName(QStringLiteral("qaflHomeRecentCard"));
        m_recentLayout = new QGridLayout(m_recentGridHost);
        m_recentLayout->setContentsMargins(0, 0, 0, 0);
        m_recentLayout->setSpacing(FavoriteGap);
        recentSectionLayout->addWidget(m_recentGridHost);

        m_recentEmpty = new QLabel(recentSection);
        m_recentEmpty->setObjectName(QStringLiteral("qaflHomeRecentEmpty"));
        m_recentEmpty->setTextFormat(Qt::PlainText);
        m_recentEmpty->setWordWrap(true);
        m_recentEmpty->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_recentEmpty->setProperty("qaflSecondary", true);
        Type::apply(m_recentEmpty, Type::body);
        recentSectionLayout->addWidget(m_recentEmpty);
        col->addWidget(recentSection);

        // 6. Favorites section (up to 8 compact tiles in a grid).
        auto* favoritesSection = new QWidget(m_column);
        favoritesSection->setObjectName(QStringLiteral("qaflHomeFavoritesSection"));
        auto* favoritesSectionLayout = new QVBoxLayout(favoritesSection);
        favoritesSectionLayout->setContentsMargins(0, 4, 0, 0);
        favoritesSectionLayout->setSpacing(8);

        m_favoritesHeading = new QLabel(favoritesSection);
        m_favoritesHeading->setObjectName(QStringLiteral("qaflHomeFavoritesHeading"));
        m_favoritesHeading->setTextFormat(Qt::PlainText);
        m_favoritesHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_favoritesHeading, Type::subtitle);
        favoritesSectionLayout->addWidget(m_favoritesHeading);

        m_favoritesGridHost = new QWidget(favoritesSection);
        m_favoritesGridHost->setObjectName(QStringLiteral("qaflHomeFavoritesGrid"));
        m_favoritesGrid = new QGridLayout(m_favoritesGridHost);
        m_favoritesGrid->setContentsMargins(0, 0, 0, 0);
        m_favoritesGrid->setSpacing(FavoriteGap);
        favoritesSectionLayout->addWidget(m_favoritesGridHost);

        m_favoritesEmpty = new QLabel(favoritesSection);
        m_favoritesEmpty->setObjectName(QStringLiteral("qaflHomeFavoritesEmpty"));
        m_favoritesEmpty->setTextFormat(Qt::PlainText);
        m_favoritesEmpty->setWordWrap(true);
        m_favoritesEmpty->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        m_favoritesEmpty->setProperty("qaflSecondary", true);
        Type::apply(m_favoritesEmpty, Type::body);
        favoritesSectionLayout->addWidget(m_favoritesEmpty);
        col->addWidget(favoritesSection);

        auto* quickSection = new QWidget(m_column);
        auto* quickLayout = new QVBoxLayout(quickSection);
        quickLayout->setContentsMargins(0, 4, 0, 0);
        quickLayout->setSpacing(8);
        m_quickHeading = new QLabel(quickSection);
        m_quickHeading->setObjectName(QStringLiteral("qaflHomeQuickHeading"));
        Type::apply(m_quickHeading, Type::subtitle);
        quickLayout->addWidget(m_quickHeading);
        m_quickGrid = new QGridLayout;
        m_quickGrid->setSpacing(FavoriteGap);
        quickLayout->addLayout(m_quickGrid);
        col->addWidget(quickSection);

        for (const auto& quick : QuickActions) {
            auto* tile = new QToolButton(quickSection);
            tile->setObjectName(QLatin1String(quick.objectName));
            tile->setProperty("qaflHomeQuickAction", true);
            tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            tile->setIconSize({20, 20});
            tile->setMinimumHeight(FavoriteTileHeight);
            tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            tile->setFocusPolicy(Qt::StrongFocus);
            Type::apply(tile, Type::controlLabelRegular);
            tile->installEventFilter(this);
            m_quickButtons.append(tile);

            auto* action = window()->findChild<QAction*>(QLatin1String(quick.command));
            tile->setEnabled(action && action->isEnabled());
            if (action) {
                connect(action, &QAction::changed, tile, [tile, action] { tile->setEnabled(action->isEnabled()); });
                connect(tile, &QToolButton::clicked, action, &QAction::trigger);
            }
        }
        col->addStretch(1);

        for (QWidget* w : {static_cast<QWidget*>(m_nameEdit),
                           static_cast<QWidget*>(m_nameSave),
                           static_cast<QWidget*>(m_nameDismiss),
                           static_cast<QWidget*>(m_openSafetyButton)}) {
            w->installEventFilter(this);
        }

        // Debounced refresh on database modifications (only while Home is visible).
        m_refreshTimer.setSingleShot(true);
        m_refreshTimer.setInterval(RefreshDebounceMs);
        connect(&m_refreshTimer, &QTimer::timeout, this, &Widget::refresh);

        // Deferred / 500 ms debounced Watchtower analysis (never runs synchronously on unlock).
        m_safetyTimer.setSingleShot(true);
        connect(&m_safetyTimer, &QTimer::timeout, this, &Widget::ensureSafetyAnalysis);

        if (m_database) {
            connect(m_database, &DatabaseWidget::databaseModified, this, &Widget::scheduleRefresh);
            connect(m_database, &DatabaseWidget::databaseReplaced, this, &Widget::onDatabaseReplaced);
            connect(m_database, &DatabaseWidget::databaseLocked, this, &Widget::clear);
        }
        connect(&Settings::changes(), &Settings::Changes::homeNameChanged, this, &Widget::refreshGreetingAndPrompt);
        connect(&Settings::changes(), &Settings::Changes::letterTilesChanged, this, &Widget::scheduleRefresh);
        connect(&Settings::changes(), &Settings::Changes::databaseIconsChanged, this, &Widget::scheduleRefresh);
        connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
            if (key == Config::BackupBeforeSave || key == Config::Security_LockDatabaseIdle
                || key == Config::Security_LockDatabaseIdleSeconds) {
                refreshConfigChips();
            } else if (key == Config::GUI_HideUsernames) {
                scheduleRefresh();
            }
        });

        refreshStaticText();
        refreshGreetingAndPrompt();
        refreshConfigChips();
        refreshSafetyDisplay();
        refreshTheme();
        installThemeRefresh(this, [this] { refreshTheme(); });
    }

    Widget::~Widget() = default;

    void Widget::refresh()
    {
        m_refreshTimer.stop();
        m_dirty = false;
        refreshGreetingAndPrompt();
        refreshConfigChips();
        rebuildRecentRows();
        rebuildFavoriteTiles();
    }

    void Widget::clear()
    {
        m_refreshTimer.stop();
        m_dirty = true;
        clearSafetyAnalysis();

        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
            delete row;
        }
        m_recentRows.clear();
        m_recentGridHost->hide();
        m_recentEmpty->show();

        for (auto* tile : m_favoriteTiles) {
            m_favoritesGrid->removeWidget(tile);
            delete tile;
        }
        m_favoriteTiles.clear();
        m_favoritesGridHost->hide();
        m_favoritesEmpty->show();
    }

    void Widget::collectFocusOrder(QList<QWidget*>& sequence) const
    {
        const auto addIfFocusable = [&sequence](QWidget* widget) {
            if (widget && !widget->isHidden() && widget->isEnabled()) {
                sequence.append(widget);
            }
        };
        if (!m_nameCard->isHidden()) {
            addIfFocusable(m_nameEdit);
            addIfFocusable(m_nameSave);
            addIfFocusable(m_nameDismiss);
        }
        addIfFocusable(m_openSafetyButton);
        addIfFocusable(m_backupChip);
        addIfFocusable(m_totpChip);
        addIfFocusable(m_autoLockChip);
        for (const auto* row : m_recentRows) {
            addIfFocusable(row->itemButton());
            addIfFocusable(row->fillButton());
        }
        for (auto* tile : m_favoriteTiles) {
            addIfFocusable(tile);
        }
        for (auto* tile : m_quickButtons) {
            addIfFocusable(tile);
        }
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        refreshGreetingAndPrompt();
        refreshConfigChips();
        if (m_dirty) {
            refresh();
        } else {
            relayoutRecentRows();
            relayoutFavorites();
        }
        relayoutQuickActions();
        ensureSafetyAnalysis();
    }

    void Widget::hideEvent(QHideEvent* event)
    {
        QWidget::hideEvent(event);
        m_refreshTimer.stop();
        m_safetyTimer.stop();
    }

    void Widget::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        relayoutRecentRows();
        relayoutFavorites();
        relayoutQuickActions();
    }

    void Widget::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        switch (event->type()) {
        case QEvent::StyleChange:
        case QEvent::ThemeChange:
            refreshTheme();
            break;
        case QEvent::LanguageChange:
            refreshStaticText();
            refreshGreetingAndPrompt();
            refreshConfigChips();
            refreshSafetyDisplay();
            if (!m_dirty) {
                const auto* top = window();
                const auto* autoTypeAction =
                    top ? top->findChild<QAction*>(QStringLiteral("actionEntryAutoType")) : nullptr;
                const bool autoTypeVisible = !autoTypeAction || autoTypeAction->isVisible();
                for (auto* row : m_recentRows) {
                    row->refresh(autoTypeVisible);
                }
                for (auto* tile : m_favoriteTiles) {
                    tile->refresh();
                }
            }
            break;
        case QEvent::LayoutDirectionChange:
            update();
            break;
        case QEvent::FontChange:
            relayoutQuickActions();
            break;
        default:
            break;
        }
    }

    bool Widget::eventFilter(QObject* watched, QEvent* event)
    {
        if (event->type() == QEvent::FocusIn && m_scroll) {
            if (auto* child = qobject_cast<QWidget*>(watched)) {
                m_scroll->ensureWidgetVisible(child, 16, 24);
            }
        }
        if (event->type() == QEvent::KeyPress) {
            auto* tile = qobject_cast<QToolButton*>(watched);
            const auto* key = static_cast<QKeyEvent*>(event);
            if (tile && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
                if (!key->isAutoRepeat()) {
                    tile->click();
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void Widget::scheduleRefresh()
    {
        m_dirty = true;
        if (isVisible()) {
            m_refreshTimer.start();
        }
    }

    void Widget::onDatabaseReplaced()
    {
        clearSafetyAnalysis();
        scheduleRefresh();
        if (isVisible()) {
            m_safetyTimer.start(0);
        }
    }

    void Widget::clearSafetyAnalysis()
    {
        m_safetyTimer.stop();
        if (m_analysis) {
            disconnect(m_analysis, nullptr, this, nullptr);
            m_analysis->clear();
            m_analysis.clear();
        }
        m_hasSafetyResult = false;
        m_attention = 0;
        m_upgradeSuggestions = 0;
        refreshSafetyDisplay();
    }

    void Widget::ensureSafetyAnalysis()
    {
        if (!isVisible() || !m_database || m_database->isLocked()) {
            return;
        }
        const auto database = m_database->database();
        if (!database || !database->rootGroup()) {
            clearSafetyAnalysis();
            return;
        }
        auto* analysis = Watchtower::Analysis::forDatabase(database.data());
        if (m_analysis != analysis) {
            clearSafetyAnalysis();
            m_analysis = analysis;
            connect(analysis, &Watchtower::Analysis::reportChanged, this, &Widget::applySafetyResult);
        }
        if (!analysis->latest()) {
            analysis->request();
        }
        // On a cache hit, render immediately. A cache miss remains in the checking state.
        if (analysis->latest() || m_hasSafetyResult) {
            applySafetyResult();
        }
    }

    void Widget::applySafetyResult()
    {
        const auto* report = m_analysis ? m_analysis->latest() : nullptr;
        m_hasSafetyResult = report != nullptr;
        m_attention = report ? report->uniqueAttention : 0;
        m_upgradeSuggestions = report ? report->count(Watchtower::Category::Upgrades) : 0;
        refreshSafetyDisplay();
        if (!report && isVisible() && m_database && !m_database->isLocked()) {
            m_safetyTimer.start(SafetyDebounceMs);
        } else {
            m_safetyTimer.stop();
        }
    }

    void Widget::refreshGreetingAndPrompt()
    {
        const QString name = Settings::homeUserName();
        m_greetingHeader->setGreeting(Clock::currentDateTime(), name);

        const bool showPrompt = !Settings::homeNameAsked();
        m_nameCard->setVisible(showPrompt);
        if (showPrompt && m_nameEdit->text().isEmpty() && !name.isEmpty()) {
            m_nameEdit->setText(name);
        }
    }

    void Widget::refreshStaticText()
    {
        setAccessibleName(Text::tr("Home"));
        const QString prompt = Text::tr("What should Qafl call you?");
        m_namePrompt->setText(prompt);
        m_nameHint->setText(Text::tr("Stored only on this computer, never in your vault."));
        m_nameEdit->setPlaceholderText(Text::tr("Your name"));
        m_nameEdit->setAccessibleName(prompt);

        const QString saveLabel = Text::tr("Save");
        m_nameSave->setText(saveLabel);
        m_nameSave->setAccessibleName(saveLabel);
        m_nameSave->setMinimumWidth(qMax(76, QFontMetrics(Type::controlLabel()).horizontalAdvance(saveLabel) + 32));

        const QString dismissLabel = Text::tr("Not now");
        m_nameDismiss->setText(dismissLabel);
        m_nameDismiss->setAccessibleName(dismissLabel);
        m_nameDismiss->setMinimumWidth(
            qMax(84, QFontMetrics(Type::controlLabelRegular()).horizontalAdvance(dismissLabel) + 32));

        const QString openSafety = Text::tr("Open Safety Check");
        m_openSafetyButton->setText(openSafety);
        m_openSafetyButton->setAccessibleName(openSafety);
        m_openSafetyButton->setMinimumWidth(
            qMax(136, QFontMetrics(Type::controlLabelRegular()).horizontalAdvance(openSafety) + 32));

        m_recentHeading->setText(Text::tr("Recently used"));
        m_recentEmpty->setText(Text::tr("Items you use will appear here."));
        m_favoritesHeading->setText(Text::tr("Favorites"));
        m_favoritesEmpty->setText(Text::tr("Star an item to keep it here."));
        m_quickHeading->setText(Text::tr("Quick actions"));
        for (std::size_t i = 0; i < QuickActions.size(); ++i) {
            auto* tile = m_quickButtons.at(i);
            const auto label = Text::tr(QuickActions[i].label);
            tile->setText(label);
            tile->setAccessibleName(label);
        }
        relayoutQuickActions();
    }

    void Widget::refreshConfigChips()
    {
        const bool backupsOn = config()->get(Config::BackupBeforeSave).toBool();
        m_backupChip->setState(backupsOn ? Text::tr("Backups on") : Text::tr("Backups off · Turn on"),
                               backupsOn ? QStringLiteral("dialog-ok") : QStringLiteral("dialog-warning"),
                               backupsOn ? StatusChip::Tone::Ok : StatusChip::Tone::Warning);

        const bool lockIdle = config()->get(Config::Security_LockDatabaseIdle).toBool();
        const int idleSeconds = config()->get(Config::Security_LockDatabaseIdleSeconds).toInt();
        if (lockIdle && idleSeconds > 0) {
            const int minutes = qMax(1, (idleSeconds + 30) / 60);
            m_autoLockChip->setState(Text::tr("Locks after %n minute(s)", nullptr, minutes),
                                     QStringLiteral("database-lock"),
                                     StatusChip::Tone::Ok);
        } else {
            m_autoLockChip->setState(Text::tr("Auto-lock off"),
                                     QStringLiteral("lock-open-alert"),
                                     StatusChip::Tone::Warning);
        }
    }

    void Widget::refreshSafetyDisplay()
    {
        m_safetyHeading->setText(Text::tr("Safety Check"));
        if (!m_hasSafetyResult) {
            m_safetySummary->setText(Text::tr("Checking vault on this device…"));
            m_totpChip->setState(Text::tr("Checking 2FA…"),
                                 QStringLiteral("fingerprint"),
                                 StatusChip::Tone::Neutral);
            return;
        }

        m_safetySummary->setText(Watchtower::attentionText(m_attention));

        if (m_upgradeSuggestions == 0) {
            m_totpChip->setState(Text::tr("No sign-in upgrades found"),
                                 QStringLiteral("dialog-ok"),
                                 StatusChip::Tone::Ok);
        } else {
            m_totpChip->setState(Text::tr("%n sign-in upgrade(s) available", nullptr, m_upgradeSuggestions),
                                 QStringLiteral("fingerprint"),
                                 StatusChip::Tone::Info);
        }
    }

    void Widget::rebuildRecentRows()
    {
        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
            delete row;
        }
        m_recentRows.clear();
        m_recentColumns = 0;

        const auto database = (m_database && !m_database->isLocked()) ? m_database->database() : QSharedPointer<Database>();
        const auto entries = recentEntries(database, MaxRecentItems);
        const auto* top = window();
        const auto* autoTypeAction =
            top ? top->findChild<QAction*>(QStringLiteral("actionEntryAutoType")) : nullptr;
        const bool autoTypeVisible = !autoTypeAction || autoTypeAction->isVisible();

        for (auto* entry : entries) {
            auto* row = new RecentRow(entry, autoTypeVisible, m_recentGridHost);
            row->itemButton()->installEventFilter(this);
            row->fillButton()->installEventFilter(this);
            connect(row->itemButton(), &QAbstractButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryOpenRequested(ptr.data());
                }
            });
            connect(row->fillButton(), &QPushButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryFillRequested(ptr.data());
                }
            });
            m_recentRows.append(row);
        }
        m_recentGridHost->setVisible(!m_recentRows.isEmpty());
        m_recentEmpty->setVisible(m_recentRows.isEmpty());
        relayoutRecentRows();
    }

    void Widget::relayoutRecentRows()
    {
        if (m_recentRows.isEmpty()) {
            return;
        }
        const int columns = width() - 56 >= 2 * 220 + FavoriteGap ? 2 : 1;
        if (columns == m_recentColumns) {
            return;
        }
        m_recentColumns = columns;
        for (auto* row : m_recentRows) {
            m_recentLayout->removeWidget(row);
        }
        m_recentLayout->setColumnStretch(0, 1);
        m_recentLayout->setColumnStretch(1, columns == 2 ? 1 : 0);
        for (int i = 0; i < m_recentRows.size(); ++i) {
            m_recentLayout->addWidget(m_recentRows.at(i), i / columns, i % columns);
        }
    }

    void Widget::rebuildFavoriteTiles()
    {
        for (auto* tile : m_favoriteTiles) {
            m_favoritesGrid->removeWidget(tile);
            delete tile;
        }
        m_favoriteTiles.clear();
        m_favoriteColumns = 0;

        const auto database = (m_database && !m_database->isLocked()) ? m_database->database() : QSharedPointer<Database>();
        const auto entries = favoriteEntries(database, MaxFavoriteItems);
        for (auto* entry : entries) {
            auto* tile = new FavoriteTile(entry, m_favoritesGridHost);
            tile->installEventFilter(this);
            connect(tile, &QAbstractButton::clicked, this, [this, ptr = QPointer<Entry>(entry)] {
                if (ptr) {
                    emit entryOpenRequested(ptr.data());
                }
            });
            m_favoriteTiles.append(tile);
        }

        const bool hasFavorites = !m_favoriteTiles.isEmpty();
        m_favoritesGridHost->setVisible(hasFavorites);
        m_favoritesEmpty->setVisible(!hasFavorites);
        if (hasFavorites) {
            relayoutFavorites();
        }
    }

    void Widget::relayoutFavorites()
    {
        if (m_favoriteTiles.isEmpty()) {
            return;
        }
        const int available = qMax(FavoriteMinWidth, qMin(MaxColumnWidth, width() - 56));
        const int columns = qBound(2, (available + FavoriteGap) / (FavoriteMinWidth + FavoriteGap), 4);
        if (columns == m_favoriteColumns) {
            return;
        }
        m_favoriteColumns = columns;
        for (auto* tile : m_favoriteTiles) {
            m_favoritesGrid->removeWidget(tile);
        }
        for (int col = 0; col < 4; ++col) {
            m_favoritesGrid->setColumnStretch(col, col < columns ? 1 : 0);
        }
        for (int i = 0; i < m_favoriteTiles.size(); ++i) {
            m_favoritesGrid->addWidget(m_favoriteTiles.at(i), i / columns, i % columns);
        }
    }

    void Widget::refreshTheme()
    {
        applyBgWindow(this);
        applyBgWindow(m_scroll);
        applyBgWindow(m_scroll->viewport());
        applyBgWindow(m_body);


        const auto* top = window();
        const auto* autoTypeAction =
            top ? top->findChild<QAction*>(QStringLiteral("actionEntryAutoType")) : nullptr;
        const bool autoTypeVisible = !autoTypeAction || autoTypeAction->isVisible();
        for (auto* row : m_recentRows) {
            row->refresh(autoTypeVisible);
        }
        for (auto* tile : m_favoriteTiles) {
            tile->refresh();
        }
        for (std::size_t i = 0; i < QuickActions.size(); ++i) {
            m_quickButtons.at(i)->setIcon(icons()->icon(QLatin1String(QuickActions[i].icon)));
        }
        relayoutQuickActions();
        m_greetingHeader->update();
        m_safetyCard->update();
        m_backupChip->update();
        m_totpChip->update();
        m_autoLockChip->update();
        update();
    }

    void Widget::relayoutQuickActions()
    {
        if (m_quickButtons.isEmpty()) {
            return;
        }
        int tileWidth = 0;
        for (auto* tile : m_quickButtons) {
            tileWidth = qMax(tileWidth, tile->sizeHint().width());
        }
        const int available = width() - 56;
        const int columns = available >= 4 * tileWidth + 3 * FavoriteGap ? 4
                            : available >= 2 * tileWidth + FavoriteGap ? 2 : 1;
        if (columns == m_quickColumns) {
            return;
        }
        m_quickColumns = columns;
        for (auto* tile : m_quickButtons) {
            m_quickGrid->removeWidget(tile);
        }
        for (int i = 0; i < m_quickButtons.size(); ++i) {
            m_quickGrid->setColumnStretch(i, i < columns ? 1 : 0);
            m_quickGrid->addWidget(m_quickButtons.at(i), i / columns, i % columns);
        }
    }

    void Widget::saveName()
    {
        const QString trimmed = m_nameEdit->text().trimmed();
        if (trimmed.isEmpty()) {
            return;
        }
        Settings::setHomeUserName(trimmed);
        Settings::setHomeNameAsked(true);
    }

    void Widget::dismissName()
    {
        Settings::setHomeNameAsked(true);
    }

    bool isVisibleFor(const DatabaseWidget* database)
    {
        return Shell::isHomeVisible(database);
    }

    void hideFor(DatabaseWidget* database)
    {
        Shell::hideHome(database);
    }

    void insertInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView)
    {
        if (!isActive() || !entryView) {
            return;
        }
        auto* database = findDatabaseWidget(entryView);
        if (!database || !isVisibleFor(database)) {
            return;
        }
        auto* home = database->findChild<Widget*>(QStringLiteral("qaflHomePage"));
        if (!home || !home->isVisible()) {
            return;
        }
        const int insertAt = sequence.indexOf(entryView);
        if (insertAt < 0) {
            return;
        }
        QList<QWidget*> homeControls;
        home->collectFocusOrder(homeControls);
        int pos = insertAt;
        for (QWidget* control : homeControls) {
            sequence.insert(pos++, control);
        }
    }
} // namespace Qafl::Home
