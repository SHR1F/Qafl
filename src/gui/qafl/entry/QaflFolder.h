/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef QAFL_FOLDER_H
#define QAFL_FOLDER_H

#include <functional>

class DatabaseWidget;
class Group;

// A folder in one small window: its name and where it is. What few people change is one press further down.
namespace Qafl::Folder
{
    // `inside` is the folder it goes into, or none for the vault's own first folder. `finished` says whether it
    // was saved.
    void edit(DatabaseWidget* database,
              Group* folder,
              Group* inside,
              bool isNew,
              const std::function<void(bool)>& finished);
} // namespace Qafl::Folder

#endif // QAFL_FOLDER_H
