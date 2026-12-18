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
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MessageWidget.h"
#include "gui/PasswordWidget.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "keeshare/KeeShare.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "quickunlock/QuickUnlockInterface.h"
#include "quickunlock/WindowsHello.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCryptographicHash>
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

#include <stdexcept>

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

    // Deterministic fake Hello signer: signature = SHA256(challenge) concat challenge-derived
    // material. Two signs of the same challenge always match; different challenges differ.
    WindowsHello::SignResult deterministicFakeSign(const QByteArray& challenge)
    {
        WindowsHello::SignResult r;
        r.ok = true;
        QCryptographicHash h(QCryptographicHash::Sha256);
        h.addData(QByteArrayLiteral("fake-hello-signer-v1"));
        h.addData(challenge);
        r.signature = h.result() + challenge;
        return r;
    }

    WindowsHello::Signer makeDeterministicSigner()
    {
        return [](const QByteArray& challenge) { return deterministicFakeSign(challenge); };
    }

    WindowsHello::Signer makeWrongSigner()
    {
        return [](const QByteArray& challenge) {
            WindowsHello::SignResult r;
            r.ok = true;
            QCryptographicHash h(QCryptographicHash::Sha256);
            h.addData(QByteArrayLiteral("wrong-fake-hello-signer"));
            h.addData(challenge);
            r.signature = h.result() + QByteArrayLiteral("WRONG");
            return r;
        };
    }

    WindowsHello::Signer makeNonDeterministicSigner()
    {
        return [counter = 0](const QByteArray& challenge) mutable {
            ++counter;
            WindowsHello::SignResult r;
            r.ok = true;
            QCryptographicHash h(QCryptographicHash::Sha256);
            h.addData(QByteArrayLiteral("nondeterministic-fake-signer"));
            h.addData(challenge);
            h.addData(QByteArray::number(counter));
            r.signature = h.result();
            return r;
        };
    }

    WindowsHello::Signer makeCancelingSigner()
    {
        return [](const QByteArray&) {
            WindowsHello::SignResult r;
            r.ok = false;
            r.userCanceled = true;
            return r;
        };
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
        hello.setSignerForTesting(makeDeterministicSigner());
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

    void clearMockHello(WindowsHello& hello)
    {
        hello.setStorageDirForTesting({});
        hello.setAvailabilityProviderForTesting({});
        hello.setSessionProviderForTesting({});
        hello.setClockProviderForTesting({});
        hello.setConsentProviderForTesting({});
        hello.setSignerForTesting({});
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

    void helloBoundRoundTripPersistsAcrossInstancesAndNoPlaintext()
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
        reader.requestKeyAsync(dbUuid,
                               0,
                               QStringLiteral("Unlock test"),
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

        // Attacker edits the stored master-unlock epoch (offset 12..19) to forge a fresh
        // timestamp, then corrupts one ciphertext byte. Unlike the old DPAPI format there
        // is no inner epoch to cross-check, so the wipe trigger here is the GCM failure.
        {
            QFile f(blobPath);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.seek(12));
            char forged[8];
            qToLittleEndian<qint64>(now - 10, reinterpret_cast<uchar*>(forged));
            QCOMPARE(f.write(forged, sizeof(forged)), qint64(sizeof(forged)));
            QVERIFY(f.seek(f.size() - 20));
            char b = 0;
            QCOMPARE(f.read(&b, 1), qint64(1));
            const char flipped = char(b ^ char(0xFF));
            QVERIFY(f.seek(f.size() - 20));
            QCOMPARE(f.write(&flipped, 1), qint64(1));
        }

        // Unsealing MUST fail cleanly and wipe the tampered file.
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
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });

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
        hello.requestKeyAsync(
            dbUuid, 0, {}, [&](QuickUnlockInterface::Outcome o, const QByteArray& k, const QString& e) {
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
        int signCalls = 0;
        auto consentOutcome = QuickUnlockInterface::Outcome::UserCanceled;

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        hello->setStorageDirForTesting(dir.filePath(QStringLiteral("hello-store")));
        hello->setAvailabilityProviderForTesting([] { return true; });
        hello->setSessionProviderForTesting([&session] { return session; });
        hello->setClockProviderForTesting([&now] { return now; });
        hello->setSignerForTesting([&signCalls](const QByteArray& challenge) {
            ++signCalls;
            return deterministicFakeSign(challenge);
        });
        hello->setConsentProviderForTesting(
            [&consentCalls, &consentOutcome](quintptr, const QString&, WindowsHello::ConsentCallback done) {
                ++consentCalls;
                done(consentOutcome, {});
            });

        DatabaseWidget dbWidget(vaultPath);
        auto* widget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
        QVERIFY(widget);
        dbWidget.switchToOpenDatabase();

        auto* edit = widget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* helloBtn = widget->findChild<QToolButton*>(QStringLiteral("qaflUnlockHelloButton"));
        auto* helloHint = widget->findChild<QLabel*>(QStringLiteral("qaflUnlockHelloHint"));
        auto* msgWidget = widget->findChild<MessageWidget*>(QStringLiteral("messageWidget"));
        auto* buttonBox = widget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
        auto* moreLink = widget->findChild<QPushButton*>(QStringLiteral("qaflUnlockMore"));
        auto* setupBanner = dbWidget.findChild<MessageWidget*>(QStringLiteral("qaflHelloSetupBanner"));
        auto* setupAction = dbWidget.findChild<QAction*>(QStringLiteral("qaflHelloSetupAction"));
        QVERIFY(edit && helloBtn && helloHint && msgWidget && buttonBox && moreLink && setupBanner && setupAction);
        auto* unlockBtn = buttonBox->button(QDialogButtonBox::Ok);
        QVERIFY(unlockBtn);

        // Before first master-password unlock: inline Hello button is hidden, vault is locked.
        QVERIFY(!helloBtn->isVisibleTo(widget));
        QVERIFY(!hello->hasKey(dbUuid));
        QVERIFY(dbWidget.isLocked());

        // Master-password unlock opens the vault FIRST with ZERO Hello prompt during unlock,
        // then shows a clear one-time setup banner inside the open vault.
        edit->setText(QStringLiteral("qafl-hello-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QCOMPARE(consentCalls, 0);
        QCOMPARE(signCalls, 0);
        QVERIFY(!hello->hasKey(dbUuid));
        QTRY_VERIFY(setupBanner->isVisibleTo(&dbWidget));
        QVERIFY(setupBanner->text().contains(QStringLiteral("Windows Hello")));

        // Clicking "Set up Windows Hello" signs ONCE (never double-prompting) and enrolls the key.
        setupAction->trigger();
        QTRY_VERIFY(hello->hasKey(dbUuid));
        QCOMPARE(signCalls, 1);
        QVERIFY(!setupBanner->isVisibleTo(&dbWidget));

        // Locking returns to the unlock card in Hello-primary mode; hidden window must not auto-prompt.
        QVERIFY(dbWidget.lock());
        QTest::qWait(120);
        QCOMPARE(consentCalls, 0);

        // Hello is the primary action: the main button runs Hello, password and "More ways to unlock"
        // wait behind "Use password instead", in both LTR and RTL.
        auto* usePassword = widget->findChild<QPushButton*>(QStringLiteral("qaflUnlockUsePassword"));
        QVERIFY(usePassword);
        QVERIFY(!widget->isOnQuickUnlockScreen());
        QTRY_VERIFY(usePassword->isVisibleTo(widget));
        QVERIFY(!edit->isVisibleTo(widget));
        QVERIFY(!moreLink->isVisibleTo(widget));
        QVERIFY(!helloBtn->isVisibleTo(widget));
        QVERIFY(unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        widget->setLayoutDirection(Qt::RightToLeft);
        QApplication::processEvents();
        QVERIFY(unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        QVERIFY(usePassword->isVisibleTo(widget));
        widget->setLayoutDirection(Qt::LeftToRight);

        // Cancelling Hello: ZERO error banner, key stays intact, and the password field +
        // "More ways to unlock" + inline Hello button return.
        consentOutcome = QuickUnlockInterface::Outcome::UserCanceled;
        QSignalSpy opSpy(widget, &DatabaseOpenWidget::openOperationFinished);
        unlockBtn->click();
        QTRY_COMPARE(opSpy.count(), 1);
        QCOMPARE(consentCalls, 1);
        QVERIFY(msgWidget->isHidden());
        QVERIFY(hello->hasKey(dbUuid));
        QTRY_VERIFY(edit->isVisibleTo(widget));
        QVERIFY(moreLink->isVisibleTo(widget));
        QVERIFY(helloBtn->isVisibleTo(widget));
        QVERIFY(!helloBtn->toolTip().isEmpty());
        QVERIFY(!helloBtn->accessibleName().isEmpty());
        QVERIFY(!unlockBtn->text().contains(QStringLiteral("Windows Hello")));

        // Typing master password after cancel opens the vault WITHOUT re-prompting or re-offering setup!
        edit->setText(QStringLiteral("qafl-hello-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QCOMPARE(consentCalls, 1);
        QCOMPARE(signCalls, 1);
        QVERIFY(!setupBanner->isVisibleTo(&dbWidget));

        // Locking again returns to Hello-primary; consent success unlocks via Hello only (no password!).
        QVERIFY(dbWidget.lock());
        consentOutcome = QuickUnlockInterface::Outcome::Success;
        QTRY_VERIFY(unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QCOMPARE(consentCalls, 2);
        QCOMPARE(signCalls, 2);
        QVERIFY(!setupBanner->isVisibleTo(&dbWidget));

        // After Balanced 24h expiry: inline button hides and calm refresh hint appears.
        QVERIFY(dbWidget.lock());
        now += 25 * 3600;
        widget->load(vaultPath);
        QVERIFY(!helloBtn->isVisibleTo(widget));
        QVERIFY(edit->isVisibleTo(widget));
        QVERIFY(!unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        QVERIFY(helloHint->isVisibleTo(widget));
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
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });

        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        hello->setStorageDirForTesting(dir.filePath(QStringLiteral("hello-store")));
        hello->setAvailabilityProviderForTesting([] { return true; });
        hello->setSessionProviderForTesting([&session] { return session; });
        hello->setClockProviderForTesting([&now] { return now; });
        hello->setSignerForTesting(makeDeterministicSigner());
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
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });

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

    void wrongSignatureFailsCleanlyAndWipesBlob()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto session = makeSession(0xa001, 133800000000000011ULL, QByteArrayLiteral("S-1-5-5-0-a001"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("WRONG_SIG_SHOULD_NOT_DECRYPT_1234");

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuid, secretKey));
        const QString blobPath = hello.sealedFilePathForTesting(dbUuid);
        QVERIFY(QFileInfo::exists(blobPath));

        // Swap to a signer that produces a different signature: decryption must fail cleanly.
        hello.setSignerForTesting(makeWrongSigner());
        QByteArray recovered;
        QVERIFY(!hello.getKey(dbUuid, recovered));
        QVERIFY(recovered.isEmpty());
        // GCM failure wipes the blob: it can never decrypt with this signer again.
        QVERIFY(!QFileInfo::exists(blobPath));

        // Re-enroll with the correct signer works.
        hello.setSignerForTesting(makeDeterministicSigner());
        QVERIFY(hello.setKey(dbUuid, secretKey));
        QVERIFY(hello.getKey(dbUuid, recovered));
        QCOMPARE(recovered, secretKey);
    }

    void tamperedBlobChallengeNonceCiphertextFailCleanly()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto session = makeSession(0xa002, 133800000000000012ULL, QByteArrayLiteral("S-1-5-5-0-a002"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("TAMPER_CHALLENGE_NONCE_KEY_DATA");

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuid, secretKey));
        const QString blobPath = hello.sealedFilePathForTesting(dbUuid);
        QFile goodFile(blobPath);
        QVERIFY(goodFile.open(QIODevice::ReadOnly));
        const QByteArray good = goodFile.readAll();
        goodFile.close();
        QVERIFY(!good.isEmpty());

        // Layout offsets: magic(8) ver(4) epoch(8) tag(32) chalLen(4) chal(32) nonceLen(4) nonce(12) ctLen(4) ct
        constexpr qsizetype challengeOffset = 8 + 4 + 8 + 32 + 4;
        constexpr qsizetype nonceOffset = challengeOffset + 32 + 4;
        constexpr qsizetype ctLenOffset = nonceOffset + 12;
        constexpr qsizetype ctOffset = ctLenOffset + 4;

        const auto writeBlobAndTryDecrypt = [&](const QByteArray& bytes) -> bool {
            WindowsHello h;
            configureMockHello(h, dir.path(), &session, &now);
            const QString path = h.sealedFilePathForTesting(dbUuid);
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                return false;
            }
            const bool wrote = f.write(bytes) == bytes.size();
            f.close();
            if (!wrote) {
                return false;
            }
            QByteArray recovered;
            const bool ok = h.getKey(dbUuid, recovered);
            if (ok) {
                return recovered == secretKey;
            }
            return false;
        };

        // Tamper challenge -> signature differs -> GCM fails.
        {
            QByteArray tampered = good;
            tampered[challengeOffset + 3] = char(tampered[challengeOffset + 3] ^ char(0xFF));
            QVERIFY(!writeBlobAndTryDecrypt(tampered));
        }
        // Tamper nonce -> GCM fails.
        {
            QByteArray tampered = good;
            tampered[nonceOffset + 5] = char(tampered[nonceOffset + 5] ^ char(0x01));
            QVERIFY(!writeBlobAndTryDecrypt(tampered));
        }
        // Tamper ciphertext -> GCM fails.
        {
            QByteArray tampered = good;
            tampered[ctOffset + 2] = char(tampered[ctOffset + 2] ^ char(0x01));
            QVERIFY(!writeBlobAndTryDecrypt(tampered));
        }
        // Tamper the enroll time (still inside the policy window) -> header is GCM-authenticated -> fails.
        {
            constexpr qsizetype epochOffset = 8 + 4;
            QByteArray tampered = good;
            const qint64 epoch = qFromLittleEndian<qint64>(reinterpret_cast<const uchar*>(good.constData() + epochOffset));
            qToLittleEndian<qint64>(epoch - 60, reinterpret_cast<uchar*>(tampered.data() + epochOffset));
            QVERIFY(!writeBlobAndTryDecrypt(tampered));
        }
        // Untampered blob decrypts (control: tamper checks above are meaningful).
        {
            QVERIFY(writeBlobAndTryDecrypt(good));
        }
        // Untampered blob decrypts via a fresh instance too.
        {
            WindowsHello h;
            configureMockHello(h, dir.path(), &session, &now);
            QVERIFY(h.setKey(dbUuid, secretKey));
            QByteArray recovered;
            QVERIFY(h.getKey(dbUuid, recovered));
            QCOMPARE(recovered, secretKey);
        }
    }

    void blobFromAnotherDbUuidFails()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto session = makeSession(0xa003, 133800000000000013ULL, QByteArrayLiteral("S-1-5-5-0-a003"));
        qint64 now = 1770000000;
        const QUuid dbUuidA = QUuid::createUuid();
        const QUuid dbUuidB = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("CROSS_VAULT_BLOB_KEY_MATERIAL");

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuidA, secretKey));
        const QString pathA = hello.sealedFilePathForTesting(dbUuidA);
        const QString pathB = hello.sealedFilePathForTesting(dbUuidB);
        QFile src(pathA);
        QVERIFY(src.open(QIODevice::ReadOnly));
        const QByteArray bytes = src.readAll();
        src.close();
        QFile dst(pathB);
        QVERIFY(dst.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(dst.write(bytes), qint64(bytes.size()));
        dst.close();

        // Blob enrolled for A, presented for B: session tag + HKDF info + AAD all bind to uuid.
        QByteArray recovered;
        QVERIFY(!hello.getKey(dbUuidB, recovered));
        QVERIFY(recovered.isEmpty());
        // Original vault A still works.
        QVERIFY(hello.getKey(dbUuidA, recovered));
        QCOMPARE(recovered, secretKey);
    }

    void nonDeterministicSignerFailsCleanlyOnUnlockAndWipesBlob()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto session = makeSession(0xa004, 133800000000000014ULL, QByteArrayLiteral("S-1-5-5-0-a004"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("NON_DETERMINISTIC_SAFE_FALLBACK_KEY");

        int signCount = 0;
        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        hello.setSignerForTesting([&signCount, inner = makeNonDeterministicSigner()](const QByteArray& challenge) mutable {
            ++signCount;
            return inner(challenge);
        });
        // Enrollment signs ONCE (never double-prompting the user on Windows Hello).
        QVERIFY(hello.setKey(dbUuid, secretKey));
        QCOMPARE(signCount, 1);
        const QString blobPath = hello.sealedFilePathForTesting(dbUuid);
        QVERIFY(QFileInfo::exists(blobPath));

        // On unlock, a non-deterministic signer fails GCM cleanly, wipes the blob, and never crashes.
        QByteArray recovered;
        QVERIFY(!hello.getKey(dbUuid, recovered));
        QVERIFY(recovered.isEmpty());
        QVERIFY(!QFileInfo::exists(blobPath));
        QVERIFY(!hello.errorString().isEmpty());
    }

    void cancelingSignerOnUnlockLeavesKeyIntact()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto session = makeSession(0xa005, 133800000000000015ULL, QByteArrayLiteral("S-1-5-5-0-a005"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();
        const QByteArray secretKey = QByteArrayLiteral("CANCEL_SIGNER_KEY_INTACT_DATA");

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        QVERIFY(hello.setKey(dbUuid, secretKey));
        hello.setSignerForTesting(makeCancelingSigner());

        bool called = false;
        QuickUnlockInterface::Outcome outcome = QuickUnlockInterface::Outcome::Error;
        QByteArray recovered;
        QString err;
        hello.requestKeyAsync(
            dbUuid, 0, {}, [&](QuickUnlockInterface::Outcome o, const QByteArray& k, const QString& e) {
                called = true;
                outcome = o;
                recovered = k;
                err = e;
            });
        QVERIFY(called);
        QCOMPARE(outcome, QuickUnlockInterface::Outcome::UserCanceled);
        QVERIFY(err.isEmpty());
        QVERIFY(recovered.isEmpty());
        QVERIFY(hello.hasKey(dbUuid)); // Cancel must not wipe the blob.
    }

    void legacyFormatBlobIsDeletedAndRequiresPassword()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto session = makeSession(0xa006, 133800000000000016ULL, QByteArrayLiteral("S-1-5-5-0-a006"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();

        WindowsHello hello;
        configureMockHello(hello, dir.path(), &session, &now);
        const QString blobPath = hello.sealedFilePathForTesting(dbUuid);
        QDir().mkpath(dir.path());
        {
            QFile f(blobPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QByteArray legacy;
            legacy.append("QAFLWH01", 8);
            legacy.append(QByteArray(64, char(0xAB)));
            QCOMPARE(f.write(legacy), qint64(legacy.size()));
        }
        QVERIFY(QFileInfo::exists(blobPath));

        // hasKey triggers the legacy check (secure-delete). needsMasterPasswordRefresh
        // must be checked on a freshly written legacy blob, before hasKey wipes it.
        QVERIFY(hello.needsMasterPasswordRefresh(dbUuid));
        QVERIFY(!hello.hasKey(dbUuid));
        QVERIFY(!QFileInfo::exists(blobPath)); // secure-deleted on inspect

        QByteArray recovered;
        QVERIFY(!hello.getKey(dbUuid, recovered));
        QVERIFY(recovered.isEmpty());
        QVERIFY(!QFileInfo::exists(blobPath));

        // One normal password unlock re-enrolls automatically with the new format.
        const QByteArray secretKey = QByteArrayLiteral("REENROLLED_AFTER_LEGACY_WIPE");
        QVERIFY(hello.setKey(dbUuid, secretKey));
        QVERIFY(hello.hasKey(dbUuid));
        QVERIFY(hello.getKey(dbUuid, recovered));
        QCOMPARE(recovered, secretKey);
        QFile f(blobPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().startsWith(QByteArrayLiteral("QHW2HB02")));
    }

    void helloSetupCancelKeepsVaultOpen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("cancel-setup.kdbx"));

        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(10);
        QVERIFY(db->changeKdf(kdf));
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("cancel-setup-pass")));
        QVERIFY(db->setKey(key, false, false));
        const QUuid dbUuid = db->publicUuid();
        QString saveErr;
        QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));

        auto session = makeSession(0xb001, 133800000000000020ULL, QByteArrayLiteral("S-1-5-5-0-b001"));
        qint64 now = 1770000000;
        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
        configureMockHello(*hello, dir.filePath(QStringLiteral("hello-store")), &session, &now);
        hello->setSignerForTesting(makeCancelingSigner());

        DatabaseWidget dbWidget(vaultPath);
        auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
        QVERIFY(openWidget);
        dbWidget.switchToOpenDatabase();
        auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* unlockBtn = openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
        auto* setupBanner = dbWidget.findChild<MessageWidget*>(QStringLiteral("qaflHelloSetupBanner"));
        auto* setupAction = dbWidget.findChild<QAction*>(QStringLiteral("qaflHelloSetupAction"));
        QVERIFY(edit && unlockBtn && setupBanner && setupAction);

        edit->setText(QStringLiteral("cancel-setup-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QTRY_VERIFY(setupBanner->isVisibleTo(&dbWidget));

        // Cancelling Windows Hello during setup hides the banner cleanly and keeps the vault open.
        setupAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!dbWidget.isLocked());
        QVERIFY(!setupBanner->isVisibleTo(&dbWidget));
        QVERIFY(!hello->hasKey(dbUuid));
    }

    void failingAndThrowingBackendStillOpensVaultAndKeepsAppRunning()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("throwing-hello.kdbx"));

        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(10);
        QVERIFY(db->changeKdf(kdf));
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("survivor-pass")));
        QVERIFY(db->setKey(key, false, false));
        const QUuid dbUuid = db->publicUuid();
        QString saveErr;
        QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));

        // 1. Throwing signer inside WindowsHello must never escape or crash.
        {
            auto session = makeSession(0xb002, 133800000000000021ULL, QByteArrayLiteral("S-1-5-5-0-b002"));
            qint64 now = 1770000000;
            auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
            QVERIFY(hello);
            const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
            configureMockHello(*hello, dir.filePath(QStringLiteral("hello-throw")), &session, &now);
            hello->setSignerForTesting([](const QByteArray&) -> WindowsHello::SignResult {
                throw std::runtime_error("simulated WinRT sign exception");
            });

            QVERIFY(!hello->setKey(dbUuid, QByteArrayLiteral("SECRET")));
            QVERIFY(!hello->errorString().isEmpty());

            DatabaseWidget dbWidget(vaultPath);
            auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
            QVERIFY(openWidget);
            dbWidget.switchToOpenDatabase();
            auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
            auto* unlockBtn =
                openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
            auto* setupAction = dbWidget.findChild<QAction*>(QStringLiteral("qaflHelloSetupAction"));
            QVERIFY(edit && unlockBtn && setupAction);

            edit->setText(QStringLiteral("survivor-pass"));
            unlockBtn->click();
            QTRY_VERIFY(!dbWidget.isLocked());

            // Clicking setup when signer throws leaves vault open and shows fallback message.
            setupAction->trigger();
            QCoreApplication::processEvents();
            QVERIFY(!dbWidget.isLocked());
            QVERIFY(!hello->hasKey(dbUuid));
        }

        // 2. Custom injected QuickUnlockInterface whose enroll and unlock both throw.
        class ThrowingQuickUnlock final : public QuickUnlockInterface
        {
        public:
            bool pretendHasKey = false;
            bool isAvailable() const override { return true; }
            QString errorString() const override { return QStringLiteral("Simulated fatal failure"); }
            bool setKey(const QUuid&, const QByteArray&) override
            {
                throw std::runtime_error("setKey boom");
            }
            void setKeyAsync(const QUuid&, const QByteArray&, quintptr, SetKeyCallback) override
            {
                throw std::runtime_error("setKeyAsync boom");
            }
            bool getKey(const QUuid&, QByteArray&) override
            {
                throw std::runtime_error("getKey boom");
            }
            void requestKeyAsync(const QUuid&, quintptr, const QString&, RequestKeyCallback) override
            {
                throw std::runtime_error("requestKeyAsync boom");
            }
            bool hasKey(const QUuid&) const override { return pretendHasKey; }
            void reset(const QUuid&) override { throw std::runtime_error("reset(uuid) boom"); }
            void reset() override { throw std::runtime_error("reset() boom"); }
        };

        ThrowingQuickUnlock throwingBackend;
        setQuickUnlockForTesting(&throwingBackend);
        const auto restoreBackend = qScopeGuard([] { setQuickUnlockForTesting(nullptr); });

        // Password unlock opens vault even when setKeyAsync throws.
        DatabaseWidget dbWidget(vaultPath);
        auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
        QVERIFY(openWidget);
        dbWidget.switchToOpenDatabase();
        auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* unlockBtn =
            openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
        auto* setupAction = dbWidget.findChild<QAction*>(QStringLiteral("qaflHelloSetupAction"));
        auto* openMsg = openWidget->findChild<MessageWidget*>(QStringLiteral("messageWidget"));
        QVERIFY(edit && unlockBtn && setupAction && openMsg);

        edit->setText(QStringLiteral("survivor-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        setupAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!dbWidget.isLocked());

        // Unlocking when requestKeyAsync throws falls back to master password and still opens the vault.
        throwingBackend.pretendHasKey = true;
        QVERIFY(dbWidget.lock());
        QTRY_VERIFY(unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        QSignalSpy opSpy(openWidget, &DatabaseOpenWidget::openOperationFinished);
        unlockBtn->click();
        QTRY_COMPARE(opSpy.count(), 1);
        QVERIFY(dbWidget.isLocked());
        QVERIFY(!openMsg->isHidden());
        QVERIFY(openMsg->text().contains(QStringLiteral("master password"), Qt::CaseInsensitive));

        // Typing master password right after Hello threw opens the vault cleanly,
        // even while the failing backend still reports hasKey() == true.
        QTRY_VERIFY(edit->isVisibleTo(openWidget));
        edit->setText(QStringLiteral("survivor-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
    }

    void staleHelloKeyAfterPasswordChangeWipesAndFallsBack()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("rotated-pass.kdbx"));

        QUuid dbUuid;
        QByteArray oldKeyData;
        {
            auto db = QSharedPointer<Database>::create();
            auto kdf = QSharedPointer<AesKdf>::create();
            kdf->setRounds(10);
            QVERIFY(db->changeKdf(kdf));
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("old-password")));
            QVERIFY(db->setKey(key, false, false));
            dbUuid = db->publicUuid();
            oldKeyData = key->serialize();
            QString err;
            QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &err), qPrintable(err));

            // Simulate password change on another device (same public UUID, new password on disk).
            auto newKey = QSharedPointer<CompositeKey>::create();
            newKey->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("new-password")));
            QVERIFY(db->setKey(newKey, false, false));
            QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &err), qPrintable(err));
        }

        auto session = makeSession(0xb003, 133800000000000022ULL, QByteArrayLiteral("S-1-5-5-0-b003"));
        qint64 now = 1770000000;
        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
        configureMockHello(*hello, dir.filePath(QStringLiteral("hello-rotated")), &session, &now);
        QVERIFY(hello->setKey(dbUuid, oldKeyData));
        QVERIFY(hello->hasKey(dbUuid));

        DatabaseWidget dbWidget(vaultPath);
        auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
        QVERIFY(openWidget);
        dbWidget.switchToOpenDatabase();
        auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* unlockBtn =
            openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
        auto* openMsg = openWidget->findChild<MessageWidget*>(QStringLiteral("messageWidget"));
        QVERIFY(edit && unlockBtn && openMsg);

        // Hello returns the stale old key -> KDBX fails -> stale Hello key is wiped and user gets
        // a clear master-password fallback message instead of "Wrong password".
        QTRY_VERIFY(unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        QSignalSpy opSpy(openWidget, &DatabaseOpenWidget::openOperationFinished);
        unlockBtn->click();
        QTRY_COMPARE(opSpy.count(), 1);
        QVERIFY(dbWidget.isLocked());
        QVERIFY(!hello->hasKey(dbUuid));
        QVERIFY(!openMsg->isHidden());
        QVERIFY(openMsg->text().contains(QStringLiteral("master password"), Qt::CaseInsensitive));

        // Entering the new master password opens the vault cleanly.
        QTRY_VERIFY(edit->isVisibleTo(openWidget));
        edit->setText(QStringLiteral("new-password"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
    }

    void securitySettingsSyncsPresetAndCheckBox()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto session = makeSession(0xb004, 133800000000000023ULL, QByteArrayLiteral("S-1-5-5-0-b004"));
        qint64 now = 1770000000;
        const QUuid dbUuid = QUuid::createUuid();

        bool bioAvailable = false;
        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
        configureMockHello(*hello, dir.filePath(QStringLiteral("hello-settings")), &session, &now);
        hello->setAvailabilityProviderForTesting([&bioAvailable] { return bioAvailable; });

        config()->set(Config::Security_QuickUnlock, true);
        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        QCoreApplication::processEvents();

        auto* quickCheck = settings.findChild<QCheckBox*>(QStringLiteral("quickUnlockCheckBox"));
        auto* presetConvenient = settings.findChild<QToolButton*>(QStringLiteral("qaflUnlockPresetConvenient"));
        auto* presetBalanced = settings.findChild<QToolButton*>(QStringLiteral("qaflUnlockPresetBalanced"));
        auto* presetStrict = settings.findChild<QToolButton*>(QStringLiteral("qaflUnlockPresetStrict"));
        QVERIFY(quickCheck && presetConvenient && presetBalanced && presetStrict);

        // When Hello is unavailable: Strict is shown and the checkbox is unchecked & disabled,
        // without clobbering the persisted default on accepted()/saveSettings().
        QVERIFY(!quickCheck->isEnabled());
        QVERIFY(!quickCheck->isChecked());
        QVERIFY(presetStrict->isChecked());
        emit settings.accepted();
        QVERIFY(config()->get(Config::Security_QuickUnlock).toBool());

        // When Hello becomes available: Balanced is active, checkbox is enabled & checked, and
        // loadSettings() does NOT wipe an enrolled key.
        bioAvailable = true;
        QVERIFY(hello->setKey(dbUuid, QByteArrayLiteral("SETTINGS_PRESERVED_KEY")));
        settings.loadSettings();
        QCoreApplication::processEvents();
        QVERIFY(quickCheck->isEnabled());
        QVERIFY(quickCheck->isChecked());
        QVERIFY(presetBalanced->isChecked());
        QVERIFY(hello->hasKey(dbUuid));

        // Clicking the checkbox OFF switches to Strict and wipes stored keys.
        quickCheck->click();
        QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Strict);
        QVERIFY(!config()->get(Config::Security_QuickUnlock).toBool());
        QVERIFY(presetStrict->isChecked());
        QVERIFY(!hello->hasKey(dbUuid));

        // Clicking the checkbox ON restores Balanced and re-enables Quick Unlock.
        quickCheck->click();
        QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Balanced);
        QVERIFY(config()->get(Config::Security_QuickUnlock).toBool());
        QVERIFY(presetBalanced->isChecked());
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
