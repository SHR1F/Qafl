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

// Live theme switching must restyle the whole window chrome: the top bar, the list header,
// the sidebar and the item pane. Every check reads the pixels Qt actually painted and compares
// them with the tokens of the theme that is on now, so a widget that kept a cached palette or
// stylesheet from the previous theme fails here.

#include "config-keepassx-tests.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflScreenshotFont.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QRegularExpression>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QToolBar>
#include <QToolButton>

#include <cmath>
#include <memory>

namespace
{
    double luminance(const QColor& c)
    {
        const auto channel = [](double v) {
            v /= 255.0;
            return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(c.red()) + 0.7152 * channel(c.green()) + 0.0722 * channel(c.blue());
    }

    double contrast(const QColor& a, const QColor& b)
    {
        const double la = luminance(a);
        const double lb = luminance(b);
        return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
    }

    // What the user sees: the widget's area of the composed window, parents' backgrounds included.
    QImage grab(QWidget* widget)
    {
        auto* window = widget->window();
        window->repaint();
        QCoreApplication::processEvents();
        const QRect area(widget->mapTo(window, QPoint(0, 0)), widget->size());
        return window->grab(area).toImage().convertToFormat(QImage::Format_RGB32);
    }

    // The colour that covers most of the widget: its painted background.
    QColor dominantColor(const QImage& image)
    {
        QHash<QRgb, int> counts;
        for (int y = 0; y < image.height(); ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                ++counts[line[x] | 0xFF000000u];
            }
        }
        QRgb best = 0;
        int bestCount = -1;
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
            if (it.value() > bestCount) {
                best = it.key();
                bestCount = it.value();
            }
        }
        return QColor::fromRgb(best);
    }

    // The strongest contrast any painted pixel reaches against the background: the core of a glyph.
    double strongestInk(const QImage& image, const QColor& background)
    {
        double best = 1.0;
        for (int y = 0; y < image.height(); ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                best = std::max(best, contrast(QColor::fromRgb(line[x]), background));
            }
        }
        return best;
    }

    bool near(const QColor& a, QRgb expected, int tolerance = 3)
    {
        const QColor e = QColor::fromRgb(expected);
        return std::abs(a.red() - e.red()) <= tolerance && std::abs(a.green() - e.green()) <= tolerance
               && std::abs(a.blue() - e.blue()) <= tolerance;
    }

    QSharedPointer<Database> sampleDatabase()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("test-master-password")));
        db->setKey(key);
        db->metadata()->setName(QStringLiteral("Sherif Passwords"));
        for (const auto& [title, url] : {std::pair{"GitHub", "https://github.com/sessions/verified-device"},
                                         std::pair{"GitLab", "https://gitlab.com"},
                                         std::pair{"Proton", "https://account.proton.me"}}) {
            auto* entry = new Entry();
            entry->setUuid(QUuid::createUuid());
            entry->setTitle(QLatin1String(title));
            entry->setUsername(QStringLiteral("sherif@example.com"));
            entry->setPassword(QStringLiteral("correct horse battery staple"));
            entry->setUrl(QLatin1String(url));
            entry->setGroup(db->rootGroup());
        }
        db->markAsClean();
        return db;
    }
} // namespace

class TestQaflThemeSwitch final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath(QStringLiteral("keepassxc.ini")),
                                     m_configDir.filePath(QStringLiteral("keepassxc-local.ini")));
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::AllItems);
        kpxcApp->bootstrap(QStringLiteral("en_US"));
        kpxcApp->applyTheme();
        QVERIFY(Qafl::isActive());
        QVERIFY(!Qafl::isDark());

        m_window = std::make_unique<MainWindow>();
        m_window->resize(1280, 800);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        m_db = sampleDatabase();
        m_vault = new DatabaseWidget(m_db, tabs);
        tabs->addDatabaseTab(m_vault);
        auto* all = m_vault->findChild<QToolButton*>(QStringLiteral("qaflAllItems"));
        QVERIFY(all);
        all->click();
        QCoreApplication::processEvents();
        m_vault->entryView()->setCurrentIndex(m_vault->entryView()->model()->index(0, 0));
        QCoreApplication::processEvents();
    }

    // Light -> Dark -> Light -> Dark through the theme menu.
    void testRoundTripThroughMenu()
    {
        auto* light = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeLight"));
        auto* dark = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeDark"));
        QVERIFY(light && dark);

        verifyChrome(QStringLiteral("light (start)"));
        for (int round = 1; round <= 2; ++round) {
            dark->trigger();
            QCoreApplication::processEvents();
            QVERIFY(Qafl::isDark());
            verifyChrome(QStringLiteral("dark (round %1)").arg(round));
            light->trigger();
            QCoreApplication::processEvents();
            QVERIFY(!Qafl::isDark());
            verifyChrome(QStringLiteral("light (round %1)").arg(round));
        }
    }

    // "Match Windows": the system switches between light and dark while the app follows it.
    void testMatchWindows()
    {
        auto* automatic = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeAuto"));
        QVERIFY(automatic);
        Qafl::setSystemHighContrastForTesting(false, false);
        automatic->trigger();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::isActive());
        QVERIFY(!Qafl::isDark());
        verifyChrome(QStringLiteral("match windows, light"));

        Qafl::setSystemHighContrastForTesting(false, true);
        QCoreApplication::processEvents();
        QVERIFY(Qafl::isDark());
        verifyChrome(QStringLiteral("match windows, dark"));

        Qafl::setSystemHighContrastForTesting(false, false);
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::isDark());
        verifyChrome(QStringLiteral("match windows, light again"));

        Qafl::setSystemHighContrastForTesting(std::nullopt, std::nullopt);
        Qafl::applyThemeMode(QStringLiteral("light"));
        QCoreApplication::processEvents();
    }

    void cleanupTestCase()
    {
        if (m_db) {
            m_db->markAsClean();
        }
        m_window.release();
    }

private:
    void verifyChrome(const QString& state)
    {
        // Keep the pointer off the chrome, so no control paints its hover fill.
        QTest::mouseMove(m_vault->entryView()->viewport(), m_vault->entryView()->viewport()->rect().center());
        QCoreApplication::processEvents();
        const auto t = Qafl::current();
        const auto where = [&state](const QString& what) { return QStringLiteral("%1, %2").arg(state, what); };

        saveShot(state);

        // 1. Surfaces: each one paints the token of the theme that is on now.
        auto* toolbar = m_window->findChild<QToolBar*>(QStringLiteral("toolBar"));
        QVERIFY(toolbar && toolbar->isVisible());
        const QColor toolbarBg = dominantColor(grab(toolbar));
        QVERIFY2(near(toolbarBg, t.bgWindow),
                 qPrintable(where(QStringLiteral("top bar background %1, expected %2")
                                      .arg(toolbarBg.name(), QColor(t.bgWindow).name()))));

        auto* header = m_vault->findChild<QWidget*>(QStringLiteral("qaflCardSortBar"));
        QVERIFY(header && header->isVisible());
        // The list stands on the window; only the item beside it lies on a sheet.
        const QColor headerBg = dominantColor(grab(header));
        QVERIFY2(near(headerBg, t.bgWindow),
                 qPrintable(where(QStringLiteral("list header background %1, expected %2")
                                      .arg(headerBg.name(), QColor(t.bgWindow).name()))));

        auto* groupView = m_vault->findChild<GroupView*>();
        auto* sidebar = groupView ? groupView->parentWidget() : nullptr;
        QVERIFY(sidebar && sidebar->isVisible());
        const QColor sidebarBg = dominantColor(grab(sidebar));
        const bool sidebarMatches =
            near(sidebarBg, t.bgWindow) || near(sidebarBg, t.bgShell) || near(sidebarBg, t.bgSurface);
        QVERIFY2(sidebarMatches,
                 qPrintable(where(QStringLiteral("sidebar background %1").arg(sidebarBg.name()))));

        auto* preview = m_vault->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"));
        QVERIFY(preview && preview->isVisible());
        const QColor previewBg = dominantColor(grab(preview));
        const bool previewMatches = near(previewBg, t.bgSurface) || near(previewBg, t.bgWindow)
                                    || near(previewBg, t.bgSurfaceAlt) || near(previewBg, t.bgSurface2);
        QVERIFY2(previewMatches, qPrintable(where(QStringLiteral("item pane background %1").arg(previewBg.name()))));

        // 2. Every visible text in the top bar and the list header resolves to a colour that
        //    passes contrast on the surface behind it, and is actually painted that way.
        QList<QWidget*> texts;
        for (auto* host : {static_cast<QWidget*>(toolbar), header}) {
            for (auto* label : host->findChildren<QLabel*>()) {
                if (label->isVisible() && !label->text().trimmed().isEmpty() && label->width() > 4) {
                    texts.append(label);
                }
            }
            for (auto* button : host->findChildren<QAbstractButton*>()) {
                // Buttons inside a line edit (the search clear button) are blank until there is text.
                if (qobject_cast<QLineEdit*>(button->parentWidget())) {
                    continue;
                }
                if (button->isVisible() && button->isEnabled() && button->width() > 4) {
                    texts.append(button);
                }
            }
        }
        QVERIFY2(texts.size() >= 4, qPrintable(where(QStringLiteral("found only %1 texts").arg(texts.size()))));
        for (auto* widget : texts) {
            const QString name = widget->objectName().isEmpty() ? QString::fromLatin1(widget->metaObject()->className())
                                                                : widget->objectName();
            const QImage image = grab(widget);
            const QColor background = dominantColor(image);
            const double ink = strongestInk(image, background);
            // A primary button and the logo (which is the lock button) paint their own fill; everything else
            // sits on its host surface.
            const bool ownFill = widget->property("qaflPrimaryButton").toBool() || name == QLatin1String("qaflLock");
            // The offscreen platform can leave a control marked as hovered; its hover fill is fine.
            if (!ownFill && !widget->underMouse()) {
                const QColor host = widget->parentWidget() == header ? headerBg : toolbarBg;
                QVERIFY2(contrast(background, host) < 1.6,
                         qPrintable(where(QStringLiteral("%1 background %2 stands out from %3")
                                              .arg(name, background.name(), host.name()))));
            }
            // Text needs 4.5:1. An icon-only button needs 3:1 for its graphic (WCAG SC 1.4.11).
            const auto* tool = qobject_cast<QToolButton*>(widget);
            const bool iconOnly = tool && (tool->toolButtonStyle() == Qt::ToolButtonIconOnly || tool->text().isEmpty());
            const double required = iconOnly ? 3.0 : 4.5;
            QVERIFY2(ink >= required,
                     qPrintable(where(QStringLiteral("%1 strongest ink %2:1 on %3")
                                          .arg(name)
                                          .arg(ink, 0, 'f', 2)
                                          .arg(background.name()))));
            const QColor text = widget->palette().color(widget->foregroundRole());
            if (!ownFill && !iconOnly) {
                QVERIFY2(contrast(text, background) >= 4.5,
                         qPrintable(where(QStringLiteral("%1 text colour %2 on %3 is %4:1")
                                              .arg(name, text.name(), background.name())
                                              .arg(contrast(text, background), 0, 'f', 2))));
            }
        }
    }

    // With QAFL_SHOT_DIR set, keep a picture of each state for before/after review.
    void saveShot(const QString& state)
    {
        const auto dir = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (dir.isEmpty()) {
            return;
        }
        QDir().mkpath(dir);
        QString name = state;
        name.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9]+")), QStringLiteral("-"));
        m_window->repaint();
        QCoreApplication::processEvents();
        m_window->grab().save(QDir(dir).filePath(QStringLiteral("theme-switch-%1.png").arg(name)));
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
    QSharedPointer<Database> m_db;
    DatabaseWidget* m_vault = nullptr;
};

int main(int argc, char** argv)
{
    QStandardPaths::setTestModeEnabled(true);
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflThemeSwitch test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflThemeSwitch.moc"
