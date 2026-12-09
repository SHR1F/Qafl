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

#ifndef QAFL_TRACE_H
#define QAFL_TRACE_H

#include <QElapsedTimer>
#include <QString>

#include <qdebug.h>

namespace Qafl::Trace
{
    inline bool enabled()
    {
        static const bool on = qEnvironmentVariable("QAFL_TRACE") == QStringLiteral("1");
        return on;
    }

    class Scope
    {
    public:
        explicit Scope(const char* name)
            : m_name(name)
        {
            if (enabled()) {
                m_timer.start();
            }
        }

        ~Scope()
        {
            if (enabled()) {
                qInfo().noquote() << QStringLiteral("[qafl-trace] %1 %2 ms")
                                         .arg(m_name)
                                         .arg(m_timer.nsecsElapsed() / 1000000.0, 0, 'f', 2);
            }
        }

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        const char* m_name;
        QElapsedTimer m_timer;
    };
} // namespace Qafl::Trace

#endif // QAFL_TRACE_H
