/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/onboarding/QaflVaultSign.h"

#include "gui/DatabaseIcons.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QPainter>

namespace Qafl
{
    namespace
    {
        constexpr int Side = 30;
        constexpr int IconSide = 18;
        constexpr int Under = 6; // the gap to the vault's name
    } // namespace

    VaultSign::VaultSign(QWidget* parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("qaflVaultSign"));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
        installThemeRefresh(this, [this] { update(); });
    }

    void VaultSign::show(const QColor& color, int icon)
    {
        m_color = color;
        m_icon = icon < databaseIcons()->count() ? icon : -1;
        setVisible(m_color.isValid() || m_icon >= 0);
        update();
    }

    QSize VaultSign::sizeHint() const
    {
        return Metrics::size(Side, Side + Under);
    }

    void VaultSign::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        // The door is dark green in every theme. A ring of white keeps any color apart from it.
        const QColor white(Qt::white);
        QColor faint = white;
        faint.setAlphaF(0.16f);
        const bool empty = m_icon < 0;
        const qreal side = Metrics::sf(empty ? 14 : Side);
        const QRectF disc((width() - side) / 2.0, (Metrics::sf(Side) - side) / 2.0, side, side);
        const qreal ring = Metrics::sf(1.5);
        painter.setPen(QPen(m_color.isValid() ? white : faint, ring));
        painter.setBrush(m_color.isValid() ? m_color : faint);
        painter.drawEllipse(disc.adjusted(ring, ring, -ring, -ring));
        if (empty) {
            return;
        }
        QPixmap picture = databaseIcons()->icon(m_icon, IconSize::Large);
        if (Settings::iconStyle() == Settings::IconStyle::Outline) {
            QPainter ink(&picture);
            ink.setCompositionMode(QPainter::CompositionMode_SourceIn);
            const bool light = m_color.isValid() && m_color.lightnessF() > 0.7f;
            ink.fillRect(picture.rect(), light ? QColor(Qt::black) : white);
        }
        const qreal icon = Metrics::sf(IconSide);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(QRectF(disc.center().x() - icon / 2.0, disc.center().y() - icon / 2.0, icon, icon),
                           picture,
                           QRectF(picture.rect()));
    }
} // namespace Qafl
