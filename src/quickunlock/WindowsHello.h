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

#ifndef KEEPASSXC_WINDOWSHELLO_H
#define KEEPASSXC_WINDOWSHELLO_H

#include "QuickUnlockInterface.h"

#include <QByteArray>
#include <QString>

#include <functional>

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

    using SessionProvider = std::function<SessionIdentity()>;
    using ClockProvider = std::function<qint64()>;
    using AvailabilityProvider = std::function<bool()>;
    using ConsentCallback = std::function<void(Outcome outcome, const QString& error)>;
    using ConsentProvider = std::function<void(quintptr parentWindowId, const QString& prompt, ConsentCallback done)>;

    WindowsHello() = default;
    ~WindowsHello() override = default;

    bool isAvailable() const override;
    QString errorString() const override;
    Outcome lastOutcome() const override;

    bool setKey(const QUuid& dbUuid, const QByteArray& key) override;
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
    QString sealedFilePathForTesting(const QUuid& dbUuid) const;

private:
    struct SealedFileHeader
    {
        QByteArray sessionTag;
        qint64 masterUnlockEpoch = 0;
        QByteArray dpapiCiphertext;
    };

    enum class LookupState
    {
        Missing,
        Valid,
        Expired,
        StaleSession,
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
    bool readSealedFile(const QUuid& dbUuid, SealedFileHeader& out) const;
    LookupState inspectSealedKey(const QUuid& dbUuid, SealedFileHeader* outHeader = nullptr) const;
    bool unsealKey(const QUuid& dbUuid, QByteArray& keyOut, QString& errorOut, Outcome& outcomeOut) const;

    mutable QString m_error;
    mutable Outcome m_lastOutcome = Outcome::Success;
    mutable bool m_availabilityCacheValid = false;
    mutable bool m_cachedAvailable = false;
    mutable qint64 m_availabilityCachedAt = 0;

    QString m_storageDirOverride;
    SessionProvider m_sessionProvider;
    ClockProvider m_clockProvider;
    AvailabilityProvider m_availabilityProvider;
    ConsentProvider m_consentProvider;

    Q_DISABLE_COPY(WindowsHello)
};

#endif // KEEPASSXC_WINDOWSHELLO_H
