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

// The rows every Qafl page is made of, on their own: a row is the button, values can be selected and wrap,
// codes stay left to right, and a small window goes away with its vault.

#include "core/Config.h"
#include "gui/Clipboard.h"
#include "gui/styles/light/LightStyle.h"
#include "gui/styles/qafl/QaflCode.h"
#include "gui/styles/qafl/QaflFieldRow.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflSmallWindow.h"

#include <QApplication>
#include <QClipboard>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
    // Stands in for a vault: a small window only needs these signals.
    class FakeVault : public QObject
    {
        Q_OBJECT

    signals:
        void databaseLockRequested();
        void databaseLocked();
        void databaseReplaced();
    };

    // First and last column that differ from the ground, or {-1, -1}.
    QPair<int, int> inkSpan(const QImage& image, const QRect& area)
    {
        const auto ground = image.pixel(area.topLeft());
        int first = -1;
        int last = -1;
        for (int x = area.left(); x <= area.right(); ++x) {
            for (int y = area.top(); y <= area.bottom(); ++y) {
                if (qAbs(qGray(image.pixel(x, y)) - qGray(ground)) > 60) {
                    first = first < 0 ? x : first;
                    last = x;
                    break;
                }
            }
        }
        return {first, last};
    }

    Qafl::ValueRow::Value plainValue(const QString& text, bool secret = false)
    {
        Qafl::ValueRow::Value value;
        value.name = QStringLiteral("Customer number");
        value.text = text;
        value.secret = secret;
        value.objectName = QStringLiteral("field");
        return value;
    }
} // namespace

class TestQaflRows : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::HideWindowOnCopy, false);
        Qafl::setTheme(true, false);
        QApplication::setStyle(new LightStyle);
        QApplication::setPalette(QApplication::style()->standardPalette());
        Qafl::Motion::setEnabledOverride(false);
    }

    void cleanup()
    {
        Qafl::Motion::setEnabledOverride(false);
        Clipboard::instance()->clearCopiedText();
        QApplication::clipboard()->clear();
    }

    void aPressOnTheRowCopies()
    {
        Window window;
        window.row->setValue(plainValue(QStringLiteral("88 2041 7")));
        auto* word = window.row->findChild<Qafl::CopyWord*>();
        QVERIFY(word && !word->isVisible());
        window.input->setFocus();

        // Anywhere on the row, and the keyboard stays where it was.
        const QPoint empty(window.row->width() - 6, 6);
        QTest::mouseClick(window.row, Qt::LeftButton, {}, empty);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("88 2041 7"));
        QVERIFY(window.input->hasFocus());
        QVERIFY(word->isVisible());
        QVERIFY(word->isCopied());

        // A right click is not a copy.
        QApplication::clipboard()->clear();
        QTest::mouseClick(window.row, Qt::RightButton, {}, empty);
        QVERIFY(QApplication::clipboard()->text().isEmpty());

        // Another value never starts with this one's tick.
        window.row->setValue(plainValue(QStringLiteral("something else")));
        QVERIFY(!word->isCopied());
    }

    void theKeyboardCopies()
    {
        Window window;
        window.row->setValue(plainValue(QStringLiteral("88 2041 7")));
        auto* word = window.row->findChild<Qafl::CopyWord*>();
        window.input->setFocus();
        QTest::keyClick(window.input, Qt::Key_Tab);
        QVERIFY(window.row->hasFocus());
        QVERIFY(word->isVisible());
        QCOMPARE(window.row->accessibleName().isEmpty(), false);
        for (const auto key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) {
            QApplication::clipboard()->clear();
            QTest::keyClick(window.row, key);
            QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("88 2041 7"));
        }
        QApplication::clipboard()->clear();
        QTest::keyClick(window.row, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("88 2041 7"));
    }

    void draggingSelectsInsteadOfCopying()
    {
        Window window;
        window.row->setValue(plainValue(QStringLiteral("one two three")));
        auto* text = window.row->findChild<Qafl::ValueText*>();
        QVERIFY(text);
        const int y = text->height() / 2;
        QTest::mousePress(text, Qt::LeftButton, {}, QPoint(1, y));
        QMouseEvent move(QEvent::MouseMove, QPointF(60, y), text->mapToGlobal(QPointF(60, y)), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(text, &move);
        QTest::mouseRelease(text, Qt::LeftButton, {}, QPoint(60, y));
        const auto selected = text->selectedText();
        QVERIFY(!selected.isEmpty() && selected.size() < text->text().size());
        QVERIFY(QApplication::clipboard()->text().isEmpty());
        // Ctrl+C now means the selection.
        QVERIFY(window.row->hasFocus());
        QTest::keyClick(window.row, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), selected);
        // A double click takes one word.
        QTest::mouseDClick(text, Qt::LeftButton, {}, QPoint(3, y));
        QCOMPARE(text->selectedText().trimmed(), QStringLiteral("one"));
    }

    void secretsStayCovered()
    {
        Window window;
        window.row->setValue(plainValue(QStringLiteral("hunter-2"), true));
        auto* text = window.row->findChild<Qafl::ValueText*>();
        auto* eye = window.row->findChild<QToolButton*>(QStringLiteral("fieldEye"));
        QVERIFY(text && eye && eye->isVisible());
        QVERIFY(!window.row->shownText().contains(QStringLiteral("hunter")));
        QVERIFY(!window.row->accessibleName().contains(QStringLiteral("hunter")));
        // The dots tell nothing about the length.
        const auto covered = text->grab().toImage();
        window.row->setValue(plainValue(QStringLiteral("a much longer secret than that one"), true));
        QCOMPARE(text->grab().toImage(), covered);
        // Copying needs no look at it.
        QVERIFY(window.row->copy());
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("a much longer secret than that one"));

        QTest::mouseClick(eye, Qt::LeftButton);
        QVERIFY(window.row->isRevealed());
        QCOMPARE(window.row->shownText(), QStringLiteral("a much longer secret than that one"));
        // The next value starts covered again, and nothing is kept once the row is wiped.
        window.row->setValue(plainValue(QStringLiteral("next"), true));
        QVERIFY(!window.row->isRevealed());
        window.row->setRevealed(true);
        QVERIFY(window.row->accessibleName().contains(QStringLiteral("next")));
        window.row->wipe();
        QVERIFY(!window.row->accessibleName().contains(QStringLiteral("next")));
        QVERIFY(text->text().isEmpty());
        QVERIFY(!window.row->copy());
    }

    void longValuesWrap()
    {
        Window window;
        window.row->setValue(plainValue(QStringLiteral("short")));
        auto* text = window.row->findChild<Qafl::ValueText*>();
        const int line = text->heightForWidth(300);
        window.row->setValue(plainValue(QString(200, QLatin1Char('x')))); // no space to break at
        QVERIFY(text->heightForWidth(300) >= 4 * line);
        QTRY_COMPARE(text->height(), text->heightForWidth(text->width()));
        const auto image = text->grab().toImage();
        const auto ink = inkSpan(image, image.rect());
        QVERIFY(ink.second < image.width());
        window.row->setValue(plainValue(QStringLiteral("one\ntwo\nthree")));
        QVERIFY(text->heightForWidth(300) >= 3 * line - 3);
    }

    // Words and codes start at the row's start side in both directions, and a code keeps its own order.
    void valuesFollowTheWindow()
    {
        Qafl::ValueText text;
        text.setPalette(QPalette(Qt::white));
        text.resize(300, 30);
        for (const auto& value : {QStringLiteral("0100 555 0142"), QStringLiteral("DE89 3704")}) {
            text.setValue(value, true);
            text.setLayoutDirection(Qt::LeftToRight);
            const auto left = text.grab().toImage();
            const auto leftInk = inkSpan(left, left.rect());
            text.setLayoutDirection(Qt::RightToLeft);
            const auto right = text.grab().toImage();
            const auto rightInk = inkSpan(right, right.rect());
            QVERIFY(leftInk.first >= 0 && leftInk.first < 8);
            QVERIFY(right.width() - 1 - rightInk.second < 8);
            QVERIFY(qAbs((leftInk.second - leftInk.first) - (rightInk.second - rightInk.first)) <= 2);
        }
    }

    void listRowWordsFollowTheWindow()
    {
        Qafl::ListRow row;
        row.setWords(QStringLiteral("github.com"));
        row.setLeftToRight(true, false);
        row.resize(400, row.heightForWidth(400));
        const auto span = [&row](Qt::LayoutDirection direction) {
            row.setLayoutDirection(direction);
            const auto image = row.grab().toImage();
            return QPair(inkSpan(image, image.rect().adjusted(8, 4, -8, -4)), image.width());
        };
        const auto [ltr, width] = span(Qt::LeftToRight);
        QVERIFY(ltr.first >= 0 && ltr.first < width - ltr.second);
        const auto [rtl, same] = span(Qt::RightToLeft);
        QVERIFY(same - rtl.second < rtl.first);
        QVERIFY(qAbs(ltr.first - (same - 1 - rtl.second)) <= 3);
    }

    void aListRowIsAButton()
    {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* input = new QLineEdit(&window);
        auto* row = new Qafl::ListRow(&window);
        row->setWords(QStringLiteral("In Personal"), QStringLiteral("Tags: shared"));
        layout->addWidget(input);
        layout->addWidget(row);
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        QSignalSpy clicked(row, &QAbstractButton::clicked);
        input->setFocus();
        QTest::mouseClick(row, Qt::LeftButton);
        QCOMPARE(clicked.size(), 1);
        QVERIFY(input->hasFocus());
        QTest::keyClick(input, Qt::Key_Tab);
        QVERIFY(row->hasFocus());
        QTest::keyClick(row, Qt::Key_Return);
        QTest::keyClick(row, Qt::Key_Space);
        QCOMPARE(clicked.size(), 3);
        // One that only tells something is no button.
        row->setPressable(false);
        QCOMPARE(row->focusPolicy(), Qt::NoFocus);
        QTest::mouseClick(row, Qt::LeftButton);
        QCOMPARE(clicked.size(), 3);
    }

    // Big corners outside, small ones where two rows meet.
    void rowsShareOneShape()
    {
        const QRectF rect(0, 0, 200, 50);
        const auto only = Qafl::RowGroup::segment(rect, true, true);
        const auto first = Qafl::RowGroup::segment(rect, true, false);
        const auto middle = Qafl::RowGroup::segment(rect, false, false);
        const auto last = Qafl::RowGroup::segment(rect, false, true);
        const QPointF top(3.5, 3.5);
        const QPointF bottom(3.5, 46.5);
        QVERIFY(!only.contains(top) && !only.contains(bottom));
        QVERIFY(!first.contains(top) && first.contains(bottom));
        QVERIFY(middle.contains(top) && middle.contains(bottom));
        QVERIFY(last.contains(top) && !last.contains(bottom));

        // The painted group uses them: beside a gap the corner is filled, at the group's end it is not.
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* list = new Qafl::RowList(&window);
        layout->addWidget(list);
        auto* one = new QWidget;
        auto* two = new QWidget;
        for (auto* part : {one, two}) {
            part->setFixedHeight(50);
            list->addRow(part);
        }
        window.resize(200, 110);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto image = list->grab().toImage();
        const auto row = image.pixelColor(100, 25);
        QCOMPARE(image.pixelColor(3, one->geometry().bottom() - 3), row);
        QCOMPARE(image.pixelColor(3, two->geometry().top() + 3), row);
        QVERIFY(image.pixelColor(2, 2) != row);
        QVERIFY(image.pixelColor(2, two->geometry().bottom() - 1) != row);
    }

    void theTimeBarCountsOnItsOwn()
    {
        Qafl::TimeBar bar;
        bar.resize(200, 3);
        QCOMPARE(bar.period(), 0);
        bar.setPeriod(30);
        QVERIFY(bar.secondsLeft() >= 1 && bar.secondsLeft() <= 30);
        const auto filled = [](qreal left, bool urgent, bool rtl) {
            QImage image(200, 5, QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            Qafl::TimeBar::paint(painter, QRectF(0, 1, 200, 3), left, urgent, rtl);
            painter.end();
            const QColor want(urgent ? Qafl::current().warningIcon : Qafl::current().accent);
            int count = 0;
            for (int x = 0; x < 200; ++x) {
                count += image.pixelColor(rtl ? 199 - x : x, 2) == want ? 1 : 0;
            }
            return QPair(count, image.pixelColor(rtl ? 195 : 4, 2) == want);
        };
        const auto [half, fromStart] = filled(0.5, false, false);
        QVERIFY(qAbs(half - 100) <= 4 && fromStart);
        const auto [mirrored, fromRight] = filled(0.25, false, true);
        QVERIFY(qAbs(mirrored - 50) <= 4 && fromRight);
        QVERIFY(filled(0.1, true, false).first > 0);
    }

    // Digits fall in only when a new code follows an old one, and never where motion is off.
    void aNewCodeArrives()
    {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* code = new Qafl::CodeLabel(&window);
        layout->addWidget(code);
        window.resize(300, 80);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Qafl::Motion::setEnabledOverride(true);
        code->setCode(QStringLiteral("179 312"), false);
        QVERIFY(!code->isArriving());
        code->setCode(QStringLiteral("872 929"), true);
        QCOMPARE(code->text(), QStringLiteral("872 929")); // the text is there at once
        QVERIFY(code->isArriving());
        QTRY_VERIFY_WITH_TIMEOUT(!code->isArriving(), 2000);
        Qafl::Motion::setEnabledOverride(false);
        code->setCode(QStringLiteral("630 329"), true);
        QVERIFY(!code->isArriving());
    }

    void aSmallWindowBelongsToItsVault()
    {
        QWidget host;
        host.resize(900, 600);
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        FakeVault vault;
        for (const auto width : {Qafl::SmallWindow::Width::Narrow, Qafl::SmallWindow::Width::Usual, Qafl::SmallWindow::Width::Wide}) {
            Qafl::SmallWindow window(&host, QStringLiteral("Point a phone camera here"), width);
            window.addText(QStringLiteral("Joins Khalid-5G. The code holds the network password."));
            auto* main = window.addMainButton(QStringLiteral("Do it"));
            auto* other = window.addButton(QStringLiteral("Close"));
            auto* words = window.addWordButton(QStringLiteral("Not now"));
            window.closeWith(&vault);
            window.open();
            QVERIFY(window.isVisible());
            // One filled button, then the quiet one, then the words.
            QVERIFY(main->property("qaflPrimaryButton").toBool());
            QVERIFY(!other->property("qaflPrimaryButton").toBool());
            QVERIFY(main->x() < other->x() && other->x() < words->x());
            // In the middle of its window, and inside it.
            const QRect place(window.pos(), window.size());
            const QRect hostPlace(host.mapToGlobal(QPoint(0, 0)), host.size());
            QVERIFY(hostPlace.contains(place.adjusted(24, 24, -24, -24)));
            QVERIFY(qAbs(place.center().x() - hostPlace.center().x()) <= 2);
            if (width == Qafl::SmallWindow::Width::Usual) {
                emit vault.databaseLockRequested();
            } else {
                QTest::keyClick(&window, Qt::Key_Escape);
            }
            QVERIFY(!window.isVisible());
        }
        // Nothing of the dimming stays behind.
        for (const auto* child : host.findChildren<QWidget*>()) {
            QVERIFY(!child->isVisible());
        }
    }

private:
    struct Window : QWidget
    {
        Window()
        {
            auto* layout = new QVBoxLayout(this);
            input = new QLineEdit(this);
            auto* list = new Qafl::RowList(this);
            row = new Qafl::ValueRow(list);
            list->addRow(row);
            layout->addWidget(input);
            layout->addWidget(list);
            layout->addStretch(1);
            resize(420, 400);
            show();
            activateWindow();
            [[maybe_unused]] const bool active = QTest::qWaitForWindowActive(this);
        }

        QLineEdit* input;
        Qafl::ValueRow* row;
    };

    QTemporaryDir m_configDir;
};

QTEST_MAIN(TestQaflRows)

#include "TestQaflRows.moc"
