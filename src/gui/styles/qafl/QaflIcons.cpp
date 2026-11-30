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

#include "QaflIcons.h"

#include "QaflPalette.h"

#include <QFile>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPaintDevice>
#include <QPixmap>

// Q_INIT_RESOURCE must be used outside of any namespace.
static void initQaflIconResources()
{
    Q_INIT_RESOURCE(qaflicons);
}

namespace
{
    class BadgeIconEngine : public QIconEngine
    {
    public:
        BadgeIconEngine(QIcon base, QIcon badge)
            : m_base(std::move(base))
            , m_badge(std::move(badge))
        {
        }

        void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
        {
            m_base.paint(painter, rect, Qt::AlignCenter, mode, state);

            const qreal scale = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
            QImage img(rect.size() * scale, QImage::Format_ARGB32_Premultiplied);
            img.fill(0);
            QPainter p(&img);
            m_badge.paint(&p, img.rect(), Qt::AlignCenter, QIcon::Normal, state);
            p.setCompositionMode(QPainter::CompositionMode_SourceIn);
            const auto t = Qafl::current();
            p.fillRect(img.rect(), QColor(mode == QIcon::Disabled ? t.iconDisabled : t.warningIcon));
            p.end();
            painter->drawImage(rect, img);
        }

        QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
        {
            QImage img(size, QImage::Format_ARGB32_Premultiplied);
            img.fill(0);
            QPainter painter(&img);
            paint(&painter, QRect(QPoint(0, 0), size), mode, state);
            painter.end();
            return QPixmap::fromImage(img, Qt::NoFormatConversion);
        }

        QIconEngine* clone() const override
        {
            return new BadgeIconEngine(m_base, m_badge);
        }

    private:
        QIcon m_base;
        QIcon m_badge;
    };
} // namespace

namespace Qafl::IconTheme
{
    QString name()
    {
        static const bool registered = [] {
            initQaflIconResources();
            return true;
        }();
        Q_UNUSED(registered);
        return QStringLiteral("qafl");
    }

    QColor selectedIconColor(const QColor& upstream)
    {
        return Qafl::isActive() ? QColor(Qafl::current().textPrimary) : upstream;
    }

    QColor disabledIconColor(const QColor& upstream)
    {
        return Qafl::isActive() ? QColor(Qafl::current().iconDisabled) : upstream;
    }

    QIcon withBadge(const QIcon& icon, const QString& name)
    {
        const QString path = QStringLiteral(":/icons/qafl/badges/%1.svg").arg(name);
        if (icon.isNull() || !QFile::exists(path)) {
            return icon;
        }
        QIcon badged(new BadgeIconEngine(icon, QIcon(path)));
        badged.setIsMask(icon.isMask());
        return badged;
    }
} // namespace Qafl::IconTheme
