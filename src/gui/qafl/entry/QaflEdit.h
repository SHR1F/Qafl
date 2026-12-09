/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "gui/entry/EditEntryWidget.h"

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
    void openFullEditor(DatabaseWidget* database, EditEntryWidget::Page page = EditEntryWidget::Page::Main);
    bool beginInPlace(DatabaseWidget* database,
                      Entry* entry,
                      std::function<void()> openFullEditor,
                      bool create = false,
                      std::function<void(bool)> finishCreate = {});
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
