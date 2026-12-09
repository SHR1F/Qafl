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

#ifndef QAFL_RELEASE_SIGNATURE_H
#define QAFL_RELEASE_SIGNATURE_H

#include <QByteArray>
#include <QList>
#include <QString>

namespace Qafl::Updater
{
    // Verify the Ed25519 signature over the exact bytes of SHA256SUMS.txt.
    // sigBase64 is the base64 (single line) text of SHA256SUMS.txt.sig, i.e.
    // the base64 encoding of the raw 64-byte Ed25519 signature.
    // pinnedKeysBase64 are base64 encodings of the raw 32-byte Ed25519 public
    // keys; any one matching key accepts the signature (supporting rotation).
    // Returns true only when the signature is well-formed and valid; on every
    // failure path it returns false and, when error is non-null, sets a
    // user-facing message. Never throws.
    bool verifySumsSignature(const QByteArray& sums,
                             const QByteArray& sigBase64,
                             const QList<QByteArray>& pinnedKeysBase64,
                             QString* error = nullptr);
} // namespace Qafl::Updater

#endif // QAFL_RELEASE_SIGNATURE_H
