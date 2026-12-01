/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SETTINGS_IMPORT_H
#define QAFL_SETTINGS_IMPORT_H

#include <QPair>
#include <QString>

#include <functional>

namespace Qafl::SettingsImport
{
    bool importFromKeePassXC(const std::function<bool()>& confirmImport);
    bool importSettings(const QPair<QString, QString>& legacyDirs,
                        const QPair<QString, QString>& qaflDirs,
                        const std::function<bool()>& confirmImport);
}

#endif // QAFL_SETTINGS_IMPORT_H
