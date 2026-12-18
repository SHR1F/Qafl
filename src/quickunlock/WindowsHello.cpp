/*
 *  Copyright (C) 2022 KeePassXC Team <team@keepassxc.org>
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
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
#include "WindowsHelloWinRt_p.h"

#include "core/Config.h"
#include "crypto/Random.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QtEndian>

#include <botan/aead.h>
#include <botan/kdf.h>
#include <botan/secmem.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include <ntsecapi.h>

struct WindowsHelloLifecycle
{
    mutable std::mutex mutex;
    bool instanceAlive = true;
    bool deliveryOpen = false;
    bool appClosed = false;
    QCoreApplication* app = nullptr;
    QObject* receiver = nullptr;
    std::vector<std::weak_ptr<QaflWinRtAbi::CancelToken>> activeTokens;
    std::vector<QPointer<QEventLoop>> activeWaitLoops;

    bool isInstanceAlive() const noexcept
    {
        std::lock_guard<std::mutex> lock(mutex);
        return instanceAlive;
    }

    bool isAliveForDelivery() const noexcept
    {
        std::lock_guard<std::mutex> lock(mutex);
        return instanceAlive && deliveryOpen;
    }

    QPointer<QObject> receiverSnapshot() const
    {
        std::lock_guard<std::mutex> lock(mutex);
        return (instanceAlive && deliveryOpen) ? QPointer<QObject>(receiver) : QPointer<QObject>();
    }

    void registerCancelToken(const std::shared_ptr<QaflWinRtAbi::CancelToken>& token)
    {
        if (!token) {
            return;
        }
        bool cancelImmediately = false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            activeTokens.erase(std::remove_if(activeTokens.begin(),
                                              activeTokens.end(),
                                              [](const std::weak_ptr<QaflWinRtAbi::CancelToken>& w) {
                                                  return w.expired();
                                              }),
                               activeTokens.end());
            if (!instanceAlive || appClosed) {
                cancelImmediately = true;
            } else {
                activeTokens.push_back(token);
            }
        }
        if (cancelImmediately) {
            token->cancel();
        }
    }

    void cancelMatchingTokens(const QUuid& dbUuid = {})
    {
        std::vector<std::shared_ptr<QaflWinRtAbi::CancelToken>> toCancel;
        {
            std::lock_guard<std::mutex> lock(mutex);
            activeTokens.erase(std::remove_if(activeTokens.begin(),
                                              activeTokens.end(),
                                              [&](const std::weak_ptr<QaflWinRtAbi::CancelToken>& w) {
                                                  auto sp = w.lock();
                                                  if (!sp) {
                                                      return true;
                                                  }
                                                  if (dbUuid.isNull() || sp->dbUuid == dbUuid) {
                                                      toCancel.push_back(std::move(sp));
                                                      return true;
                                                  }
                                                  return false;
                                              }),
                               activeTokens.end());
        }
        for (const auto& tok : toCancel) {
            tok->cancel();
        }
    }

    void registerWaitLoop(QEventLoop* loop)
    {
        if (!loop) {
            return;
        }
        std::lock_guard<std::mutex> lock(mutex);
        activeWaitLoops.erase(std::remove_if(activeWaitLoops.begin(),
                                             activeWaitLoops.end(),
                                             [](const QPointer<QEventLoop>& p) { return p.isNull(); }),
                              activeWaitLoops.end());
        activeWaitLoops.emplace_back(loop);
    }

    void unregisterWaitLoop(QEventLoop* loop)
    {
        std::lock_guard<std::mutex> lock(mutex);
        activeWaitLoops.erase(std::remove_if(activeWaitLoops.begin(),
                                             activeWaitLoops.end(),
                                             [loop](const QPointer<QEventLoop>& p) {
                                                 return p.isNull() || p.data() == loop;
                                             }),
                              activeWaitLoops.end());
    }

    static void quitLoops(const std::vector<QPointer<QEventLoop>>& loops)
    {
        for (const auto& loopPtr : loops) {
            if (loopPtr && loopPtr->isRunning()) {
                if (QThread::currentThread() == loopPtr->thread()) {
                    loopPtr->quit();
                } else {
                    QMetaObject::invokeMethod(loopPtr.data(), &QEventLoop::quit, Qt::QueuedConnection);
                }
            }
        }
    }

    void shutdownDeliveryForGuard(const QObject* guard)
    {
        std::vector<std::shared_ptr<QaflWinRtAbi::CancelToken>> toCancel;
        std::vector<QPointer<QEventLoop>> loopsToQuit;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (receiver != guard) {
                return;
            }
            deliveryOpen = false;
            appClosed = true;
            receiver = nullptr;
            for (const auto& w : activeTokens) {
                if (auto sp = w.lock()) {
                    toCancel.push_back(std::move(sp));
                }
            }
            activeTokens.clear();
            loopsToQuit = std::move(activeWaitLoops);
            activeWaitLoops.clear();
        }
        for (const auto& tok : toCancel) {
            tok->cancel();
        }
        quitLoops(loopsToQuit);
    }

    void shutdownDelivery()
    {
        std::vector<std::shared_ptr<QaflWinRtAbi::CancelToken>> toCancel;
        std::vector<QPointer<QEventLoop>> loopsToQuit;
        {
            std::lock_guard<std::mutex> lock(mutex);
            deliveryOpen = false;
            appClosed = true;
            receiver = nullptr;
            for (const auto& w : activeTokens) {
                if (auto sp = w.lock()) {
                    toCancel.push_back(std::move(sp));
                }
            }
            activeTokens.clear();
            loopsToQuit = std::move(activeWaitLoops);
            activeWaitLoops.clear();
        }
        for (const auto& tok : toCancel) {
            tok->cancel();
        }
        quitLoops(loopsToQuit);
    }

    static bool postToMainThread(const std::shared_ptr<WindowsHelloLifecycle>& self, std::function<void()> fn)
    {
        if (!self || !fn) {
            return false;
        }
        // Hold mutex across the QMetaObject::invokeMethod() call so DeliveryGuard::~DeliveryGuard()
        // cannot finish destroying the QObject while postEvent() is in flight.
        std::lock_guard<std::mutex> lock(self->mutex);
        if (!self->instanceAlive || !self->deliveryOpen || !self->receiver) {
            return false;
        }
        return QMetaObject::invokeMethod(
            self->receiver,
            [self, fn = std::move(fn)]() mutable {
                if (!self->isAliveForDelivery()) {
                    return;
                }
                fn();
            },
            Qt::QueuedConnection);
    }
};

namespace
{
    using namespace QaflWinRtAbi;

    constexpr char HelloBoundMagic[8] = {'Q', 'H', 'W', '2', 'H', 'B', '0', '2'};
    constexpr char LegacyMagic[8] = {'Q', 'A', 'F', 'L', 'W', 'H', '0', '1'};
    constexpr quint32 HelloBoundVersion = 2;
    constexpr int ChallengeSize = 32;
    constexpr int NonceSize = 12;
    constexpr int GcmTagSize = 16;
    constexpr int SessionTagSize = 32;
    constexpr quint32 MaxSealedBlobBytes = 1024 * 1024; // 1 MiB safety cap
    constexpr qint64 AvailabilityCacheTtlSeconds = 30;
    constexpr DWORD CreateAndSignTotalTimeoutMs = 260000;
    constexpr DWORD SignOnlyTotalTimeoutMs = 140000;
    constexpr wchar_t HelloKeyName[] = L"qafl_winhello_v2";
    constexpr char HkdfInfoPrefix[] = "Qafl WindowsHello v2";
    constexpr char HkdfInfoSeparator[] = ":";
    constexpr char HkdfSalt[] = "Qafl WindowsHello v2 ciphersalt";

    class DeliveryGuard final : public QObject
    {
    public:
        DeliveryGuard(std::shared_ptr<WindowsHelloLifecycle> lifecycle, QCoreApplication* app)
            : QObject(app)
            , m_lifecycle(std::move(lifecycle))
        {
            connect(app, &QCoreApplication::aboutToQuit, this, [this] {
                if (m_lifecycle) {
                    m_lifecycle->shutdownDelivery();
                }
            });
        }

        ~DeliveryGuard() override
        {
            if (m_lifecycle) {
                m_lifecycle->shutdownDeliveryForGuard(this);
            }
        }

    private:
        std::shared_ptr<WindowsHelloLifecycle> m_lifecycle;
    };

    std::mutex& postRoutineMutex()
    {
        static std::mutex m;
        return m;
    }

    std::vector<std::weak_ptr<WindowsHelloLifecycle>>& trackedLifecycles()
    {
        static std::vector<std::weak_ptr<WindowsHelloLifecycle>> list;
        return list;
    }

    QCoreApplication*& postRoutineRegisteredApp()
    {
        static QCoreApplication* app = nullptr;
        return app;
    }

    void shutdownAllLifecyclesOnAppExit()
    {
        std::vector<std::shared_ptr<WindowsHelloLifecycle>> live;
        {
            std::lock_guard<std::mutex> lock(postRoutineMutex());
            postRoutineRegisteredApp() = nullptr;
            auto& list = trackedLifecycles();
            for (const auto& w : list) {
                if (auto sp = w.lock()) {
                    live.push_back(std::move(sp));
                }
            }
            list.clear();
        }
        for (const auto& sp : live) {
            sp->shutdownDelivery();
        }
    }

    void trackLifecycleForAppExit(const std::shared_ptr<WindowsHelloLifecycle>& lifecycle, QCoreApplication* app)
    {
        std::lock_guard<std::mutex> lock(postRoutineMutex());
        auto& list = trackedLifecycles();
        list.erase(std::remove_if(list.begin(),
                                  list.end(),
                                  [](const std::weak_ptr<WindowsHelloLifecycle>& w) { return w.expired(); }),
                   list.end());
        list.push_back(lifecycle);
        if (postRoutineRegisteredApp() != app) {
            postRoutineRegisteredApp() = app;
            qAddPostRoutine(&shutdownAllLifecyclesOnAppExit);
        }
    }

    // Zeroes a QByteArray in place ONLY when it is detached (never triggers Qt COW detach/allocation
    // inside a noexcept destructor).
    void scrubQByteArrayInPlace(QByteArray& bytes) noexcept
    {
        if (!bytes.isEmpty() && bytes.isDetached()) {
            SecureZeroMemory(bytes.data(), static_cast<SIZE_T>(bytes.size()));
        }
        bytes.clear();
    }

    struct ScopedByteScrubber
    {
        QByteArray& bytes;
        ~ScopedByteScrubber() noexcept
        {
            scrubQByteArrayInPlace(bytes);
        }
    };

    struct ScopedHandle
    {
        HANDLE handle = nullptr;
        ~ScopedHandle() noexcept
        {
            if (handle) {
                CloseHandle(handle);
            }
        }
    };

    bool resolveWindowId(quintptr parentWindowId, WindowId& out) noexcept
    {
        out.Value = 0;
        if (parentWindowId == 0) {
            return false;
        }
        HWND hwnd = reinterpret_cast<HWND>(parentWindowId);
        if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
            return false;
        }
        using GetWindowIdFromWindowFn = HRESULT(WINAPI*)(HWND, WindowId*);
        static const GetWindowIdFromWindowFn fn = []() -> GetWindowIdFromWindowFn {
            HMODULE mod = LoadLibraryExW(L"Windows.UI.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!mod) {
                return nullptr;
            }
            return reinterpret_cast<GetWindowIdFromWindowFn>(
                reinterpret_cast<void*>(GetProcAddress(mod, "GetWindowIdFromWindow")));
        }();
        if (!fn) {
            return false;
        }
        WindowId id{};
        if (FAILED(fn(hwnd, &id)) || id.Value == 0) {
            return false;
        }
        out = id;
        return true;
    }

    // Brings the Windows Hello credential dialog to the foreground on Windows 10 / older Windows 11
    // builds where window-parented KeyCredential APIs are not available.
    void queueSecurityPromptFocus(std::shared_ptr<WindowsHelloLifecycle> lifecycle,
                                  std::shared_ptr<std::atomic<bool>> done,
                                  int attempt = 0)
    {
        if (!lifecycle || (done && done->load(std::memory_order_acquire))) {
            return;
        }
        WindowsHelloLifecycle::postToMainThread(
            lifecycle, [lifecycle, done = std::move(done), attempt]() mutable {
                if (!lifecycle || (done && done->load(std::memory_order_acquire))) {
                    return;
                }
                QPointer<QObject> ctx = lifecycle->receiverSnapshot();
                if (!ctx) {
                    return;
                }
                QTimer::singleShot(attempt == 0 ? 350 : 500, ctx, [lifecycle, done = std::move(done), attempt]() mutable {
                    if (!lifecycle || !lifecycle->isAliveForDelivery()
                        || (done && done->load(std::memory_order_acquire))) {
                        return;
                    }
                    HWND hWnd = FindWindowW(L"Credential Dialog Xaml Host", nullptr);
                    if (hWnd) {
                        SetForegroundWindow(hWnd);
                    } else if (attempt < 3) {
                        queueSecurityPromptFocus(std::move(lifecycle), std::move(done), attempt + 1);
                    }
                });
            });
    }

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

    QByteArray readAllFileBytes(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return file.readAll();
    }

    void secureDelete(const QString& pathConst)
    {
        const QString path = pathConst;
        if (path.isEmpty() || !QFileInfo::exists(path)) {
            return;
        }
        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            const qint64 sz = file.size();
            if (sz > 0) {
                QByteArray zeros;
                zeros.fill('\0', 8192);
                qint64 remaining = sz;
                while (remaining > 0) {
                    const qint64 chunk = qMin<qint64>(remaining, zeros.size());
                    if (file.write(zeros.constData(), chunk) != chunk) {
                        break;
                    }
                    remaining -= chunk;
                }
                file.flush();
            }
            file.close();
        }
        QFile::remove(path);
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

        DWORD sidBufLen = 0;
        GetTokenInformation(token.handle, TokenLogonSid, nullptr, 0, &sidBufLen);
        if (sidBufLen > 0 && sidBufLen <= 4096) {
            std::vector<BYTE> sidBuf(sidBufLen);
            if (GetTokenInformation(token.handle, TokenLogonSid, sidBuf.data(), sidBufLen, &sidBufLen)) {
                auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(sidBuf.data());
                if (groups->GroupCount > 0 && groups->Groups[0].Sid && IsValidSid(groups->Groups[0].Sid)) {
                    const DWORD len = GetLengthSid(groups->Groups[0].Sid);
                    identity.logonSid =
                        QByteArray(reinterpret_cast<const char*>(groups->Groups[0].Sid), static_cast<int>(len));
                }
            }
        }

        return identity;
    }

    Botan::secure_vector<uint8_t> deriveWrappingKeySecure(const QByteArray& signature, const QUuid& dbUuid)
    {
        QByteArray info;
        info.append(HkdfInfoPrefix);
        info.append(HkdfInfoSeparator);
        info.append(dbUuid.toString(QUuid::Id128).toUtf8());
        try {
            auto hkdf = Botan::KDF::create_or_throw("HKDF(SHA-256)");
            const auto saltSpan =
                std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(HkdfSalt), std::strlen(HkdfSalt));
            const auto infoSpan = std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(info.constData()),
                                                           static_cast<size_t>(info.size()));
            const auto sigSpan = std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(signature.constData()),
                                                          static_cast<size_t>(signature.size()));
            return hkdf->derive_key(32, sigSpan, saltSpan, infoSpan);
        } catch (...) {
            return {};
        }
    }

    bool encryptWithWrappingKeySecure(const Botan::secure_vector<uint8_t>& wrappingKey,
                                      const QByteArray& associatedData,
                                      const QByteArray& nonce,
                                      QByteArrayView plaintext,
                                      QByteArray& ciphertextOut)
    {
        ciphertextOut.clear();
        if (wrappingKey.size() != 32 || nonce.size() != NonceSize) {
            return false;
        }
        try {
            auto cipher = Botan::AEAD_Mode::create_or_throw("AES-256/GCM", Botan::Cipher_Dir::Encryption);
            cipher->set_key(wrappingKey);
            cipher->set_associated_data(
                std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(associatedData.constData()),
                                         static_cast<size_t>(associatedData.size())));
            cipher->start(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(nonce.constData()),
                                                   static_cast<size_t>(nonce.size())));
            Botan::secure_vector<uint8_t> buf(
                reinterpret_cast<const uint8_t*>(plaintext.constData()),
                reinterpret_cast<const uint8_t*>(plaintext.constData()) + plaintext.size());
            cipher->finish(buf);
            ciphertextOut = QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<int>(buf.size()));
            if (static_cast<int>(cipher->tag_size()) != GcmTagSize) {
                ciphertextOut.clear();
                return false;
            }
            return true;
        } catch (...) {
            ciphertextOut.clear();
            return false;
        }
    }

    bool decryptWithWrappingKeySecure(const Botan::secure_vector<uint8_t>& wrappingKey,
                                      const QByteArray& associatedData,
                                      const QByteArray& nonce,
                                      const QByteArray& ciphertext,
                                      QByteArray& plaintextOut)
    {
        plaintextOut.clear();
        if (wrappingKey.size() != 32 || nonce.size() != NonceSize || ciphertext.size() < GcmTagSize) {
            return false;
        }
        try {
            auto cipher = Botan::AEAD_Mode::create_or_throw("AES-256/GCM", Botan::Cipher_Dir::Decryption);
            cipher->set_key(wrappingKey);
            cipher->set_associated_data(
                std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(associatedData.constData()),
                                         static_cast<size_t>(associatedData.size())));
            cipher->start(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(nonce.constData()),
                                                   static_cast<size_t>(nonce.size())));
            Botan::secure_vector<uint8_t> buf(
                reinterpret_cast<const uint8_t*>(ciphertext.constData()),
                reinterpret_cast<const uint8_t*>(ciphertext.constData()) + ciphertext.size());
            cipher->finish(buf);
            plaintextOut = QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<int>(buf.size()));
            return true;
        } catch (...) {
            plaintextOut.clear();
            return false;
        }
    }

    bool queryWinRtAvailabilityBlocking()
    {
        struct AvailabilityState
        {
            std::atomic<bool> available{false};
            HANDLE event = nullptr;
            CancelToken cancelToken;

            AvailabilityState()
                : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
            {
            }
            ~AvailabilityState()
            {
                if (event) {
                    CloseHandle(event);
                    event = nullptr;
                }
            }
            AvailabilityState(const AvailabilityState&) = delete;
            AvailabilityState& operator=(const AvailabilityState&) = delete;
        };

        auto workerState = std::make_shared<AvailabilityState>();
        if (!workerState->event) {
            return false;
        }

        try {
            std::thread([workerState]() {
                try {
                    // ScopedRoInit MUST outlive every ComPtr in this scope.
                    ScopedRoInit roInit(RO_INIT_MULTITHREADED);
                    if (roInit.ok()) {
                        FastPassHString managerClass(L"Windows.Security.Credentials.KeyCredentialManager");
                        ComPtr<IKeyCredentialManagerStatics> statics;
                        if (managerClass.ok()
                            && SUCCEEDED(RoGetActivationFactory(
                                managerClass.get(), kIidKeyCredentialManagerStatics, statics.putVoid()))
                            && statics) {
                            ComPtr<IAsyncOp<uint8_t>> op;
                            if (SUCCEEDED(statics->lpVtbl->IsSupportedAsync(statics.get(), op.put())) && op) {
                                uint8_t supported = 0;
                                if (waitForAsyncOpBlocking<uint8_t>(op.get(),
                                                                    kIidAsyncOpBooleanHandler,
                                                                    2000,
                                                                    supported,
                                                                    workerState->cancelToken.event)
                                    == AsyncWaitStatus::Completed) {
                                    workerState->available.store(supported != 0, std::memory_order_release);
                                }
                            }
                        }
                    }
                } catch (...) {
                    workerState->available.store(false, std::memory_order_release);
                }
                SetEvent(workerState->event);
            }).detach();
        } catch (...) {
            return false;
        }

        if (WaitForSingleObject(workerState->event, 2500) != WAIT_OBJECT_0) {
            workerState->cancelToken.cancel();
            return false;
        }
        return workerState->available.load(std::memory_order_acquire);
    }

    // Production consent comes from the RequestSignAsync prompt itself; there is no
    // separate UserConsentVerifier verification step any more (that prompt alone
    // gated decryption only as UI, without binding the key to Hello).

    bool bufferToBytes(IBuffer* buffer, QByteArray& out)
    {
        out.clear();
        if (!buffer) {
            return false;
        }
        UINT32 capacity = 0;
        UINT32 length = 0;
        if (FAILED(buffer->lpVtbl->get_Capacity(buffer, &capacity))
            || FAILED(buffer->lpVtbl->get_Length(buffer, &length)) || length == 0 || length > capacity
            || length > MaxSealedBlobBytes) {
            return false;
        }
        ComPtr<IBufferByteAccess> byteAccess;
        const HRESULT hrQ = buffer->lpVtbl->QueryInterface(buffer, kIidBufferByteAccess, byteAccess.putVoid());
        if (FAILED(hrQ) || !byteAccess) {
            return false;
        }
        BYTE* raw = nullptr;
        const HRESULT hrB = byteAccess->lpVtbl->Buffer(byteAccess.get(), &raw);
        if (FAILED(hrB) || !raw) {
            return false;
        }
        out = QByteArray(reinterpret_cast<const char*>(raw), static_cast<int>(length));
        return true;
    }

    // Real Windows Hello signer (KeyCredentialManager OpenAsync / RequestCreateAsync + RequestSignAsync).
    // Must run on a worker thread (MTA). Every COM interface is RAII-owned via ComPtr<T> declared
    // after ScopedRoInit so nothing can leak or double-Release, and no exception can escape.
    WindowsHello::SignResult signWithKeyCredentialSync(const QByteArray& challenge,
                                                       bool allowCreate,
                                                       quintptr parentWindowId,
                                                       const std::shared_ptr<CancelToken>& cancelToken = {},
                                                       DWORD totalTimeoutMs = 0)
    {
        WindowsHello::SignResult result;
        const DWORD effectiveTotalMs =
            totalTimeoutMs > 0 ? totalTimeoutMs : (allowCreate ? CreateAndSignTotalTimeoutMs : SignOnlyTotalTimeoutMs);
        const ULONGLONG deadlineTick = GetTickCount64() + effectiveTotalMs;
        HANDLE cancelEvent = cancelToken ? cancelToken->event : nullptr;

        auto isCanceled = [&]() -> bool { return cancelToken && cancelToken->isCanceled(); };
        auto remainingMs = [&](DWORD stepCapMs) -> DWORD {
            const ULONGLONG now = GetTickCount64();
            if (now >= deadlineTick) {
                return 0;
            }
            const ULONGLONG rem = deadlineTick - now;
            return rem < stepCapMs ? static_cast<DWORD>(rem) : stepCapMs;
        };

        try {
            if (isCanceled()) {
                result.userCanceled = true;
                return result;
            }
            if (challenge.isEmpty() || challenge.size() > MaxSealedBlobBytes) {
                result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                return result;
            }

            ScopedRoInit roInit(RO_INIT_MULTITHREADED);
            if (!roInit.ok()) {
                result.error = QObject::tr("Could not initialize Windows Hello.");
                return result;
            }

            FastPassHString managerClass(L"Windows.Security.Credentials.KeyCredentialManager");
            if (!managerClass.ok()) {
                result.error = QObject::tr("Could not initialize Windows Hello.");
                return result;
            }

            ComPtr<IKeyCredentialManagerStatics> statics;
            if (FAILED(RoGetActivationFactory(managerClass.get(), kIidKeyCredentialManagerStatics, statics.putVoid()))
                || !statics) {
                result.error = QObject::tr("Could not initialize Windows Hello.");
                return result;
            }

            FastPassHString keyName(HelloKeyName);
            if (!keyName.ok()) {
                result.error = QObject::tr("Could not initialize Windows Hello.");
                return result;
            }

            WindowId windowId{};
            const bool hasWindowId = resolveWindowId(parentWindowId, windowId);

            auto openExistingCredential =
                [&](ComPtr<IKeyCredential>& outCred, KeyCredentialStatus& outStatus, AsyncWaitStatus& waitOut) -> bool {
                outCred.reset();
                outStatus = CredStatus_UnknownError;
                waitOut = AsyncWaitStatus::Error;
                if (isCanceled()) {
                    waitOut = AsyncWaitStatus::Canceled;
                    return false;
                }
                const DWORD stepMs = remainingMs(15000);
                if (stepMs == 0) {
                    waitOut = AsyncWaitStatus::TimedOut;
                    return false;
                }
                ComPtr<IAsyncOp<IKeyCredentialRetrievalResult*>> openOp;
                if (FAILED(statics->lpVtbl->OpenAsync(statics.get(), keyName.get(), openOp.put())) || !openOp) {
                    return false;
                }
                ComPtr<IKeyCredentialRetrievalResult> openRetrieval;
                waitOut = waitForAsyncOpComPtr(
                    openOp.get(), kIidAsyncOpKeyCredentialRetrievalHandler, stepMs, openRetrieval, cancelEvent);
                if (waitOut != AsyncWaitStatus::Completed) {
                    return false;
                }
                if (FAILED(openRetrieval->lpVtbl->get_Status(openRetrieval.get(), &outStatus))) {
                    return false;
                }
                if (outStatus == CredStatus_Success) {
                    if (FAILED(openRetrieval->lpVtbl->get_Credential(openRetrieval.get(), outCred.put())) || !outCred) {
                        outStatus = CredStatus_UnknownError;
                        return false;
                    }
                }
                return true;
            };

            // Try OpenAsync first so routine unlocks never invoke RequestCreateAsync.
            ComPtr<IKeyCredential> credential;
            KeyCredentialStatus openStatus = CredStatus_UnknownError;
            AsyncWaitStatus openWait = AsyncWaitStatus::Error;
            if (!openExistingCredential(credential, openStatus, openWait)) {
                if (openWait == AsyncWaitStatus::Canceled) {
                    result.userCanceled = true;
                } else if (openWait == AsyncWaitStatus::TimedOut) {
                    result.error = QObject::tr("Windows Hello timed out.");
                } else {
                    result.error = QObject::tr("Could not access Windows Hello.");
                }
                return result;
            }

            if (openStatus == CredStatus_NotFound) {
                if (!allowCreate) {
                    result.keyNotFound = true;
                    result.error = QObject::tr("Your Windows Hello key is no longer available.");
                    return result;
                }
                if (isCanceled()) {
                    result.userCanceled = true;
                    return result;
                }

                // Prefer window-parented creation on Windows 11 24H2+; fall back to RequestCreateAsync
                // if window-parented creation fails synchronously or with a window/interop error.
                ComPtr<IKeyCredentialRetrievalResult> createRetrieval;
                AsyncWaitStatus createWait = AsyncWaitStatus::Error;
                HRESULT createErrorCode = S_OK;
                bool triedWindowCreate = false;
                if (hasWindowId) {
                    const DWORD winStepMs = remainingMs(120000);
                    if (winStepMs == 0) {
                        result.error = QObject::tr("Windows Hello timed out.");
                        return result;
                    }
                    ComPtr<IKeyCredentialManagerCreateWithWindowStatics> createWithWindow;
                    if (SUCCEEDED(statics->lpVtbl->QueryInterface(
                            statics.get(), kIidKeyCredentialManagerCreateWithWindowStatics, createWithWindow.putVoid()))
                        && createWithWindow) {
                        ComPtr<IAsyncOp<IKeyCredentialRetrievalResult*>> winCreateOp;
                        if (SUCCEEDED(createWithWindow->lpVtbl->RequestCreateForWindowAsync(createWithWindow.get(),
                                                                                            windowId,
                                                                                            keyName.get(),
                                                                                            CredCreate_FailIfExists,
                                                                                            winCreateOp.put()))
                            && winCreateOp) {
                            triedWindowCreate = true;
                            createWait = waitForAsyncOpComPtr(winCreateOp.get(),
                                                              kIidAsyncOpKeyCredentialRetrievalHandler,
                                                              winStepMs,
                                                              createRetrieval,
                                                              cancelEvent,
                                                              &createErrorCode);
                        }
                    }
                }
                if (!triedWindowCreate
                    || (createWait == AsyncWaitStatus::Error && isWindowInteropFallbackError(createErrorCode))) {
                    if (isCanceled()) {
                        result.userCanceled = true;
                        return result;
                    }
                    const DWORD fallbackStepMs = remainingMs(120000);
                    if (fallbackStepMs == 0) {
                        result.error = QObject::tr("Windows Hello timed out.");
                        return result;
                    }
                    ComPtr<IAsyncOp<IKeyCredentialRetrievalResult*>> createOp;
                    const HRESULT hrCreate = statics->lpVtbl->RequestCreateAsync(
                        statics.get(), keyName.get(), CredCreate_FailIfExists, createOp.put());
                    if (FAILED(hrCreate) || !createOp) {
                        result.error = QObject::tr("Failed to create Windows Hello credential.");
                        return result;
                    }
                    createWait = waitForAsyncOpComPtr(createOp.get(),
                                                      kIidAsyncOpKeyCredentialRetrievalHandler,
                                                      fallbackStepMs,
                                                      createRetrieval,
                                                      cancelEvent);
                }
                if (createWait == AsyncWaitStatus::Canceled) {
                    result.userCanceled = true;
                    return result;
                }
                if (createWait == AsyncWaitStatus::TimedOut) {
                    result.error = QObject::tr("Windows Hello timed out.");
                    return result;
                }
                if (createWait != AsyncWaitStatus::Completed || !createRetrieval) {
                    result.error = QObject::tr("Failed to create Windows Hello credential.");
                    return result;
                }

                KeyCredentialStatus createStatus = CredStatus_UnknownError;
                createRetrieval->lpVtbl->get_Status(createRetrieval.get(), &createStatus);
                if (createStatus == CredStatus_Success) {
                    createRetrieval->lpVtbl->get_Credential(createRetrieval.get(), credential.put());
                } else if (createStatus == CredStatus_CredentialAlreadyExists) {
                    // Concurrent creation race: open the existing credential cleanly.
                    KeyCredentialStatus retryStatus = CredStatus_UnknownError;
                    AsyncWaitStatus retryWait = AsyncWaitStatus::Error;
                    if (!openExistingCredential(credential, retryStatus, retryWait)
                        || retryStatus != CredStatus_Success) {
                        if (retryWait == AsyncWaitStatus::Canceled) {
                            result.userCanceled = true;
                        } else if (retryWait == AsyncWaitStatus::TimedOut) {
                            result.error = QObject::tr("Windows Hello timed out.");
                        } else {
                            result.error = QObject::tr("Failed to open Windows Hello credential.");
                        }
                        return result;
                    }
                } else if (createStatus == CredStatus_UserCanceled || createStatus == CredStatus_UserPrefersPassword) {
                    result.userCanceled = true;
                    return result;
                } else if (createStatus == CredStatus_SecurityDeviceLocked) {
                    result.error = QObject::tr("Windows Hello is locked on this device.");
                    return result;
                } else {
                    result.error = QObject::tr("Failed to create Windows Hello credential.");
                    return result;
                }
            } else if (openStatus == CredStatus_UserCanceled || openStatus == CredStatus_UserPrefersPassword) {
                result.userCanceled = true;
                return result;
            } else if (openStatus == CredStatus_SecurityDeviceLocked) {
                result.error = QObject::tr("Windows Hello is locked on this device.");
                return result;
            } else if (openStatus != CredStatus_Success) {
                result.error = QObject::tr("Could not access Windows Hello.");
                return result;
            }

            if (!credential) {
                result.error = QObject::tr("Failed to open Windows Hello credential.");
                return result;
            }
            if (isCanceled()) {
                result.userCanceled = true;
                return result;
            }

            // Build IBuffer from challenge via CryptographicBuffer.CreateFromByteArray.
            FastPassHString cryptoClass(L"Windows.Security.Cryptography.CryptographicBuffer");
            ComPtr<ICryptographicBufferStatics> cryptoStatics;
            if (!cryptoClass.ok()
                || FAILED(RoGetActivationFactory(
                    cryptoClass.get(), kIidCryptographicBufferStatics, cryptoStatics.putVoid()))
                || !cryptoStatics) {
                result.error = QObject::tr("Could not initialize Windows Hello.");
                return result;
            }

            ComPtr<IBuffer> challengeBuffer;
            const HRESULT hrBuf = cryptoStatics->lpVtbl->CreateFromByteArray(
                cryptoStatics.get(),
                static_cast<UINT32>(challenge.size()),
                reinterpret_cast<BYTE*>(const_cast<char*>(challenge.data())),
                challengeBuffer.put());
            if (FAILED(hrBuf) || !challengeBuffer) {
                result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                return result;
            }

            // Prefer window-parented RequestSignForWindowAsync on Windows 11 24H2+; fall back to
            // RequestSignAsync only if window-parented signing fails synchronously or with a window/interop error.
            ComPtr<IKeyCredentialOperationResult> opResult;
            AsyncWaitStatus signWait = AsyncWaitStatus::Error;
            HRESULT signErrorCode = S_OK;
            bool triedWindowSign = false;
            if (hasWindowId) {
                const DWORD winStepMs = remainingMs(120000);
                if (winStepMs == 0) {
                    result.error = QObject::tr("Windows Hello timed out.");
                    return result;
                }
                ComPtr<IKeyCredentialWithWindow> signWithWindow;
                if (SUCCEEDED(credential->lpVtbl->QueryInterface(
                        credential.get(), kIidKeyCredentialWithWindow, signWithWindow.putVoid()))
                    && signWithWindow) {
                    ComPtr<IAsyncOp<IKeyCredentialOperationResult*>> winSignOp;
                    if (SUCCEEDED(signWithWindow->lpVtbl->RequestSignForWindowAsync(
                            signWithWindow.get(), windowId, challengeBuffer.get(), winSignOp.put()))
                        && winSignOp) {
                        triedWindowSign = true;
                        signWait = waitForAsyncOpComPtr(winSignOp.get(),
                                                        kIidAsyncOpKeyCredentialOperationHandler,
                                                        winStepMs,
                                                        opResult,
                                                        cancelEvent,
                                                        &signErrorCode);
                    }
                }
            }
            if (!triedWindowSign
                || (signWait == AsyncWaitStatus::Error && isWindowInteropFallbackError(signErrorCode))) {
                if (isCanceled()) {
                    result.userCanceled = true;
                    return result;
                }
                const DWORD fallbackStepMs = remainingMs(120000);
                if (fallbackStepMs == 0) {
                    result.error = QObject::tr("Windows Hello timed out.");
                    return result;
                }
                ComPtr<IAsyncOp<IKeyCredentialOperationResult*>> signOp;
                const HRESULT hrSign =
                    credential->lpVtbl->RequestSignAsync(credential.get(), challengeBuffer.get(), signOp.put());
                if (FAILED(hrSign) || !signOp) {
                    result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                    return result;
                }
                signWait = waitForAsyncOpComPtr(
                    signOp.get(), kIidAsyncOpKeyCredentialOperationHandler, fallbackStepMs, opResult, cancelEvent);
            }
            if (signWait == AsyncWaitStatus::Canceled) {
                result.userCanceled = true;
                return result;
            }
            if (signWait == AsyncWaitStatus::TimedOut) {
                result.error = QObject::tr("Windows Hello timed out.");
                return result;
            }
            if (signWait != AsyncWaitStatus::Completed || !opResult) {
                result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                return result;
            }

            KeyCredentialStatus signStatus = CredStatus_UnknownError;
            opResult->lpVtbl->get_Status(opResult.get(), &signStatus);
            if (signStatus != CredStatus_Success) {
                if (signStatus == CredStatus_UserCanceled || signStatus == CredStatus_UserPrefersPassword) {
                    result.userCanceled = true;
                } else if (signStatus == CredStatus_NotFound) {
                    result.keyNotFound = true;
                    result.error = QObject::tr("Your Windows Hello key is no longer available.");
                } else if (signStatus == CredStatus_SecurityDeviceLocked) {
                    result.error = QObject::tr("Windows Hello is locked on this device.");
                } else {
                    result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                }
                return result;
            }

            ComPtr<IBuffer> sigBuffer;
            const HRESULT hrGet = opResult->lpVtbl->get_Result(opResult.get(), sigBuffer.put());
            if (FAILED(hrGet) || !sigBuffer) {
                result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                return result;
            }
            QByteArray signature;
            if (!bufferToBytes(sigBuffer.get(), signature) || signature.isEmpty()) {
                result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                return result;
            }

            result.ok = true;
            result.signature = std::move(signature);
            return result;
        } catch (...) {
            scrubQByteArrayInPlace(result.signature);
            result = WindowsHello::SignResult{};
            result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            return result;
        }
    }
} // namespace

WindowsHello::WindowsHello()
    : m_lifecycle(std::make_shared<WindowsHelloLifecycle>())
{
    ensureDeliveryGuard();
}

WindowsHello::~WindowsHello()
{
    if (!m_lifecycle) {
        return;
    }
    QObject* guardToDeleteOnThisThread = nullptr;
    std::vector<std::shared_ptr<CancelToken>> toCancel;
    std::vector<QPointer<QEventLoop>> loopsToQuit;
    {
        std::lock_guard<std::mutex> lock(m_lifecycle->mutex);
        m_lifecycle->instanceAlive = false;
        m_lifecycle->deliveryOpen = false;
        QObject* guard = m_lifecycle->receiver;
        m_lifecycle->receiver = nullptr;
        m_lifecycle->app = nullptr;
        if (guard) {
            if (QThread::currentThread() == guard->thread()) {
                guardToDeleteOnThisThread = guard;
            } else {
                // Safe under lock: DeliveryGuard::~DeliveryGuard() blocks on m_lifecycle->mutex
                // before ~QObject() finishes, so guard cannot be destroyed during deleteLater().
                guard->deleteLater();
            }
        }
        for (const auto& w : m_lifecycle->activeTokens) {
            if (auto sp = w.lock()) {
                toCancel.push_back(std::move(sp));
            }
        }
        m_lifecycle->activeTokens.clear();
        loopsToQuit = std::move(m_lifecycle->activeWaitLoops);
        m_lifecycle->activeWaitLoops.clear();
    }
    for (const auto& tok : toCancel) {
        tok->cancel();
    }
    WindowsHelloLifecycle::quitLoops(loopsToQuit);
    delete guardToDeleteOnThisThread;
}

bool WindowsHello::ensureDeliveryGuard() const
{
    if (!m_lifecycle) {
        return false;
    }
    QCoreApplication* app = QCoreApplication::instance();
    if (!app) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(m_lifecycle->mutex);
        if (!m_lifecycle->instanceAlive) {
            return false;
        }
        if (m_lifecycle->app == app) {
            if (m_lifecycle->deliveryOpen && m_lifecycle->receiver) {
                return true;
            }
            if (m_lifecycle->appClosed) {
                return false;
            }
        }
    }

    if (QThread::currentThread() != app->thread()) {
        return false;
    }

    auto* guard = new DeliveryGuard(m_lifecycle, app);
    DeliveryGuard* redundantGuard = nullptr;
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(m_lifecycle->mutex);
        if (!m_lifecycle->instanceAlive) {
            redundantGuard = guard;
        } else if (m_lifecycle->app == app && (m_lifecycle->receiver || m_lifecycle->appClosed)) {
            redundantGuard = guard;
            ok = m_lifecycle->deliveryOpen && m_lifecycle->receiver != nullptr;
        } else {
            m_lifecycle->app = app;
            m_lifecycle->receiver = guard;
            m_lifecycle->deliveryOpen = true;
            m_lifecycle->appClosed = false;
            ok = true;
        }
    }
    delete redundantGuard;
    if (!ok) {
        return false;
    }
    trackLifecycleForAppExit(m_lifecycle, app);
    return true;
}

WindowsHello::SessionIdentity WindowsHello::currentSession() const
{
    try {
        if (m_sessionProvider) {
            return m_sessionProvider();
        }
        return queryCurrentWindowsSession();
    } catch (...) {
        return {};
    }
}

qint64 WindowsHello::currentEpochSeconds() const
{
    try {
        if (m_clockProvider) {
            return m_clockProvider();
        }
        return QDateTime::currentSecsSinceEpoch();
    } catch (...) {
        return QDateTime::currentSecsSinceEpoch();
    }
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

// GCM associated data: binds the ciphertext to its vault and to every header field the unlock
// policy relies on (format version, enroll time for the Balanced expiry, Windows session tag,
// challenge), so none of them can be edited on disk without decryption failing.
QByteArray WindowsHello::blobAssociatedData(const QUuid& dbUuid,
                                            qint64 masterUnlockEpoch,
                                            const QByteArray& sessionTag,
                                            const QByteArray& challenge)
{
    QByteArray aad;
    aad.append(HelloBoundMagic, sizeof(HelloBoundMagic));
    uchar le[8];
    qToLittleEndian<quint32>(HelloBoundVersion, le);
    aad.append(reinterpret_cast<const char*>(le), 4);
    aad.append(dbUuid.toRfc4122());
    qToLittleEndian<qint64>(masterUnlockEpoch, le);
    aad.append(reinterpret_cast<const char*>(le), 8);
    aad.append(sessionTag);
    aad.append(challenge);
    return aad;
}

WindowsHello::SignResult WindowsHello::signChallenge(const QByteArray& challenge,
                                                     bool allowCreate,
                                                     quintptr parentWindowId) const
{
    if (m_signer) {
        try {
            return m_signer(challenge);
        } catch (...) {
            SignResult r;
            r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            return r;
        }
    }

    // Synchronous fallback for callers without an event loop (or called off the GUI thread).
    // Production UI callers use setKeyAsync / requestKeyAsync so the GUI thread never blocks.
    struct SyncSignState
    {
        HANDLE event = nullptr;
        SignResult result;

        SyncSignState()
            : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
        {
        }
        ~SyncSignState() noexcept
        {
            scrubQByteArrayInPlace(result.signature);
            if (event) {
                CloseHandle(event);
                event = nullptr;
            }
        }
        SyncSignState(const SyncSignState&) = delete;
        SyncSignState& operator=(const SyncSignState&) = delete;
    };

    auto state = std::make_shared<SyncSignState>();
    if (!state->event) {
        SignResult r;
        r.error = QObject::tr("Could not initialize Windows Hello.");
        return r;
    }

    const DWORD totalTimeoutMs = allowCreate ? CreateAndSignTotalTimeoutMs : SignOnlyTotalTimeoutMs;
    auto cancelToken = std::make_shared<CancelToken>();
    if (m_lifecycle) {
        m_lifecycle->registerCancelToken(cancelToken);
    }
    auto promptDone = std::make_shared<std::atomic<bool>>(false);
    queueSecurityPromptFocus(m_lifecycle, promptDone);

    try {
        std::thread([challenge, allowCreate, parentWindowId, state, promptDone, cancelToken, totalTimeoutMs]() {
            try {
                state->result =
                    signWithKeyCredentialSync(challenge, allowCreate, parentWindowId, cancelToken, totalTimeoutMs);
            } catch (...) {
                scrubQByteArrayInPlace(state->result.signature);
                state->result = SignResult{};
                state->result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            }
            promptDone->store(true, std::memory_order_release);
            SetEvent(state->event);
        }).detach();
    } catch (...) {
        promptDone->store(true, std::memory_order_release);
        SignResult r;
        r.error = QObject::tr("Could not initialize Windows Hello.");
        return r;
    }

    const DWORD waitResult = WaitForSingleObject(state->event, totalTimeoutMs + 5000);
    if (waitResult != WAIT_OBJECT_0) {
        cancelToken->cancel();
        promptDone->store(true, std::memory_order_release);
        SignResult r;
        r.error = QObject::tr("Windows Hello timed out.");
        return r;
    }
    SignResult out = std::move(state->result);
    return out;
}

void WindowsHello::secureDeleteFile(const QString& path) const
{
    secureDelete(path);
}

bool WindowsHello::isAvailable() const
{
    try {
        if (m_availabilityProvider) {
            return m_availabilityProvider();
        }
        if (QStandardPaths::isTestModeEnabled() || qEnvironmentVariableIsSet("KPXC_CONFIG")
            || qEnvironmentVariableIsSet("QAFL_NO_MOTION")) {
            return false;
        }
        const qint64 now = currentEpochSeconds();
        if (m_availabilityCacheValid && (now - m_availabilityCachedAt) >= 0
            && (now - m_availabilityCachedAt) < AvailabilityCacheTtlSeconds) {
            return m_cachedAvailable;
        }
        m_cachedAvailable = queryWinRtAvailabilityBlocking();
        m_availabilityCachedAt = now;
        m_availabilityCacheValid = true;
        return m_cachedAvailable;
    } catch (...) {
        return false;
    }
}

QString WindowsHello::errorString() const
{
    return m_error;
}

QuickUnlockInterface::Outcome WindowsHello::lastOutcome() const
{
    return m_lastOutcome;
}

bool WindowsHello::parseBlob(const QByteArray& raw, const QString& path, BlobHeader& out) const
{
    if (raw.size() < 8 || raw.size() > static_cast<qsizetype>(MaxSealedBlobBytes)) {
        secureDelete(path);
        return false;
    }
    if (!raw.startsWith(QByteArrayView(HelloBoundMagic, sizeof(HelloBoundMagic)))) {
        // Unknown magic: treat as corrupted and wipe.
        if (!raw.startsWith(QByteArrayView(LegacyMagic, sizeof(LegacyMagic)))) {
            secureDelete(path);
        }
        return false;
    }
    // Layout: magic(8) version(4) masterEpoch(8) sessionTag(32) challengeLen(4) challenge(32)
    //         nonceLen(4) nonce(12) ctLen(4) ciphertext+tag
    constexpr qsizetype headerSize = 8 + 4 + 8 + SessionTagSize + 4 + 4 + 4;
    if (raw.size() < headerSize) {
        secureDelete(path);
        return false;
    }
    const char* rawData = raw.constData();
    auto readU32 = [&](qsizetype at) -> quint32 {
        quint32 v = 0;
        std::memcpy(&v, rawData + at, sizeof(v));
        return qFromLittleEndian(v);
    };
    auto readI64 = [&](qsizetype at) -> qint64 {
        qint64 v = 0;
        std::memcpy(&v, rawData + at, sizeof(v));
        return qFromLittleEndian(v);
    };
    const quint32 version = readU32(8);
    if (version != HelloBoundVersion) {
        secureDelete(path);
        return false;
    }
    out.masterUnlockEpoch = readI64(12);
    out.sessionTag = raw.mid(20, SessionTagSize);
    qsizetype offset = 20 + SessionTagSize;
    const quint32 challengeLen = readU32(offset);
    offset += 4;
    if (challengeLen != ChallengeSize || offset + ChallengeSize > raw.size()) {
        secureDelete(path);
        return false;
    }
    out.challenge = raw.mid(offset, ChallengeSize);
    offset += ChallengeSize;
    if (offset + 4 > raw.size()) {
        secureDelete(path);
        return false;
    }
    const quint32 nonceLen = readU32(offset);
    offset += 4;
    if (nonceLen != NonceSize || offset + NonceSize > raw.size()) {
        secureDelete(path);
        return false;
    }
    out.nonce = raw.mid(offset, NonceSize);
    offset += NonceSize;
    if (offset + 4 > raw.size()) {
        secureDelete(path);
        return false;
    }
    const quint32 ctLen = readU32(offset);
    offset += 4;
    if (ctLen == 0 || ctLen < GcmTagSize || ctLen > MaxSealedBlobBytes
        || raw.size() != offset + static_cast<qsizetype>(ctLen)) {
        secureDelete(path);
        return false;
    }
    out.ciphertext = raw.mid(offset, static_cast<qsizetype>(ctLen));
    return true;
}

WindowsHello::LookupState WindowsHello::inspectSealedKey(const QUuid& dbUuid, BlobHeader* outHeader) const
{
    if (dbUuid.isNull() || !isEnabledByPolicy() || !isAvailable()) {
        return LookupState::Missing;
    }

    const QString path = sealedFilePath(dbUuid);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        std::lock_guard<std::mutex> lock(m_legacyMutex);
        if (m_legacyRefreshPending.contains(dbUuid)) {
            return LookupState::LegacyFormat;
        }
        return LookupState::Missing;
    }

    const QByteArray raw = readAllFileBytes(path);
    if (raw.startsWith(QByteArrayView(LegacyMagic, sizeof(LegacyMagic)))) {
        secureDelete(path);
        std::lock_guard<std::mutex> lock(m_legacyMutex);
        m_legacyRefreshPending.insert(dbUuid);
        return LookupState::LegacyFormat;
    }

    BlobHeader header;
    if (!parseBlob(raw, path, header)) {
        return LookupState::Missing;
    }

    const SessionIdentity session = currentSession();
    if (!session.isValid()) {
        return LookupState::Missing;
    }

    const QByteArray entropy = deriveSessionEntropy(dbUuid, session);
    const QByteArray expectedTag = deriveSessionTag(entropy);
    if (!constantTimeEqual(header.sessionTag, expectedTag)) {
        secureDelete(path);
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

bool WindowsHello::finishSealWithSignature(const QUuid& dbUuid,
                                           const SessionIdentity& session,
                                           qint64 nowEpoch,
                                           const QByteArray& challenge,
                                           const QByteArray& nonce,
                                           QByteArrayView key,
                                           const SignResult& sig,
                                           QString& errorOut,
                                           Outcome& outcomeOut) const
{
    errorOut.clear();
    outcomeOut = Outcome::Error;

    if (!sig.ok) {
        if (sig.userCanceled) {
            outcomeOut = Outcome::UserCanceled;
            errorOut.clear();
        } else {
            errorOut = sig.error.isEmpty() ? QObject::tr("Failed to sign challenge using Windows Hello.") : sig.error;
        }
        return false;
    }
    if (sig.signature.isEmpty()) {
        errorOut = QObject::tr("Failed to sign challenge using Windows Hello.");
        return false;
    }

    const Botan::secure_vector<uint8_t> wrappingKey = deriveWrappingKeySecure(sig.signature, dbUuid);
    if (wrappingKey.size() != 32) {
        errorOut = QObject::tr("Failed to sign challenge using Windows Hello.");
        return false;
    }

    const QByteArray entropy = deriveSessionEntropy(dbUuid, session);
    const QByteArray sessionTag = deriveSessionTag(entropy);

    QByteArray ciphertext;
    const QByteArray aad = blobAssociatedData(dbUuid, nowEpoch, sessionTag, challenge);
    if (!encryptWithWrappingKeySecure(wrappingKey, aad, nonce, key, ciphertext)) {
        errorOut = QObject::tr("Failed to encrypt Quick Unlock key.");
        return false;
    }

    const QString dirPath = storageDirPath();
    QDir().mkpath(dirPath);
    SetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(dirPath).utf16()), FILE_ATTRIBUTE_HIDDEN);

    QByteArray filePayload;
    filePayload.resize(8 + 4 + 8 + SessionTagSize + 4 + ChallengeSize + 4 + NonceSize + 4 + ciphertext.size());
    char* p = filePayload.data();
    std::memcpy(p, HelloBoundMagic, sizeof(HelloBoundMagic));
    qToLittleEndian<quint32>(HelloBoundVersion, reinterpret_cast<uchar*>(p + 8));
    qToLittleEndian<qint64>(nowEpoch, reinterpret_cast<uchar*>(p + 12));
    std::memcpy(p + 20, sessionTag.constData(), SessionTagSize);
    qsizetype offset = 20 + SessionTagSize;
    qToLittleEndian<quint32>(static_cast<quint32>(challenge.size()), reinterpret_cast<uchar*>(p + offset));
    offset += 4;
    std::memcpy(p + offset, challenge.constData(), static_cast<size_t>(challenge.size()));
    offset += challenge.size();
    qToLittleEndian<quint32>(static_cast<quint32>(nonce.size()), reinterpret_cast<uchar*>(p + offset));
    offset += 4;
    std::memcpy(p + offset, nonce.constData(), static_cast<size_t>(nonce.size()));
    offset += nonce.size();
    qToLittleEndian<quint32>(static_cast<quint32>(ciphertext.size()), reinterpret_cast<uchar*>(p + offset));
    offset += 4;
    std::memcpy(p + offset, ciphertext.constData(), static_cast<size_t>(ciphertext.size()));

    QSaveFile outFile(sealedFilePath(dbUuid));
    if (!outFile.open(QIODevice::WriteOnly) || outFile.write(filePayload) != filePayload.size() || !outFile.commit()) {
        errorOut = QObject::tr("Failed to persist sealed Quick Unlock key.");
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_legacyMutex);
        m_legacyRefreshPending.remove(dbUuid);
    }

    outcomeOut = Outcome::Success;
    return true;
}

bool WindowsHello::setKey(const QUuid& dbUuid, const QByteArray& key)
{
    try {
        m_error.clear();
        m_lastOutcome = Outcome::Error;

        if (m_signer && !m_asyncSignerMode) {
            bool completed = false;
            Outcome resultOutcome = Outcome::Error;
            QString resultError;
            setKeyAsync(dbUuid, key, 0, [&](Outcome outcome, const QString& err) {
                resultOutcome = outcome;
                resultError = err;
                completed = true;
            });
            m_lastOutcome = resultOutcome;
            m_error = resultError;
            return completed && resultOutcome == Outcome::Success;
        }

        auto* app = QCoreApplication::instance();
        if (app && QThread::currentThread() == app->thread() && ensureDeliveryGuard()) {
            struct WaitBridge
            {
                bool completed = false;
                bool timedOut = false;
                Outcome outcome = Outcome::Error;
                QString error;
                QPointer<QEventLoop> loop;
            };
            auto bridge = std::make_shared<WaitBridge>();
            auto lifecycle = m_lifecycle;
            QEventLoop loop;
            bridge->loop = &loop;
            lifecycle->registerWaitLoop(&loop);
            const auto unregisterLoop = qScopeGuard([lifecycle, &loop] { lifecycle->unregisterWaitLoop(&loop); });

            QTimer safetyTimer;
            safetyTimer.setSingleShot(true);
            QObject::connect(&safetyTimer, &QTimer::timeout, &loop, [bridge, lifecycle, dbUuid] {
                if (!bridge->completed) {
                    bridge->timedOut = true;
                    bridge->outcome = Outcome::Error;
                    bridge->error = QObject::tr("Windows Hello timed out.");
                    lifecycle->cancelMatchingTokens(dbUuid);
                    if (bridge->loop && bridge->loop->isRunning()) {
                        bridge->loop->quit();
                    }
                }
            });
            safetyTimer.start(static_cast<int>(CreateAndSignTotalTimeoutMs + 10000));

            setKeyAsync(dbUuid, key, 0, [bridge](Outcome outcome, const QString& err) {
                if (bridge->timedOut) {
                    return;
                }
                bridge->outcome = outcome;
                bridge->error = err;
                bridge->completed = true;
                if (bridge->loop && bridge->loop->isRunning()) {
                    bridge->loop->quit();
                }
            });
            if (!bridge->completed && !bridge->timedOut && lifecycle->isAliveForDelivery()) {
                loop.exec(QEventLoop::ExcludeUserInputEvents);
            }
            safetyTimer.stop();
            bridge->loop.clear();
            if (!lifecycle->isInstanceAlive()) {
                return false;
            }
            m_lastOutcome = bridge->outcome;
            m_error = bridge->error;
            return bridge->completed && bridge->outcome == Outcome::Success;
        }

        // No QCoreApplication or off-GUI-thread caller: run synchronously on worker thread.
        const uint64_t startResetGen = m_resetGeneration.load(std::memory_order_acquire);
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
        QByteArray challenge = randomGen()->randomArray(ChallengeSize);
        QByteArray nonce = randomGen()->randomArray(NonceSize);
        if (challenge.size() != ChallengeSize || nonce.size() != NonceSize) {
            m_error = QObject::tr("Failed to sign challenge using Windows Hello.");
            return false;
        }
        SignResult sig = signChallenge(challenge, true, 0);
        ScopedByteScrubber scrubSig{sig.signature};
        if (!isEnabledByPolicy() || m_resetGeneration.load(std::memory_order_acquire) != startResetGen) {
            m_lastOutcome = Outcome::Unavailable;
            m_error.clear();
            return false;
        }
        QString err;
        Outcome outcome = Outcome::Error;
        const bool ok =
            finishSealWithSignature(dbUuid, session, nowEpoch, challenge, nonce, QByteArrayView(key), sig, err, outcome);
        m_lastOutcome = outcome;
        m_error = err;
        return ok;
    } catch (...) {
        m_lastOutcome = Outcome::Error;
        m_error = QObject::tr("Failed to set up Windows Hello.");
        return false;
    }
}

void WindowsHello::setKeyAsync(const QUuid& dbUuid,
                               const QByteArray& key,
                               quintptr parentWindowId,
                               SetKeyCallback callback)
{
    auto lifecycle = m_lifecycle;
    auto invokeDone = [this, lifecycle, cb = std::move(callback)](Outcome outcome, const QString& err) {
        if (!lifecycle || !lifecycle->isInstanceAlive()) {
            return;
        }
        m_lastOutcome = outcome;
        m_error = err;
        if (cb) {
            try {
                cb(outcome, err);
            } catch (...) {
            }
        }
    };

    try {
        m_error.clear();
        m_lastOutcome = Outcome::Error;

        const uint64_t startResetGen = m_resetGeneration.load(std::memory_order_acquire);

        if (dbUuid.isNull() || key.isEmpty()) {
            invokeDone(Outcome::Error, QObject::tr("Could not set up Windows Hello."));
            return;
        }
        if (!isEnabledByPolicy()) {
            reset(dbUuid);
            invokeDone(Outcome::Unavailable, {});
            return;
        }
        if (!isAvailable()) {
            invokeDone(Outcome::Unavailable, QObject::tr("Windows Hello is not available on this device."));
            return;
        }

        const SessionIdentity session = currentSession();
        if (!session.isValid()) {
            invokeDone(Outcome::Error, QObject::tr("Could not identify the current Windows session."));
            return;
        }

        const qint64 nowEpoch = currentEpochSeconds();
        QByteArray challenge = randomGen()->randomArray(ChallengeSize);
        QByteArray nonce = randomGen()->randomArray(NonceSize);
        if (challenge.size() != ChallengeSize || nonce.size() != NonceSize) {
            invokeDone(Outcome::Error, QObject::tr("Failed to sign challenge using Windows Hello."));
            return;
        }

        if (m_signer && !m_asyncSignerMode) {
            SignResult sig = signChallenge(challenge, true, parentWindowId);
            ScopedByteScrubber scrubSig{sig.signature};
            if (!isEnabledByPolicy() || m_resetGeneration.load(std::memory_order_acquire) != startResetGen) {
                invokeDone(Outcome::Unavailable, {});
                return;
            }
            QString err;
            Outcome outcome = Outcome::Error;
            finishSealWithSignature(dbUuid, session, nowEpoch, challenge, nonce, QByteArrayView(key), sig, err, outcome);
            invokeDone(outcome, err);
            return;
        }

        if (!ensureDeliveryGuard()) {
            invokeDone(Outcome::Unavailable, {});
            return;
        }

        // Keep an explicit non-COW secure copy of the vault key scrubbed automatically on
        // destruction no matter how the async flow exits.
        auto keyCopy = std::make_shared<Botan::secure_vector<uint8_t>>(
            reinterpret_cast<const uint8_t*>(key.constData()),
            reinterpret_cast<const uint8_t*>(key.constData()) + key.size());
        auto sharedDone = std::make_shared<decltype(invokeDone)>(std::move(invokeDone));
        auto promptDone = std::make_shared<std::atomic<bool>>(false);
        auto cancelToken = std::make_shared<CancelToken>(dbUuid);
        lifecycle->registerCancelToken(cancelToken);
        Signer signerCopy = m_signer;

        if (!signerCopy) {
            queueSecurityPromptFocus(lifecycle, promptDone);
        }

        std::thread([this,
                     lifecycle,
                     dbUuid,
                     session,
                     nowEpoch,
                     challenge,
                     nonce,
                     keyCopy,
                     parentWindowId,
                     sharedDone,
                     promptDone,
                     cancelToken,
                     startResetGen,
                     signerCopy = std::move(signerCopy)]() mutable {
            auto sigHolder = std::shared_ptr<SignResult>(new SignResult(), [](SignResult* r) noexcept {
                if (r) {
                    scrubQByteArrayInPlace(r->signature);
                    delete r;
                }
            });
            try {
                if (signerCopy) {
                    *sigHolder = signerCopy(challenge);
                } else {
                    *sigHolder = signWithKeyCredentialSync(challenge, /*allowCreate=*/true, parentWindowId, cancelToken);
                }
            } catch (...) {
                scrubQByteArrayInPlace(sigHolder->signature);
                sigHolder->ok = false;
                sigHolder->error = QObject::tr("Failed to sign challenge using Windows Hello.");
            }
            promptDone->store(true, std::memory_order_release);

            auto deliver = [this,
                            lifecycle,
                            dbUuid,
                            session,
                            nowEpoch,
                            challenge,
                            nonce,
                            keyCopy,
                            sigHolder,
                            sharedDone,
                            startResetGen]() {
                if (!lifecycle->isAliveForDelivery()) {
                    return;
                }
                if (!isEnabledByPolicy() || m_resetGeneration.load(std::memory_order_acquire) != startResetGen) {
                    (*sharedDone)(Outcome::Unavailable, {});
                    return;
                }
                QString err;
                Outcome outcome = Outcome::Error;
                try {
                    const QByteArrayView keyView(reinterpret_cast<const char*>(keyCopy->data()),
                                                 static_cast<qsizetype>(keyCopy->size()));
                    finishSealWithSignature(dbUuid, session, nowEpoch, challenge, nonce, keyView, *sigHolder, err, outcome);
                } catch (...) {
                    outcome = Outcome::Error;
                    err = QObject::tr("Failed to set up Windows Hello.");
                }
                (*sharedDone)(outcome, err);
            };

            // Never fall back to executing deliver() on the worker thread; if the app or
            // WindowsHello instance is shutting down, drop delivery and let RAII scrub secrets.
            WindowsHelloLifecycle::postToMainThread(lifecycle, std::move(deliver));
        }).detach();
    } catch (...) {
        invokeDone(Outcome::Error, QObject::tr("Failed to set up Windows Hello."));
    }
}

bool WindowsHello::finishUnsealWithSignature(const QUuid& dbUuid,
                                             const BlobHeader& header,
                                             const SignResult& sig,
                                             QByteArray& keyOut,
                                             QString& errorOut,
                                             Outcome& outcomeOut) const
{
    keyOut.clear();
    errorOut.clear();
    outcomeOut = Outcome::Error;

    if (!sig.ok) {
        if (sig.userCanceled) {
            outcomeOut = Outcome::UserCanceled;
            errorOut.clear();
        } else {
            if (sig.keyNotFound) {
                secureDelete(sealedFilePath(dbUuid));
            }
            outcomeOut = Outcome::Error;
            errorOut = sig.error.isEmpty() ? QObject::tr("Failed to sign challenge using Windows Hello.") : sig.error;
        }
        return false;
    }

    const Botan::secure_vector<uint8_t> wrappingKey = deriveWrappingKeySecure(sig.signature, dbUuid);
    if (wrappingKey.size() != 32) {
        outcomeOut = Outcome::Error;
        errorOut = QObject::tr("Windows Hello verification failed.");
        return false;
    }

    QByteArray plaintext;
    const QByteArray aad =
        blobAssociatedData(dbUuid, header.masterUnlockEpoch, header.sessionTag, header.challenge);
    if (!decryptWithWrappingKeySecure(wrappingKey, aad, header.nonce, header.ciphertext, plaintext)) {
        // GCM failure with an otherwise-correct Hello signature means the blob was
        // tampered with (or the vault key changed, or the signer is non-deterministic):
        // wipe it so the user unlocks with their master password and re-enrolls cleanly.
        secureDelete(sealedFilePath(dbUuid));
        outcomeOut = Outcome::Error;
        errorOut = QObject::tr("Windows Hello verification failed.");
        return false;
    }

    keyOut = std::move(plaintext);
    outcomeOut = Outcome::Success;
    return true;
}

bool WindowsHello::unsealKey(const QUuid& dbUuid,
                             quintptr parentWindowId,
                             QByteArray& keyOut,
                             QString& errorOut,
                             Outcome& outcomeOut) const
{
    keyOut.clear();
    errorOut.clear();
    outcomeOut = Outcome::Error;

    const uint64_t startResetGen = m_resetGeneration.load(std::memory_order_acquire);

    BlobHeader header;
    const LookupState state = inspectSealedKey(dbUuid, &header);
    if (state == LookupState::Expired || state == LookupState::LegacyFormat) {
        outcomeOut = Outcome::Expired;
        errorOut = QObject::tr("Enter your master password to refresh Windows Hello.");
        return false;
    }
    if (state != LookupState::Valid) {
        outcomeOut = Outcome::Unavailable;
        errorOut = QObject::tr("Windows Hello key is not available for this session.");
        return false;
    }

    if (header.challenge.size() != ChallengeSize || header.nonce.size() != NonceSize) {
        errorOut = QObject::tr("Stored Windows Hello data is corrupted.");
        return false;
    }

    SignResult sig = signChallenge(header.challenge, /*allowCreate=*/false, parentWindowId);
    ScopedByteScrubber scrubSig{sig.signature};
    if (!isEnabledByPolicy() || m_resetGeneration.load(std::memory_order_acquire) != startResetGen) {
        outcomeOut = Outcome::Unavailable;
        errorOut.clear();
        return false;
    }
    if (sig.ok) {
        BlobHeader currentHeader;
        const LookupState currentState = inspectSealedKey(dbUuid, &currentHeader);
        if (currentState == LookupState::Expired || currentState == LookupState::LegacyFormat) {
            outcomeOut = Outcome::Expired;
            errorOut = QObject::tr("Enter your master password to refresh Windows Hello.");
            return false;
        }
        if (currentState != LookupState::Valid || currentHeader.masterUnlockEpoch != header.masterUnlockEpoch
            || !constantTimeEqual(currentHeader.sessionTag, header.sessionTag)
            || !constantTimeEqual(currentHeader.challenge, header.challenge)
            || !constantTimeEqual(currentHeader.nonce, header.nonce)
            || !constantTimeEqual(currentHeader.ciphertext, header.ciphertext)) {
            outcomeOut = Outcome::Unavailable;
            errorOut = QObject::tr("Windows Hello key is not available for this session.");
            return false;
        }
    }
    return finishUnsealWithSignature(dbUuid, header, sig, keyOut, errorOut, outcomeOut);
}

void WindowsHello::requestKeyAsync(const QUuid& dbUuid,
                                   quintptr parentWindowId,
                                   const QString& promptMessage,
                                   RequestKeyCallback callback)
{
    if (!callback) {
        return;
    }

    auto sharedCallback = std::make_shared<RequestKeyCallback>(std::move(callback));
    auto lifecycle = m_lifecycle;
    const uint64_t startResetGen = m_resetGeneration.load(std::memory_order_acquire);

    auto finish = [this, lifecycle, sharedCallback](Outcome outcome, const QByteArray& key, const QString& err) {
        if (!lifecycle || !lifecycle->isInstanceAlive()) {
            return;
        }
        m_lastOutcome = outcome;
        m_error = err;
        if (sharedCallback && *sharedCallback) {
            try {
                (*sharedCallback)(outcome, key, err);
            } catch (...) {
            }
        }
    };

    auto doUnseal = [this, lifecycle, dbUuid, parentWindowId, finish, startResetGen]() {
        try {
            if (!isEnabledByPolicy() || m_resetGeneration.load(std::memory_order_acquire) != startResetGen) {
                finish(Outcome::Unavailable, {}, {});
                return;
            }

            // When an injected test signer is installed in sync mode, keep synchronous completion
            // on the caller thread (existing unit tests assert immediate callback delivery).
            if (m_signer && !m_asyncSignerMode) {
                QByteArray key;
                ScopedByteScrubber scrubKey{key};
                QString unsealError;
                Outcome unsealOutcome = Outcome::Error;
                if (!unsealKey(dbUuid, parentWindowId, key, unsealError, unsealOutcome)) {
                    finish(unsealOutcome, {}, unsealError);
                    return;
                }
                finish(Outcome::Success, key, {});
                return;
            }

            // Inspect blob on caller thread first so expired/missing keys never spawn a worker.
            BlobHeader header;
            const LookupState state = inspectSealedKey(dbUuid, &header);
            if (state == LookupState::Expired || state == LookupState::LegacyFormat) {
                finish(Outcome::Expired, {}, QObject::tr("Enter your master password to refresh Windows Hello."));
                return;
            }
            if (state != LookupState::Valid) {
                finish(Outcome::Unavailable, {}, QObject::tr("Windows Hello key is not available for this session."));
                return;
            }
            if (header.challenge.size() != ChallengeSize || header.nonce.size() != NonceSize) {
                secureDelete(sealedFilePath(dbUuid));
                finish(Outcome::Error, {}, QObject::tr("Stored Windows Hello data is corrupted."));
                return;
            }

            if (!ensureDeliveryGuard()) {
                finish(Outcome::Unavailable, {}, {});
                return;
            }

            // Production (and async-test) path: run signing on a worker thread so the GUI thread
            // never blocks while the Windows Hello prompt is visible.
            auto promptDone = std::make_shared<std::atomic<bool>>(false);
            auto cancelToken = std::make_shared<CancelToken>(dbUuid);
            lifecycle->registerCancelToken(cancelToken);
            Signer signerCopy = m_signer;

            if (!signerCopy) {
                queueSecurityPromptFocus(lifecycle, promptDone);
            }

            std::thread([this,
                         lifecycle,
                         dbUuid,
                         header,
                         parentWindowId,
                         finish,
                         promptDone,
                         cancelToken,
                         startResetGen,
                         signerCopy = std::move(signerCopy)]() mutable {
                auto sigHolder = std::shared_ptr<SignResult>(new SignResult(), [](SignResult* r) noexcept {
                    if (r) {
                        scrubQByteArrayInPlace(r->signature);
                        delete r;
                    }
                });
                try {
                    if (signerCopy) {
                        *sigHolder = signerCopy(header.challenge);
                    } else {
                        *sigHolder =
                            signWithKeyCredentialSync(header.challenge, /*allowCreate=*/false, parentWindowId, cancelToken);
                    }
                } catch (...) {
                    scrubQByteArrayInPlace(sigHolder->signature);
                    sigHolder->ok = false;
                    sigHolder->error = QObject::tr("Failed to sign challenge using Windows Hello.");
                }
                promptDone->store(true, std::memory_order_release);

                auto deliver = [this, lifecycle, dbUuid, header, sigHolder, finish, startResetGen]() {
                    if (!lifecycle->isAliveForDelivery()) {
                        return;
                    }
                    if (!isEnabledByPolicy() || m_resetGeneration.load(std::memory_order_acquire) != startResetGen) {
                        finish(Outcome::Unavailable, {}, {});
                        return;
                    }
                    if (sigHolder->ok) {
                        BlobHeader currentHeader;
                        const LookupState currentState = inspectSealedKey(dbUuid, &currentHeader);
                        if (currentState == LookupState::Expired || currentState == LookupState::LegacyFormat) {
                            finish(Outcome::Expired,
                                   {},
                                   QObject::tr("Enter your master password to refresh Windows Hello."));
                            return;
                        }
                        if (currentState != LookupState::Valid
                            || currentHeader.masterUnlockEpoch != header.masterUnlockEpoch
                            || !constantTimeEqual(currentHeader.sessionTag, header.sessionTag)
                            || !constantTimeEqual(currentHeader.challenge, header.challenge)
                            || !constantTimeEqual(currentHeader.nonce, header.nonce)
                            || !constantTimeEqual(currentHeader.ciphertext, header.ciphertext)) {
                            finish(Outcome::Unavailable,
                                   {},
                                   QObject::tr("Windows Hello key is not available for this session."));
                            return;
                        }
                    }

                    QByteArray key;
                    ScopedByteScrubber scrubKey{key};
                    QString unsealError;
                    Outcome unsealOutcome = Outcome::Error;
                    try {
                        if (!finishUnsealWithSignature(dbUuid, header, *sigHolder, key, unsealError, unsealOutcome)) {
                            finish(unsealOutcome, {}, unsealError);
                            return;
                        }
                        finish(Outcome::Success, key, {});
                    } catch (...) {
                        finish(Outcome::Error, {}, QObject::tr("Windows Hello verification failed."));
                    }
                };

                // Never fall back to executing deliver() on the worker thread; drop delivery on shutdown.
                WindowsHelloLifecycle::postToMainThread(lifecycle, std::move(deliver));
            }).detach();
        } catch (...) {
            finish(Outcome::Error, {}, QObject::tr("Windows Hello verification failed."));
        }
    };

    try {
        if (m_consentProvider) {
            m_consentProvider(parentWindowId,
                              promptMessage,
                              [finish, doUnseal](Outcome consentOutcome, const QString& consentError) {
                                  if (consentOutcome != Outcome::Success) {
                                      finish(consentOutcome, {}, consentError);
                                      return;
                                  }
                                  doUnseal();
                              });
            return;
        }
        doUnseal();
    } catch (...) {
        finish(Outcome::Error, {}, QObject::tr("Windows Hello verification failed."));
    }
}

bool WindowsHello::getKey(const QUuid& dbUuid, QByteArray& key)
{
    try {
        key.clear();
        m_error.clear();

        auto* app = QCoreApplication::instance();
        const bool onGuiThread = app && QThread::currentThread() == app->thread();
        if (!m_signer && !onGuiThread) {
            // No QCoreApplication or off-GUI-thread caller: blocking unseal without QEventLoop.
            QString err;
            Outcome outcome = Outcome::Error;
            const bool ok = unsealKey(dbUuid, 0, key, err, outcome);
            m_lastOutcome = outcome;
            m_error = err;
            return ok;
        }
        if (m_signer && !m_asyncSignerMode && !onGuiThread && !m_consentProvider) {
            QString err;
            Outcome outcome = Outcome::Error;
            const bool ok = unsealKey(dbUuid, 0, key, err, outcome);
            m_lastOutcome = outcome;
            m_error = err;
            return ok;
        }
        if (m_signer && m_asyncSignerMode && !onGuiThread) {
            QString err;
            Outcome outcome = Outcome::Error;
            const bool ok = unsealKey(dbUuid, 0, key, err, outcome);
            m_lastOutcome = outcome;
            m_error = err;
            return ok;
        }

        struct WaitBridge
        {
            bool completed = false;
            bool timedOut = false;
            Outcome outcome = Outcome::Error;
            QString error;
            QByteArray key;
            QPointer<QEventLoop> loop;
            ~WaitBridge() noexcept
            {
                scrubQByteArrayInPlace(key);
            }
        };
        auto bridge = std::make_shared<WaitBridge>();
        auto lifecycle = m_lifecycle;
        QEventLoop loop;
        bridge->loop = &loop;
        lifecycle->registerWaitLoop(&loop);
        const auto unregisterLoop = qScopeGuard([lifecycle, &loop] { lifecycle->unregisterWaitLoop(&loop); });

        QTimer safetyTimer;
        safetyTimer.setSingleShot(true);
        QObject::connect(&safetyTimer, &QTimer::timeout, &loop, [bridge, lifecycle, dbUuid] {
            if (!bridge->completed) {
                bridge->timedOut = true;
                bridge->outcome = Outcome::Error;
                bridge->error = QObject::tr("Windows Hello timed out.");
                lifecycle->cancelMatchingTokens(dbUuid);
                if (bridge->loop && bridge->loop->isRunning()) {
                    bridge->loop->quit();
                }
            }
        });
        if (onGuiThread) {
            safetyTimer.start(static_cast<int>(SignOnlyTotalTimeoutMs + 10000));
        }

        requestKeyAsync(dbUuid, 0, {}, [bridge](Outcome outcome, const QByteArray& outKey, const QString& err) {
            if (bridge->timedOut) {
                return;
            }
            bridge->outcome = outcome;
            bridge->key = outKey.isEmpty() ? QByteArray() : QByteArray(outKey.constData(), outKey.size());
            bridge->error = err;
            bridge->completed = true;
            if (bridge->loop && bridge->loop->isRunning()) {
                bridge->loop->quit();
            }
        });
        if (!bridge->completed && !bridge->timedOut && onGuiThread && lifecycle->isAliveForDelivery()) {
            loop.exec(QEventLoop::ExcludeUserInputEvents);
        }
        safetyTimer.stop();
        bridge->loop.clear();

        if (!lifecycle->isInstanceAlive()) {
            return false;
        }
        m_lastOutcome = bridge->outcome;
        m_error = bridge->error;
        if (bridge->completed && bridge->outcome == Outcome::Success) {
            key = QByteArray(bridge->key.constData(), bridge->key.size());
            return true;
        }
        return false;
    } catch (...) {
        key.clear();
        m_lastOutcome = Outcome::Error;
        m_error = QObject::tr("Windows Hello verification failed.");
        return false;
    }
}

bool WindowsHello::hasKey(const QUuid& dbUuid) const
{
    try {
        return inspectSealedKey(dbUuid) == LookupState::Valid;
    } catch (...) {
        return false;
    }
}

bool WindowsHello::needsMasterPasswordRefresh(const QUuid& dbUuid) const
{
    try {
        const LookupState state = inspectSealedKey(dbUuid);
        return state == LookupState::Expired || state == LookupState::LegacyFormat;
    } catch (...) {
        return false;
    }
}

void WindowsHello::reset(const QUuid& dbUuid)
{
    try {
        m_resetGeneration.fetch_add(1, std::memory_order_acq_rel);
        if (m_lifecycle && !dbUuid.isNull()) {
            m_lifecycle->cancelMatchingTokens(dbUuid);
        }
        {
            std::lock_guard<std::mutex> lock(m_legacyMutex);
            m_legacyRefreshPending.remove(dbUuid);
        }
        const QString path = sealedFilePath(dbUuid);
        if (!path.isEmpty()) {
            secureDelete(path);
        }
    } catch (...) {
    }
}

void WindowsHello::reset()
{
    try {
        m_resetGeneration.fetch_add(1, std::memory_order_acq_rel);
        if (m_lifecycle) {
            m_lifecycle->cancelMatchingTokens();
        }
        {
            std::lock_guard<std::mutex> lock(m_legacyMutex);
            m_legacyRefreshPending.clear();
        }
        QDir dir(storageDirPath());
        if (!dir.exists()) {
            return;
        }
        const auto entries = dir.entryList({QStringLiteral("*.bin")}, QDir::Files | QDir::Hidden);
        for (const auto& name : entries) {
            secureDelete(dir.filePath(name));
        }
    } catch (...) {
    }
}

void WindowsHello::setStorageDirForTesting(const QString& dirPath)
{
    m_storageDirOverride = dirPath;
    std::lock_guard<std::mutex> lock(m_legacyMutex);
    m_legacyRefreshPending.clear();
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

void WindowsHello::setSignerForTesting(Signer signer)
{
    m_signer = std::move(signer);
}

void WindowsHello::setAsyncSignerForTesting(bool asyncMode)
{
    m_asyncSignerMode = asyncMode;
}
