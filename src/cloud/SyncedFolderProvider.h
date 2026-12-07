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

#ifndef QAFL_CLOUD_SYNCEDFOLDERPROVIDER_H
#define QAFL_CLOUD_SYNCEDFOLDERPROVIDER_H

#include "ICloudProvider.h"

#include <QList>
#include <QString>

namespace Qafl::Cloud
{
    struct DetectedSyncFolder
    {
        QString providerName; // "OneDrive", "Dropbox", "Google Drive", "iCloud Drive", "Syncthing"
        QString rootPath;
    };

    struct CloudFilePinStatus
    {
        bool checked = false;
        bool isCloudPlaceholder = false; // FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS / OFFLINE
        bool isPinnedLocally = false; // FILE_ATTRIBUTE_PINNED
    };

    /**
     * Tier 1 Zero-OAuth Cloud Sync provider for desktop synced folders
     * (OneDrive, Dropbox, Google Drive for Desktop, iCloud Drive, Syncthing).
     */
    class SyncedFolderProvider final : public ICloudProvider
    {
        Q_OBJECT

    public:
        explicit SyncedFolderProvider(QObject* parent = nullptr);
        ~SyncedFolderProvider() override = default;

        ProviderType type() const override;
        QString providerName() const override;
        bool requiresAuth() const override;

        void testConnection(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) override;
        void fetchMetadata(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) override;
        void downloadFile(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) override;
        void uploadFile(const SyncProfile& profile,
                        const OAuthTokenSet& tokens,
                        const QByteArray& ciphertext,
                        const QString& expectedRev,
                        SyncCallback cb) override;
        void listVaults(const SyncProfile& profile, const OAuthTokenSet& tokens, ListVaultsCallback cb) override;

        static QList<DetectedSyncFolder> detectSyncFolders();
        static QString detectProviderForPath(const QString& filePath);
        static CloudFilePinStatus inspectWindowsCloudFileStatus(const QString& filePath);
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_SYNCEDFOLDERPROVIDER_H
