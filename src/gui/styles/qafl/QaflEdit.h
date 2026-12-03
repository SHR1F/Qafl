/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <functional>
#include <QList>

class DatabaseWidget;
class Entry;
class EditWidget;
class MainWindow;
class QWidget;

namespace Qafl::Edit
{
    void styleFullEditor(EditWidget* editor);
    bool beginInPlace(DatabaseWidget* database, Entry* entry, std::function<void()> openFullEditor);
    bool isEditing(const DatabaseWidget* database);
    bool isModified(const DatabaseWidget* database);
    bool deferSearchRefresh(DatabaseWidget* database);
    QList<QWidget*> focusOrder(const DatabaseWidget* database);
    bool allowLeaving(DatabaseWidget* database);
    bool allowEntrySelection(DatabaseWidget* database, Entry* entry);
    bool allowGroupSelection(DatabaseWidget* database);
    bool allowSettings(DatabaseWidget* database, MainWindow* window);
    void clear(DatabaseWidget* database);
}
