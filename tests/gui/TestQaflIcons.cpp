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
#include "keeshare/KeeShare.h"
#include "autotype/AutoType.h"
#include "QaflScreenshotFont.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "gui/DatabaseIcons.h"
#include "gui/IconModels.h"
#include "gui/Icons.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

// The Qafl icon theme (DESIGN.md section 6): Lucide icons as a separate theme that inherits the
// upstream one, two stroke widths picked by size, readable icons on selected rows, and the
// two-tone badge.
class TestQaflIcons : public QObject
{
    Q_OBJECT

    using IconStyle = Qafl::Settings::IconStyle;
    using LetterTiles = Qafl::Settings::LetterTiles;
    using Neutrals = Qafl::Settings::Neutrals;
    QTemporaryDir m_config;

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
        Qafl::Test::applyScreenshotFont();
        QVERIFY(Crypto::init());
        QVERIFY(m_config.isValid());
        Config::createConfigFromFile(m_config.filePath("settings.ini"), m_config.filePath("local.ini"));
        Application::bootstrap("en_US");
        AutoType::createTestInstance();
        KeeShare::init(this); // a DatabaseWidget needs KeeShare (MainWindow normally starts it)
        icons(); // sets up the icon theme like the app does
    }

    void init()
    {
        config()->set(Config::AutoSaveAfterEveryChange, false); // Keep the in-memory vaults from opening Save As.
    }

    void cleanup()
    {
        Qafl::setTheme(false, false);
        Qafl::Settings::setIconStyle(IconStyle::Outline);
        Qafl::Settings::setLetterTiles(LetterTiles::Default);
        Qafl::Settings::setNeutrals(Neutrals::Warm);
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
        // Icons shipped by the Qafl theme (docs/design/icon-map.json + Lucide additions + RTL directional icons).
        QCOMPARE(count, 121);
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

    void testDatabaseIconMap()
    {
        const auto names = Qafl::IconTheme::databaseIconNames();
        QCOMPARE(names.size(), 69);
        QCOMPARE(databaseIcons()->count(), names.size());
        QCOMPARE(names[13], QString("key"));
        Qafl::Settings::setIconStyle(IconStyle::Outline);
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            for (int i = 0; i < names.size(); ++i) {
                QVERIFY2(QFile::exists(QString(":/icons/qafl/database/%1.svg").arg(names[i])), qPrintable(names[i]));
                for (const int size : {16, 22, 24, 32}) {
                    const auto pixmap = Qafl::IconTheme::databaseIcon(i, size);
                    QVERIFY2(!pixmap.isNull(), qPrintable(names[i]));
                    QCOMPARE(pixmap.deviceIndependentSize().toSize(), QSize(size, size));
                    const auto image = pixmap.toImage();
                    bool visible = false;
                    for (int y = 0; y < image.height() && !visible; ++y) {
                        for (int x = 0; x < image.width() && !visible; ++x) {
                            const auto c = image.pixelColor(x, y);
                            if (c.alpha() >= 128) {
                                const QColor expected(Qafl::current().textPrimary);
                                QVERIFY(qAbs(c.red() - expected.red()) <= 2);
                                QVERIFY(qAbs(c.green() - expected.green()) <= 2);
                                QVERIFY(qAbs(c.blue() - expected.blue()) <= 2);
                                visible = true;
                            }
                        }
                    }
                    QVERIFY2(visible, qPrintable(names[i]));
                }
                QCOMPARE(databaseIcons()->icon(i).toImage(),
                         Qafl::IconTheme::databaseIcon(i, databaseIcons()->iconSize(Default)).toImage());
            }
        }
        const auto direction = qApp->layoutDirection();
        const auto restore = qScopeGuard([direction] { qApp->setLayoutDirection(direction); });
        qApp->setLayoutDirection(Qt::LeftToRight);
        const auto key = databaseIcons()->icon(13).toImage();
        QVERIFY(key != databaseIcons()->icon(0).toImage());
        qApp->setLayoutDirection(Qt::RightToLeft);
        QCOMPARE(databaseIcons()->icon(13).toImage(), key);
    }

    void testClassicDatabaseIcons()
    {
        for (const auto size : {Default, Medium, Large}) {
            QList<QImage> upstream;
            Qafl::setTheme(false, false);
            for (int i = 0; i < databaseIcons()->count(); ++i) {
                upstream.append(databaseIcons()->icon(i, size).toImage());
            }
            Qafl::setTheme(true, false);
            Qafl::Settings::setIconStyle(IconStyle::Outline);
            for (int i = 0; i < upstream.size(); ++i) {
                QVERIFY(databaseIcons()->icon(i, size).toImage() != upstream[i]);
            }
            Qafl::Settings::setIconStyle(IconStyle::Classic);
            for (const bool dark : {false, true}) {
                Qafl::setTheme(true, dark);
                for (int i = 0; i < upstream.size(); ++i) {
                    QCOMPARE(databaseIcons()->icon(i, size).toImage(), upstream[i]);
                }
            }
        }
    }

    void testEntryAndGroupIconsAreDisplayOnly()
    {
        Database db;
        auto group = db.rootGroup();
        auto entry = new Entry;
        entry->setGroup(group);
        Qafl::setTheme(true, false);
        Qafl::Settings::setIconStyle(IconStyle::Outline);
        for (int i = 0; i < databaseIcons()->count(); ++i) {
            entry->setIcon(i);
            group->setIcon(i);
            QCOMPARE(Icons::entryIconPixmap(entry).toImage(), databaseIcons()->icon(i).toImage());
            QCOMPARE(Icons::groupIconPixmap(group).toImage(), databaseIcons()->icon(i).toImage());
            QCOMPARE(entry->iconNumber(), i);
            QCOMPARE(group->iconNumber(), i);
        }

        QImage custom(32, 32, QImage::Format_ARGB32);
        custom.fill(QColor(203, 37, 110));
        QBuffer bytes;
        QVERIFY(bytes.open(QIODevice::WriteOnly));
        QVERIFY(custom.save(&bytes, "PNG"));
        const auto uuid = QUuid::createUuid();
        db.metadata()->addCustomIcon(uuid, bytes.data());
        entry->setIcon(uuid);
        group->setIcon(uuid);
        const auto number = entry->iconNumber();
        const auto groupNumber = group->iconNumber();
        Qafl::setTheme(false, false);
        const auto upstream = Icons::entryIconPixmap(entry).toImage();
        QVERIFY(hasPixelNear(upstream, custom.pixelColor(0, 0)));
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            for (const auto mode : {IconStyle::Outline, IconStyle::Classic}) {
                Qafl::Settings::setIconStyle(mode);
                QCOMPARE(Icons::entryIconPixmap(entry).toImage(), upstream);
                QCOMPARE(Icons::groupIconPixmap(group).toImage(), upstream);
                QCOMPARE(entry->iconUuid(), uuid);
                QCOMPARE(group->iconUuid(), uuid);
                QCOMPARE(entry->iconNumber(), number);
                QCOMPARE(group->iconNumber(), groupNumber);
            }
        }
    }

    void testIconStylePersistenceAndPicker()
    {
        QSettings ini(m_config.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/IconStyle");
        QCOMPARE(Qafl::Settings::iconStyle(), IconStyle::Outline);
        Qafl::setTheme(true, false);
        DefaultIconModel picker;
        QSignalSpy changed(&picker, &QAbstractItemModel::dataChanged);
        const auto index = picker.index(13, 0);
        const auto outline = index.data(Qt::DecorationRole).value<QPixmap>().toImage();
        Qafl::setTheme(true, true);
        QCOMPARE(changed.size(), 1);
        QVERIFY(index.data(Qt::DecorationRole).value<QPixmap>().toImage() != outline);
        Qafl::Settings::setIconStyle(IconStyle::Classic);
        QCOMPARE(changed.size(), 2);
        QCOMPARE(ini.value("MainWindow/IconStyle").toString(), QString("classic"));
        Qafl::Settings::setLetterTiles(LetterTiles::Always);
        QCOMPARE(changed.size(), 2);

        // Point Config at a separate directory to cause Qafl::Settings to reopen its INI.
        QTemporaryDir other;
        QVERIFY(other.isValid());
        Config::createConfigFromFile(other.filePath("settings.ini"), other.filePath("local.ini"));
        QCOMPARE(Qafl::Settings::iconStyle(), IconStyle::Outline);
        Config::createConfigFromFile(m_config.filePath("settings.ini"), m_config.filePath("local.ini"));
        QCOMPARE(Qafl::Settings::iconStyle(), IconStyle::Classic);
        Qafl::setTheme(false, false);
        QCOMPARE(index.data(Qt::DecorationRole).value<QPixmap>().toImage(), databaseIcons()->icon(13, Medium).toImage());
    }

    void testLetters_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("letters");
        QTest::newRow("whitespace") << QStringLiteral("  the   bank ") << QStringLiteral("TB");
        QTest::newRow("Unicode whitespace") << QStringLiteral("the\u2003bank") << QStringLiteral("TB");
        QTest::newRow("one letter") << QStringLiteral("x") << QStringLiteral("X");
        QTest::newRow("digits before first letter") << QStringLiteral("123 Main") << QStringLiteral("Ma");
        QTest::newRow("digits only") << QStringLiteral("123 456") << QStringLiteral("14");
        QTest::newRow("punctuation") << QStringLiteral("(Work) Mail") << QStringLiteral("WM");
        QTest::newRow("emoji prefix") << QStringLiteral("🔑 Vault") << QStringLiteral("Va");
        QTest::newRow("emoji only") << QStringLiteral("🔑") << QString{};
        QTest::newRow("empty") << QStringLiteral("  ") << QString{};
        QTest::newRow("Arabic word") << QStringLiteral("قفل") << QStringLiteral("ق");
        QTest::newRow("Arabic first word") << QStringLiteral("شبكة المنزل") << QStringLiteral("ش");
        QTest::newRow("Latin first") << QStringLiteral("Gmail حساب") << QStringLiteral("Gm");
        QTest::newRow("Arabic first") << QStringLiteral("حساب Gmail") << QStringLiteral("ح");
        QTest::newRow("skip intervening Arabic word") << QStringLiteral("Gmail حساب Drive") << QStringLiteral("GD");
        QTest::newRow("skip a word starting with Arabic") << QStringLiteral("Gmail حInbox") << QStringLiteral("Gm");
        QTest::newRow("mixed scripts in one word") << QStringLiteral("Aحb") << QStringLiteral("Ab");
        // Arabic definite article "ال" is skipped at the start of a word when a letter follows.
        QTest::newRow("Arabic article first word") << QStringLiteral("البنك الأهلي") << QStringLiteral("ب");
        QTest::newRow("Arabic article word") << QStringLiteral("البنك") << QStringLiteral("ب");
        QTest::newRow("Arabic article with diacritic") << QStringLiteral("الْبنك") << QStringLiteral("ب");
        QTest::newRow("Arabic article mixed") << QStringLiteral("حساب البريد") << QStringLiteral("ح");
        QTest::newRow("Arabic bare article") << QStringLiteral("ال") << QStringLiteral("ا");
        QTest::newRow("Arabic alef without article") << QStringLiteral("أمل") << QStringLiteral("أ");
        QTest::newRow("GitHub") << QStringLiteral("GitHub") << QStringLiteral("Gi");
        QTest::newRow("Cedar Health") << QStringLiteral("Cedar Health") << QStringLiteral("CH");
        QTest::newRow("supplementary letter") << QStringLiteral("𝐀bc") << QStringLiteral("𝐀b");
        QTest::newRow("supplementary case") << QStringLiteral("𐐨𐐁") << QStringLiteral("𐐀𐐩");
    }

    void testLetters()
    {
        QFETCH(QString, title);
        QFETCH(QString, letters);
        QCOMPARE(Qafl::IconTheme::letters(title), letters);
    }

    void testLetterTileHue()
    {
        using Qafl::IconTheme::letterTileHue;
        QCOMPARE(letterTileHue(u"GitHub"), 2);
        QCOMPARE(letterTileHue(u"  GROVE  "), 0);
        QCOMPARE(letterTileHue(u"123 Main"), 4);
        QCOMPARE(letterTileHue(u"Daisy"), 1);
        QCOMPARE(letterTileHue(u"🔑 Vault"), 7);
        QCOMPARE(letterTileHue(u"  GITHUB "), letterTileHue(u"github"));
    }

    void testLetterTileRendering()
    {
        using namespace Qafl::IconTheme;
        const auto direction = qApp->layoutDirection();
        const auto restoreDirection = qScopeGuard([direction] { qApp->setLayoutDirection(direction); });
        const auto text = letters(u"بنك مصر");
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto colors = Qafl::current().letterTiles;
            for (const auto& color : colors) {
                QVERIFY(contrast(QColor(color.foreground), QColor(color.background)) >= 4.5);
            }
            for (const int size : {16, 24, 36}) {
                for (const qreal scale : {1.0, 1.25, 1.5, 2.0}) {
                    qApp->setLayoutDirection(Qt::LeftToRight);
                    const auto tile = letterTile(text, 0, size, scale);
                    const int side = qRound(size * scale);
                    QCOMPARE(tile.size(), QSize(side, side));
                    QCOMPARE(tile.devicePixelRatio(), scale);
                    QCOMPARE(tile.cacheKey(), letterTile(text, 0, size, scale).cacheKey());
                    const auto img = tile.toImage();
                    QCOMPARE(img.pixelColor(0, 0).alpha(), 0);
                    QCOMPARE(img.pixelColor(side / 2, side / 6), QColor(colors[0].background));
                    clearLetterTiles();
                    qApp->setLayoutDirection(Qt::RightToLeft);
                    QCOMPARE(letterTile(text, 0, size, scale).toImage(), img);
                }
            }
        }
        const auto dark = letterTile(text, 0, 24, 1);
        Qafl::setTheme(true, false);
        const auto light = letterTile(text, 0, 24, 1);
        QVERIFY(light.toImage() != dark.toImage());
        Qafl::setTheme(true, true);
        QVERIFY(letterTile(text, 0, 24, 1).cacheKey() != dark.cacheKey());
    }

    void testIdentityTilePalettes()
    {
        using namespace Qafl::IconTheme;
        using Qafl::Settings::setNeutrals;
        const Qafl::LetterTileColors expected[][8] = {
            {{0xCBE6EE, 0x0F5566}, {0xD8E8F9, 0x194D7F}, {0xE0E5FB, 0x393E88}, {0xEEE5FA, 0x5B3A8A},
             {0xF8E3EF, 0x822F63}, {0xFADCD8, 0x8A2E28}, {0xFCDFC6, 0x7A3D0C}, {0xDCEFD6, 0x2F5A26}},
            {{0x1D4A5A, 0xB9E6F5}, {0x1F3B55, 0xB2D9FD}, {0x2B3153, 0xC6CEFF}, {0x382D52, 0xDCC8FF},
             {0x492D41, 0xF4BCD9}, {0x4A2A2A, 0xF6B8B2}, {0x493521, 0xF5D0A3}, {0x2F4526, 0xC9E6BD}},
            {{0x1D4A5A, 0xB9E6F5}, {0x22384C, 0xB2D9FD}, {0x2B3153, 0xC6CEFF}, {0x3C2C4B, 0xE2C4F7},
             {0x492D41, 0xF4BCD9}, {0x4B302F, 0xF5C1BE}, {0x493521, 0xF5D0A3}, {0x303E29, 0xC9E6BD}},
        };
        for (const auto neutrals : {Neutrals::Warm, Neutrals::Cool}) {
            setNeutrals(neutrals);
            for (const bool dark : {false, true}) {
                Qafl::setTheme(true, dark);
                const auto t = Qafl::current();
                const auto& expectedTiles = expected[dark ? (neutrals == Neutrals::Warm ? 1 : 2) : 0];
                for (int hue = 0; hue < int(t.letterTiles.size()); ++hue) {
                    auto [bg, fg] = expectedTiles[hue];
                    if (!dark && neutrals == Neutrals::Warm && hue == 5) {
                        bg = 0xFADAD6;
                    }
                    QCOMPARE(t.letterTiles[hue].background, bg);
                    QCOMPARE(t.letterTiles[hue].foreground, fg);
                    const auto image = letterTile("Gi", hue, 100, 1).toImage();
                    QCOMPARE(image.pixelColor(50, 10), QColor(bg));
                    QVERIFY(hasPixelNear(image, QColor(fg)));
                    // Rounded corner: transparent at the outer corner, solid tile color inside the radius.
                    QCOMPARE(image.pixelColor(2, 2).alpha(), 0);
                    QCOMPARE(image.pixelColor(12, 12), QColor(bg));
                    const auto listTile = letterTile("Gi", hue, ListRowTileSize, 1).toImage();
                    QCOMPARE(listTile.size(), QSize(32, 32));
                    QCOMPARE(listTile.pixelColor(0, 0).alpha(), 0);
                    QCOMPARE(listTile.pixelColor(16, 4), QColor(bg));
                    const auto detailTile = letterTile("Gi", hue, DetailTileSize, 1).toImage();
                    QCOMPARE(detailTile.size(), QSize(60, 60));
                    QCOMPARE(detailTile.pixelColor(1, 1).alpha(), 0);
                    QCOMPARE(detailTile.pixelColor(30, 8), QColor(bg));
                }
            }
        }
    }

    void testLetterTileEligibility()
    {
        using namespace Qafl::IconTheme;
        using Qafl::Settings::setLetterTiles;
        Database db;
        auto group = db.rootGroup();
        auto entry = new Entry;
        entry->setGroup(group);
        entry->setTitle("GitHub");
        entry->setUrl("https://qafl-icon-fixture.test/");
        group->setIcon(0);
        const auto shown = [entry] { return entryIconPixmap(entry, Default, nullptr, ColumnTileSize).toImage(); };
        const auto normal = [entry] { return Icons::entryIconPixmap(entry).toImage(); };
        Qafl::setTheme(true, false);
        setLetterTiles(LetterTiles::Default);
        QVERIFY(shown() != normal());
        QCOMPARE(entry->iconNumber(), 0);
        QVERIFY(entry->iconUuid().isNull());
        QCOMPARE(Icons::groupIconPixmap(group).toImage(), databaseIcons()->icon(0).toImage());

        entry->setIcon(5);
        QCOMPARE(shown(), normal());
        setLetterTiles(LetterTiles::Always);
        QVERIFY(shown() != normal());
        QCOMPARE(entry->iconNumber(), 5);
        setLetterTiles(LetterTiles::Never);
        QCOMPARE(shown(), normal());
        entry->setIcon(0);
        QCOMPARE(shown(), normal());

        setLetterTiles(LetterTiles::Always);
        entry->setTitle(QStringLiteral("🔑"));
        QCOMPARE(shown(), normal());
        entry->setIcon(5);
        QCOMPARE(shown(), databaseIcons()->icon(0).toImage());
        QCOMPARE(entry->iconNumber(), 5);
        entry->setTitle("GitHub");
        Qafl::setTheme(false, false);
        QCOMPARE(shown(), normal());

        Qafl::setTheme(true, false);
        QImage custom(32, 32, QImage::Format_ARGB32);
        custom.fill(QColor(203, 37, 110));
        const auto uuid = QUuid::createUuid();
        db.metadata()->addCustomIcon(uuid, Icons::saveToBytes(custom));
        entry->setIcon(uuid);
        const auto number = entry->iconNumber();
        for (const auto mode : {LetterTiles::Default, LetterTiles::Always, LetterTiles::Never}) {
            setLetterTiles(mode);
            QVERIFY(hasPixelNear(shown(), custom.pixelColor(0, 0)));
            QVERIFY(shown() != normal());
            QCOMPARE(entry->iconUuid(), uuid);
            QCOMPARE(entry->iconNumber(), number);
        }
    }

    void testLetterTileContactSheet()
    {
        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (directory.isEmpty()) {
            return;
        }
        QVERIFY(QDir().mkpath(directory));

        const QStringList hues{"Teal", "Blue", "Indigo", "Violet", "Pink", "Red", "Orange", "Green"};
        const QStringList samples{"Gr", "Da", "Gi", "Ha", "1M", "Bl", "Cl", "Va"};
        constexpr int panel = 160;
        constexpr int heading = 64;
        constexpr int rowHeight = 39;
        QImage sheet(2 * panel, heading + hues.size() * rowHeight + 12, QImage::Format_RGB32);
        QPainter painter(&sheet);
        painter.setFont(QApplication::font());
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto tokens = Qafl::current();
            const int x = dark ? panel : 0;
            painter.fillRect(x, 0, panel, sheet.height(), QColor(tokens.bgWindow));
            painter.setPen(QColor(tokens.textPrimary));
            painter.drawText(QRect(x, 0, panel, 40), Qt::AlignCenter, dark ? "Dark" : "Light");
            painter.drawText(QRect(x + 72, 38, 40, 20), Qt::AlignCenter, "16 px");
            painter.drawText(QRect(x + 112, 38, 40, 20), Qt::AlignCenter, "24 px");
            for (int i = 0; i < hues.size(); ++i) {
                const auto y = heading + i * rowHeight;
                painter.drawText(QRect(x + 16, y, 56, rowHeight), Qt::AlignVCenter, hues[i]);
                painter.drawPixmap(x + 84, y + 11, Qafl::IconTheme::letterTile(samples[i], i, 16, 1));
                painter.drawPixmap(x + 120, y + 7, Qafl::IconTheme::letterTile(samples[i], i, 24, 1));
            }
        }
        painter.end();
        const auto path = QDir(directory).filePath("tiles-sheet.png");
        QVERIFY2(sheet.save(path), qPrintable(path));
    }

    void testDatabaseIconContactSheet()
    {
        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (directory.isEmpty()) {
            return;
        }
        QVERIFY(QDir().mkpath(directory));

        const auto names = Qafl::IconTheme::databaseIconNames();
        constexpr int columns = 6;
        constexpr int cellWidth = 116;
        constexpr int cellHeight = 57;
        constexpr int heading = 36;
        const int rows = (names.size() + columns - 1) / columns;
        const int panel = columns * cellWidth;
        QImage sheet(2 * panel, heading + rows * cellHeight, QImage::Format_RGB32);
        QPainter painter(&sheet);
        Qafl::Settings::setIconStyle(IconStyle::Outline);
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto tokens = Qafl::current();
            const int start = dark ? panel : 0;
            painter.fillRect(start, 0, panel, sheet.height(), QColor(tokens.bgWindow));
            painter.setPen(QColor(tokens.textPrimary));
            painter.drawText(QRect(start, 0, panel, heading),
                             Qt::AlignCenter,
                             dark ? "Dark   /   16 px and 24 px" : "Light   /   16 px and 24 px");
            QFont labelFont = painter.font();
            labelFont.setPixelSize(10);
            painter.save();
            painter.setFont(labelFont);
            for (int i = 0; i < names.size(); ++i) {
                const int x = start + (i % columns) * cellWidth;
                const int y = heading + (i / columns) * cellHeight;
                painter.drawPixmap(x + 34, y + 10, Qafl::IconTheme::databaseIcon(i, 16));
                painter.drawPixmap(x + 57, y + 6, Qafl::IconTheme::databaseIcon(i, 24));
                painter.drawText(QRect(x, y + 31, cellWidth, 18),
                                 Qt::AlignCenter,
                                 QString("%1 %2").arg(i, 2, 10, QLatin1Char('0')).arg(names[i]));
            }
            painter.restore();
        }
        painter.end();
        const auto path = QDir(directory).filePath("icons-sheet.png");
        QVERIFY2(sheet.save(path), qPrintable(path));
    }

    void testCustomIconSharpDisplayAtListAndDetailSizes()
    {
        Qafl::setTheme(true, false);
        Database db;
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(QStringLiteral("SharpLogo"));
        entry->setGroup(db.rootGroup());

        QImage logo(128, 128, QImage::Format_ARGB32);
        logo.fill(QColor(11, 127, 99));
        QPainter logoPainter(&logo);
        logoPainter.fillRect(32, 32, 64, 64, QColor(245, 240, 230));
        logoPainter.end();
        const QUuid uuid = QUuid::createUuid();
        db.metadata()->addCustomIcon(uuid, Icons::saveToBytes(logo));
        entry->setIcon(uuid);

        const qreal dpr = qGuiApp->devicePixelRatio();
        const QPixmap listPixmap =
            Qafl::IconTheme::entryIconPixmap(entry, Default, nullptr, Qafl::IconTheme::ListRowTileSize);
        QVERIFY(!listPixmap.isNull());
        QCOMPARE(listPixmap.deviceIndependentSize().toSize(),
                 QSize(Qafl::IconTheme::ListRowTileSize, Qafl::IconTheme::ListRowTileSize));
        QCOMPARE(listPixmap.size(),
                 QSize(qRound(Qafl::IconTheme::ListRowTileSize * dpr),
                       qRound(Qafl::IconTheme::ListRowTileSize * dpr)));

        const QPixmap detailPixmap =
            Qafl::IconTheme::entryIconPixmap(entry, Large, nullptr, Qafl::IconTheme::DetailTileSize);
        QVERIFY(!detailPixmap.isNull());
        QCOMPARE(detailPixmap.deviceIndependentSize().toSize(),
                 QSize(Qafl::IconTheme::DetailTileSize, Qafl::IconTheme::DetailTileSize));
        QCOMPARE(detailPixmap.size(),
                 QSize(qRound(Qafl::IconTheme::DetailTileSize * dpr),
                       qRound(Qafl::IconTheme::DetailTileSize * dpr)));

        QLabel previewLabel;
        previewLabel.setFixedSize(Qafl::IconTheme::DetailTileSize, Qafl::IconTheme::DetailTileSize);
        previewLabel.resize(Qafl::IconTheme::DetailTileSize, Qafl::IconTheme::DetailTileSize);
        Qafl::Layout::setEntryPreviewIcon(&previewLabel, entry);
        const QImage previewImage = previewLabel.pixmap().toImage();
        QCOMPARE(previewLabel.pixmap().deviceIndependentSize().toSize(),
                 QSize(Qafl::IconTheme::DetailTileSize, Qafl::IconTheme::DetailTileSize));
        // Rounded clip leaves outer corner transparent while interior preserves crisp logo color.
        QCOMPARE(previewImage.pixelColor(0, 0).alpha(), 0);
        QVERIFY(hasPixelNear(previewImage, QColor(245, 240, 230)));
        QVERIFY(hasPixelNear(previewImage, QColor(11, 127, 99)));
    }

    void testLuminancePlatesInDarkMode()
    {
        Qafl::setTheme(true, true);
        const auto tokens = Qafl::current();
        Database db;

        auto makeMark = [](QColor fill) {
            QImage img(64, 64, QImage::Format_ARGB32);
            img.fill(Qt::transparent);
            QPainter p(&img);
            p.fillRect(16, 16, 32, 32, fill);
            return Icons::saveToBytes(img);
        };

        auto* darkMark = new Entry;
        darkMark->setUuid(QUuid::createUuid());
        darkMark->setTitle(QStringLiteral("DarkMark"));
        darkMark->setGroup(db.rootGroup());
        const QUuid darkUuid = QUuid::createUuid();
        db.metadata()->addCustomIcon(darkUuid, makeMark(QColor(18, 20, 22)));
        darkMark->setIcon(darkUuid);

        auto* lightMark = new Entry;
        lightMark->setUuid(QUuid::createUuid());
        lightMark->setTitle(QStringLiteral("LightMark"));
        lightMark->setGroup(db.rootGroup());
        const QUuid lightUuid = QUuid::createUuid();
        db.metadata()->addCustomIcon(lightUuid, makeMark(QColor(235, 245, 250)));
        lightMark->setIcon(lightUuid);

        const QImage darkRendered = Qafl::IconTheme::entryIconPixmap(darkMark, Large, nullptr, 64).toImage();
        const QImage lightRendered = Qafl::IconTheme::entryIconPixmap(lightMark, Large, nullptr, 64).toImage();
        QVERIFY(hasPixelNear(darkRendered, QColor(tokens.logoPlate)));
        QVERIFY(hasPixelNear(lightRendered, QColor(tokens.bgElevated)));
    }

    void testFullColorBrandGallery()
    {
        struct Sample {
            const char* name;
            const char* url;
        };
        const Sample samples[] = {
            {"GitHub", "https://github.com"},
            {"Telegram", "https://telegram.org"},
            {"Google", "https://google.com"},
            {"Facebook", "https://facebook.com"},
            {"Instagram", "https://instagram.com"},
            {"Claude", "https://claude.ai"},
            {"Discord", "https://discord.com"},
            {"Spotify", "https://spotify.com"},
            {"WhatsApp", "https://whatsapp.com"},
            {"Netflix", "https://netflix.com"},
            {"YouTube", "https://youtube.com"},
            {"Apple", "https://apple.com"},
            {"Reddit", "https://reddit.com"},
            {"X", "https://x.com"},
            {"OpenRouter", "https://openrouter.ai"},
            {"Payoneer", "https://payoneer.com"},
        };

        Database db;
        QList<Entry*> entries;
        for (const auto& s : samples) {
            auto* e = new Entry;
            e->setUuid(QUuid::createUuid());
            e->setTitle(QString::fromLatin1(s.name));
            e->setUrl(QString::fromLatin1(s.url));
            e->setGroup(db.rootGroup());
            entries.append(e);
        }

        const auto shotDir = qEnvironmentVariable("QAFL_SHOT_DIR");
        const int cols = 4;
        const int rows = (entries.size() + cols - 1) / cols;
        const int cellW = 160;
        const int cellH = 56;
        const int pad = 16;

        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto tokens = Qafl::current();
            QImage sheet(cols * cellW + pad * 2, rows * cellH + pad * 2, QImage::Format_ARGB32);
            sheet.fill(QColor(tokens.bgWindow));
            QPainter p(&sheet);
            p.setRenderHint(QPainter::Antialiasing);
            QFont font = qApp->font();
            font.setPointSize(10);
            font.setWeight(QFont::Medium);
            p.setFont(font);

            for (int i = 0; i < entries.size(); ++i) {
                const QPixmap tile = Qafl::IconTheme::entryIconPixmap(
                    entries[i], Default, nullptr, Qafl::IconTheme::ListRowTileSize);
                QVERIFY(!tile.isNull());
                const int col = i % cols;
                const int row = i / cols;
                const int x = pad + col * cellW;
                const int y = pad + row * cellH;
                p.drawPixmap(x, y + (cellH - Qafl::IconTheme::ListRowTileSize) / 2, tile);
                p.setPen(QColor(tokens.textPrimary));
                p.drawText(QRect(x + 48, y, cellW - 52, cellH), Qt::AlignVCenter | Qt::AlignLeft, entries[i]->title());
            }
            p.end();

            if (!shotDir.isEmpty()) {
                QVERIFY(QDir().mkpath(shotDir));
                QVERIFY(sheet.save(QDir(shotDir).filePath(
                    dark ? QStringLiteral("brand-gallery-dark.png") : QStringLiteral("brand-gallery-light.png"))));
            }
        }
    }
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    TestQaflIcons test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}
#include "TestQaflIcons.moc"
