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

#include "gui/styles/light/LightStyle.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QAbstractAnimation>
#include <QApplication>
#include <QGraphicsEffect>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QGraphicsOpacityEffect>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyleOption>
#include <QTest>
#include <QVBoxLayout>

namespace Motion = Qafl::Motion;

class TestQaflMotion : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        Qafl::setTheme(true, false);
        QApplication::setStyle(new LightStyle);
        QApplication::setPalette(QApplication::style()->standardPalette());
    }

    void cleanup()
    {
        Motion::setEnabledOverride(std::nullopt);
    }

    void immediateInteractionsWithMotionOn()
    {
        Motion::setEnabledOverride(true);
        QWidget window;
        auto layout = new QVBoxLayout(&window);
        auto button = new QPushButton("Save");
        auto list = new QListWidget;
        list->addItems({"One", "Two"});
        auto pages = new QStackedWidget;
        pages->addWidget(new QLabel("Page one"));
        pages->addWidget(new QLabel("Page two"));
        layout->addWidget(button);
        layout->addWidget(list);
        layout->addWidget(pages);
        window.resize(300, 280);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        button->setAttribute(Qt::WA_UnderMouse, false);
        const auto idle = button->grab().toImage();
        button->setAttribute(Qt::WA_UnderMouse, true);
        const auto hovered = button->grab().toImage();
        QVERIFY(idle != hovered);

        list->setCurrentRow(0);
        const auto first = list->grab().toImage();
        list->setCurrentRow(1);
        const auto selected = list->grab().toImage();
        QVERIFY(first != selected);

        pages->setCurrentIndex(1);
        QVERIFY(pages->currentWidget()->isVisible());
        QVERIFY(!pages->widget(0)->isVisible());
        const auto page = pages->grab().toImage();
        QVERIFY(!pages->graphicsEffect());

        QVERIFY(window.findChildren<QAbstractAnimation*>().isEmpty());
        QVERIFY(qApp->findChildren<QAbstractAnimation*>().isEmpty());
        QTest::qWait(50);
        QCOMPARE(button->grab().toImage(), hovered);
        QCOMPARE(list->grab().toImage(), selected);
        QCOMPARE(pages->grab().toImage(), page);
    }

    void selectedItemHasIndependentFocusRing()
    {
        QImage image(100, 24, QImage::Format_RGB32);
        const auto tokens = Qafl::current();
        image.fill(QColor(tokens.accentSelected));
        QPainter painter(&image);
        QStyleOptionFocusRect item;
        item.rect = image.rect();
        item.state = QStyle::State_Item | QStyle::State_Selected | QStyle::State_Enabled
                     | QStyle::State_HasFocus | QStyle::State_KeyboardFocusChange;
        QVERIFY(Qafl::Painter::drawPrimitive(QStyle::PE_FrameFocusRect, &item, &painter, nullptr));
        painter.end();
        QCOMPARE(image.pixelColor(50, 0), QColor(tokens.accent));
    }

    void flatButtonShowsKeyboardFocus()
    {
        QImage image(100, 26, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        QStyleOptionButton button;
        button.rect = image.rect();
        button.features = QStyleOptionButton::Flat;
        button.state = QStyle::State_Enabled | QStyle::State_HasFocus | QStyle::State_KeyboardFocusChange;
        QVERIFY(Qafl::Painter::drawPrimitive(QStyle::PE_PanelButtonCommand, &button, &painter, nullptr));
        painter.end();
        QCOMPARE(image.pixelColor(50, 0), QColor(Qafl::current().accent));
    }

    void retainedMotion_data()
    {
        QTest::addColumn<bool>("enabled");
        QTest::newRow("animations-off") << false;
        QTest::newRow("animations-on") << true;
    }

    void retainedMotion()
    {
        QFETCH(bool, enabled);
        Motion::setEnabledOverride(enabled);
        QWidget window;
        window.resize(300, 240);
        window.show();

        QWidget palette(&window, Qt::Tool | Qt::FramelessWindowHint);
        Motion::showPalette(&palette);
        QVERIFY(palette.isVisible());
        auto fade = palette.findChild<QAbstractAnimation*>("qaflWindowFade");
        QCOMPARE(fade != nullptr, enabled);
        if (fade) {
            QCOMPARE(fade->duration(), 90);
            QCOMPARE(fade->state(), QAbstractAnimation::Running);
            QCOMPARE(palette.windowOpacity(), 0.0);
        }
        QTRY_COMPARE(palette.windowOpacity(), 1.0);
        palette.hide();

        QWidget card(&window);
        card.show();
        QVERIFY(!card.graphicsEffect());
        Motion::shakeUnlockCard(&card);
        QVERIFY(!card.graphicsEffect());
        auto* shake = card.findChild<QObject*>(QStringLiteral("qaflUnlockMotion"), Qt::FindDirectChildrenOnly);
        QCOMPARE(shake != nullptr, enabled);
        if (shake) {
            auto* animation = shake->findChild<QAbstractAnimation*>(QStringLiteral("qaflUnlockShake"));
            QVERIFY(animation);
            QCOMPARE(animation->duration(), 200);
            QCOMPARE(animation->state(), QAbstractAnimation::Running);
        }
        QTRY_VERIFY(!card.findChild<QObject*>(QStringLiteral("qaflUnlockMotion"), Qt::FindDirectChildrenOnly));
        QVERIFY(!card.graphicsEffect());

        Motion::showToast(&window, "Copied");
        const auto toast = window.findChild<QLabel*>("qaflToast");
        QVERIFY(toast && toast->isVisible());
        fade = toast->findChild<QAbstractAnimation*>("qaflWindowFade");
        QCOMPARE(fade != nullptr, enabled);
        if (fade) {
            QCOMPARE(fade->duration(), 120);
            QCOMPARE(fade->state(), QAbstractAnimation::Running);
        }
        QTRY_COMPARE(toast->windowOpacity(), 1.0);
        if (enabled) {
            QTRY_VERIFY_WITH_TIMEOUT(toast->findChild<QAbstractAnimation*>("qaflWindowFade"), 4000);
            QCOMPARE(toast->findChild<QAbstractAnimation*>("qaflWindowFade")->duration(), 120);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!toast->isVisible(), 4000);
    }

    void actionToastDropsOpacityEffectAfterFade()
    {
        Motion::setEnabledOverride(true);
        QWidget window;
        window.resize(480, 320);
        auto* owner = new QPushButton(QStringLiteral("Delete"), &window);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* toast = Motion::showActionToast(owner, QStringLiteral("Item deleted"), QStringLiteral("Undo"), [] {});
        QVERIFY(toast);
        QVERIFY(qobject_cast<QGraphicsOpacityEffect*>(toast->graphicsEffect()));
        // The effect renders the toast offscreen on every paint; it must go once the fade ends.
        QTRY_VERIFY_WITH_TIMEOUT(!toast->graphicsEffect(), 2000);
        QVERIFY(toast->isVisible());
    }

    void environmentDisablesMotion()
    {
        const auto previous = qgetenv("QAFL_NO_MOTION");
        qputenv("QAFL_NO_MOTION", "1");
        const auto active = Motion::enabled();
        if (previous.isNull()) {
            qunsetenv("QAFL_NO_MOTION");
        } else {
            qputenv("QAFL_NO_MOTION", previous);
        }
        QVERIFY(!active);
    }
};

QTEST_MAIN(TestQaflMotion)
#include "TestQaflMotion.moc"
