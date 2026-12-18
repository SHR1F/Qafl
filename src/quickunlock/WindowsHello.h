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

#ifndef KEEPASSXC_WINDOWSHELLO_H
#define KEEPASSXC_WINDOWSHELLO_H

#include "QuickUnlockInterface.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QSet>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

struct WindowsHelloLifecycle;

class WindowsHello final : public QuickUnlockInterface
{
public:
    struct SessionIdentity
    {
        quint64 authLuid = 0;
        quint64 logonTime = 0;
        QByteArray logonSid;

        bool isValid() const
        {
            return authLuid != 0 || logonTime != 0 || !logonSid.isEmpty();
        }
    };

    // Injectable Hello signer: signs the challenge (32 bytes) and returns the signature.
    // The real implementation uses KeyCredentialManager RequestSignAsync, whose prompt IS
    // the user consent, so no separate UserConsentVerifier prompt is shown.
    struct SignResult
    {
        bool ok = false;
        bool userCanceled = false;
        bool keyNotFound = false;
        QByteArray signature;
        QString error;
    };

    using SessionProvider = std::function<SessionIdentity()>;
    using ClockProvider = std::function<qint64()>;
    using AvailabilityProvider = std::function<bool()>;
    using ConsentCallback = std::function<void(Outcome outcome, const QString& error)>;
    using ConsentProvider = std::function<void(quintptr parentWindowId, const QString& prompt, ConsentCallback done)>;
    using Signer = std::function<SignResult(const QByteArray& challenge)>;
    // Kept for source compatibility with existing test call sites; production code no
    // longer prompts via UserConsentVerifier (signing already prompts). Tests configure
    // consent through the signer instead.
    using ConsentOutcomeProvider = ConsentProvider;

    WindowsHello();
    ~WindowsHello() override;

    bool isAvailable() const override;
    QString errorString() const override;
    Outcome lastOutcome() const override;

    bool setKey(const QUuid& dbUuid, const QByteArray& key) override;
    void setKeyAsync(const QUuid& dbUuid,
                     const QByteArray& key,
                     quintptr parentWindowId,
                     SetKeyCallback callback) override;
    bool getKey(const QUuid& dbUuid, QByteArray& key) override;
    bool hasKey(const QUuid& dbUuid) const override;
    bool needsMasterPasswordRefresh(const QUuid& dbUuid) const override;

    void requestKeyAsync(const QUuid& dbUuid,
                         quintptr parentWindowId,
                         const QString& promptMessage,
                         RequestKeyCallback callback) override;

    void reset(const QUuid& dbUuid) override;
    void reset() override;

    // Testability seams (used by TestQaflWindowsHello; never used in production).
    void setStorageDirForTesting(const QString& dirPath);
    void setSessionProviderForTesting(SessionProvider provider);
    void setClockProviderForTesting(ClockProvider provider);
    void setAvailabilityProviderForTesting(AvailabilityProvider provider);
    void setConsentProviderForTesting(ConsentProvider provider);
    void setSignerForTesting(Signer signer);
    void setAsyncSignerForTesting(bool asyncMode);
    QString sealedFilePathForTesting(const QUuid& dbUuid) const;

private:
    struct BlobHeader
    {
        qint64 masterUnlockEpoch = 0;
        QByteArray sessionTag;
        QByteArray challenge;
        QByteArray nonce;
        QByteArray ciphertext;
    };

    enum class LookupState
    {
        Missing,
        Valid,
        Expired,
        StaleSession,
        LegacyFormat,
    };

    SessionIdentity currentSession() const;
    qint64 currentEpochSeconds() const;
    QString storageDirPath() const;
    QString sealedFilePath(const QUuid& dbUuid) const;
    bool isEnabledByPolicy() const;
    bool isBalancedPresetActive() const;
    qint64 balancedReauthSeconds() const;

    QByteArray deriveSessionEntropy(const QUuid& dbUuid, const SessionIdentity& session) const;
    QByteArray deriveSessionTag(const QByteArray& entropy) const;
    bool parseBlob(const QByteArray& raw, const QString& path, BlobHeader& out) const;
    LookupState inspectSealedKey(const QUuid& dbUuid, BlobHeader* outHeader = nullptr) const;
    bool finishSealWithSignature(const QUuid& dbUuid,
                                 const SessionIdentity& session,
                                 qint64 nowEpoch,
                                 const QByteArray& challenge,
                                 const QByteArray& nonce,
                                 QByteArrayView key,
                                 const SignResult& sig,
                                 QString& errorOut,
                                 Outcome& outcomeOut) const;
    bool finishUnsealWithSignature(const QUuid& dbUuid,
                                   const BlobHeader& header,
                                   const SignResult& sig,
                                   QByteArray& keyOut,
                                   QString& errorOut,
                                   Outcome& outcomeOut) const;
    bool unsealKey(const QUuid& dbUuid,
                   quintptr parentWindowId,
                   QByteArray& keyOut,
                   QString& errorOut,
                   Outcome& outcomeOut) const;
    static QByteArray blobAssociatedData(const QUuid& dbUuid,
                                         qint64 masterUnlockEpoch,
                                         const QByteArray& sessionTag,
                                         const QByteArray& challenge);
    SignResult signChallenge(const QByteArray& challenge, bool allowCreate = true, quintptr parentWindowId = 0) const;
    void secureDeleteFile(const QString& path) const;
    bool ensureDeliveryGuard() const;

    mutable QString m_error;
    mutable Outcome m_lastOutcome = Outcome::Success;
    mutable bool m_availabilityCacheValid = false;
    mutable bool m_cachedAvailable = false;
    mutable qint64 m_availabilityCachedAt = 0;
    mutable std::mutex m_legacyMutex;
    mutable QSet<QUuid> m_legacyRefreshPending;

    QString m_storageDirOverride;
    SessionProvider m_sessionProvider;
    ClockProvider m_clockProvider;
    AvailabilityProvider m_availabilityProvider;
    ConsentProvider m_consentProvider;
    Signer m_signer;
    bool m_asyncSignerMode = false;
    std::atomic<uint64_t> m_resetGeneration{0};
    std::shared_ptr<WindowsHelloLifecycle> m_lifecycle;

    Q_DISABLE_COPY(WindowsHello)
};

#endif // KEEPASSXC_WINDOWSHELLO_H
