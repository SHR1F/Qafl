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
    // PLACEHOLDER -- NOT CONFIGURED: the owner must replace the entry below with
    // the real base64 raw public key, then set kReleaseKeyConfigured to true.
    // While kReleaseKeyConfigured is false the updater refuses automatic
    // installation and offers a manual update from the release page instead.
    inline constexpr const char* kPinnedReleasePublicKeys[] = {
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=", // PLACEHOLDER -- replace me
    };

    inline constexpr bool kReleaseKeyConfigured = false; // owner: set to true after pasting the real key

    // The keys the updater trusts. Empty until a real key is configured, so the
    // placeholder above can never verify anything.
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
