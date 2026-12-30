/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef QAFL_PASSKEYS_H
#define QAFL_PASSKEYS_H

#include <QList>

class Database;
class DatabaseWidget;
class Entry;

// The passkeys of the open vault in one small window: what there is, a copy of one, and one from a file.
namespace Qafl::Passkeys
{
    // By name, without what is in Deleted.
    QList<Entry*> all(const Database* vault);
    void open(DatabaseWidget* vault);
} // namespace Qafl::Passkeys

#endif // QAFL_PASSKEYS_H
