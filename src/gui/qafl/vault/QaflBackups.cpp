/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflBackups.h"

#include "cloud/BackupNames.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Tools.h"
#include "keys/CompositeKey.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QThread>

namespace Qafl::Backups
{
    namespace
    {
        // Each one takes as long as opening the vault does.
        constexpr int MostTried = 6;

        QString freeName(const QFileInfo& vault)
        {
            const auto stem = vault.dir().filePath(
                QStringLiteral("%1-damaged-%2")
                    .arg(vault.completeBaseName(),
                         QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
            auto name = stem + QStringLiteral(".kdbx");
            for (int number = 2; QFileInfo::exists(name); ++number) {
                name = QStringLiteral("%1-%2.kdbx").arg(stem).arg(number);
            }
            return name;
        }
    } // namespace

    QFileInfoList find(const QString& vault, const QString& pattern)
    {
        auto configured = Tools::substituteBackupFilePath(pattern, vault);
        if (!configured.isEmpty() && QDir::isRelativePath(configured)) {
            configured = QFileInfo(vault).dir().filePath(configured);
        }
        return Cloud::BackupNames::findBackups(vault, configured);
    }

    void findNewest(QObject* asker,
                    const QString& vault,
                    const QSharedPointer<const CompositeKey>& key,
                    std::function<void(const Offer&)> answer)
    {
        const auto pattern = config()->get(Config::BackupFilePathPattern).toString();
        // A hardware key would have to be touched for every one of them.
        const bool canTry = key && !key->isEmpty() && key->challengeResponseKeys().isEmpty();
        // Databases are made and unmade on the main thread, and only filled on the other one.
        QList<QSharedPointer<Database>> spare;
        for (int i = 0; canTry && i < MostTried; ++i) {
            spare.append(QSharedPointer<Database>::create());
        }
        const auto offer = QSharedPointer<Offer>::create();
        auto* here = QCoreApplication::instance()->thread();
        auto* worker = QThread::create([vault, pattern, key, spare, offer, here] {
            const auto found = find(vault, pattern);
            if (!found.isEmpty()) {
                *offer = {found.first().absoluteFilePath(), found.first().lastModified(), false};
            }
            for (int i = 0; i < qMin(found.size(), spare.size()); ++i) {
                if (spare[i]->open(found[i].absoluteFilePath(), key)) {
                    *offer = {found[i].absoluteFilePath(), found[i].lastModified(), true};
                    break;
                }
            }
            for (const auto& database : spare) {
                database->moveToThread(here);
            }
        });
        for (const auto& database : spare) {
            database->moveToThread(worker);
        }
        QObject::connect(worker, &QThread::finished, asker, [offer, answer = std::move(answer)] { answer(*offer); });
        // The last hold on the databases goes with the thread's own object, which belongs to the main thread.
        QObject::connect(worker, &QThread::finished, worker, [worker, spare] { worker->deleteLater(); });
        worker->start();
    }

    Exchange putInPlace(const QString& backup, const QString& vault)
    {
        // Behind a link, so that the link stays one.
        const QFileInfo place(QFileInfo(vault).canonicalFilePath());
        if (!place.isFile()) {
            return {};
        }
        const auto path = place.absoluteFilePath();
        const auto aside = freeName(place);
        if (!QFile::rename(path, aside)) {
            return {};
        }
        if (!QFile::copy(backup, path)) {
            QFile::remove(path);
            QFile::rename(aside, path);
            return {};
        }
        return {true, aside};
    }

    QString copyToWorkOn(const QString& backup)
    {
        const auto copy = Cloud::BackupNames::restoredCopyPath(backup);
        return QFile::copy(backup, copy) ? copy : QString();
    }
} // namespace Qafl::Backups
