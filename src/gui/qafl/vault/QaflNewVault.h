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

#ifndef QAFL_NEWVAULT_H
#define QAFL_NEWVAULT_H

#include "config-keepassx.h"
#ifdef KPXC_FEATURE_NETWORK
#include "cloud/CloudSyncTypes.h"
#endif

#include <QSharedPointer>
#include <QString>

class Database;
class DatabaseWidget;
class NewDatabaseWizard;

// A new vault in two steps: its name and its place, then the one password to remember.
namespace Qafl::NewVault
{
    // What was chosen besides what the vault itself holds.
    struct CreationIntent
    {
        QString localDirectory; // empty in the classic look, which asks for a file when the vault is saved
        bool keepAtOnce = false; // written while the window is still there, and not after something is merged in
        bool kept = false; // it is written, and in its place
        QString problem; // why not, or why its sync did not start

#ifdef KPXC_FEATURE_NETWORK
        Cloud::StorageMode storageMode = Cloud::StorageMode::LocalOnly;
        Cloud::ProviderType provider = Cloud::ProviderType::None;
        QString displayProvider;
        QString remoteUrl;
        QString username;
        QString customClientId;
        bool allowInsecureLanHttp = false;
        Cloud::OAuthTokenSet tokens;
        bool hasTokens = false;
#endif
        bool isCloudBacked() const;
    };

    // A file name inside `directory` that is not taken yet.
    QString buildUniqueVaultPath(const QString& directory, const QString& vaultName);

    // Writes the vault to the place that was chosen and starts its sync. The intent says how that went.
    void keep(const QSharedPointer<Database>& vault, CreationIntent& intent);

    void install(NewDatabaseWizard* wizard);
    // Where the choices of this window go.
    void follow(NewDatabaseWizard* wizard, CreationIntent* intent);

    // The window's own turns: before a page shows, before it is left, and once all of it is said.
    void begin(NewDatabaseWizard* wizard, int page, const QSharedPointer<Database>& vault);
    bool mayLeave(NewDatabaseWizard* wizard, int page);
    void finish(NewDatabaseWizard* wizard, int page, const QSharedPointer<Database>& vault);

    // "Your vault is ready", with what is worth doing now.
    void showReady(DatabaseWidget* vault, const CreationIntent& intent);
} // namespace Qafl::NewVault

#endif // QAFL_NEWVAULT_H
