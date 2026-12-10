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

#include "TestQaflCompat.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QScopeGuard>
#include <QSemaphore>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

#include "config-keepassx-tests.h"
#include "core/Clock.h"
#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "format/KeePass2.h"
#include "format/KeePass2Reader.h"
#include "format/KeePass2Writer.h"
#include "keys/ChallengeResponseKey.h"
#include "keys/CompositeKey.h"
#include "keys/FileKey.h"
#include "keys/PasswordKey.h"
#include "mock/MockChallengeResponseKey.h"
#include "util/QaflBenchVault.h"
#include "util/TemporaryFile.h"

#include <atomic>

QTEST_GUILESS_MAIN(TestQaflCompat)

namespace
{
    // -------------------------------------------------------------------------
    // Deep-compare helper.
    //
    // On mismatch the returned string names the path of the first difference
    // (for example "root/General[1]/entry[0].attribute[Password]").
    // Protected attribute values and protected custom-data values are never
    // included in the message; only the key name is reported.
    // -------------------------------------------------------------------------

    bool isVolatileCustomDataKey(const QString& key)
    {
        // _LAST_MODIFIED is rewritten on every CustomData::set() and the
        // KPXC_RANDOM_SLUG entry is injected by the Qafl snapshot writer on
        // every save. Both are transport details, not persisted content.
        return key == CustomData::LastModified || key == CustomData::RandomSlug;
    }

    QString compareString(const QString& path, const QString& a, const QString& b, bool protectValue = false)
    {
        if (a == b) {
            return QString();
        }
        if (protectValue) {
            return QStringLiteral("%1 differs (value hidden)").arg(path);
        }
        return QStringLiteral("%1: '%2' != '%3'").arg(path, a, b);
    }

    QString compareBool(const QString& path, bool a, bool b)
    {
        return a == b ? QString()
                      : QStringLiteral("%1: %2 != %3")
                            .arg(path,
                                 a ? QStringLiteral("true") : QStringLiteral("false"),
                                 b ? QStringLiteral("true") : QStringLiteral("false"));
    }

    QString compareInt(const QString& path, long long a, long long b)
    {
        return a == b ? QString() : QStringLiteral("%1: %2 != %3").arg(path).arg(a).arg(b);
    }

    QString compareUuid(const QString& path, const QUuid& a, const QUuid& b)
    {
        return a == b ? QString()
                      : QStringLiteral("%1: %2 != %3")
                            .arg(path, a.toString(QUuid::WithoutBraces), b.toString(QUuid::WithoutBraces));
    }

    QString compareDateTime(const QString& path, const QDateTime& a, const QDateTime& b)
    {
        // KDBX stores datetimes with second precision (see
        // Clock::serialized); compare at that precision so the live
        // database and a reopened copy agree.
        const bool equal = (Clock::serialized(a) == Clock::serialized(b)) || (!a.isValid() && !b.isValid());
        return equal ? QString()
                     : QStringLiteral("%1: %2 != %3").arg(path, a.toString(Qt::ISODate), b.toString(Qt::ISODate));
    }

    QString compareTimeInfo(const QString& path, const TimeInfo& a, const TimeInfo& b)
    {
        if (auto diff = compareDateTime(path + ".creationTime", a.creationTime(), b.creationTime()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff =
                compareDateTime(path + ".lastModificationTime", a.lastModificationTime(), b.lastModificationTime());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(path + ".lastAccessTime", a.lastAccessTime(), b.lastAccessTime());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(path + ".expiryTime", a.expiryTime(), b.expiryTime()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".expires", a.expires(), b.expires()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".usageCount", a.usageCount(), b.usageCount()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(path + ".locationChanged", a.locationChanged(), b.locationChanged());
            !diff.isEmpty()) {
            return diff;
        }
        return QString();
    }

    // Set by testRichDatabaseEquivalence for the KDBX 3.1 row: when the
    // writer downgrades to 3.1 it silently drops group/entry custom data,
    // group tags, previous-parent links and exclude-from-reports flags
    // (see KdbxXmlWriter / KeePass2Writer::kdbxVersionRequired). The strict
    // compare below covers the KDBX 4.x rows; the 3.1 row compares the
    // surviving subset and asserts the dropped fields separately.
    bool g_relaxedForKdbx3 = false;

    QString compareCustomData(const QString& path, const CustomData* a, const CustomData* b)
    {
        if (g_relaxedForKdbx3) {
            // Group/entry custom data is not written below KDBX 4.0. Meta
            // custom data (path "metadata.customData") still round-trips
            // and is compared strictly.
            if (path != QStringLiteral("metadata.customData")) {
                return QString();
            }
        }
        if (!a || !b) {
            return compareBool(path, a != nullptr, b != nullptr);
        }

        const QList<QString> keysA = a->keys();
        const QList<QString> keysB = b->keys();
        for (const QString& key : keysA) {
            if (isVolatileCustomDataKey(key)) {
                continue;
            }
            if (!b->contains(key)) {
                return QStringLiteral("%1: key '%2' missing in second").arg(path, key);
            }
        }
        for (const QString& key : keysB) {
            if (isVolatileCustomDataKey(key)) {
                continue;
            }
            if (!a->contains(key)) {
                return QStringLiteral("%1: key '%2' missing in first").arg(path, key);
            }
        }
        for (const QString& key : keysA) {
            if (isVolatileCustomDataKey(key)) {
                continue;
            }
            const bool protectedValue = a->isProtected(key) || b->isProtected(key);
            if (auto diff = compareString(
                    QStringLiteral("%1[%2]").arg(path, key), a->value(key), b->value(key), protectedValue);
                !diff.isEmpty()) {
                return diff;
            }
        }
        return QString();
    }

    QString compareEntry(const QString& path, const Entry* a, const Entry* b);

    QString compareGroup(const QString& path, const Group* a, const Group* b)
    {
        if (!a || !b) {
            return compareBool(path, a != nullptr, b != nullptr);
        }
        if (auto diff = compareUuid(path + ".uuid", a->uuid(), b->uuid()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".name", a->name(), b->name()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".notes", a->notes(), b->notes()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".iconNumber", a->iconNumber(), b->iconNumber()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareUuid(path + ".iconUuid", a->iconUuid(), b->iconUuid()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareTimeInfo(path + ".timeInfo", a->timeInfo(), b->timeInfo()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".isExpanded", a->isExpanded(), b->isExpanded()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(
                path + ".defaultAutoTypeSequence", a->defaultAutoTypeSequence(), b->defaultAutoTypeSequence());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".autoTypeEnabled", a->autoTypeEnabled(), b->autoTypeEnabled());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".searchingEnabled", a->searchingEnabled(), b->searchingEnabled());
            !diff.isEmpty()) {
            return diff;
        }
        if (!g_relaxedForKdbx3) {
            // Group tags and previous-parent links are KDBX 4.1 features;
            // on the deliberate KDBX 3.1 row they are asserted separately.
            if (auto diff = compareString(path + ".tags", a->tags(), b->tags()); !diff.isEmpty()) {
                return diff;
            }
            if (auto diff = compareUuid(
                    path + ".previousParentGroup", a->previousParentGroupUuid(), b->previousParentGroupUuid());
                !diff.isEmpty()) {
                return diff;
            }
        }
        if (auto diff = compareCustomData(path + ".customData", a->customData(), b->customData()); !diff.isEmpty()) {
            return diff;
        }

        const QList<Entry*> entriesA = a->entries();
        const QList<Entry*>& entriesB = b->entries();
        if (entriesA.size() != entriesB.size()) {
            return QStringLiteral("%1.entries.size: %2 != %3").arg(path).arg(entriesA.size()).arg(entriesB.size());
        }
        for (int i = 0; i < entriesA.size(); ++i) {
            if (auto diff =
                    compareEntry(QStringLiteral("%1/entry[%2]").arg(path).arg(i), entriesA.at(i), entriesB.at(i));
                !diff.isEmpty()) {
                return diff;
            }
        }

        const QList<Group*>& childrenA = a->children();
        const QList<Group*>& childrenB = b->children();
        if (childrenA.size() != childrenB.size()) {
            return QStringLiteral("%1.children.size: %2 != %3").arg(path).arg(childrenA.size()).arg(childrenB.size());
        }
        for (int i = 0; i < childrenA.size(); ++i) {
            if (auto diff = compareGroup(QStringLiteral("%1/%2[%3]").arg(path, childrenA.at(i)->name()).arg(i),
                                         childrenA.at(i),
                                         childrenB.at(i));
                !diff.isEmpty()) {
                return diff;
            }
        }
        return QString();
    }

    QString compareEntry(const QString& path, const Entry* a, const Entry* b)
    {
        if (!a || !b) {
            return compareBool(path, a != nullptr, b != nullptr);
        }
        if (auto diff = compareUuid(path + ".uuid", a->uuid(), b->uuid()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".iconNumber", a->iconNumber(), b->iconNumber()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareUuid(path + ".iconUuid", a->iconUuid(), b->iconUuid()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".foregroundColor", a->foregroundColor(), b->foregroundColor());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".backgroundColor", a->backgroundColor(), b->backgroundColor());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".overrideUrl", a->overrideUrl(), b->overrideUrl()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".tags", a->tags(), b->tags()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareTimeInfo(path + ".timeInfo", a->timeInfo(), b->timeInfo()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".autoTypeEnabled", a->autoTypeEnabled(), b->autoTypeEnabled());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".autoTypeObfuscation", a->autoTypeObfuscation(), b->autoTypeObfuscation());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(
                path + ".defaultAutoTypeSequence", a->defaultAutoTypeSequence(), b->defaultAutoTypeSequence());
            !diff.isEmpty()) {
            return diff;
        }
        if (!g_relaxedForKdbx3) {
            // excludeFromReports and previous-parent links are KDBX 4.1
            // features; on the deliberate KDBX 3.1 row they are asserted
            // separately below.
            if (auto diff = compareBool(path + ".excludeFromReports", a->excludeFromReports(), b->excludeFromReports());
                !diff.isEmpty()) {
                return diff;
            }
            if (auto diff = compareUuid(
                    path + ".previousParentGroup", a->previousParentGroupUuid(), b->previousParentGroupUuid());
                !diff.isEmpty()) {
                return diff;
            }
        }
        if (auto diff = compareCustomData(path + ".customData", a->customData(), b->customData()); !diff.isEmpty()) {
            return diff;
        }

        const auto effectiveProtected = [](const Entry* entry, const QString& key) {
            if (entry->attributes()->isProtected(key)) {
                return true;
            }
            // The XML writer also protects a default attribute when the
            // matching MemoryProtection flag is set (KdbxXmlWriter), and
            // the reader then marks it protected. Compare the effective
            // on-disk protection so a live database whose flag lives only
            // in Metadata matches its reopened copy. History items have
            // no group, so resolve through their history owner.
            const Entry* owner = entry->historyOwner() ? entry->historyOwner() : entry;
            const Metadata* meta =
                owner->group() && owner->group()->database() ? owner->group()->database()->metadata() : nullptr;
            if (!meta) {
                return false;
            }
            if (key == EntryAttributes::TitleKey) {
                return meta->protectTitle();
            }
            if (key == EntryAttributes::UserNameKey) {
                return meta->protectUsername();
            }
            if (key == EntryAttributes::PasswordKey) {
                return meta->protectPassword();
            }
            if (key == EntryAttributes::URLKey) {
                return meta->protectUrl();
            }
            if (key == EntryAttributes::NotesKey) {
                return meta->protectNotes();
            }
            return false;
        };

        const EntryAttributes* attributesA = a->attributes();
        const EntryAttributes* attributesB = b->attributes();
        const QList<QString> keysA = attributesA->keys();
        const QList<QString> keysB = attributesB->keys();
        if (keysA.size() != keysB.size()) {
            return QStringLiteral("%1.attributes.size: %2 != %3").arg(path).arg(keysA.size()).arg(keysB.size());
        }
        for (const QString& key : keysA) {
            if (!attributesB->contains(key)) {
                return QStringLiteral("%1.attribute[%2]: missing in second").arg(path, key);
            }
            const bool protectedValue = effectiveProtected(a, key) || effectiveProtected(b, key);
            if (effectiveProtected(a, key) != effectiveProtected(b, key)) {
                return QStringLiteral("%1.attribute[%2].protected differs").arg(path, key);
            }
            if (auto diff = compareString(QStringLiteral("%1.attribute[%2]").arg(path, key),
                                          attributesA->value(key),
                                          attributesB->value(key),
                                          protectedValue);
                !diff.isEmpty()) {
                return diff;
            }
        }

        const EntryAttachments* attachmentsA = a->attachments();
        const EntryAttachments* attachmentsB = b->attachments();
        const QStringList attachmentKeysA = attachmentsA->keys();
        const QStringList attachmentKeysB = attachmentsB->keys();
        if (attachmentKeysA.size() != attachmentKeysB.size()) {
            return QStringLiteral("%1.attachments.size: %2 != %3")
                .arg(path)
                .arg(attachmentKeysA.size())
                .arg(attachmentKeysB.size());
        }
        for (const QString& key : attachmentKeysA) {
            if (!attachmentsB->hasKey(key)) {
                return QStringLiteral("%1.attachment[%2]: missing in second").arg(path, key);
            }
            if (attachmentsA->value(key) != attachmentsB->value(key)) {
                return QStringLiteral("%1.attachment[%2] differs (bytes hidden)").arg(path, key);
            }
        }

        const AutoTypeAssociations* associationsA = a->autoTypeAssociations();
        const AutoTypeAssociations* associationsB = b->autoTypeAssociations();
        if (associationsA->size() != associationsB->size()) {
            return QStringLiteral("%1.autoTypeAssociations.size: %2 != %3")
                .arg(path)
                .arg(associationsA->size())
                .arg(associationsB->size());
        }
        for (int i = 0; i < associationsA->size(); ++i) {
            const auto assocA = associationsA->get(i);
            const auto assocB = associationsB->get(i);
            const QString assocPath = QStringLiteral("%1.autoTypeAssociation[%2]").arg(path).arg(i);
            if (auto diff = compareString(assocPath + ".window", assocA.window, assocB.window); !diff.isEmpty()) {
                return diff;
            }
            if (auto diff = compareString(assocPath + ".sequence", assocA.sequence, assocB.sequence); !diff.isEmpty()) {
                return diff;
            }
        }

        const QList<Entry*>& historyA = a->historyItems();
        const QList<Entry*>& historyB = b->historyItems();
        if (historyA.size() != historyB.size()) {
            return QStringLiteral("%1.history.size: %2 != %3").arg(path).arg(historyA.size()).arg(historyB.size());
        }
        for (int i = 0; i < historyA.size(); ++i) {
            if (auto diff =
                    compareEntry(QStringLiteral("%1/history[%2]").arg(path).arg(i), historyA.at(i), historyB.at(i));
                !diff.isEmpty()) {
                return diff;
            }
        }
        return QString();
    }

    QString compareMetadata(const QString& path, const Metadata* a, const Metadata* b)
    {
        if (!a || !b) {
            return compareBool(path, a != nullptr, b != nullptr);
        }
        if (auto diff = compareString(path + ".name", a->name(), b->name()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".description", a->description(), b->description()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".defaultUserName", a->defaultUserName(), b->defaultUserName());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff =
                compareInt(path + ".maintenanceHistoryDays", a->maintenanceHistoryDays(), b->maintenanceHistoryDays());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".historyMaxItems", a->historyMaxItems(), b->historyMaxItems());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareInt(path + ".historyMaxSize", a->historyMaxSize(), b->historyMaxSize());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff =
                compareInt(path + ".databaseKeyChangeRec", a->databaseKeyChangeRec(), b->databaseKeyChangeRec());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff =
                compareInt(path + ".databaseKeyChangeForce", a->databaseKeyChangeForce(), b->databaseKeyChangeForce());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".protectTitle", a->protectTitle(), b->protectTitle()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".protectUsername", a->protectUsername(), b->protectUsername());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".protectPassword", a->protectPassword(), b->protectPassword());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".protectUrl", a->protectUrl(), b->protectUrl()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".protectNotes", a->protectNotes(), b->protectNotes()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareBool(path + ".recycleBinEnabled", a->recycleBinEnabled(), b->recycleBinEnabled());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareString(path + ".color", a->color(), b->color()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(path + ".nameChanged", a->nameChanged(), b->nameChanged()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(path + ".descriptionChanged", a->descriptionChanged(), b->descriptionChanged());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(
                path + ".defaultUserNameChanged", a->defaultUserNameChanged(), b->defaultUserNameChanged());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(path + ".recycleBinChanged", a->recycleBinChanged(), b->recycleBinChanged());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(
                path + ".entryTemplatesGroupChanged", a->entryTemplatesGroupChanged(), b->entryTemplatesGroupChanged());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareDateTime(path + ".databaseKeyChanged", a->databaseKeyChanged(), b->databaseKeyChanged());
            !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareCustomData(path + ".customData", a->customData(), b->customData()); !diff.isEmpty()) {
            return diff;
        }

        const QList<QUuid> iconsA = a->customIconsOrder();
        const QList<QUuid> iconsB = b->customIconsOrder();
        if (iconsA.size() != iconsB.size()) {
            return QStringLiteral("%1.customIcons.size: %2 != %3").arg(path).arg(iconsA.size()).arg(iconsB.size());
        }
        for (int i = 0; i < iconsA.size(); ++i) {
            if (iconsA.at(i) != iconsB.at(i)) {
                return QStringLiteral("%1.customIcons[%2]: %3 != %4")
                    .arg(path)
                    .arg(i)
                    .arg(iconsA.at(i).toString(QUuid::WithoutBraces), iconsB.at(i).toString(QUuid::WithoutBraces));
            }
            if (a->customIcon(iconsA.at(i)).data != b->customIcon(iconsB.at(i)).data) {
                return QStringLiteral("%1.customIcons[%2].data differs").arg(path).arg(i);
            }
        }
        return QString();
    }

    QString compareDatabases(const Database* a, const Database* b)
    {
        if (a == b) {
            return QString();
        }
        if (!a || !b) {
            return QStringLiteral("database: one side is null");
        }
        if (auto diff = compareMetadata("metadata", a->metadata(), b->metadata()); !diff.isEmpty()) {
            return diff;
        }
        if (auto diff = compareGroup("root", a->rootGroup(), b->rootGroup()); !diff.isEmpty()) {
            return diff;
        }

        const QList<DeletedObject>& deletedA = a->deletedObjects();
        const QList<DeletedObject>& deletedB = b->deletedObjects();
        if (deletedA.size() != deletedB.size()) {
            return QStringLiteral("deletedObjects.size: %1 != %2").arg(deletedA.size()).arg(deletedB.size());
        }
        QHash<QString, QDateTime> deletedBByUuid;
        for (const auto& object : deletedB) {
            deletedBByUuid.insert(object.uuid.toString(QUuid::WithoutBraces), object.deletionTime);
        }
        for (const auto& object : deletedA) {
            const QString key = object.uuid.toString(QUuid::WithoutBraces);
            if (!deletedBByUuid.contains(key)) {
                return QStringLiteral("deletedObjects: %1 missing in second").arg(key.toUpper());
            }
            if (object.deletionTime != deletedBByUuid.value(key)) {
                return QStringLiteral("deletedObjects[%1].deletionTime: %2 != %3")
                    .arg(key.toUpper(),
                         object.deletionTime.toString(Qt::ISODate),
                         deletedBByUuid.value(key).toString(Qt::ISODate));
            }
        }
        return QString();
    }

    // -------------------------------------------------------------------------
    // Helpers shared by the tests.
    // -------------------------------------------------------------------------

    QSharedPointer<Kdf> fastKdfFor(const QUuid& kdfUuid)
    {
        auto kdf = KeePass2::uuidToKdf(kdfUuid);
        if (!kdf) {
            return QSharedPointer<Kdf>();
        }
        if (kdfUuid == KeePass2::KDF_ARGON2D || kdfUuid == KeePass2::KDF_ARGON2ID) {
            auto argon2 = kdf.staticCast<Argon2Kdf>();
            argon2->setRounds(1);
            argon2->setMemory(1024);
            argon2->setParallelism(1);
        } else {
            kdf->setRounds(1);
        }
        return kdf;
    }

    QSharedPointer<CompositeKey> passwordKey(const QString& password)
    {
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(password));
        return key;
    }

    QSharedPointer<CompositeKey> fileKeyComposite(const QString& keyFilePath, const QString& password = {})
    {
        auto key = QSharedPointer<CompositeKey>::create();
        if (!password.isEmpty()) {
            key->addKey(QSharedPointer<PasswordKey>::create(password));
        }
        auto fileKey = QSharedPointer<FileKey>::create();
        QString error;
        if (!fileKey->load(keyFilePath, &error)) {
            return QSharedPointer<CompositeKey>();
        }
        key->addKey(fileKey);
        return key;
    }

    struct GatedChallengeResponseKey : ChallengeResponseKey
    {
        struct Gate
        {
            std::atomic_bool armed{false};
            QSemaphore entered;
            QSemaphore resume;
        };

        explicit GatedChallengeResponseKey(QSharedPointer<Gate> gate)
            : m_gate(std::move(gate))
        {
        }

        QSharedPointer<ChallengeResponseKey> clone() const override
        {
            return QSharedPointer<GatedChallengeResponseKey>::create(m_gate);
        }

        bool challenge(const QByteArray& seed) override
        {
            if (m_gate->armed.exchange(false)) {
                m_gate->entered.release();
                if (!m_gate->resume.tryAcquire(1, 10000)) {
                    setError(QStringLiteral("Timed out waiting for the test to release the snapshot"));
                    return false;
                }
            }
            m_response = seed;
            return true;
        }

        QByteArray rawKey() const override
        {
            return m_response;
        }

    private:
        const QSharedPointer<Gate> m_gate;
        QByteArray m_response;
    };

    QUuid fixedUuid(const QString& name)
    {
        return QUuid::createUuidV5(QUuid(QStringLiteral("{6ba7b811-9dad-11d1-80b4-00c04fd430c8}")), name.toUtf8());
    }

    QDateTime fixedTime(int year, int month, int day, int hour = 12, int minute = 30, int second = 15)
    {
        return QDateTime(QDate(year, month, day), QTime(hour, minute, second), Qt::UTC);
    }

    TimeInfo fixedTimeInfo(const QDateTime& base)
    {
        TimeInfo ti;
        ti.setCreationTime(base.addDays(-30));
        ti.setLastModificationTime(base.addDays(-10));
        ti.setLastAccessTime(base.addDays(-5));
        ti.setExpiryTime(base.addYears(1));
        ti.setExpires(true);
        ti.setUsageCount(7);
        ti.setLocationChanged(base.addDays(-2));
        return ti;
    }

    struct RichVault
    {
        QSharedPointer<Database> db;
        QUuid iconUuid;
        QUuid deletedUuid;
        Group* plainGroup = nullptr;
        Entry* secretEntry = nullptr;
        Entry* recycledEntry = nullptr;
    };

    RichVault buildRichDatabase(const QUuid& kdfUuid)
    {
        RichVault rich;
        rich.iconUuid = fixedUuid(QStringLiteral("rich-icon"));
        rich.deletedUuid = fixedUuid(QStringLiteral("rich-deleted"));
        const QDateTime base = fixedTime(2024, 1, 15);

        auto db = QSharedPointer<Database>::create();
        rich.db = db;
        db->setKdf(fastKdfFor(kdfUuid));
        db->setKey(passwordKey(QStringLiteral("rich-password")));

        Metadata* meta = db->metadata();
        meta->setGenerator(QStringLiteral("KeePassXC"));
        meta->setName(QStringLiteral("Rich Vault"));
        meta->setDescription(QStringLiteral("Rich equivalence vault"));
        meta->setDefaultUserName(QStringLiteral("default-user"));
        meta->setMaintenanceHistoryDays(180);
        meta->setHistoryMaxItems(10);
        meta->setHistoryMaxSize(1048576);
        meta->setColor(QStringLiteral("#336699"));
        meta->setProtectPassword(true);
        meta->setProtectTitle(false);
        meta->setProtectUsername(false);
        meta->setProtectUrl(false);
        meta->setProtectNotes(false);
        meta->setRecycleBinEnabled(true);
        meta->setMasterKeyChangeRec(180);
        meta->setMasterKeyChangeForce(-1);
        meta->setDatabaseKeyChanged(base);
        meta->setSettingsChanged(base);
        meta->setNameChanged(base);
        meta->setDescriptionChanged(base);
        meta->setDefaultUserNameChanged(base);
        meta->customData()->set(QStringLiteral("MetaCustom"), QStringLiteral("meta-value"));
        // Public custom data forces KDBX 4.0; keep the 3.1 row native.
        if (kdfUuid != KeePass2::KDF_AES_KDBX3) {
            db->setPublicCustomData({{QStringLiteral("PublicCustom"), QStringLiteral("public-value")}});
        }

        Metadata::CustomIconData iconData;
        iconData.data = QByteArray::fromBase64(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8Xw8AAwMCAO+ip1sAAAAASUVORK5CYII=");
        // A named icon forces KDBX 4.1 on the upstream writer (see
        // KeePass2Writer::kdbxVersionRequired). It must NOT be used on the
        // deliberate KDBX 3.1 row: there the icon name is dropped and the
        // file stays at 3.1, so the row asserts the downgrade explicitly.
        if (kdfUuid != KeePass2::KDF_AES_KDBX3) {
            iconData.name = QStringLiteral("rich-icon-name");
            iconData.lastModified = base;
        }
        meta->addCustomIcon(rich.iconUuid, iconData);

        Group* root = db->rootGroup();
        root->setName(QStringLiteral("RichVault"));
        root->setNotes(QStringLiteral("Root notes"));
        root->setIcon(48);
        root->setTimeInfo(fixedTimeInfo(base));
        root->setExpanded(true);
        root->setAutoTypeEnabled(Group::Enable);
        root->setSearchingEnabled(Group::Enable);
        root->setDefaultAutoTypeSequence(QStringLiteral("{TAB}{PASSWORD}{ENTER}"));
        if (kdfUuid != KeePass2::KDF_AES_KDBX3) {
            // Group custom data forces KDBX 4.0; keep the 3.1 row native
            // so its writer stays at 3.1 (see KeePass2Writer).
            root->customData()->set(QStringLiteral("RootCustom"), QStringLiteral("root-value"));
        }

        auto* general = new Group();
        general->setUuid(fixedUuid(QStringLiteral("rich-general")));
        general->setName(QStringLiteral("General"));
        general->setNotes(QStringLiteral("General notes"));
        general->setIcon(48);
        general->setTimeInfo(fixedTimeInfo(base.addDays(1)));
        general->setParent(root);
        if (kdfUuid != KeePass2::KDF_AES_KDBX3) {
            general->customData()->set(QStringLiteral("GroupCustom"), QStringLiteral("group-value"));
        }
        meta->setEntryTemplatesGroup(general);

        auto* nested = new Group();
        nested->setUuid(fixedUuid(QStringLiteral("rich-nested")));
        nested->setName(QStringLiteral("Nested"));
        nested->setNotes(QStringLiteral("Nested notes"));
        nested->setTimeInfo(fixedTimeInfo(base.addDays(2)));
        nested->setParent(general);
        nested->setDefaultAutoTypeSequence(QStringLiteral("{PASSWORD}{ENTER}"));
        nested->setAutoTypeEnabled(Group::Inherit);
        nested->setSearchingEnabled(Group::Inherit);

        auto* tagged = new Group();
        tagged->setUuid(fixedUuid(QStringLiteral("rich-tagged")));
        tagged->setName(QStringLiteral("Tagged"));
        if (kdfUuid != KeePass2::KDF_AES_KDBX3) {
            // Group tags force KDBX 4.1; keep the 3.1 row native.
            tagged->setTags(QStringLiteral("group-tag"));
        }
        tagged->setTimeInfo(fixedTimeInfo(base.addDays(3)));
        tagged->setParent(root);

        rich.plainGroup = general;

        auto* entry = new Entry();
        entry->setUuid(fixedUuid(QStringLiteral("rich-entry")));
        entry->setTitle(QStringLiteral("Rich Entry"));
        entry->setUsername(QStringLiteral("rich-user"));
        entry->setPassword(QStringLiteral("rich-password-value"));
        entry->setUrl(QStringLiteral("https://example.com/rich"));
        entry->setNotes(QStringLiteral("Rich notes"));
        entry->setForegroundColor(QStringLiteral("#FF0000"));
        entry->setBackgroundColor(QStringLiteral("#FFFF00"));
        entry->setOverrideUrl(QStringLiteral("cmd://override"));
        entry->setTags(QStringLiteral("alpha beta"));
        entry->setIcon(rich.iconUuid);
        entry->setTimeInfo(fixedTimeInfo(base.addDays(4)));
        entry->attributes()->set(QStringLiteral("CustomField"), QStringLiteral("custom-value"));
        entry->attributes()->set(QStringLiteral("ProtectedField"), QStringLiteral("protected-value"), true);
        entry->attachments()->set(QStringLiteral("data.txt"), QByteArray("rich attachment bytes"));
        entry->attachments()->set(QStringLiteral("second.bin"), QByteArray::fromHex("00112233ff"));
        if (kdfUuid != KeePass2::KDF_AES_KDBX3) {
            // Entry custom data forces KDBX 4.0 and excludeFromReports
            // forces 4.1; keep the 3.1 row native.
            entry->customData()->set(QStringLiteral("EntryCustom"), QStringLiteral("entry-value"));
            entry->setExcludeFromReports(true);
        }
        entry->setAutoTypeEnabled(true);
        entry->setAutoTypeObfuscation(1);
        entry->setDefaultAutoTypeSequence(QStringLiteral("{USERNAME}{TAB}{PASSWORD}{ENTER}"));
        entry->autoTypeAssociations()->add({QStringLiteral("Example Window"), QStringLiteral("{USERNAME}{ENTER}")});
        entry->setGroup(general);
        rich.secretEntry = entry;

        entry->beginUpdate();
        entry->setPassword(QStringLiteral("rich-password-v2"));
        entry->setNotes(QStringLiteral("Rich notes v2"));
        entry->endUpdate();
        Q_ASSERT(entry->historyItems().size() == 1);

        auto* totpEntry = new Entry();
        totpEntry->setUuid(fixedUuid(QStringLiteral("rich-totp")));
        totpEntry->setTitle(QStringLiteral("TOTP Entry"));
        totpEntry->setUsername(QStringLiteral("totp-user"));
        totpEntry->setPassword(QStringLiteral("totp-password"));
        totpEntry->setTimeInfo(fixedTimeInfo(base.addDays(5)));
        totpEntry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"), 6, 30));
        totpEntry->setGroup(nested);

        auto* recycled = new Entry();
        recycled->setUuid(fixedUuid(QStringLiteral("rich-recycled")));
        recycled->setTitle(QStringLiteral("Recycled Entry"));
        recycled->setUsername(QStringLiteral("recycled-user"));
        recycled->setPassword(QStringLiteral("recycled-password"));
        recycled->setTimeInfo(fixedTimeInfo(base.addDays(6)));
        recycled->setGroup(nested);
        rich.recycledEntry = recycled;

        auto* expired = new Entry();
        expired->setUuid(fixedUuid(QStringLiteral("rich-expired")));
        expired->setTitle(QStringLiteral("Expired Entry"));
        expired->setTimeInfo(fixedTimeInfo(base.addDays(7)));
        expired->setGroup(tagged);

        db->recycleEntry(recycled);
        // recycled now carries a previous-parent link (a 4.1 feature). On
        // the 3.1 row it must be cleared so the writer stays at 3.1.
        if (kdfUuid == KeePass2::KDF_AES_KDBX3) {
            recycled->setPreviousParentGroupUuid(QUuid());
        } else {
            Q_ASSERT(recycled->previousParentGroupUuid() == nested->uuid());
        }
        db->addDeletedObject(DeletedObject{rich.deletedUuid, base.addDays(8)});
        meta->setLastSelectedGroup(nested);
        meta->setLastTopVisibleGroup(nested);
        general->setLastTopVisibleEntry(entry);

        db->markAsClean();
        return rich;
    }

    QSharedPointer<Database>
    readViaKeePass2(const QString& path, QSharedPointer<const CompositeKey> key, quint32* outVersion = nullptr)
    {
        auto db = QSharedPointer<Database>::create();
        KeePass2Reader reader;
        if (!reader.readDatabase(path, key, db.data())) {
            return QSharedPointer<Database>();
        }
        if (outVersion) {
            *outVersion = reader.version();
        }
        return db;
    }

    bool normalizedEqual(const Database* a, const Database* b, QString& firstDiff)
    {
        firstDiff = compareDatabases(a, b);
        return firstDiff.isEmpty();
    }

    void assertDatabasesEqual(const Database* expected, const Database* actual)
    {
        QString diff;
        const bool equal = normalizedEqual(expected, actual, diff);
        QVERIFY2(equal, qPrintable(QStringLiteral("Deep compare mismatch: %1").arg(diff)));
    }

    struct VaultCase
    {
        QString title;
        QString fileName;
        QString password;
        QString keyFileName;
    };

    QList<VaultCase> knownVaults()
    {
        const auto withPasswordOnly = [](const QString& title, const QString& file, const QString& pw) {
            return VaultCase{title, file, pw, {}};
        };
        const auto withFileKey = [](const QString& title, const QString& file, const QString& keyFile) {
            return VaultCase{title, file, {}, keyFile};
        };
        const auto withPasswordAndFileKey =
            [](const QString& title, const QString& file, const QString& pw, const QString& keyFile) {
                return VaultCase{title, file, pw, keyFile};
            };

        return {
            withPasswordOnly(
                QStringLiteral("Format200.kdbx (password 'a')"), QStringLiteral("Format200.kdbx"), QStringLiteral("a")),
            withPasswordOnly(
                QStringLiteral("Format300.kdbx (password 'a')"), QStringLiteral("Format300.kdbx"), QStringLiteral("a")),
            withPasswordOnly(
                QStringLiteral("Format400.kdbx (password 't')"), QStringLiteral("Format400.kdbx"), QStringLiteral("t")),
            withPasswordOnly(QStringLiteral("Compressed.kdbx (empty password)"),
                             QStringLiteral("Compressed.kdbx"),
                             QStringLiteral("")),
            withPasswordOnly(QStringLiteral("NonAscii.kdbx (unicode password)"),
                             QStringLiteral("NonAscii.kdbx"),
                             QString::fromUtf8("\xce\x94\xc3\xb6\xd8\xb6")),
            withPasswordOnly(QStringLiteral("ProtectedStrings.kdbx (password 'masterpw')"),
                             QStringLiteral("ProtectedStrings.kdbx"),
                             QStringLiteral("masterpw")),
            withPasswordOnly(QStringLiteral("NewDatabase.kdbx (password 'a')"),
                             QStringLiteral("NewDatabase.kdbx"),
                             QStringLiteral("a")),
            withPasswordOnly(QStringLiteral("NewDatabase2.kdbx (password 'a')"),
                             QStringLiteral("NewDatabase2.kdbx"),
                             QStringLiteral("a")),
            withPasswordOnly(QStringLiteral("NewDatabaseMulti.kdbx (password 'a')"),
                             QStringLiteral("NewDatabaseMulti.kdbx"),
                             QStringLiteral("a")),
            withPasswordOnly(QStringLiteral("NewDatabaseBrowser.kdbx (password 'a')"),
                             QStringLiteral("NewDatabaseBrowser.kdbx"),
                             QStringLiteral("a")),
            withPasswordOnly(QStringLiteral("MergeDatabase.kdbx (password 'a')"),
                             QStringLiteral("MergeDatabase.kdbx"),
                             QStringLiteral("a")),
            withPasswordOnly(QStringLiteral("SyncDatabase.kdbx (password 'a')"),
                             QStringLiteral("SyncDatabase.kdbx"),
                             QStringLiteral("a")),
            withPasswordOnly(QStringLiteral("SyncDatabaseDifferentPassword.kdbx (password 'b')"),
                             QStringLiteral("SyncDatabaseDifferentPassword.kdbx"),
                             QStringLiteral("b")),
            withPasswordOnly(QStringLiteral("RecycleBinDisabled.kdbx (password '123')"),
                             QStringLiteral("RecycleBinDisabled.kdbx"),
                             QStringLiteral("123")),
            withPasswordOnly(QStringLiteral("RecycleBinEmpty.kdbx (password '123')"),
                             QStringLiteral("RecycleBinEmpty.kdbx"),
                             QStringLiteral("123")),
            withPasswordOnly(QStringLiteral("RecycleBinNotYetCreated.kdbx (password '123')"),
                             QStringLiteral("RecycleBinNotYetCreated.kdbx"),
                             QStringLiteral("123")),
            withPasswordOnly(QStringLiteral("RecycleBinWithData.kdbx (password '123')"),
                             QStringLiteral("RecycleBinWithData.kdbx"),
                             QStringLiteral("123")),
            withFileKey(QStringLiteral("FileKeyBinary.kdbx (binary key file)"),
                        QStringLiteral("FileKeyBinary.kdbx"),
                        QStringLiteral("FileKeyBinary.key")),
            withFileKey(QStringLiteral("FileKeyHex.kdbx (hex key file)"),
                        QStringLiteral("FileKeyHex.kdbx"),
                        QStringLiteral("FileKeyHex.key")),
            withFileKey(QStringLiteral("FileKeyHashed.kdbx (hashed key file)"),
                        QStringLiteral("FileKeyHashed.kdbx"),
                        QStringLiteral("FileKeyHashed.key")),
            withFileKey(QStringLiteral("FileKeyXml.kdbx (XML v1 key file)"),
                        QStringLiteral("FileKeyXml.kdbx"),
                        QStringLiteral("FileKeyXml.key")),
            withFileKey(QStringLiteral("FileKeyXmlV2.kdbx (XML v2 key file)"),
                        QStringLiteral("FileKeyXmlV2.kdbx"),
                        QStringLiteral("FileKeyXmlV2.keyx")),
            withPasswordAndFileKey(QStringLiteral("KeyFileProtected.kdbx (password 'a' + key file)"),
                                   QStringLiteral("KeyFileProtected.kdbx"),
                                   QStringLiteral("a"),
                                   QStringLiteral("KeyFileProtected.key")),
            withFileKey(QStringLiteral("KeyFileProtectedNoPassword.kdbx (key file only)"),
                        QStringLiteral("KeyFileProtectedNoPassword.kdbx"),
                        QStringLiteral("KeyFileProtectedNoPassword.key")),
        };
    }
} // namespace

void TestQaflCompat::initTestCase()
{
    QVERIFY(Crypto::init());
    QLocale::setDefault(QLocale::c());
}

QString TestQaflCompat::dataPath(const QString& name)
{
    return QStringLiteral("%1/%2").arg(QString(KEEPASSX_TEST_DATA_DIR), name);
}

void TestQaflCompat::testVaultRoundTrip_data()
{
    QTest::addColumn<QString>("title");
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QString>("password");
    QTest::addColumn<QString>("keyFileName");

    for (const VaultCase& vault : knownVaults()) {
        QTest::newRow(qPrintable(vault.title)) << vault.title << vault.fileName << vault.password << vault.keyFileName;
    }
}

void TestQaflCompat::testVaultRoundTrip()
{
    QFETCH(QString, title);
    QFETCH(QString, fileName);
    QFETCH(QString, password);
    QFETCH(QString, keyFileName);

    const QString sourcePath = dataPath(fileName);
    QVERIFY2(QFile::exists(sourcePath), qPrintable(QStringLiteral("Missing fixture %1").arg(sourcePath)));

    QSharedPointer<const CompositeKey> key;
    if (!keyFileName.isEmpty()) {
        key = fileKeyComposite(dataPath(keyFileName), password);
    } else {
        key = passwordKey(password);
    }
    QVERIFY2(key, qPrintable(QStringLiteral("Could not build key for %1").arg(title)));

    auto original = QSharedPointer<Database>::create();
    QString openError;
    QVERIFY2(original->open(sourcePath, key, &openError),
             qPrintable(QStringLiteral("Open failed for %1: %2").arg(title, openError)));
    QVERIFY(original->rootGroup());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString roundTripPath = QDir(dir.path()).filePath(QStringLiteral("roundtrip.kdbx"));
    QVERIFY2(QFile::copy(sourcePath, roundTripPath), qPrintable(QStringLiteral("Copy failed for %1").arg(title)));

    // Keep the original's file path pointing at the pristine copy so the
    // save below goes through Database::save (the Qafl snapshot path)
    // rather than overwriting the fixture in the source tree. The
    // same-name assignment is a deliberate no-op touch: the snapshot path
    // does not depend on the modified flag, and Database::save() above
    // already writes unconditionally.
    original->setFilePath(roundTripPath);
    original->metadata()->setName(original->metadata()->name());
    QString saveError;
    QVERIFY2(original->save(Database::Atomic, QString(), &saveError),
             qPrintable(QStringLiteral("Qafl save failed for %1: %2").arg(title, saveError)));
    QVERIFY(original->waitForPendingSaves(&saveError));

    auto reopened = readViaKeePass2(roundTripPath, key);
    QVERIFY2(reopened, qPrintable(QStringLiteral("Reopen failed for %1").arg(title)));
    assertDatabasesEqual(original.data(), reopened.data());
}

void TestQaflCompat::testRichDatabaseEquivalence_data()
{
    QTest::addColumn<QString>("label");
    QTest::addColumn<QUuid>("kdfUuid");
    QTest::addColumn<QString>("password");
    QTest::addColumn<QString>("keyFileName");

    QTest::newRow("password-only KDBX 4.0 AES-KDF")
        << QStringLiteral("password-only KDBX 4.0 AES-KDF") << KeePass2::KDF_AES_KDBX4
        << QStringLiteral("rich-password") << QString();
    QTest::newRow("password-only KDBX 4.0 Argon2id")
        << QStringLiteral("password-only KDBX 4.0 Argon2id") << KeePass2::KDF_ARGON2ID
        << QStringLiteral("rich-password") << QString();
    QTest::newRow("password-only KDBX 3.1 AES-KDF")
        << QStringLiteral("password-only KDBX 3.1 AES-KDF") << KeePass2::KDF_AES_KDBX3
        << QStringLiteral("rich-password") << QString();
    QTest::newRow("password+keyfile KDBX 4.0 AES-KDF")
        << QStringLiteral("password+keyfile KDBX 4.0 AES-KDF") << KeePass2::KDF_AES_KDBX4
        << QStringLiteral("rich-password") << QStringLiteral("FileKeyHashed.key");
}

void TestQaflCompat::testRichDatabaseEquivalence()
{
    QFETCH(QString, label);
    QFETCH(QUuid, kdfUuid);
    QFETCH(QString, password);
    QFETCH(QString, keyFileName);

    RichVault rich = buildRichDatabase(kdfUuid);
    QSharedPointer<Database> source = rich.db;
    QVERIFY(source);
    QVERIFY(source->rootGroup());
    QVERIFY(source->rootGroup()->findEntryByUuid(rich.secretEntry->uuid()));

    QSharedPointer<const CompositeKey> saveKey = source->key();
    if (!keyFileName.isEmpty()) {
        auto compositeKey = QSharedPointer<CompositeKey>::create();
        compositeKey->addKey(QSharedPointer<PasswordKey>::create(password));
        auto fileKey = QSharedPointer<FileKey>::create();
        QString keyError;
        QVERIFY2(fileKey->load(dataPath(keyFileName), &keyError), qPrintable(keyError));
        compositeKey->addKey(fileKey);
        QVERIFY(source->setKey(compositeKey));
        saveKey = source->key();
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString qaflPath = QDir(dir.path()).filePath(QStringLiteral("qafl.kdbx"));
    const QString upstreamPath = QDir(dir.path()).filePath(QStringLiteral("upstream.kdbx"));

    // Upstream path: write the live database directly via KeePass2Writer.
    {
        QFile upstreamFile(upstreamPath);
        QVERIFY(upstreamFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        KeePass2Writer writer;
        QVERIFY2(writer.writeDatabase(&upstreamFile, source.data()),
                 qPrintable(QStringLiteral("Upstream write failed for %1: %2").arg(label, writer.errorString())));
        QVERIFY2(!writer.hasError(), qPrintable(writer.errorString()));
    }

    // Qafl path: Database::saveAs goes through the async snapshot writer.
    QString saveError;
    QVERIFY2(source->saveAs(qaflPath, Database::Atomic, QString(), &saveError),
             qPrintable(QStringLiteral("Qafl save failed for %1: %2").arg(label, saveError)));
    QVERIFY(source->waitForPendingSaves(&saveError));

    quint32 qaflVersion = 0;
    quint32 upstreamVersion = 0;
    auto fromQafl = readViaKeePass2(qaflPath, saveKey, &qaflVersion);
    auto fromUpstream = readViaKeePass2(upstreamPath, saveKey, &upstreamVersion);
    QVERIFY2(fromQafl, qPrintable(QStringLiteral("Reopen of Qafl file failed for %1").arg(label)));
    QVERIFY2(fromUpstream, qPrintable(QStringLiteral("Reopen of upstream file failed for %1").arg(label)));

    const bool isKdbx3Row = (kdfUuid == KeePass2::KDF_AES_KDBX3);
    const auto relaxedGuard = qScopeGuard([&] { g_relaxedForKdbx3 = false; });
    if (isKdbx3Row) {
        // The 3.1 writer deliberately drops group/entry custom data,
        // group tags, previous-parent links and exclude-from-reports.
        // Compare everything that survives the downgrade strictly, then
        // assert the dropped fields individually so the data loss on this
        // row is explicit rather than silent.
        g_relaxedForKdbx3 = true;
        QCOMPARE(qaflVersion, KeePass2::FILE_VERSION_3_1);
        QCOMPARE(upstreamVersion, KeePass2::FILE_VERSION_3_1);
        assertDatabasesEqual(source.data(), fromQafl.data());
        assertDatabasesEqual(source.data(), fromUpstream.data());
        assertDatabasesEqual(fromQafl.data(), fromUpstream.data());
        g_relaxedForKdbx3 = false;

        Entry* restored = fromQafl->rootGroup()->findEntryByUuid(rich.secretEntry->uuid());
        QVERIFY(restored);
        // The 3.1 row is built without any 4.x-only features (see
        // buildRichDatabase), so the dropped fields below are empty by
        // construction and are asserted here only to document the
        // downgrade boundary.
        QVERIFY(restored->customData()->value(QStringLiteral("EntryCustom")).isEmpty());
        QVERIFY(!restored->excludeFromReports());
        QVERIFY(restored->previousParentGroupUuid().isNull());
        Group* tagged = fromQafl->rootGroup()->findGroupByUuid(fixedUuid(QStringLiteral("rich-tagged")));
        QVERIFY(tagged);
        QVERIFY(tagged->tags().isEmpty());
        QVERIFY(tagged->customData()->isEmpty());
    } else {
        // The rich vault uses a named custom icon and a group tag, which
        // require KDBX 4.1 (see KeePass2Writer::kdbxVersionRequired). Both
        // write paths must produce a 4.1 file here; the B1-specific
        // previous-parent loss is asserted in
        // testKdbx41PreviousParentGroup.
        QCOMPARE(upstreamVersion, KeePass2::FILE_VERSION_4_1);
        QCOMPARE(qaflVersion, KeePass2::FILE_VERSION_4_1);
        assertDatabasesEqual(source.data(), fromQafl.data());
        assertDatabasesEqual(source.data(), fromUpstream.data());
        assertDatabasesEqual(fromQafl.data(), fromUpstream.data());

        // 4.1-only fields that must survive both write paths.
        Entry* restoredSecret = fromQafl->rootGroup()->findEntryByUuid(rich.secretEntry->uuid());
        QVERIFY(restoredSecret);
        QVERIFY(restoredSecret->excludeFromReports());
        Entry* restoredRecycled = fromQafl->rootGroup()->findEntryByUuid(rich.recycledEntry->uuid());
        QVERIFY(restoredRecycled);
        QCOMPARE(restoredRecycled->previousParentGroupUuid(), fixedUuid(QStringLiteral("rich-nested")));
        Group* restoredTagged = fromQafl->rootGroup()->findGroupByUuid(fixedUuid(QStringLiteral("rich-tagged")));
        QVERIFY(restoredTagged);
        QCOMPARE(restoredTagged->tags(), QStringLiteral("group-tag"));
    }

    QVERIFY(QFileInfo(qaflPath).exists());
    QVERIFY(QFileInfo(upstreamPath).exists());
}

void TestQaflCompat::testKdbx41PreviousParentGroup()
{
    const QDateTime base = fixedTime(2024, 2, 1);
    auto db = QSharedPointer<Database>::create();
    db->setKdf(fastKdfFor(KeePass2::KDF_AES_KDBX4));
    db->setKey(passwordKey(QStringLiteral("b1-password")));

    Group* root = db->rootGroup();
    root->setName(QStringLiteral("B1 Vault"));
    root->setTimeInfo(fixedTimeInfo(base));

    auto* general = new Group();
    general->setUuid(fixedUuid(QStringLiteral("b1-general")));
    general->setName(QStringLiteral("General"));
    general->setTimeInfo(fixedTimeInfo(base.addDays(1)));
    general->setParent(root);

    auto* entry = new Entry();
    entry->setUuid(fixedUuid(QStringLiteral("b1-entry")));
    entry->setTitle(QStringLiteral("B1 Entry"));
    entry->setUsername(QStringLiteral("b1-user"));
    entry->setPassword(QStringLiteral("b1-entry-password"));
    entry->setTimeInfo(fixedTimeInfo(base.addDays(2)));
    entry->setGroup(general);

    db->recycleEntry(entry);
    QVERIFY(db->metadata()->recycleBin());
    QCOMPARE(entry->group(), db->metadata()->recycleBin());
    QCOMPARE(entry->previousParentGroupUuid(), general->uuid());
    QVERIFY(entry->previousParentGroup() != nullptr);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("b1.kdbx"));
    QString saveError;
    QVERIFY2(db->saveAs(path, Database::Atomic, QString(), &saveError), qPrintable(saveError));
    QVERIFY(db->waitForPendingSaves(&saveError));

    quint32 version = 0;
    auto reopened = readViaKeePass2(path, db->key(), &version);
    QVERIFY(reopened);
    QCOMPARE(version & KeePass2::FILE_VERSION_CRITICAL_MASK, KeePass2::FILE_VERSION_4);

    Entry* restored = reopened->rootGroup()->findEntryByUuid(entry->uuid());
    QVERIFY(restored);
    QVERIFY(restored->isRecycled());

    QCOMPARE(version, KeePass2::FILE_VERSION_4_1);
    QCOMPARE(restored->previousParentGroupUuid(), general->uuid());
    QVERIFY(restored->previousParentGroup() != nullptr);
    QCOMPARE(restored->previousParentGroup()->uuid(), general->uuid());
}

void TestQaflCompat::testSaveWhileEditing()
{
    const auto gate = QSharedPointer<GatedChallengeResponseKey::Gate>::create();
    auto db = QSharedPointer<Database>::create();
    db->setKdf(fastKdfFor(KeePass2::KDF_AES_KDBX4));
    auto key = QSharedPointer<CompositeKey>::create();
    key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("editing-password")));
    key->addChallengeResponseKey(QSharedPointer<GatedChallengeResponseKey>::create(gate));
    QVERIFY(db->setKey(key));

    auto* entry = new Entry();
    entry->setUuid(fixedUuid(QStringLiteral("editing-entry")));
    entry->setTitle(QStringLiteral("Editing Entry"));
    entry->setNotes(QStringLiteral("initial notes"));
    entry->setGroup(db->rootGroup());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("editing.kdbx"));
    QString saveError;
    QVERIFY2(db->saveAs(path, Database::Atomic, QString(), &saveError), qPrintable(saveError));

    gate->armed = true;
    QVERIFY(db->saveAsync());
    const auto release = qScopeGuard([&] { gate->resume.release(); });
    QVERIFY(gate->entered.tryAcquire(1, 5000));

    entry->setNotes(QStringLiteral("edited during save"));
    QVERIFY(db->saveAsync());

    gate->resume.release();
    QVERIFY(db->waitForPendingSaves(&saveError));
    QCOMPARE(db->committedRevision(), db->dirtyRevision());

    auto reopened = readViaKeePass2(path, db->key());
    QVERIFY(reopened);
    Entry* restored = reopened->rootGroup()->findEntryByUuid(entry->uuid());
    QVERIFY(restored);
    QCOMPARE(restored->notes(), QStringLiteral("edited during save"));
}

void TestQaflCompat::testChallengeResponseKeySave()
{
    auto db = QSharedPointer<Database>::create();
    db->setKdf(fastKdfFor(KeePass2::KDF_AES_KDBX4));
    auto key = QSharedPointer<CompositeKey>::create();
    key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("cr-password")));
    key->addChallengeResponseKey(QSharedPointer<MockChallengeResponseKey>::create(QByteArray("cr-secret")));
    QVERIFY(db->setKey(key));
    db->metadata()->setName(QStringLiteral("CR Vault"));

    auto* entry = new Entry();
    entry->setUuid(fixedUuid(QStringLiteral("cr-entry")));
    entry->setTitle(QStringLiteral("CR Entry"));
    entry->setUsername(QStringLiteral("cr-user"));
    entry->setPassword(QStringLiteral("cr-entry-password"));
    entry->setGroup(db->rootGroup());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("cr.kdbx"));
    QString saveError;
    QVERIFY2(db->saveAs(path, Database::Atomic, QString(), &saveError), qPrintable(saveError));
    QVERIFY(db->waitForPendingSaves(&saveError));

    auto reopened = readViaKeePass2(path, key);
    QVERIFY(reopened);
    Entry* restored = reopened->rootGroup()->findEntryByUuid(entry->uuid());
    QVERIFY(restored);
    QCOMPARE(restored->password(), entry->password());
}

void TestQaflCompat::testBenchVaultRoundTrip()
{
    auto bench = makeBenchVault(10000, 1);
    QVERIFY(bench);
    QVERIFY(bench->rootGroup());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("bench.kdbx"));
    QString saveError;
    QVERIFY2(bench->saveAs(path, Database::Atomic, QString(), &saveError), qPrintable(saveError));
    QVERIFY(bench->waitForPendingSaves(&saveError));

    auto reopened = readViaKeePass2(path, bench->key());
    QVERIFY(reopened);
    assertDatabasesEqual(bench.data(), reopened.data());
}

void TestQaflCompat::testOpensRustCoreVault()
{
    // Fixture written by the qafl-core Rust crate (see
    // mobile/qafl-core/tests/generator.rs): KDBX 4.0, ChaCha20,
    // Argon2id at low cost, gzip, password "qafl-core". It holds
    // 3 groups and 5 entries, one entry with a custom protected
    // field, one with an attachment, one with history and tags, an
    // Arabic title, an emoji in the notes, and an unknown XML
    // element on the history entry.
    const QString sourcePath = dataPath(QStringLiteral("qafl-core/rust-written.kdbx"));
    QVERIFY2(QFile::exists(sourcePath), qPrintable(QStringLiteral("Missing fixture %1").arg(sourcePath)));
    auto key = passwordKey(QStringLiteral("qafl-core"));

    // Returns the first mismatch found, empty when all fields match.
    // Protected values are never included in the message.
    const auto checkFields = [](Database* db) -> QString {
        if (!db || !db->rootGroup()) {
            return QStringLiteral("database or root group is null");
        }
        if (db->publicCustomData().value(QStringLiteral("RustCoreFixture")).toString()
            != QStringLiteral("written-by-qafl-core")) {
            return QStringLiteral("public custom data mismatch");
        }
        Group* root = db->rootGroup();
        if (root->name() != QStringLiteral("RustVault")) {
            return QStringLiteral("root group name mismatch");
        }
        if (root->children().size() != 2 || root->children().at(0)->name() != QStringLiteral("Banking")
            || root->children().at(1)->name() != QStringLiteral("Personal")) {
            return QStringLiteral("group structure mismatch");
        }
        if (root->entriesRecursive().size() != 5) {
            return QStringLiteral("entry count mismatch");
        }

        Entry* arabic =
            root->findEntryByUuid(QUuid::fromString(QStringLiteral("{10000000-0000-4000-8000-000000000011}")));
        if (!arabic) {
            return QStringLiteral("Arabic entry missing");
        }
        if (arabic->title() != QString::fromUtf8("حساب البنك")) {
            return QStringLiteral("Arabic title mismatch");
        }
        if (arabic->username() != QStringLiteral("bank.user")) {
            return QStringLiteral("Arabic entry username mismatch");
        }
        if (arabic->password() != QStringLiteral("bank-pass-123")) {
            return QStringLiteral("Arabic entry password mismatch");
        }
        if (arabic->notes() != QString::fromUtf8("رصيد الحساب 💰")) {
            return QStringLiteral("Arabic entry notes mismatch");
        }

        Entry* email =
            root->findEntryByUuid(QUuid::fromString(QStringLiteral("{10000000-0000-4000-8000-000000000012}")));
        if (!email) {
            return QStringLiteral("custom-field entry missing");
        }
        if (!email->attributes()->contains(QStringLiteral("RecoveryCode"))) {
            return QStringLiteral("custom field missing");
        }
        if (!email->attributes()->isProtected(QStringLiteral("RecoveryCode"))) {
            return QStringLiteral("custom field is not protected");
        }
        if (email->attributes()->value(QStringLiteral("RecoveryCode")) != QStringLiteral("recovery-7890")) {
            return QStringLiteral("custom field value mismatch");
        }

        Entry* document =
            root->findEntryByUuid(QUuid::fromString(QStringLiteral("{10000000-0000-4000-8000-000000000013}")));
        if (!document) {
            return QStringLiteral("attachment entry missing");
        }
        if (document->attachments()->value(QStringLiteral("note.txt"))
            != QByteArray("rust-core attachment payload\n")) {
            return QStringLiteral("attachment bytes mismatch");
        }

        Entry* history =
            root->findEntryByUuid(QUuid::fromString(QStringLiteral("{10000000-0000-4000-8000-000000000014}")));
        if (!history) {
            return QStringLiteral("history entry missing");
        }
        if (history->tags() != QStringLiteral("legacy archived")) {
            return QStringLiteral("tags mismatch");
        }
        if (history->password() != QStringLiteral("new-password-2")) {
            return QStringLiteral("history entry password mismatch");
        }
        if (history->historyItems().size() != 1) {
            return QStringLiteral("history count mismatch");
        }
        if (history->historyItems().at(0)->password() != QStringLiteral("old-password-1")) {
            return QStringLiteral("history entry old password mismatch");
        }

        Entry* rootEntry =
            root->findEntryByUuid(QUuid::fromString(QStringLiteral("{10000000-0000-4000-8000-000000000015}")));
        if (!rootEntry || rootEntry->title() != QStringLiteral("Root Entry")) {
            return QStringLiteral("root entry mismatch");
        }
        return QString();
    };

    quint32 version = 0;
    auto db = readViaKeePass2(sourcePath, key, &version);
    QVERIFY2(db, qPrintable(QStringLiteral("KeePassXC reader rejected the Rust-written vault")));
    QCOMPARE(version, KeePass2::FILE_VERSION_4);
    QCOMPARE(db->cipher(), KeePass2::CIPHER_CHACHA20);
    QCOMPARE(db->metadata()->name(), QStringLiteral("Rust Core Vault"));
    const QString diff = checkFields(db.data());
    QVERIFY2(diff.isEmpty(), qPrintable(diff));

    // The fixture carries an unknown XML element (<FutureField>) on
    // the history entry. KeePassXC's reader has no raw-data slot
    // for unknown elements: KdbxXmlReader::parseEntry skips them
    // via skipCurrentElement (src/format/KdbxXmlReader.cpp), so the
    // element is preserved by the Rust core's model but dropped by
    // the desktop reader. Assert the drop is clean: the element
    // leaks neither into the entry's attributes nor its custom data.
    Entry* history =
        db->rootGroup()->findEntryByUuid(QUuid::fromString(QStringLiteral("{10000000-0000-4000-8000-000000000014}")));
    QVERIFY(history);
    QVERIFY(!history->attributes()->contains(QStringLiteral("FutureField")));
    QVERIFY(!history->customData()->contains(QStringLiteral("FutureField")));

    // Save through the normal desktop writer and reopen, proving
    // the desktop accepts the Rust output end to end.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString outPath = QDir(dir.path()).filePath(QStringLiteral("rust-core-resaved.kdbx"));
    {
        QFile outFile(outPath);
        QVERIFY(outFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        KeePass2Writer writer;
        QVERIFY2(writer.writeDatabase(&outFile, db.data()),
                 qPrintable(QStringLiteral("Desktop writer failed: %1").arg(writer.errorString())));
        outFile.close();
    }

    quint32 resavedVersion = 0;
    auto reopened = readViaKeePass2(outPath, key, &resavedVersion);
    QVERIFY2(reopened, qPrintable(QStringLiteral("Reopen of desktop-resaved vault failed")));
    QCOMPARE(resavedVersion, KeePass2::FILE_VERSION_4);
    const QString resavedDiff = checkFields(reopened.data());
    QVERIFY2(resavedDiff.isEmpty(), qPrintable(resavedDiff));
}
