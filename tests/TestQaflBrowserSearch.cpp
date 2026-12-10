/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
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

#include "browser/BrowserAction.h"
#include "browser/BrowserMessageBuilder.h"
#include "browser/BrowserService.h"
#include "browser/QaflBrowserSearch.h"
#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Global.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"

#include <QJsonDocument>
#include <QSet>
#include <QTest>

namespace
{
    const QString VaultId = QStringLiteral("vault1");
    const QString VaultKey = QStringLiteral("key-one");

    QSharedPointer<Database> makeDatabase(const QString& name, const QString& associateId, const QString& associateKey)
    {
        auto db = QSharedPointer<Database>::create();
        if (!name.isEmpty()) {
            db->metadata()->setName(name);
        }
        if (!associateId.isEmpty()) {
            db->metadata()->customData()->set(CustomData::getKeyWithPrefix(CustomData::BrowserKeyPrefix, associateId),
                                              associateKey);
        }
        return db;
    }

    Group* makeGroup(Database* db, const QString& name, Group* parent = nullptr)
    {
        auto* group = new Group();
        group->setParent(parent ? parent : db->rootGroup());
        group->setName(name);
        return group;
    }

    Entry* makeEntry(Database* db,
                     const QString& title,
                     const QString& username = {},
                     const QString& url = {},
                     const QString& tags = {},
                     Group* group = nullptr)
    {
        auto* entry = new Entry();
        entry->setGroup(group ? group : db->rootGroup());
        entry->beginUpdate();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setUrl(url);
        if (!tags.isEmpty()) {
            entry->setTags(tags);
        }
        entry->endUpdate();
        return entry;
    }

    void setLastAccess(Entry* entry, const QDateTime& dateTime)
    {
        auto timeInfo = entry->timeInfo();
        timeInfo.setLastAccessTime(dateTime);
        entry->setTimeInfo(timeInfo);
    }

    QStringList titlesOf(const QJsonArray& summaries)
    {
        QStringList titles;
        for (const auto& summary : summaries) {
            titles.append(summary.toObject().value(QStringLiteral("title")).toString());
        }
        return titles;
    }

    QSet<QString> keysOf(const QJsonObject& object)
    {
        QSet<QString> keys;
        for (const auto& key : object.keys()) {
            keys.insert(key);
        }
        return keys;
    }
} // namespace

class TestQaflBrowserSearch : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
    }

    void rankingOrder()
    {
        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        makeEntry(db.data(), QStringLiteral("GitHub"), QStringLiteral("alice"), QStringLiteral("https://github.com"));
        makeEntry(db.data(),
                  QStringLiteral("My GitHub Mirror"),
                  QStringLiteral("bob"),
                  QStringLiteral("https://mirror.example"));
        makeEntry(
            db.data(), QStringLiteral("Zebra Mail"), QStringLiteral("gituser"), QStringLiteral("https://mail.example"));
        makeEntry(
            db.data(), QStringLiteral("Alpha Mail"), QStringLiteral("xgitx"), QStringLiteral("https://mail2.example"));
        makeEntry(db.data(),
                  QStringLiteral("FavGit Page"),
                  QStringLiteral("carol"),
                  QStringLiteral("https://fav.example"),
                  QStringLiteral("Favorite"));
        makeEntry(db.data(),
                  QStringLiteral("GitFav"),
                  QStringLiteral("dave"),
                  QStringLiteral("https://gitfav.example"),
                  QStringLiteral("favorite"));
        makeEntry(db.data(),
                  QStringLiteral("GitNear"),
                  QStringLiteral("erin"),
                  QStringLiteral("https://near.example"),
                  QStringLiteral("Favorites"));
        makeEntry(db.data(),
                  QStringLiteral("Photo Site"),
                  QStringLiteral("frank"),
                  QStringLiteral("https://photo.example"),
                  QStringLiteral("git;photos"));
        makeEntry(db.data(),
                  QStringLiteral("Bank Login"),
                  QStringLiteral("grace"),
                  QStringLiteral("https://git.bank.example"));
        auto* notesOnly = makeEntry(
            db.data(), QStringLiteral("Plain Notes"), QStringLiteral("heidi"), QStringLiteral("https://notes.example"));
        notesOnly->setNotes(QStringLiteral("git appears in notes only"));

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto summaries =
            QaflBrowserSearch::search({db}, keyList, QStringLiteral("git"), QaflBrowserSearch::MaxLimit);

        // Favourites first (the reserved "Favorite" tag, case-insensitive;
        // the plural "Favorites" does not count), then title prefix, then
        // title substring, then username / URL host / tag matches, with
        // case-insensitive title order inside each tier.
        const QStringList expectedTitles{QStringLiteral("GitFav"),
                                         QStringLiteral("FavGit Page"),
                                         QStringLiteral("GitHub"),
                                         QStringLiteral("GitNear"),
                                         QStringLiteral("My GitHub Mirror"),
                                         QStringLiteral("Alpha Mail"),
                                         QStringLiteral("Bank Login"),
                                         QStringLiteral("Photo Site"),
                                         QStringLiteral("Zebra Mail")};
        QCOMPARE(titlesOf(summaries), expectedTitles);
    }

    void arabicNormalization()
    {
        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        makeEntry(db.data(), QStringLiteral("الأهلي المصري — مكتبة الإسكندرية"));
        makeEntry(db.data(), QStringLiteral("بطاقـة مصرفية"));

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto byTitle = [&](const QString& query) {
            return QaflBrowserSearch::search({db}, keyList, query, QaflBrowserSearch::MaxLimit);
        };

        QCOMPARE(byTitle(QStringLiteral("الاهلي")).size(), 1);
        QCOMPARE(byTitle(QStringLiteral("الاسكندريه")).size(), 1);
        QCOMPARE(byTitle(QStringLiteral("مكتبه")).size(), 1);
        const auto card = byTitle(QStringLiteral("بطاقه"));
        QCOMPARE(card.size(), 1);
        QCOMPARE(titlesOf(card), QStringList{QStringLiteral("بطاقـة مصرفية")});
    }

    void excludesRecycleBinAndHiddenEntries()
    {
        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        makeEntry(db.data(), QStringLiteral("VisibleGit"));

        auto* hidden = makeEntry(db.data(), QStringLiteral("HiddenGit"));
        hidden->customData()->set(BrowserService::OPTION_HIDE_ENTRY, TRUE_STR);

        auto* hiddenGroup = makeGroup(db.data(), QStringLiteral("HiddenGroup"));
        hiddenGroup->setCustomDataTriState(BrowserService::OPTION_HIDE_ENTRY, Group::Enable);
        makeEntry(db.data(), QStringLiteral("GroupHiddenGit"), {}, {}, {}, hiddenGroup);
        auto* subGroup = makeGroup(db.data(), QStringLiteral("SubGroup"), hiddenGroup);
        makeEntry(db.data(), QStringLiteral("SubHiddenGit"), {}, {}, {}, subGroup);

        auto* overrideGroup = makeGroup(db.data(), QStringLiteral("OverrideGroup"));
        overrideGroup->setCustomDataTriState(BrowserService::OPTION_HIDE_ENTRY, Group::Disable);
        auto* override = makeEntry(db.data(), QStringLiteral("OverrideGit"), {}, {}, {}, overrideGroup);
        override->customData()->set(BrowserService::OPTION_HIDE_ENTRY, TRUE_STR);

        auto* recycled = makeEntry(db.data(), QStringLiteral("RecycledGit"));
        db->metadata()->setRecycleBinEnabled(true);
        db->recycleEntry(recycled);

        auto* restrictedGroup = makeGroup(db.data(), QStringLiteral("RestrictedGroup"));
        restrictedGroup->customData()->set(BrowserService::OPTION_RESTRICT_KEY, QStringLiteral("other-key"));
        makeEntry(db.data(), QStringLiteral("RestrictedGit"), {}, {}, {}, restrictedGroup);

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto summaries = QaflBrowserSearch::search({db}, keyList, QStringLiteral("git"), 10);
        const QStringList expectedTitles{QStringLiteral("OverrideGit"), QStringLiteral("VisibleGit")};
        QCOMPARE(titlesOf(summaries), expectedTitles);
    }

    void emptyQueryFavoritesThenRecent()
    {
        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        auto* favB = makeEntry(db.data(), QStringLiteral("Fav B"), {}, {}, QStringLiteral("Favorite"));
        setLastAccess(favB, Clock::datetimeUtc(2024, 1, 1, 12, 0, 0));
        auto* favA = makeEntry(db.data(), QStringLiteral("Fav A"), {}, {}, QStringLiteral("Favorite"));
        setLastAccess(favA, Clock::datetimeUtc(2026, 1, 1, 12, 0, 0));
        auto* recentNew = makeEntry(db.data(), QStringLiteral("Recent New"));
        setLastAccess(recentNew, Clock::datetimeUtc(2025, 6, 1, 12, 0, 0));
        auto* recentOld = makeEntry(db.data(), QStringLiteral("Recent Old"));
        setLastAccess(recentOld, Clock::datetimeUtc(2025, 1, 1, 12, 0, 0));
        auto* plain = makeEntry(db.data(), QStringLiteral("Plain A"));
        setLastAccess(plain, Clock::datetimeUtc(2024, 6, 1, 12, 0, 0));

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto summaries = QaflBrowserSearch::search({db}, keyList, QString(), 10);
        const QStringList expectedTitles{QStringLiteral("Fav A"),
                                         QStringLiteral("Fav B"),
                                         QStringLiteral("Recent New"),
                                         QStringLiteral("Recent Old"),
                                         QStringLiteral("Plain A")};
        QCOMPARE(titlesOf(summaries), expectedTitles);

        // No duplicates even though Fav A is also the most recently used.
        QSet<QString> uniqueTitles;
        for (const auto& title : titlesOf(summaries)) {
            uniqueTitles.insert(title);
        }
        QCOMPARE(uniqueTitles.size(), titlesOf(summaries).size());

        // Whitespace-only counts as an empty query, and the limit cuts the
        // favourites-then-recent list without repeating favourites.
        QCOMPARE(titlesOf(QaflBrowserSearch::search({db}, keyList, QStringLiteral("   "), 10)), titlesOf(summaries));
        const QStringList expectedFirstThree{
            QStringLiteral("Fav A"), QStringLiteral("Fav B"), QStringLiteral("Recent New")};
        QCOMPARE(titlesOf(QaflBrowserSearch::search({db}, keyList, QString(), 3)), expectedFirstThree);
        QCOMPARE(titlesOf(QaflBrowserSearch::search({db}, keyList, QString(), 1)),
                 QStringList{QStringLiteral("Fav A")});
    }

    void limitClamp()
    {
        QCOMPARE(QaflBrowserSearch::clampLimit(-5), 1);
        QCOMPARE(QaflBrowserSearch::clampLimit(0), 1);
        QCOMPARE(QaflBrowserSearch::clampLimit(1), 1);
        QCOMPARE(QaflBrowserSearch::clampLimit(50), 50);
        QCOMPARE(QaflBrowserSearch::clampLimit(51), 50);
        QCOMPARE(QaflBrowserSearch::clampLimit(1000), 50);

        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        for (int i = 0; i < 60; ++i) {
            makeEntry(db.data(), QStringLiteral("Item%1").arg(i, 2, 10, QLatin1Char('0')));
        }

        const StringPairList keyList{{VaultId, VaultKey}};
        QCOMPARE(QaflBrowserSearch::search({db}, keyList, QStringLiteral("item"), 0).size(), 1);
        QCOMPARE(QaflBrowserSearch::search({db}, keyList, QStringLiteral("item"), -3).size(), 1);
        QCOMPARE(QaflBrowserSearch::search({db}, keyList, QStringLiteral("item"), 7).size(), 7);
        QCOMPARE(QaflBrowserSearch::search({db}, keyList, QStringLiteral("item"), 500).size(), 50);
        QCOMPARE(titlesOf(QaflBrowserSearch::search({db}, keyList, QStringLiteral("item"), 1)),
                 QStringList{QStringLiteral("Item00")});
    }

    void unassociatedDatabaseExcluded()
    {
        auto db1 = makeDatabase(QStringLiteral("Vault One"), VaultId, VaultKey);
        auto db2 = makeDatabase(QStringLiteral("Vault Two"), {}, {});
        makeEntry(
            db1.data(), QStringLiteral("Shared One"), QStringLiteral("alice"), QStringLiteral("https://one.example"));
        auto* otherEntry = makeEntry(
            db2.data(), QStringLiteral("Shared Two"), QStringLiteral("bob"), QStringLiteral("https://two.example"));

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto summaries = QaflBrowserSearch::search({db1, db2}, keyList, QStringLiteral("shared"), 10);
        QCOMPARE(summaries.size(), 1);
        QCOMPARE(summaries.at(0).toObject().value(QStringLiteral("title")).toString(), QStringLiteral("Shared One"));
        QCOMPARE(summaries.at(0).toObject().value(QStringLiteral("database")).toString(), QStringLiteral("Vault One"));

        // A wrong presented key associates nothing.
        const StringPairList wrongKeys{{VaultId, QStringLiteral("wrong-key")}};
        QVERIFY(QaflBrowserSearch::search({db1, db2}, wrongKeys, QStringLiteral("shared"), 10).isEmpty());

        // Entries of the unassociated database cannot be fetched either.
        QVERIFY(
            !QaflBrowserSearch::fetchEntry({db1, db2}, keyList, otherEntry->uuidToHex(), {QStringLiteral("username")})
                 .found);
    }

    void lockedDatabaseReturnsError()
    {
        // No database is opened in this GUI-less test, so the gate in
        // processClientMessage (the same one get-logins goes through)
        // refuses every protocol 2 action before association is checked.
        BrowserAction action;
        action.m_clientPublicKey = QStringLiteral("test-client-public-key");
        action.m_associated = true;

        for (const auto& name :
             {QStringLiteral("qafl-capabilities"), QStringLiteral("qafl-search"), QStringLiteral("qafl-entry")}) {
            QJsonObject json;
            json["action"] = name;
            json["message"] = QStringLiteral("unused");
            json["nonce"] = QStringLiteral("unused");
            const auto reply = action.processClientMessage(nullptr, json);
            QCOMPARE(reply.value(QStringLiteral("action")).toString(), name);
            QCOMPARE(reply.value(QStringLiteral("errorCode")).toString(),
                     QString::number(ERROR_KEEPASS_DATABASE_NOT_OPENED));
        }
    }

    void unassociatedClientReturnsError()
    {
        // Direct handler calls: the handlers check association before
        // decrypting, in the same order handleGetLogins does.
        BrowserAction action;
        action.m_associated = false;

        QCOMPARE(action.handleQaflCapabilities({}, QStringLiteral("qafl-capabilities"))
                     .value(QStringLiteral("errorCode"))
                     .toString(),
                 QString::number(ERROR_KEEPASS_ASSOCIATION_FAILED));
        QCOMPARE(
            action.handleQaflSearch({}, QStringLiteral("qafl-search")).value(QStringLiteral("errorCode")).toString(),
            QString::number(ERROR_KEEPASS_ASSOCIATION_FAILED));
        QCOMPARE(action.handleQaflEntry({}, QStringLiteral("qafl-entry")).value(QStringLiteral("errorCode")).toString(),
                 QString::number(ERROR_KEEPASS_ASSOCIATION_FAILED));
    }

    void entryReturnsOnlyRequestedFields()
    {
        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        auto* entry = makeEntry(db.data(),
                                QStringLiteral("Example"),
                                QStringLiteral("alice@example.com"),
                                QStringLiteral("https://example.com"));
        const QString fixturePassword = QStringLiteral("CorrectHorseBattery!");
        entry->beginUpdate();
        entry->setPassword(fixturePassword);
        entry->setNotes(QStringLiteral("account note"));
        entry->endUpdate();

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto fetch = [&](const QStringList& fields) {
            return QaflBrowserSearch::fetchEntry({db}, keyList, entry->uuidToHex(), fields);
        };

        const auto onlyUsername = fetch({QStringLiteral("username")});
        QVERIFY(onlyUsername.found);
        const QSet<QString> uuidUsernameKeys{QStringLiteral("uuid"), QStringLiteral("username")};
        QCOMPARE(keysOf(onlyUsername.fields), uuidUsernameKeys);
        QCOMPARE(onlyUsername.fields.value(QStringLiteral("username")).toString(), QStringLiteral("alice@example.com"));

        const auto passwordAndNotes = fetch({QStringLiteral("password"), QStringLiteral("notes")});
        QVERIFY(passwordAndNotes.found);
        const QSet<QString> passwordKeys{QStringLiteral("uuid"), QStringLiteral("password"), QStringLiteral("notes")};
        QCOMPARE(keysOf(passwordAndNotes.fields), passwordKeys);
        QVERIFY(passwordAndNotes.fields.value(QStringLiteral("password")).toString() == fixturePassword);
        QCOMPARE(passwordAndNotes.fields.value(QStringLiteral("notes")).toString(), QStringLiteral("account note"));

        const auto noFields = fetch({});
        QVERIFY(noFields.found);
        QCOMPARE(keysOf(noFields.fields), QSet<QString>{QStringLiteral("uuid")});

        const auto unknownIgnored = fetch({QStringLiteral("bogus"), QStringLiteral("username")});
        QVERIFY(unknownIgnored.found);
        QCOMPARE(keysOf(unknownIgnored.fields), uuidUsernameKeys);

        // Requested TOTP on an entry without one stays absent.
        const auto totpAbsent = fetch({QStringLiteral("totp")});
        QVERIFY(totpAbsent.found);
        QCOMPARE(keysOf(totpAbsent.fields), QSet<QString>{QStringLiteral("uuid")});
    }

    void entryTotpFields()
    {
        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        auto* entry = makeEntry(db.data(), QStringLiteral("TotpSite"));
        entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"), 6, 30));
        QVERIFY(entry->hasValidTotp());

        auto* slowEntry = makeEntry(db.data(), QStringLiteral("SlowTotpSite"));
        slowEntry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"), 6, 60));
        QVERIFY(slowEntry->hasValidTotp());

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto result = QaflBrowserSearch::fetchEntry({db}, keyList, entry->uuidToHex(), {QStringLiteral("totp")});
        QVERIFY(result.found);
        const QSet<QString> totpKeys{QStringLiteral("uuid"),
                                     QStringLiteral("totp"),
                                     QStringLiteral("totpPeriod"),
                                     QStringLiteral("totpRemaining")};
        QCOMPARE(keysOf(result.fields), totpKeys);
        const auto code = result.fields.value(QStringLiteral("totp")).toString();
        QCOMPARE(code.size(), 6);
        for (const QChar ch : code) {
            QVERIFY(ch.isDigit());
        }
        QCOMPARE(result.fields.value(QStringLiteral("totpPeriod")).toInt(), 30);
        const int remaining = result.fields.value(QStringLiteral("totpRemaining")).toInt();
        QVERIFY(remaining >= 1 && remaining <= 30);

        const auto slow =
            QaflBrowserSearch::fetchEntry({db}, keyList, slowEntry->uuidToHex(), {QStringLiteral("totp")});
        QVERIFY(slow.found);
        QCOMPARE(slow.fields.value(QStringLiteral("totpPeriod")).toInt(), 60);
        const int slowRemaining = slow.fields.value(QStringLiteral("totpRemaining")).toInt();
        QVERIFY(slowRemaining >= 1 && slowRemaining <= 60);

        // Without asking for "totp" none of the TOTP fields appear.
        const auto usernameOnly =
            QaflBrowserSearch::fetchEntry({db}, keyList, entry->uuidToHex(), {QStringLiteral("username")});
        QVERIFY(usernameOnly.found);
        QVERIFY(!usernameOnly.fields.contains(QStringLiteral("totp")));
        QVERIFY(!usernameOnly.fields.contains(QStringLiteral("totpPeriod")));
        QVERIFY(!usernameOnly.fields.contains(QStringLiteral("totpRemaining")));
    }

    void entryUnknownAndHiddenReturnError()
    {
        auto db = makeDatabase(QStringLiteral("Vault"), VaultId, VaultKey);
        auto* hidden = makeEntry(db.data(), QStringLiteral("HiddenEntry"));
        hidden->customData()->set(BrowserService::OPTION_HIDE_ENTRY, TRUE_STR);
        auto* recycled = makeEntry(db.data(), QStringLiteral("RecycledEntry"));
        db->metadata()->setRecycleBinEnabled(true);
        db->recycleEntry(recycled);

        const StringPairList keyList{{VaultId, VaultKey}};
        const QStringList username{QStringLiteral("username")};

        QVERIFY(
            !QaflBrowserSearch::fetchEntry({db}, keyList, QUuid::createUuid().toString(QUuid::WithoutBraces), username)
                 .found);
        QVERIFY(!QaflBrowserSearch::fetchEntry({db}, keyList, hidden->uuidToHex(), username).found);
        QVERIFY(!QaflBrowserSearch::fetchEntry({db}, keyList, recycled->uuidToHex(), username).found);
        QVERIFY(!QaflBrowserSearch::fetchEntry({db}, keyList, QStringLiteral("not-a-uuid"), username).found);
    }

    void summariesHaveExactFieldsAndNoPassword()
    {
        auto db = makeDatabase(QStringLiteral("Fixture Vault"), VaultId, VaultKey);
        auto* group = makeGroup(db.data(), QStringLiteral("Banking"));
        const QString fixturePassword = QStringLiteral("FixturePassword!42");
        const QString secondPassword = QStringLiteral("SecondFixture!99");

        auto* entry = makeEntry(db.data(),
                                QStringLiteral("Fixture Bank"),
                                QStringLiteral("fixture-user"),
                                QStringLiteral("https://bank.example"),
                                QStringLiteral("Favorite"),
                                group);
        entry->beginUpdate();
        entry->setPassword(fixturePassword);
        entry->setNotes(QStringLiteral("fixture note secret"));
        entry->endUpdate();
        entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));

        auto* second = makeEntry(db.data(),
                                 QStringLiteral("Fixture Mail"),
                                 QStringLiteral("mail-user"),
                                 QStringLiteral("https://mail.example"));
        second->beginUpdate();
        second->setPassword(secondPassword);
        second->endUpdate();

        const StringPairList keyList{{VaultId, VaultKey}};
        const auto summaries = QaflBrowserSearch::search({db}, keyList, QStringLiteral("fixture"), 10);
        QCOMPARE(summaries.size(), 2);

        const QSet<QString> expectedKeys{QStringLiteral("uuid"),
                                         QStringLiteral("title"),
                                         QStringLiteral("username"),
                                         QStringLiteral("url"),
                                         QStringLiteral("group"),
                                         QStringLiteral("database"),
                                         QStringLiteral("hasTotp"),
                                         QStringLiteral("hasPasskey"),
                                         QStringLiteral("favorite"),
                                         QStringLiteral("expired")};
        for (const auto& summary : summaries) {
            QCOMPARE(keysOf(summary.toObject()), expectedKeys);
        }

        const auto first = summaries.at(0).toObject();
        QCOMPARE(first.value(QStringLiteral("uuid")).toString(), entry->uuidToHex());
        QCOMPARE(first.value(QStringLiteral("title")).toString(), QStringLiteral("Fixture Bank"));
        QCOMPARE(first.value(QStringLiteral("username")).toString(), QStringLiteral("fixture-user"));
        QCOMPARE(first.value(QStringLiteral("url")).toString(), QStringLiteral("https://bank.example"));
        QCOMPARE(first.value(QStringLiteral("group")).toString(), QStringLiteral("Banking"));
        QCOMPARE(first.value(QStringLiteral("database")).toString(), QStringLiteral("Fixture Vault"));
        QCOMPARE(first.value(QStringLiteral("hasTotp")).toBool(), true);
        QCOMPARE(first.value(QStringLiteral("hasPasskey")).toBool(), false);
        QCOMPARE(first.value(QStringLiteral("favorite")).toBool(), true);
        QCOMPARE(first.value(QStringLiteral("expired")).toBool(), false);

        // Serialising every summary must not leak any fixture secret.
        const QString serialized = QString::fromUtf8(QJsonDocument(summaries).toJson(QJsonDocument::Compact));
        QVERIFY(!serialized.contains(fixturePassword));
        QVERIFY(!serialized.contains(secondPassword));
        QVERIFY(!serialized.contains(QStringLiteral("fixture note secret")));
    }

    void capabilitiesShape()
    {
        const auto capabilities = QaflBrowserSearch::capabilities();
        QCOMPARE(capabilities.size(), 3);
        QCOMPARE(capabilities.value(QStringLiteral("protocol")).toInt(), 2);
        QCOMPARE(capabilities.value(QStringLiteral("appVersion")).toString(), QStringLiteral(KEEPASSXC_VERSION));

        const auto features = capabilities.value(QStringLiteral("features")).toArray();
        QCOMPARE(features.size(), 3);
        QCOMPARE(features.at(0).toString(), QStringLiteral("search"));
        QCOMPARE(features.at(1).toString(), QStringLiteral("entry"));
        QCOMPARE(features.at(2).toString(), QStringLiteral("favorites"));
    }
};

QTEST_GUILESS_MAIN(TestQaflBrowserSearch)

#include "TestQaflBrowserSearch.moc"
