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

#include "QuickUnlockInterface.h"
#include <QObject>

#if defined(Q_OS_MACOS)
#include "TouchID.h"
#define QUICKUNLOCK_IMPLEMENTATION TouchID
#elif defined(Q_OS_WIN)
#include "WindowsHello.h"
#define QUICKUNLOCK_IMPLEMENTATION WindowsHello
#elif defined(Q_OS_LINUX)
#include "Polkit.h"
#define QUICKUNLOCK_IMPLEMENTATION Polkit
#else
#define QUICKUNLOCK_IMPLEMENTATION NoQuickUnlock
#endif

QUICKUNLOCK_IMPLEMENTATION* quickUnlockInstance = {nullptr};
QuickUnlockInterface* quickUnlockTestOverride = nullptr;

QuickUnlockInterface* getQuickUnlock()
{
    if (quickUnlockTestOverride) {
        return quickUnlockTestOverride;
    }
    if (!quickUnlockInstance) {
        quickUnlockInstance = new QUICKUNLOCK_IMPLEMENTATION();
    }
    return quickUnlockInstance;
}

void setQuickUnlockForTesting(QuickUnlockInterface* instance)
{
    quickUnlockTestOverride = instance;
}

QuickUnlockInterface::Outcome QuickUnlockInterface::lastOutcome() const
{
    return errorString().isEmpty() ? Outcome::Success : Outcome::Error;
}

bool QuickUnlockInterface::needsMasterPasswordRefresh(const QUuid& dbUuid) const
{
    Q_UNUSED(dbUuid)
    return false;
}

void QuickUnlockInterface::setKeyAsync(const QUuid& dbUuid,
                                       const QByteArray& key,
                                       quintptr parentWindowId,
                                       SetKeyCallback callback)
{
    Q_UNUSED(parentWindowId)
    if (!callback) {
        return;
    }
    try {
        if (setKey(dbUuid, key)) {
            callback(Outcome::Success, {});
        } else {
            callback(lastOutcome(), errorString());
        }
    } catch (...) {
        callback(Outcome::Error, QObject::tr("Could not set up Quick Unlock."));
    }
}

void QuickUnlockInterface::requestKeyAsync(const QUuid& dbUuid,
                                           quintptr parentWindowId,
                                           const QString& promptMessage,
                                           RequestKeyCallback callback)
{
    Q_UNUSED(parentWindowId)
    Q_UNUSED(promptMessage)
    if (!callback) {
        return;
    }
    try {
        QByteArray key;
        if (getKey(dbUuid, key)) {
            callback(Outcome::Success, key, {});
        } else {
            callback(lastOutcome(), {}, errorString());
        }
    } catch (...) {
        callback(Outcome::Error, {}, QObject::tr("Quick Unlock verification failed."));
    }
}

bool NoQuickUnlock::isAvailable() const
{
    return false;
}

QString NoQuickUnlock::errorString() const
{
    return QObject::tr("No Quick Unlock provider is available");
}

void NoQuickUnlock::reset()
{
}

bool NoQuickUnlock::setKey(const QUuid& dbUuid, const QByteArray& key)
{
    Q_UNUSED(dbUuid)
    Q_UNUSED(key)
    return false;
}

bool NoQuickUnlock::getKey(const QUuid& dbUuid, QByteArray& key)
{
    Q_UNUSED(dbUuid)
    Q_UNUSED(key)
    return false;
}

bool NoQuickUnlock::hasKey(const QUuid& dbUuid) const
{
    Q_UNUSED(dbUuid)
    return false;
}

void NoQuickUnlock::reset(const QUuid& dbUuid)
{
    Q_UNUSED(dbUuid)
}
