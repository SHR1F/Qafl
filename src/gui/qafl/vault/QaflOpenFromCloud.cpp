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

#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflType.h"

#include "cloud/BackupHistory.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/CloudSyncTypes.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/ICloudProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <memory>

namespace Qafl::OpenFromCloud
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::OpenFromCloud)
        };

        QString formatByteSize(qint64 bytes)
        {
            if (bytes < 0) {
                return {};
            }
            if (bytes < 1024) {
                return Text::tr("%1 B").arg(bytes);
            }
            if (bytes < 1024 * 1024) {
                return Text::tr("%1 KB").arg(QString::number(double(bytes) / 1024.0, 'f', 1));
            }
            return Text::tr("%1 MB").arg(QString::number(double(bytes) / (1024.0 * 1024.0), 'f', 1));
        }

        QString defaultLocalVaultDirectory()
        {
            const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
            const QString base = docs.isEmpty() ? QDir::homePath() : docs;
            return QDir(base).filePath(QStringLiteral("Qafl"));
        }

        bool isRfc1918Host(const QString& host)
        {
            QHostAddress addr;
            if (!addr.setAddress(host)) {
                return false;
            }
            const quint32 ip = addr.toIPv4Address();
            if (ip == 0) {
                return false;
            }
            return ((ip & 0xFF000000u) == 0x0A000000u)
                   || ((ip & 0xFFF00000u) == 0xAC100000u)
                   || ((ip & 0xFFFF0000u) == 0xC0A80000u);
        }

        class OpenFromCloudDialog final : public QDialog
        {
        public:
            explicit OpenFromCloudDialog(QWidget* parent = nullptr)
                : QDialog(parent)
                , m_mgr(Qafl::Cloud::CloudSyncManager::instance())
            {
                setObjectName(QStringLiteral("qaflOpenFromCloudDialog"));
                setWindowTitle(Text::tr("Open vault from cloud"));
                setModal(true);
                setMinimumWidth(Metrics::s(560));

                auto* root = new QVBoxLayout(this);
                root->setContentsMargins(Metrics::margins(24, 20));
                root->setSpacing(Metrics::s(14));

                auto* titleLabel = new QLabel(Text::tr("Open vault from cloud"), this);
                titleLabel->setObjectName(QStringLiteral("qaflOpenCloudTitle"));
                titleLabel->setTextFormat(Qt::PlainText);
                titleLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Qafl::Type::apply(titleLabel, Qafl::Type::title);
                root->addWidget(titleLabel);

                auto* subtitleLabel = new QLabel(
                    Text::tr("Browse encrypted .kdbx vaults stored in your cloud provider and open one directly in Qafl."),
                    this);
                subtitleLabel->setObjectName(QStringLiteral("qaflOpenCloudSubtitle"));
                subtitleLabel->setTextFormat(Qt::PlainText);
                subtitleLabel->setWordWrap(true);
                subtitleLabel->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                subtitleLabel->setProperty("qaflSecondary", true);
                Qafl::Type::apply(subtitleLabel, Qafl::Type::body);
                root->addWidget(subtitleLabel);

                // 1) Provider selector
                auto* providerRow = new QHBoxLayout();
                providerRow->setContentsMargins(0, 0, 0, 0);
                providerRow->setSpacing(Metrics::s(10));
                auto* providerLabel = new QLabel(Text::tr("Cloud provider"), this);
                providerLabel->setTextFormat(Qt::PlainText);
                Qafl::Type::apply(providerLabel, Qafl::Type::bodyStrong);

                m_providerCombo = new QComboBox(this);
                m_providerCombo->setObjectName(QStringLiteral("qaflOpenCloudProviderCombo"));
                m_providerCombo->setAccessibleName(Text::tr("Cloud provider"));
                m_providerCombo->setAccessibleDescription(
                    Text::tr("Choose which cloud provider holds your encrypted .kdbx vault."));
                m_providerCombo->addItem(Text::tr("Google Drive"),
                                         static_cast<int>(Qafl::Cloud::ProviderType::GoogleDrive));
                m_providerCombo->addItem(Text::tr("Dropbox"),
                                         static_cast<int>(Qafl::Cloud::ProviderType::Dropbox));
                m_providerCombo->addItem(Text::tr("WebDAV / Nextcloud"),
                                         static_cast<int>(Qafl::Cloud::ProviderType::WebDav));
                m_providerCombo->addItem(Text::tr("Synced folder"),
                                         static_cast<int>(Qafl::Cloud::ProviderType::SyncedFolder));
                providerLabel->setBuddy(m_providerCombo);
                providerRow->addWidget(providerLabel);
                providerRow->addWidget(m_providerCombo, 1);
                root->addLayout(providerRow);

                // Provider-specific auth / source stack
                m_providerStack = new QStackedWidget(this);
                m_providerStack->setObjectName(QStringLiteral("qaflOpenCloudProviderStack"));

                // Page 0: OAuth (Google Drive / Dropbox)
                auto* oauthPage = new QWidget(m_providerStack);
                auto* oauthLayout = new QVBoxLayout(oauthPage);
                oauthLayout->setContentsMargins(0, 0, 0, 0);
                oauthLayout->setSpacing(Metrics::s(Metrics::Space2));

                m_oauthStatus = new QLabel(oauthPage);
                m_oauthStatus->setObjectName(QStringLiteral("qaflOpenCloudOAuthStatus"));
                m_oauthStatus->setTextFormat(Qt::PlainText);
                m_oauthStatus->setWordWrap(true);
                m_oauthStatus->setProperty("qaflSecondary", true);
                Qafl::Type::apply(m_oauthStatus, Qafl::Type::caption);
                oauthLayout->addWidget(m_oauthStatus);

                auto* oauthBtnRow = new QHBoxLayout();
                oauthBtnRow->setContentsMargins(0, 0, 0, 0);
                oauthBtnRow->setSpacing(Metrics::s(Metrics::Space2));

                m_oauthSignInBtn = new QPushButton(Text::tr("Sign in with browser…"), oauthPage);
                m_oauthSignInBtn->setObjectName(QStringLiteral("qaflOpenCloudSignInButton"));
                m_oauthSignInBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                m_oauthSignInBtn->setAutoDefault(false);
                m_oauthSignInBtn->setAccessibleName(Text::tr("Sign in with browser"));
                m_oauthSignInBtn->setAccessibleDescription(
                    Text::tr("Sign in through your default browser using OAuth 2.0 + PKCE."));

                m_oauthCancelBtn = new QPushButton(Text::tr("Cancel sign-in"), oauthPage);
                m_oauthCancelBtn->setObjectName(QStringLiteral("qaflOpenCloudCancelSignInButton"));
                m_oauthCancelBtn->setProperty("qaflSecondaryButton", true);
                m_oauthCancelBtn->setAutoDefault(false);
                m_oauthCancelBtn->setAccessibleName(Text::tr("Cancel sign-in"));
                m_oauthCancelBtn->setAccessibleDescription(
                    Text::tr("Cancel the in-progress browser sign-in."));
                m_oauthCancelBtn->hide();

                m_oauthCustomToggle = new QPushButton(Text::tr("Use custom OAuth app"), oauthPage);
                m_oauthCustomToggle->setObjectName(QStringLiteral("qaflOpenCloudCustomOAuthToggle"));
                m_oauthCustomToggle->setProperty("qaflLinkButton", true);
                m_oauthCustomToggle->setCheckable(true);
                m_oauthCustomToggle->setAutoDefault(false);
                m_oauthCustomToggle->setCursor(Qt::PointingHandCursor);
                m_oauthCustomToggle->setAccessibleName(Text::tr("Use custom OAuth app"));
                m_oauthCustomToggle->setAccessibleDescription(
                    Text::tr("Enter a custom OAuth Desktop Client ID and Client Secret."));

                oauthBtnRow->addWidget(m_oauthSignInBtn);
                oauthBtnRow->addWidget(m_oauthCancelBtn);
                oauthBtnRow->addStretch(1);
                oauthBtnRow->addWidget(m_oauthCustomToggle);
                oauthLayout->addLayout(oauthBtnRow);

                m_oauthCustomWrap = new QWidget(oauthPage);
                auto* customLayout = new QVBoxLayout(m_oauthCustomWrap);
                customLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                customLayout->setSpacing(Metrics::s(6));

                m_clientIdEdit = new QLineEdit(m_oauthCustomWrap);
                m_clientIdEdit->setObjectName(QStringLiteral("qaflOpenCloudClientId"));
                m_clientIdEdit->setPlaceholderText(Text::tr("Custom OAuth Desktop Client ID (optional if built in)"));
                m_clientIdEdit->setAccessibleName(m_clientIdEdit->placeholderText());
                m_clientIdEdit->setAccessibleDescription(
                    Text::tr("Optional OAuth Desktop Client ID for signing in to this cloud provider."));
                Qafl::setLtrText(m_clientIdEdit);

                m_clientSecretEdit = new QLineEdit(m_oauthCustomWrap);
                m_clientSecretEdit->setObjectName(QStringLiteral("qaflOpenCloudClientSecret"));
                m_clientSecretEdit->setEchoMode(QLineEdit::Password);
                m_clientSecretEdit->setPlaceholderText(
                    Text::tr("OAuth Desktop Client Secret (required by Google Desktop OAuth)"));
                m_clientSecretEdit->setAccessibleName(m_clientSecretEdit->placeholderText());
                m_clientSecretEdit->setAccessibleDescription(
                    Text::tr("Stored encrypted with Windows DPAPI and never written to qafl.ini."));
                Qafl::setLtrText(m_clientSecretEdit);

                customLayout->addWidget(m_clientIdEdit);
                customLayout->addWidget(m_clientSecretEdit);
                m_oauthCustomWrap->hide();
                oauthLayout->addWidget(m_oauthCustomWrap);

                connect(m_oauthCustomToggle, &QPushButton::toggled, m_oauthCustomWrap, &QWidget::setVisible);
                m_providerStack->addWidget(oauthPage);

                // Page 1: WebDAV / Nextcloud
                auto* webdavPage = new QWidget(m_providerStack);
                auto* webdavLayout = new QVBoxLayout(webdavPage);
                webdavLayout->setContentsMargins(0, 0, 0, 0);
                webdavLayout->setSpacing(Metrics::s(Metrics::Space2));

                m_webdavUrlEdit = new QLineEdit(webdavPage);
                m_webdavUrlEdit->setObjectName(QStringLiteral("qaflOpenCloudWebDavUrl"));
                m_webdavUrlEdit->setPlaceholderText(
                    QStringLiteral("https://cloud.example.com/remote.php/dav/files/user/Qafl/"));
                m_webdavUrlEdit->setAccessibleName(Text::tr("WebDAV folder URL"));
                m_webdavUrlEdit->setAccessibleDescription(
                    Text::tr("Enter the HTTPS URL of the WebDAV or Nextcloud folder containing your .kdbx vaults."));
                Qafl::setLtrText(m_webdavUrlEdit);

                auto* webdavCredRow = new QHBoxLayout();
                webdavCredRow->setContentsMargins(0, 0, 0, 0);
                webdavCredRow->setSpacing(Metrics::s(Metrics::Space2));

                m_webdavUserEdit = new QLineEdit(webdavPage);
                m_webdavUserEdit->setObjectName(QStringLiteral("qaflOpenCloudWebDavUser"));
                m_webdavUserEdit->setPlaceholderText(Text::tr("Username"));
                m_webdavUserEdit->setAccessibleName(Text::tr("Username"));
                m_webdavUserEdit->setAccessibleDescription(Text::tr("WebDAV account username."));
                Qafl::setLtrText(m_webdavUserEdit);

                m_webdavPassEdit = new QLineEdit(webdavPage);
                m_webdavPassEdit->setObjectName(QStringLiteral("qaflOpenCloudWebDavPass"));
                m_webdavPassEdit->setEchoMode(QLineEdit::Password);
                m_webdavPassEdit->setPlaceholderText(Text::tr("App password"));
                m_webdavPassEdit->setAccessibleName(Text::tr("App password"));
                m_webdavPassEdit->setAccessibleDescription(
                    Text::tr("WebDAV app password, stored encrypted with Windows DPAPI."));
                Qafl::setLtrText(m_webdavPassEdit);

                m_webdavListBtn = new QPushButton(Text::tr("List vaults"), webdavPage);
                m_webdavListBtn->setObjectName(QStringLiteral("qaflOpenCloudWebDavListButton"));
                m_webdavListBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                m_webdavListBtn->setAutoDefault(false);
                m_webdavListBtn->setAccessibleName(Text::tr("List vaults"));
                m_webdavListBtn->setAccessibleDescription(
                    Text::tr("Connect to the WebDAV server and list available .kdbx vaults."));

                webdavCredRow->addWidget(m_webdavUserEdit, 1);
                webdavCredRow->addWidget(m_webdavPassEdit, 1);
                webdavCredRow->addWidget(m_webdavListBtn);

                webdavLayout->addWidget(m_webdavUrlEdit);
                webdavLayout->addLayout(webdavCredRow);
                m_providerStack->addWidget(webdavPage);

                // Page 2: Synced folder
                auto* folderPage = new QWidget(m_providerStack);
                auto* folderLayout = new QHBoxLayout(folderPage);
                folderLayout->setContentsMargins(0, 0, 0, 0);
                folderLayout->setSpacing(Metrics::s(Metrics::Space2));

                m_folderCombo = new QComboBox(folderPage);
                m_folderCombo->setObjectName(QStringLiteral("qaflOpenCloudFolderCombo"));
                m_folderCombo->setAccessibleName(Text::tr("Synced folder"));
                m_folderCombo->setAccessibleDescription(
                    Text::tr("Choose a detected cloud-synced folder to scan for .kdbx vaults."));

                m_browseFolderBtn = new QPushButton(Text::tr("Browse folder…"), folderPage);
                m_browseFolderBtn->setObjectName(QStringLiteral("qaflOpenCloudBrowseFolderButton"));
                m_browseFolderBtn->setProperty("qaflSecondaryButton", true);
                m_browseFolderBtn->setAutoDefault(false);
                m_browseFolderBtn->setAccessibleName(Text::tr("Browse folder"));
                m_browseFolderBtn->setAccessibleDescription(
                    Text::tr("Pick any local synced folder to scan for .kdbx vaults."));

                folderLayout->addWidget(m_folderCombo, 1);
                folderLayout->addWidget(m_browseFolderBtn);
                m_providerStack->addWidget(folderPage);

                root->addWidget(m_providerStack);

                // 2) Vault list
                auto* listHeaderRow = new QHBoxLayout();
                listHeaderRow->setContentsMargins(0, 0, 0, 0);
                listHeaderRow->setSpacing(Metrics::s(Metrics::Space2));

                auto* listLabel = new QLabel(Text::tr("Encrypted vaults"), this);
                listLabel->setTextFormat(Qt::PlainText);
                Qafl::Type::apply(listLabel, Qafl::Type::bodyStrong);

                m_refreshBtn = new QPushButton(Text::tr("Refresh"), this);
                m_refreshBtn->setObjectName(QStringLiteral("qaflOpenCloudRefreshButton"));
                m_refreshBtn->setProperty("qaflSecondaryButton", true);
                m_refreshBtn->setAutoDefault(false);
                m_refreshBtn->setAccessibleName(Text::tr("Refresh vault list"));
                m_refreshBtn->setAccessibleDescription(
                    Text::tr("Reload the list of .kdbx vaults from the selected cloud provider."));

                listHeaderRow->addWidget(listLabel);
                listHeaderRow->addStretch(1);
                listHeaderRow->addWidget(m_refreshBtn);
                root->addLayout(listHeaderRow);

                m_vaultList = new QListWidget(this);
                m_vaultList->setObjectName(QStringLiteral("qaflOpenCloudVaultList"));
                m_vaultList->setSelectionMode(QAbstractItemView::SingleSelection);
                m_vaultList->setMinimumHeight(Metrics::s(140));
                m_vaultList->setAccessibleName(Text::tr("Encrypted vaults"));
                m_vaultList->setAccessibleDescription(
                    Text::tr("Select the encrypted .kdbx vault you want to open."));
                Qafl::Type::apply(m_vaultList, Qafl::Type::body);
                root->addWidget(m_vaultList, 1);

                // 3) Storage mode selection
                m_storageBox = new QWidget(this);
                m_storageBox->setObjectName(QStringLiteral("qaflOpenCloudStorageBox"));
                auto* storageLayout = new QVBoxLayout(m_storageBox);
                storageLayout->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                storageLayout->setSpacing(Metrics::s(6));

                auto* storageHeading = new QLabel(Text::tr("Storage mode on this PC"), m_storageBox);
                storageHeading->setTextFormat(Qt::PlainText);
                Qafl::Type::apply(storageHeading, Qafl::Type::bodyStrong);
                storageLayout->addWidget(storageHeading);

                auto* modeGroup = new QButtonGroup(this);
                m_modeCloudLocal = new QRadioButton(Text::tr("Cloud + Local (Recommended)"), m_storageBox);
                m_modeCloudLocal->setObjectName(QStringLiteral("qaflOpenCloudModeLocalRadio"));
                m_modeCloudLocal->setChecked(true);
                m_modeCloudLocal->setAccessibleName(Text::tr("Cloud + Local (Recommended)"));
                m_modeCloudLocal->setAccessibleDescription(
                    Text::tr("Keep an offline local copy and sync changes automatically to your cloud."));
                Qafl::Type::apply(m_modeCloudLocal, Qafl::Type::body);

                m_destRowWrap = new QWidget(m_storageBox);
                auto* destRow = new QHBoxLayout(m_destRowWrap);
                destRow->setContentsMargins(Metrics::s(Metrics::Space6), 0, 0, Metrics::s(2));
                destRow->setSpacing(Metrics::s(Metrics::Space2));

                auto* destLabel = new QLabel(Text::tr("Local folder"), m_destRowWrap);
                destLabel->setTextFormat(Qt::PlainText);
                destLabel->setProperty("qaflSecondary", true);
                Qafl::Type::apply(destLabel, Qafl::Type::caption);

                m_destDirEdit = new QLineEdit(QDir::toNativeSeparators(defaultLocalVaultDirectory()), m_destRowWrap);
                m_destDirEdit->setObjectName(QStringLiteral("qaflOpenCloudDestDirEdit"));
                m_destDirEdit->setAccessibleName(Text::tr("Local folder"));
                m_destDirEdit->setAccessibleDescription(
                    Text::tr("Folder on this PC where Qafl saves your synced local vault copy."));
                Qafl::setLtrText(m_destDirEdit);

                m_browseDestBtn = new QPushButton(Text::tr("Browse…"), m_destRowWrap);
                m_browseDestBtn->setObjectName(QStringLiteral("qaflOpenCloudBrowseDestButton"));
                m_browseDestBtn->setProperty("qaflSecondaryButton", true);
                m_browseDestBtn->setAutoDefault(false);
                m_browseDestBtn->setAccessibleName(Text::tr("Browse local folder"));
                m_browseDestBtn->setAccessibleDescription(
                    Text::tr("Choose a local folder for your synced vault copy."));

                destRow->addWidget(destLabel);
                destRow->addWidget(m_destDirEdit, 1);
                destRow->addWidget(m_browseDestBtn);

                m_modeCloudOnly = new QRadioButton(Text::tr("Cloud only"), m_storageBox);
                m_modeCloudOnly->setObjectName(QStringLiteral("qaflOpenCloudModeCloudOnlyRadio"));
                m_modeCloudOnly->setAccessibleName(Text::tr("Cloud only"));
                m_modeCloudOnly->setAccessibleDescription(
                    Text::tr("Use a temporary encrypted cache while open and securely wipe it on lock or close."));
                Qafl::Type::apply(m_modeCloudOnly, Qafl::Type::body);

                auto* cloudOnlyHint = new QLabel(
                    Text::tr("Temporary local cache is securely wiped whenever you lock or close the vault. "
                             "Requires internet access to reopen."),
                    m_storageBox);
                cloudOnlyHint->setTextFormat(Qt::PlainText);
                cloudOnlyHint->setWordWrap(true);
                cloudOnlyHint->setProperty("qaflSecondary", true);
                cloudOnlyHint->setContentsMargins(Metrics::s(Metrics::Space6), 0, 0, 0);
                Qafl::Type::apply(cloudOnlyHint, Qafl::Type::caption);

                modeGroup->addButton(m_modeCloudLocal, static_cast<int>(Qafl::Cloud::StorageMode::CloudAndLocal));
                modeGroup->addButton(m_modeCloudOnly, static_cast<int>(Qafl::Cloud::StorageMode::CloudOnly));

                storageLayout->addWidget(m_modeCloudLocal);
                storageLayout->addWidget(m_destRowWrap);
                storageLayout->addWidget(m_modeCloudOnly);
                storageLayout->addWidget(cloudOnlyHint);
                root->addWidget(m_storageBox);

                // Feedback label
                m_feedbackLabel = new QLabel(this);
                m_feedbackLabel->setObjectName(QStringLiteral("qaflOpenCloudFeedback"));
                m_feedbackLabel->setTextFormat(Qt::PlainText);
                m_feedbackLabel->setWordWrap(true);
                m_feedbackLabel->setProperty("qaflSecondary", true);
                Qafl::Type::apply(m_feedbackLabel, Qafl::Type::caption);
                m_feedbackLabel->hide();
                root->addWidget(m_feedbackLabel);

                // Footer buttons
                auto* footerRow = new QHBoxLayout();
                footerRow->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                footerRow->setSpacing(Metrics::s(10));

                m_cancelBtn = new QPushButton(Text::tr("Cancel"), this);
                m_cancelBtn->setObjectName(QStringLiteral("qaflOpenCloudCancelButton"));
                m_cancelBtn->setProperty("qaflSecondaryButton", true);
                m_cancelBtn->setAutoDefault(false);
                m_cancelBtn->setAccessibleName(Text::tr("Cancel"));
                m_cancelBtn->setAccessibleDescription(Text::tr("Close without opening a cloud vault."));

                m_openBtn = new QPushButton(Text::tr("Download & Open"), this);
                m_openBtn->setObjectName(QStringLiteral("qaflOpenCloudOpenButton"));
                m_openBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                m_openBtn->setDefault(true);
                m_openBtn->setEnabled(false);
                m_openBtn->setAccessibleName(Text::tr("Download & Open"));
                m_openBtn->setAccessibleDescription(
                    Text::tr("Download the selected encrypted vault and open it in Qafl."));

                footerRow->addStretch(1);
                footerRow->addWidget(m_cancelBtn);
                footerRow->addWidget(m_openBtn);
                root->addLayout(footerRow);

                // Wire signals
                populateSyncedFolders();
                connect(m_providerCombo, &QComboBox::currentIndexChanged, this, [this]() { onProviderChanged(); });
                connect(m_oauthSignInBtn, &QPushButton::clicked, this, [this]() { startOAuthSignIn(); });
                connect(m_oauthCancelBtn, &QPushButton::clicked, this, [this]() { cancelOAuthSignIn(); });
                connect(m_webdavListBtn, &QPushButton::clicked, this, [this]() { refreshVaultList(); });
                connect(m_folderCombo, &QComboBox::currentIndexChanged, this, [this]() {
                    if (selectedProvider() == Qafl::Cloud::ProviderType::SyncedFolder) {
                        refreshVaultList();
                    }
                });
                connect(m_browseFolderBtn, &QPushButton::clicked, this, [this]() { browseSyncedFolder(); });
                connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { refreshVaultList(); });
                connect(m_vaultList, &QListWidget::currentRowChanged, this, [this]() { updateOpenButtonState(); });
                connect(m_vaultList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
                    if (item && (item->flags() & Qt::ItemIsSelectable)) {
                        downloadAndAccept();
                    }
                });
                connect(m_modeCloudLocal, &QRadioButton::toggled, this, [this](bool checked) {
                    m_destRowWrap->setVisible(checked);
                });
                connect(m_browseDestBtn, &QPushButton::clicked, this, [this]() { browseDestinationDir(); });
                connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
                    cancelOAuthSignIn();
                    reject();
                });
                connect(m_openBtn, &QPushButton::clicked, this, [this]() { downloadAndAccept(); });

                onProviderChanged();
            }

            ~OpenFromCloudDialog() override
            {
                cancelOAuthSignIn();
                m_activeTokens.clear();
                if (m_clientSecretEdit) {
                    m_clientSecretEdit->clear();
                }
                if (m_webdavPassEdit) {
                    m_webdavPassEdit->clear();
                }
            }

            QString resultLocalPath() const
            {
                return m_resultLocalPath;
            }

        private:
            Qafl::Cloud::ProviderType selectedProvider() const
            {
                return static_cast<Qafl::Cloud::ProviderType>(m_providerCombo->currentData().toInt());
            }

            void setFeedback(const QString& text)
            {
                if (text.trimmed().isEmpty()) {
                    m_feedbackLabel->clear();
                    m_feedbackLabel->hide();
                } else {
                    m_feedbackLabel->setText(text);
                    m_feedbackLabel->show();
                }
            }

            void setListPlaceholder(const QString& text)
            {
                m_vaults.clear();
                m_vaultList->clear();
                auto* item = new QListWidgetItem(text, m_vaultList);
                item->setFlags(Qt::NoItemFlags);
                updateOpenButtonState();
            }

            void updateOpenButtonState()
            {
                const auto* cur = m_vaultList->currentItem();
                const bool hasSelection = cur && (cur->flags() & Qt::ItemIsSelectable);
                m_openBtn->setEnabled(!m_busy && hasSelection);
            }

            void setBusy(bool busy)
            {
                m_busy = busy;
                m_providerCombo->setEnabled(!busy);
                m_refreshBtn->setEnabled(!busy);
                m_vaultList->setEnabled(!busy);
                m_storageBox->setEnabled(!busy);
                m_webdavListBtn->setEnabled(!busy);
                m_oauthSignInBtn->setEnabled(!busy && !m_activeOAuth);
                updateOpenButtonState();
            }

            void populateSyncedFolders()
            {
                const QSignalBlocker b(m_folderCombo);
                m_folderCombo->clear();
                const auto detected = Qafl::Cloud::CloudSyncManager::detectCloudFolders();
                if (!detected.isEmpty()) {
                    m_folderCombo->addItem(Text::tr("All detected cloud folders"), QString());
                    for (const auto& f : detected) {
                        m_folderCombo->addItem(
                            QStringLiteral("%1 — %2")
                                .arg(f.providerName, Qafl::isolateLtr(QDir::toNativeSeparators(f.rootPath))),
                            f.rootPath);
                    }
                } else {
                    m_folderCombo->addItem(Text::tr("No synced folder detected — choose Browse folder…"), QString());
                }
            }

            void browseSyncedFolder()
            {
                const QString chosen = QFileDialog::getExistingDirectory(
                    this,
                    Text::tr("Choose synced folder"),
                    QDir::homePath());
                if (chosen.isEmpty()) {
                    return;
                }
                const QSignalBlocker b(m_folderCombo);
                int idx = m_folderCombo->findData(chosen);
                if (idx < 0) {
                    const QString detected = Qafl::Cloud::SyncedFolderProvider::detectProviderForPath(chosen);
                    const QString label = detected.isEmpty()
                                              ? Qafl::isolateLtr(QDir::toNativeSeparators(chosen))
                                              : QStringLiteral("%1 — %2")
                                                    .arg(detected, Qafl::isolateLtr(QDir::toNativeSeparators(chosen)));
                    m_folderCombo->addItem(label, chosen);
                    idx = m_folderCombo->count() - 1;
                }
                m_folderCombo->setCurrentIndex(idx);
                refreshVaultList();
            }

            void browseDestinationDir()
            {
                const QString startDir = m_destDirEdit->text().trimmed().isEmpty()
                                             ? defaultLocalVaultDirectory()
                                             : m_destDirEdit->text().trimmed();
                const QString chosen = QFileDialog::getExistingDirectory(
                    this,
                    Text::tr("Choose local folder for synced vault"),
                    QFileInfo::exists(startDir) ? startDir : QDir::homePath());
                if (!chosen.isEmpty()) {
                    m_destDirEdit->setText(QDir::toNativeSeparators(chosen));
                }
            }

            void onProviderChanged()
            {
                cancelOAuthSignIn();
                setFeedback({});
                m_activeTokens.clear();
                m_hasActiveTokens = false;
                m_activeCustomClientId.clear();
                m_reusedSourceProfileId.clear();

                const auto kind = selectedProvider();
                const bool isSyncedFolder = (kind == Qafl::Cloud::ProviderType::SyncedFolder);
                m_storageBox->setVisible(!isSyncedFolder);
                m_openBtn->setText(isSyncedFolder ? Text::tr("Open vault") : Text::tr("Download & Open"));
                m_openBtn->setAccessibleName(m_openBtn->text());

                if (kind == Qafl::Cloud::ProviderType::WebDav) {
                    m_providerStack->setCurrentIndex(1);
                    setListPlaceholder(Text::tr("Enter your WebDAV folder URL and click List vaults."));
                    return;
                }
                if (isSyncedFolder) {
                    m_providerStack->setCurrentIndex(2);
                    refreshVaultList();
                    return;
                }

                // OAuth provider (Google Drive or Dropbox)
                m_providerStack->setCurrentIndex(0);
                const QString name = Qafl::Cloud::providerDisplayName(kind);
                bool hasBundledId = false;
                if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                    hasBundledId = !Qafl::Cloud::GoogleDriveProvider::effectiveClientId().isEmpty();
                } else if (kind == Qafl::Cloud::ProviderType::Dropbox) {
                    hasBundledId = !Qafl::Cloud::DropboxProvider::effectiveClientId().isEmpty();
                }
                m_clientSecretEdit->setVisible(kind == Qafl::Cloud::ProviderType::GoogleDrive
                                               || m_oauthCustomToggle->isChecked());
                {
                    const QSignalBlocker b(m_oauthCustomToggle);
                    m_oauthCustomToggle->setChecked(!hasBundledId);
                    m_oauthCustomWrap->setVisible(!hasBundledId);
                }

                QString reusableClientId;
                QString sourceProfileId;
                const auto reusable = m_mgr->findReusableTokensForProvider(kind, &reusableClientId, &sourceProfileId);
                if (reusable.has_value()) {
                    m_activeTokens = *reusable;
                    m_hasActiveTokens = true;
                    m_activeCustomClientId = reusableClientId;
                    m_reusedSourceProfileId = sourceProfileId;
                    m_oauthStatus->setText(Text::tr("Using your saved %1 sign-in.").arg(name));
                    m_oauthSignInBtn->setText(Text::tr("Switch %1 account…").arg(name));
                    m_oauthSignInBtn->setProperty("qaflDialogAction", QVariant());
                    m_oauthSignInBtn->setProperty("qaflSecondaryButton", true);
                    refreshVaultList();
                } else {
                    m_oauthStatus->setText(
                        Text::tr("Sign in through your default browser using OAuth 2.0 + PKCE. Tokens are stored "
                                 "encrypted with Windows DPAPI."));
                    m_oauthSignInBtn->setText(Text::tr("Sign in to %1…").arg(name));
                    m_oauthSignInBtn->setProperty("qaflSecondaryButton", false);
                    m_oauthSignInBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                    setListPlaceholder(Text::tr("Sign in to %1 to browse your encrypted vaults.").arg(name));
                }
                Qafl::repolish(m_oauthSignInBtn);
            }

            void cancelOAuthSignIn()
            {
                if (m_activeOAuth) {
                    m_activeOAuth->cancel();
                    m_activeOAuth->deleteLater();
                    m_activeOAuth.clear();
                }
                if (m_oauthCancelBtn) {
                    m_oauthCancelBtn->hide();
                }
                if (m_oauthSignInBtn) {
                    m_oauthSignInBtn->setEnabled(!m_busy);
                }
            }

            void startOAuthSignIn()
            {
                const auto kind = selectedProvider();
                if (kind != Qafl::Cloud::ProviderType::GoogleDrive && kind != Qafl::Cloud::ProviderType::Dropbox) {
                    return;
                }
                cancelOAuthSignIn();

                const QString customId = m_clientIdEdit->text().trimmed();
                const QByteArray customSecret = m_clientSecretEdit->text().trimmed().toUtf8();
                Qafl::Cloud::OAuthEndpointConfig cfg;
                if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                    cfg = Qafl::Cloud::GoogleDriveProvider::oauthConfig(customId, customSecret);
                } else {
                    cfg = Qafl::Cloud::DropboxProvider::oauthConfig(customId, customSecret);
                }

                if (cfg.clientId.isEmpty()) {
                    m_oauthCustomToggle->setChecked(true);
                    setFeedback(Text::tr("Enter an OAuth Desktop Client ID above to sign in with %1.")
                                    .arg(Qafl::Cloud::providerDisplayName(kind)));
                    return;
                }
                if (kind == Qafl::Cloud::ProviderType::GoogleDrive && cfg.clientSecret.isEmpty()) {
                    m_oauthCustomToggle->setChecked(true);
                    setFeedback(Text::tr("Google Desktop OAuth requires both Client ID and Client Secret."));
                    return;
                }

                auto* flow = new Qafl::Cloud::OAuthLoopback(m_mgr->networkAccessManager(), this);
                m_activeOAuth = flow;
                m_oauthSignInBtn->setEnabled(false);
                m_oauthCancelBtn->show();

                QPointer<OpenFromCloudDialog> self(this);
                connect(flow,
                        &Qafl::Cloud::OAuthLoopback::completed,
                        this,
                        [self, flow, kind, customId](const Qafl::Cloud::OAuthTokenSet& tokens) {
                            if (!self) {
                                return;
                            }
                            if (self->m_activeOAuth == flow) {
                                self->m_activeOAuth.clear();
                            }
                            flow->deleteLater();
                            self->m_oauthCancelBtn->hide();
                            self->m_oauthSignInBtn->setEnabled(true);
                            self->m_clientSecretEdit->clear();
                            if (self->selectedProvider() != kind) {
                                return;
                            }
                            self->m_activeTokens = tokens;
                            self->m_hasActiveTokens = true;
                            self->m_activeCustomClientId = customId;
                            self->m_reusedSourceProfileId.clear();
                            self->m_oauthStatus->setText(
                                Text::tr("Signed in to %1.").arg(Qafl::Cloud::providerDisplayName(kind)));
                            self->setFeedback({});
                            self->refreshVaultList();
                        });
                connect(flow, &Qafl::Cloud::OAuthLoopback::failed, this, [self, flow](const QString& err) {
                    if (!self) {
                        return;
                    }
                    if (self->m_activeOAuth == flow) {
                        self->m_activeOAuth.clear();
                    }
                    flow->deleteLater();
                    self->m_oauthCancelBtn->hide();
                    self->m_oauthSignInBtn->setEnabled(true);
                    self->setFeedback(err);
                });

                QString startErr;
                if (!flow->startAuthorization(cfg, &startErr)) {
                    m_activeOAuth.clear();
                    flow->deleteLater();
                    m_oauthCancelBtn->hide();
                    m_oauthSignInBtn->setEnabled(true);
                    setFeedback(startErr);
                    return;
                }
                setFeedback(Text::tr("Waiting for browser sign-in… complete authorization in your browser."));
            }

            Qafl::Cloud::SyncProfile buildListProfile(Qafl::Cloud::OAuthTokenSet& tokensOut, QString* errorOut) const
            {
                Qafl::Cloud::SyncProfile profile;
                const auto kind = selectedProvider();
                profile.provider = kind;
                profile.displayProvider = Qafl::Cloud::providerDisplayName(kind);
                profile.customClientId = m_activeCustomClientId;

                if (kind == Qafl::Cloud::ProviderType::WebDav) {
                    const QString rawUrl = m_webdavUrlEdit->text().trimmed();
                    const QUrl parsed(rawUrl);
                    if (!parsed.isValid() || rawUrl.isEmpty()) {
                        if (errorOut) {
                            *errorOut = Text::tr("Enter a valid WebDAV folder URL.");
                        }
                        return {};
                    }
                    bool allowLan = false;
                    if (parsed.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0) {
                        if (!isRfc1918Host(parsed.host())) {
                            if (errorOut) {
                                *errorOut = Text::tr("WebDAV requires HTTPS for public servers.");
                            }
                            return {};
                        }
                        allowLan = true;
                    }
                    profile.remoteUrl = rawUrl;
                    profile.username = m_webdavUserEdit->text().trimmed();
                    profile.allowInsecureLanHttp = allowLan;
                    tokensOut.password = m_webdavPassEdit->text().toUtf8();
                } else if (kind == Qafl::Cloud::ProviderType::SyncedFolder) {
                    profile.remotePath = m_folderCombo->currentData().toString();
                } else {
                    tokensOut = m_activeTokens;
                }
                return profile;
            }

            void refreshVaultList(bool allowTokenRefresh = true)
            {
                const auto kind = selectedProvider();
                if ((kind == Qafl::Cloud::ProviderType::GoogleDrive || kind == Qafl::Cloud::ProviderType::Dropbox)
                    && !m_hasActiveTokens) {
                    setListPlaceholder(Text::tr("Sign in to %1 to browse your encrypted vaults.")
                                           .arg(Qafl::Cloud::providerDisplayName(kind)));
                    return;
                }

                Qafl::Cloud::OAuthTokenSet tokens;
                QString buildErr;
                const Qafl::Cloud::SyncProfile profile = buildListProfile(tokens, &buildErr);
                if (!buildErr.isEmpty()) {
                    setFeedback(buildErr);
                    return;
                }

                auto* provider = m_mgr->createProvider(kind, this);
                if (!provider) {
                    setFeedback(Text::tr("Selected cloud provider is unavailable."));
                    return;
                }

                const quint64 gen = ++m_listGeneration;
                setFeedback({});
                setListPlaceholder(Text::tr("Loading vaults…"));
                m_refreshBtn->setEnabled(false);

                QPointer<OpenFromCloudDialog> self(this);
                provider->listVaults(
                    profile,
                    tokens,
                    [self, provider, kind, gen, allowTokenRefresh](const Qafl::Cloud::ListVaultsResult& res) {
                        provider->deleteLater();
                        if (!self || gen != self->m_listGeneration || self->selectedProvider() != kind) {
                            return;
                        }
                        self->m_refreshBtn->setEnabled(!self->m_busy);

                        if (res.authExpired && allowTokenRefresh && !self->m_activeTokens.refreshToken.isEmpty()
                            && (kind == Qafl::Cloud::ProviderType::GoogleDrive
                                || kind == Qafl::Cloud::ProviderType::Dropbox)) {
                            Qafl::Cloud::OAuthEndpointConfig cfg;
                            if (kind == Qafl::Cloud::ProviderType::GoogleDrive) {
                                cfg = Qafl::Cloud::GoogleDriveProvider::oauthConfig(
                                    self->m_activeCustomClientId, self->m_activeTokens.clientSecret);
                            } else {
                                cfg = Qafl::Cloud::DropboxProvider::oauthConfig(
                                    self->m_activeCustomClientId, self->m_activeTokens.clientSecret);
                            }
                            Qafl::Cloud::OAuthLoopback::refreshAccessToken(
                                self->m_mgr->networkAccessManager(),
                                cfg,
                                self->m_activeTokens.refreshToken,
                                [self, kind, gen](bool ok,
                                                  const Qafl::Cloud::OAuthTokenSet& refreshed,
                                                  const QString& refreshErr,
                                                  bool /*retryLater*/) {
                                    if (!self || gen != self->m_listGeneration || self->selectedProvider() != kind) {
                                        return;
                                    }
                                    if (!ok) {
                                        self->m_hasActiveTokens = false;
                                        self->m_activeTokens.clear();
                                        self->setListPlaceholder(
                                            Text::tr("Session expired. Sign in to %1 again.")
                                                .arg(Qafl::Cloud::providerDisplayName(kind)));
                                        self->setFeedback(refreshErr);
                                        return;
                                    }
                                    Qafl::Cloud::OAuthTokenSet merged = refreshed;
                                    if (merged.refreshToken.isEmpty()) {
                                        merged.refreshToken = self->m_activeTokens.refreshToken;
                                    }
                                    if (merged.clientSecret.isEmpty()) {
                                        merged.clientSecret = self->m_activeTokens.clientSecret;
                                    }
                                    self->m_activeTokens = merged;
                                    if (!self->m_reusedSourceProfileId.isEmpty()) {
                                        self->m_mgr->tokenStore()->saveTokens(self->m_reusedSourceProfileId, merged);
                                    }
                                    self->refreshVaultList(false);
                                });
                            return;
                        }

                        if (!res.ok) {
                            self->setListPlaceholder(Text::tr("Could not load vaults."));
                            self->setFeedback(res.error);
                            return;
                        }

                        self->m_vaultList->clear();
                        self->m_vaults = res.vaults;
                        if (self->m_vaults.isEmpty()) {
                            self->setListPlaceholder(Text::tr("No .kdbx vaults found in Qafl/ yet."));
                            return;
                        }

                        for (qsizetype i = 0; i < self->m_vaults.size(); ++i) {
                            const auto& v = self->m_vaults.at(i);
                            QStringList parts{Qafl::isolateLtr(v.fileName)};
                            if (v.sizeBytes > 0) {
                                parts.append(formatByteSize(v.sizeBytes));
                            }
                            if (v.modifiedAtUtc.isValid()) {
                                parts.append(Qafl::formatDateTime(v.modifiedAtUtc.toLocalTime()));
                            }
                            auto* item = new QListWidgetItem(parts.join(QStringLiteral("  ·  ")), self->m_vaultList);
                            item->setData(Qt::UserRole, QVariant::fromValue(i));
                            item->setToolTip(QDir::toNativeSeparators(v.remotePath));
                        }
                        self->m_vaultList->setCurrentRow(0);
                        self->updateOpenButtonState();
                    });
            }

            void downloadAndAccept()
            {
                const auto* cur = m_vaultList->currentItem();
                if (!cur || !(cur->flags() & Qt::ItemIsSelectable)) {
                    return;
                }
                const qsizetype idx = cur->data(Qt::UserRole).toLongLong();
                if (idx < 0 || idx >= m_vaults.size()) {
                    return;
                }

                const Qafl::Cloud::RemoteVaultInfo selected = m_vaults.at(idx);
                const auto kind = selectedProvider();

                // Synced folder vaults already exist locally — attach profile and open directly.
                if (kind == Qafl::Cloud::ProviderType::SyncedFolder) {
                    const QString localPath = selected.remotePath;
                    if (!QFileInfo::exists(localPath)) {
                        setFeedback(Text::tr("Selected vault file no longer exists."));
                        return;
                    }
                    Qafl::Cloud::SyncProfile profile;
                    if (const auto existing = m_mgr->profileForVault(localPath)) {
                        profile = *existing;
                    } else {
                        profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                        profile.localFilePath = localPath;
                        profile.provider = Qafl::Cloud::ProviderType::SyncedFolder;
                        profile.storageMode = Qafl::Cloud::StorageMode::CloudAndLocal;
                        const QString detected = Qafl::Cloud::SyncedFolderProvider::detectProviderForPath(localPath);
                        profile.displayProvider = detected.isEmpty() ? Text::tr("Synced Folder") : detected;
                        profile.remotePath = localPath;
                        profile.enabled = true;
                        QString err;
                        if (!m_mgr->upsertProfile(profile, &err)) {
                            setFeedback(err);
                            return;
                        }
                    }
                    m_resultLocalPath = localPath;
                    accept();
                    return;
                }

                Qafl::Cloud::OAuthTokenSet tokens;
                QString buildErr;
                Qafl::Cloud::SyncProfile profile = buildListProfile(tokens, &buildErr);
                if (!buildErr.isEmpty()) {
                    setFeedback(buildErr);
                    return;
                }

                const Qafl::Cloud::StorageMode storageMode =
                    m_modeCloudOnly->isChecked() ? Qafl::Cloud::StorageMode::CloudOnly
                                                 : Qafl::Cloud::StorageMode::CloudAndLocal;
                profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                profile.storageMode = storageMode;
                profile.remoteFileId = selected.fileId;
                profile.remotePath = selected.remotePath;
                profile.enabled = true;

                QString targetLocalPath;
                if (storageMode == Qafl::Cloud::StorageMode::CloudOnly) {
                    targetLocalPath = m_mgr->cloudCachePathForProfile(profile.profileId);
                } else {
                    const QString destDir = m_destDirEdit->text().trimmed().isEmpty()
                                                ? defaultLocalVaultDirectory()
                                                : m_destDirEdit->text().trimmed();
                    targetLocalPath = QDir(destDir).filePath(selected.fileName);
                    if (QFileInfo::exists(targetLocalPath)) {
                        const auto answer = QMessageBox::question(
                            this,
                            Text::tr("Replace existing local vault?"),
                            Text::tr("A file named %1 already exists in %2.\n\n"
                                     "Replace it with the encrypted copy from %3?")
                                .arg(Qafl::isolateLtr(selected.fileName),
                                     Qafl::isolateLtr(QDir::toNativeSeparators(destDir)),
                                     profile.displayProvider),
                            QMessageBox::Yes | QMessageBox::Cancel,
                            QMessageBox::Cancel);
                        if (answer != QMessageBox::Yes) {
                            return;
                        }
                    }
                }
                profile.localFilePath = targetLocalPath;

                auto* provider = m_mgr->createProvider(kind, this);
                if (!provider) {
                    setFeedback(Text::tr("Selected cloud provider is unavailable."));
                    return;
                }

                setBusy(true);
                setFeedback(Text::tr("Downloading encrypted vault from %1…").arg(profile.displayProvider));

                QPointer<OpenFromCloudDialog> self(this);
                provider->downloadFile(
                    profile,
                    tokens,
                    [self, provider, profile, tokens, targetLocalPath](const Qafl::Cloud::SyncResult& res) mutable {
                        provider->deleteLater();
                        if (!self) {
                            return;
                        }
                        if (!res.ok || res.data.isEmpty()) {
                            self->setBusy(false);
                            self->setFeedback(
                                !res.error.isEmpty()
                                    ? res.error
                                    : Text::tr("Could not download encrypted vault from %1.")
                                          .arg(profile.displayProvider));
                            return;
                        }

                        const QFileInfo destInfo(targetLocalPath);
                        if (!QDir().mkpath(destInfo.absolutePath())) {
                            self->setBusy(false);
                            self->setFeedback(Text::tr("Could not create destination folder for the vault."));
                            return;
                        }

                        // "Replace" may drop edits that only the local file has: keep it among its backups.
                        QString backupErr;
                        if (destInfo.exists()
                            && Qafl::Cloud::BackupHistory::createSnapshot(
                                   targetLocalPath, false, Qafl::Cloud::BackupHistory::DefaultRetentionCount, &backupErr)
                                   .isEmpty()) {
                            self->setBusy(false);
                            self->setFeedback(backupErr);
                            return;
                        }

                        QSaveFile out(targetLocalPath);
                        if (!out.open(QIODevice::WriteOnly)) {
                            self->setBusy(false);
                            self->setFeedback(out.errorString());
                            return;
                        }
                        out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
                        if (out.write(res.data) != res.data.size() || !out.commit()) {
                            self->setBusy(false);
                            self->setFeedback(out.errorString());
                            return;
                        }

                        if (!res.meta.fileId.isEmpty()) {
                            profile.remoteFileId = res.meta.fileId;
                        }
                        if (!res.meta.etagOrRev.isEmpty()) {
                            profile.lastSyncedRev = res.meta.etagOrRev;
                        }
                        profile.lastSyncedHash =
                            QCryptographicHash::hash(res.data, QCryptographicHash::Sha256).toHex();
                        profile.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();

                        QString saveErr;
                        if (!self->m_mgr->tokenStore()->saveTokens(profile.profileId, tokens, &saveErr)
                            || !self->m_mgr->upsertProfile(profile, &saveErr)) {
                            self->setBusy(false);
                            self->setFeedback(saveErr);
                            return;
                        }

                        self->m_resultLocalPath = targetLocalPath;
                        self->accept();
                    });
            }

            Qafl::Cloud::CloudSyncManager* m_mgr = nullptr;
            QComboBox* m_providerCombo = nullptr;
            QStackedWidget* m_providerStack = nullptr;
            QLabel* m_oauthStatus = nullptr;
            QPushButton* m_oauthSignInBtn = nullptr;
            QPushButton* m_oauthCancelBtn = nullptr;
            QPushButton* m_oauthCustomToggle = nullptr;
            QWidget* m_oauthCustomWrap = nullptr;
            QLineEdit* m_clientIdEdit = nullptr;
            QLineEdit* m_clientSecretEdit = nullptr;
            QLineEdit* m_webdavUrlEdit = nullptr;
            QLineEdit* m_webdavUserEdit = nullptr;
            QLineEdit* m_webdavPassEdit = nullptr;
            QPushButton* m_webdavListBtn = nullptr;
            QComboBox* m_folderCombo = nullptr;
            QPushButton* m_browseFolderBtn = nullptr;
            QPushButton* m_refreshBtn = nullptr;
            QListWidget* m_vaultList = nullptr;
            QWidget* m_storageBox = nullptr;
            QRadioButton* m_modeCloudLocal = nullptr;
            QRadioButton* m_modeCloudOnly = nullptr;
            QWidget* m_destRowWrap = nullptr;
            QLineEdit* m_destDirEdit = nullptr;
            QPushButton* m_browseDestBtn = nullptr;
            QLabel* m_feedbackLabel = nullptr;
            QPushButton* m_cancelBtn = nullptr;
            QPushButton* m_openBtn = nullptr;

            QPointer<Qafl::Cloud::OAuthLoopback> m_activeOAuth;
            Qafl::Cloud::OAuthTokenSet m_activeTokens;
            bool m_hasActiveTokens = false;
            QString m_activeCustomClientId;
            QString m_reusedSourceProfileId;
            QList<Qafl::Cloud::RemoteVaultInfo> m_vaults;
            quint64 m_listGeneration = 0;
            bool m_busy = false;
            QString m_resultLocalPath;
        };
    } // namespace

    QString promptAndDownloadVault(QWidget* parent)
    {
        OpenFromCloudDialog dialog(parent);
        if (dialog.exec() == QDialog::Accepted) {
            return dialog.resultLocalPath();
        }
        return {};
    }
} // namespace Qafl::OpenFromCloud
