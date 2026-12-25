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

#ifndef QAFL_CLOUD_BACKUPNAMES_H
#define QAFL_CLOUD_BACKUPNAMES_H

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QString>

#include <algorithm>

/**
 * How backup files are named, in one place: pruning, the backup list and "Restore as a copy" all have
 * to agree, or a backup of "Personal_Work.kdbx" is taken for one of "Personal.kdbx".
 */
namespace Qafl::Cloud::BackupNames
{
    inline bool matches(const QString& vaultBaseName, const QString& tail, const QString& fileName)
    {
        const QRegularExpression pattern(QStringLiteral("^") + QRegularExpression::escape(vaultBaseName) + tail,
                                         QRegularExpression::CaseInsensitiveOption);
        return pattern.match(fileName).hasMatch();
    }

    /** A snapshot that BackupHistory::createSnapshot() made for this vault, and so may prune. */
    inline bool isRollingSnapshot(const QString& vaultBaseName, const QString& fileName)
    {
        return matches(vaultBaseName, QStringLiteral("_(pre-merge_)?\\d{8}-\\d{6}-\\d{3}(-\\d+)?\\.kdbx$"), fileName);
    }

    /** A remote version that could not be opened with the current key and was set aside for the user. */
    inline bool isConflictCopy(const QString& vaultBaseName, const QString& fileName)
    {
        return matches(vaultBaseName, QStringLiteral("_cloud-conflict_\\d{8}-\\d{6}(-\\d+)?\\.kdbx$"), fileName);
    }

    /** "<vault>_" followed by a date or by a word that says it's a backup. */
    inline bool isMarkedBackup(const QString& vaultBaseName, const QString& fileName)
    {
        return matches(vaultBaseName,
                       QStringLiteral("_(pre-merge_|cloud-conflict_|backup|old|bak"
                                      "|\\d{4}[-_.]?(0[1-9]|1[0-2])[-_.]?(0[1-9]|[12]\\d|3[01])"
                                      "|(0[1-9]|[12]\\d|3[01])[-_.]?(0[1-9]|1[0-2])[-_.]?(19|20)\\d{2}).*\\.kdbx$"),
                       fileName);
    }

    /** True for a file the backup list should show for this vault. */
    inline bool isBackupOf(const QString& vaultBaseName, const QString& fileName, bool inRollingDir)
    {
        if (!fileName.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)
            || fileName.compare(vaultBaseName + QStringLiteral(".kdbx"), Qt::CaseInsensitive) == 0) {
            return false;
        }
        if (isMarkedBackup(vaultBaseName, fileName)) {
            return true;
        }
        return !inRollingDir
               && (fileName.startsWith(vaultBaseName + QLatin1Char('.'), Qt::CaseInsensitive)
                   || fileName.startsWith(vaultBaseName + QStringLiteral("-backup"), Qt::CaseInsensitive)
                   || fileName.startsWith(vaultBaseName + QStringLiteral("-restored-copy-"), Qt::CaseInsensitive));
    }

    /**
     * The backups of @p vaultPath, newest first: in its .qafl-backups folder, next to it, and where
     * @p configuredBackupPath (the resolved "back up before saving" path, or empty) puts them.
     */
    inline QFileInfoList findBackups(const QString& vaultPath, const QString& configuredBackupPath)
    {
        const QFileInfo vaultInfo(vaultPath);
        const QString vaultAbs = vaultInfo.absoluteFilePath();
        const QString configuredAbs =
            configuredBackupPath.isEmpty() ? QString() : QFileInfo(configuredBackupPath).absoluteFilePath();

        QList<QPair<QDir, bool>> dirs;
        const QDir rollingDir(vaultInfo.dir().filePath(QStringLiteral(".qafl-backups")));
        if (rollingDir.exists()) {
            dirs.append({rollingDir, true});
        }
        dirs.append({vaultInfo.dir(), false});
        if (!configuredAbs.isEmpty()) {
            const QDir configuredDir = QFileInfo(configuredAbs).dir();
            if (configuredDir.exists() && configuredDir != vaultInfo.dir() && configuredDir != rollingDir) {
                dirs.append({configuredDir, false});
            }
        }

        QFileInfoList found;
        QSet<QString> seen;
        for (const auto& [dir, inRollingDir] : dirs) {
            const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.kdbx")}, QDir::Files | QDir::Readable);
            for (const QFileInfo& candidate : files) {
                const QString abs = candidate.absoluteFilePath();
                if (abs == vaultAbs || seen.contains(abs)
                    || (abs.compare(configuredAbs, Qt::CaseInsensitive) != 0
                        && !isBackupOf(vaultInfo.completeBaseName(), candidate.fileName(), inRollingDir))) {
                    continue;
                }
                seen.insert(abs);
                found.append(candidate);
            }
        }
        std::sort(found.begin(), found.end(), [](const QFileInfo& a, const QFileInfo& b) {
            return a.lastModified() > b.lastModified();
        });
        return found;
    }

    /**
     * Free path for a restored copy of @p backupFilePath. A copy never lands in .qafl-backups: the user
     * goes on working in it, and that folder is ours to clean up.
     */
    inline QString restoredCopyPath(const QString& backupFilePath, const QString& destinationDir = {})
    {
        const QFileInfo srcInfo(backupFilePath);
        QDir targetDir = srcInfo.dir();
        if (!destinationDir.trimmed().isEmpty()) {
            targetDir = QDir(destinationDir);
        } else if (targetDir.dirName() == QLatin1String(".qafl-backups")) {
            targetDir = QFileInfo(targetDir.absolutePath()).dir();
        }

        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        const QString stem = QStringLiteral("%1-restored-copy-%2").arg(srcInfo.completeBaseName(), stamp);
        QString path = targetDir.filePath(stem + QStringLiteral(".kdbx"));
        for (int suffix = 1; QFileInfo::exists(path); ++suffix) {
            path = targetDir.filePath(stem + QStringLiteral("-%1.kdbx").arg(suffix));
        }
        return path;
    }
} // namespace Qafl::Cloud::BackupNames

#endif // QAFL_CLOUD_BACKUPNAMES_H
