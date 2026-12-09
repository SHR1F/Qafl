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
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Updater)
        };

        using namespace std::chrono_literals;

        constexpr int MaxRedirects = 5;
        constexpr qint64 MaxChecksumsBytes = 1024 * 1024; // 1 MiB safety cap
        constexpr qint64 MaxChecksumsSignatureBytes = 1024 * 64; // 64 KiB safety cap
        constexpr qint64 MaxReleaseJsonBytes = 2 * 1024 * 1024; // 2 MiB safety cap
        constexpr qint64 HashChunkSize = 64 * 1024;
        constexpr int DefaultMaxParallelDownloads = 32;
        constexpr qint64 DefaultChunkSizeBytes = 256 * 1024;
        constexpr int MaxChunkRetries = 4;
        constexpr auto WorkerStallTimeout = 15s;
        constexpr auto SingleStreamTimeout = 60s;
        constexpr auto DefaultRequestTimeout = 30s;
        constexpr auto TailHedgeInterval = 1s;
        constexpr auto RetryBackoffDelay = 150ms;
        constexpr qint64 HedgeHalfThresholdMs = 4000;
        constexpr qint64 HedgeMaxThresholdMs = 8000;
        constexpr qint64 ProgressThrottleMs = 100;

        std::atomic<bool> g_allowLoopbackForTesting{false};
        std::atomic<qint64> g_chunkSizeForTesting{0};
        std::atomic<int> g_maxParallelForTesting{0};
        QList<QByteArray> g_trustedReleaseKeysForTesting; // GUI thread only

        qint64 effectiveChunkSize()
        {
            if (QStandardPaths::isTestModeEnabled()) {
                const qint64 overrideSize = g_chunkSizeForTesting.load();
                if (overrideSize > 0) {
                    return std::clamp<qint64>(overrideSize, 1024, 8 * 1024 * 1024);
                }
            }
            return DefaultChunkSizeBytes;
        }

        int effectiveMaxWorkers()
        {
            if (QStandardPaths::isTestModeEnabled()) {
                const int overrideWorkers = g_maxParallelForTesting.load();
                if (overrideWorkers > 0) {
                    return std::clamp(overrideWorkers, 1, 64);
                }
            }
            return DefaultMaxParallelDownloads;
        }

        bool isLoopbackTestingUrl(const QUrl& url)
        {
            if (!QStandardPaths::isTestModeEnabled() || !g_allowLoopbackForTesting.load()) {
                return false;
            }
            if (!url.isValid() || url.isRelative() || !url.userInfo().isEmpty()) {
                return false;
            }
            if (url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) != 0) {
                return false;
            }
            const QString host = url.host().toLower();
            return host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost")
                   || host == QLatin1String("::1");
        }

        bool validateContentRangeHeader(const QByteArray& rawHeader,
                                        qint64 expectedStart,
                                        qint64 expectedEnd,
                                        qint64 expectedTotal)
        {
            static const QRegularExpression re(QStringLiteral("^bytes\\s+(\\d+)-(\\d+)/(\\d+)$"),
                                               QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch match = re.match(QString::fromLatin1(rawHeader).trimmed());
            if (!match.hasMatch()) {
                return false;
            }
            bool okStart = false;
            bool okEnd = false;
            bool okTotal = false;
            const qint64 start = match.captured(1).toLongLong(&okStart);
            const qint64 end = match.captured(2).toLongLong(&okEnd);
            const qint64 total = match.captured(3).toLongLong(&okTotal);
            return okStart && okEnd && okTotal && start == expectedStart && end == expectedEnd
                   && total == expectedTotal;
        }

        constexpr std::array<const char*, 5> AllowedHosts = {
            "api.github.com",
            "github.com",
            "objects.githubusercontent.com",
            "release-assets.githubusercontent.com",
            "github-releases.githubusercontent.com",
        };

        QString updaterSettingsPath()
        {
            const QString configFile = config() ? config()->getFileName() : QString();
            if (configFile.isEmpty()) {
                return {};
            }
            return QFileInfo(configFile).dir().filePath(QStringLiteral("qafl.ini"));
        }

        bool isHex64(const QString& value)
        {
            if (value.size() != 64) {
                return false;
            }
            for (const auto ch : value) {
                const ushort u = ch.unicode();
                const bool ok = (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F');
                if (!ok) {
                    return false;
                }
            }
            return true;
        }

        bool constantTimeHexEqual(const QByteArray& a, const QByteArray& b)
        {
            if (a.size() != b.size()) {
                return false;
            }
            unsigned char diff = 0;
            for (qsizetype i = 0; i < a.size(); ++i) {
                diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
            }
            return diff == 0;
        }

        int comparePrerelease(const QString& a, const QString& b)
        {
            if (a == b) {
                return 0;
            }
            // Release without prerelease tag is strictly newer than any prerelease of the same version.
            if (a.isEmpty()) {
                return 1;
            }
            if (b.isEmpty()) {
                return -1;
            }
            const QStringList aParts = a.split(QLatin1Char('.'), Qt::SkipEmptyParts);
            const QStringList bParts = b.split(QLatin1Char('.'), Qt::SkipEmptyParts);
            const qsizetype common = (std::min)(aParts.size(), bParts.size());
            for (qsizetype i = 0; i < common; ++i) {
                if (aParts[i] == bParts[i]) {
                    continue;
                }
                bool aIsNum = false;
                bool bIsNum = false;
                const qulonglong aNum = aParts[i].toULongLong(&aIsNum);
                const qulonglong bNum = bParts[i].toULongLong(&bIsNum);
                if (aIsNum && bIsNum) {
                    return aNum < bNum ? -1 : 1;
                }
                if (aIsNum != bIsNum) {
                    // SemVer 2.0.0: numeric identifiers always have lower precedence than non-numeric.
                    return aIsNum ? -1 : 1;
                }
                const int cmp = QString::compare(aParts[i], bParts[i], Qt::CaseSensitive);
                if (cmp != 0) {
                    return cmp < 0 ? -1 : 1;
                }
            }
            if (aParts.size() == bParts.size()) {
                return 0;
            }
            return aParts.size() < bParts.size() ? -1 : 1;
        }

        QString formatBytes(qint64 bytes)
        {
            if (bytes < 0) {
                return {};
            }
            constexpr double MiB = 1024.0 * 1024.0;
            constexpr double KiB = 1024.0;
            if (bytes >= 1024 * 1024) {
                return Text::tr("%1 MB").arg(QString::number(bytes / MiB, 'f', 1));
            }
            return Text::tr("%1 KB").arg(QString::number(bytes / KiB, 'f', 0));
        }

        QString formatSpeed(double bytesPerSec)
        {
            if (bytesPerSec < 1024.0) {
                return {};
            }
            constexpr double MiB = 1024.0 * 1024.0;
            constexpr double KiB = 1024.0;
            if (bytesPerSec >= MiB) {
                return Text::tr("%1 MB/s").arg(QString::number(bytesPerSec / MiB, 'f', 1));
            }
            return Text::tr("%1 KB/s").arg(QString::number(bytesPerSec / KiB, 'f', 0));
        }

        QString sanitizeFileName(const QString& rawName)
        {
            const QString base = QFileInfo(rawName).fileName();
            if (base.isEmpty() || base == QLatin1String(".") || base == QLatin1String("..")
                || base.contains(QLatin1Char('/')) || base.contains(QLatin1Char('\\'))) {
                return {};
            }
            return base;
        }

        QNetworkRequest makeGitHubRequest(const QUrl& url,
                                          const QByteArray& acceptHeader,
                                          std::chrono::milliseconds timeout = DefaultRequestTimeout)
        {
            QNetworkRequest request(url);
            request.setHeader(QNetworkRequest::UserAgentHeader,
                              QStringLiteral("Qafl/%1").arg(currentAppVersion()));
            if (!acceptHeader.isEmpty()) {
                request.setRawHeader("Accept", acceptHeader);
            }
            // Enforce manual redirects so every hop is checked against isAllowedDownloadUrl().
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
            request.setTransferTimeout(timeout);
            return request;
        }
    } // namespace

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

    // -------------------------------------------------------------------------------------------------------------
    // Manager

    Manager* Manager::instance()
    {
        static Manager* s_instance = nullptr;
        if (!s_instance) {
            s_instance = new Manager(QCoreApplication::instance());
        }
        return s_instance;
    }

    Manager::Manager(QObject* parent)
        : QObject(parent)
        , m_nam(new QNetworkAccessManager(this))
        , m_hedgeTimer(new QTimer(this))
    {
        qRegisterMetaType<ReleaseInfo>("Qafl::Updater::ReleaseInfo");
        // Strictly reject any TLS certificate error (never call ignoreSslErrors()).
        connect(m_nam, &QNetworkAccessManager::sslErrors, this, [](QNetworkReply* reply, const QList<QSslError>&) {
            if (reply) {
                reply->abort();
            }
        });
        m_hedgeTimer->setInterval(TailHedgeInterval);
        connect(m_hedgeTimer, &QTimer::timeout, this, &Manager::scheduleTailHedgeCheck);
    }

    Manager::~Manager()
    {
        cancelDownload();
        if (m_checkReply) {
            m_checkReply->disconnect(this);
            m_checkReply->abort();
            m_checkReply->deleteLater();
        }
    }

    bool Manager::isChecking() const
    {
        return !m_checkReply.isNull();
    }

    bool Manager::isDownloading() const
    {
        return m_downloadInProgress || !m_downloadReply.isNull() || !m_workers.empty();
    }

    void Manager::checkForUpdates(bool manual)
    {
        if (m_checkReply) {
            if (manual) {
                m_checkManual = true;
            }
            return;
        }
        if (!manual && config()) {
            const quint64 nextCheck = config()->get(Config::GUI_CheckForUpdatesNextCheck).toULongLong();
            if (Clock::currentSecondsSinceEpoch() < nextCheck) {
                return;
            }
        }
        m_checkManual = manual;
        const QUrl url(QString::fromLatin1(LatestReleaseApiUrl), QUrl::StrictMode);
        startGetWithSafeRedirects(url, MaxRedirects, QByteArrayLiteral("application/vnd.github+json"), RequestKind::Check);
    }

    void Manager::downloadAndVerify(const ReleaseInfo& info)
    {
        if (isDownloading()) {
            return;
        }
        if (!info.isValid() || !isAllowedDownloadUrl(info.installerUrl) || !isAllowedDownloadUrl(info.checksumsUrl)) {
            emit downloadFailed(Text::tr("Update source URL failed security validation."));
            return;
        }
        ++m_downloadSessionId;
        m_downloadInProgress = true;
        m_activeRelease = info;
        m_resolvedInstallerUrl.clear();
        m_checksumsBytes.clear();
        m_checksumsSignatureBytes.clear();
        m_checksumsSignaturePending = false;
        m_expectedTotalSize = 0;
        m_committedBytes = 0;
        m_lastEmittedProgress = -1;
        m_completedChunks = 0;
        m_reResolvedExpiredUrl = false;
        m_chunks.clear();
        abortAllWorkers();
        cleanupTempDownload(true);

        // Step 1: Fetch SHA256SUMS.txt before downloading the binary.
        startGetWithSafeRedirects(
            info.checksumsUrl, MaxRedirects, QByteArrayLiteral("application/octet-stream"), RequestKind::Checksums);
    }

    void Manager::cancelDownload()
    {
        ++m_downloadSessionId;
        m_downloadInProgress = false;
        if (m_downloadReply) {
            m_downloadReply->disconnect(this);
            m_downloadReply->abort();
            m_downloadReply->deleteLater();
            m_downloadReply.clear();
        }
        abortAllWorkers();
        m_chunks.clear();
        m_resolvedInstallerUrl.clear();
        m_expectedTotalSize = 0;
        m_committedBytes = 0;
        m_lastEmittedProgress = -1;
        m_completedChunks = 0;
        m_reResolvedExpiredUrl = false;
        cleanupTempDownload(true);
        m_checksumsBytes.clear();
        m_checksumsSignatureBytes.clear();
        m_checksumsSignaturePending = false;
    }

    bool Manager::launchVerifiedInstaller(const QString& verifiedInstallerPath, QString* errorOut)
    {
        const QFileInfo fi(verifiedInstallerPath);
        if (!fi.exists() || !fi.isFile() || !fi.fileName().endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) {
            if (errorOut) {
                *errorOut = Text::tr("Verified installer file could not be found.");
            }
            return false;
        }
        const QStringList args{
            QStringLiteral("/SILENT"),
            QStringLiteral("/CLOSEAPPLICATIONS"),
            QStringLiteral("/RESTARTAPPLICATIONS"),
        };
        if (!QProcess::startDetached(fi.absoluteFilePath(), args)) {
            if (errorOut) {
                *errorOut = Text::tr("Could not launch the Qafl installer.");
            }
            return false;
        }
        return true;
    }

    void Manager::startGetWithSafeRedirects(const QUrl& url,
                                            int redirectsLeft,
                                            const QByteArray& acceptHeader,
                                            RequestKind kind)
    {
        const quint64 sessionId = m_downloadSessionId;
        if (!isAllowedDownloadUrl(url)) {
            const QString err = Text::tr("Blocked redirect to an untrusted update server.");
            if (kind == RequestKind::Check) {
                emit checkFailed(err, m_checkManual);
            } else if (sessionId == m_downloadSessionId) {
                m_downloadInProgress = false;
                ++m_downloadSessionId;
                abortAllWorkers();
                m_chunks.clear();
                cleanupTempDownload(true);
                emit downloadFailed(err);
            }
            return;
        }

        const auto timeout = (kind == RequestKind::Installer) ? SingleStreamTimeout : DefaultRequestTimeout;
        QNetworkRequest request = makeGitHubRequest(url, acceptHeader, timeout);
        if (kind == RequestKind::InstallerProbe || kind == RequestKind::Installer) {
            request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
            request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        }

        QNetworkReply* reply = (kind == RequestKind::InstallerProbe) ? m_nam->head(request) : m_nam->get(request);
        if (kind == RequestKind::Check) {
            m_checkReply = reply;
        } else {
            m_downloadReply = reply;
            if (kind == RequestKind::Installer) {
                connect(reply, &QNetworkReply::readyRead, this, &Manager::handleInstallerReadyRead);
                connect(reply, &QNetworkReply::downloadProgress, this, &Manager::downloadProgress);
            }
        }

        connect(reply,
                &QNetworkReply::finished,
                this,
                [this, reply, redirectsLeft, acceptHeader, kind, sessionId] {
                    if (kind != RequestKind::Check && (sessionId != m_downloadSessionId || !m_downloadInProgress)) {
                        if (m_downloadReply == reply) {
                            m_downloadReply.clear();
                        }
                        reply->deleteLater();
                        return;
                    }

                    const QVariant redirectAttr = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
                    if (redirectAttr.isValid() && reply->error() == QNetworkReply::NoError) {
                        const QUrl target = reply->url().resolved(redirectAttr.toUrl());
                        if (kind == RequestKind::Check) {
                            m_checkReply.clear();
                        } else {
                            m_downloadReply.clear();
                            if (kind == RequestKind::Installer && m_downloadFile.isOpen()) {
                                m_downloadFile.resize(0);
                                m_downloadFile.seek(0);
                            }
                        }
                        reply->deleteLater();
                        if (redirectsLeft <= 0) {
                            const QString err = Text::tr("Too many redirects while contacting GitHub.");
                            if (kind == RequestKind::Check) {
                                emit checkFailed(err, m_checkManual);
                            } else {
                                m_downloadInProgress = false;
                                ++m_downloadSessionId;
                                abortAllWorkers();
                                m_chunks.clear();
                                cleanupTempDownload(true);
                                emit downloadFailed(err);
                            }
                            return;
                        }
                        startGetWithSafeRedirects(target, redirectsLeft - 1, acceptHeader, kind);
                        return;
                    }

                    if (kind == RequestKind::Check) {
                        handleCheckReply(reply);
                    } else if (kind == RequestKind::Checksums) {
                        handleChecksumsReply(reply);
                    } else if (kind == RequestKind::ChecksumsSignature) {
                        handleChecksumsSignatureReply(reply);
                    } else if (kind == RequestKind::InstallerProbe) {
                        handleInstallerProbeReply(reply, redirectsLeft);
                    } else {
                        handleInstallerFinished(reply);
                    }
                });
    }

    void Manager::handleCheckReply(QNetworkReply* reply)
    {
        m_checkReply.clear();
        const bool manual = m_checkManual;
        const auto error = reply->error();
        const QByteArray payload = (error == QNetworkReply::NoError) ? reply->read(MaxReleaseJsonBytes + 1) : QByteArray();
        reply->deleteLater();

        if (error != QNetworkReply::NoError) {
            emit checkFailed(Text::tr("Could not reach GitHub to check for updates."), manual);
            return;
        }
        if (payload.size() > MaxReleaseJsonBytes) {
            emit checkFailed(Text::tr("Release metadata exceeded maximum allowed size."), manual);
            return;
        }

        if (config()) {
            // Re-check automatically after 24 hours.
            config()->set(Config::GUI_CheckForUpdatesNextCheck,
                          Clock::currentDateTime().addDays(1).toSecsSinceEpoch());
        }

        const bool includeBetas = config() && config()->get(Config::GUI_CheckForUpdatesIncludeBetas).toBool();
        QString parseErr;
        const ReleaseInfo info = parseGitHubReleaseJson(payload, includeBetas, &parseErr);
        if (!info.isValid()) {
            if (!manual) {
                emit noUpdateAvailable(false);
            } else {
                emit checkFailed(parseErr.isEmpty() ? Text::tr("No compatible Windows release found.") : parseErr, true);
            }
            return;
        }

        if (!isNewerVersion(currentAppVersion(), info.version)) {
            emit noUpdateAvailable(manual);
            return;
        }

        if (!manual && !skippedVersion().isEmpty() && skippedVersion() == info.version) {
            emit noUpdateAvailable(false);
            return;
        }

        // Automatic installation remains refused until a real release key is
        // pinned (see mayInstallAutomatically); the dialog offers manual update.
        emit updateAvailable(info, manual);
    }

    void Manager::handleChecksumsReply(QNetworkReply* reply)
    {
        m_downloadReply.clear();
        const auto error = reply->error();
        const QByteArray data = (error == QNetworkReply::NoError) ? reply->read(MaxChecksumsBytes + 1) : QByteArray();
        reply->deleteLater();

        if (error != QNetworkReply::NoError || data.isEmpty() || data.size() > MaxChecksumsBytes) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Could not download SHA256SUMS.txt for security verification."));
            return;
        }

        const QHash<QString, QString> sums = parseSha256Sums(data);
        if (!sums.contains(m_activeRelease.installerName)) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(
                Text::tr("SHA256SUMS.txt does not list a checksum for %1.").arg(m_activeRelease.installerName));
            return;
        }
        m_checksumsBytes = data;

        // Step 1b: fetch the Ed25519 signature over SHA256SUMS.txt and verify it
        // against a pinned key before trusting any checksum in the file.
        if (!releaseKeyConfigured() || !m_activeRelease.checksumsSignatureUrl.isValid()
            || !isAllowedDownloadUrl(m_activeRelease.checksumsSignatureUrl)) {
            failUnverifiedUpdate();
            return;
        }
        m_checksumsSignaturePending = true;
        startGetWithSafeRedirects(m_activeRelease.checksumsSignatureUrl,
                                  MaxRedirects,
                                  QByteArrayLiteral("text/plain"),
                                  RequestKind::ChecksumsSignature);
    }

    void Manager::failUnverifiedUpdate()
    {
        m_downloadInProgress = false;
        ++m_downloadSessionId;
        cleanupTempDownload(true);
        emit downloadFailed(Text::tr("This update could not be verified, so Qafl will not install it automatically."));
    }

    void Manager::beginInstallerDownload()
    {
        const QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        const QDir updatesDir(QDir(baseDir).filePath(QStringLiteral("updates")));
        if (!updatesDir.exists() && !updatesDir.mkpath(QStringLiteral("."))) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Could not create temporary update folder."));
            return;
        }
        const QString safeName = sanitizeFileName(m_activeRelease.installerName);
        if (safeName.isEmpty()) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Invalid installer filename."));
            return;
        }
        m_downloadFilePath = updatesDir.filePath(safeName);
        QFile::remove(m_downloadFilePath);

        // Step 2: Probe redirects, total content length, and HTTP byte-range support via HEAD.
        startGetWithSafeRedirects(m_activeRelease.installerUrl,
                                  MaxRedirects,
                                  QByteArrayLiteral("application/octet-stream"),
                                  RequestKind::InstallerProbe);
    }

    void Manager::handleChecksumsSignatureReply(QNetworkReply* reply)
    {
        m_downloadReply.clear();
        const auto error = reply->error();
        const QByteArray data =
            (error == QNetworkReply::NoError) ? reply->read(MaxChecksumsSignatureBytes + 1) : QByteArray();
        reply->deleteLater();
        m_checksumsSignaturePending = false;

        if (error != QNetworkReply::NoError || data.isEmpty() || data.size() > MaxChecksumsSignatureBytes) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(
                Text::tr("This update could not be verified, so Qafl will not install it automatically."));
            return;
        }

        m_checksumsSignatureBytes = data.trimmed();
        QString signatureError;
        const QList<QByteArray> trustedKeys = trustedReleaseKeys();
        const bool signatureValid =
            verifySumsSignature(m_checksumsBytes, m_checksumsSignatureBytes, trustedKeys, &signatureError);
        if (!mayInstallAutomatically(!trustedKeys.isEmpty(), signatureValid)) {
            failUnverifiedUpdate();
            return;
        }

        beginInstallerDownload();
    }

    void Manager::handleInstallerProbeReply(QNetworkReply* reply, int redirectsLeft)
    {
        m_downloadReply.clear();
        const auto error = reply->error();
        const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QUrl resolvedUrl = reply->url();
        const qint64 contentLength = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        const QByteArray acceptRanges = reply->rawHeader("Accept-Ranges").trimmed().toLower();
        reply->deleteLater();

        if (!m_downloadInProgress) {
            return;
        }

        if (error == QNetworkReply::SslHandshakeFailedError) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Download failed. Please check your connection and try again."));
            return;
        }

        const qint64 chunkSize = effectiveChunkSize();
        const bool supportsRanges = acceptRanges.contains("bytes") && !acceptRanges.contains("none");
        if (error == QNetworkReply::NoError && statusCode >= 200 && statusCode < 300
            && isAllowedDownloadUrl(resolvedUrl) && supportsRanges && contentLength >= chunkSize * 2) {
            startParallelInstallerDownload(resolvedUrl, contentLength);
            return;
        }

        const QUrl fallbackUrl = isAllowedDownloadUrl(resolvedUrl) ? resolvedUrl : m_activeRelease.installerUrl;
        const int fallbackRedirects = isAllowedDownloadUrl(resolvedUrl) ? (std::max)(redirectsLeft, 1) : MaxRedirects;
        startSingleStreamInstallerDownload(fallbackUrl, fallbackRedirects);
    }

    void Manager::startSingleStreamInstallerDownload(const QUrl& url, int redirectsLeft)
    {
        if (!m_downloadInProgress) {
            return;
        }
        abortAllWorkers();
        m_chunks.clear();
        if (m_downloadFile.isOpen()) {
            m_downloadFile.close();
        }
        QFile::remove(m_downloadFilePath);
        m_downloadFile.setFileName(m_downloadFilePath);
        if (!m_downloadFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Could not create temporary installer file."));
            return;
        }

        startGetWithSafeRedirects(
            url, redirectsLeft, QByteArrayLiteral("application/octet-stream"), RequestKind::Installer);
    }

    void Manager::startParallelInstallerDownload(const QUrl& url, qint64 totalSize)
    {
        if (!m_downloadInProgress || totalSize <= 0 || !isAllowedDownloadUrl(url)) {
            startSingleStreamInstallerDownload(url.isValid() ? url : m_activeRelease.installerUrl, MaxRedirects);
            return;
        }

        if (m_downloadFile.isOpen()) {
            m_downloadFile.close();
        }
        QFile::remove(m_downloadFilePath);
        m_downloadFile.setFileName(m_downloadFilePath);
        if (!m_downloadFile.open(QIODevice::ReadWrite | QIODevice::Truncate) || !m_downloadFile.resize(totalSize)) {
            startSingleStreamInstallerDownload(url, MaxRedirects);
            return;
        }

        m_resolvedInstallerUrl = url;
        m_expectedTotalSize = totalSize;
        m_committedBytes = 0;
        m_lastEmittedProgress = -1;
        m_completedChunks = 0;
        m_reResolvedExpiredUrl = false;
        m_chunks.clear();

        const qint64 chunkSize = effectiveChunkSize();
        for (qint64 offset = 0; offset < totalSize; offset += chunkSize) {
            DownloadChunk chunk;
            chunk.start = offset;
            chunk.end = (std::min)(offset + chunkSize - 1, totalSize - 1);
            m_chunks.push_back(chunk);
        }

        const int workerCount = (std::min)(effectiveMaxWorkers(), static_cast<int>(m_chunks.size()));
        m_workers.resize(static_cast<size_t>(workerCount));
        m_sessionClock.restart();
        m_progressThrottle.restart();
        emitParallelProgress(true);

        const quint64 sessionId = m_downloadSessionId;
        for (int i = 0; i < workerCount; ++i) {
            m_workers[static_cast<size_t>(i)].nam = new QNetworkAccessManager(this);
            connect(m_workers[static_cast<size_t>(i)].nam,
                    &QNetworkAccessManager::sslErrors,
                    this,
                    [](QNetworkReply* reply, const QList<QSslError>&) {
                        if (reply) {
                            reply->abort();
                        }
                    });
            assignNextChunkToWorker(i, sessionId);
        }
    }

    void Manager::assignNextChunkToWorker(int workerIdx, quint64 sessionId)
    {
        if (sessionId != m_downloadSessionId || !m_downloadInProgress || workerIdx < 0
            || workerIdx >= static_cast<int>(m_workers.size())) {
            return;
        }
        if (m_completedChunks >= m_chunks.size()) {
            finishAndVerifyDownloadedFile();
            return;
        }

        QVector<int> inFlightCounts(m_chunks.size(), 0);
        for (int i = 0; i < static_cast<int>(m_workers.size()); ++i) {
            const ChunkWorker& w = m_workers[static_cast<size_t>(i)];
            if (w.chunkIndex >= 0 && w.chunkIndex < m_chunks.size() && !w.reply.isNull()) {
                inFlightCounts[w.chunkIndex] += 1;
            }
        }

        int chosenIdx = -1;
        for (int idx = 0; idx < m_chunks.size(); ++idx) {
            if (!m_chunks[idx].done && inFlightCounts[idx] == 0) {
                chosenIdx = idx;
                break;
            }
        }

        // Tail hedging: only when zero unclaimed chunks remain, allow at most 1 backup worker
        // on a slow active chunk so a single throttled socket cannot hold back the final few KB.
        if (chosenIdx < 0) {
            const qint64 nowMs = m_sessionClock.elapsed();
            qint64 leastReceived = (std::numeric_limits<qint64>::max)();
            for (const ChunkWorker& other : m_workers) {
                if (other.chunkIndex < 0 || other.chunkIndex >= m_chunks.size() || other.reply.isNull()
                    || other.abortedByWinner) {
                    continue;
                }
                const int idx = other.chunkIndex;
                if (m_chunks[idx].done || inFlightCounts[idx] != 1) {
                    continue;
                }
                const qint64 ageMs = nowMs - other.startedAtMs;
                const bool slowTail =
                    (ageMs >= HedgeHalfThresholdMs && other.receivedInChunk < (other.expectedInChunk / 2))
                    || ageMs >= HedgeMaxThresholdMs;
                if (slowTail && other.receivedInChunk < leastReceived) {
                    leastReceived = other.receivedInChunk;
                    chosenIdx = idx;
                }
            }
        }

        if (chosenIdx < 0) {
            m_workers[static_cast<size_t>(workerIdx)].chunkIndex = -1;
            if (m_hedgeTimer && !m_hedgeTimer->isActive()) {
                m_hedgeTimer->start();
            }
            return;
        }

        startWorkerRequest(workerIdx, m_resolvedInstallerUrl, chosenIdx, MaxRedirects, sessionId);
    }

    void Manager::scheduleTailHedgeCheck()
    {
        if (!m_downloadInProgress || m_workers.empty() || m_completedChunks >= m_chunks.size()) {
            if (m_hedgeTimer) {
                m_hedgeTimer->stop();
            }
            return;
        }

        const quint64 sessionId = m_downloadSessionId;
        for (int i = 0; i < static_cast<int>(m_workers.size()); ++i) {
            if (sessionId != m_downloadSessionId || !m_downloadInProgress) {
                return;
            }
            const ChunkWorker& w = m_workers[static_cast<size_t>(i)];
            if (w.chunkIndex == -1 && w.reply.isNull()) {
                assignNextChunkToWorker(i, sessionId);
            }
        }

        bool anyIdle = false;
        for (const ChunkWorker& w : m_workers) {
            if (w.chunkIndex == -1 && w.reply.isNull()) {
                anyIdle = true;
                break;
            }
        }
        if (!anyIdle && m_hedgeTimer) {
            m_hedgeTimer->stop();
        }
    }

    void Manager::startWorkerRequest(
        int workerIdx, const QUrl& url, int chunkIdx, int redirectsLeft, quint64 sessionId)
    {
        if (sessionId != m_downloadSessionId || !m_downloadInProgress || workerIdx < 0
            || workerIdx >= static_cast<int>(m_workers.size()) || chunkIdx < 0 || chunkIdx >= m_chunks.size()) {
            return;
        }

        if (!isAllowedDownloadUrl(url)) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            abortAllWorkers();
            m_chunks.clear();
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Blocked redirect to an untrusted update server."));
            return;
        }

        ChunkWorker& w = m_workers[static_cast<size_t>(workerIdx)];
        if (!w.nam) {
            return;
        }

        const DownloadChunk& chunk = m_chunks[chunkIdx];
        QNetworkRequest request =
            makeGitHubRequest(url, QByteArrayLiteral("application/octet-stream"), WorkerStallTimeout);
        request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        request.setRawHeader(
            "Range",
            QByteArrayLiteral("bytes=") + QByteArray::number(chunk.start) + '-' + QByteArray::number(chunk.end));

        w.chunkIndex = chunkIdx;
        w.receivedInChunk = 0;
        w.expectedInChunk = (chunk.end - chunk.start) + 1;
        w.startedAtMs = m_sessionClock.elapsed();
        w.buffer.clear();
        w.buffer.reserve(static_cast<int>((std::min)(w.expectedInChunk, qint64{8 * 1024 * 1024})));
        w.abortedByWinner = false;

        QNetworkReply* reply = w.nam->get(request);
        w.reply = reply;

        connect(reply, &QNetworkReply::readyRead, this, [this, workerIdx, reply, sessionId] {
            if (sessionId != m_downloadSessionId || !m_downloadInProgress || workerIdx < 0
                || workerIdx >= static_cast<int>(m_workers.size())) {
                return;
            }
            ChunkWorker& worker = m_workers[static_cast<size_t>(workerIdx)];
            if (worker.abortedByWinner || worker.reply != reply || reply->error() != QNetworkReply::NoError) {
                return;
            }
            if (reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()) {
                return;
            }

            const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (statusCode == 200) {
                // Server ignored the Range header and is streaming the full entity; fall back once.
                const QUrl fallbackUrl =
                    isAllowedDownloadUrl(m_resolvedInstallerUrl) ? m_resolvedInstallerUrl : m_activeRelease.installerUrl;
                abortAllWorkers();
                startSingleStreamInstallerDownload(fallbackUrl, MaxRedirects);
                return;
            }
            if (statusCode != 206) {
                return;
            }

            const QByteArray piece = reply->readAll();
            if (piece.isEmpty()) {
                return;
            }
            if (worker.buffer.size() + piece.size() > worker.expectedInChunk) {
                reply->abort();
                return;
            }
            worker.buffer.append(piece);
            worker.receivedInChunk = worker.buffer.size();
            emitParallelProgress(false);
        });

        connect(reply, &QNetworkReply::finished, this, [this, workerIdx, reply, redirectsLeft, sessionId] {
            handleWorkerFinished(workerIdx, reply, redirectsLeft, sessionId);
        });
    }

    void Manager::handleWorkerFinished(int workerIdx, QNetworkReply* reply, int redirectsLeft, quint64 sessionId)
    {
        if (sessionId != m_downloadSessionId || !m_downloadInProgress || workerIdx < 0
            || workerIdx >= static_cast<int>(m_workers.size())) {
            reply->deleteLater();
            return;
        }

        ChunkWorker& w = m_workers[static_cast<size_t>(workerIdx)];
        if (w.reply == reply) {
            w.reply.clear();
        }
        const int chunkIdx = w.chunkIndex;
        const bool wasAbortedByWinner = w.abortedByWinner;
        const auto error = reply->error();
        const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QVariant redirectAttr = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
        const QUrl redirectTarget = redirectAttr.isValid() ? reply->url().resolved(redirectAttr.toUrl()) : QUrl();
        const QByteArray contentRange = reply->rawHeader("Content-Range");
        if (error == QNetworkReply::NoError && statusCode == 206 && !wasAbortedByWinner) {
            const QByteArray tail = reply->readAll();
            if (!tail.isEmpty() && w.buffer.size() + tail.size() <= w.expectedInChunk) {
                w.buffer.append(tail);
            } else if (!tail.isEmpty()) {
                w.buffer.clear();
            }
        }
        reply->deleteLater();

        if (wasAbortedByWinner) {
            w.abortedByWinner = false;
            w.buffer.clear();
            w.chunkIndex = -1;
            assignNextChunkToWorker(workerIdx, sessionId);
            return;
        }

        if (chunkIdx < 0 || chunkIdx >= m_chunks.size()) {
            w.buffer.clear();
            w.chunkIndex = -1;
            assignNextChunkToWorker(workerIdx, sessionId);
            return;
        }

        if (redirectAttr.isValid() && error == QNetworkReply::NoError) {
            if (redirectsLeft <= 0 || !isAllowedDownloadUrl(redirectTarget)) {
                m_downloadInProgress = false;
                ++m_downloadSessionId;
                abortAllWorkers();
                m_chunks.clear();
                cleanupTempDownload(true);
                emit downloadFailed(redirectsLeft <= 0 ? Text::tr("Too many redirects while contacting GitHub.")
                                                       : Text::tr("Blocked redirect to an untrusted update server."));
                return;
            }
            startWorkerRequest(workerIdx, redirectTarget, chunkIdx, redirectsLeft - 1, sessionId);
            return;
        }

        if (error == QNetworkReply::SslHandshakeFailedError) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            abortAllWorkers();
            m_chunks.clear();
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Download failed. Please check your connection and try again."));
            return;
        }

        if (statusCode == 200) {
            const QUrl fallbackUrl =
                isAllowedDownloadUrl(m_resolvedInstallerUrl) ? m_resolvedInstallerUrl : m_activeRelease.installerUrl;
            abortAllWorkers();
            startSingleStreamInstallerDownload(fallbackUrl, MaxRedirects);
            return;
        }

        DownloadChunk& chunk = m_chunks[chunkIdx];
        if (chunk.done) {
            w.buffer.clear();
            w.chunkIndex = -1;
            assignNextChunkToWorker(workerIdx, sessionId);
            return;
        }

        const bool validPartial = error == QNetworkReply::NoError && statusCode == 206
                                  && w.buffer.size() == w.expectedInChunk
                                  && validateContentRangeHeader(contentRange, chunk.start, chunk.end, m_expectedTotalSize);

        if (validPartial) {
            if (!m_downloadFile.isOpen() || !m_downloadFile.seek(chunk.start)
                || m_downloadFile.write(w.buffer) != w.buffer.size()) {
                m_downloadInProgress = false;
                ++m_downloadSessionId;
                abortAllWorkers();
                m_chunks.clear();
                cleanupTempDownload(true);
                emit downloadFailed(Text::tr("Failed writing installer to disk."));
                return;
            }

            chunk.done = true;
            m_committedBytes += w.buffer.size();
            ++m_completedChunks;
            w.buffer.clear();
            w.chunkIndex = -1;

            if (m_completedChunks >= m_chunks.size()) {
                emitParallelProgress(true);
                finishAndVerifyDownloadedFile();
                return;
            }

            // Disconnect and abort any slower duplicate worker hedging this same chunk, then reassign it.
            QVector<int> cancelledDupes;
            for (int j = 0; j < static_cast<int>(m_workers.size()); ++j) {
                if (j == workerIdx) {
                    continue;
                }
                ChunkWorker& other = m_workers[static_cast<size_t>(j)];
                if (other.chunkIndex == chunkIdx && other.reply) {
                    other.reply->disconnect(this);
                    other.reply->abort();
                    other.reply->deleteLater();
                    other.reply.clear();
                    other.abortedByWinner = false;
                    other.chunkIndex = -1;
                    other.buffer.clear();
                    cancelledDupes.push_back(j);
                }
            }

            emitParallelProgress(false);
            assignNextChunkToWorker(workerIdx, sessionId);
            for (const int dupeIdx : cancelledDupes) {
                if (sessionId != m_downloadSessionId || !m_downloadInProgress) {
                    break;
                }
                assignNextChunkToWorker(dupeIdx, sessionId);
            }
            return;
        }

        // Chunk failed, timed out, or failed Content-Range validation.
        w.buffer.clear();
        w.chunkIndex = -1;

        if (chunk.retries < MaxChunkRetries) {
            ++chunk.retries;
            QTimer::singleShot(RetryBackoffDelay, this, [this, workerIdx, sessionId] {
                assignNextChunkToWorker(workerIdx, sessionId);
            });
            return;
        }

        m_downloadInProgress = false;
        ++m_downloadSessionId;
        abortAllWorkers();
        m_chunks.clear();
        cleanupTempDownload(true);
        emit downloadFailed(Text::tr("Download failed. Please check your connection and try again."));
    }

    void Manager::emitParallelProgress(bool force)
    {
        if (!force && m_progressThrottle.isValid() && m_progressThrottle.elapsed() < ProgressThrottleMs) {
            return;
        }
        m_progressThrottle.restart();

        qint64 inFlightBytes = 0;
        if (!m_chunks.isEmpty()) {
            QVector<qint64> bestPerChunk(m_chunks.size(), 0);
            for (const ChunkWorker& w : m_workers) {
                if (w.chunkIndex >= 0 && w.chunkIndex < m_chunks.size() && !m_chunks[w.chunkIndex].done
                    && !w.abortedByWinner) {
                    bestPerChunk[w.chunkIndex] = (std::max)(bestPerChunk[w.chunkIndex], w.receivedInChunk);
                }
            }
            for (const qint64 b : bestPerChunk) {
                inFlightBytes += b;
            }
        }

        qint64 totalReceived = (std::min)(m_expectedTotalSize, m_committedBytes + inFlightBytes);
        totalReceived = (std::max)(totalReceived, m_lastEmittedProgress);
        if (force || totalReceived > m_lastEmittedProgress) {
            m_lastEmittedProgress = totalReceived;
            emit downloadProgress(totalReceived, m_expectedTotalSize);
        }
    }

    void Manager::abortAllWorkers()
    {
        if (m_hedgeTimer) {
            m_hedgeTimer->stop();
        }
        for (ChunkWorker& worker : m_workers) {
            if (worker.reply) {
                worker.reply->disconnect(this);
                worker.reply->abort();
                worker.reply->deleteLater();
                worker.reply.clear();
            }
            if (worker.nam) {
                worker.nam->disconnect(this);
                worker.nam->deleteLater();
                worker.nam.clear();
            }
            worker.buffer.clear();
            worker.chunkIndex = -1;
        }
        m_workers.clear();
    }

    void Manager::handleInstallerReadyRead()
    {
        if (!m_downloadReply || !m_downloadFile.isOpen() || m_downloadReply->error() != QNetworkReply::NoError) {
            return;
        }
        // Only stream non-redirect response bodies to disk.
        if (m_downloadReply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()) {
            return;
        }
        const QByteArray chunk = m_downloadReply->readAll();
        if (!chunk.isEmpty()) {
            if (m_downloadFile.write(chunk) != chunk.size()) {
                cancelDownload();
                emit downloadFailed(Text::tr("Failed writing installer to disk."));
            }
        }
    }

    void Manager::handleInstallerFinished(QNetworkReply* reply)
    {
        m_downloadReply.clear();
        const auto error = reply->error();
        if (error == QNetworkReply::NoError && m_downloadFile.isOpen()) {
            const QByteArray tail = reply->readAll();
            if (!tail.isEmpty()) {
                m_downloadFile.write(tail);
            }
        }
        reply->deleteLater();

        if (m_downloadFile.isOpen()) {
            m_downloadFile.flush();
            m_downloadFile.close();
        }

        if (error != QNetworkReply::NoError) {
            m_downloadInProgress = false;
            ++m_downloadSessionId;
            cleanupTempDownload(true);
            emit downloadFailed(Text::tr("Download failed. Please check your connection and try again."));
            return;
        }

        finishAndVerifyDownloadedFile();
    }

    void Manager::finishAndVerifyDownloadedFile()
    {
        if (!m_downloadInProgress) {
            return;
        }
        m_downloadInProgress = false;
        ++m_downloadSessionId;
        abortAllWorkers();
        m_chunks.clear();

        if (m_downloadFile.isOpen()) {
            m_downloadFile.flush();
            m_downloadFile.close();
        }

        emit verifyingChecksum();

        QString verifyErr;
        if (!verifyInstallerSha256(m_downloadFilePath, m_activeRelease.installerName, m_checksumsBytes, &verifyErr)) {
            // Security requirement: immediately delete any unverified or tampered binary.
            cleanupTempDownload(true);
            emit downloadFailed(verifyErr);
            return;
        }

        const QString verifiedPath = m_downloadFilePath;
        const ReleaseInfo info = m_activeRelease;
        emit installerReady(verifiedPath, info);
    }

    void Manager::cleanupTempDownload(bool removeFile)
    {
        if (m_downloadFile.isOpen()) {
            m_downloadFile.close();
        }
        if (removeFile && !m_downloadFilePath.isEmpty()) {
            QFile::remove(m_downloadFilePath);
            m_downloadFilePath.clear();
        }
    }

    // -------------------------------------------------------------------------------------------------------------
    // UpdateDialog

    UpdateDialog::UpdateDialog(QWidget* parent)
        : QDialog(parent)
    {
        setObjectName(QStringLiteral("qaflUpdateDialog"));
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
        setWindowTitle(Text::tr("Software update"));
        setMinimumWidth(480);
        resize(520, 420);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(24, 24, 24, 20);
        root->setSpacing(14);

        auto* header = new QHBoxLayout();
        header->setContentsMargins(0, 0, 0, 0);
        header->setSpacing(14);

        m_iconLabel = new QLabel(this);
        m_iconLabel->setFixedSize(48, 48);
        if (icons()) {
            m_iconLabel->setPixmap(icons()->applicationIcon().pixmap(QSize(48, 48), devicePixelRatioF()));
        }
        header->addWidget(m_iconLabel, 0, Qt::AlignTop);

        auto* headingCol = new QVBoxLayout();
        headingCol->setContentsMargins(0, 2, 0, 0);
        headingCol->setSpacing(4);

        m_titleLabel = new QLabel(this);
        m_titleLabel->setObjectName(QStringLiteral("qaflUpdateTitle"));
        m_titleLabel->setTextFormat(Qt::PlainText);
        m_titleLabel->setWordWrap(true);
        m_titleLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_titleLabel, Type::title);
        headingCol->addWidget(m_titleLabel);

        m_versionLabel = new QLabel(this);
        m_versionLabel->setObjectName(QStringLiteral("qaflUpdateVersion"));
        m_versionLabel->setTextFormat(Qt::PlainText);
        m_versionLabel->setProperty("qaflSecondary", true);
        m_versionLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_versionLabel, Type::caption);
        headingCol->addWidget(m_versionLabel);

        header->addLayout(headingCol, 1);
        root->addLayout(header);

        m_notesView = new QTextBrowser(this);
        m_notesView->setObjectName(QStringLiteral("qaflUpdateNotes"));
        m_notesView->setOpenExternalLinks(true);
        m_notesView->setFrameShape(QFrame::StyledPanel);
        Type::apply(m_notesView, Type::body);
        root->addWidget(m_notesView, 1);

        m_statusLabel = new QLabel(this);
        m_statusLabel->setObjectName(QStringLiteral("qaflUpdateStatus"));
        m_statusLabel->setTextFormat(Qt::PlainText);
        m_statusLabel->setWordWrap(true);
        m_statusLabel->setProperty("qaflSecondary", true);
        m_statusLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_statusLabel, Type::caption);
        m_statusLabel->hide();
        root->addWidget(m_statusLabel);

        m_progressBar = new QProgressBar(this);
        m_progressBar->setObjectName(QStringLiteral("qaflUpdateProgress"));
        m_progressBar->setTextVisible(false);
        m_progressBar->setFixedHeight(6);
        m_progressBar->hide();
        root->addWidget(m_progressBar);

        auto* actions = new QHBoxLayout();
        actions->setContentsMargins(0, 4, 0, 0);
        actions->setSpacing(8);

        m_skipButton = new QPushButton(Text::tr("Skip this version"), this);
        m_skipButton->setObjectName(QStringLiteral("qaflUpdateSkip"));
        m_skipButton->setProperty("qaflDialogAction", QStringLiteral("ghost"));
        Type::apply(m_skipButton, Type::body);
        connect(m_skipButton, &QPushButton::clicked, this, [this] {
            if (!m_release.version.isEmpty()) {
                setSkippedVersion(m_release.version);
            }
            close();
        });
        actions->addWidget(m_skipButton);

        m_openWebButton = new QPushButton(Text::tr("Open releases page"), this);
        m_openWebButton->setObjectName(QStringLiteral("qaflUpdateWeb"));
        m_openWebButton->setProperty("qaflDialogAction", QStringLiteral("ghost"));
        Type::apply(m_openWebButton, Type::body);
        connect(m_openWebButton, &QPushButton::clicked, this, [this] {
            const QUrl target = m_release.htmlUrl.isValid()
                                    ? m_release.htmlUrl
                                    : QUrl(QString::fromLatin1(ReleasesWebUrl));
            QDesktopServices::openUrl(target);
        });
        m_openWebButton->hide();
        actions->addWidget(m_openWebButton);

        actions->addStretch(1);

        m_laterButton = new QPushButton(Text::tr("Later"), this);
        m_laterButton->setObjectName(QStringLiteral("qaflUpdateLater"));
        Type::apply(m_laterButton, Type::body);
        connect(m_laterButton, &QPushButton::clicked, this, [this] {
            if (m_downloading) {
                Manager::instance()->cancelDownload();
                m_downloading = false;
                updateControlStates(false);
                m_statusLabel->setText(Text::tr("Download canceled."));
                m_statusLabel->show();
                m_progressBar->hide();
            } else {
                close();
            }
        });
        actions->addWidget(m_laterButton);

        m_primaryButton = new QPushButton(Text::tr("Update now"), this);
        m_primaryButton->setObjectName(QStringLiteral("qaflUpdateNow"));
        m_primaryButton->setDefault(true);
        m_primaryButton->setProperty("qaflPrimary", true);
        Type::apply(m_primaryButton, Type::bodyStrong);
        connect(m_primaryButton, &QPushButton::clicked, this, &UpdateDialog::startUpdateDownload);
        actions->addWidget(m_primaryButton);

        root->addLayout(actions);

        auto* mgr = Manager::instance();
        connect(mgr, &Manager::downloadProgress, this, &UpdateDialog::onDownloadProgress);
        connect(mgr, &Manager::verifyingChecksum, this, &UpdateDialog::onVerifyingChecksum);
        connect(mgr, &Manager::installerReady, this, &UpdateDialog::onInstallerReady);
        connect(mgr, &Manager::downloadFailed, this, &UpdateDialog::onDownloadFailed);

        applyPalette();
    }

    UpdateDialog::~UpdateDialog()
    {
        if (m_downloading) {
            Manager::instance()->cancelDownload();
        }
    }

    void UpdateDialog::showChecking()
    {
        m_release = {};
        m_unverifiedUpdate = false;
        m_openWebButton->setText(Text::tr("Open releases page"));
        m_titleLabel->setText(Text::tr("Checking for updates…"));
        m_versionLabel->setText(Text::tr("Current version: %1").arg(isolateLtr(currentAppVersion())));
        m_notesView->hide();
        m_statusLabel->setText(Text::tr("Connecting securely to GitHub Releases…"));
        m_statusLabel->show();
        m_progressBar->setRange(0, 0);
        m_progressBar->show();
        m_skipButton->hide();
        m_openWebButton->hide();
        m_primaryButton->hide();
        m_laterButton->setText(Text::tr("Close"));
    }

    void UpdateDialog::showRelease(const ReleaseInfo& info)
    {
        m_release = info;
        m_unverifiedUpdate = false;
        m_titleLabel->setText(Text::tr("Qafl %1 is available").arg(isolateLtr(info.version)));
        m_versionLabel->setText(
            Text::tr("Installed: %1 · Latest: %2").arg(isolateLtr(currentAppVersion()), isolateLtr(info.version)));
        if (info.releaseNotes.isEmpty()) {
            m_notesView->setPlainText(Text::tr("Includes the latest improvements, security updates, and fixes."));
        } else {
            m_notesView->setMarkdown(info.releaseNotes);
        }
        m_notesView->show();
        m_statusLabel->setText(Text::tr("Verified via SHA-256 checksum from GitHub Releases before installation."));
        m_statusLabel->show();
        m_progressBar->hide();
        m_skipButton->show();
        m_openWebButton->hide();
        m_primaryButton->setText(Text::tr("Update now"));
        m_primaryButton->show();
        m_laterButton->setText(Text::tr("Later"));
        updateControlStates(false);
    }

    void UpdateDialog::showUnverifiedRelease(const ReleaseInfo& info)
    {
        m_release = info;
        m_unverifiedUpdate = true;
        m_downloading = false;
        m_titleLabel->setText(Text::tr("Qafl %1 is available").arg(isolateLtr(info.version)));
        m_versionLabel->setText(
            Text::tr("Installed: %1 · Latest: %2").arg(isolateLtr(currentAppVersion()), isolateLtr(info.version)));
        if (info.releaseNotes.isEmpty()) {
            m_notesView->setPlainText(Text::tr("Includes the latest improvements, security updates, and fixes."));
        } else {
            m_notesView->setMarkdown(info.releaseNotes);
        }
        m_notesView->show();
        m_statusLabel->setText(
            Text::tr("This update could not be verified, so Qafl will not install it automatically."));
        m_statusLabel->show();
        m_progressBar->hide();
        m_skipButton->show();
        m_openWebButton->setText(Text::tr("Open release page"));
        m_openWebButton->show();
        m_primaryButton->hide();
        m_laterButton->setText(Text::tr("Later"));
        m_laterButton->setEnabled(true);
    }

    void UpdateDialog::showUpToDate()
    {
        m_release = {};
        m_unverifiedUpdate = false;
        m_openWebButton->setText(Text::tr("Open releases page"));
        m_titleLabel->setText(Text::tr("Qafl is up to date"));
        m_versionLabel->setText(Text::tr("Current version: %1").arg(isolateLtr(currentAppVersion())));
        m_notesView->hide();
        m_statusLabel->setText(Text::tr("You are already running the latest version of Qafl."));
        m_statusLabel->show();
        m_progressBar->hide();
        m_skipButton->hide();
        m_openWebButton->hide();
        m_primaryButton->hide();
        m_laterButton->setText(Text::tr("Close"));
    }

    void UpdateDialog::showError(const QString& message)
    {
        m_unverifiedUpdate = false;
        m_openWebButton->setText(Text::tr("Open releases page"));
        m_titleLabel->setText(Text::tr("Could not check for updates"));
        m_versionLabel->setText(Text::tr("Current version: %1").arg(isolateLtr(currentAppVersion())));
        m_notesView->hide();
        m_statusLabel->setText(message);
        m_statusLabel->show();
        m_progressBar->hide();
        m_skipButton->hide();
        m_openWebButton->show();
        m_primaryButton->hide();
        m_laterButton->setText(Text::tr("Close"));
    }

    UpdateDialog* UpdateDialog::openForCheck(QWidget* parent)
    {
        auto* dlg = new UpdateDialog(parent);
        dlg->showChecking();
        auto* mgr = Manager::instance();
        QPointer<UpdateDialog> guard(dlg);
        connect(mgr, &Manager::updateAvailable, dlg, [guard](const ReleaseInfo& info, bool) {
            if (guard) {
                guard->showRelease(info);
            }
        });
        connect(mgr, &Manager::noUpdateAvailable, dlg, [guard](bool) {
            if (guard) {
                guard->showUpToDate();
            }
        });
        connect(mgr, &Manager::checkFailed, dlg, [guard](const QString& err, bool) {
            if (guard) {
                guard->showError(err);
            }
        });
        dlg->show();
        mgr->checkForUpdates(true);
        return dlg;
    }

    UpdateDialog* UpdateDialog::openForRelease(QWidget* parent, const ReleaseInfo& info)
    {
        auto* dlg = new UpdateDialog(parent);
        dlg->showRelease(info);
        dlg->show();
        return dlg;
    }

    void UpdateDialog::changeEvent(QEvent* event)
    {
        QDialog::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
            applyPalette();
        }
    }

    void UpdateDialog::reject()
    {
        if (m_downloading) {
            Manager::instance()->cancelDownload();
            m_downloading = false;
        }
        QDialog::reject();
    }

    void UpdateDialog::applyPalette()
    {
        if (!isActive() || m_applyingPalette) {
            return;
        }
        m_applyingPalette = true;
        const auto colors = current();
        QPalette dlgPal = palette();
        dlgPal.setColor(QPalette::Window, QColor(colors.bgWindow));
        setPalette(dlgPal);

        if (m_notesView) {
            QPalette notesPal = m_notesView->palette();
            notesPal.setColor(QPalette::Base, QColor(colors.bgSurface));
            notesPal.setColor(QPalette::Text, QColor(colors.textPrimary));
            m_notesView->setPalette(notesPal);
        }
        m_applyingPalette = false;
    }

    void UpdateDialog::startUpdateDownload()
    {
        if (m_unverifiedUpdate || !releaseKeyConfigured()) {
            return;
        }
        if (!m_release.isValid() || m_downloading) {
            return;
        }
        m_downloading = true;
        m_downloadTimer.invalidate();
        updateControlStates(true);
        m_statusLabel->setText(Text::tr("Downloading SHA-256 checksums…"));
        m_statusLabel->show();
        m_progressBar->setRange(0, 0);
        m_progressBar->show();
        Manager::instance()->downloadAndVerify(m_release);
    }

    void UpdateDialog::onDownloadProgress(qint64 received, qint64 total)
    {
        if (!m_downloading) {
            return;
        }
        if (!m_downloadTimer.isValid() && received > 0) {
            m_downloadTimer.start();
        }
        QString speedText;
        if (m_downloadTimer.isValid() && received > 0) {
            const qint64 elapsedMs = m_downloadTimer.elapsed();
            if (elapsedMs >= 500) {
                const double bytesPerSec = (static_cast<double>(received) * 1000.0) / static_cast<double>(elapsedMs);
                speedText = formatSpeed(bytesPerSec);
            }
        }
        if (total > 0) {
            m_progressBar->setRange(0, 100);
            m_progressBar->setValue(static_cast<int>((received * 100) / total));
            if (!speedText.isEmpty()) {
                m_statusLabel->setText(Text::tr("Downloading installer… %1 of %2 · %3")
                                           .arg(formatBytes(received), formatBytes(total), speedText));
            } else {
                m_statusLabel->setText(
                    Text::tr("Downloading installer… %1 of %2").arg(formatBytes(received), formatBytes(total)));
            }
        } else {
            m_progressBar->setRange(0, 0);
            if (!speedText.isEmpty()) {
                m_statusLabel->setText(
                    Text::tr("Downloading installer… %1 · %2").arg(formatBytes(received), speedText));
            } else {
                m_statusLabel->setText(Text::tr("Downloading installer… %1").arg(formatBytes(received)));
            }
        }
    }

    void UpdateDialog::onVerifyingChecksum()
    {
        if (!m_downloading) {
            return;
        }
        m_progressBar->setRange(0, 0);
        m_statusLabel->setText(Text::tr("Verifying SHA-256 checksum…"));
    }

    void UpdateDialog::onInstallerReady(const QString& path, const ReleaseInfo&)
    {
        m_downloading = false;
        m_statusLabel->setText(Text::tr("Checksum verified. Starting installer…"));
        QString launchErr;
        if (!Manager::launchVerifiedInstaller(path, &launchErr)) {
            onDownloadFailed(launchErr);
            return;
        }
        emit Manager::instance()->requestAppQuitForUpdate();
        accept();
    }

    void UpdateDialog::onDownloadFailed(const QString& error)
    {
        m_downloading = false;
        updateControlStates(false);
        m_progressBar->hide();
        m_statusLabel->setText(error);
        m_statusLabel->show();
        m_openWebButton->show();
    }

    void UpdateDialog::onAutomaticInstallRefused()
    {
        showUnverifiedRelease(m_release);
    }

    void UpdateDialog::updateControlStates(bool busy)
    {
        m_primaryButton->setEnabled(!busy);
        m_skipButton->setEnabled(!busy);
        m_laterButton->setText(busy ? Text::tr("Cancel") : Text::tr("Later"));
    }
} // namespace Qafl::Updater
