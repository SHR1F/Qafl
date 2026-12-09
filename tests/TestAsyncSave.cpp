/*
 *  Copyright (C) 2026 KeePassXC Team <team@keepassxc.org>
 *  Copyright (C) 2017 Vladimir Svyatski <v.unreal@gmail.com>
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

#include <QAction>
#include <QFile>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "core/Group.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "gui/Application.h"
#include "gui/DatabaseWidget.h"
#include "gui/FileDialog.h"
#include "gui/MessageWidget.h"
#include "keeshare/KeeShare.h"
#include "keys/ChallengeResponseKey.h"
#include "mock/MockQueuedChallengeResponseKey.h"

#include <atomic>

class SaveChallenge : public ChallengeResponseKey
{
public:
    struct Gate
    {
        std::atomic_bool armed = false;
        QSemaphore entered;
        QSemaphore resume;
    };

public:
    SaveChallenge() = default;
    explicit SaveChallenge(QSharedPointer<Gate> gate)
        : m_gate(std::move(gate))
    {
    }

    QSharedPointer<ChallengeResponseKey> clone() const override
    {
        return QSharedPointer<SaveChallenge>::create(m_gate);
    }

    bool challenge(const QByteArray& seed) override
    {
        if (m_gate && m_gate->armed.exchange(false)) {
            m_gate->entered.release();
            if (!m_gate->resume.tryAcquire(1, 10000)) {
                setError(QStringLiteral("Timed out waiting for the test to release the snapshot"));
                return false;
            }
        }
        m_response = seed;
        return true;
    }

    QByteArray rawKey() const override
    {
        return m_response;
    }

    const QSharedPointer<Gate>& gate() const
    {
        return m_gate;
    }

private:
    const QSharedPointer<Gate> m_gate;
    QByteArray m_response;
};

class TestAsyncSave : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::AutoSaveOnExit, false);
        config()->set(Config::BackupBeforeSave, false);
        Application::bootstrap("en_US");
        KeeShare::init(this);
    }

    void roundTrip_data()
    {
        QTest::addColumn<QUuid>("kdf");
        QTest::addColumn<quint32>("version");
        QTest::newRow("KDBX 3.1") << KeePass2::KDF_AES_KDBX3 << KeePass2::FILE_VERSION_3_1;
        QTest::newRow("KDBX 4 AES-KDF") << KeePass2::KDF_AES_KDBX4 << KeePass2::FILE_VERSION_4;
        QTest::newRow("KDBX 4 Argon2id") << KeePass2::KDF_ARGON2ID << KeePass2::FILE_VERSION_4;
    }

    void roundTrip()
    {
        QFETCH(QUuid, kdf);
        QFETCH(quint32, version);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto db = createDatabase(kdf);
        QVERIFY(db);
        const auto path = dir.filePath("vault.kdbx");
        const auto iconId = QUuid::createUuid();
        db->metadata()->addCustomIcon(iconId, QByteArray::fromHex("123456"));
        db->metadata()->setDescription("snapshot metadata");
        auto* group = new Group();
        group->setUuid(QUuid::createUuid());
        group->setParent(db->rootGroup());
        db->metadata()->setEntryTemplatesGroup(group);
        db->metadata()->setLastSelectedGroup(group);
        auto* entry = addEntry(*group);
        entry->setIcon(iconId);
        entry->attributes()->set("Custom field", "protected value", true);
        const auto attachment = QByteArray::fromHex("00112280ff");
        entry->attachments()->set("data.bin", attachment);
        entry->beginUpdate();
        entry->setNotes("latest notes");
        entry->endUpdate();
        group->setLastTopVisibleEntry(entry);
        const auto entryTime = entry->timeInfo().locationChanged();
        const auto groupTime = group->timeInfo().locationChanged();
        const auto removed = QUuid::createUuid();
        db->addDeletedObject(removed);
        db->setFilePath(path);

        QSignalSpy state(db.data(), &Database::saveStateChanged);
        QVERIFY(db->saveAsync());
        QVERIFY(db->isSaving());
        QCOMPARE(state.count(), 1);
        QCOMPARE(state.constLast().at(0).value<Database::SaveState>(), Database::SaveState::Saving);
        QTRY_VERIFY(!db->isSaving());
        QCOMPARE(state.constLast().at(0).value<Database::SaveState>(), Database::SaveState::Saved);
        QCOMPARE(state.constLast().at(1).toULongLong(), 0ULL);
        QVERIFY(!db->isModified());

        Database reopened;
        QVERIFY(reopened.open(path, db->key()));
        QCOMPARE(reopened.formatVersion(), version);
        QCOMPARE(reopened.metadata()->description(), QString("snapshot metadata"));
        QCOMPARE(reopened.metadata()->customIcon(iconId).data, QByteArray::fromHex("123456"));
        QVERIFY(reopened.containsDeletedObject(removed));
        const auto* restored = reopened.rootGroup()->findEntryByUuid(entry->uuid());
        QVERIFY(restored);
        QCOMPARE(restored->timeInfo().locationChanged().toSecsSinceEpoch(), entryTime.toSecsSinceEpoch());
        QCOMPARE(restored->group()->timeInfo().locationChanged().toSecsSinceEpoch(), groupTime.toSecsSinceEpoch());
        QCOMPARE(reopened.metadata()->entryTemplatesGroup(), restored->group());
        QCOMPARE(reopened.metadata()->lastSelectedGroup(), restored->group());
        QCOMPARE(restored->group()->lastTopVisibleEntry(), restored);
        QCOMPARE(restored->attributes()->value("Custom field"), QString("protected value"));
        QVERIFY(restored->attributes()->isProtected("Custom field"));
        QCOMPARE(restored->attachments()->value("data.bin"), attachment);
        QCOMPARE(restored->notes(), QString("latest notes"));
        QCOMPARE(restored->historyItems().size(), 1);
        QCOMPARE(restored->historyItems().constFirst()->attachments()->value("data.bin"), attachment);
    }

    void coalescesMutations()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto gate = QSharedPointer<SaveChallenge::Gate>::create();
        auto db = createDatabase(KeePass2::KDF_AES_KDBX4, gate);
        QVERIFY(db);
        const auto path = dir.filePath("vault.kdbx");
        QVERIFY(db->saveAs(path));
        auto* entry = addEntry(*db);

        QSignalSpy states(db.data(), &Database::saveStateChanged);
        QSignalSpy saved(db.data(), &Database::databaseSaved);
        gate->armed = true;
        QVERIFY(db->saveAsync());
        const auto release = qScopeGuard([&] { gate->resume.release(); });
        QVERIFY(gate->entered.tryAcquire(1, 5000));
        for (int i = 0; i < 20; ++i) {
            entry->setNotes(QString::number(i));
            QVERIFY(db->saveAsync());
        }
        QVERIFY(db->committedRevision() < db->dirtyRevision());
        gate->resume.release();

        QString saveError;
        QVERIFY2(db->waitForPendingSaves(&saveError), qPrintable(saveError));
        QCOMPARE(db->committedRevision(), db->dirtyRevision());
        QCOMPARE(states.size(), 3); // Initial write, one follow-up, then Saved
        QCOMPARE(saved.size(), 1);
        QVERIFY(!db->isModified());
        Database reopened;
        QVERIFY(reopened.open(path, db->key()));
        QCOMPARE(reopened.rootGroup()->entries().constFirst()->notes(), QString("19"));
    }

    void failureAndRetry()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto db = createDatabase();
        QVERIFY(db);
        auto* entry = addEntry(*db);
        entry->setNotes("keep this edit");
        db->setFilePath(dir.filePath("missing/vault.kdbx"));

        QSignalSpy state(db.data(), &Database::saveStateChanged);
        QVERIFY(db->saveAsync());
        QTRY_COMPARE(state.size(), 2);
        QCOMPARE(state.constLast().at(0).value<Database::SaveState>(), Database::SaveState::Failed);
        QVERIFY(!state.constLast().at(2).toString().isEmpty());
        QVERIFY(db->isModified());
        QCOMPARE(entry->notes(), QString("keep this edit"));

        db->setFilePath(dir.filePath("vault.kdbx"));
        QVERIFY(db->saveAsync());
        QVERIFY(db->waitForPendingSaves());
        Database reopened;
        QVERIFY(reopened.open(db->filePath(), db->key()));
        QCOMPARE(reopened.rootGroup()->entries().constFirst()->notes(), QString("keep this edit"));
    }

    void backupFailure()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto db = createDatabase();
        QVERIFY(db);
        auto* entry = addEntry(*db);
        entry->setNotes("previous revision");
        const auto path = dir.filePath("vault.kdbx");
        QVERIFY(db->saveAs(path));
        entry->setNotes("pending revision");
        const auto impossibleBackup = path + "/backup.kdbx";

        QSignalSpy state(db.data(), &Database::saveStateChanged);
        QSignalSpy backupSpy(db.data(), &Database::backupFailed);
        QVERIFY(db->saveAsync(Database::Atomic, impossibleBackup));
        QString error;
        QVERIFY2(db->waitForPendingSaves(&error), qPrintable(error));
        QCOMPARE(state.constLast().at(0).value<Database::SaveState>(), Database::SaveState::Saved);
        QCOMPARE(backupSpy.size(), 1);
        QCOMPARE(backupSpy.constFirst().at(0).toString(), impossibleBackup);
        QVERIFY(!backupSpy.constFirst().at(1).toString().isEmpty());
        QVERIFY(!db->isModified());

        Database reopened;
        QVERIFY(reopened.open(path, db->key()));
        QCOMPARE(reopened.rootGroup()->entries().constFirst()->notes(), QString("pending revision"));

        QVERIFY2(db->save(Database::Atomic, impossibleBackup, &error), qPrintable(error));
        QVERIFY(reopened.open(path, db->key()));
        QCOMPARE(reopened.rootGroup()->entries().constFirst()->notes(), QString("pending revision"));
    }

    void previousParentGroupVersion()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto db = createDatabase();
        QVERIFY(db);
        auto* entry = addEntry(*db);
        entry->setNotes("to be recycled");
        db->recycleEntry(entry);
        QVERIFY(entry->previousParentGroupUuid() == db->rootGroup()->uuid());
        const auto path = dir.filePath("vault.kdbx");
        QString error;
        QVERIFY2(db->saveAs(path, Database::Atomic, {}, &error), qPrintable(error));
        Database reopened;
        QVERIFY(reopened.open(path, db->key()));
        QCOMPARE(reopened.formatVersion(), KeePass2::FILE_VERSION_4_1);
        const auto* restored = reopened.rootGroup()->findEntryByUuid(entry->uuid());
        QVERIFY(restored);
        QCOMPARE(restored->previousParentGroupUuid(), db->rootGroup()->uuid());
    }

    void queuedChallengeDoesNotDeadlock()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QSemaphore delivered;
        auto* notifier = new MockTouchNotifier();
        const auto notifierGuard = qScopeGuard([notifier] { delete notifier; });
        auto receiver = new MockTouchReceiver(&delivered);
        const auto receiverGuard = qScopeGuard([receiver] { delete receiver; });
        connect(notifier, &MockTouchNotifier::touchRequested, receiver, &MockTouchReceiver::onTouchRequested,
                Qt::QueuedConnection);
        std::atomic_bool armed = false;
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("queued-challenge")));
        {
            auto cr = QSharedPointer<MockQueuedChallengeResponseKey>::create(notifier, receiver, &delivered, &armed);
            key->addChallengeResponseKey(cr);
        }
        auto db = QSharedPointer<Database>::create();
        db->setKdf(KeePass2::uuidToKdf(KeePass2::KDF_AES_KDBX4));
        db->kdf()->setRounds(1);
        QVERIFY(db->setKey(key));
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(QStringLiteral("entry"));
        entry->setGroup(db->rootGroup());
        const auto path = dir.filePath("vault.kdbx");
        db->setFilePath(path);
        armed = true;
        QString error;
        QVERIFY2(db->save(Database::Atomic, {}, &error), qPrintable(error));
        QVERIFY(db->waitForPendingSaves(&error));
        Database reopened;
        QVERIFY(reopened.open(path, key));
        QVERIFY(reopened.rootGroup()->findEntryByUuid(entry->uuid()));
    }

    void keyChangeFlushesWithNewKey()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto gate = QSharedPointer<SaveChallenge::Gate>::create();
        auto db = createDatabase(KeePass2::KDF_AES_KDBX4, gate);
        QVERIFY(db);
        const auto path = dir.filePath("vault.kdbx");
        QVERIFY(db->saveAs(path));
        auto* entry = addEntry(*db);
        entry->setNotes("key change test");
        gate->armed = true;
        QVERIFY(db->saveAsync());
        const auto release = qScopeGuard([&] { gate->resume.release(); });
        QVERIFY(gate->entered.tryAcquire(1, 5000));
        auto newKey = QSharedPointer<CompositeKey>::create();
        newKey->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("new-master-key")));
        newKey->addChallengeResponseKey(QSharedPointer<SaveChallenge>::create(gate));
        QVERIFY(db->setKey(newKey));
        QVERIFY(db->keySavePending());
        gate->resume.release();
        QString error;
        QVERIFY2(db->flushKeyChange(Database::Atomic, {}, &error), qPrintable(error));
        QVERIFY(!db->keySavePending());
        QVERIFY(!db->isModified());
        Database reopened;
        QVERIFY(reopened.open(path, newKey));
        QCOMPARE(reopened.rootGroup()->entries().size(), 1);
    }

    void keyChangeFailureKeepsModified()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto db = createDatabase();
        QVERIFY(db);
        const auto path = dir.filePath("vault.kdbx");
        QVERIFY(db->saveAs(path));
        auto* entry = addEntry(*db);
        entry->setNotes("keep me");
        auto newKey = QSharedPointer<CompositeKey>::create();
        newKey->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("unflushed-key")));
        QVERIFY(db->setKey(newKey));
        db->setFilePath(dir.filePath("missing/vault.kdbx"));
        QString error;
        QVERIFY(!db->flushKeyChange(Database::Atomic, {}, &error));
        QVERIFY(db->isModified());
        QVERIFY(db->keySavePending());
        db->setFilePath(path);
        QVERIFY2(db->flushKeyChange(Database::Atomic, {}, &error), qPrintable(error));
        Database reopened;
        QVERIFY(reopened.open(path, newKey));
    }

    void discardCancelsInFlightSave()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto gate = QSharedPointer<SaveChallenge::Gate>::create();
        auto db = createDatabase(KeePass2::KDF_AES_KDBX4, gate);
        QVERIFY(db);
        const auto path = dir.filePath("vault.kdbx");
        auto* entry = addEntry(*db);
        entry->setNotes("committed");
        QVERIFY(db->saveAs(path, Database::TempFile));
        QFile committedFile(path);
        QVERIFY(committedFile.open(QIODevice::ReadOnly));
        const auto committedBytes = committedFile.readAll();
        committedFile.close();
        entry->setNotes("discard this edit");
        gate->armed = true;
        QVERIFY(db->saveAsync(Database::TempFile));
        const auto release = qScopeGuard([&] { gate->resume.release(); });
        QVERIFY(gate->entered.tryAcquire(1, 5000));
        db->discardPendingSave();
        gate->resume.release();
        QString error;
        QVERIFY2(!db->waitForPendingSaves(&error), qPrintable(error));
        db->releaseData();
        QFile afterFile(path);
        QVERIFY(afterFile.open(QIODevice::ReadOnly));
        QCOMPARE(afterFile.readAll(), committedBytes);
        afterFile.close();
    }

    void externalChangeBeforeCommit()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto gate = QSharedPointer<SaveChallenge::Gate>::create();
        auto db = createDatabase(KeePass2::KDF_AES_KDBX4, gate);
        QVERIFY(db);
        const auto path = dir.filePath("vault.kdbx");
        auto* entry = addEntry(*db);
        QVERIFY(db->saveAs(path));

        Database external;
        QVERIFY(external.open(path, db->key()));
        external.rootGroup()->entries().constFirst()->setNotes("external change");
        const auto externalPath = dir.filePath("external.kdbx");
        QVERIFY(external.saveAs(externalPath));
        QFile externalFile(externalPath);
        QVERIFY(externalFile.open(QIODevice::ReadOnly));
        const auto externalBytes = externalFile.readAll();
        externalFile.close();
        entry->setNotes("local change");

        QSignalSpy fileChanged(db.data(), &Database::databaseFileChanged);
        QSignalSpy state(db.data(), &Database::saveStateChanged);
        gate->armed = true;
        QVERIFY(db->saveAsync());
        const auto release = qScopeGuard([&] { gate->resume.release(); });
        QVERIFY(gate->entered.tryAcquire(1, 5000));
        QSaveFile replacement(path);
        QVERIFY(replacement.open(QIODevice::WriteOnly));
        QCOMPARE(replacement.write(externalBytes), externalBytes.size());
        QVERIFY(replacement.commit());
        gate->resume.release();

        QVERIFY(!db->waitForPendingSaves());
        QCOMPARE(state.constLast().at(0).value<Database::SaveState>(), Database::SaveState::Conflict);
        QTRY_VERIFY(!fileChanged.isEmpty());
        QCOMPARE(fileChanged.constFirst().at(0).toBool(), true);
        QVERIFY(db->isModified());
        QCOMPARE(entry->notes(), QString("local change"));
        QVERIFY(external.open(path, db->key()));
        QCOMPARE(external.rootGroup()->entries().constFirst()->notes(), QString("external change"));
    }

    void widgetSaveAs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto db = createDatabase();
        QVERIFY(db);
        DatabaseWidget widget(db);
        const auto path = dir.filePath("vault.kdbx");
        fileDialog()->setNextFileName(path);
        QVERIFY(widget.saveAs());
        QCOMPARE(db->filePath(), path);
        Database reopened;
        QVERIFY(reopened.open(path, db->key()));
    }

    void widgetRecovery()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto db = createDatabase();
        QVERIFY(db);
        auto* entry = addEntry(*db);
        const auto path = dir.filePath("vault.kdbx");
        QVERIFY(db->saveAs(path));
        DatabaseWidget widget(db);
        auto* banner = widget.findChild<MessageWidget*>("databaseSaveMessage");
        QVERIFY(banner);
        QCOMPARE(banner->actions().size(), 2);
        config()->set(Config::BackupBeforeSave, true);
        config()->set(Config::BackupFilePathPattern, path + "/backup.kdbx");
        const auto restoreConfig = qScopeGuard([] {
            config()->set(Config::BackupBeforeSave, false);
            config()->set(Config::BackupFilePathPattern, config()->getDefault(Config::BackupFilePathPattern));
        });

        entry->setNotes("recover me");
        QSignalSpy states(&widget, &DatabaseWidget::saveStateChanged);
        QSignalSpy backupSpy(&widget, &DatabaseWidget::backupFailed);
        QVERIFY(widget.save());
        QTRY_COMPARE(states.size(), 2);
        // B2: a backup failure is a non-fatal warning; the save itself succeeds.
        QVERIFY2(states.constLast().at(0).value<DatabaseWidget::SaveState>() == DatabaseWidget::SaveState::Saved,
                 qPrintable(states.constLast().at(2).toString()));
        QCOMPARE(backupSpy.size(), 1);
        QVERIFY(widget.isEnabled());
        QVERIFY(!banner->text().isEmpty());
        QVERIFY(!db->isModified());
        Database reopened;
        QVERIFY(reopened.open(path, db->key()));
        QCOMPARE(reopened.rootGroup()->entries().constFirst()->notes(), QString("recover me"));
    }

    void lockOrClose_data()
    {
        QTest::addColumn<bool>("close");
        QTest::newRow("lock") << false;
        QTest::newRow("close") << true;
    }

    void lockOrClose()
    {
        QFETCH(bool, close);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto gate = QSharedPointer<SaveChallenge::Gate>::create();
        auto db = createDatabase(KeePass2::KDF_AES_KDBX4, gate);
        QVERIFY(db);
        const auto path = dir.filePath("vault.kdbx");
        QVERIFY(db->saveAs(path));
        const auto key = db->key();
        DatabaseWidget widget(db);
        auto* entry = addEntry(*db);
        gate->armed = true;
        QVERIFY(widget.save());
        const auto release = qScopeGuard([&] { gate->resume.release(); });
        QVERIFY(gate->entered.tryAcquire(1, 5000));
        entry->setNotes("edited during the first write");

        // The widget drains the queue synchronously after hiding vault contents.
        bool sawProtectedView = false;
        connect(&widget, &DatabaseWidget::currentModeChanged, &widget, [&](DatabaseWidget::Mode mode) {
            if (mode == DatabaseWidget::Mode::LockedMode && db->isSaving()) {
                sawProtectedView = true;
                gate->resume.release();
            }
        });
        QVERIFY(close ? widget.close() : widget.lock());
        QVERIFY(sawProtectedView);
        QVERIFY(widget.isLocked());
        QVERIFY(!db->isInitialized());
        Database reopened;
        QVERIFY(reopened.open(path, key));
        QCOMPARE(reopened.rootGroup()->entries().constFirst()->notes(), QString("edited during the first write"));
    }

private:
    static QSharedPointer<Database> createDatabase(const QUuid& kdf = KeePass2::KDF_AES_KDBX4,
                                                   const QSharedPointer<SaveChallenge::Gate>& gate = {})
    {
        auto db = QSharedPointer<Database>::create();
        auto algorithm = KeePass2::uuidToKdf(kdf);
        if (kdf == KeePass2::KDF_ARGON2ID) {
            auto argon2 = algorithm.staticCast<Argon2Kdf>();
            argon2->setRounds(2);
            argon2->setMemory(8192);
            argon2->setParallelism(1);
        } else {
            algorithm->setRounds(1000);
        }
        db->setKdf(algorithm);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("snapshot-test"));
        if (gate) {
            key->addChallengeResponseKey(QSharedPointer<SaveChallenge>::create(gate));
        }
        return db->setKey(key) ? db : QSharedPointer<Database>();
    }

    static Entry* addEntry(Database& db)
    {
        return addEntry(*db.rootGroup());
    }

    static Entry* addEntry(Group& group)
    {
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle("entry");
        entry->setGroup(&group);
        return entry;
    }

    QTemporaryDir m_configDir;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    TestAsyncSave test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}
#include "TestAsyncSave.moc"
