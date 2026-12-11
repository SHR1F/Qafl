/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef KEEPASSXC_QAFLBROWSERSEARCH_H
#define KEEPASSXC_QAFLBROWSERSEARCH_H

#include "BrowserService.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSharedPointer>
#include <QStringList>

class Database;
class Entry;

// Search, ranking and secret-fetch logic for the protocol 2 actions
// (qafl-capabilities, qafl-search and qafl-entry). Kept free of any browser
// or GUI dependency so it can be tested directly on Database objects:
// callers pass the open, unlocked databases plus the client's association
// keys (the same {id, key} pairs get-logins carries).
namespace QaflBrowserSearch
{
    constexpr int MinLimit = 1;
    constexpr int MaxLimit = 50;
    constexpr int DefaultLimit = 10;

    int clampLimit(int limit);

    // The reserved Favorites tag, recognised exactly as QaflLayout does:
    // a tag equal to "Favorite" ignoring case (see QaflLayout::isFavoriteTag).
    bool isFavorite(const Entry* entry);

    // Ids from keyList that associate this client with db, using the same
    // check BrowserService applies for get-logins: the stored browser key
    // for the id must equal the presented key.
    QStringList associatedDatabaseIds(const QSharedPointer<Database>& db, const StringPairList& keyList);
    bool isDatabaseAssociated(const QSharedPointer<Database>& db, const StringPairList& keyList);

    // Whether get-logins would expose this entry: not recycled, not in a
    // hidden or key-restricted group, and not hidden by its own custom data.
    bool isVisibleToBrowser(const Entry* entry, const QStringList& associatedIds);

    // Exactly the EntrySummary fields of browser-extension/src/shared/contract.ts.
    // Never carries a secret.
    QJsonObject entrySummary(const Entry* entry, const QSharedPointer<Database>& db);

    // Ranked summaries across every associated database. An empty query
    // returns favourites first, then entries by last access time.
    QJsonArray search(const QList<QSharedPointer<Database>>& databases,
                      const StringPairList& keyList,
                      const QString& query,
                      int limit);

    struct EntryFieldsResult
    {
        bool found = false;
        QJsonObject fields;
    };

    // Only the requested fields ("username", "password", "totp", "notes").
    // Unknown, hidden and unassociated uuids all report found == false.
    EntryFieldsResult fetchEntry(const QList<QSharedPointer<Database>>& databases,
                                 const StringPairList& keyList,
                                 const QString& uuid,
                                 const QStringList& fields);

    QJsonObject capabilities();
} // namespace QaflBrowserSearch

#endif // KEEPASSXC_QAFLBROWSERSEARCH_H
