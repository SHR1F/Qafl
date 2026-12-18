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

#ifndef KEEPASSXC_WINDOWSHELLOWINRT_P_H
#define KEEPASSXC_WINDOWSHELLOWINRT_P_H

#include <QUuid>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <asyncinfo.h>
#include <inspectable.h>
#include <roapi.h>
#include <windows.h>
#include <winstring.h>

// Pure C-style COM ABI vtables and RAII WinRT async helpers in a named namespace
// (immune to GCC/Clang/MSVC IPA devirtualization under -O2/-O3/-flto, and compiles
// identically on MSYS2 UCRT64 MinGW GCC and MSVC without C++/WinRT).
namespace QaflWinRtAbi
{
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
    static_assert(offsetof(IAsyncInfoCVtbl, get_ErrorCode) == 8 * sizeof(void*),
                  "IAsyncInfo::get_ErrorCode must be vtable slot 8");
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

    inline constexpr GUID kIidAsyncInfo = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
    inline constexpr GUID kIidAgileObject = {0x94ea2b94,
                                             0xe9cc,
                                             0x49e0,
                                             {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
    inline constexpr GUID kIidKeyCredentialManagerStatics = {0x6aac468b,
                                                             0x0ef1,
                                                             0x4ce0,
                                                             {0x82, 0x90, 0x41, 0x06, 0xda, 0x6a, 0x63, 0xb5}};
    inline constexpr GUID kIidKeyCredentialManagerCreateWithWindowStatics = {
        0x30b1b9c9, 0x61ef, 0x43e8, {0x88, 0xac, 0xcc, 0x43, 0x3b, 0x38, 0xd1, 0xa6}};
    inline constexpr GUID kIidKeyCredentialWithWindow = {0x050deb3b,
                                                         0xb19c,
                                                         0x4635,
                                                         {0x9d, 0xf6, 0x56, 0x50, 0xd6, 0x6c, 0x62, 0xb1}};
    inline constexpr GUID kIidCryptographicBufferStatics = {0x320b7e22,
                                                            0x3cb0,
                                                            0x4cdf,
                                                            {0x86, 0x63, 0x1d, 0x28, 0x91, 0x00, 0x65, 0xeb}};
    inline constexpr GUID kIidAsyncOpBooleanHandler = {0xc1d3d1a2,
                                                       0xae17,
                                                       0x5a5f,
                                                       {0xb5, 0xa2, 0xbd, 0xcc, 0x88, 0x44, 0x88, 0x9a}};
    inline constexpr GUID kIidAsyncOpKeyCredentialRetrievalHandler = {
        0x03ea60b1, 0xa874, 0x58ce, {0x8e, 0x8e, 0xff, 0xf4, 0x48, 0xb6, 0x73, 0x3e}};
    inline constexpr GUID kIidAsyncOpKeyCredentialOperationHandler = {
        0x39b4609a, 0x0202, 0x55fa, {0x80, 0x05, 0x6f, 0x83, 0x70, 0x9e, 0x20, 0xf3}};
    inline constexpr GUID kIidBufferByteAccess = {0x905a0fef,
                                                  0xbc53,
                                                  0x11df,
                                                  {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};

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
            if (m_ptr == ptr) {
                return;
            }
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

    // Fast-pass stack HSTRING wrapper constrained to static/string-literal wchar_t arrays
    // (must not call WindowsDeleteString and must not accept dangling temporaries).
    class FastPassHString
    {
    public:
        template <size_t N>
        explicit FastPassHString(const wchar_t (&text)[N]) noexcept
        {
            static_assert(N > 0, "FastPassHString requires a non-empty string literal");
            const UINT32 len = (text[N - 1] == L'\0') ? static_cast<UINT32>(N - 1)
                                                      : static_cast<UINT32>(std::wcslen(text));
            m_hr = WindowsCreateStringReference(text, len, &m_header, &m_handle);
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

    // Apartment-independent cancellation token: signaling the Win32 event wakes the MTA worker
    // thread immediately so it can call IAsyncInfo::Cancel() safely in its own COM apartment.
    struct CancelToken
    {
        QUuid dbUuid;
        HANDLE event = nullptr;
        std::atomic<bool> canceled{false};

        explicit CancelToken(const QUuid& uuid = {})
            : dbUuid(uuid)
            , event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
        {
        }
        ~CancelToken()
        {
            if (event) {
                CloseHandle(event);
                event = nullptr;
            }
        }
        void cancel() noexcept
        {
            canceled.store(true, std::memory_order_release);
            if (event) {
                SetEvent(event);
            }
        }
        bool isCanceled() const noexcept
        {
            return canceled.load(std::memory_order_acquire);
        }
        CancelToken(const CancelToken&) = delete;
        CancelToken& operator=(const CancelToken&) = delete;
    };

    template <typename TResult>
    class ComAsyncCompletedHandler final : public IAsyncOpCompletedHandler<TResult>
    {
    public:
        using Callback = std::function<void(IAsyncOp<TResult>*, AsyncStatus)>;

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
                *ppv = static_cast<IAsyncOpCompletedHandler<TResult>*>(this);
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

        HRESULT STDMETHODCALLTYPE Invoke(IAsyncOp<TResult>* asyncInfo, AsyncStatus asyncStatus) override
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

    enum class AsyncWaitStatus
    {
        Completed,
        Canceled,
        TimedOut,
        Error,
    };

    inline bool isWindowInteropFallbackError(HRESULT hr) noexcept
    {
        return hr == E_INVALIDARG || hr == E_NOTIMPL || hr == E_NOINTERFACE || hr == E_HANDLE;
    }

    // Blocking wait helper for WinRT IAsyncOperation<T> calls.
    // Thread-safe against timeout/cancellation races: if the waiter times out or cancels before
    // or during Invoke(), any COM pointer returned by GetResults() is safely Released and never leaked.
    template <typename TResult>
    struct AsyncOpWaitState
    {
        HANDLE event = nullptr;
        std::mutex mutex;
        bool abandoned = false;
        AsyncWaitStatus status = AsyncWaitStatus::Error;
        HRESULT errorCode = E_FAIL;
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
    void cancelAsyncOpBestEffort(IAsyncOp<TResult>* op) noexcept
    {
        if (!op) {
            return;
        }
        ComPtr<IAsyncInfoC> asyncInfo;
        if (SUCCEEDED(op->lpVtbl->QueryInterface(op, kIidAsyncInfo, asyncInfo.putVoid())) && asyncInfo) {
            asyncInfo->lpVtbl->Cancel(asyncInfo.get());
        }
    }

    template <typename TResult>
    HRESULT queryAsyncOpErrorCode(IAsyncOp<TResult>* op, HRESULT fallbackHr) noexcept
    {
        if (!op) {
            return fallbackHr;
        }
        ComPtr<IAsyncInfoC> asyncInfo;
        if (SUCCEEDED(op->lpVtbl->QueryInterface(op, kIidAsyncInfo, asyncInfo.putVoid())) && asyncInfo) {
            HRESULT hrErr = S_OK;
            if (SUCCEEDED(asyncInfo->lpVtbl->get_ErrorCode(asyncInfo.get(), &hrErr)) && FAILED(hrErr)) {
                return hrErr;
            }
        }
        return fallbackHr;
    }

    template <typename TResult>
    AsyncWaitStatus waitForAsyncOpBlocking(IAsyncOp<TResult>* op,
                                           const GUID& handlerIid,
                                           DWORD timeoutMs,
                                           TResult& resultOut,
                                           HANDLE cancelEvent = nullptr,
                                           HRESULT* errorCodeOut = nullptr)
    {
        resultOut = TResult{};
        if (errorCodeOut) {
            *errorCodeOut = S_OK;
        }
        if (!op) {
            if (errorCodeOut) {
                *errorCodeOut = E_POINTER;
            }
            return AsyncWaitStatus::Error;
        }
        if (cancelEvent && WaitForSingleObject(cancelEvent, 0) == WAIT_OBJECT_0) {
            cancelAsyncOpBestEffort(op);
            return AsyncWaitStatus::Canceled;
        }
        auto state = std::make_shared<AsyncOpWaitState<TResult>>();
        if (!state->event) {
            if (errorCodeOut) {
                *errorCodeOut = E_OUTOFMEMORY;
            }
            return AsyncWaitStatus::Error;
        }
        auto* handler = new ComAsyncCompletedHandler<TResult>(
            handlerIid, [state](IAsyncOp<TResult>* asyncOp, AsyncStatus status) {
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if (!state->abandoned) {
                        if (status == AsyncStatus::Completed && asyncOp) {
                            TResult r{};
                            const HRESULT hrGet = asyncOp->lpVtbl->GetResults(asyncOp, &r);
                            if (SUCCEEDED(hrGet)) {
                                if constexpr (std::is_pointer_v<TResult>) {
                                    if (state->value) {
                                        state->value->lpVtbl->Release(state->value);
                                    }
                                }
                                state->value = r;
                                state->status = AsyncWaitStatus::Completed;
                                state->errorCode = S_OK;
                            } else {
                                state->status = AsyncWaitStatus::Error;
                                state->errorCode = queryAsyncOpErrorCode(asyncOp, hrGet);
                            }
                        } else if (status == AsyncStatus::Canceled) {
                            state->status = AsyncWaitStatus::Canceled;
                            state->errorCode = S_OK;
                        } else {
                            state->status = AsyncWaitStatus::Error;
                            state->errorCode = queryAsyncOpErrorCode(asyncOp, E_FAIL);
                        }
                    }
                }
                SetEvent(state->event);
            });

        // Hold an extra reference to op across put_Completed + wait.
        op->lpVtbl->AddRef(op);
        ComPtr<IAsyncOp<TResult>> opGuard(op);
        const HRESULT hrPut = op->lpVtbl->put_Completed(op, handler);
        handler->Release();
        if (FAILED(hrPut)) {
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
            if (errorCodeOut) {
                *errorCodeOut = hrPut;
            }
            return AsyncWaitStatus::Error;
        }

        DWORD waitResult = WAIT_FAILED;
        if (cancelEvent) {
            HANDLE handles[2] = {state->event, cancelEvent};
            waitResult = WaitForMultipleObjects(2, handles, FALSE, timeoutMs);
        } else {
            waitResult = WaitForSingleObject(state->event, timeoutMs);
        }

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
            if (cancelEvent && waitResult == WAIT_OBJECT_0 + 1) {
                return AsyncWaitStatus::Canceled;
            }
            if (waitResult == WAIT_TIMEOUT) {
                return AsyncWaitStatus::TimedOut;
            }
            if (errorCodeOut) {
                *errorCodeOut = E_FAIL;
            }
            return AsyncWaitStatus::Error;
        }

        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->status != AsyncWaitStatus::Completed) {
            if (errorCodeOut) {
                *errorCodeOut = state->errorCode;
            }
            return state->status;
        }
        resultOut = state->value;
        state->value = TResult{}; // Ownership transferred to caller (for COM pointers).
        return AsyncWaitStatus::Completed;
    }

    template <typename TInterface>
    AsyncWaitStatus waitForAsyncOpComPtr(IAsyncOp<TInterface*>* op,
                                         const GUID& handlerIid,
                                         DWORD timeoutMs,
                                         ComPtr<TInterface>& resultOut,
                                         HANDLE cancelEvent = nullptr,
                                         HRESULT* errorCodeOut = nullptr)
    {
        resultOut.reset();
        TInterface* raw = nullptr;
        const AsyncWaitStatus status =
            waitForAsyncOpBlocking<TInterface*>(op, handlerIid, timeoutMs, raw, cancelEvent, errorCodeOut);
        if (status != AsyncWaitStatus::Completed || !raw) {
            if (raw) {
                raw->lpVtbl->Release(raw);
            }
            if (status == AsyncWaitStatus::Completed) {
                if (errorCodeOut) {
                    *errorCodeOut = E_POINTER;
                }
                return AsyncWaitStatus::Error;
            }
            return status;
        }
        resultOut.reset(raw);
        return AsyncWaitStatus::Completed;
    }
} // namespace QaflWinRtAbi

#endif // KEEPASSXC_WINDOWSHELLOWINRT_P_H
