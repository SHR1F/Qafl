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

#ifndef QAFL_UPDATER_H
#define QAFL_UPDATER_H

#include <QByteArray>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVector>

#include <vector>

class QLabel;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QTextBrowser;
class QTimer;

namespace Qafl::Updater
{
    inline constexpr const char* LatestReleaseApiUrl = "https://api.github.com/repos/SHR1F/Qafl/releases/latest";
    inline constexpr const char* ReleasesWebUrl = "https://github.com/SHR1F/Qafl/releases";

    struct SemVer
    {
        int major = 0;
        int minor = 0;
        int patch = 0;
        QString prerelease;
        bool valid = false;
    };

    struct ReleaseInfo
    {
        QString tagName;
        QString version;
        QString releaseNotes;
        QUrl htmlUrl;
        QUrl installerUrl;
        QString installerName;
        qint64 installerSize = 0;
        QUrl checksumsUrl;
        QUrl checksumsSignatureUrl;
        bool draft = false;
        bool prerelease = false;

        bool isValid() const
        {
            return !version.isEmpty() && installerUrl.isValid() && !installerName.isEmpty() && checksumsUrl.isValid();
        }
    };

    // Pure, zero-I/O helpers (tested directly by TestQaflUpdater).
    SemVer parseVersion(const QString& raw);
    int compareVersions(const SemVer& a, const SemVer& b);
    bool isNewerVersion(const QString& currentVersion, const QString& candidateVersion);
    bool isAllowedDownloadUrl(const QUrl& url);
    ReleaseInfo parseGitHubReleaseJson(const QByteArray& json, bool allowPrerelease = false, QString* errorOut = nullptr);
    QHash<QString, QString> parseSha256Sums(const QByteArray& data);
    QString computeFileSha256(const QString& filePath, QString* errorOut = nullptr);
    bool verifyInstallerSha256(const QString& filePath,
                               const QString& expectedFileName,
                               const QByteArray& sha256SumsData,
                               QString* errorOut = nullptr);
    // Automatic install is only allowed when a release key is configured and
    // the signature over SHA256SUMS.txt verifies against a pinned key.
    bool mayInstallAutomatically(bool releaseKeyConfigured, bool signatureValid);
    // Release public keys the updater trusts right now (the pinned keys; in test
    // mode, keys installed with setTrustedReleaseKeysForTesting replace them).
    QList<QByteArray> trustedReleaseKeys();
    bool releaseKeyConfigured();

    QString currentAppVersion();
    QString skippedVersion();
    void setSkippedVersion(const QString& version);

    // Testability seams (honored only when QStandardPaths::isTestModeEnabled() is true).
    void setAllowLoopbackForTesting(bool allow);
    void setChunkSizeForTesting(qint64 chunkSizeBytes);
    void setMaxParallelDownloadsForTesting(int maxWorkers);
    void setTrustedReleaseKeysForTesting(const QList<QByteArray>& keysBase64);

    class Manager final : public QObject
    {
        Q_OBJECT

    public:
        static Manager* instance();

        explicit Manager(QObject* parent = nullptr);
        ~Manager() override;

        bool isChecking() const;
        bool isDownloading() const;

        void checkForUpdates(bool manual);
        void downloadAndVerify(const ReleaseInfo& info);
        void cancelDownload();

        static bool launchVerifiedInstaller(const QString& verifiedInstallerPath, QString* errorOut = nullptr);

    signals:
        void updateAvailable(const Qafl::Updater::ReleaseInfo& info, bool manual);
        void noUpdateAvailable(bool manual);
        void checkFailed(const QString& error, bool manual);

        void downloadProgress(qint64 received, qint64 total);
        void verifyingChecksum();
        void installerReady(const QString& verifiedInstallerPath, const Qafl::Updater::ReleaseInfo& info);
        void downloadFailed(const QString& error);
        void requestAppQuitForUpdate();

    private:
        enum class RequestKind
        {
            Check,
            Checksums,
            ChecksumsSignature,
            InstallerProbe,
            Installer,
        };

        struct DownloadChunk
        {
            qint64 start = 0;
            qint64 end = 0;
            int retries = 0;
            bool done = false;
        };

        struct ChunkWorker
        {
            QPointer<QNetworkAccessManager> nam;
            QPointer<QNetworkReply> reply;
            int chunkIndex = -1;
            qint64 receivedInChunk = 0;
            qint64 expectedInChunk = 0;
            qint64 startedAtMs = 0;
            QByteArray buffer;
            bool abortedByWinner = false;
        };

        void startGetWithSafeRedirects(const QUrl& url,
                                       int redirectsLeft,
                                       const QByteArray& acceptHeader,
                                       RequestKind kind);
        void handleCheckReply(QNetworkReply* reply);
        void handleChecksumsReply(QNetworkReply* reply);
        void handleChecksumsSignatureReply(QNetworkReply* reply);
        void failUnverifiedUpdate();
        void beginInstallerDownload();
        void handleInstallerProbeReply(QNetworkReply* reply, int redirectsLeft);
        void startSingleStreamInstallerDownload(const QUrl& url, int redirectsLeft);
        void startParallelInstallerDownload(const QUrl& url, qint64 totalSize);
        void assignNextChunkToWorker(int workerIdx, quint64 sessionId);
        void startWorkerRequest(int workerIdx, const QUrl& url, int chunkIdx, int redirectsLeft, quint64 sessionId);
        void handleWorkerFinished(int workerIdx, QNetworkReply* reply, int redirectsLeft, quint64 sessionId);
        void emitParallelProgress(bool force);
        void scheduleTailHedgeCheck();
        void abortAllWorkers();
        void finishAndVerifyDownloadedFile();
        void handleInstallerReadyRead();
        void handleInstallerFinished(QNetworkReply* reply);
        void cleanupTempDownload(bool removeFile);

        QNetworkAccessManager* m_nam = nullptr;
        QPointer<QNetworkReply> m_checkReply;
        QPointer<QNetworkReply> m_downloadReply;
        bool m_checkManual = false;
        bool m_downloadInProgress = false;
        quint64 m_downloadSessionId = 0;
        ReleaseInfo m_activeRelease;
        QUrl m_resolvedInstallerUrl;
        QByteArray m_checksumsBytes;
        QByteArray m_checksumsSignatureBytes;
        bool m_checksumsSignaturePending = false;
        QFile m_downloadFile;
        QString m_downloadFilePath;
        qint64 m_expectedTotalSize = 0;
        qint64 m_committedBytes = 0;
        qint64 m_lastEmittedProgress = -1;
        int m_completedChunks = 0;
        bool m_reResolvedExpiredUrl = false;
        QElapsedTimer m_sessionClock;
        QElapsedTimer m_progressThrottle;
        QPointer<QTimer> m_hedgeTimer;
        QVector<DownloadChunk> m_chunks;
        std::vector<ChunkWorker> m_workers;
    };

    class UpdateDialog final : public QDialog
    {
        Q_OBJECT

    public:
        explicit UpdateDialog(QWidget* parent = nullptr);
        ~UpdateDialog() override;

        void showChecking();
        void showRelease(const ReleaseInfo& info);
        void showUnverifiedRelease(const ReleaseInfo& info);
        void showUpToDate();
        void showError(const QString& message);

        static UpdateDialog* openForCheck(QWidget* parent);
        static UpdateDialog* openForRelease(QWidget* parent, const ReleaseInfo& info);

    protected:
        void changeEvent(QEvent* event) override;
        void reject() override;

    private:
        void applyPalette();
        void startUpdateDownload();
        void onDownloadProgress(qint64 received, qint64 total);
        void onVerifyingChecksum();
        void onInstallerReady(const QString& path, const ReleaseInfo& info);
        void onDownloadFailed(const QString& error);
        void onAutomaticInstallRefused();
        void updateControlStates(bool busy);

        ReleaseInfo m_release;
        bool m_unverifiedUpdate = false;
        bool m_downloading = false;
        bool m_applyingPalette = false;
        QElapsedTimer m_downloadTimer;

        QLabel* m_iconLabel = nullptr;
        QLabel* m_titleLabel = nullptr;
        QLabel* m_versionLabel = nullptr;
        QTextBrowser* m_notesView = nullptr;
        QLabel* m_statusLabel = nullptr;
        QProgressBar* m_progressBar = nullptr;
        QPushButton* m_skipButton = nullptr;
        QPushButton* m_laterButton = nullptr;
        QPushButton* m_primaryButton = nullptr;
        QPushButton* m_openWebButton = nullptr;
    };
} // namespace Qafl::Updater

Q_DECLARE_METATYPE(Qafl::Updater::ReleaseInfo)

#endif // QAFL_UPDATER_H
