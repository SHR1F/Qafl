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

#ifndef KEEPASSXC_QAFLBENCHVAULT_H
#define KEEPASSXC_QAFLBENCHVAULT_H

#include <QSharedPointer>
#include <QUuid>

class Database;

/**
 * Deterministic generator for realistic test vaults.
 *
 * The generated database has a fixed shape (about 40 groups over up to three
 * levels, titles/URLs/usernames drawn from fixed word lists, ~5% of entries
 * with TOTP, ~10% with history, and a few attachments) so performance tests
 * and compatibility tests can rely on identical content for a given seed.
 * Identifiers are derived from the seed with QUuid::createUuidV5, so two runs
 * with the same seed produce identical UUIDs.
 *
 * The vault is keyed with a fixed test password and a low-round AES-KDF
 * (fast, unsuitable for real secrets) so tests run in a few seconds.
 */
QSharedPointer<Database> makeBenchVault(int entries = 10000, quint32 seed = 1);

#endif // KEEPASSXC_QAFLBENCHVAULT_H
