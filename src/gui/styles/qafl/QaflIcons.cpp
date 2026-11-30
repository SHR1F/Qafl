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
#include "core/Entry.h"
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
#include <QPainter>
#include <QPaintDevice>
#include <QPixmap>
#include <QPixmapCache>
#include <QSvgRenderer>
#include <QTextOption>

// Q_INIT_RESOURCE must be used outside of any namespace.
static void initQaflIconResources()
{
    Q_INIT_RESOURCE(qaflicons);
}

namespace
{
    QCache<QString, QPixmap>& letterTiles()
    {
        static QCache<QString, QPixmap> cache(2 * 1024 * 1024);
        return cache;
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
        const QColor color(filled ? colors.accent : colors.textSecondary);
        const auto scale = qGuiApp->devicePixelRatio();
        QIcon icon;
        for (const int size : {12, 16}) {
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
        return icon;
    }

    QString letters(QStringView title)
    {
        char32_t first = 0;
        char32_t second = 0;
        bool afterFirstWord = false;
        bool atWordStart = true;
        for (qsizetype i = 0; i < title.size();) {
            const QChar ch = title[i++];
            char32_t codePoint = ch.unicode();
            if (ch.isHighSurrogate() && i < title.size() && title[i].isLowSurrogate()) {
                codePoint = QChar::surrogateToUcs4(ch, title[i++]);
            }
            if (QChar::isSpace(codePoint)) {
                afterFirstWord = first != 0;
                atWordStart = true;
            } else if (QChar::isLetterOrNumber(codePoint)) {
                // Arabic definite article: skip a word's leading "ال" when a letter follows, so
                // "البوابة الطبية" gives "ب‌ط" and "البنك" gives "بن" instead of "اا" / "ال".
                if (atWordStart && codePoint == U'ا' && i + 1 < title.size() && title[i] == QChar(0x0644)
                    && title[i + 1].isLetter()) {
                    ++i; // skip the lam; the next iteration reads the word's first real letter
                    continue;
                }
                atWordStart = false;
                if (!first) {
                    first = codePoint;
                } else if (afterFirstWord) {
                    // Arabic and other scripts with bidi class AL can join across the word boundary.
                    const bool joining = QChar::direction(first) == QChar::DirAL
                                         && QChar::direction(codePoint) == QChar::DirAL;
                    const char32_t initials[] = {
                        QChar::toUpper(first), joining ? U'\u200C' : QChar::toUpper(codePoint), QChar::toUpper(codePoint)};
                    return QString::fromUcs4(initials, joining ? 3 : 2);
                } else if (!second) {
                    second = codePoint;
                }
            }
        }

        const char32_t singleWord[] = {QChar::toUpper(first), QChar::toLower(second)};
        return first ? QString::fromUcs4(singleWord, second ? 2 : 1) : QString{};
    }

    int letterTileHue(QStringView title)
    {
        const auto bytes = title.trimmed().toString().toCaseFolded().toUtf8();
        quint32 hash = 2166136261u;
        for (const unsigned char byte : bytes) {
            hash = (hash ^ byte) * 16777619u;
        }
        return hash % LightTokens.letterTiles.size();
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

        const auto colors = (isDark() ? DarkTokens : LightTokens).letterTiles[hue];
        const int side = qRound(size * scale);
        QPixmap pixmap(side, side);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        const QRectF rect(QPointF(0, 0), pixmap.deviceIndependentSize());
        QPainter painter(&pixmap);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(colors.background));
        const auto radius = qRound(size * 0.25);
        painter.drawRoundedRect(rect, radius, radius);

        auto font = appFont;
        font.setWeight(QFont::DemiBold);
        font.setPixelSize(qMax(7, qRound(size * 0.42)));
        painter.setFont(font);
        painter.setPen(QColor(colors.foreground));
        QTextOption text(Qt::AlignCenter);
        text.setWrapMode(QTextOption::NoWrap);
        text.setTextDirection(letters.isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight);
        painter.drawText(rect, letters, text);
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
        struct EntryIcon
        {
            QPixmap pixmap;
            bool isTile = false;
        };

        EntryIcon resolveEntryIcon(const Entry* entry, IconSize size, const QWidget* widget, int tileSize)
        {
            if (!isActive() || !entry->iconUuid().isNull()) {
                return {Icons::entryIconPixmap(entry, size)};
            }
            const auto mode = Settings::letterTiles();
            if (mode == Settings::LetterTiles::Never
                || (mode == Settings::LetterTiles::Default && entry->iconNumber() != 0)) {
                return {Icons::entryIconPixmap(entry, size)};
            }

            const auto title = entry->title();
            const auto text = letters(title);
            const auto scale = widget ? widget->devicePixelRatioF() : qGuiApp->devicePixelRatio();
            auto pixmap = text.isEmpty() ? databaseIcons()->icon(0, size)
                                         : letterTile(text, letterTileHue(title), tileSize, scale);
            if (entry->isExpired()) {
                pixmap = databaseIcons()->applyBadge(pixmap, DatabaseIcons::Badges::Expired);
            }
            return {pixmap, !text.isEmpty()};
        }
    } // namespace

    QPixmap entryIconPixmap(const Entry* entry, IconSize size, const QWidget* widget, int tileSize)
    {
        return resolveEntryIcon(entry, size, widget, tileSize).pixmap;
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
