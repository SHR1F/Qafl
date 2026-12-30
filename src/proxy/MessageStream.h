/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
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

#ifndef QAFL_MESSAGESTREAM_H
#define QAFL_MESSAGESTREAM_H

#include <QByteArray>
#include <QList>

/**
 * The app writes JSON objects to its socket one after another. They arrive as a stream: several at
 * once, or one in parts. The browser wants each object in a frame of its own and drops the whole
 * connection over anything else, so only complete objects leave here.
 */
class MessageStream
{
public:
    QList<QByteArray> add(const QByteArray& data)
    {
        QList<QByteArray> messages;
        for (const char c : data) {
            // Anything between two objects belongs to neither.
            if (m_depth == 0 && c != '{') {
                continue;
            }
            m_message.append(c);
            if (m_inString) {
                if (m_escaped) {
                    m_escaped = false;
                } else if (c == '\\') {
                    m_escaped = true;
                } else if (c == '"') {
                    m_inString = false;
                }
            } else if (c == '"') {
                m_inString = true;
            } else if (c == '{') {
                ++m_depth;
            } else if (c == '}' && --m_depth == 0) {
                messages.append(m_message);
                m_message.clear();
            }
        }
        return messages;
    }

private:
    QByteArray m_message;
    int m_depth = 0;
    bool m_inString = false;
    bool m_escaped = false;
};

#endif // QAFL_MESSAGESTREAM_H
