/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SAFETYPINS_H
#define QAFL_SAFETYPINS_H

#include <QList>
#include <QPointer>
#include <QVariantAnimation>
#include <QWidget>

class QAbstractButton;
class QPainter;

namespace Qafl::Watchtower
{
    // The checks as the pins of a lock (DESIGN.md section 14). A pin stands up while its check has found
    // something: amber when that is a place to close, mint when it is only advice. When every pin is home the
    // bolt slides over all of them.
    class Pins : public QWidget
    {
        Q_OBJECT

    public:
        struct Pin
        {
            QString name;
            QString key; // for the button's object name
            int count = 0;
            bool advice = false;
            bool asleep = false; // a check that has not run yet: a dashed place
            bool trying = false; // a check that runs right now
        };

        explicit Pins(QWidget* parent = nullptr);

        // The first pins are simply there. Later ones move from where the last ones stand, also when the page was
        // away in between.
        void setPins(const QList<Pin>& pins, bool closed);
        void forget();
        // -1 for none.
        void choose(int index);
        int chosen() const;
        QAbstractButton* button(int index) const;
        bool isMoving() const;
        bool isClosed() const;
        // How high a pin stands above its place and how far the bolt is home, as painted right now.
        qreal raised(int index) const;
        qreal bolt() const;
        void setCompact(bool compact);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    signals:
        void picked(int index);
        void downPressed();

    protected:
        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        struct Shape;

        Shape shape() const;
        QRectF column(int index) const;
        qreal target(int index) const;
        bool isTrying() const;
        void placeButtons();
        void move();
        void stop();
        void snap();
        void paintPin(QPainter& painter, int index, const Shape& shape) const;
        void paintBolt(QPainter& painter, const Shape& shape) const;

        QList<Pin> m_pins;
        QList<QAbstractButton*> m_buttons;
        QList<qreal> m_heights;
        qreal m_bolt = 0.0; // 1 when it is home, over the pins
        int m_chosen = -1;
        bool m_closed = false;
        bool m_seen = false;
        bool m_compact = false;
        QPointer<QVariantAnimation> m_move;
    };
} // namespace Qafl::Watchtower

#endif // QAFL_SAFETYPINS_H
