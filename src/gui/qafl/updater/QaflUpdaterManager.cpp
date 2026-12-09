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

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Updater)
        };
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
} // namespace Qafl::Updater
