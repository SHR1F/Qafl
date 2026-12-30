/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SYNCPANEL_H
#define QAFL_SYNCPANEL_H

#include "config-keepassx.h"
#include "gui/qafl/settings/QaflSettingsPages.h"

#ifdef KPXC_FEATURE_NETWORK

#include "cloud/CloudSyncTypes.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"

#include <QObject>
#include <QPointer>

class DatabaseWidget;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;

namespace Qafl
{
    class Note;
}

namespace Qafl::SettingsPages
{
    // Where the open vault is kept besides this computer. Before it is kept anywhere: one row for each place
    // it could go. Afterwards: how it is doing, whether a copy stays here, and the way out.
    class SyncPanel final : public QObject
    {
        Q_OBJECT

    public:
        SyncPanel(ApplicationSettingsWidget* dialog, CalmPage& page, const Section& section);

        void refresh();

    private:
        // What the disk says about synced folders. Asking can be slow, so it happens off the main thread.
        struct Probe
        {
            QString vaultPath;
            QList<Cloud::DetectedSyncFolder> folders;
            Cloud::CloudFilePinStatus pin;
            QString insideFolder;
            bool done = false;
        };

        static Probe probe(const QString& vaultPath);
        void startProbe();

        void addStatusRows(CalmPage& page);
        void addPlaceRows(CalmPage& page);
        void addServerForm(CalmPage& page);
        void addOwnAppForm(CalmPage& page);
        QLineEdit* addField(CalmPage& page, QWidget* form, const char* objectName, const QString& name);

        DatabaseWidget* vault() const;
        QString vaultPath() const;
        void show(const Probe& probe);
        void showConnected(const Cloud::SyncProfile& profile);
        void showPlaces(const Probe& probe);

        void useFolder(const Cloud::DetectedSyncFolder& folder);
        void useServer();
        void signIn(Cloud::ProviderType place);
        void signedIn(Cloud::ProviderType place,
                      const QString& vaultPath,
                      const QString& clientId,
                      const Cloud::OAuthTokenSet& tokens);
        void stopSignIn();
        void askForOwnApp(Cloud::ProviderType place);
        void keepCopy(bool keep);
        void stopSync();
        Cloud::SyncProfile profileFor(const QString& vaultPath, Cloud::ProviderType place) const;
        void connected(const Cloud::SyncProfile& profile, const QString& problem);
        void say(const QString& title, const QString& detail = {});
        void complain(const QString& title, const QString& detail);
        void finishChange(const QString& before, const QString& after);
        QString askWhereToKeep(const QString& vaultPath, const QString& title) const;

        ApplicationSettingsWidget* const m_dialog;
        Section m_section;
        Note* m_note = nullptr;

        ListRow* m_status = nullptr;
        QPushButton* m_now = nullptr;
        QCheckBox* m_keepCopy = nullptr;
        QWidget* m_keepCopyRow = nullptr;
        ListRow* m_stop = nullptr;

        QList<ListRow*> m_folders;
        ListRow* m_drive = nullptr;
        ListRow* m_dropbox = nullptr;
        ListRow* m_server = nullptr;
        QWidget* m_serverForm = nullptr;
        QLineEdit* m_address = nullptr;
        QLineEdit* m_user = nullptr;
        QLineEdit* m_password = nullptr;
        ListRow* m_ownApp = nullptr;
        QWidget* m_ownAppForm = nullptr;
        QComboBox* m_ownAppPlace = nullptr;
        QLineEdit* m_clientId = nullptr;
        QLineEdit* m_clientSecret = nullptr;

        Probe m_probe;
        bool m_probing = false;
        bool m_probeAgain = false;
        // Lives with the app, so that closing Settings while the browser asks does not end the sign-in.
        QPointer<Cloud::OAuthLoopback> m_signIn;
        Cloud::ProviderType m_signingInTo = Cloud::ProviderType::None;
    };
} // namespace Qafl::SettingsPages

#endif // KPXC_FEATURE_NETWORK
#endif // QAFL_SYNCPANEL_H
