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

#include "QaflBenchVault.h"

#include <QRandomGenerator>

#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/kdf/AesKdf.h"
#include "keys/PasswordKey.h"

namespace
{
    const QStringList kGroupNames = {
        QStringLiteral("General"),
        QStringLiteral("Web"),
        QStringLiteral("Mail"),
        QStringLiteral("Banking"),
        QStringLiteral("Social"),
        QStringLiteral("Work"),
        QStringLiteral("Finance"),
        QStringLiteral("Shopping"),
        QStringLiteral("Travel"),
        QStringLiteral("Dev"),
        QStringLiteral("Personal"),
        QStringLiteral("Archive"),
    };

    const QStringList kFirstNames = {
        QStringLiteral("alice"),
        QStringLiteral("bob"),
        QStringLiteral("carol"),
        QStringLiteral("dave"),
        QStringLiteral("erin"),
        QStringLiteral("frank"),
        QStringLiteral("grace"),
        QStringLiteral("heidi"),
        QStringLiteral("ivan"),
        QStringLiteral("judy"),
        QStringLiteral("mallory"),
        QStringLiteral("oscar"),
    };

    const QStringList kDomains = {
        QStringLiteral("example.com"),
        QStringLiteral("corp.example.net"),
        QStringLiteral("mail.example.org"),
        QStringLiteral("bank.example.com"),
        QStringLiteral("shop.example.net"),
        QStringLiteral("dev.example.org"),
    };

    const QStringList kWords = {
        QStringLiteral("account"),
        QStringLiteral("login"),
        QStringLiteral("service"),
        QStringLiteral("portal"),
        QStringLiteral("backup"),
        QStringLiteral("primary"),
        QStringLiteral("secondary"),
        QStringLiteral("old"),
        QStringLiteral("new"),
        QStringLiteral("test"),
        QStringLiteral("prod"),
        QStringLiteral("staging"),
    };

    QUuid benchUuid(quint32 seed, int kind, int index)
    {
        const QString name = QStringLiteral("qafl-bench-%1-%2-%3").arg(seed).arg(kind).arg(index);
        return QUuid::createUuidV5(QUuid(QStringLiteral("{6ba7b811-9dad-11d1-80b4-00c04fd430c8}")), name.toUtf8());
    }

    QString benchPassword(QRandomGenerator& rng)
    {
        static const char kAlphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!@#$%";
        QString password;
        const int length = 16 + rng.bounded(9);
        password.reserve(length);
        for (int i = 0; i < length; ++i) {
            password.append(QChar::fromLatin1(kAlphabet[rng.bounded(int(sizeof(kAlphabet) - 1))]));
        }
        return password;
    }
} // namespace

QSharedPointer<Database> makeBenchVault(int entries, quint32 seed)
{
    QRandomGenerator rng(seed);

    auto db = QSharedPointer<Database>::create();
    auto kdf = QSharedPointer<AesKdf>::create(false);
    kdf->setRounds(1);
    db->setKdf(kdf);
    auto key = QSharedPointer<CompositeKey>::create();
    key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("bench-password")));
    db->setKey(key);
    db->metadata()->setName(QStringLiteral("Bench Vault"));

    Group* root = db->rootGroup();
    root->setName(QStringLiteral("Bench Vault"));

    QList<Group*> topGroups;
    for (int i = 0; i < 8; ++i) {
        auto* group = new Group();
        group->setUuid(benchUuid(seed, 0, i));
        group->setName(kGroupNames.at(i % kGroupNames.size()));
        group->setNotes(QStringLiteral("Bench group %1 notes.").arg(i));
        group->setIcon(48 + (i % 8));
        group->setParent(root);
        topGroups.append(group);
    }

    QList<Group*> midGroups;
    for (int i = 0; i < 16; ++i) {
        auto* group = new Group();
        group->setUuid(benchUuid(seed, 1, i));
        group->setName(QStringLiteral("%1 %2").arg(kWords.at(rng.bounded(kWords.size())), QString::number(i)));
        group->setNotes(QStringLiteral("Nested group %1.").arg(i));
        group->setParent(topGroups.at(i % topGroups.size()));
        midGroups.append(group);
    }

    QList<Group*> leafGroups;
    for (int i = 0; i < 16; ++i) {
        auto* group = new Group();
        group->setUuid(benchUuid(seed, 2, i));
        group->setName(QStringLiteral("Leaf %1").arg(i));
        group->setParent(midGroups.at(i % midGroups.size()));
        leafGroups.append(group);
    }

    const QList<Group*> allGroups = topGroups + midGroups + leafGroups;

    for (int i = 0; i < entries; ++i) {
        Group* group = allGroups.at(rng.bounded(allGroups.size()));

        auto* entry = new Entry();
        entry->setUuid(benchUuid(seed, 3, i));
        const QString user = kFirstNames.at(rng.bounded(kFirstNames.size()));
        const QString domain = kDomains.at(rng.bounded(kDomains.size()));
        entry->setTitle(QStringLiteral("%1 %2 %3")
                            .arg(kWords.at(rng.bounded(kWords.size())),
                                 kWords.at(rng.bounded(kWords.size())),
                                 QString::number(i % 997)));
        entry->setUsername(QStringLiteral("%1@%2").arg(user, domain));
        entry->setPassword(benchPassword(rng));
        entry->setUrl(QStringLiteral("https://%1/%2").arg(domain, kWords.at(rng.bounded(kWords.size()))));
        entry->setNotes(QStringLiteral("Generated entry %1 notes.").arg(i));
        entry->setTags(QStringLiteral("tag-%1").arg(rng.bounded(20)));
        entry->setGroup(group);

        if (i % 20 == 0) {
            entry->attributes()->set(Totp::ATTRIBUTE_OTP,
                                     QStringLiteral("otpauth://totp/example:%1?secret=JBSWY3DPEHPK3PXP"
                                                    "&issuer=example")
                                         .arg(entry->username()),
                                     true);
        }
        if (i % 10 == 0) {
            entry->beginUpdate();
            entry->setPassword(benchPassword(rng));
            entry->setNotes(QStringLiteral("History for entry %1.").arg(i));
            entry->endUpdate();
        }
        if (i % 250 == 0) {
            entry->attachments()->set(QStringLiteral("note.txt"), QStringLiteral("attachment-%1").arg(i).toUtf8());
        }
    }

    return db;
}
