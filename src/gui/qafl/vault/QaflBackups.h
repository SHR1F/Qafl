/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_BACKUPS_H
#define QAFL_BACKUPS_H

#include <QDateTime>
#include <QFileInfoList>
#include <QSharedPointer>
#include <QString>

#include <functional>

class CompositeKey;
class QObject;

// The backups of a vault: finding them, trying them, and putting one in the vault's place.
namespace Qafl::Backups
{
    // Newest first: beside the vault, in Qafl's own folder there, and where the setting puts them. This can
    // take a while on a slow drive, so it does not belong on the main thread.
    QFileInfoList find(const QString& vault, const QString& pattern);

    struct Offer
    {
        QString path; // empty when there is none
        QDateTime time;
        bool opens = false; // it was opened with the key that was given
    };
    // The newest one that opens with this key, or simply the newest when none does or it cannot be tried.
    // Looks off the main thread and answers on it, unless `asker` is gone by then.
    void findNewest(QObject* asker,
                    const QString& vault,
                    const QSharedPointer<const CompositeKey>& key,
                    std::function<void(const Offer&)> answer);

    struct Exchange
    {
        bool done = false;
        QString aside; // the file that was there, under its new name
    };
    // Puts a copy of the backup in the vault's place. What was there stays beside it, and the backup as it is.
    // Off the main thread as well.
    Exchange putInPlace(const QString& backup, const QString& vault);
    // A copy beside it to open and work in, so that neither the vault nor the backup changes. Empty when
    // that was not possible.
    QString copyToWorkOn(const QString& backup);
} // namespace Qafl::Backups

#endif // QAFL_BACKUPS_H
