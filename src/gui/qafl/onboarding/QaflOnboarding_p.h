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

#include "gui/styles/qafl/QaflMetrics.h"
#include <QAction>
#include <QKeyEvent>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSize>

namespace Qafl::detail
{
    inline QLabel* plainLabel(const QString& text, bool wrap = false)
    {
        auto label = new QLabel(text);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(wrap);
        return label;
    }

    class PageButton : public QPushButton
    {
    public:
        using QPushButton::QPushButton;

        // The icon label is repainted from the action when the theme changes.
        void setIconLabel(QLabel* label, QAction* action)
        {
            m_iconLabel = label;
            m_action = action;
        }

    protected:
        void changeEvent(QEvent* event) override
        {
            QPushButton::changeEvent(event);
            if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) && m_iconLabel
                && m_action) {
                m_iconLabel->setPixmap(m_action->icon().pixmap(Metrics::size(24, 24), devicePixelRatioF()));
            }
        }

        void keyPressEvent(QKeyEvent* event) override
        {
            if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                click();
                event->accept();
                return;
            }
            QPushButton::keyPressEvent(event);
        }

    private:
        QPointer<QLabel> m_iconLabel;
        QPointer<QAction> m_action;
    };
} // namespace Qafl::detail
