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

#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/AesKdf.h"
#include "gui/Application.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MessageWidget.h"
#include "gui/PasswordWidget.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSettings.h"
#include "keeshare/KeeShare.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "quickunlock/WindowsHello.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QtEndian>

namespace
{
    WindowsHello::SessionIdentity makeSession(quint64 luid, quint64 logonTime, const QByteArray& sid)
    {
        WindowsHello::SessionIdentity id;
        id.authLuid = luid;
        id.logonTime = logonTime;
        id.logonSid = sid;
        return id;
    }

    void configureMockHello(WindowsHello& hello,
                            const QString& storageDir,
                            WindowsHello::SessionIdentity* sessionPtr,
                            qint64* clockPtr,
                            QuickUnlockInterface::Outcome* consentOutcomePtr = nullptr)
    {
        hello.setStorageDirForTesting(storageDir);
        hello.setAvailabilityProviderForTesting([] { return true; });
        hello.setSessionProviderForTesting([sessionPtr] { return *sessionPtr; });
        hello.setClockProviderForTesting([clockPtr] { return *clockPtr; });
        hello.setConsentProviderForTesting(
            [consentOutcomePtr](quintptr, const QString&, WindowsHello::ConsentCallback done) {
                const auto outcome = consentOutcomePtr ? *consentOutcomePtr : QuickUnlockInterface::Outcome::Success;
                const QString err = (outcome == QuickUnlockInterface::Outcome::Success
                                     || outcome == QuickUnlockInterface::Outcome::UserCanceled)
                                        ? QString()
                                        : QStringLiteral("Simulated consent failure");
                done(outcome, err);
            });
    }
} // namespace

class TestQaflWindowsHello : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_configDir;

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath(QStringLiteral("roaming.ini")),
                                     m_configDir.filePath(QStringLiteral("local.ini")));
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        Application::bootstrap(QStringLiteral("en_US"));
        KeeShare::init(this);
        kpxcApp->applyTheme();
        Qafl::setTheme(true, false);
    }

    void init()
    {
        config()->set(Config::Security_QuickUnlock, true);
        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        Qafl::Settings::setBalancedReauthHours(Qafl::Settings::BalancedReauthHours);
    }

    void dpapiRoundTripPersistsAcrossInstancesAndNoPlaintext()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto session = makeSession(0x1001, 133800000000000000ULL, QByteArrayLiteral("S-1-5-5-0-1001"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("SUPER_SECRET_QAFL_COMPOSITE_KEY_0123456789ABCDEF");

        {
            WindowsHello writer;
            configureMockHello(writer, dir.path(), &session, &now);
            QVERIFY(writer.setKey(dbUuid, secretKey));
            QVERIFY(writer.hasKey(dbUuid));

            const QString blobPath = writer.sealedFilePathForTesting(dbUuid);
            QVERIFY(QFileInfo::exists(blobPath));
            QFile f(blobPath);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray onDisk = f.readAll();
            QVERIFY(!onDisk.contains("SUPER_SECRET_QAFL"));
            QVERIFY(!onDisk.contains(secretKey));
        }

        // Brand-new instance simulates Qafl exit + reopen in the SAME Windows logon session.
        WindowsHello reader;
        configureMockHello(reader, dir.path(), &session, &now);
        QVERIFY(reader.hasKey(dbUuid));

        bool called = false;
        QuickUnlockInterface::Outcome outcome = QuickUnlockInterface::Outcome::Error;
        QByteArray recovered;
        reader.requestKeyAsync(dbUuid, 0, QStringLiteral("Unlock test"),
                               [&](QuickUnlockInterface::Outcome o, const QByteArray& k, const QString&) {
                                   called = true;
                                   outcome = o;
                                   recovered = k;
                               });
        QVERIFY(called);
        QCOMPARE(outcome, QuickUnlockInterface::Outcome::Success);
        QCOMPARE(recovered, secretKey);
    }

    void rebootOrSignOutInvalidatesAndDeletesBlob()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto session = makeSession(0x2001, 133800000000000001ULL, QByteArrayLiteral("S-1-5-5-0-2001"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("SESSION_BOUND_COMPOSITE_KEY_MATERIAL");

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuid, secretKey));
        const QString blobPath = hello.sealedFilePathForTesting(dbUuid);
        QVERIFY(QFileInfo::exists(blobPath));

        // Simulate PC reboot / Windows sign-out (new logon session LUID, LogonTime, and LogonSid).
        session = makeSession(0x2002, 133800099999999999ULL, QByteArrayLiteral("S-1-5-5-0-2002"));

        QVERIFY(!hello.hasKey(dbUuid));
        QVERIFY(!QFileInfo::exists(blobPath));
    }

    void tamperedOuterEpochRejectedAndDeleted()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto session = makeSession(0x3001, 133800000000000003ULL, QByteArrayLiteral("S-1-5-5-0-3001"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("TAMPER_TEST_COMPOSITE_KEY_999");

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuid, secretKey));
        const QString blobPath = hello.sealedFilePathForTesting(dbUuid);

        // Advance past Balanced 24h expiry.
        now += 25 * 3600;
        QVERIFY(!hello.hasKey(dbUuid));
        QVERIFY(hello.needsMasterPasswordRefresh(dbUuid));

        // Attacker edits outer masterUnlockEpoch (bytes 40..47) to forge a fresh timestamp.
        {
            QFile f(blobPath);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.seek(40));
            char forged[8];
            qToLittleEndian<qint64>(now - 10, forged);
            QCOMPARE(f.write(forged, sizeof(forged)), qint64(sizeof(forged)));
        }

        // Unsealing MUST detect mismatch against DPAPI-encrypted inner epoch and wipe the file.
        QuickUnlockInterface::Outcome outcome = QuickUnlockInterface::Outcome::Success;
        QByteArray recovered;
        hello.requestKeyAsync(dbUuid, 0, {}, [&](QuickUnlockInterface::Outcome o, const QByteArray& k, const QString&) {
            outcome = o;
            recovered = k;
        });
        QCOMPARE(outcome, QuickUnlockInterface::Outcome::Error);
        QVERIFY(recovered.isEmpty());
        QVERIFY(!QFileInfo::exists(blobPath));
    }

    void balancedPresetDailyExpiryDoesNotResetOnHelloUnlock()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto session = makeSession(0x4001, 133800000000000004ULL, QByteArrayLiteral("S-1-5-5-0-4001"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("BALANCED_PRESET_KEY_DATA");

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuid, secretKey));

        // 12 hours later: Hello succeeds without resetting the master-password timestamp.
        now += 12 * 3600;
        QVERIFY(hello.hasKey(dbUuid));
        QByteArray recovered;
        QVERIFY(hello.getKey(dbUuid, recovered));
        QCOMPARE(recovered, secretKey);

        // 24 hours + 1 second after original master-password unlock: expired!
        now += 12 * 3600 + 1;
        QVERIFY(!hello.hasKey(dbUuid));
        QVERIFY(hello.needsMasterPasswordRefresh(dbUuid));

        // Master-password unlock re-seals silently and starts a new 24-hour window.
        QVERIFY(hello.setKey(dbUuid, secretKey));
        QVERIFY(hello.hasKey(dbUuid));
        QVERIFY(!hello.needsMasterPasswordRefresh(dbUuid));
    }

    void convenientPresetSurvivesBeyond24HoursInSameSession()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto session = makeSession(0x5001, 133800000000000005ULL, QByteArrayLiteral("S-1-5-5-0-5001"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("CONVENIENT_PRESET_KEY_DATA");

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Convenient);
        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuid, secretKey));

        // 72 hours later in the SAME logon session -> still valid under Convenient.
        now += 72 * 3600;
        QVERIFY(hello.hasKey(dbUuid));
        QByteArray recovered;
        QVERIFY(hello.getKey(dbUuid, recovered));
        QCOMPARE(recovered, secretKey);
    }

    void strictPresetNeverCachesAndWipesExisting()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto session = makeSession(0x6001, 133800000000000006ULL, QByteArrayLiteral("S-1-5-5-0-6001"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("STRICT_WIPE_KEY_DATA");

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] {
            hello->setStorageDirForTesting({});
            hello->setAvailabilityProviderForTesting({});
            hello->setSessionProviderForTesting({});
            hello->setClockProviderForTesting({});
            hello->setConsentProviderForTesting({});
        });

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        configureMockHello(*hello, dir.path(), &session, &now);
        QVERIFY(hello->setKey(dbUuid, secretKey));
        const QString blobPath = hello->sealedFilePathForTesting(dbUuid);
        QVERIFY(QFileInfo::exists(blobPath));

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Strict);
        QVERIFY(!config()->get(Config::Security_QuickUnlock).toBool());
        QVERIFY(!QFileInfo::exists(blobPath)); // Wiped immediately on switching to Strict!
        QVERIFY(!hello->hasKey(dbUuid));
        QVERIFY(!hello->setKey(dbUuid, secretKey));
    }

    void userCanceledLeavesKeyIntactWithEmptyError()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto session = makeSession(0x7001, 133800000000000007ULL, QByteArrayLiteral("S-1-5-5-0-7001"));
        qint64 now = 1770000000;
        auto consent = QuickUnlockInterface::Outcome::UserCanceled;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("CANCEL_KEEPS_KEY_INTACT");

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now, &consent);
        QVERIFY(hello.setKey(dbUuid, secretKey));

        QuickUnlockInterface::Outcome outcome = QuickUnlockInterface::Outcome::Error;
        QString err;
        QByteArray recovered;
        hello.requestKeyAsync(dbUuid, 0, {}, [&](QuickUnlockInterface::Outcome o, const QByteArray& k, const QString& e) {
            outcome = o;
            recovered = k;
            err = e;
        });

        QCOMPARE(outcome, QuickUnlockInterface::Outcome::UserCanceled);
        QVERIFY(err.isEmpty());
        QVERIFY(recovered.isEmpty());
        QVERIFY(hello.hasKey(dbUuid)); // Must NOT wipe key when user cancels!
    }

    void backgroundTrayDefaultsRespectExistingConfigAndRunOnce()
    {
        QTemporaryDir trayCfgDir;
        QVERIFY(trayCfgDir.isValid());
        const QString trayIni = trayCfgDir.filePath(QStringLiteral("tray.ini"));
        const QString trayLocalIni = trayCfgDir.filePath(QStringLiteral("tray-local.ini"));
        Config::createConfigFromFile(trayIni, trayLocalIni);
        const auto restoreCfg = qScopeGuard([this] {
            Config::createConfigFromFile(m_configDir.filePath(QStringLiteral("roaming.ini")),
                                         m_configDir.filePath(QStringLiteral("local.ini")));
        });

        Qafl::Settings::setTrayCloseHintShown(false);
        QVERIFY(!Qafl::Settings::trayCloseHintShown());

        Qafl::Settings::ensureBackgroundTrayDefaults(true);
        QVERIFY(config()->get(Config::GUI_ShowTrayIcon).toBool());
        QVERIFY(config()->get(Config::GUI_MinimizeOnClose).toBool());

        // User turns tray off manually; calling ensureBackgroundTrayDefaults() again must NOT re-enable it.
        config()->set(Config::GUI_ShowTrayIcon, false);
        config()->set(Config::GUI_MinimizeOnClose, false);
        Qafl::Settings::ensureBackgroundTrayDefaults(true);
        QVERIFY(!config()->get(Config::GUI_ShowTrayIcon).toBool());
        QVERIFY(!config()->get(Config::GUI_MinimizeOnClose).toBool());

        Qafl::Settings::setTrayCloseHintShown(true);
        QVERIFY(Qafl::Settings::trayCloseHintShown());
    }

    void unlockCardInlineHelloButtonCancelNoDoublePromptAndRtl()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("hello-vault.kdbx"));

        // Create a fast KDBX vault with a known master password.
        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(10);
        QVERIFY(db->changeKdf(kdf));
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("qafl-hello-pass")));
        QVERIFY(db->setKey(key, false, false));
        const QUuid dbUuid = db->publicUuid();
        QVERIFY(!dbUuid.isNull());
        QString saveErr;
        QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));

        auto session = makeSession(0x8001, 133800000000000008ULL, QByteArrayLiteral("S-1-5-5-0-8001"));
        qint64 now = 1770000000;
        int consentCalls = 0;
        auto consentOutcome = QuickUnlockInterface::Outcome::UserCanceled;

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] {
            hello->setStorageDirForTesting({});
            hello->setAvailabilityProviderForTesting({});
            hello->setSessionProviderForTesting({});
            hello->setClockProviderForTesting({});
            hello->setConsentProviderForTesting({});
        });

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        hello->setStorageDirForTesting(dir.filePath(QStringLiteral("hello-store")));
        hello->setAvailabilityProviderForTesting([] { return true; });
        hello->setSessionProviderForTesting([&session] { return session; });
        hello->setClockProviderForTesting([&now] { return now; });
        hello->setConsentProviderForTesting(
            [&consentCalls, &consentOutcome](quintptr, const QString&, WindowsHello::ConsentCallback done) {
                ++consentCalls;
                done(consentOutcome, {});
            });

        DatabaseOpenWidget widget;
        widget.load(vaultPath);

        auto* edit = widget.findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* helloBtn = widget.findChild<QToolButton*>(QStringLiteral("qaflUnlockHelloButton"));
        auto* helloHint = widget.findChild<QLabel*>(QStringLiteral("qaflUnlockHelloHint"));
        auto* msgWidget = widget.findChild<MessageWidget*>(QStringLiteral("messageWidget"));
        auto* buttonBox = widget.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
        QVERIFY(edit && helloBtn && helloHint && msgWidget && buttonBox);
        auto* unlockBtn = buttonBox->button(QDialogButtonBox::Ok);
        QVERIFY(unlockBtn);

        // Before first master-password unlock: inline Hello button is hidden.
        QVERIFY(!helloBtn->isVisibleTo(&widget));
        QVERIFY(!hello->hasKey(dbUuid));

        // Master-password unlock seals key SILENTLY (ZERO Windows Hello double-prompt!).
        QSignalSpy finishedSpy(&widget, &DatabaseOpenWidget::dialogFinished);
        edit->setText(QStringLiteral("qafl-hello-pass"));
        unlockBtn->click();
        QTRY_COMPARE(finishedSpy.count(), 1);
        QCOMPARE(finishedSpy.at(0).at(0).toBool(), true);
        QCOMPARE(consentCalls, 0);
        QVERIFY(hello->hasKey(dbUuid));

        // Reload while hidden: foreground-only auto-prompt must NOT fire in the background!
        widget.load(vaultPath);
        QTest::qWait(120);
        QCOMPARE(consentCalls, 0);

        // Unified card stays on password input with inline Hello button visible in both LTR and RTL.
        QVERIFY(!widget.isOnQuickUnlockScreen());
        QVERIFY(helloBtn->isVisibleTo(&widget));
        QVERIFY(!helloBtn->toolTip().isEmpty());
        QVERIFY(!helloBtn->accessibleName().isEmpty());
        widget.setLayoutDirection(Qt::RightToLeft);
        QApplication::processEvents();
        QVERIFY(helloBtn->isVisibleTo(&widget));
        widget.setLayoutDirection(Qt::LeftToRight);

        // Clicking inline Hello button when user cancels: ZERO error banner, key stays intact!
        consentOutcome = QuickUnlockInterface::Outcome::UserCanceled;
        QSignalSpy opSpy(&widget, &DatabaseOpenWidget::openOperationFinished);
        helloBtn->click();
        QTRY_COMPARE(opSpy.count(), 1);
        QCOMPARE(consentCalls, 1);
        QVERIFY(msgWidget->isHidden());
        QVERIFY(hello->hasKey(dbUuid));
        QVERIFY(helloBtn->isVisibleTo(&widget));

        // Typing master password after cancel unlocks WITHOUT re-prompting Windows Hello!
        finishedSpy.clear();
        edit->setText(QStringLiteral("qafl-hello-pass"));
        unlockBtn->click();
        QTRY_COMPARE(finishedSpy.count(), 1);
        QCOMPARE(finishedSpy.at(0).at(0).toBool(), true);
        QCOMPARE(consentCalls, 1);

        // Clicking inline Hello button when consent succeeds unlocks cleanly via DPAPI!
        consentOutcome = QuickUnlockInterface::Outcome::Success;
        finishedSpy.clear();
        widget.load(vaultPath);
        helloBtn->click();
        QTRY_COMPARE(finishedSpy.count(), 1);
        QCOMPARE(finishedSpy.at(0).at(0).toBool(), true);
        QCOMPARE(consentCalls, 2);

        // After Balanced 24h expiry: inline button hides and calm refresh hint appears.
        now += 25 * 3600;
        widget.load(vaultPath);
        QVERIFY(!helloBtn->isVisibleTo(&widget));
        QVERIFY(helloHint->isVisibleTo(&widget));
        QVERIFY(!helloHint->text().isEmpty());
    }

    void staleAsyncHelloCallbackDiscardedAfterReload()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultA = dir.filePath(QStringLiteral("vault-a.kdbx"));
        const QString vaultB = dir.filePath(QStringLiteral("vault-b.kdbx"));

        const auto makeVault = [](const QString& path, const QString& pass) -> QUuid {
            auto db = QSharedPointer<Database>::create();
            auto kdf = QSharedPointer<AesKdf>::create();
            kdf->setRounds(10);
            db->changeKdf(kdf);
            auto k = QSharedPointer<CompositeKey>::create();
            k->addKey(QSharedPointer<PasswordKey>::create(pass));
            db->setKey(k, false, false);
            const QUuid uuid = db->publicUuid();
            QString err;
            db->saveAs(path, Database::Atomic, {}, &err);
            return uuid;
        };
        const QUuid uuidA = makeVault(vaultA, QStringLiteral("pass-a"));
        const QUuid uuidB = makeVault(vaultB, QStringLiteral("pass-b"));
        QVERIFY(!uuidA.isNull() && !uuidB.isNull() && uuidA != uuidB);

        auto session = makeSession(0x9001, 133800000000000009ULL, QByteArrayLiteral("S-1-5-5-0-9001"));
        qint64 now = 1770000000;
        WindowsHello::ConsentCallback pendingCallback;

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] {
            hello->setStorageDirForTesting({});
            hello->setAvailabilityProviderForTesting({});
            hello->setSessionProviderForTesting({});
            hello->setClockProviderForTesting({});
            hello->setConsentProviderForTesting({});
        });

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        hello->setStorageDirForTesting(dir.filePath(QStringLiteral("hello-store")));
        hello->setAvailabilityProviderForTesting([] { return true; });
        hello->setSessionProviderForTesting([&session] { return session; });
        hello->setClockProviderForTesting([&now] { return now; });
        hello->setConsentProviderForTesting(
            [&pendingCallback](quintptr, const QString&, WindowsHello::ConsentCallback done) {
                pendingCallback = std::move(done);
            });

        auto keyA = QSharedPointer<CompositeKey>::create();
        keyA->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("pass-a")));
        QVERIFY(hello->setKey(uuidA, keyA->serialize()));

        DatabaseOpenWidget widget;
        widget.load(vaultA);
        QSignalSpy finishedSpy(&widget, &DatabaseOpenWidget::dialogFinished);

        // Start async Hello prompt for vault A; before it completes, switch to vault B.
        widget.triggerQuickUnlock();
        QVERIFY(widget.isQuickUnlockPromptActive());
        QVERIFY(static_cast<bool>(pendingCallback));

        widget.load(vaultB);
        QVERIFY(widget.isQuickUnlockPromptActive());

        // Late completion for vault A must be discarded cleanly without unlocking vault B.
        pendingCallback(QuickUnlockInterface::Outcome::Success, {});
        QCoreApplication::processEvents();
        QVERIFY(!widget.isQuickUnlockPromptActive());
        QCOMPARE(finishedSpy.size(), 0);
    }

    void lockedCloudOnlyPreservesKnownPublicUuidWhenFileMissing()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString missingCloudCachePath = dir.filePath(QStringLiteral("wiped-cloud-only.kdbx"));
        QVERIFY(!QFileInfo::exists(missingCloudCachePath));

        auto session = makeSession(0x9002, 133800000000000010ULL, QByteArrayLiteral("S-1-5-5-0-9002"));
        qint64 now = 1770000000;
        const QUuid knownUuid = QUuid::createUuid();

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] {
            hello->setStorageDirForTesting({});
            hello->setAvailabilityProviderForTesting({});
            hello->setSessionProviderForTesting({});
            hello->setClockProviderForTesting({});
            hello->setConsentProviderForTesting({});
        });

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        configureMockHello(*hello, dir.filePath(QStringLiteral("hello-store")), &session, &now);
        QVERIFY(hello->setKey(knownUuid, QByteArrayLiteral("CLOUD_ONLY_SEALED_KEY")));

        DatabaseOpenWidget widget;
        widget.load(missingCloudCachePath, true, knownUuid);
        QCOMPARE(widget.effectiveQuickUnlockUuid(), knownUuid);
        QVERIFY(widget.canPerformQuickUnlock());
    }

    void unlockAndLockWithoutQuickUnlockLeavesLegacyKdbx4Clean()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("no-public-uuid.kdbx"));

        // Save a KDBX 4 vault WITHOUT calling publicUuid() (so KPXC_PUBLIC_UUID is absent).
        auto seed = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(1);
        QVERIFY(seed->changeKdf(kdf));
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("clean-vault-pass")));
        QVERIFY(seed->setKey(key, false, false));
        QString saveErr;
        QVERIFY2(seed->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));
        QVERIFY(!seed->publicCustomData().contains(QStringLiteral("KPXC_PUBLIC_UUID")));

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] {
            hello->setAvailabilityProviderForTesting({});
            config()->set(Config::AutoSaveOnExit, true);
        });
        hello->setAvailabilityProviderForTesting([] { return false; });
        config()->set(Config::AutoSaveOnExit, false);

        DatabaseWidget widget(vaultPath);
        widget.performUnlockDatabase(QStringLiteral("clean-vault-pass"));
        QVERIFY(!widget.isLocked());
        QVERIFY(widget.database());
        QVERIFY(!widget.database()->isModified());
        QVERIFY(DatabaseOpenWidget::existingPublicUuid(widget.database().data()).isNull());
        QVERIFY(!widget.database()->isModified());
        QVERIFY(!widget.database()->publicCustomData().contains(QStringLiteral("KPXC_PUBLIC_UUID")));

        // Locking when AutoSaveOnExit is false must NOT pop a Save Changes dialog or hang.
        QVERIFY(widget.lock());
        QVERIFY(widget.isLocked());
    }
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    TestQaflWindowsHello test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}
#include "TestQaflWindowsHello.moc"
