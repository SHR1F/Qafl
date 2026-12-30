/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_CHANGE_H
#define QAFL_CHANGE_H

#include <QDateTime>
#include <QObject>
#include <QString>

class Database;
class DatabaseWidget;
class Entry;

namespace Qafl
{
    class Note;
}

// The guided change of one password (BUILD-PLAN.md step 8). The new password goes into the vault, beside the old
// one, the moment someone leaves for the site: the vault may lock behind the browser while the site already has the
// new one. It becomes the item's password when they say that it worked. The phone app does the same.
namespace Qafl::Change
{
    // Protected, and left out of every list of an item's fields. The phone app reads and writes the same name.
    inline constexpr auto NewPasswordAttribute = "Qafl new password";

    // A login with a password of its own that this vault may change.
    bool canChange(const Entry* entry);
    // The new password that waits for an answer, or an empty string.
    QString waitingPassword(const Entry* entry);
    // The first item of a vault that waits for an answer while no window for it is open.
    Entry* waitingIn(const Database* database);

    void open(DatabaseWidget* vault, Entry* entry);
    bool isOpenFor(const Entry* entry);
    // The site took it: the old password moves to the earlier versions, and an end date moves on.
    bool confirm(Entry* entry);
    void drop(Entry* entry);
    // As far away as the last end date was when its password was set, or a year. Invalid for an item without a
    // date, or with one that is not near yet.
    QDateTime renewedExpiry(const Entry* entry, const QDateTime& now);

    // "Did the new password work?", for the pages that show an item or the whole vault.
    void askIn(Note* note, const Entry* entry);

    // Says that a window for a change was opened or closed.
    class Notifier final : public QObject
    {
        Q_OBJECT

    signals:
        void changed();
    };
    Notifier* notifier();
} // namespace Qafl::Change

#endif // QAFL_CHANGE_H
