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
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QLabel>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextLayout>
#include <QVBoxLayout>

namespace Type = Qafl::Type;
namespace Settings = Qafl::Settings;

class TestQaflType : public QObject
{
    Q_OBJECT

private slots:
    // The display face hangs ع, ج and ي below the line that it reports, and a label would cut them off.
    void arabicHeadingsKeepTheirTails()
    {
        QTemporaryDir directory;
        Config::createConfigFromFile(directory.filePath("settings.ini"), directory.filePath("local.ini"));
        Qafl::setTheme(true, false);
        Application::applyFontSize();
        const auto restore = qScopeGuard([] {
            Qafl::setTheme(false, false);
            Application::applyFontSize();
        });
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        auto* below = new QLabel(QStringLiteral("below"));
        QList<QLabel*> headings;
        for (const auto style : {Type::title, Type::display, Type::detailTitle, Type::pageTitle, Type::sectionHeading}) {
            auto* label = new QLabel(QStringLiteral("Bank"));
            Type::apply(label, style);
            layout->addWidget(label);
            headings.append(label);
        }
        layout->addWidget(below);
        host.show();
        QCoreApplication::processEvents();
        QList<int> latin;
        for (const auto* label : std::as_const(headings)) {
            latin.append(label->height());
            QCOMPARE(label->contentsMargins().bottom(), 0);
        }
        for (auto* label : std::as_const(headings)) {
            label->setText(QStringLiteral("مواضع تحتاج رئيسي ع ج ي"));
        }
        QCoreApplication::processEvents();
        for (int i = 0; i < headings.size(); ++i) {
            const auto* label = headings.at(i);
            const int needed = QFontMetrics(label->font()).tightBoundingRect(label->text()).bottom()
                               - QFontMetrics(label->font()).descent();
            QVERIFY(needed > 0);
            QVERIFY2(label->contentsMargins().bottom() >= needed, qPrintable(QString::number(needed)));
            QTRY_COMPARE(label->height(), latin.at(i) + label->contentsMargins().bottom());
        }
        // Back to Latin letters: the room goes away, so nothing drifts.
        headings.first()->setText(QStringLiteral("Bank"));
        QCoreApplication::processEvents();
        QCOMPARE(headings.first()->contentsMargins().bottom(), 0);
        QTRY_COMPARE(headings.first()->height(), latin.first());

        // The reading face reports enough room for the same letters.
        const auto body = Type::body();
        QVERIFY(QFontMetrics(body).tightBoundingRect(QStringLiteral("رئيسي ع ج")).bottom() <= QFontMetrics(body).descent() + 1);
    }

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

    void fontModes()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Config::createConfigFromFile(directory.filePath("settings.ini"), directory.filePath("local.ini"));
        Qafl::setTheme(false, false);
        Application::applyFontSize();
        const auto classicFont = QApplication::font();
        const auto systemMono = Type::mono();
        auto restore = qScopeGuard([] {
            Qafl::setTheme(false, false);
            Application::applyFontSize();
        });

        const auto latin = QStringLiteral("Qafl UI");
        const auto arabic = QStringLiteral("Qafl Arabic");
        const auto mono = QStringLiteral("Qafl Code");
        const auto display = QStringLiteral("Qafl Display");
        // Nothing saved yet: the Qafl font. A saved "system" choice is kept.
        QCOMPARE(Settings::fontMode(), Settings::FontMode::Qafl);
        Settings::setFontMode(Settings::FontMode::System);
        QCOMPARE(Settings::fontMode(), Settings::FontMode::System);
        Qafl::setTheme(true, false);
        Application::applyFontSize();
#ifdef Q_OS_WIN
        QCOMPARE(QApplication::font().families().first(2),
                 QStringList({QStringLiteral("Segoe UI Variable Text"), QStringLiteral("Segoe UI Variable")}));
#endif
        const auto qaflSystemFont = QApplication::font();
        QCOMPARE(Type::mono(), systemMono);

        QWidget window;
        QLabel secret(&window);
        Type::applyMono(&secret);
        window.show();
        QCOMPARE(secret.font(), systemMono);

        QSignalSpy changes(&Settings::changes(), &Settings::Changes::fontModeChanged);
        QSettings stored(directory.filePath("qafl.ini"), QSettings::IniFormat);
        Settings::setFontMode(Settings::FontMode::Qafl);
        QCOMPARE(stored.value("Appearance/FontMode").toString(), QStringLiteral("qafl"));
        QCOMPARE(changes.count(), 1);
        QCOMPARE(QApplication::font().families().first(2), QStringList({latin, arabic}));
        for (const auto& family : {latin, arabic, mono, display}) {
            QVERIFY2(QFontDatabase::hasFamily(family), qPrintable(family));
            QCOMPARE(QFontInfo(QFont(family)).family(), family);
        }
        QCOMPARE(QFontInfo(Type::body()).family(), latin);
        for (const auto& heading : {Type::title(), Type::display(), Type::detailTitle(), Type::pageTitle()}) {
            QCOMPARE(QFontInfo(heading).family(), display);
            QCOMPARE(heading.weight(), QFont::DemiBold);
        }
        // Every weight is its own file, and a line is as tall as the layouts expect (1.3 em).
        for (const auto weight : {QFont::Normal, QFont::Medium, QFont::DemiBold}) {
            QFont font(latin);
            font.setWeight(weight);
            font.setPixelSize(100);
            QCOMPARE(QFontInfo(font).weight(), int(weight));
            QCOMPARE(QFontMetrics(font).height(), 130);
        }
        QCOMPARE(QFontInfo(Type::mono()).family(), mono);
        QCOMPARE(QFontInfo(secret.font()).family(), mono);
        QCOMPARE(QFontInfo(Type::verificationCode()).family(), mono);
        QCOMPARE(Type::verificationCode().weight(), QFont::DemiBold);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        QCOMPARE(Type::mono().featureValue(QFont::Tag("tnum")), 1u);
        QCOMPARE(Type::mono().featureValue(QFont::Tag("zero")), 1u);
#endif

        // Test the font Qt uses to shape Arabic in a mixed-script UI string.
        QTextLayout mixed(QStringLiteral("Qafl \u0642\u0641\u0644"), Type::body());
        mixed.beginLayout();
        mixed.createLine().setLineWidth(1000);
        mixed.endLayout();
        auto arabicRuns = mixed.glyphRuns(5, 3);
        QVERIFY(!arabicRuns.isEmpty());
        for (const auto& run : arabicRuns) {
            QCOMPARE(run.rawFont().familyName(), arabic);
            QVERIFY(!run.glyphIndexes().contains(0));
        }

        Settings::setFontMode(Settings::FontMode::System);
        QCOMPARE(stored.value("Appearance/FontMode").toString(), QStringLiteral("system"));
        QCOMPARE(changes.count(), 2);
        QCOMPARE(QApplication::font(), qaflSystemFont);
        QCOMPARE(Type::mono(), systemMono);
        QCOMPARE(secret.font(), systemMono);
        Settings::setFontMode(Settings::FontMode::System);
        QCOMPARE(changes.count(), 2);

        Settings::setFontMode(Settings::FontMode::Qafl);
        QCOMPARE(stored.value("Appearance/FontMode").toString(), QStringLiteral("qafl"));
        QCOMPARE(changes.count(), 3);
        QCOMPARE(QFontInfo(secret.font()).family(), mono);
        Qafl::setTheme(false, false);
        Application::applyFontSize();
        QCOMPARE(QApplication::font(), classicFont);
        QCOMPARE(Type::mono(), systemMono);
        QCOMPARE(secret.font(), systemMono);
        QCOMPARE(Settings::fontMode(), Settings::FontMode::Qafl);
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
        QCOMPARE(mono.families().first(2), QStringList({cascadia, consolas}));
        QCOMPARE(QFontInfo(mono).family(), QFontInfo(QFont(preferred)).family());
    }

    void noLocalFontOverrides()
    {
        const QDir stylesRoot(QStringLiteral(QAFL_SOURCE_DIR "/src/gui/styles/qafl"));
        const QDir featureRoot(QStringLiteral(QAFL_SOURCE_DIR "/src/gui/qafl"));
        QVERIFY(stylesRoot.exists());
        QVERIFY(featureRoot.exists());
        const QRegularExpression override(QStringLiteral(
            R"(\b(?:setPointSize\w*|setPixelSize|setBold|setWeight|setFontWeight)\b|\bfont\s*-\s*(?:size|weight)\s*:)"),
            QRegularExpression::CaseInsensitiveOption);
        QStringList violations;
        int scanned = 0;
        for (const auto& root : {stylesRoot, featureRoot}) {
            QDirIterator iter(root.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
            while (iter.hasNext()) {
                const auto path = iter.next();
                if (path == stylesRoot.filePath(QStringLiteral("QaflType.cpp"))) {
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
        }
        QVERIFY(scanned > 0);
        QVERIFY2(violations.isEmpty(), qPrintable(violations.join(QLatin1Char('\n'))));
    }

private:
    static void verifyScale(qreal baseSize)
    {
        const auto family = QApplication::font().family();
        const auto headingFamily = Qafl::isActive() && Settings::fontMode() == Settings::FontMode::Qafl
                                       ? QStringLiteral("Qafl Display")
                                       : family;
        const struct {
            QFont font;
            qreal size;
            QFont::Weight weight;
        } styles[] = {{Type::caption(), qMax(9.0, baseSize - 1), QFont::Normal},
                      {Type::body(), baseSize, QFont::Normal},
                      {Type::bodyStrong(), baseSize, QFont::DemiBold},
                      {Type::bodyMedium(), baseSize, QFont::Medium},
                      {Type::subtitle(), baseSize + 1, QFont::DemiBold},
                      {Type::title(), baseSize + 4, QFont::DemiBold},
                      {Type::display(), baseSize + 10, QFont::DemiBold}};
        for (const auto& style : styles) {
            const bool heading = style.size >= baseSize + 4;
            QCOMPARE(style.font.family(), heading ? headingFamily : family);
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
