/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef QAFL_SITELOGOS_H
#define QAFL_SITELOGOS_H

#include "config-keepassx.h"

#ifdef KPXC_FEATURE_NETWORK

class DatabaseWidget;
class Entry;
class QString;
class QUrl;

namespace Qafl::SiteLogos
{
    void install(DatabaseWidget* databaseWidget);
    bool isSameOrigin(const QUrl& origin, const QUrl& candidate);
    bool canFetchForVault(DatabaseWidget* databaseWidget);
    bool canFetchForEntry(DatabaseWidget* databaseWidget, const Entry* entry);
    void fetchForEntry(DatabaseWidget* databaseWidget, Entry* entry);
    void backfillVault(DatabaseWidget* databaseWidget);
    QString backfillTitle();
    void clearLogoCache();
    void setAllowLoopbackForTesting(bool allow);
} // namespace Qafl::SiteLogos

#endif // KPXC_FEATURE_NETWORK

#endif // QAFL_SITELOGOS_H
