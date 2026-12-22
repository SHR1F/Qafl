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

#include "CloudSyncEngine.h"

#include "BackupHistory.h"
#include "TokenStore.h"

#include "core/Clock.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Merger.h"
#include "keys/ChallengeResponseKey.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <algorithm>

namespace Qafl::Cloud
{
    namespace
    {
        QSharedPointer<CompositeKey> cloneCompositeKey(const QSharedPointer<const CompositeKey>& src)
        {
            if (!src) {
                return {};
            }
            auto cloned = QSharedPointer<CompositeKey>::create();
            for (const auto& component : src->keys()) {
                auto copy = QSharedPointer<PasswordKey>::create();
                QByteArray raw = component->rawKey();
                copy->setRawKey(raw);
                scrubBytes(raw);
                cloned->addKey(copy);
            }
            for (const auto& cr : src->challengeResponseKeys()) {
                cloned->addChallengeResponseKey(cr->clone());
            }
            return cloned;
        }

        // Deletions win over anything older than them. Two cases must not count as "older":
        // - The item is in the vault although the same vault says it was deleted: an earlier sync brought
        //   it back. It is visible to the user, so it stays until they delete it again.
        // - The item was taken out of the recycle bin after another device emptied its own bin. A move
        //   alone does not change the modification time.
        template <typename Item>
        void keepRestoredItem(Item* item, const Database* db, const QHash<QUuid, QDateTime>& deletions)
        {
            const auto deleted = deletions.constFind(item->uuid());
            TimeInfo timeInfo = item->timeInfo();
            if (deleted == deletions.constEnd() || timeInfo.lastModificationTime() > *deleted) {
                return;
            }
            if (db->containsDeletedObject(item->uuid())) {
                timeInfo.setLastModificationTime(Clock::currentDateTimeUtc());
            } else if (timeInfo.locationChanged() > *deleted && !item->isRecycled()) {
                timeInfo.setLastModificationTime(timeInfo.locationChanged());
            } else {
                return;
            }
            item->setTimeInfo(timeInfo);
        }
    } // namespace

    int CloudSyncEngine::mergeRemoteInto(Database* remoteDb, Database* localDb)
    {
        QHash<QUuid, QDateTime> deletions;
        for (const Database* db : {static_cast<const Database*>(remoteDb), static_cast<const Database*>(localDb)}) {
            for (const DeletedObject& object : db->deletedObjects()) {
                const auto known = deletions.constFind(object.uuid);
                if (known == deletions.constEnd() || object.deletionTime < *known) {
                    deletions.insert(object.uuid, object.deletionTime);
                }
            }
        }
        if (!deletions.isEmpty()) {
            for (Database* db : {remoteDb, localDb}) {
                const auto entries = db->rootGroup()->entriesRecursive(false);
                for (Entry* entry : entries) {
                    keepRestoredItem(entry, db, deletions);
                }
                const auto groups = db->rootGroup()->groupsRecursive(false);
                for (Group* group : groups) {
                    keepRestoredItem(group, db, deletions);
                }
            }
        }

        // Both files are the same vault, so deletions have to travel too. The default mode ignores them
        // and brings every permanently deleted item back from the other device.
        Merger merger(remoteDb, localDb);
        merger.setForcedMergeMode(Group::Synchronize);
        return static_cast<int>(merger.merge().size());
    }

    CloudSyncEngine::CloudSyncEngine(QSharedPointer<Database> db,
                                     ICloudProvider* provider,
                                     const TokenStore* tokenStore,
                                     QObject* parent)
        : QObject(parent)
        , m_db(std::move(db))
        , m_provider(provider)
        , m_tokenStore(tokenStore)
    {
        m_debounceTimer.setSingleShot(true);
        connect(&m_debounceTimer, &QTimer::timeout, this, &CloudSyncEngine::syncNow);

        m_pollTimer.setSingleShot(false);
        connect(&m_pollTimer, &QTimer::timeout, this, &CloudSyncEngine::syncNow);

        m_backoffTimer.setSingleShot(true);
        connect(&m_backoffTimer, &QTimer::timeout, this, &CloudSyncEngine::syncNow);
    }

    CloudSyncEngine::~CloudSyncEngine()
    {
        m_debounceTimer.stop();
        m_pollTimer.stop();
        m_backoffTimer.stop();
    }

    void CloudSyncEngine::setProfile(const SyncProfile& profile)
    {
        m_profile = profile;
        if (!m_profile.enabled || m_profile.provider == ProviderType::None) {
            m_pollTimer.stop();
            m_debounceTimer.stop();
            m_backoffTimer.stop();
            setState(SyncState::Disconnected);
        } else if (m_state == SyncState::Disconnected) {
            setState(SyncState::Synced);
        }
    }

    const SyncProfile& CloudSyncEngine::profile() const
    {
        return m_profile;
    }

    void CloudSyncEngine::setDatabase(QSharedPointer<Database> db)
    {
        m_db = std::move(db);
    }

    void CloudSyncEngine::setProvider(ICloudProvider* provider)
    {
        m_provider = provider;
    }

    void CloudSyncEngine::setEditGuard(EditGuardCallback guard)
    {
        m_editGuard = std::move(guard);
    }

    void CloudSyncEngine::setTokenRefreshCallback(TokenRefreshCallback cb)
    {
        m_tokenRefresh = std::move(cb);
    }

    void CloudSyncEngine::setMergeHook(MergeHookCallback hook)
    {
        m_mergeHook = std::move(hook);
    }

    void CloudSyncEngine::setDebounceMs(int ms)
    {
        m_debounceMs = qMax(0, ms);
    }

    void CloudSyncEngine::setPollIntervalMs(int ms)
    {
        m_pollIntervalMs = qMax(5000, ms);
        if (m_pollTimer.isActive()) {
            m_pollTimer.start(m_pollIntervalMs);
        }
    }

    void CloudSyncEngine::setRetentionCount(int count)
    {
        m_retentionCount = qMax(1, count);
    }

    SyncState CloudSyncEngine::state() const
    {
        return m_state;
    }

    QString CloudSyncEngine::lastError() const
    {
        return m_lastError;
    }

    QString CloudSyncEngine::statusSubtitle() const
    {
        const QString providerLabel = !m_profile.displayProvider.isEmpty()
                                          ? m_profile.displayProvider
                                          : providerDisplayName(m_profile.provider);
        switch (m_state) {
        case SyncState::Disconnected:
            return tr("Local");
        case SyncState::Checking:
        case SyncState::Downloading:
        case SyncState::Merging:
        case SyncState::Uploading:
            return tr("Syncing…");
        case SyncState::OfflineQueued:
            return tr("Offline — queued");
        case SyncState::AuthExpired:
            return tr("Sign in required · %1").arg(providerLabel);
        case SyncState::ConflictNeedsUser:
            return tr("Conflict · %1").arg(providerLabel);
        case SyncState::Error:
            return tr("Sync error · %1").arg(providerLabel);
        case SyncState::Synced: {
            const QString labelWithMode =
                m_profile.storageMode == StorageMode::CloudOnly
                    ? tr("%1 · Cloud only").arg(providerLabel)
                    : providerLabel;
            if (!m_profile.lastSyncedAtUtc.isValid()) {
                return tr("Synced · %1").arg(labelWithMode);
            }
            const qint64 secs =
                (std::max)(static_cast<qint64>(0), m_profile.lastSyncedAtUtc.secsTo(QDateTime::currentDateTimeUtc()));
            if (secs < 60) {
                return tr("Synced · %1 · just now").arg(labelWithMode);
            }
            if (secs < 3600) {
                return tr("Synced · %1 · %2m ago").arg(labelWithMode).arg(secs / 60);
            }
            return tr("Synced · %1 · %2h ago").arg(labelWithMode).arg(secs / 3600);
        }
        }
        return {};
    }

    void CloudSyncEngine::setState(SyncState next, const QString& detail)
    {
        m_state = next;
        m_lastError = (next == SyncState::Error || next == SyncState::ConflictNeedsUser || next == SyncState::AuthExpired)
                          ? detail
                          : QString();
        emit stateChanged(next, detail);
    }

    bool CloudSyncEngine::canRunNow() const
    {
        return m_unlocked && m_db && m_provider && m_profile.enabled && m_profile.provider != ProviderType::None;
    }

    void CloudSyncEngine::notifyLocalSaved()
    {
        if (m_suppressLocalSave || !canRunNow()) {
            return;
        }
        if (m_inFlight) {
            m_pendingResync = true;
            return;
        }
        m_debounceTimer.start(m_debounceMs);
    }

    void CloudSyncEngine::notifyVaultUnlocked()
    {
        m_unlocked = true;
        if (!canRunNow()) {
            return;
        }
        m_pollTimer.start(m_pollIntervalMs);
        syncNow();
    }

    void CloudSyncEngine::notifyVaultLocked()
    {
        m_unlocked = false;
        m_debounceTimer.stop();
        m_pollTimer.stop();
        m_backoffTimer.stop();
        m_pendingResync = false;
    }

    void CloudSyncEngine::notifyWindowFocused()
    {
        if (!canRunNow() || m_inFlight) {
            return;
        }
        if (m_lastCheckUtc.isValid() && m_lastCheckUtc.secsTo(QDateTime::currentDateTimeUtc()) < kFocusThrottleSecs) {
            return;
        }
        syncNow();
    }

    void CloudSyncEngine::notifyNetworkOnline()
    {
        if (m_state == SyncState::OfflineQueued && canRunNow()) {
            resetBackoff();
            syncNow();
        }
    }

    void CloudSyncEngine::syncNow()
    {
        if (!canRunNow()) {
            return;
        }
        if (m_inFlight) {
            m_pendingResync = true;
            return;
        }
        if (m_editGuard && m_editGuard()) {
            // Defer sync while user is actively editing an entry.
            m_debounceTimer.start(qMax(1500, m_debounceMs));
            return;
        }

        m_debounceTimer.stop();
        m_backoffTimer.stop();
        m_inFlight = true;
        m_conflictRetryCount = 0;
        m_refreshedThisCycle = false;
        m_lastCheckUtc = QDateTime::currentDateTimeUtc();
        setState(SyncState::Checking);
        beginSyncWithTokens();
    }

    void CloudSyncEngine::beginSyncWithTokens()
    {
        OAuthTokenSet tokens;
        if (m_provider->requiresAuth()) {
            if (!m_tokenStore) {
                m_inFlight = false;
                setState(SyncState::AuthExpired, tr("Credential store is unavailable."));
                emit authExpired();
                return;
            }
            auto loaded = m_tokenStore->loadTokens(m_profile.profileId);
            if (!loaded.has_value()) {
                m_inFlight = false;
                setState(SyncState::AuthExpired, tr("No stored cloud credentials. Please sign in."));
                emit authExpired();
                return;
            }
            tokens = std::move(*loaded);

            const bool isOAuth = m_profile.provider == ProviderType::GoogleDrive
                                 || m_profile.provider == ProviderType::Dropbox
                                 || m_profile.provider == ProviderType::OneDrive;
            if (isOAuth && tokens.isAccessTokenExpired() && !tokens.refreshToken.isEmpty() && m_tokenRefresh) {
                m_tokenRefresh(m_profile,
                               tokens,
                               [this](bool ok, const OAuthTokenSet& refreshed, const QString& err) {
                                   if (!m_unlocked) {
                                       m_inFlight = false;
                                       return;
                                   }
                                   if (!ok) {
                                       m_inFlight = false;
                                       setState(SyncState::AuthExpired, err);
                                       emit authExpired();
                                       return;
                                   }
                                   if (m_tokenStore) {
                                       m_tokenStore->saveTokens(m_profile.profileId, refreshed);
                                   }
                                   runSyncCycle(refreshed);
                               });
                return;
            }
        }
        runSyncCycle(tokens);
    }

    void CloudSyncEngine::runSyncCycle(const OAuthTokenSet& tokens)
    {
        const QString localPath = !m_profile.localFilePath.isEmpty() ? m_profile.localFilePath : m_db->filePath();
        QString hashErr;
        const QByteArray localHash = computeFileSha256(localPath, &hashErr);
        if (localHash.isEmpty()) {
            m_inFlight = false;
            setState(SyncState::Error, tr("Could not hash local vault file: %1").arg(hashErr));
            return;
        }

        m_provider->fetchMetadata(m_profile, tokens, [this, tokens, localHash](const SyncResult& metaRes) {
            if (!m_unlocked) {
                m_inFlight = false;
                return;
            }
            if (metaRes.authExpired) {
                const bool isOAuth = m_profile.provider == ProviderType::GoogleDrive
                                     || m_profile.provider == ProviderType::Dropbox
                                     || m_profile.provider == ProviderType::OneDrive;
                if (isOAuth && !m_refreshedThisCycle && !tokens.refreshToken.isEmpty() && m_tokenRefresh) {
                    m_refreshedThisCycle = true;
                    m_tokenRefresh(m_profile,
                                   tokens,
                                   [this](bool ok, const OAuthTokenSet& refreshed, const QString& err) {
                                       if (!m_unlocked) {
                                           m_inFlight = false;
                                           return;
                                       }
                                       if (!ok) {
                                           m_inFlight = false;
                                           setState(SyncState::AuthExpired, err);
                                           emit authExpired();
                                           return;
                                       }
                                       if (m_tokenStore) {
                                           m_tokenStore->saveTokens(m_profile.profileId, refreshed);
                                       }
                                       runSyncCycle(refreshed);
                                   });
                    return;
                }
                m_inFlight = false;
                setState(SyncState::AuthExpired, metaRes.error);
                emit authExpired();
                return;
            }
            if (!metaRes.ok) {
                m_inFlight = false;
                if (metaRes.networkOffline) {
                    setState(SyncState::OfflineQueued, metaRes.error);
                    scheduleBackoffRetry();
                } else {
                    setState(SyncState::Error, metaRes.error);
                }
                return;
            }

            if (!metaRes.meta.fileId.isEmpty() && m_profile.remoteFileId != metaRes.meta.fileId) {
                m_profile.remoteFileId = metaRes.meta.fileId;
            }

            // Case 1: Remote file does not exist yet -> initial upload.
            if (metaRes.notFound || !metaRes.meta.exists) {
                uploadLocalCiphertext(tokens, {}, localHash);
                return;
            }

            const QString remoteRev = metaRes.meta.etagOrRev;
            const bool remoteChanged = m_profile.lastSyncedRev.isEmpty() || remoteRev != m_profile.lastSyncedRev;
            const bool localChanged = m_profile.lastSyncedHash.isEmpty() || localHash != m_profile.lastSyncedHash;

            // Case 2: Both unchanged -> clean no-op.
            if (!remoteChanged && !localChanged) {
                resetBackoff();
                m_profile.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
                emit profileUpdated(m_profile);
                m_inFlight = false;
                setState(SyncState::Synced);
                if (m_pendingResync) {
                    m_pendingResync = false;
                    syncNow();
                }
                return;
            }

            // Case 3: Only local changed -> upload with optimistic concurrency (If-Match / rev).
            if (!remoteChanged && localChanged) {
                uploadLocalCiphertext(tokens, remoteRev, localHash);
                return;
            }

            // Case 4: Remote changed (fast-forward if local unchanged, else 3-way merge).
            const bool fastForward = !localChanged && m_db && !m_db->isModified();
            downloadAndMerge(tokens, metaRes.meta, fastForward, localHash);
        });
    }

    void CloudSyncEngine::uploadLocalCiphertext(const OAuthTokenSet& tokens,
                                                const QString& expectedRev,
                                                const QByteArray& localHash)
    {
        const QString localPath = !m_profile.localFilePath.isEmpty() ? m_profile.localFilePath : m_db->filePath();
        QFile file(localPath);
        if (!file.open(QIODevice::ReadOnly)) {
            m_inFlight = false;
            setState(SyncState::Error, tr("Could not read local vault for upload: %1").arg(file.errorString()));
            return;
        }
        const QByteArray ciphertext = file.readAll();
        file.close();

        setState(SyncState::Uploading);
        m_provider->uploadFile(
            m_profile,
            tokens,
            ciphertext,
            expectedRev,
            [this, tokens, localHash](const SyncResult& upRes) {
                if (!m_unlocked) {
                    m_inFlight = false;
                    return;
                }
                if (upRes.authExpired) {
                    m_inFlight = false;
                    setState(SyncState::AuthExpired, upRes.error);
                    emit authExpired();
                    return;
                }
                if (upRes.conflict) {
                    if (++m_conflictRetryCount <= kMaxConflictRetries) {
                        // Remote changed while we were uploading -> re-run cycle to download + 3-way merge.
                        runSyncCycle(tokens);
                        return;
                    }
                    m_inFlight = false;
                    setState(SyncState::ConflictNeedsUser,
                             tr("Vault changed repeatedly on another device. Try syncing again."));
                    return;
                }
                if (!upRes.ok) {
                    m_inFlight = false;
                    if (upRes.networkOffline) {
                        setState(SyncState::OfflineQueued, upRes.error);
                        scheduleBackoffRetry();
                    } else {
                        setState(SyncState::Error, upRes.error);
                    }
                    return;
                }

                resetBackoff();
                if (!upRes.meta.fileId.isEmpty()) {
                    m_profile.remoteFileId = upRes.meta.fileId;
                }
                if (!upRes.meta.etagOrRev.isEmpty()) {
                    m_profile.lastSyncedRev = upRes.meta.etagOrRev;
                }
                m_profile.lastSyncedHash = localHash;
                m_profile.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
                emit profileUpdated(m_profile);

                m_inFlight = false;
                setState(SyncState::Synced);
                if (m_pendingResync) {
                    m_pendingResync = false;
                    syncNow();
                }
            });
    }

    void CloudSyncEngine::downloadAndMerge(const OAuthTokenSet& tokens,
                                           const RemoteFileMeta& remoteMeta,
                                           bool fastForward,
                                           const QByteArray& decisionLocalHash)
    {
        setState(SyncState::Downloading);
        m_provider->downloadFile(m_profile,
                                 tokens,
                                 [this, tokens, remoteMeta, fastForward, decisionLocalHash](const SyncResult& dlRes) {
                                     if (!m_unlocked) {
                                         m_inFlight = false;
                                         return;
                                     }
                                     if (dlRes.authExpired) {
                                         m_inFlight = false;
                                         setState(SyncState::AuthExpired, dlRes.error);
                                         emit authExpired();
                                         return;
                                     }
                                     if (!dlRes.ok || dlRes.data.isEmpty()) {
                                         m_inFlight = false;
                                         if (dlRes.networkOffline) {
                                             setState(SyncState::OfflineQueued, dlRes.error);
                                             scheduleBackoffRetry();
                                         } else {
                                             setState(SyncState::Error,
                                                      dlRes.error.isEmpty() ? tr("Downloaded vault was empty.")
                                                                          : dlRes.error);
                                         }
                                         return;
                                     }

                                     if (m_editGuard && m_editGuard()) {
                                         m_inFlight = false;
                                         m_pendingResync = true;
                                         m_debounceTimer.start(qMax(1500, m_debounceMs));
                                         return;
                                     }

                                     // Re-validate the fast-forward decision taken before the async download:
                                     // a local edit + autosave during the download must not be treated as
                                     // "no local changes" (Merger reporting 0 changes only means the remote
                                     // has nothing new for local, not that local has nothing new).
                                     const QString localPath =
                                         !m_profile.localFilePath.isEmpty() ? m_profile.localFilePath
                                                                          : m_db->filePath();
                                     bool effectiveFastForward = fastForward;
                                     if (effectiveFastForward) {
                                         m_db->waitForPendingSaves();
                                         // The wait runs a local event loop: the vault may have locked.
                                         if (!m_unlocked || !m_db) {
                                             m_inFlight = false;
                                             return;
                                         }
                                         const QByteArray currentLocalHash = computeFileSha256(localPath);
                                         if (m_db->isModified() || currentLocalHash.isEmpty()
                                             || currentLocalHash != decisionLocalHash) {
                                             effectiveFastForward = false;
                                         }
                                     }

                                     setState(SyncState::Merging);
                                     int changeCount = 0;
                                     QString mergeErr;
                                     QString conflictCopyPath;
                                     bool mergeFastForward = effectiveFastForward;
                                     const bool mergedOk = mergeDownloadedCiphertext(dlRes.data,
                                                                                     mergeFastForward,
                                                                                     decisionLocalHash,
                                                                                     changeCount,
                                                                                     mergeErr,
                                                                                     conflictCopyPath);
                                     effectiveFastForward = mergeFastForward;
                                     if (!mergedOk) {
                                         m_inFlight = false;
                                         if (!conflictCopyPath.isEmpty()) {
                                             setState(SyncState::ConflictNeedsUser, mergeErr);
                                             emit conflictNeedsUser(conflictCopyPath, mergeErr);
                                         } else {
                                             setState(SyncState::Error, mergeErr);
                                         }
                                         return;
                                     }

                                     const QString effectiveRev =
                                         !dlRes.meta.etagOrRev.isEmpty() ? dlRes.meta.etagOrRev : remoteMeta.etagOrRev;

                                     if (changeCount > 0) {
                                         emit mergeResolved(changeCount);
                                     }

                                     if (effectiveFastForward) {
                                         // A local edit could have landed while merging (e.g. from the merge
                                         // hook) after the pre-merge re-validation; never mark such state as
                                         // synced without uploading it. Capture isModified() before waiting
                                         // for pending saves: an autosave completing during the wait would
                                         // otherwise make the database look clean with edited on-disk bytes.
                                         const bool modifiedBeforeWait = m_db->isModified();
                                         m_db->waitForPendingSaves();
                                         if (!m_unlocked || !m_db) {
                                             m_inFlight = false;
                                             return;
                                         }
                                         const QByteArray newLocalHash = computeFileSha256(localPath);
                                         if (modifiedBeforeWait || m_db->isModified() || newLocalHash.isEmpty()) {
                                             if (m_db->isModified()) {
                                                 QString saveErr;
                                                 m_suppressLocalSave = true;
                                                 const bool savedOk = m_db->save(Database::Atomic, {}, &saveErr);
                                                 m_suppressLocalSave = false;
                                                 if (!savedOk) {
                                                     m_inFlight = false;
                                                     setState(SyncState::Error,
                                                              tr("Could not save merged vault locally: %1").arg(saveErr));
                                                     return;
                                                 }
                                             }
                                             uploadLocalCiphertext(tokens, effectiveRev, computeFileSha256(localPath));
                                             return;
                                         }
                                         resetBackoff();
                                         m_profile.lastSyncedRev = effectiveRev;
                                         m_profile.lastSyncedHash = newLocalHash;
                                         m_profile.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
                                         emit profileUpdated(m_profile);
                                         m_inFlight = false;
                                         setState(SyncState::Synced);
                                         if (m_pendingResync) {
                                             m_pendingResync = false;
                                             syncNow();
                                         }
                                         return;
                                     }

                                     // Divergent 3-way merge produced a combined local file -> upload back with optimistic concurrency.
                                     const QByteArray newLocalHash = computeFileSha256(localPath);
                                     uploadLocalCiphertext(tokens, effectiveRev, newLocalHash);
                                 });
    }

    bool CloudSyncEngine::mergeDownloadedCiphertext(const QByteArray& remoteCiphertext,
                                                    bool& fastForwardIo,
                                                    const QByteArray& decisionLocalHash,
                                                    int& changeCountOut,
                                                    QString& errorOut,
                                                    QString& conflictCopyPathOut)
    {
        changeCountOut = 0;
        errorOut.clear();
        conflictCopyPathOut.clear();

        if (!m_db || !m_db->isInitialized()) {
            errorOut = tr("Vault is not open.");
            return false;
        }

        const QString localPath = !m_profile.localFilePath.isEmpty() ? m_profile.localFilePath : m_db->filePath();
        m_db->waitForPendingSaves();
        // The wait runs a local event loop: never merge into a vault that locked meanwhile.
        if (!m_unlocked || !m_db->isInitialized()) {
            errorOut = tr("Vault locked during sync.");
            return false;
        }

        // A pending autosave may have completed after downloadAndMerge re-validated the
        // fast-forward decision (waitForPendingSaves above blocks until it finishes), so
        // validate again here: the local file must still be exactly the decision-time bytes
        // and the database must be clean for remote ciphertext adoption to be safe.
        bool& effectiveFastForward = fastForwardIo;
        if (effectiveFastForward) {
            const QByteArray currentLocalHash = computeFileSha256(localPath);
            if (m_db->isModified() || currentLocalHash.isEmpty() || currentLocalHash != decisionLocalHash) {
                effectiveFastForward = false;
            }
        }

        // Write downloaded remote ciphertext into an isolated temporary directory (auto-removed on return).
        QTemporaryDir tempDir;
        if (!tempDir.isValid()) {
            errorOut = tr("Could not create temporary directory for cloud sync.");
            return false;
        }
        const QString tempRemotePath = tempDir.filePath(QStringLiteral("remote.kdbx"));
        {
            QFile tmp(tempRemotePath);
            if (!tmp.open(QIODevice::WriteOnly) || tmp.write(remoteCiphertext) != remoteCiphertext.size()) {
                errorOut = tr("Could not stage downloaded vault: %1").arg(tmp.errorString());
                return false;
            }
            tmp.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            tmp.close();
        }

        // Decrypt remote vault using the already-unlocked CompositeKey in RAM.
        auto remoteDb = QSharedPointer<Database>::create();
        remoteDb->markAsTemporaryDatabase();
        const auto keyCopy = cloneCompositeKey(m_db->key());
        QString openErr;
        if (!remoteDb->open(tempRemotePath, keyCopy, &openErr)) {
            // Remote vault could not be decrypted (e.g. master password changed on another device).
            // Save a safe copy into .qafl-backups/ so the user can open or merge it manually.
            conflictCopyPathOut = BackupHistory::saveConflictCopy(localPath, tempRemotePath);
            errorOut = tr("Could not unlock the remote vault with your current key: %1").arg(openErr);
            return false;
        }

        // Safety net: ALWAYS create a SHA-256 verified pre-merge rolling local backup BEFORE mutating local state.
        QString backupErr;
        if (QFileInfo::exists(localPath)) {
            const QString snap = BackupHistory::createSnapshot(localPath, true, m_retentionCount, &backupErr);
            if (snap.isEmpty()) {
                errorOut = tr("Aborted sync merge because pre-merge backup failed: %1").arg(backupErr);
                return false;
            }
        }

        if (m_mergeHook) {
            m_suppressLocalSave = true;
            const bool hookOk = m_mergeHook(remoteDb, changeCountOut, errorOut);
            m_suppressLocalSave = false;
            if (!hookOk) {
                return false;
            }
            // The hook owns persisting the merged result (the GUI hook saves when it merged
            // changes or the database is modified). Re-validate the fast-forward here too:
            // if local state changed while merging, downgrade so the caller uploads the
            // merged file instead of recording it as synced (effectiveFastForward is an
            // in/out parameter shared with downloadAndMerge).
            if (effectiveFastForward) {
                m_db->waitForPendingSaves();
                const QByteArray currentLocalHash = computeFileSha256(localPath);
                if (m_db->isModified() || currentLocalHash.isEmpty() || currentLocalHash != decisionLocalHash) {
                    effectiveFastForward = false;
                    if (m_db->isModified()) {
                        QString saveErr;
                        m_suppressLocalSave = true;
                        const bool savedOk = m_db->save(Database::Atomic, {}, &saveErr);
                        m_suppressLocalSave = false;
                        if (!savedOk) {
                            errorOut = tr("Could not save merged vault locally: %1").arg(saveErr);
                            return false;
                        }
                    }
                }
            }
            return true;
        }

        // Default in-place entry-level timestamp merge using KeePassXC's Merger.
        changeCountOut = mergeRemoteInto(remoteDb.data(), m_db.data());

        if (effectiveFastForward && changeCountOut == 0) {
            // Identical logical content, but remote ciphertext had a new header/rev: still save or adopt.
            // Adopt the remote ciphertext byte-for-byte only on a re-validated fast-forward:
            // no unsaved modifications and the on-disk bytes are still the decision-time bytes.
            m_db->waitForPendingSaves();
            const QByteArray currentLocalHash = computeFileSha256(localPath);
            if (!m_db->isModified() && !currentLocalHash.isEmpty() && currentLocalHash == decisionLocalHash) {
                QSaveFile out(localPath);
                if (out.open(QIODevice::WriteOnly) && out.write(remoteCiphertext) == remoteCiphertext.size()
                    && out.commit()) {
                    // The merge reported 0 changes, so the in-memory database already
                    // matches the remote ciphertext being adopted; no reload needed.
                    return true;
                }
                // Fall through to m_db->save() below if the atomic write failed.
            }
        }

        QString saveErr;
        m_suppressLocalSave = true;
        const bool savedOk = m_db->save(Database::Atomic, {}, &saveErr);
        m_suppressLocalSave = false;
        if (!savedOk) {
            errorOut = tr("Could not save merged vault locally: %1").arg(saveErr);
            return false;
        }
        return true;
    }

    void CloudSyncEngine::scheduleBackoffRetry()
    {
        m_backoffTimer.start(m_backoffMs);
        m_backoffMs = qMin(kMaxBackoffMs, m_backoffMs * 2);
    }

    void CloudSyncEngine::resetBackoff()
    {
        m_backoffMs = 30000;
        m_backoffTimer.stop();
    }
} // namespace Qafl::Cloud
