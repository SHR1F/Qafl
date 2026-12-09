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
#include "gui/styles/qafl/QaflMetrics.h"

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
        setMinimumWidth(Metrics::s(480));
        resize(Metrics::s(520), Metrics::s(420));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(
            Metrics::s(Metrics::Space6), Metrics::s(Metrics::Space6), Metrics::s(Metrics::Space6), Metrics::s(20));
        root->setSpacing(Metrics::s(14));

        auto* header = new QHBoxLayout();
        header->setContentsMargins(0, 0, 0, 0);
        header->setSpacing(Metrics::s(14));

        m_iconLabel = new QLabel(this);
        m_iconLabel->setFixedSize(Metrics::s(48), Metrics::s(48));
        if (icons()) {
            m_iconLabel->setPixmap(icons()->applicationIcon().pixmap(Metrics::size(48, 48), devicePixelRatioF()));
        }
        header->addWidget(m_iconLabel, 0, Qt::AlignTop);

        auto* headingCol = new QVBoxLayout();
        headingCol->setContentsMargins(0, Metrics::s(2), 0, 0);
        headingCol->setSpacing(Metrics::s(Metrics::Space1));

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
        m_progressBar->setFixedHeight(Metrics::s(6));
        m_progressBar->hide();
        root->addWidget(m_progressBar);

        auto* actions = new QHBoxLayout();
        actions->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
        actions->setSpacing(Metrics::s(Metrics::Space2));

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
