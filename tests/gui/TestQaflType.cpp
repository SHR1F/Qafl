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

#include "core/Config.h"
#include "gui/Application.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QLabel>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

namespace Type = Qafl::Type;

class TestQaflType : public QObject
{
    Q_OBJECT

private slots:
    void systemScale()
    {
        const auto originalFont = QApplication::font();
        auto restore = qScopeGuard([originalFont] { QApplication::setFont(originalFont); });
        auto base = originalFont;
        for (const auto size : {8.0, 10.0, 13.5}) {
            base.setPointSizeF(size);
            QApplication::setFont(base);
            verifyScale(size);
        }
    }

    void fontSizeSetting()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Config::createConfigFromFile(directory.filePath("settings.ini"), directory.filePath("local.ini"));
        Qafl::setTheme(true, false);
        auto restore = qScopeGuard([] { Qafl::setTheme(false, false); });

        QWidget window;
        window.setLayoutDirection(Qt::RightToLeft);
        QLabel heading(&window);
        QLabel secret(&window);
        Type::apply(&heading, Type::display);
        Type::applyMono(&secret);
        window.show();

        config()->set(Config::GUI_FontSizeOffset, 0);
        Application::applyFontSize();
        const auto baseSize = QApplication::font().pointSizeF();
        verifyScale(baseSize);
        QCOMPARE(heading.font().pointSizeF(), baseSize + 10);
        QCOMPARE(secret.font().pointSizeF(), baseSize);

        config()->set(Config::GUI_FontSizeOffset, 4);
        Application::applyFontSize();
        QCOMPARE(QApplication::font().pointSizeF(), baseSize + 4);
        verifyScale(baseSize + 4);
        QCOMPARE(heading.font().pointSizeF(), baseSize + 14);
        QCOMPARE(heading.font().weight(), QFont::DemiBold);
        QCOMPARE(secret.font().pointSizeF(), baseSize + 4);
        QCOMPARE(secret.layoutDirection(), Qt::LeftToRight);
        QCOMPARE(window.layoutDirection(), Qt::RightToLeft);
        secret.setFont(QApplication::font());
        QCOMPARE(secret.font(), Type::mono());
    }

    void monoFamily()
    {
        const auto mono = Type::mono();
        QVERIFY(mono.fixedPitch());
        QVERIFY(QFontInfo(mono).fixedPitch());
        const auto cascadia = QStringLiteral("Cascadia Mono");
        const auto consolas = QStringLiteral("Consolas");
        const auto preferred = QFontDatabase::hasFamily(cascadia) ? cascadia
            : QFontDatabase::hasFamily(consolas) ? consolas
                                                : QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
        QCOMPARE(mono.family(), preferred);
    }

    void noLocalFontOverrides()
    {
        const QDir root(QStringLiteral(QAFL_SOURCE_DIR "/src/gui/styles/qafl"));
        QVERIFY(root.exists());
        const QRegularExpression override(QStringLiteral(
            R"(\b(?:setPointSize\w*|setPixelSize|setBold|setWeight|setFontWeight)\b|\bfont\s*-\s*(?:size|weight)\s*:)"),
            QRegularExpression::CaseInsensitiveOption);
        QDirIterator iter(root.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
        QStringList violations;
        int scanned = 0;
        while (iter.hasNext()) {
            const auto path = iter.next();
            if (path == root.filePath(QStringLiteral("QaflType.cpp"))) {
                continue;
            }
            QFile file(path);
            QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text), qPrintable(path));
            const auto source = QString::fromUtf8(file.readAll());
            auto matches = override.globalMatch(source);
            while (matches.hasNext()) {
                const auto match = matches.next();
                const auto line = source.first(match.capturedStart()).count(QLatin1Char('\n')) + 1;
                violations.append(QStringLiteral("%1:%2").arg(root.relativeFilePath(path)).arg(line));
            }
            ++scanned;
        }
        QVERIFY(scanned > 0);
        QVERIFY2(violations.isEmpty(), qPrintable(violations.join(QLatin1Char('\n'))));
    }

private:
    static void verifyScale(qreal baseSize)
    {
        const auto family = QApplication::font().family();
        const struct {
            QFont font;
            qreal size;
            QFont::Weight weight;
        } styles[] = {{Type::caption(), qMax(9.0, baseSize - 1), QFont::Normal},
                      {Type::body(), baseSize, QFont::Normal},
                      {Type::bodyStrong(), baseSize, QFont::DemiBold},
                      {Type::subtitle(), baseSize + 1, QFont::DemiBold},
                      {Type::title(), baseSize + 4, QFont::DemiBold},
                      {Type::display(), baseSize + 10, QFont::DemiBold}};
        for (const auto& style : styles) {
            QCOMPARE(style.font.family(), family);
            QCOMPARE(style.font.pointSizeF(), style.size);
            QCOMPARE(style.font.weight(), style.weight);
        }
        QCOMPARE(Type::mono().pointSizeF(), baseSize);
        QCOMPARE(Type::mono().weight(), QFont::Normal);
    }
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    TestQaflType test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflType.moc"
