/*
 *  Copyright (C) 2022 KeePassXC Team <team@keepassxc.org>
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

#include "WindowsHello.h"

#include "core/Config.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSettings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QtEndian>

#include <atomic>
#include <cstring>
#include <memory>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <asyncinfo.h>
#include <dpapi.h>
#include <inspectable.h>
#include <ntsecapi.h>
#include <roapi.h>
#include <winstring.h>

// Pure C-style COM ABI vtables in a named namespace (immune to GCC/Clang/MSVC IPA devirtualization
// under -O2/-O3/-flto, and compiles identically on MSYS2 UCRT64 MinGW GCC and MSVC without C++/WinRT).
namespace QaflWinRtAbi
{
    enum ConsentAvailability : int
    {
        Availability_Available = 0,
        Availability_DeviceNotPresent = 1,
        Availability_NotConfiguredForUser = 2,
        Availability_DisabledByPolicy = 3,
        Availability_DeviceBusy = 4,
    };

    enum ConsentResult : int
    {
        Verify_Verified = 0,
        Verify_DeviceNotPresent = 1,
        Verify_NotConfiguredForUser = 2,
        Verify_DisabledByPolicy = 3,
        Verify_DeviceBusy = 4,
        Verify_RetriesExhausted = 5,
        Verify_Canceled = 6,
    };

    template <typename TResult>
    struct IAsyncOp;

    template <typename TResult>
    struct IAsyncOpCompletedHandler : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE Invoke(IAsyncOp<TResult>* asyncInfo, AsyncStatus asyncStatus) = 0;
    };

    template <typename TResult>
    struct IAsyncOpVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IAsyncOp<TResult>* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IAsyncOp<TResult>* This);
        ULONG(STDMETHODCALLTYPE* Release)(IAsyncOp<TResult>* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IAsyncOp<TResult>* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IAsyncOp<TResult>* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IAsyncOp<TResult>* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* put_Completed)(IAsyncOp<TResult>* This, IAsyncOpCompletedHandler<TResult>* handler);
        HRESULT(STDMETHODCALLTYPE* get_Completed)(IAsyncOp<TResult>* This, IAsyncOpCompletedHandler<TResult>** handler);
        HRESULT(STDMETHODCALLTYPE* GetResults)(IAsyncOp<TResult>* This, TResult* result);
    };

    template <typename TResult>
    struct IAsyncOp
    {
        const IAsyncOpVtbl<TResult>* lpVtbl;
    };

    struct IUserConsentVerifierStatics;
    struct IUserConsentVerifierStaticsVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IUserConsentVerifierStatics* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IUserConsentVerifierStatics* This);
        ULONG(STDMETHODCALLTYPE* Release)(IUserConsentVerifierStatics* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IUserConsentVerifierStatics* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IUserConsentVerifierStatics* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IUserConsentVerifierStatics* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* CheckAvailabilityAsync)(IUserConsentVerifierStatics* This,
                                                           IAsyncOp<ConsentAvailability>** operation);
        HRESULT(STDMETHODCALLTYPE* RequestVerificationAsync)(IUserConsentVerifierStatics* This,
                                                             HSTRING message,
                                                             IAsyncOp<ConsentResult>** operation);
    };
    struct IUserConsentVerifierStatics
    {
        const IUserConsentVerifierStaticsVtbl* lpVtbl;
    };

    struct IUserConsentVerifierInterop;
    struct IUserConsentVerifierInteropVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IUserConsentVerifierInterop* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IUserConsentVerifierInterop* This);
        ULONG(STDMETHODCALLTYPE* Release)(IUserConsentVerifierInterop* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IUserConsentVerifierInterop* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IUserConsentVerifierInterop* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IUserConsentVerifierInterop* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* RequestVerificationForWindowAsync)(IUserConsentVerifierInterop* This,
                                                                      HWND appWindow,
                                                                      HSTRING message,
                                                                      REFIID riid,
                                                                      void** asyncOperation);
    };
    struct IUserConsentVerifierInterop
    {
        const IUserConsentVerifierInteropVtbl* lpVtbl;
    };
} // namespace QaflWinRtAbi

namespace
{
    constexpr char SealedMagic[8] = {'Q', 'A', 'F', 'L', 'W', 'H', '0', '1'};
    constexpr quint32 SealedFormatVersion = 1;
    constexpr int SessionTagSize = 32;
    constexpr int OuterHeaderSize = 8 + SessionTagSize + 8 + 4; // magic + sessionTag + epoch + dpapiLen
    constexpr int InnerHeaderSize = 8 + 4 + 8 + 4; // magic + version + epoch + keyLen
    constexpr quint32 MaxSealedBlobBytes = 1024 * 1024; // 1 MiB safety cap
    constexpr qint64 AvailabilityCacheTtlSeconds = 30;

    // Standard Windows 10/11 WinRT ABI GUIDs verified verbatim against Windows SDK 10.0.26100.0.
    const GUID kIidUserConsentVerifierStatics = {
        0xaf4f3f91, 0x564c, 0x4ddc, {0xb8, 0xb5, 0x97, 0x34, 0x47, 0x62, 0x7c, 0x65}};
    const GUID kIidUserConsentVerifierInterop = {
        0x39e050c3, 0x4e74, 0x441a, {0x8d, 0xc0, 0xb8, 0x11, 0x04, 0xdf, 0x94, 0x9c}};
    const GUID kIidAsyncOpAvailability = {
        0xddd384f3, 0xd818, 0x5d83, {0xab, 0x4b, 0x32, 0x11, 0x9c, 0x28, 0x58, 0x7c}};
    const GUID kIidAsyncOpAvailabilityHandler = {
        0x28988174, 0xace2, 0x5c15, {0xa0, 0xdf, 0x58, 0x0a, 0x26, 0xd9, 0x42, 0x94}};
    const GUID kIidAsyncOpVerificationResult = {
        0xfd596ffd, 0x2318, 0x558f, {0x9d, 0xbe, 0xd2, 0x1d, 0xf4, 0x37, 0x64, 0xa5}};
    const GUID kIidAsyncOpVerificationResultHandler = {
        0x0cffc6c9, 0x4c2b, 0x5cd4, {0xb3, 0x8c, 0x7b, 0x8d, 0xf3, 0xff, 0x5a, 0xfb}};
    const GUID kIidAgileObject = {
        0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};

    template <typename TResult>
    class ComAsyncCompletedHandler final : public QaflWinRtAbi::IAsyncOpCompletedHandler<TResult>
    {
    public:
        using Callback = std::function<void(QaflWinRtAbi::IAsyncOp<TResult>*, AsyncStatus)>;

        ComAsyncCompletedHandler(const GUID& handlerIid, Callback callback)
            : m_handlerIid(handlerIid)
            , m_callback(std::move(callback))
        {
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
        {
            if (!ppv) {
                return E_POINTER;
            }
            if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, m_handlerIid)
                || IsEqualGUID(riid, kIidAgileObject)) {
                *ppv = static_cast<QaflWinRtAbi::IAsyncOpCompletedHandler<TResult>*>(this);
                AddRef();
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return m_refCount.fetch_add(1, std::memory_order_relaxed) + 1;
        }

        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG remaining = m_refCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
            if (remaining == 0) {
                delete this;
            }
            return remaining;
        }

        HRESULT STDMETHODCALLTYPE Invoke(QaflWinRtAbi::IAsyncOp<TResult>* asyncInfo, AsyncStatus asyncStatus) override
        {
            if (m_callback) {
                auto cb = std::move(m_callback);
                cb(asyncInfo, asyncStatus);
            }
            return S_OK;
        }

    private:
        std::atomic<ULONG> m_refCount{1};
        GUID m_handlerIid;
        Callback m_callback;
    };

    struct ScopedByteScrubber
    {
        QByteArray& bytes;
        ~ScopedByteScrubber()
        {
            if (!bytes.isEmpty()) {
                SecureZeroMemory(bytes.data(), static_cast<SIZE_T>(bytes.size()));
                bytes.clear();
            }
        }
    };

    struct ScopedLocalFree
    {
        DATA_BLOB blob{};
        ~ScopedLocalFree()
        {
            if (blob.pbData) {
                SecureZeroMemory(blob.pbData, blob.cbData);
                LocalFree(blob.pbData);
                blob.pbData = nullptr;
                blob.cbData = 0;
            }
        }
    };

    struct ScopedHandle
    {
        HANDLE handle = nullptr;
        ~ScopedHandle()
        {
            if (handle) {
                CloseHandle(handle);
            }
        }
    };

    bool constantTimeEqual(const QByteArray& a, const QByteArray& b)
    {
        if (a.size() != b.size()) {
            return false;
        }
        unsigned char diff = 0;
        for (qsizetype i = 0; i < a.size(); ++i) {
            diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
        }
        return diff == 0;
    }

    WindowsHello::SessionIdentity queryCurrentWindowsSession()
    {
        WindowsHello::SessionIdentity identity;

        ScopedHandle token;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.handle)) {
            return identity;
        }

        TOKEN_STATISTICS stats{};
        DWORD statsLen = 0;
        if (GetTokenInformation(token.handle, TokenStatistics, &stats, sizeof(stats), &statsLen)) {
            identity.authLuid = (static_cast<quint64>(static_cast<quint32>(stats.AuthenticationId.HighPart)) << 32)
                                | static_cast<quint64>(stats.AuthenticationId.LowPart);

            PSECURITY_LOGON_SESSION_DATA sessionData = nullptr;
            if (LsaGetLogonSessionData(&stats.AuthenticationId, &sessionData) == 0 && sessionData) {
                identity.logonTime = static_cast<quint64>(sessionData->LogonTime.QuadPart);
                LsaFreeReturnBuffer(sessionData);
            }
        }

        // TokenLogonSid (S-1-5-5-X-Y) is uniquely generated by LSA per interactive logon session.
        DWORD sidBufLen = 0;
        GetTokenInformation(token.handle, TokenLogonSid, nullptr, 0, &sidBufLen);
        if (sidBufLen > 0 && sidBufLen <= 4096) {
            std::vector<BYTE> sidBuf(sidBufLen);
            if (GetTokenInformation(token.handle, TokenLogonSid, sidBuf.data(), sidBufLen, &sidBufLen)) {
                auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(sidBuf.data());
                if (groups->GroupCount > 0 && groups->Groups[0].Sid && IsValidSid(groups->Groups[0].Sid)) {
                    const DWORD len = GetLengthSid(groups->Groups[0].Sid);
                    identity.logonSid = QByteArray(reinterpret_cast<const char*>(groups->Groups[0].Sid),
                                                   static_cast<int>(len));
                }
            }
        }

        return identity;
    }

    bool queryWinRtAvailabilityBlocking()
    {
        struct WaitEventState
        {
            std::atomic<bool> available{false};
            HANDLE event = nullptr;

            WaitEventState()
                : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
            {
            }
            ~WaitEventState()
            {
                if (event) {
                    CloseHandle(event);
                    event = nullptr;
                }
            }
            WaitEventState(const WaitEventState&) = delete;
            WaitEventState& operator=(const WaitEventState&) = delete;
        };

        auto workerState = std::make_shared<WaitEventState>();
        if (!workerState->event) {
            return false;
        }

        QThread* worker = QThread::create([workerState]() {
            const HRESULT hrInit = RoInitialize(RO_INIT_MULTITHREADED);
            const bool shouldUninit = (hrInit == S_OK || hrInit == S_FALSE);

            constexpr wchar_t className[] = L"Windows.Security.Credentials.UI.UserConsentVerifier";
            HSTRING_HEADER classHeader{};
            HSTRING hClassName = nullptr;
            QaflWinRtAbi::IUserConsentVerifierStatics* statics = nullptr;
            QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::ConsentAvailability>* op = nullptr;

            if (SUCCEEDED(WindowsCreateStringReference(className,
                                                       static_cast<UINT32>(std::wcslen(className)),
                                                       &classHeader,
                                                       &hClassName))
                && SUCCEEDED(RoGetActivationFactory(
                    hClassName, kIidUserConsentVerifierStatics, reinterpret_cast<void**>(&statics)))
                && statics) {
                if (SUCCEEDED(statics->lpVtbl->CheckAvailabilityAsync(statics, &op)) && op) {
                    auto opState = std::make_shared<WaitEventState>();
                    if (opState->event) {
                        auto* handler = new ComAsyncCompletedHandler<QaflWinRtAbi::ConsentAvailability>(
                            kIidAsyncOpAvailabilityHandler,
                            [opState](QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::ConsentAvailability>* asyncOp,
                                      AsyncStatus status) {
                                if (status == AsyncStatus::Completed && asyncOp) {
                                    QaflWinRtAbi::ConsentAvailability result =
                                        QaflWinRtAbi::Availability_DeviceNotPresent;
                                    if (SUCCEEDED(asyncOp->lpVtbl->GetResults(asyncOp, &result))) {
                                        opState->available.store(result == QaflWinRtAbi::Availability_Available,
                                                                 std::memory_order_release);
                                    }
                                }
                                SetEvent(opState->event);
                            });
                        if (SUCCEEDED(op->lpVtbl->put_Completed(op, handler))) {
                            WaitForSingleObject(opState->event, 2000);
                            workerState->available.store(opState->available.load(std::memory_order_acquire),
                                                         std::memory_order_release);
                        }
                        handler->Release();
                    }
                    op->lpVtbl->Release(op);
                }
                statics->lpVtbl->Release(statics);
            }

            if (shouldUninit) {
                RoUninitialize();
            }
            SetEvent(workerState->event);
        });

        QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
        WaitForSingleObject(workerState->event, 2500);
        return workerState->available.load(std::memory_order_acquire);
    }

    void mapConsentResult(QaflWinRtAbi::ConsentResult result,
                          QuickUnlockInterface::Outcome& outcomeOut,
                          QString& errorOut)
    {
        errorOut.clear();
        switch (result) {
        case QaflWinRtAbi::Verify_Verified:
            outcomeOut = QuickUnlockInterface::Outcome::Success;
            break;
        case QaflWinRtAbi::Verify_Canceled:
            outcomeOut = QuickUnlockInterface::Outcome::UserCanceled;
            break;
        case QaflWinRtAbi::Verify_DeviceNotPresent:
        case QaflWinRtAbi::Verify_NotConfiguredForUser:
        case QaflWinRtAbi::Verify_DisabledByPolicy:
            outcomeOut = QuickUnlockInterface::Outcome::Unavailable;
            errorOut = QObject::tr("Windows Hello is not configured on this device.");
            break;
        case QaflWinRtAbi::Verify_DeviceBusy:
            outcomeOut = QuickUnlockInterface::Outcome::Error;
            errorOut = QObject::tr("Windows Hello is busy. Try again in a moment.");
            break;
        case QaflWinRtAbi::Verify_RetriesExhausted:
            outcomeOut = QuickUnlockInterface::Outcome::Error;
            errorOut = QObject::tr("Too many Windows Hello attempts. Enter your master password instead.");
            break;
        default:
            outcomeOut = QuickUnlockInterface::Outcome::Error;
            errorOut = QObject::tr("Windows Hello verification failed.");
            break;
        }
    }

    void requestWinRtConsentAsync(quintptr parentWindowId,
                                  const QString& promptMessage,
                                  WindowsHello::ConsentCallback done)
    {
        const HRESULT hrInit = RoInitialize(RO_INIT_SINGLETHREADED);
        const bool shouldUninit = (hrInit == S_OK || hrInit == S_FALSE);

        auto sharedDone = std::make_shared<WindowsHello::ConsentCallback>(std::move(done));
        auto finish = [sharedDone, shouldUninit](QuickUnlockInterface::Outcome outcome,
                                                 const QString& error) {
            auto deliver = [sharedDone, shouldUninit, outcome, error]() {
                if (shouldUninit) {
                    RoUninitialize();
                }
                if (sharedDone && *sharedDone) {
                    auto cb = std::move(*sharedDone);
                    cb(outcome, error);
                }
            };
            if (auto* app = QCoreApplication::instance()) {
                QMetaObject::invokeMethod(app, std::move(deliver), Qt::QueuedConnection);
            } else {
                deliver();
            }
        };

        constexpr wchar_t className[] = L"Windows.Security.Credentials.UI.UserConsentVerifier";
        HSTRING_HEADER classHeader{};
        HSTRING hClassName = nullptr;
        if (FAILED(WindowsCreateStringReference(
                className, static_cast<UINT32>(std::wcslen(className)), &classHeader, &hClassName))) {
            finish(QuickUnlockInterface::Outcome::Error, QObject::tr("Could not initialize Windows Hello."));
            return;
        }

        const QString msg = promptMessage.isEmpty() ? QObject::tr("Unlock Qafl with Windows Hello") : promptMessage;
        const std::wstring wideMsg = msg.toStdWString();
        HSTRING hMsg = nullptr;
        if (FAILED(WindowsCreateString(wideMsg.c_str(), static_cast<UINT32>(wideMsg.size()), &hMsg))) {
            finish(QuickUnlockInterface::Outcome::Error, QObject::tr("Could not prepare Windows Hello prompt."));
            return;
        }

        QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::ConsentResult>* op = nullptr;
        HWND hwnd = reinterpret_cast<HWND>(parentWindowId);
        if (hwnd && IsWindow(hwnd)) {
            QaflWinRtAbi::IUserConsentVerifierInterop* interop = nullptr;
            if (SUCCEEDED(RoGetActivationFactory(
                    hClassName, kIidUserConsentVerifierInterop, reinterpret_cast<void**>(&interop)))
                && interop) {
                interop->lpVtbl->RequestVerificationForWindowAsync(
                    interop, hwnd, hMsg, kIidAsyncOpVerificationResult, reinterpret_cast<void**>(&op));
                interop->lpVtbl->Release(interop);
            }
        }

        if (!op) {
            QaflWinRtAbi::IUserConsentVerifierStatics* statics = nullptr;
            if (SUCCEEDED(RoGetActivationFactory(
                    hClassName, kIidUserConsentVerifierStatics, reinterpret_cast<void**>(&statics)))
                && statics) {
                statics->lpVtbl->RequestVerificationAsync(statics, hMsg, &op);
                statics->lpVtbl->Release(statics);
            }
        }

        WindowsDeleteString(hMsg);

        if (!op) {
            finish(QuickUnlockInterface::Outcome::Unavailable, QObject::tr("Windows Hello is not available."));
            return;
        }

        // Keep the async operation alive until completion; release inside the handler (or on put_Completed failure).
        op->lpVtbl->AddRef(op);
        auto* handler = new ComAsyncCompletedHandler<QaflWinRtAbi::ConsentResult>(
            kIidAsyncOpVerificationResultHandler,
            [op, finish](QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::ConsentResult>* asyncOp, AsyncStatus status) mutable {
                QuickUnlockInterface::Outcome outcome = QuickUnlockInterface::Outcome::Error;
                QString error;
                if (status == AsyncStatus::Completed && asyncOp) {
                    QaflWinRtAbi::ConsentResult res = QaflWinRtAbi::Verify_Canceled;
                    if (SUCCEEDED(asyncOp->lpVtbl->GetResults(asyncOp, &res))) {
                        mapConsentResult(res, outcome, error);
                    } else {
                        error = QObject::tr("Windows Hello verification failed.");
                    }
                } else if (status == AsyncStatus::Canceled) {
                    outcome = QuickUnlockInterface::Outcome::UserCanceled;
                } else {
                    error = QObject::tr("Windows Hello verification failed.");
                }
                op->lpVtbl->Release(op);
                finish(outcome, error);
            });

        const HRESULT hrPut = op->lpVtbl->put_Completed(op, handler);
        handler->Release();
        op->lpVtbl->Release(op);

        if (FAILED(hrPut)) {
            op->lpVtbl->Release(op);
            finish(QuickUnlockInterface::Outcome::Error, QObject::tr("Could not start Windows Hello verification."));
        }
    }
} // namespace

WindowsHello::SessionIdentity WindowsHello::currentSession() const
{
    if (m_sessionProvider) {
        return m_sessionProvider();
    }
    return queryCurrentWindowsSession();
}

qint64 WindowsHello::currentEpochSeconds() const
{
    if (m_clockProvider) {
        return m_clockProvider();
    }
    return QDateTime::currentSecsSinceEpoch();
}

QString WindowsHello::storageDirPath() const
{
    if (!m_storageDirOverride.isEmpty()) {
        return m_storageDirOverride;
    }
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(base).filePath(QStringLiteral("hello"));
}

QString WindowsHello::sealedFilePath(const QUuid& dbUuid) const
{
    if (dbUuid.isNull()) {
        return {};
    }
    const QString hex = dbUuid.toString(QUuid::Id128);
    return QDir(storageDirPath()).filePath(hex + QStringLiteral(".bin"));
}

QString WindowsHello::sealedFilePathForTesting(const QUuid& dbUuid) const
{
    return sealedFilePath(dbUuid);
}

bool WindowsHello::isEnabledByPolicy() const
{
    if (config() && !config()->get(Config::Security_QuickUnlock).toBool()) {
        return false;
    }
    if (Qafl::isActive() && Qafl::Settings::unlockPreset() == Qafl::Settings::UnlockPreset::Strict) {
        return false;
    }
    return true;
}

bool WindowsHello::isBalancedPresetActive() const
{
    return Qafl::isActive() && Qafl::Settings::unlockPreset() == Qafl::Settings::UnlockPreset::Balanced;
}

qint64 WindowsHello::balancedReauthSeconds() const
{
    return static_cast<qint64>(Qafl::Settings::balancedReauthHours()) * 3600LL;
}

QByteArray WindowsHello::deriveSessionEntropy(const QUuid& dbUuid, const SessionIdentity& session) const
{
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    hasher.addData(QByteArrayView("Qafl.WindowsHello.Session.v1"));
    hasher.addData(dbUuid.toRfc4122());

    char le64[8];
    qToLittleEndian<quint64>(session.authLuid, le64);
    hasher.addData(QByteArrayView(le64, sizeof(le64)));
    qToLittleEndian<quint64>(session.logonTime, le64);
    hasher.addData(QByteArrayView(le64, sizeof(le64)));
    hasher.addData(session.logonSid);

    return hasher.result();
}

QByteArray WindowsHello::deriveSessionTag(const QByteArray& entropy) const
{
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    hasher.addData(QByteArrayView("Qafl.SessionTag.v1"));
    hasher.addData(entropy);
    return hasher.result();
}

bool WindowsHello::isAvailable() const
{
    if (m_availabilityProvider) {
        return m_availabilityProvider();
    }
    if (QStandardPaths::isTestModeEnabled() || qEnvironmentVariableIsSet("KPXC_CONFIG")
        || qEnvironmentVariableIsSet("QAFL_NO_MOTION")) {
        return false;
    }
    const qint64 now = currentEpochSeconds();
    if (m_availabilityCacheValid && (now - m_availabilityCachedAt) < AvailabilityCacheTtlSeconds) {
        return m_cachedAvailable;
    }
    m_cachedAvailable = queryWinRtAvailabilityBlocking();
    m_availabilityCachedAt = now;
    m_availabilityCacheValid = true;
    return m_cachedAvailable;
}

QString WindowsHello::errorString() const
{
    return m_error;
}

QuickUnlockInterface::Outcome WindowsHello::lastOutcome() const
{
    return m_lastOutcome;
}

bool WindowsHello::readSealedFile(const QUuid& dbUuid, SealedFileHeader& out) const
{
    const QString path = sealedFilePath(dbUuid);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const qint64 fileSize = file.size();
    if (fileSize < OuterHeaderSize || fileSize > static_cast<qint64>(OuterHeaderSize + MaxSealedBlobBytes)) {
        file.close();
        QFile::remove(path);
        return false;
    }
    const QByteArray raw = file.readAll();
    file.close();
    if (raw.size() < OuterHeaderSize || !raw.startsWith(QByteArrayView(SealedMagic, sizeof(SealedMagic)))) {
        QFile::remove(path);
        return false;
    }

    out.sessionTag = raw.mid(8, SessionTagSize);
    QDataStream stream(raw.mid(8 + SessionTagSize, 12));
    stream.setByteOrder(QDataStream::LittleEndian);
    qint64 masterEpoch = 0;
    quint32 dpapiLen = 0;
    stream >> masterEpoch >> dpapiLen;
    if (stream.status() != QDataStream::Ok || dpapiLen == 0 || dpapiLen > MaxSealedBlobBytes
        || raw.size() != OuterHeaderSize + static_cast<qsizetype>(dpapiLen)) {
        QFile::remove(path);
        return false;
    }
    out.masterUnlockEpoch = masterEpoch;
    out.dpapiCiphertext = raw.mid(OuterHeaderSize, static_cast<qsizetype>(dpapiLen));
    return true;
}

WindowsHello::LookupState WindowsHello::inspectSealedKey(const QUuid& dbUuid, SealedFileHeader* outHeader) const
{
    if (dbUuid.isNull() || !isEnabledByPolicy() || !isAvailable()) {
        return LookupState::Missing;
    }

    SealedFileHeader header;
    if (!readSealedFile(dbUuid, header)) {
        return LookupState::Missing;
    }

    const SessionIdentity session = currentSession();
    if (!session.isValid()) {
        return LookupState::Missing;
    }

    const QByteArray entropy = deriveSessionEntropy(dbUuid, session);
    const QByteArray expectedTag = deriveSessionTag(entropy);
    if (!constantTimeEqual(header.sessionTag, expectedTag)) {
        // PC rebooted or Windows user signed out -> delete stale session blob immediately.
        QFile::remove(sealedFilePath(dbUuid));
        return LookupState::StaleSession;
    }

    if (isBalancedPresetActive()) {
        const qint64 now = currentEpochSeconds();
        const qint64 age = now - header.masterUnlockEpoch;
        if (age < 0 || age >= balancedReauthSeconds()) {
            return LookupState::Expired;
        }
    }

    if (outHeader) {
        *outHeader = std::move(header);
    }
    return LookupState::Valid;
}

bool WindowsHello::setKey(const QUuid& dbUuid, const QByteArray& key)
{
    m_error.clear();
    m_lastOutcome = Outcome::Error;

    if (dbUuid.isNull() || key.isEmpty()) {
        return false;
    }
    if (!isEnabledByPolicy()) {
        reset(dbUuid);
        m_lastOutcome = Outcome::Unavailable;
        return false;
    }
    if (!isAvailable()) {
        m_lastOutcome = Outcome::Unavailable;
        return false;
    }

    const SessionIdentity session = currentSession();
    if (!session.isValid()) {
        m_error = QObject::tr("Could not identify the current Windows session.");
        return false;
    }

    const qint64 nowEpoch = currentEpochSeconds();
    QByteArray inner;
    inner.resize(InnerHeaderSize + key.size());
    ScopedByteScrubber scrubInner{inner};

    std::memcpy(inner.data(), SealedMagic, sizeof(SealedMagic));
    qToLittleEndian<quint32>(SealedFormatVersion, inner.data() + 8);
    qToLittleEndian<qint64>(nowEpoch, inner.data() + 12);
    qToLittleEndian<quint32>(static_cast<quint32>(key.size()), inner.data() + 20);
    std::memcpy(inner.data() + InnerHeaderSize, key.constData(), static_cast<size_t>(key.size()));

    QByteArray entropy = deriveSessionEntropy(dbUuid, session);
    ScopedByteScrubber scrubEntropy{entropy};
    const QByteArray sessionTag = deriveSessionTag(entropy);

    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(inner.data());
    inBlob.cbData = static_cast<DWORD>(inner.size());

    DATA_BLOB entropyBlob{};
    entropyBlob.pbData = reinterpret_cast<BYTE*>(entropy.data());
    entropyBlob.cbData = static_cast<DWORD>(entropy.size());

    ScopedLocalFree protectedData;
    if (!CryptProtectData(&inBlob,
                          L"Qafl Quick Unlock",
                          &entropyBlob,
                          nullptr,
                          nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN,
                          &protectedData.blob)) {
        m_error = QObject::tr("Failed to seal Quick Unlock key with Windows DPAPI.");
        return false;
    }

    if (protectedData.blob.cbData == 0 || protectedData.blob.cbData > MaxSealedBlobBytes) {
        m_error = QObject::tr("Sealed Quick Unlock key exceeded size limits.");
        return false;
    }

    const QString dirPath = storageDirPath();
    QDir().mkpath(dirPath);
    SetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(dirPath).utf16()), FILE_ATTRIBUTE_HIDDEN);

    QByteArray filePayload;
    filePayload.resize(OuterHeaderSize + static_cast<qsizetype>(protectedData.blob.cbData));
    std::memcpy(filePayload.data(), SealedMagic, sizeof(SealedMagic));
    std::memcpy(filePayload.data() + 8, sessionTag.constData(), SessionTagSize);
    qToLittleEndian<qint64>(nowEpoch, filePayload.data() + 8 + SessionTagSize);
    qToLittleEndian<quint32>(static_cast<quint32>(protectedData.blob.cbData),
                             filePayload.data() + 8 + SessionTagSize + 8);
    std::memcpy(filePayload.data() + OuterHeaderSize, protectedData.blob.pbData, protectedData.blob.cbData);

    QSaveFile outFile(sealedFilePath(dbUuid));
    if (!outFile.open(QIODevice::WriteOnly) || outFile.write(filePayload) != filePayload.size() || !outFile.commit()) {
        m_error = QObject::tr("Failed to persist sealed Quick Unlock key.");
        return false;
    }

    m_lastOutcome = Outcome::Success;
    return true;
}

bool WindowsHello::unsealKey(const QUuid& dbUuid, QByteArray& keyOut, QString& errorOut, Outcome& outcomeOut) const
{
    keyOut.clear();
    errorOut.clear();
    outcomeOut = Outcome::Error;

    SealedFileHeader header;
    const LookupState state = inspectSealedKey(dbUuid, &header);
    if (state == LookupState::Expired) {
        outcomeOut = Outcome::Expired;
        errorOut = QObject::tr("Enter your master password to refresh Windows Hello.");
        return false;
    }
    if (state != LookupState::Valid) {
        outcomeOut = Outcome::Unavailable;
        errorOut = QObject::tr("Windows Hello key is not available for this session.");
        return false;
    }

    const SessionIdentity session = currentSession();
    QByteArray entropy = deriveSessionEntropy(dbUuid, session);
    ScopedByteScrubber scrubEntropy{entropy};

    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(header.dpapiCiphertext.data());
    inBlob.cbData = static_cast<DWORD>(header.dpapiCiphertext.size());

    DATA_BLOB entropyBlob{};
    entropyBlob.pbData = reinterpret_cast<BYTE*>(entropy.data());
    entropyBlob.cbData = static_cast<DWORD>(entropy.size());

    ScopedLocalFree decrypted;
    if (!CryptUnprotectData(
            &inBlob, nullptr, &entropyBlob, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &decrypted.blob)) {
        // Session entropy or user DPAPI mismatch -> remove stale/invalid blob.
        QFile::remove(sealedFilePath(dbUuid));
        outcomeOut = Outcome::Unavailable;
        errorOut = QObject::tr("Windows Hello session expired. Enter your master password.");
        return false;
    }

    if (!decrypted.blob.pbData || decrypted.blob.cbData < InnerHeaderSize) {
        QFile::remove(sealedFilePath(dbUuid));
        errorOut = QObject::tr("Stored Windows Hello data is corrupted.");
        return false;
    }

    const auto* ptr = reinterpret_cast<const char*>(decrypted.blob.pbData);
    if (std::memcmp(ptr, SealedMagic, sizeof(SealedMagic)) != 0) {
        QFile::remove(sealedFilePath(dbUuid));
        errorOut = QObject::tr("Stored Windows Hello data is invalid.");
        return false;
    }

    const quint32 version = qFromLittleEndian<quint32>(ptr + 8);
    const qint64 innerEpoch = qFromLittleEndian<qint64>(ptr + 12);
    const quint32 keyLen = qFromLittleEndian<quint32>(ptr + 20);
    if (version != SealedFormatVersion || innerEpoch != header.masterUnlockEpoch
        || keyLen == 0 || decrypted.blob.cbData != static_cast<DWORD>(InnerHeaderSize + keyLen)) {
        // Outer metadata tampered or malformed -> reject and delete blob immediately.
        QFile::remove(sealedFilePath(dbUuid));
        errorOut = QObject::tr("Stored Windows Hello data failed integrity verification.");
        return false;
    }

    if (isBalancedPresetActive()) {
        const qint64 age = currentEpochSeconds() - innerEpoch;
        if (age < 0 || age >= balancedReauthSeconds()) {
            outcomeOut = Outcome::Expired;
            errorOut = QObject::tr("Enter your master password to refresh Windows Hello.");
            return false;
        }
    }

    keyOut = QByteArray(ptr + InnerHeaderSize, static_cast<int>(keyLen));
    outcomeOut = Outcome::Success;
    return true;
}

void WindowsHello::requestKeyAsync(const QUuid& dbUuid,
                                   quintptr parentWindowId,
                                   const QString& promptMessage,
                                   RequestKeyCallback callback)
{
    if (!callback) {
        return;
    }

    const LookupState state = inspectSealedKey(dbUuid);
    if (state == LookupState::Expired) {
        m_lastOutcome = Outcome::Expired;
        m_error = QObject::tr("Enter your master password to refresh Windows Hello.");
        callback(Outcome::Expired, {}, m_error);
        return;
    }
    if (state != LookupState::Valid) {
        m_lastOutcome = Outcome::Unavailable;
        m_error = QObject::tr("Windows Hello key is not available for this session.");
        callback(Outcome::Unavailable, {}, m_error);
        return;
    }

    auto onConsentDone = [this, dbUuid, callback = std::move(callback)](Outcome consentOutcome,
                                                                        const QString& consentError) mutable {
        if (consentOutcome != Outcome::Success) {
            m_lastOutcome = consentOutcome;
            m_error = consentError;
            callback(consentOutcome, {}, consentError);
            return;
        }

        QByteArray key;
        QString unsealError;
        Outcome unsealOutcome = Outcome::Error;
        if (!unsealKey(dbUuid, key, unsealError, unsealOutcome)) {
            m_lastOutcome = unsealOutcome;
            m_error = unsealError;
            callback(unsealOutcome, {}, unsealError);
            return;
        }

        m_lastOutcome = Outcome::Success;
        m_error.clear();
        callback(Outcome::Success, key, {});
    };

    if (m_consentProvider) {
        m_consentProvider(parentWindowId, promptMessage, std::move(onConsentDone));
        return;
    }

    requestWinRtConsentAsync(parentWindowId, promptMessage, std::move(onConsentDone));
}

bool WindowsHello::getKey(const QUuid& dbUuid, QByteArray& key)
{
    key.clear();
    m_error.clear();

    bool completed = false;
    Outcome resultOutcome = Outcome::Error;
    QString resultError;
    QByteArray resultKey;

    QEventLoop loop;
    requestKeyAsync(dbUuid,
                    0,
                    {},
                    [&](Outcome outcome, const QByteArray& outKey, const QString& err) {
                        resultOutcome = outcome;
                        resultKey = outKey;
                        resultError = err;
                        completed = true;
                        if (loop.isRunning()) {
                            loop.quit();
                        }
                    });
    if (!completed && QCoreApplication::instance()) {
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    }

    m_lastOutcome = resultOutcome;
    m_error = resultError;
    if (resultOutcome == Outcome::Success) {
        key = resultKey;
        return true;
    }
    return false;
}

bool WindowsHello::hasKey(const QUuid& dbUuid) const
{
    return inspectSealedKey(dbUuid) == LookupState::Valid;
}

bool WindowsHello::needsMasterPasswordRefresh(const QUuid& dbUuid) const
{
    return inspectSealedKey(dbUuid) == LookupState::Expired;
}

void WindowsHello::reset(const QUuid& dbUuid)
{
    const QString path = sealedFilePath(dbUuid);
    if (!path.isEmpty()) {
        QFile::remove(path);
    }
}

void WindowsHello::reset()
{
    QDir dir(storageDirPath());
    if (!dir.exists()) {
        return;
    }
    const auto entries = dir.entryList({QStringLiteral("*.bin")}, QDir::Files | QDir::Hidden);
    for (const auto& name : entries) {
        dir.remove(name);
    }
}

void WindowsHello::setStorageDirForTesting(const QString& dirPath)
{
    m_storageDirOverride = dirPath;
}

void WindowsHello::setSessionProviderForTesting(SessionProvider provider)
{
    m_sessionProvider = std::move(provider);
}

void WindowsHello::setClockProviderForTesting(ClockProvider provider)
{
    m_clockProvider = std::move(provider);
}

void WindowsHello::setAvailabilityProviderForTesting(AvailabilityProvider provider)
{
    m_availabilityProvider = std::move(provider);
    m_availabilityCacheValid = false;
}

void WindowsHello::setConsentProviderForTesting(ConsentProvider provider)
{
    m_consentProvider = std::move(provider);
}
