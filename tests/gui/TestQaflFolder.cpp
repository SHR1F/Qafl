/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The folder window: what it saves, what it leaves alone, and what happens when the vault locks under it.

#include "config-keepassx.h"

#include "autotype/AutoType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/group/GroupView.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keeshare/KeeShare.h"
#include "keeshare/KeeShareSettings.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#ifdef KPXC_FEATURE_BROWSER
#include "browser/BrowserService.h"
#endif

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScopeGuard>
#include <QScreen>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

class TestQaflFolder : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        AutoType::createTestInstance();
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_dir.isValid());
        Config::createConfigFromFile(m_dir.filePath("a.ini"), m_dir.filePath("b.ini"));
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::QuickAccess_Enabled, false);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        QVERIFY(Qafl::isActive());
    }

    void init()
    {
        config()->set(Config::Browser_Enabled, true);
        m_window.reset(new MainWindow);
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("folder-test")));
        QVERIFY(db->setKey(key));
        m_work = add(db->rootGroup(), "Work");
        m_clients = add(m_work, "Clients");
        m_travel = add(db->rootGroup(), "Travel");
        QString error;
        QVERIFY2(db->saveAs(m_dir.filePath("Folder.kdbx"), Database::Atomic, {}, &error), qPrintable(error));
        auto* tabs = m_window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"));
        m_vault = new DatabaseWidget(db, tabs);
        tabs->addDatabaseTab(m_vault);
        m_window->show();
        QCoreApplication::processEvents();
    }

    void cleanup()
    {
        MessageBox::setNextAnswer(MessageBox::NoButton);
        m_vault->database()->markAsClean();
        m_window.reset();
    }

    void savesWhatChangedAndNothingElse()
    {
        auto* window = open(m_work);
        QVERIFY(window);
        const auto id = m_work->uuid();
        part<QLineEdit>("qaflFolderName")->setText(QStringLiteral("  Studio  "));
        part<QAbstractButton>("qaflFolderMore")->click();
        part<QPlainTextEdit>("qaflFolderNotes")->setPlainText(QStringLiteral("Shared desk"));
        choose("qaflFolderExpires", 6);
        choose("qaflFolderSearch", int(Group::Disable));
        choose("qaflFolderTyping", int(Group::Enable));
        part<QComboBox>("qaflFolderOrder")->setCurrentIndex(1);
        part<QLineEdit>("qaflFolderSequence")->setText(QStringLiteral("{PASSWORD}{ENTER}"));
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());

        QCOMPARE(m_work->name(), QStringLiteral("Studio"));
        QCOMPARE(m_work->notes(), QStringLiteral("Shared desk"));
        QVERIFY(m_work->timeInfo().expires());
        const auto days = QDateTime::currentDateTimeUtc().daysTo(m_work->timeInfo().expiryTime());
        QVERIFY2(days > 175 && days < 190, qPrintable(QString::number(days)));
        QCOMPARE(m_work->searchingEnabled(), Group::Disable);
        QCOMPARE(m_work->autoTypeEnabled(), Group::Enable);
        QCOMPARE(m_work->defaultAutoTypeSequence(), QStringLiteral("{PASSWORD}{ENTER}"));
        QCOMPARE(m_work->uuid(), id);
        QCOMPARE(m_work->children().size(), 1);
        QCOMPARE(m_work->parentGroup(), m_vault->database()->rootGroup());
        QVERIFY(m_vault->database()->isModified());

        // Opened again it shows what was saved, and closing it asks nothing.
        QVERIFY(open(m_work));
        QCOMPARE(part<QLineEdit>("qaflFolderName")->text(), QStringLiteral("Studio"));
        QCOMPARE(part<QComboBox>("qaflFolderSearch")->currentData().toInt(), int(Group::Disable));
        press("qaflFolderCancel");
        QTRY_VERIFY(!sheet());
    }

    // What is under the mouse stays there while more opens below it.
    void unfoldsDownwards()
    {
        m_window->resize(1000, 760);
        auto* window = open(m_work);
        QVERIFY(window);
        QTest::qWait(300); // it is open and has found its size
        const auto closed = window->geometry();
        press("qaflFolderMore");
        QTRY_VERIFY(window->height() > closed.height());
        QTest::qWait(50);
        const int most = qMin(window->screen()->availableGeometry().height(), m_window->height());
        QVERIFY2(window->height() <= most, qPrintable(QString::number(window->height())));
        QVERIFY(window->y() <= closed.y());
        QVERIFY(window->y() == closed.y() || window->geometry().bottom() >= m_window->geometry().bottom() - 1);
        QVERIFY(part<QAbstractButton>("qaflFolderSave")->visibleRegion().boundingRect().height() > 20);
        press("qaflFolderMore");
        QTRY_COMPARE(window->geometry(), closed);
        press("qaflFolderCancel");
        QTRY_VERIFY(!sheet());
    }

    void movesIntoAnotherFolder()
    {
        QVERIFY(open(m_travel));
        auto* inside = part<QComboBox>("qaflFolderInside");
        QVERIFY(inside->findData(m_travel->uuid()) < 0); // never into itself
        choose("qaflFolderInside", m_clients->uuid());
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());
        QCOMPARE(m_travel->parentGroup(), m_clients.data());

        // Nor into something that is in it.
        QVERIFY(open(m_work));
        QVERIFY(part<QComboBox>("qaflFolderInside")->findData(m_clients->uuid()) < 0);
        press("qaflFolderCancel");
        QTRY_VERIFY(!sheet());
    }

    void newFolderIsOnlyThereOnceSaved()
    {
        const auto* root = m_vault->database()->rootGroup();
        m_vault->groupView()->setCurrentGroup(m_travel);
        m_vault->createGroup();
        QVERIFY(sheet());
        QVERIFY(!part<QAbstractButton>("qaflFolderSave")->isEnabled()); // it needs a name
        part<QLineEdit>("qaflFolderName")->setText(QStringLiteral("Tickets"));
        press("qaflFolderCancel"); // only a name is quickly typed again: no question
        QTRY_VERIFY(!sheet());
        QVERIFY(m_travel->children().isEmpty());

        m_vault->createGroup();
        part<QLineEdit>("qaflFolderName")->setText(QStringLiteral("Tickets"));
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());
        QCOMPARE(m_travel->children().size(), 1);
        QCOMPARE(m_vault->groupView()->currentGroup(), m_travel->children().first());

        // Into another folder than the one it was started in.
        m_vault->groupView()->setCurrentGroup(m_travel);
        m_vault->createGroup();
        part<QLineEdit>("qaflFolderName")->setText(QStringLiteral("Money"));
        choose("qaflFolderInside", root->uuid());
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());
        QCOMPARE(m_travel->children().size(), 1);
        QCOMPARE(root->children().last()->name(), QStringLiteral("Money"));
    }

    void asksBeforeChangesAreLost()
    {
        QVERIFY(open(m_work));
        part<QLineEdit>("qaflFolderName")->setText(QStringLiteral("Studio"));
        MessageBox::setNextAnswer(MessageBox::Cancel);
        press("qaflFolderCancel");
        QVERIFY(sheet());
        MessageBox::setNextAnswer(MessageBox::Discard);
        press("qaflFolderCancel");
        QTRY_VERIFY(!sheet());
        QCOMPARE(m_work->name(), QStringLiteral("Work"));

        QVERIFY(open(m_work));
        part<QLineEdit>("qaflFolderName")->setText(QStringLiteral("Studio"));
        MessageBox::setNextAnswer(MessageBox::Save);
        press("qaflFolderCancel");
        QTRY_VERIFY(!sheet());
        QCOMPARE(m_work->name(), QStringLiteral("Studio"));
    }

    void sharesAsAFile()
    {
        QVERIFY(open(m_work));
        const auto sharing = [this] { return m_window->findChild<QDialog*>(QStringLiteral("qaflFolderSharing")); };
        const auto shareAs = [&](const QString& file) {
            press("qaflFolderShare");
            QVERIFY(sharing());
            QVERIFY(!sharing()->findChild<QAbstractButton*>("qaflFolderShareDone")->isEnabled());
            sharing()->findChild<QLineEdit*>("pathEdit")->setText(file);
        };
        const auto file = m_dir.filePath("Work.kdbx");

        // Leaving it leaves nothing behind.
        shareAs(file);
        sharing()->reject();
        QTRY_VERIFY(!sharing());
        press("qaflFolderCancel");
        QTRY_VERIFY(!sheet());
        QVERIFY(!KeeShare::isShared(m_work));

        // It counts with the folder's own Save.
        QVERIFY(open(m_work));
        shareAs(file);
        sharing()->findChild<QAbstractButton*>("qaflFolderShareDone")->click();
        QTRY_VERIFY(!sharing());
        QVERIFY(!KeeShare::isShared(m_work));
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());
        QCOMPARE(KeeShare::referenceOf(m_work).path, file);
        QCOMPARE(KeeShare::referenceOf(m_work).type, KeeShareSettings::SynchronizeWith);

        QVERIFY(open(m_work));
        press("qaflFolderShare");
        sharing()->findChild<QAbstractButton*>("qaflFolderShareStop")->click();
        QTRY_VERIFY(!sharing());
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());
        QVERIFY(!KeeShare::isShared(m_work));
    }

#ifdef KPXC_FEATURE_BROWSER
    void browserRules()
    {
        QVERIFY(open(m_work));
        part<QCheckBox>("qaflFolderOffer")->setChecked(false);
        choose("qaflFolderSubmit", int(Group::Enable));
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());
        QCOMPARE(m_work->resolveCustomDataTriState(BrowserService::OPTION_HIDE_ENTRY, false), Group::Enable);
        QCOMPARE(m_work->resolveCustomDataTriState(BrowserService::OPTION_SKIP_AUTO_SUBMIT, false), Group::Disable);
        // What was not touched stays without an answer of its own.
        QCOMPARE(m_work->resolveCustomDataTriState(BrowserService::OPTION_OMIT_WWW, false), Group::Inherit);
        QCOMPARE(m_work->resolveCustomDataTriState(BrowserService::OPTION_ONLY_HTTP_AUTH, false), Group::Inherit);

        // The folder in it follows, and says so; the same answer as above is not written down.
        QVERIFY(open(m_clients));
        QVERIFY(!part<QCheckBox>("qaflFolderOffer")->isChecked());
        part<QCheckBox>("qaflFolderOffer")->setChecked(true);
        press("qaflFolderSave");
        QTRY_VERIFY(!sheet());
        QCOMPARE(m_clients->resolveCustomDataTriState(BrowserService::OPTION_HIDE_ENTRY, false), Group::Disable);
    }
#endif

    // Idle time runs on while a question waits for an answer.
    void locksUnderAnOpenQuestion()
    {
        QVERIFY(open(m_work));
        part<QLineEdit>("qaflFolderName")->setText(QStringLiteral("Studio"));
        bool asked = false;
        bool locked = false;
        QTimer::singleShot(100, this, [&] {
            asked = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            locked = m_vault->lock();
        });
        press("qaflFolderCancel");
        QVERIFY(asked);
        QVERIFY(locked);
        QTRY_VERIFY(!sheet());
        QVERIFY(m_vault->isLocked());
        QVERIFY(!QApplication::activeModalWidget());
    }

    void locksUnderEverythingItOpened()
    {
        QVERIFY(open(m_work));
        press("qaflFolderShare");
        QVERIFY(m_window->findChild<QDialog*>(QStringLiteral("qaflFolderSharing")));
        QVERIFY(m_vault->lock());
        QTRY_VERIFY(!sheet());
        QVERIFY(!m_window->findChild<QDialog*>(QStringLiteral("qaflFolderSharing")));
        QVERIFY(!QApplication::activeModalWidget());
    }

private:
    static QPointer<Group> add(Group* parent, const char* name)
    {
        auto* group = new Group;
        group->setUuid(QUuid::createUuid());
        group->setName(QString::fromLatin1(name));
        group->setParent(parent);
        return group;
    }

    QDialog* sheet() const
    {
        return m_window->findChild<QDialog*>(QStringLiteral("qaflFolderWindow"));
    }

    QDialog* open(Group* folder)
    {
        m_vault->groupView()->setCurrentGroup(folder);
        m_vault->switchToGroupEdit();
        QCoreApplication::processEvents();
        return sheet();
    }

    template <typename T> T* part(const char* name) const
    {
        return sheet()->findChild<T*>(QString::fromLatin1(name));
    }

    void press(const char* name) const
    {
        part<QAbstractButton>(name)->click();
    }

    void choose(const char* name, const QVariant& answer) const
    {
        auto* choice = part<QComboBox>(name);
        const int at = choice->findData(answer);
        QVERIFY2(at >= 0, name);
        choice->setCurrentIndex(at);
    }

    QTemporaryDir m_dir;
    QScopedPointer<MainWindow> m_window;
    QPointer<DatabaseWidget> m_vault;
    QPointer<Group> m_work;
    QPointer<Group> m_clients;
    QPointer<Group> m_travel;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflFolder test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflFolder.moc"
