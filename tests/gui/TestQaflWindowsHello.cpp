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
#include "gui/DatabaseOpenDialog.h"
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
#include "quickunlock/WindowsHelloWinRt_p.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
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
#include <QThread>
#include <QToolButton>
#include <QtEndian>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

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
        hello.setAsyncSignerForTesting(false);
        hello.setStorageDirForTesting({});
        hello.setAvailabilityProviderForTesting({});
        hello.setSessionProviderForTesting({});
        hello.setClockProviderForTesting({});
        hello.setConsentProviderForTesting({});
        hello.setSignerForTesting({});
    }

    MessageWidget* findMainMessageWidget(DatabaseWidget& dbWidget, DatabaseOpenWidget* openWidget)
    {
        const auto widgets = dbWidget.findChildren<MessageWidget*>();
        for (MessageWidget* w : widgets) {
            if (!w || !w->objectName().isEmpty()) {
                continue;
            }
            if (openWidget && openWidget->isAncestorOf(w)) {
                continue;
            }
            return w;
        }
        return nullptr;
    }

    struct AsyncSignerGate
    {
        std::mutex mutex;
        std::condition_variable cv;
        int enteredCount = 0;
        bool release = false;

        bool waitForEntered(int expected = 1, int timeoutMs = 5000)
        {
            std::unique_lock<std::mutex> lock(mutex);
            return cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return enteredCount >= expected; });
        }

        void open()
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
                release = true;
            }
            cv.notify_all();
        }

        void waitUntilReleased()
        {
            std::unique_lock<std::mutex> lock(mutex);
            ++enteredCount;
            cv.notify_all();
            cv.wait_for(lock, std::chrono::seconds(10), [&] { return release; });
        }
    };

    // Minimal fake COM object + fake WinRT IAsyncOperation<FakeComResult*> for testing
    // ComPtr, ComAsyncCompletedHandler, waitForAsyncOpBlocking, and waitForAsyncOpComPtr.
    struct FakeComResult;
    struct FakeComResultVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(FakeComResult* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(FakeComResult* This);
        ULONG(STDMETHODCALLTYPE* Release)(FakeComResult* This);
    };
    struct FakeComResult
    {
        const FakeComResultVtbl* lpVtbl;
        std::atomic<ULONG> refCount{1};
        std::atomic<int>* liveCounter = nullptr;
        int value = 0;

        static HRESULT STDMETHODCALLTYPE qi(FakeComResult* self, REFIID riid, void** ppv)
        {
            if (!ppv) {
                return E_POINTER;
            }
            if (IsEqualGUID(riid, IID_IUnknown)) {
                *ppv = self;
                addRef(self);
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        static ULONG STDMETHODCALLTYPE addRef(FakeComResult* self)
        {
            return self->refCount.fetch_add(1, std::memory_order_relaxed) + 1;
        }
        static ULONG STDMETHODCALLTYPE release(FakeComResult* self)
        {
            const ULONG rem = self->refCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
            if (rem == 0) {
                if (self->liveCounter) {
                    self->liveCounter->fetch_sub(1, std::memory_order_acq_rel);
                }
                delete self;
            }
            return rem;
        }
        static const FakeComResultVtbl& vtbl()
        {
            static const FakeComResultVtbl v{&qi, &addRef, &release};
            return v;
        }
        FakeComResult(std::atomic<int>* counter, int val)
            : lpVtbl(&vtbl())
            , liveCounter(counter)
            , value(val)
        {
            if (liveCounter) {
                liveCounter->fetch_add(1, std::memory_order_acq_rel);
            }
        }
    };

    struct FakeAsyncOp
    {
        QaflWinRtAbi::IAsyncOp<FakeComResult*> opIface;
        QaflWinRtAbi::IAsyncInfoC infoIface;
        std::atomic<ULONG> refCount{1};
        std::atomic<int>* liveOpCounter = nullptr;
        std::atomic<int>* liveResultCounter = nullptr;
        std::atomic<int> cancelCount{0};
        std::mutex mutex;
        QaflWinRtAbi::IAsyncOpCompletedHandler<FakeComResult*>* handler = nullptr;
        bool syncCompleteInPut = false;
        AsyncStatus completeStatus = AsyncStatus::Completed;
        HRESULT errorCode = S_OK;
        HRESULT putHr = S_OK;
        int resultValue = 42;

        static FakeAsyncOp* fromOp(QaflWinRtAbi::IAsyncOp<FakeComResult*>* p)
        {
            return reinterpret_cast<FakeAsyncOp*>(reinterpret_cast<char*>(p) - offsetof(FakeAsyncOp, opIface));
        }
        static FakeAsyncOp* fromInfo(QaflWinRtAbi::IAsyncInfoC* p)
        {
            return reinterpret_cast<FakeAsyncOp*>(reinterpret_cast<char*>(p) - offsetof(FakeAsyncOp, infoIface));
        }

        ULONG addRefImpl()
        {
            return refCount.fetch_add(1, std::memory_order_relaxed) + 1;
        }
        ULONG releaseImpl()
        {
            const ULONG rem = refCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
            if (rem == 0) {
                QaflWinRtAbi::IAsyncOpCompletedHandler<FakeComResult*>* h = nullptr;
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    h = handler;
                    handler = nullptr;
                }
                if (h) {
                    h->Release();
                }
                if (liveOpCounter) {
                    liveOpCounter->fetch_sub(1, std::memory_order_acq_rel);
                }
                delete this;
            }
            return rem;
        }
        HRESULT qiImpl(REFIID riid, void** ppv)
        {
            if (!ppv) {
                return E_POINTER;
            }
            if (IsEqualGUID(riid, IID_IUnknown)) {
                *ppv = &opIface;
                addRefImpl();
                return S_OK;
            }
            if (IsEqualGUID(riid, QaflWinRtAbi::kIidAsyncInfo)) {
                *ppv = &infoIface;
                addRefImpl();
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }

        void fireCompleted(AsyncStatus status)
        {
            QaflWinRtAbi::IAsyncOpCompletedHandler<FakeComResult*>* h = nullptr;
            {
                std::lock_guard<std::mutex> lock(mutex);
                h = handler;
                handler = nullptr;
            }
            if (h) {
                h->Invoke(&opIface, status);
                h->Release();
            }
        }

        static HRESULT STDMETHODCALLTYPE opQI(QaflWinRtAbi::IAsyncOp<FakeComResult*>* p, REFIID r, void** ppv)
        {
            return fromOp(p)->qiImpl(r, ppv);
        }
        static ULONG STDMETHODCALLTYPE opAddRef(QaflWinRtAbi::IAsyncOp<FakeComResult*>* p)
        {
            return fromOp(p)->addRefImpl();
        }
        static ULONG STDMETHODCALLTYPE opRelease(QaflWinRtAbi::IAsyncOp<FakeComResult*>* p)
        {
            return fromOp(p)->releaseImpl();
        }
        static HRESULT STDMETHODCALLTYPE opPutCompleted(
            QaflWinRtAbi::IAsyncOp<FakeComResult*>* p, QaflWinRtAbi::IAsyncOpCompletedHandler<FakeComResult*>* h)
        {
            auto* self = fromOp(p);
            if (FAILED(self->putHr)) {
                return self->putHr;
            }
            if (h) {
                h->AddRef();
            }
            {
                std::lock_guard<std::mutex> lock(self->mutex);
                if (self->handler) {
                    self->handler->Release();
                }
                self->handler = h;
            }
            if (self->syncCompleteInPut) {
                self->fireCompleted(self->completeStatus);
            }
            return S_OK;
        }
        static HRESULT STDMETHODCALLTYPE opGetCompleted(
            QaflWinRtAbi::IAsyncOp<FakeComResult*>* p, QaflWinRtAbi::IAsyncOpCompletedHandler<FakeComResult*>** out)
        {
            auto* self = fromOp(p);
            std::lock_guard<std::mutex> lock(self->mutex);
            if (self->handler) {
                self->handler->AddRef();
            }
            *out = self->handler;
            return S_OK;
        }
        static HRESULT STDMETHODCALLTYPE opGetResults(QaflWinRtAbi::IAsyncOp<FakeComResult*>* p, FakeComResult** out)
        {
            auto* self = fromOp(p);
            *out = new FakeComResult(self->liveResultCounter, self->resultValue);
            return S_OK;
        }

        static HRESULT STDMETHODCALLTYPE infoQI(QaflWinRtAbi::IAsyncInfoC* p, REFIID r, void** ppv)
        {
            return fromInfo(p)->qiImpl(r, ppv);
        }
        static ULONG STDMETHODCALLTYPE infoAddRef(QaflWinRtAbi::IAsyncInfoC* p)
        {
            return fromInfo(p)->addRefImpl();
        }
        static ULONG STDMETHODCALLTYPE infoRelease(QaflWinRtAbi::IAsyncInfoC* p)
        {
            return fromInfo(p)->releaseImpl();
        }
        static HRESULT STDMETHODCALLTYPE infoGetErrorCode(QaflWinRtAbi::IAsyncInfoC* p, HRESULT* out)
        {
            *out = fromInfo(p)->errorCode;
            return S_OK;
        }
        static HRESULT STDMETHODCALLTYPE infoCancel(QaflWinRtAbi::IAsyncInfoC* p)
        {
            fromInfo(p)->cancelCount.fetch_add(1, std::memory_order_acq_rel);
            return S_OK;
        }

        static const QaflWinRtAbi::IAsyncOpVtbl<FakeComResult*>& opVtbl()
        {
            static const QaflWinRtAbi::IAsyncOpVtbl<FakeComResult*> v{
                &opQI, &opAddRef, &opRelease, nullptr, nullptr, nullptr, &opPutCompleted, &opGetCompleted, &opGetResults};
            return v;
        }
        static const QaflWinRtAbi::IAsyncInfoCVtbl& infoVtbl()
        {
            static const QaflWinRtAbi::IAsyncInfoCVtbl v{
                &infoQI, &infoAddRef, &infoRelease, nullptr, nullptr, nullptr, nullptr, nullptr, &infoGetErrorCode,
                &infoCancel, nullptr};
            return v;
        }

        FakeAsyncOp(std::atomic<int>* opCounter, std::atomic<int>* resCounter)
            : opIface{&opVtbl()}
            , infoIface{&infoVtbl()}
            , liveOpCounter(opCounter)
            , liveResultCounter(resCounter)
        {
            if (liveOpCounter) {
                liveOpCounter->fetch_add(1, std::memory_order_acq_rel);
            }
        }
    };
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

        // Attacker edits ONLY the stored master-unlock epoch (offset 12..19) to forge a fresh
        // timestamp. Because masterUnlockEpoch is bound into the AES-GCM associated data, forging
        // the outer epoch alone must fail GCM authentication and wipe the tampered blob.
        {
            QFile f(blobPath);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.seek(12));
            char forged[8];
            qToLittleEndian<qint64>(now - 10, reinterpret_cast<uchar*>(forged));
            QCOMPARE(f.write(forged, sizeof(forged)), qint64(sizeof(forged)));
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

        // Production order: DatabaseOpenWidget::refreshQuickUnlockUi() calls hasKey() FIRST
        // (which secure-deletes the legacy blob), and THEN calls needsMasterPasswordRefresh().
        // The refresh hint must still report true after hasKey() wiped the legacy file.
        QVERIFY(!hello.hasKey(dbUuid));
        QVERIFY(!QFileInfo::exists(blobPath)); // secure-deleted on inspect
        QVERIFY(hello.needsMasterPasswordRefresh(dbUuid));

        QByteArray recovered;
        QVERIFY(!hello.getKey(dbUuid, recovered));
        QVERIFY(recovered.isEmpty());
        QVERIFY(!QFileInfo::exists(blobPath));

        // Verify DatabaseOpenWidget actually displays the refresh hint when loading a vault
        // with a legacy QAFLWH01 blob on disk.
        {
            const QString vaultPath = dir.filePath(QStringLiteral("legacy-ui-vault.kdbx"));
            auto db = QSharedPointer<Database>::create();
            auto kdf = QSharedPointer<AesKdf>::create();
            kdf->setRounds(10);
            QVERIFY(db->changeKdf(kdf));
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("legacy-ui-pass")));
            QVERIFY(db->setKey(key, false, false));
            const QUuid uiUuid = db->publicUuid();
            QString saveErr;
            QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));

            auto* globalHello = dynamic_cast<WindowsHello*>(getQuickUnlock());
            QVERIFY(globalHello);
            const auto cleanup = qScopeGuard([globalHello] { clearMockHello(*globalHello); });
            configureMockHello(*globalHello, dir.filePath(QStringLiteral("legacy-ui-store")), &session, &now);
            const QString uiBlobPath = globalHello->sealedFilePathForTesting(uiUuid);
            QDir().mkpath(QFileInfo(uiBlobPath).absolutePath());
            {
                QFile f(uiBlobPath);
                QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
                QByteArray legacy;
                legacy.append("QAFLWH01", 8);
                legacy.append(QByteArray(64, char(0xCD)));
                QCOMPARE(f.write(legacy), qint64(legacy.size()));
            }

            DatabaseOpenWidget openWidget;
            openWidget.load(vaultPath);
            auto* helloBtn = openWidget.findChild<QToolButton*>(QStringLiteral("qaflUnlockHelloButton"));
            auto* helloHint = openWidget.findChild<QLabel*>(QStringLiteral("qaflUnlockHelloHint"));
            QVERIFY(helloBtn && helloHint);
            QVERIFY(!helloBtn->isVisibleTo(&openWidget));
            QVERIFY(helloHint->isVisibleTo(&openWidget));
            QVERIFY(helloHint->text().contains(QStringLiteral("master password"), Qt::CaseInsensitive));
            QVERIFY(!QFileInfo::exists(uiBlobPath));
        }

        // One normal password unlock re-enrolls cleanly with the new format and clears the hint.
        const QByteArray secretKey = QByteArrayLiteral("REENROLLED_AFTER_LEGACY_WIPE");
        QVERIFY(hello.setKey(dbUuid, secretKey));
        QVERIFY(hello.hasKey(dbUuid));
        QVERIFY(!hello.needsMasterPasswordRefresh(dbUuid));
        QVERIFY(hello.getKey(dbUuid, recovered));
        QCOMPARE(recovered, secretKey);
        QFile f(blobPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().startsWith(QByteArrayLiteral("QHW2HB02")));

        // Verify reset() also clears a pending legacy-refresh state.
        {
            const QUuid resetUuid = QUuid::createUuid();
            const QString resetBlob = hello.sealedFilePathForTesting(resetUuid);
            QFile rf(resetBlob);
            QVERIFY(rf.open(QIODevice::WriteOnly | QIODevice::Truncate));
            rf.write(QByteArrayLiteral("QAFLWH01") + QByteArray(32, char(0xEF)));
            rf.close();
            QVERIFY(!hello.hasKey(resetUuid));
            QVERIFY(hello.needsMasterPasswordRefresh(resetUuid));
            hello.reset(resetUuid);
            QVERIFY(!hello.needsMasterPasswordRefresh(resetUuid));
        }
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

            // Clicking setup when signer throws leaves vault open, hides setup banner, and shows fallback message.
            auto* setupBanner = dbWidget.findChild<MessageWidget*>(QStringLiteral("qaflHelloSetupBanner"));
            auto* mainMsg = findMainMessageWidget(dbWidget, openWidget);
            QVERIFY(setupBanner && mainMsg);
            setupAction->trigger();
            QCoreApplication::processEvents();
            QVERIFY(!dbWidget.isLocked());
            QVERIFY(!hello->hasKey(dbUuid));
            QVERIFY(!setupBanner->isVisibleTo(&dbWidget));
            QVERIFY(mainMsg->isVisibleTo(&dbWidget));
            QVERIFY(mainMsg->text().contains(QStringLiteral("master password"), Qt::CaseInsensitive));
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

        auto* setupBanner2 = dbWidget.findChild<MessageWidget*>(QStringLiteral("qaflHelloSetupBanner"));
        auto* mainMsg2 = findMainMessageWidget(dbWidget, openWidget);
        QVERIFY(setupBanner2 && mainMsg2);
        edit->setText(QStringLiteral("survivor-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        setupAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!dbWidget.isLocked());
        QVERIFY(!setupBanner2->isVisibleTo(&dbWidget));
        QVERIFY(mainMsg2->isVisibleTo(&dbWidget));
        QVERIFY(mainMsg2->text().contains(QStringLiteral("master password"), Qt::CaseInsensitive));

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

        // Clicking preset segment buttons directly keeps UnlockPreset, Security_QuickUnlock,
        // the checkbox, and stored keys in sync.
        QVERIFY(hello->setKey(dbUuid, QByteArrayLiteral("SEGMENT_TEST_KEY")));
        QVERIFY(hello->hasKey(dbUuid));

        presetStrict->click();
        QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Strict);
        QVERIFY(!config()->get(Config::Security_QuickUnlock).toBool());
        QVERIFY(!quickCheck->isChecked());
        QVERIFY(presetStrict->isChecked());
        QVERIFY(!hello->hasKey(dbUuid));

        presetConvenient->click();
        QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Convenient);
        QVERIFY(config()->get(Config::Security_QuickUnlock).toBool());
        QVERIFY(quickCheck->isChecked());
        QVERIFY(presetConvenient->isChecked());

        presetBalanced->click();
        QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Balanced);
        QVERIFY(config()->get(Config::Security_QuickUnlock).toBool());
        QVERIFY(quickCheck->isChecked());
        QVERIFY(presetBalanced->isChecked());
    }

    void cleanKdbx4RemainsUnmodifiedOnCancelledOrFailedHelloSetup()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("clean-kdbx4-setup.kdbx"));

        // Create a KDBX 4 vault WITHOUT KPXC_PUBLIC_UUID.
        {
            auto seed = QSharedPointer<Database>::create();
            auto kdf = QSharedPointer<AesKdf>::create();
            kdf->setRounds(1);
            QVERIFY(seed->changeKdf(kdf));
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("clean-kdbx4-pass")));
            QVERIFY(seed->setKey(key, false, false));
            QString saveErr;
            QVERIFY2(seed->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));
            QVERIFY(!seed->publicCustomData().contains(QStringLiteral("KPXC_PUBLIC_UUID")));
        }

        auto session = makeSession(0xc001, 133800000000000030ULL, QByteArrayLiteral("S-1-5-5-0-c001"));
        qint64 now = 1770000000;
        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] {
            clearMockHello(*hello);
            config()->set(Config::AutoSaveOnExit, true);
        });
        configureMockHello(*hello, dir.filePath(QStringLiteral("hello-clean")), &session, &now);
        config()->set(Config::AutoSaveOnExit, false);

        DatabaseWidget dbWidget(vaultPath);
        auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
        auto* setupBanner = dbWidget.findChild<MessageWidget*>(QStringLiteral("qaflHelloSetupBanner"));
        auto* setupAction = dbWidget.findChild<QAction*>(QStringLiteral("qaflHelloSetupAction"));
        QVERIFY(openWidget && setupBanner && setupAction);
        auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* unlockBtn =
            openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
        QVERIFY(edit && unlockBtn);

        // 1. Cancel setup -> vault stays clean and KPXC_PUBLIC_UUID is NOT inserted.
        hello->setSignerForTesting(makeCancelingSigner());
        dbWidget.switchToOpenDatabase();
        edit->setText(QStringLiteral("clean-kdbx4-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QTRY_VERIFY(setupBanner->isVisibleTo(&dbWidget));
        QVERIFY(!dbWidget.database()->isModified());

        setupAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!dbWidget.database()->isModified());
        QVERIFY(!dbWidget.database()->publicCustomData().contains(QStringLiteral("KPXC_PUBLIC_UUID")));
        // Lock succeeds without popping a "Save changes?" modal because the vault is still clean.
        QVERIFY(dbWidget.lock());
        QVERIFY(dbWidget.isLocked());

        // 2. Failing setup -> vault STILL stays clean and KPXC_PUBLIC_UUID is NOT inserted.
        hello->setSignerForTesting([](const QByteArray&) {
            WindowsHello::SignResult r;
            r.ok = false;
            r.error = QStringLiteral("Simulated Hello error");
            return r;
        });
        edit->setText(QStringLiteral("clean-kdbx4-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QTRY_VERIFY(setupBanner->isVisibleTo(&dbWidget));
        setupAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!dbWidget.database()->isModified());
        QVERIFY(!dbWidget.database()->publicCustomData().contains(QStringLiteral("KPXC_PUBLIC_UUID")));
        QVERIFY(dbWidget.lock());

        // 3. Succeeding setup -> inserts KPXC_PUBLIC_UUID, marks modified, and stores sealed key.
        hello->setSignerForTesting(makeDeterministicSigner());
        edit->setText(QStringLiteral("clean-kdbx4-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QTRY_VERIFY(setupBanner->isVisibleTo(&dbWidget));
        setupAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(dbWidget.database()->isModified());
        QVERIFY(dbWidget.database()->publicCustomData().contains(QStringLiteral("KPXC_PUBLIC_UUID")));
        const QUuid persistedUuid = DatabaseOpenWidget::existingPublicUuid(dbWidget.database().data());
        QVERIFY(!persistedUuid.isNull());
        QVERIFY(hello->hasKey(persistedUuid));
    }

    void lockOnVisibleWindowSuppressesAutoPromptAndUsePasswordWorks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("visible-lock-vault.kdbx"));

        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(10);
        QVERIFY(db->changeKdf(kdf));
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("visible-lock-pass")));
        QVERIFY(db->setKey(key, false, false));
        const QUuid dbUuid = db->publicUuid();
        QString saveErr;
        QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));

        auto session = makeSession(0xc002, 133800000000000031ULL, QByteArrayLiteral("S-1-5-5-0-c002"));
        qint64 now = 1770000000;
        int signCalls = 0;

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
        configureMockHello(*hello, dir.filePath(QStringLiteral("hello-visible-lock")), &session, &now);
        hello->setSignerForTesting([&signCalls](const QByteArray& challenge) {
            ++signCalls;
            return deterministicFakeSign(challenge);
        });
        QVERIFY(hello->setKey(dbUuid, key->serialize()));
        signCalls = 0;

        DatabaseWidget dbWidget(vaultPath);
        auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
        QVERIFY(openWidget);
        auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* unlockBtn =
            openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
        auto* usePassword = openWidget->findChild<QPushButton*>(QStringLiteral("qaflUnlockUsePassword"));
        auto* moreLink = openWidget->findChild<QPushButton*>(QStringLiteral("qaflUnlockMore"));
        QVERIFY(edit && unlockBtn && usePassword && moreLink);

        // Unlock first so we can lock while the window is shown and active.
        dbWidget.performUnlockDatabase(QStringLiteral("visible-lock-pass"));
        QVERIFY(!dbWidget.isLocked());
        dbWidget.show();
        dbWidget.activateWindow();
        QApplication::processEvents();

        // Locking on a visible active window must NOT auto-prompt Windows Hello after 80ms!
        QVERIFY(dbWidget.lock());
        QVERIFY(dbWidget.isLocked());
        QTest::qWait(160);
        QCOMPARE(signCalls, 0);
        QVERIFY(dbWidget.isLocked());
        QTRY_VERIFY(usePassword->isVisibleTo(openWidget));
        QVERIFY(!edit->isVisibleTo(openWidget));
        QVERIFY(unlockBtn->text().contains(QStringLiteral("Windows Hello")));

        // Clicking "Use password instead" directly from Hello-primary mode reveals the password
        // field and unlocks without invoking Windows Hello.
        usePassword->click();
        QApplication::processEvents();
        QVERIFY(edit->isVisibleTo(openWidget));
        QVERIFY(moreLink->isVisibleTo(openWidget));
        QVERIFY(!usePassword->isVisibleTo(openWidget));
        QVERIFY(!unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        edit->setText(QStringLiteral("visible-lock-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QCOMPARE(signCalls, 0);

        // Locking again lands calmly on Hello-primary; manual click unlocks via Windows Hello.
        QVERIFY(dbWidget.lock());
        QTest::qWait(160);
        QCOMPARE(signCalls, 0);
        QTRY_VERIFY(unlockBtn->text().contains(QStringLiteral("Windows Hello")));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QCOMPARE(signCalls, 1);

        // Verify leaving & returning to the locked window re-arms auto-prompt when active.
        QVERIFY(dbWidget.lock());
        QTest::qWait(120);
        QCOMPARE(signCalls, 1);
        QEvent deactivateEvt(QEvent::WindowDeactivate);
        QApplication::sendEvent(openWidget, &deactivateEvt);
        if (dbWidget.isActiveWindow()) {
            QEvent activateEvt(QEvent::WindowActivate);
            QApplication::sendEvent(openWidget, &activateEvt);
            QTRY_VERIFY(!dbWidget.isLocked());
            QCOMPARE(signCalls, 2);
        }
        dbWidget.hide();
    }

    void databaseOpenDialogPropagatesHelloSetupBanner()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("dialog-unlock-vault.kdbx"));

        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(10);
        QVERIFY(db->changeKdf(kdf));
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("dialog-unlock-pass")));
        QVERIFY(db->setKey(key, false, false));
        QString saveErr;
        QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));

        auto session = makeSession(0xc003, 133800000000000032ULL, QByteArrayLiteral("S-1-5-5-0-c003"));
        qint64 now = 1770000000;
        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
        configureMockHello(*hello, dir.filePath(QStringLiteral("hello-dialog")), &session, &now);

        DatabaseWidget dbWidget(vaultPath);
        QVERIFY(dbWidget.isLocked());
        auto* setupBanner = dbWidget.findChild<MessageWidget*>(QStringLiteral("qaflHelloSetupBanner"));
        QVERIFY(setupBanner);
        QVERIFY(!setupBanner->isVisibleTo(&dbWidget));

        DatabaseOpenDialog openDialog;
        openDialog.addDatabaseTab(&dbWidget);
        openDialog.setActiveDatabaseTab(&dbWidget);
        auto* dialogOpenWidget = openDialog.findChild<DatabaseOpenWidget*>();
        QVERIFY(dialogOpenWidget);
        auto* edit = dialogOpenWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* unlockBtn =
            dialogOpenWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
        QVERIFY(edit && unlockBtn);

        edit->setText(QStringLiteral("dialog-unlock-pass"));
        unlockBtn->click();
        QTRY_VERIFY(!dbWidget.isLocked());
        QTRY_VERIFY(setupBanner->isVisibleTo(&dbWidget));
        QVERIFY(setupBanner->text().contains(QStringLiteral("Windows Hello")));
    }

    void asyncWorkerPipelineRacesAndLifecycle()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("async-race-vault.kdbx"));

        QUuid vaultUuid;
        QByteArray vaultKeyBytes;
        {
            auto db = QSharedPointer<Database>::create();
            auto kdf = QSharedPointer<AesKdf>::create();
            kdf->setRounds(10);
            QVERIFY(db->changeKdf(kdf));
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("async-race-pass")));
            QVERIFY(db->setKey(key, false, false));
            vaultUuid = db->publicUuid();
            vaultKeyBytes = key->serialize();
            QString saveErr;
            QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &saveErr), qPrintable(saveErr));
        }

        auto session = makeSession(0xd001, 133800000000000040ULL, QByteArrayLiteral("S-1-5-5-0-d001"));
        qint64 now = 1770000000;

        // (a) Async worker round-trip: signer runs off GUI thread, callback delivers on GUI thread.
        {
            WindowsHello hello;
            configureMockHello(hello, dir.filePath(QStringLiteral("async-rt")), &session, &now);
            hello.setAsyncSignerForTesting(true);
            QThread* guiThread = QCoreApplication::instance()->thread();
            std::atomic<bool> signerOffGui{false};
            hello.setSignerForTesting([guiThread, &signerOffGui](const QByteArray& challenge) {
                signerOffGui.store(QThread::currentThread() != guiThread, std::memory_order_release);
                return deterministicFakeSign(challenge);
            });

            bool setDone = false;
            QuickUnlockInterface::Outcome setOutcome = QuickUnlockInterface::Outcome::Error;
            bool setCallbackOnGui = false;
            hello.setKeyAsync(vaultUuid, vaultKeyBytes, 0, [&](QuickUnlockInterface::Outcome o, const QString&) {
                setCallbackOnGui = (QThread::currentThread() == guiThread);
                setOutcome = o;
                setDone = true;
            });
            QTRY_VERIFY(setDone);
            QVERIFY(signerOffGui.load(std::memory_order_acquire));
            QVERIFY(setCallbackOnGui);
            QCOMPARE(setOutcome, QuickUnlockInterface::Outcome::Success);
            QVERIFY(hello.hasKey(vaultUuid));

            signerOffGui.store(false, std::memory_order_release);
            bool getDone = false;
            QuickUnlockInterface::Outcome getOutcome = QuickUnlockInterface::Outcome::Error;
            QByteArray recovered;
            bool getCallbackOnGui = false;
            hello.requestKeyAsync(vaultUuid,
                                  0,
                                  {},
                                  [&](QuickUnlockInterface::Outcome o, const QByteArray& k, const QString&) {
                                      getCallbackOnGui = (QThread::currentThread() == guiThread);
                                      getOutcome = o;
                                      recovered = k;
                                      getDone = true;
                                  });
            QTRY_VERIFY(getDone);
            QVERIFY(signerOffGui.load(std::memory_order_acquire));
            QVERIFY(getCallbackOnGui);
            QCOMPARE(getOutcome, QuickUnlockInterface::Outcome::Success);
            QCOMPARE(recovered, vaultKeyBytes);
        }

        // (b) Destroying WindowsHello mid-flight drops delivery cleanly without UAF or disk write.
        {
            const QUuid ephemeralUuid = QUuid::createUuid();
            const QString storeDir = dir.filePath(QStringLiteral("async-destroy-hello"));
            auto gate = std::make_shared<AsyncSignerGate>();
            auto callbackInvoked = std::make_shared<std::atomic<bool>>(false);
            QString blobPath;

            {
                auto hello = std::make_unique<WindowsHello>();
                configureMockHello(*hello, storeDir, &session, &now);
                hello->setAsyncSignerForTesting(true);
                blobPath = hello->sealedFilePathForTesting(ephemeralUuid);
                hello->setSignerForTesting([gate](const QByteArray& challenge) {
                    gate->waitUntilReleased();
                    return deterministicFakeSign(challenge);
                });
                hello->setKeyAsync(ephemeralUuid,
                                   vaultKeyBytes,
                                   0,
                                   [callbackInvoked](QuickUnlockInterface::Outcome, const QString&) {
                                       callbackInvoked->store(true, std::memory_order_release);
                                   });
                QVERIFY(gate->waitForEntered());
                // Destroy WindowsHello while worker is still inside signer!
                hello.reset();
            }
            gate->open();
            QTest::qWait(80);
            QVERIFY(!callbackInvoked->load(std::memory_order_acquire));
            QVERIFY(!QFileInfo::exists(blobPath));
        }

        // (c) Destroying DatabaseWidget mid-enrollment leaves no blob and never crashes.
        {
            auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
            QVERIFY(hello);
            const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
            configureMockHello(*hello, dir.filePath(QStringLiteral("async-destroy-widget")), &session, &now);
            hello->setAsyncSignerForTesting(true);
            auto gate = std::make_shared<AsyncSignerGate>();
            hello->setSignerForTesting([gate](const QByteArray& challenge) {
                gate->waitUntilReleased();
                return deterministicFakeSign(challenge);
            });

            auto dbWidget = std::make_unique<DatabaseWidget>(vaultPath);
            auto* openWidget = dbWidget->findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
            auto* setupAction = dbWidget->findChild<QAction*>(QStringLiteral("qaflHelloSetupAction"));
            QVERIFY(openWidget && setupAction);
            auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
            auto* unlockBtn =
                openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
            dbWidget->switchToOpenDatabase();
            edit->setText(QStringLiteral("async-race-pass"));
            unlockBtn->click();
            QTRY_VERIFY(!dbWidget->isLocked());

            setupAction->trigger();
            QVERIFY(gate->waitForEntered());
            dbWidget.reset(); // Destroy widget while Hello worker is in flight.
            gate->open();
            QTest::qWait(80);
            QVERIFY(!hello->hasKey(vaultUuid));
            QVERIFY(!QFileInfo::exists(hello->sealedFilePathForTesting(vaultUuid)));
        }

        // (d) Locking vault mid-enrollment + double-clicking setup while in flight.
        {
            auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
            QVERIFY(hello);
            const auto cleanup = qScopeGuard([hello] { clearMockHello(*hello); });
            configureMockHello(*hello, dir.filePath(QStringLiteral("async-lock-mid-enroll")), &session, &now);
            hello->setAsyncSignerForTesting(true);
            auto gate = std::make_shared<AsyncSignerGate>();
            std::atomic<int> signCalls{0};
            hello->setSignerForTesting([gate, &signCalls](const QByteArray& challenge) {
                signCalls.fetch_add(1, std::memory_order_acq_rel);
                gate->waitUntilReleased();
                return deterministicFakeSign(challenge);
            });

            DatabaseWidget dbWidget(vaultPath);
            auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
            auto* setupAction = dbWidget.findChild<QAction*>(QStringLiteral("qaflHelloSetupAction"));
            QVERIFY(openWidget && setupAction);
            auto* edit = openWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
            auto* unlockBtn =
                openWidget->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
            dbWidget.switchToOpenDatabase();
            edit->setText(QStringLiteral("async-race-pass"));
            unlockBtn->click();
            QTRY_VERIFY(!dbWidget.isLocked());

            setupAction->trigger();
            QVERIFY(gate->waitForEntered());
            // Double-click / re-trigger while enrollment is in flight must be ignored.
            QVERIFY(!setupAction->isEnabled());
            setupAction->trigger();
            QCOMPARE(signCalls.load(std::memory_order_acquire), 1);

            // Lock while enrollment is in flight -> cancels enrollment and prevents blob write.
            QVERIFY(dbWidget.lock());
            gate->open();
            QTest::qWait(80);
            QVERIFY(dbWidget.isLocked());
            QCOMPARE(signCalls.load(std::memory_order_acquire), 1);
            QVERIFY(!hello->hasKey(vaultUuid));
            QVERIFY(!QFileInfo::exists(hello->sealedFilePathForTesting(vaultUuid)));
        }

        // (e) Switching to Strict mid-enrollment aborts and writes nothing to disk.
        {
            auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
            QVERIFY(hello);
            const auto cleanup = qScopeGuard([hello] {
                clearMockHello(*hello);
                config()->set(Config::Security_QuickUnlock, true);
                Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
            });
            configureMockHello(*hello, dir.filePath(QStringLiteral("async-strict-enroll")), &session, &now);
            hello->setAsyncSignerForTesting(true);
            auto gate = std::make_shared<AsyncSignerGate>();
            hello->setSignerForTesting([gate](const QByteArray& challenge) {
                gate->waitUntilReleased();
                return deterministicFakeSign(challenge);
            });

            bool done = false;
            QuickUnlockInterface::Outcome outcome = QuickUnlockInterface::Outcome::Success;
            hello->setKeyAsync(vaultUuid, vaultKeyBytes, 0, [&](QuickUnlockInterface::Outcome o, const QString&) {
                outcome = o;
                done = true;
            });
            QVERIFY(gate->waitForEntered());
            Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Strict);
            gate->open();
            QTRY_VERIFY(done);
            QCOMPARE(outcome, QuickUnlockInterface::Outcome::Unavailable);
            QVERIFY(!QFileInfo::exists(hello->sealedFilePathForTesting(vaultUuid)));
        }

        // (f) Switching to Strict or calling reset(uuid) mid-unlock aborts without decrypting.
        {
            auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
            QVERIFY(hello);
            const auto cleanup = qScopeGuard([hello] {
                clearMockHello(*hello);
                config()->set(Config::Security_QuickUnlock, true);
                Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
            });
            configureMockHello(*hello, dir.filePath(QStringLiteral("async-strict-unlock")), &session, &now);
            QVERIFY(hello->setKey(vaultUuid, vaultKeyBytes));

            // Subcase 1: reset(uuid) mid-requestKeyAsync.
            auto gate1 = std::make_shared<AsyncSignerGate>();
            hello->setAsyncSignerForTesting(true);
            hello->setSignerForTesting([gate1](const QByteArray& challenge) {
                gate1->waitUntilReleased();
                return deterministicFakeSign(challenge);
            });
            bool done1 = false;
            QuickUnlockInterface::Outcome outcome1 = QuickUnlockInterface::Outcome::Success;
            QByteArray key1;
            hello->requestKeyAsync(vaultUuid,
                                   0,
                                   {},
                                   [&](QuickUnlockInterface::Outcome o, const QByteArray& k, const QString&) {
                                       outcome1 = o;
                                       key1 = k;
                                       done1 = true;
                                   });
            QVERIFY(gate1->waitForEntered());
            hello->reset(vaultUuid);
            gate1->open();
            QTRY_VERIFY(done1);
            QCOMPARE(outcome1, QuickUnlockInterface::Outcome::Unavailable);
            QVERIFY(key1.isEmpty());

            // Subcase 2: switch to Strict mid-unlock in DatabaseOpenWidget.
            hello->setAsyncSignerForTesting(false);
            hello->setSignerForTesting(makeDeterministicSigner());
            QVERIFY(hello->setKey(vaultUuid, vaultKeyBytes));

            auto gate2 = std::make_shared<AsyncSignerGate>();
            hello->setAsyncSignerForTesting(true);
            hello->setSignerForTesting([gate2](const QByteArray& challenge) {
                gate2->waitUntilReleased();
                return deterministicFakeSign(challenge);
            });

            DatabaseWidget dbWidget(vaultPath);
            auto* openWidget = dbWidget.findChild<DatabaseOpenWidget*>(QStringLiteral("databaseOpenWidget"));
            QVERIFY(openWidget);
            dbWidget.switchToOpenDatabase();
            QVERIFY(openWidget->canPerformQuickUnlock());

            openWidget->triggerQuickUnlock();
            QVERIFY(gate2->waitForEntered());
            QVERIFY(openWidget->isQuickUnlockPromptActive());

            Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Strict);
            QVERIFY(!openWidget->unlockingDatabase()); // UI immediately unlocked for master password
            gate2->open();
            QTest::qWait(80);
            QVERIFY(dbWidget.isLocked());
            QVERIFY(!hello->hasKey(vaultUuid));
        }

        // (g) Off-GUI-thread setKey()/getKey() fall back safely without touching GUI QEventLoop.
        {
            WindowsHello hello;
            configureMockHello(hello, dir.filePath(QStringLiteral("off-gui-thread")), &session, &now);
            hello.setAsyncSignerForTesting(true);
            hello.setConsentProviderForTesting({});
            bool setOk = false;
            bool getOk = false;
            QByteArray recovered;
            std::thread worker([&] {
                setOk = hello.setKey(vaultUuid, vaultKeyBytes);
                getOk = hello.getKey(vaultUuid, recovered);
            });
            worker.join();
            QVERIFY(setOk);
            QVERIFY(getOk);
            QCOMPARE(recovered, vaultKeyBytes);
        }
    }

    void winRtAsyncWaiterAndComRefCounts()
    {
        using namespace QaflWinRtAbi;

        const GUID kFakeHandlerIid = {0x11111111, 0x2222, 0x3333, {0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb}};
        std::atomic<int> liveOps{0};
        std::atomic<int> liveResults{0};

        // (a) ComPtr self-reset guard must not double-Release or destroy the object.
        {
            auto* raw = new FakeComResult(&liveResults, 7);
            ComPtr<FakeComResult> ptr(raw);
            QCOMPARE(liveResults.load(), 1);
            ptr.reset(raw);
            QCOMPARE(liveResults.load(), 1);
            QCOMPARE(ptr.get(), raw);
            ptr.reset();
            QCOMPARE(liveResults.load(), 0);
        }

        // (b) Synchronous completion inside put_Completed.
        {
            auto* fakeOp = new FakeAsyncOp(&liveOps, &liveResults);
            fakeOp->syncCompleteInPut = true;
            fakeOp->completeStatus = AsyncStatus::Completed;
            fakeOp->resultValue = 101;
            ComPtr<IAsyncOp<FakeComResult*>> opGuard(&fakeOp->opIface);

            ComPtr<FakeComResult> result;
            HRESULT errCode = E_FAIL;
            const AsyncWaitStatus st =
                waitForAsyncOpComPtr(opGuard.get(), kFakeHandlerIid, 2000, result, nullptr, &errCode);
            QCOMPARE(st, AsyncWaitStatus::Completed);
            QCOMPARE(errCode, S_OK);
            QVERIFY(result);
            QCOMPARE(result->value, 101);
            result.reset();
            opGuard.reset();
            QCOMPARE(liveOps.load(), 0);
            QCOMPARE(liveResults.load(), 0);
        }

        // (c) Asynchronous completion from another thread.
        {
            auto* fakeOp = new FakeAsyncOp(&liveOps, &liveResults);
            fakeOp->resultValue = 202;
            ComPtr<IAsyncOp<FakeComResult*>> opGuard(&fakeOp->opIface);
            fakeOp->addRefImpl(); // worker thread holds ref until fireCompleted finishes
            std::thread completer([fakeOp] {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                fakeOp->fireCompleted(AsyncStatus::Completed);
                fakeOp->releaseImpl();
            });

            ComPtr<FakeComResult> result;
            const AsyncWaitStatus st = waitForAsyncOpComPtr(opGuard.get(), kFakeHandlerIid, 2000, result);
            completer.join();
            QCOMPARE(st, AsyncWaitStatus::Completed);
            QVERIFY(result);
            QCOMPARE(result->value, 202);
            result.reset();
            opGuard.reset();
            QCOMPARE(liveOps.load(), 0);
            QCOMPARE(liveResults.load(), 0);
        }

        // (d) AsyncStatus::Canceled.
        {
            auto* fakeOp = new FakeAsyncOp(&liveOps, &liveResults);
            fakeOp->syncCompleteInPut = true;
            fakeOp->completeStatus = AsyncStatus::Canceled;
            ComPtr<IAsyncOp<FakeComResult*>> opGuard(&fakeOp->opIface);

            ComPtr<FakeComResult> result;
            const AsyncWaitStatus st = waitForAsyncOpComPtr(opGuard.get(), kFakeHandlerIid, 2000, result);
            QCOMPARE(st, AsyncWaitStatus::Canceled);
            QVERIFY(!result);
            opGuard.reset();
            QCOMPARE(liveOps.load(), 0);
            QCOMPARE(liveResults.load(), 0);
        }

        // (e) AsyncStatus::Error extracts IAsyncInfo::get_ErrorCode for selective window fallback.
        {
            auto* fakeOp = new FakeAsyncOp(&liveOps, &liveResults);
            fakeOp->syncCompleteInPut = true;
            fakeOp->completeStatus = AsyncStatus::Error;
            fakeOp->errorCode = E_INVALIDARG;
            ComPtr<IAsyncOp<FakeComResult*>> opGuard(&fakeOp->opIface);

            ComPtr<FakeComResult> result;
            HRESULT errCode = S_OK;
            const AsyncWaitStatus st =
                waitForAsyncOpComPtr(opGuard.get(), kFakeHandlerIid, 2000, result, nullptr, &errCode);
            QCOMPARE(st, AsyncWaitStatus::Error);
            QCOMPARE(errCode, E_INVALIDARG);
            QVERIFY(isWindowInteropFallbackError(errCode));
            QVERIFY(!isWindowInteropFallbackError(E_FAIL));
            QVERIFY(!result);
            opGuard.reset();
            QCOMPARE(liveOps.load(), 0);
            QCOMPARE(liveResults.load(), 0);
        }

        // (f) Timeout followed by late Invoke: cancels op, drops late COM result without leak.
        {
            auto* fakeOp = new FakeAsyncOp(&liveOps, &liveResults);
            fakeOp->resultValue = 303;
            ComPtr<IAsyncOp<FakeComResult*>> opGuard(&fakeOp->opIface);

            ComPtr<FakeComResult> result;
            const AsyncWaitStatus st = waitForAsyncOpComPtr(opGuard.get(), kFakeHandlerIid, 30, result);
            QCOMPARE(st, AsyncWaitStatus::TimedOut);
            QCOMPARE(fakeOp->cancelCount.load(), 1);
            QVERIFY(!result);

            // Late Invoke arrives after timeout: must NOT crash or leak FakeComResult.
            fakeOp->fireCompleted(AsyncStatus::Completed);
            opGuard.reset();
            QCOMPARE(liveOps.load(), 0);
            QCOMPARE(liveResults.load(), 0);
        }

        // (g) External CancelToken wakes wait immediately and invokes IAsyncInfo::Cancel().
        {
            auto* fakeOp = new FakeAsyncOp(&liveOps, &liveResults);
            ComPtr<IAsyncOp<FakeComResult*>> opGuard(&fakeOp->opIface);
            CancelToken token;
            std::thread canceler([&token] {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                token.cancel();
            });

            ComPtr<FakeComResult> result;
            const AsyncWaitStatus st =
                waitForAsyncOpComPtr(opGuard.get(), kFakeHandlerIid, 5000, result, token.event);
            canceler.join();
            QCOMPARE(st, AsyncWaitStatus::Canceled);
            QCOMPARE(fakeOp->cancelCount.load(), 1);
            QVERIFY(!result);

            fakeOp->fireCompleted(AsyncStatus::Completed);
            opGuard.reset();
            QCOMPARE(liveOps.load(), 0);
            QCOMPARE(liveResults.load(), 0);
        }

        // (h) Throwing callback inside ComAsyncCompletedHandler::Invoke is caught and returns E_FAIL.
        {
            auto* handler = new ComAsyncCompletedHandler<FakeComResult*>(
                kFakeHandlerIid, [](IAsyncOp<FakeComResult*>*, AsyncStatus) {
                    throw std::runtime_error("simulated handler exception");
                });
            void* qiOut = nullptr;
            QCOMPARE(handler->QueryInterface(kFakeHandlerIid, &qiOut), S_OK);
            QVERIFY(qiOut != nullptr);
            static_cast<IUnknown*>(qiOut)->Release();

            const HRESULT hr = handler->Invoke(nullptr, AsyncStatus::Completed);
            QCOMPARE(hr, E_FAIL);
            QCOMPARE(handler->Release(), ULONG(0));
        }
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
