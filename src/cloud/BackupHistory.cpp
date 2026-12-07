/*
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

#include "BackupHistory.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

namespace Qafl::Cloud
{
    QString BackupHistory::backupDirectoryFor(const QString& vaultFilePath)
    {
        if (vaultFilePath.trimmed().isEmpty()) {
            return {};
        }
        const QFileInfo info(vaultFilePath);
        return info.absoluteDir().filePath(QStringLiteral(".qafl-backups"));
    }

    bool BackupHistory::verifiedCopy(const QString& srcPath, const QString& destPath, QString* errorOut)
    {
        const QFileInfo srcInfo(srcPath);
        const QFileInfo destInfo(destPath);
        if (!srcInfo.exists() || !srcInfo.isFile()) {
            if (errorOut) {
                *errorOut = QObject::tr("Source vault file does not exist.");
            }
            return false;
        }
        if (srcInfo.absoluteFilePath() == destInfo.absoluteFilePath()) {
            if (errorOut) {
                *errorOut = QObject::tr("Backup destination cannot be the vault file itself.");
            }
            return false;
        }
        if (!QDir().mkpath(destInfo.absolutePath())) {
            if (errorOut) {
                *errorOut = QObject::tr("Could not create backup directory.");
            }
            return false;
        }

        QFile src(srcPath);
        if (!src.open(QIODevice::ReadOnly)) {
            if (errorOut) {
                *errorOut = src.errorString();
            }
            return false;
        }

        QSaveFile dst(destPath);
        if (!dst.open(QIODevice::WriteOnly)) {
            if (errorOut) {
                *errorOut = dst.errorString();
            }
            return false;
        }
        dst.setPermissions(QFile::ReadOwner | QFile::WriteOwner);

        QCryptographicHash srcHash(QCryptographicHash::Sha256);
        while (!src.atEnd()) {
            const QByteArray chunk = src.read(64 * 1024);
            if (chunk.isEmpty() && src.error() != QFile::NoError) {
                if (errorOut) {
                    *errorOut = src.errorString();
                }
                dst.cancelWriting();
                return false;
            }
            if (dst.write(chunk) != chunk.size()) {
                if (errorOut) {
                    *errorOut = dst.errorString();
                }
                dst.cancelWriting();
                return false;
            }
            srcHash.addData(chunk);
        }
        src.close();
        if (!dst.commit()) {
            if (errorOut) {
                *errorOut = dst.errorString();
            }
            return false;
        }

        QFile verify(destPath);
        QCryptographicHash dstHash(QCryptographicHash::Sha256);
        if (!verify.open(QIODevice::ReadOnly) || !dstHash.addData(&verify) || dstHash.result() != srcHash.result()) {
            verify.close();
            if (errorOut) {
                *errorOut = QObject::tr("Backup SHA-256 verification failed.");
            }
            QFile::remove(destPath);
            return false;
        }
        verify.close();
        return true;
    }

    QString BackupHistory::createSnapshot(const QString& vaultFilePath,
                                          bool preMerge,
                                          int maxRetained,
                                          QString* errorOut)
    {
        if (vaultFilePath.trimmed().isEmpty() || !QFileInfo::exists(vaultFilePath)) {
            if (errorOut) {
                *errorOut = QObject::tr("Vault file does not exist for backup.");
            }
            return {};
        }

        const QFileInfo vaultInfo(vaultFilePath);
        const QString dirPath = backupDirectoryFor(vaultFilePath);
        if (!QDir().mkpath(dirPath)) {
            if (errorOut) {
                *errorOut = QObject::tr("Could not create .qafl-backups directory.");
            }
            return {};
        }

        const QString base = vaultInfo.completeBaseName();
        const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
        const QString tag = preMerge ? QStringLiteral("_pre-merge_") : QStringLiteral("_");

        QString destPath = QDir(dirPath).filePath(QStringLiteral("%1%2%3.kdbx").arg(base, tag, stamp));
        int suffix = 1;
        while (QFileInfo::exists(destPath)) {
            destPath = QDir(dirPath).filePath(QStringLiteral("%1%2%3-%4.kdbx").arg(base, tag, stamp).arg(suffix++));
        }

        if (!verifiedCopy(vaultFilePath, destPath, errorOut)) {
            return {};
        }

        if (maxRetained > 0) {
            pruneOldBackups(vaultFilePath, maxRetained);
        }
        return destPath;
    }

    QList<BackupEntry> BackupHistory::listBackups(const QString& vaultFilePath, int limit)
    {
        QList<BackupEntry> result;
        if (vaultFilePath.trimmed().isEmpty()) {
            return result;
        }

        const QFileInfo vaultInfo(vaultFilePath);
        const QString base = vaultInfo.completeBaseName();
        const QString vaultAbs = vaultInfo.absoluteFilePath();

        QList<QPair<QDir, bool>> dirs;
        const QDir rollingDir(backupDirectoryFor(vaultFilePath));
        if (rollingDir.exists()) {
            dirs.append({rollingDir, true});
        }
        if (vaultInfo.dir().exists()) {
            dirs.append({vaultInfo.dir(), false});
        }

        const auto isGenuineBackupName = [&base](const QString& fileName, bool inRollingDir) -> bool {
            if (!fileName.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)) {
                return false;
            }
            if (fileName.compare(base + QStringLiteral(".kdbx"), Qt::CaseInsensitive) == 0) {
                return false;
            }
            if (inRollingDir) {
                return fileName.startsWith(base + QLatin1Char('_'), Qt::CaseInsensitive);
            }
            if (fileName.compare(base + QStringLiteral(".old.kdbx"), Qt::CaseInsensitive) == 0) {
                return true;
            }
            return fileName.startsWith(base + QLatin1Char('_'), Qt::CaseInsensitive)
                   || fileName.startsWith(base + QLatin1Char('.'), Qt::CaseInsensitive)
                   || fileName.startsWith(base + QStringLiteral("-backup"), Qt::CaseInsensitive)
                   || fileName.startsWith(base + QStringLiteral("-restored-copy-"), Qt::CaseInsensitive);
        };

        QSet<QString> seen;
        for (const auto& [dir, inRollingDir] : dirs) {
            const QFileInfoList files =
                dir.entryInfoList({QStringLiteral("*.kdbx")}, QDir::Files | QDir::Readable, QDir::Time);
            for (const QFileInfo& fi : files) {
                const QString abs = fi.absoluteFilePath();
                if (abs == vaultAbs || seen.contains(abs) || !isGenuineBackupName(fi.fileName(), inRollingDir)) {
                    continue;
                }
                seen.insert(abs);
                BackupEntry entry;
                entry.filePath = abs;
                entry.fileName = fi.fileName();
                entry.modifiedAtUtc = fi.lastModified().toUTC();
                entry.sizeBytes = fi.size();
                entry.isPreMerge = entry.fileName.contains(QLatin1String("_pre-merge_"));
                result.append(entry);
            }
        }

        std::sort(result.begin(), result.end(), [](const BackupEntry& a, const BackupEntry& b) {
            if (a.modifiedAtUtc != b.modifiedAtUtc) {
                return a.modifiedAtUtc > b.modifiedAtUtc;
            }
            return a.fileName > b.fileName;
        });

        if (limit > 0 && result.size() > limit) {
            result = result.mid(0, limit);
        }
        return result;
    }

    int BackupHistory::pruneOldBackups(const QString& vaultFilePath, int maxRetained)
    {
        const int keep = qMax(1, maxRetained);
        const QFileInfo vaultInfo(vaultFilePath);
        const QString base = vaultInfo.completeBaseName();
        const QDir rollingDir(backupDirectoryFor(vaultFilePath));
        if (!rollingDir.exists()) {
            return 0;
        }

        QFileInfoList rolling =
            rollingDir.entryInfoList({base + QStringLiteral("_*.kdbx")}, QDir::Files | QDir::Writable, QDir::Time);
        std::sort(rolling.begin(), rolling.end(), [](const QFileInfo& a, const QFileInfo& b) {
            if (a.lastModified() != b.lastModified()) {
                return a.lastModified() > b.lastModified();
            }
            return a.fileName() > b.fileName();
        });

        int removed = 0;
        // Never delete the last known-good backup (keep >= 1).
        for (qsizetype i = keep; i < rolling.size(); ++i) {
            if (QFile::remove(rolling.at(i).absoluteFilePath())) {
                ++removed;
            }
        }
        return removed;
    }

    QString BackupHistory::restoreAsCopy(const QString& backupFilePath,
                                         const QString& destinationDir,
                                         QString* errorOut)
    {
        const QFileInfo srcInfo(backupFilePath);
        if (!srcInfo.exists() || !srcInfo.isFile()) {
            if (errorOut) {
                *errorOut = QObject::tr("Backup file not found.");
            }
            return {};
        }

        QDir targetDir;
        if (!destinationDir.trimmed().isEmpty()) {
            targetDir = QDir(destinationDir);
        } else if (srcInfo.dir().dirName() == QLatin1String(".qafl-backups")) {
            targetDir = srcInfo.dir();
            targetDir.cdUp();
        } else {
            targetDir = srcInfo.dir();
        }

        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QString destPath = targetDir.filePath(
            QStringLiteral("%1-restored-copy-%2.kdbx").arg(srcInfo.completeBaseName(), stamp));
        int suffix = 1;
        while (QFileInfo::exists(destPath)) {
            destPath = targetDir.filePath(
                QStringLiteral("%1-restored-copy-%2-%3.kdbx").arg(srcInfo.completeBaseName(), stamp).arg(suffix++));
        }

        if (!verifiedCopy(backupFilePath, destPath, errorOut)) {
            return {};
        }
        return destPath;
    }
} // namespace Qafl::Cloud
