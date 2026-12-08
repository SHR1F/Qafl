/*
 *  Copyright (C) 2018 KeePassXC Team <team@keepassxc.org>
 *  Copyright (C) 2010 Felix Geyer <debfx@fobos.de>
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

#ifndef KEEPASSX_DATABASE_H
#define KEEPASSX_DATABASE_H

#include <QDateTime>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <atomic>
#include <memory>

#include "config-keepassx.h"
#include "core/ModifiableObject.h"
#include "crypto/kdf/AesKdf.h"
#include "format/KeePass2.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

class Entry;
enum class EntryReferenceType;
class FileWatcher;
class Group;
class Metadata;
class QIODevice;
template <typename T> class QFutureWatcher;

struct DeletedObject
{
    QUuid uuid;
    QDateTime deletionTime;
    bool operator==(const DeletedObject& other) const
    {
        return uuid == other.uuid && deletionTime == other.deletionTime;
    }
};

Q_DECLARE_TYPEINFO(DeletedObject, Q_MOVABLE_TYPE);

class Database : public ModifiableObject
{
    Q_OBJECT

public:
    enum CompressionAlgorithm
    {
        CompressionNone = 0,
        CompressionGZip = 1
    };
    static const quint32 CompressionAlgorithmMax = CompressionGZip;

    enum SaveAction
    {
        Atomic, // Saves are transactional and atomic
        TempFile, // Write to a temporary location then move into place, may be non-atomic
        DirectWrite, // Directly write to the destination file (dangerous)
    };

    enum class SaveState
    {
        Saved,
        Saving,
        Failed,
        Conflict
    };
    Q_ENUM(SaveState)

    Database();
    explicit Database(const QString& filePath);
    ~Database() override;

    bool open(QSharedPointer<const CompositeKey> key, QString* error = nullptr);
    bool open(const QString& filePath, QSharedPointer<const CompositeKey> key, QString* error = nullptr);
    bool save(SaveAction action = Atomic, const QString& backupFilePath = QString(), QString* error = nullptr);
    bool saveAs(const QString& filePath,
                SaveAction action = Atomic,
                const QString& backupFilePath = QString(),
                QString* error = nullptr);
    bool saveCopy(const QString& filePath, QString* error = nullptr);
    bool saveAsync(SaveAction action = Atomic, const QString& backupFilePath = {});
    bool flushKeyChange(SaveAction action = Atomic, const QString& backupFilePath = {}, QString* error = nullptr);
    bool waitForPendingSaves(QString* error = nullptr);
    bool flushPendingSave(SaveAction action = Atomic, const QString& backupFilePath = {}, QString* error = nullptr);
    quint64 dirtyRevision() const;
    quint64 committedRevision() const;
    bool extract(QByteArray&, QString* error = nullptr);
    bool import(const QString& xmlExportPath, QString* error = nullptr);

    quint32 formatVersion() const;
    void setFormatVersion(quint32 version);
    bool hasMinorVersionMismatch() const;

    void releaseData();
    void discardPendingSave();

    bool isInitialized() const;
    bool isModified() const;
    bool hasNonDataChanges() const;
    bool isSaving() const;
    bool keySavePending() const;

    QUuid publicUuid();
    QUuid uuid() const;
    QString filePath() const;
    QString canonicalFilePath() const;
    void setFilePath(const QString& filePath);

    const QByteArray& fileBlockHash() const;
    void setIgnoreFileChangesUntilSaved(bool ignore);
    bool ignoreFileChangesUntilSaved() const;

    QString publicName();
    void setPublicName(const QString& name);
    QString publicColor();
    void setPublicColor(const QString& color);
    int publicIcon();
    void setPublicIcon(int iconIndex);

    Metadata* metadata();
    const Metadata* metadata() const;
    Group* rootGroup();
    const Group* rootGroup() const;
    Q_REQUIRED_RESULT Group* setRootGroup(Group* group);
    QVariantMap& publicCustomData();
    const QVariantMap& publicCustomData() const;
    void setPublicCustomData(const QVariantMap& customData);

    void recycleGroup(Group* group);
    void recycleEntry(Entry* entry);
    void emptyRecycleBin();
    QList<DeletedObject> deletedObjects();
    const QList<DeletedObject>& deletedObjects() const;
    void addDeletedObject(const DeletedObject& delObj);
    void addDeletedObject(const QUuid& uuid);
    bool containsDeletedObject(const QUuid& uuid) const;
    bool containsDeletedObject(const DeletedObject& uuid) const;
    void setDeletedObjects(const QList<DeletedObject>& delObjs);

    const QStringList& commonUsernames() const;
    const QStringList& customAttributeKeys() const;
    const QStringList& tagList() const;
    void removeTag(const QString& tag);

    QSharedPointer<const CompositeKey> key() const;
    bool setKey(const QSharedPointer<const CompositeKey>& key,
                bool updateChangedTime = true,
                bool updateTransformSalt = false,
                bool transformKey = true);
    QString keyError();
    QByteArray challengeResponseKey() const;
    bool challengeMasterSeed(const QByteArray& masterSeed);
    const QUuid& cipher() const;
    void setCipher(const QUuid& cipher);
    Database::CompressionAlgorithm compressionAlgorithm() const;
    void setCompressionAlgorithm(Database::CompressionAlgorithm algo);

    QSharedPointer<Kdf> kdf() const;
    void setKdf(QSharedPointer<Kdf> kdf);
    bool changeKdf(const QSharedPointer<Kdf>& kdf);
    QByteArray transformedDatabaseKey() const;

    void markAsTemporaryDatabase();
    bool isTemporaryDatabase();

    static Database* databaseByUuid(const QUuid& uuid);

public slots:
    void markAsModified();
    void markAsClean();
    void updateCommonUsernames(int topN = 10);
    void updateCustomAttributeKeys();
    void updateTagList();
    void markNonDataChange();

signals:
    void backupFailed(const QString& filePath, const QString& error);
    void filePathChanged(const QString& oldPath, const QString& newPath);
    void groupDataChanged(Group* group);
    void groupAboutToAdd(Group* group, int index);
    void groupAdded();
    void groupAboutToRemove(Group* group);
    void groupRemoved();
    void groupAboutToMove(Group* group, Group* toGroup, int index);
    void groupMoved();
    void databaseOpened();
    void databaseSaved();
    void saveStateChanged(Database::SaveState state, quint64 pendingChanges, const QString& error);
    void databaseDiscarded();
    void databaseFileChanged(bool triggeredBySave);
    void databaseNonDataChanged();
    void tagListUpdated();

private:
    enum class Purpose
    {
        Vault,
        SaveWriter
    };
    explicit Database(Purpose purpose);

    static constexpr int kFileBlockToHashSizeBytes = 1024;

    struct SaveRequest
    {
        QString filePath;
        SaveAction action = Atomic;
        QString backupFilePath;
    };
    struct SaveSnapshot;
    struct SaveResult
    {
        SaveState state = SaveState::Failed;
        QString error;
        bool backupFailed = false;
        QString backupError;
        QString realPath;
        QByteArray hash;
        quint32 formatVersion = 0;
        QSharedPointer<Kdf> kdf;
        std::unique_ptr<PasswordKey> masterSeed;
        std::unique_ptr<PasswordKey> transformedKey;
        std::unique_ptr<PasswordKey> challengeKey;
    };

    std::unique_ptr<const SaveSnapshot> createSaveSnapshot() const;
    bool startSave(const SaveRequest& request, bool background, bool copy = false);
    bool finishSave(QFutureWatcher<SaveResult>* watcher, bool followUp, QString* error = nullptr);
    void notifySaveState(SaveState state, const QString& error = {});
    bool saveSynchronously(const SaveRequest& request, QString* error, bool copy = false);
    void waitForWatcher(QFutureWatcher<SaveResult>* watcher);
    void releaseData(bool destroying);
    static SaveResult writeSnapshot(std::unique_ptr<const SaveSnapshot> data,
                                    const SaveRequest& request,
                                    const QString& sourcePath,
                                    const QByteArray& expectedHash,
                                    std::shared_ptr<std::atomic_bool> cancelled,
                                    bool copy);
    bool writeDatabase(QIODevice* device, QString* error);
    static bool backupDatabase(const QString& filePath, const QString& destinationFilePath, QString& error);
    static bool restoreDatabase(const QString& filePath, const QString& fromBackupFilePath);

    struct DatabaseData
    {
        quint32 formatVersion = 0;
        QString filePath;
        QUuid cipher = KeePass2::CIPHER_AES256;
        CompressionAlgorithm compressionAlgorithm = CompressionGZip;

        QScopedPointer<PasswordKey> masterSeed;
        QScopedPointer<PasswordKey> transformedDatabaseKey;
        QScopedPointer<PasswordKey> challengeResponseKey;

        QSharedPointer<const CompositeKey> key;
        QSharedPointer<Kdf> kdf;

        QVariantMap publicCustomData;

        DatabaseData()
        {
            clear();
        }

        void clear()
        {
            resetKeys();
            filePath.clear();
            publicCustomData.clear();
        }

        void resetKeys()
        {
            masterSeed.reset(new PasswordKey());
            transformedDatabaseKey.reset(new PasswordKey());
            challengeResponseKey.reset(new PasswordKey());

            key.reset();

            // Default to AES KDF, KDBX4 databases overwrite this
            kdf.reset(new AesKdf(true));
            kdf->randomizeSeed();
        }
    };

    void createRecycleBin();

    void invalidateMetadataCaches();
    void rebuildCommonUsernames(int topN) const;
    void rebuildCustomAttributeKeys() const;
    void rebuildTagList() const;
    void notifyTagListChanged();

    void startModifiedTimer();
    void stopModifiedTimer();

    QByteArray m_fileBlockHash;
    bool m_ignoreFileChangesUntilSaved = false;
    QPointer<Metadata> const m_metadata;
    DatabaseData m_data;
    QPointer<Group> m_rootGroup;
    QList<DeletedObject> m_deletedObjects;
    QTimer m_modifiedTimer;
    QPointer<FileWatcher> m_fileWatcher;
    QFutureWatcher<SaveResult>* m_saveWatcher = nullptr;
    std::shared_ptr<std::atomic_bool> m_saveCancelled;
    SaveRequest m_saveRequest;
    SaveState m_saveState = SaveState::Saved;
    QString m_saveError;
    bool m_waitingForSave = false;
    bool m_keyChangePending = false;
    quint64 m_dirtyRevision = 0;
    quint64 m_queuedRevision = 0;
    quint64 m_committedRevision = 0;
    bool m_savingCopy = false;
    bool m_modified = false;
    bool m_hasNonDataChange = false;
    QString m_keyError;
    bool m_isTemporaryDatabase = false;

    mutable QStringList m_commonUsernames;
    mutable QStringList m_tagList;
    mutable QStringList m_customAttributeKeys;
    QStringList m_notifiedTagList;
    mutable bool m_commonUsernamesDirty = true;
    mutable bool m_customAttributeKeysDirty = true;
    mutable bool m_tagListDirty = true;

    QUuid m_uuid;
    static QHash<QUuid, QPointer<Database>> s_uuidMap;
};

#endif // KEEPASSX_DATABASE_H
