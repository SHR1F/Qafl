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

#include "MockQueuedChallengeResponseKey.h"

MockQueuedChallengeResponseKey::MockQueuedChallengeResponseKey(MockTouchNotifier* notifier,
                                                               MockTouchReceiver* receiver,
                                                               QSemaphore* delivered,
                                                               std::atomic_bool* armed)
    : m_notifier(notifier)
    , m_receiver(receiver)
    , m_delivered(delivered)
    , m_armed(armed)
{
}

bool MockQueuedChallengeResponseKey::challenge(const QByteArray& challenge)
{
    setError({});
    if (m_armed && m_armed->exchange(false)) {
        if (m_notifier) {
            emit m_notifier->touchRequested();
        }
        if (m_delivered) {
            if (!m_delivered->tryAcquire(1, 5000)) {
                setError(QStringLiteral("Timed out waiting for the queued touch signal to be delivered"));
                return false;
            }
        }
    }
    m_response = challenge;
    return true;
}

QByteArray MockQueuedChallengeResponseKey::rawKey() const
{
    return m_response;
}

QSharedPointer<ChallengeResponseKey> MockQueuedChallengeResponseKey::clone() const
{
    return QSharedPointer<MockQueuedChallengeResponseKey>::create(m_notifier, m_receiver, m_delivered, m_armed);
}
