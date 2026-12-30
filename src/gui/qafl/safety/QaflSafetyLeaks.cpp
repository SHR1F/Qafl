/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/safety/QaflSafetyLeaks.h"

#include "gui/qafl/safety/QaflWatchtower_p.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "crypto/Random.h"

#ifdef KPXC_FEATURE_NETWORK
#include "networking/HibpDownloader.h"
#endif

#include <QtConcurrent/qtconcurrentrun.h>

#include <utility>

namespace Qafl::Watchtower
{
    namespace
    {
        constexpr int AtOnce = 6;
    }

    LeakCheck::LeakCheck(QObject* parent)
        : QObject(parent)
    {
        connect(&m_sorting, &QFutureWatcherBase::finished, this, [this] {
            if (!m_running || m_sorting.isCanceled()) {
                return;
            }
            const auto different = m_sorting.result();
            for (const auto& [hash, index] : different) {
                m_questions.append({hash, m_entries.value(index)});
            }
            m_entries.clear();
            m_total = static_cast<int>(m_questions.size());
            emit changed();
            ask();
        });
    }

    LeakCheck::~LeakCheck()
    {
        stop();
    }

    bool LeakCheck::isAvailable()
    {
#ifdef KPXC_FEATURE_NETWORK
        return true;
#else
        return false;
#endif
    }

    bool LeakCheck::isRunning() const
    {
        return m_running;
    }

    bool LeakCheck::hasFailed() const
    {
        return m_failed;
    }

    int LeakCheck::done() const
    {
        return m_done;
    }

    int LeakCheck::total() const
    {
        return m_total;
    }

    void LeakCheck::stop()
    {
        const bool was = m_running || m_failed;
        m_running = false;
        m_failed = false;
        m_sorting.setFuture({});
        m_entries.clear();
        m_questions.clear();
        m_found = {};
        m_done = 0;
        m_total = 0;
#ifdef KPXC_FEATURE_NETWORK
        for (auto* download : std::exchange(m_open, {})) {
            download->disconnect(this);
            download->abort();
            download->deleteLater();
        }
#endif
        if (was) {
            emit changed();
        }
    }

    void LeakCheck::start(Database* database, Analysis* analysis)
    {
        if (m_running || !database || !database->rootGroup() || !analysis || !isAvailable()) {
            return;
        }
        stop();
        m_running = true;
        m_analysis = analysis;
        m_found.salt = randomGen()->randomArray(32);
        QList<QByteArray> passwords;
        for (auto* entry : database->rootGroup()->entriesRecursive()) {
            const auto password = entry->excludeFromReports() ? QString() : entry->password();
            if (countsForReuse(entry, password)) {
                m_entries.append(entry);
                passwords.append(detail::passwordBytes(password).toByteArray());
            }
        }
        // Equal passwords are one question. Hashing many of them stays off the window's thread.
        m_sorting.setFuture(QtConcurrent::run([passwords = std::move(passwords), salt = m_found.salt]() mutable {
            QList<QPair<QByteArray, int>> different;
            QSet<QByteArray> seen;
            for (int i = 0; i < passwords.size(); ++i) {
                const auto hash = detail::saltedPasswordHash(salt, passwords.at(i));
                passwords[i].fill('\0');
                if (!seen.contains(hash)) {
                    seen.insert(hash);
                    different.append({hash, i});
                }
            }
            return different;
        }));
        emit changed();
    }

    void LeakCheck::ask()
    {
#ifdef KPXC_FEATURE_NETWORK
        while (m_running && m_open.size() < AtOnce && !m_questions.isEmpty()) {
            const auto question = m_questions.takeFirst();
            const auto password = question.entry ? question.entry->password() : QString();
            if (password.isEmpty()
                || detail::saltedPasswordHash(m_found.salt, detail::passwordBytes(password)) != question.hash) {
                // The item went or has a new password by now.
                ++m_done;
                continue;
            }
            auto* download = new HibpDownloader(this);
            m_open.append(download);
            connect(download, &HibpDownloader::hibpResult, this,
                    [this, download, hash = question.hash](const QString&, int count) {
                        if (count > 0) {
                            m_found.hashes.insert(hash);
                        }
                        ++m_done;
                        m_open.removeOne(download);
                        download->deleteLater();
                        emit changed();
                        ask();
                    });
            // The message of the network can hold the address that was asked for, so it is never shown.
            connect(download, &HibpDownloader::fetchFailed, this, [this] { finish(true); });
            download->add(password);
            download->validate();
        }
#endif
        if (m_running && m_questions.isEmpty() && m_open.isEmpty()) {
            finish(false);
        }
    }

    void LeakCheck::finish(bool failed)
    {
        auto found = std::exchange(m_found, {});
        const QPointer<Analysis> analysis = m_analysis;
        stop();
        m_failed = failed;
        if (!failed && analysis) {
            found.checkedAt = QDateTime::currentDateTime();
            analysis->setLeaks(found);
        }
        emit changed();
    }
} // namespace Qafl::Watchtower
