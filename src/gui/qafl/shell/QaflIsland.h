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

#ifndef QAFL_ISLAND_H
#define QAFL_ISLAND_H

#include <QPointer>
#include <QToolButton>
#include <QWidget>

#include <functional>

class QTimer;
class QVariantAnimation;

namespace Qafl::Shell
{
    // The logo in the top bar is the lock (DESIGN.md section 13): pressing it locks the vault, and its two
    // dots show the state. Named qaflLock.
    class MarkButton final : public QToolButton
    {
        Q_OBJECT

    public:
        explicit MarkButton(QWidget* parent);

        void updateMetrics();
        // Slides the bolt there; at once when the window is hidden or motion is off.
        void setBolt(qreal bolt);
        qreal bolt() const;
        QSize sizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        QPointer<QVariantAnimation> m_slide;
        qreal m_bolt = 1.0;
        qreal m_target = 1.0;
    };

    // The mark and the vault's name. When there is something to say, a deep green strip slides out of the
    // mark over the name, says it, and slides back. One message at a time.
    //
    // The strip is painted, never a widget that appears: a widget under a resting mouse pointer would send
    // hover events, InactivityTimer would take them for a person, and the vault would never lock.
    class Island final : public QWidget
    {
        Q_OBJECT

    public:
        // In order of importance: a message only replaces one that is not more important.
        enum class Kind
        {
            None,
            Saved,
            Merged,
            Offline,
            Syncing,
            Undo,
            Copied,
            Locking
        };

        struct Message
        {
            Kind kind = Kind::None;
            QString text;
            QString actionText; // shown as a link at the end; pressing the strip runs the action
            std::function<void()> action;
            int stayMs = 2600; // 0: until quiet() or a replacement
        };

        explicit Island(QWidget* parent);

        MarkButton* mark() const;
        // The vault switcher fills the rest of the island and paints the strip's words for us.
        void setNameButton(QToolButton* button);
        void updateMetrics();
        // While the vault is locked the whole window is the door, and the door is the logo: the small one
        // steps back and the vault's name takes the door's colours.
        void setOnDoor(bool onDoor);
        bool isOnDoor() const;

        void say(const Message& message);
        void quiet(Kind kind);
        // The clipboard's countdown: seconds left of total, or total 0 for none.
        void setCountdown(int secondsLeft, int total);

        Kind kind() const;
        QString text() const;
        QString actionText() const;
        bool isTalking() const;

        // For the name button: 0 shows the name, 1 the message.
        qreal reveal() const;
        void paintMessage(QPainter& painter, const QRect& nameRect);
        // True when the press belonged to the message's action.
        bool handlePress();

    signals:
        void spoke(const QString& text);

    protected:
        void paintEvent(QPaintEvent* event) override;
        bool event(QEvent* event) override;

    private:
        void slideTo(qreal target);
        void changeFrom(qreal width);
        int stripWidth() const;
        qreal shownWidth() const;
        int markBox() const;

        MarkButton* const m_mark;
        QToolButton* m_name = nullptr;
        Message m_message;
        QPointer<QVariantAnimation> m_slide;
        QPointer<QVariantAnimation> m_change;
        QTimer* const m_leave;
        qreal m_reveal = 0.0;
        qreal m_changed = 1.0;
        qreal m_widthBefore = 0.0;
        bool m_leaving = false;
        bool m_onDoor = false;
        int m_secondsLeft = 0;
        int m_countdownTotal = 0;
    };
} // namespace Qafl::Shell

#endif // QAFL_ISLAND_H
