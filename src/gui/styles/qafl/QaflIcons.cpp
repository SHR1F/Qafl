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

#include "gui/styles/qafl/QaflIcons.h"

#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Metadata.h"
#include "gui/DatabaseIcons.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QApplication>
#include <QCache>
#include <QFile>
#include <QGuiApplication>
#include <QIconEngine>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPaintDevice>
#include <QPixmap>
#include <QPixmapCache>
#include <QSvgRenderer>

#include <algorithm>

// Q_INIT_RESOURCE must be used outside of any namespace.
static void initQaflIconResources()
{
    Q_INIT_RESOURCE(qaflicons);
    Q_INIT_RESOURCE(qaflbrands);
}

namespace
{
    QCache<QString, QPixmap>& letterTiles()
    {
        static QCache<QString, QPixmap> cache(2 * 1024 * 1024);
        return cache;
    }

    const QJsonObject& brandCatalog()
    {
        static const auto catalog = [] {
            Qafl::IconTheme::name();
            QFile index(QStringLiteral(":/qafl/brands/brands/brands.json"));
            if (!index.open(QIODevice::ReadOnly)) {
                return QJsonObject{};
            }
            return QJsonDocument::fromJson(index.readAll()).object();
        }();
        return catalog;
    }

    QString brandSlug(const QUrl& origin)
    {
        const auto domains = brandCatalog().value(QStringLiteral("domains")).toObject();
        auto host = origin.host().toLower();
        if (host.startsWith(QLatin1String("www."))) {
            host.remove(0, 4);
        }
        if (const auto exact = domains.value(host).toString(); !exact.isEmpty()) {
            return exact;
        }
        // Match subdomains (e.g. web.telegram.org -> telegram.org, m.facebook.com -> facebook.com).
        int dot = host.indexOf(QLatin1Char('.'));
        while (dot > 0) {
            const auto parent = host.mid(dot + 1);
            if (!parent.contains(QLatin1Char('.'))) {
                break;
            }
            if (const auto found = domains.value(parent).toString(); !found.isEmpty()) {
                return found;
            }
            dot = host.indexOf(QLatin1Char('.'), dot + 1);
        }
        return {};
    }

    double relativeLuminance(const QColor& c)
    {
        return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
    }

    void drawLogoPlate(QPainter& painter, const QRectF& rect, const QBrush& fill, const QColor& border)
    {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(fill);
        painter.setPen(border.isValid() ? QPen(border, 1) : QPen(Qt::NoPen));
        const auto bounds = border.isValid() ? rect.adjusted(0.5, 0.5, -0.5, -0.5) : rect;
        const auto radius = rect.width() * (14.0 / 60.0);
        painter.drawRoundedRect(bounds, radius, radius);
    }

    QPixmap brandIcon(const QUrl& origin, int tileSize, qreal scale)
    {
        const auto slug = brandSlug(origin);
        if (slug.isEmpty()) {
            return {};
        }
        const auto tokens = Qafl::current();
        const bool dark = Qafl::isDark();
        // The plate colors depend on the active tokens (accent/neutrals fallbacks and the
        // border), not only on dark/light, so they must be part of the cache key. This
        // keeps cached brand tiles correct across theme changes without a global
        // QPixmapCache clear in Application::applyTheme.
        const auto styleArr = brandCatalog().value(QStringLiteral("styles")).toObject().value(slug).toArray();
        QColor bg(styleArr.size() >= 1 ? styleArr.at(0).toString() : QString());
        QColor fg(styleArr.size() >= 2 ? styleArr.at(1).toString() : QString());
        if (!bg.isValid()) {
            bg = QColor(tokens.accentSubtle);
        }
        if (!fg.isValid()) {
            fg = QColor(tokens.accentSubtleText);
        }
        QColor border;
        if (styleArr.size() < 3) {
            const double bgLum = relativeLuminance(bg);
            if (!dark && bgLum > 0.85) {
                border = QColor(tokens.logoPlateBorder);
            } else if (dark && bgLum < 0.12) {
                border = QColor(tokens.borderSubtle);
            }
        }
        const auto key = QStringLiteral("qafl-brand-v2/%1/%2/%3/%4/%5/%6/%7")
                             .arg(slug)
                             .arg(tileSize)
                             .arg(scale, 0, 'g', 17)
                             .arg(dark ? 1 : 0)
                             .arg(static_cast<quint32>(bg.rgba()), 8, 16, QLatin1Char('0'))
                             .arg(static_cast<quint32>(fg.rgba()), 8, 16, QLatin1Char('0'))
                             .arg(static_cast<quint32>(border.rgba()), 8, 16, QLatin1Char('0'));
        QPixmap pixmap;
        if (QPixmapCache::find(key, &pixmap)) {
            return pixmap;
        }

        const QString svgPath = QStringLiteral(":/qafl/brands/brands/%1.svg").arg(slug);
        QFile svgFile(svgPath);
        if (!svgFile.open(QIODevice::ReadOnly)) {
            return {};
        }
        const QByteArray svgBytes = svgFile.readAll();
        QSvgRenderer renderer(svgBytes);
        if (!renderer.isValid()) {
            return {};
        }

        const int side = qMax(1, qRound(tileSize * scale));
        const bool multiColorSvg = svgBytes.contains("fill=\"#");

        QImage mark(side, side, QImage::Format_ARGB32_Premultiplied);
        mark.fill(Qt::transparent);
        QPainter rendererPainter(&mark);
        rendererPainter.setRenderHint(QPainter::Antialiasing);
        const qreal inset = side * 0.19;
        renderer.render(&rendererPainter, QRectF(inset, inset, side - 2 * inset, side - 2 * inset));
        if (!multiColorSvg) {
            rendererPainter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            rendererPainter.fillRect(mark.rect(), fg);
        }
        rendererPainter.end();

        pixmap = QPixmap(side, side);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        mark.setDevicePixelRatio(scale);
        const QRectF tileRect(QPointF(), pixmap.deviceIndependentSize());

        QBrush plateBrush(bg);
        if (styleArr.size() >= 3) {
            QLinearGradient grad(tileRect.bottomLeft(), tileRect.topRight());
            grad.setColorAt(0.0, bg);
            const int stops = styleArr.size() - 2;
            for (int i = 0; i < stops; ++i) {
                const QColor stopColor(styleArr.at(i + 2).toString());
                if (stopColor.isValid()) {
                    grad.setColorAt(qreal(i + 1) / qreal(stops), stopColor);
                }
            }
            plateBrush = QBrush(grad);
        }

        QPainter painter(&pixmap);
        drawLogoPlate(painter, tileRect, plateBrush, border);
        painter.drawImage(QPointF(), mark);
        painter.end();
        QPixmapCache::insert(key, pixmap);
        return pixmap;
    }

    QPixmap customEntryIcon(const Entry* entry, int tileSize, qreal scale)
    {
        const auto db = entry ? entry->database() : nullptr;
        const auto uuid = entry ? entry->iconUuid() : QUuid();
        if (!db || uuid.isNull() || !db->metadata()->hasCustomIcon(uuid) || tileSize <= 0) {
            return {};
        }

        const QByteArray& bytes = db->metadata()->customIcon(uuid).data;
        if (bytes.isEmpty()) {
            return {};
        }

        const int side = qMax(1, qRound(tileSize * scale));
        const auto tokens = Qafl::current();
        // Key by (uuid, byte-length, head/tail fingerprint, size, dpr, theme plate tokens)
        // BEFORE decoding PNG or hashing the full buffer, and store both opaque-corner and
        // luminance-plated variants under this exact same key so every subsequent paint hits O(1).
        const qsizetype len = bytes.size();
        const quint64 edgeSig =
            (static_cast<quint64>(static_cast<unsigned char>(bytes.at(0))) << 24)
            | (static_cast<quint64>(static_cast<unsigned char>(bytes.at(len / 2))) << 16)
            | (static_cast<quint64>(static_cast<unsigned char>(bytes.at(len - 1))) << 8)
            | static_cast<quint64>(len & 0xff);
        const auto key = QStringLiteral("%1/%2/%3/%4/%5/%6/%7/%8/%9/%10")
                             .arg(uuid.toString(QUuid::WithoutBraces))
                             .arg(len)
                             .arg(edgeSig, 0, 16)
                             .arg(side)
                             .arg(scale, 0, 'g', 17)
                             .arg(Qafl::isDark() ? 1 : 0)
                             .arg(tokens.logoPlate, 0, 16)
                             .arg(tokens.logoPlateBorder, 0, 16)
                             .arg(tokens.bgElevated, 0, 16)
                             .arg(tokens.borderSubtle, 0, 16);
        static QCache<QString, QPixmap> cache(4 * 1024 * 1024);
        if (const auto cached = cache.object(key)) {
            return *cached;
        }

        const QImage source = QImage::fromData(bytes);
        if (source.isNull()) {
            return {};
        }

        // Full-bleed square app icons (e.g. fetched apple-touch-icons >= 48px with opaque corners)
        // clip directly to the rounded-square shape like 1Password, without an extra white frame.
        const bool isSquareAppIcon = source.width() == source.height() && source.width() >= 48;
        bool opaqueCorners = false;
        if (isSquareAppIcon) {
            const int maxX = source.width() - 1;
            const int maxY = source.height() - 1;
            opaqueCorners = source.pixelColor(0, 0).alpha() >= 240
                            && source.pixelColor(maxX, 0).alpha() >= 240
                            && source.pixelColor(0, maxY).alpha() >= 240
                            && source.pixelColor(maxX, maxY).alpha() >= 240;
        }
        if (opaqueCorners) {
            const QImage fullImage = source.scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            QPixmap pixmap(side, side);
            pixmap.setDevicePixelRatio(scale);
            pixmap.fill(Qt::transparent);
            const QRectF tileRect(QPointF(), pixmap.deviceIndependentSize());
            QPainter painter(&pixmap);
            painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
            QPainterPath clip;
            const qreal radius = tileRect.width() * (14.0 / 60.0);
            clip.addRoundedRect(tileRect, radius, radius);
            painter.setClipPath(clip);
            painter.scale(1.0 / scale, 1.0 / scale);
            painter.drawImage(0, 0, fullImage);
            painter.end();
            cache.insert(key, new QPixmap(pixmap), qsizetype(side) * side * 4);
            return pixmap;
        }

        const int contentSide = qMax(1, side - 2 * qMax(1, qRound(side * 0.12)));
        const QImage image = qMax(source.width(), source.height()) > contentSide
                                 ? source.scaled(contentSide, contentSide, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                 : source;

        double lumSum = 0.0;
        int opaqueCount = 0;
        const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < argb.height(); ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
            for (int x = 0; x < argb.width(); ++x) {
                const int a = qAlpha(row[x]);
                if (a >= 128) {
                    const double r = qRed(row[x]) / 255.0;
                    const double g = qGreen(row[x]) / 255.0;
                    const double b = qBlue(row[x]) / 255.0;
                    lumSum += 0.2126 * r + 0.7152 * g + 0.0722 * b;
                    ++opaqueCount;
                }
            }
        }
        const double avgLum = opaqueCount > 0 ? lumSum / opaqueCount : 0.0;
        const bool useElevatedDarkPlate = Qafl::isDark() && avgLum >= 0.35;
        const QColor plateFill(useElevatedDarkPlate ? tokens.bgElevated : tokens.logoPlate);
        const QColor plateBorder(useElevatedDarkPlate ? tokens.borderSubtle : tokens.logoPlateBorder);

        QPixmap pixmap(side, side);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        drawLogoPlate(painter, QRectF(QPointF(), pixmap.deviceIndependentSize()), plateFill, plateBorder);
        // Center at a whole device pixel and paint at the decoded size or smaller.
        painter.scale(1.0 / scale, 1.0 / scale);
        painter.drawImage((side - image.width()) / 2, (side - image.height()) / 2, image);
        painter.end();

        cache.insert(key, new QPixmap(pixmap), qsizetype(side) * side * 4);
        return pixmap;
    }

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

namespace
{
    // Picks the small or the master artwork by the size it is drawn at, in device pixels.
    class AppTileEngine final : public QIconEngine
    {
    public:
        void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
        {
            const qreal ratio = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
            const int devicePx = qRound(qMin(rect.width(), rect.height()) * ratio);
            artwork(devicePx).paint(painter, rect, Qt::AlignCenter, mode, state);
        }

        QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
        {
            return artwork(qMin(size.width(), size.height())).pixmap(size, 1.0, mode, state);
        }

        QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
        {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
            // Since Qt 6.8 QIcon passes the device-independent size here.
            const QSize device(qRound(size.width() * scale), qRound(size.height() * scale));
#else
            // Before Qt 6.8 QIcon passed the size already in device pixels.
            const QSize device = size;
#endif
            QPixmap pixmap = artwork(qMin(device.width(), device.height())).pixmap(device, 1.0, mode, state);
            pixmap.setDevicePixelRatio(scale);
            return pixmap;
        }

        QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override
        {
            return size;
        }

        QList<QSize> availableSizes(QIcon::Mode, QIcon::State) override
        {
            return {QSize(16, 16), QSize(20, 20), QSize(24, 24), QSize(32, 32), QSize(48, 48), QSize(256, 256)};
        }

        QString key() const override
        {
            return QStringLiteral("QaflAppTile");
        }

        QIconEngine* clone() const override
        {
            return new AppTileEngine;
        }

    private:
        static const QIcon& artwork(int devicePx)
        {
            static const QIcon master(QStringLiteral(":/qafl-brand/qafl-app.svg"));
            static const QIcon small(QStringLiteral(":/qafl-brand/qafl-app-small.svg"));
            return devicePx > 0 && devicePx <= Qafl::IconTheme::SmallAppIconMaxPx ? small : master;
        }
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

    QIcon favoriteStar(bool filled)
    {
        const auto colors = current();
        const QColor color(filled ? colors.favoriteStar : colors.textSecondary);
        const auto scale = qGuiApp->devicePixelRatio();
        struct CachedStar
        {
            QRgb rgba = 0;
            qreal scale = 0.0;
            QIcon icon;
        };
        static CachedStar cached[2];
        CachedStar& slot = cached[filled ? 1 : 0];
        if (!slot.icon.isNull() && slot.rgba == color.rgba() && qFuzzyCompare(slot.scale, scale)) {
            return slot.icon;
        }

        QIcon icon;
        for (const int size : {12, 16, 18}) {
            const auto key = QStringLiteral("qafl-favorite-%1-%2-%3-%4").arg(filled).arg(size).arg(scale).arg(color.name());
            QPixmap pixmap;
            if (!QPixmapCache::find(key, &pixmap)) {
                QFile file(QStringLiteral(":/icons/qafl/database/star.svg"));
                if (!file.open(QIODevice::ReadOnly)) {
                    return {};
                }
                auto svg = file.readAll();
                if (filled) {
                    svg.replace("fill=\"none\"", "fill=\"currentColor\"");
                }
                svg.replace("currentColor", color.name().toLatin1());
                QSvgRenderer renderer(svg);
                const int side = qRound(size * scale);
                pixmap = QPixmap(side, side);
                pixmap.fill(Qt::transparent);
                QPainter painter(&pixmap);
                renderer.render(&painter);
                painter.end();
                pixmap.setDevicePixelRatio(scale);
                QPixmapCache::insert(key, pixmap);
            }
            icon.addPixmap(pixmap);
        }
        slot.rgba = color.rgba();
        slot.scale = scale;
        slot.icon = icon;
        return icon;
    }

    QIcon outlineIcon(const QString& iconName)
    {
        name(); // Ensure qaflicons resources are registered.
        const auto colors = current();
        const QColor color(colors.textPrimary);
        const auto scale = qGuiApp->devicePixelRatio();
        QIcon icon;
        for (const int size : {16, 18}) {
            const auto key =
                QStringLiteral("qafl-outline-%1-%2-%3-%4").arg(iconName).arg(size).arg(scale).arg(color.name());
            QPixmap pixmap;
            if (!QPixmapCache::find(key, &pixmap)) {
                QFile file(QStringLiteral(":/icons/qafl/database/%1.svg").arg(iconName));
                if (!file.open(QIODevice::ReadOnly)) {
                    return {};
                }
                auto svg = file.readAll();
                svg.replace("currentColor", color.name().toLatin1());
                svg.replace("#000000", color.name().toLatin1());
                svg.replace("stroke-width=\"2\"", "stroke-width=\"1.75\"");
                svg.replace("stroke-width=\"1.5\"", "stroke-width=\"1.75\"");
                QSvgRenderer renderer(svg);
                const int side = qRound(size * scale);
                pixmap = QPixmap(side, side);
                pixmap.fill(Qt::transparent);
                QPainter painter(&pixmap);
                painter.setRenderHint(QPainter::Antialiasing);
                renderer.render(&painter);
                painter.end();
                pixmap.setDevicePixelRatio(scale);
                QPixmapCache::insert(key, pixmap);
            }
            icon.addPixmap(pixmap);
        }
        return icon;
    }

    QIcon appIcon()
    {
        static const QIcon icon(new AppTileEngine);
        return icon;
    }

    QString letters(QStringView title)
    {
        const auto codePoints = title.toUcs4();
        const auto begin = codePoints.cbegin();
        const auto end = codePoints.cend();
        const auto firstLetter = std::find_if(begin, end, [](uint cp) { return QChar::isLetter(cp); });
        const bool hasLetters = firstLetter != end;
        // Number-only titles still get a tile.
        const auto first = hasLetters ? firstLetter : std::find_if(begin, end, [](uint cp) { return QChar::isNumber(cp); });
        if (first == end) {
            return {};
        }
        const auto scriptOf = [](char32_t cp) {
            auto script = QChar::script(cp);
            if (script == QChar::Script_Common && QChar::isLetter(cp)) {
                // Treat styled compatibility letters such as 𝐀 as part of their underlying script.
                const auto base = QChar::decomposition(cp);
                if (!base.isEmpty()) {
                    script = base.front().script();
                }
            }
            return script;
        };
        const auto script = scriptOf(*first);
        if (hasLetters && script == QChar::Script_Arabic) {
            char32_t initial = *first;
            const auto next = first + 1;
            if (initial == U'ا' && next != end && *next == U'ل') {
                const auto afterArticle = std::find_if_not(next + 1, end, [](uint cp) { return QChar::isMark(cp); });
                if (afterArticle != end && QChar::isLetter(*afterArticle) && scriptOf(*afterArticle) == script) {
                    initial = *afterArticle;
                }
            }
            return QString::fromUcs4(&initial, 1);
        }

        char32_t second = 0;
        bool inFirstWord = true;
        bool atWordStart = false;
        for (auto it = first + 1; it != end; ++it) {
            const char32_t cp = *it;
            if (QChar::isSpace(cp)) {
                inFirstWord = false;
                atWordStart = true;
                continue;
            }
            if (!(hasLetters ? QChar::isLetter(cp) : QChar::isNumber(cp))) {
                continue;
            }
            const bool sameScript = scriptOf(cp) == script;
            if (atWordStart && sameScript) {
                // Join-capable scripts such as Syriac keep initials from different words separate.
                const bool joining = QChar::direction(*first) == QChar::DirAL && QChar::direction(cp) == QChar::DirAL;
                const char32_t initials[] = {QChar::toUpper(*first), joining ? U'\u200C' : QChar::toUpper(cp),
                                             QChar::toUpper(cp)};
                return QString::fromUcs4(initials, joining ? 3 : 2);
            }
            if (inFirstWord && !second && sameScript) {
                second = cp;
            }
            atWordStart = false;
        }
        const char32_t singleWord[] = {QChar::toUpper(*first), QChar::toLower(second)};
        return QString::fromUcs4(singleWord, second ? 2 : 1);
    }

    int letterTileHue(QStringView title)
    {
        const auto bytes = title.trimmed().toString().toCaseFolded().toUtf8();
        quint32 hash = 2166136261u;
        for (const unsigned char byte : bytes) {
            hash = (hash ^ byte) * 16777619u;
        }
        return hash % WarmLightTokens.letterTiles.size();
    }

    namespace
    {
        // The octagon of the lattice's turned wood: Qafl's own tile shape in all three apps (DESIGN.md section 13).
        QPolygonF tileShape(qreal edge)
        {
            const qreal cut = edge * 0.24;
            return {{cut, 0}, {edge - cut, 0}, {edge, cut}, {edge, edge - cut}, {edge - cut, edge}, {cut, edge}, {0, edge - cut}, {0, cut}};
        }
    } // namespace

    // A card, a note or a key has no site and no letters worth showing: its kind stands on the same tile.
    QPixmap typeTile(const NewItem::TypeInfo& type, int size, qreal scale)
    {
        const auto key = QStringLiteral("type/%1/%2/%3/%4")
                             .arg(QLatin1String(type.id))
                             .arg(size)
                             .arg(scale, 0, 'g', 17)
                             .arg(isDark());
        auto& cache = letterTiles();
        if (const auto pixmap = cache.object(key)) {
            return *pixmap;
        }
        const auto& hues = current().letterTiles;
        const auto colors = hues[static_cast<std::size_t>(type.hue) % hues.size()];
        const int side = qRound(size * scale);
        QPixmap pixmap(side, side);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(colors.background));
        const qreal edge = pixmap.deviceIndependentSize().width();
        painter.drawPolygon(tileShape(edge));
        const int glyph = qRound(edge * 0.56);
        const int inset = qRound((edge - glyph) / 2.0);
        icons()
            ->icon(QLatin1String(type.icon), true, QColor(colors.foreground))
            .paint(&painter, QRect(inset, inset, glyph, glyph));
        painter.end();
        cache.insert(key, new QPixmap(pixmap), qsizetype(side) * side * 4);
        return pixmap;
    }

    QPixmap letterTile(const QString& letters, int hue, int size, qreal scale)
    {
        const auto key = QStringLiteral("%1/%2/%3/%4/%5")
                             .arg(letters)
                             .arg(hue)
                             .arg(size)
                             .arg(scale, 0, 'g', 17)
                             .arg(isDark());
        auto& cache = letterTiles();
        static QFont cachedFont;
        const auto appFont = QApplication::font();
        if (cachedFont != appFont) {
            cache.clear();
            cachedFont = appFont;
        }
        if (const auto pixmap = cache.object(key)) {
            return *pixmap;
        }

        const auto colors = current().letterTiles[hue];
        const int side = qRound(size * scale);
        QPixmap pixmap(side, side);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        const QRectF rect(QPointF(0, 0), pixmap.deviceIndependentSize());
        QPainter painter(&pixmap);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(colors.background));
        const qreal edge = rect.width();
        painter.drawPolygon(tileShape(edge));

        // Scale the glyph artwork with the icon so labels fit every tile size.
        QPainterPath glyphs;
        glyphs.addText(QPointF(), Type::tileLetters(), letters);
        const auto bounds = glyphs.boundingRect();
        if (!bounds.isEmpty()) {
            const auto glyphScale = qMin(edge * 0.68 / bounds.width(), edge * 0.38 / bounds.height());
            painter.translate(rect.center());
            painter.scale(glyphScale, glyphScale);
            painter.translate(-bounds.center());
            painter.fillPath(glyphs, QColor(colors.foreground));
        }
        painter.end();
        cache.insert(key, new QPixmap(pixmap), qsizetype(side) * side * 4);
        return pixmap;
    }

    void clearLetterTiles()
    {
        letterTiles().clear();
    }

    namespace
    {
        QUrl originOf(const QString& address);
    }

    QUrl normalizedOrigin(const Entry* entry)
    {
        if (!entry || !entry->database() || entry->database()->metadata()->protectUrl()
            || entry->attributes()->isProtected(EntryAttributes::URLKey)) {
            return {};
        }
        return originOf(entry->url());
    }

    namespace
    {
        QUrl originOf(const QString& address)
        {
            const auto raw = address.trimmed();
            if (raw.isEmpty() || raw.contains(QLatin1Char('{')) || raw.contains(QLatin1Char('}'))) {
                return {};
            }

            QUrl parsed(raw);
            auto scheme = parsed.scheme();
            if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
                if (raw.startsWith(scheme + QStringLiteral("://"), Qt::CaseInsensitive)
                    || std::any_of(raw.cbegin(), raw.cend(), [](QChar ch) { return ch.isSpace(); })) {
                    return {};
                }
                // Check the authority before fromUserInput, which also guesses local paths and FTP.
                const QUrl authority(QStringLiteral("https://") + raw, QUrl::StrictMode);
                const auto host = authority.host();
                if (!authority.isValid() || !authority.userInfo().isEmpty() || host.startsWith(QLatin1Char('.'))
                    || (!host.contains(QLatin1Char('.')) && host != QLatin1String("localhost"))) {
                    return {};
                }
                parsed = QUrl::fromUserInput(raw);
                if (parsed.host() != host || parsed.port() != authority.port()) {
                    parsed = authority;
                }
                scheme = QStringLiteral("https");
            }
            if (!parsed.isValid() || parsed.host().isEmpty()) {
                return {};
            }

            QUrl origin;
            origin.setScheme(scheme);
            origin.setHost(parsed.host());
            const int port = parsed.port();
            if (port != (scheme == QLatin1String("https") ? 443 : 80)) {
                origin.setPort(port);
            }
            origin.setPath(QStringLiteral("/"));
            return origin;
        }
    } // namespace

    bool hasBuiltInBrand(const QUrl& origin)
    {
        return origin.isValid() && !brandSlug(origin).isEmpty();
    }

    // The browser gives every login it saves the same globe and every passkey the same key. Nobody chose those, so
    // they count as no picture at all.
    bool isUnchosenIcon(int number)
    {
        constexpr int BrowserLogin = 1;
        constexpr int BrowserPasskey = 13;
        return number == 0 || number == BrowserLogin || number == BrowserPasskey;
    }

    namespace
    {
        struct EntryIcon
        {
            QPixmap pixmap;
            bool isTile = false;
        };

        EntryIcon iconByName(const QString& title, const QUrl& origin, int number, IconSize size, int tileSize, qreal scale)
        {
            const auto mode = Settings::letterTiles();
            const bool chosen = !isUnchosenIcon(number);
            if (mode == Settings::LetterTiles::Never || (mode == Settings::LetterTiles::Default && chosen)) {
                return {databaseIcons()->icon(number, size)};
            }
            if (!chosen && origin.isValid()) {
                if (const auto pixmap = brandIcon(origin, tileSize, scale); !pixmap.isNull()) {
                    return {pixmap, true};
                }
            }
            const auto text = letters(title);
            return text.isEmpty() ? EntryIcon{databaseIcons()->icon(0, size)}
                                  : EntryIcon{letterTile(text, letterTileHue(title), tileSize, scale), true};
        }

        EntryIcon resolveEntryIcon(const Entry* entry, IconSize size, const QWidget* widget, int tileSize)
        {
            if (!entry) {
                return {};
            }
            if (!isActive()) {
                return {Icons::entryIconPixmap(entry, size)};
            }
            const auto scale = widget ? widget->devicePixelRatioF() : qGuiApp->devicePixelRatio();
            const auto withBadge = [entry](const QPixmap& pixmap) {
                return entry->isExpired() ? databaseIcons()->applyBadge(pixmap, DatabaseIcons::Badges::Expired)
                                          : pixmap;
            };
            if (!entry->iconUuid().isNull()) {
                // An assigned KDBX icon wins, including legacy icons with small native rasters.
                if (const auto pixmap = customEntryIcon(entry, tileSize, scale); !pixmap.isNull()) {
                    return {withBadge(pixmap), true};
                }
            }

            const auto origin = normalizedOrigin(entry);
            if (isUnchosenIcon(entry->iconNumber()) && !origin.isValid()) {
                return {withBadge(typeTile(NewItem::detectType(entry), tileSize, scale)), true};
            }
            const auto icon = iconByName(entry->title(), origin, entry->iconNumber(), size, tileSize, scale);
            return {withBadge(icon.pixmap), icon.isTile};
        }
    } // namespace

    QPixmap entryIconPixmap(const Entry* entry, IconSize size, const QWidget* widget, int tileSize)
    {
        return resolveEntryIcon(entry, size, widget, tileSize).pixmap;
    }

    QPixmap draftIconPixmap(const QString& title, const QString& address, int number, IconSize size, const QWidget* widget, int tileSize)
    {
        const auto scale = widget ? widget->devicePixelRatioF() : qGuiApp->devicePixelRatio();
        const auto origin = originOf(address);
        if (isUnchosenIcon(number) && !origin.isValid()) {
            return typeTile(NewItem::detectType(nullptr), tileSize, scale);
        }
        return iconByName(title, origin, number, size, tileSize, scale).pixmap;
    }

    QVariant entryListIcon(const Entry* entry, const QObject* modelParent)
    {
        if (isActive()) {
            if (const auto view = qobject_cast<const EntryView*>(modelParent)) {
                const auto icon = resolveEntryIcon(entry, IconSize::Default, view, ColumnTileSize);
                if (!icon.isTile) {
                    return icon.pixmap;
                }
                // Give Qt explicit pixmaps for every mode to keep the tile's contrast on selected rows.
                QIcon decoration;
                for (const auto mode : {QIcon::Normal, QIcon::Selected, QIcon::Active, QIcon::Disabled}) {
                    decoration.addPixmap(icon.pixmap, mode);
                }
                return decoration;
            }
        }
        return Icons::entryIconPixmap(entry);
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
