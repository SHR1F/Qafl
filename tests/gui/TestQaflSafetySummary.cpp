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

#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PasswordHealth.h"
#include "core/Totp.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSafetySummary.h"
#include "gui/styles/qafl/QaflSettings.h"
#include "gui/styles/qafl/QaflWatchtower.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QLabel>
#include <QPixmapCache>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTranslator>

#include <algorithm>
#include <memory>

namespace
{
    namespace S = Qafl::SafetySummary;
    namespace W = Qafl::Watchtower;
    using Quality = PasswordHealth::Quality;
    using Tone = S::Tone;

    const QDateTime Now = QDateTime::currentDateTime();

    QString strong(const QString& tag)
    {
        return tag + QStringLiteral("-Zq7!vR2#mK9$tL4@xW8&nP5^");
    }

    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        QPixmapCache::clear();
    }

    bool takeShot(QWidget* widget, const QString& name)
    {
        QCoreApplication::processEvents();
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        return (directory.exists() || QDir().mkpath(directory.absolutePath()))
               && widget->grab().toImage().save(directory.filePath(name));
    }

    QSharedPointer<Database> makeDatabase()
    {
        auto database = QSharedPointer<Database>::create();
        database->rootGroup()->setName("Passwords");
        database->metadata()->setRecycleBinEnabled(true);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("safety-test"));
        database->setKey(key, false, false, false);
        database->setEmitModified(true); // as in an opened vault
        return database;
    }

    Group* addGroup(Group* parent, const QString& name)
    {
        auto group = new Group;
        group->setName(name);
        group->setParent(parent);
        return group;
    }

    Entry* addEntry(Group* group,
                    const QString& title,
                    const QString& password,
                    const QString& url = {},
                    const QString& username = QStringLiteral("sam@example.com"))
    {
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setGroup(group);
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setPassword(password);
        entry->setUrl(url);
        return entry;
    }

    void setTimes(Entry* entry, const QDateTime& created, const QDateTime& modified)
    {
        auto time = entry->timeInfo();
        time.setCreationTime(created);
        time.setLastModificationTime(modified);
        entry->setTimeInfo(time);
    }

    void changePassword(Entry* entry, const QString& password)
    {
        entry->beginUpdate();
        entry->setPassword(password);
        entry->endUpdate();
    }

    void setHistoryTime(Entry* entry, const QDateTime& modified)
    {
        auto item = entry->historyItems().last();
        auto time = item->timeInfo();
        time.setCreationTime(modified);
        time.setLastModificationTime(modified);
        item->setTimeInfo(time);
    }

    // A password of the wanted quality, found in a list of typical candidates.
    QString passwordOfQuality(Quality quality)
    {
        static const QStringList candidates = {
            "password",       "qwerty123",     "letmein1",          "abc12345",         "Summer2024",
            "Tr0ub4dor&3",    "hunter2hunter2", "Blue-Horse-42",     "correcthorsebattery", "P@ssw0rd!2024",
            "Spring-Rain-77", "kT9#mQ2$vL",    "kT9#mQ2$vL5!xR",   "Zebra-Quartz-Nine-4", "mZ8&wK3!pQ7@",
            "aB3$kP9!zX2#mQ", "aB3$kP9!zX2#mQ7%", "Tg5!hN8@cV2#bM4$",
            "Zq7!vR2#mK9$tL4@xW8&nP5^probe-Xc3!"};
        for (const auto& candidate : candidates) {
            if (PasswordHealth(candidate).quality() == quality) {
                return candidate;
            }
        }
        return {};
    }

    QStringList texts(const QList<S::Row>& rows)
    {
        QStringList result;
        for (const auto& row : rows) {
            result << row.text;
            if (!row.reuseText.isEmpty()) {
                result << row.reuseText;
            }
        }
        return result;
    }

    // Every string and value a widget tree can show, announce or carry.
    QStringList everything(QWidget* root)
    {
        QStringList result;
        auto widgets = root->findChildren<QWidget*>();
        widgets << root;
        for (const auto widget : std::as_const(widgets)) {
            result << widget->toolTip() << widget->statusTip() << widget->whatsThis() << widget->accessibleName()
                   << widget->accessibleDescription() << widget->windowTitle() << widget->objectName();
            if (const auto accessible = QAccessible::queryAccessibleInterface(widget)) {
                result << accessible->text(QAccessible::Name) << accessible->text(QAccessible::Description)
                       << accessible->text(QAccessible::Value) << accessible->text(QAccessible::Help);
            }
            if (const auto label = qobject_cast<QLabel*>(widget)) {
                result << label->text();
            }
            for (const auto& name : widget->dynamicPropertyNames()) {
                result << QString::fromUtf8(name) << widget->property(name).toString();
            }
            const auto metaObject = widget->metaObject();
            for (int i = 0; i < metaObject->propertyCount(); ++i) {
                const auto value = widget->property(metaObject->property(i).name());
                if (value.metaType().id() == QMetaType::QString || value.metaType().id() == QMetaType::QByteArray) {
                    result << value.toString();
                }
            }
        }
        return result;
    }

    S::Section* sectionOf(EntryPreviewWidget* preview)
    {
        return preview->findChild<S::Section*>("qaflSafetySummary");
    }

    QStringList visibleRowTexts(S::Section* section)
    {
        QStringList result;
        for (auto label : section->findChildren<QLabel*>("qaflSafetyText")) {
            result << (label->accessibleName().isEmpty() ? label->text() : label->accessibleName());
        }
        return result;
    }
} // namespace

class TestQaflSafetySummary : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::HideWindowOnCopy, false);
        config()->set(Config::BackupBeforeSave, false);
        config()->set(Config::GUI_HidePreviewPanel, false);
        config()->set(Config::Security_HidePasswordPreviewPanel, true);
        config()->set(Config::Security_HideTotpPreviewPanel, true);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        // Creates the process-wide services (KeeShare, actions) a database widget needs.
        m_window = std::make_unique<MainWindow>();
    }

    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QSKIP("QAFL_SHOT_DIR is not set.");
        }
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "Personal");
        auto good = addEntry(group, "Mail", strong("mail"), "https://mail.example");
        good->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        setTimes(good, Now.addDays(-40), Now.addDays(-40));
        good->setNotes("Used for personal email.");
        auto weak = addEntry(group, "Netflix", passwordOfQuality(Quality::Weak), "https://netflix.example");
        setTimes(weak, Now.addDays(-700), Now.addDays(-700));
        weak->setNotes("Family plan.");
        addEntry(group, "Netflix (old)", weak->password(), "https://netflix.example");
        addEntry(group, "Streaming", weak->password());

        const auto shoot = [&](const QString& name, Entry* entry, bool rtl = false) {
            DatabaseWidget widget(database);
            if (rtl) {
                widget.setLayoutDirection(Qt::RightToLeft);
            }
            widget.resize(1100, 700);
            widget.show();
            QVERIFY(QTest::qWaitForWindowExposed(&widget));

            widget.groupView()->setCurrentGroup(group);
            widget.entryView()->selectionModel()->clearSelection();
            widget.entryView()->setCurrentEntry(entry);
            QCOMPARE(widget.currentSelectedEntry(), entry);
            const auto preview = widget.findChild<EntryPreviewWidget*>();
            QTRY_VERIFY(preview->isVisible() && preview->height() >= 200);
            const auto section = sectionOf(preview);
            QVERIFY(section);
            QTRY_VERIFY(section->isVisible());
            const auto emptyState = widget.findChild<QWidget*>("qaflEmptyState");
            QVERIFY(emptyState);
            QTRY_VERIFY(!emptyState->isVisible());
            QCOMPARE(section->rowCount(), 3);
            if (rtl) {
                const auto title = section->findChild<QLabel*>("qaflSafetyTitle");
                QVERIFY(title->text().contains(QRegularExpression(QStringLiteral("\\p{Arabic}"),
                                                                   QRegularExpression::UseUnicodePropertiesOption)));
                const auto row = section->findChild<QWidget*>("qaflSafetyRow");
                const auto label = row->findChild<QLabel*>("qaflSafetyText");
                const auto dot = row->findChild<QWidget*>("qaflSafetyDot");
                QVERIFY(dot->geometry().left() > label->geometry().right());
            }
            QVERIFY(takeShot(&widget, name));
        };

        applyTheme("light");
        shoot("safety-strong-light.png", good);
        shoot("safety-weak-reused-light.png", weak);
        applyTheme("dark");
        shoot("safety-dark.png", weak);
        applyTheme("light");

        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        const auto previousLanguage = config()->get(Config::GUI_Language);
        config()->set(Config::GUI_Language, "ar");
        Translator::installTranslators("ar");
        const auto restoreTranslators = qScopeGuard([&] {
            config()->set(Config::GUI_Language, previousLanguage);
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
        });
        shoot("safety-rtl.png", weak, true);
    }

    void testStrengthRows()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        const auto veryWeak = passwordOfQuality(Quality::Poor).isEmpty() ? passwordOfQuality(Quality::Bad)
                                                                         : passwordOfQuality(Quality::Poor);
        const auto weak = passwordOfQuality(Quality::Weak);
        const auto fair = passwordOfQuality(Quality::Good);
        const auto strongPassword = passwordOfQuality(Quality::Excellent);
        QVERIFY(!veryWeak.isEmpty());
        QVERIFY(!weak.isEmpty());
        QVERIFY(!fair.isEmpty());
        QVERIFY(!strongPassword.isEmpty());

        const auto check = [&](const QString& password, const QString& text, Tone tone) {
            auto entry = addEntry(group, "x", password);
            const auto rows = S::rows(entry, Now);
            QVERIFY2(!rows.isEmpty(), qPrintable(text));
            QCOMPARE(rows.first().text, text);
            QCOMPARE(rows.first().tone, tone);
        };
        check(veryWeak, "Very weak password", Tone::Bad);
        check(weak, "Weak password", Tone::Bad);
        check(fair, "Fair password", Tone::Neutral);
        check(strongPassword, "Strong password", Tone::Good);
    }

    void testReuseCountsLikeWatchtower()
    {
        auto database = makeDatabase();
        const auto root = database->rootGroup();
        const auto group = addGroup(root, "G");
        auto a = addEntry(group, "A", strong("shared"));
        auto b = addEntry(group, "B", strong("shared"));
        auto lone = addEntry(group, "Lone", strong("lone"));
        QCOMPARE(S::otherUsers(a), 1);
        QCOMPARE(texts(S::rows(a, Now)).filter("Reused"), QStringList{"Reused in 1 other item"});
        QCOMPARE(S::rows(a, Now).first().tone, Tone::Attention);
        QCOMPARE(S::otherUsers(lone), 0);
        QVERIFY(texts(S::rows(lone, Now)).filter("Reused").isEmpty());

        const auto reference = QStringLiteral("{REF:P@I:%1}").arg(a->uuidToHex());
        auto ref = addEntry(group, "Reference", reference);
        addEntry(group, "Second reference", reference);
        QCOMPARE(S::otherUsers(ref), 0);
        QVERIFY(S::rows(ref, Now).first().reuseText.isEmpty());

        // The Recycle Bin is never counted.
        auto bin = addGroup(root, "Deleted");
        auto binned = addEntry(bin, "Binned", strong("shared"));
        database->recycleGroup(bin);
        QVERIFY(binned->isRecycled());
        QCOMPARE(S::otherUsers(a), 1);
        // An excluded entry still counts as a user, as on the Health Check page and in Watchtower.
        auto excluded = addEntry(group, "Excluded", strong("shared"));
        excluded->setExcludeFromReports(true);
        QCOMPARE(S::otherUsers(a), 2);
        QCOMPARE(texts(S::rows(a, Now)).filter("Reused"), QStringList{"Reused in 2 other items"});
        // A binned entry itself reports the live users and does not count itself.
        QCOMPARE(S::otherUsers(binned), 3);
        Q_UNUSED(b);

        // The numbers match the Watchtower report: "Used in n items" means n - 1 others.
        const auto report = W::analyze(database, Now);
        QCOMPARE(report.count(W::Category::Reused), 2); // A and B; the excluded and the binned copy are not listed
    }

    void testTwoFactorRows()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto withTotp = addEntry(group, "T", strong("t"), "https://t.example");
        withTotp->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        auto urlOnly = addEntry(group, "U", strong("u"), "https://u.example");
        auto neither = addEntry(group, "N", strong("n"));
        auto totpNoUrl = addEntry(group, "TN", strong("tn"));
        totpNoUrl->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));

        QVERIFY(texts(S::rows(withTotp, Now)).contains("2FA code saved"));
        QCOMPARE(S::rows(withTotp, Now)[1].tone, Tone::Good);
        QVERIFY(texts(S::rows(totpNoUrl, Now)).contains("2FA code saved"));
        QVERIFY(texts(S::rows(urlOnly, Now)).contains("No 2FA code saved"));
        // Calm: unknown 2FA support is neutral, never a warning.
        const auto rows = S::rows(urlOnly, Now);
        const auto row = std::find_if(rows.cbegin(), rows.cend(), [](const S::Row& r) { return r.text.startsWith("No 2FA"); });
        QVERIFY(row != rows.cend());
        QCOMPARE(row->tone, Tone::Neutral);
        QVERIFY(row->reuseText.isEmpty());
        for (const auto& text : texts(S::rows(neither, Now))) {
            QVERIFY2(!text.contains("2FA"), qPrintable(text));
        }
    }

    void testAgeRows()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto fresh = addEntry(group, "Fresh", strong("fresh"));
        setTimes(fresh, Now.addDays(-30), Now.addDays(-30));
        auto old = addEntry(group, "Old", strong("old"));
        setTimes(old, Now.addDays(-500), Now.addDays(-500));
        auto anniversary = addEntry(group, "Anniversary", strong("anniversary"));
        setTimes(anniversary, Now.addYears(-1), Now.addYears(-1));
        // Changed recently although created long ago.
        auto recent = addEntry(group, "Recent", strong("recent-old"));
        changePassword(recent, strong("recent-new"));
        setTimes(recent, Now.addDays(-900), Now.addDays(-10));
        setHistoryTime(recent, Now.addDays(-900));

        const auto last = [](const QList<S::Row>& rows) { return rows.last(); };
        const auto freshDate = Qafl::Settings::uiLocale().toString(Now.addDays(-30).toLocalTime().date(),
                                                                   QLocale::ShortFormat);
        QVERIFY(last(S::rows(fresh, Now)).text.contains(freshDate));
        QCOMPARE(last(S::rows(fresh, Now)).tone, Tone::Good);
        QCOMPARE(last(S::rows(old, Now)).text, QString("Not changed for over a year"));
        QCOMPARE(last(S::rows(old, Now)).tone, Tone::Attention);
        QCOMPARE(last(S::rows(anniversary, Now)).tone, Tone::Attention);
        QVERIFY(last(S::rows(recent, Now)).text.startsWith("Changed "));
        QCOMPARE(last(S::rows(recent, Now)).tone, Tone::Good);
    }

    void testExcludedEntry()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        const auto password = passwordOfQuality(Quality::Weak);
        auto twin = addEntry(group, "Twin", password);
        auto excluded = addEntry(group, "Excluded", password, "https://x.example");
        excluded->setExcludeFromReports(true);
        QVERIFY(twin);
        const auto rows = S::rows(excluded, Now);
        QCOMPARE(rows.first().text, QString("Excluded from password reports"));
        QCOMPARE(rows.first().tone, Tone::Neutral);
        for (const auto& text : texts(rows)) {
            QVERIFY2(!text.contains("password") || text.startsWith("Excluded"), qPrintable(text));
            QVERIFY2(!text.contains("Reused"), qPrintable(text));
        }
        // The other rows (2FA, age) stay.
        QVERIFY(texts(rows).contains("No 2FA code saved"));
    }

    void testNoPasswordNoRows()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        QVERIFY(S::rows(addEntry(group, "Empty", QString(), "https://x.example"), Now).isEmpty());
    }

    void testClassificationMatchesWatchtower()
    {
        auto database = makeDatabase();
        const auto root = database->rootGroup();
        const auto group = addGroup(root, "G");
        const QStringList passwords = {"password",       "qwerty123",        "letmein1",     "abc12345",
                                       "Summer2024",     "Tr0ub4dor&3",      "Blue-Horse-42", strong("a"),
                                       "Zebra-Quartz-Nine-4", strong("shared"), strong("shared"), "hunter2hunter2"};
        int index = 0;
        for (const auto& password : passwords) {
            addEntry(group, QString("E%1").arg(index), password, index % 2 ? "https://x.example" : QString());
            ++index;
        }
        auto old = addEntry(group, "Old", strong("o"), "https://o.example");
        setTimes(old, Now.addDays(-600), Now.addDays(-600));

        const auto report = W::analyze(database, Now);
        const auto reasonOf = [&](W::Category category, const Entry* entry) {
            for (const auto& item : report.of(category)) {
                if (item.entry.data() == entry) {
                    return item.reason;
                }
            }
            return QString();
        };
        for (const auto entry : group->entries()) {
            const auto rows = S::rows(entry, Now);
            const auto weakReason = reasonOf(W::Category::Weak, entry);
            if (weakReason == "Very weak") {
                QCOMPARE(rows.first().text, QString("Very weak password"));
            } else if (weakReason == "Weak") {
                QCOMPARE(rows.first().text, QString("Weak password"));
            } else {
                QVERIFY2(rows.first().text == "Fair password" || rows.first().text == "Strong password",
                         qPrintable(entry->title() + rows.first().text));
            }
            const auto reused = reasonOf(W::Category::Reused, entry);
            QCOMPARE(texts(rows).filter("Reused").size(), reused.isEmpty() ? 0 : 1);
            if (!reused.isEmpty()) {
                QCOMPARE(S::otherUsers(entry), 1); // "Used in 2 items"
            }
            QCOMPARE(texts(rows).contains("Not changed for over a year"),
                     !reasonOf(W::Category::Old, entry).isEmpty());
            QCOMPARE(texts(rows).contains("No 2FA code saved"), !reasonOf(W::Category::MissingTotp, entry).isEmpty());
        }
    }

    void testCacheInvalidates()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto a = addEntry(group, "A", strong("shared"));
        auto b = addEntry(group, "B", strong("shared"));
        QCOMPARE(S::otherUsers(a), 1);
        const int builds = S::indexBuilds(database.data());
        // Selecting other entries does not rebuild.
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(S::otherUsers(b), 1);
            S::rows(a, Now);
        }
        QCOMPARE(S::indexBuilds(database.data()), builds);

        // Editing another entry's password changes the answer.
        b->setPassword(strong("different"));
        QVERIFY(S::cachedDigests(database.data()).isEmpty());
        QCOMPARE(S::otherUsers(a), 0);
        QCOMPARE(S::indexBuilds(database.data()), builds + 1);
        // Adding a user changes it back.
        auto c = addEntry(group, "C", strong("shared"));
        QCOMPARE(S::otherUsers(a), 1);
        delete b;
        QCOMPARE(S::otherUsers(a), 1);
        delete c;
        QCOMPARE(S::otherUsers(a), 0);

        auto moved = addGroup(group, "Move to Recycle Bin");
        addEntry(moved, "Moved", strong("shared"));
        QCOMPARE(S::otherUsers(a), 1);
        database->recycleGroup(moved);
        QCOMPARE(S::otherUsers(a), 0);

        // Editing the entry on screen is seen at once, without waiting for the database's delayed signal.
        auto x = addEntry(group, "X", strong("x1"));
        addEntry(group, "Y", strong("y1"));
        QCOMPARE(S::otherUsers(x), 0);
        x->setPassword(strong("y1"));
        QCOMPARE(S::otherUsers(x), 1);
        x->setPassword(strong("x2"));
        QCOMPARE(S::otherUsers(x), 0);
    }

    void testCacheHoldsNoPlaintext()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        const auto token = QStringLiteral("TokPw-%1-Zq7!vR2#").arg(QRandomGenerator::global()->generate64());
        auto a = addEntry(group, "A", token);
        addEntry(group, "B", token);
        QCOMPARE(S::otherUsers(a), 1);

        const auto keys = S::cachedDigests(database.data());
        QCOMPARE(keys.size(), 3); // one count key and two entry digests
        const auto utf8 = token.toUtf8();
        const QByteArray utf16(reinterpret_cast<const char*>(token.utf16()), token.size() * sizeof(QChar));
        for (const auto& key : keys) {
            // A 32-byte digest, not the password, nor its plain hashes.
            QCOMPARE(key.size(), 32);
            QVERIFY(!key.contains(utf8));
            QVERIFY(!key.contains(utf16));
            for (const auto algorithm : {QCryptographicHash::Sha1, QCryptographicHash::Sha256, QCryptographicHash::Md5,
                                         QCryptographicHash::Sha512}) {
                const auto plain = QCryptographicHash::hash(utf8, algorithm);
                QVERIFY(key != plain);
                QVERIFY(key != QCryptographicHash::hash(utf16, algorithm));
            }
        }
    }

    void testCacheClearedWhenVaultReleases()
    {
        auto database = makeDatabase();
        auto otherDatabase = makeDatabase();
        auto entry = addEntry(database->rootGroup(), "A", strong("shared"));
        addEntry(database->rootGroup(), "B", strong("shared"));
        auto other = addEntry(otherDatabase->rootGroup(), "C", strong("shared"));
        QCOMPARE(S::otherUsers(entry), 1);
        QCOMPARE(S::otherUsers(other), 0);
        QVERIFY(S::cachedDigests(database.data()).first() != S::cachedDigests(otherDatabase.data()).first());

        const QPointer<QObject> index = database->rootGroup()->findChild<QObject*>("qaflReuseIndex");
        QVERIFY(index);
        // The clean lock/close path releases the root even when databaseDiscarded is not emitted.
        database->markAsClean();
        database->releaseData();
        QVERIFY(index.isNull());
        QVERIFY(S::cachedDigests(database.data()).isEmpty());
        QVERIFY(!S::cachedDigests(otherDatabase.data()).isEmpty());
    }

    void testNoSecretsInTheCard()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        const auto tag = QString::number(QRandomGenerator::global()->generate64());
        const auto password = QStringLiteral("SecretPw%1Zq7!vR2#mK9").arg(tag);
        const auto seed = QStringLiteral("JBSWY3DPEHPK3PXP");
        auto entry = addEntry(group, "Mail", password, "https://mail.example");
        entry->setTotp(Totp::createSettings(seed));
        addEntry(group, "Twin", password);
        entry->setNotes(QStringLiteral("NoteSecret%1").arg(tag));
        entry->attributes()->set("pin", QStringLiteral("PinSecret%1").arg(tag), true);

        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        const auto preview = widget.findChild<EntryPreviewWidget*>();
        preview->setEntry(entry);
        QTRY_VERIFY(preview->isVisible());
        const auto section = sectionOf(preview);
        QVERIFY(section);
        QTRY_VERIFY(section->isVisible());
        QCOMPARE(section->rowCount(), 3);
        QVERIFY(section->findChildren<QAbstractButton*>().isEmpty());
        QVERIFY(section->findChildren<QAction*>().isEmpty());

        const auto all = everything(section);
        QVERIFY(!all.isEmpty());
        for (const auto& text : all) {
            QVERIFY2(!text.contains(tag), qPrintable(text));
            QVERIFY2(!text.contains("SecretPw"), qPrintable(text));
            QVERIFY2(!text.contains(seed), qPrintable(text));
            QVERIFY2(!text.contains("NoteSecret"), qPrintable(text));
            QVERIFY2(!text.contains("PinSecret"), qPrintable(text));
            QVERIFY2(!text.contains("Zq7!vR2"), qPrintable(text));
        }
        // The section says only category words. Every visible sentence is one of the known strings.
        for (const auto& text : visibleRowTexts(section)) {
            QVERIFY2(text.startsWith("Strong password") || text.startsWith("Fair password")
                         || text.startsWith("Weak password") || text.startsWith("Very weak password")
                         || text.startsWith("2FA code saved")
                         || text.startsWith("No 2FA code saved") || text.startsWith("Changed ")
                         || text.startsWith("Not changed for over a year"),
                     qPrintable(text));
        }
        QVERIFY(visibleRowTexts(section).first().contains("Reused in 1 other item"));
    }

    void testSectionInTheCard()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto entry = addEntry(group, "Mail", strong("mail"), "https://mail.example");
        entry->setNotes("a note");
        auto empty = addEntry(group, "No password", QString(), "https://x.example");

        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        const auto preview = widget.findChild<EntryPreviewWidget*>();
        const auto section = sectionOf(preview);
        QVERIFY(section);
        QVERIFY(!section->isVisible());

        preview->setEntry(entry);
        QTRY_VERIFY(section->isVisible());
        QVERIFY(section->rowCount() >= 2);
        // After the main fields and before the notes.
        const auto top = [&](QWidget* w) { return w->mapTo(preview, QPoint(0, 0)).y(); };
        QVERIFY(top(section) > top(preview->findChild<QLabel*>("entryExpirationLabel")));
        QVERIFY(top(section) < top(preview->findChild<QWidget*>("entryNotesTextEdit")));
        // The title matches the other field titles.
        const auto title = section->findChild<QLabel*>("qaflSafetyTitle");
        QCOMPARE(title->text(), QString("Account safety"));
        QCOMPARE(title->palette().color(QPalette::WindowText), QColor(Qafl::current().textSecondary));

        // No password, no section.

        preview->setEntry(empty);
        QTRY_VERIFY(!section->isVisible());

        // The list layout never shows it.
        preview->setEntry(entry);
        QTRY_VERIFY(section->isVisible());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Columns);
        QTRY_VERIFY(!section->isVisible());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        QTRY_VERIFY(section->isVisible());
    }

    void testClassicThemeHasNoSection()
    {
        applyTheme("classic");
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto entry = addEntry(group, "Mail", strong("mail"), "https://mail.example");
        {
            DatabaseWidget widget(database);
            widget.resize(1000, 700);
            widget.show();
            const auto preview = widget.findChild<EntryPreviewWidget*>();
            preview->setEntry(entry);
            QTRY_VERIFY(preview->isVisible());
            QVERIFY(!preview->findChild<QWidget*>("qaflSafetySummary"));
            QVERIFY(!preview->findChild<QLabel*>("qaflSafetyTitle"));
        }
        applyTheme("light");
    }

    void testPerformanceWith5000Entries()
    {
        auto database = makeDatabase();
        const auto root = database->rootGroup();
        QList<Entry*> entries;
        for (int g = 0; g < 10; ++g) {
            const auto group = addGroup(root, QString("Group %1").arg(g));
            for (int i = 0; i < 500; ++i) {
                // One in twenty entries shares a password with a neighbour.
                const int number = g * 500 + i;
                const auto password = strong(QString::number(i % 20 == 1 ? number - 1 : number));
                auto entry = addEntry(group, QString("Item %1").arg(number), password, "https://site.example");
                setTimes(entry, Now.addDays(-number % 700), Now.addDays(-number % 700));
                entries << entry;
            }
        }
        QCOMPARE(entries.size(), 5000);
        database->markAsClean();

        QElapsedTimer timer;
        timer.start();
        S::otherUsers(entries.first()); // first use builds the index
        const auto buildMs = timer.nsecsElapsed() / 1e6;

        QList<double> samples;
        for (int i = 0; i < 100; ++i) {
            const auto entry = entries[(i * 37) % entries.size()];
            timer.restart();
            const auto rows = S::rows(entry, Now);
            samples << timer.nsecsElapsed() / 1e6;
            QVERIFY(!rows.isEmpty());
        }
        std::sort(samples.begin(), samples.end());
        const auto median = samples[samples.size() / 2];
        const auto worst = samples.last();

        // The normal item-view selection path, including the details card refresh.
        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        widget.groupView()->setCurrentGroup(entries.first()->group());
        const auto view = widget.entryView();
        view->selectionModel()->clearSelection();
        view->setCurrentEntry(entries.first());
        const auto section = sectionOf(widget.findChild<EntryPreviewWidget*>());
        QVERIFY(section);
        QTRY_VERIFY(section->isVisible());
        QList<double> selections;
        for (int i = 1; i <= 100; ++i) {
            const auto entry = entries[(i * 91) % 500]; // stay within the visible group
            timer.restart();
            view->setCurrentEntry(entry);
            selections << timer.nsecsElapsed() / 1e6;
            QCOMPARE(widget.currentSelectedEntry(), entry);
        }
        std::sort(selections.begin(), selections.end());

        // After an edit the index is rebuilt once (lazily), then it is cached again.
        const auto builds = S::indexBuilds(database.data());
        entries[10]->setPassword(strong("edited"));
        timer.restart();
        view->setCurrentEntry(entries[10]);
        const auto editedSelection = timer.nsecsElapsed() / 1e6;
        QCOMPARE(S::indexBuilds(database.data()), builds + 1);

        qInfo() << "SAFETY PERF: index build" << buildMs << "ms; rows() median" << median << "ms, worst" << worst
                << "ms; cached selection median" << selections[50] << "ms, p95" << selections[94] << "ms, worst"
                << selections.last() << "ms; selection after edit" << editedSelection << "ms";
        QVERIFY2(median < 5.0, qPrintable(QString::number(median)));
        QVERIFY2(selections[94] < 5.0, qPrintable(QString::number(selections[94])));
    }

    void cleanupTestCase()
    {
        // MainWindow actions live in a process-wide collection; destroying a window at exit can crash.
        m_window.release();
    }

private:
    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflSafetySummary test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflSafetySummary.moc"
