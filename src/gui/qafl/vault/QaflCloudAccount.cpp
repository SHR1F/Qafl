/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/vault/QaflCloudAccount.h"

#ifdef KPXC_FEATURE_NETWORK

#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflRows.h"

#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"

#include <QCoreApplication>
#include <QDir>
#include <QHostAddress>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace Qafl
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::OpenFromCloud)
        };

        // An address inside a home or an office: 10.x, 172.16-31.x and 192.168.x.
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
            return ((ip & 0xFF000000u) == 0x0A000000u) || ((ip & 0xFFF00000u) == 0xAC100000u)
                   || ((ip & 0xFFFF0000u) == 0xC0A80000u);
        }

        QWidget* addFields(SettingsPages::Section& where)
        {
            auto* fields = new QWidget(where.card);
            auto* lines = new QVBoxLayout(fields);
            lines->setContentsMargins(Metrics::margins(14, 12));
            lines->setSpacing(Metrics::s(Metrics::Space2));
            SettingsPages::detail::addOptionRow(where, fields, true, true);
            fields->hide();
            return fields;
        }
    } // namespace

    QString defaultVaultFolder()
    {
        const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        return QDir(docs.isEmpty() ? QDir::homePath() : docs).filePath(QStringLiteral("Qafl"));
    }

    CloudAccount::CloudAccount(SettingsPages::CalmPage& page,
                               SettingsPages::Section& where,
                               const QString& prefix,
                               QObject* parent)
        : QObject(parent)
        , m_prefix(prefix)
        , m_kind(Cloud::ProviderType::None)
    {
        m_row = new ListRow(where.card);
        m_row->setObjectName(prefix + QStringLiteral("Account"));
        m_row->setPressable(false);
        m_button = new QPushButton;
        m_button->setObjectName(prefix + QStringLiteral("SignInButton"));
        m_button->setAutoDefault(false);
        m_row->setControl(m_button);
        SettingsPages::detail::addOptionRow(where, m_row, false);
        page.tabOrder.append(m_button);
        connect(m_button, &QPushButton::clicked, this, [this] {
            if (m_flow) {
                stop();
                say();
            } else {
                start();
            }
        });

        m_ownApp = SettingsPages::addActionRow(page,
                                               where,
                                               "qaflCloudOwnApp",
                                               {},
                                               Text::tr("My own Google or Dropbox app"),
                                               Text::tr("For people who registered one themselves."));
        m_ownApp->setObjectName(prefix + QStringLiteral("CustomOAuthToggle"));
        m_ownApp->setEnd(ListRow::End::Unfold);
        m_ownApp->setCheckable(true);
        m_ownAppForm = addFields(where);
        m_clientIdEdit = addField(page, m_ownAppForm, "ClientId", Text::tr("Client ID"), false);
        m_clientSecretEdit = addField(page, m_ownAppForm, "ClientSecret", Text::tr("Client secret"), true);
        connect(m_ownApp, &ListRow::toggled, this, [this](bool open) { SettingsPages::setRowShown(m_ownAppForm, open); });

        m_server = addFields(where);
        m_url = addField(page, m_server, "WebDavUrl", Text::tr("Address of the folder"), false);
        m_url->setPlaceholderText(QStringLiteral("https://cloud.example.com/remote.php/dav/files/user/Qafl/"));
        m_user = addField(page, m_server, "WebDavUser", Text::tr("Username"), false);
        m_password = addField(page, m_server, "WebDavPass", Text::tr("App password"), true);
        connect(m_url, &QLineEdit::textChanged, this, &CloudAccount::tell);
    }

    CloudAccount::~CloudAccount()
    {
        stop();
        m_tokens.clear();
    }

    QLineEdit*
    CloudAccount::addField(SettingsPages::CalmPage& page, QWidget* place, const char* name, const QString& words, bool secret)
    {
        auto* field = new QLineEdit(place);
        field->setObjectName(m_prefix + QLatin1String(name));
        field->setPlaceholderText(words);
        field->setAccessibleName(words);
        field->setEchoMode(secret ? QLineEdit::Password : QLineEdit::Normal);
        setLtrText(field);
        place->layout()->addWidget(field);
        page.tabOrder.append(field);
        return field;
    }

    void CloudAccount::tell() const
    {
        if (changed) {
            changed();
        }
    }

    void CloudAccount::setQuiet()
    {
        m_quiet = true;
    }

    QWidget* CloudAccount::serverForm() const
    {
        return m_server;
    }

    QLineEdit* CloudAccount::serverPassword() const
    {
        return m_password;
    }

    bool CloudAccount::signsIn() const
    {
        return m_kind == Cloud::ProviderType::GoogleDrive || m_kind == Cloud::ProviderType::Dropbox;
    }

    bool CloudAccount::isSignedIn() const
    {
        return m_signedIn;
    }

    const Cloud::OAuthTokenSet& CloudAccount::tokens() const
    {
        return m_tokens;
    }

    QString CloudAccount::clientId() const
    {
        return m_clientId;
    }

    void CloudAccount::show(Cloud::ProviderType kind)
    {
        stop();
        m_kind = kind;
        m_tokens.clear();
        m_signedIn = false;
        m_clientId.clear();
        m_knownFrom.clear();
        if (signsIn()) {
            const bool own = (kind == Cloud::ProviderType::GoogleDrive ? Cloud::GoogleDriveProvider::effectiveClientId()
                                                                       : Cloud::DropboxProvider::effectiveClientId())
                                 .isEmpty();
            m_ownApp->setChecked(own); // this build brings no app of its own for the place
            if (const auto known =
                    Cloud::CloudSyncManager::instance()->findReusableTokensForProvider(kind, &m_clientId, &m_knownFrom)) {
                m_tokens = *known;
                m_signedIn = true;
            }
            say();
        }
        SettingsPages::setRowShown(m_row, signsIn());
        SettingsPages::setRowShown(m_ownApp, signsIn());
        SettingsPages::setRowShown(m_ownAppForm, signsIn() && m_ownApp->isChecked());
        SettingsPages::setRowShown(m_server, kind == Cloud::ProviderType::WebDav);
    }

    void CloudAccount::say()
    {
        const auto put = [this](const QString& detail, const QString& button) {
            m_row->setWords(Cloud::providerDisplayName(m_kind), detail);
            m_button->setText(button);
        };
        if (m_flow) {
            put(Text::tr("Go on in your browser."), Text::tr("Stop"));
        } else if (m_signedIn) {
            put(Text::tr("You are signed in."), Text::tr("Another account"));
        } else {
            put(Text::tr("Your browser opens for it. Qafl never sees that password."), Text::tr("Sign in"));
        }
        Windows::setLook(m_button, m_quiet || m_flow || m_signedIn ? Windows::Look::Other : Windows::Look::Main);
    }

    void CloudAccount::stop()
    {
        if (m_flow) {
            m_flow->cancel();
            m_flow->deleteLater();
            m_flow.clear();
        }
    }

    void CloudAccount::wipe()
    {
        stop();
        m_tokens.clear();
        m_clientSecretEdit->clear();
        m_password->clear();
    }

    void CloudAccount::start()
    {
        if (!signsIn()) {
            return;
        }
        stop();
        const auto kind = m_kind;
        const auto customId = m_clientIdEdit->text().trimmed();
        const auto customSecret = m_clientSecretEdit->text().trimmed().toUtf8();
        const auto cfg = kind == Cloud::ProviderType::GoogleDrive
                             ? Cloud::GoogleDriveProvider::oauthConfig(customId, customSecret)
                             : Cloud::DropboxProvider::oauthConfig(customId, customSecret);
        if (cfg.clientId.isEmpty() || (kind == Cloud::ProviderType::GoogleDrive && cfg.clientSecret.isEmpty())) {
            m_ownApp->setChecked(true);
            complain(kind == Cloud::ProviderType::GoogleDrive
                         ? Text::tr("Google needs both the client ID and the client secret of your app.")
                         : Text::tr("%1 needs the client ID of your app.").arg(Cloud::providerDisplayName(kind)));
            m_clientIdEdit->setFocus();
            return;
        }

        auto* flow = new Cloud::OAuthLoopback(Cloud::CloudSyncManager::instance()->networkAccessManager(), this);
        m_flow = flow;
        complain({});
        say();
        connect(flow, &Cloud::OAuthLoopback::completed, this, [this, flow, kind, customId](const Cloud::OAuthTokenSet& tokens) {
            ended(flow);
            m_clientSecretEdit->clear();
            if (m_kind == kind) {
                m_tokens = tokens;
                m_signedIn = true;
                m_clientId = customId;
                m_knownFrom.clear();
                m_ownApp->setChecked(false);
                say();
                tell();
            }
        });
        connect(flow, &Cloud::OAuthLoopback::failed, this, [this, flow](const QString& error) {
            ended(flow);
            complain(error);
        });
        QString startError;
        if (!flow->startAuthorization(cfg, &startError)) {
            ended(flow);
            complain(startError);
        }
    }

    void CloudAccount::ended(Cloud::OAuthLoopback* flow)
    {
        if (m_flow == flow) {
            m_flow.clear();
        }
        flow->deleteLater();
        if (signsIn()) {
            say();
        }
    }

    void CloudAccount::renew(const Cloud::OAuthTokenSet& tokens)
    {
        auto merged = tokens;
        if (merged.refreshToken.isEmpty()) {
            merged.refreshToken = m_tokens.refreshToken;
        }
        if (merged.clientSecret.isEmpty()) {
            merged.clientSecret = m_tokens.clientSecret;
        }
        m_tokens = merged;
        if (!m_knownFrom.isEmpty()) {
            Cloud::CloudSyncManager::instance()->tokenStore()->saveTokens(m_knownFrom, merged);
        }
    }

    void CloudAccount::forget()
    {
        m_signedIn = false;
        m_tokens.clear();
        say();
    }

    bool CloudAccount::describe(Cloud::SyncProfile& profile, Cloud::OAuthTokenSet& tokens, QString* problem) const
    {
        profile.provider = m_kind;
        profile.displayProvider = Cloud::providerDisplayName(m_kind);
        profile.customClientId = m_clientId;
        if (m_kind != Cloud::ProviderType::WebDav) {
            tokens = m_tokens;
            return !signsIn() || m_signedIn;
        }
        const auto address = m_url->text().trimmed();
        const QUrl url(address);
        const bool secure = url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0;
        const bool plain = url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0;
        if (!url.isValid() || url.host().isEmpty() || !(secure || plain)) {
            *problem = Text::tr("This is not the address of a folder. It starts with https://.");
            return false;
        }
        if (!url.userInfo().isEmpty()) {
            *problem = Text::tr("Leave your name and password out of the address. They have fields of their own.");
            return false;
        }
        if (plain && !isRfc1918Host(url.host())) {
            *problem = Text::tr("A server on the internet needs an address that starts with https://.");
            return false;
        }
        profile.remoteUrl = address;
        profile.username = m_user->text().trimmed();
        profile.allowInsecureLanHttp = plain;
        tokens.password = m_password->text().toUtf8();
        return true;
    }
} // namespace Qafl

#endif // KPXC_FEATURE_NETWORK
