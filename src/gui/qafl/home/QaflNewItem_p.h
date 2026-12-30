/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_NEW_ITEM_P_H
#define QAFL_NEW_ITEM_P_H

#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/home/QaflPaste.h"

#include <QList>
#include <QPair>

namespace Qafl::NewItem
{
    // What the new item starts with. Its page opens with it, and nothing is saved before the person says so.
    struct Draft
    {
        int type = 0;
        QString title;
        QString url;
        QString username;
        QString password;
        QString code;
        QString notes;
        QList<QPair<QString, QString>> fields;
    };

    Draft draftOf(const Paste::Sorted& found);
    void start(QAction* newEntry, const Draft& draft);
    void installPicker(QToolButton* anchor, QAction* newEntry, QAction* import);
} // namespace Qafl::NewItem

#endif // QAFL_NEW_ITEM_P_H
