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

#include "gui/qafl/updater/QaflUpdater.h"
#include "gui/qafl/updater/QaflUpdater_p.h"

#include "gui/qafl/updater/QaflReleaseKey.h"
#include "gui/qafl/updater/QaflReleaseSignature.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "gui/Icons.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslError>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <limits>

namespace Qafl::Updater
{
    using namespace detail;

    namespace detail
    {
        std::atomic<bool> g_allowLoopbackForTesting{false};
        std::atomic<qint64> g_chunkSizeForTesting{0};
        std::atomic<int> g_maxParallelForTesting{0};
        QList<QByteArray> g_trustedReleaseKeysForTesting; // GUI thread only
    }

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Updater)
        };
    }

    SemVer parseVersion(const QString& raw)
    {
        SemVer out;
        QString trimmed = raw.trimmed();
        if (trimmed.startsWith(QLatin1Char('v')) || trimmed.startsWith(QLatin1Char('V'))) {
            trimmed.remove(0, 1);
        }
        // Strip optional +build metadata (ignored for SemVer precedence).
        const qsizetype plusIdx = trimmed.indexOf(QLatin1Char('+'));
        if (plusIdx >= 0) {
            trimmed = trimmed.left(plusIdx);
        }

        static const QRegularExpression re(
            QStringLiteral("^(\\d+)\\.(\\d+)(?:\\.(\\d+))?(?:-([0-9A-Za-z.-]+))?$"));
        const auto match = re.match(trimmed);
        if (!match.hasMatch()) {
            return out;
        }
        bool okMajor = false;
        bool okMinor = false;
        bool okPatch = true;
        out.major = match.captured(1).toInt(&okMajor);
        out.minor = match.captured(2).toInt(&okMinor);
        if (!match.captured(3).isEmpty()) {
            out.patch = match.captured(3).toInt(&okPatch);
        }
        if (!okMajor || !okMinor || !okPatch) {
            return {};
        }
        out.prerelease = match.captured(4);
        out.valid = true;
        return out;
    }

    int compareVersions(const SemVer& a, const SemVer& b)
    {
        if (a.major != b.major) {
            return a.major < b.major ? -1 : 1;
        }
        if (a.minor != b.minor) {
            return a.minor < b.minor ? -1 : 1;
        }
        if (a.patch != b.patch) {
            return a.patch < b.patch ? -1 : 1;
        }
        return comparePrerelease(a.prerelease, b.prerelease);
    }

    bool isNewerVersion(const QString& currentVersion, const QString& candidateVersion)
    {
        const SemVer cur = parseVersion(currentVersion);
        const SemVer cand = parseVersion(candidateVersion);
        if (!cur.valid || !cand.valid) {
            return false;
        }
        return compareVersions(cur, cand) < 0;
    }

    bool isAllowedDownloadUrl(const QUrl& url)
    {
        if (isLoopbackTestingUrl(url)) {
            return true;
        }
        if (!url.isValid() || url.isRelative()) {
            return false;
        }
        if (url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) {
            return false;
        }
        if (!url.userInfo().isEmpty()) {
            return false;
        }
        if (url.port() != -1 && url.port() != 443) {
            return false;
        }
        const QString host = url.host().toLower();
        for (const char* allowed : AllowedHosts) {
            if (host == QLatin1String(allowed)) {
                return true;
            }
        }
        return false;
    }

    void setAllowLoopbackForTesting(bool allow)
    {
        g_allowLoopbackForTesting.store(allow);
    }

    void setChunkSizeForTesting(qint64 chunkSizeBytes)
    {
        g_chunkSizeForTesting.store(chunkSizeBytes);
    }

    void setTrustedReleaseKeysForTesting(const QList<QByteArray>& keysBase64)
    {
        g_trustedReleaseKeysForTesting = keysBase64;
    }

    QList<QByteArray> trustedReleaseKeys()
    {
        if (QStandardPaths::isTestModeEnabled() && !g_trustedReleaseKeysForTesting.isEmpty()) {
            return g_trustedReleaseKeysForTesting;
        }
        return pinnedReleaseKeys();
    }

    bool releaseKeyConfigured()
    {
        return !trustedReleaseKeys().isEmpty();
    }

    void setMaxParallelDownloadsForTesting(int maxWorkers)
    {
        g_maxParallelForTesting.store(maxWorkers);
    }

    ReleaseInfo parseGitHubReleaseJson(const QByteArray& json, bool allowPrerelease, QString* errorOut)
    {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            if (errorOut) {
                *errorOut = Text::tr("Invalid release metadata received from GitHub.");
            }
            return {};
        }
        const QJsonObject obj = doc.object();
        ReleaseInfo info;
        info.draft = obj.value(QLatin1String("draft")).toBool(false);
        info.prerelease = obj.value(QLatin1String("prerelease")).toBool(false);
        if (info.draft) {
            if (errorOut) {
                *errorOut = Text::tr("Release is a draft.");
            }
            return {};
        }
        if (info.prerelease && !allowPrerelease) {
            if (errorOut) {
                *errorOut = Text::tr("Release is a pre-release.");
            }
            return {};
        }

        info.tagName = obj.value(QLatin1String("tag_name")).toString().trimmed();
        const SemVer parsed = parseVersion(info.tagName);
        if (!parsed.valid) {
            if (errorOut) {
                *errorOut = Text::tr("Release version tag is invalid.");
            }
            return {};
        }
        info.version = info.tagName.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)
                           ? info.tagName.mid(1)
                           : info.tagName;
        info.releaseNotes = obj.value(QLatin1String("body")).toString().trimmed();

        const QUrl htmlUrl(obj.value(QLatin1String("html_url")).toString().trimmed(), QUrl::StrictMode);
        if (isAllowedDownloadUrl(htmlUrl)) {
            info.htmlUrl = htmlUrl;
        } else {
            info.htmlUrl = QUrl(QString::fromLatin1(ReleasesWebUrl));
        }

        const QJsonArray assets = obj.value(QLatin1String("assets")).toArray();
        for (const QJsonValue& val : assets) {
            if (!val.isObject()) {
                continue;
            }
            const QJsonObject asset = val.toObject();
            const QString name = sanitizeFileName(asset.value(QLatin1String("name")).toString());
            const QUrl downloadUrl(asset.value(QLatin1String("browser_download_url")).toString().trimmed(),
                                   QUrl::StrictMode);
            if (name.isEmpty() || !isAllowedDownloadUrl(downloadUrl)) {
                continue;
            }
            const QString lower = name.toLower();
            if (lower.startsWith(QLatin1String("qafl-setup-")) && lower.endsWith(QLatin1String("-x64.exe"))) {
                info.installerName = name;
                info.installerUrl = downloadUrl;
                info.installerSize = static_cast<qint64>(asset.value(QLatin1String("size")).toDouble(0));
            } else if (lower == QLatin1String("sha256sums.txt")) {
                info.checksumsUrl = downloadUrl;
            } else if (lower == QLatin1String("sha256sums.txt.sig")) {
                info.checksumsSignatureUrl = downloadUrl;
            }
        }

        if (!info.isValid()) {
            if (errorOut) {
                *errorOut = Text::tr("Release is missing a verified Windows installer or SHA256SUMS.txt.");
            }
            return {};
        }
        return info;
    }

    QHash<QString, QString> parseSha256Sums(const QByteArray& data)
    {
        QHash<QString, QString> sums;
        const QString text = QString::fromUtf8(data);
        const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        static const QRegularExpression lineRe(QStringLiteral("^\\s*([0-9A-Fa-f]{64})\\s+\\*?(.+?)\\s*$"));
        for (const QString& rawLine : lines) {
            const QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const auto match = lineRe.match(line);
            if (!match.hasMatch()) {
                continue;
            }
            const QString digest = match.captured(1).toLower();
            QString name = match.captured(2).trimmed();
            if (name.startsWith(QLatin1String("./"))) {
                name = name.mid(2);
            }
            name = sanitizeFileName(name);
            if (!name.isEmpty() && isHex64(digest)) {
                sums.insert(name, digest);
            }
        }
        return sums;
    }

    QString computeFileSha256(const QString& filePath, QString* errorOut)
    {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorOut) {
                *errorOut = Text::tr("Could not read downloaded installer for verification.");
            }
            return {};
        }
        QCryptographicHash hasher(QCryptographicHash::Sha256);
        QByteArray buffer;
        buffer.resize(HashChunkSize);
        while (!file.atEnd()) {
            const qint64 read = file.read(buffer.data(), buffer.size());
            if (read < 0) {
                if (errorOut) {
                    *errorOut = Text::tr("Error while reading downloaded installer for verification.");
                }
                return {};
            }
            if (read > 0) {
                hasher.addData(QByteArrayView(buffer.constData(), read));
            }
        }
        return QString::fromLatin1(hasher.result().toHex()).toLower();
    }

    bool verifyInstallerSha256(const QString& filePath,
                               const QString& expectedFileName,
                               const QByteArray& sha256SumsData,
                               QString* errorOut)
    {
        const QString safeName = sanitizeFileName(expectedFileName);
        if (safeName.isEmpty()) {
            if (errorOut) {
                *errorOut = Text::tr("Invalid installer filename.");
            }
            return false;
        }
        const QHash<QString, QString> sums = parseSha256Sums(sha256SumsData);
        const QString expectedHash = sums.value(safeName);
        if (!isHex64(expectedHash)) {
            if (errorOut) {
                *errorOut = Text::tr("SHA256SUMS.txt does not contain a checksum for %1.").arg(safeName);
            }
            return false;
        }
        const QString actualHash = computeFileSha256(filePath, errorOut);
        if (!isHex64(actualHash)) {
            return false;
        }
        if (!constantTimeHexEqual(expectedHash.toLatin1(), actualHash.toLatin1())) {
            if (errorOut) {
                *errorOut = Text::tr("Security verification failed: the downloaded installer checksum does not match.");
            }
            return false;
        }
        return true;
    }

    bool mayInstallAutomatically(bool releaseKeyConfigured, bool signatureValid)
    {
        return releaseKeyConfigured && signatureValid;
    }

    QString currentAppVersion()
    {
        return QStringLiteral(QAFL_VERSION);
    }

    QString skippedVersion()
    {
        const QString path = updaterSettingsPath();
        if (path.isEmpty()) {
            return {};
        }
        QSettings ini(path, QSettings::IniFormat);
        return ini.value(QStringLiteral("Updater/SkippedVersion")).toString().trimmed();
    }

    void setSkippedVersion(const QString& version)
    {
        const QString path = updaterSettingsPath();
        if (path.isEmpty()) {
            return;
        }
        QSettings ini(path, QSettings::IniFormat);
        if (version.trimmed().isEmpty()) {
            ini.remove(QStringLiteral("Updater/SkippedVersion"));
        } else {
            ini.setValue(QStringLiteral("Updater/SkippedVersion"), version.trimmed());
        }
    }
} // namespace Qafl::Updater
