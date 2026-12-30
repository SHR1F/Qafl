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

#ifndef QAFL_CODE_H
#define QAFL_CODE_H

#include <QLabel>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>

namespace Qafl
{
    // The time a one-time code has left: a thin bar that runs out toward the start of the line and turns amber
    // in the last seconds. All codes of one length share the same clock, so one bar can serve a whole page.
    class TimeBar : public QWidget
    {
        Q_OBJECT

    public:
        static constexpr int UrgentSeconds = 5;

        explicit TimeBar(QWidget* parent = nullptr);

        // How long one code lives. The bar stands still and empty at 0.
        void setPeriod(int seconds);
        int period() const;
        int secondsLeft() const;

        QSize sizeHint() const override;

        static void paint(QPainter& painter, const QRectF& rect, qreal left, bool urgent, bool rightToLeft);

    protected:
        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;

    private:
        void run();

        QTimer m_tick;
        int m_period = 0;
    };

    // The one-time code that is open. When a new one arrives its digits fall into place from the right
    // (DESIGN.md section 14, "A new code"); the text itself changes at once.
    class CodeLabel : public QLabel
    {
        Q_OBJECT

    public:
        explicit CodeLabel(QWidget* parent = nullptr);

        void setCode(const QString& code, bool arrives);
        bool isArriving() const;

    protected:
        void paintEvent(QPaintEvent* event) override;
        void hideEvent(QHideEvent* event) override;

    private:
        QPointer<QVariantAnimation> m_arrival;
        qreal m_elapsed = 0.0;
    };
} // namespace Qafl

#endif // QAFL_CODE_H
