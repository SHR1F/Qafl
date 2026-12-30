/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Taking a delete back: from the logo in the top bar and with Ctrl+Z, for items, several items and a folder.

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
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/qafl/shell/QaflIsland.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAction>
#include <QLineEdit>
#include <QPointer>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using Qafl::Shell::Island;

class TestQaflUndo : public QObject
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
        config()->set(Config::Security_NoConfirmMoveEntryToRecycleBin, true);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        QVERIFY(Qafl::isActive());
    }

    void init()
    {
        m_window.reset(new MainWindow);
        m_window->resize(1200, 760);
        m_tabs = m_window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"));
        m_vault = addVault("Undo");
        auto* root = m_vault->database()->rootGroup();
        for (const auto* name : {"Home", "Work", "Travel"}) {
            auto* folder = new Group;
            folder->setUuid(QUuid::createUuid());
            folder->setName(QString::fromLatin1(name));
            folder->setParent(root);
        }
        m_work = root->children().at(1);
        for (const auto* title : {"Kestrel", "Lumen", "Tide"}) {
            auto* entry = new Entry;
            entry->setUuid(QUuid::createUuid());
            entry->setTitle(QString::fromLatin1(title));
            entry->setPassword(QStringLiteral("made-up"));
            entry->setGroup(m_work);
        }
        m_window->show();
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        m_vault->groupView()->setCurrentGroup(m_work);
        m_vault->entryView()->setFocus();
        m_island = m_window->findChild<Island*>(QStringLiteral("qaflIsland"));
        QVERIFY(m_island && m_island->isVisible());
    }

    void cleanup()
    {
        for (int i = 0; i < m_tabs->count(); ++i) {
            m_tabs->databaseWidgetFromIndex(i)->database()->markAsClean();
        }
        m_window.reset();
    }

    void ctrlZBringsAnItemBack()
    {
        auto* entry = item("Lumen");
        remove({entry});
        QVERIFY(entry->isRecycled());
        QCOMPARE(m_island->kind(), Island::Kind::Undo);
        QCOMPARE(m_island->text(), QStringLiteral("Moved to Deleted"));
        QCOMPARE(m_island->actionText(), QStringLiteral("Undo"));

        QTest::keyClick(m_vault->entryView(), Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(!entry->isRecycled());
        QCOMPARE(entry->group(), m_work.data());
        QCOMPARE(m_vault->entryView()->currentEntry(), entry);
        QCOMPARE(m_island->text(), QStringLiteral("Put back"));
        QVERIFY(m_island->actionText().isEmpty());
        // Once is enough.
        QTRY_VERIFY(!offered());
        QTest::keyClick(m_vault->entryView(), Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(!entry->isRecycled());
    }

    void theLogoBringsSeveralBack()
    {
        remove({item("Kestrel"), item("Tide")});
        QCOMPARE(m_island->text(), QStringLiteral("2 moved to Deleted"));
        QCOMPARE(m_work->entries().size(), 1);
        QVERIFY(m_island->handlePress());
        QCOMPARE(m_work->entries().size(), 3);
    }

    void aFolderComesBackToItsPlace()
    {
        auto* root = m_vault->database()->rootGroup();
        MessageBox::setNextAnswer(MessageBox::Move);
        m_vault->deleteGroup();
        QVERIFY(m_work->isRecycled());
        QCOMPARE(m_island->kind(), Island::Kind::Undo);
        QVERIFY(m_island->handlePress());
        QCOMPARE(m_work->parentGroup(), root);
        QCOMPARE(root->children().indexOf(m_work), 1);
        QCOMPARE(m_work->entries().size(), 3);
        QCOMPARE(m_vault->groupView()->currentGroup(), m_work.data());
    }

    void onlyTheLastOne()
    {
        auto* first = item("Kestrel");
        auto* second = item("Tide");
        remove({first});
        remove({second});
        QTest::keyClick(m_vault->entryView(), Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(first->isRecycled());
        QVERIFY(!second->isRecycled());
    }

    void aCopyMeanwhileKeepsCtrlZ()
    {
        auto* entry = item("Lumen");
        remove({entry});
        Island::Message copied;
        copied.kind = Island::Kind::Copied;
        copied.text = QStringLiteral("Password copied");
        m_island->say(copied);
        QCOMPARE(m_island->kind(), Island::Kind::Copied);
        QTest::keyClick(m_vault->entryView(), Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(!entry->isRecycled());
    }

    // While words are typed, Ctrl+Z belongs to the words.
    void aFieldComesFirst()
    {
        auto* entry = item("Lumen");
        remove({entry});
        auto* field = new QLineEdit(m_window.get());
        field->setGeometry(400, 300, 200, 30);
        field->show();
        field->setFocus();
        QTest::keyClicks(field, QStringLiteral("abc"));
        QTest::keyClick(field, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(field->text() != QStringLiteral("abc"));
        QVERIFY(entry->isRecycled());
    }

    void lockingOrLeavingEndsIt()
    {
        auto* other = addVault("Other");
        m_tabs->setCurrentWidget(m_vault);
        m_vault->groupView()->setCurrentGroup(m_work);
        remove({item("Lumen")});
        QVERIFY(offered());
        m_tabs->setCurrentWidget(other);
        QTRY_VERIFY(!offered());

        m_tabs->setCurrentWidget(m_vault);
        remove({item("Tide")});
        QVERIFY(offered());
        m_vault->database()->markAsClean();
        QVERIFY(m_vault->lock());
        QTRY_VERIFY(!offered());
        QVERIFY(m_island->kind() != Island::Kind::Undo);
        QVERIFY(!m_window->findChild<QAction*>(QStringLiteral("qaflUndoAction")));
    }

private:
    DatabaseWidget* addVault(const char* name)
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("undo-test")));
        db->setKey(key);
        db->metadata()->setName(QString::fromLatin1(name));
        db->saveAs(m_dir.filePath(QString::fromLatin1(name) + ".kdbx"));
        auto* vault = new DatabaseWidget(db, m_tabs);
        m_tabs->addDatabaseTab(vault);
        return vault;
    }

    Entry* item(const char* title) const
    {
        for (auto* entry : m_work->entries()) {
            if (entry->title() == QLatin1String(title)) {
                return entry;
            }
        }
        return nullptr;
    }

    void remove(const QList<Entry*>& entries) const
    {
        m_vault->deleteEntries(entries, false);
        QCoreApplication::processEvents();
    }

    bool offered() const
    {
        return m_window->findChild<QObject*>(QStringLiteral("qaflUndo"));
    }

    QTemporaryDir m_dir;
    QScopedPointer<MainWindow> m_window;
    QPointer<DatabaseTabWidget> m_tabs;
    QPointer<DatabaseWidget> m_vault;
    QPointer<Group> m_work;
    QPointer<Island> m_island;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflUndo test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflUndo.moc"
