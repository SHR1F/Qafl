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

#include "gui/Application.h"
#include "gui/MessageBox.h"

#include <QApplication>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTest>
#include <QTimer>

// MessageBox reads the standard button texts (Yes, No, Cancel, ...) the first time it shows a
// message box instead of at start-up, and from one button box instead of one QMessageBox per
// button. The texts must stay exactly the ones Qt gives its own message boxes.
class TestQaflMessageBox : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // A fresh app has not shown a message box yet, so the first one below also reads the texts.
        Application::bootstrap();
    }

    void standardButtonsKeepQtTexts()
    {
        const QList<QPair<MessageBox::Button, QMessageBox::StandardButton>> pairs{
            {MessageBox::Yes, QMessageBox::Yes},
            {MessageBox::No, QMessageBox::No},
            {MessageBox::Cancel, QMessageBox::Cancel},
            {MessageBox::Save, QMessageBox::Save},
            {MessageBox::Discard, QMessageBox::Discard},
            {MessageBox::Close, QMessageBox::Close},
        };
        QStringList expected;
        for (const auto& pair : pairs) {
            QMessageBox reference;
            expected << reference.addButton(pair.second)->text();
        }

        QStringList shown;
        QPointer<QMessageBox> box;
        QTimer::singleShot(0, this, [&] {
            box = findShownMessageBox();
            if (!box) {
                return;
            }
            for (auto* button : box->buttons()) {
                shown << button->text();
            }
            for (auto* button : box->buttons()) {
                if (button->text() == expected.at(2)) {
                    button->click();
                    return;
                }
            }
            box->reject();
        });

        const auto answer = MessageBox::question(nullptr,
                                                 QStringLiteral("Title"),
                                                 QStringLiteral("Question"),
                                                 MessageBox::Yes | MessageBox::No | MessageBox::Cancel | MessageBox::Save
                                                     | MessageBox::Discard | MessageBox::Close);
        QVERIFY2(!shown.isEmpty(), "no message box was shown");
        for (const auto& text : expected) {
            QVERIFY2(shown.contains(text), qPrintable(QStringLiteral("missing button \"%1\"").arg(text)));
        }
        QCOMPARE(shown.size(), expected.size());
        QCOMPARE(answer, MessageBox::Cancel);
    }

    void ownButtonsKeepTheirTexts()
    {
        QStringList shown;
        QTimer::singleShot(0, this, [&] {
            auto* box = findShownMessageBox();
            if (!box) {
                return;
            }
            for (auto* button : box->buttons()) {
                shown << button->text();
            }
            box->buttons().first()->click();
        });
        MessageBox::question(nullptr,
                             QStringLiteral("Title"),
                             QStringLiteral("Question"),
                             MessageBox::Overwrite | MessageBox::Merge);
        QCOMPARE(shown.size(), 2);
        QVERIFY(shown.contains(QMessageBox::tr("Overwrite")));
        QVERIFY(shown.contains(QMessageBox::tr("Merge")));
    }

private:
    static QMessageBox* findShownMessageBox()
    {
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (auto* box = qobject_cast<QMessageBox*>(widget); box && box->isVisible()) {
                return box;
            }
        }
        return nullptr;
    }
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    TestQaflMessageBox test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflMessageBox.moc"
