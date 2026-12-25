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

#include "SyncedFolderProvider.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QThread>

#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef FILE_ATTRIBUTE_PINNED
#define FILE_ATTRIBUTE_PINNED 0x00080000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#endif

namespace Qafl::Cloud
{
    namespace
    {
        QString resolveTargetPath(const SyncProfile& profile)
        {
            return !profile.remotePath.isEmpty() ? profile.remotePath : profile.localFilePath;
        }

        void appendIfExists(QList<DetectedSyncFolder>& list,
                            QSet<QString>& seenPaths,
                            const QString& providerName,
                            const QString& candidatePath)
        {
            if (candidatePath.trimmed().isEmpty()) {
                return;
            }
            const QFileInfo info(candidatePath);
            if (!info.exists() || !info.isDir()) {
                return;
            }
            const QString canonical = QDir::fromNativeSeparators(info.canonicalFilePath()).toLower();
            if (seenPaths.contains(canonical)) {
                return;
            }
            seenPaths.insert(canonical);
            list.append({providerName, info.canonicalFilePath()});
        }

        void appendDropboxFromInfoJson(QList<DetectedSyncFolder>& list, QSet<QString>& seenPaths)
        {
            QStringList infoPaths;
            const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
            const QString appData = qEnvironmentVariable("APPDATA");
            if (!localAppData.isEmpty()) {
                infoPaths.append(QDir(localAppData).filePath(QStringLiteral("Dropbox/info.json")));
            }
            if (!appData.isEmpty()) {
                infoPaths.append(QDir(appData).filePath(QStringLiteral("Dropbox/info.json")));
            }
            infoPaths.append(QDir::home().filePath(QStringLiteral(".dropbox/info.json")));

            for (const QString& path : infoPaths) {
                QFile f(path);
                if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
                    continue;
                }
                const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                if (!doc.isObject()) {
                    continue;
                }
                const QJsonObject root = doc.object();
                for (const QString& key : {QStringLiteral("personal"), QStringLiteral("business")}) {
                    const QString dirPath = root.value(key).toObject().value(QStringLiteral("path")).toString();
                    appendIfExists(list, seenPaths, QStringLiteral("Dropbox"), dirPath);
                }
            }
        }
    } // namespace

    SyncedFolderProvider::SyncedFolderProvider(QObject* parent)
        : ICloudProvider(parent)
    {
    }

    ProviderType SyncedFolderProvider::type() const
    {
        return ProviderType::SyncedFolder;
    }

    QString SyncedFolderProvider::providerName() const
    {
        return tr("Synced Folder");
    }

    bool SyncedFolderProvider::requiresAuth() const
    {
        return false;
    }

    void SyncedFolderProvider::testConnection(const SyncProfile& profile, const OAuthTokenSet&, SyncCallback cb)
    {
        SyncResult res;
        const QString target = resolveTargetPath(profile);
        if (target.isEmpty()) {
            res.error = tr("No synced folder path configured.");
        } else {
            const QFileInfo info(target);
            const QDir parentDir = info.isDir() ? QDir(target) : info.dir();
            if (!parentDir.exists()) {
                res.error = tr("Synced folder does not exist: %1").arg(parentDir.absolutePath());
            } else {
                res.ok = true;
                res.meta.remotePath = target;
                res.meta.exists = info.exists() && info.isFile();
            }
        }
        if (cb) {
            cb(res);
        }
    }

    void SyncedFolderProvider::fetchMetadata(const SyncProfile& profile, const OAuthTokenSet&, SyncCallback cb)
    {
        SyncResult res;
        const QString target = resolveTargetPath(profile);
        if (target.isEmpty()) {
            res.error = tr("No synced folder path configured.");
            if (cb) {
                cb(res);
            }
            return;
        }

        const QFileInfo info(target);
        res.ok = true;
        res.meta.remotePath = target;
        res.meta.exists = info.exists() && info.isFile();
        if (res.meta.exists) {
            QString hashErr;
            const QByteArray sha = computeFileSha256(target, &hashErr);
            if (sha.isEmpty()) {
                res.ok = false;
                res.error = hashErr;
            } else {
                res.meta.contentHash = sha;
                res.meta.etagOrRev = QString::fromLatin1(sha);
                res.meta.sizeBytes = info.size();
                res.meta.modifiedAtUtc = info.lastModified().toUTC();
            }
        } else {
            res.notFound = true;
        }
        if (cb) {
            cb(res);
        }
    }

    void SyncedFolderProvider::downloadFile(const SyncProfile& profile, const OAuthTokenSet&, SyncCallback cb)
    {
        SyncResult res;
        const QString target = resolveTargetPath(profile);
        QFile file(target);
        if (!file.exists()) {
            res.notFound = true;
            res.error = tr("Synced vault file not found.");
        } else if (!file.open(QIODevice::ReadOnly)) {
            res.error = file.errorString();
        } else {
            res.data = file.readAll();
            file.close();
            const QByteArray sha = QCryptographicHash::hash(res.data, QCryptographicHash::Sha256).toHex();
            res.ok = true;
            res.meta.exists = true;
            res.meta.remotePath = target;
            res.meta.contentHash = sha;
            res.meta.etagOrRev = QString::fromLatin1(sha);
            res.meta.sizeBytes = res.data.size();
            res.meta.modifiedAtUtc = QFileInfo(target).lastModified().toUTC();
        }
        if (cb) {
            cb(res);
        }
    }

    void SyncedFolderProvider::uploadFile(const SyncProfile& profile,
                                          const OAuthTokenSet&,
                                          const QByteArray& ciphertext,
                                          const QString& expectedRev,
                                          SyncCallback cb)
    {
        SyncResult res;
        const QString target = resolveTargetPath(profile);
        if (target.isEmpty()) {
            res.error = tr("No synced folder path configured.");
            if (cb) {
                cb(res);
            }
            return;
        }

        if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
            res.error = tr("Could not create destination directory.");
            if (cb) {
                cb(res);
            }
            return;
        }

        // On Windows the sync client itself, an antivirus or an indexer can hold the file for a moment, and
        // replacing it then fails. Try again briefly, like a save does.
        constexpr int retryDelaysMs[] = {0, 50, 150, 400};
        bool written = false;
        for (const int delayMs : retryDelaysMs) {
            if (delayMs > 0) {
                QThread::msleep(static_cast<unsigned long>(delayMs));
            }
            // Checked before every try: never overwrite a change that another device made, nor a file that
            // cannot be read to tell.
            if (!expectedRev.isEmpty() && QFileInfo::exists(target)) {
                const QByteArray currentSha = computeFileSha256(target, &res.error);
                if (currentSha.isEmpty()) {
                    continue;
                }
                if (QString::fromLatin1(currentSha) != expectedRev) {
                    res.conflict = true;
                    res.error = tr("Synced file changed before upload.");
                    if (cb) {
                        cb(res);
                    }
                    return;
                }
            }
            QSaveFile out(target);
            if (out.open(QIODevice::WriteOnly) && out.write(ciphertext) == ciphertext.size() && out.commit()) {
                written = true;
                break;
            }
            res.error = out.errorString();
        }
        if (!written) {
            if (cb) {
                cb(res);
            }
            return;
        }
        res.error.clear();

        const QByteArray newSha = QCryptographicHash::hash(ciphertext, QCryptographicHash::Sha256).toHex();
        res.ok = true;
        res.meta.exists = true;
        res.meta.remotePath = target;
        res.meta.contentHash = newSha;
        res.meta.etagOrRev = QString::fromLatin1(newSha);
        res.meta.sizeBytes = ciphertext.size();
        res.meta.modifiedAtUtc = QFileInfo(target).lastModified().toUTC();
        if (cb) {
            cb(res);
        }
    }

    QList<DetectedSyncFolder> SyncedFolderProvider::detectSyncFolders()
    {
        QList<DetectedSyncFolder> result;
        QSet<QString> seen;
        const QString home = QDir::homePath();

        // OneDrive (personal + commercial)
        appendIfExists(result, seen, QStringLiteral("OneDrive"), qEnvironmentVariable("OneDrive"));
        appendIfExists(result, seen, QStringLiteral("OneDrive"), qEnvironmentVariable("OneDriveConsumer"));
        appendIfExists(result, seen, QStringLiteral("OneDrive"), qEnvironmentVariable("OneDriveCommercial"));
        appendIfExists(result, seen, QStringLiteral("OneDrive"), home + QStringLiteral("/OneDrive"));

        // Dropbox (info.json + default folder)
        appendDropboxFromInfoJson(result, seen);
        appendIfExists(result, seen, QStringLiteral("Dropbox"), home + QStringLiteral("/Dropbox"));

        // Google Drive for Desktop (mounted drives + home folders)
        appendIfExists(result, seen, QStringLiteral("Google Drive"), home + QStringLiteral("/Google Drive"));
        appendIfExists(result, seen, QStringLiteral("Google Drive"), home + QStringLiteral("/My Drive"));
#ifdef Q_OS_WIN
        for (const char letter : {'G', 'H', 'I', 'D', 'E', 'F'}) {
            const QString myDrive = QStringLiteral("%1:/My Drive").arg(QLatin1Char(letter));
            if (QDir(myDrive).exists()) {
                appendIfExists(result, seen, QStringLiteral("Google Drive"), myDrive);
                break;
            }
        }
#endif

        // iCloud Drive & Syncthing
        appendIfExists(result, seen, QStringLiteral("iCloud Drive"), home + QStringLiteral("/iCloudDrive"));
        appendIfExists(
            result, seen, QStringLiteral("iCloud Drive"), home + QStringLiteral("/Library/Mobile Documents/com~apple~CloudDocs"));
        appendIfExists(result, seen, QStringLiteral("Syncthing"), home + QStringLiteral("/Sync"));
        appendIfExists(result, seen, QStringLiteral("Syncthing"), home + QStringLiteral("/Syncthing"));

        return result;
    }

    QString SyncedFolderProvider::detectProviderForPath(const QString& filePath)
    {
        if (filePath.trimmed().isEmpty()) {
            return {};
        }
        const QFileInfo info(filePath);
        const QString canonical = QDir::fromNativeSeparators(
                                      info.exists() ? info.canonicalFilePath() : info.absoluteFilePath())
                                      .toLower();

        const auto folders = detectSyncFolders();
        for (const auto& folder : folders) {
            const QString rootNorm = QDir::fromNativeSeparators(folder.rootPath).toLower();
            if (!rootNorm.isEmpty() && (canonical == rootNorm || canonical.startsWith(rootNorm + QLatin1Char('/')))) {
                return folder.providerName;
            }
        }

        if (canonical.contains(QLatin1String("/onedrive"))) {
            return QStringLiteral("OneDrive");
        }
        if (canonical.contains(QLatin1String("/dropbox"))) {
            return QStringLiteral("Dropbox");
        }
        if (canonical.contains(QLatin1String("/google drive")) || canonical.contains(QLatin1String("/my drive"))) {
            return QStringLiteral("Google Drive");
        }
        if (canonical.contains(QLatin1String("/syncthing"))) {
            return QStringLiteral("Syncthing");
        }
        if (canonical.contains(QLatin1String("/icloud"))) {
            return QStringLiteral("iCloud Drive");
        }
        return {};
    }

    CloudFilePinStatus SyncedFolderProvider::inspectWindowsCloudFileStatus(const QString& filePath)
    {
        CloudFilePinStatus status;
#ifdef Q_OS_WIN
        if (filePath.trimmed().isEmpty()) {
            return status;
        }
        const std::wstring wpath = QDir::toNativeSeparators(filePath).toStdWString();
        const DWORD attrs = ::GetFileAttributesW(wpath.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            return status;
        }
        status.checked = true;
        status.isPinnedLocally = (attrs & FILE_ATTRIBUTE_PINNED) != 0;
        status.isCloudPlaceholder = (attrs & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN
                                              | FILE_ATTRIBUTE_OFFLINE))
                                    != 0;
#else
        Q_UNUSED(filePath)
#endif
        return status;
    }

    void SyncedFolderProvider::listVaults(const SyncProfile& profile, const OAuthTokenSet&, ListVaultsCallback cb)
    {
        ListVaultsResult res;
        res.ok = true;

        QStringList scanDirs;
        if (!profile.remotePath.trimmed().isEmpty()) {
            const QFileInfo fi(profile.remotePath.trimmed());
            if (fi.exists() && fi.isDir()) {
                scanDirs.append(fi.absoluteFilePath());
                const QString qaflChild = QDir(fi.absoluteFilePath()).filePath(QStringLiteral("Qafl"));
                if (QFileInfo::exists(qaflChild)) {
                    scanDirs.append(qaflChild);
                }
            }
        } else {
            const auto detected = detectSyncFolders();
            for (const auto& folder : detected) {
                scanDirs.append(folder.rootPath);
                const QString qaflChild = QDir(folder.rootPath).filePath(QStringLiteral("Qafl"));
                if (QFileInfo::exists(qaflChild)) {
                    scanDirs.append(qaflChild);
                }
            }
        }

        QSet<QString> seen;
        for (const QString& dirPath : scanDirs) {
            const QDir dir(dirPath);
            if (!dir.exists()) {
                continue;
            }
            const QFileInfoList files =
                dir.entryInfoList({QStringLiteral("*.kdbx")}, QDir::Files | QDir::Readable, QDir::Time);
            for (const QFileInfo& fi : files) {
                const QString name = fi.fileName();
                if (name.endsWith(QLatin1String(".old.kdbx"), Qt::CaseInsensitive)
                    || name.contains(QLatin1String("_pre-merge_"), Qt::CaseInsensitive)) {
                    continue;
                }
                const QString canonical = QDir::fromNativeSeparators(fi.canonicalFilePath()).toLower();
                if (canonical.isEmpty() || seen.contains(canonical)) {
                    continue;
                }
                seen.insert(canonical);
                RemoteVaultInfo info;
                info.fileName = name;
                info.remotePath = fi.absoluteFilePath();
                info.sizeBytes = fi.size();
                info.modifiedAtUtc = fi.lastModified().toUTC();
                res.vaults.append(info);
            }
        }

        std::sort(res.vaults.begin(), res.vaults.end(), [](const RemoteVaultInfo& a, const RemoteVaultInfo& b) {
            return a.modifiedAtUtc > b.modifiedAtUtc;
        });

        if (cb) {
            cb(res);
        }
    }
} // namespace Qafl::Cloud
