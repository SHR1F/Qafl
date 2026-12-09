/*
 *  Copyright (C) 2026 KeePassXC Team <team@keepassxc.org>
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

#include "Database.h"

#include "core/FileWatcher.h"
#include "core/Group.h"
#include "crypto/Random.h"
#include "format/KdbxXmlReader.h"
#include "format/KeePass2Reader.h"
#include "format/KeePass2Writer.h"
#include "keys/ChallengeResponseKey.h"
#include "streams/HashingStream.h"

#include <QBuffer>
#include <QCollator>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QMutexLocker>
#include <QPromise>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSet>
#include <QThread>
#include <QThreadPool>
#include <QTemporaryFile>
#include <QTimer>

#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#include <Windows.h>
#endif

QHash<QUuid, QPointer<Database>> Database::s_uuidMap;

namespace
{
    void collectTags(const Group* group, const Group* recycleBin, QSet<QString>& tags)
    {
        if (!group || group == recycleBin) {
            return;
        }
        for (const auto* entry : group->entries()) {
            // tagList() shares the parsed list, including the common empty-list case.
            const auto entryTags = entry->tagList();
            for (const auto& tag : entryTags) {
                tags.insert(tag);
            }
        }
        for (const auto* child : group->children()) {
            collectTags(child, recycleBin, tags);
        }
    }
} // namespace

// Capture only persisted values. Qt containers share their storage until either side writes.
// The writer's QObject tree is constructed and destroyed entirely on the worker thread.
struct Database::SaveSnapshot
{
    struct EntryRecord
    {
        explicit EntryRecord(const Entry& entry)
            : uuid(entry.m_uuid)
            , data(entry.m_data)
            , attributes(entry.m_attributes->m_attributes)
            , protectedAttributes(entry.m_attributes->m_protectedAttributes)
            , attachments(entry.m_attachments->m_attachments)
            , associations(entry.m_autoTypeAssociations->m_associations)
            , customData(entry.m_customData->m_data)
        {
            // These caches are derived from attributes and are not used by the writers.
            data.totpSettings.reset();
            data.passwordHealth.reset();
            history.reserve(entry.m_history.size());
            for (const auto* item : entry.m_history) {
                history.emplace_back(*item);
            }
        }

        Entry* materialize() const
        {
            auto* entry = new Entry;
            entry->m_uuid = uuid;
            entry->m_data = data;
            entry->m_attributes->m_attributes = attributes;
            entry->m_attributes->m_protectedAttributes = protectedAttributes;
            entry->m_attachments->m_attachments = attachments;
            entry->m_autoTypeAssociations->m_associations = associations;
            entry->m_customData->m_data = customData;
            entry->m_updateTimeinfo = false;
            entry->m_history.reserve(history.size());
            for (const auto& item : history) {
                // The XML writer distinguishes history entries by their null QObject parent.
                auto* historyEntry = item.materialize();
                historyEntry->m_historyOwner = entry;
                entry->m_history.append(historyEntry);
            }
            return entry;
        }

        QUuid uuid;
        EntryData data;
        decltype(EntryAttributes::m_attributes) attributes;
        decltype(EntryAttributes::m_protectedAttributes) protectedAttributes;
        decltype(EntryAttachments::m_attachments) attachments;
        decltype(AutoTypeAssociations::m_associations) associations;
        decltype(CustomData::m_data) customData;
        std::vector<EntryRecord> history;
    };

    struct GroupRecord
    {
        explicit GroupRecord(const Group& group)
            : uuid(group.m_uuid)
            , data(group.m_data)
            , customData(group.m_customData->m_data)
            , topEntry(group.m_lastTopVisibleEntry ? group.m_lastTopVisibleEntry->m_uuid : QUuid())
        {
            entries.reserve(group.m_entries.size());
            for (const auto* entry : group.m_entries) {
                entries.emplace_back(*entry);
            }
            children.reserve(group.m_children.size());
            for (const auto* child : group.m_children) {
                children.emplace_back(*child);
            }
        }

        Group* materialize() const
        {
            auto* group = new Group;
            group->m_uuid = uuid;
            group->m_data = data;
            group->m_customData->m_data = customData;
            group->m_updateTimeinfo = false;
            group->m_entries.reserve(entries.size());
            for (const auto& item : entries) {
                auto* entry = item.materialize();
                entry->setParent(group);
                entry->m_group = group;
                group->m_entries.append(entry);
                if (item.uuid == topEntry) {
                    group->m_lastTopVisibleEntry = entry;
                }
            }
            group->m_children.reserve(children.size());
            for (const auto& item : children) {
                auto* child = item.materialize();
                child->QObject::setParent(group);
                child->m_parent = group;
                group->m_children.append(child);
            }
            return group;
        }

        QUuid uuid;
        Group::GroupData data;
        decltype(CustomData::m_data) customData;
        QUuid topEntry;
        std::vector<EntryRecord> entries;
        std::vector<GroupRecord> children;
    };

    explicit SaveSnapshot(const Database& db)
        : uuid(db.m_uuid)
        , formatVersion(db.m_data.formatVersion)
        , cipher(db.m_data.cipher)
        , compressionAlgorithm(db.m_data.compressionAlgorithm)
        , kdf(db.m_data.kdf->clone())
        , publicCustomData(db.m_data.publicCustomData)
        , deletedObjects(db.m_deletedObjects)
        , root(*db.m_rootGroup)
        , metadata(db.m_metadata->m_data)
        , customIconsOrder(db.m_metadata->m_customIconsOrder)
        , customIcons(db.m_metadata->m_customIcons)
        , customIconsHashes(db.m_metadata->m_customIconsHashes)
        , customMetadata(db.m_metadata->m_customData->m_data)
        , recycleBin(groupId(db.m_metadata->m_recycleBin))
        , recycleBinChanged(db.m_metadata->m_recycleBinChanged)
        , entryTemplatesGroup(groupId(db.m_metadata->m_entryTemplatesGroup))
        , entryTemplatesGroupChanged(db.m_metadata->m_entryTemplatesGroupChanged)
        , lastSelectedGroup(groupId(db.m_metadata->m_lastSelectedGroup))
        , lastTopVisibleGroup(groupId(db.m_metadata->m_lastTopVisibleGroup))
        , masterKeyChanged(db.m_metadata->m_masterKeyChanged)
        , settingsChanged(db.m_metadata->m_settingsChanged)
    {
    }

    std::unique_ptr<Database> materialize() const
    {
        auto db = std::unique_ptr<Database>(new Database(Purpose::SaveWriter));
        db->m_uuid = uuid;
        db->m_data.formatVersion = formatVersion;
        db->m_data.cipher = cipher;
        db->m_data.compressionAlgorithm = compressionAlgorithm;
        db->m_data.kdf = kdf;
        db->m_data.key = key;
        db->m_data.publicCustomData = publicCustomData;
        db->m_deletedObjects = deletedObjects;
        db->m_rootGroup = root.materialize();
        db->m_rootGroup->QObject::setParent(db.get());

        auto* target = db->m_metadata.data();
        const auto group = [&db](const QUuid& id) {
            return id.isNull() ? nullptr : db->m_rootGroup->findGroupByUuid(id);
        };
        target->m_data = metadata;
        target->m_customIconsOrder = customIconsOrder;
        target->m_customIcons = customIcons;
        target->m_customIconsHashes = customIconsHashes;
        target->m_customData->m_data = customMetadata;
        target->m_recycleBin = group(recycleBin);
        target->m_recycleBinChanged = recycleBinChanged;
        target->m_entryTemplatesGroup = group(entryTemplatesGroup);
        target->m_entryTemplatesGroupChanged = entryTemplatesGroupChanged;
        target->m_lastSelectedGroup = group(lastSelectedGroup);
        target->m_lastTopVisibleGroup = group(lastTopVisibleGroup);
        target->m_masterKeyChanged = masterKeyChanged;
        target->m_settingsChanged = settingsChanged;
        target->m_updateDatetime = false;

        // Each write needs fresh padding to prevent deduplication side channels.
        const auto length = Random::instance()->randomUIntRange(64, 512);
        target->customData()->set(CustomData::RandomSlug, Random::instance()->randomArray(length).toHex());
        return db;
    }

    static QUuid groupId(const Group* group)
    {
        return group ? group->m_uuid : QUuid();
    }

    QUuid uuid;
    quint32 formatVersion;
    QUuid cipher;
    CompressionAlgorithm compressionAlgorithm;
    QSharedPointer<Kdf> kdf;
    QSharedPointer<const CompositeKey> key;
    QVariantMap publicCustomData;
    QList<DeletedObject> deletedObjects;
    GroupRecord root;
    Metadata::MetadataData metadata;
    decltype(Metadata::m_customIconsOrder) customIconsOrder;
    decltype(Metadata::m_customIcons) customIcons;
    decltype(Metadata::m_customIconsHashes) customIconsHashes;
    decltype(CustomData::m_data) customMetadata;
    QUuid recycleBin;
    QDateTime recycleBinChanged;
    QUuid entryTemplatesGroup;
    QDateTime entryTemplatesGroupChanged;
    QUuid lastSelectedGroup;
    QUuid lastTopVisibleGroup;
    QDateTime masterKeyChanged;
    QDateTime settingsChanged;
};

Database::Database()
    : Database(Purpose::Vault)
{
}

Database::Database(Purpose purpose)
    : m_metadata(new Metadata(this))
    , m_data()
    , m_rootGroup(nullptr)
    , m_fileWatcher(purpose == Purpose::Vault ? new FileWatcher(this) : nullptr)
    , m_uuid(purpose == Purpose::Vault ? QUuid::createUuid() : QUuid())
{
    if (purpose == Purpose::SaveWriter) {
        setEmitModified(false);
        return;
    }

    // setup modified timer
    m_modifiedTimer.setSingleShot(true);
    connect(this, &Database::emitModifiedChanged, this, [this](bool value) {
        if (!value) {
            stopModifiedTimer();
        }
    });
    connect(&m_modifiedTimer, &QTimer::timeout, this, &Database::emitModified);

    // other signals
    connect(m_metadata, &Metadata::modified, this, &Database::markAsModified);
    connect(this, &Database::databaseOpened, this, &Database::updateTagList);
    connect(this, &Database::modified, this, &Database::notifyTagListChanged);
    connect(this, &Database::databaseSaved, this, [this] {
        m_commonUsernamesDirty = true;
        m_customAttributeKeysDirty = true;
        notifyTagListChanged();
    });
    connect(m_fileWatcher, &FileWatcher::fileChanged, this, [this] { emit databaseFileChanged(false); });

    // static uuid map
    s_uuidMap.insert(m_uuid, this);

    // block modified signal and set root group
    setEmitModified(false);

    // Note: oldGroup is nullptr but need to respect return value capture
    auto oldGroup = setRootGroup(new Group());
    Q_UNUSED(oldGroup)

    m_modified = false;
    setEmitModified(true);
}

Database::Database(const QString& filePath)
    : Database()
{
    setFilePath(filePath);
}

Database::~Database()
{
    if (m_fileWatcher) {
        releaseData(true);
    } else {
        // Destroy the snapshot tree before its DatabaseData members.
        delete m_rootGroup;
    }
}

QUuid Database::uuid() const
{
    return m_uuid;
}

/**
 * Open the database from a previously specified file.
 * Unless `readOnly` is set to false, the database will be opened in
 * read-write mode and fall back to read-only if that is not possible.
 *
 * @param key composite key for unlocking the database
 * @param error error message in case of failure
 * @return true on success
 */
bool Database::open(QSharedPointer<const CompositeKey> key, QString* error)
{
    return open(m_data.filePath, std::move(key), error);
}

/**
 * Open the database from a file.
 * Unless `readOnly` is set to false, the database will be opened in
 * read-write mode and fall back to read-only if that is not possible.
 *
 * If key is provided as null, only headers will be read.
 *
 * @param filePath path to the file
 * @param key composite key for unlocking the database
 * @param error error message in case of failure
 * @return true on success
 */
bool Database::open(const QString& filePath, QSharedPointer<const CompositeKey> key, QString* error)
{
    waitForPendingSaves();

    if (filePath.isEmpty()) {
        if (error) {
            *error = tr("No file path was provided.");
        }
        return false;
    }

    QFile dbFile(filePath);
    if (!dbFile.exists()) {
        if (error) {
            *error = tr("File %1 does not exist.").arg(filePath);
        }
        return false;
    }

    // Don't autodetect read-only mode, as it triggers an upstream bug.
    // See https://github.com/keepassxreboot/keepassxc/issues/803
    // if (!readOnly && !dbFile.open(QIODevice::ReadWrite)) {
    //     readOnly = true;
    // }
    //
    // if (!dbFile.isOpen() && !dbFile.open(QIODevice::ReadOnly)) {
    if (!dbFile.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = tr("Unable to open file %1.").arg(filePath);
        }
        return false;
    }

    setEmitModified(false);
    const auto restoreModifiedSignals = qScopeGuard([this] { setEmitModified(true); });

    auto fileBlockData = dbFile.peek(kFileBlockToHashSizeBytes);
    if (fileBlockData.isEmpty() && dbFile.error() != QFile::NoError) {
        if (error) {
            *error = tr("Database file read error.");
        }
        return false;
    }
    const auto fileBlockHash = fileBlockData.isEmpty()
                                   ? QByteArray()
                                   : QCryptographicHash::hash(fileBlockData, QCryptographicHash::Sha256);

    KeePass2Reader reader;
    if (!reader.readDatabase(&dbFile, std::move(key), this)) {
        m_fileBlockHash = fileBlockHash;
        if (error) {
            *error = tr("Error while reading the database: %1").arg(reader.errorString());
        }
        return false;
    }

    setFilePath(filePath);
    m_fileBlockHash = fileBlockHash;
    dbFile.close();

    markAsClean();
    // setKey() above counts the load as a key change (no key -> key); the key on disk is the one just used.
    m_keyChangePending = false;

    emit databaseOpened();
    m_fileWatcher->start(canonicalFilePath(), 30, 1, m_fileBlockHash);
    m_fileWatcher->resume();
    m_saveState = SaveState::Saved;
    m_saveError.clear();

    return true;
}

/**
 * KDBX format version.
 */
quint32 Database::formatVersion() const
{
    return m_data.formatVersion;
}

void Database::setFormatVersion(quint32 version)
{
    if (m_data.formatVersion != version && isSaving()) {
        markAsModified();
    }
    m_data.formatVersion = version;
}

/**
 * Whether the KDBX minor version is greater than the newest supported.
 */
bool Database::hasMinorVersionMismatch() const
{
    return m_data.formatVersion > KeePass2::FILE_VERSION_MAX;
}

bool Database::isSaving() const
{
    return m_saveWatcher;
}

quint64 Database::dirtyRevision() const
{
    return m_dirtyRevision;
}

quint64 Database::committedRevision() const
{
    return m_committedRevision;
}

bool Database::save(SaveAction action, const QString& backupFilePath, QString* error)
{
    return saveAs(m_data.filePath, action, backupFilePath, error);
}

bool Database::saveAs(const QString& filePath, SaveAction action, const QString& backupFilePath, QString* error)
{
    return saveSynchronously({filePath, action, backupFilePath}, error);
}

bool Database::saveCopy(const QString& filePath, QString* error)
{
    return saveSynchronously({filePath, Atomic, {}}, error, true);
}

bool Database::saveSynchronously(const SaveRequest& request, QString* error, bool copy)
{
    waitForPendingSaves();
    if (!startSave(request, false, copy)) {
        if (error) {
            *error = !isInitialized() ? tr("Could not save, database has not been initialized!")
                                     : tr("Could not save, database does not point to a valid file.");
        }
        return false;
    }

    auto* watcher = m_saveWatcher;
    waitForWatcher(watcher);
    return finishSave(watcher, false, error);
}

void Database::waitForWatcher(QFutureWatcher<SaveResult>* watcher)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!watcher) {
        return;
    }
    if (m_waitingForSave) {
        watcher->waitForFinished();
        return;
    }
    if (watcher->isFinished()) {
        return;
    }
    m_waitingForSave = true;
    const auto releaseGuard = qScopeGuard([this] { m_waitingForSave = false; });
    QEventLoop loop;
    connect(watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
    loop.exec(QEventLoop::ExcludeUserInputEvents);
}

bool Database::saveAsync(SaveAction action, const QString& backupFilePath)
{
    if (isSaving()) {
        return !m_savingCopy;
    }
    return startSave({m_data.filePath, action, backupFilePath}, true);
}

bool Database::flushKeyChange(SaveAction action, const QString& backupFilePath, QString* error)
{
    const bool ok = flushPendingSave(action, backupFilePath, error);
    if (!ok) {
        return false;
    }
    if (m_data.filePath.isEmpty()) {
        return true;
    }
    if (isModified() || (m_keyChangePending && committedRevision() < dirtyRevision())) {
        return save(action, backupFilePath, error);
    }
    return !m_keyChangePending || committedRevision() >= dirtyRevision();
}

bool Database::waitForPendingSaves(QString* error)
{
    Q_ASSERT(QThread::currentThread() == thread());
    while (auto* watcher = m_saveWatcher) {
        waitForWatcher(watcher);
        if (m_saveWatcher == watcher) {
            finishSave(watcher, true);
        }
    }
    if (error) {
        *error = m_saveError;
    }
    return m_saveState == SaveState::Saved;
}

bool Database::flushPendingSave(SaveAction action, const QString& backupFilePath, QString* error)
{
    if (isSaving()) {
        return waitForPendingSaves(error);
    }
    if (!isModified() && !hasNonDataChanges()) {
        return true;
    }
    return save(action, backupFilePath, error);
}

std::unique_ptr<const Database::SaveSnapshot> Database::createSaveSnapshot() const
{
    auto snapshot = std::make_unique<SaveSnapshot>(*this);
    // Capture static key components and independent hardware challenge state.
    auto key = QSharedPointer<CompositeKey>::create();
    for (const auto& component : m_data.key->keys()) {
        auto copy = QSharedPointer<PasswordKey>::create();
        auto raw = component->rawKey();
        copy->setRawKey(raw);
        raw.fill(0);
        key->addKey(copy);
    }
    for (const auto& component : m_data.key->challengeResponseKeys()) {
        key->addChallengeResponseKey(component->clone());
    }
    snapshot->key = key;
    return snapshot;
}

bool Database::startSave(const SaveRequest& request, bool background, bool copy)
{
    Q_ASSERT(QThread::currentThread() == thread());
    Q_ASSERT(!isSaving());
    if (!isInitialized() || request.filePath.isEmpty()) {
        if (background) {
            notifySaveState(SaveState::Failed,
                            tr("Could not save, database does not point to an initialized vault file."));
        }
        return false;
    }

    auto snapshot = createSaveSnapshot();
    auto* watcher = new QFutureWatcher<SaveResult>(this);
    m_saveWatcher = watcher;
    m_saveRequest = request;
    m_savingCopy = copy;
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_saveCancelled = cancelled;
    if (!copy) {
        m_queuedRevision = m_dirtyRevision;
        m_fileWatcher->pause();
    }

    // A promise without a QtConcurrent runnable keeps synchronous waits from
    // stealing a queued save and executing its KDF on the caller's thread.
    QPromise<SaveResult> promise;
    auto future = promise.future();
    QThreadPool::globalInstance()->start(
        [promise = std::move(promise),
         snapshot = std::move(snapshot),
         request,
         sourcePath = m_data.filePath,
         expectedHash = m_ignoreFileChangesUntilSaved ? QByteArray() : m_fileBlockHash,
         cancelled,
         copy]() mutable {
            promise.start();
            promise.addResult(writeSnapshot(std::move(snapshot), request, sourcePath, expectedHash, cancelled, copy));
            promise.finish();
        });
    // Install the callback only for routine saves. The synchronous caller consumes the result itself.
    if (background) {
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
            if (m_saveWatcher == watcher) {
                finishSave(watcher, true);
            }
        });
    }
    watcher->setFuture(future);
    if (background) {
        notifySaveState(SaveState::Saving);
    }
    return true;
}

bool Database::finishSave(QFutureWatcher<SaveResult>* watcher, bool followUp, QString* error)
{
    auto result = watcher->future().takeResult();
    const auto request = m_saveRequest;
    const auto copy = m_savingCopy;
    m_saveWatcher = nullptr;
    m_saveCancelled.reset();
    m_savingCopy = false;
    watcher->deleteLater();

    if (error) {
        *error = result.error;
    }
    if (result.backupFailed) {
        emit backupFailed(request.backupFilePath, result.backupError);
    }
    if (copy) {
        return result.state == SaveState::Saved;
    }

    if (result.state != SaveState::Saved) {
        if (!m_ignoreFileChangesUntilSaved) {
            m_fileWatcher->resume();
        }
        if (!m_modified) {
            markAsModified();
        }
        notifySaveState(result.state, result.error);
        if (result.state == SaveState::Conflict) {
            QMetaObject::invokeMethod(this, [this] {
                if (m_saveState == SaveState::Conflict) {
                    emit databaseFileChanged(true);
                }
            }, Qt::QueuedConnection);
        }
        return false;
    }

    m_committedRevision = m_queuedRevision;
    const auto oldPath = m_data.filePath;
    m_data.filePath = request.filePath;
    m_fileBlockHash = result.hash;
    m_ignoreFileChangesUntilSaved = false;
    m_fileWatcher->start(result.realPath, 30, 1, result.hash);
    m_fileWatcher->resume();

    if (m_committedRevision == m_dirtyRevision) {
        m_data.formatVersion = result.formatVersion;
        if (result.kdf) {
            m_data.kdf = std::move(result.kdf);
        }
        if (result.masterSeed) {
            m_data.masterSeed.reset(result.masterSeed.release());
        }
        if (result.transformedKey) {
            m_data.transformedDatabaseKey.reset(result.transformedKey.release());
        }
        if (result.challengeKey) {
            m_data.challengeResponseKey.reset(result.challengeKey.release());
        }
        if (!m_keyChangePending || m_committedRevision >= m_dirtyRevision) {
            m_keyChangePending = false;
        }
        markAsClean();
        if (!isSaving() && m_committedRevision == m_dirtyRevision) {
            notifySaveState(SaveState::Saved);
        }
    }
    if (followUp && !isSaving() && m_committedRevision < m_dirtyRevision) {
        startSave(request, true);
    }
    if (oldPath != request.filePath && m_data.filePath == request.filePath) {
        emit filePathChanged(oldPath, request.filePath);
    }
    return true;
}

void Database::notifySaveState(SaveState state, const QString& error)
{
    m_saveState = state;
    m_saveError = error;
    emit saveStateChanged(state, m_dirtyRevision - m_committedRevision, error);
}

Database::SaveResult Database::writeSnapshot(std::unique_ptr<const SaveSnapshot> data,
                                             const SaveRequest& request,
                                             const QString& sourcePath,
                                             const QByteArray& expectedHash,
                                             std::shared_ptr<std::atomic_bool> cancelled,
                                             bool copy)
{
    SaveResult result;
    const QFileInfo destination(request.filePath);
    const auto realPath = destination.exists() ? destination.canonicalFilePath() : destination.absoluteFilePath();
    const QFileInfo source(sourcePath);
    const bool sameVault = !sourcePath.isEmpty()
                           && (source.absoluteFilePath() == destination.absoluteFilePath()
                               || (destination.exists() && source.canonicalFilePath() == realPath));
    if (copy && sameVault) {
        result.error = tr("Choose a different file for the database copy.");
        return result;
    }

    const auto conflict = [&] {
        if (sameVault && !copy) {
            result.state = SaveState::Conflict;
            result.error = tr("Database file has unmerged changes.");
        } else {
            result.error = tr("The destination file changed while it was being saved.");
        }
        return false;
    };
    const auto readHash = [&](QByteArray& hash) {
        QFile file(realPath);
        if (!file.open(QIODevice::ReadOnly)) {
            result.error = tr("Unable to open file %1: %2").arg(realPath, file.errorString());
            return false;
        }
        const auto block = file.read(kFileBlockToHashSizeBytes);
        if (file.error() != QFile::NoError) {
            result.error = file.errorString();
            return false;
        }
        hash = QCryptographicHash::hash(block, QCryptographicHash::Sha256);
        return true;
    };

    const bool existed = destination.exists();
#ifdef Q_OS_WIN
    const bool wasHidden = destination.isHidden();
#endif
    const auto createTime = existed ? destination.birthTime() : QDateTime::currentDateTime();
    const auto modifiedTime = destination.lastModified();
    const auto size = destination.size();
    QByteArray originalHash;
    if (existed && !readHash(originalHash)) {
        return result;
    }
    if (sameVault && !expectedHash.isEmpty() && originalHash != expectedHash) {
        conflict();
        return result;
    }

    // Recheck after KDF, encryption and backup, just before touching the original file.
    const auto unchanged = [&] {
        const QFileInfo current(request.filePath);
        if (!existed) {
            return !current.exists() || conflict();
        }
        if (!current.exists() || current.canonicalFilePath() != realPath || current.size() != size
            || current.lastModified() != modifiedTime) {
            return conflict();
        }
        QByteArray hash;
        return readHash(hash) && (hash == originalHash || conflict());
    };
    const auto prepareCommit = [&] {
        if (!unchanged()) {
            return false;
        }
        if (existed && !request.backupFilePath.isEmpty()) {
            QString backupError;
            if (!backupDatabase(realPath, request.backupFilePath, backupError)) {
                result.backupFailed = true;
                result.backupError =
                    tr("Could not back up the database to %1: %2").arg(request.backupFilePath, backupError);
            }
        }
        return unchanged();
    };

    std::unique_ptr<Database> snapshot;
    const auto write = [&](QIODevice& device) {
        snapshot = data->materialize();
        data.reset();
        HashingStream stream(&device, QCryptographicHash::Sha256, kFileBlockToHashSizeBytes);
        if (!stream.open(QIODevice::WriteOnly) || !snapshot->writeDatabase(&stream, &result.error)) {
            if (result.error.isEmpty()) {
                result.error = device.errorString();
            }
            return false;
        }
        result.hash = stream.hashingResult(true);
        return true;
    };

    const auto isCancelled = [&] { return cancelled && cancelled->load(); };

    switch (request.action) {
    case Atomic: {
        // Serialize once (the KDF runs here), then replace the file. The replace is retried briefly because on
        // Windows another reader (antivirus, indexer, a sync client) can hold the file for a moment, which makes
        // the rename fail with "Access is denied". Only the already-encrypted bytes are rewritten on a retry.
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        if (!write(buffer)) {
            return result;
        }
        if (isCancelled()) {
            result.error = tr("Save cancelled.");
            return result;
        }
        if (!prepareCommit()) {
            return result;
        }
        constexpr int retryDelaysMs[] = {0, 50, 150, 400};
        bool committed = false;
        for (const int delayMs : retryDelaysMs) {
            if (delayMs > 0) {
                QThread::msleep(static_cast<unsigned long>(delayMs));
                // Never overwrite a change another program made while we waited.
                if (!unchanged()) {
                    return result;
                }
            }
            if (isCancelled()) {
                result.error = tr("Save cancelled.");
                return result;
            }
            QSaveFile file(realPath);
            if (!file.open(QIODevice::WriteOnly)) {
                result.error = file.errorString();
                return result;
            }
            if (!existed) {
                file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            }
            if (file.write(buffer.data()) != buffer.size()) {
                result.error = file.errorString();
                return result;
            }
            file.setFileTime(createTime, QFile::FileBirthTime);
            {
                const QMutexLocker replaceLock(&FileWatcher::fileReplaceMutex());
                committed = file.commit();
            }
            if (committed) {
                break;
            }
            result.error = file.errorString();
        }
        if (!committed) {
            return result;
        }
        result.error.clear();
        break;
    }
    case TempFile: {
        QTemporaryFile file;
        if (!file.open()) {
            result.error = file.errorString();
            return result;
        }
        if (!write(file) || !file.flush()) {
            if (result.error.isEmpty()) {
                result.error = file.errorString();
            }
            return result;
        }
        const auto permissions = existed ? QFile::permissions(realPath) : QFile::ReadOwner | QFile::WriteOwner;
        file.setFileTime(createTime, QFile::FileBirthTime);
        file.close();
        if (isCancelled()) {
            result.error = tr("Save cancelled.");
            return result;
        }
        if (!prepareCommit()) {
            return result;
        }
        if (isCancelled()) {
            result.error = tr("Save cancelled.");
            return result;
        }
        QMutexLocker replaceLock(&FileWatcher::fileReplaceMutex());
        if (existed && !QFile::remove(realPath)) {
            result.error = tr("Could not replace database file %1.").arg(realPath);
            return result;
        }
        // QFile::rename supports copying across filesystems.
        if (!file.QFile::rename(realPath)) {
            result.error = file.errorString();
            if (!existed || request.backupFilePath.isEmpty() || !restoreDatabase(realPath, request.backupFilePath)) {
                file.setAutoRemove(false);
                result.error += tr("\nTemporary database located at %1").arg(file.fileName());
            }
            return result;
        }
        file.setAutoRemove(false);
        QFile::setPermissions(realPath, permissions);
        break;
    }
    case DirectWrite: {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        if (!write(buffer)) {
            return result;
        }
        if (isCancelled()) {
            result.error = tr("Save cancelled.");
            return result;
        }
        if (!prepareCommit()) {
            return result;
        }
        if (isCancelled()) {
            result.error = tr("Save cancelled.");
            return result;
        }
        QFile file(realPath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            result.error = file.errorString();
            return result;
        }
        if (!existed) {
            file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        }
        if (file.write(buffer.data()) != buffer.size() || !file.flush()) {
            result.error = file.errorString();
            file.close();
            if (existed && !request.backupFilePath.isEmpty()) {
                restoreDatabase(realPath, request.backupFilePath);
            }
            return result;
        }
        file.close();
        break;
    }
    }

#ifdef Q_OS_WIN
    if (wasHidden) {
        const auto path = realPath.toStdWString();
        const auto attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES) {
            SetFileAttributesW(path.c_str(), attributes | FILE_ATTRIBUTE_HIDDEN);
        }
    }
#endif

    result.state = SaveState::Saved;
    result.realPath = realPath;
    if (!copy) {
        result.formatVersion = snapshot->formatVersion();
        result.kdf = snapshot->kdf();
        result.masterSeed.reset(snapshot->m_data.masterSeed.take());
        result.transformedKey.reset(snapshot->m_data.transformedDatabaseKey.take());
        result.challengeKey.reset(snapshot->m_data.challengeResponseKey.take());
    }
    return result;
}

bool Database::writeDatabase(QIODevice* device, QString* error)
{
    Q_ASSERT(m_data.key);
    Q_ASSERT(m_data.transformedDatabaseKey);

    auto oldKey = m_data.key->isEmpty() ? m_data.transformedDatabaseKey->rawKey() : QByteArray();
    const auto wipeOldKey = qScopeGuard([&] { oldKey.fill(0); });

    KeePass2Writer writer;
    if (!writer.writeDatabase(device, this)) {
        *error = writer.errorString();
        return false;
    }

    auto newKey = m_data.transformedDatabaseKey->rawKey();
    const auto wipeNewKey = qScopeGuard([&] { newKey.fill(0); });
    Q_ASSERT(!newKey.isEmpty());
    Q_ASSERT(newKey != oldKey);
    if (newKey.isEmpty() || newKey == oldKey) {
        if (error) {
            *error = tr("Key not transformed. This is a bug, please report it to the developers.");
        }
        return false;
    }

    return true;
}

bool Database::extract(QByteArray& xmlOutput, QString* error)
{
    KeePass2Writer writer;
    writer.extractDatabase(this, xmlOutput);
    if (writer.hasError()) {
        if (error) {
            *error = writer.errorString();
        }
        return false;
    }

    return true;
}

bool Database::import(const QString& xmlExportPath, QString* error)
{
    KdbxXmlReader reader(KeePass2::FILE_VERSION_4);
    QFile file(xmlExportPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    reader.readDatabase(&file, this);

    if (reader.hasError()) {
        if (error) {
            *error = reader.errorString();
        }
        return false;
    }

    return true;
}

/**
 * Release all stored group, entry, and meta data of this database.
 *
 * Call this method to ensure all data is cleared even if valid
 * pointers to this Database object are still being held.
 *
 * A previously reparented root group will not be freed.
 */

void Database::discardPendingSave()
{
    if (m_saveCancelled) {
        m_saveCancelled->store(true);
    }
}

bool Database::keySavePending() const
{
    return m_keyChangePending;
}

void Database::releaseData()
{
    releaseData(false);
}

void Database::releaseData(bool destroying)
{
    if (auto* watcher = m_saveWatcher) {
        if (destroying) {
            // Never spin an event loop or publish save results from the destructor: block until the
            // snapshot write finishes, then drop the result.
            watcher->waitForFinished();
            m_saveWatcher = nullptr;
            m_saveCancelled.reset();
            delete watcher;
        } else {
            // Explicit release: report the outcome (including errors) of the save still in flight.
            waitForWatcher(watcher);
            if (m_saveWatcher == watcher) {
                finishSave(watcher, false);
            }
        }
    }

    if (m_modified) {
        emit databaseDiscarded();
    }

    setEmitModified(false);
    m_modified = false;
    m_hasNonDataChange = false;
    m_committedRevision = m_queuedRevision = m_dirtyRevision;
    m_saveState = SaveState::Saved;
    m_saveError.clear();

    s_uuidMap.remove(m_uuid);
    m_uuid = QUuid();

    m_data.clear();
    m_metadata->clear();

    // Reset and delete the root group
    auto oldGroup = setRootGroup(new Group());
    delete oldGroup;

    m_fileWatcher->stop();

    m_deletedObjects.clear();
    m_commonUsernames.clear();
    m_tagList.clear();
    m_notifiedTagList.clear();
    m_customAttributeKeys.clear();

    m_fileBlockHash.clear();
    m_ignoreFileChangesUntilSaved = false;
}

/**
 * Atomically replace the backup and verify it against the bytes read from the vault.
 * Non-existing parent directories will be created automatically.
 *
 * @param filePath Path to the file to backup
 * @param destinationFilePath Path to the backup destination file
 * @return true on success
 */
bool Database::backupDatabase(const QString& filePath, const QString& destinationFilePath, QString& error)
{
    const QFileInfo destination(destinationFilePath);
    if (destination == QFileInfo(filePath)) {
        error = tr("The backup destination is the database itself.");
        return false;
    }
    if (!QDir().mkpath(destination.absolutePath())) {
        error = tr("Could not create the backup directory.");
        return false;
    }

    QFile original(filePath);
    QSaveFile backup(destinationFilePath);
    if (!original.open(QIODevice::ReadOnly)) {
        error = original.errorString();
        return false;
    }
    if (!backup.open(QIODevice::WriteOnly)) {
        error = backup.errorString();
        return false;
    }
    // Best effort only: some filesystems (network shares, FAT) reject chmod.
    backup.setPermissions(original.permissions());

    QCryptographicHash digest(QCryptographicHash::Sha256);
    while (!original.atEnd()) {
        const auto block = original.read(64 * 1024);
        if (block.isEmpty()) {
            error = original.errorString();
            return false;
        }
        if (backup.write(block) != block.size()) {
            error = backup.errorString();
            return false;
        }
        digest.addData(block);
    }
    if (!backup.commit()) {
        error = backup.errorString();
        return false;
    }

    QFile verified(destinationFilePath);
    QCryptographicHash backupDigest(QCryptographicHash::Sha256);
    if (!verified.open(QIODevice::ReadOnly) || !backupDigest.addData(&verified)
        || backupDigest.result() != digest.result()) {
        error = tr("Backup verification failed.");
        return false;
    }
    return true;
}

/**
 * Restores the database file from the backup file with
 * name <filename>.old.<extension> to filePath. This will
 * overwrite the existing file!
 *
 * @param filePath Path to the file to restore
 * @return true on success
 */
bool Database::restoreDatabase(const QString& filePath, const QString& fromBackupFilePath)
{
    QString error;
    return backupDatabase(fromBackupFilePath, filePath, error);
}

/**
 * Returns true if the database key exists, has subkeys, and the
 * root group exists
 *
 * @return true if database has been fully initialized
 */
bool Database::isInitialized() const
{
    return m_data.key && !m_data.key->isEmpty() && m_data.kdf && m_rootGroup;
}

Group* Database::rootGroup()
{
    return m_rootGroup;
}

const Group* Database::rootGroup() const
{
    return m_rootGroup;
}

/* Set the root group of the database and return
 * the old root group. It is the responsibility
 * of the calling function to dispose of the old
 * root group.
 */
Group* Database::setRootGroup(Group* group)
{
    Q_ASSERT(group);

    if (isInitialized() && isModified()) {
        emit databaseDiscarded();
    }

    auto oldRoot = m_rootGroup;
    m_rootGroup = group;
    invalidateMetadataCaches();
    m_rootGroup->setParent(this);

    // Initialize the root group if not done already
    if (m_rootGroup->uuid().isNull()) {
        m_rootGroup->setUuid(QUuid::createUuid());
        m_rootGroup->setName(tr("Passwords", "Root group name"));
    }

    if (isSaving()) {
        markAsModified();
    }
    return oldRoot;
}

Metadata* Database::metadata()
{
    return m_metadata;
}

const Metadata* Database::metadata() const
{
    return m_metadata;
}

/**
 * Returns the original file path that was provided for
 * this database. This path may not exist, may contain
 * unresolved symlinks, or have malformed slashes.
 *
 * @return original file path
 */
QString Database::filePath() const
{
    return m_data.filePath;
}

/**
 * Returns the canonical file path of this databases'
 * set file path. This returns an empty string if the
 * file does not exist or cannot be resolved.
 *
 * @return canonical file path
 */
QString Database::canonicalFilePath() const
{
    QFileInfo fileInfo(m_data.filePath);
    return fileInfo.canonicalFilePath();
}

void Database::setFilePath(const QString& filePath)
{
    if (filePath != m_data.filePath) {
        waitForPendingSaves();
        QString oldPath = m_data.filePath;
        m_data.filePath = filePath;
        // Don't watch for changes until the next open or save operation
        m_fileWatcher->stop();
        m_fileBlockHash.clear();
        m_ignoreFileChangesUntilSaved = false;
        emit filePathChanged(oldPath, filePath);
    }
}

const QByteArray& Database::fileBlockHash() const
{
    return m_fileBlockHash;
}

void Database::setIgnoreFileChangesUntilSaved(bool ignore)
{
    if (m_ignoreFileChangesUntilSaved != ignore) {
        m_ignoreFileChangesUntilSaved = ignore;
        if (ignore) {
            m_fileWatcher->pause();
        } else {
            m_fileWatcher->resume();
        }
    }
}

bool Database::ignoreFileChangesUntilSaved() const
{
    return m_ignoreFileChangesUntilSaved;
}

QList<DeletedObject> Database::deletedObjects()
{
    return m_deletedObjects;
}

const QList<DeletedObject>& Database::deletedObjects() const
{
    return m_deletedObjects;
}

bool Database::containsDeletedObject(const QUuid& uuid) const
{
    return std::any_of(m_deletedObjects.cbegin(),
                       m_deletedObjects.cend(),
                       [&uuid](const DeletedObject& object) -> bool { return object.uuid == uuid; });
}

bool Database::containsDeletedObject(const DeletedObject& object) const
{
    return containsDeletedObject(object.uuid);
}

void Database::setDeletedObjects(const QList<DeletedObject>& delObjs)
{
    if (m_deletedObjects == delObjs) {
        return;
    }
    m_deletedObjects = delObjs;
    if (modifiedSignalEnabled()) {
        markAsModified();
    }
}

void Database::addDeletedObject(const DeletedObject& delObj)
{
    Q_ASSERT(delObj.deletionTime.timeSpec() == Qt::UTC);
    m_deletedObjects.append(delObj);
    if (modifiedSignalEnabled()) {
        markAsModified();
    }
}

void Database::addDeletedObject(const QUuid& uuid)
{
    DeletedObject delObj;
    delObj.deletionTime = Clock::currentDateTimeUtc();
    delObj.uuid = uuid;

    addDeletedObject(delObj);
}

const QStringList& Database::commonUsernames() const
{
    if (m_commonUsernamesDirty) {
        rebuildCommonUsernames(10);
    }
    return m_commonUsernames;
}

const QStringList& Database::customAttributeKeys() const
{
    if (m_customAttributeKeysDirty) {
        rebuildCustomAttributeKeys();
    }
    return m_customAttributeKeys;
}

const QStringList& Database::tagList() const
{
    if (m_tagListDirty) {
        rebuildTagList();
    }
    return m_tagList;
}

void Database::updateCommonUsernames(int topN)
{
    rebuildCommonUsernames(topN);
}

void Database::rebuildCommonUsernames(int topN) const
{
    m_commonUsernames = m_rootGroup ? rootGroup()->usernamesRecursive(topN) : QStringList{};
    m_commonUsernamesDirty = false;
}

void Database::updateCustomAttributeKeys()
{
    rebuildCustomAttributeKeys();
}

void Database::rebuildCustomAttributeKeys() const
{
    m_customAttributeKeysDirty = false;
    m_customAttributeKeys.clear();
    if (!m_rootGroup) {
        return;
    }

    // Search groups recursively looking for custom attribute keys
    // Use a set to prevent adding duplicates
    QSet<QString> customKeysSet;
    for (auto entry : m_rootGroup->entriesRecursive()) {
        if (!entry->isRecycled()) {
            for (auto key : entry->attributes()->customKeys()) {
                customKeysSet.insert(key);
            }
        }
    }

    m_customAttributeKeys = customKeysSet.values();

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(m_customAttributeKeys.begin(), m_customAttributeKeys.end(), collator);
}

void Database::updateTagList()
{
    rebuildTagList();
    m_notifiedTagList = m_tagList;
    emit tagListUpdated();
}

void Database::notifyTagListChanged()
{
    if (tagList() != m_notifiedTagList) {
        m_notifiedTagList = m_tagList;
        emit tagListUpdated();
    }
}

void Database::rebuildTagList() const
{
    m_tagListDirty = false;
    QSet<QString> tagSet;
    collectTags(rootGroup(), metadata()->recycleBin(), tagSet);

    m_tagList = tagSet.values();
    if (m_tagList.size() < 2) {
        return;
    }

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(m_tagList.begin(), m_tagList.end(), [&collator](const QString& left, const QString& right) {
        const auto order = collator.compare(left, right);
        return order == 0 ? left < right : order < 0;
    });
}

void Database::removeTag(const QString& tag)
{
    if (!m_rootGroup) {
        return;
    }

    for (auto entry : m_rootGroup->entriesRecursive()) {
        entry->removeTag(tag);
    }
}

const QUuid& Database::cipher() const
{
    return m_data.cipher;
}

Database::CompressionAlgorithm Database::compressionAlgorithm() const
{
    return m_data.compressionAlgorithm;
}

QByteArray Database::transformedDatabaseKey() const
{
    Q_ASSERT(m_data.transformedDatabaseKey);
    if (!m_data.transformedDatabaseKey) {
        return {};
    }
    return m_data.transformedDatabaseKey->rawKey();
}

QByteArray Database::challengeResponseKey() const
{
    Q_ASSERT(m_data.challengeResponseKey);
    if (!m_data.challengeResponseKey) {
        return {};
    }
    return m_data.challengeResponseKey->rawKey();
}

bool Database::challengeMasterSeed(const QByteArray& masterSeed)
{
    Q_ASSERT(m_data.key);
    Q_ASSERT(m_data.masterSeed);

    m_keyError.clear();
    if (m_data.key && m_data.masterSeed) {
        m_data.masterSeed->setRawKey(masterSeed);
        QByteArray response;
        bool ok = m_data.key->challenge(masterSeed, response, &m_keyError);
        if (ok && !response.isEmpty()) {
            m_data.challengeResponseKey->setRawKey(response);
        } else if (ok && response.isEmpty()) {
            // no CR key present, make sure buffer is empty
            m_data.challengeResponseKey.reset(new PasswordKey);
        }
        response.fill(0);
        return ok;
    }
    return false;
}

void Database::setCipher(const QUuid& cipher)
{
    Q_ASSERT(!cipher.isNull());

    if (m_data.cipher != cipher) {
        m_data.cipher = cipher;
        if (modifiedSignalEnabled()) {
            markAsModified();
        }
    }
}

void Database::setCompressionAlgorithm(Database::CompressionAlgorithm algo)
{
    Q_ASSERT(static_cast<quint32>(algo) <= CompressionAlgorithmMax);

    if (m_data.compressionAlgorithm != algo) {
        m_data.compressionAlgorithm = algo;
        if (modifiedSignalEnabled()) {
            markAsModified();
        }
    }
}

/**
 * Set and transform a new encryption key.
 *
 * @param key key to set and transform or nullptr to reset the key
 * @param updateChangedTime true to update database change time
 * @param updateTransformSalt true to update the transform salt
 * @param transformKey trigger the KDF after setting the key
 * @return true on success
 */
bool Database::setKey(const QSharedPointer<const CompositeKey>& key,
                      bool updateChangedTime,
                      bool updateTransformSalt,
                      bool transformKey)
{
    m_keyError.clear();

    if (!key) {
        if (isSaving()) {
            markAsModified();
        }
        m_data.resetKeys();
        return true;
    }

    if (updateTransformSalt) {
        m_data.kdf->randomizeSeed();
        Q_ASSERT(!m_data.kdf->seed().isEmpty());
    }

    QByteArray oldTransformedDatabaseKey;
    const auto clearOldKey = qScopeGuard([&] { oldTransformedDatabaseKey.fill(0); });
    if (m_data.key && !m_data.key->isEmpty()) {
        oldTransformedDatabaseKey = m_data.transformedDatabaseKey->rawKey();
    }

    QByteArray transformedDatabaseKey;
    const auto clearKey = qScopeGuard([&] { transformedDatabaseKey.fill(0); });

    if (!transformKey) {
        transformedDatabaseKey = QByteArray(oldTransformedDatabaseKey.constData(), oldTransformedDatabaseKey.size());
    } else if (!key->transform(*m_data.kdf, transformedDatabaseKey, &m_keyError)) {
        return false;
    }

    m_data.key = key;
    if (!transformedDatabaseKey.isEmpty()) {
        m_data.transformedDatabaseKey->setRawKey(transformedDatabaseKey);
    }
    if (updateChangedTime) {
        m_metadata->setDatabaseKeyChanged(Clock::currentDateTimeUtc());
    }

    auto currentKey = m_data.transformedDatabaseKey->rawKey();
    const bool keyChanged = oldTransformedDatabaseKey != currentKey;
    currentKey.fill(0);
    if (keyChanged) {
        m_keyChangePending = true;
        markAsModified();
    }

    return true;
}

QString Database::keyError()
{
    return m_keyError;
}

QVariantMap& Database::publicCustomData()
{
    return m_data.publicCustomData;
}

const QVariantMap& Database::publicCustomData() const
{
    return m_data.publicCustomData;
}

void Database::setPublicCustomData(const QVariantMap& customData)
{
    if (m_data.publicCustomData != customData) {
        m_data.publicCustomData = customData;
        if (modifiedSignalEnabled()) {
            markAsModified();
        }
    }
}

void Database::createRecycleBin()
{
    auto recycleBin = new Group();
    recycleBin->setUuid(QUuid::createUuid());
    recycleBin->setParent(rootGroup());
    recycleBin->setName(tr("Recycle Bin"));
    recycleBin->setIcon(Group::RecycleBinIconNumber);
    recycleBin->setSearchingEnabled(Group::Disable);
    recycleBin->setAutoTypeEnabled(Group::Disable);

    m_metadata->setRecycleBin(recycleBin);
}

void Database::recycleEntry(Entry* entry)
{
    if (m_metadata->recycleBinEnabled()) {
        if (!m_metadata->recycleBin()) {
            createRecycleBin();
        }
        entry->setGroup(metadata()->recycleBin());
    } else {
        delete entry;
    }
}

void Database::recycleGroup(Group* group)
{
    if (m_metadata->recycleBinEnabled()) {
        if (!m_metadata->recycleBin()) {
            createRecycleBin();
        }
        group->setParent(metadata()->recycleBin());
    } else {
        delete group;
    }
}

void Database::emptyRecycleBin()
{
    if (m_metadata->recycleBinEnabled() && m_metadata->recycleBin()) {
        // destroying direct entries of the recycle bin
        QList<Entry*> subEntries = m_metadata->recycleBin()->entries();
        for (Entry* entry : subEntries) {
            delete entry;
        }
        // destroying direct subgroups of the recycle bin
        QList<Group*> subGroups = m_metadata->recycleBin()->children();
        for (Group* group : subGroups) {
            delete group;
        }
    }
}

bool Database::isModified() const
{
    return m_modified;
}

bool Database::hasNonDataChanges() const
{
    return m_hasNonDataChange;
}

void Database::invalidateMetadataCaches()
{
    m_commonUsernamesDirty = true;
    m_customAttributeKeysDirty = true;
    m_tagListDirty = true;
}

void Database::markAsModified()
{
    invalidateMetadataCaches();
    ++m_dirtyRevision;
    m_modified = true;
    if (modifiedSignalEnabled() && !m_modifiedTimer.isActive()) {
        // Small time delay prevents numerous consecutive saves due to repeated signals
        startModifiedTimer();
    }
}

void Database::markAsClean()
{
    if (isSaving()) {
        return;
    }
    bool emitSignal = m_modified;
    m_committedRevision = m_dirtyRevision;
    m_modified = false;
    stopModifiedTimer();
    m_hasNonDataChange = false;
    if (emitSignal) {
        emit databaseSaved();
    }
}

void Database::markNonDataChange()
{
    ++m_dirtyRevision;
    m_hasNonDataChange = true;
    emit databaseNonDataChanged();
}

/**
 * @param uuid UUID of the database
 * @return pointer to the database or nullptr if no such database exists
 */
Database* Database::databaseByUuid(const QUuid& uuid)
{
    return s_uuidMap.value(uuid, nullptr);
}

QSharedPointer<const CompositeKey> Database::key() const
{
    return m_data.key;
}

QSharedPointer<Kdf> Database::kdf() const
{
    return m_data.kdf;
}

void Database::setKdf(QSharedPointer<Kdf> kdf)
{
    if (isSaving()) {
        markAsModified();
    }
    m_data.kdf = std::move(kdf);
    // Preserve the KDBX version from the file header when loading (see #13974).
    setFormatVersion(KeePass2Writer::kdbxVersionRequired(this, false, m_data.kdf.isNull()));
}

bool Database::changeKdf(const QSharedPointer<Kdf>& kdf)
{
    m_keyError.clear();
    kdf->randomizeSeed();
    QByteArray transformedDatabaseKey;
    if (!m_data.key) {
        m_data.key = QSharedPointer<CompositeKey>::create();
    }
    if (!m_data.key->transform(*kdf, transformedDatabaseKey, &m_keyError)) {
        return false;
    }

    setKdf(kdf);
    // Recalculate format version for intentional KDF change (e.g. KDBX 3 downgrade).
    setFormatVersion(KeePass2Writer::kdbxVersionRequired(this, true));
    m_data.transformedDatabaseKey->setRawKey(transformedDatabaseKey);
    m_keyChangePending = true;
    markAsModified();

    return true;
}

// Prevent warning about QTimer not allowed to be started/stopped from other thread
void Database::startModifiedTimer()
{
    QMetaObject::invokeMethod(&m_modifiedTimer, "start", Q_ARG(int, 150));
}

// Prevent warning about QTimer not allowed to be started/stopped from other thread
void Database::stopModifiedTimer()
{
    QMetaObject::invokeMethod(&m_modifiedTimer, "stop");
}

QUuid Database::publicUuid()
{
    // This feature requires KDBX4
    if (m_data.formatVersion < KeePass2::FILE_VERSION_4) {
        // Return the file path hash as a UUID for KDBX3
        QCryptographicHash hasher(QCryptographicHash::Sha256);
        hasher.addData(filePath().toUtf8());
        return QUuid::fromRfc4122(hasher.result().left(16));
    }

    if (!publicCustomData().contains("KPXC_PUBLIC_UUID")) {
        publicCustomData().insert("KPXC_PUBLIC_UUID", QUuid::createUuid().toRfc4122());
        markAsModified();
    }

    return QUuid::fromRfc4122(publicCustomData()["KPXC_PUBLIC_UUID"].toByteArray());
}

QString Database::publicName()
{
    return publicCustomData().value("KPXC_PUBLIC_NAME").toString();
}

void Database::setPublicName(const QString& name)
{
    if (name.isEmpty()) {
        publicCustomData().remove("KPXC_PUBLIC_NAME");
    } else {
        publicCustomData().insert("KPXC_PUBLIC_NAME", name);
    }
    markAsModified();
}

QString Database::publicColor()
{
    return publicCustomData().value("KPXC_PUBLIC_COLOR").toString();
}

void Database::setPublicColor(const QString& color)
{
    if (color.isEmpty()) {
        publicCustomData().remove("KPXC_PUBLIC_COLOR");
    } else {
        publicCustomData().insert("KPXC_PUBLIC_COLOR", color);
    }
    markAsModified();
}

int Database::publicIcon()
{
    if (publicCustomData().contains("KPXC_PUBLIC_ICON")) {
        return publicCustomData().value("KPXC_PUBLIC_ICON").toInt();
    }
    return -1;
}

void Database::setPublicIcon(int iconIndex)
{
    if (iconIndex < 0) {
        publicCustomData().remove("KPXC_PUBLIC_ICON");
    } else {
        publicCustomData().insert("KPXC_PUBLIC_ICON", iconIndex);
    }
    markAsModified();
}

void Database::markAsTemporaryDatabase()
{
    m_isTemporaryDatabase = true;
}

bool Database::isTemporaryDatabase()
{
    return m_isTemporaryDatabase;
}
