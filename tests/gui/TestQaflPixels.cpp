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

#include "QaflScreenshotFont.h"
#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/TimeInfo.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/WelcomeWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "util/QaflBenchVault.h"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QTest>
#include <QToolButton>
#include <QWidget>

#include <memory>

#ifndef QAFL_GOLDEN_DIR
#define QAFL_GOLDEN_DIR "tests/data/qafl-golden"
#endif

namespace
{
    const QDateTime kFixedTime(QDate(2026, 1, 15), QTime(12, 0, 0), Qt::LocalTime);

    void fixTimesRecursive(Group* group)
    {
        auto groupInfo = group->timeInfo();
        groupInfo.setCreationTime(kFixedTime);
        groupInfo.setLastModificationTime(kFixedTime);
        groupInfo.setLastAccessTime(kFixedTime);
        groupInfo.setLocationChanged(kFixedTime);
        groupInfo.setExpires(false);
        group->setTimeInfo(groupInfo);
        for (auto* entry : group->entries()) {
            auto info = entry->timeInfo();
            info.setCreationTime(kFixedTime);
            info.setLastModificationTime(kFixedTime);
            info.setLastAccessTime(kFixedTime);
            info.setLocationChanged(kFixedTime);
            info.setExpires(false);
            entry->setTimeInfo(info);
            for (auto* historyEntry : entry->historyItems()) {
                auto historyInfo = historyEntry->timeInfo();
                historyInfo.setCreationTime(kFixedTime);
                historyInfo.setLastModificationTime(kFixedTime);
                historyInfo.setLastAccessTime(kFixedTime);
                historyInfo.setLocationChanged(kFixedTime);
                historyInfo.setExpires(false);
                historyEntry->setTimeInfo(historyInfo);
            }
        }
        for (auto* child : group->children()) {
            fixTimesRecursive(child);
        }
    }

    bool entryIsPlainForGolden(const Entry* entry)
    {
        return !entry->hasTotp() && entry->attachments()->keys().isEmpty();
    }

    void settleEvents()
    {
        QCoreApplication::processEvents();
        QTest::qWait(30);
        QCoreApplication::processEvents();
    }

    // Move focus off text fields so a blinking caret cannot flip a golden pixel.
    void parkFocus(QWidget* window)
    {
        if (auto* focus = QApplication::focusWidget()) {
            if (qobject_cast<QLineEdit*>(focus) || qobject_cast<QPlainTextEdit*>(focus)) {
                focus->clearFocus();
            }
        }
        window->setFocus(Qt::OtherFocusReason);
        settleEvents();
    }

    QImage grabWidget(QWidget* widget)
    {
        widget->repaint();
        settleEvents();
        return widget->grab().toImage().convertToFormat(QImage::Format_ARGB32);
    }

    struct CaptureSet
    {
        QStringList names;
        QHash<QString, QImage> images;
        void add(const QString& name, const QImage& image)
        {
            names.append(name);
            images.insert(name, image);
        }
    };

    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
    }

    // One deterministic main window per theme: welcome, unlock, then the
    // bench vault home page, item view, item editor, safety check, palette.
    void captureMainWindowScreens(const QString& themeSuffix, CaptureSet& captures)
    {

        auto window = std::make_unique<MainWindow>();
        window->resize(1200, 800);
        window->show();
        QApplication::setActiveWindow(window.get());
        QVERIFY(QTest::qWaitForWindowExposed(window.get()));
        settleEvents();

        auto* tabs = window->findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(tabs);

        auto* welcome = window->findChild<WelcomeWidget*>();
        QVERIFY2(welcome && welcome->isVisible(), "Welcome screen is not visible in a fresh main window");
        // The welcome page slides in after the window shows; wait until the
        // title stops moving so the capture is the settled layout.
        QLabel* welcomeTitle = nullptr;
        for (auto* label : welcome->findChildren<QLabel*>()) {
            if (label->text().contains(QStringLiteral("Welcome to"))) {
                welcomeTitle = label;
                break;
            }
        }
        QVERIFY(welcomeTitle);
        QPoint lastTitlePos = welcomeTitle->mapTo(window.get(), QPoint(0, 0));
        int stablePolls = 0;
        for (int attempt = 0; attempt < 50 && stablePolls < 3; ++attempt) {
            QTest::qWait(100);
            QCoreApplication::processEvents();
            const QPoint titlePos = welcomeTitle->mapTo(window.get(), QPoint(0, 0));
            if (titlePos == lastTitlePos) {
                ++stablePolls;
            } else {
                stablePolls = 0;
                lastTitlePos = titlePos;
            }
        }
        parkFocus(window.get());
        captures.add(QStringLiteral("welcome-%1").arg(themeSuffix), grabWidget(window.get()));

        const QString fixture =
            QDir::toNativeSeparators(QDir(KEEPASSX_TEST_DATA_DIR).filePath(QStringLiteral("NewDatabase.kdbx")));
        QVERIFY(QFileInfo::exists(fixture));
        tabs->addDatabaseTab(fixture);
        settleEvents();
        auto* open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        QVERIFY(open && open->isVisible());
        if (auto* progress = open->findChild<QProgressBar*>(QStringLiteral("hardwareKeyProgress"))) {
            QTRY_VERIFY_WITH_TIMEOUT(progress->isHidden(), 30000);
        }
        parkFocus(window.get());
        captures.add(QStringLiteral("unlock-%1").arg(themeSuffix), grabWidget(window.get()));
        QVERIFY(tabs->closeDatabaseTab(tabs->currentIndex()));
        settleEvents();

        auto database = makeBenchVault(10000, 1);
        fixTimesRecursive(database->rootGroup());
        auto* vault = new DatabaseWidget(database, tabs);
        tabs->addDatabaseTab(vault);
        settleEvents();
        QVERIFY(vault->entryView());

        auto* homeBtn = vault->findChild<QToolButton*>(QStringLiteral("qaflHome"));
        auto* allBtn = vault->findChild<QToolButton*>(QStringLiteral("qaflAllItems"));
        auto* safetyBtn = vault->findChild<QToolButton*>(QStringLiteral("qaflSafetyCheck"));
        QVERIFY(homeBtn && allBtn && safetyBtn);

        homeBtn->click();
        settleEvents();
        auto* homePage = vault->findChild<QWidget*>(QStringLiteral("qaflHomePage"));
        QVERIFY(homePage && homePage->isVisible());
        parkFocus(window.get());
        captures.add(QStringLiteral("home-%1").arg(themeSuffix), grabWidget(window.get()));

        allBtn->click();
        settleEvents();
        auto* entryView = vault->entryView();
        QVERIFY(entryView && entryView->model());
        bool selected = false;
        for (int row = 0; row < entryView->model()->rowCount(); ++row) {
            const auto index = entryView->model()->index(row, 0);
            if (auto* entry = entryView->entryFromIndex(index); entry && entryIsPlainForGolden(entry)) {
                entryView->setCurrentIndex(index);
                entryView->scrollTo(index);
                selected = true;
                break;
            }
        }
        QVERIFY(selected);
        settleEvents();
        parkFocus(window.get());
        captures.add(QStringLiteral("item-%1").arg(themeSuffix), grabWidget(window.get()));

        auto* editButton = vault->findChild<QPushButton*>(QStringLiteral("qaflEditButton"));
        QVERIFY(editButton && editButton->isVisible());
        editButton->click();
        settleEvents();
        auto* editBody = vault->findChild<QWidget*>(QStringLiteral("qaflEditCard"));
        QTRY_VERIFY(editBody && editBody->isVisible());
        parkFocus(window.get());
        captures.add(QStringLiteral("editor-%1").arg(themeSuffix), grabWidget(window.get()));
        if (auto* cancel = vault->findChild<QPushButton*>(QStringLiteral("qaflEditCancel"))) {
            cancel->click();
            settleEvents();
        }

        safetyBtn->click();
        settleEvents();
        auto* radar = vault->findChild<Qafl::Watchtower::Widget*>();
        QVERIFY(radar && radar->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(radar->isLoaded(), 180000);
        settleEvents();
        parkFocus(window.get());
        captures.add(QStringLiteral("safety-%1").arg(themeSuffix), grabWidget(window.get()));

        allBtn->click();
        settleEvents();
        Qafl::QaflCommandPalette::openFor(window.get());
        settleEvents();
        auto* palette = window->findChild<Qafl::QaflCommandPalette*>();
        QVERIFY(palette && palette->isVisible());
        auto paletteImage = grabWidget(window.get());
        {
            QPainter painter(&paletteImage);
            painter.drawImage(window->mapFromGlobal(palette->pos()), palette->grab().toImage());
        }
        captures.add(QStringLiteral("palette-%1").arg(themeSuffix), paletteImage);
        Qafl::QaflCommandPalette::dismissFor(window.get());
        settleEvents();

        database->markAsClean();
        QVERIFY(tabs->closeDatabaseTab(tabs->indexOf(vault)));
        settleEvents();
        window->hide();
        window.release()->deleteLater();
        settleEvents();
    }

    void captureSettingsScreens(const QString& themeSuffix, CaptureSet& captures)
    {
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(1200, 800);
        settings.show();
        settleEvents();
        auto* categories = settings.findChild<QListWidget*>(QStringLiteral("categoryList"));
        QVERIFY(categories && categories->count() > 0);
        const int pageCount = categories->count();
        for (int page = 0; page < pageCount; ++page) {
            settings.setCurrentPage(page);
            settleEvents();
            parkFocus(&settings);
            const QString name = QStringLiteral("settings-%1-%2").arg(page, 2, 10, QLatin1Char('0')).arg(themeSuffix);
            captures.add(name, grabWidget(&settings));
        }
        settings.hide();
    }

    int countDifferingPixels(const QImage& actual, const QImage& golden, QImage* diffImage)
    {
        const int width = qMin(actual.width(), golden.width());
        const int height = qMin(actual.height(), golden.height());
        if (diffImage) {
            diffImage->fill(Qt::transparent);
        }
        int differing = 0;
        for (int y = 0; y < height; ++y) {
            const auto* actualLine = reinterpret_cast<const QRgb*>(actual.constScanLine(y));
            const auto* goldenLine = reinterpret_cast<const QRgb*>(golden.constScanLine(y));
            auto* diffLine = diffImage ? reinterpret_cast<QRgb*>(diffImage->scanLine(y)) : nullptr;
            for (int x = 0; x < width; ++x) {
                if (actualLine[x] != goldenLine[x]) {
                    ++differing;
                    if (diffLine) {
                        diffLine[x] = qRgba(255, 0, 0, 255);
                    }
                } else if (diffLine) {
                    diffLine[x] = qRgba(0, 0, 0, 0);
                }
            }
        }
        differing += qAbs(actual.width() - golden.width()) * height
                     + qAbs(actual.height() - golden.height()) * qMin(actual.width(), golden.width());
        return differing;
    }

    struct WidgetSize
    {
        QSize size;
        bool fixedWidth = false;
        bool fixedHeight = false;
        bool visible = false;
    };

    // Visible widgets keyed by object name + class + occurrence order, which is
    // deterministic for two identical constructions.
    QHash<QString, WidgetSize> snapshotVisibleWidgets(QWidget* root)
    {
        QHash<QString, WidgetSize> snapshot;
        QHash<QString, int> seen;
        const auto widgets = root->findChildren<QWidget*>();
        for (auto* widget : widgets) {
            const QString base = QStringLiteral("%1|%2").arg(widget->objectName(),
                                                             QString::fromLatin1(widget->metaObject()->className()));
            const int occurrence = seen.value(base, 0);
            seen[base] = occurrence + 1;
            const QString key = QStringLiteral("%1|%2").arg(base).arg(occurrence);
            WidgetSize info;
            info.size = widget->size();
            info.visible = widget->isVisible();
            info.fixedWidth = widget->minimumWidth() == widget->maximumWidth() && widget->minimumWidth() > 1;
            info.fixedHeight = widget->minimumHeight() == widget->maximumHeight() && widget->minimumHeight() > 1;
            snapshot.insert(key, info);
        }
        return snapshot;
    }

    // Builds the bench-vault All items + preview state used by the zoom check
    // and returns snapshots of both windows (100% and 125%).
    void buildZoomScenario(QWidget** windowOut, QHash<QString, WidgetSize>* snapshotOut)
    {
        auto window = std::make_unique<MainWindow>();
        window->resize(1200, 800);
        window->show();
        QApplication::setActiveWindow(window.get());
        QVERIFY(QTest::qWaitForWindowExposed(window.get()));
        settleEvents();

        auto* tabs = window->findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(tabs);
        auto database = makeBenchVault(200, 1);
        fixTimesRecursive(database->rootGroup());
        auto* vault = new DatabaseWidget(database, tabs);
        tabs->addDatabaseTab(vault);
        settleEvents();

        auto* allBtn = vault->findChild<QToolButton*>(QStringLiteral("qaflAllItems"));
        QVERIFY(allBtn);
        allBtn->click();
        settleEvents();
        auto* entryView = vault->entryView();
        QVERIFY(entryView && entryView->model() && entryView->model()->rowCount() > 0);
        entryView->setCurrentIndex(entryView->model()->index(0, 0));
        settleEvents();

        *snapshotOut = snapshotVisibleWidgets(window.get());
        *windowOut = window.release();
    }
} // namespace

class TestQaflPixels : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        // Fixed config location: settings pages render paths from it, so a random
        // temp directory would change golden pixels on every run.
        const QString configDir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                      .filePath(QStringLiteral("qafl-pixel-test"));
        QDir(configDir).removeRecursively();
        QVERIFY(QDir().mkpath(configDir));
        m_configDir = configDir;
        Config::createConfigFromFile(QDir(configDir).filePath(QStringLiteral("keepassxc.ini")),
                                     QDir(configDir).filePath(QStringLiteral("keepassxc-local.ini")));
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::GUI_ShowExpiredEntriesOnDatabaseUnlock, false);
        config()->set(Config::Security_QuickUnlock, false);
        config()->set(Config::Security_LockDatabaseIdle, false);
        config()->set(Config::Security_LockDatabaseScreenLock, false);
        config()->set(Config::RememberLastDatabases, true);
        config()->set(Config::LastDatabases, QStringList{QStringLiteral("C:/QAFL-Golden/Bench Vault.kdbx")});
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        Application::bootstrap(QStringLiteral("en_US"));
        qputenv("QAFL_NO_MOTION", "1");
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);
        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::AllItems);
        Qafl::Settings::setFetchSiteLogos(false);
        Qafl::Settings::setDensity(Qafl::Settings::Density::Comfortable);
        Qafl::Settings::setUiZoomPercent(100);
        applyTheme(QStringLiteral("light"));
        QVERIFY(Qafl::isActive());
    }

    void goldenPixels()
    {
        // Goldens are machine-specific (fonts, paths), so they live outside the repository:
        // generate them before a visual refactor, then compare after it. With none present the
        // comparison is skipped (CI, fresh checkouts).
        const QDir goldenDir(qEnvironmentVariableIsSet("QAFL_GOLDEN_DIR")
                                 ? qEnvironmentVariable("QAFL_GOLDEN_DIR")
                                 : QStringLiteral(QAFL_GOLDEN_DIR));
        const bool generate = qEnvironmentVariableIsSet("QAFL_GOLDEN_GENERATE");
        if (!generate && goldenDir.entryList({QStringLiteral("*.png")}, QDir::Files).isEmpty()) {
            QSKIP("No golden images: run once with QAFL_GOLDEN_GENERATE=1 before a visual refactor");
        }
        const QDir diffDir(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                               .filePath(QStringLiteral("qafl-golden-diff")));
        if (generate) {
            QVERIFY(goldenDir.mkpath(goldenDir.absolutePath()));
        } else {
            QVERIFY2(goldenDir.exists(),
                     qPrintable(QStringLiteral("Golden directory missing: %1 (run with QAFL_GOLDEN_GENERATE=1)")
                                    .arg(goldenDir.absolutePath())));
        }
        if (!generate) {
            QVERIFY(diffDir.mkpath(diffDir.absolutePath()));
        }

        QStringList failures;

        for (const auto& theme : {QStringLiteral("light"), QStringLiteral("dark")}) {
            applyTheme(theme);
            settleEvents();
            QVERIFY(Qafl::isActive());
            QCOMPARE(Qafl::isDark(), theme == QStringLiteral("dark"));

            CaptureSet captures;
            captureMainWindowScreens(theme, captures);
            CaptureSet settingsCaptures;
            captureSettingsScreens(theme, settingsCaptures);
            captures.names.append(settingsCaptures.names);
            for (const auto& name : settingsCaptures.names) {
                captures.images.insert(name, settingsCaptures.images.value(name));
            }

            for (const auto& name : captures.names) {
                const QImage actual = captures.images.value(name);
                QVERIFY2(!actual.isNull(), qPrintable(QStringLiteral("Capture failed for %1").arg(name)));
                const QString fileName = name + QStringLiteral(".png");
                if (generate) {
                    QVERIFY2(actual.save(goldenDir.filePath(fileName)),
                             qPrintable(QStringLiteral("Could not save golden %1").arg(fileName)));
                    continue;
                }
                QImage golden(goldenDir.filePath(fileName));
                if (golden.isNull()) {
                    failures.append(QStringLiteral("%1: golden image missing or unreadable").arg(fileName));
                    continue;
                }
                golden = golden.convertToFormat(QImage::Format_ARGB32);
                QImage diff(actual.size(), QImage::Format_ARGB32);
                const int differing = countDifferingPixels(actual, golden, &diff);
                if (differing != 0) {
                    const QString diffName = name + QStringLiteral(".diff.png");
                    diff.save(diffDir.filePath(diffName));
                    failures.append(QStringLiteral("%1: %2 differing pixels (diff: %3)")
                                        .arg(fileName)
                                        .arg(differing)
                                        .arg(diffDir.filePath(diffName)));
                }
            }
        }

        applyTheme(QStringLiteral("light"));
        if (!failures.isEmpty()) {
            QFAIL(qPrintable(QStringLiteral("Golden pixel mismatches:\n%1").arg(failures.join(QStringLiteral("\n")))));
        }
    }

    void zoom125Growth()
    {
        Qafl::Settings::setUiZoomPercent(100);
        QWidget* window100 = nullptr;
        QHash<QString, WidgetSize> sizes100;
        buildZoomScenario(&window100, &sizes100);
        QVERIFY(window100);
        QCOMPARE(window100->grab().isNull(), false);
        delete window100;
        settleEvents();

        Qafl::Settings::setUiZoomPercent(125);
        applyTheme(QStringLiteral("light"));
        QWidget* window125 = nullptr;
        QHash<QString, WidgetSize> sizes125;
        buildZoomScenario(&window125, &sizes125);
        QVERIFY(window125);
        QCOMPARE(window125->grab().isNull(), false);
        delete window125;
        settleEvents();
        Qafl::Settings::setUiZoomPercent(100);
        applyTheme(QStringLiteral("light"));

        QStringList fixedNotGrown;
        QStringList visibleNotGrown;
        for (auto it = sizes100.constBegin(); it != sizes100.constEnd(); ++it) {
            const auto after = sizes125.constFind(it.key());
            if (after == sizes125.constEnd() || !it.value().visible || !after.value().visible) {
                continue;
            }
            const bool widthGrew = after.value().size.width() > it.value().size.width();
            const bool heightGrew = after.value().size.height() > it.value().size.height();
            if (it.value().fixedWidth && !widthGrew) {
                fixedNotGrown.append(QStringLiteral("%1 width %2 -> %3")
                                         .arg(it.key())
                                         .arg(it.value().size.width())
                                         .arg(after.value().size.width()));
            }
            if (it.value().fixedHeight && !heightGrew) {
                fixedNotGrown.append(QStringLiteral("%1 height %2 -> %3")
                                         .arg(it.key())
                                         .arg(it.value().size.height())
                                         .arg(after.value().size.height()));
            }
            if (!widthGrew && !heightGrew && it.value().size.width() > 1 && it.value().size.height() > 1) {
                visibleNotGrown.append(it.key());
            }
        }

        for (const auto& line : visibleNotGrown) {
            qWarning("QAFL-PIXEL-ZOOM non-growing visible widget: %s", qPrintable(line));
        }
        QVERIFY2(fixedNotGrown.isEmpty(),
                 qPrintable(QStringLiteral("Fixed-size widgets that did not grow at 125% zoom:\n%1")
                                .arg(fixedNotGrown.join(QStringLiteral("\n")))));
    }

    void cleanupTestCase()
    {
        Qafl::Settings::setUiZoomPercent(100);
    }

private:
    QString m_configDir;
};

int main(int argc, char** argv)
{
    qputenv("QAFL_NO_MOTION", "1");
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflPixels test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflPixels.moc"
