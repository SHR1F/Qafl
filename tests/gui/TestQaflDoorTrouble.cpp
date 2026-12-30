/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The door when nothing is wrong with the key: the vault's file is away, or it cannot be read. A backup
// takes its place without anything being lost, and a file that comes back opens by itself.

#include "config-keepassx.h"

#include "autotype/AutoType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/FileDialog.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/qafl/vault/QaflBackups.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

namespace
{
    const auto Password = QStringLiteral("made-up-door-trouble");

    QSharedPointer<CompositeKey> keyOf(const QString& password)
    {
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(password));
        return key;
    }

    bool writeVault(const QString& path, const QString& title, const QString& password = Password)
    {
        Database vault;
        vault.metadata()->setName(QStringLiteral("Trouble"));
        auto* entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setGroup(vault.rootGroup());
        const auto kdf = vault.kdf();
        kdf->setRounds(1);
        vault.setKdf(kdf);
        vault.setKey(keyOf(password));
        return vault.saveAs(path);
    }

    QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("nothing");
    }

    bool write(const QString& path, const QByteArray& bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }

    bool damage(const QString& path)
    {
        auto bytes = read(path);
        bytes.replace(bytes.size() / 2, 24, QByteArray(24, 'x'));
        return write(path, bytes);
    }

    bool setAge(const QString& path, int hours)
    {
        QFile file(path);
        return file.open(QIODevice::ReadWrite)
               && file.setFileTime(QDateTime::currentDateTime().addSecs(-3600 * hours), QFileDevice::FileModificationTime);
    }
} // namespace

class TestQaflDoorTrouble : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        AutoType::createTestInstance();
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_config.isValid());
        Config::createConfigFromFile(m_config.filePath("a.ini"), m_config.filePath("b.ini"));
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
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_path = m_dir->filePath("Home.kdbx");
        config()->set(Config::LastDatabases, QStringList());
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1100, 760);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        m_tabs = m_window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"));
    }

    void cleanup()
    {
        while (m_tabs->count() > 0) {
            QVERIFY(m_tabs->closeDatabaseTab(0));
        }
        m_window.reset();
    }

    void aGoodBackupTakesThePlaceOfADamagedFile()
    {
        const auto newest = m_dir->filePath("Home.old.kdbx");
        const auto older = m_dir->filePath("Home_backup.kdbx");
        QVERIFY(writeVault(m_path, "Today") && writeVault(newest, "Broken too") && writeVault(older, "Yesterday"));
        QVERIFY(damage(m_path) && damage(newest) && setAge(newest, 1) && setAge(older, 26));
        const auto damaged = read(m_path);
        const auto backup = read(older);

        openVault(m_path, Password);
        QTRY_VERIFY_WITH_TIMEOUT(main()->isVisible(), 20000);
        QCOMPARE(words("Title"), QString("Qafl cannot read this file"));
        // The newest one is broken as well, so it is not the one on offer.
        QVERIFY2(words("Sentence").contains("it opens fine"), qPrintable(words("Sentence")));
        QVERIFY(!open()->findChild<QWidget*>("centralStack")->isVisible());
        QCOMPARE(read(m_path), damaged); // nothing happens before it is asked for

        main()->click();
        QTRY_VERIFY_WITH_TIMEOUT(!vault()->isLocked(), 20000);
        QCOMPARE(m_tabs->count(), 1);
        QCOMPARE(QFileInfo(vault()->database()->filePath()), QFileInfo(m_path));
        QCOMPARE(titles(), QStringList{"Yesterday"});
        QCOMPARE(read(m_path), backup);
        QCOMPARE(read(older), backup);
        const auto aside = QDir(m_dir->path()).entryInfoList({"Home-damaged-*.kdbx"});
        QCOMPARE(aside.size(), 1);
        QCOMPARE(read(aside.first().filePath()), damaged);
        // Set aside is not a backup: nothing offers it later.
        for (const auto& known : Qafl::Backups::find(m_path, config()->get(Config::BackupFilePathPattern).toString())) {
            QVERIFY(!known.fileName().contains("damaged"));
        }
    }

    // It was made with another password, so nobody can say that it is good. It opens beside the vault.
    void aBackupThatCannotBeTriedOpensAsACopy()
    {
        const auto old = m_dir->filePath("Home.old.kdbx");
        QVERIFY(writeVault(m_path, "Today") && writeVault(old, "Before", "another password"));
        QVERIFY(damage(m_path));
        const auto damaged = read(m_path);
        openVault(m_path, Password);
        QTRY_VERIFY_WITH_TIMEOUT(main()->isVisible(), 20000);
        QVERIFY(words("Sentence").contains("the password you had then"));
        main()->click();
        QTRY_COMPARE(m_tabs->count(), 2);
        QVERIFY(vault(1)->database()->filePath().contains("Home.old-restored-copy-"));
        QCOMPARE(read(m_path), damaged);
    }

    void withoutABackupItSaysSo()
    {
        QVERIFY(write(m_path, {})); // what an interrupted download leaves
        openVault(m_path, Password);
        QTRY_VERIFY(words("Sentence").contains("There is no backup"));
        QVERIFY(!main()->isVisible());
        QVERIFY(open()->findChild<QPushButton*>("qaflDoorTroubleOther")->isVisible());
    }

    void onlyTheFileIsItsBusiness_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("error");
        QTest::addColumn<bool>("trouble");
        const auto start = [](quint32 second, quint32 version) {
            QByteArray bytes;
            QDataStream out(&bytes, QIODevice::WriteOnly);
            out.setByteOrder(QDataStream::LittleEndian);
            out << quint32(0x9AA2D903) << second << version << quint32(0);
            return bytes;
        };
        const auto vault = start(0xB54BFB67, 0x00040000);
        QTest::newRow("wrong password") << vault
                                        << "Error while reading the database: Invalid credentials were provided, please try "
                                           "again.\nIf this reoccurs, then your database file may be corrupt."
                                        << false;
        QTest::newRow("no hardware key") << vault << "Unable to calculate database key: no key" << false;
        QTest::newRow("a newer format") << start(0xB54BFB67, 0x00050000) << "Unsupported KeePass 2 database version." << false;
        QTest::newRow("KeePass 1") << start(0xB54BFB65, 0x00030002) << "The selected file is an old one" << false;
        QTest::newRow("another cipher") << vault << "Unsupported cipher" << false;
        QTest::newRow("no error") << vault << QString() << false;
        QTest::newRow("a broken header") << vault << "Header SHA256 mismatch" << true;
        QTest::newRow("a picture") << QByteArray("\x89PNG and more than twelve bytes") << "Not a KeePass database." << true;
        QTest::newRow("empty") << QByteArray() << "Failed to read database file." << true;
    }

    void onlyTheFileIsItsBusiness()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, error);
        QVERIFY(write(m_path, bytes));
        QTEST(Qafl::Onboarding::isFileTrouble(m_path, error), "trouble");
    }

    void aWrongPasswordStaysAWrongPassword()
    {
        QVERIFY(writeVault(m_path, "Today"));
        openVault(m_path, "not it");
        auto* error = open()->findChild<QLabel*>("qaflUnlockErrorLabel");
        QTRY_VERIFY(error->isVisible());
        QVERIFY(!open()->findChild<QWidget*>("qaflDoorTrouble")->isVisible());
    }

    // The drive was unplugged. Its door waits, and works again by itself once the drive is back.
    void aFileThatComesBackOpensHere()
    {
        const auto away = m_dir->filePath("away");
        QVERIFY(writeVault(m_path, "Today") && QFile::rename(m_path, away));
        config()->set(Config::LastDatabases, QStringList{QDir::toNativeSeparators(m_path)});
        QSignalSpy banner(m_tabs, &DatabaseTabWidget::messageGlobal);
        m_tabs->addDatabaseTab(m_path);
        QCOMPARE(m_tabs->count(), 1);
        QCOMPARE(banner.count(), 0);
        QVERIFY(main()->isVisible());
        QVERIFY2(words("Title").contains("Home.kdbx"), qPrintable(words("Title")));
        QVERIFY(QFile::rename(away, m_path));
        QTRY_VERIFY(!open()->findChild<QWidget*>("qaflDoorTrouble")->isVisible());
        QVERIFY(open()->findChild<QWidget*>("centralStack")->isVisible());
        open()->enterKey(Password, {});
        QTRY_VERIFY_WITH_TIMEOUT(!vault()->isLocked(), 20000);
        QCOMPARE(titles(), QStringList{"Today"});
    }

    void aMovedVaultIsFoundAgain()
    {
        const auto moved = m_dir->filePath("Moved.kdbx");
        const auto was = QDir::toNativeSeparators(m_path);
        QVERIFY(writeVault(moved, "Today"));
        config()->set(Config::LastDatabases, QStringList{was});
        config()->set(Config::LastKeyFiles, QVariantHash{{was, "a.key"}});
        m_tabs->addDatabaseTab(m_path);
        fileDialog()->setNextFileName(moved);
        main()->click();
        QTRY_VERIFY(QFileInfo(vault()->database()->filePath()) == QFileInfo(moved));
        QTRY_COMPARE(m_tabs->count(), 1);
        QVERIFY(!config()->get(Config::LastDatabases).toStringList().contains(was));
        const auto keys = config()->get(Config::LastKeyFiles).toHash();
        QVERIFY(!keys.contains(was));
        QCOMPARE(keys.value(QDir::toNativeSeparators(moved)).toString(), QString("a.key"));
        config()->remove(Config::LastKeyFiles);
    }

    void aVaultCanBeForgotten()
    {
        const auto was = QDir::toNativeSeparators(m_path);
        config()->set(Config::LastDatabases, QStringList{was, "other.kdbx"});
        m_tabs->addDatabaseTab(m_path);
        open()->findChild<QPushButton*>("qaflDoorTroubleOther")->click();
        QTRY_COMPARE(m_tabs->count(), 0);
        QCOMPARE(config()->get(Config::LastDatabases).toStringList(), QStringList{"other.kdbx"});
    }

    // When the backup cannot be copied, everything is as it was.
    void aFailedExchangeChangesNothing()
    {
        QVERIFY(write(m_path, "damaged"));
        const auto exchange = Qafl::Backups::putInPlace(m_dir->filePath("not there.kdbx"), m_path);
        QVERIFY(!exchange.done);
        QCOMPARE(read(m_path), QByteArray("damaged"));
        QCOMPARE(QDir(m_dir->path()).entryList(QDir::Files), QStringList{"Home.kdbx"});
    }

    // KeePassXC's own look keeps its message.
    void classicIsUnchanged()
    {
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        const auto back = qScopeGuard([] {
            config()->set(Config::GUI_ApplicationTheme, "light");
            kpxcApp->applyTheme();
        });
        QSignalSpy banner(m_tabs, &DatabaseTabWidget::messageGlobal);
        m_tabs->addDatabaseTab(m_path);
        QCOMPARE(m_tabs->count(), 0);
        QCOMPARE(banner.count(), 1);
    }

private:
    DatabaseWidget* vault(int index = 0) const
    {
        return m_tabs->databaseWidgetFromIndex(index);
    }

    DatabaseOpenWidget* open() const
    {
        return vault()->findChild<DatabaseOpenWidget*>();
    }

    QPushButton* main() const
    {
        return open()->findChild<QPushButton*>("qaflDoorTroubleMain");
    }

    QString words(const char* which) const
    {
        return open()->findChild<QLabel*>(QStringLiteral("qaflDoorTrouble") + QLatin1String(which))->text();
    }

    QStringList titles() const
    {
        QStringList found;
        for (const auto* entry : vault()->database()->rootGroup()->entriesRecursive()) {
            found.append(entry->title());
        }
        return found;
    }

    void openVault(const QString& path, const QString& password)
    {
        m_tabs->addDatabaseTab(path);
        open()->enterKey(password, {});
    }

    QTemporaryDir m_config;
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<MainWindow> m_window;
    DatabaseTabWidget* m_tabs = nullptr;
    QString m_path;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflDoorTrouble test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflDoorTrouble.moc"
