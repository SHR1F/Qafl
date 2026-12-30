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
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflRows.h"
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

#include <QCheckBox>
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
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStandardPaths>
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

        // One place to look for vaults at a time: a cloud, a server or a folder that a cloud keeps in step.
        class OpenFromCloudDialog final : public QDialog
        {
        public:
            explicit OpenFromCloudDialog(QWidget* parent = nullptr)
                : QDialog(parent)
                , m_mgr(Cloud::CloudSyncManager::instance())
                , m_folder(defaultLocalVaultDirectory())
            {
                setObjectName(QStringLiteral("qaflOpenFromCloudDialog"));
                setModal(true);
                setProperty("qaflSheetRoom", 500);
                Windows::Form form(this, Text::tr("Open a vault from the cloud"));
                form.say(Text::tr("The cloud holds an encrypted file. Nobody there can read what is inside."));
                addPlace(form);
                addVaults(form);
                addCopy(form);

                m_note = new Note(this);
                m_note->setObjectName(QStringLiteral("qaflOpenCloudFeedback"));
                m_note->hide();
                form.add(m_note);

                m_openBtn = new QPushButton(Text::tr("Open"), this);
                m_openBtn->setObjectName(QStringLiteral("qaflOpenCloudOpenButton"));
                m_openBtn->setDefault(true);
                m_openBtn->setEnabled(false);
                auto* cancel = new QPushButton(Text::tr("Cancel"), this);
                cancel->setObjectName(QStringLiteral("qaflOpenCloudCancelButton"));
                cancel->setAutoDefault(false);
                form.endWith(m_openBtn, {}, cancel);
                connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
                connect(m_openBtn, &QPushButton::clicked, this, [this] { downloadAndAccept(); });

                populateSyncedFolders();
                onProviderChanged();
            }

            ~OpenFromCloudDialog() override
            {
                cancelOAuthSignIn();
                m_activeTokens.clear();
                m_clientSecretEdit->clear();
                m_webdavPassEdit->clear();
            }

            void reject() override
            {
                cancelOAuthSignIn();
                QDialog::reject();
            }

            QString resultLocalPath() const
            {
                return m_resultLocalPath;
            }

        private:
            static QLineEdit*
            addField(Windows::Form& form, QWidget* place, const char* objectName, const QString& name, bool secret = false)
            {
                auto* field = new QLineEdit(place);
                field->setObjectName(QLatin1String(objectName));
                field->setPlaceholderText(name);
                field->setAccessibleName(name);
                field->setEchoMode(secret ? QLineEdit::Password : QLineEdit::Normal);
                Qafl::setLtrText(field);
                place->layout()->addWidget(field);
                form.page().tabOrder.append(field);
                return field;
            }

            static QWidget* addFields(SettingsPages::Section& where)
            {
                auto* fields = new QWidget(where.card);
                auto* lines = new QVBoxLayout(fields);
                lines->setContentsMargins(Metrics::margins(14, 12));
                lines->setSpacing(Metrics::s(Metrics::Space2));
                SettingsPages::detail::addOptionRow(where, fields, true, true);
                fields->hide();
                return fields;
            }

            void addPlace(Windows::Form& form)
            {
                auto where = form.rows();
                m_place = where.widget;
                m_providerCombo = SettingsPages::addChoice(
                    form.page(), where, "qaflOpenCloudProviderCombo", Text::tr("Where the vault is"), {});
                m_providerCombo->addItem(Text::tr("Google Drive"), int(Cloud::ProviderType::GoogleDrive));
                m_providerCombo->addItem(Text::tr("Dropbox"), int(Cloud::ProviderType::Dropbox));
                m_providerCombo->addItem(Text::tr("Nextcloud or WebDAV"), int(Cloud::ProviderType::WebDav));
                m_providerCombo->addItem(Text::tr("A synced folder here"), int(Cloud::ProviderType::SyncedFolder));
                connect(m_providerCombo, &QComboBox::currentIndexChanged, this, [this] { onProviderChanged(); });

                m_account = new ListRow(where.card);
                m_account->setObjectName(QStringLiteral("qaflOpenCloudAccount"));
                m_account->setPressable(false);
                m_oauthSignInBtn = new QPushButton;
                m_oauthSignInBtn->setObjectName(QStringLiteral("qaflOpenCloudSignInButton"));
                m_oauthSignInBtn->setAutoDefault(false);
                m_account->setControl(m_oauthSignInBtn);
                SettingsPages::detail::addOptionRow(where, m_account, false);
                form.page().tabOrder.append(m_oauthSignInBtn);
                connect(m_oauthSignInBtn, &QPushButton::clicked, this, [this] {
                    if (m_activeOAuth) {
                        cancelOAuthSignIn();
                        showAccount();
                    } else {
                        startOAuthSignIn();
                    }
                });

                m_ownApp = SettingsPages::addActionRow(form.page(),
                                                       where,
                                                       "qaflOpenCloudCustomOAuthToggle",
                                                       {},
                                                       Text::tr("My own Google or Dropbox app"),
                                                       Text::tr("For people who registered one themselves."));
                m_ownApp->setEnd(ListRow::End::Unfold);
                m_ownApp->setCheckable(true);
                m_ownAppForm = addFields(where);
                m_clientIdEdit = addField(form, m_ownAppForm, "qaflOpenCloudClientId", Text::tr("Client ID"));
                m_clientSecretEdit = addField(form, m_ownAppForm, "qaflOpenCloudClientSecret", Text::tr("Client secret"), true);
                connect(m_ownApp, &ListRow::toggled, this, [this](bool open) {
                    SettingsPages::setRowShown(m_ownAppForm, open);
                });

                m_server = addFields(where);
                m_webdavUrlEdit = addField(form, m_server, "qaflOpenCloudWebDavUrl", Text::tr("Address of the folder"));
                m_webdavUrlEdit->setPlaceholderText(
                    QStringLiteral("https://cloud.example.com/remote.php/dav/files/user/Qafl/"));
                m_webdavUserEdit = addField(form, m_server, "qaflOpenCloudWebDavUser", Text::tr("Username"));
                m_webdavPassEdit = addField(form, m_server, "qaflOpenCloudWebDavPass", Text::tr("App password"), true);
                m_webdavListBtn = new QPushButton(Text::tr("Show its vaults"), m_server);
                m_webdavListBtn->setObjectName(QStringLiteral("qaflOpenCloudWebDavListButton"));
                m_webdavListBtn->setAutoDefault(false);
                Windows::setLook(m_webdavListBtn, Windows::Look::Other);
                form.page().tabOrder.append(m_webdavListBtn);
                m_server->layout()->addWidget(m_webdavListBtn);
                m_server->layout()->setAlignment(m_webdavListBtn, Qt::AlignLeading);
                connect(m_webdavListBtn, &QPushButton::clicked, this, [this] { refreshVaultList(); });
                connect(m_webdavPassEdit, &QLineEdit::returnPressed, this, [this] { refreshVaultList(); });

                m_folderCombo =
                    SettingsPages::addChoice(form.page(), where, "qaflOpenCloudFolderCombo", Text::tr("Folder"), {});
                m_folderCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                m_folderCombo->setMinimumWidth(Metrics::s(260));
                m_folderRow = m_folderCombo->parentWidget();
                m_otherFolder = SettingsPages::addActionRow(form.page(),
                                                            where,
                                                            "qaflOpenCloudBrowseFolderButton",
                                                            {},
                                                            Text::tr("Another folder…"),
                                                            {});
                connect(m_folderCombo, &QComboBox::currentIndexChanged, this, [this] { refreshVaultList(); });
                connect(m_otherFolder, &ListRow::clicked, this, [this] { browseSyncedFolder(); });
                SettingsPages::finalizeSection(where);
            }

            void addVaults(Windows::Form& form)
            {
                m_vaultList = new QListWidget(this);
                m_vaultList->setObjectName(QStringLiteral("qaflOpenCloudVaultList"));
                m_vaultList->setAccessibleName(Text::tr("Vaults"));
                m_vaultList->setSelectionMode(QAbstractItemView::SingleSelection);
                Windows::RowsDelegate::Options options;
                options.ticks = 0;
                options.split = [](const QString& text) { return text.split(QLatin1Char('\n')); };
                Windows::RowsDelegate::install(m_vaultList, options);
                form.add(m_vaultList);
                connect(m_vaultList, &QListWidget::currentRowChanged, this, [this] { updateOpenButtonState(); });
                connect(m_vaultList, &QListWidget::itemDoubleClicked, this, [this] { downloadAndAccept(); });

                auto* line = new QHBoxLayout;
                line->setSpacing(Metrics::s(Metrics::Space3));
                m_hint = new QLabel(this);
                m_hint->setObjectName(QStringLiteral("qaflOpenCloudHint"));
                m_hint->setTextFormat(Qt::PlainText);
                m_hint->setWordWrap(true);
                Type::startWithLanguage(m_hint);
                Type::apply(m_hint, Type::body);
                Windows::setQuiet(m_hint);
                line->addWidget(m_hint, 1);
                m_refreshBtn = new QPushButton(Text::tr("Look again"), this);
                m_refreshBtn->setObjectName(QStringLiteral("qaflOpenCloudRefreshButton"));
                m_refreshBtn->setAutoDefault(false);
                Windows::setLook(m_refreshBtn, Windows::Look::Words);
                line->addWidget(m_refreshBtn);
                form.page().layout->addLayout(line);
                form.page().tabOrder.append(m_refreshBtn);
                connect(m_refreshBtn, &QPushButton::clicked, this, [this] { refreshVaultList(); });
            }

            void addCopy(Windows::Form& form)
            {
                auto how = form.rows();
                m_copy = how.widget;
                m_keepCopy = new QCheckBox(how.card);
                m_keepCopy->setObjectName(QStringLiteral("qaflOpenCloudKeepCopy"));
                m_keepCopy->setChecked(true);
                SettingsPages::addSwitch(
                    form.page(),
                    how,
                    m_keepCopy,
                    Text::tr("Keep a copy on this computer"),
                    Text::tr("Opens without internet too. Off, nothing stays here once the vault is locked."));
                m_folderKept = new ListRow(how.card);
                m_folderKept->setObjectName(QStringLiteral("qaflOpenCloudBrowseDestButton"));
                m_folderKept->setLeftToRight(false, true);
                m_folderKept->setEndText(Text::tr("Change"));
                SettingsPages::detail::addOptionRow(how, m_folderKept, false);
                form.page().tabOrder.append(m_folderKept);
                SettingsPages::finalizeSection(how);
                showFolder();
                connect(m_keepCopy, &QCheckBox::toggled, this, [this](bool keep) {
                    SettingsPages::setRowShown(m_folderKept, keep);
                });
                connect(m_folderKept, &ListRow::clicked, this, [this] {
                    const auto chosen = QFileDialog::getExistingDirectory(
                        this,
                        Text::tr("Choose where to keep the vault"),
                        QFileInfo::exists(m_folder) ? m_folder : QDir::homePath());
                    if (!chosen.isEmpty()) {
                        m_folder = chosen;
                        showFolder();
                    }
                });
            }

            void showFolder()
            {
                m_folderKept->setWords(Text::tr("Kept in"), QDir::toNativeSeparators(m_folder));
            }

            Cloud::ProviderType selectedProvider() const
            {
                return static_cast<Cloud::ProviderType>(m_providerCombo->currentData().toInt());
            }

            bool signsIn() const
            {
                const auto kind = selectedProvider();
                return kind == Cloud::ProviderType::GoogleDrive || kind == Cloud::ProviderType::Dropbox;
            }

            // What went wrong, or what is missing.
            void setFeedback(const QString& text)
            {
                m_note->set(Note::Kind::Warning, QStringLiteral("dialog-warning"), text.trimmed());
                m_note->setVisible(!text.trimmed().isEmpty());
            }

            void setHint(const QString& text)
            {
                m_hint->setText(text);
                m_hint->setVisible(!text.isEmpty());
            }

            void setListPlaceholder(const QString& text)
            {
                m_vaults.clear();
                m_vaultList->clear();
                m_vaultList->hide();
                setHint(text);
                updateOpenButtonState();
            }

            void updateOpenButtonState()
            {
                m_openBtn->setEnabled(!m_busy && m_vaultList->currentItem());
            }

            void setBusy(bool busy)
            {
                m_busy = busy;
                for (auto* part : std::initializer_list<QWidget*>{m_place, m_vaultList, m_refreshBtn, m_copy}) {
                    part->setEnabled(!busy);
                }
                updateOpenButtonState();
            }

            void showAccount()
            {
                const auto name = Cloud::providerDisplayName(selectedProvider());
                const auto say = [&](const QString& detail, const QString& button) {
                    m_account->setWords(name, detail);
                    m_oauthSignInBtn->setText(button);
                };
                if (m_activeOAuth) {
                    say(Text::tr("Go on in your browser."), Text::tr("Stop"));
                } else if (m_hasActiveTokens) {
                    say(Text::tr("You are signed in."), Text::tr("Another account"));
                } else {
                    say(Text::tr("Your browser opens for it. Qafl never sees that password."), Text::tr("Sign in"));
                }
                Windows::setLook(m_oauthSignInBtn,
                                 m_activeOAuth || m_hasActiveTokens ? Windows::Look::Other : Windows::Look::Main);
            }

            void populateSyncedFolders()
            {
                const QSignalBlocker blocker(m_folderCombo);
                m_folderCombo->clear();
                const auto detected = Cloud::CloudSyncManager::detectCloudFolders();
                m_folderCombo->addItem(detected.isEmpty() ? Text::tr("None found") : Text::tr("Every one that was found"),
                                       QString());
                for (const auto& folder : detected) {
                    addFolder(folder.providerName, folder.rootPath);
                }
            }

            void addFolder(const QString& name, const QString& path)
            {
                const auto shown = Qafl::isolateLtr(QDir::toNativeSeparators(path));
                m_folderCombo->addItem(name.isEmpty() ? shown : Text::tr("%1: %2").arg(name, shown), path);
            }

            void browseSyncedFolder()
            {
                const auto chosen =
                    QFileDialog::getExistingDirectory(this, Text::tr("Choose synced folder"), QDir::homePath());
                if (chosen.isEmpty()) {
                    return;
                }
                {
                    const QSignalBlocker blocker(m_folderCombo);
                    if (m_folderCombo->findData(chosen) < 0) {
                        addFolder(Cloud::SyncedFolderProvider::detectProviderForPath(chosen), chosen);
                    }
                    m_folderCombo->setCurrentIndex(m_folderCombo->findData(chosen));
                }
                refreshVaultList();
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
                const bool folder = kind == Cloud::ProviderType::SyncedFolder;
                SettingsPages::setRowShown(m_account, signsIn());
                SettingsPages::setRowShown(m_ownApp, signsIn());
                SettingsPages::setRowShown(m_ownAppForm, signsIn() && m_ownApp->isChecked());
                SettingsPages::setRowShown(m_server, kind == Cloud::ProviderType::WebDav);
                SettingsPages::setRowShown(m_folderRow, folder);
                SettingsPages::setRowShown(m_otherFolder, folder);
                m_copy->setVisible(!folder); // the file is here already
                m_refreshBtn->setVisible(folder);
                if (folder) {
                    refreshVaultList();
                    return;
                }
                if (kind == Cloud::ProviderType::WebDav) {
                    setListPlaceholder({});
                    return;
                }

                const bool own = (kind == Cloud::ProviderType::GoogleDrive
                                      ? Cloud::GoogleDriveProvider::effectiveClientId()
                                      : Cloud::DropboxProvider::effectiveClientId())
                                     .isEmpty();
                m_ownApp->setChecked(own); // this build brings no app of its own for the place
                QString reusableClientId;
                QString sourceProfileId;
                if (const auto known = m_mgr->findReusableTokensForProvider(kind, &reusableClientId, &sourceProfileId)) {
                    m_activeTokens = *known;
                    m_hasActiveTokens = true;
                    m_activeCustomClientId = reusableClientId;
                    m_reusedSourceProfileId = sourceProfileId;
                }
                showAccount();
                refreshVaultList();
            }

            void cancelOAuthSignIn()
            {
                if (m_activeOAuth) {
                    m_activeOAuth->cancel();
                    m_activeOAuth->deleteLater();
                    m_activeOAuth.clear();
                }
            }

            void startOAuthSignIn()
            {
                if (!signsIn()) {
                    return;
                }
                cancelOAuthSignIn();
                const auto kind = selectedProvider();
                const auto customId = m_clientIdEdit->text().trimmed();
                const auto customSecret = m_clientSecretEdit->text().trimmed().toUtf8();
                const auto cfg = kind == Cloud::ProviderType::GoogleDrive
                                     ? Cloud::GoogleDriveProvider::oauthConfig(customId, customSecret)
                                     : Cloud::DropboxProvider::oauthConfig(customId, customSecret);
                if (cfg.clientId.isEmpty()
                    || (kind == Cloud::ProviderType::GoogleDrive && cfg.clientSecret.isEmpty())) {
                    m_ownApp->setChecked(true);
                    setFeedback(kind == Cloud::ProviderType::GoogleDrive
                                    ? Text::tr("Google needs both the client ID and the client secret of your app.")
                                    : Text::tr("%1 needs the client ID of your app.").arg(Cloud::providerDisplayName(kind)));
                    m_clientIdEdit->setFocus();
                    return;
                }

                auto* flow = new Cloud::OAuthLoopback(m_mgr->networkAccessManager(), this);
                m_activeOAuth = flow;
                setFeedback({});
                showAccount();
                QPointer<OpenFromCloudDialog> self(this);
                connect(flow, &Cloud::OAuthLoopback::completed, this, [self, flow, kind, customId](const auto& tokens) {
                    if (!self) {
                        return;
                    }
                    self->signInEnded(flow);
                    self->m_clientSecretEdit->clear();
                    if (self->selectedProvider() == kind) {
                        self->m_activeTokens = tokens;
                        self->m_hasActiveTokens = true;
                        self->m_activeCustomClientId = customId;
                        self->m_reusedSourceProfileId.clear();
                        self->m_ownApp->setChecked(false);
                        self->showAccount();
                        self->refreshVaultList();
                    }
                });
                connect(flow, &Cloud::OAuthLoopback::failed, this, [self, flow](const QString& error) {
                    if (self) {
                        self->signInEnded(flow);
                        self->setFeedback(error);
                    }
                });
                QString startError;
                if (!flow->startAuthorization(cfg, &startError)) {
                    signInEnded(flow);
                    setFeedback(startError);
                }
            }

            void signInEnded(Cloud::OAuthLoopback* flow)
            {
                if (m_activeOAuth == flow) {
                    m_activeOAuth.clear();
                }
                flow->deleteLater();
                if (signsIn()) {
                    showAccount();
                }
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
                            *errorOut = Text::tr("This is not the address of a folder. It starts with https://.");
                        }
                        return {};
                    }
                    bool allowLan = false;
                    if (parsed.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0) {
                        if (!isRfc1918Host(parsed.host())) {
                            if (errorOut) {
                                *errorOut = Text::tr("A server on the internet needs an address that starts with https://.");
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
                m_refreshBtn->setVisible(!signsIn() || m_hasActiveTokens);
                if (signsIn() && !m_hasActiveTokens) {
                    setListPlaceholder({});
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
                    setFeedback(Text::tr("This place cannot be used right now."));
                    return;
                }

                // Only the answer to the newest question counts, also when an older one comes in later.
                const quint64 gen = ++m_listGeneration;
                setFeedback({});
                setListPlaceholder(Text::tr("Looking for vaults…"));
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

                        // The sign-in ran out: get a new one quietly, once, and ask again.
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
                                        self->showAccount();
                                        self->refreshVaultList(false);
                                        self->setFeedback(
                                            refreshErr.isEmpty() ? Text::tr("%1 asks you to sign in again.")
                                                                       .arg(Qafl::Cloud::providerDisplayName(kind))
                                                                 : refreshErr);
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
                            self->setListPlaceholder(Text::tr("The list of vaults did not come."));
                            self->setFeedback(res.error);
                            return;
                        }

                        self->m_vaultList->clear();
                        self->m_vaults = res.vaults;
                        if (self->m_vaults.isEmpty()) {
                            self->setListPlaceholder(kind == Qafl::Cloud::ProviderType::SyncedFolder ? Text::tr("No vault was found there.")
                                                     : Text::tr("There is no vault in its Qafl folder."));
                            return;
                        }

                        // Each row: the file's name, and its size and date under it.
                        for (qsizetype i = 0; i < self->m_vaults.size(); ++i) {
                            const auto& v = self->m_vaults.at(i);
                            QStringList more;
                            if (v.sizeBytes > 0) {
                                more.append(formatByteSize(v.sizeBytes));
                            }
                            if (v.modifiedAtUtc.isValid()) {
                                more.append(Qafl::formatDateTime(v.modifiedAtUtc.toLocalTime()));
                            }
                            auto text = Qafl::isolateLtr(v.fileName);
                            if (!more.isEmpty()) {
                                text += QLatin1Char('\n') + more.join(QStringLiteral(" · "));
                            }
                            auto* item = new QListWidgetItem(text, self->m_vaultList);
                            item->setData(Qt::UserRole, QVariant::fromValue(i));
                            item->setToolTip(QDir::toNativeSeparators(v.remotePath));
                        }
                        self->setHint({});
                        constexpr qsizetype MostRows = 4; // the rest scrolls
                        self->m_vaultList->setFixedHeight(Metrics::s(56) * int(qMin(self->m_vaults.size(), MostRows)));
                        self->m_vaultList->show();
                        self->m_vaultList->setCurrentRow(0);
                        self->updateOpenButtonState();
                    });
            }

            void downloadAndAccept()
            {
                const auto* cur = m_vaultList->currentItem();
                if (!cur || m_busy) {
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
                        setFeedback(Text::tr("That vault is not there any more."));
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
                    m_keepCopy->isChecked() ? Qafl::Cloud::StorageMode::CloudAndLocal
                                            : Qafl::Cloud::StorageMode::CloudOnly;
                profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                profile.storageMode = storageMode;
                profile.remoteFileId = selected.fileId;
                profile.remotePath = selected.remotePath;
                profile.enabled = true;

                // Without a copy of its own on this computer, the vault lies among the app's own files.
                QString targetLocalPath;
                if (storageMode == Qafl::Cloud::StorageMode::CloudOnly) {
                    targetLocalPath = m_mgr->cloudCachePathForProfile(profile.profileId);
                } else {
                    targetLocalPath = QDir(m_folder).filePath(selected.fileName);
                    if (QFileInfo::exists(targetLocalPath) && !mayReplace(targetLocalPath, profile.displayProvider)) {
                        return;
                    }
                }
                profile.localFilePath = targetLocalPath;

                auto* provider = m_mgr->createProvider(kind, this);
                if (!provider) {
                    setFeedback(Text::tr("This place cannot be used right now."));
                    return;
                }

                setBusy(true);
                setFeedback({});
                setHint(Text::tr("Bringing it from %1…").arg(profile.displayProvider));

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
                            self->setHint({});
                            self->setFeedback(
                                !res.error.isEmpty()
                                    ? res.error
                                    : Text::tr("The vault did not come from %1.")
                                          .arg(profile.displayProvider));
                            return;
                        }

                        const QFileInfo destInfo(targetLocalPath);
                        if (!QDir().mkpath(destInfo.absolutePath())) {
                            self->setBusy(false);
                            self->setHint({});
                            self->setFeedback(Text::tr("The folder for the vault could not be made."));
                            return;
                        }

                        // "Replace" may drop edits that only the local file has: keep it among its backups.
                        QString backupErr;
                        if (destInfo.exists()
                            && Qafl::Cloud::BackupHistory::createSnapshot(
                                   targetLocalPath, false, Qafl::Cloud::BackupHistory::DefaultRetentionCount, &backupErr)
                                   .isEmpty()) {
                            self->setBusy(false);
                            self->setHint({});
                            self->setFeedback(backupErr);
                            return;
                        }

                        // Written beside the old file first, so a full disk never leaves half a vault.
                        QSaveFile out(targetLocalPath);
                        if (!out.open(QIODevice::WriteOnly)) {
                            self->setBusy(false);
                            self->setHint({});
                            self->setFeedback(out.errorString());
                            return;
                        }
                        out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
                        if (out.write(res.data) != res.data.size() || !out.commit()) {
                            self->setBusy(false);
                            self->setHint({});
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
                            self->setHint({});
                            self->setFeedback(saveErr);
                            return;
                        }

                        self->m_resultLocalPath = targetLocalPath;
                        self->accept();
                    });
            }

            // A file of that name is there. What only it holds goes to its backups, see downloadAndAccept().
            bool mayReplace(const QString& path, const QString& place)
            {
                QMessageBox box(this);
                box.setWindowTitle(Text::tr("Replace the vault that is there?"));
                box.setText(Text::tr("%1 has a vault with this name. The one from %2 takes its place, and the old one "
                                     "goes to its backups.")
                                .arg(Qafl::isolateLtr(QDir::toNativeSeparators(QFileInfo(path).absolutePath())), place));
                auto* replace = box.addButton(Text::tr("Replace it"), QMessageBox::AcceptRole);
                box.setDefaultButton(box.addButton(Text::tr("Cancel"), QMessageBox::RejectRole));
                box.exec();
                return box.clickedButton() == replace;
            }

            Qafl::Cloud::CloudSyncManager* m_mgr = nullptr;
            QWidget* m_place = nullptr;
            QComboBox* m_providerCombo = nullptr;
            ListRow* m_account = nullptr;
            QPushButton* m_oauthSignInBtn = nullptr;
            ListRow* m_ownApp = nullptr;
            QWidget* m_ownAppForm = nullptr;
            QLineEdit* m_clientIdEdit = nullptr;
            QLineEdit* m_clientSecretEdit = nullptr;
            QWidget* m_server = nullptr;
            QLineEdit* m_webdavUrlEdit = nullptr;
            QLineEdit* m_webdavUserEdit = nullptr;
            QLineEdit* m_webdavPassEdit = nullptr;
            QPushButton* m_webdavListBtn = nullptr;
            QWidget* m_folderRow = nullptr;
            QComboBox* m_folderCombo = nullptr;
            ListRow* m_otherFolder = nullptr;
            QListWidget* m_vaultList = nullptr;
            QLabel* m_hint = nullptr;
            QPushButton* m_refreshBtn = nullptr;
            QWidget* m_copy = nullptr;
            QCheckBox* m_keepCopy = nullptr;
            ListRow* m_folderKept = nullptr;
            Note* m_note = nullptr;
            QPushButton* m_openBtn = nullptr;

            QString m_folder;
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
