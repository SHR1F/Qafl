/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Translator.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/styles/qafl/QaflCommandPalette.h"
#include "gui/styles/qafl/QaflSettings.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QListView>
#include <QScopeGuard>
#include <QShortcut>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <QTranslator>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace
{
    QSharedPointer<Database> makeDatabase()
    {
        auto database = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("palette-fixture"));
        database->setKey(key, false, false, false);
        database->rootGroup()->setName("Personal");
        return database;
    }

    Group* addGroup(Group* parent, const QString& name)
    {
        auto group = new Group;
        group->setName(name);
        group->setParent(parent);
        return group;
    }

    Entry* addEntry(Group* group, const QString& title, const QString& username = {})
    {
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setGroup(group);
        return entry;
    }

    void setModified(Entry* entry, int day)
    {
        auto time = entry->timeInfo();
        time.setLastModificationTime(QDateTime(QDate(2026, 1, day), QTime(12, 0), QTimeZone::utc()));
        entry->setTimeInfo(time);
    }
} // namespace

class TestQaflCommandPalette : public QObject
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
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        m_window = std::make_unique<MainWindow>();
        if (qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            m_window->setAllowScreenCapture(true);
        }
        m_window->resize(1160, 780);
        m_window->show();
        m_window->activateWindow();
        QApplication::setActiveWindow(m_window.get());
        m_tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(m_tabs);
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    }

    void cleanup()
    {
        if (palette() && palette()->isVisible()) {
            QTest::keyClick(search(), Qt::Key_Escape);
        }
        while (m_tabs->count() > 0) {
            auto database = qobject_cast<DatabaseWidget*>(m_tabs->widget(0));
            database->database()->markAsClean();
            QVERIFY(m_tabs->closeDatabaseTab(0));
        }
        clipboard()->clearCopiedText();
        m_window->statusBar()->clearMessage();
    }

    void shortcutAndFocus()
    {
        auto widget = addTab(makeDatabase());
        widget->groupView()->setFocus();
        QCOMPARE(QApplication::focusWidget(), widget->groupView());
        QVERIFY(openPalette());
        QTRY_COMPARE(QApplication::focusWidget(), search());
        QVERIFY(!search()->accessibleName().isEmpty());
        QVERIFY(!results()->accessibleName().isEmpty());
        QTest::keyClick(search(), Qt::Key_Escape);
        QVERIFY(!palette()->isVisible());
        QTRY_COMPARE(QApplication::focusWidget(), widget->groupView());
        QCOMPARE(results()->model()->rowCount(), 0);

        QVERIFY(openPalette());
        QTest::mouseClick(m_window.get(), Qt::LeftButton, Qt::NoModifier, QPoint(4, 60));
        QVERIFY(!palette()->isVisible());
        QTRY_COMPARE(QApplication::focusWidget(), widget->groupView());
        QVERIFY(openPalette());
        QTest::keyClick(search(), Qt::Key_K, Qt::ControlModifier);
        QVERIFY(!palette()->isVisible());

        const auto shortcut = m_window->findChild<QShortcut*>("qaflCommandPaletteShortcut");
        QVERIFY(shortcut);
        QCOMPARE(shortcut->context(), Qt::ApplicationShortcut);
        QCOMPARE(shortcut->key(), QKeySequence(Qt::CTRL | Qt::Key_K));
        auto settings = m_window->findChild<QAction*>("actionSettings");
        const auto assigned = settings->shortcuts();
        settings->setShortcut(shortcut->key());
        QVERIFY(!shortcut->isEnabled());
        settings->setShortcuts(assigned);
        QVERIFY(shortcut->isEnabled());
        QTest::keyClick(widget->groupView(), Qt::Key_Space, Qt::ControlModifier);
        QVERIFY(!palette()->isVisible());

        {
            QWidget otherWindow;
            otherWindow.show();
            otherWindow.activateWindow();
            QApplication::setActiveWindow(&otherWindow);
            QTest::keyClick(&otherWindow, Qt::Key_K, Qt::ControlModifier);
            QVERIFY(!palette()->isVisible());
            otherWindow.hide();
        }
        QCoreApplication::processEvents();
        activateMainWindow();
    }

    void rankingAndSecretRoles()
    {
        const auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Work");
        addEntry(group, "Graph Hub");
        addEntry(group, "GitHub", "developer");
        addEntry(group, QStringLiteral("Caf\u00e9"));
        const auto arabic = QStringLiteral("\u0623\u064e\u062d\u0652\u0645\u064e\u062f");
        addEntry(group, arabic);
        const auto variant = QStringLiteral("\u0622\u0644\u0649\u0629 \u0625\u0633\u0645");
        addEntry(group, variant);
        auto host = addEntry(group, "Portal");
        // Keep the referenced UUID deterministic so random hex digits cannot match test queries like "cafe" or totpCode.
        host->setUuid(QUuid(QStringLiteral("{bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb}")));
        host->setUrl("https://userinfo@granite.example/pathonly?apikey=queryonly");
        host->setTags("Operations; Green");
        const QString privateToken = "zz-private-only-81402";
        host->setPassword(privateToken);
        host->setNotes(privateToken);
        host->attributes()->set("Private", privateToken, true);
        const QString protectedDefault = "zz-default-visible-92513";
        auto protectedEntry = addEntry(group, "Vault item");
        protectedEntry->attributes()->set(EntryAttributes::TitleKey, protectedDefault, true);
        protectedEntry->attributes()->set(EntryAttributes::UserNameKey, protectedDefault, true);
        protectedEntry->attributes()->set(EntryAttributes::URLKey, "https://" + protectedDefault + ".example", true);
        const auto totpSeed = QStringLiteral("JBSWY3DPEHPK3PXP");
        host->setTotp(Totp::createSettings(totpSeed));
        const auto totpCode = host->totp();
        QVERIFY(!totpCode.isEmpty());
        const auto reference = QStringLiteral("{REF:P@I:%1}").arg(host->uuid().toString(QUuid::Id128));
        addEntry(group, "Linked item", reference);
        const auto recycleItem = addEntry(addGroup(database->rootGroup(), "Deleted group"), "recycled-pony");
        database->recycleGroup(recycleItem->group());
        const auto other = makeDatabase();
        addEntry(other->rootGroup(), "other-tab-only");
        addTab(other);
        addTab(database);
        QVERIFY(openPalette());

        search()->setText("GH");
        QCOMPARE(titles(), QStringList({"GitHub", "Graph Hub", "Emergency sheet…"}));
        auto model = results()->model();
        const auto firstResult = results()->currentIndex();
        QCOMPARE(firstResult.data(Qt::AccessibleTextRole).toString(), QString("GitHub, developer, Personal / Work"));
        auto accessible = QAccessible::queryAccessibleInterface(results());
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::List);
        QVERIFY(accessible->tableInterface());
        auto resultAccessible = accessible->tableInterface()->cellAt(firstResult.row(), 0);
        QVERIFY(resultAccessible);
        QCOMPARE(resultAccessible->role(), QAccessible::ListItem);
        QCOMPARE(resultAccessible->text(QAccessible::Name), firstResult.data(Qt::AccessibleTextRole).toString());
        QVERIFY(!model->flags(model->index(0, 0)).testFlag(Qt::ItemIsSelectable));
        search()->setText("cafe");
        QCOMPARE(titles(), QStringList({QStringLiteral("Caf\u00e9")}));
        search()->setText(QStringLiteral("\u0627\u062d\u0645\u062f"));
        QCOMPARE(titles(), QStringList({arabic}));
        search()->setText(QStringLiteral("\u0627\u0644\u064a\u0647 \u0627\u0633\u0645"));
        QCOMPARE(titles(), QStringList({variant}));
        for (const auto& query : {"granite", "operations", "developer"}) {
            search()->setText(query);
            QCOMPARE(titles(), QStringList({query == QByteArrayLiteral("developer") ? "GitHub" : "Portal"}));
        }
        for (const auto& forbidden : {privateToken, protectedDefault, totpSeed, totpCode, QString("pathonly"),
                                     QString("userinfo"), QString("queryonly"), QString("recycled-pony"),
                                     QString("other-tab-only"), QString("Personal / Work")}) {
            search()->setText(forbidden);
            QCOMPARE(model->rowCount(), 0);
        }
        search()->clear();
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            for (int role = Qt::DisplayRole; role <= Qt::UserRole + 255; ++role) {
                const auto value = index.data(role).toString();
                QVERIFY(!value.contains(privateToken));
                QVERIFY(!value.contains(protectedDefault));
                QVERIFY(!value.contains(totpSeed));
                QVERIFY(!value.contains(totpCode));
            }
        }
        m_tabs->setCurrentIndex(0);
        QVERIFY(!palette()->isVisible());
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(openPalette());
        search()->setText("other-tab-only");
        QCOMPARE(titles(), QStringList({"other-tab-only"}));

        QTest::keyClick(search(), Qt::Key_Escape);
        other->metadata()->setProtectTitle(true);
        QVERIFY(openPalette());
        search()->setText("other-tab-only");
        QCOMPARE(model->rowCount(), 0);
    }

    void recentAndKeyboard()
    {
        auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Work");
        auto favorite = addEntry(group, "Pinned credential");
        favorite->setTags("fAvOrItE");
        setModified(favorite, 1);
        for (int i = 2; i <= 12; ++i) {
            auto entry = addEntry(group, QString("Credential %1").arg(i, 2, 10, QLatin1Char('0')));
            setModified(entry, i);
        }
        auto widget = addTab(database);
        widget->search("Credential");
        QVERIFY(widget->isSearchActive());
        QVERIFY(openPalette());
        QCOMPARE(titles().mid(0, 9), QStringList({"Pinned credential", "Credential 12", "Credential 11",
                                                 "Credential 10", "Credential 09", "Credential 08",
                                                 "Credential 07", "Credential 06", "Credential 05"}));
        QVERIFY(!titles().contains("Credential 04"));
        QCOMPARE(results()->viewport()->height(), 8 * 44 + 2 * 24);
        auto current = [this] { return results()->currentIndex().data().toString(); };
        QCOMPARE(current(), QString("Pinned credential"));
        QTest::keyClick(search(), Qt::Key_Down);
        QCOMPARE(current(), QString("Credential 12"));
        QTest::keyClick(search(), Qt::Key_Up);
        QCOMPARE(current(), QString("Pinned credential"));
        QTest::keyClick(search(), Qt::Key_PageDown);
        QCOMPARE(current(), QString("Credential 05"));
        QTest::keyClick(search(), Qt::Key_PageUp);
        QCOMPARE(current(), QString("Pinned credential"));
        QTest::keyClick(search(), Qt::Key_End);
        QCOMPARE(current(), QString("Switch list style to Columns"));
        QTest::keyClick(search(), Qt::Key_Home);
        QCOMPARE(current(), QString("Pinned credential"));
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        QVERIFY(!widget->isSearchActive());
        QCOMPARE(widget->currentGroup(), group);
        QCOMPARE(widget->currentSelectedEntry(), favorite);
        QCOMPARE(QApplication::focusWidget(), widget->entryView());
    }

    void copyAndOpenUrl()
    {
        const auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Accounts");
        auto entry = addEntry(group, "Sample login", "fixture-user");
        entry->setPassword("fixture-copy-password");
        entry->setUrl("https://palette.example/");
        auto withoutTotp = addEntry(group, "No token configured");
        entry->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP", 6, 86400));
        QVERIFY(entry->hasValidTotp());
        auto widget = addTab(database);
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 10);
        QSignalSpy countdown(clipboard(), &Clipboard::updateCountdown);
        QVERIFY(openPalette());
        search()->setText(withoutTotp->title());
        QTest::keyClick(search(), Qt::Key_T, Qt::ControlModifier);
        QVERIFY(palette()->isVisible());
        QVERIFY(countdown.isEmpty());

        const auto verifyCopy = [&](Qt::Key key, const QString& expected)
        {
            QVERIFY(palette()->isVisible() || openPalette());
            search()->setText(entry->title());
            const int previous = countdown.size();
            QTest::keyClick(search(), key, Qt::ControlModifier);
            QVERIFY(!palette()->isVisible());
            QCOMPARE(widget->currentSelectedEntry(), entry);
            QVERIFY(countdown.size() > previous);
            QCOMPARE(clipboard()->secondsToClear(), 10);
            const auto toast = m_window->findChild<QLabel*>("qaflToast");
            QVERIFY(toast && toast->isVisible());
            QCOMPARE(toast->text(), QString("Copied to clipboard"));
            if (QGuiApplication::platformName() == "offscreen") {
                // Windows native clipboard content can be inaccessible to test processes in the sandbox.
                QVERIFY(QApplication::clipboard()->text() == expected);
            }
        };
        verifyCopy(Qt::Key_B, entry->username());
        verifyCopy(Qt::Key_C, entry->password());
        verifyCopy(Qt::Key_U, entry->url());
        verifyCopy(Qt::Key_T, entry->totp());

        QDesktopServices::setUrlHandler("https", this, "captureUrl");
        const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
        QSignalSpy triggered(m_window->findChild<QAction*>("actionEntryOpenUrl"), &QAction::triggered);
        QVERIFY(openPalette());
        search()->setText(entry->title());
        QTest::keyClick(search(), Qt::Key_Return, Qt::ShiftModifier);
        QVERIFY(!palette()->isVisible());
        QCOMPARE(triggered.size(), 1);
        QCOMPARE(m_openedUrl, QUrl(entry->url()));
    }

    void actionsAndLockedDatabase()
    {
        QVERIFY(openPalette());
        QCOMPARE(titles(), QStringList({"Password generator", "Settings", "Open database", "Switch list style to Columns"}));
        QVERIFY(!palette()->findChild<QLabel*>("qaflCommandHint")->isHidden());
        QTest::keyClick(search(), Qt::Key_End);
        QTest::keyClick(search(), Qt::Key_Return);
        QCOMPARE(Qafl::Settings::listStyle(), Qafl::Settings::ListStyle::Columns);
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);

        auto widget = new DatabaseWidget(QFINDTESTDATA("../data/RecycleBinWithData.kdbx"), m_tabs);
        m_tabs->addDatabaseTab(widget);
        QVERIFY(widget->isLocked());
        QCoreApplication::processEvents();
        QVERIFY(openPalette());
        QCOMPARE(titles(), QStringList({"Unlock database", "Password generator", "Settings", "Open database",
                                        "Switch list style to Columns"}));
        const auto hint = palette()->findChild<QLabel*>("qaflCommandHint");
        QCOMPARE(hint->text(), QString("Unlock this database to search its items."));
        QCOMPARE(results()->model()->index(0, 0).data().toString(), QString("Actions"));
        if (qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QVERIFY(takeShot("palette-locked-light.png"));
        }
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        auto password = widget->findChild<PasswordWidget*>("editPassword");
        QVERIFY(password && password->focusProxy()->hasFocus());

        auto generator = m_window->findChild<QAction*>("actionPasswordGenerator");
        QSignalSpy triggered(generator, &QAction::triggered);
        QVERIFY(openPalette());
        search()->setText("psgen");
        QCOMPARE(titles(), QStringList({"Password generator"}));
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        QCOMPARE(triggered.size(), 1);
        QVERIFY(generator->isChecked());
        generator->trigger();
    }

    void keystrokePerformance()
    {
        auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Accounts");
        for (int i = 0; i < 5000; ++i) {
            const auto title = (i % 2 == 0 ? QString("Cedar Cloud Portal %1") : QString("Acme Workspace %1")).arg(i);
            auto entry = addEntry(group, title, QString("member-%1").arg(i));
            entry->setUrl(QString("https://store-%1.example/dashboard").arg(i));
            entry->setTags(i % 3 == 0 ? "Work; Cloud" : "Personal; Web");
        }
        addTab(database);
        QCoreApplication::processEvents();
        QVERIFY(openPalette());
        auto input = search();
        const QStringList queries{"c", "ce", "ced", "cedr", "c", "a", "ac", "acm", "m", "st", "sto",
                                  "work", "wsp", "web", "z", "zz", "Cedar Cl", ""};
        QList<qint64> samples;
        for (int repeat = 0; repeat < 6; ++repeat) {
            for (const auto& query : queries) {
                QElapsedTimer timer;
                timer.start();
                input->setText(query);
                const auto duration = timer.nsecsElapsed();
                if (repeat > 0) {
                    samples.append(duration);
                }
                if (query == "c") {
                    QVERIFY(results()->model()->rowCount() >= 5001);
                }
            }
        }
        QVERIFY(palette()->isVisible());
        std::sort(samples.begin(), samples.end());
        const auto medianMs = samples.at(samples.size() / 2) / 1000000.0;
        const auto worstMs = samples.last() / 1000000.0;
        qInfo("5,000 entries, %lld keystroke samples, median %.3f ms, max %.3f ms",
              static_cast<long long>(samples.size()), medianMs, worstMs);
        QVERIFY(medianMs < 16.0);
    }

    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            return;
        }
        const auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Work");
        auto cedar = addEntry(group, "Cedar Health Portal", "alex.morgan");
        cedar->setTags("Favorite");
        addEntry(group, "GitHub", "alex-dev")->setTags("Favorite");
        addEntry(group, "Acme Workspace", "alex@acme.example");
        auto arabicGroup = addGroup(database->rootGroup(), QStringLiteral("\u0627\u0644\u062d\u0633\u0627\u0628\u0627\u062a"));
        const auto arabicTitle = QStringLiteral("\u0623\u062d\u0645\u062f \u0627\u0644\u0634\u062e\u0635\u064a");
        addEntry(arabicGroup, arabicTitle, "ahmad");
        addTab(database)->groupView()->setCurrentGroup(group);
        QCoreApplication::processEvents();
        QVERIFY(openPalette());
        QVERIFY(takeShot("palette-light.png"));
        QTest::keyClick(search(), Qt::Key_Escape);

        config()->set(Config::GUI_ApplicationTheme, "dark");
        kpxcApp->applyTheme();
        const auto restoreTheme = qScopeGuard([] {
            config()->set(Config::GUI_ApplicationTheme, "light");
            kpxcApp->applyTheme();
        });
        QVERIFY(openPalette());
        QTest::keyClicks(search(), "ce");
        QVERIFY(titles().contains("Cedar Health Portal"));
        QVERIFY(takeShot("palette-dark.png"));
        QTest::keyClick(search(), Qt::Key_Escape);

        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators("ar");
        m_window->setLayoutDirection(Qt::RightToLeft);
        const auto restoreLocale = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
            m_window->setLayoutDirection(Qt::LeftToRight);
        });
        QVERIFY(openPalette());
        search()->setText(QStringLiteral("\u0627\u062d\u0645\u062f"));
        QCOMPARE(results()->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(titles(), QStringList({arabicTitle}));
        QCOMPARE(results()->model()->index(0, 0).data().toString(),
                 QStringLiteral("\u0627\u0644\u0639\u0646\u0627\u0635\u0631"));
        QVERIFY(takeShot("palette-rtl.png"));
        QTest::keyClick(search(), Qt::Key_Escape);
    }

    void classicHasNoPalette()
    {
        m_window->hide();
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        m_classic = std::make_unique<MainWindow>();
        m_classic->show();
        QApplication::setActiveWindow(m_classic.get());
        QVERIFY(m_classic->isActiveWindow());
        QVERIFY(!m_classic->findChild<QShortcut*>("qaflCommandPaletteShortcut"));
        QTest::keyClick(m_classic.get(), Qt::Key_K, Qt::ControlModifier);
        QVERIFY(!m_classic->findChild<Qafl::QaflCommandPalette*>());
        m_classic->hide();
    }

    void cleanupTestCase()
    {
        // The filters use the most recently created MainWindow, including during child destruction.
        for (auto* window : {m_window.get(), m_classic.get()}) {
            if (window) {
                delete window->findChild<MainWindowEventFilter*>(QString(), Qt::FindDirectChildrenOnly);
            }
        }
        m_window.reset();
        m_classic.reset();
    }

    void captureUrl(const QUrl& url)
    {
        m_openedUrl = url;
    }

private:
    DatabaseWidget* addTab(const QSharedPointer<Database>& database)
    {
        database->markAsClean();
        const auto widget = new DatabaseWidget(database, m_tabs);
        m_tabs->addDatabaseTab(widget);
        return widget;
    }

    void activateMainWindow()
    {
        m_window->raise();
        m_window->activateWindow();
        if (!m_window->isActiveWindow() && !QTest::qWaitForWindowActive(m_window.get(), 1000)) {
            QApplication::setActiveWindow(m_window.get());
        }
    }

    bool openPalette()
    {
        if (!m_window->isActiveWindow()) {
            activateMainWindow();
        }
        auto focus = QApplication::focusWidget();
        QWidget* target = (focus && focus->window() == m_window.get()) ? focus : m_window.get();
        QTest::keyClick(target, Qt::Key_K, Qt::ControlModifier);
        return palette() && palette()->isVisible();
    }

    Qafl::QaflCommandPalette* palette() const
    {
        return m_window->findChild<Qafl::QaflCommandPalette*>();
    }

    QLineEdit* search() const
    {
        return palette()->findChild<QLineEdit*>("qaflCommandSearch");
    }

    QListView* results() const
    {
        return palette()->findChild<QListView*>("qaflCommandResults");
    }

    QStringList titles() const
    {
        QStringList titles;
        const auto model = results()->model();
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            if (index.flags().testFlag(Qt::ItemIsSelectable)) {
                titles.append(index.data().toString());
            }
        }
        return titles;
    }

    bool takeShot(const QString& filename) const
    {
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        if (!QDir().mkpath(directory.absolutePath())) {
            return false;
        }
        if (!palette() || !palette()->isVisible()) {
            return false;
        }
        auto screenshot = m_window->grab();
        {
            QPainter painter(&screenshot);
            painter.drawPixmap(m_window->mapFromGlobal(palette()->pos()), palette()->grab());
        }
        return palette()->isVisible() && screenshot.save(directory.filePath(filename));
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
    std::unique_ptr<MainWindow> m_classic;
    DatabaseTabWidget* m_tabs = nullptr;
    QUrl m_openedUrl;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflCommandPalette test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflCommandPalette.moc"
