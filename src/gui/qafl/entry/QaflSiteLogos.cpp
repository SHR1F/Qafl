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

#include "config-keepassx.h"

#ifdef KPXC_FEATURE_NETWORK

#include "gui/qafl/entry/QaflSiteLogos.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/UrlTools.h"
#include "networking/NetworkManager.h"

#include <QBuffer>
#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QImage>
#include <QImageReader>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QPainter>
#include <QPointer>
#include <QProgressDialog>
#include <QQueue>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QSvgRenderer>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <algorithm>
#include <memory>
#include <utility>

namespace Qafl::SiteLogos
{
    namespace
    {
        constexpr int DebounceMs = 1500;
        constexpr int HostTimeoutMs = 8000;
        constexpr int MaxRedirects = 3;
        constexpr qsizetype MaxHtmlBytes = 256 * 1024;
        constexpr qsizetype MaxIconBytes = 2 * 1024 * 1024;
        constexpr int MinRasterSize = 48;
        constexpr int OutputIconSize = 128;
        constexpr int MaxRasterDecodeDim = 4096;
        constexpr int MaxHtmlCandidates = 4;
        constexpr qint64 DiskCacheTtlSecs = 30LL * 24 * 60 * 60;
        constexpr auto ServiceObjectName = "qaflSiteLogoService";
        bool g_allowLoopbackForTesting = false;

        bool allowLoopbackHost()
        {
            return g_allowLoopbackForTesting && QStandardPaths::isTestModeEnabled();
        }

        bool isPrivateOrInternalIp(const QHostAddress& addr, bool allowLoopback)
        {
            if (addr.isNull()) {
                return false;
            }
            if (addr.isLoopback()) {
                return !allowLoopback;
            }
            if (addr.isLinkLocal() || addr.isMulticast() || addr.isBroadcast()) {
                return true;
            }
            if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
                const quint32 ip = addr.toIPv4Address();
                if (ip == 0 || (ip >> 24) == 10 || ((ip >> 20) == (172U << 4 | 1U)) || ((ip >> 16) == 0xC0A8U)
                    || ((ip >> 22) == (100U << 2 | 1U)) || ((ip >> 24) == 127 && !allowLoopback)) {
                    return true;
                }
            } else if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
                if (addr == QHostAddress::AnyIPv6) {
                    return true;
                }
                const auto bytes = addr.toIPv6Address();
                if ((bytes[0] & 0xFEU) == 0xFCU || (bytes[0] == 0xFEU && (bytes[1] & 0xC0U) == 0x80U)) {
                    return true;
                }
            }
            return false;
        }

        bool hasMixedScriptHomograph(const QString& host)
        {
            const QStringList labels = host.split(QLatin1Char('.'), Qt::SkipEmptyParts);
            for (const QString& label : labels) {
                QString decoded = label;
                if (label.startsWith(QLatin1String("xn--"), Qt::CaseInsensitive)) {
                    decoded = QUrl::fromAce(label.toLatin1(), QUrl::IgnoreIDNWhitelist);
                    if (decoded.isEmpty() || decoded.startsWith(QLatin1String("xn--"), Qt::CaseInsensitive)) {
                        return true;
                    }
                }
                QChar::Script primary = QChar::Script_Common;
                for (const QChar ch : decoded) {
                    const auto s = ch.script();
                    if (s == QChar::Script_Common || s == QChar::Script_Inherited || s == QChar::Script_Unknown) {
                        continue;
                    }
                    if (primary == QChar::Script_Common) {
                        primary = s;
                    } else if (primary != s) {
                        return true;
                    }
                }
            }
            return false;
        }

        bool isFetchableHost(const QUrl& origin)
        {
            if (!origin.isValid()) {
                return false;
            }
            QString host = origin.host().trimmed().toLower();
            while (host.endsWith(QLatin1Char('.'))) {
                host.chop(1);
            }
            if (host.isEmpty()) {
                return false;
            }
            const bool allowLoopback = allowLoopbackHost();
            if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost"))) {
                return allowLoopback;
            }
            const QHostAddress ip(host);
            if (!ip.isNull()) {
                return !isPrivateOrInternalIp(ip, allowLoopback);
            }
            if (!host.contains(QLatin1Char('.'))) {
                return false;
            }
            static const QLatin1String blockedSuffixes[] = {
                QLatin1String(".local"),
                QLatin1String(".internal"),
                QLatin1String(".lan"),
                QLatin1String(".home"),
                QLatin1String(".corp"),
                QLatin1String(".intranet"),
                QLatin1String(".localdomain"),
                QLatin1String(".arpa"),
            };
            for (const auto& suffix : blockedSuffixes) {
                if (host.endsWith(suffix)) {
                    return false;
                }
            }
            if (hasMixedScriptHomograph(host)) {
                return false;
            }
            return true;
        }

        QString logoCacheDir()
        {
            const QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
            return base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("qafl-logos"));
        }

        QString logoCachePath(const QUrl& origin)
        {
            const QString dir = logoCacheDir();
            QString host = origin.host().trimmed().toLower();
            if (host.startsWith(QLatin1String("www."))) {
                host.remove(0, 4);
            }
            if (dir.isEmpty() || host.isEmpty()) {
                return {};
            }
            QString keyInput = origin.scheme().toLower() + QStringLiteral("://") + host;
            if (origin.port() != -1) {
                keyInput += QStringLiteral(":%1").arg(origin.port());
            }
            const QByteArray digest = QCryptographicHash::hash(keyInput.toUtf8(), QCryptographicHash::Sha256).toHex();
            return QDir(dir).filePath(QString::fromLatin1(digest) + QStringLiteral(".png"));
        }

        QByteArray readDiskCachedLogo(const QUrl& origin)
        {
            const QString path = logoCachePath(origin);
            if (path.isEmpty()) {
                return {};
            }
            const QFileInfo info(path);
            if (!info.exists() || info.size() <= 0 || info.size() > MaxIconBytes) {
                return {};
            }
            if (info.lastModified().toUTC().secsTo(QDateTime::currentDateTimeUtc()) > DiskCacheTtlSecs) {
                QFile::remove(path);
                return {};
            }
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                return {};
            }
            const QByteArray bytes = file.readAll();
            const QImage decoded = QImage::fromData(bytes);
            if (decoded.isNull() || decoded.width() < MinRasterSize || decoded.height() < MinRasterSize) {
                QFile::remove(path);
                return {};
            }
            return bytes;
        }

        void writeDiskCachedLogo(const QUrl& origin, const QByteArray& bytes)
        {
            if (bytes.isEmpty() || bytes.size() > MaxIconBytes) {
                return;
            }
            const QString path = logoCachePath(origin);
            const QString dir = logoCacheDir();
            if (path.isEmpty() || dir.isEmpty() || !QDir().mkpath(dir)) {
                return;
            }
            QSaveFile out(path);
            if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size()) {
                out.commit();
            }
        }

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(QaflSiteLogos)
        };

        int effectivePort(const QUrl& url)
        {
            if (url.port() != -1) {
                return url.port();
            }
            const QString scheme = url.scheme().toLower();
            if (scheme == QLatin1String("https")) {
                return 443;
            }
            if (scheme == QLatin1String("http")) {
                return 80;
            }
            return -1;
        }

        QString stripWww(QString host)
        {
            if (host.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) {
                host.remove(0, 4);
            }
            return host;
        }

        bool isIcoPath(const QUrl& url)
        {
            return url.path().endsWith(QLatin1String(".ico"), Qt::CaseInsensitive);
        }

        int parseLargestSize(const QString& sizesAttr)
        {
            int best = 0;
            const qsizetype len = sizesAttr.size();
            qsizetype i = 0;
            while (i < len) {
                while (i < len && sizesAttr.at(i).isSpace()) {
                    ++i;
                }
                const qsizetype start = i;
                while (i < len && !sizesAttr.at(i).isSpace()) {
                    ++i;
                }
                if (i == start) {
                    continue;
                }
                const QStringView token = QStringView(sizesAttr).sliced(start, i - start);
                qsizetype sep = token.indexOf(QLatin1Char('x'));
                if (sep < 0) {
                    sep = token.indexOf(QLatin1Char('X'));
                }
                if (sep <= 0 || sep + 1 >= token.size()) {
                    continue;
                }
                bool okW = false;
                bool okH = false;
                const int w = token.left(sep).toInt(&okW);
                const int h = token.sliced(sep + 1).toInt(&okH);
                if (okW && okH && w > 0 && h > 0) {
                    best = qMax(best, qMin(w, h));
                }
            }
            return best;
        }

        QString decodeBasicHtmlEntities(QString value)
        {
            value.replace(QLatin1String("&amp;"), QLatin1String("&"), Qt::CaseInsensitive);
            return value;
        }

        struct IconCandidate
        {
            QUrl url;
            bool isSvg = false;
            int sizeScore = 0;
        };

        QList<QUrl> parseHtmlIconCandidates(const QByteArray& htmlBytes, const QUrl& pageUrl)
        {
            const QString html = QString::fromUtf8(htmlBytes);
            const qsizetype len = html.size();
            QList<IconCandidate> candidates;

            qsizetype i = 0;
            while (i < len) {
                const qsizetype lt = html.indexOf(QLatin1Char('<'), i);
                if (lt < 0 || lt + 5 >= len) {
                    break;
                }
                i = lt + 1;

                // Skip HTML comments.
                if (i + 2 < len && html.at(i) == QLatin1Char('!') && html.at(i + 1) == QLatin1Char('-')
                    && html.at(i + 2) == QLatin1Char('-')) {
                    const qsizetype commentEnd = html.indexOf(QLatin1String("-->"), i + 3);
                    if (commentEnd < 0) {
                        break;
                    }
                    i = commentEnd + 3;
                    continue;
                }

                // Match "<link" followed by whitespace.
                if (lt + 5 >= len || QStringView(html).sliced(i, 4).compare(QLatin1String("link"), Qt::CaseInsensitive) != 0
                    || !html.at(i + 4).isSpace()) {
                    continue;
                }
                i += 5;

                QString rel;
                QString href;
                QString type;
                QString sizes;

                while (i < len) {
                    while (i < len && html.at(i).isSpace()) {
                        ++i;
                    }
                    if (i >= len || html.at(i) == QLatin1Char('>')) {
                        if (i < len) {
                            ++i;
                        }
                        break;
                    }
                    if (html.at(i) == QLatin1Char('/')) {
                        ++i;
                        continue;
                    }

                    const qsizetype nameStart = i;
                    while (i < len && !html.at(i).isSpace() && html.at(i) != QLatin1Char('=')
                           && html.at(i) != QLatin1Char('>') && html.at(i) != QLatin1Char('/')) {
                        ++i;
                    }
                    const QString attrName = html.mid(nameStart, i - nameStart).toLower();

                    while (i < len && html.at(i).isSpace()) {
                        ++i;
                    }

                    QString attrValue;
                    if (i < len && html.at(i) == QLatin1Char('=')) {
                        ++i;
                        while (i < len && html.at(i).isSpace()) {
                            ++i;
                        }
                        if (i < len && (html.at(i) == QLatin1Char('"') || html.at(i) == QLatin1Char('\''))) {
                            const QChar quote = html.at(i++);
                            const qsizetype valStart = i;
                            const qsizetype valEnd = html.indexOf(quote, i);
                            if (valEnd < 0) {
                                i = len;
                                break;
                            }
                            attrValue = html.mid(valStart, valEnd - valStart);
                            i = valEnd + 1;
                        } else {
                            const qsizetype valStart = i;
                            while (i < len && !html.at(i).isSpace() && html.at(i) != QLatin1Char('>')) {
                                ++i;
                            }
                            attrValue = html.mid(valStart, i - valStart);
                        }
                    }

                    if (attrName == QLatin1String("rel")) {
                        rel = attrValue;
                    } else if (attrName == QLatin1String("href")) {
                        href = attrValue;
                    } else if (attrName == QLatin1String("type")) {
                        type = attrValue;
                    } else if (attrName == QLatin1String("sizes")) {
                        sizes = attrValue;
                    }
                }

                if (rel.isEmpty() || href.trimmed().isEmpty()) {
                    continue;
                }

                bool isAppleTouch = false;
                bool isIcon = false;
                QString normalizedRel = rel.toLower();
                for (QChar& ch : normalizedRel) {
                    if (ch.isSpace()) {
                        ch = QLatin1Char(' ');
                    }
                }
                const QStringList relTokens = normalizedRel.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (const QString& token : relTokens) {
                    if (token == QLatin1String("apple-touch-icon")
                        || token == QLatin1String("apple-touch-icon-precomposed")) {
                        isAppleTouch = true;
                    } else if (token == QLatin1String("icon")) {
                        isIcon = true;
                    }
                }
                if (!isAppleTouch && !isIcon) {
                    continue;
                }

                QString mimeType = type.toLower();
                const qsizetype semi = mimeType.indexOf(QLatin1Char(';'));
                if (semi >= 0) {
                    mimeType.truncate(semi);
                }
                mimeType = mimeType.trimmed();
                if (mimeType == QLatin1String("image/x-icon")
                    || mimeType == QLatin1String("image/vnd.microsoft.icon")) {
                    continue;
                }

                QUrl resolved = pageUrl.resolved(QUrl(decodeBasicHtmlEntities(href.trimmed())));
                resolved.setFragment(QString());
                resolved.setUserInfo(QString());
                if (!isSameOrigin(pageUrl, resolved) || isIcoPath(resolved)) {
                    continue;
                }

                const bool isSvg = (mimeType == QLatin1String("image/svg+xml"))
                                   || (isIcon && !isAppleTouch && mimeType.isEmpty()
                                       && resolved.path().endsWith(QLatin1String(".svg"), Qt::CaseInsensitive));
                if (isSvg) {
                    candidates.append({resolved, true, 10000});
                } else if (isAppleTouch) {
                    const int parsedSize = parseLargestSize(sizes);
                    if (parsedSize >= MinRasterSize) {
                        candidates.append({resolved, false, parsedSize});
                    } else if (parsedSize == 0 && sizes.trimmed().isEmpty()) {
                        // Standard apple-touch-icon links omit sizes and serve high-res icons (typically 180 px).
                        candidates.append({resolved, false, 180});
                    }
                } else if (isIcon) {
                    const int parsedSize = parseLargestSize(sizes);
                    if (parsedSize >= MinRasterSize) {
                        candidates.append({resolved, false, parsedSize});
                    } else if (parsedSize == 0 && sizes.trimmed().isEmpty()) {
                        candidates.append({resolved, false, 0});
                    }
                }
            }

            std::stable_sort(candidates.begin(), candidates.end(), [](const IconCandidate& a, const IconCandidate& b) {
                if (a.isSvg != b.isSvg) {
                    return a.isSvg;
                }
                return a.sizeScore > b.sizeScore;
            });

            QList<QUrl> urls;
            QSet<QString> seen;
            for (const IconCandidate& candidate : std::as_const(candidates)) {
                const QString key = candidate.url.toString();
                if (seen.contains(key)) {
                    continue;
                }
                seen.insert(key);
                urls.append(candidate.url);
                if (urls.size() >= MaxHtmlCandidates) {
                    break;
                }
            }
            return urls;
        }

        bool looksLikeSvg(const QByteArray& data, const QString& contentType, const QUrl& url)
        {
            if (contentType.trimmed().toLower().startsWith(QLatin1String("image/svg+xml"))) {
                return true;
            }
            if (url.path().endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)) {
                return true;
            }
            const QByteArray head = data.left(512).trimmed().toLower();
            return head.startsWith("<svg") || (head.startsWith("<?xml") && head.contains("<svg"));
        }

        bool hasVisibleArtwork(const QImage& image)
        {
            if (!image.hasAlphaChannel()) {
                return true;
            }
            const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
            const auto required = (qint64(argb.width()) * argb.height() + 9) / 10;
            qint64 visible = 0;
            for (int y = 0; y < argb.height(); ++y) {
                const auto* row = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
                for (int x = 0; x < argb.width(); ++x) {
                    if (qAlpha(row[x]) >= 16 && ++visible >= required) {
                        return true;
                    }
                }
            }
            return false;
        }

        QImage decodeAndNormalizeIcon(const QByteArray& data, const QString& contentType, const QUrl& url)
        {
            if (data.isEmpty()) {
                return {};
            }

            if (looksLikeSvg(data, contentType, url)) {
                QSvgRenderer renderer(data);
                if (!renderer.isValid()) {
                    return {};
                }
                QSizeF sourceSize = renderer.defaultSize();
                if (sourceSize.isEmpty()) {
                    sourceSize = renderer.viewBoxF().size();
                }
                if (sourceSize.isEmpty()) {
                    sourceSize = QSizeF(OutputIconSize, OutputIconSize);
                }
                const QSizeF target = sourceSize.scaled(QSizeF(OutputIconSize, OutputIconSize), Qt::KeepAspectRatio);
                QImage out(OutputIconSize, OutputIconSize, QImage::Format_ARGB32_Premultiplied);
                out.fill(Qt::transparent);
                QPainter painter(&out);
                painter.setRenderHint(QPainter::Antialiasing, true);
                painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                renderer.render(&painter,
                                QRectF((OutputIconSize - target.width()) / 2.0,
                                       (OutputIconSize - target.height()) / 2.0,
                                       target.width(),
                                       target.height()));
                painter.end();
                return hasVisibleArtwork(out) ? out.convertToFormat(QImage::Format_ARGB32) : QImage{};
            }

            QBuffer buffer;
            buffer.setData(data);
            if (!buffer.open(QIODevice::ReadOnly)) {
                return {};
            }
            QImageReader reader(&buffer);
            const QByteArray fmt = reader.format().toLower();
            if (fmt == "ico" || fmt == "cur" || fmt == "svg" || fmt == "svgz") {
                return {};
            }
            const QSize declaredSize = reader.size();
            if (declaredSize.isValid()
                && (declaredSize.width() > MaxRasterDecodeDim || declaredSize.height() > MaxRasterDecodeDim)) {
                return {};
            }
            const QImage image = reader.read();
            if (image.isNull() || image.width() < MinRasterSize || image.height() < MinRasterSize
                || qMax(image.width(), image.height()) > MaxRasterDecodeDim || !hasVisibleArtwork(image)) {
                return {};
            }

            return qMax(image.width(), image.height()) > OutputIconSize
                       ? image.scaled(OutputIconSize, OutputIconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                       : image;
        }

        using IconTheme::normalizedOrigin;

        bool availableForLogo(const Database* db, const Entry* entry)
        {
            return entry && entry->database() == db && !entry->isRecycled() && entry->iconUuid().isNull()
                   && IconTheme::isUnchosenIcon(entry->iconNumber());
        }

        class SiteLogoService final : public QObject
        {
            enum class RequestKind
            {
                Automatic,
                SingleItem,
                Backfill
            };

            struct PendingEntry
            {
                QPointer<Entry> entry;
                RequestKind kind;
            };

        public:
            explicit SiteLogoService(DatabaseWidget* databaseWidget)
                : QObject(databaseWidget)
                , m_dbWidget(databaseWidget)
            {
                setObjectName(QLatin1String(ServiceObjectName));

                m_debounceTimer.setSingleShot(true);
                m_debounceTimer.setTimerType(Qt::PreciseTimer);
                connect(&m_debounceTimer, &QTimer::timeout, this, &SiteLogoService::flushDebouncedEntries);

                m_hostTimeout.setSingleShot(true);
                connect(&m_hostTimeout, &QTimer::timeout, this, &SiteLogoService::onHostTimeout);

                connect(m_dbWidget, &DatabaseWidget::databaseLockRequested, this, &SiteLogoService::abortAll);
                connect(m_dbWidget, &DatabaseWidget::databaseLocked, this, &SiteLogoService::abortAll);
                connect(m_dbWidget, &DatabaseWidget::currentModeChanged, this, [this](DatabaseWidget::Mode mode) {
                    if (mode == DatabaseWidget::Mode::LockedMode) {
                        abortAll();
                    }
                });
                connect(m_dbWidget,
                        &DatabaseWidget::databaseReplaced,
                        this,
                        [this](const QSharedPointer<Database>&, const QSharedPointer<Database>& newDb) {
                            abortAll();
                            bindDatabase(newDb);
                        });
                const auto abortWhenDisabled = [this](bool enabled) {
                    if (!enabled) {
                        abortAll();
                    }
                };
                connect(&Settings::changes(), &Settings::Changes::fetchSiteLogosChanged, this, [this](bool enabled) {
                    if (!enabled) {
                        m_debounceTimer.stop();
                        m_debouncedEntries.clear();
                        cancelRequests(RequestKind::Automatic);
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, abortWhenDisabled);

                bindDatabase(m_dbWidget->database());
            }

            ~SiteLogoService() override
            {
                abortAll();
            }

            void fetchEntry(Entry* entry)
            {
                enqueue(entry, RequestKind::SingleItem);
                scheduleNextHost();
            }

            void backfill()
            {
                if (m_backfillDialog) {
                    m_backfillDialog->raise();
                    return;
                }
                int total = 0;
                for (auto* entry : m_db->rootGroup()->entriesRecursive()) {
                    if (enqueue(entry, RequestKind::Backfill)) {
                        ++total;
                    }
                }
                if (total == 0) {
                    Motion::showToast(m_dbWidget->window(), Text::tr("No items need website logos"));
                    return;
                }

                auto* dialog = new QProgressDialog(QString(), Text::tr("Cancel"), 0, total, m_dbWidget->window());
                m_backfillDialog = dialog;
                dialog->setObjectName(QStringLiteral("qaflSiteLogoBackfill"));
                dialog->setWindowTitle(Qafl::SiteLogos::backfillTitle());
                dialog->setAutoClose(false);
                dialog->setAutoReset(false);
                dialog->setMinimumDuration(0);
                connect(dialog, &QProgressDialog::canceled, this, [this] {
                    closeBackfill();
                    cancelRequests(RequestKind::Backfill);
                });
                updateBackfill(0);
                dialog->show();
                scheduleNextHost();
            }

        private:
            struct Session
            {
                QPointer<SiteLogoService> active;
                QQueue<QPointer<SiteLogoService>> waiting;
                // An empty result records a completed lookup with no usable logo.
                QHash<QString, QByteArray> results;
                bool dispatchScheduled = false;
            };

            static Session& session()
            {
                static Session state;
                return state;
            }

        public:
            static void clearSessionResults()
            {
                session().results.clear();
            }

        private:

            void scheduleNextHost()
            {
                auto& state = session();
                if (!m_queue.isEmpty() && !state.waiting.contains(this)) {
                    state.waiting.enqueue(this);
                }
                if (state.active || state.waiting.isEmpty() || state.dispatchScheduled) {
                    return;
                }
                state.dispatchScheduled = true;
                QTimer::singleShot(0, QCoreApplication::instance(), [] {
                    auto& dispatch = session();
                    while (!dispatch.active && !dispatch.waiting.isEmpty()) {
                        if (const auto next = dispatch.waiting.dequeue()) {
                            next->processNextHost();
                        }
                    }
                    dispatch.dispatchScheduled = false;
                });
            }

            enum class Step
            {
                Idle,
                HtmlRoot,
                IconCandidate
            };

            bool canFetch() const
            {
                return canFetchForVault(m_dbWidget) && m_db == m_dbWidget->database();
            }

            void bindDatabase(const QSharedPointer<Database>& db)
            {
                m_dbSignals.reset();
                m_groupSignals.reset();
                m_db = db;
                if (!m_db) {
                    return;
                }

                m_dbSignals = std::make_unique<QObject>();
                const auto rebindGroups = [this] { rebuildGroupConnections(); };
                connect(m_db.data(), &Database::groupAdded, m_dbSignals.get(), rebindGroups);
                connect(m_db.data(), &Database::groupRemoved, m_dbSignals.get(), rebindGroups);
                connect(m_db.data(), &Database::groupMoved, m_dbSignals.get(), rebindGroups);
                connect(m_db.data(), &Database::databaseDiscarded, m_dbSignals.get(), [this] { abortAll(); });
                rebuildGroupConnections();
            }

            void rebuildGroupConnections()
            {
                m_groupSignals.reset();
                if (!m_db || !m_db->rootGroup()) {
                    return;
                }
                m_groupSignals = std::make_unique<QObject>();
                const auto handleEntry = [this](Entry* entry) { onEntryChanged(entry); };
                for (Group* group : m_db->rootGroup()->groupsRecursive(true)) {
                    connect(group, &Group::entryAdded, m_groupSignals.get(), handleEntry);
                    connect(group, &Group::entryDataChanged, m_groupSignals.get(), handleEntry);
                }
            }

            void onEntryChanged(Entry* entry)
            {
                if (!Settings::fetchSiteLogos() || !availableForLogo(m_db.data(), entry) || !canFetch()) {
                    return;
                }

                const QUrl origin = normalizedOrigin(entry);
                if (!origin.isValid() || !isFetchableHost(origin) || IconTheme::hasBuiltInBrand(origin)) {
                    return;
                }

                const QPointer<Entry> pointer(entry);
                if (!m_debouncedEntries.contains(pointer)) {
                    m_debouncedEntries.append(pointer);
                }
                m_debounceTimer.start(DebounceMs);
            }

            void flushDebouncedEntries()
            {
                const auto entries = std::move(m_debouncedEntries);
                m_debouncedEntries.clear();
                if (!Settings::fetchSiteLogos() || !canFetch()) {
                    return;
                }

                for (const QPointer<Entry>& pointer : entries) {
                    enqueue(pointer, RequestKind::Automatic);
                }

                scheduleNextHost();
            }

            bool enqueue(Entry* entry, RequestKind kind)
            {
                if (!availableForLogo(m_db.data(), entry)) {
                    return false;
                }
                const auto origin = normalizedOrigin(entry);
                if (!origin.isValid() || !isFetchableHost(origin)
                    || (kind != RequestKind::SingleItem && IconTheme::hasBuiltInBrand(origin))) {
                    return false;
                }
                const auto key = origin.toString();
                auto& pending = m_pendingEntries[key];
                if (std::any_of(pending.cbegin(), pending.cend(), [entry, kind](const PendingEntry& item) {
                        return item.entry == entry && item.kind == kind;
                    })) {
                    return false;
                }
                pending.append({entry, kind});
                if (m_activeOrigin != key && !m_queuedSet.contains(key)) {
                    m_queuedSet.insert(key);
                    m_queue.enqueue(key);
                }
                return true;
            }

            bool isEligible(const PendingEntry& pending, const QString& key) const
            {
                return availableForLogo(m_db.data(), pending.entry) && normalizedOrigin(pending.entry).toString() == key;
            }

            void processNextHost()
            {
                if (!canFetch()) {
                    abortAll();
                    return;
                }

                auto& state = session();
                while (!m_queue.isEmpty()) {
                    const QString key = m_queue.dequeue();
                    m_queuedSet.remove(key);

                    const auto pending = m_pendingEntries.value(key);
                    const auto eligible = [this, &key](const PendingEntry& item) { return isEligible(item, key); };
                    if (std::none_of(pending.cbegin(), pending.cend(), eligible)) {
                        completeLookup(key, {});
                        continue;
                    }

                    const bool explicitLookup = std::any_of(pending.cbegin(), pending.cend(),
                                                            [&eligible](const PendingEntry& item) {
                        return item.kind != RequestKind::Automatic && eligible(item);
                    });
                    const auto result = state.results.constFind(key);
                    if (result != state.results.cend() && (!result->isEmpty() || !explicitLookup)) {
                        completeLookup(key, result.value());
                        continue;
                    }
                    if (result != state.results.cend()) {
                        state.results.remove(key);
                    }
                    const QUrl originUrl(key);
                    if (!isFetchableHost(originUrl)) {
                        completeLookup(key, {});
                        continue;
                    }
                    if (const QByteArray cached = readDiskCachedLogo(originUrl); !cached.isEmpty()) {
                        state.results[key] = cached;
                        completeLookup(key, cached);
                        continue;
                    }

                    state.active = this;
                    m_activeOrigin = key;
                    m_activeOriginUrl = originUrl;
                    m_htmlBaseUrl = m_activeOriginUrl;
                    m_step = Step::HtmlRoot;
                    m_redirects = 0;
                    m_definitive = true;
                    m_candidateQueue.clear();
                    m_triedUrlsForHost.clear();

                    m_hostTimeout.start(HostTimeoutMs);
                    startRequest(m_activeOriginUrl, true);
                    return;
                }
            }

            void startRequest(const QUrl& url, bool isHtml)
            {
                if (!canFetch()) {
                    abortAll();
                    return;
                }

                clearActiveReply();
                m_currentRequestUrl = url;
                m_currentIsHtml = isHtml;
                m_bytesReceived.clear();
                m_truncatedHtml = false;
                m_exceededIconLimit = false;
                m_triedUrlsForHost.insert(url.toString());

                QNetworkRequest request(url);
                request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
                request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
                request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
                request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

                m_reply = getNetMgr()->get(request);
                connect(m_reply, &QIODevice::readyRead, this, &SiteLogoService::onReadyRead);
                connect(m_reply, &QNetworkReply::finished, this, &SiteLogoService::onReplyFinished);
            }

            void onReadyRead()
            {
                if (!m_reply) {
                    return;
                }
                if (!canFetch()) {
                    abortAll();
                    return;
                }

                if (m_currentIsHtml) {
                    const qsizetype remaining = MaxHtmlBytes - m_bytesReceived.size();
                    if (remaining > 0) {
                        m_bytesReceived.append(m_reply->read(remaining));
                    }
                    if (m_bytesReceived.size() >= MaxHtmlBytes) {
                        m_truncatedHtml = true;
                        m_reply->abort();
                    }
                } else {
                    const qsizetype remaining = MaxIconBytes - m_bytesReceived.size();
                    if (remaining > 0) {
                        m_bytesReceived.append(m_reply->read(remaining + 1));
                    }
                    if (m_bytesReceived.size() > MaxIconBytes) {
                        m_exceededIconLimit = true;
                        m_reply->abort();
                    }
                }
            }

            void onReplyFinished()
            {
                QNetworkReply* reply = m_reply;
                if (!reply) {
                    return;
                }
                m_reply = nullptr;
                reply->disconnect(this);
                reply->deleteLater();

                if (!canFetch() || m_activeOrigin.isEmpty()) {
                    abortAll();
                    return;
                }

                if (!m_truncatedHtml && !m_exceededIconLimit) {
                    if (m_currentIsHtml) {
                        const qsizetype remaining = MaxHtmlBytes - m_bytesReceived.size();
                        if (remaining > 0) {
                            m_bytesReceived.append(reply->read(remaining));
                        }
                    } else {
                        const qsizetype remaining = MaxIconBytes - m_bytesReceived.size();
                        if (remaining > 0) {
                            m_bytesReceived.append(reply->read(remaining + 1));
                        }
                        if (m_bytesReceived.size() > MaxIconBytes) {
                            m_exceededIconLimit = true;
                        }
                    }
                }

                if (!m_exceededIconLimit && reply->error() == QNetworkReply::NoError) {
                    QUrl redirectTarget = UrlTools::getRedirectTarget(reply);
                    if (redirectTarget.isValid()) {
                        if (redirectTarget.isRelative()) {
                            redirectTarget = m_currentRequestUrl.resolved(redirectTarget);
                        }
                        redirectTarget.setFragment(QString());
                        redirectTarget.setUserInfo(QString());
                        if (m_redirects < MaxRedirects && isSameOrigin(m_activeOriginUrl, redirectTarget)
                            && !isIcoPath(redirectTarget)) {
                            ++m_redirects;
                            if (m_step == Step::HtmlRoot) {
                                m_htmlBaseUrl = redirectTarget;
                            }
                            startRequest(redirectTarget, m_currentIsHtml);
                            return;
                        }
                    }
                }

                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const bool statusOk = status >= 200 && status < 300;
                const bool ok =
                    !m_exceededIconLimit && statusOk && (reply->error() == QNetworkReply::NoError || m_truncatedHtml);
                // Cache a miss only when every attempted candidate returned a conclusive response.
                const bool definitive = ok || (statusOk && m_exceededIconLimit) || status == 404 || status == 410;
                m_definitive = m_definitive && definitive;
                const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();

                if (m_step == Step::HtmlRoot) {
                    if (status == 0 && reply->error() != QNetworkReply::NoError && !m_truncatedHtml) {
                        finishCurrentHost();
                        return;
                    }
                    if (ok && !m_bytesReceived.isEmpty()) {
                        m_candidateQueue = parseHtmlIconCandidates(m_bytesReceived, m_htmlBaseUrl);
                    }
                    QUrl appleTouch = m_htmlBaseUrl;
                    appleTouch.setPath(QStringLiteral("/apple-touch-icon.png"));
                    appleTouch.setQuery(QString());
                    if (!m_candidateQueue.contains(appleTouch)) {
                        m_candidateQueue.append(appleTouch);
                    }
                    QUrl faviconSvg = appleTouch;
                    faviconSvg.setPath(QStringLiteral("/favicon.svg"));
                    if (!m_candidateQueue.contains(faviconSvg)) {
                        m_candidateQueue.append(faviconSvg);
                    }
                    m_step = Step::IconCandidate;
                    tryNextCandidate();
                    return;
                }

                if (m_step == Step::IconCandidate) {
                    if (ok && !m_bytesReceived.isEmpty()) {
                        const QImage icon = decodeAndNormalizeIcon(m_bytesReceived, contentType, m_currentRequestUrl);
                        const QByteArray serialized = icon.isNull() ? QByteArray{} : Icons::saveToBytes(icon);
                        if (!serialized.isEmpty()) {
                            session().results[m_activeOrigin] = serialized;
                            writeDiskCachedLogo(m_activeOriginUrl, serialized);
                            completeLookup(m_activeOrigin, serialized);
                            finishCurrentHost();
                            return;
                        }
                    }
                    tryNextCandidate();
                }
            }

            void tryNextCandidate()
            {
                while (!m_candidateQueue.isEmpty()) {
                    const QUrl next = m_candidateQueue.takeFirst();
                    if (!next.isValid() || m_triedUrlsForHost.contains(next.toString())) {
                        continue;
                    }
                    m_redirects = 0;
                    startRequest(next, false);
                    return;
                }
                if (m_definitive) {
                    session().results.insert(m_activeOrigin, {});
                }
                completeLookup(m_activeOrigin, {});
                finishCurrentHost();
            }

            void completeLookup(const QString& key, const QByteArray& serialized)
            {
                const auto pending = m_pendingEntries.take(key);
                const auto eligible = [this, &key](const PendingEntry& item) { return isEligible(item, key); };
                if (!serialized.isEmpty() && std::any_of(pending.cbegin(), pending.cend(), eligible)) {
                    applyFetchedIcon(key, pending, serialized);
                } else if (std::any_of(pending.cbegin(), pending.cend(), [&eligible](const PendingEntry& item) {
                               return item.kind == RequestKind::SingleItem && eligible(item);
                           })) {
                    Motion::showToast(m_dbWidget->window(), Text::tr("No usable website logo found"));
                }
                const auto completed = std::count_if(pending.cbegin(), pending.cend(), [](const PendingEntry& item) {
                    return item.kind == RequestKind::Backfill;
                });
                if (m_backfillDialog && completed > 0) {
                    updateBackfill(m_backfillDialog->value() + int(completed));
                }
            }

            void applyFetchedIcon(const QString& key, const QList<PendingEntry>& pending, const QByteArray& serialized)
            {
                const bool wasClean = !m_db->isModified();
                const bool automatic = std::any_of(pending.cbegin(), pending.cend(), [this, &key](const PendingEntry& item) {
                    return item.kind == RequestKind::Automatic && isEligible(item, key);
                });
                QUuid uuid = m_db->metadata()->findCustomIcon(serialized);
                if (uuid.isNull()) {
                    uuid = QUuid::createUuid();
                    m_db->metadata()->addCustomIcon(uuid, serialized);
                }

                for (const auto& item : pending) {
                    if (isEligible(item, key)) {
                        item.entry->setIcon(uuid);
                    }
                }
                if (automatic && wasClean && m_db->isModified()) {
                    Motion::showToast(m_dbWidget->window(), Text::tr("Added website logo — save vault to keep it"));
                }
            }

            void updateBackfill(int completed)
            {
                const int total = m_backfillDialog->maximum();
                m_backfillDialog->setLabelText(Text::tr("Fetching logos %L1 of %L2…")
                                                   .arg(qMin(completed + 1, total))
                                                   .arg(total));
                m_backfillDialog->setValue(completed);
                if (completed >= total) {
                    closeBackfill();
                }
            }

            void closeBackfill()
            {
                if (m_backfillDialog) {
                    m_backfillDialog->hide();
                    m_backfillDialog->deleteLater();
                    m_backfillDialog.clear();
                }
            }

            void cancelRequests(RequestKind kind)
            {
                for (auto it = m_pendingEntries.begin(); it != m_pendingEntries.end();) {
                    it.value().removeIf([kind](const PendingEntry& item) { return item.kind == kind; });
                    if (it.value().isEmpty()) {
                        it = m_pendingEntries.erase(it);
                    } else {
                        ++it;
                    }
                }
                if (!m_activeOrigin.isEmpty() && !m_pendingEntries.contains(m_activeOrigin)) {
                    finishCurrentHost();
                }
            }

            void onHostTimeout()
            {
                completeLookup(m_activeOrigin, {});
                finishCurrentHost();
            }

            void finishCurrentHost()
            {
                m_hostTimeout.stop();
                clearActiveReply();
                m_pendingEntries.remove(m_activeOrigin);
                m_activeOrigin.clear();
                m_activeOriginUrl.clear();
                m_htmlBaseUrl.clear();
                m_step = Step::Idle;
                m_redirects = 0;
                m_candidateQueue.clear();
                m_triedUrlsForHost.clear();
                m_bytesReceived.clear();
                if (session().active == this) {
                    session().active.clear();
                }
                scheduleNextHost();
            }

            void clearActiveReply()
            {
                if (m_reply) {
                    QNetworkReply* reply = m_reply;
                    m_reply = nullptr;
                    reply->disconnect(this);
                    reply->abort();
                    reply->deleteLater();
                }
            }

            void abortAll()
            {
                closeBackfill();
                m_debounceTimer.stop();
                m_hostTimeout.stop();
                clearActiveReply();
                m_debouncedEntries.clear();
                m_queue.clear();
                m_queuedSet.clear();
                m_pendingEntries.clear();
                m_activeOrigin.clear();
                m_activeOriginUrl.clear();
                m_htmlBaseUrl.clear();
                m_step = Step::Idle;
                m_redirects = 0;
                m_candidateQueue.clear();
                m_triedUrlsForHost.clear();
                m_bytesReceived.clear();
                auto& state = session();
                state.waiting.removeAll(this);
                if (state.active == this) {
                    state.active.clear();
                    scheduleNextHost();
                }
            }

            QPointer<DatabaseWidget> m_dbWidget;
            QSharedPointer<Database> m_db;
            std::unique_ptr<QObject> m_dbSignals;
            std::unique_ptr<QObject> m_groupSignals;
            QTimer m_debounceTimer;
            QTimer m_hostTimeout;
            QList<QPointer<Entry>> m_debouncedEntries;
            QQueue<QString> m_queue;
            QSet<QString> m_queuedSet;
            QHash<QString, QList<PendingEntry>> m_pendingEntries;
            QPointer<QProgressDialog> m_backfillDialog;

            QString m_activeOrigin;
            QUrl m_activeOriginUrl;
            QUrl m_htmlBaseUrl;
            QUrl m_currentRequestUrl;
            Step m_step = Step::Idle;
            bool m_currentIsHtml = false;
            bool m_truncatedHtml = false;
            bool m_exceededIconLimit = false;
            bool m_definitive = false;
            int m_redirects = 0;
            QList<QUrl> m_candidateQueue;
            QSet<QString> m_triedUrlsForHost;
            QByteArray m_bytesReceived;
            QPointer<QNetworkReply> m_reply;
        };

        SiteLogoService* serviceFor(DatabaseWidget* widget)
        {
            if (auto* service = widget->findChild<QObject*>(QLatin1String(ServiceObjectName), Qt::FindDirectChildrenOnly)) {
                return static_cast<SiteLogoService*>(service);
            }
            return new SiteLogoService(widget);
        }
    } // namespace

    bool isSameOrigin(const QUrl& origin, const QUrl& candidate)
    {
        return origin.isValid() && candidate.isValid() && !origin.host().isEmpty() && !candidate.host().isEmpty()
               && origin.scheme() == candidate.scheme()
               && stripWww(origin.host()).compare(stripWww(candidate.host()), Qt::CaseInsensitive) == 0
               && effectivePort(origin) == effectivePort(candidate);
    }

    bool canFetchForVault(DatabaseWidget* widget)
    {
        if (!Qafl::isActive() || !widget || widget->isLocked()) {
            return false;
        }
        const auto db = widget->database();
        if (!db || !db->isInitialized()) {
            return false;
        }
        const QFileInfo file(db->filePath());
        return !file.exists() || file.isWritable();
    }

    bool canFetchForEntry(DatabaseWidget* widget, const Entry* entry)
    {
        const QUrl origin = normalizedOrigin(entry);
        return canFetchForVault(widget) && availableForLogo(widget->database().data(), entry)
               && origin.isValid() && isFetchableHost(origin);
    }

    void install(DatabaseWidget* widget)
    {
        const Qafl::Trace::Scope trace("cold-sitelogos-install");
        if (widget) {
            serviceFor(widget);
        }
    }

    void fetchForEntry(DatabaseWidget* widget, Entry* entry)
    {
        if (canFetchForEntry(widget, entry)) {
            serviceFor(widget)->fetchEntry(entry);
        }
    }

    void backfillVault(DatabaseWidget* widget)
    {
        if (canFetchForVault(widget)) {
            serviceFor(widget)->backfill();
        }
    }

    QString backfillTitle()
    {
        return Text::tr("Get logos for existing items…");
    }

    void clearLogoCache()
    {
        SiteLogoService::clearSessionResults();
        const QString dirPath = logoCacheDir();
        if (!dirPath.isEmpty()) {
            QDir dir(dirPath);
            if (dir.exists()) {
                dir.removeRecursively();
            }
        }
    }

    void setAllowLoopbackForTesting(bool allow)
    {
        if (QStandardPaths::isTestModeEnabled()) {
            g_allowLoopbackForTesting = allow;
        }
    }
} // namespace Qafl::SiteLogos

#endif // KPXC_FEATURE_NETWORK
