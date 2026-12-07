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

#include "gui/styles/qafl/QaflUpdater.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class TestQaflUpdater : public QObject
{
    Q_OBJECT

private slots:
    void semverParsingAndComparison()
    {
        const auto v1 = Qafl::Updater::parseVersion(QStringLiteral("v1.2.3"));
        QVERIFY(v1.valid);
        QCOMPARE(v1.major, 1);
        QCOMPARE(v1.minor, 2);
        QCOMPARE(v1.patch, 3);
        QVERIFY(v1.prerelease.isEmpty());

        const auto beta1 = Qafl::Updater::parseVersion(QStringLiteral("0.1.0-beta.1"));
        QVERIFY(beta1.valid);
        QCOMPARE(beta1.prerelease, QStringLiteral("beta.1"));

        QVERIFY(!Qafl::Updater::parseVersion(QStringLiteral("not-a-version")).valid);
        QVERIFY(!Qafl::Updater::parseVersion(QStringLiteral("")).valid);

        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0-beta.1"), QStringLiteral("0.1.0-beta.2")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0-beta.2"), QStringLiteral("0.1.0-beta.10")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0-beta.10"), QStringLiteral("0.1.0")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0"), QStringLiteral("v1.0.0")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("2.8.0-qafl.1"), QStringLiteral("v2.8.0-qafl.2")));

        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("1.0.0"), QStringLiteral("1.0.0")));
        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("1.0.0"), QStringLiteral("1.0.0-beta.1")));
        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("2.0.0"), QStringLiteral("1.9.9")));
        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("1.0.0"), QStringLiteral("garbage")));
    }

    void httpsHostAllowlistEnforcement()
    {
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://api.github.com/repos/SHR1F/Qafl/releases/latest"))));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v1.0.0/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://objects.githubusercontent.com/github-production-release-asset/123"))));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://release-assets.githubusercontent.com/abc"))));

        // Reject plaintext HTTP, spoofed subdomains, userinfo, non-443 ports, and arbitrary hosts.
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("http://github.com/SHR1F/Qafl/releases/download/v1.0.0/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com.evil.example/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://evil.example/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://user@github.com/SHR1F/Qafl"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com:8443/SHR1F/Qafl"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("file:///C:/Temp/Qafl-Setup-1.0.0-x64.exe"))));
    }

    void parseGitHubReleaseJsonValidAndRejectedCases()
    {
        const QByteArray validJson = QByteArrayLiteral(
            "{"
            "\"tag_name\": \"v1.2.0\","
            "\"draft\": false,"
            "\"prerelease\": false,"
            "\"html_url\": \"https://github.com/SHR1F/Qafl/releases/tag/v1.2.0\","
            "\"body\": \"## What's New\\n- Faster unlock\\n- Auto-updater\","
            "\"assets\": ["
            "{\"name\": \"Qafl-Setup-1.2.0-x64.exe\", \"size\": 42000000,"
            " \"browser_download_url\": \"https://github.com/SHR1F/Qafl/releases/download/v1.2.0/Qafl-Setup-1.2.0-x64.exe\"},"
            "{\"name\": \"Qafl-1.2.0-win64-portable.zip\", \"size\": 45000000,"
            " \"browser_download_url\": \"https://github.com/SHR1F/Qafl/releases/download/v1.2.0/Qafl-1.2.0-win64-portable.zip\"},"
            "{\"name\": \"SHA256SUMS.txt\", \"size\": 210,"
            " \"browser_download_url\": \"https://github.com/SHR1F/Qafl/releases/download/v1.2.0/SHA256SUMS.txt\"}"
            "]}");

        QString err;
        const auto info = Qafl::Updater::parseGitHubReleaseJson(validJson, false, &err);
        QVERIFY2(info.isValid(), qPrintable(err));
        QCOMPARE(info.tagName, QStringLiteral("v1.2.0"));
        QCOMPARE(info.version, QStringLiteral("1.2.0"));
        QCOMPARE(info.installerName, QStringLiteral("Qafl-Setup-1.2.0-x64.exe"));
        QCOMPARE(info.installerSize, qint64(42000000));
        QVERIFY(info.releaseNotes.contains(QStringLiteral("Faster unlock")));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(info.installerUrl));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(info.checksumsUrl));

        // Draft release must be rejected.
        QByteArray draftJson = validJson;
        draftJson.replace("\"draft\": false", "\"draft\": true");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(draftJson, true, &err).isValid());

        // Prerelease rejected when allowPrerelease == false, accepted when true.
        QByteArray preJson = validJson;
        preJson.replace("\"prerelease\": false", "\"prerelease\": true");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(preJson, false, &err).isValid());
        QVERIFY(Qafl::Updater::parseGitHubReleaseJson(preJson, true, &err).isValid());

        // Missing SHA256SUMS.txt must be rejected (mandatory verification).
        QByteArray noSumsJson = validJson;
        noSumsJson.replace("SHA256SUMS.txt", "README.txt");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(noSumsJson, false, &err).isValid());

        // Untrusted asset download host must be rejected.
        QByteArray evilHostJson = validJson;
        evilHostJson.replace("https://github.com/SHR1F/Qafl/releases/download/v1.2.0/Qafl-Setup-1.2.0-x64.exe",
                             "https://evil.example/Qafl-Setup-1.2.0-x64.exe");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(evilHostJson, false, &err).isValid());
    }

    void sha256SumsParserAndStreamingVerification()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fileName = QStringLiteral("Qafl-Setup-1.2.0-x64.exe");
        const QString filePath = dir.filePath(fileName);

        const QByteArray payload = QByteArrayLiteral("Qafl verified installer payload bytes 0123456789")
                                       .repeated(2048);
        {
            QFile f(filePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(payload), payload.size());
        }

        const QString expectedHex =
            QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex()).toLower();

        const QByteArray sums = QStringLiteral(
                                    "# Official Qafl checksums\n"
                                    "%1  ./%2\n"
                                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa *Qafl-1.2.0-win64-portable.zip\n")
                                    .arg(expectedHex.toUpper(), fileName)
                                    .toUtf8();

        const auto parsed = Qafl::Updater::parseSha256Sums(sums);
        QCOMPARE(parsed.size(), 2);
        QCOMPARE(parsed.value(fileName), expectedHex);
        QCOMPARE(Qafl::Updater::computeFileSha256(filePath), expectedHex);

        QString err;
        QVERIFY2(Qafl::Updater::verifyInstallerSha256(filePath, fileName, sums, &err), qPrintable(err));

        // Tamper 1 byte in installer -> MUST fail verification!
        {
            QFile f(filePath);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.seek(128));
            QByteArray flipped = f.read(1);
            flipped[0] = static_cast<char>(flipped[0] ^ 0xFF);
            QVERIFY(f.seek(128));
            QCOMPARE(f.write(flipped), 1);
        }
        QVERIFY(!Qafl::Updater::verifyInstallerSha256(filePath, fileName, sums, &err));
        QVERIFY(!err.isEmpty());

        // Missing file entry in SHA256SUMS.txt -> MUST fail verification!
        QVERIFY(!Qafl::Updater::verifyInstallerSha256(filePath, QStringLiteral("Qafl-Setup-9.9.9-x64.exe"), sums, &err));
    }

    void updateDialogConstructsAndTransitionsCleanly()
    {
        Qafl::Updater::UpdateDialog dlg;
        dlg.showChecking();

        Qafl::Updater::ReleaseInfo info;
        info.version = QStringLiteral("1.1.1");
        info.tagName = QStringLiteral("v1.1.1");
        info.releaseNotes = QStringLiteral("### Notes\n- Fixed updater dialog crash");
        info.installerName = QStringLiteral("Qafl-Setup-1.1.1-x64.exe");
        info.installerUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v1.1.1/Qafl-Setup-1.1.1-x64.exe"));
        info.checksumsUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v1.1.1/SHA256SUMS.txt"));
        info.htmlUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/tag/v1.1.1"));

        dlg.showRelease(info);
        dlg.showUpToDate();
        dlg.showError(QStringLiteral("Network unreachable"));

        QEvent styleEvt(QEvent::StyleChange);
        QCoreApplication::sendEvent(&dlg, &styleEvt);
        QEvent palEvt(QEvent::PaletteChange);
        QCoreApplication::sendEvent(&dlg, &palEvt);
        QVERIFY(true);
    }
};

QTEST_MAIN(TestQaflUpdater)
#include "TestQaflUpdater.moc"
