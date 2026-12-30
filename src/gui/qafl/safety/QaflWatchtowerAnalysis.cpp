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

#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PasswordHealth.h"
#include "crypto/Random.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "format/KeePass2.h"
#include "gui/CategoryListWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/reports/ReportsDialog.h"

#ifdef KPXC_FEATURE_NETWORK
#include "networking/HibpDownloader.h"
#endif

#include <QAbstractListModel>
#include <QHostAddress>
#include <QUrl>
#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFutureWatcher>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPersistentModelIndex>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QStyleOptionButton>
#include <QtConcurrent/qtconcurrentrun.h>

#include <algorithm>
#include <atomic>
#include <limits>
#include <optional>
#include <utility>

#include "gui/qafl/safety/QaflWatchtower_p.h"

static void initQaflSites()
{
    Q_INIT_RESOURCE(qaflsites);
}

namespace Qafl::Watchtower
{
    namespace detail
    {
        QString entryTitle(const Entry* entry, const Database& database)
        {
            const auto key = EntryAttributes::TitleKey;
            const auto* attributes = entry->attributes();
            const auto title = database.metadata()->protectTitle() || attributes->isProtected(key)
                                   ? QString()
                                   : attributes->value(key);
            return title.trimmed().isEmpty() ? Text::tr("Untitled") : title;
        }

        QString entryUsername(const Entry* entry, const Database& database)
        {
            const auto key = EntryAttributes::UserNameKey;
            const auto* attributes = entry->attributes();
            return config()->get(Config::GUI_HideUsernames).toBool() || database.metadata()->protectUsername()
                           || attributes->isProtected(key)
                       ? QString()
                       : attributes->value(key);
        }

        // Hash the UTF-16 bytes so reuse compares the exact stored value.
        QByteArray saltedPasswordHash(const QByteArray& salt, QByteArrayView password)
        {
            QCryptographicHash hash(QCryptographicHash::Sha256);
            hash.addData(salt);
            hash.addData(password);
            return hash.result();
        }

        QByteArrayView passwordBytes(const QString& password)
        {
            return {reinterpret_cast<const char*>(password.constData()), password.size() * qsizetype(sizeof(QChar))};
        }

        bool isLogin(const Entry* entry)
        {
            static const int login = NewItem::typeIndex(u"login");
            return entry && NewItem::detectTypeIndex(entry) == login;
        }
    } // namespace detail

    using detail::entryTitle;
    using detail::indexOf;
    using detail::passwordBytes;
    using detail::saltedPasswordHash;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        struct EntrySnapshot
        {
            QByteArray password;
            QString title;
            QString url;
            QDateTime expiry;
            QDateTime passwordChanged;
            bool excludeFromReports = false;
            bool hasTotp = false;
            bool hasPasskey = false;
            bool passwordReference = false;
            int typeIndex = -1;
            int recoveryRemaining = -1;
            int recoveryTotal = 0;
        };

        struct Snapshot
        {
            QList<EntrySnapshot> entries;
            QByteArray salt;
            QDateTime now;
            int loginType = -1;
            Leaks leaks;

            ~Snapshot()
            {
                wipePasswords();
            }

            void wipePasswords()
            {
                for (auto& entry : entries) {
                    entry.password.fill(0);
                    entry.password.clear();
                }
            }
        };

        // Only the GUI owns these handles. A worker refers to entries by snapshot index.
        struct EntryHandle
        {
            QPointer<Entry> entry;
            QUuid uuid;
        };

        void snapshotEntry(Snapshot& snapshot, QList<EntryHandle>& handles, Entry* entry, const Database& database)
        {
            if (entry->isRecycled()) {
                return;
            }
            handles.append({entry, entry->uuid()});
            EntrySnapshot values;
            values.title = entryTitle(entry, database);
            values.excludeFromReports = entry->excludeFromReports();
            if (!values.excludeFromReports) {
                const auto password = entry->password();
                const auto bytes = passwordBytes(password);
                values.password = QByteArray(bytes.data(), bytes.size());
                values.passwordReference = entry->isAttributeReference(EntryAttributes::PasswordKey);
                // Derive the change timestamp from history here; old passwords need not leave the GUI thread.
                if (!values.password.isEmpty() && !values.passwordReference) {
                    values.passwordChanged = passwordChangedAt(entry);
                }
                const auto& time = entry->timeInfo();
                if (time.expires()) {
                    values.expiry = time.expiryTime();
                }
                values.url = entry->attributes()->value(EntryAttributes::URLKey);
                values.hasTotp = entry->hasTotp();
                values.hasPasskey = entry->hasPasskey();
                values.typeIndex = NewItem::detectTypeIndex(entry);
                recoveryCodeStats(entry, values.recoveryRemaining, values.recoveryTotal);
            }
            snapshot.entries.append(std::move(values));
        }

        struct Finding
        {
            int entryIndex;
            int cluster = 0;
            QString reason;
            bool suggestTotp = false;
            bool suggestPasskey = false;
            int clusterSize = 0;
            bool plainHttp = false;
        };

        struct AnalysisResult
        {
            Report report;
            std::array<QList<Finding>, CategoryCount> findings;
            QList<int> affectedIndexes;
            QDateTime validUntil;
        };

            struct PasswordFacts
            {
                int cluster;
                int count;
                Strength strength;
                QString family;
                bool mixedFamily = false;
                bool leaked = false;
            };

            /// Sorts the entries of a detached vault snapshot into the Safety check categories (reused, weak,
            /// expired, expiring, old, upgrades) and records how long the result stays valid. Works only on the
            /// snapshot, never on live database objects, so it can run on a worker thread.
            AnalysisResult analyzeSnapshot(Snapshot& snapshot,
                                           const std::atomic<quint64>* generation = nullptr,
                                           quint64 revision = 0)
            {
                const auto canceled = [generation, revision] {
                    return generation && generation->load(std::memory_order_relaxed) != revision;
                };

                AnalysisResult result;
            QHash<QByteArray, PasswordFacts> passwords;
            QList<PasswordFacts> factsByEntry;
            factsByEntry.reserve(snapshot.entries.size());
            QList<QByteArray> hashes;
            hashes.reserve(snapshot.entries.size());
            for (const auto& entry : std::as_const(snapshot.entries)) {
                if (canceled()) {
                    snapshot.wipePasswords();
                    return {};
                }
                QByteArray hash;
                if (!entry.password.isEmpty() && !entry.passwordReference) {
                    hash = saltedPasswordHash(snapshot.salt, entry.password);
                    const QString fam = sharedCredentialFamily(entry.url);
                    auto facts = passwords.find(hash);
                    if (facts == passwords.end()) {
                        const auto password = QString::fromRawData(
                            reinterpret_cast<const QChar*>(entry.password.constData()),
                            entry.password.size() / qsizetype(sizeof(QChar)));
                        const auto strength = strengthOf(PasswordHealth(password));
                        const auto& leaks = snapshot.leaks;
                        const bool leaked = !leaks.hashes.isEmpty()
                                            && leaks.hashes.contains(saltedPasswordHash(leaks.salt, entry.password));
                        facts = passwords.insert(hash,
                                                 {static_cast<int>(passwords.size()) + 1,
                                                  0,
                                                  strength,
                                                  fam,
                                                  fam.isEmpty(),
                                                  leaked});
                    } else if (facts->family.isEmpty() || fam != facts->family) {
                        facts->mixedFamily = true;
                    }
                    ++facts->count;
                }
                hashes.append(std::move(hash));
            }
            for (auto it = passwords.begin(); it != passwords.end(); ++it) {
                if (it->count > 1 && !it->mixedFamily && !it->family.isEmpty()) {
                    it->count = 1;
                }
            }
            // The report and the remaining analysis carry only derived data.
            for (const auto& hash : std::as_const(hashes)) {
                factsByEntry.append(passwords.value(hash, {0, 0, Strength::Excellent, {}, false, false}));
            }
            const auto expiresSoon = snapshot.now.addDays(ExpiringWithinDays);
            const auto nextTransition = [&](const QDateTime& when) {
                if (when > snapshot.now && (!result.validUntil.isValid() || when < result.validUntil)) {
                    result.validUntil = when;
                }
            };
            const auto append = [&](Category category, Finding finding) {
                result.findings[indexOf(category)].append(std::move(finding));
            };

            for (int i = 0; i < snapshot.entries.size(); ++i) {
                if (canceled()) {
                    snapshot.wipePasswords();
                    return {};
                }
                const auto& entry = std::as_const(snapshot.entries).at(i);
                if (entry.excludeFromReports) {
                    append(Category::Ignored, {i, 0, {}});
                    continue;
                }

                bool open = false; // a place to close; the rest is advice
                if (entry.expiry.isValid()) {
                    nextTransition(entry.expiry.addDays(-ExpiringWithinDays));
                    nextTransition(entry.expiry);
                    if (entry.expiry <= expiresSoon) {
                        const bool expired = entry.expiry <= snapshot.now;
                        append(expired ? Category::Expired : Category::Expiring,
                               {i, 0, (expired ? Text::tr("Expired %1") : Text::tr("Expires on %1"))
                                          .arg(formatDate(entry.expiry))});
                        open = true;
                    }
                }

                bool upgrade = false;
                if (entry.typeIndex == snapshot.loginType
                    && (!entry.password.isEmpty() || entry.hasTotp || entry.hasPasskey)) {
                    const auto site = siteForWebsite(entry.url);
                    const bool totp = site.totp && !entry.hasTotp;
                    const bool passkey = site.passkey && !entry.hasPasskey;
                    upgrade = totp || passkey;
                    if (upgrade) {
                        append(Category::Upgrades, {i, 0, {}, totp, passkey});
                    }
                    if (!entry.password.isEmpty() && usesPlainHttp(entry.url)) {
                        append(Category::Upgrades, {i, 0, Text::tr("Website uses http, not https"), false, false, 0, true});
                        upgrade = true;
                    }
                }
                const bool lowRecovery = entry.recoveryTotal > 0 && entry.recoveryRemaining <= 2;
                if (lowRecovery) {
                    const QString recoveryReason = entry.recoveryRemaining == 0
                        ? Text::tr("No recovery codes left")
                        : Text::tr("Only %n recovery code(s) left", nullptr, entry.recoveryRemaining);
                    append(Category::Upgrades, {i, 0, recoveryReason, false, false});
                }

                const auto& facts = factsByEntry.at(i);
                if (facts.count > 1) {
                    append(Category::Reused, {i, facts.cluster, {}, false, false, facts.count});
                    open = true;
                }
                if (facts.strength <= Strength::Weak) {
                    const QString reason = facts.strength == Strength::VeryWeak
                                               ? Text::tr("Very weak")
                                               : Text::tr("Weak");
                    append(Category::Weak, {i, 0, reason});
                    open = true;
                }
                if (facts.leaked) {
                    append(Category::Breached, {i});
                    open = true;
                }
                if (open) {
                    result.affectedIndexes.append(i);
                }

                const auto oldAt = entry.passwordChanged.addDays(OldAfterDays);
                const bool old = oldAt.isValid() && oldAt < snapshot.now;
                nextTransition(oldAt.addMSecs(1));
                if (old) {
                    append(Category::Old, {i, 0, Text::tr("Not changed since %1").arg(formatDate(entry.passwordChanged))});
                }
                result.report.attention += open || old || upgrade || lowRecovery;
                result.report.eligible += !entry.password.isEmpty();
            }
            snapshot.wipePasswords();

            for (auto& findings : result.findings) {
                if (canceled()) {
                    return {};
                }
                std::stable_sort(findings.begin(), findings.end(), [&](const Finding& lhs, const Finding& rhs) {
                    if (lhs.cluster != rhs.cluster) {
                        return lhs.cluster < rhs.cluster;
                    }
                    const auto& entries = std::as_const(snapshot.entries);
                    return QString::localeAwareCompare(entries.at(lhs.entryIndex).title,
                                                       entries.at(rhs.entryIndex).title) < 0;
                });
            }
            const auto& reused = result.findings[indexOf(Category::Reused)];
            int largestCluster = 0;
            for (int i = 0; i < reused.size();) {
                const auto size = reused.at(i).clusterSize;
                result.report.reuseHeaders.append(i + static_cast<int>(result.report.reuseHeaders.size()));
                if (size > largestCluster) {
                    result.report.priorityReuseIndex = i;
                    largestCluster = size;
                }
                i += size;
            }
            return result;
        }

        Report attachEntries(AnalysisResult result, const QList<EntryHandle>& handles)
        {
            for (std::size_t category = 0; category < CategoryCount; ++category) {
                auto& items = result.report.items[category];
                const auto& findings = result.findings[category];
                items.reserve(findings.size());
                for (const auto& finding : findings) {
                    const auto& handle = handles.at(finding.entryIndex);
                    Q_ASSERT(!handle.entry || handle.entry->uuid() == handle.uuid);
                    items.append({handle.entry, finding.cluster, finding.reason, finding.suggestTotp,
                                  finding.suggestPasskey, finding.clusterSize, finding.plainHttp});
                }
            }
            result.report.affectedEntries.reserve(result.affectedIndexes.size());
            for (const auto entryIndex : std::as_const(result.affectedIndexes)) {
                const auto& handle = handles.at(entryIndex);
                if (handle.entry) {
                    result.report.affectedEntries.insert(handle.uuid);
                }
            }
            result.report.uniqueAttention = static_cast<int>(result.report.affectedEntries.size());
            return std::move(result.report);
        }

        constexpr int RecheckMs = 600;

        bool isGone(const QPointer<Entry>& entry)
        {
            return !entry || !entry->group() || entry->isRecycled();
        }

        // Takes the items that were deleted out of a result. A password that nobody shares any more is not reused.
        bool dropGone(Report& report)
        {
            QSet<QUuid> kept;
            qsizetype dropped = 0;
            for (auto& items : report.items) {
                dropped += items.removeIf([](const Item& item) { return isGone(item.entry); });
            }
            auto& reused = report.items[indexOf(Category::Reused)];
            QHash<int, int> sizes;
            for (const auto& item : std::as_const(reused)) {
                ++sizes[item.cluster];
            }
            dropped += reused.removeIf([&](const Item& item) { return sizes.value(item.cluster) < 2; });
            if (dropped == 0) {
                return false;
            }
            report.reuseHeaders.clear();
            report.priorityReuseIndex = 0;
            int row = 0;
            for (qsizetype i = 0; i < reused.size(); ++i, ++row) {
                reused[i].clusterSize = sizes.value(reused.at(i).cluster);
                if (i == 0 || reused.at(i).cluster != reused.at(i - 1).cluster) {
                    report.reuseHeaders.append(row++);
                }
            }
            for (const auto category :
                 {Category::Reused, Category::Weak, Category::Breached, Category::Expired, Category::Expiring}) {
                for (const auto& item : report.of(category)) {
                    kept.insert(item.entry->uuid());
                }
            }
            report.affectedEntries.intersect(kept);
            report.uniqueAttention = static_cast<int>(report.affectedEntries.size());
            return true;
        }
    } // namespace

    QUrl websiteUrl(const QString& website)
    {
        const auto text = website.trimmed();
        if (text.isEmpty() || text.contains(u'{') || text.contains(u'}') || text.startsWith(u'/')) {
            return {};
        }
        QUrl url(text, QUrl::StrictMode);
        if (url.scheme().isEmpty() || (!text.contains(QStringLiteral("://")) && url.host().isEmpty())) {
            url = QUrl(QStringLiteral("https://") + text, QUrl::StrictMode);
        }
        if (!url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http")
            || !url.host().contains(u'.') || !url.userInfo().isEmpty()) {
            return {};
        }
        return url;
    }

    QString sharedCredentialFamily(const QString& website)
    {
        const QUrl url = websiteUrl(website);
        if (!url.isValid()) {
            return {};
        }
        QString host = url.host().toLower();
        if (host.startsWith(QLatin1String("www."))) {
            host.remove(0, 4);
        }
        static const struct
        {
            const char* suffix;
            const char* family;
        } families[] = {
            {"google.com", "google"},
            {"youtube.com", "google"},
            {"gmail.com", "google"},
            {"googleusercontent.com", "google"},
            {"microsoft.com", "microsoft"},
            {"live.com", "microsoft"},
            {"outlook.com", "microsoft"},
            {"office.com", "microsoft"},
            {"microsoftonline.com", "microsoft"},
            {"xbox.com", "microsoft"},
            {"apple.com", "apple"},
            {"icloud.com", "apple"},
            {"facebook.com", "meta"},
            {"instagram.com", "meta"},
            {"messenger.com", "meta"},
            {"threads.net", "meta"},
            {"amazon.com", "amazon"},
            {"aws.amazon.com", "amazon"},
            {"audible.com", "amazon"},
            {"proton.me", "proton"},
            {"protonmail.com", "proton"},
        };
        for (const auto& entry : families) {
            const QLatin1String suffix(entry.suffix);
            if (host == suffix || host.endsWith(QLatin1Char('.') + suffix)) {
                return QString::fromLatin1(entry.family);
            }
        }
        return {};
    }

    Site siteForWebsite(const QString& website)
    {
        static const auto sites = [] {
            initQaflSites();
            QHash<QByteArray, Site> directory;
            QFile file(QStringLiteral(":/qafl/sites/2fa-passkeys.json"));
            if (file.open(QIODevice::ReadOnly)) {
                const auto records = QJsonDocument::fromJson(file.readAll()).object().value("sites").toObject();
                for (auto it = records.begin(); it != records.end(); ++it) {
                    const auto row = it.value().toObject();
                    directory.insert(it.key().toLatin1(),
                                     {row.value("totp").toBool(),
                                      row.value("passkey").toBool(),
                                      QUrl(row.value("security").toString()),
                                      QUrl(row.value("changePassword").toString())});
                }
            }
            return directory;
        }();
        auto host = QUrl::toAce(websiteUrl(website).host()).toLower();
        if (host.endsWith('.')) {
            host.chop(1);
        }
        for (auto dot = host.indexOf('.'); dot >= 0; dot = host.indexOf('.')) {
            const auto site = sites.constFind(host);
            if (site != sites.cend()) {
                return *site;
            }
            host.remove(0, dot + 1);
        }
        return {};
    }

    Survival vaultSurvival(const Database& database)
    {
        const auto kdf = database.kdf();
        const auto argon2 = qSharedPointerDynamicCast<Argon2Kdf>(kdf);
        // A local baseline for memory-hard settings, independent of the machine's timing or tuning.
        const bool strong = argon2 && argon2->memory() >= Argon2Kdf::toKibibytes(64) && argon2->rounds() >= 3;
        return {KeePass2::cipherToString(database.cipher()),
                KeePass2::kdfToString(kdf ? kdf->uuid() : QUuid()),
                strong,
                config()->get(Config::BackupBeforeSave).toBool()};
    }

    Strength strengthOf(const PasswordHealth& health)
    {
        switch (health.quality()) {
        case PasswordHealth::Quality::Bad:
        case PasswordHealth::Quality::Poor: return Strength::VeryWeak;
        case PasswordHealth::Quality::Weak: return Strength::Weak;
        case PasswordHealth::Quality::Good: return Strength::Good;
        case PasswordHealth::Quality::Excellent: return Strength::Excellent;
        }
        return Strength::VeryWeak;
    }

    bool countsForReuse(const Entry* entry, const QString& password)
    {
        // Password references always start with an opening brace. Skip matching ordinary passwords.
        return !password.isEmpty() && !entry->isRecycled()
               && (!password.contains(QLatin1Char('{')) || !entry->isAttributeReference(EntryAttributes::PasswordKey));
    }

    QString reuseText(int count)
    {
        return Text::tr("Used in %n item(s)", nullptr, count);
    }

    QString attentionText(int count)
    {
        return count == 0 ? Text::tr("Nothing urgent") : Text::tr("%n place(s) to close", nullptr, count);
    }

    bool usesPlainHttp(const QString& url)
    {
        const QUrl parsed(url.trimmed());
        if (!parsed.isValid() || parsed.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) != 0) {
            return false;
        }
        const QString host = parsed.host().toLower();
        if (host.isEmpty() || !host.contains(QLatin1Char('.')) || host == QLatin1String("localhost")
            || host.endsWith(QLatin1String(".localhost")) || host.endsWith(QLatin1String(".local"))
            || host.endsWith(QLatin1String(".lan")) || host.endsWith(QLatin1String(".internal"))
            || host.endsWith(QLatin1String(".home.arpa"))) {
            return false;
        }
        QHostAddress address;
        if (address.setAddress(host)) {
            // Any typed IP address is left alone: routers and home servers rarely offer https.
            return false;
        }
        return true;
    }

    QString httpsVersion(const QString& url)
    {
        if (!usesPlainHttp(url)) {
            return {};
        }
        const QString trimmed = url.trimmed();
        return QStringLiteral("https") + trimmed.mid(trimmed.indexOf(QLatin1Char(':')));
    }

    QDateTime passwordChangedAt(const Entry* entry)
    {
        const auto current = entry->password();
        const auto& history = entry->historyItems(); // oldest to newest
        for (qsizetype i = history.size() - 1; i >= 0; --i) {
            if (history[i]->password() != current) {
                // The version after this one is the first that carries the current password.
                const auto changed = i + 1 < history.size() ? history[i + 1]->timeInfo().lastModificationTime()
                                                            : entry->timeInfo().lastModificationTime();
                return changed.isValid() ? changed : entry->timeInfo().creationTime();
            }
        }
        return entry->timeInfo().creationTime();
    }

    QList<RecoveryCodeItem> parseRecoveryCodes(const QString& raw)
    {
        QList<RecoveryCodeItem> items;
        const auto lines = raw.split(QLatin1Char('\n'));
        for (const QString& line : lines) {
            const QString trimmed = line.trimmed();
            if (trimmed.isEmpty()) {
                continue;
            }
            if (trimmed.startsWith(QLatin1String("[x]"), Qt::CaseInsensitive)) {
                const QString code = trimmed.mid(3).trimmed();
                if (!code.isEmpty()) {
                    items.append({code, true});
                }
            } else if (trimmed.startsWith(QLatin1String("[ ]"))) {
                const QString code = trimmed.mid(3).trimmed();
                if (!code.isEmpty()) {
                    items.append({code, false});
                }
            } else {
                items.append({trimmed, false});
            }
        }
        return items;
    }

    QString serializeRecoveryCodes(const QList<RecoveryCodeItem>& items)
    {
        QStringList lines;
        lines.reserve(items.size());
        for (const auto& item : items) {
            const QString clean = item.code.trimmed();
            if (!clean.isEmpty()) {
                lines.append((item.used ? QStringLiteral("[x] ") : QStringLiteral("[ ] ")) + clean);
            }
        }
        return lines.join(QLatin1Char('\n'));
    }

    bool recoveryCodeStats(const Entry* entry, int& remainingOut, int& totalOut)
    {
        remainingOut = -1;
        totalOut = 0;
        if (!entry || !entry->attributes()) {
            return false;
        }
        const auto key = QString::fromLatin1(RecoveryCodesAttribute);
        if (!entry->attributes()->contains(key)) {
            return false;
        }
        const auto items = parseRecoveryCodes(entry->attributes()->value(key));
        totalOut = static_cast<int>(items.size());
        if (totalOut == 0) {
            return false;
        }
        int remaining = 0;
        for (const auto& item : items) {
            if (!item.used) {
                ++remaining;
            }
        }
        remainingOut = remaining;
        return true;
    }

    Report analyze(const QSharedPointer<Database>& database, const QDateTime& now)
    {
        if (!database || !database->rootGroup()) {
            return {};
        }
        Snapshot snapshot;
        snapshot.salt = randomGen()->randomArray(32);
        snapshot.now = now;
        snapshot.loginType = NewItem::typeIndex(u"login");
        QList<EntryHandle> handles;
        const auto entries = database->rootGroup()->entriesRecursive();
        for (auto* entry : entries) {
            snapshotEntry(snapshot, handles, entry, *database);
        }
        return attachEntries(analyzeSnapshot(snapshot), handles);
    }

    struct Analysis::State
    {
        Database* database = nullptr;
        QPointer<const Group> root;
        std::unique_ptr<QObject> groupConnections;
        QTimer work;
        QTimer expiry;
        std::shared_ptr<std::atomic<quint64>> generation = std::make_shared<std::atomic<quint64>>(0);
        quint64 revision = 0;
        std::optional<Report> report;
        std::shared_ptr<Snapshot> snapshot;
        QList<Entry*> pending;
        QList<EntryHandle> handles;
        qsizetype cursor = 0;
        QTimer recheck;
        bool running = false;
        bool outdated = false;
        bool keepFresh = false;
        Leaks leaks;
    };

    Analysis* Analysis::forDatabase(Database* database)
    {
        if (!database) {
            return nullptr;
        }
        auto* analysis = database->findChild<Analysis*>(QString(), Qt::FindDirectChildrenOnly);
        return analysis ? analysis : new Analysis(database);
    }

    const Report* Analysis::shownReport(const Database* database)
    {
        const auto* analysis = database ? database->findChild<Analysis*>(QString(), Qt::FindDirectChildrenOnly)
                                        : nullptr;
        return analysis ? analysis->shown() : nullptr;
    }

    Analysis::Analysis(Database* database)
        : QObject(database)
        , m_state(std::make_unique<State>())
    {
        auto& state = *m_state;
        state.database = database;
        state.revision = database->dirtyRevision();
        state.work.setSingleShot(true);
        state.expiry.setSingleShot(true);
        state.expiry.setTimerType(Qt::PreciseTimer);
        state.recheck.setSingleShot(true);
        state.recheck.setInterval(RecheckMs);
        connect(&state.recheck, &QTimer::timeout, this, [this] { request(); });
        connect(&state.work, &QTimer::timeout, this, [this] {
            if (m_state->snapshot) {
                collect();
            } else {
                start();
            }
        });
        connect(&state.expiry, &QTimer::timeout, this, &Analysis::outdate);
        connect(database, &Database::databaseDiscarded, this, &Analysis::clear);
        connect(database, &Database::modified, this, [this] {
            if (m_state->revision != m_state->database->dirtyRevision()) {
                outdate();
            }
        });
        const auto topologyChanged = [this] {
            watchGroups();
            outdate();
        };
        connect(database, &Database::groupAdded, this, topologyChanged);
        connect(database, &Database::groupRemoved, this, topologyChanged);
        connect(database, &Database::groupMoved, this, topologyChanged);
        connect(database, &Database::groupDataChanged, this, &Analysis::outdate);
        connect(database->metadata(), &ModifiableObject::modified, this, &Analysis::outdate);
        watchGroups();
    }

    Analysis::~Analysis()
    {
        m_state->generation->fetch_add(1, std::memory_order_relaxed);
    }

    void Analysis::watchGroups()
    {
        auto& state = *m_state;
        state.groupConnections = std::make_unique<QObject>();
        state.root = state.database->rootGroup();
        if (!state.root) {
            return;
        }
        auto* receiver = state.groupConnections.get();
        connect(state.root.data(), &QObject::destroyed, receiver, [this] { clear(); });
        for (const auto* group : state.root->groupsRecursive(true)) {
            connect(group, &Group::entryModified, receiver, [this] { outdate(); });
            connect(group, &Group::entryAdded, receiver, [this] { outdate(); });
            connect(group, &Group::entryRemoved, receiver, [this] { outdate(); });
        }
    }

    const Report* Analysis::shown() const
    {
        const auto& state = *m_state;
        return state.report && state.root && state.root == state.database->rootGroup() ? &*state.report : nullptr;
    }

    const Report* Analysis::latest() const
    {
        const auto& state = *m_state;
        return state.report && !state.outdated && state.root && state.root == state.database->rootGroup()
                       && state.revision == state.database->dirtyRevision()
                   ? &*state.report
                   : nullptr;
    }

    // The vault changed: what was found stays on screen until the next check is done, without the items that went.
    void Analysis::outdate()
    {
        auto& state = *m_state;
        if (!state.report || !state.root || state.root != state.database->rootGroup()) {
            clear();
        } else {
            const bool changed = state.running || !state.outdated;
            state.generation->fetch_add(1, std::memory_order_relaxed);
            state.revision = state.database->dirtyRevision();
            state.expiry.stop();
            state.work.stop();
            state.running = false;
            state.outdated = true;
            state.snapshot.reset();
            state.pending.clear();
            state.handles.clear();
            const bool shorter = dropGone(*state.report);
            if (changed || shorter) {
                emit reportChanged();
            }
            // An item that is being deleted right now still looks alive.
            QMetaObject::invokeMethod(
                this,
                [this] {
                    if (m_state->report && dropGone(*m_state->report)) {
                        emit reportChanged();
                    }
                },
                Qt::QueuedConnection);
        }
        if (state.keepFresh) {
            state.recheck.start();
        }
    }

    void Analysis::keepFresh()
    {
        auto& state = *m_state;
        state.keepFresh = true;
        if (!latest() && !state.running) {
            state.recheck.start();
        }
    }

    void Analysis::setLeaks(const Leaks& leaks)
    {
        outdate();
        m_state->leaks = leaks;
        request();
    }

    const Leaks& Analysis::leaks() const
    {
        return m_state->leaks;
    }

    void Analysis::clear()
    {
        auto& state = *m_state;
        state.leaks = {};
        const bool changed = state.running || state.report.has_value();
        state.recheck.stop();
        state.outdated = false;
        state.generation->fetch_add(1, std::memory_order_relaxed);
        state.revision = state.database->dirtyRevision();
        state.expiry.stop();
        state.work.stop();
        state.running = false;
        state.snapshot.reset();
        state.pending.clear();
        state.handles.clear();
        state.report.reset();
        if (changed) {
            emit reportChanged();
        }
    }

    bool Analysis::isRunning() const
    {
        return m_state->running;
    }

    void Analysis::request(bool refresh)
    {
        auto& state = *m_state;
        if (state.root != state.database->rootGroup()) {
            watchGroups();
            clear();
        } else if (state.revision != state.database->dirtyRevision()) {
            outdate();
        }
        state.recheck.stop();
        if (state.root && !state.running && (refresh || !latest())) {
            state.running = true;
            state.work.start(0);
        }
    }

    void Analysis::start()
    {
        auto& state = *m_state;
        if (!state.root) {
            clear();
            return;
        }
        state.revision = state.database->dirtyRevision();
        state.snapshot = std::make_shared<Snapshot>();
        state.snapshot->now = QDateTime::currentDateTime();
        state.snapshot->salt = randomGen()->randomArray(32);
        state.snapshot->loginType = NewItem::typeIndex(u"login");
        state.snapshot->leaks = state.leaks;
        state.pending = state.root->entriesRecursive();
        state.snapshot->entries.reserve(state.pending.size());
        state.handles.reserve(state.pending.size());
        state.cursor = 0;
        collect();
    }

    void Analysis::collect()
    {
        auto& state = *m_state;
        if (!state.root || state.root != state.database->rootGroup() || state.revision != state.database->dirtyRevision()) {
            outdate();
            return;
        }
        const auto end = qMin(state.cursor + 128, state.pending.size());
        for (; state.cursor < end; ++state.cursor) {
            snapshotEntry(*state.snapshot, state.handles, state.pending.at(state.cursor), *state.database);
        }
        if (state.cursor < state.pending.size()) {
            state.work.start(0);
            return;
        }
        state.pending.clear();
        const auto generation = state.generation->load(std::memory_order_relaxed);
        auto* watcher = new QFutureWatcher<AnalysisResult>(this);
        connect(watcher, &QFutureWatcher<AnalysisResult>::finished, this, [this, watcher, generation] {
            watcher->deleteLater();
            auto& currentState = *m_state;
            if (generation != currentState.generation->load(std::memory_order_relaxed)) {
                return;
            }
            if (!currentState.root || currentState.root != currentState.database->rootGroup()
                || currentState.revision != currentState.database->dirtyRevision()) {
                outdate();
                return;
            }
            auto result = watcher->result();
            const auto validUntil = result.validUntil;
            const auto milliseconds = QDateTime::currentDateTime().msecsTo(validUntil);
            if (validUntil.isValid() && milliseconds <= 0) {
                outdate();
                return;
            }
            currentState.report = attachEntries(std::move(result), currentState.handles);
            static quint64 serial = 0;
            currentState.report->serial = ++serial;
            currentState.outdated = false;
            currentState.handles.clear();
            currentState.running = false;
            if (validUntil.isValid()) {
                currentState.expiry.start(static_cast<int>(qMin<qint64>(milliseconds, std::numeric_limits<int>::max())));
            }
            emit reportChanged();
        });
        watcher->setFuture(QtConcurrent::run([snapshot = std::move(state.snapshot), token = state.generation, generation] {
            return analyzeSnapshot(*snapshot, token.get(), generation);
        }));
    }
} // namespace Qafl::Watchtower
