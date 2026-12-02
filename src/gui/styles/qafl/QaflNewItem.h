/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_NEW_ITEM_H
#define QAFL_NEW_ITEM_H

class QAction;
class Entry;
class QToolButton;

namespace Qafl::NewItem
{
    void install(QToolButton* anchor, QAction* newEntry, QAction* import);
    void applyPending(Entry* entry);
} // namespace Qafl::NewItem

#endif // QAFL_NEW_ITEM_H
