/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/settings/QaflSyncPanel.h"

#ifdef KPXC_FEATURE_NETWORK

#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };

        constexpr int MostFolders = 4;

        Cloud::CloudSyncManager& manager()
        {
            return *Cloud::CloudSyncManager::instance();
        }

        Cloud::OAuthEndpointConfig signInTo(Cloud::ProviderType place, const QString& clientId, const QByteArray& secret)
        {
            return place == Cloud::ProviderType::GoogleDrive ? Cloud::GoogleDriveProvider::oauthConfig(clientId, secret)
                                                             : Cloud::DropboxProvider::oauthConfig(clientId, secret);
        }

        // The sign-in's own connection, kept with the sync manager so that it outlives this page.
        QNetworkAccessManager* signInNetwork()
        {
            const auto name = QStringLiteral("qaflCloudOAuthNetMgr");
            auto* network = manager().findChild<QNetworkAccessManager*>(name);
            if (!network) {
                network = new QNetworkAccessManager(&manager());
                network->setObjectName(name);
            }
            return network;
        }
    } // namespace

    SyncPanel::SyncPanel(ApplicationSettingsWidget* dialog, CalmPage& page, const Section& section)
        : QObject(dialog)
        , m_dialog(dialog)
        , m_section(section)
    {
        setObjectName(QStringLiteral("qaflSyncPanel"));
        addStatusRows(page);
        addPlaceRows(page);

        m_note = new Note(m_section.widget);
        m_note->setObjectName(QStringLiteral("qaflCloudFeedback"));
        m_note->hide();
        m_section.widget->layout()->addWidget(m_note);

        connect(&manager(), &Cloud::CloudSyncManager::vaultSyncStateChanged, this, &SyncPanel::refresh);
        connect(&manager(), &Cloud::CloudSyncManager::profileChanged, this, &SyncPanel::refresh);
        connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, this, [this] {
            m_note->hide();
            refresh();
        });
        refresh();
    }

    void SyncPanel::addStatusRows(CalmPage& page)
    {
        m_status = new ListRow(m_section.card);
        m_status->setObjectName(QStringLiteral("qaflCloudStatus"));
        m_status->setPressable(false);
        m_now = new QPushButton(Text::tr("Sync now"));
        m_now->setObjectName(QStringLiteral("qaflCloudSyncNowButton"));
        m_now->setAutoDefault(false);
        m_status->setControl(m_now);
        connect(m_now, &QPushButton::clicked, this, [this] {
            const auto profile = manager().profileForVault(vaultPath());
            auto* engine = manager().engineForVault(vaultPath());
            if (!profile || !engine) {
                return;
            }
            const bool signedOut = engine->state() == Cloud::SyncState::AuthExpired;
            if (signedOut && profile->provider != Cloud::ProviderType::WebDav) {
                signIn(profile->provider);
            } else if (signedOut) {
                m_address->setText(profile->remoteUrl);
                m_user->setText(profile->username);
                setRowShown(m_serverForm, true);
                m_password->setFocus();
            } else {
                m_note->hide();
                engine->syncNow();
            }
        });
        detail::addOptionRow(m_section, m_status, false);
        page.tabOrder.append(m_now);

        m_keepCopy = new QCheckBox;
        m_keepCopy->setObjectName(QStringLiteral("qaflCloudKeepCopy"));
        addSwitch(page,
                  m_section,
                  m_keepCopy,
                  Text::tr("Keep a copy on this computer"),
                  Text::tr("Opens without internet too. Off, nothing stays here once the vault is locked."));
        m_keepCopyRow = m_keepCopy->parentWidget();
        connect(m_keepCopy, &QCheckBox::clicked, this, &SyncPanel::keepCopy);

        m_stop = addActionRow(page,
                              m_section,
                              "qaflCloudDisconnectButton",
                              {},
                              Text::tr("Stop syncing"),
                              Text::tr("The vault stays on this computer."));
        m_stop->setEnd(ListRow::End::Nothing);
        connect(m_stop, &ListRow::clicked, this, &SyncPanel::stopSync);
    }

    void SyncPanel::addPlaceRows(CalmPage& page)
    {
        for (int i = 0; i < MostFolders; ++i) {
            auto* row = addActionRow(page, m_section, "qaflCloudFolder", QStringLiteral("folder"), {}, {});
            setRowShown(row, false);
            m_folders.append(row);
            connect(row, &ListRow::clicked, this, [this, i] {
                if (i < m_probe.folders.size()) {
                    useFolder(m_probe.folders.at(i));
                }
            });
        }
        const auto place = [&](const char* name, Cloud::ProviderType type) {
            auto* row = addActionRow(page, m_section, name, QStringLiteral("web"), Cloud::providerDisplayName(type), {});
            connect(row, &ListRow::clicked, this, [this, type] {
                if (m_signIn && m_signingInTo == type) {
                    stopSignIn();
                } else {
                    signIn(type);
                }
            });
            return row;
        };
        m_drive = place("qaflCloudGoogleDrive", Cloud::ProviderType::GoogleDrive);
        m_dropbox = place("qaflCloudDropbox", Cloud::ProviderType::Dropbox);

        const auto unfolds = [this](ListRow* row, QWidget* form) {
            row->setEnd(ListRow::End::Unfold);
            row->setCheckable(true);
            connect(row, &ListRow::toggled, form, [form](bool open) { setRowShown(form, open); });
        };
        m_server = addActionRow(page,
                                m_section,
                                "qaflCloudServer",
                                QStringLiteral("remote-sync"),
                                Text::tr("Nextcloud or another WebDAV server"),
                                Text::tr("With its address and a password it made for apps."));
        addServerForm(page);
        unfolds(m_server, m_serverForm);
        m_ownApp = addActionRow(page,
                                m_section,
                                "qaflCloudOwnApp",
                                QStringLiteral("configure"),
                                Text::tr("My own Google or Dropbox app"),
                                Text::tr("For people who registered one themselves."));
        addOwnAppForm(page);
        unfolds(m_ownApp, m_ownAppForm);
    }

    QLineEdit* SyncPanel::addField(CalmPage& page, QWidget* form, const char* objectName, const QString& name)
    {
        auto* field = new QLineEdit(form);
        field->setObjectName(QLatin1String(objectName));
        field->setPlaceholderText(name);
        field->setAccessibleName(name);
        field->setAccessibleDescription(Text::tr("Only your encrypted vault file is uploaded."));
        Qafl::setLtrText(field);
        form->layout()->addWidget(field);
        page.tabOrder.append(field);
        return field;
    }

    void SyncPanel::addServerForm(CalmPage& page)
    {
        m_serverForm = new QWidget(m_section.card);
        m_serverForm->setObjectName(QStringLiteral("qaflCloudServerForm"));
        auto* lines = new QVBoxLayout(m_serverForm);
        lines->setContentsMargins(Metrics::margins(RowPadding, 12));
        lines->setSpacing(Metrics::s(Metrics::Space2));
        m_address = addField(page, m_serverForm, "qaflCloudWebDavUrl", Text::tr("Address"));
        m_address->setPlaceholderText(QStringLiteral("https://cloud.example.com/remote.php/dav/files/user/"));
        m_user = addField(page, m_serverForm, "qaflCloudWebDavUser", Text::tr("Username"));
        m_password = addField(page, m_serverForm, "qaflCloudWebDavPass", Text::tr("App password"));
        m_password->setEchoMode(QLineEdit::Password);
        auto* connectButton = new QPushButton(Text::tr("Connect"), m_serverForm);
        connectButton->setObjectName(QStringLiteral("qaflCloudConnectWebDavButton"));
        connectButton->setProperty("qaflDialogAction", QStringLiteral("primary"));
        connectButton->setAutoDefault(false);
        lines->addWidget(connectButton, 0, Qt::AlignLeading);
        page.tabOrder.append(connectButton);
        connect(connectButton, &QPushButton::clicked, this, &SyncPanel::useServer);
        connect(m_password, &QLineEdit::returnPressed, this, &SyncPanel::useServer);
        detail::addOptionRow(m_section, m_serverForm, true, true);
        m_serverForm->hide();
    }

    void SyncPanel::addOwnAppForm(CalmPage& page)
    {
        m_ownAppForm = new QWidget(m_section.card);
        m_ownAppForm->setObjectName(QStringLiteral("qaflCloudOwnAppForm"));
        auto* lines = new QVBoxLayout(m_ownAppForm);
        lines->setContentsMargins(Metrics::margins(RowPadding, 12));
        lines->setSpacing(Metrics::s(Metrics::Space2));
        m_ownAppPlace = new QComboBox(m_ownAppForm);
        m_ownAppPlace->setObjectName(QStringLiteral("qaflCloudProviderCombo"));
        m_ownAppPlace->setAccessibleName(Text::tr("Sync provider"));
        m_ownAppPlace->setAccessibleDescription(Text::tr("The service your app was registered with."));
        for (const auto type : {Cloud::ProviderType::GoogleDrive, Cloud::ProviderType::Dropbox}) {
            m_ownAppPlace->addItem(Cloud::providerDisplayName(type), int(type));
        }
        lines->addWidget(m_ownAppPlace);
        page.tabOrder.append(m_ownAppPlace);
        m_clientId = addField(page, m_ownAppForm, "qaflCloudOAuthClientId", Text::tr("Client ID"));
        m_clientSecret = addField(page, m_ownAppForm, "qaflCloudOAuthClientSecret", Text::tr("Client secret"));
        m_clientSecret->setEchoMode(QLineEdit::Password);
        lines->addWidget(makeCaption(
            m_ownAppForm, Text::tr("From an app of the desktop kind. Google needs both, Dropbox only the ID.")));
        auto* signInButton = new QPushButton(Text::tr("Sign in with browser…"), m_ownAppForm);
        signInButton->setObjectName(QStringLiteral("qaflCloudOAuthSignInButton"));
        signInButton->setProperty("qaflDialogAction", QStringLiteral("primary"));
        signInButton->setAutoDefault(false);
        lines->addWidget(signInButton, 0, Qt::AlignLeading);
        page.tabOrder.append(signInButton);
        connect(signInButton, &QPushButton::clicked, this, [this] {
            signIn(static_cast<Cloud::ProviderType>(m_ownAppPlace->currentData().toInt()));
        });
        detail::addOptionRow(m_section, m_ownAppForm, true, true);
        m_ownAppForm->hide();
    }

    DatabaseWidget* SyncPanel::vault() const
    {
        const auto* window = qobject_cast<MainWindow*>(m_dialog->window());
        auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
        auto* open = tabs ? tabs->currentDatabaseWidget() : nullptr;
        const bool usable = open && !open->isLocked() && open->database() && !open->database()->filePath().isEmpty();
        return usable ? open : nullptr;
    }

    QString SyncPanel::vaultPath() const
    {
        const auto* open = vault();
        return open ? open->database()->filePath() : QString();
    }

    SyncPanel::Probe SyncPanel::probe(const QString& vaultPath)
    {
        Probe result;
        result.vaultPath = vaultPath;
        result.folders = Cloud::CloudSyncManager::detectCloudFolders();
        if (!vaultPath.isEmpty()) {
            result.pin = Cloud::SyncedFolderProvider::inspectWindowsCloudFileStatus(vaultPath);
            result.insideFolder = Cloud::SyncedFolderProvider::detectProviderForPath(vaultPath);
        }
        result.done = true;
        return result;
    }

    void SyncPanel::startProbe()
    {
        if (m_probing) {
            m_probeAgain = true;
            return;
        }
        m_probing = true;
        auto* watcher = new QFutureWatcher<Probe>(this);
        connect(watcher, &QFutureWatcher<Probe>::finished, this, [this, watcher] {
            watcher->deleteLater();
            m_probing = false;
            m_probe = watcher->result();
            if (m_probe.vaultPath == vaultPath()) {
                show(m_probe);
            }
            if (m_probeAgain) {
                m_probeAgain = false;
                startProbe();
            }
        });
        watcher->setFuture(QtConcurrent::run(&SyncPanel::probe, vaultPath()));
    }

    // Paints at once from what is known, then asks the disk again in the background.
    void SyncPanel::refresh()
    {
        if (m_probe.vaultPath != vaultPath()) {
            Probe pending;
            pending.vaultPath = vaultPath();
            pending.folders = m_probe.folders; // the folders do not depend on the vault
            m_probe = pending;
        }
        show(m_probe);
        startProbe();
    }

    void SyncPanel::show(const Probe& probe)
    {
        const auto profile = manager().profileForVault(probe.vaultPath);
        const bool isConnected = !probe.vaultPath.isEmpty() && profile.has_value() && profile->enabled
                                 && profile->provider != Cloud::ProviderType::None;
        const bool canConnect = !probe.vaultPath.isEmpty() && !isConnected;
        setRowShown(m_keepCopyRow, isConnected);
        setRowShown(m_stop, isConnected);
        for (int i = 0; i < m_folders.size(); ++i) {
            setRowShown(m_folders.at(i), canConnect && i < probe.folders.size());
        }
        for (auto* row : {m_drive, m_dropbox, m_server, m_ownApp}) {
            setRowShown(row, canConnect);
        }
        if (!canConnect) {
            m_server->setChecked(false);
            m_ownApp->setChecked(false);
        }
        if (isConnected) {
            showConnected(*profile);
        } else {
            showPlaces(probe);
        }
        const bool onlyOnline = isConnected && probe.pin.checked && probe.pin.isCloudPlaceholder;
        if (onlyOnline) {
            m_note->set(Note::Kind::Warning,
                        QStringLiteral("dialog-warning"),
                        Text::tr("Windows keeps this vault only online"),
                        Text::tr("To open it without internet, right-click it in File Explorer and choose Always keep on "
                                 "this device."));
            m_note->show();
        }
    }

    void SyncPanel::showConnected(const Cloud::SyncProfile& profile)
    {
        const auto path = vaultPath();
        const auto* engine = manager().engineForVault(path);
        const auto state = engine ? engine->state() : Cloud::SyncState::Synced;
        auto place = manager().displayLocationForVaultPath(path);
        if (place.isEmpty()) {
            place = profile.displayProvider.isEmpty() ? Cloud::providerDisplayName(profile.provider)
                                                      : profile.displayProvider;
        }
        const auto last = profile.lastSyncedAtUtc.isValid()
                              ? Text::tr("In step since %1.").arg(formatDateTime(profile.lastSyncedAtUtc.toLocalTime()))
                              : Text::tr("Ready. The first sync has not happened yet.");
        QString detail = last;
        QString button = Text::tr("Sync now");
        bool working = false;
        switch (state) {
        case Cloud::SyncState::Checking:
        case Cloud::SyncState::Downloading:
        case Cloud::SyncState::Merging:
        case Cloud::SyncState::Uploading:
            detail = Text::tr("Syncing…");
            working = true;
            break;
        case Cloud::SyncState::OfflineQueued:
            detail = Text::tr("No internet now. It goes on by itself.");
            break;
        case Cloud::SyncState::AuthExpired:
            detail = Text::tr("%1 asks you to sign in again.").arg(place);
            button = Text::tr("Sign in");
            break;
        case Cloud::SyncState::ConflictNeedsUser:
        case Cloud::SyncState::Error:
            detail = engine->lastError().trimmed().isEmpty() ? Text::tr("The last sync did not work.")
                                                             : engine->lastError().trimmed();
            button = Text::tr("Try again");
            break;
        case Cloud::SyncState::Disconnected:
        case Cloud::SyncState::Synced:
            break;
        }
        m_status->setGlyph(QStringLiteral("remote-sync"));
        m_status->setWords(place, detail);
        m_status->setEnabled(true);
        m_now->setText(button);
        m_now->setVisible(true);
        m_now->setEnabled(engine && !working);
        const QSignalBlocker blocker(m_keepCopy);
        m_keepCopy->setChecked(profile.storageMode != Cloud::StorageMode::CloudOnly);
    }

    void SyncPanel::showPlaces(const Probe& probe)
    {
        m_now->setVisible(false);
        m_status->setGlyph(QStringLiteral("database-lock"));
        if (probe.vaultPath.isEmpty()) {
            m_status->setWords(Text::tr("No open vault"), Text::tr("Open a saved vault to choose where else to keep it."));
            return;
        }
        m_status->setWords(Text::tr("Only on this computer"),
                           probe.insideFolder.isEmpty()
                               ? Text::tr("To have it on your other devices, choose where else to keep it.")
                               : Text::tr("Its file is in your %1 folder. Choose %1 below, and changes from two devices "
                                          "will be merged.")
                                     .arg(probe.insideFolder));
        for (int i = 0; i < m_folders.size() && i < probe.folders.size(); ++i) {
            m_folders.at(i)->setWords(probe.folders.at(i).providerName,
                                      Text::tr("Its folder is on this computer. No sign-in needed."));
        }
        const auto word = [this](ListRow* row, Cloud::ProviderType type) {
            const bool waiting = m_signIn && m_signingInTo == type;
            row->setWords(Cloud::providerDisplayName(type),
                          waiting ? Text::tr("Go on in your browser.") : Text::tr("Sign in with your browser."));
            row->setEnd(waiting ? ListRow::End::Nothing : ListRow::End::Arrow);
            row->setEndText(waiting ? Text::tr("Cancel") : QString());
        };
        word(m_drive, Cloud::ProviderType::GoogleDrive);
        word(m_dropbox, Cloud::ProviderType::Dropbox);
    }

    // The profile a place already has for this vault, so that signing in again goes on where it stopped.
    Cloud::SyncProfile SyncPanel::profileFor(const QString& vaultPath, Cloud::ProviderType place) const
    {
        const auto existing = manager().profileForVault(vaultPath);
        if (existing && existing->provider == place) {
            return *existing;
        }
        Cloud::SyncProfile profile;
        profile.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        profile.localFilePath = vaultPath;
        profile.provider = place;
        profile.storageMode = Cloud::StorageMode::CloudAndLocal;
        profile.displayProvider = Cloud::providerDisplayName(place);
        profile.enabled = true;
        return profile;
    }

    void SyncPanel::connected(const Cloud::SyncProfile& profile, const QString& problem)
    {
        if (!problem.isEmpty()) {
            complain(Text::tr("Could not connect to %1").arg(profile.displayProvider), problem);
        } else {
            say(Text::tr("Connected to %1").arg(profile.displayProvider),
                Text::tr("Only your encrypted vault file is uploaded."));
            if (auto* engine = manager().engineForVault(profile.localFilePath)) {
                engine->syncNow();
            }
        }
        refresh();
    }

    void SyncPanel::useFolder(const Cloud::DetectedSyncFolder& folder)
    {
        const auto path = vaultPath();
        if (path.isEmpty()) {
            return;
        }
        auto profile = profileFor(path, Cloud::ProviderType::SyncedFolder);
        profile.displayProvider = folder.providerName;
        // A vault that is already somewhere in this folder stays where it is.
        const bool inside = QDir::cleanPath(path).startsWith(QDir::cleanPath(folder.rootPath) + QLatin1Char('/'),
                                                             Qt::CaseInsensitive);
        profile.remotePath = inside ? path : QDir(folder.rootPath).filePath(QFileInfo(path).fileName());
        QString problem;
        manager().upsertProfile(profile, &problem);
        connected(profile, problem);
    }

    void SyncPanel::useServer()
    {
        const auto path = vaultPath();
        const QUrl address(m_address->text().trimmed());
        if (path.isEmpty() || !address.isValid()
            || address.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) {
            complain(Text::tr("Check the address"), Text::tr("It has to begin with https://"));
            m_address->setFocus();
            return;
        }
        auto profile = profileFor(path, Cloud::ProviderType::WebDav);
        profile.displayProvider = QStringLiteral("WebDAV");
        profile.remoteUrl = address.toString();
        if (profile.remotePath.isEmpty()) {
            profile.remotePath = QFileInfo(path).fileName();
        }
        profile.username = m_user->text().trimmed();
        Cloud::OAuthTokenSet tokens;
        tokens.password = m_password->text().toUtf8();
        m_password->clear();
        QString problem;
        if (manager().tokenStore()->saveTokens(profile.profileId, tokens, &problem)) {
            manager().upsertProfile(profile, &problem);
        }
        if (problem.isEmpty()) {
            m_server->setChecked(false);
            setRowShown(m_serverForm, false);
        }
        connected(profile, problem);
    }

    void SyncPanel::askForOwnApp(Cloud::ProviderType place)
    {
        m_ownAppPlace->setCurrentIndex(m_ownAppPlace->findData(int(place)));
        m_ownApp->setChecked(true);
        m_clientId->setFocus();
        complain(Text::tr("Qafl has no key of its own for %1 yet").arg(Cloud::providerDisplayName(place)),
                 Text::tr("Put in one you registered yourself, or choose a folder or a server."));
    }

    void SyncPanel::signIn(Cloud::ProviderType place)
    {
        const auto path = vaultPath();
        if (path.isEmpty()) {
            return;
        }
        const bool own = m_ownApp->isChecked() && m_ownAppPlace->currentData().toInt() == int(place);
        const auto clientId = own ? m_clientId->text().trimmed() : QString();
        QByteArray secret = own ? m_clientSecret->text().trimmed().toUtf8() : QByteArray();
        const auto wipe = qScopeGuard([&secret] { Cloud::scrubBytes(secret); });
        const auto config = signInTo(place, clientId, secret);
        if (config.clientId.trimmed().isEmpty()
            || (place == Cloud::ProviderType::GoogleDrive && config.clientSecret.isEmpty())) {
            askForOwnApp(place);
            return;
        }

        stopSignIn();
        m_signIn = new Cloud::OAuthLoopback(signInNetwork(), &manager());
        m_signingInTo = place;
        connect(m_signIn,
                &Cloud::OAuthLoopback::completed,
                this,
                [this, place, path, clientId](const Cloud::OAuthTokenSet& tokens) {
                    signedIn(place, path, clientId, tokens);
                });
        connect(m_signIn, &Cloud::OAuthLoopback::failed, this, [this, place](const QString& problem) {
            m_signIn->deleteLater();
            m_signIn.clear();
            complain(Text::tr("Could not sign in to %1").arg(Cloud::providerDisplayName(place)), problem);
            refresh();
        });
        QString problem;
        if (!m_signIn->startAuthorization(config, &problem)) {
            stopSignIn();
            complain(Text::tr("Could not sign in to %1").arg(Cloud::providerDisplayName(place)), problem);
            return;
        }
        say(Text::tr("Go on in your browser"), Text::tr("Qafl connects as soon as you have signed in there."));
        refresh();
    }

    void SyncPanel::signedIn(Cloud::ProviderType place,
                             const QString& vaultPath,
                             const QString& clientId,
                             const Cloud::OAuthTokenSet& tokens)
    {
        m_signIn->deleteLater();
        m_signIn.clear();
        m_clientSecret->clear();
        auto profile = profileFor(vaultPath, place);
        if (profile.remotePath.isEmpty()) {
            profile.remotePath = QStringLiteral("Qafl/") + QFileInfo(vaultPath).fileName();
        }
        profile.customClientId = clientId;
        QString problem;
        if (manager().tokenStore()->saveTokens(profile.profileId, tokens, &problem)) {
            manager().upsertProfile(profile, &problem);
        }
        connected(profile, problem);
    }

    void SyncPanel::stopSignIn()
    {
        if (m_signIn) {
            disconnect(m_signIn, nullptr, this, nullptr);
            m_signIn->cancel();
            m_signIn->deleteLater();
            m_signIn.clear();
            m_note->hide();
            refresh();
        }
    }

    QString SyncPanel::askWhereToKeep(const QString& vaultPath, const QString& title) const
    {
        const auto name = manager().displayNameForVaultPath(vaultPath) + QStringLiteral(".kdbx");
        return QFileDialog::getSaveFileName(
            m_dialog, title, QDir::home().filePath(name), Text::tr("KeePass 2 Database (*.kdbx)"));
    }

    void SyncPanel::finishChange(const QString& before, const QString& after)
    {
        if (after != before) {
            if (auto* open = vault()) {
                open->database()->setFilePath(after);
            }
            Cloud::CloudSyncManager::migrateConfigVaultPath(before, after);
        }
    }

    void SyncPanel::keepCopy(bool keep)
    {
        const auto path = vaultPath();
        QString place;
        if (keep && manager().isCloudCachePath(path)) {
            place = askWhereToKeep(path, Text::tr("Choose where to keep the copy"));
            if (place.isEmpty()) {
                refresh();
                return;
            }
        } else if (!keep
                   && MessageBox::question(
                          m_dialog,
                          Text::tr("Keep nothing on this computer?"),
                          Text::tr("Each time you open the vault, Qafl fetches it, and it erases what it fetched when you "
                                   "lock. Without internet it won't open here.\n\nThe file at %1 stays until you delete it "
                                   "yourself.")
                              .arg(isolateLtr(QDir::toNativeSeparators(path))),
                          MessageBox::Yes | MessageBox::Cancel,
                          MessageBox::Cancel)
                          != MessageBox::Yes) {
            refresh();
            return;
        }
        QString problem;
        const auto now = manager().switchStorageMode(
            path, keep ? Cloud::StorageMode::CloudAndLocal : Cloud::StorageMode::CloudOnly, place, &problem);
        if (now.isEmpty()) {
            complain(Text::tr("Nothing was changed"), problem);
        } else {
            finishChange(path, now);
            m_note->hide();
        }
        refresh();
    }

    void SyncPanel::stopSync()
    {
        const auto path = vaultPath();
        QString place;
        if (manager().isCloudCachePath(path)) {
            place = askWhereToKeep(path, Text::tr("Choose where to keep your vault from now on"));
            if (place.isEmpty()) {
                return;
            }
        }
        QString problem;
        const auto now = manager().switchStorageMode(path, Cloud::StorageMode::LocalOnly, place, &problem);
        if (now.isEmpty()) {
            complain(Text::tr("Nothing was changed"), problem);
        } else {
            finishChange(path, now);
            say(Text::tr("Syncing has stopped"),
                Text::tr("The vault is on this computer. The copy in the other place was not deleted."));
        }
        refresh();
    }

    void SyncPanel::say(const QString& title, const QString& detail)
    {
        m_note->set(Note::Kind::Good, QStringLiteral("dialog-ok"), title, detail);
        m_note->show();
    }

    void SyncPanel::complain(const QString& title, const QString& detail)
    {
        m_note->set(Note::Kind::Warning, QStringLiteral("dialog-warning"), title, detail);
        m_note->show();
    }
} // namespace Qafl::SettingsPages

#endif // KPXC_FEATURE_NETWORK
