/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_CLOUDACCOUNT_H
#define QAFL_CLOUDACCOUNT_H

#include "config-keepassx.h"

#ifdef KPXC_FEATURE_NETWORK

#include "cloud/CloudSyncTypes.h"

#include <QObject>
#include <QPointer>

#include <functional>

class QLineEdit;
class QPushButton;
class QWidget;

namespace Qafl::Cloud
{
    class OAuthLoopback;
}

namespace Qafl::SettingsPages
{
    struct CalmPage;
    struct Section;
} // namespace Qafl::SettingsPages

namespace Qafl
{
    class ListRow;

    // Documents/Qafl: where a vault of its own is kept on this computer unless another folder is chosen.
    QString defaultVaultFolder();

    // The rows that say whose cloud it is: signing in to Google Drive or Dropbox in the browser, or the address
    // and the name of a server. For opening a vault that is there, and for keeping a new one there.
    class CloudAccount final : public QObject
    {
    public:
        // `prefix` begins the object names of the controls.
        CloudAccount(SettingsPages::CalmPage& page, SettingsPages::Section& where, const QString& prefix, QObject* parent);
        ~CloudAccount() override;

        // Called when it is signed in, signed out or another address is typed.
        std::function<void()> changed;
        std::function<void(const QString&)> complain;
        // The window has a main button of its own, so signing in is a quiet one.
        void setQuiet();

        // The rows of this place. A place without an account, like a folder, has none.
        void show(Cloud::ProviderType kind);
        // Stops a sign-in that waits for the browser.
        void stop();
        // Forgets what was typed and who is signed in. For the window's end.
        void wipe();

        bool signsIn() const;
        bool isSignedIn() const;
        // False, with the reason, while something is missing.
        bool describe(Cloud::SyncProfile& profile, Cloud::OAuthTokenSet& tokens, QString* problem) const;

        const Cloud::OAuthTokenSet& tokens() const;
        QString clientId() const;
        // The sign-in ran out: a new one that came quietly, or none.
        void renew(const Cloud::OAuthTokenSet& tokens);
        void forget();

        QWidget* serverForm() const;
        QLineEdit* serverPassword() const;

    private:
        QLineEdit* addField(SettingsPages::CalmPage& page, QWidget* place, const char* name, const QString& words, bool secret);
        void say();
        void start();
        void ended(Cloud::OAuthLoopback* flow);
        void tell() const;

        const QString m_prefix;
        Cloud::ProviderType m_kind;
        ListRow* m_row = nullptr;
        QPushButton* m_button = nullptr;
        ListRow* m_ownApp = nullptr;
        QWidget* m_ownAppForm = nullptr;
        QLineEdit* m_clientIdEdit = nullptr;
        QLineEdit* m_clientSecretEdit = nullptr;
        QWidget* m_server = nullptr;
        QLineEdit* m_url = nullptr;
        QLineEdit* m_user = nullptr;
        QLineEdit* m_password = nullptr;
        QPointer<Cloud::OAuthLoopback> m_flow;
        Cloud::OAuthTokenSet m_tokens;
        bool m_signedIn = false;
        bool m_quiet = false;
        QString m_clientId;
        QString m_knownFrom; // the vault that this sign-in was taken from
    };
} // namespace Qafl

#endif // KPXC_FEATURE_NETWORK

#endif // QAFL_CLOUDACCOUNT_H
