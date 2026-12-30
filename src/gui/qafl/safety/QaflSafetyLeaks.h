/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SAFETYLEAKS_H
#define QAFL_SAFETYLEAKS_H

#include "config-keepassx.h"
#include "gui/qafl/safety/QaflWatchtower.h"

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>

class HibpDownloader;

namespace Qafl::Watchtower
{
    // The one check that needs the internet, and only runs when someone asks for it. Each different password is
    // asked about once, by the first five characters of its SHA-1 fingerprint. What it finds goes to the vault's
    // Analysis, as salted hashes, so every place that counts sees the same.
    class LeakCheck final : public QObject
    {
        Q_OBJECT

    public:
        explicit LeakCheck(QObject* parent = nullptr);
        ~LeakCheck() override;

        static bool isAvailable();

        void start(Database* database, Analysis* analysis);
        // Nothing of an unfinished check is kept.
        void stop();
        bool isRunning() const;
        bool hasFailed() const;
        int done() const;
        int total() const;

    signals:
        void changed();

    private:
        struct Question
        {
            QByteArray hash;
            QPointer<Entry> entry;
        };

        void ask();
        void finish(bool failed);

        QPointer<Analysis> m_analysis;
        QFutureWatcher<QList<QPair<QByteArray, int>>> m_sorting;
        QList<QPointer<Entry>> m_entries;
        QList<Question> m_questions;
        QList<HibpDownloader*> m_open;
        Leaks m_found;
        bool m_running = false;
        bool m_failed = false;
        int m_done = 0;
        int m_total = 0;
    };
} // namespace Qafl::Watchtower

#endif // QAFL_SAFETYLEAKS_H
