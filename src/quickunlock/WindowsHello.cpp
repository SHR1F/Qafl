/*
 *  Copyright (C) 2022 KeePassXC Team <team@keepassxc.org>
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  version 2 of the License, or (at your option) any later version.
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
#include "crypto/Random.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QtEndian>

#include <botan/aead.h>
#include <botan/kdf.h>
#include <botan/secmem.h>

#include <atomic>
#include <type_traits>
#include <cstddef>
#include <cstring>
#include <memory>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <asyncinfo.h>
#include <inspectable.h>
#include <ntsecapi.h>
#include <roapi.h>
#include <robuffer.h>
#include <windows.h>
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

    enum KeyCredentialStatus : int
    {
        CredStatus_Success = 0,
        CredStatus_UnknownError = 1,
        CredStatus_NotFound = 2,
        CredStatus_UserCanceled = 3,
        CredStatus_UserPrefersPassword = 4,
        CredStatus_CredentialAlreadyExists = 5,
        CredStatus_SecurityDeviceLocked = 6,
    };

    enum KeyCredentialCreationOption : int
    {
        CredCreate_ReplaceExisting = 0,
        CredCreate_FailIfExists = 1,
    };

    template <typename TResult> struct IAsyncOp;

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnon-virtual-dtor"
#endif
    // COM vtable layout: IUnknown's three slots, then Invoke in slot 3. A COM interface must NOT declare a
    // virtual destructor: GCC would place two destructor entries in slot 3 and 4, so Windows would call the
    // destructor where it expects Invoke (and Release would later free the object a second time).
    template <typename TResult> struct IAsyncOpCompletedHandler : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE Invoke(IAsyncOp<TResult>* asyncInfo, AsyncStatus asyncStatus) = 0;

    protected:
        ~IAsyncOpCompletedHandler() = default;
    };
    static_assert(!std::has_virtual_destructor<IAsyncOpCompletedHandler<int>>::value,
                  "COM interfaces must not have a virtual destructor (it would shift Invoke in the vtable)");
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

    template <typename TResult> struct IAsyncOpVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IAsyncOp<TResult>* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IAsyncOp<TResult>* This);
        ULONG(STDMETHODCALLTYPE* Release)(IAsyncOp<TResult>* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IAsyncOp<TResult>* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IAsyncOp<TResult>* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IAsyncOp<TResult>* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* put_Completed)(IAsyncOp<TResult>* This, IAsyncOpCompletedHandler<TResult>* handler);
        // IAsyncOperation<T> has get_Completed between put_Completed and GetResults. Without this slot,
        // "GetResults" called get_Completed, which wrote a handler pointer into the result.
        HRESULT(STDMETHODCALLTYPE* get_Completed)(IAsyncOp<TResult>* This, IAsyncOpCompletedHandler<TResult>** handler);
        HRESULT(STDMETHODCALLTYPE* GetResults)(IAsyncOp<TResult>* This, TResult* result);
    };

    template <typename TResult> struct IAsyncOp
    {
        const IAsyncOpVtbl<TResult>* lpVtbl;
    };
    // IUnknown (3) + IInspectable (3) + put_Completed + get_Completed come before GetResults.
    static_assert(offsetof(IAsyncOpVtbl<int>, GetResults) == 8 * sizeof(void*),
                  "IAsyncOperation<T>::GetResults must be vtable slot 8");

    struct IBuffer;
    struct IBufferVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IBuffer* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IBuffer* This);
        ULONG(STDMETHODCALLTYPE* Release)(IBuffer* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IBuffer* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IBuffer* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IBuffer* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* get_Capacity)(IBuffer* This, UINT32* value);
        HRESULT(STDMETHODCALLTYPE* get_Length)(IBuffer* This, UINT32* value);
        HRESULT(STDMETHODCALLTYPE* put_Length)(IBuffer* This, UINT32 value);
    };
    struct IBuffer
    {
        const IBufferVtbl* lpVtbl;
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

    struct IKeyCredential;
    struct IKeyCredentialOperationResult;
    struct IKeyCredentialRetrievalResult;

    struct IKeyCredentialVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IKeyCredential* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IKeyCredential* This);
        ULONG(STDMETHODCALLTYPE* Release)(IKeyCredential* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IKeyCredential* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IKeyCredential* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IKeyCredential* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* get_Name)(IKeyCredential* This, HSTRING* value);
        HRESULT(STDMETHODCALLTYPE* RetrievePublicKeyWithDefaultBlobType)(IKeyCredential* This, IBuffer** value);
        HRESULT(STDMETHODCALLTYPE* RetrievePublicKeyWithBlobType)(IKeyCredential* This, int blobType, IBuffer** value);
        HRESULT(STDMETHODCALLTYPE* RequestSignAsync)(IKeyCredential* This,
                                                     IBuffer* data,
                                                     IAsyncOp<IKeyCredentialOperationResult*>** value);
        HRESULT(STDMETHODCALLTYPE* GetAttestationAsync)(IKeyCredential* This, void** value);
    };
    struct IKeyCredential
    {
        const IKeyCredentialVtbl* lpVtbl;
    };

    struct IKeyCredentialOperationResultVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IKeyCredentialOperationResult* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IKeyCredentialOperationResult* This);
        ULONG(STDMETHODCALLTYPE* Release)(IKeyCredentialOperationResult* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IKeyCredentialOperationResult* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IKeyCredentialOperationResult* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IKeyCredentialOperationResult* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* get_Result)(IKeyCredentialOperationResult* This, IBuffer** value);
        HRESULT(STDMETHODCALLTYPE* get_Status)(IKeyCredentialOperationResult* This, KeyCredentialStatus* value);
    };
    struct IKeyCredentialOperationResult
    {
        const IKeyCredentialOperationResultVtbl* lpVtbl;
    };

    struct IKeyCredentialRetrievalResultVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IKeyCredentialRetrievalResult* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IKeyCredentialRetrievalResult* This);
        ULONG(STDMETHODCALLTYPE* Release)(IKeyCredentialRetrievalResult* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IKeyCredentialRetrievalResult* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IKeyCredentialRetrievalResult* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IKeyCredentialRetrievalResult* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* get_Credential)(IKeyCredentialRetrievalResult* This, IKeyCredential** value);
        HRESULT(STDMETHODCALLTYPE* get_Status)(IKeyCredentialRetrievalResult* This, KeyCredentialStatus* value);
    };
    struct IKeyCredentialRetrievalResult
    {
        const IKeyCredentialRetrievalResultVtbl* lpVtbl;
    };

    struct IKeyCredentialManagerStatics;
    struct IKeyCredentialManagerStaticsVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IKeyCredentialManagerStatics* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IKeyCredentialManagerStatics* This);
        ULONG(STDMETHODCALLTYPE* Release)(IKeyCredentialManagerStatics* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IKeyCredentialManagerStatics* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IKeyCredentialManagerStatics* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IKeyCredentialManagerStatics* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* IsSupportedAsync)(IKeyCredentialManagerStatics* This, IAsyncOp<int>** operation);
        HRESULT(STDMETHODCALLTYPE* RenewAttestationAsync)(IKeyCredentialManagerStatics* This, void** operation);
        HRESULT(STDMETHODCALLTYPE* RequestCreateAsync)(IKeyCredentialManagerStatics* This,
                                                       HSTRING name,
                                                       KeyCredentialCreationOption option,
                                                       IAsyncOp<IKeyCredentialRetrievalResult*>** value);
        HRESULT(STDMETHODCALLTYPE* OpenAsync)(IKeyCredentialManagerStatics* This,
                                              HSTRING name,
                                              IAsyncOp<IKeyCredentialRetrievalResult*>** value);
        HRESULT(STDMETHODCALLTYPE* DeleteAsync)(IKeyCredentialManagerStatics* This, HSTRING name, void** operation);
    };
    struct IKeyCredentialManagerStatics
    {
        const IKeyCredentialManagerStaticsVtbl* lpVtbl;
    };

    struct ICryptographicBufferStatics;
    struct ICryptographicBufferStaticsVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(ICryptographicBufferStatics* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(ICryptographicBufferStatics* This);
        ULONG(STDMETHODCALLTYPE* Release)(ICryptographicBufferStatics* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(ICryptographicBufferStatics* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(ICryptographicBufferStatics* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(ICryptographicBufferStatics* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* Compare)(ICryptographicBufferStatics* This,
                                            IBuffer* object1,
                                            IBuffer* object2,
                                            bool* isEqual);
        HRESULT(STDMETHODCALLTYPE* GenerateRandom)(ICryptographicBufferStatics* This, UINT32 length, IBuffer** buffer);
        HRESULT(STDMETHODCALLTYPE* GenerateRandomNumber)(ICryptographicBufferStatics* This, UINT32* value);
        HRESULT(STDMETHODCALLTYPE* CreateFromByteArray)(ICryptographicBufferStatics* This,
                                                        UINT32 valueSize,
                                                        BYTE* value,
                                                        IBuffer** buffer);
        void* CopyToByteArray;
        void* DecodeFromHexString;
        void* EncodeToHexString;
        void* DecodeFromBase64String;
        void* EncodeToBase64String;
        void* ConvertStringToBinary;
        void* ConvertBinaryToString;
    };
    struct ICryptographicBufferStatics
    {
        const ICryptographicBufferStaticsVtbl* lpVtbl;
    };
} // namespace QaflWinRtAbi

namespace
{
    constexpr char HelloBoundMagic[8] = {'Q', 'H', 'W', '2', 'H', 'B', '0', '2'};
    constexpr char LegacyMagic[8] = {'Q', 'A', 'F', 'L', 'W', 'H', '0', '1'};
    constexpr quint32 HelloBoundVersion = 2;
    constexpr int ChallengeSize = 32;
    constexpr int NonceSize = 12;
    constexpr int GcmTagSize = 16;
    constexpr int SessionTagSize = 32;
    constexpr quint32 MaxSealedBlobBytes = 1024 * 1024; // 1 MiB safety cap
    constexpr qint64 AvailabilityCacheTtlSeconds = 30;
    constexpr wchar_t HelloKeyName[] = L"qafl_winhello_v2";
    constexpr char HkdfInfoPrefix[] = "Qafl WindowsHello v2";
    constexpr char HkdfInfoSeparator[] = ":";
    constexpr char HkdfSalt[] = "Qafl WindowsHello v2 ciphersalt";

    const GUID kIidUserConsentVerifierStatics = {0xaf4f3f91,
                                                 0x564c,
                                                 0x4ddc,
                                                 {0xb8, 0xb5, 0x97, 0x34, 0x47, 0x62, 0x7c, 0x65}};
    const GUID kIidAsyncOpAvailabilityHandler = {0x28988174,
                                                 0xace2,
                                                 0x5c15,
                                                 {0xa0, 0xdf, 0x58, 0x0a, 0x26, 0xd9, 0x42, 0x94}};
    const GUID kIidAgileObject = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
    const GUID kIidKeyCredentialManagerStatics = {0x6aac468b,
                                                  0x0ef1,
                                                  0x4ce0,
                                                  {0x82, 0x90, 0x41, 0x06, 0xda, 0x6a, 0x63, 0xb5}};
    const GUID kIidCryptographicBufferStatics = {0x320b7e22,
                                                 0x3cb0,
                                                 0x4cdf,
                                                 {0x86, 0x63, 0x1d, 0x28, 0x91, 0x00, 0x65, 0xeb}};
    const GUID kIidAsyncOpKeyCredentialRetrievalHandler = {0x03ea60b1,
                                                           0xa874,
                                                           0x58ce,
                                                           {0x8e, 0x8e, 0xff, 0xf4, 0x48, 0xb6, 0x73, 0x3e}};
    const GUID kIidAsyncOpKeyCredentialOperationHandler = {0x39b4609a,
                                                           0x0202,
                                                           0x55fa,
                                                           {0x80, 0x05, 0x6f, 0x83, 0x70, 0x9e, 0x20, 0xf3}};
    const GUID kIidBufferByteAccess = {0x905a0fef, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};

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

            if (SUCCEEDED(WindowsCreateStringReference(
                    className, static_cast<UINT32>(std::wcslen(className)), &classHeader, &hClassName))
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

    // Production consent comes from the RequestSignAsync prompt itself; there is no
    // separate UserConsentVerifier verification step any more (that prompt alone
    // gated decryption only as UI, without binding the key to Hello).

    // Blocking wait helper for KeyCredentialManager async operations.
    struct AsyncWaitState
    {
        HANDLE event = nullptr;
        std::atomic<bool> completed{false};

        AsyncWaitState()
            : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
        {
        }
        ~AsyncWaitState()
        {
            if (event) {
                CloseHandle(event);
            }
        }
        AsyncWaitState(const AsyncWaitState&) = delete;
        AsyncWaitState& operator=(const AsyncWaitState&) = delete;
    };

    template <typename TResult>
    bool waitForAsyncOpBlocking(QaflWinRtAbi::IAsyncOp<TResult>* op,
                                const GUID& handlerIid,
                                DWORD timeoutMs,
                                TResult& resultOut)
    {
        if (!op) {
            return false;
        }
        auto state = std::make_shared<AsyncWaitState>();
        if (!state->event) {
            return false;
        }
        std::shared_ptr<TResult> resultHolder = std::make_shared<TResult>();
        auto* handler = new ComAsyncCompletedHandler<TResult>(
            handlerIid, [state, resultHolder](QaflWinRtAbi::IAsyncOp<TResult>* asyncOp, AsyncStatus status) {
                if (status == AsyncStatus::Completed && asyncOp) {
                    TResult r{};
                    if (SUCCEEDED(asyncOp->lpVtbl->GetResults(asyncOp, &r))) {
                        *resultHolder = r;
                    }
                }
                state->completed.store(true, std::memory_order_release);
                SetEvent(state->event);
            });
        op->lpVtbl->AddRef(op);
        const HRESULT hrPut = op->lpVtbl->put_Completed(op, handler);
        handler->Release();
        if (FAILED(hrPut)) {
            op->lpVtbl->Release(op);
            return false;
        }
        const DWORD waitResult = WaitForSingleObject(state->event, timeoutMs);
        op->lpVtbl->Release(op);
        if (waitResult != WAIT_OBJECT_0 || !state->completed.load(std::memory_order_acquire)) {
            return false;
        }
        resultOut = *resultHolder;
        return true;
    }

    bool bufferToBytes(QaflWinRtAbi::IBuffer* buffer, QByteArray& out)
    {
        out.clear();
        if (!buffer) {
            return false;
        }
        UINT32 length = 0;
        if (FAILED(buffer->lpVtbl->get_Length(buffer, &length)) || length == 0 || length > MaxSealedBlobBytes) {
            return false;
        }
        Windows::Storage::Streams::IBufferByteAccess* byteAccess = nullptr;
        const HRESULT hrQ =
            buffer->lpVtbl->QueryInterface(buffer, kIidBufferByteAccess, reinterpret_cast<void**>(&byteAccess));
        if (FAILED(hrQ) || !byteAccess) {
            return false;
        }
        byte* raw = nullptr;
        const HRESULT hrB = byteAccess->Buffer(&raw);
        byteAccess->Release();
        if (FAILED(hrB) || !raw) {
            return false;
        }
        out = QByteArray(reinterpret_cast<const char*>(raw), static_cast<int>(length));
        return true;
    }

    // Real Windows Hello signer (KeyCredentialManager RequestSignAsync). Runs COM work on a
    // worker thread with RoInitialize(MULTITHREADED), hops back for the callback delivery via
    // the existing promptMessage-less finish lambda pattern, mirroring upstream's AsyncTask
    // blocking .get() model but without C++/WinRT (MinGW has no winrt/base.h).
    WindowsHello::SignResult signWithKeyCredentialSync(const QByteArray& challenge)
    {
        WindowsHello::SignResult result;
        if (challenge.isEmpty() || challenge.size() > MaxSealedBlobBytes) {
            result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            return result;
        }

        const HRESULT hrInit = RoInitialize(RO_INIT_MULTITHREADED);
        const bool shouldUninit = (hrInit == S_OK || hrInit == S_FALSE);
        auto finishWith = [shouldUninit, &result](WindowsHello::SignResult r) {
            if (shouldUninit) {
                RoUninitialize();
            }
            result = std::move(r);
        };

        HSTRING_HEADER classHeader{};
        HSTRING hClassName = nullptr;
        constexpr wchar_t managerClass[] = L"Windows.Security.Credentials.KeyCredentialManager";
        if (FAILED(WindowsCreateStringReference(
                managerClass, static_cast<UINT32>(std::wcslen(managerClass)), &classHeader, &hClassName))) {
            WindowsHello::SignResult r;
            r.error = QObject::tr("Could not initialize Windows Hello.");
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::IKeyCredentialManagerStatics* statics = nullptr;
        if (FAILED(
                RoGetActivationFactory(hClassName, kIidKeyCredentialManagerStatics, reinterpret_cast<void**>(&statics)))
            || !statics) {
            WindowsHello::SignResult r;
            r.error = QObject::tr("Could not initialize Windows Hello.");
            finishWith(std::move(r));
            return result;
        }

        // Try RequestCreateAsync(FailIfExists); on CredentialAlreadyExists fall back to OpenAsync.
        HSTRING_HEADER nameHeader{};
        HSTRING hName = nullptr;
        if (FAILED(WindowsCreateStringReference(
                HelloKeyName, static_cast<UINT32>(std::wcslen(HelloKeyName)), &nameHeader, &hName))) {
            statics->lpVtbl->Release(statics);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Could not initialize Windows Hello.");
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialRetrievalResult*>* createOp = nullptr;
        const HRESULT hrCreate =
            statics->lpVtbl->RequestCreateAsync(statics, hName, QaflWinRtAbi::CredCreate_FailIfExists, &createOp);
        if (FAILED(hrCreate) || !createOp) {
            WindowsDeleteString(hName);
            statics->lpVtbl->Release(statics);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to create Windows Hello credential.");
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::IKeyCredentialRetrievalResult* retrieval = nullptr;
        const bool createOk = waitForAsyncOpBlocking<QaflWinRtAbi::IKeyCredentialRetrievalResult*>(
            createOp, kIidAsyncOpKeyCredentialRetrievalHandler, 30000, retrieval);
        createOp->lpVtbl->Release(createOp);
        if (!createOk || !retrieval) {
            WindowsDeleteString(hName);
            statics->lpVtbl->Release(statics);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to create Windows Hello credential.");
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::KeyCredentialStatus createStatus = QaflWinRtAbi::CredStatus_UnknownError;
        retrieval->lpVtbl->get_Status(retrieval, &createStatus);

        QaflWinRtAbi::IKeyCredential* credential = nullptr;
        if (createStatus == QaflWinRtAbi::CredStatus_Success) {
            retrieval->lpVtbl->get_Credential(retrieval, &credential);
        } else if (createStatus == QaflWinRtAbi::CredStatus_CredentialAlreadyExists) {
            retrieval->lpVtbl->Release(retrieval);
            QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialRetrievalResult*>* openOp = nullptr;
            const HRESULT hrOpen = statics->lpVtbl->OpenAsync(statics, hName, &openOp);
            if (FAILED(hrOpen) || !openOp) {
                WindowsDeleteString(hName);
                statics->lpVtbl->Release(statics);
                WindowsHello::SignResult r;
                r.error = QObject::tr("Failed to create Windows Hello credential.");
                finishWith(std::move(r));
                return result;
            }
            QaflWinRtAbi::IKeyCredentialRetrievalResult* openRetrieval = nullptr;
            const bool openOk = waitForAsyncOpBlocking<QaflWinRtAbi::IKeyCredentialRetrievalResult*>(
                openOp, kIidAsyncOpKeyCredentialRetrievalHandler, 30000, openRetrieval);
            openOp->lpVtbl->Release(openOp);
            if (!openOk || !openRetrieval) {
                WindowsDeleteString(hName);
                statics->lpVtbl->Release(statics);
                WindowsHello::SignResult r;
                r.error = QObject::tr("Failed to create Windows Hello credential.");
                finishWith(std::move(r));
                return result;
            }
            QaflWinRtAbi::KeyCredentialStatus openStatus = QaflWinRtAbi::CredStatus_UnknownError;
            openRetrieval->lpVtbl->get_Status(openRetrieval, &openStatus);
            if (openStatus != QaflWinRtAbi::CredStatus_Success) {
                openRetrieval->lpVtbl->Release(openRetrieval);
                WindowsDeleteString(hName);
                statics->lpVtbl->Release(statics);
                WindowsHello::SignResult r;
                r.error = QObject::tr("Failed to create Windows Hello credential.");
                finishWith(std::move(r));
                return result;
            }
            openRetrieval->lpVtbl->get_Credential(openRetrieval, &credential);
            openRetrieval->lpVtbl->Release(openRetrieval);
        } else {
            retrieval->lpVtbl->Release(retrieval);
            WindowsDeleteString(hName);
            statics->lpVtbl->Release(statics);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to create Windows Hello credential.");
            if (createStatus == QaflWinRtAbi::CredStatus_UserCanceled) {
                r.userCanceled = true;
            }
            finishWith(std::move(r));
            return result;
        }
        retrieval->lpVtbl->Release(retrieval);
        WindowsDeleteString(hName);
        statics->lpVtbl->Release(statics);
        if (!credential) {
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to create Windows Hello credential.");
            finishWith(std::move(r));
            return result;
        }

        // Build IBuffer from challenge via CryptographicBuffer.CreateFromByteArray.
        HSTRING_HEADER cryptoHeader{};
        HSTRING hCryptoClass = nullptr;
        constexpr wchar_t cryptoClass[] = L"Windows.Security.Cryptography.CryptographicBuffer";
        if (FAILED(WindowsCreateStringReference(
                cryptoClass, static_cast<UINT32>(std::wcslen(cryptoClass)), &cryptoHeader, &hCryptoClass))) {
            credential->lpVtbl->Release(credential);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Could not initialize Windows Hello.");
            finishWith(std::move(r));
            return result;
        }
        QaflWinRtAbi::ICryptographicBufferStatics* cryptoStatics = nullptr;
        if (FAILED(RoGetActivationFactory(
                hCryptoClass, kIidCryptographicBufferStatics, reinterpret_cast<void**>(&cryptoStatics)))
            || !cryptoStatics) {
            credential->lpVtbl->Release(credential);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Could not initialize Windows Hello.");
            finishWith(std::move(r));
            return result;
        }
        QaflWinRtAbi::IBuffer* challengeBuffer = nullptr;
        const HRESULT hrBuf =
            cryptoStatics->lpVtbl->CreateFromByteArray(cryptoStatics,
                                                       static_cast<UINT32>(challenge.size()),
                                                       reinterpret_cast<BYTE*>(const_cast<char*>(challenge.data())),
                                                       &challengeBuffer);
        cryptoStatics->lpVtbl->Release(cryptoStatics);
        if (FAILED(hrBuf) || !challengeBuffer) {
            credential->lpVtbl->Release(credential);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialOperationResult*>* signOp = nullptr;
        const HRESULT hrSign = credential->lpVtbl->RequestSignAsync(credential, challengeBuffer, &signOp);
        challengeBuffer->lpVtbl->Release(challengeBuffer);
        if (FAILED(hrSign) || !signOp) {
            credential->lpVtbl->Release(credential);
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::IKeyCredentialOperationResult* opResult = nullptr;
        const bool signOk = waitForAsyncOpBlocking<QaflWinRtAbi::IKeyCredentialOperationResult*>(
            signOp, kIidAsyncOpKeyCredentialOperationHandler, 120000, opResult);
        signOp->lpVtbl->Release(signOp);
        credential->lpVtbl->Release(credential);
        if (!signOk || !opResult) {
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::KeyCredentialStatus signStatus = QaflWinRtAbi::CredStatus_UnknownError;
        opResult->lpVtbl->get_Status(opResult, &signStatus);
        if (signStatus != QaflWinRtAbi::CredStatus_Success) {
            opResult->lpVtbl->Release(opResult);
            WindowsHello::SignResult r;
            if (signStatus == QaflWinRtAbi::CredStatus_UserCanceled) {
                r.userCanceled = true;
            } else if (signStatus == QaflWinRtAbi::CredStatus_NotFound
                       || signStatus == QaflWinRtAbi::CredStatus_SecurityDeviceLocked) {
                r.error = QObject::tr("Windows Hello is not configured on this device.");
            } else {
                r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            }
            finishWith(std::move(r));
            return result;
        }

        QaflWinRtAbi::IBuffer* sigBuffer = nullptr;
        const HRESULT hrGet = opResult->lpVtbl->get_Result(opResult, &sigBuffer);
        opResult->lpVtbl->Release(opResult);
        if (FAILED(hrGet) || !sigBuffer) {
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            finishWith(std::move(r));
            return result;
        }
        QByteArray signature;
        const bool bytesOk = bufferToBytes(sigBuffer, signature);
        sigBuffer->lpVtbl->Release(sigBuffer);
        if (!bytesOk || signature.isEmpty()) {
            WindowsHello::SignResult r;
            r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            finishWith(std::move(r));
            return result;
        }
        WindowsHello::SignResult r;
        r.ok = true;
        r.signature = std::move(signature);
        finishWith(std::move(r));
        return result;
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

QByteArray WindowsHello::deriveWrappingKey(const QByteArray& signature, const QUuid& dbUuid) const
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
        Botan::secure_vector<uint8_t> derived = hkdf->derive_key(32, sigSpan, saltSpan, infoSpan);
        return {reinterpret_cast<const char*>(derived.data()), static_cast<int>(derived.size())};
    } catch (...) {
        return {};
    }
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

bool WindowsHello::encryptWithWrappingKey(const QByteArray& wrappingKey,
                                          const QByteArray& associatedData,
                                          const QByteArray& nonce,
                                          const QByteArray& plaintext,
                                          QByteArray& ciphertextOut) const
{
    ciphertextOut.clear();
    if (wrappingKey.size() != 32 || nonce.size() != NonceSize) {
        return false;
    }
    try {
        auto cipher = Botan::AEAD_Mode::create_or_throw("AES-256/GCM", Botan::Cipher_Dir::Encryption);
        cipher->set_key(reinterpret_cast<const uint8_t*>(wrappingKey.constData()),
                        static_cast<size_t>(wrappingKey.size()));
        cipher->set_associated_data(
            std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(associatedData.constData()),
                                     static_cast<size_t>(associatedData.size())));
        cipher->start(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(nonce.constData()),
                                               static_cast<size_t>(nonce.size())));
        Botan::secure_vector<uint8_t> buf(reinterpret_cast<const uint8_t*>(plaintext.constData()),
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

bool WindowsHello::decryptWithWrappingKey(const QByteArray& wrappingKey,
                                          const QByteArray& associatedData,
                                          const QByteArray& nonce,
                                          const QByteArray& ciphertext,
                                          QByteArray& plaintextOut) const
{
    plaintextOut.clear();
    if (wrappingKey.size() != 32 || nonce.size() != NonceSize || ciphertext.size() < GcmTagSize) {
        return false;
    }
    try {
        auto cipher = Botan::AEAD_Mode::create_or_throw("AES-256/GCM", Botan::Cipher_Dir::Decryption);
        cipher->set_key(reinterpret_cast<const uint8_t*>(wrappingKey.constData()),
                        static_cast<size_t>(wrappingKey.size()));
        cipher->set_associated_data(
            std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(associatedData.constData()),
                                     static_cast<size_t>(associatedData.size())));
        cipher->start(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(nonce.constData()),
                                               static_cast<size_t>(nonce.size())));
        Botan::secure_vector<uint8_t> buf(reinterpret_cast<const uint8_t*>(ciphertext.constData()),
                                          reinterpret_cast<const uint8_t*>(ciphertext.constData()) + ciphertext.size());
        cipher->finish(buf);
        plaintextOut = QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<int>(buf.size()));
        return true;
    } catch (...) {
        plaintextOut.clear();
        return false;
    }
}

WindowsHello::SignResult WindowsHello::signChallenge(const QByteArray& challenge) const
{
    if (m_signer) {
        return m_signer(challenge);
    }
    // No injected signer: run the real KeyCredentialManager signer on a worker thread so
    // its blocking WaitForSingleObject never stalls the GUI thread during the Hello prompt.
    auto resultHolder = std::make_shared<SignResult>();
    auto doneEvent = std::make_shared<AsyncWaitState>();
    if (!doneEvent->event) {
        SignResult r;
        r.error = QObject::tr("Could not initialize Windows Hello.");
        return r;
    }
    QThread* worker = QThread::create([challenge, resultHolder, doneEvent]() {
        *resultHolder = signWithKeyCredentialSync(challenge);
        SetEvent(doneEvent->event);
    });
    QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
    const DWORD waitResult = WaitForSingleObject(doneEvent->event, 180000);
    if (waitResult != WAIT_OBJECT_0) {
        SignResult r;
        r.error = QObject::tr("Failed to sign challenge using Windows Hello.");
        return r;
    }
    return *resultHolder;
}

void WindowsHello::secureDeleteFile(const QString& path) const
{
    secureDelete(path);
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

bool WindowsHello::readBlob(const QUuid& dbUuid, BlobHeader& out) const
{
    const QString path = sealedFilePath(dbUuid);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return false;
    }
    const QByteArray raw = readAllFileBytes(path);
    if (raw.size() < 8 || raw.size() > static_cast<qsizetype>(MaxSealedBlobBytes)) {
        secureDelete(path);
        return false;
    }
    if (!raw.startsWith(QByteArrayView(LegacyMagic, sizeof(LegacyMagic)))) {
        // Not a legacy blob; caller decides whether it is a valid v2 blob.
        // Fall through to v2 parsing below (magic check inside).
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
        return LookupState::Missing;
    }

    const QByteArray raw = readAllFileBytes(path);
    if (raw.startsWith(QByteArrayView(LegacyMagic, sizeof(LegacyMagic)))) {
        secureDelete(path);
        return LookupState::LegacyFormat;
    }

    BlobHeader header;
    if (!readBlob(dbUuid, header)) {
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

    // Fresh per-enroll challenge and nonce.
    QByteArray challenge = randomGen()->randomArray(ChallengeSize);
    QByteArray nonce = randomGen()->randomArray(NonceSize);
    if (challenge.size() != ChallengeSize || nonce.size() != NonceSize) {
        m_error = QObject::tr("Failed to sign challenge using Windows Hello.");
        return false;
    }

    // Determinism self-check: two signatures over the same challenge must be identical.
    // If the signer is non-deterministic, wrapping would be unrecoverable, so refuse.
    SignResult sig1 = signChallenge(challenge);
    if (!sig1.ok) {
        if (sig1.userCanceled) {
            m_lastOutcome = Outcome::UserCanceled;
            m_error = sig1.error;
        } else {
            m_error = sig1.error.isEmpty() ? QObject::tr("Failed to sign challenge using Windows Hello.") : sig1.error;
        }
        return false;
    }
    SignResult sig2 = signChallenge(challenge);
    if (!sig2.ok) {
        if (sig2.userCanceled) {
            m_lastOutcome = Outcome::UserCanceled;
            m_error = sig2.error;
        } else {
            m_error = sig2.error.isEmpty() ? QObject::tr("Failed to sign challenge using Windows Hello.") : sig2.error;
        }
        return false;
    }
    if (!constantTimeEqual(sig1.signature, sig2.signature)) {
        m_error =
            QObject::tr("Windows Hello signing is not deterministic on this device. Quick Unlock cannot be enabled.");
        m_lastOutcome = Outcome::Unavailable;
        return false;
    }

    QByteArray wrappingKey = deriveWrappingKey(sig1.signature, dbUuid);
    ScopedByteScrubber scrubWrappingKey{wrappingKey};
    if (wrappingKey.size() != 32) {
        m_error = QObject::tr("Failed to sign challenge using Windows Hello.");
        return false;
    }

    const QByteArray entropy = deriveSessionEntropy(dbUuid, session);
    const QByteArray sessionTag = deriveSessionTag(entropy);

    QByteArray ciphertext;
    const QByteArray aad = blobAssociatedData(dbUuid, nowEpoch, sessionTag, challenge);
    if (!encryptWithWrappingKey(wrappingKey, aad, nonce, key, ciphertext)) {
        m_error = QObject::tr("Failed to encrypt Quick Unlock key.");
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

    BlobHeader header;
    const LookupState state = inspectSealedKey(dbUuid, &header);
    if (state == LookupState::Expired) {
        outcomeOut = Outcome::Expired;
        errorOut = QObject::tr("Enter your master password to refresh Windows Hello.");
        return false;
    }
    if (state == LookupState::LegacyFormat) {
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

    const SignResult sig = signChallenge(header.challenge);
    if (!sig.ok) {
        if (sig.userCanceled) {
            outcomeOut = Outcome::UserCanceled;
            errorOut.clear();
        } else {
            outcomeOut = Outcome::Error;
            errorOut = sig.error.isEmpty() ? QObject::tr("Failed to sign challenge using Windows Hello.") : sig.error;
        }
        return false;
    }

    QByteArray wrappingKey = deriveWrappingKey(sig.signature, dbUuid);
    ScopedByteScrubber scrubWrappingKey{wrappingKey};
    if (wrappingKey.size() != 32) {
        outcomeOut = Outcome::Error;
        errorOut = QObject::tr("Windows Hello verification failed.");
        return false;
    }

    QByteArray plaintext;
    const QByteArray aad =
        blobAssociatedData(dbUuid, header.masterUnlockEpoch, header.sessionTag, header.challenge);
    if (!decryptWithWrappingKey(wrappingKey, aad, header.nonce, header.ciphertext, plaintext)) {
        // GCM failure with an otherwise-correct Hello signature means the blob was
        // tampered with (or the vault key changed): wipe it so the user re-enrolls
        // via the master password. A wrong-signature failure (signer produced a
        // different signature) also lands here and is wiped for the same reason:
        // the stored challenge can never decrypt with this signer again.
        secureDelete(sealedFilePath(dbUuid));
        outcomeOut = Outcome::Error;
        errorOut = QObject::tr("Windows Hello verification failed.");
        return false;
    }

    keyOut = std::move(plaintext);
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

    // Signing via RequestSignAsync already shows the Hello prompt (one prompt total).
    // A configured consent provider (tests only) is invoked first for compatibility;
    // production has no provider set and never shows a separate UserConsentVerifier prompt.
    auto sharedCallback = std::make_shared<RequestKeyCallback>(std::move(callback));
    auto doUnseal = [this, dbUuid, sharedCallback]() {
        QByteArray key;
        QString unsealError;
        Outcome unsealOutcome = Outcome::Error;
        if (!unsealKey(dbUuid, key, unsealError, unsealOutcome)) {
            m_lastOutcome = unsealOutcome;
            m_error = unsealError;
            if (sharedCallback && *sharedCallback) {
                (*sharedCallback)(unsealOutcome, {}, unsealError);
            }
            return;
        }
        m_lastOutcome = Outcome::Success;
        m_error.clear();
        if (sharedCallback && *sharedCallback) {
            (*sharedCallback)(Outcome::Success, key, {});
        }
    };

    if (m_consentProvider) {
        m_consentProvider(parentWindowId,
                          promptMessage,
                          [this, sharedCallback, doUnseal](Outcome consentOutcome, const QString& consentError) {
                              if (consentOutcome != Outcome::Success) {
                                  m_lastOutcome = consentOutcome;
                                  m_error = consentError;
                                  if (sharedCallback && *sharedCallback) {
                                      (*sharedCallback)(consentOutcome, {}, consentError);
                                  }
                                  return;
                              }
                              doUnseal();
                          });
        return;
    }

    doUnseal();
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
    requestKeyAsync(dbUuid, 0, {}, [&](Outcome outcome, const QByteArray& outKey, const QString& err) {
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
    const LookupState state = inspectSealedKey(dbUuid);
    return state == LookupState::Expired || state == LookupState::LegacyFormat;
}

void WindowsHello::reset(const QUuid& dbUuid)
{
    const QString path = sealedFilePath(dbUuid);
    if (!path.isEmpty()) {
        secureDelete(path);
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
        secureDelete(dir.filePath(name));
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

void WindowsHello::setSignerForTesting(Signer signer)
{
    m_signer = std::move(signer);
}
