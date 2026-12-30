/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/qafl/shell/QaflSearchRow.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Metadata.h"
#include "gui/Icons.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QEvent>
#include <QFontMetrics>
#include <QKeySequence>
#include <QLineEdit>
#include <QPainter>
#include <QPixmapCache>
#include <QTextLayout>
#include <QtMath>
#include <QTextOption>
#include <QUrl>

#include <utility>

namespace Qafl::detail
{
    QString normalized(const QString& text, QList<int>* offsets)
    {
        QString result;
        result.reserve(text.size());
        for (int i = 0; i < text.size();) {
            const auto character = text.at(i);
            const int length = character.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()
                ? 2
                : 1;
            if (character.unicode() < 128) {
                result += character.toLower();
                if (offsets) {
                    offsets->append(i);
                }
                ++i;
                continue;
            }

            const auto folded = text.mid(i, length).normalized(QString::NormalizationForm_D).toCaseFolded();
            for (auto part : folded) {
                const auto category = part.category();
                if (category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining
                    || category == QChar::Mark_Enclosing) {
                    continue;
                }
                switch (part.unicode()) {
                case 0x0629: part = QChar(0x0647); break;
                case 0x0649: part = QChar(0x064A); break;
                case 0x0671: part = QChar(0x0627); break;
                case 0x0640: continue; // Tatweel is decorative.
                default: break;
                }
                result += part;
                if (offsets) {
                    offsets->append(i);
                }
            }
            i += length;
        }
        return result;
    }

    QString publicAttribute(const Entry* entry, const QString& key, bool vaultProtected)
    {
        // The raw attribute is deliberate. Resolving a reference could read a password or another secret.
        const auto attributes = entry->attributes();
        return vaultProtected || attributes->isProtected(key) ? QString{} : attributes->value(key);
    }

    QString publicUsername(const Entry* entry, bool vaultProtected)
    {
        const auto name = publicAttribute(entry, EntryAttributes::UserNameKey, vaultProtected);
        return name.contains(QLatin1String("{REF:"), Qt::CaseInsensitive) ? QString() : name;
    }

    QString urlHost(const QString& url)
    {
        if (url.isEmpty()) {
            return {};
        }
        if (!url.contains(QStringLiteral("://")) && !url.startsWith(QStringLiteral("//"))) {
            return QUrl(QStringLiteral("//") + url, QUrl::StrictMode).host();
        }
        return QUrl(url, QUrl::StrictMode).host();
    }

    QString copyPasswordKeys()
    {
        return QKeySequence(Qt::CTRL | Qt::Key_C).toString(QKeySequence::NativeText);
    }

    int wrappedHeight(const QFont& font, const QString& text, int width)
    {
        return QFontMetrics(font).boundingRect(QRect(0, 0, qMax(1, width), 10000), Qt::TextWordWrap, text).height();
    }

    QRect rowBody(const QRect& space)
    {
        return space.adjusted(Metrics::s(6), 1, Metrics::s(-6), -1);
    }

    qreal rowRadius()
    {
        return Metrics::sf(Metrics::RadiusJoinedRow);
    }

    int itemRowHeight()
    {
        return qMax(Metrics::listRowHeight(),
                    QFontMetrics(Type::listTitle()).height() + QFontMetrics(Type::listSecondary()).height()
                        + Metrics::s(12));
    }

    int keycapWidth(const QString& text)
    {
        return QFontMetrics(Type::keycap()).horizontalAdvance(text) + Metrics::s(14);
    }

    void drawKeycap(QPainter* painter, const QRect& rect, const QString& text, bool onTint)
    {
        const auto colors = current();
        const int height = qMin(rect.height(), QFontMetrics(Type::keycap()).height() + Metrics::s(6));
        const QRectF cap(rect.left(), rect.center().y() - height / 2.0 + 0.5, rect.width(), height);
        painter->setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
        painter->setBrush(QColor(onTint ? colors.bgSurface : colors.bgControl));
        painter->drawRoundedRect(cap, Metrics::sf(Metrics::RadiusSmall), Metrics::sf(Metrics::RadiusSmall));
        painter->setFont(Type::keycap());
        painter->setPen(QColor(onTint ? colors.accentSubtleText : colors.textSecondary));
        painter->drawText(cap, Qt::AlignCenter | Qt::TextForceLeftToRight, text);
    }

    void drawTintedIcon(QPainter* painter, const QIcon& icon, const QRect& rect, const QColor& color)
    {
        if (icon.isNull() || rect.isEmpty()) {
            return;
        }
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const int physW = qMax(1, qRound(rect.width() * dpr));
        const int physH = qMax(1, qRound(rect.height() * dpr));
        const QString cacheKey = QStringLiteral("qafl-cp-icon:%1:%2x%3:%4")
                                     .arg(icon.cacheKey())
                                     .arg(physW)
                                     .arg(physH)
                                     .arg(color.rgba(), 0, 16);
        QPixmap colored;
        if (!QPixmapCache::find(cacheKey, &colored)) {
            QPixmap pm = icon.pixmap(rect.size(), dpr, QIcon::Normal);
            if (pm.isNull()) {
                return;
            }
            QImage tinted = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            {
                QPainter tp(&tinted);
                tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tp.fillRect(tinted.rect(), color);
            }
            colored = QPixmap::fromImage(tinted);
            colored.setDevicePixelRatio(pm.devicePixelRatio());
            QPixmapCache::insert(cacheKey, colored);
        }
        painter->drawPixmap(rect, colored);
    }

    void drawRowGround(QPainter* painter, const QRect& row, bool selected, bool hovered)
    {
        if (!selected && !hovered) {
            return;
        }
        const auto colors = current();
        painter->setPen(selected && isHighContrast() ? QPen(QColor(colors.accent), 2.0) : QPen(Qt::NoPen));
        painter->setBrush(QColor(selected ? colors.accentSubtle : colors.bgSurface2));
        painter->drawRoundedRect(row, rowRadius(), rowRadius());
    }

    QPixmap itemPicture(const Entry* entry, const QWidget* widget)
    {
        const auto* database = entry->database();
        if (!database || database->metadata()->protectTitle()
            || entry->attributes()->isProtected(EntryAttributes::TitleKey)) {
            // The regular resolver reads the title for its letter tile.
            return Icons::entryIconPixmap(entry, IconSize::Medium);
        }
        return IconTheme::entryIconPixmap(entry, IconSize::Medium, widget, Metrics::listIconTileSize());
    }

    void drawRowPicture(QPainter* painter, const QRect& place, const QVariant& picture, const QColor& tint)
    {
        if (picture.metaType().id() != QMetaType::QPixmap) {
            drawTintedIcon(painter, picture.value<QIcon>(), place, tint);
            return;
        }
        const auto pixmap = picture.value<QPixmap>();
        const auto size = pixmap.deviceIndependentSize();
        if (size.width() <= place.width() && size.height() <= place.height()) {
            painter->drawPixmap(QPointF(place.center()) - QPointF(size.width(), size.height()) / 2.0, pixmap);
        } else {
            painter->drawPixmap(place, pixmap);
        }
    }

    namespace
    {
        // The letters that matched, as stretches. Arabic letters join: a stretch of them keeps its weight and
        // is only coloured, because a change of font inside a word would pull its letters apart.
        QList<QTextLayout::FormatRange> matchedStretches(const QString& text,
                                                         const QString& visibleText,
                                                         const QList<int>& highlights,
                                                         QList<std::pair<int, int>>& joined)
        {
            QList<QTextLayout::FormatRange> bold;
            for (int i = 0; i < highlights.size();) {
                const int from = highlights.at(i);
                int to = from;
                bool joins = false;
                for (; i < highlights.size() && highlights.at(i) == to; ++i) {
                    if (to >= visibleText.size() || visibleText.at(to) != text.at(to)) {
                        break;
                    }
                    joins = joins || text.at(to).joiningType() != QChar::Joining_None;
                    to += text.at(to).isHighSurrogate() ? 2 : 1;
                }
                if (to == from) {
                    break; // the rest of the text did not fit
                }
                if (joins) {
                    joined.append({from, to});
                } else {
                    bold.append({from, to - from, Type::matched(QColor(current().accentSubtleText))});
                }
            }
            return bold;
        }
    } // namespace

    QString quoted(const QString& typed)
    {
        return QFontMetrics(Type::bodyStrong()).elidedText(typed, Qt::ElideRight, Metrics::s(240));
    }

    void drawRowText(QPainter* painter,
                     const QRect& rect,
                     const QString& text,
                     const QFont& font,
                     const QColor& color,
                     Qt::LayoutDirection direction,
                     const QList<int>& highlights)
    {
        if (rect.width() <= 0 || text.isEmpty()) {
            return;
        }
        QTextOption textOption;
        textOption.setTextDirection(direction);
        textOption.setAlignment(direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft);
        textOption.setWrapMode(QTextOption::NoWrap);

        // Bold letters are wider than the ones the text is shortened by, so it can take a second try.
        const QFontMetrics metrics(font);
        qreal room = rect.width();
        for (int attempt = 0; attempt < 4; ++attempt) {
            const auto visibleText = metrics.elidedText(text, Qt::ElideRight, qFloor(room));
            QTextLayout layout(visibleText, font);
            layout.setTextOption(textOption);
            QList<std::pair<int, int>> joined;
            layout.setFormats(matchedStretches(text, visibleText, highlights, joined));
            layout.beginLayout();
            auto line = layout.createLine();
            line.setLineWidth(rect.width());
            layout.endLayout();
            const qreal tooMuch = line.naturalTextWidth() - rect.width();
            if (tooMuch > 0.0 && attempt < 3) {
                room -= tooMuch + 1.0;
                continue;
            }
            const QPointF at(rect.left(), rect.top() + (rect.height() - line.height()) / 2.0);
            painter->setPen(color);
            line.draw(painter, at);
            for (const auto& [from, to] : std::as_const(joined)) {
                const qreal start = line.cursorToX(from);
                const qreal end = line.cursorToX(to);
                painter->save();
                painter->setClipRect(QRectF(at.x() + qMin(start, end), rect.top(), qAbs(end - start), rect.height()),
                                     Qt::IntersectClip);
                painter->setPen(QColor(current().accentSubtleText));
                line.draw(painter, at);
                painter->restore();
            }
            return;
        }
    }

    void drawItemText(QPainter* painter,
                      const QRect& rect,
                      Qt::LayoutDirection direction,
                      const QString& title,
                      const QString& username,
                      const QString& host,
                      const QList<int>& highlights,
                      const QColor& primary,
                      const QColor& secondary)
    {
        QString detail;
        if (!username.isEmpty()) {
            detail = QStringLiteral("\u2068%1\u2069").arg(username);
        }
        if (!host.isEmpty()) {
            detail += (detail.isEmpty() ? QString() : QStringLiteral(" · ")) + QStringLiteral("\u2066%1\u2069").arg(host);
        }
        const auto titleFont = Type::listTitle();
        if (detail.isEmpty()) {
            drawRowText(painter, rect, title, titleFont, primary, direction, highlights);
            return;
        }
        const auto detailFont = Type::listSecondary();
        const int upper = QFontMetrics(titleFont).height();
        const int lower = QFontMetrics(detailFont).height();
        const int top = rect.top() + (rect.height() - upper - lower) / 2;
        drawRowText(painter, QRect(rect.left(), top, rect.width(), upper), title, titleFont, primary, direction, highlights);
        drawRowText(painter, QRect(rect.left(), top + upper, rect.width(), lower), detail, detailFont, secondary, direction);
    }

    namespace
    {
        class StartAlignment final : public QObject
        {
        public:
            explicit StartAlignment(QLineEdit* field)
                : QObject(field)
                , m_field(field)
            {
                apply();
                field->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::LayoutDirectionChange) {
                    apply();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void apply()
            {
                m_field->setAlignment(Qt::AlignAbsolute | Qt::AlignVCenter
                                      | (m_field->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
            }

            QLineEdit* const m_field;
        };
    } // namespace

    void keepTextAtStart(QLineEdit* field)
    {
        new StartAlignment(field);
    }

    int noteHeight(const QString& text, int width)
    {
        return wrappedHeight(Type::captionStrong(), text, width - 2 * Metrics::s(6 + 12)) + Metrics::s(26);
    }

    void drawNote(QPainter* painter, const QRect& space, const QString& text, Qt::LayoutDirection direction)
    {
        const auto colors = current();
        const auto strip = rowBody(space).adjusted(0, Metrics::s(2), 0, Metrics::s(-5));
        painter->setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
        painter->setBrush(QColor(colors.accentSubtle));
        painter->drawRoundedRect(strip, rowRadius(), rowRadius());
        painter->setFont(Type::captionStrong());
        painter->setPen(QColor(colors.accentSubtleText));
        const int pad = Metrics::s(12);
        painter->drawText(strip.adjusted(pad, 0, -pad, 0),
                          Qt::AlignAbsolute | Qt::AlignVCenter | Qt::TextWordWrap
                              | (direction == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft),
                          text);
    }
} // namespace Qafl::detail
