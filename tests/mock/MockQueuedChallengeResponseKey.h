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

#ifndef KEEPASSX_MOCKQUEUEDCHALLENGERESPONSEKEY_H
#define KEEPASSX_MOCKQUEUEDCHALLENGERESPONSEKEY_H

#include "keys/ChallengeResponseKey.h"

#include <QSemaphore>
#include <atomic>

class MockTouchNotifier : public QObject
{
    Q_OBJECT

public:
    MockTouchNotifier() = default;

signals:
    void touchRequested();
};

class MockTouchReceiver : public QObject
{
    Q_OBJECT

public:
    explicit MockTouchReceiver(QSemaphore* semaphore)
        : m_semaphore(semaphore)
    {
    }

public slots:
    void onTouchRequested()
    {
        if (m_semaphore) {
            m_semaphore->release();
        }
    }

private:
    QSemaphore* m_semaphore = nullptr;
};

/**
 * Test challenge-response key that simulates an invisible hardware prompt:
 * from the worker thread it queues a signal to a GUI-thread receiver and
 * waits (with a timeout) for that signal to be delivered before answering.
 * A GUI thread blocked in QFutureWatcher::waitForFinished() never delivers
 * the queued signal, so the challenge times out; an event-loop wait does.
 *
 * The receiver and its semaphore must outlive the save; the test owns both.
 */
class MockQueuedChallengeResponseKey : public ChallengeResponseKey
{
public:
    explicit MockQueuedChallengeResponseKey(MockTouchNotifier* notifier,
                                            MockTouchReceiver* receiver,
                                            QSemaphore* delivered,
                                            std::atomic_bool* armed = nullptr);

    bool challenge(const QByteArray& challenge) override;
    QByteArray rawKey() const override;
    QSharedPointer<ChallengeResponseKey> clone() const override;

private:
    MockTouchNotifier* m_notifier = nullptr;
    MockTouchReceiver* m_receiver = nullptr;
    QSemaphore* m_delivered = nullptr;
    std::atomic_bool* m_armed = nullptr;
    QByteArray m_response;
};

#endif // KEEPASSX_MOCKQUEUEDCHALLENGERESPONSEKEY_H
