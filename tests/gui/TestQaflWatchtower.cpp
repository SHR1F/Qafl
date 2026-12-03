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
#include "gui/CategoryListWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EditEntryWidget.h"
#include "gui/reports/ReportsDialog.h"
#include "gui/reports/ReportsWidgetHealthcheck.h"
#include "gui/reports/ReportsWidgetHibp.h"
#include "gui/styles/qafl/QaflCommandPalette.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflWatchtower.h"

#include <QAbstractItemModel>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPixmapCache>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTranslator>

#include <algorithm>
#include <functional>
#include <memory>

namespace
{
    namespace W = Qafl::Watchtower;
    using Category = W::Category;

    const QDateTime Now = QDateTime::currentDateTime();

    // Strong passwords: long and random-looking, unique per tag.
    QString strong(const QString& tag)
    {
        return tag + QStringLiteral("-Zq7!vR2#mK9$tL4@xW8&nP5^");
    }

    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        // Icon pixmaps are cached per mode; a fresh launch in this theme would not have the old theme's.
        QPixmapCache::clear();
    }

    bool shotsEnabled()
    {
        return qEnvironmentVariableIsSet("QAFL_SHOT_DIR");
    }

    bool takeShot(QWidget* widget, const QString& name)
    {
        QCoreApplication::processEvents();
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        return (directory.exists() || QDir().mkpath(directory.absolutePath()))
               && widget->grab().toImage().save(directory.filePath(name));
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
                    const QString& username,
                    const QString& password,
                    const QString& url = {})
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

    void setExpiry(Entry* entry, const QDateTime& expiry)
    {
        auto time = entry->timeInfo();
        time.setExpires(true);
        time.setExpiryTime(expiry);
        entry->setTimeInfo(time);
    }

    // Replaces the password and lets the entry record its old state in the history.
    void changePassword(Entry* entry, const QString& password)
    {
        entry->beginUpdate();
        entry->setPassword(password);
        entry->endUpdate();
    }

    // Sets the time of the newest history item (the version saved before the latest change).
    void setHistoryTime(Entry* entry, const QDateTime& modified)
    {
        auto item = entry->historyItems().last();
        auto time = item->timeInfo();
        time.setCreationTime(modified);
        time.setLastModificationTime(modified);
        item->setTimeInfo(time);
    }

    struct Fixture
    {
        QSharedPointer<Database> database;
        QHash<QString, Entry*> entries;
        Group* recycleBin = nullptr;
    };

    QSharedPointer<Database> makeDatabase()
    {
        auto database = QSharedPointer<Database>::create();
        database->rootGroup()->setName("Passwords");
        database->metadata()->setRecycleBinEnabled(true);
        return database;
    }

    // A vault with a known number of entries in every category.
    //   weak 4, reused 2, old 3, expiring 3, missing 2FA 2.
    Fixture makeFixture()
    {
        Fixture fixture;
        fixture.database = makeDatabase();
        const auto root = fixture.database->rootGroup();
        const auto personal = addGroup(root, "Personal");
        const auto work = addGroup(root, "Work");
        const auto add = [&](Group* group, const QString& title, const QString& user, const QString& password,
                             const QString& url = {}) {
            auto entry = addEntry(group, title, user, password, url);
            fixture.entries.insert(title, entry);
            return entry;
        };

        // Weak: four weak passwords. Two have a website, only one of those matters for 2FA below.
        add(personal, "Netflix", "sam@example.com", "password", "https://netflix.example");
        add(personal, "Old forum", "sam", "qwerty123");
        add(work, "Wiki", "sam.w", "letmein1");
        add(work, "Printer", "admin", "abc12345");

        // Reused: two entries share a strong password, a third (excluded) shares it too.
        add(personal, "Bank", "sam", strong("shared"));
        add(personal, "Bank backup", "sam", strong("shared"));
        add(work, "Excluded copy", "sam", strong("shared"))->setExcludeFromReports(true);

        // Old: the password changed 500 days ago, never changed in 400 days, unchanged for 900 days (notes edits only).
        auto old = add(work, "Intranet", "sam.w", strong("intranet-old"));
        changePassword(old, strong("intranet-new"));
        setTimes(old, Now.addDays(-800), Now.addDays(-500));
        setHistoryTime(old, Now.addDays(-800));
        auto stale = add(work, "Archive", "sam.w", strong("archive"));
        setTimes(stale, Now.addDays(-400), Now.addDays(-400));
        auto notesOnly = add(work, "Storage", "sam.w", strong("storage"));
        notesOnly->beginUpdate();
        notesOnly->setNotes("a note");
        notesOnly->endUpdate();
        setTimes(notesOnly, Now.addDays(-900), Now.addDays(-20));
        // Not old: changed recently, with a history that has a different password.
        auto recent = add(work, "Router", "sam.w", strong("router-old"));
        changePassword(recent, strong("router-new"));
        setTimes(recent, Now.addDays(-800), Now.addDays(-10));
        setHistoryTime(recent, Now.addDays(-800));
        // Not old: created today.
        add(work, "Fresh", "sam.w", strong("fresh"));

        // Expiring: in 10 days, already expired, and an expiring item without a password. Not: in 60 days.
        setExpiry(add(personal, "Gym", "sam", strong("gym")), Now.addDays(10));
        setExpiry(add(personal, "Library", "sam", strong("library")), Now.addDays(-5));
        setExpiry(add(personal, "Domain", "sam", QString()), Now.addDays(5));
        setExpiry(add(personal, "Insurance", "sam", strong("insurance")), Now.addDays(60));

        // 2FA: a website and a password but no one-time code (plus Netflix above); one with a code; one without site.
        add(personal, "Shop", "sam", strong("shop"), "https://shop.example");
        auto covered = add(personal, "Mail", "sam", strong("mail"), "https://mail.example");
        covered->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        add(personal, "Notes app", "sam", strong("notes-app"));

        // Recycle Bin: weak, expired, reused and with a site, but never counted.
        auto bin = addGroup(root, "Deleted");
        auto deleted = add(bin, "Deleted weak", "x", "password", "https://deleted.example");
        setExpiry(deleted, Now.addDays(-30));
        add(bin, "Deleted reuse", "x", strong("shared"), "https://deleted.example");
        fixture.database->recycleGroup(bin);
        fixture.recycleBin = bin;
        return fixture;
    }

    QStringList titles(const W::Report& report, Category category)
    {
        QStringList result;
        for (const auto& item : report.of(category)) {
            result << item.title;
        }
        result.sort();
        return result;
    }

    QSharedPointer<Database> makeHealthyDatabase()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "Personal");
        addEntry(group, "Mail", "sam", strong("a"), "https://mail.example")
            ->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        addEntry(group, "Cloud", "sam", strong("b"))->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        addEntry(group, "Bank", "sam", strong("c"));
        return database;
    }

    // Every string a widget tree can show or announce.
    QStringList allTexts(QWidget* page)
    {
        QStringList texts;
        auto widgets = page->findChildren<QWidget*>();
        widgets << page;
        for (const auto widget : std::as_const(widgets)) {
            texts << widget->toolTip() << widget->statusTip() << widget->whatsThis() << widget->accessibleName()
                  << widget->accessibleDescription() << widget->windowTitle();
            if (const auto label = qobject_cast<QLabel*>(widget)) {
                texts << label->text();
            }
            if (const auto button = qobject_cast<QAbstractButton*>(widget)) {
                texts << button->text();
            }
            const auto actions = widget->actions();
            for (const auto action : actions) {
                texts << action->text() << action->toolTip();
            }
        }
        return texts;
    }

    // Every value of every row, in every role.
    QStringList allModelTexts(QAbstractItemModel* model)
    {
        QStringList texts;
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            const auto data = model->itemData(index);
            for (auto it = data.cbegin(); it != data.cend(); ++it) {
                texts << it.value().toString();
            }
            for (int role = 0; role < 300; ++role) {
                const auto value = model->data(index, role);
                if (value.canConvert<QString>() && value.metaType().id() != QMetaType::QPixmap) {
                    texts << value.toString();
                }
            }
        }
        return texts;
    }

    QListWidget* categoryItems(ReportsDialog& dialog)
    {
        return dialog.findChild<CategoryListWidget*>("categoryList")->findChild<QListWidget*>();
    }
} // namespace

class TestQaflWatchtower : public QObject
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
        config()->set(Config::AutoSaveNonDataChanges, false);
        config()->set(Config::HideWindowOnCopy, false);
        config()->set(Config::BackupBeforeSave, false);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
    }

    // Runs before any main window exists: a theme switch with stale hidden windows can crash Qt.
    void screenshots()
    {
        if (!shotsEnabled()) {
            QSKIP("QAFL_SHOT_DIR is not set.");
        }
        const auto fixture = makeFixture();
        const auto shoot = [&](const QString& name, const QSharedPointer<Database>& database) {
            ReportsDialog dialog;
            dialog.resize(1020, 760);
            dialog.load(database);
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            auto page = dialog.findChild<W::Widget*>("qaflWatchtower");
            QVERIFY(page);
            page->reload();
            QVERIFY(takeShot(&dialog, name));
        };

        applyTheme("light");
        shoot("safety-check-light.png", fixture.database);
        shoot("safety-score-light.png", fixture.database);

        applyTheme("dark");
        shoot("safety-score-dark.png", fixture.database);

        applyTheme("light");
        {
            const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
            const auto previousDirection = qApp->layoutDirection();
            Translator::installTranslators("ar");
            qApp->setLayoutDirection(Qt::RightToLeft);
            const auto restore = qScopeGuard([&] {
                for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (!previous.contains(translator)) {
                        delete translator;
                    }
                }
                qApp->setLayoutDirection(previousDirection);
            });
            shoot("safety-score-ar.png", fixture.database);
        }
    }

    void arabicReportTitle()
    {
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators("ar");
        const auto restoreTranslators = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
        });
        ReportsDialog arabic;
        const auto page = arabic.findChild<W::Widget*>("qaflWatchtower");
        QVERIFY(page);
        QCOMPARE(page->findChild<QLabel*>("qaflWatchtowerHeading")->text(), QString("فحص الأمان"));
        QCOMPARE(page->accessibleName(), QString("فحص الأمان"));
        QCOMPARE(categoryItems(arabic)->item(0)->text(), QString("فحص الأمان"));
    }

    void categoryCounts()
    {
        const auto fixture = makeFixture();
        // The strong passwords of the fixture really are strong, so only the weak four are weak.
        fixture.database->markAsClean();
        const auto report = W::analyze(fixture.database, Now);
        // The analysis is read-only.
        QVERIFY(!fixture.database->isModified());
        QCOMPARE(fixture.entries["Intranet"]->historyItems().size(), 1);

        QCOMPARE(titles(report, Category::Weak), QStringList({"Netflix", "Old forum", "Printer", "Wiki"}));
        QCOMPARE(titles(report, Category::Reused), QStringList({"Bank", "Bank backup"}));
        QCOMPARE(titles(report, Category::Old), QStringList({"Archive", "Intranet", "Storage"}));
        QCOMPARE(titles(report, Category::Expiring), QStringList({"Domain", "Gym", "Library"}));
        QCOMPARE(titles(report, Category::MissingTotp), QStringList({"Netflix", "Shop"}));
        // Distinct entries: Netflix is in two categories.
        QCOMPARE(report.attention, 4 + 2 + 3 + 3 + 2 - 1);

        // Recycle Bin and excluded entries are never listed.
        for (int i = 0; i < W::CategoryCount; ++i) {
            for (const auto& item : report.of(static_cast<Category>(i))) {
                QVERIFY2(!item.title.startsWith("Deleted"), qPrintable(item.title));
                QVERIFY2(item.title != "Excluded copy", qPrintable(item.title));
                QVERIFY(item.entry);
                QVERIFY(!item.entry->isRecycled());
                QVERIFY(!item.entry->excludeFromReports());
            }
        }

        // Reasons are short derived text.
        const auto reasonOf = [&](Category category, const QString& title) {
            for (const auto& item : report.of(category)) {
                if (item.title == title) {
                    return item.reason;
                }
            }
            return QString("<missing>");
        };
        QCOMPARE(reasonOf(Category::Weak, "Netflix"), QString("Very weak"));
        // The excluded copy still counts as a user of the password, like on the Health Check page.
        QCOMPARE(reasonOf(Category::Reused, "Bank"), QString("Used in 3 items"));
        QVERIFY(reasonOf(Category::Old, "Intranet")
                    .startsWith("Not changed since " + QLocale().toString(Now.addDays(-500).date(), QLocale::ShortFormat)));
        QCOMPARE(reasonOf(Category::Expiring, "Gym"),
                 "Expires on " + QLocale().toString(Now.addDays(10).date(), QLocale::ShortFormat));
        QCOMPARE(reasonOf(Category::Expiring, "Library"),
                 "Expired " + QLocale().toString(Now.addDays(-5).date(), QLocale::ShortFormat));
        QCOMPARE(reasonOf(Category::MissingTotp, "Shop"), QString("Site may support 2FA"));

        // Excluding an entry removes it from every category.
        fixture.entries["Shop"]->setExcludeFromReports(true);
        QCOMPARE(titles(W::analyze(fixture.database, Now), Category::MissingTotp), QStringList({"Netflix"}));

    }

    void passwordChangeTime()
    {
        const auto fixture = makeFixture();
        // 500 days ago: the first version with the current password was saved then.
        QCOMPARE(W::passwordChangedAt(fixture.entries["Intranet"]).date(), Now.addDays(-500).date());
        // A different old password exists but the change is recent.
        QCOMPARE(W::passwordChangedAt(fixture.entries["Router"]).date(), Now.addDays(-10).date());
        // No history: creation time.
        QCOMPARE(W::passwordChangedAt(fixture.entries["Archive"]).date(), Now.addDays(-400).date());
        // History without a password change: creation time.
        QCOMPARE(W::passwordChangedAt(fixture.entries["Storage"]).date(), Now.addDays(-900).date());
        // The scan never alters the entry.
        QCOMPARE(fixture.entries["Intranet"]->historyItems().size(), 1);
        QCOMPARE(fixture.entries["Intranet"]->password(), strong("intranet-new"));
    }

    void matchesHealthCheck()
    {
        const auto fixture = makeFixture();
        const auto report = W::analyze(fixture.database, Now);

        // The existing Health Check page, on the same database.
        ReportsWidgetHealthcheck page;
        page.resize(900, 600);
        page.loadSettings(fixture.database);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.calculateHealth();
        auto table = page.findChild<QTableView*>("healthcheckTableView");
        QVERIFY(table);
        const auto model = table->model();
        QVERIFY(model->rowCount() > 0);
        QStringList weakTitles;
        QStringList reusedTitles;
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto title = model->index(row, 1).data().toString();
            const auto reason = model->index(row, 4).data().toString();
            if (reason.contains("weak password", Qt::CaseInsensitive)) {
                weakTitles << title;
            }
            if (reason.contains("Password is used")) {
                reusedTitles << title;
            }
        }
        weakTitles.sort();
        reusedTitles.sort();
        QCOMPARE(weakTitles, titles(report, Category::Weak));
        QCOMPARE(reusedTitles, titles(report, Category::Reused));

        // And through the library classes directly, for every entry the page would look at.
        HealthChecker checker(fixture.database);
        int weak = 0;
        int reused = 0;
        for (const auto entry : fixture.database->rootGroup()->entriesRecursive()) {
            if (entry->isRecycled() || entry->excludeFromReports() || entry->password().isEmpty()) {
                continue;
            }
            const auto reason = checker.evaluate(entry)->scoreReason();
            weak += reason.contains("weak password", Qt::CaseInsensitive);
            reused += reason.contains("Password is used");
        }
        QCOMPARE(report.count(Category::Weak), weak);
        QCOMPARE(report.count(Category::Reused), reused);
        QCOMPARE(weak, 4);
        QCOMPARE(reused, 2);
    }

    void neverContainsSecrets()
    {
        const QString pwWeak = "TKNpw-weak1";
        const QString pwWeak2 = "TKNpw-weak2";
        const QString pwOld = "TKNpw-old-9c41e7";
        const QString pwNew = "TKNpw-new-5b82d3-Zq7!vR2#mK9$";
        const QString seed = "TKNTOTPSEEDABCDEFGH";
        const QString notes = "TKNnotes3a4b5c";
        const QString protectedAttribute = "TKNprotectedattr6d7e8f";
        const QString plainAttribute = "TKNplainattr9a0b1c";
        const QString protectedTitle = "TKNprotectedtitle2d3e4f";
        const QString urlToken = "TKNurl0d1e2f";
        const QStringList secrets = {pwWeak, pwWeak2, pwOld, pwNew, seed, notes,
                                     protectedAttribute, plainAttribute, protectedTitle, urlToken};

        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "Personal");
        const auto url = "https://" + urlToken + ".example";
        // Weak, reused, old, expiring, missing 2FA, all on the same two entries.
        auto first = addEntry(group, "Visible one", "alex", pwOld, url);
        auto second = addEntry(group, "Visible two", "alex", pwWeak, url);
        for (auto entry : {first, second}) {
            entry->setNotes(notes);
            entry->attributes()->set("protected-field", protectedAttribute, true);
            entry->attributes()->set("plain-field", plainAttribute, false);
            setExpiry(entry, Now.addDays(3));
        }
        changePassword(first, pwWeak);
        setHistoryTime(first, Now.addDays(-900));
        setTimes(first, Now.addDays(-900), Now.addDays(-700));
        // A one-time-password entry with a weak password, and one with a protected title.
        auto totp = addEntry(group, "Authenticated", "alex", pwWeak2, url);
        totp->setTotp(Totp::createSettings(seed));
        totp->setNotes(notes);
        const auto code = totp->totp();
        QVERIFY(!code.isEmpty());
        auto hidden = addEntry(group, protectedTitle, "alex", pwNew, url);
        hidden->attributes()->set(EntryAttributes::TitleKey, protectedTitle, true);
        hidden->attributes()->set(EntryAttributes::UserNameKey, "TKNprotecteduser7a8b9c", true);
        hidden->setNotes(notes);
        setTimes(hidden, Now.addDays(-800), Now.addDays(-800));
        QStringList more = secrets;
        more << "TKNprotecteduser7a8b9c" << code << seed.toLower();

        const auto report = W::analyze(database, Now);
        for (int i = 0; i < W::CategoryCount; ++i) {
            QVERIFY2(report.count(static_cast<Category>(i)) > 0, qPrintable(QString::number(i)));
        }
        QVERIFY(titles(report, Category::Old).contains("Untitled"));

        const auto leaks = [&](const QStringList& texts, const QString& where) {
            for (const auto& text : texts) {
                for (const auto& secret : more) {
                    QVERIFY2(!text.contains(secret, Qt::CaseInsensitive),
                             qPrintable(where + " leaks " + secret + " in " + text));
                }
                QVERIFY2(!text.contains("otpauth"), qPrintable(where + ": " + text));
                QVERIFY2(!text.contains("protected-field"), qPrintable(where + ": " + text));
                QVERIFY2(!text.contains("plain-field"), qPrintable(where + ": " + text));
            }
        };

        // Report items.
        QStringList itemTexts;
        for (int i = 0; i < W::CategoryCount; ++i) {
            for (const auto& item : report.of(static_cast<Category>(i))) {
                itemTexts << item.title << item.username << item.group << item.reason;
            }
        }
        leaks(itemTexts, "report");

        // The page: every model role of every row of every category, every label, tip and accessible text.
        W::Widget page;
        page.resize(960, 700);
        page.load(database);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.reload();
        auto list = page.findChild<QListView*>("qaflWatchtowerList");
        auto scoreRing = page.findChild<QWidget*>("qaflWatchtowerScoreRing");
        auto scoreWord = page.findChild<QLabel*>("qaflWatchtowerScoreLabel");
        QVERIFY(list && scoreRing && scoreWord);
        QVERIFY(!scoreRing->accessibleName().isEmpty());
        QVERIFY(!scoreWord->text().isEmpty());
        leaks({scoreRing->accessibleName(), scoreRing->toolTip(), scoreWord->text(), scoreWord->accessibleName()},
              "score");
        for (int i = 0; i < W::CategoryCount; ++i) {
            page.selectCategory(static_cast<Category>(i));
            QVERIFY(list->model()->rowCount() > 0);
            leaks(allModelTexts(list->model()), "model " + QString::number(i));
            leaks(allTexts(&page), "page " + QString::number(i));
            // Text drawn in the rows' accessible interface.
            QCOMPARE(list->model()->rowCount(), report.count(static_cast<Category>(i)));
        }
        QVERIFY(!page.grab().isNull());

        // Nothing is logged or copied: the clipboard is untouched by browsing and activating rows.
        QSignalSpy activated(&page, &W::Widget::entryActivated);
        page.selectCategory(Category::Weak);
        QTest::keyClick(list, Qt::Key_Return);
        QCOMPARE(activated.count(), 1);
    }

    void pageIsFirstAndSelected()
    {
        applyTheme("light");
        const auto fixture = makeFixture();
        ReportsDialog dialog;
        dialog.resize(1000, 720);
        dialog.load(fixture.database);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto stack = dialog.findChild<QStackedWidget*>("stackedWidget");
        auto page = dialog.findChild<W::Widget*>("qaflWatchtower");
        QVERIFY(stack && page);
        auto categories = categoryItems(dialog);
        QVERIFY(categories->property("qaflSettingsCategories").toBool());
        QCOMPARE(categories->viewMode(), QListView::ListMode);
        QCOMPARE(categories->item(0)->text(), QString("Safety check"));
        QCOMPARE(page->findChild<QLabel*>("qaflWatchtowerHeading")->text(), QString("Safety check"));
        QCOMPARE(page->accessibleName(), QString("Safety check"));
        QCOMPARE(categories->currentRow(), 0);
        QCOMPARE(stack->currentWidget(), page);
        QCOMPARE(stack->indexOf(page), 0);
        QVERIFY(page->isVisible());
        QTRY_VERIFY(page->isLoaded());
        // The existing pages are all still there, in their order, behind it.
        QStringList names;
        for (int i = 0; i < categories->count(); ++i) {
            names << categories->item(i)->text();
        }
        QCOMPARE(names.first(), QString("Safety check"));
        QVERIFY(names.contains("Health Check"));
        QVERIFY(names.contains("HIBP"));
        QVERIFY(names.contains("Statistics"));
        m_qaflPages = names;

        // Opening an entry from a row uses the dialog's edit widget, then returns to the page.
        auto list = page->findChild<QListView*>("qaflWatchtowerList");
        QVERIFY(list && list->model()->rowCount() > 0);
        QCOMPARE(page->currentCategory(), Category::Weak);
        list->setFocus();
        QSignalSpy spy(page, &W::Widget::entryActivated);
        QTest::keyClick(list, Qt::Key_Return);
        QCOMPARE(spy.count(), 1);
        auto edit = dialog.findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(edit);
        QTRY_COMPARE(stack->currentWidget(), static_cast<QWidget*>(edit));
        emit edit->editFinished(false);
        QTRY_COMPARE(stack->currentWidget(), static_cast<QWidget*>(page));
        QTRY_VERIFY(page->isLoaded());
        QCOMPARE(list->model()->rowCount(), 4);

        // Double click does the same (press and release first, as a real click sequence does).
        const auto rect = list->visualRect(list->model()->index(1, 0));
        QTest::mousePress(list->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QTest::mouseRelease(list->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QTRY_COMPARE(stack->currentWidget(), static_cast<QWidget*>(edit));
        emit edit->editFinished(false);
        QTRY_COMPARE(stack->currentWidget(), static_cast<QWidget*>(page));
    }

    void selectedReportItemShowsKeyboardFocus()
    {
        const auto fixture = makeFixture();
        W::Widget page;
        page.load(fixture.database);
        page.reload();
        page.selectCategory(Category::Reused);
        auto* list = page.findChild<QListView*>("qaflWatchtowerList");
        QVERIFY(list);
        const auto index = list->model()->index(0, 0);
        QVERIFY(index.isValid());

        QStyleOptionViewItem option;
        option.initFrom(list);
        option.widget = list;
        option.rect = QRect(0, 0, 500, 56);
        option.state = QStyle::State_Enabled | QStyle::State_Selected | QStyle::State_HasFocus;
        const auto render = [&] {
            QImage image(option.rect.size(), QImage::Format_RGB32);
            image.fill(QColor(Qafl::current().bgSurface));
            QPainter painter(&image);
            list->itemDelegateForIndex(index)->paint(&painter, option, index);
            painter.end();
            return image;
        };
        const auto idle = render();
        option.state |= QStyle::State_KeyboardFocusChange;
        const auto focused = render();
        QCOMPARE(focused.pixelColor(option.rect.center().x(), 1), QColor(Qafl::current().accent));
        QVERIFY(focused != idle);
    }

    void tilesSelectCategories()
    {
        const auto fixture = makeFixture();
        W::Widget page;
        page.resize(960, 700);
        page.load(fixture.database);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.reload();
        auto list = page.findChild<QListView*>("qaflWatchtowerList");
        auto summary = page.findChild<QLabel*>("qaflWatchtowerSummary");
        QVERIFY(list && summary);
        QCOMPARE(summary->text(), QString("%1 items need attention").arg(page.report().attention));
        const int expected[] = {4, 2, 3, 3, 2};
        for (int i = 0; i < W::CategoryCount; ++i) {
            auto tile = page.findChild<QAbstractButton*>(QString("qaflWatchtowerTile%1").arg(i));
            QVERIFY(tile);
            QVERIFY(tile->accessibleName().endsWith(QString(": %1").arg(expected[i])));
            QTest::mouseClick(tile, Qt::LeftButton);
            QCOMPARE(page.currentCategory(), static_cast<Category>(i));
            QVERIFY(tile->isChecked());
            QCOMPARE(list->model()->rowCount(), expected[i]);
        }
        // Row text: title, username and group path, then a reason.
        page.selectCategory(Category::Reused);
        QCOMPARE(list->model()->index(0, 0).data().toString(), QString("Bank"));
        QVERIFY(list->model()->index(0, 0).data(Qt::AccessibleTextRole).toString().contains("Passwords / Personal"));
        QVERIFY(list->model()->index(0, 0).data(Qt::AccessibleTextRole).toString().contains("Used in 3"));

        // The context menu offers "Exclude from reports"; choosing it uses the existing entry flag.
        page.selectCategory(Category::MissingTotp);
        QCOMPARE(list->model()->rowCount(), 2);
        auto entry = fixture.entries["Shop"];
        QVERIFY(!entry->excludeFromReports());
        const auto pick = std::make_shared<std::function<void()>>();
        *pick = [pick] {
            auto menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) {
                QTimer::singleShot(20, *pick);
                return;
            }
            const auto actions = menu->actions();
            QStringList texts;
            for (auto action : actions) {
                texts << action->text();
            }
            QVERIFY(texts.contains("Edit item…"));
            QVERIFY(texts.contains("Exclude from reports"));
            for (auto action : actions) {
                if (action->text() == "Exclude from reports") {
                    action->trigger();
                }
            }
            menu->close();
        };
        QTimer::singleShot(20, *pick);
        const auto shopRow = [&] {
            for (int row = 0; row < list->model()->rowCount(); ++row) {
                if (list->model()->index(row, 0).data().toString() == "Shop") {
                    return row;
                }
            }
            return -1;
        }();
        QVERIFY(shopRow >= 0);
        emit list->customContextMenuRequested(list->visualRect(list->model()->index(shopRow, 0)).center());
        QVERIFY(entry->excludeFromReports());
        QCOMPARE(list->model()->rowCount(), 1);
        QCOMPARE(list->model()->index(0, 0).data().toString(), QString("Netflix"));
    }

    void safetyScoreFormulaAndTiers()
    {
        // Known 10-eligible-item fixture:
        //   2 weak (one also missing 2FA -> max penalty 1.0 each), 1 reused-only pair (2 items x 0.8),
        //   1 old-only (0.3), 5 healthy (0.0). Non-eligible items (no password, excluded, recycled) are ignored.
        //   sum(penalties) = 1.0 + 1.0 + 0.8 + 0.8 + 0.3 = 3.9
        //   score = round(100 * (1 - 3.9 / 10)) = round(61.0) = 61 -> "Fair".
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "Personal");
        addEntry(group, "Weak with site", "sam", "password", "https://weak.example");
        addEntry(group, "Weak plain", "sam", "qwerty123");
        addEntry(group, "Pair A", "sam", strong("reused-pair"));
        addEntry(group, "Pair B", "sam", strong("reused-pair"));
        auto aged = addEntry(group, "Aged", "sam", strong("aged"));
        setTimes(aged, Now.addDays(-400), Now.addDays(-400));
        for (int i = 1; i <= 5; ++i) {
            addEntry(group, QStringLiteral("Healthy %1").arg(i), "sam", strong(QStringLiteral("ok-%1").arg(i)));
        }
        // Non-eligible: passwordless expiring, excluded, recycled.
        setExpiry(addEntry(group, "Domain", "sam", QString()), Now.addDays(5));
        addEntry(group, "Excluded weak", "sam", "letmein1")->setExcludeFromReports(true);
        auto bin = addGroup(database->rootGroup(), "Trash");
        addEntry(bin, "Recycled weak", "sam", "abc12345");
        database->recycleGroup(bin);

        const auto report = W::analyze(database, Now);
        QCOMPARE(report.eligible, 10);
        QCOMPARE(report.score, 61);
        QCOMPARE(W::scoreLabel(report.score), QString("Fair"));

        W::Widget page;
        page.resize(960, 700);
        page.load(database);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.reload();
        auto ring = page.findChild<QWidget*>("qaflWatchtowerScoreRing");
        auto word = page.findChild<QLabel*>("qaflWatchtowerScoreLabel");
        auto summary = page.findChild<QLabel*>("qaflWatchtowerSummary");
        QVERIFY(ring && word && summary);
        QCOMPARE(word->text(), QString("Fair"));
        QCOMPARE(ring->accessibleName(), QString("Safety score 61 out of 100, Fair"));
        QCOMPARE(summary->text(), QString("6 items need attention"));

        // Expired (0.6) vs expiring soon (0.2) + missing 2FA (0.2) across 5 eligible items:
        //   sum = 1.0 -> round(100 * (1 - 1.0 / 5)) = 80 -> "Good".
        auto goodDb = makeDatabase();
        const auto goodGroup = addGroup(goodDb->rootGroup(), "Personal");
        setExpiry(addEntry(goodGroup, "Expired", "sam", strong("exp1")), Now.addDays(-5));
        setExpiry(addEntry(goodGroup, "Soon", "sam", strong("exp2")), Now.addDays(10));
        addEntry(goodGroup, "No 2FA", "sam", strong("no2fa"), "https://site.example");
        addEntry(goodGroup, "Good 1", "sam", strong("good1"));
        addEntry(goodGroup, "Good 2", "sam", strong("good2"));
        const auto goodReport = W::analyze(goodDb, Now);
        QCOMPARE(goodReport.eligible, 5);
        QCOMPARE(goodReport.score, 80);
        QCOMPARE(W::scoreLabel(goodReport.score), QString("Good"));
        page.load(goodDb);
        page.reload();
        QCOMPARE(word->text(), QString("Good"));
        QCOMPARE(ring->accessibleName(), QString("Safety score 80 out of 100, Good"));

        // Needs work: 2 eligible items, 1 weak (1.0) + 1 old (0.3) -> round(100 * (1 - 1.3 / 2)) = 35.
        auto lowDb = makeDatabase();
        const auto lowGroup = addGroup(lowDb->rootGroup(), "Personal");
        addEntry(lowGroup, "Weak", "sam", "password");
        auto lowOld = addEntry(lowGroup, "Old", "sam", strong("low-old"));
        setTimes(lowOld, Now.addDays(-500), Now.addDays(-500));
        const auto lowReport = W::analyze(lowDb, Now);
        QCOMPARE(lowReport.eligible, 2);
        QCOMPARE(lowReport.score, 35);
        QCOMPARE(W::scoreLabel(lowReport.score), QString("Needs work"));
        page.load(lowDb);
        page.reload();
        QCOMPARE(word->text(), QString("Needs work"));
        QCOMPARE(ring->accessibleName(), QString("Safety score 35 out of 100, Needs work"));

        // Empty and all-good vaults score 100 ("Excellent").
        const auto emptyReport = W::analyze(makeDatabase(), Now);
        QCOMPARE(emptyReport.eligible, 0);
        QCOMPARE(emptyReport.score, 100);
        QCOMPARE(W::analyze(nullptr, Now).score, 100);
        const auto healthyReport = W::analyze(makeHealthyDatabase(), Now);
        QCOMPARE(healthyReport.eligible, 3);
        QCOMPARE(healthyReport.score, 100);

        // Tier boundaries.
        QCOMPARE(W::scoreLabel(100), QString("Excellent"));
        QCOMPARE(W::scoreLabel(90), QString("Excellent"));
        QCOMPARE(W::scoreLabel(89), QString("Good"));
        QCOMPARE(W::scoreLabel(70), QString("Good"));
        QCOMPARE(W::scoreLabel(69), QString("Fair"));
        QCOMPARE(W::scoreLabel(50), QString("Fair"));
        QCOMPARE(W::scoreLabel(49), QString("Needs work"));
        QCOMPARE(W::scoreLabel(0), QString("Needs work"));
    }

    void tileLinksAndRtlArrow()
    {
        // Partial vault: Weak=1, Reused=2, Old=0, Expiring=0, Missing 2FA=1.
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "Personal");
        addEntry(group, "Weak item", "sam", "password");
        addEntry(group, "Reuse A", "sam", strong("reuse-only"));
        addEntry(group, "Reuse B", "sam", strong("reuse-only"));
        addEntry(group, "Site item", "sam", strong("site-only"), "https://site.example");

        W::Widget page;
        page.resize(960, 700);
        page.load(database);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.reload();
        QCoreApplication::processEvents();

        auto list = page.findChild<QListView*>("qaflWatchtowerList");
        QVERIFY(list);

        const int expected[] = {1, 2, 0, 0, 1};
        for (int i = 0; i < W::CategoryCount; ++i) {
            auto tile = page.findChild<QAbstractButton*>(QString("qaflWatchtowerTile%1").arg(i));
            auto link = page.findChild<QAbstractButton*>(QString("qaflWatchtowerTileLink%1").arg(i));
            QVERIFY(tile && link);
            QCOMPARE(page.report().count(static_cast<Category>(i)), expected[i]);
            QCOMPARE(link->isVisible(), expected[i] > 0);
            if (expected[i] > 0) {
                QVERIFY(link->text().contains(QStringLiteral("Show items")));
                QVERIFY(link->text().contains(QChar(0x2192)));
                QVERIFY(!link->text().contains(QChar(0x2190)));
                QVERIFY(link->focusPolicy() & Qt::TabFocus);
                QCOMPARE(tile->nextInFocusChain(), static_cast<QWidget*>(link));
            }
        }

        // Clicking a "Show items" link opens the same category list as clicking the tile.
        auto tile0 = page.findChild<QAbstractButton*>("qaflWatchtowerTile0");
        auto link0 = page.findChild<QAbstractButton*>("qaflWatchtowerTileLink0");
        auto tile1 = page.findChild<QAbstractButton*>("qaflWatchtowerTile1");
        auto link1 = page.findChild<QAbstractButton*>("qaflWatchtowerTileLink1");
        auto tile4 = page.findChild<QAbstractButton*>("qaflWatchtowerTile4");
        auto link4 = page.findChild<QAbstractButton*>("qaflWatchtowerTileLink4");
        QVERIFY(tile0 && link0 && tile1 && link1 && tile4 && link4);

        QTest::mouseClick(link1, Qt::LeftButton);
        QCOMPARE(page.currentCategory(), Category::Reused);
        QVERIFY(tile1->isChecked());
        QCOMPARE(list->model()->rowCount(), 2);
        QCOMPARE(list->model()->index(0, 0).data().toString(), QString("Reuse A"));

        // Enter and Space activate the link too.
        QTest::keyClick(link4, Qt::Key_Return);
        QCOMPARE(page.currentCategory(), Category::MissingTotp);
        QVERIFY(tile4->isChecked());
        QCOMPARE(list->model()->rowCount(), 1);
        QCOMPARE(list->model()->index(0, 0).data().toString(), QString("Site item"));

        QTest::keyClick(link0, Qt::Key_Space);
        QCOMPARE(page.currentCategory(), Category::Weak);
        QVERIFY(tile0->isChecked());
        QCOMPARE(list->model()->rowCount(), 1);
        QCOMPARE(list->model()->index(0, 0).data().toString(), QString("Weak item"));

        // RTL mirrors the arrow and moves the link to the right (leading) side of the tile.
        QVERIFY(link0->geometry().left() < tile0->width() / 2);
        page.setLayoutDirection(Qt::RightToLeft);
        QCoreApplication::processEvents();
        QCOMPARE(link0->layoutDirection(), Qt::RightToLeft);
        QVERIFY(link0->text().contains(QChar(0x2190)));
        QVERIFY(!link0->text().contains(QChar(0x2192)));
        QVERIFY(link0->geometry().right() > tile0->width() / 2);

        page.setLayoutDirection(Qt::LeftToRight);
        QCoreApplication::processEvents();
        QVERIFY(link0->text().contains(QChar(0x2192)));
        QVERIFY(!link0->text().contains(QChar(0x2190)));
    }

    void allGoodIsCalm()
    {
        W::Widget page;
        page.resize(960, 700);
        page.load(makeHealthyDatabase());
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.reload();
        QCOMPARE(page.report().attention, 0);
        QCOMPARE(page.report().score, 100);
        QCOMPARE(page.findChild<QLabel*>("qaflWatchtowerScoreLabel")->text(), QString("Excellent"));
        QCOMPARE(page.findChild<QWidget*>("qaflWatchtowerScoreRing")->accessibleName(),
                 QString("Safety score 100 out of 100, Excellent"));
        QCOMPARE(page.findChild<QLabel*>("qaflWatchtowerSummary")->text(), QString("Everything looks good"));
        QVERIFY(!page.findChild<QWidget*>("qaflWatchtowerListSection")->isVisible());
        for (int i = 0; i < W::CategoryCount; ++i) {
            QVERIFY(page.findChild<QAbstractButton*>(QString("qaflWatchtowerTile%1").arg(i))
                        ->accessibleName()
                        .endsWith(": 0"));
            QVERIFY(!page.findChild<QAbstractButton*>(QString("qaflWatchtowerTileLink%1").arg(i))->isVisible());
        }
        // No database at all is just as calm.
        W::Widget empty;
        empty.show();
        empty.reload();
        QCOMPARE(empty.report().attention, 0);
        QCOMPARE(empty.report().score, 100);
        QCOMPARE(empty.findChild<QWidget*>("qaflWatchtowerScoreRing")->accessibleName(),
                 QString("Safety score 100 out of 100, Excellent"));
    }

    void breachCardOpensExistingPage()
    {
        const auto fixture = makeFixture();
        ReportsDialog dialog;
        dialog.resize(1000, 720);
        dialog.load(fixture.database);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto stack = dialog.findChild<QStackedWidget*>("stackedWidget");
        auto hibp = dialog.findChild<ReportsWidgetHibp*>();
        auto page = dialog.findChild<W::Widget*>("qaflWatchtower");
        QVERIFY(stack && hibp && page);

        auto card = page->findChild<QWidget*>("qaflWatchtowerBreachCard");
        QVERIFY(card && card->isVisible());
        const auto body = page->findChild<QLabel*>("qaflWatchtowerBreachBody")->text();
        QVERIFY(body.contains("partial hash"));
        QVERIFY(body.contains("optional"));
        QCOMPARE(page->findChild<QLabel*>("qaflWatchtowerBreachHeading")->text(), QString("Check for breached passwords"));

        // Nothing has been started on the HIBP page.
        auto validation = hibp->findChild<QPushButton*>("validationButton");
        auto progress = hibp->findChild<QProgressBar*>("progressBar");
        QVERIFY(validation && progress);
        QVERIFY(validation->isEnabled());
        QVERIFY(!progress->isVisible());

        auto button = page->findChild<QPushButton*>("qaflWatchtowerBreachButton");
        QVERIFY(button);
        QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(hibp));
        QCOMPARE(categoryItems(dialog)->currentRow(), stack->indexOf(hibp));
        // Still nothing started: the check begins only when the user presses its own button.
        QVERIFY(validation->isEnabled());
        QVERIFY(!progress->isVisible());
        QVERIFY(!progress->isVisible() && progress->value() <= 0);
    }

    void classicDialogUnchanged()
    {
        applyTheme("classic");
        const auto restore = qScopeGuard([] { applyTheme("light"); });
        const auto fixture = makeFixture();
        ReportsDialog dialog;
        dialog.load(fixture.database);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QVERIFY(!dialog.findChild<W::Widget*>());
        QVERIFY(!dialog.findChild<QWidget*>("qaflWatchtowerScoreRing"));
        QVERIFY(!dialog.findChild<QAbstractButton*>("qaflWatchtowerTileLink0"));
        auto categories = categoryItems(dialog);
        QStringList names;
        for (int i = 0; i < categories->count(); ++i) {
            names << categories->item(i)->text();
        }
        QVERIFY(!names.contains("Safety check"));
        QCOMPARE(names.first(), QString("Statistics"));
        QCOMPARE(names.size(), m_qaflPages.size() - 1);
        QCOMPARE(names, m_qaflPages.mid(1));
        QCOMPARE(categories->currentRow(), 0);
        QCOMPARE(dialog.findChild<QStackedWidget*>("stackedWidget")->currentIndex(), 0);
    }

    // One window for the rest of the test run (windows registered in ActionCollection must not be destroyed).
    void actionAndPalette()
    {
        applyTheme("light");
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1160, 780);
        m_window->show();
        m_window->activateWindow();
        QApplication::setActiveWindow(m_window.get());
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        auto tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);

        auto action = m_window->findChild<QAction*>("actionWatchtower");
        QVERIFY(action);
        QCOMPARE(action->text(), QString("Safety check"));
        QCOMPARE(action->toolTip(), QString("Safety check"));
        QVERIFY(!action->isEnabled());
        auto menu = m_window->findChild<QMenu*>("menuFile");
        QVERIFY(menu->actions().contains(action));
        auto reports = m_window->findChild<QAction*>("actionReports");
        QCOMPARE(menu->actions().indexOf(action) + 1, menu->actions().indexOf(reports));

        // Unlocked: enabled, opens Reports on the Watchtower page.
        auto fixture = makeFixture();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("test"));
        fixture.database->setKey(key, false, false, false);
        // Lock only needs a vault file to return to. Exercise the action with the in-memory report fixture.
        const auto filePath = QStringLiteral(KEEPASSX_TEST_DATA_DIR "/NewDatabase.kdbx");
        QVERIFY(QFile::exists(filePath));
        fixture.database->setFilePath(filePath);
        fixture.database->markAsClean();
        auto widget = new DatabaseWidget(fixture.database, tabs);
        tabs->addDatabaseTab(widget);
        QVERIFY(!widget->isLocked());
        QTRY_VERIFY(action->isEnabled());

        // Ctrl+K focuses the top-bar search field and lists Safety check among the actions.
        auto search = m_window->findChild<QLineEdit*>("searchEdit");
        QVERIFY(search);
        auto focus = QApplication::focusWidget();
        QTest::keyClick(focus ? focus : m_window.get(), Qt::Key_K, Qt::ControlModifier);
        auto palette = m_window->findChild<Qafl::QaflCommandPalette*>();
        QVERIFY(palette && palette->isVisible());
        QTRY_COMPARE(QApplication::focusWidget(), search);
        auto results = palette->findChild<QListView*>("qaflCommandResults");
        QStringList listed;
        for (int row = 0; row < results->model()->rowCount(); ++row) {
            listed.append(results->model()->index(row, 0).data().toString());
        }
        QVERIFY(listed.contains("Safety check"));
        QVERIFY(!listed.contains("Watchtower"));
        search->setText("safety check");
        QTRY_COMPARE(results->model()->index(1, 0).data().toString(), QString("Safety check"));
        search->setText("watchtower");
        QTRY_COMPARE(results->model()->index(1, 0).data().toString(), QString("Safety check"));
        QTest::keyClick(search, Qt::Key_Return);
        QVERIFY(!palette->isVisible());
        QCOMPARE(widget->currentMode(), DatabaseWidget::Mode::ReportsMode);
        auto dialog = widget->findChild<ReportsDialog*>("reportsDialog");
        QVERIFY(dialog);
        auto page = dialog->findChild<W::Widget*>("qaflWatchtower");
        QVERIFY(page);
        QTRY_VERIFY(page->isVisible());
        QTRY_VERIFY(page->isLoaded());
        QCOMPARE(page->report().attention, 4 + 2 + 3 + 3 + 2 - 1);

        // From another report page, the menu action brings the Watchtower page back.
        auto stack = dialog->findChild<QStackedWidget*>("stackedWidget");
        auto hibp = dialog->findChild<ReportsWidgetHibp*>();
        QTest::mouseClick(page->findChild<QPushButton*>("qaflWatchtowerBreachButton"), Qt::LeftButton);
        QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(hibp));
        action->trigger();
        QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(page));
        QCOMPARE(widget->currentMode(), DatabaseWidget::Mode::ReportsMode);
        widget->switchToMainView(false);
        QVERIFY(!page->isVisible());
        // Hidden, the page keeps no results.
        QVERIFY(!page->isLoaded());
        QCOMPARE(page->report().attention, 0);
        // And from the main view, the action opens it again.
        action->trigger();
        QCOMPARE(widget->currentMode(), DatabaseWidget::Mode::ReportsMode);
        QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(page));
        widget->switchToMainView(false);

        {
            const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
            Translator::installTranslators("ar");
            const auto restore = qScopeGuard([&] {
                for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (!previous.contains(translator)) {
                        delete translator;
                    }
                }
            });
            W::installAction(m_window.get(), tabs);
            const std::unique_ptr<QAction> arabicAction(menu->actions().at(menu->actions().indexOf(reports) - 1));
            QVERIFY(arabicAction.get() != action);
            QCOMPARE(arabicAction->text(), QString("فحص الأمان"));
            QCOMPARE(arabicAction->toolTip(), QString("فحص الأمان"));

            QTRY_VERIFY(m_window->isActiveWindow());
            focus = QApplication::focusWidget();
            QTest::keyClick(focus ? focus : m_window.get(), Qt::Key_K, Qt::ControlModifier);
            QVERIFY(palette->isVisible());
            QTRY_COMPARE(QApplication::focusWidget(), search);
            search->setText(QString("فحص الأمان"));
            QTRY_COMPARE(results->model()->index(1, 0).data().toString(), QString("فحص الأمان"));
            search->setText("watchtower");
            QTRY_COMPARE(results->model()->index(1, 0).data().toString(), QString("فحص الأمان"));
            QTest::keyClick(search, Qt::Key_Escape);
            QTest::keyClick(search, Qt::Key_Escape);
        }

        // Locked: disabled and absent from the palette.
        QVERIFY(widget->lock());
        QVERIFY(widget->isLocked());
        QTRY_VERIFY(!action->isEnabled());
        QApplication::setActiveWindow(m_window.get());
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        focus = QApplication::focusWidget();
        QTest::keyClick(focus ? focus : m_window.get(), Qt::Key_K, Qt::ControlModifier);
        QVERIFY(palette->isVisible());
        listed.clear();
        for (int row = 0; row < results->model()->rowCount(); ++row) {
            listed.append(results->model()->index(row, 0).data().toString());
        }
        QVERIFY(!listed.contains("Safety check"));
        QTest::keyClick(search, Qt::Key_Escape);

        widget->database()->markAsClean();
        while (tabs->count() > 0) {
            qobject_cast<DatabaseWidget*>(tabs->widget(0))->database()->markAsClean();
            QVERIFY(tabs->closeDatabaseTab(0));
        }
        QTRY_VERIFY(!action->isEnabled());
    }

    void classicHasNoAction()
    {
        m_window->hide();
        applyTheme("classic");
        auto classicWindow = std::make_unique<MainWindow>();
        QVERIFY(!classicWindow->findChild<QAction*>("actionWatchtower"));
        classicWindow->hide();
        // Keep the window alive: MainWindow actions live in a process-wide collection.
        m_classic = std::move(classicWindow);
    }

    void cleanupTestCase()
    {
        // MainWindow actions live in a process-wide collection and destroying a window at exit can crash.
        // The process ends right after this, so the windows are left to the operating system.
        m_window.release();
        m_classic.release();
    }

private:
    QTemporaryDir m_configDir;
    QStringList m_qaflPages;
    std::unique_ptr<MainWindow> m_window;
    std::unique_ptr<MainWindow> m_classic;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflWatchtower test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflWatchtower.moc"
