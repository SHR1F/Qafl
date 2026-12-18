/*
 *  Copyright (C) 2023 KeePassXC Team <team@keepassxc.org>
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

#ifndef KEEPASSXC_QUICKUNLOCKINTERFACE_H
#define KEEPASSXC_QUICKUNLOCKINTERFACE_H

#include <QByteArray>
#include <QString>
#include <QUuid>

#include <functional>

class QuickUnlockInterface
{
    Q_DISABLE_COPY(QuickUnlockInterface)

public:
    enum class Outcome
    {
        Success,
        UserCanceled,
        Unavailable,
        Expired,
        Error,
    };

    using RequestKeyCallback = std::function<void(Outcome outcome, const QByteArray& key, const QString& error)>;
    using SetKeyCallback = std::function<void(Outcome outcome, const QString& error)>;

    QuickUnlockInterface() = default;
    virtual ~QuickUnlockInterface() = default;

    virtual bool isAvailable() const = 0;
    virtual QString errorString() const = 0;
    virtual Outcome lastOutcome() const;

    virtual bool setKey(const QUuid& dbUuid, const QByteArray& key) = 0;
    virtual void setKeyAsync(const QUuid& dbUuid,
                             const QByteArray& key,
                             quintptr parentWindowId,
                             SetKeyCallback callback);
    virtual bool getKey(const QUuid& dbUuid, QByteArray& key) = 0;
    virtual bool hasKey(const QUuid& dbUuid) const = 0;
    virtual bool needsMasterPasswordRefresh(const QUuid& dbUuid) const;

    virtual void requestKeyAsync(const QUuid& dbUuid,
                                 quintptr parentWindowId,
                                 const QString& promptMessage,
                                 RequestKeyCallback callback);

    virtual void reset(const QUuid& dbUuid) = 0;
    virtual void reset() = 0;
};

class NoQuickUnlock : public QuickUnlockInterface
{
public:
    bool isAvailable() const override;
    QString errorString() const override;

    bool setKey(const QUuid& dbUuid, const QByteArray& key) override;
    bool getKey(const QUuid& dbUuid, QByteArray& key) override;
    bool hasKey(const QUuid& dbUuid) const override;

    void reset(const QUuid& dbUuid) override;
    void reset() override;
};

QuickUnlockInterface* getQuickUnlock();
// Testability seam: injects a custom QuickUnlockInterface backend (pass nullptr to restore default).
void setQuickUnlockForTesting(QuickUnlockInterface* instance);

#endif // KEEPASSXC_QUICKUNLOCKINTERFACE_H
