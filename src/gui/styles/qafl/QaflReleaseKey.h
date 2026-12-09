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

#ifndef QAFL_RELEASE_KEY_H
#define QAFL_RELEASE_KEY_H

#include <QByteArray>
#include <QList>

namespace Qafl::Updater
{
    // Offline release-signing public key(s), pinned in the binary.
    //
    // Each entry is the base64 encoding of the raw 32-byte Ed25519 public key
    // corresponding to the QAFL_RELEASE_SIGNING_KEY secret used by the release
    // workflow to sign SHA256SUMS.txt into SHA256SUMS.txt.sig.
    //
    // To rotate keys: add the new key here, ship a release signed with the OLD key,
    // then switch the QAFL_RELEASE_SIGNING_KEY secret to the new key. If
    // kReleaseKeyConfigured is false the updater refuses automatic installation.
    inline constexpr const char* kPinnedReleasePublicKeys[] = {
        "In1OnUAwtI+++WkD3pC4gS2fJcecG+aDIFHZjAy5NLs=", // Qafl release key #1 (2026-12-09)
    };

    inline constexpr bool kReleaseKeyConfigured = true;

    // The keys the updater trusts (empty when kReleaseKeyConfigured is false).
    inline QList<QByteArray> pinnedReleaseKeys()
    {
        QList<QByteArray> keys;
        if (kReleaseKeyConfigured) {
            for (const char* pinned : kPinnedReleasePublicKeys) {
                keys.append(QByteArray(pinned));
            }
        }
        return keys;
    }
} // namespace Qafl::Updater

#endif // QAFL_RELEASE_KEY_H
