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

#include "gui/Icons.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QTest>

#include <cmath>

// The Qafl icon theme (DESIGN.md section 6): Lucide icons as a separate theme that inherits the
// upstream one, two stroke widths picked by size, readable icons on selected rows, and the
// two-tone badge.
class TestQaflIcons : public QObject
{
    Q_OBJECT

    static QImage render(const QIcon& icon, int size)
    {
        return icon.pixmap(QSize(size, size)).toImage().convertToFormat(QImage::Format_ARGB32);
    }

    static double luminance(QColor c)
    {
        auto ch = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * ch(c.redF()) + 0.7152 * ch(c.greenF()) + 0.0722 * ch(c.blueF());
    }

    static double contrast(QColor a, QColor b)
    {
        const double la = luminance(a), lb = luminance(b);
        return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
    }

    static bool hasPixelNear(const QImage& img, QColor want)
    {
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                const QColor c = img.pixelColor(x, y);
                if (c.alpha() == 255 && qAbs(c.red() - want.red()) <= 2 && qAbs(c.green() - want.green()) <= 2
                    && qAbs(c.blue() - want.blue()) <= 2) {
                    return true;
                }
            }
        }
        return false;
    }

private slots:
    void initTestCase()
    {
        icons(); // sets up the icon theme like the app does
    }

    void cleanup()
    {
        Qafl::setTheme(false, false);
    }

    void testThemeIsQafl()
    {
        QCOMPARE(QIcon::themeName(), QStringLiteral("qafl"));
    }

    void testEveryQaflIconLoads()
    {
        const QStringList contexts{"actions", "apps", "categories", "status"};
        int count = 0;
        for (const auto& ctx : contexts) {
            const QDir dir(QStringLiteral(":/icons/qafl/scalable/%1").arg(ctx));
            for (const auto& file : dir.entryList({"*.svg"})) {
                const QString name = file.chopped(4);
                QVERIFY2(QFile::exists(QStringLiteral(":/icons/qafl/16x16/%1/%2").arg(ctx, file)), qPrintable(name));
                QVERIFY2(!render(QIcon::fromTheme(name), 16).isNull(), qPrintable(name));
                ++count;
            }
        }
        // Icons shipped by the Qafl theme (docs/design/icon-map.json).
        QCOMPARE(count, 103);
    }

    void testStrokeFolderPickedBySize()
    {
        // 16px uses the 1.75px-stroke folder, larger sizes the 1.5px-stroke one (DESIGN.md section 6).
        const QIcon themed = QIcon::fromTheme("paperclip");
        QCOMPARE(render(themed, 16), render(QIcon(":/icons/qafl/16x16/actions/paperclip.svg"), 16));
        QCOMPARE(render(themed, 24), render(QIcon(":/icons/qafl/scalable/actions/paperclip.svg"), 24));
        QVERIFY(render(themed, 16) != render(QIcon(":/icons/application/scalable/actions/paperclip.svg"), 16));
    }

    void testKeptIconsComeFromUpstream()
    {
        // Brand icons and anything not in the map fall back to the KeePassXC theme.
        for (const QString name : {"bitwarden", "onepassword", "proton", "yubikey-refresh"}) {
            const QString upstream = QStringLiteral(":/icons/application/scalable/actions/%1.svg").arg(name);
            QVERIFY2(QFile::exists(upstream), qPrintable(name));
            QCOMPARE(render(QIcon::fromTheme(name), 16), render(QIcon(upstream), 16));
        }
    }

    void testSelectedRowIconsAreReadable()
    {
        // Selected rows are a soft accent.selected tint, so icons there use text.primary.
        const QColor upstream(Qt::white);
        QCOMPARE(Qafl::IconTheme::selectedIconColor(upstream), upstream); // not a Qafl theme: unchanged
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto t = Qafl::tokens(dark);
            const QColor icon = Qafl::IconTheme::selectedIconColor(upstream);
            QCOMPARE(icon, QColor(t.textPrimary));
            // Meaningful icons need 3:1 (WCAG SC 1.4.11).
            QVERIFY(contrast(icon, QColor(t.accentSelected)) >= 3.0);
        }
    }

    void testDisabledIconColor()
    {
        const QColor upstream(0xB3B9BE);
        QCOMPARE(Qafl::IconTheme::disabledIconColor(upstream), upstream); // not a Qafl theme: unchanged
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto t = Qafl::tokens(dark);
            const QColor icon = Qafl::IconTheme::disabledIconColor(upstream);
            QCOMPARE(icon, QColor(t.iconDisabled));
            // Visible enough to read as "disabled", clearly weaker than an enabled icon.
            const double disabled = contrast(icon, QColor(t.bgWindow));
            QVERIFY2(disabled >= 2.2, qPrintable(QString::number(disabled)));
            QVERIFY(contrast(QColor(t.textPrimary), QColor(t.bgWindow)) > 2 * disabled);
        }
    }

    void testBadgeIsTwoTone()
    {
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto t = Qafl::tokens(dark);
            const QColor base(0xC0, 0x10, 0x20);
            const QImage img = render(icons()->icon("lock-open-alert", true, base), 48);
            QVERIFY(hasPixelNear(img, base));
            QVERIFY(hasPixelNear(img, QColor(t.warningIcon)));
            // Icons without a badge layer stay one color.
            QVERIFY(!hasPixelNear(render(icons()->icon("lock-open", true, base), 48), QColor(t.warningIcon)));
        }
    }
};

QTEST_MAIN(TestQaflIcons)
#include "TestQaflIcons.moc"
