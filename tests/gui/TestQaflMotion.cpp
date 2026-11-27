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

#include "gui/styles/qafl/QaflMotion.h"

#include <QApplication>
#include <QTest>
#include <QWidget>

#include <memory>

using namespace Qafl;

// The Qafl motion engine (DESIGN.md section 14): values glide to their target when motion is
// on, jump straight there when it is off, and nothing breaks when a widget goes away.
class TestQaflMotion : public QObject
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        Motion::setEnabledOverride(std::nullopt);
    }

    void testTestsRunWithMotionOff()
    {
        // CTest sets QAFL_NO_MOTION=1 for every test; the engine must honour it.
        if (!qEnvironmentVariableIsSet("QAFL_NO_MOTION")) {
            QSKIP("QAFL_NO_MOTION is not set (test not started through CTest)");
        }
        QVERIFY(!Motion::enabled());
    }

    void testOffMeansInstant()
    {
        Motion::setEnabledOverride(false);
        QWidget w;
        QCOMPARE(Motion::value(&w, Motion::Channel::Hover, true, Motion::Duration::Hover), 1.0);
        QCOMPARE(Motion::value(&w, Motion::Channel::Hover, false, Motion::Duration::Hover), 0.0);
        const QRectF a(0, 0, 10, 2), b(50, 0, 30, 2);
        QCOMPARE(Motion::rect(&w, a, Motion::Duration::State), a);
        QCOMPARE(Motion::rect(&w, b, Motion::Duration::State), b);
    }

    void testHoverGlides()
    {
        Motion::setEnabledOverride(true);
        QWidget w;
        // First hover starts from "off" and animates up.
        const qreal start = Motion::value(&w, Motion::Channel::Hover, true, Motion::Duration::Hover);
        QCOMPARE(start, 0.0);
        QTRY_COMPARE_WITH_TIMEOUT(Motion::value(&w, Motion::Channel::Hover, true, Motion::Duration::Hover), 1.0, 2000);
        // And back down.
        QVERIFY(Motion::value(&w, Motion::Channel::Hover, false, Motion::Duration::Hover) > 0.0);
        QTRY_COMPARE_WITH_TIMEOUT(
            Motion::value(&w, Motion::Channel::Hover, false, Motion::Duration::Hover), 0.0, 2000);
    }

    void testCheckStartsAtRealState()
    {
        // An already-checked box must not animate when it is first shown.
        Motion::setEnabledOverride(true);
        QWidget w;
        QCOMPARE(Motion::value(&w, Motion::Channel::Check, true, Motion::Duration::State), 1.0);
        QVERIFY(Motion::value(&w, Motion::Channel::Check, false, Motion::Duration::State) > 0.0);
        QTRY_COMPARE_WITH_TIMEOUT(
            Motion::value(&w, Motion::Channel::Check, false, Motion::Duration::State), 0.0, 2000);
    }

    void testRectGlides()
    {
        Motion::setEnabledOverride(true);
        QWidget w;
        const QRectF a(0, 0, 10, 2), b(100, 0, 30, 2);
        QCOMPARE(Motion::rect(&w, a, Motion::Duration::State), a); // first paint: no animation
        QCOMPARE(Motion::rect(&w, b, Motion::Duration::State), a); // starts where it was
        QTRY_COMPARE_WITH_TIMEOUT(Motion::rect(&w, b, Motion::Duration::State), b, 2000);
    }

    void testWidgetDeletedMidAnimation()
    {
        Motion::setEnabledOverride(true);
        auto w = std::make_unique<QWidget>();
        Motion::value(w.get(), Motion::Channel::Hover, true, Motion::Duration::Hover);
        Motion::rect(w.get(), QRectF(0, 0, 1, 1), Motion::Duration::State);
        Motion::rect(w.get(), QRectF(9, 0, 1, 1), Motion::Duration::State);
        w.reset(); // animations still running: the engine must drop them, not repaint a dead widget
        QTest::qWait(300);
        QWidget other;
        QCOMPARE(Motion::value(&other, Motion::Channel::Hover, false, Motion::Duration::Hover), 0.0);
    }

    void testBlend()
    {
        const QColor a(0, 0, 0), b(200, 100, 50);
        QCOMPARE(Motion::blend(a, b, 0.0), a);
        QCOMPARE(Motion::blend(a, b, 1.0), b);
        const QColor mid = Motion::blend(a, b, 0.5);
        QCOMPARE(mid.red(), 100);
        QCOMPARE(mid.green(), 50);
        QCOMPARE(mid.blue(), 25);
    }
};

QTEST_MAIN(TestQaflMotion)
#include "TestQaflMotion.moc"
