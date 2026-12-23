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

#ifndef KEEPASSX_TESTQAFLCLOUDSYNC_H
#define KEEPASSX_TESTQAFLCLOUDSYNC_H

#include <QObject>
#include <QTemporaryDir>

class TestQaflCloudSync : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void tokenStoreDpapiRoundTrip();
    void tokenStoreRecoversFromUnreadableFile();
    void tokenRefreshWhileOfflineIsQueued();
    void dropboxHeaderEscapesNonAsciiNames();
    void reattachFollowsReloadedDatabase();
    void oauthLoopbackPkceFlowAndStateCheck();
    void webDavHttpsEnforcementAndMockSync();
    void googleDriveDropboxOneDriveMockContracts();
    void threeWayMergeConflictAndPreMergeBackup();
    void backupHistoryRetentionAndRestoreCopy();
    void syncedFolderPathDetection();
    void relativeBackupPathResolvesBesideVault();
    void oauthLoopbackChunkedTcpAndClientSecret();
    void storageModeSwitchingAndCloudOnlyCacheWipe();
    void googleDriveFullLifecycleAndErrorSurfacing();
    void listVaultsAcrossProviders();
    void cloudOnlyReopenDownloadsWipedCache();
    void backupHistoryExcludesUnrelatedPrefixVaults();
    void switchStorageModeMigratesRecentOpenedAndActiveConfigKeys();
    void cloudAndLocalMissingFileAutoRecoversFromCloud();
    void cloudOnlyFriendlyDisplayNameHidesUuidPath();
    void cloudCreationSavesDirectlyAndRegistersProfile();
    void cloudOnlyDetachKeepsFriendlyNameUntilReopen();
    void cloudOnlyDetachPreservesUnsyncedCacheAndPurgesSynced();
    void retiredCloudCachePathRedirectsAfterCloudToLocalMigration();
    void fastForwardNeverLosesLocalEdits();
    void deletionsReachTheOtherDevice();
    void restoredItemsSurviveOlderDeletions();
    void syncedFolderUploadWaitsForABusyFile();
    void findsTheBackupsOfOneVaultOnly();
    void unreadableRemoteIsKeptOnce();
    void pruningLeavesOtherFilesAlone();
    void restoredCopyLandsBesideTheVault();

private:
    QTemporaryDir m_configDir;
};

#endif // KEEPASSX_TESTQAFLCLOUDSYNC_H
