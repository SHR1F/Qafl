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

#include "TestQaflNewVaultDefaults.h"

#include "config-keepassx-tests.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "gui/Application.h"
#include "gui/PasswordWidget.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "util/TemporaryFile.h"

#include <QComboBox>
#include <QDialog>
#include <QLocale>
#include <QTest>
#include <QThread>

namespace
{
    // Every security-relevant setting of a freshly created vault, as "key=value" lines.
    // KDF rounds/iterations are left out on purpose: the wizard benchmarks them on the current
    // machine to hit the target unlock time, so they differ per PC. The target time is checked.
    QStringList describe(const QSharedPointer<Database>& db, int decryptionTimeTarget)
    {
        QStringList out;
        out << QStringLiteral("cipher=%1").arg(db->cipher().toString());
        out << QStringLiteral("compression=%1").arg(static_cast<int>(db->compressionAlgorithm()));
        const auto kdf = db->kdf();
        out << QStringLiteral("kdf=%1").arg(kdf ? kdf->uuid().toString() : QStringLiteral("none"));
        out << QStringLiteral("kdf.seedBytes=%1").arg(kdf ? kdf->seed().size() : -1);
        if (auto argon = kdf.dynamicCast<Argon2Kdf>()) {
            out << QStringLiteral("argon2.type=%1").arg(static_cast<int>(argon->type()));
            out << QStringLiteral("argon2.version=%1").arg(argon->version());
            out << QStringLiteral("argon2.memoryKiB=%1").arg(argon->memory());
            out << QStringLiteral("argon2.parallelism=%1").arg(argon->parallelism());
        }
        out << QStringLiteral("decryptionTimeTarget=%1").arg(decryptionTimeTarget);
        const auto meta = db->metadata();
        out << QStringLiteral("recycleBin=%1").arg(meta->recycleBinEnabled());
        out << QStringLiteral("historyMaxItems=%1").arg(meta->historyMaxItems());
        out << QStringLiteral("historyMaxSize=%1").arg(meta->historyMaxSize());
        out << QStringLiteral("maintenanceHistoryDays=%1").arg(meta->maintenanceHistoryDays());
        return out;
    }
} // namespace

void TestQaflNewVaultDefaults::initTestCase()
{
    QVERIFY(Crypto::init());
    const auto configFile = TemporaryFile::createTempConfigFile();
    Config::createConfigFromFile(configFile, configFile);
    QLocale::setDefault(QLocale::c());
    Application::bootstrap();
}

void TestQaflNewVaultDefaults::testWizardDefaultsMatchUpstream()
{
    // Captured from the unmodified upstream KeePassXC wizard (see header). Do not edit.
    // Argon2 parallelism is upstream's own per-machine rule, min(CPU threads, 4); on the capture
    // machine it was 4.
    const auto parallelism = qMin<quint32>(QThread::idealThreadCount(), 4);
    const QStringList expected = {
        QStringLiteral("cipher={31c1f2e6-bf71-4350-be58-05216afc5aff}"), // AES-256
        QStringLiteral("compression=1"), // GZip
        QStringLiteral("kdf={ef636ddf-8c29-444b-91f7-a9a403e30a0c}"), // Argon2d
        QStringLiteral("kdf.seedBytes=32"),
        QStringLiteral("argon2.type=0"),
        QStringLiteral("argon2.version=19"),
        QStringLiteral("argon2.memoryKiB=65536"),
        QStringLiteral("argon2.parallelism=%1").arg(parallelism),
        QStringLiteral("decryptionTimeTarget=10"),
        QStringLiteral("recycleBin=1"),
        QStringLiteral("historyMaxItems=10"),
        QStringLiteral("historyMaxSize=6291456"),
        QStringLiteral("maintenanceHistoryDays=365"),
    };

    NewDatabaseWizard wizard;
    wizard.show();
    QVERIFY(QTest::qWaitForWindowExposed(&wizard));

    // The name and the place, left as they are.
    QCOMPARE(wizard.currentId(), 0);
    wizard.next();
    QCOMPARE(wizard.currentId(), 2);
    const int decryptionTimeTarget = wizard.findChild<QComboBox*>("qaflNewVaultOpeningTime")->currentData().toInt();
    const auto password = QStringLiteral("felucca mango window seven canyon orbit");
    for (const auto* field : {"enterPasswordEdit", "repeatPasswordEdit"}) {
        wizard.findChild<PasswordWidget*>(field)->setText(password);
    }
    wizard.accept();
    QCOMPARE(wizard.result(), static_cast<int>(QDialog::Accepted));

    const auto db = wizard.takeDatabase();
    QVERIFY(db);
    const QStringList actual = describe(db, decryptionTimeTarget);
    qInfo().noquote() << "New-vault defaults:\n " << actual.join(QStringLiteral("\n  "));
    QCOMPARE(actual, expected);
}

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    app.setApplicationName("KeePassXC");
    app.setApplicationVersion(KEEPASSXC_VERSION);
    app.setQuitOnLastWindowClosed(false);
    app.applyTheme();
    TestQaflNewVaultDefaults tc;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&tc, argc, argv);
}
