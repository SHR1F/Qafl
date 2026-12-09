/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflSettingsImport.h"

#include "core/Config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>

namespace Qafl::SettingsImport
{
    bool importFromKeePassXC(const std::function<bool()>& confirmImport)
    {
#if defined(Q_OS_WIN) && !defined(QT_DEBUG)
        if (QStandardPaths::isTestModeEnabled() || Config::isPortable() || qEnvironmentVariableIsSet("KPXC_CONFIG")
            || qEnvironmentVariableIsSet("KPXC_CONFIG_LOCAL")) {
            return true;
        }

        const auto qaflDirs = qMakePair(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),
                                        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
        const auto legacyDirs =
            qMakePair(QDir::cleanPath(QDir(qaflDirs.first).filePath(QStringLiteral("../KeePassXC"))),
                      QDir::cleanPath(QDir(qaflDirs.second).filePath(QStringLiteral("../KeePassXC"))));
        return importSettings(legacyDirs, qaflDirs, confirmImport);
#else
        Q_UNUSED(confirmImport);
        return true;
#endif
    }

    bool importSettings(const QPair<QString, QString>& legacyDirs,
                        const QPair<QString, QString>& qaflDirs,
                        const std::function<bool()>& confirmImport)
    {
        const auto markerPath = QDir(qaflDirs.first).filePath(QStringLiteral(".keepassxc-import-decided"));
        const auto files = {QStringLiteral("keepassxc.ini"), QStringLiteral("qafl.ini")};
        const auto alreadyConfigured = [&] {
            for (const auto& file : files) {
                if (QFileInfo::exists(QDir(qaflDirs.first).filePath(file))
                    || QFileInfo::exists(QDir(qaflDirs.second).filePath(file))) {
                    return true;
                }
            }
            return QFileInfo::exists(markerPath);
        };
        if (alreadyConfigured()) {
            return true;
        }

        QList<QPair<QString, QString>> copies;
        const auto directories = {qMakePair(legacyDirs.first, qaflDirs.first),
                                  qMakePair(legacyDirs.second, qaflDirs.second)};
        for (const auto& dirs : directories) {
            for (const auto& file : files) {
                const auto copy = qMakePair(QDir(dirs.first).filePath(file), QDir(dirs.second).filePath(file));
                const QFileInfo source(copy.first);
                if (source.isFile() && !source.isSymLink() && !copies.contains(copy)) {
                    copies.append(copy);
                }
            }
        }
        if (copies.isEmpty()) {
            return true;
        }
        if (!QDir().mkpath(qaflDirs.first)) {
            return false;
        }
        QLockFile lock(markerPath + QStringLiteral(".lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock()) {
            return lock.error() == QLockFile::LockFailedError;
        }
        if (alreadyConfigured()) {
            return true;
        }

        const bool shouldImport = confirmImport();
        QSaveFile marker(markerPath);
        const QByteArray decision = shouldImport ? "import\n" : "fresh\n";
        if (!marker.open(QIODevice::WriteOnly) || marker.write(decision) != decision.size() || !marker.commit()) {
            return false;
        }
        if (!shouldImport) {
            return true;
        }

        QStringList copied;
        for (const auto& copy : copies) {
            if (!QDir().mkpath(QFileInfo(copy.second).absolutePath()) || !QFile::copy(copy.first, copy.second)) {
                for (const auto& destination : copied) {
                    QFile::remove(destination);
                }
                return false;
            }
            copied.append(copy.second);
        }
        return true;
    }
}
