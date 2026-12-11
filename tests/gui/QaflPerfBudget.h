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

#include <QDebug>
#include <QElapsedTimer>
#include <QtGlobal>
#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

// Runs a timing measurement up to `attempts` times and passes as soon as one
// attempt's p95 is within budget. A load spike on a busy machine (parallel
// builds, CI workers) is transient, so a single slow attempt is not enough to
// fail a test; a real regression stays slow on every attempt and still fails.
// Every attempt is logged with qInfo() as "[perf] <label> attempt N: ...".
//
// Retries are also bounded by wall time (`retryDeadlineSeconds`, default
// 120 s; <= 0 disables the bound): no new attempt is started once the deadline
// has passed, and the best sample so far is returned (which then fails the
// caller's budget check with a normal FAIL line). Without this bound, a
// measurement whose single attempt takes tens of seconds under sustained
// load (parallel builds) burns up to `attempts` attempts inside one test
// slot and can cross QtTest's per-function watchdog (300 s by default,
// QTEST_FUNCTION_TIMEOUT). The watchdog aborts the process from its own
// thread; under ctest that abort is silent because QtTest's plain logger on
// Windows sends stdout output to OutputDebugStringA when no console is
// attached. One attempt may still overshoot the deadline by its own
// duration, so the default stays well below the watchdog limit.
namespace QaflPerf
{
    // Wall-clock budgets depend on the machine. The targets are set for a developer machine;
    // GitHub's shared Windows runners measure about 1.3-1.6x slower (2 vCPU, noisy neighbours),
    // so these budgets are doubled there. QAFL_PERF_CI_SCALE (>= 1) overrides the factor.
    inline double machineBudgetScale()
    {
        bool ok = false;
        const double forced = qEnvironmentVariable("QAFL_PERF_CI_SCALE").toDouble(&ok);
        if (ok && forced >= 1.0) {
            return forced;
        }
        return qEnvironmentVariableIsSet("GITHUB_ACTIONS") ? 2.0 : 1.0;
    }

    struct Sample
    {
        QString label;
        double p50 = 0;
        double p95 = 0;
        double max = 0;
    };

    inline Sample withinBudget(const QString& label,
                               double budgetMs,
                               const std::function<QVector<double>()>& measure,
                               int attempts = 3,
                               double retryDeadlineSeconds = 120.0)
    {
        const int totalAttempts = qMax(1, attempts);
        Sample best;
        best.label = label;
        bool haveBest = false;

        QElapsedTimer wallTimer;
        wallTimer.start();
        for (int attempt = 1; attempt <= totalAttempts; ++attempt) {
            if (attempt > 1 && retryDeadlineSeconds > 0.0
                && wallTimer.hasExpired(static_cast<qint64>(retryDeadlineSeconds * 1000.0))) {
                qInfo().noquote() << QStringLiteral("[perf] %1: retry deadline %2 s reached after attempt %3 "
                                                    "(%4 ms elapsed); keeping the best sample instead of retrying")
                                         .arg(label)
                                         .arg(retryDeadlineSeconds, 0, 'f', 0)
                                         .arg(attempt - 1)
                                         .arg(wallTimer.nsecsElapsed() / 1000000);
                break;
            }
            QElapsedTimer attemptTimer;
            attemptTimer.start();
            QVector<double> values = measure();
            Sample current;
            current.label = label;
            if (values.isEmpty()) {
                const double unbounded = std::numeric_limits<double>::infinity();
                current.p50 = unbounded;
                current.p95 = unbounded;
                current.max = unbounded;
            } else {
                std::sort(values.begin(), values.end());
                const int count = values.size();
                const int p50Index = qBound(0, static_cast<int>(std::ceil(count * 0.50)) - 1, count - 1);
                const int p95Index = qBound(0, static_cast<int>(std::ceil(count * 0.95)) - 1, count - 1);
                current.p50 = values.at(p50Index);
                current.p95 = values.at(p95Index);
                current.max = values.constLast();
            }

            qInfo().noquote() << QStringLiteral("[perf] %1 attempt %2: p50=%3 p95=%4 max=%5 budget=%6 attemptMs=%7")
                                     .arg(label)
                                     .arg(attempt)
                                     .arg(current.p50, 0, 'f', 2)
                                     .arg(current.p95, 0, 'f', 2)
                                     .arg(current.max, 0, 'f', 2)
                                     .arg(budgetMs, 0, 'f', 2)
                                     .arg(attemptTimer.nsecsElapsed() / 1000000);

            if (!haveBest || current.p95 < best.p95) {
                best = current;
                haveBest = true;
            }
            if (current.p95 <= budgetMs) {
                break;
            }
        }
        return best;
    }
} // namespace QaflPerf
