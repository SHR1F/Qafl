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
#include "gui/Clipboard.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/Icons.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QUrl>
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
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <array>

namespace Qafl::Home
{
    namespace detail
    {
        inline constexpr int MaxColumnWidth = 1040;
        inline constexpr int RecentRowHeight = 52;
        inline constexpr int AttentionRowHeight = 44;
        inline constexpr int TileIconSize = IconTheme::ListRowTileSize;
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

        class HomeLinkButton final : public QPushButton
        {
        public:
            using QPushButton::QPushButton;

            QSize sizeHint() const override
            {
                const QFontMetrics fm(font());
                return {fm.horizontalAdvance(text()) + Metrics::s(8), fm.height() + Metrics::s(8)};
            }

            QSize minimumSizeHint() const override
            {
                return sizeHint();
            }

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

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const QColor fg = !isEnabled() ? QColor(colors.textDisabled) : QColor(colors.accentSubtleText);
                painter.setFont(font());
                painter.setPen(fg);
                const QRect textRect = rect().adjusted(Metrics::s(4), 0, Metrics::s(-4), 0);
                painter.drawText(textRect,
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 text());
                if (isEnabled() && (underMouse() || hasFocus() || isDown())) {
                    const QFontMetrics fm(font());
                    const int textWidth = fm.horizontalAdvance(text());
                    const QRect logical = layoutDirection() == Qt::RightToLeft
                                              ? QRect(width() - Metrics::s(4) - textWidth,
                                                    (height() + fm.ascent()) / 2 + Metrics::s(2),
                                                    textWidth,
                                                    1)
                                              : QRect(Metrics::s(4),
                                                    (height() + fm.ascent()) / 2 + Metrics::s(2),
                                                    textWidth,
                                                    1);
                    painter.setPen(QPen(fg, 1.0));
                    painter.drawLine(logical.topLeft(), logical.topRight());
                }
                if (hasFocus()) {
                    const qreal ringWidth = focusRingWidth(1.5);
                    const qreal inset = ringWidth / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), ringWidth));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                                            Metrics::sf(Metrics::RadiusSmall),
                                            Metrics::sf(Metrics::RadiusSmall));
                }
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
            m_label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
            // The greeting takes the whole column width and wraps only when it has to. Added without
            // an alignment flag, so the layout asks it for its height at that width: with
            // Qt::AlignLeading it got its narrow word-wrap size hint, wrapped early, and the header
            // gave it one line's height, cutting both lines off (round 2 feedback, Windows 1.5.0).
            QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
            policy.setHeightForWidth(true);
            m_label->setSizePolicy(policy);
            Type::apply(m_label, Type::title);
            layout->addWidget(m_label);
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
            const QRect textExclusion = textRect(m_label)
                                            .united(textRect(m_date))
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
        // Where a label's text actually is: the labels span the column, and the lattice may fill
        // the trailing corner beside the words, never behind them.
        QRect textRect(const QLabel* label) const
        {
            const QRect area = label->geometry();
            const int widest = label->fontMetrics()
                                   .boundingRect(QRect(0, 0, area.width(), 100000),
                                                 Qt::TextWordWrap | Qt::AlignLeft,
                                                 label->text())
                                   .width();
            const int width = qMin(area.width(), widest);
            return isRightToLeft() ? QRect(area.right() - width + 1, area.top(), width, area.height())
                                   : QRect(area.left(), area.top(), width, area.height());
        }

        QLabel* m_date = nullptr;
        QLabel* m_label = nullptr;
        QPixmap m_latticeCache;
        QSize m_latticeSize;
        qreal m_latticeDpr = 0.0;
        QRgb m_latticeAccent = 0;
        bool m_latticeDark = false;
        bool m_latticeRtl = false;
    };

    class Widget::AttentionRow final : public QAbstractButton
    {
    public:
        enum class Severity
        {
            Danger,
            Warning,
            Info,
        };

        AttentionRow(const QString& iconName, Severity severity, const QString& label, QWidget* parent)
            : QAbstractButton(parent)
            , m_iconName(iconName)
            , m_severity(severity)
        {
            setObjectName(QStringLiteral("qaflHomeAttentionRow"));
            setCursor(Qt::PointingHandCursor);
            setFocusPolicy(Qt::StrongFocus);
            setAttribute(Qt::WA_Hover);
            setFixedHeight(Metrics::s(AttentionRowHeight));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            Type::apply(this, Type::body);
            setText(label);
            setAccessibleName(label);
        }

        void setShowSeparator(bool show)
        {
            m_showSeparator = show;
            update();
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
            if (m_showSeparator) {
                // A crisp 1 px rule on the row's first pixel row. An antialiased line at y = 0 straddles
                // the edge and drew at half strength, so it came and went from row to row.
                painter.fillRect(QRect(0, 0, width(), 1), QColor(colors.borderSubtle));
            }
            const QRectF pill =
                QRectF(rect()).adjusted(Metrics::sf(2.0), Metrics::sf(2.0), Metrics::sf(-2.0), Metrics::sf(-2.0));
            if (isDown() || underMouse()) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(isDown() ? colors.accentSubtle : colors.bgControlHover));
                painter.drawRoundedRect(
                    pill, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));
            }
            if (hasFocus()) {
                const qreal ringWidth = focusRingWidth(1.5);
                const qreal inset = ringWidth / 2.0;
                painter.setPen(QPen(QColor(colors.accent), ringWidth));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(pill.adjusted(inset, inset, -inset, -inset),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));
            }

            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            QColor iconColor(colors.warningIcon);
            switch (m_severity) {
            case Severity::Danger: iconColor = QColor(colors.danger); break;
            case Severity::Warning: iconColor = QColor(colors.warningIcon); break;
            case Severity::Info: iconColor = QColor(colors.info); break;
            }
            constexpr int Pad = 12;
            constexpr int IconSide = 18;
            constexpr int Gap = 10;
            if (!m_iconName.isEmpty()) {
                const QRect iconRect = visual(QRect(Pad, (height() - IconSide) / 2, IconSide, IconSide));
                const auto pm =
                    icons()->icon(m_iconName, true, iconColor).pixmap(QSize(IconSide, IconSide), devicePixelRatioF());
                painter.drawPixmap(iconRect, pm);
            }
            const QRect textRect =
                visual(QRect(Pad + IconSide + Gap, 0, qMax(0, width() - (Pad + IconSide + Gap) * 2 - 16), height()));
            drawSingleLine(&painter,
                           textRect,
                           text(),
                           Type::body(),
                           QColor(colors.textPrimary),
                           layoutDirection(),
                           layoutDirection());

            const bool rtl = layoutDirection() == Qt::RightToLeft;
            const QPointF center =
                QRectF(visual(QRect(width() - Pad - 8, (height() - 12) / 2, 8, 12))).center();
            const qreal dx = rtl ? -3.0 : 3.0;
            QPainterPath chevron;
            chevron.moveTo(center + QPointF(-dx, -4.0));
            chevron.lineTo(center + QPointF(dx, 0.0));
            chevron.lineTo(center + QPointF(-dx, 4.0));
            painter.setPen(QPen(QColor(colors.textSecondary), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(chevron);
        }

    private:
        QString m_iconName;
        Severity m_severity = Severity::Warning;
        bool m_showSeparator = false;
    };

    class Widget::EntryListRow final : public QWidget
    {
    public:
        class ItemButton final : public QAbstractButton
        {
        public:
            ItemButton(const QString& objectName, QWidget* parent)
                : QAbstractButton(parent)
            {
                setObjectName(objectName);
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

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
                const bool enter = (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
                                   && !event->isAutoRepeat();
                if (enter && modifiers == Qt::NoModifier) {
                    click();
                    event->accept();
                    return;
                }
                if (modifiers == Qt::ControlModifier && !event->isAutoRepeat()) {
                    auto* row = static_cast<EntryListRow*>(parentWidget());
                    if (row && event->key() == Qt::Key_C) {
                        row->copyPassword();
                        event->accept();
                        return;
                    }
                    if (row && event->key() == Qt::Key_B) {
                        row->copyUsername();
                        event->accept();
                        return;
                    }
                    if (row && event->key() == Qt::Key_T) {
                        row->copyTotp();
                        event->accept();
                        return;
                    }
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
                    const qreal ringWidth = focusRingWidth(1.5);
                    const qreal inset = ringWidth / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), ringWidth));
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
                    const QRect iconRect =
                        visual(QRect(LeadingPad, (height() - TileIconSize) / 2, TileIconSize, TileIconSize));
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

        class ActionButton final : public QToolButton
        {
        public:
            explicit ActionButton(QWidget* parent)
                : QToolButton(parent)
            {
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::StrongFocus);
                setAttribute(Qt::WA_Hover);
                setFixedSize(Metrics::s(28), Metrics::s(28));
                setIconSize(Metrics::size(15, 15));
                setToolButtonStyle(Qt::ToolButtonIconOnly);
                Type::apply(this, Type::controlLabelRegular);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                if (isEnabled() && (isDown() || underMouse())) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(isDown() ? colors.accentSubtle : colors.bgControlHover));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                if (hasFocus()) {
                    const qreal ringWidth = focusRingWidth(1.5);
                    const qreal inset = ringWidth / 2.0;
                    painter.setPen(QPen(QColor(colors.accent), ringWidth));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                const QRect iconRect = rect().adjusted(Metrics::s(6), Metrics::s(6), Metrics::s(-6), Metrics::s(-6));
                icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
            }
        };

        EntryListRow(Entry* entry, const char* rowName, const char* itemName, QWidget* parent)
            : QWidget(parent)
            , m_entry(entry)
            , m_item(new ItemButton(QString::fromLatin1(itemName), this))
            , m_copyUsername(new ActionButton(this))
            , m_copyPassword(new ActionButton(this))
            , m_openUrl(new ActionButton(this))
        {
            setObjectName(QLatin1String(rowName));
            setFixedHeight(Metrics::s(RecentRowHeight));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

            auto* layout = new QHBoxLayout(this);
            layout->setContentsMargins(Metrics::margins(6, 0));
            layout->setSpacing(Metrics::s(Metrics::Space1));
            layout->addWidget(m_item, 1);

            m_copyUsername->setObjectName(QStringLiteral("qaflHomeRowCopyUsername"));
            m_copyPassword->setObjectName(QStringLiteral("qaflHomeRowCopyPassword"));
            m_openUrl->setObjectName(QStringLiteral("qaflHomeRowOpenUrl"));
            layout->addWidget(m_copyUsername, 0, Qt::AlignVCenter);
            layout->addWidget(m_copyPassword, 0, Qt::AlignVCenter);
            layout->addWidget(m_openUrl, 0, Qt::AlignVCenter);
            for (auto* button : {static_cast<QWidget*>(m_item),
                                 static_cast<QWidget*>(m_copyUsername),
                                 static_cast<QWidget*>(m_copyPassword),
                                 static_cast<QWidget*>(m_openUrl)}) {
                button->installEventFilter(this);
            }
            connect(m_copyUsername, &QToolButton::clicked, this, &EntryListRow::copyUsername);
            connect(m_copyPassword, &QToolButton::clicked, this, &EntryListRow::copyPassword);
            connect(m_openUrl, &QToolButton::clicked, this, &EntryListRow::openUrl);
            refresh();
            updateActionsVisibility();
        }

        void refresh()
        {
            const auto info = readSafeDisplay(m_entry.data(), this);
            m_item->setDisplay(info);
            const auto colors = current();
            const QColor iconColor(colors.textSecondary);
            m_copyUsername->setIcon(icons()->icon(QStringLiteral("username-copy"), true, iconColor));
            m_copyPassword->setIcon(icons()->icon(QStringLiteral("password-copy"), true, iconColor));
            m_openUrl->setIcon(icons()->icon(QStringLiteral("external-link"), true, iconColor));
            const QString copyUser = QCoreApplication::translate("Qafl::Home", "Copy username");
            const QString copyPass = QCoreApplication::translate("Qafl::Home", "Copy password");
            const QString openUrl = QCoreApplication::translate("Qafl::Home", "Open URL");
            m_copyUsername->setToolTip(copyUser);
            m_copyUsername->setAccessibleName(copyUser);
            m_copyPassword->setToolTip(copyPass);
            m_copyPassword->setAccessibleName(copyPass);
            m_openUrl->setToolTip(openUrl);
            m_openUrl->setAccessibleName(openUrl);
            const bool hasUser = m_entry && !m_entry.data()->username().isEmpty();
            const bool hasPassword = m_entry && !m_entry.data()->password().isEmpty();
            const bool hasUrl = m_entry && canOpenUrl(m_entry.data()->url());
            m_copyUsername->setEnabled(hasUser);
            m_copyPassword->setEnabled(hasPassword);
            m_openUrl->setEnabled(hasUrl);
            updateActionsVisibility();
            update();
        }

        void copyUsername()
        {
            if (!m_entry || m_entry.data()->username().isEmpty()) {
                return;
            }
            Clipboard::instance()->setText(m_entry.data()->resolveMultiplePlaceholders(m_entry.data()->username()));
            showCopiedToast(Motion::CopiedField::Username);
        }

        void copyPassword()
        {
            if (!m_entry || m_entry.data()->password().isEmpty()) {
                return;
            }
            Clipboard::instance()->setText(m_entry.data()->resolveMultiplePlaceholders(m_entry.data()->password()));
            showCopiedToast(Motion::CopiedField::Password);
        }

        void copyTotp()
        {
            if (!m_entry || !m_entry.data()->hasValidTotp()) {
                return;
            }
            Clipboard::instance()->setText(m_entry.data()->totp());
            showCopiedToast(Motion::CopiedField::OneTimeCode);
        }

        void openUrl()
        {
            if (!m_entry || !canOpenUrl(m_entry.data()->url())) {
                return;
            }
            const QUrl url = QUrl::fromUserInput(m_entry.data()->resolveMultiplePlaceholders(m_entry.data()->url()));
            if (url.isValid() && !url.isEmpty()) {
                QDesktopServices::openUrl(url);
            }
        }

        void setShowSeparator(bool show)
        {
            m_showSeparator = show;
            update();
        }

        Entry* entry() const
        {
            return m_entry.data();
        }

        ItemButton* itemButton() const
        {
            return m_item;
        }

        ActionButton* copyUsernameButton() const
        {
            return m_copyUsername;
        }

        ActionButton* copyPasswordButton() const
        {
            return m_copyPassword;
        }

        ActionButton* openUrlButton() const
        {
            return m_openUrl;
        }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            const auto* widget = qobject_cast<QWidget*>(watched);
            if (widget == m_item && event->type() == QEvent::ShortcutOverride) {
                // Keep the window copy shortcuts from preempting Ctrl+C/Ctrl+B/Ctrl+T on a
                // focused row; ItemButton::keyPressEvent handles them for this entry.
                auto* key = static_cast<QKeyEvent*>(event);
                const auto modifiers = key->modifiers() & ~Qt::KeypadModifier;
                if (modifiers == Qt::ControlModifier
                    && (key->key() == Qt::Key_C || key->key() == Qt::Key_B || key->key() == Qt::Key_T)) {
                    event->accept();
                    return false;
                }
            }
            if (widget == m_item || widget == m_copyUsername || widget == m_copyPassword || widget == m_openUrl) {
                switch (event->type()) {
                case QEvent::Enter:
                    ++m_hoverCount;
                    updateActionsVisibility();
                    break;
                case QEvent::Leave:
                    m_hoverCount = qMax(0, m_hoverCount - 1);
                    updateActionsVisibility();
                    break;
                case QEvent::FocusIn:
                    ++m_focusCount;
                    updateActionsVisibility();
                    break;
                case QEvent::FocusOut:
                    m_focusCount = qMax(0, m_focusCount - 1);
                    updateActionsVisibility();
                    break;
                default:
                    break;
                }
            }
            return QWidget::eventFilter(watched, event);
        }

        void paintEvent(QPaintEvent* event) override
        {
            QWidget::paintEvent(event);
            if (m_showSeparator) {
                // Separators go above every row but the first (setShowSeparator(i > 0)), so draw on the
                // top edge. Drawing on the bottom edge put the rule under the wrong rows: none between
                // the first two, and one under the last row, against the card border.
                QPainter painter(this);
                const int inset = Metrics::s(12);
                painter.fillRect(QRect(inset, 0, qMax(0, width() - 2 * inset), 1), QColor(current().borderSubtle));
            }
        }

    private:
        static bool canOpenUrl(const QString& rawUrl)
        {
            const QString trimmed = rawUrl.trimmed().toLower();
            return !trimmed.isEmpty() && !trimmed.startsWith(QStringLiteral("cmd://"))
                   && !trimmed.startsWith(QStringLiteral("kdbx://"));
        }

        void showCopiedToast(Motion::CopiedField field)
        {
            Motion::showCopiedToast(window(), field);
        }

        void updateActionsVisibility()
        {
            const bool show = m_hoverCount > 0 || m_focusCount > 0;
            m_copyUsername->setVisible(show && m_copyUsername->isEnabled());
            m_copyPassword->setVisible(show && m_copyPassword->isEnabled());
            m_openUrl->setVisible(show && m_openUrl->isEnabled());
        }

        QPointer<Entry> m_entry;
        ItemButton* m_item;
        ActionButton* m_copyUsername;
        ActionButton* m_copyPassword;
        ActionButton* m_openUrl;
        bool m_showSeparator = false;
        int m_hoverCount = 0;
        int m_focusCount = 0;
    };

} // namespace Qafl::Home
