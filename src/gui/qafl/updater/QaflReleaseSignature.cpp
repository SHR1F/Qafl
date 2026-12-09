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

#include "gui/qafl/updater/QaflReleaseSignature.h"

#include "config-keepassx.h"

#include <botan/ed25519.h>
#include <botan/pubkey.h>

#include <exception>
#include <vector>

namespace Qafl::Updater
{
    namespace
    {
        bool decodeBase64Strict(const QByteArray& encoded, QByteArray& decoded)
        {
            const QByteArray::FromBase64Result result = QByteArray::fromBase64Encoding(
                encoded.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
            if (result.decodingStatus != QByteArray::Base64DecodingStatus::Ok) {
                return false;
            }
            decoded = result.decoded;
            return true;
        }

        std::vector<uint8_t> toBytes(const QByteArray& data)
        {
            return {reinterpret_cast<const uint8_t*>(data.constData()),
                    reinterpret_cast<const uint8_t*>(data.constData()) + data.size()};
        }
    } // namespace

    bool verifySumsSignature(const QByteArray& sums,
                             const QByteArray& sigBase64,
                             const QList<QByteArray>& pinnedKeysBase64,
                             QString* error)
    {
        try {
            if (sums.isEmpty()) {
                if (error) {
                    *error = QStringLiteral("Release signature verification failed: SHA256SUMS.txt is empty.");
                }
                return false;
            }
            if (sigBase64.trimmed().isEmpty()) {
                if (error) {
                    *error = QStringLiteral("Release signature verification failed: signature is missing.");
                }
                return false;
            }
            if (pinnedKeysBase64.isEmpty()) {
                if (error) {
                    *error =
                        QStringLiteral("Release signature verification failed: no pinned release key is configured.");
                }
                return false;
            }

            QByteArray signature;
            if (!decodeBase64Strict(sigBase64, signature) || signature.size() != 64) {
                if (error) {
                    *error = QStringLiteral("Release signature verification failed: signature is malformed.");
                }
                return false;
            }

            const std::vector<uint8_t> signatureBytes = toBytes(signature);
            const std::vector<uint8_t> sumsBytes = toBytes(sums);

            for (const QByteArray& pinnedBase64 : pinnedKeysBase64) {
                QByteArray rawKey;
                if (!decodeBase64Strict(pinnedBase64, rawKey) || rawKey.size() != 32) {
                    continue;
                }
                const std::vector<uint8_t> keyBytes = toBytes(rawKey);
                try {
                    Botan::Ed25519_PublicKey publicKey(keyBytes.data(), keyBytes.size());
#ifdef WITH_BOTAN3
                    Botan::PK_Verifier verifier(publicKey, "Pure");
#else
                    Botan::PK_Verifier verifier(publicKey, "Pure", Botan::Signature_Format::Standard);
#endif
                    if (verifier.verify_message(sumsBytes.data(),
                                                sumsBytes.size(),
                                                signatureBytes.data(),
                                                signatureBytes.size())) {
                        return true;
                    }
                } catch (const std::exception&) {
                    // Malformed key material must not abort verification of the remaining keys.
                    continue;
                }
            }

            if (error) {
                *error = QStringLiteral("Release signature verification failed: signature does not match any pinned key.");
            }
            return false;
        } catch (const std::exception&) {
            if (error) {
                *error = QStringLiteral("Release signature verification failed.");
            }
            return false;
        } catch (...) {
            if (error) {
                *error = QStringLiteral("Release signature verification failed.");
            }
            return false;
        }
    }
} // namespace Qafl::Updater
