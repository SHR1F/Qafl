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

#include "QaflBrowserSearch.h"

#include "BrowserService.h"
#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Global.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "core/Totp.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <algorithm>

namespace
{
    // Mirrors QaflLayout's reserved tag (detail::FavoriteTag in QaflLayout_p.h).
    const QString FavoriteTag = QStringLiteral("Favorite");

    // Arabic search normalisation, identical to the one EntrySearcher applies
    // to vault search terms and candidates (see normalizeArabicSearchText in
    // src/core/EntrySearcher.cpp). Keep the two in sync.
    bool hasArabicCodepoint(const QString& text)
    {
        for (const QChar ch : text) {
            const ushort u = ch.unicode();
            if (u >= 0x0600 && u <= 0x06FF) {
                return true;
            }
        }
        return false;
    }

    QString normalizeArabicSearchText(const QString& text)
    {
        if (!hasArabicCodepoint(text)) {
            return text;
        }
        QString out;
        out.reserve(text.size());
        for (const QChar ch : text) {
            const ushort u = ch.unicode();
            if ((u >= 0x064B && u <= 0x065F) || u == 0x0670 || u == 0x0640) {
                continue;
            }
            switch (u) {
            case 0x0622: // Alef Madda
            case 0x0623: // Alef Hamza Above
            case 0x0625: // Alef Hamza Below
            case 0x0671: // Alef Wasla
                out.append(QChar(0x0627));
                break;
            case 0x0629: // Teh Marbuta -> Heh
                out.append(QChar(0x0647));
                break;
            case 0x0649: // Alef Maksura -> Yeh
                out.append(QChar(0x064A));
                break;
            default:
                out.append(ch);
                break;
            }
        }
        return out;
    }

    QString normalizeForSearch(const QString& text)
    {
        return normalizeArabicSearchText(text.toLower());
    }

    QString databaseDisplayName(const QSharedPointer<Database>& db)
    {
        if (!db) {
            return {};
        }
        if (db->metadata()) {
            const auto name = db->metadata()->name();
            if (!name.isEmpty()) {
                return name;
            }
        }
        const auto filePath = db->filePath();
        if (!filePath.isEmpty()) {
            return QFileInfo(filePath).completeBaseName();
        }
        return {};
    }

    QString urlHost(const Entry* entry)
    {
        const auto url = entry->resolveMultiplePlaceholders(entry->url());
        if (url.isEmpty()) {
            return {};
        }
        const QUrl qurl = url.contains(QStringLiteral("://")) ? QUrl(url) : QUrl::fromUserInput(url);
        return qurl.host();
    }

    // Same visibility walk as BrowserService::searchEntries for one database:
    // recycled and hidden groups are skipped wholesale, key-restricted groups
    // need their key among the associated ids, and an entry's own
    // BrowserHideEntry only applies while the group setting inherits.
    QList<Entry*> visibleEntries(const QSharedPointer<Database>& db, const QStringList& associatedIds)
    {
        QList<Entry*> entries;
        auto* rootGroup = db ? db->rootGroup() : nullptr;
        if (!rootGroup) {
            return entries;
        }

        for (const auto& group : rootGroup->groupsRecursive(true)) {
            if (group->isRecycled()) {
                continue;
            }
            const auto groupHide = group->resolveCustomDataTriState(BrowserService::OPTION_HIDE_ENTRY);
            if (groupHide == Group::Enable) {
                continue;
            }
            const auto restrictKey = group->resolveCustomDataString(BrowserService::OPTION_RESTRICT_KEY);
            if (!restrictKey.isEmpty() && !associatedIds.contains(restrictKey)) {
                continue;
            }

            for (auto* entry : group->entries()) {
                if (entry->isRecycled()) {
                    continue;
                }
                if (groupHide == Group::Inherit && entry->customData()->contains(BrowserService::OPTION_HIDE_ENTRY)
                    && entry->customData()->value(BrowserService::OPTION_HIDE_ENTRY) == TRUE_STR) {
                    continue;
                }
                entries.append(entry);
            }
        }
        return entries;
    }

    struct Candidate
    {
        Entry* entry = nullptr;
        QSharedPointer<Database> database;
        QString databaseName;
        QString title;
        QString titleKey;
        QString uuidHex;
        bool favorite = false;
        int tier = 2;
    };

    QList<Candidate> collectCandidates(const QList<QSharedPointer<Database>>& databases, const StringPairList& keyList)
    {
        QList<Candidate> candidates;
        for (const auto& db : databases) {
            if (!db) {
                continue;
            }
            const auto ids = QaflBrowserSearch::associatedDatabaseIds(db, keyList);
            if (ids.isEmpty()) {
                continue;
            }
            const auto name = databaseDisplayName(db);
            for (auto* entry : visibleEntries(db, ids)) {
                Candidate candidate;
                candidate.entry = entry;
                candidate.database = db;
                candidate.databaseName = name;
                candidate.title = entry->resolveMultiplePlaceholders(entry->title());
                candidate.titleKey = candidate.title.toLower();
                candidate.uuidHex = entry->uuidToHex();
                candidate.favorite = QaflBrowserSearch::isFavorite(entry);
                candidates.append(candidate);
            }
        }
        return candidates;
    }

    bool titleLess(const Candidate& left, const Candidate& right)
    {
        const int byTitle = left.titleKey.compare(right.titleKey);
        if (byTitle != 0) {
            return byTitle < 0;
        }
        const int byDatabase = left.databaseName.toLower().compare(right.databaseName.toLower());
        if (byDatabase != 0) {
            return byDatabase < 0;
        }
        return left.uuidHex.compare(right.uuidHex) < 0;
    }
} // namespace

namespace QaflBrowserSearch
{
    int clampLimit(int limit)
    {
        return qBound(MinLimit, limit, MaxLimit);
    }

    bool isFavorite(const Entry* entry)
    {
        if (!entry) {
            return false;
        }
        for (const auto& tag : entry->tagList()) {
            if (tag.compare(FavoriteTag, Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
        return false;
    }

    QStringList associatedDatabaseIds(const QSharedPointer<Database>& db, const StringPairList& keyList)
    {
        QStringList ids;
        if (!db || !db->metadata() || !db->metadata()->customData()) {
            return ids;
        }
        for (const auto& keyPair : keyList) {
            const auto stored = db->metadata()->customData()->value(
                CustomData::getKeyWithPrefix(CustomData::BrowserKeyPrefix, keyPair.first));
            if (!stored.isEmpty() && keyPair.second == stored && !ids.contains(keyPair.first)) {
                ids.append(keyPair.first);
            }
        }
        return ids;
    }

    bool isDatabaseAssociated(const QSharedPointer<Database>& db, const StringPairList& keyList)
    {
        return !associatedDatabaseIds(db, keyList).isEmpty();
    }

    bool isVisibleToBrowser(const Entry* entry, const QStringList& associatedIds)
    {
        if (!entry || entry->isRecycled()) {
            return false;
        }
        auto* group = entry->group();
        if (!group || group->isRecycled()) {
            return false;
        }
        const auto groupHide = group->resolveCustomDataTriState(BrowserService::OPTION_HIDE_ENTRY);
        if (groupHide == Group::Enable) {
            return false;
        }
        const auto restrictKey = group->resolveCustomDataString(BrowserService::OPTION_RESTRICT_KEY);
        if (!restrictKey.isEmpty() && !associatedIds.contains(restrictKey)) {
            return false;
        }
        if (groupHide == Group::Inherit && entry->customData()->contains(BrowserService::OPTION_HIDE_ENTRY)
            && entry->customData()->value(BrowserService::OPTION_HIDE_ENTRY) == TRUE_STR) {
            return false;
        }
        return true;
    }

    QJsonObject entrySummary(const Entry* entry, const QSharedPointer<Database>& db)
    {
        QJsonObject summary;
        summary["uuid"] = entry->uuidToHex();
        summary["title"] = entry->resolveMultiplePlaceholders(entry->title());
        summary["username"] = entry->resolveMultiplePlaceholders(entry->username());
        summary["url"] = entry->resolveMultiplePlaceholders(entry->url());
        summary["group"] = entry->group() ? entry->resolveMultiplePlaceholders(entry->group()->name()) : QString();
        summary["database"] = databaseDisplayName(db);
        summary["hasTotp"] = entry->hasValidTotp();
        summary["hasPasskey"] = entry->hasPasskey();
        summary["favorite"] = isFavorite(entry);
        summary["expired"] = entry->isExpired();
        return summary;
    }

    QJsonArray search(const QList<QSharedPointer<Database>>& databases,
                      const StringPairList& keyList,
                      const QString& query,
                      int limit)
    {
        const int effectiveLimit = clampLimit(limit);
        auto candidates = collectCandidates(databases, keyList);
        const auto trimmedQuery = query.trimmed();

        QList<Candidate> ordered;
        if (trimmedQuery.isEmpty()) {
            QList<Candidate> favorites;
            QList<Candidate> rest;
            for (const auto& candidate : candidates) {
                (candidate.favorite ? favorites : rest).append(candidate);
            }
            std::sort(favorites.begin(), favorites.end(), titleLess);
            std::sort(rest.begin(), rest.end(), [](const Candidate& left, const Candidate& right) {
                const auto leftAccess = left.entry->timeInfo().lastAccessTime();
                const auto rightAccess = right.entry->timeInfo().lastAccessTime();
                if (leftAccess != rightAccess) {
                    return leftAccess > rightAccess;
                }
                return titleLess(left, right);
            });
            ordered = favorites + rest;
        } else {
            const auto normalizedQuery = normalizeForSearch(trimmedQuery);
            const auto tokens = normalizedQuery.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);

            QList<Candidate> matched;
            for (auto& candidate : candidates) {
                const auto normalizedTitle = normalizeForSearch(candidate.title);
                const auto normalizedUsername =
                    normalizeForSearch(candidate.entry->resolveMultiplePlaceholders(candidate.entry->username()));
                const auto normalizedHost = normalizeForSearch(urlHost(candidate.entry));
                QStringList normalizedTags;
                for (const auto& tag : candidate.entry->tagList()) {
                    normalizedTags.append(normalizeForSearch(tag));
                }

                const auto tokenMatches = [&](const QString& token) {
                    if (normalizedTitle.contains(token) || normalizedUsername.contains(token)
                        || normalizedHost.contains(token)) {
                        return true;
                    }
                    return std::any_of(normalizedTags.cbegin(), normalizedTags.cend(), [&token](const QString& tag) {
                        return tag.contains(token);
                    });
                };
                if (!std::all_of(tokens.cbegin(), tokens.cend(), tokenMatches)) {
                    continue;
                }

                candidate.tier = normalizedTitle.startsWith(normalizedQuery)
                                     ? 0
                                     : (normalizedTitle.contains(normalizedQuery) ? 1 : 2);
                matched.append(candidate);
            }

            std::sort(matched.begin(), matched.end(), [](const Candidate& left, const Candidate& right) {
                if (left.favorite != right.favorite) {
                    return left.favorite;
                }
                if (left.tier != right.tier) {
                    return left.tier < right.tier;
                }
                return titleLess(left, right);
            });
            ordered = matched;
        }

        QJsonArray summaries;
        for (const auto& candidate : ordered) {
            if (summaries.size() >= effectiveLimit) {
                break;
            }
            summaries.append(entrySummary(candidate.entry, candidate.database));
        }
        return summaries;
    }

    EntryFieldsResult fetchEntry(const QList<QSharedPointer<Database>>& databases,
                                 const StringPairList& keyList,
                                 const QString& uuid,
                                 const QStringList& fields)
    {
        EntryFieldsResult result;
        const auto entryUuid = Tools::hexToUuid(uuid);
        if (entryUuid.isNull()) {
            return result;
        }

        QSet<QString> requested;
        for (const auto& field : fields) {
            requested.insert(field);
        }

        for (const auto& db : databases) {
            if (!db || !db->rootGroup()) {
                continue;
            }
            const auto ids = associatedDatabaseIds(db, keyList);
            if (ids.isEmpty()) {
                continue;
            }
            auto* entry = db->rootGroup()->findEntryByUuid(entryUuid, true);
            if (!entry) {
                continue;
            }
            if (!isVisibleToBrowser(entry, ids)) {
                continue;
            }

            result.found = true;
            QJsonObject values;
            values["uuid"] = entry->uuidToHex();
            if (requested.contains(QStringLiteral("username"))) {
                values["username"] = entry->resolveMultiplePlaceholders(entry->username());
            }
            if (requested.contains(QStringLiteral("password"))) {
                values["password"] = entry->resolveMultiplePlaceholders(entry->password());
            }
            if (requested.contains(QStringLiteral("notes"))) {
                values["notes"] = entry->resolveMultiplePlaceholders(entry->notes());
            }
            if (requested.contains(QStringLiteral("totp")) && entry->hasValidTotp()) {
                const auto settings = entry->totpSettings();
                if (settings && settings->step > 0) {
                    const quint64 now = Clock::currentSecondsSinceEpoch();
                    bool valid = false;
                    const auto code = Totp::generateTotp(settings, &valid, now);
                    if (valid && !code.isEmpty()) {
                        values["totp"] = code;
                        values["totpPeriod"] = static_cast<int>(settings->step);
                        values["totpRemaining"] = static_cast<int>(settings->step - (now % settings->step));
                    }
                }
            }
            result.fields = values;
            return result;
        }
        return result;
    }

    QJsonObject capabilities()
    {
        QJsonArray features;
        features.append(QStringLiteral("search"));
        features.append(QStringLiteral("entry"));
        features.append(QStringLiteral("favorites"));

        QJsonObject result;
        result["protocol"] = 2;
        result["appVersion"] = QStringLiteral(KEEPASSXC_VERSION);
        result["features"] = features;
        return result;
    }
} // namespace QaflBrowserSearch
