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

#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Metadata.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>
#include <QStyle>
#include <QTextLayout>
#include <QTransform>
#include <QWidget>

namespace Qafl::Home
{
    namespace detail
    {
        inline constexpr int MaxColumnWidth = 720;
        inline constexpr int TilePictureSide = 36;
        inline constexpr int TileHeight = 62;
        inline constexpr int TileLeastWidth = 176;
        inline constexpr int RefreshDebounceMs = 150;
        inline constexpr int SafetyDebounceMs = 500;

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
        };

        inline SafeEntryDisplay readSafeDisplay(const Entry* entry, const QWidget* widget, int side)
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
                            : IconTheme::entryIconPixmap(entry, IconSize::Default, widget, side);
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

    // The page itself: it carries Qafl's lattice in its far top corner, faded before it meets the words.
    class Widget::Body final : public QWidget
    {
    public:
        explicit Body(QWidget* parent)
            : QWidget(parent)
        {
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            const auto colors = current();
            QPainter painter(this);
            painter.fillRect(rect(), QColor(colors.bgSurface));
            if (!isActive() || isHighContrast() || width() < Metrics::s(360)) {
                return;
            }
            const QSize corner(qMin(Metrics::s(420), width() * 3 / 4), Metrics::s(200));
            const bool rtl = isRightToLeft();
            const qreal ratio = devicePixelRatioF();
            const QRgb accent = colors.accent;
            const bool dark = isDark();
            if (m_lattice.isNull() || m_size != corner || !qFuzzyCompare(m_ratio, ratio) || m_accent != accent
                || m_dark != dark || m_rtl != rtl) {
                m_size = corner;
                m_ratio = ratio;
                m_accent = accent;
                m_dark = dark;
                m_rtl = rtl;
                m_lattice = QPixmap(corner * ratio);
                m_lattice.setDevicePixelRatio(ratio);
                m_lattice.fill(Qt::transparent);
                // Gone before the far edges of its own picture, so it never ends in a line.
                QColor ink(accent);
                QRadialGradient fade(QPointF(0, 0), corner.height());
                ink.setAlphaF(dark ? 0.24F : 0.18F);
                fade.setColorAt(0.0, ink);
                ink.setAlphaF(dark ? 0.12F : 0.09F);
                fade.setColorAt(0.5, ink);
                ink.setAlphaF(0.0F);
                fade.setColorAt(1.0, ink);
                QBrush brush(fade);
                brush.setTransform(QTransform::fromScale(qreal(corner.width()) / corner.height(), 1.0)
                                   * QTransform::fromTranslate(rtl ? 0 : corner.width(), 0));
                QPainter baking(&m_lattice);
                baking.setRenderHint(QPainter::Antialiasing);
                baking.fillPath(Onboarding::latticeStrokes(corner), brush);
            }
            painter.drawPixmap(rtl ? 0 : width() - corner.width(), 0, m_lattice);
        }

    private:
        QPixmap m_lattice;
        QSize m_size;
        qreal m_ratio = 0.0;
        QRgb m_accent = 0;
        bool m_dark = false;
        bool m_rtl = false;
    };

    // One item used lately. A click opens it; Ctrl+C, Ctrl+B and Ctrl+T copy from it without opening it.
    class Widget::Tile final : public QAbstractButton
    {
    public:
        Tile(Entry* entry, QWidget* parent)
            : QAbstractButton(parent)
            , m_entry(entry)
        {
            setObjectName(QStringLiteral("qaflHomeRecentItem"));
            setCursor(Qt::PointingHandCursor);
            setFocusPolicy(Qt::StrongFocus);
            setAttribute(Qt::WA_Hover);
            setFixedHeight(Metrics::s(TileHeight));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            refresh();
        }

        Entry* entry() const
        {
            return m_entry.data();
        }

        void refresh()
        {
            m_display = readSafeDisplay(m_entry.data(), this, Metrics::s(TilePictureSide));
            setText(m_display.title);
            setToolTip(m_display.title);
            setAccessibleName(m_display.accessibleUsername.isEmpty()
                                  ? m_display.title
                                  : QStringLiteral("%1, %2").arg(m_display.title, m_display.accessibleUsername));
            update();
        }

        QSize sizeHint() const override
        {
            return Metrics::size(TileLeastWidth, TileHeight);
        }

        QSize minimumSizeHint() const override
        {
            return Metrics::size(120, TileHeight);
        }

    protected:
        bool event(QEvent* event) override
        {
            if (event->type() == QEvent::ShortcutOverride) {
                // The window's own copy shortcuts would copy from the list instead of this tile.
                const auto* key = static_cast<QKeyEvent*>(event);
                if ((key->modifiers() & ~Qt::KeypadModifier) == Qt::ControlModifier
                    && (key->key() == Qt::Key_C || key->key() == Qt::Key_B || key->key() == Qt::Key_T)) {
                    event->accept();
                    return true;
                }
            }
            return QAbstractButton::event(event);
        }

        void keyPressEvent(QKeyEvent* event) override
        {
            const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
            if (!event->isAutoRepeat()) {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && modifiers == Qt::NoModifier) {
                    click();
                    event->accept();
                    return;
                }
                if (modifiers == Qt::ControlModifier && copy(event->key())) {
                    event->accept();
                    return;
                }
            }
            QAbstractButton::keyPressEvent(event);
        }

        void paintEvent(QPaintEvent*) override
        {
            const auto colors = current();
            QPainter painter(this);
            painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
            const qreal radius = Metrics::sf(Metrics::RadiusContainer);
            painter.setPen(isHighContrast() ? QPen(QColor(colors.borderSubtle), 1.0) : QPen(Qt::NoPen));
            painter.setBrush(QColor(isDown()       ? colors.bgControlHover
                                    : underMouse() ? colors.bgControl
                                                   : colors.bgSurfaceAlt));
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            if (Painter::shouldDrawFocusRing(this)) {
                const qreal ring = focusRingWidth();
                const qreal inset = ring / 2.0;
                painter.setPen(QPen(QColor(colors.accent), ring));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), radius, radius);
            }

            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            const int side = Metrics::s(TilePictureSide);
            const int padding = Metrics::s(Metrics::Space3);
            const QRect picture = visual({padding, (height() - side) / 2, side, side});
            if (!m_display.icon.isNull()) {
                painter.save();
                if (m_display.hasCustomIcon) {
                    QPainterPath clip;
                    clip.addRoundedRect(QRectF(picture), Metrics::sf(9), Metrics::sf(9));
                    painter.setClipPath(clip, Qt::IntersectClip);
                }
                painter.drawPixmap(picture, m_display.icon);
                painter.restore();
            }

            const int left = padding + side + padding;
            const int width = qMax(0, this->width() - left - Metrics::s(Metrics::Space2));
            const QFont titleFont = Type::listTitle();
            const QFont userFont = Type::listSecondary();
            const int titleHeight = QFontMetrics(titleFont).height();
            const int userHeight = m_display.username.isEmpty() ? 0 : QFontMetrics(userFont).height();
            const int top = (height() - titleHeight - userHeight) / 2;
            drawSingleLine(&painter,
                           visual({left, top, width, titleHeight}),
                           m_display.title,
                           titleFont,
                           QColor(colors.textPrimary),
                           layoutDirection(),
                           hasRtl(m_display.title) ? Qt::RightToLeft : Qt::LeftToRight);
            drawSingleLine(&painter,
                           visual({left, top + titleHeight, width, userHeight}),
                           m_display.username,
                           userFont,
                           QColor(colors.textSecondary),
                           layoutDirection(),
                           Qt::LeftToRight);
        }

    private:
        bool copy(int key)
        {
            const auto* entry = m_entry.data();
            if (key != Qt::Key_C && key != Qt::Key_B && key != Qt::Key_T) {
                return false;
            }
            if (!entry) {
                return true;
            }
            if (key == Qt::Key_C && !entry->password().isEmpty()) {
                Clipboard::instance()->setText(entry->resolveMultiplePlaceholders(entry->password()));
                Motion::showCopiedToast(window(), Motion::CopiedField::Password);
            } else if (key == Qt::Key_B && !entry->username().isEmpty()) {
                Clipboard::instance()->setText(entry->resolveMultiplePlaceholders(entry->username()));
                Motion::showCopiedToast(window(), Motion::CopiedField::Username);
            } else if (key == Qt::Key_T && entry->hasValidTotp()) {
                Clipboard::instance()->setText(entry->totp());
                Motion::showCopiedToast(window(), Motion::CopiedField::OneTimeCode);
            }
            return true;
        }

        QPointer<Entry> m_entry;
        SafeEntryDisplay m_display;
    };
} // namespace Qafl::Home
