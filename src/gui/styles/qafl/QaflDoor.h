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

#ifndef QAFL_DOOR_H
#define QAFL_DOOR_H

#include "gui/styles/qafl/QaflMotion.h"

#include <QPixmap>
#include <QPointer>
#include <QWidget>

class QLabel;
class QPainter;
class QPushButton;
class QBoxLayout;
class QVariantAnimation;

// The door: the logo at the size of the window (DESIGN.md sections 14 and 23). The unlock screen, the first
// screen and the new-vault window stand on it. Opening the vault folds it into the logo in the top bar.
namespace Qafl::Door
{
    // The letter, its pins and the bolt. `box` is where the logo's 256-unit square lies, `door` how far the
    // green reaches: the bolt runs across all of it.
    void paintLock(QPainter& painter, const QRectF& box, const QRectF& door, const Motion::Lock::Pose& pose);

    // A deep green background with the big lock on it. Other widgets lie on top; only the band around the
    // pins is repainted while something moves.
    class Surface final : public QWidget
    {
        Q_OBJECT

    public:
        explicit Surface(QWidget* parent = nullptr);

        // The lock is drawn in the middle of this widget, which only keeps the place free.
        void setLockSpace(QWidget* space);
        // What else stands on the door. It fades out when the door opens.
        void setWords(QWidget* words);
        QRectF lockBox() const;
        Motion::Lock::Pose pose() const;
        bool isMoving() const;
        bool isWaiting() const;

        // The pins take turns while the key is worked out; the same for every key.
        void wait();
        void refuse();
        // Closes in front of the person: the green is already there, the bolt and the pins follow.
        void shut();
        // Back to locked and still.
        void rest();
        // The new-vault window: the bolt waits and each pin falls into it once.
        void buildLock();
        void setPins(bool right, bool left);
        bool isPinHome(bool right) const;
        // The very first start: the letter is written, then its dots fall.
        void write();

        // Called just before the vault takes the page's place: how the door looks, in window coordinates.
        void remember();
        struct Sight
        {
            QRectF area; // the green, which is the whole window or the part beside a page
            QRectF lock;
            Motion::Lock::Pose pose;
            QPixmap door;
            QPoint doorAt;
            QPixmap words;
            QPoint wordsAt;
        };
        Sight takeSight();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void paintEvent(QPaintEvent* event) override;
        void changeEvent(QEvent* event) override;
        void showEvent(QShowEvent* event) override;

    private:
        void run(int duration, int loops, std::function<Motion::Lock::Pose(qreal)> at);
        void showPose(const Motion::Lock::Pose& pose);
        QRect lockBand() const;
        void drawBackground(QPainter& painter, const QRegion& exposed);

        QPointer<QWidget> m_space;
        QPointer<QWidget> m_words;
        Sight m_last;
        QPointer<QVariantAnimation> m_move;
        Motion::Lock::Pose m_pose;
        qreal m_ring = 1.0;
        qreal m_bowl = 1.0;
        bool m_dots[2] = {true, true};
        bool m_home[2] = {true, true};
        bool m_waiting = false;
        QPixmap m_background;
        quint64 m_backgroundTheme = 0;
    };

    // The door beside a page: the lock, a headline and one sentence. As a band it lies above the page
    // instead, with a smaller lock and the headline alone.
    class Side final : public QWidget
    {
        Q_OBJECT

    public:
        Side(const QString& headline, const QString& sentence, QWidget* parent = nullptr);

        Surface* surface() const;
        void setText(const QString& headline, const QString& sentence);
        void setBand(bool band);
        bool isBand() const;
        // Lays this door along the leading edge of a window and moves the window's own content aside.
        void standIn(QWidget* window, int width);

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void fitWindow();

        Surface* const m_surface;
        QWidget* const m_lock;
        QWidget* const m_words;
        QLabel* const m_headline;
        QLabel* const m_sentence;
        QBoxLayout* m_content = nullptr;
        int m_width = 0;
        bool m_band = false;
    };

    // Unlocked: folds the door on `surface` into `logo`, a widget in the same window, over a vault that
    // already takes keys and clicks. Any key, click, touch or wheel ends it.
    void open(Surface* surface, QWidget* logo);
    void finishOpening(QWidget* window);

    // Text and quiet buttons that stand on the door keep its colours in every theme.
    enum class Ink
    {
        Bright,
        Soft,
        Warning,
        Error
    };
    QColor ink(Ink ink);
    void setInk(QLabel* label, Ink ink);
    // "quiet": words only; "main": the filled mint bolt; "go": the round arrow inside the password field.
    void setButton(QPushButton* button, const char* kind);
} // namespace Qafl::Door

#endif // QAFL_DOOR_H
