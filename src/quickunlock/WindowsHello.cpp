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
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QtEndian>

#include <botan/aead.h>
#include <botan/kdf.h>
#include <botan/secmem.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <type_traits>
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
        CredStatus_AlgorithmNotSupported = 7,
    };

    enum KeyCredentialCreationOption : int
    {
        CredCreate_ReplaceExisting = 0,
        CredCreate_FailIfExists = 1,
    };

    struct WindowId
    {
        UINT64 Value = 0;
    };
    static_assert(std::is_trivially_copyable_v<WindowId> && sizeof(WindowId) == 8,
                  "Windows.UI.WindowId must be an 8-byte trivially copyable struct");

    struct IAsyncInfoC;
    struct IAsyncInfoCVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IAsyncInfoC* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IAsyncInfoC* This);
        ULONG(STDMETHODCALLTYPE* Release)(IAsyncInfoC* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IAsyncInfoC* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IAsyncInfoC* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IAsyncInfoC* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* get_Id)(IAsyncInfoC* This, UINT32* id);
        HRESULT(STDMETHODCALLTYPE* get_Status)(IAsyncInfoC* This, AsyncStatus* status);
        HRESULT(STDMETHODCALLTYPE* get_ErrorCode)(IAsyncInfoC* This, HRESULT* errorCode);
        HRESULT(STDMETHODCALLTYPE* Cancel)(IAsyncInfoC* This);
        HRESULT(STDMETHODCALLTYPE* Close)(IAsyncInfoC* This);
    };
    struct IAsyncInfoC
    {
        const IAsyncInfoCVtbl* lpVtbl;
    };
    static_assert(offsetof(IAsyncInfoCVtbl, Cancel) == 9 * sizeof(void*), "IAsyncInfo::Cancel must be vtable slot 9");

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
    static_assert(offsetof(IBufferVtbl, put_Length) == 8 * sizeof(void*), "IBuffer::put_Length must be vtable slot 8");

    struct IBufferByteAccess;
    struct IBufferByteAccessVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IBufferByteAccess* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IBufferByteAccess* This);
        ULONG(STDMETHODCALLTYPE* Release)(IBufferByteAccess* This);
        HRESULT(STDMETHODCALLTYPE* Buffer)(IBufferByteAccess* This, BYTE** value);
    };
    struct IBufferByteAccess
    {
        const IBufferByteAccessVtbl* lpVtbl;
    };
    static_assert(offsetof(IBufferByteAccessVtbl, Buffer) == 3 * sizeof(void*),
                  "IBufferByteAccess::Buffer must be vtable slot 3");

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
    static_assert(offsetof(IKeyCredentialVtbl, RequestSignAsync) == 9 * sizeof(void*),
                  "IKeyCredential::RequestSignAsync must be vtable slot 9");

    struct IKeyCredentialWithWindow;
    struct IKeyCredentialWithWindowVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IKeyCredentialWithWindow* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IKeyCredentialWithWindow* This);
        ULONG(STDMETHODCALLTYPE* Release)(IKeyCredentialWithWindow* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IKeyCredentialWithWindow* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IKeyCredentialWithWindow* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IKeyCredentialWithWindow* This, TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* RequestSignForWindowAsync)(IKeyCredentialWithWindow* This,
                                                              WindowId window,
                                                              IBuffer* data,
                                                              IAsyncOp<IKeyCredentialOperationResult*>** value);
    };
    struct IKeyCredentialWithWindow
    {
        const IKeyCredentialWithWindowVtbl* lpVtbl;
    };
    static_assert(offsetof(IKeyCredentialWithWindowVtbl, RequestSignForWindowAsync) == 6 * sizeof(void*),
                  "IKeyCredentialWithWindow::RequestSignForWindowAsync must be vtable slot 6");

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
    static_assert(offsetof(IKeyCredentialOperationResultVtbl, get_Result) == 6 * sizeof(void*),
                  "IKeyCredentialOperationResult::get_Result must be vtable slot 6");
    static_assert(offsetof(IKeyCredentialOperationResultVtbl, get_Status) == 7 * sizeof(void*),
                  "IKeyCredentialOperationResult::get_Status must be vtable slot 7");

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
    static_assert(offsetof(IKeyCredentialRetrievalResultVtbl, get_Credential) == 6 * sizeof(void*),
                  "IKeyCredentialRetrievalResult::get_Credential must be vtable slot 6");
    static_assert(offsetof(IKeyCredentialRetrievalResultVtbl, get_Status) == 7 * sizeof(void*),
                  "IKeyCredentialRetrievalResult::get_Status must be vtable slot 7");

    struct IKeyCredentialManagerStatics;
    struct IKeyCredentialManagerStaticsVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IKeyCredentialManagerStatics* This, REFIID riid, void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IKeyCredentialManagerStatics* This);
        ULONG(STDMETHODCALLTYPE* Release)(IKeyCredentialManagerStatics* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IKeyCredentialManagerStatics* This, ULONG* iidCount, IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IKeyCredentialManagerStatics* This, HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IKeyCredentialManagerStatics* This, TrustLevel* trustLevel);
        // WinRT boolean is 1 byte (uint8_t / unsigned char), never int.
        HRESULT(STDMETHODCALLTYPE* IsSupportedAsync)(IKeyCredentialManagerStatics* This, IAsyncOp<uint8_t>** operation);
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
    static_assert(offsetof(IKeyCredentialManagerStaticsVtbl, IsSupportedAsync) == 6 * sizeof(void*),
                  "IKeyCredentialManagerStatics::IsSupportedAsync must be vtable slot 6");
    static_assert(offsetof(IKeyCredentialManagerStaticsVtbl, RequestCreateAsync) == 8 * sizeof(void*),
                  "IKeyCredentialManagerStatics::RequestCreateAsync must be vtable slot 8");
    static_assert(offsetof(IKeyCredentialManagerStaticsVtbl, OpenAsync) == 9 * sizeof(void*),
                  "IKeyCredentialManagerStatics::OpenAsync must be vtable slot 9");

    struct IKeyCredentialManagerCreateWithWindowStatics;
    struct IKeyCredentialManagerCreateWithWindowStaticsVtbl
    {
        HRESULT(STDMETHODCALLTYPE* QueryInterface)(IKeyCredentialManagerCreateWithWindowStatics* This,
                                                   REFIID riid,
                                                   void** ppvObject);
        ULONG(STDMETHODCALLTYPE* AddRef)(IKeyCredentialManagerCreateWithWindowStatics* This);
        ULONG(STDMETHODCALLTYPE* Release)(IKeyCredentialManagerCreateWithWindowStatics* This);
        HRESULT(STDMETHODCALLTYPE* GetIids)(IKeyCredentialManagerCreateWithWindowStatics* This,
                                            ULONG* iidCount,
                                            IID** iids);
        HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(IKeyCredentialManagerCreateWithWindowStatics* This,
                                                        HSTRING* className);
        HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(IKeyCredentialManagerCreateWithWindowStatics* This,
                                                  TrustLevel* trustLevel);
        HRESULT(STDMETHODCALLTYPE* RequestCreateForWindowAsync)(IKeyCredentialManagerCreateWithWindowStatics* This,
                                                                WindowId window,
                                                                HSTRING name,
                                                                KeyCredentialCreationOption option,
                                                                IAsyncOp<IKeyCredentialRetrievalResult*>** value);
    };
    struct IKeyCredentialManagerCreateWithWindowStatics
    {
        const IKeyCredentialManagerCreateWithWindowStaticsVtbl* lpVtbl;
    };
    static_assert(offsetof(IKeyCredentialManagerCreateWithWindowStaticsVtbl, RequestCreateForWindowAsync)
                      == 6 * sizeof(void*),
                  "IKeyCredentialManagerCreateWithWindowStatics::RequestCreateForWindowAsync must be vtable slot 6");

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
                                            uint8_t* isEqual);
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
    static_assert(offsetof(ICryptographicBufferStaticsVtbl, CreateFromByteArray) == 9 * sizeof(void*),
                  "ICryptographicBufferStatics::CreateFromByteArray must be vtable slot 9");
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

    const GUID kIidAsyncInfo = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
    const GUID kIidAgileObject = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
    const GUID kIidKeyCredentialManagerStatics = {0x6aac468b,
                                                  0x0ef1,
                                                  0x4ce0,
                                                  {0x82, 0x90, 0x41, 0x06, 0xda, 0x6a, 0x63, 0xb5}};
    const GUID kIidKeyCredentialManagerCreateWithWindowStatics = {0x30b1b9c9,
                                                                  0x61ef,
                                                                  0x43e8,
                                                                  {0x88, 0xac, 0xcc, 0x43, 0x3b, 0x38, 0xd1, 0xa6}};
    const GUID kIidKeyCredentialWithWindow = {0x050deb3b,
                                              0xb19c,
                                              0x4635,
                                              {0x9d, 0xf6, 0x56, 0x50, 0xd6, 0x6c, 0x62, 0xb1}};
    const GUID kIidCryptographicBufferStatics = {0x320b7e22,
                                                 0x3cb0,
                                                 0x4cdf,
                                                 {0x86, 0x63, 0x1d, 0x28, 0x91, 0x00, 0x65, 0xeb}};
    const GUID kIidAsyncOpBooleanHandler = {0xc1d3d1a2,
                                            0xae17,
                                            0x5a5f,
                                            {0xb5, 0xa2, 0xbd, 0xcc, 0x88, 0x44, 0x88, 0x9a}};
    const GUID kIidAsyncOpKeyCredentialRetrievalHandler = {0x03ea60b1,
                                                           0xa874,
                                                           0x58ce,
                                                           {0x8e, 0x8e, 0xff, 0xf4, 0x48, 0xb6, 0x73, 0x3e}};
    const GUID kIidAsyncOpKeyCredentialOperationHandler = {0x39b4609a,
                                                           0x0202,
                                                           0x55fa,
                                                           {0x80, 0x05, 0x6f, 0x83, 0x70, 0x9e, 0x20, 0xf3}};
    const GUID kIidBufferByteAccess = {0x905a0fef, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};

    // RAII smart pointer for pure C-ABI COM structs (lpVtbl->Release on destruction).
    // Prevents both leaks and double-Release bugs structurally.
    template <typename T>
    class ComPtr
    {
    public:
        ComPtr() = default;
        explicit ComPtr(T* ptr) noexcept
            : m_ptr(ptr)
        {
        }
        ~ComPtr()
        {
            reset();
        }
        ComPtr(const ComPtr&) = delete;
        ComPtr& operator=(const ComPtr&) = delete;
        ComPtr(ComPtr&& other) noexcept
            : m_ptr(other.m_ptr)
        {
            other.m_ptr = nullptr;
        }
        ComPtr& operator=(ComPtr&& other) noexcept
        {
            if (this != &other) {
                reset();
                m_ptr = other.m_ptr;
                other.m_ptr = nullptr;
            }
            return *this;
        }

        void reset(T* ptr = nullptr) noexcept
        {
            if (m_ptr) {
                T* old = m_ptr;
                m_ptr = nullptr;
                old->lpVtbl->Release(old);
            }
            m_ptr = ptr;
        }

        T* get() const noexcept
        {
            return m_ptr;
        }

        T* operator->() const noexcept
        {
            return m_ptr;
        }

        T** put() noexcept
        {
            reset();
            return &m_ptr;
        }

        void** putVoid() noexcept
        {
            reset();
            return reinterpret_cast<void**>(&m_ptr);
        }

        explicit operator bool() const noexcept
        {
            return m_ptr != nullptr;
        }

    private:
        T* m_ptr = nullptr;
    };

    // RAII RoInitialize/RoUninitialize guard. Must be declared BEFORE any ComPtr in the same
    // scope so every COM interface is Released prior to RoUninitialize().
    class ScopedRoInit
    {
    public:
        explicit ScopedRoInit(RO_INIT_TYPE initType) noexcept
            : m_hr(RoInitialize(initType))
            , m_shouldUninit(m_hr == S_OK || m_hr == S_FALSE)
        {
        }
        ~ScopedRoInit()
        {
            if (m_shouldUninit) {
                RoUninitialize();
            }
        }
        bool ok() const noexcept
        {
            return SUCCEEDED(m_hr) || m_hr == RPC_E_CHANGED_MODE;
        }
        ScopedRoInit(const ScopedRoInit&) = delete;
        ScopedRoInit& operator=(const ScopedRoInit&) = delete;

    private:
        HRESULT m_hr = E_FAIL;
        bool m_shouldUninit = false;
    };

    // Fast-pass stack HSTRING wrapper (must not call WindowsDeleteString and must not be moved).
    class FastPassHString
    {
    public:
        explicit FastPassHString(const wchar_t* text) noexcept
        {
            if (text) {
                m_hr = WindowsCreateStringReference(
                    text, static_cast<UINT32>(std::wcslen(text)), &m_header, &m_handle);
            }
        }
        bool ok() const noexcept
        {
            return SUCCEEDED(m_hr) && m_handle != nullptr;
        }
        HSTRING get() const noexcept
        {
            return m_handle;
        }
        FastPassHString(const FastPassHString&) = delete;
        FastPassHString& operator=(const FastPassHString&) = delete;

    private:
        HSTRING_HEADER m_header{};
        HSTRING m_handle = nullptr;
        HRESULT m_hr = E_INVALIDARG;
    };

    bool resolveWindowId(quintptr parentWindowId, QaflWinRtAbi::WindowId& out) noexcept
    {
        out.Value = 0;
        if (parentWindowId == 0) {
            return false;
        }
        HWND hwnd = reinterpret_cast<HWND>(parentWindowId);
        if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
            return false;
        }
        using GetWindowIdFromWindowFn = HRESULT(WINAPI*)(HWND, QaflWinRtAbi::WindowId*);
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
        QaflWinRtAbi::WindowId id{};
        if (FAILED(fn(hwnd, &id)) || id.Value == 0) {
            return false;
        }
        out = id;
        return true;
    }

    // Brings the Windows Hello credential dialog to the foreground on Windows 10 / older Windows 11
    // builds where window-parented KeyCredential APIs are not available.
    void queueSecurityPromptFocus(std::shared_ptr<std::atomic<bool>> done, int attempt = 0)
    {
        auto* app = QCoreApplication::instance();
        if (!app || (done && done->load(std::memory_order_acquire))) {
            return;
        }
        auto scheduleOnMain = [app, done = std::move(done), attempt]() mutable {
            if (done && done->load(std::memory_order_acquire)) {
                return;
            }
            QTimer::singleShot(attempt == 0 ? 350 : 500, app, [done = std::move(done), attempt]() mutable {
                if (done && done->load(std::memory_order_acquire)) {
                    return;
                }
                HWND hWnd = FindWindowW(L"Credential Dialog Xaml Host", nullptr);
                if (hWnd) {
                    SetForegroundWindow(hWnd);
                } else if (attempt < 3) {
                    queueSecurityPromptFocus(std::move(done), attempt + 1);
                }
            });
        };
        if (QThread::currentThread() == app->thread()) {
            scheduleOnMain();
        } else {
            QMetaObject::invokeMethod(app, std::move(scheduleOnMain), Qt::QueuedConnection);
        }
    }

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
            try {
                if (m_callback) {
                    auto cb = std::move(m_callback);
                    cb(asyncInfo, asyncStatus);
                }
                return S_OK;
            } catch (...) {
                // Never allow a C++ exception to escape a COM callback on a WinRT MTA thread.
                return E_FAIL;
            }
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

    enum class AsyncWaitStatus
    {
        Completed,
        Canceled,
        TimedOut,
        Error,
    };

    // Blocking wait helper for WinRT IAsyncOperation<T> calls.
    // Thread-safe against timeout races: if the waiter times out before or during Invoke(),
    // any COM pointer returned by GetResults() is safely Released and never leaked.
    template <typename TResult>
    struct AsyncOpWaitState
    {
        HANDLE event = nullptr;
        std::mutex mutex;
        bool abandoned = false;
        AsyncWaitStatus status = AsyncWaitStatus::Error;
        TResult value{};

        AsyncOpWaitState()
            : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
        {
        }
        ~AsyncOpWaitState()
        {
            if constexpr (std::is_pointer_v<TResult>) {
                if (value) {
                    value->lpVtbl->Release(value);
                    value = nullptr;
                }
            }
            if (event) {
                CloseHandle(event);
                event = nullptr;
            }
        }
        AsyncOpWaitState(const AsyncOpWaitState&) = delete;
        AsyncOpWaitState& operator=(const AsyncOpWaitState&) = delete;
    };

    template <typename TResult>
    void cancelAsyncOpBestEffort(QaflWinRtAbi::IAsyncOp<TResult>* op) noexcept
    {
        if (!op) {
            return;
        }
        ComPtr<QaflWinRtAbi::IAsyncInfoC> asyncInfo;
        if (SUCCEEDED(op->lpVtbl->QueryInterface(op, kIidAsyncInfo, asyncInfo.putVoid())) && asyncInfo) {
            asyncInfo->lpVtbl->Cancel(asyncInfo.get());
        }
    }

    template <typename TResult>
    AsyncWaitStatus waitForAsyncOpBlocking(QaflWinRtAbi::IAsyncOp<TResult>* op,
                                           const GUID& handlerIid,
                                           DWORD timeoutMs,
                                           TResult& resultOut)
    {
        resultOut = TResult{};
        if (!op) {
            return AsyncWaitStatus::Error;
        }
        auto state = std::make_shared<AsyncOpWaitState<TResult>>();
        if (!state->event) {
            return AsyncWaitStatus::Error;
        }
        auto* handler = new ComAsyncCompletedHandler<TResult>(
            handlerIid, [state](QaflWinRtAbi::IAsyncOp<TResult>* asyncOp, AsyncStatus status) {
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if (!state->abandoned) {
                        if (status == AsyncStatus::Completed && asyncOp) {
                            TResult r{};
                            if (SUCCEEDED(asyncOp->lpVtbl->GetResults(asyncOp, &r))) {
                                if constexpr (std::is_pointer_v<TResult>) {
                                    if (state->value) {
                                        state->value->lpVtbl->Release(state->value);
                                    }
                                }
                                state->value = r;
                                state->status = AsyncWaitStatus::Completed;
                            } else {
                                state->status = AsyncWaitStatus::Error;
                            }
                        } else if (status == AsyncStatus::Canceled) {
                            state->status = AsyncWaitStatus::Canceled;
                        } else {
                            state->status = AsyncWaitStatus::Error;
                        }
                    }
                }
                SetEvent(state->event);
            });

        // Hold an extra reference to op across put_Completed + WaitForSingleObject.
        op->lpVtbl->AddRef(op);
        ComPtr<QaflWinRtAbi::IAsyncOp<TResult>> opGuard(op);
        const HRESULT hrPut = op->lpVtbl->put_Completed(op, handler);
        handler->Release();
        if (FAILED(hrPut)) {
            return AsyncWaitStatus::Error;
        }

        const DWORD waitResult = WaitForSingleObject(state->event, timeoutMs);
        if (waitResult != WAIT_OBJECT_0) {
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->abandoned = true;
                if constexpr (std::is_pointer_v<TResult>) {
                    if (state->value) {
                        state->value->lpVtbl->Release(state->value);
                        state->value = nullptr;
                    }
                }
            }
            cancelAsyncOpBestEffort(op);
            return waitResult == WAIT_TIMEOUT ? AsyncWaitStatus::TimedOut : AsyncWaitStatus::Error;
        }

        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->status != AsyncWaitStatus::Completed) {
            return state->status;
        }
        resultOut = state->value;
        state->value = TResult{}; // Ownership transferred to caller (for COM pointers).
        return AsyncWaitStatus::Completed;
    }

    template <typename TInterface>
    AsyncWaitStatus waitForAsyncOpComPtr(QaflWinRtAbi::IAsyncOp<TInterface*>* op,
                                         const GUID& handlerIid,
                                         DWORD timeoutMs,
                                         ComPtr<TInterface>& resultOut)
    {
        resultOut.reset();
        TInterface* raw = nullptr;
        const AsyncWaitStatus status = waitForAsyncOpBlocking<TInterface*>(op, handlerIid, timeoutMs, raw);
        if (status != AsyncWaitStatus::Completed || !raw) {
            if (raw) {
                raw->lpVtbl->Release(raw);
            }
            return status == AsyncWaitStatus::Completed ? AsyncWaitStatus::Error : status;
        }
        resultOut.reset(raw);
        return AsyncWaitStatus::Completed;
    }

    bool queryWinRtAvailabilityBlocking()
    {
        struct AvailabilityState
        {
            std::atomic<bool> available{false};
            HANDLE event = nullptr;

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

        QThread* worker = QThread::create([workerState]() {
            try {
                // ScopedRoInit MUST outlive every ComPtr in this scope.
                ScopedRoInit roInit(RO_INIT_MULTITHREADED);
                if (roInit.ok()) {
                    FastPassHString managerClass(L"Windows.Security.Credentials.KeyCredentialManager");
                    ComPtr<QaflWinRtAbi::IKeyCredentialManagerStatics> statics;
                    if (managerClass.ok()
                        && SUCCEEDED(RoGetActivationFactory(
                            managerClass.get(), kIidKeyCredentialManagerStatics, statics.putVoid()))
                        && statics) {
                        ComPtr<QaflWinRtAbi::IAsyncOp<uint8_t>> op;
                        if (SUCCEEDED(statics->lpVtbl->IsSupportedAsync(statics.get(), op.put())) && op) {
                            uint8_t supported = 0;
                            if (waitForAsyncOpBlocking<uint8_t>(op.get(), kIidAsyncOpBooleanHandler, 2000, supported)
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
        });

        QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
        WaitForSingleObject(workerState->event, 2500);
        return workerState->available.load(std::memory_order_acquire);
    }

    // Production consent comes from the RequestSignAsync prompt itself; there is no
    // separate UserConsentVerifier verification step any more (that prompt alone
    // gated decryption only as UI, without binding the key to Hello).

    bool bufferToBytes(QaflWinRtAbi::IBuffer* buffer, QByteArray& out)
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
        ComPtr<QaflWinRtAbi::IBufferByteAccess> byteAccess;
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
                                                       quintptr parentWindowId)
    {
        WindowsHello::SignResult result;
        try {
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

            ComPtr<QaflWinRtAbi::IKeyCredentialManagerStatics> statics;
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

            QaflWinRtAbi::WindowId windowId{};
            const bool hasWindowId = resolveWindowId(parentWindowId, windowId);

            auto openExistingCredential =
                [&](ComPtr<QaflWinRtAbi::IKeyCredential>& outCred,
                    QaflWinRtAbi::KeyCredentialStatus& outStatus) -> bool {
                outCred.reset();
                outStatus = QaflWinRtAbi::CredStatus_UnknownError;
                ComPtr<QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialRetrievalResult*>> openOp;
                if (FAILED(statics->lpVtbl->OpenAsync(statics.get(), keyName.get(), openOp.put())) || !openOp) {
                    return false;
                }
                ComPtr<QaflWinRtAbi::IKeyCredentialRetrievalResult> openRetrieval;
                if (waitForAsyncOpComPtr(openOp.get(), kIidAsyncOpKeyCredentialRetrievalHandler, 15000, openRetrieval)
                    != AsyncWaitStatus::Completed) {
                    return false;
                }
                if (FAILED(openRetrieval->lpVtbl->get_Status(openRetrieval.get(), &outStatus))) {
                    return false;
                }
                if (outStatus == QaflWinRtAbi::CredStatus_Success) {
                    if (FAILED(openRetrieval->lpVtbl->get_Credential(openRetrieval.get(), outCred.put())) || !outCred) {
                        outStatus = QaflWinRtAbi::CredStatus_UnknownError;
                        return false;
                    }
                }
                return true;
            };

            // Try OpenAsync first so routine unlocks never invoke RequestCreateAsync.
            ComPtr<QaflWinRtAbi::IKeyCredential> credential;
            QaflWinRtAbi::KeyCredentialStatus openStatus = QaflWinRtAbi::CredStatus_UnknownError;
            if (!openExistingCredential(credential, openStatus)) {
                result.error = QObject::tr("Could not access Windows Hello.");
                return result;
            }

            if (openStatus == QaflWinRtAbi::CredStatus_NotFound) {
                if (!allowCreate) {
                    result.keyNotFound = true;
                    result.error = QObject::tr("Your Windows Hello key is no longer available.");
                    return result;
                }

                // Prefer window-parented creation on Windows 11 24H2+; fall back to RequestCreateAsync
                // both if the window-parented call fails synchronously and if it fails asynchronously.
                ComPtr<QaflWinRtAbi::IKeyCredentialRetrievalResult> createRetrieval;
                AsyncWaitStatus createWait = AsyncWaitStatus::Error;
                bool triedWindowCreate = false;
                if (hasWindowId) {
                    ComPtr<QaflWinRtAbi::IKeyCredentialManagerCreateWithWindowStatics> createWithWindow;
                    if (SUCCEEDED(statics->lpVtbl->QueryInterface(
                            statics.get(), kIidKeyCredentialManagerCreateWithWindowStatics, createWithWindow.putVoid()))
                        && createWithWindow) {
                        ComPtr<QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialRetrievalResult*>> winCreateOp;
                        if (SUCCEEDED(createWithWindow->lpVtbl->RequestCreateForWindowAsync(
                                createWithWindow.get(),
                                windowId,
                                keyName.get(),
                                QaflWinRtAbi::CredCreate_FailIfExists,
                                winCreateOp.put()))
                            && winCreateOp) {
                            triedWindowCreate = true;
                            createWait = waitForAsyncOpComPtr(winCreateOp.get(),
                                                              kIidAsyncOpKeyCredentialRetrievalHandler,
                                                              120000,
                                                              createRetrieval);
                        }
                    }
                }
                if (!triedWindowCreate || createWait == AsyncWaitStatus::Error) {
                    ComPtr<QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialRetrievalResult*>> createOp;
                    const HRESULT hrCreate = statics->lpVtbl->RequestCreateAsync(
                        statics.get(), keyName.get(), QaflWinRtAbi::CredCreate_FailIfExists, createOp.put());
                    if (FAILED(hrCreate) || !createOp) {
                        result.error = QObject::tr("Failed to create Windows Hello credential.");
                        return result;
                    }
                    createWait = waitForAsyncOpComPtr(
                        createOp.get(), kIidAsyncOpKeyCredentialRetrievalHandler, 120000, createRetrieval);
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

                QaflWinRtAbi::KeyCredentialStatus createStatus = QaflWinRtAbi::CredStatus_UnknownError;
                createRetrieval->lpVtbl->get_Status(createRetrieval.get(), &createStatus);
                if (createStatus == QaflWinRtAbi::CredStatus_Success) {
                    createRetrieval->lpVtbl->get_Credential(createRetrieval.get(), credential.put());
                } else if (createStatus == QaflWinRtAbi::CredStatus_CredentialAlreadyExists) {
                    // Concurrent creation race: open the existing credential cleanly.
                    QaflWinRtAbi::KeyCredentialStatus retryStatus = QaflWinRtAbi::CredStatus_UnknownError;
                    if (!openExistingCredential(credential, retryStatus)
                        || retryStatus != QaflWinRtAbi::CredStatus_Success) {
                        result.error = QObject::tr("Failed to open Windows Hello credential.");
                        return result;
                    }
                } else if (createStatus == QaflWinRtAbi::CredStatus_UserCanceled
                           || createStatus == QaflWinRtAbi::CredStatus_UserPrefersPassword) {
                    result.userCanceled = true;
                    return result;
                } else if (createStatus == QaflWinRtAbi::CredStatus_SecurityDeviceLocked) {
                    result.error = QObject::tr("Windows Hello is locked on this device.");
                    return result;
                } else {
                    result.error = QObject::tr("Failed to create Windows Hello credential.");
                    return result;
                }
            } else if (openStatus == QaflWinRtAbi::CredStatus_UserCanceled
                       || openStatus == QaflWinRtAbi::CredStatus_UserPrefersPassword) {
                result.userCanceled = true;
                return result;
            } else if (openStatus == QaflWinRtAbi::CredStatus_SecurityDeviceLocked) {
                result.error = QObject::tr("Windows Hello is locked on this device.");
                return result;
            } else if (openStatus != QaflWinRtAbi::CredStatus_Success) {
                result.error = QObject::tr("Could not access Windows Hello.");
                return result;
            }

            if (!credential) {
                result.error = QObject::tr("Failed to open Windows Hello credential.");
                return result;
            }

            // Build IBuffer from challenge via CryptographicBuffer.CreateFromByteArray.
            FastPassHString cryptoClass(L"Windows.Security.Cryptography.CryptographicBuffer");
            ComPtr<QaflWinRtAbi::ICryptographicBufferStatics> cryptoStatics;
            if (!cryptoClass.ok()
                || FAILED(RoGetActivationFactory(
                    cryptoClass.get(), kIidCryptographicBufferStatics, cryptoStatics.putVoid()))
                || !cryptoStatics) {
                result.error = QObject::tr("Could not initialize Windows Hello.");
                return result;
            }

            ComPtr<QaflWinRtAbi::IBuffer> challengeBuffer;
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
            // RequestSignAsync if window-parented signing fails synchronously or asynchronously.
            ComPtr<QaflWinRtAbi::IKeyCredentialOperationResult> opResult;
            AsyncWaitStatus signWait = AsyncWaitStatus::Error;
            bool triedWindowSign = false;
            if (hasWindowId) {
                ComPtr<QaflWinRtAbi::IKeyCredentialWithWindow> signWithWindow;
                if (SUCCEEDED(credential->lpVtbl->QueryInterface(
                        credential.get(), kIidKeyCredentialWithWindow, signWithWindow.putVoid()))
                    && signWithWindow) {
                    ComPtr<QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialOperationResult*>> winSignOp;
                    if (SUCCEEDED(signWithWindow->lpVtbl->RequestSignForWindowAsync(
                            signWithWindow.get(), windowId, challengeBuffer.get(), winSignOp.put()))
                        && winSignOp) {
                        triedWindowSign = true;
                        signWait = waitForAsyncOpComPtr(
                            winSignOp.get(), kIidAsyncOpKeyCredentialOperationHandler, 120000, opResult);
                    }
                }
            }
            if (!triedWindowSign || signWait == AsyncWaitStatus::Error) {
                ComPtr<QaflWinRtAbi::IAsyncOp<QaflWinRtAbi::IKeyCredentialOperationResult*>> signOp;
                const HRESULT hrSign =
                    credential->lpVtbl->RequestSignAsync(credential.get(), challengeBuffer.get(), signOp.put());
                if (FAILED(hrSign) || !signOp) {
                    result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                    return result;
                }
                signWait = waitForAsyncOpComPtr(
                    signOp.get(), kIidAsyncOpKeyCredentialOperationHandler, 120000, opResult);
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

            QaflWinRtAbi::KeyCredentialStatus signStatus = QaflWinRtAbi::CredStatus_UnknownError;
            opResult->lpVtbl->get_Status(opResult.get(), &signStatus);
            if (signStatus != QaflWinRtAbi::CredStatus_Success) {
                if (signStatus == QaflWinRtAbi::CredStatus_UserCanceled
                    || signStatus == QaflWinRtAbi::CredStatus_UserPrefersPassword) {
                    result.userCanceled = true;
                } else if (signStatus == QaflWinRtAbi::CredStatus_NotFound) {
                    result.keyNotFound = true;
                    result.error = QObject::tr("Your Windows Hello key is no longer available.");
                } else if (signStatus == QaflWinRtAbi::CredStatus_SecurityDeviceLocked) {
                    result.error = QObject::tr("Windows Hello is locked on this device.");
                } else {
                    result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
                }
                return result;
            }

            ComPtr<QaflWinRtAbi::IBuffer> sigBuffer;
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
            result = WindowsHello::SignResult{};
            result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
            return result;
        }
    }
} // namespace

WindowsHello::~WindowsHello()
{
    if (m_alive) {
        m_alive->store(false, std::memory_order_release);
    }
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

    // Synchronous fallback for callers without an event loop (production UI callers use
    // setKeyAsync / requestKeyAsync so the GUI thread is never blocked).
    struct SyncSignState
    {
        HANDLE event = nullptr;
        SignResult result;
        SyncSignState()
            : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
        {
        }
        ~SyncSignState()
        {
            if (event) {
                CloseHandle(event);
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
    auto promptDone = std::make_shared<std::atomic<bool>>(false);
    queueSecurityPromptFocus(promptDone);
    QThread* worker = QThread::create([challenge, allowCreate, parentWindowId, state, promptDone]() {
        try {
            state->result = signWithKeyCredentialSync(challenge, allowCreate, parentWindowId);
        } catch (...) {
            state->result = SignResult{};
            state->result.error = QObject::tr("Failed to sign challenge using Windows Hello.");
        }
        promptDone->store(true, std::memory_order_release);
        SetEvent(state->event);
    });
    QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
    const DWORD waitResult = WaitForSingleObject(state->event, 180000);
    if (waitResult != WAIT_OBJECT_0) {
        SignResult r;
        r.error = QObject::tr("Windows Hello timed out.");
        return r;
    }
    return std::move(state->result);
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

bool WindowsHello::finishSealWithSignature(const QUuid& dbUuid,
                                           const SessionIdentity& session,
                                           qint64 nowEpoch,
                                           const QByteArray& challenge,
                                           const QByteArray& nonce,
                                           const QByteArray& key,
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

    QByteArray sigCopy = sig.signature;
    ScopedByteScrubber scrubSig{sigCopy};

    QByteArray wrappingKey = deriveWrappingKey(sigCopy, dbUuid);
    ScopedByteScrubber scrubWrappingKey{wrappingKey};
    if (wrappingKey.size() != 32) {
        errorOut = QObject::tr("Failed to sign challenge using Windows Hello.");
        return false;
    }

    const QByteArray entropy = deriveSessionEntropy(dbUuid, session);
    const QByteArray sessionTag = deriveSessionTag(entropy);

    QByteArray ciphertext;
    const QByteArray aad = blobAssociatedData(dbUuid, nowEpoch, sessionTag, challenge);
    if (!encryptWithWrappingKey(wrappingKey, aad, nonce, key, ciphertext)) {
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

    outcomeOut = Outcome::Success;
    return true;
}

bool WindowsHello::setKey(const QUuid& dbUuid, const QByteArray& key)
{
    try {
        m_error.clear();
        m_lastOutcome = Outcome::Error;

        if (m_signer) {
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

        if (QCoreApplication::instance()) {
            struct WaitBridge
            {
                bool completed = false;
                Outcome outcome = Outcome::Error;
                QString error;
                QPointer<QEventLoop> loop;
            };
            auto bridge = std::make_shared<WaitBridge>();
            QEventLoop loop;
            bridge->loop = &loop;
            setKeyAsync(dbUuid, key, 0, [bridge](Outcome outcome, const QString& err) {
                bridge->outcome = outcome;
                bridge->error = err;
                bridge->completed = true;
                if (bridge->loop && bridge->loop->isRunning()) {
                    bridge->loop->quit();
                }
            });
            if (!bridge->completed) {
                loop.exec(QEventLoop::ExcludeUserInputEvents);
            }
            bridge->loop.clear();
            m_lastOutcome = bridge->outcome;
            m_error = bridge->error;
            return bridge->completed && bridge->outcome == Outcome::Success;
        }

        // No QCoreApplication: run synchronously on worker thread.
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
        QString err;
        Outcome outcome = Outcome::Error;
        const bool ok = finishSealWithSignature(dbUuid, session, nowEpoch, challenge, nonce, key, sig, err, outcome);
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
    auto invokeDone = [this, cb = std::move(callback)](Outcome outcome, const QString& err) {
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

        if (m_signer) {
            SignResult sig = signChallenge(challenge, true, parentWindowId);
            ScopedByteScrubber scrubSig{sig.signature};
            QString err;
            Outcome outcome = Outcome::Error;
            finishSealWithSignature(dbUuid, session, nowEpoch, challenge, nonce, key, sig, err, outcome);
            invokeDone(outcome, err);
            return;
        }

        // Keep an explicit deep copy of the vault key scrubbed on destruction no matter how
        // the async flow exits (avoids Qt COW sharing with the caller's buffer across threads).
        auto keyCopy = std::shared_ptr<QByteArray>(new QByteArray(key.constData(), key.size()), [](QByteArray* p) {
            if (p) {
                if (!p->isEmpty()) {
                    SecureZeroMemory(p->data(), static_cast<SIZE_T>(p->size()));
                    p->clear();
                }
                delete p;
            }
        });
        auto sharedDone = std::make_shared<decltype(invokeDone)>(std::move(invokeDone));
        auto alive = m_alive;
        auto promptDone = std::make_shared<std::atomic<bool>>(false);

        queueSecurityPromptFocus(promptDone);
        QThread* worker = QThread::create(
            [this, alive, dbUuid, session, nowEpoch, challenge, nonce, keyCopy, parentWindowId, sharedDone, promptDone]() {
                auto sigHolder = std::shared_ptr<SignResult>(new SignResult(), [](SignResult* r) {
                    if (r) {
                        if (!r->signature.isEmpty()) {
                            SecureZeroMemory(r->signature.data(), static_cast<SIZE_T>(r->signature.size()));
                            r->signature.clear();
                        }
                        delete r;
                    }
                });
                try {
                    *sigHolder = signWithKeyCredentialSync(challenge, /*allowCreate=*/true, parentWindowId);
                } catch (...) {
                    sigHolder->ok = false;
                    sigHolder->error = QObject::tr("Failed to sign challenge using Windows Hello.");
                }
                promptDone->store(true, std::memory_order_release);

                auto deliver = [this, alive, dbUuid, session, nowEpoch, challenge, nonce, keyCopy, sigHolder, sharedDone]() {
                    if (!alive->load(std::memory_order_acquire)) {
                        return;
                    }
                    QString err;
                    Outcome outcome = Outcome::Error;
                    try {
                        finishSealWithSignature(
                            dbUuid, session, nowEpoch, challenge, nonce, *keyCopy, *sigHolder, err, outcome);
                    } catch (...) {
                        outcome = Outcome::Error;
                        err = QObject::tr("Failed to set up Windows Hello.");
                    }
                    (*sharedDone)(outcome, err);
                };

                if (auto* app = QCoreApplication::instance()) {
                    QMetaObject::invokeMethod(app, std::move(deliver), Qt::QueuedConnection);
                } else {
                    deliver();
                }
            });
        QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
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

    QByteArray sigCopy = sig.signature;
    ScopedByteScrubber scrubSig{sigCopy};

    QByteArray wrappingKey = deriveWrappingKey(sigCopy, dbUuid);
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

    SignResult sig = signChallenge(header.challenge, /*allowCreate=*/false, parentWindowId);
    ScopedByteScrubber scrubSig{sig.signature};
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
    auto alive = m_alive;
    auto finish = [this, alive, sharedCallback](Outcome outcome, const QByteArray& key, const QString& err) {
        if (!alive->load(std::memory_order_acquire)) {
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

    auto doUnseal = [this, dbUuid, parentWindowId, finish]() {
        try {
            // When an injected test signer is installed, keep synchronous completion on the caller
            // thread (existing unit tests assert immediate callback delivery).
            if (m_signer) {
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

            // Production path: run real WinRT KeyCredentialManager signing on a worker thread so
            // the GUI thread never blocks while the Windows Hello prompt is visible.
            auto alive = m_alive;
            auto promptDone = std::make_shared<std::atomic<bool>>(false);
            queueSecurityPromptFocus(promptDone);
            QThread* worker = QThread::create([this, alive, dbUuid, header, parentWindowId, finish, promptDone]() {
                auto sigHolder = std::shared_ptr<SignResult>(new SignResult(), [](SignResult* r) {
                    if (r) {
                        if (!r->signature.isEmpty()) {
                            SecureZeroMemory(r->signature.data(), static_cast<SIZE_T>(r->signature.size()));
                            r->signature.clear();
                        }
                        delete r;
                    }
                });
                try {
                    *sigHolder = signWithKeyCredentialSync(header.challenge, /*allowCreate=*/false, parentWindowId);
                } catch (...) {
                    sigHolder->ok = false;
                    sigHolder->error = QObject::tr("Failed to sign challenge using Windows Hello.");
                }
                promptDone->store(true, std::memory_order_release);

                auto deliver = [this, alive, dbUuid, header, sigHolder, finish]() {
                    if (!alive->load(std::memory_order_acquire)) {
                        return;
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

                if (auto* app = QCoreApplication::instance()) {
                    QMetaObject::invokeMethod(app, std::move(deliver), Qt::QueuedConnection);
                } else {
                    deliver();
                }
            });
            QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
            worker->start();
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

        struct WaitBridge
        {
            bool completed = false;
            Outcome outcome = Outcome::Error;
            QString error;
            QByteArray key;
            QPointer<QEventLoop> loop;
            ~WaitBridge()
            {
                if (!key.isEmpty()) {
                    SecureZeroMemory(key.data(), static_cast<SIZE_T>(key.size()));
                    key.clear();
                }
            }
        };
        auto bridge = std::make_shared<WaitBridge>();
        QEventLoop loop;
        bridge->loop = &loop;
        requestKeyAsync(dbUuid, 0, {}, [bridge](Outcome outcome, const QByteArray& outKey, const QString& err) {
            bridge->outcome = outcome;
            bridge->key = outKey.isEmpty() ? QByteArray() : QByteArray(outKey.constData(), outKey.size());
            bridge->error = err;
            bridge->completed = true;
            if (bridge->loop && bridge->loop->isRunning()) {
                bridge->loop->quit();
            }
        });
        if (!bridge->completed && QCoreApplication::instance()) {
            loop.exec(QEventLoop::ExcludeUserInputEvents);
        }
        bridge->loop.clear();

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
