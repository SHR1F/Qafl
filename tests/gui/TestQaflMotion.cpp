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

#include "QaflScreenshotFont.h"
#include "gui/styles/dark/DarkStyle.h"
#include "gui/styles/light/LightStyle.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QApplication>
#include <QCheckBox>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTest>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <memory>

using namespace Qafl;

// The Qafl motion engine (DESIGN.md section 14): values glide to their target when motion is
// on, jump straight there when it is off, and nothing breaks when a widget goes away.
class TestQaflMotion : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        Qafl::Test::applyScreenshotFont();
    }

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

    // Not a check: renders frame-by-frame filmstrips of real Qafl motion for design review.
    // Runs only when QAFL_FILMSTRIP_DIR is set, e.g.
    //   QT_QPA_PLATFORM=offscreen QAFL_FILMSTRIP_DIR=out testqaflmotion testFilmstrip
    void testFilmstrip()
    {
        const QString dir = qEnvironmentVariable("QAFL_FILMSTRIP_DIR");
        if (dir.isEmpty()) {
            QSKIP("QAFL_FILMSTRIP_DIR not set");
        }
        Motion::setEnabledOverride(true);
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            QApplication::setStyle(dark ? static_cast<QStyle*>(new DarkStyle) : new LightStyle);
            QApplication::setPalette(QApplication::style()->standardPalette());

            QWidget window;
            window.setAttribute(Qt::WA_KeyboardFocusChange);
            auto layout = new QVBoxLayout(&window);
            auto check = new QCheckBox(QStringLiteral("Remember me"));
            auto button = new QPushButton(QStringLiteral("Save"));
            auto edit = new QLineEdit(QStringLiteral("alice@example.com"));
            auto tabs = new QTabWidget;
            for (const auto& name : {QStringLiteral("Password"), QStringLiteral("Passphrase"), QStringLiteral("Advanced")}) {
                tabs->addTab(new QWidget, name);
            }
            for (QWidget* w : {static_cast<QWidget*>(check), static_cast<QWidget*>(button),
                               static_cast<QWidget*>(edit), static_cast<QWidget*>(tabs)}) {
                layout->addWidget(w);
            }
            tabs->setMinimumSize(320, 80);
            window.resize(360, 240);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            QTest::qWait(50);

            // Each row: the starting frame, then frames every 25 ms after the change.
            auto film = [](QWidget* w, const std::function<void()>& change) {
                QList<QPixmap> frames{w->grab()};
                change();
                for (int i = 0; i < 9; ++i) {
                    frames << w->grab();
                    QTest::qWait(25);
                }
                return frames;
            };
            QList<QList<QPixmap>> rows;
            rows << film(check, [&] { check->setChecked(true); });
            rows << film(button, [&] {
                button->setAttribute(Qt::WA_UnderMouse, true); // hover, as if the mouse moved in
                button->update();
            });
            rows << film(edit, [&] { edit->setFocus(Qt::TabFocusReason); });
            rows << film(tabs->tabBar(), [&] { tabs->setCurrentIndex(2); });

            // One column per frame, as wide as the widest widget, so frames line up row to row.
            int column = 0, width = 0, height = 0;
            for (const auto& row : rows) {
                column = qMax(column, row.first().width() + 8);
                height += row.first().height() + 8;
            }
            for (const auto& row : rows) {
                width = qMax(width, static_cast<int>(row.size()) * column);
            }
            QImage strip(width, height, QImage::Format_ARGB32);
            strip.fill(QColor(Qafl::tokens(dark).bgWindow));
            QPainter p(&strip);
            int y = 0;
            for (const auto& row : rows) {
                int x = 0;
                for (const auto& frame : row) {
                    p.drawPixmap(x, y, frame);
                    x += column;
                }
                y += row.first().height() + 8;
            }
            p.end();
            QVERIFY(strip.scaled(strip.size() * 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                        .save(QStringLiteral("%1/motion-%2.png").arg(dir, dark ? "dark" : "light")));
        }
        Qafl::setTheme(false, false);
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
