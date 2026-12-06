/*
 *  Copyright (C) 2020 KeePassXC Team <team@keepassxc.org>
 *  Copyright (C) 2011 Felix Geyer <debfx@fobos.de>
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

#include "Icons.h"

#include <QBuffer>
#include <QIconEngine>
#include <QImageReader>
#include <QPaintDevice>
#include <QPainter>
#include <QPixmapCache>

#include <algorithm>

#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "gui/DatabaseIcons.h"
#include "gui/MainWindow.h"
#include "gui/osutils/OSUtils.h"
#include "gui/styles/qafl/QaflIcons.h" // QAFL-HOOK: Qafl icon theme
#include "keeshare/KeeShare.h"

class AdaptiveIconEngine : public QIconEngine
{
public:
    explicit AdaptiveIconEngine(QIcon baseIcon, QColor overrideColor = {});
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override;
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override;
    QIconEngine* clone() const override;

private:
    QIcon m_baseIcon;
    QColor m_overrideColor;
};

Icons* Icons::m_instance(nullptr);

Icons::Icons() = default;

QIcon Icons::applicationIcon()
{
    static const QIcon appIcon(QStringLiteral(":/qafl-brand/qafl-app.svg"));
    return appIcon;
}

QString Icons::trayIconAppearance() const
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return QStringLiteral("monochrome");
#else
    const auto appearance = config()->get(Config::GUI_TrayIconAppearance).toString();
    return appearance == QStringLiteral("monochrome-dark") ? appearance : QStringLiteral("monochrome-light");
#endif
}

QIcon Icons::trayIcon(bool unlocked)
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    const auto lightGlyph = osUtils->isStatusBarDark();
#else
    const auto lightGlyph = trayIconAppearance() == QStringLiteral("monochrome-light");
#endif
    QIcon tray(QStringLiteral(":/qafl-brand/qafl-tray-%1-%2.svg")
                   .arg(lightGlyph ? QStringLiteral("light") : QStringLiteral("dark"),
                        unlocked ? QStringLiteral("unlocked") : QStringLiteral("locked")));
#ifdef Q_OS_MACOS
    tray.setIsMask(true);
#endif
    return tray;
}

AdaptiveIconEngine::AdaptiveIconEngine(QIcon baseIcon, QColor overrideColor)
    : QIconEngine()
    , m_baseIcon(std::move(baseIcon))
    , m_overrideColor(overrideColor)
{
}

void AdaptiveIconEngine::paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state)
{
    if (rect.isEmpty()) {
        return;
    }

    const qreal scale = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QSize physSize(qMax(1, qRound(rect.width() * scale)), qMax(1, qRound(rect.height() * scale)));

    QColor tintColor;
    if (m_overrideColor.isValid()) {
        tintColor = m_overrideColor;
    } else if (getMainWindow()) {
        const QPalette palette = getMainWindow()->palette();
        if (mode == QIcon::Active) {
            tintColor = palette.color(QPalette::Active, QPalette::ButtonText);
        } else if (mode == QIcon::Selected) {
            tintColor = // QAFL-HOOK: Qafl selected-row icon color
                Qafl::IconTheme::selectedIconColor(palette.color(QPalette::Active, QPalette::HighlightedText));
        } else if (mode == QIcon::Disabled) {
            tintColor = // QAFL-HOOK: Qafl disabled icon color
                Qafl::IconTheme::disabledIconColor(palette.color(QPalette::Disabled, QPalette::WindowText));
        } else {
            tintColor = palette.color(QPalette::Normal, QPalette::WindowText);
        }
    }

    const QString cacheKey = QStringLiteral("kpxc-adaptive:%1:%2x%3:%4:%5:%6:%7")
                                 .arg(m_baseIcon.cacheKey())
                                 .arg(physSize.width())
                                 .arg(physSize.height())
                                 .arg(static_cast<int>(mode))
                                 .arg(static_cast<int>(state))
                                 .arg(tintColor.isValid() ? tintColor.rgba() : 0u, 0, 16)
                                 .arg(tintColor.isValid() ? 1 : 0);

    QPixmap cached;
    if (!QPixmapCache::find(cacheKey, &cached)) {
        // Temporary image canvas to ensure that the background is transparent and alpha blending works.
        QImage img(physSize, QImage::Format_ARGB32_Premultiplied);
        img.fill(0);
        QPainter p(&img);
        m_baseIcon.paint(&p, img.rect(), Qt::AlignCenter, mode, state);
        if (tintColor.isValid()) {
            p.setCompositionMode(QPainter::CompositionMode_SourceIn);
            p.fillRect(img.rect(), tintColor);
        }
        p.end();
        cached = QPixmap::fromImage(img, Qt::ImageConversionFlag::NoFormatConversion);
        cached.setDevicePixelRatio(scale);
        QPixmapCache::insert(cacheKey, cached);
    }

    painter->drawPixmap(rect, cached);
}

QPixmap AdaptiveIconEngine::pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(0);
    QPainter painter(&img);
    paint(&painter, QRect(0, 0, size.width(), size.height()), mode, state);
    return QPixmap::fromImage(img, Qt::ImageConversionFlag::NoFormatConversion);
}

QIconEngine* AdaptiveIconEngine::clone() const
{
    return new AdaptiveIconEngine(m_baseIcon, m_overrideColor);
}

QIcon Icons::icon(const QString& name, bool recolor, const QColor& overrideColor)
{
#ifdef Q_OS_LINUX
    // Resetting the application theme name before calling QIcon::fromTheme() is required for hacky
    // QPA platform themes such as qt5ct, which randomly mess with the configured icon theme.
    // If we do not reset the theme name here, it will become empty at some point, causing
    // Qt to look for icons at the user-level and global default locations.
    //
    // See issue #4963: https://github.com/keepassxreboot/keepassxc/issues/4963
    // and qt5ct issue #80: https://sourceforge.net/p/qt5ct/tickets/80/
    QIcon::setThemeName(Qafl::IconTheme::name()); // QAFL-HOOK: Qafl icon theme
#endif

    const QString cacheName = QStringLiteral("%1:%2:%3")
                                  .arg(recolor ? QStringLiteral("1") : QStringLiteral("0"),
                                       overrideColor.isValid() ? overrideColor.name(QColor::HexArgb) : QStringLiteral("#"),
                                       name);
    QIcon icon = m_iconCache.value(cacheName);

    if (!icon.isNull()) {
        return icon;
    }

    icon = QIcon::fromTheme(name);
    if (recolor) {
        icon = QIcon(new AdaptiveIconEngine(icon, overrideColor));
        icon.setIsMask(true);
    }
    icon = Qafl::IconTheme::withBadge(icon, name); // QAFL-HOOK: Qafl two-tone icon badges

    m_iconCache.insert(cacheName, icon);
    return icon;
}

QIcon Icons::onOffIcon(const QString& name, bool on, bool recolor)
{
    return icon(name + (on ? "-on" : "-off"), recolor);
}

Icons* Icons::instance()
{
    if (!m_instance) {
        m_instance = new Icons();

        Q_INIT_RESOURCE(icons);
        Q_INIT_RESOURCE(qaflbrand);
        QIcon::setThemeSearchPaths(QStringList{":/icons"} << QIcon::themeSearchPaths());
        QIcon::setThemeName(Qafl::IconTheme::name()); // QAFL-HOOK: Qafl icon theme
    }

    return m_instance;
}

QPixmap Icons::customIconPixmap(const Database* db, const QUuid& uuid, IconSize size)
{
    if (!db->metadata()->hasCustomIcon(uuid)) {
        return {};
    }
    // Generate QIcon with pre-baked resolutions
    auto icon = QImage::fromData(db->metadata()->customIcon(uuid).data);
    auto basePixmap = QPixmap::fromImage(icon.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    return QIcon(basePixmap).pixmap(databaseIcons()->iconSize(size));
}

QHash<QUuid, QPixmap> Icons::customIconsPixmaps(const Database* db, IconSize size)
{
    QHash<QUuid, QPixmap> result;

    for (const QUuid& uuid : db->metadata()->customIconsOrder()) {
        result.insert(uuid, Icons::customIconPixmap(db, uuid, size));
    }

    return result;
}

QPixmap Icons::entryIconPixmap(const Entry* entry, IconSize size)
{
    QPixmap icon(size, size);
    if (entry->iconUuid().isNull()) {
        icon = databaseIcons()->icon(entry->iconNumber(), size);
    } else {
        if (entry->database()) {
            icon = Icons::customIconPixmap(entry->database(), entry->iconUuid(), size);
        }
    }

    if (entry->isExpired()) {
        icon = databaseIcons()->applyBadge(icon, DatabaseIcons::Badges::Expired);
    }

    return icon;
}

QPixmap Icons::groupIconPixmap(const Group* group, IconSize size)
{
    QPixmap icon(size, size);
    if (group->iconUuid().isNull()) {
        icon = databaseIcons()->icon(group->iconNumber(), size);
    } else {
        if (group->database()) {
            icon = Icons::customIconPixmap(group->database(), group->iconUuid(), size);
        }
    }

    if (group->isExpired()) {
        icon = databaseIcons()->applyBadge(icon, DatabaseIcons::Badges::Expired);
    } else if (KeeShare::isShared(group)) {
        icon = KeeShare::indicatorBadge(group, icon);
    }

    return icon;
}

QString Icons::imageFormatsFilter()
{
    const QList<QByteArray> formats = QImageReader::supportedImageFormats();
    QStringList formatsStringList;

    for (const QByteArray& format : formats) {
        if (std::all_of(format.cbegin(), format.cend(), [](char codePoint) -> bool {
                return QChar(codePoint).isLetterOrNumber();
            })) {
            formatsStringList.append("*." + QString::fromLatin1(format).toLower());
        }
    }

    return formatsStringList.join(" ");
}

QByteArray Icons::saveToBytes(const QImage& image)
{
    QByteArray ba;
    QBuffer buffer(&ba);
    buffer.open(QIODevice::WriteOnly);
    // TODO: check !icon.save()
    image.save(&buffer, "PNG");
    buffer.close();
    return ba;
}
