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

// New installs start on Balanced density; people who already used Qafl keep what they had.

#include "core/Config.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include <QApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using Density = Qafl::Settings::Density;

class TestQaflDefaults : public QObject
{
    Q_OBJECT

private:
    // Each case gets its own profile folder, so the Qafl settings file is opened fresh.
    std::unique_ptr<QTemporaryDir> freshProfile()
    {
        auto dir = std::make_unique<QTemporaryDir>();
        if (!dir->isValid()) {
            return nullptr;
        }
        Config::createConfigFromFile(dir->filePath("keepassxc.ini"), dir->filePath("local.ini"));
        return dir;
    }

    static QString qaflIni(const QTemporaryDir& dir)
    {
        return dir.filePath("qafl.ini");
    }

private slots:
    void newInstallStartsBalanced()
    {
        auto dir = freshProfile();
        QVERIFY(dir);
        QCOMPARE(Qafl::Settings::density(), Density::Balanced);
        QCOMPARE(Qafl::Settings::fontMode(), Qafl::Settings::FontMode::System);
        QSettings saved(qaflIni(*dir), QSettings::IniFormat);
        QVERIFY(!saved.contains("Appearance/Density"));
        QCOMPARE(saved.value("Appearance/DefaultsVersion").toInt(), 2);
    }

    void existingQaflUserKeepsComfortable()
    {
        auto dir = std::make_unique<QTemporaryDir>();
        QVERIFY(dir->isValid());
        {
            // An older Qafl wrote this file but never saved a density: it used Comfortable.
            QSettings old(qaflIni(*dir), QSettings::IniFormat);
            old.setValue("Appearance/Accent", "teal");
            old.sync();
        }
        Config::createConfigFromFile(dir->filePath("keepassxc.ini"), dir->filePath("local.ini"));
        QCOMPARE(Qafl::Settings::density(), Density::Comfortable);
    }

    void existingVaultUserKeepsComfortable()
    {
        auto dir = freshProfile();
        QVERIFY(dir);
        // Upgrading from the upstream app: no Qafl file yet, but vaults were opened before.
        config()->set(Config::LastDatabases, QStringList{dir->filePath("vault.kdbx")});
        auto second = std::make_unique<QTemporaryDir>();
        QVERIFY(second->isValid());
        config()->sync();
        QFile::copy(dir->filePath("keepassxc.ini"), second->filePath("keepassxc.ini"));
        QFile::copy(dir->filePath("local.ini"), second->filePath("local.ini"));
        Config::createConfigFromFile(second->filePath("keepassxc.ini"), second->filePath("local.ini"));
        QVERIFY(!config()->get(Config::LastDatabases).toStringList().isEmpty());
        QCOMPARE(Qafl::Settings::density(), Density::Comfortable);
    }

    void savedChoiceIsNeverChanged()
    {
        auto dir = std::make_unique<QTemporaryDir>();
        QVERIFY(dir->isValid());
        {
            QSettings old(qaflIni(*dir), QSettings::IniFormat);
            old.setValue("Appearance/Density", "compact");
            old.sync();
        }
        Config::createConfigFromFile(dir->filePath("keepassxc.ini"), dir->filePath("local.ini"));
        QCOMPARE(Qafl::Settings::density(), Density::Compact);
    }

    void migrationRunsOnce()
    {
        auto dir = freshProfile();
        QVERIFY(dir);
        QCOMPARE(Qafl::Settings::density(), Density::Balanced);
        // Opening a vault later must not flip a new install back to Comfortable.
        config()->set(Config::LastDatabases, QStringList{dir->filePath("vault.kdbx")});
        auto again = std::make_unique<QTemporaryDir>();
        QVERIFY(again->isValid());
        config()->sync();
        QFile::copy(dir->filePath("keepassxc.ini"), again->filePath("keepassxc.ini"));
        QFile::copy(dir->filePath("local.ini"), again->filePath("local.ini"));
        QFile::copy(qaflIni(*dir), qaflIni(*again));
        Config::createConfigFromFile(again->filePath("keepassxc.ini"), again->filePath("local.ini"));
        QCOMPARE(Qafl::Settings::density(), Density::Balanced);
    }

    void densityRoundTrips()
    {
        auto dir = freshProfile();
        QVERIFY(dir);
        for (auto value : {Density::Compact, Density::Comfortable, Density::Balanced}) {
            Qafl::Settings::setDensity(value);
            QCOMPARE(Qafl::Settings::density(), value);
        }
    }

    void balancedSitsBetweenTheOthers()
    {
        using namespace Qafl;
        QVERIFY(Metrics::ListRowCompact < Metrics::ListRowBalanced);
        QVERIFY(Metrics::ListRowBalanced < Metrics::ListRowComfortable);
        QVERIFY(Metrics::SidebarRowCompact < Metrics::SidebarRowBalanced);
        QVERIFY(Metrics::SidebarRowBalanced <= Metrics::SidebarRowComfortable);
        QVERIFY(Metrics::DetailFieldMinHeightBalanced < Metrics::DetailFieldMinHeightComfortable);
        QVERIFY(Metrics::SettingsRowMinHeightBalanced < Metrics::SettingsRowMinHeightComfortable);
    }
};

int main(int argc, char** argv)
{
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    TestQaflDefaults test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflDefaults.moc"
