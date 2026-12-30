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
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/Config.h"

#include <QAbstractTextDocumentLayout>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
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
#include <QTextDocument>
#include <QTimer>
#include <QtMath>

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
        setProperty("qaflSheetRoom", 500);
        Windows::Form form(this);
        m_versionLabel = form.say({});
        m_versionLabel->setObjectName(QStringLiteral("qaflUpdateVersion"));

        m_notesView = new QTextBrowser(this);
        m_notesView->setObjectName(QStringLiteral("qaflUpdateNotes"));
        m_notesView->setAccessibleName(Text::tr("What is new"));
        m_notesView->setOpenExternalLinks(true);
        m_notesView->setFrameShape(QFrame::NoFrame);
        m_notesView->document()->setDocumentMargin(0);
        m_notesView->document()->setIndentWidth(Metrics::s(18));
        // As high as what is new needs, up to about ten lines.
        connect(m_notesView->document()->documentLayout(),
                &QAbstractTextDocumentLayout::documentSizeChanged,
                m_notesView,
                [this](const QSizeF& size) {
                    m_notesView->setFixedHeight(qMin(qCeil(size.height()) + Metrics::s(2), Metrics::s(220)));
                });
        Type::apply(m_notesView, Type::body);
        const auto ink = [this] {
            auto palette = m_notesView->palette();
            palette.setColor(QPalette::Base, QColor(current().bgSurface));
            palette.setColor(QPalette::Text, QColor(current().textPrimary));
            m_notesView->setPalette(palette);
        };
        ink();
        installThemeRefresh(m_notesView, ink);
        form.add(m_notesView);

        m_progressBar = new QProgressBar(this);
        m_progressBar->setObjectName(QStringLiteral("qaflUpdateProgress"));
        Windows::makeThin(m_progressBar);
        m_progressBar->hide();
        form.add(m_progressBar);

        m_statusLabel = form.say({});
        m_statusLabel->setObjectName(QStringLiteral("qaflUpdateStatus"));

        m_primaryButton = new QPushButton(Text::tr("Update"), this);
        m_primaryButton->setObjectName(QStringLiteral("qaflUpdateNow"));
        m_primaryButton->setDefault(true);
        connect(m_primaryButton, &QPushButton::clicked, this, &UpdateDialog::startUpdateDownload);

        m_openWebButton = new QPushButton(Text::tr("Open its page"), this);
        m_openWebButton->setObjectName(QStringLiteral("qaflUpdateWeb"));
        connect(m_openWebButton, &QPushButton::clicked, this, [this] {
            const QUrl target = m_release.htmlUrl.isValid()
                                    ? m_release.htmlUrl
                                    : QUrl(QString::fromLatin1(ReleasesWebUrl));
            QDesktopServices::openUrl(target);
        });

        m_skipButton = new QPushButton(Text::tr("Skip this version"), this);
        m_skipButton->setObjectName(QStringLiteral("qaflUpdateSkip"));
        connect(m_skipButton, &QPushButton::clicked, this, [this] {
            if (!m_release.version.isEmpty()) {
                setSkippedVersion(m_release.version);
            }
            close();
        });

        m_laterButton = new QPushButton(Text::tr("Later"), this);
        m_laterButton->setObjectName(QStringLiteral("qaflUpdateLater"));
        connect(m_laterButton, &QPushButton::clicked, this, [this] {
            if (m_downloading) {
                Manager::instance()->cancelDownload();
                m_downloading = false;
                updateControlStates(false);
                say(Text::tr("Stopped. Nothing was changed."));
                m_progressBar->hide();
            } else {
                close();
            }
        });
        form.endWith(m_primaryButton, {m_openWebButton}, m_laterButton);
        Windows::setLook(m_skipButton, Windows::Look::Words);
        form.lastLine()->addWidget(m_skipButton); // after the stretch, away from the others
        setTabOrder(m_laterButton, m_skipButton);

        auto* mgr = Manager::instance();
        connect(mgr, &Manager::downloadProgress, this, &UpdateDialog::onDownloadProgress);
        connect(mgr, &Manager::verifyingChecksum, this, &UpdateDialog::onVerifyingChecksum);
        connect(mgr, &Manager::installerReady, this, &UpdateDialog::onInstallerReady);
        connect(mgr, &Manager::downloadFailed, this, &UpdateDialog::onDownloadFailed);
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
        m_openWebButton->setText(Text::tr("Open its page"));
        setWindowTitle(Text::tr("Checking for updates…"));
        m_versionLabel->setText(Text::tr("You have %1.").arg(isolateLtr(currentAppVersion())));
        m_notesView->hide();
        say(QString());
        m_progressBar->setRange(0, 0);
        m_progressBar->show();
        m_skipButton->hide();
        m_openWebButton->hide();
        m_primaryButton->hide();
        m_laterButton->setText(Text::tr("Close"));
        Windows::setLook(m_laterButton, Windows::Look::Other);
    }

    void UpdateDialog::showRelease(const ReleaseInfo& info)
    {
        m_release = info;
        m_unverifiedUpdate = false;
        setWindowTitle(Text::tr("Qafl %1 is ready").arg(isolateLtr(info.version)));
        m_versionLabel->setText(Text::tr("You have %1.").arg(isolateLtr(currentAppVersion())));
        showNotes(info);
        say(Text::tr("Your vault locks, Qafl restarts, and you are back in a moment. Before that it checks that the update "
                     "really comes from Qafl."));
        m_progressBar->hide();
        m_skipButton->show();
        m_openWebButton->hide();
        m_primaryButton->setText(Text::tr("Update"));
        m_primaryButton->show();
        Windows::setLook(m_openWebButton, Windows::Look::Other);
        Windows::setLook(m_laterButton, Windows::Look::Words);
        m_laterButton->setText(Text::tr("Later"));
        updateControlStates(false);
    }

    void UpdateDialog::showUnverifiedRelease(const ReleaseInfo& info)
    {
        m_release = info;
        m_unverifiedUpdate = true;
        m_downloading = false;
        setWindowTitle(Text::tr("Qafl %1 is ready").arg(isolateLtr(info.version)));
        m_versionLabel->setText(Text::tr("You have %1.").arg(isolateLtr(currentAppVersion())));
        showNotes(info);
        say(
            Text::tr("Qafl could not check that this update really comes from Qafl, so it does not install it by itself."));
        m_progressBar->hide();
        m_skipButton->show();
        m_openWebButton->setText(Text::tr("Open its page"));
        m_openWebButton->show();
        m_primaryButton->hide();
        Windows::setLook(m_openWebButton, Windows::Look::Main);
        Windows::setLook(m_laterButton, Windows::Look::Words);
        m_laterButton->setText(Text::tr("Later"));
        m_laterButton->setEnabled(true);
    }

    void UpdateDialog::showUpToDate()
    {
        m_release = {};
        m_unverifiedUpdate = false;
        m_openWebButton->setText(Text::tr("Open its page"));
        setWindowTitle(Text::tr("You have the newest Qafl"));
        m_versionLabel->setText(Text::tr("You have %1.").arg(isolateLtr(currentAppVersion())));
        m_notesView->hide();
        say(QString());
        m_progressBar->hide();
        m_skipButton->hide();
        m_openWebButton->hide();
        m_primaryButton->hide();
        m_laterButton->setText(Text::tr("Close"));
        Windows::setLook(m_laterButton, Windows::Look::Main);
    }

    void UpdateDialog::showError(const QString& message)
    {
        m_unverifiedUpdate = false;
        m_openWebButton->setText(Text::tr("Open its page"));
        setWindowTitle(Text::tr("Could not check for updates"));
        m_versionLabel->setText(Text::tr("You have %1.").arg(isolateLtr(currentAppVersion())));
        m_notesView->hide();
        say(message);
        m_progressBar->hide();
        m_skipButton->hide();
        m_openWebButton->show();
        m_primaryButton->hide();
        m_laterButton->setText(Text::tr("Close"));
        Windows::setLook(m_openWebButton, Windows::Look::Main);
        Windows::setLook(m_laterButton, Windows::Look::Words);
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

    void UpdateDialog::reject()
    {
        if (m_downloading) {
            Manager::instance()->cancelDownload();
            m_downloading = false;
        }
        QDialog::reject();
    }

    void UpdateDialog::say(const QString& text)
    {
        m_statusLabel->setText(text);
        m_statusLabel->setVisible(!text.isEmpty());
    }

    void UpdateDialog::showNotes(const ReleaseInfo& info)
    {
        if (info.releaseNotes.isEmpty()) {
            m_notesView->setPlainText(Text::tr("Small improvements and fixes."));
        } else {
            m_notesView->setMarkdown(info.releaseNotes);
        }
        m_notesView->show();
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
        say(Text::tr("Getting ready…"));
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
                say(Text::tr("%1 of %2 is here, %3")
                                           .arg(formatBytes(received), formatBytes(total), speedText));
            } else {
                say(
                    Text::tr("%1 of %2 is here").arg(formatBytes(received), formatBytes(total)));
            }
        } else {
            m_progressBar->setRange(0, 0);
            if (!speedText.isEmpty()) {
                say(
                    Text::tr("%1 is here, %2").arg(formatBytes(received), speedText));
            } else {
                say(Text::tr("%1 is here").arg(formatBytes(received)));
            }
        }
    }

    void UpdateDialog::onVerifyingChecksum()
    {
        if (!m_downloading) {
            return;
        }
        m_progressBar->setRange(0, 0);
        say(Text::tr("Checking that it really comes from Qafl…"));
    }

    void UpdateDialog::onInstallerReady(const QString& path, const ReleaseInfo&)
    {
        m_downloading = false;
        say(Text::tr("It does. Starting…"));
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
        say(error);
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
        m_laterButton->setText(busy ? Text::tr("Stop") : Text::tr("Later"));
    }
} // namespace Qafl::Updater
