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
#include "QaflSettings.h"
#include "gui/DatabaseIcons.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QFile>
#include <QGuiApplication>
#include <QIconEngine>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QPaintDevice>
#include <QPixmap>
#include <QPixmapCache>
#include <QSvgRenderer>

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

    QStringList databaseIconNames()
    {
        static const auto names = [] {
            name(); // Register the resources before loading the map.
            QFile file(QStringLiteral(":/icons/qafl/database/database-icon-map.json"));
            QStringList result;
            if (file.open(QIODevice::ReadOnly)) {
                const auto icons = QJsonDocument::fromJson(file.readAll()).object().value("icons").toArray();
                for (const auto& item : icons) {
                    const auto entry = item.toObject();
                    if (entry.value("index").toInt(-1) != result.size()) {
                        return QStringList{};
                    }
                    result.append(entry.value("lucide").toString());
                }
            }
            return result;
        }();
        return names;
    }

    QPixmap databaseIcon(int index, int size)
    {
        if (!isActive() || Settings::iconStyle() != Settings::IconStyle::Outline) {
            return {};
        }

        const auto name = databaseIconNames().value(index);
        if (name.isEmpty()) {
            return {};
        }

        const auto color = QColor(current().textPrimary).name();
        const auto scale = qGuiApp->devicePixelRatio();
        // Outline has its own cache, independent of the original database icon cache.
        const auto key = QStringLiteral("qafl-database-outline-%1-%2-%3-%4").arg(index).arg(size).arg(scale).arg(color);
        QPixmap pixmap;
        if (QPixmapCache::find(key, &pixmap)) {
            return pixmap;
        }

        QFile file(QStringLiteral(":/icons/qafl/database/%1.svg").arg(name));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        auto svg = file.readAll();
        svg.replace("currentColor", color.toLatin1());
        svg.replace("#000000", color.toLatin1());
        if (size < 20) {
            svg.replace("stroke-width=\"2\"", "stroke-width=\"1.75\"");
            svg.replace("stroke-width=\"1.5\"", "stroke-width=\"1.75\"");
        } else {
            svg.replace("stroke-width=\"2\"", "stroke-width=\"1.5\"");
        }

        QSvgRenderer renderer(svg);
        if (!renderer.isValid()) {
            return {};
        }
        const auto side = qRound(size * scale);
        pixmap = QPixmap(side, side);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter);
        painter.end();
        pixmap.setDevicePixelRatio(scale);
        QPixmapCache::insert(key, pixmap);
        return pixmap;
    }

    void watchDatabaseIcons(QObject* context, std::function<void()> refresh)
    {
        QObject::connect(&Settings::changes(), &Settings::Changes::databaseIconsChanged, context, std::move(refresh));
    }

    void watchDatabaseIconModel(QAbstractItemModel* model)
    {
        watchDatabaseIcons(model, [model] {
            if (const auto rows = model->rowCount(); rows > 0) {
                emit model->dataChanged(model->index(0, 0), model->index(rows - 1, 0), {Qt::DecorationRole});
            }
        });
    }

    void watchPublicTabIcons(DatabaseTabWidget* tabs)
    {
        watchDatabaseIcons(tabs, [tabs] {
            for (int i = 0; i < tabs->count(); ++i) {
                const auto index = tabs->databaseWidgetFromIndex(i)->database()->publicIcon();
                if (index >= 0 && index < databaseIcons()->count()) {
                    tabs->setTabIcon(i, databaseIcons()->icon(index));
                }
            }
        });
    }

    void watchPublicUnlockIcon(QLabel* label, const QSharedPointer<Database>& db)
    {
        watchDatabaseIcons(label, [label, &db] {
            if (db && db->publicIcon() >= 0 && db->publicIcon() < databaseIcons()->count()) {
                label->setPixmap(databaseIcons()->icon(db->publicIcon(), IconSize::Large));
            }
        });
    }

    void watchPublicIconButton(QAbstractButton* button)
    {
        watchDatabaseIcons(button, [button] {
            const auto index = button->property("iconIndex");
            if (index.isValid() && index.toInt() >= 0 && index.toInt() < databaseIcons()->count()) {
                button->setIcon(databaseIcons()->icon(index.toInt()));
            }
        });
    }
} // namespace Qafl::IconTheme
