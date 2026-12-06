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

#ifndef QAFL_CLOUD_TOKENSTORE_H
#define QAFL_CLOUD_TOKENSTORE_H

#include "CloudSyncTypes.h"

#include <QString>

#include <optional>

namespace Qafl::Cloud
{
    /**
     * OS-protected credential store for cloud sync OAuth tokens and WebDAV app passwords.
     *
     * Windows: DPAPI (CryptProtectData / CryptUnprotectData with CRYPTPROTECT_UI_FORBIDDEN
     *          and application-specific entropy) persisted atomically to a user-only file
     *          inside %LOCALAPPDATA%/Qafl/cloud_tokens.dpapi.
     * macOS / Linux: structured platform hooks (Keychain / Secret Service) with clean fallback.
     *
     * Secrets are never written to qafl.ini, logs, or .kdbx files, and RAM buffers are
     * scrubbed via Botan::secure_scrub_memory before release.
     */
    class TokenStore
    {
    public:
        explicit TokenStore(const QString& storageDir = {});
        ~TokenStore() = default;

        QString storageFilePath() const;

        bool saveTokens(const QString& profileId, const OAuthTokenSet& tokens, QString* errorOut = nullptr) const;
        std::optional<OAuthTokenSet> loadTokens(const QString& profileId, QString* errorOut = nullptr) const;
        bool removeTokens(const QString& profileId, QString* errorOut = nullptr) const;
        bool hasTokens(const QString& profileId) const;

        static bool protectBytes(const QByteArray& plaintext, QByteArray& ciphertextOut, QString* errorOut = nullptr);
        static bool unprotectBytes(const QByteArray& ciphertext, QByteArray& plaintextOut, QString* errorOut = nullptr);

    private:
        bool readStoreMap(QJsonObject& mapOut, QString* errorOut) const;
        bool writeStoreMap(const QJsonObject& map, QString* errorOut) const;

        QString m_storageDir;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_TOKENSTORE_H
