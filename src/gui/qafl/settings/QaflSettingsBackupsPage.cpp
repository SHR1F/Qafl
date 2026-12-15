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

#include "gui/qafl/settings/QaflSettingsPages.h"

#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"

#include "autotype/AutoType.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Tools.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "quickunlock/QuickUnlockInterface.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"
#endif

#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#ifdef KPXC_FEATURE_NETWORK
#include <QNetworkAccessManager>
#endif
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringList>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QVector>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <utility>

#include "gui/qafl/settings/QaflSettingsPages_p.h"

namespace Qafl::SettingsPages
{
    using detail::addOptionRow;

    namespace
    {
#ifdef KPXC_FEATURE_NETWORK
        // Result of the synced-folder probes. They touch the disk (and on Windows several drive
        // letters), so they run off the GUI thread and the panel fills in when they finish.
        struct CloudProbe
        {
            QString vaultPath;
            QList<Qafl::Cloud::DetectedSyncFolder> folders;
            Qafl::Cloud::CloudFilePinStatus pin;
            QString autoFolder;
            bool done = false;
        };

        struct CloudProbeState
        {
            CloudProbe cache;
            bool running = false;
            bool rerun = false;
            std::function<void()> start;
        };

        CloudProbe probeCloud(const QString& vaultPath)
        {
            CloudProbe probe;
            probe.vaultPath = vaultPath;
            probe.folders = Qafl::Cloud::CloudSyncManager::detectCloudFolders();
            if (!vaultPath.isEmpty()) {
                probe.pin = Qafl::Cloud::SyncedFolderProvider::inspectWindowsCloudFileStatus(vaultPath);
                probe.autoFolder = Qafl::Cloud::SyncedFolderProvider::detectProviderForPath(vaultPath);
            }
            probe.done = true;
            return probe;
        }
#endif

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };

        struct BackupEntry
        {
            QString fileName;
            QString absolutePath;
            QDateTime lastModified;
            qint64 sizeBytes = 0;
        };

        QString formatBytes(qint64 bytes)
        {
            if (bytes < 1024) {
                return Text::tr("%1 B").arg(Qafl::formatNumber(static_cast<int>(bytes)));
            }
            if (bytes < 1024 * 1024) {
                return Text::tr("%1 KB").arg(Qafl::formatNumber(static_cast<int>((bytes + 512) / 1024)));
            }
            const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
            return Text::tr("%1 MB").arg(Qafl::isolateLtr(QString::number(mb, 'f', 1)));
        }

        void addBackupPathOption(CalmPage& page,
                                 Section& section,
                                 QLabel* label,
                                 QLineEdit* pathEdit,
                                 QPushButton* browseButton,
                                 const QString& description)
        {
            if (!pathEdit || !browseButton) {
                return;
            }
            auto* row = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(Metrics::margins(0, 4));
            rowLayout->setSpacing(Metrics::s(Metrics::Space1));

            if (label) {
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                label->setBuddy(pathEdit);
                Type::apply(label, Type::bodyStrong);
                rowLayout->addWidget(label);
            }
            auto* inputRow = new QHBoxLayout();
            inputRow->setContentsMargins(0, 0, 0, 0);
            inputRow->setSpacing(Metrics::s(Metrics::Space2));
            pathEdit->setLayoutDirection(Qt::LeftToRight);
            pathEdit->setAccessibleDescription(description);
            browseButton->setAccessibleDescription(description);
            inputRow->addWidget(pathEdit, 1);
            inputRow->addWidget(browseButton, 0);
            rowLayout->addLayout(inputRow);
            rowLayout->addWidget(makeCaption(row, description));

            addOptionRow(section, row, true);
            ++section.visibleOptions;
            page.tabOrder.append(pathEdit);
            page.tabOrder.append(browseButton);
        }
    } // namespace

    namespace detail
    {
            /// Builds two pages: Backup (automatic backups, recent backups with non-destructive restore)
            /// and Sync (cloud sync, synced folders and storage mode options).
            void SettingsController::buildBackupsPage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsBackupsScroll", "qaflSettingsBackupsPage");
                m_backupsScroll = page.scroll;
                makePageTitle(page, Text::tr("Backup"));

                auto autoBackups = addSection(page, Text::tr("Automatic backups"), "qaflSectionBackups");
                if (auto* backupBeforeSave =
                        findWidget<QCheckBox>(generalContents, "backupBeforeSaveCheckBox", generalWidget)) {
                    backupBeforeSave->setText(Text::tr("Back up before every save"));
                    addCheckOption(page,
                                   autoBackups,
                                   backupBeforeSave,
                                   Text::tr("Keep a copy of the previous version each time the vault is saved."));
                }
                auto* backupLocationLabel = findWidget<QLabel>(generalContents, "label", generalWidget);
                if (backupLocationLabel) {
                    backupLocationLabel->setText(Text::tr("Backup location"));
                }
                addBackupPathOption(
                    page,
                    autoBackups,
                    backupLocationLabel,
                    findWidget<QLineEdit>(generalContents, "backupFilePath", generalWidget),
                    findWidget<QPushButton>(generalContents, "backupFilePathPicker", generalWidget),
                    Text::tr("Use {DB_FILENAME} for the vault name."));
                finalizeSection(autoBackups);

                // Recent backups list (scanned asynchronously off the GUI thread).
                auto history = addSection(page, Text::tr("Recent backups"), "qaflSectionBackupHistory");
                m_backupList = new QListWidget(history.card);
                m_backupList->setObjectName(QStringLiteral("qaflSettingsBackupList"));
                m_backupList->setAccessibleName(Text::tr("Recent backups"));
                m_backupList->setAccessibleDescription(Text::tr("Local backup files found for the current vault."));
                m_backupList->setFixedHeight(Metrics::s(40));
                addOptionRow(history, m_backupList, false);
                ++history.visibleOptions;
                page.tabOrder.append(m_backupList);

                m_restoreBackupButton = new QPushButton(Text::tr("Restore as a copy…"), history.card);
                m_restoreBackupButton->setObjectName(QStringLiteral("qaflSettingsRestoreBackupButton"));
                m_restoreBackupButton->setProperty("qaflDialogAction", QStringLiteral("secondary"));
                m_restoreBackupButton->setAccessibleName(Text::tr("Restore as a copy"));
                m_restoreBackupButton->setAccessibleDescription(
                    Text::tr("Open the selected backup as a separate copy without modifying your current vault."));
                m_restoreBackupButton->setEnabled(false);
                connect(m_restoreBackupButton, &QPushButton::clicked, this, [this] {
                    const auto* item = m_backupList ? m_backupList->currentItem() : nullptr;
                    const QString srcPath = item ? item->data(Qt::UserRole).toString() : QString();
                    if (srcPath.isEmpty() || !QFileInfo::exists(srcPath)) {
                        return;
                    }
                    const QFileInfo srcInfo(srcPath);
                    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
                    const QString copyPath = srcInfo.dir().filePath(
                        QStringLiteral("%1-restored-copy-%2.kdbx").arg(srcInfo.completeBaseName(), stamp));
                    // Copy off the GUI thread: a backup on a slow or synced drive can take a while.
                    m_restoreBackupButton->setEnabled(false);
                    auto* watcher = new QFutureWatcher<bool>(this);
                    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, copyPath] {
                        const bool copied = watcher->result();
                        watcher->deleteLater();
                        if (m_restoreBackupButton) {
                            m_restoreBackupButton->setEnabled(m_backupList && m_backupList->currentItem());
                        }
                        if (!copied) {
                            return;
                        }
                        if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                            if (auto* tabs = mw->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                                tabs->addDatabaseTab(copyPath);
                            }
                        }
                    });
                    watcher->setFuture(QtConcurrent::run([srcPath, copyPath] { return QFile::copy(srcPath, copyPath); }));
                });
                addSettingsRow(
                    page,
                    history,
                    Text::tr("Non-destructive restore"),
                    Text::tr("Opens a copy; your current vault is untouched."),
                    m_restoreBackupButton);
                page.tabOrder.append(m_restoreBackupButton);
                finalizeSection(history);
                recordTabOrder(page.tabOrder);
                registerPage(BackupsPage, Text::tr("Backup"), "document-save", page.scroll);

                auto syncPage = createScrollPage(m_stack, "qaflSettingsSyncScroll", "qaflSettingsSyncPage");
                makePageTitle(syncPage, Text::tr("Sync"));

                // Cloud sync & synced-folder slot wired to CloudSyncManager.
                auto syncSection =
                    addSection(syncPage, Text::tr("Cloud sync and synced folders"), "qaflSectionCloudSync");
                m_cloudSyncSlot = syncSection.card;
                m_cloudSyncSlot->setObjectName(QStringLiteral("qaflCloudSyncSlot"));
#ifdef KPXC_FEATURE_NETWORK
                auto* cloudHost = new QWidget(syncSection.card);
                cloudHost->setObjectName(QStringLiteral("qaflCloudSyncPanel"));
                auto* cloudLayout = new QVBoxLayout(cloudHost);
                cloudLayout->setContentsMargins(0, 0, 0, 0);
                cloudLayout->setSpacing(Metrics::s(Metrics::Space3));

                const QString privacyNoteText = Text::tr("Only your encrypted vault file is uploaded.");

                // 1) Top Storage Mode 3-segment selector: Local only | Cloud + Local | Cloud only
                auto* modeRow = new QHBoxLayout();
                modeRow->setContentsMargins(0, 0, 0, 0);
                modeRow->setSpacing(Metrics::s(10));
                auto* modeLabel = new QLabel(Text::tr("Storage mode"), cloudHost);
                modeLabel->setTextFormat(Qt::PlainText);
                Type::apply(modeLabel, Type::bodyStrong);
                auto* storageModeSeg = new SettingsSegmented(cloudHost);
                storageModeSeg->setObjectName(QStringLiteral("qaflCloudStorageModeSeg"));
                storageModeSeg->addSegment(
                    QStringLiteral("qaflCloudModeLocal"),
                    Text::tr("Local only"),
                    static_cast<int>(Qafl::Cloud::StorageMode::LocalOnly),
                    Text::tr("Your vault stays on this PC."));
                storageModeSeg->addSegment(
                    QStringLiteral("qaflCloudModeCloudLocal"),
                    Text::tr("Cloud + Local"),
                    static_cast<int>(Qafl::Cloud::StorageMode::CloudAndLocal),
                    Text::tr("Recommended. Works offline and syncs automatically."));
                storageModeSeg->addSegment(
                    QStringLiteral("qaflCloudModeCloudOnly"),
                    Text::tr("Cloud only"),
                    static_cast<int>(Qafl::Cloud::StorageMode::CloudOnly),
                    Text::tr("Kept in your cloud; the local cache is wiped on lock."));
                // Title and its one-line description on the left, the choice on the right, like every other row.
                auto* modeText = new QVBoxLayout();
                modeText->setContentsMargins(0, 0, 0, 0);
                modeText->setSpacing(Metrics::s(2));
                modeText->addWidget(modeLabel);
                auto* modeCaption = makeCaption(cloudHost, {});
                modeCaption->setObjectName(QStringLiteral("qaflCloudModeCaption"));
                modeText->addWidget(modeCaption);
                modeRow->addLayout(modeText, 1);
                modeRow->addWidget(storageModeSeg, 0, Qt::AlignVCenter);
                cloudLayout->addLayout(modeRow);

                // 2) Active vault status row
                auto* statusRow = new QHBoxLayout();
                statusRow->setContentsMargins(0, 0, 0, 0);
                statusRow->setSpacing(Metrics::s(10));
                auto* statusCol = new QVBoxLayout();
                statusCol->setContentsMargins(0, 0, 0, 0);
                statusCol->setSpacing(Metrics::s(2));
                auto* statusTitle = new QLabel(cloudHost);
                statusTitle->setObjectName(QStringLiteral("qaflCloudStatusTitle"));
                statusTitle->setTextFormat(Qt::PlainText);
                statusTitle->setWordWrap(true);
                Type::apply(statusTitle, Type::bodyStrong);
                auto* statusDetail = makeCaption(cloudHost, {});
                statusDetail->setObjectName(QStringLiteral("qaflCloudStatusDetail"));
                statusCol->addWidget(statusTitle);
                statusCol->addWidget(statusDetail);

                auto* statusPill = new QLabel(cloudHost);
                statusPill->setObjectName(QStringLiteral("qaflCloudStatusPill"));
                statusPill->setTextFormat(Qt::PlainText);
                statusPill->setAlignment(Qt::AlignCenter);
                statusPill->setContentsMargins(Metrics::margins(8, 2));
                Type::apply(statusPill, Type::badge);

                auto* syncNowBtn = new QPushButton(Text::tr("Sync now"), cloudHost);
                syncNowBtn->setObjectName(QStringLiteral("qaflCloudSyncNowButton"));
                syncNowBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                syncNowBtn->setAutoDefault(false);
                syncNowBtn->setAccessibleDescription(privacyNoteText);
                auto* disconnectBtn = new QPushButton(Text::tr("Disconnect"), cloudHost);
                disconnectBtn->setObjectName(QStringLiteral("qaflCloudDisconnectButton"));
                disconnectBtn->setProperty("qaflSecondaryButton", true);
                disconnectBtn->setAutoDefault(false);
                disconnectBtn->setAccessibleDescription(privacyNoteText);

                statusRow->addLayout(statusCol, 1);
                statusRow->addWidget(statusPill, 0, Qt::AlignVCenter);
                statusRow->addWidget(syncNowBtn, 0, Qt::AlignVCenter);
                statusRow->addWidget(disconnectBtn, 0, Qt::AlignVCenter);
                cloudLayout->addLayout(statusRow);

                // 3) 1-Click Instant Detected Synced Folder Banner (zero OAuth setup!)
                auto* quickFolderBanner = new QWidget(cloudHost);
                quickFolderBanner->setObjectName(QStringLiteral("qaflCloudQuickFolderBanner"));
                auto* quickFolderRow = new QHBoxLayout(quickFolderBanner);
                quickFolderRow->setContentsMargins(0, 0, 0, 0);
                quickFolderRow->setSpacing(Metrics::s(Metrics::Space2));
                auto* quickFolderLabel = makeCaption(quickFolderBanner, {});
                quickFolderLabel->setObjectName(QStringLiteral("qaflCloudQuickFolderLabel"));
                auto* quickFolderBtn = new QPushButton(quickFolderBanner);
                quickFolderBtn->setObjectName(QStringLiteral("qaflCloudQuickFolderButton"));
                quickFolderBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                quickFolderBtn->setAutoDefault(false);
                quickFolderBtn->setAccessibleDescription(
                    Text::tr("Detected on this PC — instant sync with no sign-in setup required."));
                quickFolderRow->addWidget(quickFolderLabel, 1);
                quickFolderRow->addWidget(quickFolderBtn, 0, Qt::AlignVCenter);
                quickFolderBanner->hide();
                cloudLayout->addWidget(quickFolderBanner);

                // 4) Provider selector + setup stack
                auto* providerWrap = new QWidget(cloudHost);
                providerWrap->setObjectName(QStringLiteral("qaflCloudProviderWrap"));
                auto* providerWrapLayout = new QVBoxLayout(providerWrap);
                providerWrapLayout->setContentsMargins(0, 0, 0, 0);
                providerWrapLayout->setSpacing(Metrics::s(10));

                auto* pickerRow = new QHBoxLayout();
                pickerRow->setContentsMargins(0, 0, 0, 0);
                pickerRow->setSpacing(Metrics::s(Metrics::Space2));
                auto* pickerLabel = new QLabel(Text::tr("Sync provider"), providerWrap);
                pickerLabel->setTextFormat(Qt::PlainText);
                Type::apply(pickerLabel, Type::bodyStrong);
                auto* providerCombo = new QComboBox(providerWrap);
                providerCombo->setObjectName(QStringLiteral("qaflCloudProviderCombo"));
                providerCombo->setAccessibleName(pickerLabel->text());
                providerCombo->setAccessibleDescription(privacyNoteText);
                providerCombo->addItem(Text::tr("Synced folder (OneDrive, Dropbox, Google Drive)"),
                                       static_cast<int>(Qafl::Cloud::ProviderType::SyncedFolder));
                providerCombo->addItem(Text::tr("Google Drive"),
                                       static_cast<int>(Qafl::Cloud::ProviderType::GoogleDrive));
                providerCombo->addItem(Text::tr("Dropbox"), static_cast<int>(Qafl::Cloud::ProviderType::Dropbox));
                providerCombo->addItem(Text::tr("WebDAV / Nextcloud"),
                                       static_cast<int>(Qafl::Cloud::ProviderType::WebDav));
                pickerLabel->setBuddy(providerCombo);
                pickerRow->addWidget(pickerLabel);
                pickerRow->addWidget(providerCombo, 1);
                providerWrapLayout->addLayout(pickerRow);

                auto* providerStack = new QStackedWidget(providerWrap);
                providerStack->setObjectName(QStringLiteral("qaflCloudProviderStack"));

                // Page 0: Synced Folder (zero-OAuth)
                auto* folderPage = new QWidget(providerStack);
                auto* folderLayout = new QVBoxLayout(folderPage);
                folderLayout->setContentsMargins(0, 0, 0, 0);
                folderLayout->setSpacing(Metrics::s(Metrics::Space2));
                auto* folderCombo = new QComboBox(folderPage);
                folderCombo->setObjectName(QStringLiteral("qaflCloudSyncedFolderCombo"));
                folderCombo->setAccessibleName(Text::tr("Synced folder (OneDrive, Dropbox, Google Drive)"));
                folderCombo->setAccessibleDescription(privacyNoteText);
                auto* folderPinNote = makeCaption(folderPage, {});
                folderPinNote->setObjectName(QStringLiteral("qaflCloudFolderPinNote"));
                auto* connectFolderBtn = new QPushButton(Text::tr("Use synced folder"), folderPage);
                connectFolderBtn->setObjectName(QStringLiteral("qaflCloudConnectFolderButton"));
                connectFolderBtn->setProperty("qaflSecondaryButton", true);
                connectFolderBtn->setAutoDefault(false);
                connectFolderBtn->setAccessibleDescription(privacyNoteText);
                auto* folderActionRow = new QHBoxLayout();
                folderActionRow->setContentsMargins(0, 0, 0, 0);
                folderActionRow->addWidget(folderCombo, 1);
                folderActionRow->addWidget(connectFolderBtn);
                folderLayout->addLayout(folderActionRow);
                folderLayout->addWidget(folderPinNote);
                providerStack->addWidget(folderPage);

                // Page 1: OAuth 2.0 PKCE (Google Drive / Dropbox / OneDrive)
                auto* oauthPage = new QWidget(providerStack);
                auto* oauthLayout = new QVBoxLayout(oauthPage);
                oauthLayout->setContentsMargins(0, 0, 0, 0);
                oauthLayout->setSpacing(Metrics::s(Metrics::Space2));
                auto* oauthInfo = makeCaption(
                    oauthPage,
                    Text::tr("Signs in through your default browser using OAuth 2.0 + PKCE. Tokens are stored "
                             "encrypted with your OS keychain (Windows DPAPI)."));

                auto* oauthActionRow = new QHBoxLayout();
                oauthActionRow->setContentsMargins(0, 0, 0, 0);
                oauthActionRow->setSpacing(Metrics::s(Metrics::Space2));
                auto* oauthSignInBtn = new QPushButton(Text::tr("Sign in with browser…"), oauthPage);
                oauthSignInBtn->setObjectName(QStringLiteral("qaflCloudOAuthSignInButton"));
                oauthSignInBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                oauthSignInBtn->setAutoDefault(false);
                oauthSignInBtn->setAccessibleDescription(oauthInfo->text());

                auto* oauthCancelBtn = new QPushButton(Text::tr("Cancel sign-in"), oauthPage);
                oauthCancelBtn->setObjectName(QStringLiteral("qaflCloudOAuthCancelButton"));
                oauthCancelBtn->setProperty("qaflSecondaryButton", true);
                oauthCancelBtn->setAutoDefault(false);
                oauthCancelBtn->setAccessibleDescription(Text::tr("Cancel the in-progress browser sign-in."));
                oauthCancelBtn->hide();

                auto* oauthCredsToggle = new QPushButton(Text::tr("Use custom OAuth app"), oauthPage);
                oauthCredsToggle->setObjectName(QStringLiteral("qaflCloudOAuthCredsToggle"));
                oauthCredsToggle->setProperty("qaflLinkButton", true);
                oauthCredsToggle->setCheckable(true);
                oauthCredsToggle->setAutoDefault(false);
                oauthCredsToggle->setCursor(Qt::PointingHandCursor);
                oauthCredsToggle->setAccessibleDescription(
                    Text::tr("Configure a custom OAuth Desktop Client ID and Client Secret for this provider."));

                oauthActionRow->addWidget(oauthSignInBtn);
                oauthActionRow->addWidget(oauthCancelBtn);
                oauthActionRow->addStretch(1);
                oauthActionRow->addWidget(oauthCredsToggle);

                auto* oauthCredsWrap = new QWidget(oauthPage);
                oauthCredsWrap->setObjectName(QStringLiteral("qaflCloudOAuthCredsWrap"));
                auto* oauthCredsLayout = new QVBoxLayout(oauthCredsWrap);
                oauthCredsLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                oauthCredsLayout->setSpacing(Metrics::s(6));
                auto* clientIdEdit = new QLineEdit(oauthCredsWrap);
                clientIdEdit->setObjectName(QStringLiteral("qaflCloudOAuthClientId"));
                clientIdEdit->setPlaceholderText(Text::tr("Custom OAuth Desktop Client ID (optional if built in)"));
                clientIdEdit->setAccessibleName(clientIdEdit->placeholderText());
                clientIdEdit->setAccessibleDescription(oauthInfo->text());
                Qafl::setLtrText(clientIdEdit);
                auto* clientSecretEdit = new QLineEdit(oauthCredsWrap);
                clientSecretEdit->setObjectName(QStringLiteral("qaflCloudOAuthClientSecret"));
                clientSecretEdit->setEchoMode(QLineEdit::Password);
                clientSecretEdit->setPlaceholderText(
                    Text::tr("OAuth Desktop Client Secret (required by Google Desktop OAuth)"));
                clientSecretEdit->setAccessibleName(clientSecretEdit->placeholderText());
                clientSecretEdit->setAccessibleDescription(
                    Text::tr("Stored encrypted with Windows DPAPI and never saved in plaintext configuration files."));
                Qafl::setLtrText(clientSecretEdit);
                auto* oauthCredsHint = makeCaption(
                    oauthCredsWrap,
                    Text::tr("Google Desktop OAuth requires both Client ID and Client Secret. Credentials are "
                             "stored encrypted with Windows DPAPI and never written to qafl.ini."));
                oauthCredsLayout->addWidget(clientIdEdit);
                oauthCredsLayout->addWidget(clientSecretEdit);
                oauthCredsLayout->addWidget(oauthCredsHint);
                oauthCredsWrap->hide();

                connect(oauthCredsToggle, &QPushButton::toggled, oauthCredsWrap, &QWidget::setVisible);

                oauthLayout->addWidget(oauthInfo);
                oauthLayout->addLayout(oauthActionRow);
                oauthLayout->addWidget(oauthCredsWrap);
                providerStack->addWidget(oauthPage);

                // Page 2: WebDAV / Nextcloud
                auto* webdavPage = new QWidget(providerStack);
                auto* webdavLayout = new QVBoxLayout(webdavPage);
                webdavLayout->setContentsMargins(0, 0, 0, 0);
                webdavLayout->setSpacing(Metrics::s(Metrics::Space2));
                auto* webdavUrlEdit = new QLineEdit(webdavPage);
                webdavUrlEdit->setObjectName(QStringLiteral("qaflCloudWebDavUrl"));
                webdavUrlEdit->setPlaceholderText(QStringLiteral("https://cloud.example.com/remote.php/dav/files/user/Qafl/"));
                webdavUrlEdit->setAccessibleName(Text::tr("WebDAV / Nextcloud"));
                webdavUrlEdit->setAccessibleDescription(privacyNoteText);
                Qafl::setLtrText(webdavUrlEdit);
                auto* webdavUserEdit = new QLineEdit(webdavPage);
                webdavUserEdit->setObjectName(QStringLiteral("qaflCloudWebDavUser"));
                webdavUserEdit->setPlaceholderText(Text::tr("Username"));
                webdavUserEdit->setAccessibleName(webdavUserEdit->placeholderText());
                webdavUserEdit->setAccessibleDescription(privacyNoteText);
                Qafl::setLtrText(webdavUserEdit);
                auto* webdavPassEdit = new QLineEdit(webdavPage);
                webdavPassEdit->setObjectName(QStringLiteral("qaflCloudWebDavPass"));
                webdavPassEdit->setEchoMode(QLineEdit::Password);
                webdavPassEdit->setPlaceholderText(Text::tr("App password"));
                webdavPassEdit->setAccessibleName(webdavPassEdit->placeholderText());
                webdavPassEdit->setAccessibleDescription(privacyNoteText);
                Qafl::setLtrText(webdavPassEdit);
                auto* connectWebDavBtn = new QPushButton(Text::tr("Connect WebDAV"), webdavPage);
                connectWebDavBtn->setObjectName(QStringLiteral("qaflCloudConnectWebDavButton"));
                connectWebDavBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                connectWebDavBtn->setAutoDefault(false);
                connectWebDavBtn->setAccessibleDescription(privacyNoteText);
                auto* webdavCredRow = new QHBoxLayout();
                webdavCredRow->setContentsMargins(0, 0, 0, 0);
                webdavCredRow->setSpacing(Metrics::s(Metrics::Space2));
                webdavCredRow->addWidget(webdavUserEdit, 1);
                webdavCredRow->addWidget(webdavPassEdit, 1);
                webdavCredRow->addWidget(connectWebDavBtn);
                webdavLayout->addWidget(webdavUrlEdit);
                webdavLayout->addLayout(webdavCredRow);
                providerStack->addWidget(webdavPage);

                providerWrapLayout->addWidget(providerStack);
                // A stacked widget is as tall as its tallest page, which left a large empty gap under the
                // short synced-folder page. Only the page in front takes part in the size.
                const auto fitProviderStack = [providerStack](int current) {
                    for (int i = 0; i < providerStack->count(); ++i) {
                        providerStack->widget(i)->setSizePolicy(QSizePolicy::Preferred,
                                                                i == current ? QSizePolicy::Preferred : QSizePolicy::Ignored);
                    }
                    providerStack->updateGeometry();
                };
                connect(providerStack, &QStackedWidget::currentChanged, providerStack, fitProviderStack);
                fitProviderStack(providerStack->currentIndex());
                cloudLayout->addWidget(providerWrap);

                auto* cloudFeedback = makeCaption(cloudHost, {});
                cloudFeedback->setObjectName(QStringLiteral("qaflCloudFeedback"));
                cloudFeedback->hide();
                cloudLayout->addWidget(cloudFeedback);

                auto* privacyNote = makeCaption(cloudHost, privacyNoteText);
                privacyNote->setObjectName(QStringLiteral("qaflCloudSyncPrivacyNote"));
                cloudLayout->addWidget(privacyNote);

                // Keep active OAuthLoopback owned by CloudSyncManager (app-lifetime) so closing or switching
                // Settings while signing in in the browser never aborts the loopback listener!
                auto activeOAuth = std::make_shared<QPointer<Qafl::Cloud::OAuthLoopback>>();
                auto desiredMode = std::make_shared<Qafl::Cloud::StorageMode>(Qafl::Cloud::StorageMode::CloudAndLocal);
                auto* syncMgrForNet = Qafl::Cloud::CloudSyncManager::instance();
                auto* oauthNetMgr = syncMgrForNet->findChild<QNetworkAccessManager*>(QStringLiteral("qaflCloudOAuthNetMgr"));
                if (!oauthNetMgr) {
                    oauthNetMgr = new QNetworkAccessManager(syncMgrForNet);
                    oauthNetMgr->setObjectName(QStringLiteral("qaflCloudOAuthNetMgr"));
                }

                const auto activeVaultWidget = [this]() -> DatabaseWidget* {
                    if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                        if (auto* tabs = mw->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                            if (auto* dw = tabs->currentDatabaseWidget();
                                dw && !dw->isLocked() && dw->database() && !dw->database()->filePath().isEmpty()) {
                                return dw;
                            }
                        }
                    }
                    return nullptr;
                };

                const auto activeVaultPath = [activeVaultWidget]() -> QString {
                    if (auto* dw = activeVaultWidget()) {
                        return dw->database()->filePath();
                    }
                    return {};
                };

                const auto modeDescription = [](Qafl::Cloud::StorageMode mode) -> QString {
                    switch (mode) {
                    case Qafl::Cloud::StorageMode::LocalOnly:
                        return Text::tr("Your vault stays on this PC.");
                    case Qafl::Cloud::StorageMode::CloudAndLocal:
                        return Text::tr("Recommended. Works offline and syncs automatically.");
                    case Qafl::Cloud::StorageMode::CloudOnly:
                        return Text::tr("Kept in your cloud; the local cache is wiped on lock.");
                    }
                    return {};
                };

                const auto updateProviderStack = [providerCombo,
                                                  providerStack,
                                                  oauthSignInBtn,
                                                  oauthCredsToggle,
                                                  oauthCredsWrap,
                                                  clientSecretEdit]() {
                    const auto kind = static_cast<Qafl::Cloud::ProviderType>(providerCombo->currentData().toInt());
                    if (kind == Qafl::Cloud::ProviderType::SyncedFolder) {
                        providerStack->setCurrentIndex(0);
                    } else if (kind == Qafl::Cloud::ProviderType::WebDav) {
                        providerStack->setCurrentIndex(2);
                    } else {
                        providerStack->setCurrentIndex(1);
                        oauthSignInBtn->setText(
                            Text::tr("Sign in to %1…").arg(Qafl::Cloud::providerDisplayName(kind)));
                        bool hasBundledId = false;
                        if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                            hasBundledId = !Qafl::Cloud::GoogleDriveProvider::effectiveClientId().isEmpty();
                        } else if (kind == Qafl::Cloud::ProviderType::Dropbox) {
                            hasBundledId = !Qafl::Cloud::DropboxProvider::effectiveClientId().isEmpty();
                        }
                        clientSecretEdit->setVisible(kind == Qafl::Cloud::ProviderType::GoogleDrive
                                                     || oauthCredsToggle->isChecked());
                        const QSignalBlocker b(oauthCredsToggle);
                        oauthCredsToggle->setChecked(!hasBundledId);
                        oauthCredsWrap->setVisible(!hasBundledId);
                    }
                };
                connect(providerCombo, &QComboBox::currentIndexChanged, cloudHost, updateProviderStack);
                updateProviderStack();

                const auto applyCloudPanel = [activeVaultPath,
                                                storageModeSeg,
                                                modeCaption,
                                                statusTitle,
                                                statusDetail,
                                                statusPill,
                                                syncNowBtn,
                                                disconnectBtn,
                                                quickFolderBanner,
                                                quickFolderLabel,
                                                quickFolderBtn,
                                                folderCombo,
                                                folderPinNote,
                                                connectFolderBtn,
                                                oauthSignInBtn,
                                                oauthCancelBtn,
                                                connectWebDavBtn,
                                                activeOAuth,
                                                desiredMode,
                                                modeDescription](const CloudProbe& probe) {
                    const QString vaultPath = activeVaultPath();
                    const bool hasVault = !vaultPath.isEmpty();
                    const bool oauthBusy = (*activeOAuth != nullptr);
                    oauthCancelBtn->setVisible(oauthBusy);

                    // Populate detected folders
                    const auto& folders = probe.folders;
                    {
                        const QSignalBlocker b(folderCombo);
                        folderCombo->clear();
                        for (const auto& f : folders) {
                            folderCombo->addItem(
                                QStringLiteral("%1 — %2")
                                    .arg(f.providerName, Qafl::isolateLtr(QDir::toNativeSeparators(f.rootPath))),
                                f.rootPath);
                        }
                        if (!probe.done && folders.isEmpty()) {
                            folderCombo->addItem(Text::tr("Looking for synced folders…"), QString());
                        } else if (folders.isEmpty()) {
                            folderCombo->addItem(Text::tr("No synced folder detected on this PC"), QString());
                        }
                    }

                    if (!hasVault) {
                        storageModeSeg->setCurrentValue(static_cast<int>(Qafl::Cloud::StorageMode::LocalOnly));
                        modeCaption->setText(modeDescription(Qafl::Cloud::StorageMode::LocalOnly));
                        statusTitle->setText(Text::tr("No unlocked vault"));
                        statusDetail->setText(Text::tr("Open and unlock a saved vault to configure cloud sync."));
                        statusPill->clear();
                        statusPill->setToolTip({});
                        statusPill->hide();
                        syncNowBtn->setVisible(false);
                        disconnectBtn->setVisible(false);
                        quickFolderBanner->setVisible(false);
                        connectFolderBtn->setEnabled(false);
                        oauthSignInBtn->setEnabled(false);
                        connectWebDavBtn->setEnabled(false);
                        folderPinNote->setText({});
                        return;
                    }

                    const auto& pinStatus = probe.pin;
                    if (pinStatus.checked && pinStatus.isCloudPlaceholder) {
                        folderPinNote->setText(
                            Text::tr("Warning: Windows reports this vault is cloud-only. Right-click it in File "
                                     "Explorer and choose Always keep on this device."));
                    } else if (pinStatus.checked && pinStatus.isPinnedLocally) {
                        folderPinNote->setText(Text::tr("Local copy is pinned on this device."));
                    } else {
                        folderPinNote->setText(
                            Text::tr("Keep your vault folder marked Always keep on this device for offline access."));
                    }

                    connectFolderBtn->setEnabled(!folderCombo->currentData().toString().isEmpty());
                    oauthSignInBtn->setEnabled(!oauthBusy);
                    connectWebDavBtn->setEnabled(true);

                    auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                    const auto profile = mgr->profileForVault(vaultPath);
                    const auto* engine = mgr->engineForVault(vaultPath);
                    const QString displayName = mgr->displayNameForVaultPath(vaultPath);

                    if (profile.has_value() && profile->enabled && profile->provider != Qafl::Cloud::ProviderType::None) {
                        *desiredMode = profile->storageMode;
                        storageModeSeg->setCurrentValue(static_cast<int>(profile->storageMode));
                        modeCaption->setText(modeDescription(profile->storageMode));
                        const QString locationLabel = mgr->displayLocationForVaultPath(vaultPath);
                        const QString providerLabel = !locationLabel.isEmpty()
                                                          ? locationLabel
                                                          : (!profile->displayProvider.isEmpty()
                                                                 ? profile->displayProvider
                                                                 : Qafl::Cloud::providerDisplayName(profile->provider));
                        statusTitle->setText(Text::tr("%1 · %2").arg(Qafl::isolateLtr(displayName), providerLabel));
                        const QString lastSyncStr = profile->lastSyncedAtUtc.isValid()
                                                        ? Text::tr("Last synced %1")
                                                              .arg(Qafl::formatDateTime(profile->lastSyncedAtUtc.toLocalTime()))
                                                        : Text::tr("Ready to sync");
                        const QString syncErr = engine ? engine->lastError().trimmed() : QString();
                        statusDetail->setText(!syncErr.isEmpty() ? syncErr : lastSyncStr);
                        statusPill->setText(engine ? engine->statusSubtitle() : Text::tr("Connected"));
                        statusPill->setToolTip(!syncErr.isEmpty() ? syncErr : lastSyncStr);
                        statusPill->setVisible(true);
                        syncNowBtn->setVisible(true);
                        syncNowBtn->setEnabled(engine != nullptr);
                        disconnectBtn->setVisible(true);
                        quickFolderBanner->setVisible(false);
                    } else {
                        storageModeSeg->setCurrentValue(static_cast<int>(Qafl::Cloud::StorageMode::LocalOnly));
                        modeCaption->setText(modeDescription(Qafl::Cloud::StorageMode::LocalOnly));
                        const QString& autoFolder = probe.autoFolder;
                        statusTitle->setText(Qafl::isolateLtr(displayName));
                        statusDetail->setText(
                            !probe.done ? Text::tr("Checking where this vault is stored…")
                            : autoFolder.isEmpty()
                                ? Text::tr("Stored locally on this PC. Choose a provider below to enable sync.")
                                : Text::tr("Detected inside your %1 folder. Connect below to enable conflict-safe "
                                           "cloud sync monitoring.")
                                      .arg(autoFolder));
                        statusPill->setText(autoFolder.isEmpty() ? Text::tr("Local only") : autoFolder);
                        statusPill->setToolTip({});
                        statusPill->setVisible(true);
                        syncNowBtn->setVisible(false);
                        disconnectBtn->setVisible(false);
                        if (!folders.isEmpty()) {
                            const auto& first = folders.constFirst();
                            quickFolderLabel->setText(
                                Text::tr("Detected %1 on this PC — instant sync with no sign-in setup needed.")
                                    .arg(first.providerName));
                            quickFolderBtn->setText(Text::tr("Connect %1").arg(first.providerName));
                            quickFolderBtn->setProperty("qaflQuickFolderPath", first.rootPath);
                            quickFolderBtn->setProperty("qaflQuickFolderName", first.providerName);
                            quickFolderBanner->setVisible(true);
                        } else {
                            quickFolderBanner->setVisible(false);
                        }
                    }
                };

                // The panel refreshes often (sync state changes, button presses). It paints at once from
                // the last probe and refreshes the folder checks in the background, one probe at a time.
                const auto probeState = std::make_shared<CloudProbeState>();
                const QPointer<QWidget> probeHost(cloudHost);
                probeState->start = [weakState = std::weak_ptr<CloudProbeState>(probeState),
                                     probeHost,
                                     activeVaultPath,
                                     applyCloudPanel]() {
                    const auto state = weakState.lock();
                    if (!state || !probeHost) {
                        return;
                    }
                    if (state->running) {
                        state->rerun = true;
                        return;
                    }
                    state->running = true;
                    auto* watcher = new QFutureWatcher<CloudProbe>(probeHost.data());
                    QObject::connect(watcher, &QFutureWatcher<CloudProbe>::finished, watcher, [weakState, watcher, activeVaultPath, applyCloudPanel] {
                        const auto finishedState = weakState.lock();
                        watcher->deleteLater();
                        if (!finishedState) {
                            return;
                        }
                        finishedState->running = false;
                        finishedState->cache = watcher->result();
                        if (finishedState->cache.vaultPath == activeVaultPath()) {
                            applyCloudPanel(finishedState->cache);
                        }
                        if (finishedState->rerun) {
                            finishedState->rerun = false;
                            finishedState->start();
                        }
                    });
                    watcher->setFuture(QtConcurrent::run(probeCloud, activeVaultPath()));
                };
                const auto refreshCloudPanel = [probeState, activeVaultPath, applyCloudPanel]() {
                    const QString vaultPath = activeVaultPath();
                    if (probeState->cache.done && probeState->cache.vaultPath == vaultPath) {
                        applyCloudPanel(probeState->cache);
                    } else {
                        CloudProbe pending;
                        pending.vaultPath = vaultPath;
                        // Folder detection does not depend on the vault, so keep the last list while waiting.
                        pending.folders = probeState->cache.folders;
                        applyCloudPanel(pending);
                    }
                    probeState->start();
                };

                // Handle Storage Mode 3-segment switching cleanly without ever losing data or leaving stale paths.
                const auto recordMigratedVault = [](const QString& oldPath, const QString& newPath) {
                    if (newPath.isEmpty()) {
                        return;
                    }
                    Qafl::Cloud::CloudSyncManager::migrateConfigVaultPath(oldPath, newPath);
                };

                connect(storageModeSeg->buttonGroup(), &QButtonGroup::buttonClicked, cloudHost,
                        [cloudHost,
                         activeVaultWidget,
                         cloudFeedback,
                         modeCaption,
                         desiredMode,
                         modeDescription,
                         recordMigratedVault,
                         refreshCloudPanel](QAbstractButton* btn) {
                            if (!btn) {
                                return;
                            }
                            const auto target =
                                static_cast<Qafl::Cloud::StorageMode>(btn->property("qaflSegmentValue").toInt());
                            *desiredMode = target;
                            modeCaption->setText(modeDescription(target));

                            auto* dw = activeVaultWidget();
                            if (!dw) {
                                refreshCloudPanel();
                                return;
                            }
                            const QString vaultPath = dw->database()->filePath();
                            auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                            const auto existing = mgr->profileForVault(vaultPath);
                            const QString suggestedFileName =
                                mgr->displayNameForVaultPath(vaultPath) + QStringLiteral(".kdbx");

                            if (target == Qafl::Cloud::StorageMode::LocalOnly) {
                                if (!existing.has_value() || !existing->enabled) {
                                    refreshCloudPanel();
                                    return;
                                }
                                QString destPath;
                                if (mgr->isCloudCachePath(vaultPath)) {
                                    destPath = QFileDialog::getSaveFileName(
                                        cloudHost,
                                        Text::tr("Save permanent local copy of your vault"),
                                        QDir::home().filePath(suggestedFileName),
                                        Text::tr("KeePass 2 Database (*.kdbx)"));
                                    if (destPath.isEmpty()) {
                                        refreshCloudPanel();
                                        return;
                                    }
                                }
                                QString err;
                                const QString newPath = mgr->switchStorageMode(vaultPath, target, destPath, &err);
                                if (newPath.isEmpty()) {
                                    cloudFeedback->setText(err);
                                } else {
                                    if (newPath != vaultPath) {
                                        dw->database()->setFilePath(newPath);
                                        recordMigratedVault(vaultPath, newPath);
                                    }
                                    cloudFeedback->setText(
                                        Text::tr("Switched to Local only. Your vault stays safely on this PC."));
                                }
                                cloudFeedback->show();
                                refreshCloudPanel();
                                return;
                            }

                            if (!existing.has_value() || !existing->enabled) {
                                cloudFeedback->setText(
                                    Text::tr("Connect a cloud provider below to enable %1.")
                                        .arg(target == Qafl::Cloud::StorageMode::CloudOnly ? Text::tr("Cloud only")
                                                                                           : Text::tr("Cloud + Local")));
                                cloudFeedback->show();
                                return;
                            }

                            if (target == Qafl::Cloud::StorageMode::CloudAndLocal) {
                                QString destPath;
                                if (mgr->isCloudCachePath(vaultPath)) {
                                    destPath = QFileDialog::getSaveFileName(
                                        cloudHost,
                                        Text::tr("Choose where to keep your local vault copy"),
                                        QDir::home().filePath(suggestedFileName),
                                        Text::tr("KeePass 2 Database (*.kdbx)"));
                                    if (destPath.isEmpty()) {
                                        refreshCloudPanel();
                                        return;
                                    }
                                }
                                QString err;
                                const QString newPath = mgr->switchStorageMode(vaultPath, target, destPath, &err);
                                if (newPath.isEmpty()) {
                                    cloudFeedback->setText(err);
                                } else {
                                    if (newPath != vaultPath) {
                                        dw->database()->setFilePath(newPath);
                                        recordMigratedVault(vaultPath, newPath);
                                    }
                                    cloudFeedback->setText(
                                        Text::tr("Switched to Cloud + Local. Offline access is enabled."));
                                }
                                cloudFeedback->show();
                                refreshCloudPanel();
                                return;
                            }

                            // CloudOnly: verify remote sync exists and ask confirmation before detaching permanent local copy.
                            const auto answer = QMessageBox::question(
                                cloudHost,
                                Text::tr("Switch to Cloud only?"),
                                Text::tr("In Cloud only mode, Qafl uses a temporary encrypted cache while the vault "
                                         "is open and securely wipes that cache when you lock or close the vault. "
                                         "You will need internet access to unlock next time.\n\n"
                                         "Your existing file at %1 will not be deleted automatically until you remove "
                                         "it yourself. Continue?")
                                    .arg(Qafl::isolateLtr(QDir::toNativeSeparators(vaultPath))),
                                QMessageBox::Yes | QMessageBox::Cancel,
                                QMessageBox::Cancel);
                            if (answer != QMessageBox::Yes) {
                                refreshCloudPanel();
                                return;
                            }
                            QString err;
                            const QString cachePath = mgr->switchStorageMode(vaultPath, target, {}, &err);
                            if (cachePath.isEmpty()) {
                                cloudFeedback->setText(err);
                            } else {
                                if (cachePath != vaultPath) {
                                    dw->database()->setFilePath(cachePath);
                                    recordMigratedVault(vaultPath, cachePath);
                                }
                                cloudFeedback->setText(
                                    Text::tr("Switched to Cloud only. Temporary local cache will be wiped on lock."));
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(quickFolderBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath, quickFolderBtn, desiredMode, cloudFeedback, refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            const QString folderPath = quickFolderBtn->property("qaflQuickFolderPath").toString();
                            const QString folderName = quickFolderBtn->property("qaflQuickFolderName").toString();
                            if (vaultPath.isEmpty() || folderPath.isEmpty()) {
                                return;
                            }
                            Qafl::Cloud::SyncProfile profile;
                            profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                            profile.localFilePath = vaultPath;
                            profile.provider = Qafl::Cloud::ProviderType::SyncedFolder;
                            profile.storageMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                      ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                      : *desiredMode;
                            profile.displayProvider = folderName.isEmpty() ? Text::tr("Synced Folder") : folderName;
                            profile.remotePath = QDir(folderPath).filePath(QFileInfo(vaultPath).fileName());
                            profile.enabled = true;
                            QString err;
                            if (Qafl::Cloud::CloudSyncManager::instance()->upsertProfile(profile, &err)) {
                                cloudFeedback->setText(Text::tr("Connected to %1.").arg(profile.displayProvider));
                            } else {
                                cloudFeedback->setText(err);
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(syncNowBtn, &QPushButton::clicked, cloudHost, [activeVaultPath, cloudFeedback]() {
                    const QString vaultPath = activeVaultPath();
                    if (auto* engine = Qafl::Cloud::CloudSyncManager::instance()->engineForVault(vaultPath)) {
                        cloudFeedback->setText(Text::tr("Sync started…"));
                        cloudFeedback->show();
                        engine->syncNow();
                    }
                });

                connect(disconnectBtn, &QPushButton::clicked, cloudHost, [activeVaultPath, cloudFeedback, refreshCloudPanel]() {
                    const QString vaultPath = activeVaultPath();
                    auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                    if (const auto profile = mgr->profileForVault(vaultPath)) {
                        QString err;
                        if (mgr->removeProfile(profile->profileId, true, &err)) {
                            cloudFeedback->setText(Text::tr("Cloud sync disconnected. Your local vault file was kept."));
                        } else {
                            cloudFeedback->setText(err);
                        }
                        cloudFeedback->show();
                    }
                    refreshCloudPanel();
                });

                connect(connectFolderBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath, folderCombo, desiredMode, cloudFeedback, refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            const QString folderPath = folderCombo->currentData().toString();
                            if (vaultPath.isEmpty() || folderPath.isEmpty()) {
                                return;
                            }
                            Qafl::Cloud::SyncProfile profile;
                            profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                            profile.localFilePath = vaultPath;
                            profile.provider = Qafl::Cloud::ProviderType::SyncedFolder;
                            profile.storageMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                      ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                      : *desiredMode;
                            const QString detected = Qafl::Cloud::SyncedFolderProvider::detectProviderForPath(folderPath);
                            profile.displayProvider = detected.isEmpty() ? Text::tr("Synced Folder") : detected;
                            profile.remotePath = QDir(folderPath).filePath(QFileInfo(vaultPath).fileName());
                            profile.enabled = true;
                            QString err;
                            if (Qafl::Cloud::CloudSyncManager::instance()->upsertProfile(profile, &err)) {
                                cloudFeedback->setText(Text::tr("Synced folder connected."));
                            } else {
                                cloudFeedback->setText(err);
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(connectWebDavBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath, webdavUrlEdit, webdavUserEdit, webdavPassEdit, desiredMode, cloudFeedback, refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            const QUrl url(webdavUrlEdit->text().trimmed());
                            if (vaultPath.isEmpty() || !url.isValid()
                                || url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) {
                                cloudFeedback->setText(Text::tr("Enter a valid https:// WebDAV URL."));
                                cloudFeedback->show();
                                return;
                            }
                            Qafl::Cloud::SyncProfile profile;
                            profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                            profile.localFilePath = vaultPath;
                            profile.provider = Qafl::Cloud::ProviderType::WebDav;
                            profile.storageMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                      ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                      : *desiredMode;
                            profile.displayProvider = QStringLiteral("WebDAV");
                            profile.remoteUrl = url.toString();
                            profile.remotePath = QFileInfo(vaultPath).fileName();
                            profile.username = webdavUserEdit->text().trimmed();
                            profile.enabled = true;

                            Qafl::Cloud::OAuthTokenSet tokens;
                            tokens.password = webdavPassEdit->text().toUtf8();
                            webdavPassEdit->clear();

                            auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                            QString err;
                            if (!mgr->tokenStore()->saveTokens(profile.profileId, tokens, &err)
                                || !mgr->upsertProfile(profile, &err)) {
                                cloudFeedback->setText(err);
                            } else {
                                cloudFeedback->setText(Text::tr("WebDAV connected. Credentials encrypted with OS keychain."));
                            }
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(oauthCancelBtn, &QPushButton::clicked, cloudHost,
                        [activeOAuth, cloudFeedback, refreshCloudPanel]() {
                            if (*activeOAuth) {
                                (*activeOAuth)->cancel();
                                (*activeOAuth)->deleteLater();
                                activeOAuth->clear();
                            }
                            cloudFeedback->setText(Text::tr("Browser sign-in canceled."));
                            cloudFeedback->show();
                            refreshCloudPanel();
                        });

                connect(oauthSignInBtn, &QPushButton::clicked, cloudHost,
                        [activeVaultPath,
                         providerCombo,
                         clientIdEdit,
                         clientSecretEdit,
                         oauthCredsToggle,
                         cloudFeedback,
                         cloudHost,
                         oauthNetMgr,
                         activeOAuth,
                         desiredMode,
                         refreshCloudPanel]() {
                            const QString vaultPath = activeVaultPath();
                            if (vaultPath.isEmpty()) {
                                return;
                            }
                            const auto kind =
                                static_cast<Qafl::Cloud::ProviderType>(providerCombo->currentData().toInt());
                            const QString customId = clientIdEdit->text().trimmed();
                            QByteArray customSecret = clientSecretEdit->text().trimmed().toUtf8();
                            const auto wipeCustomSecret = qScopeGuard([&customSecret] { Qafl::Cloud::scrubBytes(customSecret); });

                            Qafl::Cloud::OAuthEndpointConfig cfg;
                            if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                                cfg = Qafl::Cloud::GoogleDriveProvider::oauthConfig(customId, customSecret);
                            } else if (kind == Qafl::Cloud::ProviderType::Dropbox) {
                                cfg = Qafl::Cloud::DropboxProvider::oauthConfig(customId, customSecret);
                            }
                            if (cfg.clientId.trimmed().isEmpty()) {
                                oauthCredsToggle->setChecked(true);
                                cloudFeedback->setText(
                                    Text::tr("This build does not bundle a %1 Client ID. Enter a custom OAuth "
                                             "Desktop Client ID above, or use Synced folder / WebDAV.")
                                        .arg(Qafl::Cloud::providerDisplayName(kind)));
                                cloudFeedback->show();
                                return;
                            }
                            if (kind == Qafl::Cloud::ProviderType::GoogleDrive && cfg.clientSecret.isEmpty()) {
                                oauthCredsToggle->setChecked(true);
                                cloudFeedback->setText(
                                    Text::tr("Google Desktop OAuth requires a Client Secret alongside the Client ID. "
                                             "Paste it under OAuth app credentials above."));
                                cloudFeedback->show();
                                return;
                            }

                            if (*activeOAuth) {
                                (*activeOAuth)->cancel();
                                (*activeOAuth)->deleteLater();
                                activeOAuth->clear();
                            }

                            auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                            auto* flow = new Qafl::Cloud::OAuthLoopback(oauthNetMgr, mgr);
                            *activeOAuth = flow;
                            const auto chosenMode = (*desiredMode == Qafl::Cloud::StorageMode::LocalOnly)
                                                        ? Qafl::Cloud::StorageMode::CloudAndLocal
                                                        : *desiredMode;

                            connect(flow, &Qafl::Cloud::OAuthLoopback::completed, mgr,
                                    [vaultPath,
                                     kind,
                                     customId,
                                     chosenMode,
                                     flow,
                                     activeOAuth,
                                     feedbackPtr = QPointer<QLabel>(cloudFeedback),
                                     secretEditPtr = QPointer<QLineEdit>(clientSecretEdit),
                                     hostPtr = QPointer<QWidget>(cloudHost),
                                     refreshCloudPanel](const Qafl::Cloud::OAuthTokenSet& tokens) {
                                        if (*activeOAuth == flow) {
                                            activeOAuth->clear();
                                        }
                                        if (secretEditPtr) {
                                            secretEditPtr->clear();
                                        }
                                        Qafl::Cloud::SyncProfile profile;
                                        profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                                        profile.localFilePath = vaultPath;
                                        profile.provider = kind;
                                        profile.storageMode = chosenMode;
                                        profile.displayProvider = Qafl::Cloud::providerDisplayName(kind);
                                        profile.remotePath = QStringLiteral("Qafl/") + QFileInfo(vaultPath).fileName();
                                        profile.customClientId = customId;
                                        profile.enabled = true;
                                        auto* syncMgr = Qafl::Cloud::CloudSyncManager::instance();
                                        QString err;
                                        const bool saved = syncMgr->tokenStore()->saveTokens(profile.profileId, tokens, &err)
                                                           && syncMgr->upsertProfile(profile, &err);
                                        if (feedbackPtr) {
                                            feedbackPtr->setText(
                                                saved ? Text::tr("Connected to %1.").arg(profile.displayProvider) : err);
                                            feedbackPtr->show();
                                        }
                                        if (hostPtr) {
                                            refreshCloudPanel();
                                        }
                                        flow->deleteLater();
                                    });
                            connect(flow, &Qafl::Cloud::OAuthLoopback::failed, mgr,
                                    [flow,
                                     activeOAuth,
                                     feedbackPtr = QPointer<QLabel>(cloudFeedback),
                                     hostPtr = QPointer<QWidget>(cloudHost),
                                     refreshCloudPanel](const QString& err) {
                                        if (*activeOAuth == flow) {
                                            activeOAuth->clear();
                                        }
                                        if (feedbackPtr) {
                                            feedbackPtr->setText(err);
                                            feedbackPtr->show();
                                        }
                                        if (hostPtr) {
                                            refreshCloudPanel();
                                        }
                                        flow->deleteLater();
                                    });
                            QString startErr;
                            if (!flow->startAuthorization(cfg, &startErr)) {
                                activeOAuth->clear();
                                cloudFeedback->setText(startErr);
                                cloudFeedback->show();
                                flow->deleteLater();
                            } else {
                                cloudFeedback->setText(
                                    Text::tr("Waiting for browser sign-in… complete authorization in your browser."));
                                cloudFeedback->show();
                            }
                            refreshCloudPanel();
                        });

                connect(Qafl::Cloud::CloudSyncManager::instance(),
                        &Qafl::Cloud::CloudSyncManager::vaultSyncStateChanged,
                        cloudHost,
                        [refreshCloudPanel](const QString&, Qafl::Cloud::SyncState, const QString&) {
                            refreshCloudPanel();
                        });
                connect(Qafl::Cloud::CloudSyncManager::instance(),
                        &Qafl::Cloud::CloudSyncManager::profileChanged,
                        cloudHost,
                        [refreshCloudPanel](const QString&) { refreshCloudPanel(); });
                connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, cloudHost, refreshCloudPanel);
                refreshCloudPanel();

                addOptionRow(syncSection, cloudHost, false);
                ++syncSection.visibleOptions;

                auto* openFromCloudBtn = new QPushButton(Text::tr("Open vault from cloud…"), syncSection.card);
                openFromCloudBtn->setObjectName(QStringLiteral("qaflSettingsOpenFromCloudButton"));
                openFromCloudBtn->setProperty("qaflSecondaryButton", true);
                openFromCloudBtn->setAutoDefault(false);
                openFromCloudBtn->setAccessibleName(Text::tr("Open vault from cloud"));
                openFromCloudBtn->setAccessibleDescription(
                    Text::tr("Sign in to Google Drive, Dropbox, WebDAV, or a synced folder and open an existing .kdbx vault."));
                connect(openFromCloudBtn, &QPushButton::clicked, this, [this] {
                    const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(m_dialog);
                    if (path.isEmpty()) {
                        return;
                    }
                    if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                        m_dialog->flushExtraPages();
                        emit m_dialog->rejected();
                        mw->openDatabase(path);
                    }
                });
                addSettingsRow(
                    syncPage,
                    syncSection,
                    Text::tr("Open an existing cloud vault"),
                    Text::tr("Download and open an encrypted .kdbx vault already stored in your cloud provider."),
                    openFromCloudBtn);
                syncPage.tabOrder.append(openFromCloudBtn);
#endif
                auto* syncNote = makeCaption(
                    syncSection.card,
                    Text::tr("• Let one device finish saving before editing on another.\n"
                             "• If both change, Qafl offers to merge instead of overwriting silently.\n"
                             "• Keep your vault folder marked Always keep on this device."));
                syncNote->setObjectName(QStringLiteral("qaflCloudSyncGuidance"));
                addOptionRow(syncSection, syncNote, false);
                ++syncSection.visibleOptions;
                finalizeSection(syncSection);

                recordTabOrder(syncPage.tabOrder);
                registerPage(SyncPage, Text::tr("Sync"), "remote-sync", syncPage.scroll);
            }

            /// Rescans the backup folder off the GUI thread and refreshes the backup list when the scan finishes.
            void SettingsController::refreshBackupsAsync()
            {
                if (!m_backupList || !m_restoreBackupButton) {
                    return;
                }
                QString vaultPath;
                if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                    if (auto* tabs = mw->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                        if (auto* dbw = tabs->currentDatabaseWidget(); dbw && dbw->database()) {
                            vaultPath = dbw->database()->filePath();
                        }
                    }
                }
                const QString pattern = config()->get(Config::BackupFilePathPattern).toString();
                // The list is only as tall as what it shows, so a one-line message isn't a big empty box.
                const auto fitBackupList = [list = m_backupList] {
                    const int rows = qMax(1, list->count());
                    const int rowHeight = qMax(list->sizeHintForRow(0), Metrics::s(28));
                    const int height = rows * rowHeight + 2 * list->frameWidth() + Metrics::s(8);
                    list->setFixedHeight(qBound(Metrics::s(40), height, Metrics::s(164)));
                };
                if (vaultPath.isEmpty()) {
                    m_backupList->clear();
                    auto* empty = new QListWidgetItem(Text::tr("Open a vault to see its local backup history."), m_backupList);
                    empty->setFlags(Qt::NoItemFlags);
                    m_restoreBackupButton->setEnabled(false);
                    fitBackupList();
                    return;
                }

                const quint64 generation = ++m_backupScanGen;
                auto* watcher = new QFutureWatcher<QVector<BackupEntry>>(this);
                connect(watcher, &QFutureWatcher<QVector<BackupEntry>>::finished, this, [this, watcher, generation, fitBackupList] {
                    const QVector<BackupEntry> found = watcher->result();
                    watcher->deleteLater();
                    if (generation != m_backupScanGen || !m_backupList || !m_restoreBackupButton) {
                        return;
                    }
                    m_backupList->clear();
                    const int limit = qMin<int>(5, found.size());
                    for (int i = 0; i < limit; ++i) {
                        const auto& b = found.at(i);
                        auto* item = new QListWidgetItem(
                            QStringLiteral("%1  ·  %2  ·  %3")
                                .arg(Qafl::isolateLtr(b.fileName),
                                     Qafl::formatDateTime(b.lastModified),
                                     formatBytes(b.sizeBytes)),
                            m_backupList);
                        item->setData(Qt::UserRole, b.absolutePath);
                    }
                    if (limit == 0) {
                        auto* empty = new QListWidgetItem(
                            Text::tr("No local backup files found next to this vault yet."), m_backupList);
                        empty->setFlags(Qt::NoItemFlags);
                        m_restoreBackupButton->setEnabled(false);
                    } else {
                        m_backupList->setCurrentRow(0);
                        m_restoreBackupButton->setEnabled(true);
                    }
                    fitBackupList();
                });

                watcher->setFuture(QtConcurrent::run([vaultPath, pattern]() -> QVector<BackupEntry> {
                    QVector<BackupEntry> results;
                    const QFileInfo vaultInfo(vaultPath);
                    const QString vaultAbs = vaultInfo.absoluteFilePath();
                    QSet<QString> seenPaths;
                    const QString resolvedPattern = Tools::substituteBackupFilePath(pattern, vaultPath);
                    const QString resolvedPatternAbs =
                        resolvedPattern.isEmpty() ? QString() : QFileInfo(resolvedPattern).absoluteFilePath();

                    QList<QPair<QDir, bool>> dirs;
                    const QDir rollingDir(vaultInfo.dir().filePath(QStringLiteral(".qafl-backups")));
                    if (rollingDir.exists()) {
                        dirs.append({rollingDir, true});
                    }
                    dirs.append({vaultInfo.dir(), false});
                    if (!resolvedPattern.isEmpty()) {
                        const QFileInfo patternInfo(resolvedPattern);
                        if (patternInfo.dir().exists() && patternInfo.dir() != vaultInfo.dir()
                            && patternInfo.dir() != rollingDir) {
                            dirs.append({patternInfo.dir(), false});
                        }
                    }

                    const QString basePrefix = vaultInfo.completeBaseName();
                    const auto isGenuineBackup = [&basePrefix, &resolvedPatternAbs](const QFileInfo& candidate,
                                                                                    bool inRollingDir) -> bool {
                        const QString abs = candidate.absoluteFilePath();
                        if (!resolvedPatternAbs.isEmpty() && abs.compare(resolvedPatternAbs, Qt::CaseInsensitive) == 0) {
                            return true;
                        }
                        const QString name = candidate.fileName();
                        if (!name.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)) {
                            return false;
                        }
                        if (name.compare(basePrefix + QStringLiteral(".kdbx"), Qt::CaseInsensitive) == 0) {
                            return false;
                        }
                        if (inRollingDir) {
                            return name.startsWith(basePrefix + QLatin1Char('_'), Qt::CaseInsensitive);
                        }
                        if (name.compare(basePrefix + QStringLiteral(".old.kdbx"), Qt::CaseInsensitive) == 0) {
                            return true;
                        }
                        return name.startsWith(basePrefix + QLatin1Char('_'), Qt::CaseInsensitive)
                               || name.startsWith(basePrefix + QLatin1Char('.'), Qt::CaseInsensitive)
                               || name.startsWith(basePrefix + QStringLiteral("-backup"), Qt::CaseInsensitive)
                               || name.startsWith(basePrefix + QStringLiteral("-restored-copy-"), Qt::CaseInsensitive);
                    };

                    for (const auto& [dir, inRollingDir] : dirs) {
                        for (const QFileInfo& candidate :
                             dir.entryInfoList({QStringLiteral("*.kdbx")},
                                               QDir::Files | QDir::Readable,
                                               QDir::Time)) {
                            const QString abs = candidate.absoluteFilePath();
                            if (abs != vaultAbs && !seenPaths.contains(abs) && isGenuineBackup(candidate, inRollingDir)) {
                                seenPaths.insert(abs);
                                results.append({candidate.fileName(), abs, candidate.lastModified(), candidate.size()});
                            }
                        }
                    }
                    std::sort(results.begin(), results.end(), [](const BackupEntry& a, const BackupEntry& b) {
                        return a.lastModified > b.lastModified;
                    });
                    return results;
                }));
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
