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

#ifndef QAFL_TESTNEWVAULTDEFAULTS_H
#define QAFL_TESTNEWVAULTDEFAULTS_H

#include <QObject>

// Guardrail for the "effortless setup" work (DESIGN.md section 15): a vault created through the
// new-vault wizard with every option left at its default must get exactly the security settings
// that upstream KeePassXC gives it. The expected values were captured from the unmodified
// upstream wizard (2026-11-27) and must never be edited to make a Qafl change pass.
class TestQaflNewVaultDefaults : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void testWizardDefaultsMatchUpstream();
};

#endif // QAFL_TESTNEWVAULTDEFAULTS_H
