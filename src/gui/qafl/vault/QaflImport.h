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

#ifndef QAFL_IMPORT_H
#define QAFL_IMPORT_H

class ImportWizard;

namespace Qafl::Import
{
    // Presents the existing ImportWizard as three calm steps (source tiles, export instructions + file picker,
    // and a secret-safe review list) while delegating all format parsing and database work to upstream.
    void install(ImportWizard* wizard);

    // Moves the export file to the Recycle Bin when the person ticked that. Call it once the passwords are in a vault.
    void discardExport(ImportWizard* wizard);
} // namespace Qafl::Import

#endif // QAFL_IMPORT_H
