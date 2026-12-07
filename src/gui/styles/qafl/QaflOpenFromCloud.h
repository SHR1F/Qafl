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

#ifndef QAFL_OPENFROMCLOUD_H
#define QAFL_OPENFROMCLOUD_H

#include <QString>

class QWidget;

namespace Qafl::OpenFromCloud
{
    /**
     * Opens the modal "Open vault from cloud" dialog allowing the user to pick
     * a provider (Google Drive, Dropbox, WebDAV / Nextcloud, Synced folder),
     * browse encrypted .kdbx vaults, choose storage mode (Cloud + Local vs
     * Cloud only), download the encrypted vault, and persist its sync profile
     * and OS-protected tokens.
     *
     * Returns the local .kdbx path to open in MainWindow/DatabaseTabWidget, or
     * an empty QString if cancelled.
     */
    QString promptAndDownloadVault(QWidget* parent = nullptr);
} // namespace Qafl::OpenFromCloud

#endif // QAFL_OPENFROMCLOUD_H
