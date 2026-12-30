/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef QAFL_UNDO_H
#define QAFL_UNDO_H

#include <QList>
#include <QPointer>

#include <functional>

class DatabaseWidget;
class Entry;
class Group;
class QString;
class QWidget;

// What was just done can be taken back: the logo in the top bar says it with "Undo" beside it, and Ctrl+Z does
// the same. One thing at a time, for ten seconds, and never past a lock.
namespace Qafl::Undo
{
    // `where` is the vault or anything in it.
    void offer(QWidget* where, const QString& what, std::function<void()> back);
    // Items and a folder that went to Deleted.
    void offerItems(DatabaseWidget* vault, const QList<QPointer<Entry>>& moved);
    void offerFolder(DatabaseWidget* vault, Group* folder, Group* parent, int place);
} // namespace Qafl::Undo

#endif // QAFL_UNDO_H
