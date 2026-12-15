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

#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/KMessageWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflScreenshotFont.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFrame>
#include <QImage>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>

#include <memory>

namespace
{
    double sampleBackgroundLuma(QWidget* widget)
    {
        if (!widget || !widget->isVisible() || widget->width() < 8 || widget->height() < 8) {
            return -1.0;
        }
        widget->repaint();
        QCoreApplication::processEvents();
        const QImage img = widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
        if (img.isNull() || img.width() < 8 || img.height() < 8) {
            return -1.0;
        }
        // Sample corners/edges away from centered text so background surface luminance dominates.
        const int w = img.width();
        const int h = img.height();
        const QList<QPoint> points{
            {3, 3},
            {w - 4, 3},
            {3, h - 4},
            {w - 4, h - 4},
            {w / 2, 3},
            {w / 2, h - 4},
        };
        double sum = 0.0;
        for (const auto& pt : points) {
            const QColor c = img.pixelColor(pt);
            sum += 0.2126 * c.red() + 0.7152 * c.green() + 0.0722 * c.blue();
        }
        return sum / points.size();
    }

    QSharedPointer<Database> buildSampleDatabase()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("test-master-password")));
        db->setKey(key);
        db->metadata()->setName(QStringLiteral("LiveThemeVault"));

        auto* group = db->rootGroup();
        auto* first = new Entry();
        first->setUuid(QUuid::createUuid());
        first->setTitle(QStringLiteral("GitHub"));
        first->setUsername(QStringLiteral("alice@example.com"));
        first->setPassword(QStringLiteral("weakpass"));
        first->setUrl(QStringLiteral("https://github.com"));
        first->setNotes(QStringLiteral("Sample notes"));
        first->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        first->setGroup(group);

        auto* second = new Entry();
        second->setUuid(QUuid::createUuid());
        second->setTitle(QStringLiteral("GitLab"));
        second->setUsername(QStringLiteral("alice@example.com"));
        second->setPassword(QStringLiteral("weakpass"));
        second->setUrl(QStringLiteral("https://gitlab.com"));
        second->setGroup(group);

        db->markAsClean();
        return db;
    }
} // namespace

class TestQaflLiveTheme final : public QObject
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
    }

    void testMixedPanesPixelVerification()
    {
        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        auto db = buildSampleDatabase();
        auto* vault = new DatabaseWidget(db, tabs);
        tabs->addDatabaseTab(vault);
        QVERIFY(vault);

        auto* allBtn = vault->findChild<QToolButton*>(QStringLiteral("qaflAllItems"));
        auto* homeBtn = vault->findChild<QToolButton*>(QStringLiteral("qaflHome"));
        auto* safetyBtn = vault->findChild<QToolButton*>(QStringLiteral("qaflSafetyCheck"));
        QVERIFY(allBtn && homeBtn && safetyBtn);

        allBtn->click();
        QCoreApplication::processEvents();
        auto* entryView = vault->entryView();
        auto* preview = vault->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"));
        auto* groupView = vault->findChild<GroupView*>();
        auto* sidebar = groupView ? groupView->parentWidget() : nullptr;
        QVERIFY(entryView && preview && sidebar);
        preview->show();
        entryView->setCurrentIndex(entryView->model()->index(0, 0));
        QCoreApplication::processEvents();

        // Mount a real KMessageWidget banner inside the window to verify live banner refresh.
        KMessageWidget banner(QStringLiteral("Live theme banner check"), m_window.get());
        banner.setMessageType(KMessageWidget::Warning);
        banner.setGeometry(20, 60, 420, 44);
        banner.show();
        QCoreApplication::processEvents();
        auto* bannerContent = banner.findChild<QFrame*>();
        QVERIFY(bannerContent);

        for (const auto* name :
             {"qaflThemeLight", "qaflThemeDark", "qaflThemeAuto", "qaflThemeCycle", "qaflThemeSwitcher"}) {
            QVERIFY2(!m_window->findChild<QWidget*>(QLatin1String(name)), name);
        }
        auto* themeLight = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeLight"));
        auto* themeDark = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeDark"));
        auto* themeAuto = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeAuto"));
        QVERIFY(themeLight && themeDark && themeAuto);
        QVERIFY(themeLight->isChecked());

        const auto assertLuma = [](QWidget* widget, bool expectDark, const char* label) {
            const double luma = sampleBackgroundLuma(widget);
            QVERIFY2(luma >= 0.0, qPrintable(QStringLiteral("Invalid grab for %1").arg(QLatin1String(label))));
            if (expectDark) {
                QVERIFY2(luma < 85.0,
                         qPrintable(QStringLiteral("%1 expected dark (<85), got luma=%2 palBase=%3 palWin=%4")
                                        .arg(QLatin1String(label))
                                        .arg(luma)
                                        .arg(widget->palette().color(QPalette::Base).name(),
                                             widget->palette().color(QPalette::Window).name())));
            } else {
                QVERIFY2(luma > 180.0,
                         qPrintable(QStringLiteral("%1 expected light (>180), got luma=%2 palBase=%3 palWin=%4")
                                        .arg(QLatin1String(label))
                                        .arg(luma)
                                        .arg(widget->palette().color(QPalette::Base).name(),
                                             widget->palette().color(QPalette::Window).name())));
            }
        };

        // 1. Light baseline on All items + Preview + Sidebar + Banner.
        assertLuma(entryView->viewport(), false, "EntryList Light");
        assertLuma(preview, false, "PreviewCard Light");
        assertLuma(sidebar, false, "Sidebar Light");
        assertLuma(bannerContent, false, "Banner Light");

        // 2. Click 1-click Dark button in top bar -> every mounted pane turns dark immediately.
        QSignalSpy dbIconSpy(&Qafl::Settings::changes(), &Qafl::Settings::Changes::databaseIconsChanged);
        QSignalSpy tileSpy(&Qafl::Settings::changes(), &Qafl::Settings::Changes::letterTilesChanged);
        QSignalSpy themeSpy(&Qafl::Settings::changes(), &Qafl::Settings::Changes::themeChanged);
        themeDark->trigger();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::isActive());
        QVERIFY(Qafl::isDark());
        QVERIFY(themeDark->isChecked());
        QVERIFY(dbIconSpy.count() >= 1);
        QVERIFY(tileSpy.count() >= 1);
        QVERIFY(themeSpy.count() >= 1);

        assertLuma(entryView->viewport(), true, "EntryList Dark");
        assertLuma(preview, true, "PreviewCard Dark");
        assertLuma(sidebar, true, "Sidebar Dark");
        assertLuma(bannerContent, true, "Banner Dark");

        // 3. Visit Home page in Dark, then switch live to Light via App Menu switcher.
        homeBtn->click();
        QCoreApplication::processEvents();
        auto* homePage = vault->findChild<QWidget*>(QStringLiteral("qaflHomePage"));
        QVERIFY(homePage && homePage->isVisible());
        assertLuma(homePage, true, "Home Dark");

        auto* moreLight = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeLight"));
        auto* moreDark = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeDark"));
        QVERIFY(moreLight && moreDark);
        QVERIFY(moreDark->isChecked());

        moreLight->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::isDark());
        QVERIFY(themeLight->isChecked());
        QVERIFY(moreLight->isChecked());
        assertLuma(homePage, false, "Home Light");
        assertLuma(bannerContent, false, "Banner Light after Home");

        // 4. Visit Safety Check in Light, then switch live to Dark.
        safetyBtn->click();
        QCoreApplication::processEvents();
        auto* radar = vault->findChild<Qafl::Watchtower::Widget*>();
        QVERIFY(radar && radar->isVisible());
        QTRY_VERIFY(radar->isLoaded());
        assertLuma(radar, false, "SafetyCheck Light");

        moreDark->trigger();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::isDark());
        assertLuma(radar, true, "SafetyCheck Dark");

        // 5. Open inline Edit pane in Dark, then switch live to Light.
        allBtn->click();
        QCoreApplication::processEvents();
        entryView->setCurrentIndex(entryView->model()->index(0, 0));
        QCoreApplication::processEvents();
        auto* editAction = m_window->findChild<QAction*>(QStringLiteral("actionEntryEdit"));
        QVERIFY(editAction && editAction->isEnabled());
        editAction->trigger();
        QCoreApplication::processEvents();
        auto* editBody = vault->findChild<QWidget*>(QStringLiteral("qaflEditBody"));
        if (editBody && editBody->isVisible()) {
            assertLuma(editBody, true, "InlineEdit Dark");
            themeLight->trigger();
            QCoreApplication::processEvents();
            assertLuma(editBody, false, "InlineEdit Light");
            if (auto* cancel = vault->findChild<QPushButton*>(QStringLiteral("qaflEditCancel"))) {
                cancel->click();
                QCoreApplication::processEvents();
            }
        } else {
            themeLight->trigger();
            QCoreApplication::processEvents();
        }

        // 6. System -> Classic -> Light round-trip verifies clean Classic teardown & restoration.
        themeAuto->trigger();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::isActive());
        QVERIFY(themeAuto->isChecked());

        Qafl::applyThemeMode(QStringLiteral("classic"));
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::isActive());

        Qafl::applyThemeMode(QStringLiteral("light"));
        QCoreApplication::processEvents();
        QVERIFY(Qafl::isActive());
        QVERIFY(!Qafl::isDark());
        QVERIFY(themeLight->isChecked());
        assertLuma(entryView->viewport(), false, "EntryList Restored Light");
        assertLuma(preview, false, "PreviewCard Restored Light");
        assertLuma(sidebar, false, "Sidebar Restored Light");

        db->markAsClean();
        QVERIFY(tabs->closeDatabaseTab(tabs->indexOf(vault)));
    }

    void testTopBarThemeActionsAcrossWidths()
    {
        Qafl::applyThemeMode(QStringLiteral("light"));
        QCoreApplication::processEvents();

        auto* actionLight = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeLight"));
        auto* actionDark = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeDark"));
        auto* actionAuto = m_window->findChild<QAction*>(QStringLiteral("qaflMoreThemeAuto"));
        QVERIFY(actionLight && actionDark && actionAuto);

        // No top-bar theme buttons at any width; the search field stays the hero.
        for (const int width : {1280, 920}) {
            m_window->resize(width, 800);
            QCoreApplication::processEvents();
            for (const auto* name :
                 {"qaflThemeLight", "qaflThemeDark", "qaflThemeAuto", "qaflThemeCycle", "qaflThemeSwitcher"}) {
                QVERIFY2(!m_window->findChild<QWidget*>(QLatin1String(name)), name);
            }
            QVERIFY(m_window->findChild<QWidget*>(QStringLiteral("qaflSearchField")));
        }

        // The "..." theme submenu actions switch the theme and stay checked in sync.
        actionDark->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("dark"));
        QVERIFY(actionDark->isChecked());
        QVERIFY(Qafl::isDark());

        actionAuto->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("auto"));
        QVERIFY(actionAuto->isChecked());

        actionLight->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("light"));
        QVERIFY(actionLight->isChecked());
        QVERIFY(!Qafl::isDark());
    }

    void testAboutDialogAndWarningCalloutLiveTheme()
    {
        Qafl::applyThemeMode(QStringLiteral("light"));
        QCoreApplication::processEvents();

        AboutDialog about(m_window.get());
        about.show();
        QCoreApplication::processEvents();
        auto* aboutScroll = about.findChild<QScrollArea*>(QStringLiteral("qaflAboutScroll"));
        QVERIFY(aboutScroll && aboutScroll->widget());
        QCOMPARE(aboutScroll->widget()->palette().color(QPalette::Window), QColor(Qafl::current().bgWindow));

        QFrame callout(m_window.get());
        callout.setProperty("qaflSettingsCallout", QStringLiteral("warning"));
        callout.setGeometry(40, 120, 260, 48);
        callout.show();
        QCoreApplication::processEvents();
        QCOMPARE(callout.palette().color(QPalette::AlternateBase), QColor(Qafl::current().bannerWarning));
        QVERIFY(callout.palette().color(QPalette::AlternateBase) != QColor(Qafl::current().accentSubtle));

        Qafl::applyThemeMode(QStringLiteral("dark"));
        QCoreApplication::processEvents();
        QVERIFY(Qafl::isDark());
        QCOMPARE(aboutScroll->widget()->palette().color(QPalette::Window), QColor(Qafl::current().bgWindow));
        QCOMPARE(callout.palette().color(QPalette::AlternateBase), QColor(Qafl::current().bannerWarning));
        QVERIFY(callout.palette().color(QPalette::AlternateBase) != QColor(Qafl::current().accentSubtle));

        Qafl::applyThemeMode(QStringLiteral("light"));
        QCoreApplication::processEvents();
        QCOMPARE(aboutScroll->widget()->palette().color(QPalette::Window), QColor(Qafl::current().bgWindow));
        QCOMPARE(callout.palette().color(QPalette::AlternateBase), QColor(Qafl::current().bannerWarning));
    }

    void cleanupTestCase()
    {
        m_window.release();
    }

private:
    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflLiveTheme test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflLiveTheme.moc"
