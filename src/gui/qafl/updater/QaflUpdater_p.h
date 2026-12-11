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

#pragma once

#include "gui/qafl/updater/QaflUpdater.h"

#include "core/Config.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>

namespace Qafl::Updater::detail
{
    using namespace std::chrono_literals;

    inline constexpr int MaxRedirects = 5;
    inline constexpr qint64 MaxChecksumsBytes = 1024 * 1024; // 1 MiB safety cap
    inline constexpr qint64 MaxChecksumsSignatureBytes = 1024 * 64; // 64 KiB safety cap
    inline constexpr qint64 MaxReleaseJsonBytes = 2 * 1024 * 1024; // 2 MiB safety cap
    inline constexpr qint64 HashChunkSize = 64 * 1024;
    inline constexpr int DefaultMaxParallelDownloads = 32;
    inline constexpr qint64 DefaultChunkSizeBytes = 256 * 1024;
    inline constexpr int MaxChunkRetries = 4;
    inline constexpr auto WorkerStallTimeout = 15s;
    inline constexpr auto SingleStreamTimeout = 60s;
    inline constexpr auto DefaultRequestTimeout = 30s;
    inline constexpr auto TailHedgeInterval = 1s;
    inline constexpr auto RetryBackoffDelay = 150ms;
    inline constexpr qint64 HedgeHalfThresholdMs = 4000;
    inline constexpr qint64 HedgeMaxThresholdMs = 8000;
    inline constexpr qint64 ProgressThrottleMs = 100;

    extern std::atomic<bool> g_allowLoopbackForTesting;
    extern std::atomic<qint64> g_chunkSizeForTesting;
    extern std::atomic<int> g_maxParallelForTesting;
    extern QList<QByteArray> g_trustedReleaseKeysForTesting; // GUI thread only

    inline qint64 effectiveChunkSize()
    {
        if (QStandardPaths::isTestModeEnabled()) {
            const qint64 overrideSize = g_chunkSizeForTesting.load();
            if (overrideSize > 0) {
                return std::clamp<qint64>(overrideSize, 1024, 8 * 1024 * 1024);
            }
        }
        return DefaultChunkSizeBytes;
    }

    inline int effectiveMaxWorkers()
    {
        if (QStandardPaths::isTestModeEnabled()) {
            const int overrideWorkers = g_maxParallelForTesting.load();
            if (overrideWorkers > 0) {
                return std::clamp(overrideWorkers, 1, 64);
            }
        }
        return DefaultMaxParallelDownloads;
    }

    inline bool isLoopbackTestingUrl(const QUrl& url)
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

    inline bool validateContentRangeHeader(const QByteArray& rawHeader,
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

    inline constexpr std::array<const char*, 5> AllowedHosts = {
        "api.github.com",
        "github.com",
        "objects.githubusercontent.com",
        "release-assets.githubusercontent.com",
        "github-releases.githubusercontent.com",
    };

    inline QString updaterSettingsPath()
    {
        const QString configFile = config() ? config()->getFileName() : QString();
        if (configFile.isEmpty()) {
            return {};
        }
        return QFileInfo(configFile).dir().filePath(QStringLiteral("qafl.ini"));
    }

    inline bool isHex64(const QString& value)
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

    inline bool constantTimeHexEqual(const QByteArray& a, const QByteArray& b)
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

    inline int comparePrerelease(const QString& a, const QString& b)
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

    inline QString sanitizeFileName(const QString& rawName)
    {
        const QString base = QFileInfo(rawName).fileName();
        if (base.isEmpty() || base == QLatin1String(".") || base == QLatin1String("..")
            || base.contains(QLatin1Char('/')) || base.contains(QLatin1Char('\\'))) {
            return {};
        }
        return base;
    }

    inline QNetworkRequest makeGitHubRequest(const QUrl& url,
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
        request.setTransferTimeout(static_cast<int>(timeout.count()));
        return request;
    }
} // namespace Qafl::Updater::detail
