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

#ifndef QAFL_CLOUD_BACKUPHISTORY_H
#define QAFL_CLOUD_BACKUPHISTORY_H

#include <QDateTime>
#include <QList>
#include <QString>

namespace Qafl::Cloud
{
    struct BackupEntry
    {
        QString filePath;
        QString fileName;
        QDateTime modifiedAtUtc;
        qint64 sizeBytes = 0;
        bool isPreMerge = false;
    };

    /**
     * Manages rolling timestamped local backups in `<vaultDir>/.qafl-backups/`
     * with SHA-256 verification, configurable retention (default 10), `_pre-merge_`
     * safety snapshots, and non-destructive restore-as-copy.
     */
    class BackupHistory
    {
    public:
        static constexpr int DefaultRetentionCount = 10;

        static QString backupDirectoryFor(const QString& vaultFilePath);

        static QString createSnapshot(const QString& vaultFilePath,
                                      bool preMerge = false,
                                      int maxRetained = DefaultRetentionCount,
                                      QString* errorOut = nullptr);

        static QList<BackupEntry> listBackups(const QString& vaultFilePath, int limit = 50);

        static int pruneOldBackups(const QString& vaultFilePath, int maxRetained = DefaultRetentionCount);

        /**
         * Keep a remote version that the current key can't open, once per version. These copies are not
         * counted as backups, so they never push a real one out.
         */
        static QString
        saveConflictCopy(const QString& vaultFilePath, const QString& remoteCopyPath, QString* errorOut = nullptr);

        static QString restoreAsCopy(const QString& backupFilePath,
                                     const QString& destinationDir = {},
                                     QString* errorOut = nullptr);

        static bool verifiedCopy(const QString& srcPath, const QString& destPath, QString* errorOut = nullptr);
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_BACKUPHISTORY_H
