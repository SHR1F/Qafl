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

#ifndef KEEPASSXC_TESTQAFLCOMPAT_H
#define KEEPASSXC_TESTQAFLCOMPAT_H

#include <QObject>

class TestQaflCompat : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void testVaultRoundTrip();
    void testVaultRoundTrip_data();

    void testRichDatabaseEquivalence();
    void testRichDatabaseEquivalence_data();

    void testKdbx41PreviousParentGroup();

    void testSaveWhileEditing();

    void testChallengeResponseKeySave();

    void testBenchVaultRoundTrip();

    void testOpensRustCoreVault();

private:
    static QString dataPath(const QString& name);
};

#endif // KEEPASSXC_TESTQAFLCOMPAT_H
