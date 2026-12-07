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

#include <QString>

class NewDatabaseWizard;
class NewDatabaseWizardPage;

namespace Qafl::NewVault
{
#ifdef KPXC_FEATURE_NETWORK
    struct CreationIntent
    {
        Qafl::Cloud::StorageMode storageMode = Qafl::Cloud::StorageMode::LocalOnly;
        Qafl::Cloud::ProviderType provider = Qafl::Cloud::ProviderType::None;
        QString displayProvider;
        QString localDirectory;
        QString remoteUrl;
        QString username;
        QString customClientId;
        bool allowInsecureLanHttp = false;
        Qafl::Cloud::OAuthTokenSet tokens;
        bool hasTokens = false;

        bool isCloudBacked() const
        {
            return storageMode != Qafl::Cloud::StorageMode::LocalOnly
                   && provider != Qafl::Cloud::ProviderType::None;
        }
    };

    // Extracts the storage/cloud intent selected on Step 1 before the wizard is destroyed.
    CreationIntent extractCreationIntent(NewDatabaseWizard* wizard);

    // Builds a sanitized, collision-safe .kdbx file path inside `directory` from `vaultName`.
    QString buildUniqueVaultPath(const QString& directory, const QString& vaultName);
#endif

    // Presents the pages as three calm steps (name, security, master password with automatic backups). Page order and
    // navigation stay exactly upstream; only the look of each page changes.
    void install(NewDatabaseWizard* wizard);
} // namespace Qafl::NewVault

#endif // QAFL_NEWVAULT_H
