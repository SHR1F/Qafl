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

// The Qafl logo is the drawn artwork in docs/design/qafl-logo, never the letter ق typed in a font.

#include "gui/Icons.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMark.h"

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QTest>

namespace
{
    QImage paintIcon(const QIcon& icon, int logical, qreal dpr)
    {
        const int device = qRound(logical * dpr);
        QImage image(device, device, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        icon.paint(&painter, QRect(0, 0, logical, logical));
        return image;
    }

    // Pixels only: the device pixel ratio is metadata and differs between the two paths.
    QImage flat(QImage image)
    {
        image = image.convertToFormat(QImage::Format_ARGB32);
        image.setDevicePixelRatio(1.0);
        return image;
    }

    QImage renderSvg(const QString& resource, int device)
    {
        return flat(QIcon(resource).pixmap(QSize(device, device), 1.0).toImage());
    }
} // namespace

class TestQaflLogo : public QObject
{
    Q_OBJECT

private slots:
    void bothArtworksAreInResources()
    {
        for (const auto* name : {":/qafl-brand/qafl-app.svg", ":/qafl-brand/qafl-app-small.svg"}) {
            QVERIFY2(QFile::exists(QLatin1String(name)), name);
            QVERIFY(!QIcon(QLatin1String(name)).pixmap(32, 32).isNull());
        }
        // The two versions are different drawings of the same tile.
        QVERIFY(renderSvg(":/qafl-brand/qafl-app.svg", 16) != renderSvg(":/qafl-brand/qafl-app-small.svg", 16));
    }

    void appIconUsesTheSmallVersionUpTo24DevicePixels_data()
    {
        QTest::addColumn<int>("logical");
        QTest::addColumn<qreal>("dpr");
        for (const int logical : {16, 20, 24, 32, 48, 64}) {
            for (const qreal dpr : {1.0, 1.25, 1.5, 2.0}) {
                QTest::addRow("%d@%g", logical, dpr) << logical << dpr;
            }
        }
    }

    void appIconUsesTheSmallVersionUpTo24DevicePixels()
    {
        QFETCH(int, logical);
        QFETCH(qreal, dpr);
        const int device = qRound(logical * dpr);
        const bool small = device <= Qafl::IconTheme::SmallAppIconMaxPx;
        const auto expected =
            renderSvg(small ? QStringLiteral(":/qafl-brand/qafl-app-small.svg") : QStringLiteral(":/qafl-brand/qafl-app.svg"),
                      device);

        const auto viaPixmap = icons()->applicationIcon().pixmap(QSize(logical, logical), dpr).toImage();
        QCOMPARE(viaPixmap.size(), QSize(device, device));
        QCOMPARE(flat(viaPixmap), expected);

        const auto viaPaint = paintIcon(icons()->applicationIcon(), logical, dpr);
        QCOMPARE(flat(viaPaint), expected);
    }

    // The live logo is drawn by code, so both its ends are held against the artwork files.
    void liveMarkMatchesTheArtwork_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<qreal>("bolt");
        QTest::addColumn<int>("side");
        QTest::newRow("open") << QStringLiteral("qafl-app.svg") << Qafl::Mark::Open << 128;
        QTest::newRow("locked") << QStringLiteral("qafl-app-locked.svg") << Qafl::Mark::Locked << 128;
        QTest::newRow("open small") << QStringLiteral("qafl-app-small.svg") << Qafl::Mark::Open << 24;
        QTest::newRow("locked small") << QStringLiteral("qafl-app-locked-small.svg") << Qafl::Mark::Locked << 24;
    }

    void liveMarkMatchesTheArtwork()
    {
        QFETCH(QString, file);
        QFETCH(qreal, bolt);
        QFETCH(int, side);
        const QString path = QDir(QStringLiteral(QAFL_SOURCE_DIR)).filePath(QStringLiteral("docs/design/qafl-logo/") + file);
        QVERIFY2(QFile::exists(path), qPrintable(path));
        const QImage artwork = renderSvg(path, side).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QImage live(side, side, QImage::Format_ARGB32_Premultiplied);
        live.fill(Qt::transparent);
        QPainter painter(&live);
        Qafl::Mark::paint(painter, QRectF(0, 0, side, side), bolt);
        painter.end();
        QCOMPARE(artwork.size(), live.size());
        // Edges may blend a shade differently; a part that moved or changed colour may not.
        int wrong = 0;
        for (int y = 0; y < side; ++y) {
            for (int x = 0; x < side; ++x) {
                const QRgb a = artwork.pixel(x, y);
                const QRgb b = live.pixel(x, y);
                wrong += qAbs(qRed(a) - qRed(b)) > 24 || qAbs(qGreen(a) - qGreen(b)) > 24
                         || qAbs(qBlue(a) - qBlue(b)) > 24 || qAbs(qAlpha(a) - qAlpha(b)) > 24;
            }
        }
        QVERIFY2(wrong * 200 <= side * side, qPrintable(QStringLiteral("%1 of %2 pixels differ").arg(wrong).arg(side * side)));
    }

    // Fails if desktop UI code draws the letter ق as a logo again. Words that contain the letter
    // (search keywords, "قفل" in a title) are fine; a lone ق in a draw or label call is not.
    void noTypedLetterLogoInDesktopUi()
    {
        const QDir base(QStringLiteral(QAFL_SOURCE_DIR));
        // A string or char literal holding only the letter: written as ق, \u0642 or its UTF-8 bytes.
        const QString quote = QStringLiteral("[\"\x27]");
        const QRegularExpression lone(quote + QStringLiteral("(?:\\x{0642}|\\\\u0642|\\\\xD9\\\\x82)") + quote,
                                      QRegularExpression::CaseInsensitiveOption);
        const QRegularExpression qchar(QStringLiteral("QChar\\s*\\(\\s*(?:0x0*642|1602)\\s*\\)"),
                                       QRegularExpression::CaseInsensitiveOption);
        QStringList offenders;
        int scanned = 0;
        QDirIterator it(base.filePath(QStringLiteral("src/gui")),
                        {QStringLiteral("*.cpp"), QStringLiteral("*.h"), QStringLiteral("*.ui"), QStringLiteral("*.qss")},
                        QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const auto path = it.next();
            QFile file(path);
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(path));
            const auto lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
            ++scanned;
            for (int i = 0; i < lines.size(); ++i) {
                if (lone.match(lines.at(i)).hasMatch() || qchar.match(lines.at(i)).hasMatch()) {
                    offenders << QStringLiteral("%1:%2").arg(base.relativeFilePath(path)).arg(i + 1);
                }
            }
        }
        QVERIFY2(scanned > 100, "the scan found too few UI files; is QAFL_SOURCE_DIR right?");
        QVERIFY2(offenders.isEmpty(),
                 qPrintable(QStringLiteral("Use icons()->applicationIcon() for the logo, not a typed letter: ")
                            + offenders.join(QStringLiteral(", "))));
    }
};

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    Q_INIT_RESOURCE(qaflbrand);
    TestQaflLogo test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflLogo.moc"
