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

#pragma once

#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Metadata.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QDateTime>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>
#include <QRegion>
#include <QStyle>
#include <QTextLayout>
#include <QVBoxLayout>
#include <QWidget>

#include <array>

namespace Qafl::Home
{
    namespace detail
    {
        inline constexpr int MaxColumnWidth = 1040;
        inline constexpr int RecentRowHeight = 56;
        inline constexpr int TileIconSize = IconTheme::ListRowTileSize;
        inline constexpr int FavoriteTileHeight = 64;
        inline constexpr int FavoriteMinWidth = 220;
        inline constexpr int FavoriteGap = 10;
        inline constexpr int RefreshDebounceMs = 150;
        inline constexpr int SafetyDebounceMs = 500;

        struct QuickAction
        {
            const char* command;
            const char* objectName;
            const char* label;
            const char* icon;
        };

        inline constexpr std::array<QuickAction, 4> QuickActions{{
            {"actionEntryNew", "qaflHomeQuickNewItem", QT_TRANSLATE_NOOP("Qafl::Home", "New item"), "entry-new"},
            {"actionPasswordGenerator", "qaflHomeQuickGenerate", QT_TRANSLATE_NOOP("Qafl::Home", "Generate password"),
             "password-generator"},
            {"actionImport", "qaflHomeQuickImport", QT_TRANSLATE_NOOP("Qafl::Home", "Import"), "document-import"},
            {"actionSettings", "qaflHomeQuickSettings", QT_TRANSLATE_NOOP("Qafl::Home", "Settings"), "configure"},
        }};

        inline bool hasRtl(QStringView text)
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
        inline QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected)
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

        inline SafeEntryDisplay readSafeDisplay(const Entry* entry, const QWidget* widget)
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
                info.title = QCoreApplication::translate("Qafl::Home", "Untitled");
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

        inline void drawSingleLine(QPainter* painter,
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

        inline void applyBgWindow(QWidget* widget)
        {
            auto palette = widget->palette();
            const QColor bg(current().bgWindow);
            palette.setColor(QPalette::All, QPalette::Window, bg);
            palette.setColor(QPalette::All, QPalette::Base, bg);
            if (widget->palette() != palette) {
                widget->setPalette(palette);
            }
        }

        inline DatabaseWidget* findDatabaseWidget(QWidget* widget)
        {
            for (auto* parent = widget; parent; parent = parent->parentWidget()) {
                if (auto* database = qobject_cast<DatabaseWidget*>(parent)) {
                    return database;
                }
            }
            return nullptr;
        }
    } // namespace detail

    using namespace detail;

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
            painter.drawRoundedRect(
                QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(10.0), Metrics::sf(10.0));
        }
    };

    class Widget::GreetingHeader final : public QWidget
    {
    public:
        explicit GreetingHeader(QWidget* parent)
            : QWidget(parent)
        {
            setObjectName(QStringLiteral("qaflHomeGreetingHeader"));
            setMinimumHeight(Metrics::s(72));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

            auto* layout = new QVBoxLayout(this);
            layout->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, Metrics::s(Metrics::Space2));
            layout->setSpacing(Metrics::s(Metrics::Space1));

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
            m_date->setText(Settings::uiLocale().toString(now.date(), QCoreApplication::translate("Qafl::Home", "dddd, d MMMM")));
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
            const QRect textExclusion = m_label->geometry()
                                            .united(m_date->geometry())
                                            .adjusted(Metrics::s(-24), Metrics::s(-12), Metrics::s(24), Metrics::s(12));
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
            setFixedHeight(Metrics::s(38));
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
            return {Metrics::s(12) + Metrics::s(16) + Metrics::s(8) + textW + Metrics::s(12), Metrics::s(38)};
        }

        QSize minimumSizeHint() const override
        {
            return {Metrics::s(110), Metrics::s(38)};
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
            painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                                    Metrics::sf(Metrics::RadiusContainer),
                                    Metrics::sf(Metrics::RadiusContainer));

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

            const QRect textRect =
                visual(QRect(Pad + IconSide + Gap, 0, qMax(0, width() - Pad * 2 - IconSide - Gap), height()));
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
                setFixedHeight(Metrics::s(RecentRowHeight));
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
                const QRectF pill =
                    QRectF(rect()).adjusted(Metrics::sf(2.0), Metrics::sf(2.0), Metrics::sf(-2.0), Metrics::sf(-2.0));
                if (isDown() || underMouse()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(isDown() ? colors.accentSubtle : colors.bgControlHover));
                    painter.drawRoundedRect(
                        pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
                }
                if (hasFocus()) {
                    const qreal width = focusRingWidth(1.5);
                    const qreal inset = width / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), width));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(pill.adjusted(inset, inset, -inset, -inset),
                                            Metrics::sf(Metrics::RadiusContainer),
                                            Metrics::sf(Metrics::RadiusContainer));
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
            setFixedHeight(Metrics::s(RecentRowHeight));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

            auto* layout = new QHBoxLayout(this);
            layout->setContentsMargins(Metrics::margins(6, 0));
            layout->setSpacing(Metrics::s(Metrics::Space2));
            layout->addWidget(m_item, 1);

            m_fill->setObjectName(QStringLiteral("qaflHomeRecentFill"));
            m_fill->setProperty("qaflSecondaryButton", true);
            m_fill->setAutoDefault(false);
            m_fill->setDefault(false);
            m_fill->setFocusPolicy(Qt::StrongFocus);
            m_fill->setFixedHeight(Metrics::s(32));
            m_fill->setIconSize(Metrics::size(15, 15));
            m_fill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            Type::apply(m_fill, Type::controlLabelRegular);
            layout->addWidget(m_fill, 0, Qt::AlignVCenter);

            refresh(autoTypeVisible);
        }

        void refresh(bool autoTypeVisible)
        {
            const auto info = readSafeDisplay(m_entry.data(), this);
            m_item->setDisplay(info);
            const QString fillLabel = QCoreApplication::translate("Qafl::Home", "Fill");
            m_fill->setText(fillLabel);
            m_fill->setAccessibleName(QCoreApplication::translate("Qafl::Home", "Fill %1").arg(info.title));
            m_fill->setToolTip(fillLabel);
            m_fill->setIcon(icons()->icon(QStringLiteral("auto-type"), true, QColor(current().textPrimary)));
            const int minWidth =
                QFontMetrics(Type::controlLabelRegular()).horizontalAdvance(fillLabel) + Metrics::s(40);
            m_fill->setMinimumWidth(qMax(Metrics::s(68), minWidth));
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
            setMinimumWidth(Metrics::s(FavoriteMinWidth));
            setFixedHeight(Metrics::s(FavoriteTileHeight));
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
            return {Metrics::s(200), Metrics::s(FavoriteTileHeight)};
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
            painter.drawRoundedRect(
                QRectF(rect()).adjusted(inset, inset, -inset, -inset), Metrics::sf(10.0), Metrics::sf(10.0));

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

            const QRect starRect = visual(QRect(width() - Pad - StarSide, Metrics::s(12), StarSide, StarSide));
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
} // namespace Qafl::Home
