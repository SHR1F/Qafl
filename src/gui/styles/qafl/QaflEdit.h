/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <functional>

class DatabaseWidget;
class Entry;
class MainWindow;

namespace Qafl::Edit
{
    bool beginInPlace(DatabaseWidget* database, Entry* entry, std::function<void()> openFullEditor);
    bool isEditing(const DatabaseWidget* database);
    bool isModified(const DatabaseWidget* database);
    bool deferSearchRefresh(DatabaseWidget* database);
    bool moveFocus(DatabaseWidget* database, bool next);
    bool allowLeaving(DatabaseWidget* database);
    bool allowEntrySelection(DatabaseWidget* database, Entry* entry);
    bool allowGroupSelection(DatabaseWidget* database);
    bool allowSettings(DatabaseWidget* database, MainWindow* window);
    void clear(DatabaseWidget* database);
}
