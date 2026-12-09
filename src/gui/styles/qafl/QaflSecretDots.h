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

#ifndef QAFL_SECRET_DOTS_H
#define QAFL_SECRET_DOTS_H

#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"

#include <QColor>
#include <QCoreApplication>
#include <QEvent>
#include <QLabel>
#include <QObject>
#include <QPainter>
#include <QRectF>
#include <QStyle>

#include <algorithm>

namespace Qafl::SecretDots
{
    namespace detail
    {
        constexpr auto FilterName = "qaflSecretDotsFilter";

        class Filter final : public QObject
        {
        public:
            Filter(QLabel* label, int dotCount, bool grouped3x3)
                : QObject(label)
                , m_label(label)
                , m_dotCount((std::max)(1, dotCount))
                , m_grouped3x3(grouped3x3)
            {
                setObjectName(QLatin1String(FilterName));
                label->installEventFilter(this);
                const auto refresh = [this] {
                    if (m_masked && m_label && m_label->isVisible()) {
                        m_label->update();
                    }
                };
                connect(&Settings::changes(), &Settings::Changes::themeChanged, this, refresh);
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, refresh);
            }

            void configure(int dotCount, bool grouped3x3)
            {
                m_dotCount = (std::max)(1, dotCount);
                m_grouped3x3 = grouped3x3;
                if (m_masked && m_label) {
                    m_label->update();
                }
            }

            void setMasked(bool masked)
            {
                if (m_masked == masked) {
                    return;
                }
                m_masked = masked;
                if (m_label) {
                    if (m_masked) {
                        m_unmaskedAccessibleName = m_label->accessibleName();
                        m_label->setAccessibleName(
                            QCoreApplication::translate("EntryPreviewWidget", "Password hidden"));
                    } else if (m_label->accessibleName()
                               == QCoreApplication::translate("EntryPreviewWidget", "Password hidden")) {
                        m_label->setAccessibleName(m_unmaskedAccessibleName);
                    }
                    m_label->update();
                }
            }

            bool isMasked() const
            {
                return m_masked;
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched != m_label || event->type() != QEvent::Paint) {
                    return false;
                }
                if (!m_masked || !Qafl::isActive() || m_label->text().isEmpty()) {
                    return false;
                }

                QPainter painter(m_label);
                painter.setRenderHint(QPainter::Antialiasing, true);

                const QRect contents = m_label->contentsRect();
                const qreal diameter = Metrics::sf(5.5);
                const qreal gap = Metrics::sf(4.5);
                const qreal groupGap = Metrics::sf(6.0);
                const int groups = m_grouped3x3 ? ((m_dotCount - 1) / 3) : 0;
                const qreal totalWidth =
                    m_dotCount * diameter + (std::max)(0, m_dotCount - 1) * gap + groups * groupGap;

                const Qt::Alignment visualAlign =
                    QStyle::visualAlignment(m_label->layoutDirection(), m_label->alignment());
                qreal startX = static_cast<qreal>(contents.left());
                if (visualAlign & Qt::AlignRight) {
                    startX = static_cast<qreal>(contents.right()) - totalWidth + 1.0;
                } else if (visualAlign & Qt::AlignHCenter) {
                    startX = static_cast<qreal>(contents.left()) + (contents.width() - totalWidth) / 2.0;
                }
                const qreal startY = static_cast<qreal>(contents.top()) + (contents.height() - diameter) / 2.0;

                const Tokens tokens = Qafl::current();
                QColor dotColor(m_label->isEnabled() ? tokens.textPrimary : tokens.textDisabled);
                if (m_label->isEnabled() && !Qafl::isHighContrast()) {
                    dotColor.setAlphaF(0.85);
                }
                painter.setPen(Qt::NoPen);
                painter.setBrush(dotColor);

                qreal x = startX;
                for (int i = 0; i < m_dotCount; ++i) {
                    if (x + diameter > contents.right() + 1.0) {
                        break;
                    }
                    painter.drawEllipse(QRectF(x, startY, diameter, diameter));
                    x += diameter + gap;
                    if (m_grouped3x3 && ((i + 1) % 3 == 0) && (i + 1 < m_dotCount)) {
                        x += groupGap;
                    }
                }
                return true;
            }

        private:
            QLabel* const m_label;
            int m_dotCount;
            bool m_grouped3x3;
            bool m_masked = false;
            QString m_unmaskedAccessibleName;
        };

        inline Filter* findFilter(const QLabel* label)
        {
            if (!label) {
                return nullptr;
            }
            return static_cast<Filter*>(
                label->findChild<QObject*>(QLatin1String(FilterName), Qt::FindDirectChildrenOnly));
        }
    } // namespace detail

    inline void install(QLabel* label, int dotCount = 12, bool grouped3x3 = false)
    {
        if (!label) {
            return;
        }
        if (auto* existing = detail::findFilter(label)) {
            existing->configure(dotCount, grouped3x3);
            return;
        }
        new detail::Filter(label, dotCount, grouped3x3);
    }

    inline void setMasked(QLabel* label, bool masked)
    {
        if (!label) {
            return;
        }
        auto* filter = detail::findFilter(label);
        if (!filter && masked) {
            filter = new detail::Filter(label, 12, false);
        }
        if (filter) {
            filter->setMasked(masked);
        }
    }

    inline bool isMasked(const QLabel* label)
    {
        const auto* filter = detail::findFilter(label);
        return filter && filter->isMasked();
    }
} // namespace Qafl::SecretDots

#endif // QAFL_SECRET_DOTS_H
