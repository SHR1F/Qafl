#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Resources.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "gui/AboutDialog.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseOpenDialog.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/vault/QaflSettingsImport.h"
#include "gui/qafl/safety/QaflWatchtower.h"

#include <QAbstractButton>
#include <QAction>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyleOptionTitleBar>
#include <QStyleOptionFrame>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTranslator>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>

#include <memory>
#include <cmath>
#include <vector>

#ifdef KPXC_FEATURE_UPDATES
#error "The Qafl beta must build with KPXC_FEATURE_UPDATES=OFF"
#endif

namespace
{
    double luminance(QRgb rgb)
    {
        const auto linear = [](int channel) {
            const double srgb = channel / 255.0;
            return srgb <= 0.04045 ? srgb / 12.92 : std::pow((srgb + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(qRed(rgb)) + 0.7152 * linear(qGreen(rgb)) + 0.0722 * linear(qBlue(rgb));
    }

    void verifyContrast(QRgb foreground, QRgb background, double minimum)
    {
        const double fg = luminance(foreground);
        const double bg = luminance(background);
        const double ratio = (qMax(fg, bg) + 0.05) / (qMin(fg, bg) + 0.05);
        QVERIFY2(ratio >= minimum,
                 qPrintable(QStringLiteral("%1 on %2 gives %3:1 (minimum %4:1)")
                                .arg(QColor(foreground).name(), QColor(background).name())
                                .arg(ratio)
                                .arg(minimum)));
    }

    class PalettePaintProbe : public QWidget
    {
    public:
        int paints = 0;
        QColor painted;

    protected:
        void paintEvent(QPaintEvent*) override
        {
            painted = palette().color(QPalette::Window);
            ++paints;
            QPainter(this).fillRect(rect(), painted);
        }
    };

    bool writeFile(const QString& path, const QByteArray& data)
    {
        QFile file(path);
        return QDir().mkpath(QFileInfo(file).absolutePath()) && file.open(QIODevice::WriteOnly)
               && file.write(data) == data.size();
    }

    QByteArray readFile(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    // Translator::installTranslators() stacks translators, so an earlier Arabic translator would still answer for
    // strings the later English one leaves empty. Drop the previous ones first so each row starts clean.
    void setLanguage(const QString& language)
    {
        const auto translators = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        for (auto* translator : translators) {
            QCoreApplication::removeTranslator(translator);
            delete translator;
        }
        Translator::installTranslators(language);
        // For screenshots, use a scratch catalog built from the reviewer TSV after the regular Arabic catalog.
        const auto preview = qEnvironmentVariable("QAFL_DK_AR_PREVIEW_QM");
        if (language == "ar" && !preview.isEmpty()) {
            auto overlay = std::make_unique<QTranslator>(qApp);
            if (overlay->load(preview) && QCoreApplication::installTranslator(overlay.get())) {
                overlay.release();
            }
        }
        Qafl::applyUiLayoutDirection();
    }

    bool saveShot(QWidget& widget, const QString& filename)
    {
        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (directory.isEmpty()) {
            return true;
        }
        if (!QDir().mkpath(directory)) {
            return false;
        }
        const auto client = widget.grab();
        const auto path = QDir(directory).filePath(filename);
        if (widget.windowType() == Qt::Popup) {
            return client.save(path);
        }
        const int titleHeight = 32;
        const auto ratio = client.devicePixelRatio();
        QPixmap shot(client.width(), client.height() + qRound(titleHeight * ratio));
        shot.setDevicePixelRatio(ratio);
        shot.fill(widget.palette().color(QPalette::Window));
        QPainter painter(&shot);
        QStyleOptionTitleBar title;
        title.initFrom(&widget);
        title.rect = QRect(0, 0, widget.width(), titleHeight);
        title.text = widget.windowTitle().remove(QStringLiteral("[*]"));
        title.icon = widget.windowIcon();
        title.titleBarFlags = widget.windowFlags() | Qt::WindowSystemMenuHint;
        title.titleBarState = 0;
        title.state |= QStyle::State_Active;
        title.subControls = QStyle::SC_TitleBarLabel | QStyle::SC_TitleBarSysMenu | QStyle::SC_TitleBarCloseButton;
        widget.style()->drawComplexControl(QStyle::CC_TitleBar, &title, &painter, &widget);
        painter.drawPixmap(0, titleHeight, client);
        painter.end();
        return shot.save(path);
    }
}

class TestQaflBrand : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Browser_UpdateBinaryPath, false);
        Application::bootstrap(QStringLiteral("en"));
        qApp->setWindowIcon(icons()->applicationIcon());
    }

    void cleanupTestCase()
    {
        m_window.reset();
    }

    void englishPlurals()
    {
        const auto restoreLanguage = qScopeGuard([] { setLanguage(QStringLiteral("en")); });
        const auto previousLocale = QLocale();
        const auto restoreLocale = qScopeGuard([previousLocale] { QLocale::setDefault(previousLocale); });
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

        for (const auto* language : {"system", "en", "en_US", "en_CA"}) {
            setLanguage(QString::fromLatin1(language));
            QCOMPARE(Qafl::Watchtower::reuseText(1), QStringLiteral("Used in 1 item"));
            QCOMPARE(Qafl::Watchtower::reuseText(5), QStringLiteral("Used in 5 items"));
            QCOMPARE(QCoreApplication::translate("Qafl::Home", "%n password(s) have leaked", nullptr, 5),
                     QStringLiteral("5 passwords have leaked"));
            QCOMPARE(QCoreApplication::translate("Qafl::Home", "%n more item(s) to look at in Safety", nullptr, 15),
                     QStringLiteral("15 more items to look at in Safety"));
        }
    }

    void singleInstanceId()
    {
        QCOMPARE(qApp->applicationName(), QStringLiteral("Qafl"));
#ifdef QT_DEBUG
        QCOMPARE(Application::singleInstanceId("fixture"), QStringLiteral("qafl-fixture-DEBUG"));
        QCOMPARE(Application::singleInstanceId({}), QStringLiteral("qafl-DEBUG"));
#else
        QCOMPARE(Application::singleInstanceId("fixture"), QStringLiteral("qafl-fixture"));
        QCOMPARE(Application::singleInstanceId({}), QStringLiteral("qafl"));
#endif
    }

    void importSettings_data()
    {
        QTest::addColumn<QString>("scenario");
        for (const auto* scenario :
             {"copy", "decline", "existing-roaming", "existing-local", "marker-present", "failure", "no-source"}) {
            QTest::newRow(scenario) << QString::fromLatin1(scenario);
        }
    }

    void importSettings()
    {
        QFETCH(QString, scenario);
        // Let the fixture inherit permissions so it can create nested roaming and local directories.
        const auto temp = QDir::temp();
        const auto fixtureName = QStringLiteral("qafl-import-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QVERIFY(temp.mkdir(fixtureName));
        QDir fixture(temp.filePath(fixtureName));
        const auto removeFixture = qScopeGuard([&fixture] { fixture.removeRecursively(); });
        const auto legacy = qMakePair(fixture.filePath("roaming/KeePassXC"), fixture.filePath("local/KeePassXC"));
        const auto qafl = qMakePair(fixture.filePath("roaming/Qafl"), fixture.filePath("local/Qafl"));
        const auto marker = QDir(qafl.first).filePath(".keepassxc-import-decided");
        const auto vault = QDir(legacy.first).filePath("example.kdbx");
        const QByteArray vaultContents("fixture vault");
        QVERIFY(writeFile(vault, vaultContents));
        const auto vaultModified = QFileInfo(vault).lastModified();
        const QMap<QString, QByteArray> sourceFiles = {
            {"roaming/keepassxc.ini", "[General]\nConfigVersion=2\nNumberOfRememberedLastDatabases=4\n"},
            {"local/keepassxc.ini", "[General]\nConfigVersion=2\nLastDatabases=C:/fixture/example.kdbx\n"},
            {"roaming/qafl.ini", "[MainWindow]\nListStyle=cards\n"},
            {"local/qafl.ini", "[MainWindow]\nCardWidth=360\n"},
        };
        const auto pathFor = [](const QPair<QString, QString>& dirs, const QString& relative) {
            return QDir(relative.startsWith("roaming/") ? dirs.first : dirs.second).filePath(QFileInfo(relative).fileName());
        };
        if (scenario != "no-source") {
            for (auto file = sourceFiles.cbegin(); file != sourceFiles.cend(); ++file) {
                QVERIFY(writeFile(pathFor(legacy, file.key()), file.value()));
            }
        }
        if (scenario == "existing-roaming") {
            QVERIFY(writeFile(QDir(qafl.first).filePath("keepassxc.ini"), "existing"));
        } else if (scenario == "existing-local") {
            QVERIFY(writeFile(QDir(qafl.second).filePath("qafl.ini"), "existing"));
        } else if (scenario == "marker-present") {
            QVERIFY(writeFile(marker, "fresh\n"));
        } else if (scenario == "failure") {
            QVERIFY(writeFile(qafl.second, "not a directory"));
        }
        int prompts = 0;
        const auto confirm = [&] {
            ++prompts;
            return scenario != "decline";
        };
        QCOMPARE(Qafl::SettingsImport::importSettings(legacy, qafl, confirm), scenario != "failure");
        for (auto file = sourceFiles.cbegin(); file != sourceFiles.cend(); ++file) {
            if (scenario != "no-source") {
                QCOMPARE(readFile(pathFor(legacy, file.key())), file.value());
            }
            const auto destination = pathFor(qafl, file.key());
            if (scenario == "copy") {
                QCOMPARE(readFile(destination), file.value());
                QVERIFY(QFile::remove(destination));
            } else if ((scenario == "existing-roaming" && file.key() == "roaming/keepassxc.ini")
                       || (scenario == "existing-local" && file.key() == "local/qafl.ini")) {
                QCOMPARE(readFile(destination), QByteArray("existing"));
            } else {
                QVERIFY(!QFileInfo::exists(destination));
            }
        }
        QVERIFY(Qafl::SettingsImport::importSettings(legacy, qafl, confirm));
        const bool expectsPrompt = scenario == "copy" || scenario == "decline" || scenario == "failure";
        QCOMPARE(prompts, expectsPrompt ? 1 : 0);
        if (expectsPrompt || scenario == "marker-present") {
            QCOMPARE(readFile(marker), scenario == "decline" || scenario == "marker-present" ? "fresh\n" : "import\n");
        } else {
            QVERIFY(!QFileInfo::exists(marker));
        }
        QCOMPARE(QFileInfo(vault).lastModified(), vaultModified);
        QCOMPARE(readFile(vault), vaultContents);
        for (const auto& directory : {qafl.first, qafl.second}) {
            QVERIFY(!QFileInfo::exists(QDir(directory).filePath("example.kdbx")));
        }
    }

    void layoutDirectionAfterLanguageChange_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::addColumn<QString>("language");
        QTest::addColumn<Qt::LayoutDirection>("direction");
        QTest::newRow("light-arabic") << QString("light") << QString("ar") << Qt::RightToLeft;
        QTest::newRow("light-english") << QString("light") << QString("en") << Qt::LeftToRight;
        QTest::newRow("classic-arabic") << QString("classic") << QString("ar") << Qt::RightToLeft;
        QTest::newRow("classic-english") << QString("classic") << QString("en") << Qt::LeftToRight;
        QTest::newRow("system-arabic") << QString("light") << QString("system") << Qt::RightToLeft;
        QTest::newRow("english-fallback") << QString("light") << QString("ur_PK") << Qt::LeftToRight;
    }

    void layoutDirectionAfterLanguageChange()
    {
        QFETCH(QString, theme);
        QFETCH(QString, language);
        QFETCH(Qt::LayoutDirection, direction);
        const QLocale previousLocale;
        const auto previousLanguage = config()->get(Config::GUI_Language);
        const auto restoreLanguage = qScopeGuard([previousLocale, previousLanguage] {
            QLocale::setDefault(previousLocale);
            config()->set(Config::GUI_Language, previousLanguage);
        });
        if (language == "system") {
            QLocale::setDefault(QLocale("ar_EG"));
        }
        config()->set(Config::GUI_ApplicationTheme, theme);
        config()->set(Config::GUI_Language, language);
        kpxcApp->applyTheme();
        QGuiApplication::setLayoutDirection(direction == Qt::RightToLeft ? Qt::LeftToRight : Qt::RightToLeft);
        setLanguage(config()->get(Config::GUI_Language).toString());
        QCOMPARE(QGuiApplication::layoutDirection(), direction);

        QEvent change(QEvent::LanguageChange);
        QCoreApplication::sendEvent(qApp, &change);
        QCOMPARE(QGuiApplication::layoutDirection(), direction);

        QTranslator extra;
        QVERIFY(QCoreApplication::installTranslator(&extra));
        QCoreApplication::processEvents();
        QCOMPARE(QGuiApplication::layoutDirection(), direction);
        QVERIFY(QCoreApplication::removeTranslator(&extra));
        QCoreApplication::processEvents();
        QCOMPARE(QGuiApplication::layoutDirection(), direction);
    }

    void browserIdentifiersUnchanged()
    {
        const QDir base(QStringLiteral(QAFL_SOURCE_DIR));
        const auto installer = readFile(base.filePath("src/browser/NativeMessageInstaller.cpp"));
        QVERIFY(installer.contains("HOST_NAME = QStringLiteral(\"org.keepassxc.keepassxc_browser\")"));
        const auto browser = readFile(base.filePath("src/browser/BrowserShared.cpp"));
        QVERIFY(browser.contains("serverName = QStringLiteral(\"/org.keepassxc.KeePassXC.BrowserServer\")"));
    }

    void mainWindow_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::addColumn<QString>("language");
        QTest::newRow("light") << QString("light") << QString("en");
        QTest::newRow("dark") << QString("dark") << QString("en");
        QTest::newRow("rtl") << QString("light") << QString("ar");
        QTest::newRow("classic") << QString("classic") << QString("en");
    }

    void mainWindow()
    {
        QFETCH(QString, theme);
        QFETCH(QString, language);
        setLanguage(language);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        // ActionCollection is a process-wide singleton that keeps raw QAction pointers and never forgets them, so a
        // second MainWindow in the same process would touch the first one's destroyed actions. Use one window for all
        // rows (like TestQaflLayout) and switch the theme/language on it.
        if (!m_window) {
            m_window = std::make_unique<MainWindow>();
        }
        auto& window = *m_window;
        window.setAllowScreenCapture(true);
        window.resize(960, 660);
        window.show();
        QApplication::processEvents();
        QVERIFY(window.windowTitle().contains(QStringLiteral("Qafl")));
        QVERIFY(!window.windowTitle().contains(QStringLiteral("KeePassXC")));
        const auto icon = window.windowIcon();
        // 16 to 24 device pixels use the small version of the tile, larger sizes the master.
        const QIcon master(QStringLiteral(":/qafl-brand/qafl-app.svg"));
        const QIcon small(QStringLiteral(":/qafl-brand/qafl-app-small.svg"));
        for (const int size : {16, 20, 24, 32, 48}) {
            for (const qreal dpr : {1.0, 1.25, 1.5, 2.0}) {
                const int device = qRound(size * dpr);
                const auto rendered = icon.pixmap(QSize(size, size), dpr).toImage();
                QVERIFY(!rendered.isNull());
                QCOMPARE(rendered.size(), QSize(device, device));
                const auto& expected = device <= 24 ? small : master;
                auto got = rendered.convertToFormat(QImage::Format_ARGB32);
                auto want = expected.pixmap(QSize(device, device), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
                got.setDevicePixelRatio(1.0);
                want.setDevicePixelRatio(1.0);
                QCOMPARE(got, want);
            }
        }
        QVERIFY(icons()->trayIcon(false).pixmap(16).toImage() != icons()->trayIcon(true).pixmap(16).toImage());
        DatabaseOpenDialog unlock(&window);
        if (language == "ar") {
            const auto welcome = QCoreApplication::translate("WelcomeWidget", "Welcome to Qafl %1");
            QVERIFY(welcome != QStringLiteral("Welcome to Qafl %1"));
            // Arabic translations write the brand in Arabic script; <source> stays "Qafl"
            QVERIFY(welcome.contains(QString::fromUtf8("\xD9\x82\xD9\x81\xD9\x84")));
            QVERIFY(!welcome.contains(QStringLiteral("Qafl")));
            QCOMPARE(window.layoutDirection(), Qt::RightToLeft);
        } else {
            QCOMPARE(unlock.windowTitle(), QStringLiteral("Open your vault"));
        }
        if (theme != "classic") {
            QVERIFY(saveShot(window, language == "ar" ? "main-rtl.png" : QString("main-%1.png").arg(theme)));
        }
    }

    void highContrastRatios_data()
    {
        QTest::addColumn<bool>("dark");
        QTest::newRow("light") << false;
        QTest::newRow("dark") << true;
    }

    void highContrastRatios()
    {
        QFETCH(bool, dark);
        const auto& t = dark ? Qafl::HighContrastDarkTokens : Qafl::HighContrastLightTokens;
        for (const auto bg : {t.bgWindow, t.bgSurface, t.bgSurfaceAlt, t.bgElevated, t.bgControl, t.bgControlHover,
                              t.bgTooltip, t.accentSelected, t.accentSubtle, t.chipBg, t.bannerDanger, t.bannerWarning,
                              t.bannerInfo, t.bannerSuccess}) {
            for (const auto fg : {t.textPrimary, t.textSecondary, t.textSelectedSecondary, t.textPlaceholder,
                                  t.textDisabled, t.accent, t.accentHover, t.accentSubtleText, t.danger, t.warning,
                                  t.info, t.success, t.successText}) {
                verifyContrast(fg, bg, 7.0);
            }
            for (const auto fg : {t.borderSubtle, t.borderStrong, t.borderInput, t.accent, t.warningIcon,
                                  t.iconDisabled, t.favoriteStar, t.brass, t.healthCritical, t.healthBad, t.healthWeak,
                                  t.healthOk, t.healthExcellent}) {
                verifyContrast(fg, bg, 4.5);
            }
        }
        verifyContrast(t.accentOn, t.accent, 7.0);
        verifyContrast(t.accentOn, t.accentHover, 7.0);
        for (const auto& tile : t.letterTiles) {
            verifyContrast(tile.foreground, tile.background, 7.0);
        }
    }

    void highContrastAppearance()
    {
        using namespace Qafl::Settings;
        const auto restore = qScopeGuard([] {
            setThemeOverride(ThemeOverride::None);
            Qafl::setSystemHighContrastForTesting(std::nullopt);
            config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
            kpxcApp->applyTheme();
            setLanguage(QStringLiteral("en"));
        });
        setLanguage(QStringLiteral("en"));
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        kpxcApp->applyTheme();
        if (!m_window) {
            m_window = std::make_unique<MainWindow>();
        }
        auto& window = *m_window;
        window.setAllowScreenCapture(true);
        window.resize(1080, 800);
        window.show();

        PalettePaintProbe probe;
        probe.resize(20, 20);
        probe.show();
        QTRY_VERIFY(probe.paints > 0);
        const auto regularWindowColor = probe.painted;

        auto* settingsAction = window.findChild<QAction*>("actionSettings");
        auto* settings = window.findChild<ApplicationSettingsWidget*>("settingsWidget");
        QVERIFY(settingsAction && settings);
        const auto closeSettings = qScopeGuard([settingsAction] { settingsAction->setChecked(false); });
        settingsAction->trigger();
        auto* combo = settings->findChild<QComboBox*>("qaflHighContrast");
        const auto* pages = settings->findChild<QStackedWidget*>("stackedWidget");
        QVERIFY(combo && pages);
        int look = 0;
        while (look < pages->count() && !pages->widget(look)->isAncestorOf(combo)) {
            ++look;
        }
        QVERIFY(look < pages->count());
        settings->setCurrentPage(look);
        QTRY_VERIFY(combo->isVisible());
        QCOMPARE(combo->itemText(combo->findData(int(ThemeOverride::None))), QStringLiteral("Like the computer"));
        QCOMPARE(combo->currentData().toInt(), int(ThemeOverride::None));
        const auto select = [combo](ThemeOverride choice) {
            const int index = combo->findData(int(choice));
            QVERIFY(index >= 0);
            combo->setCurrentIndex(index);
            QCOMPARE(combo->currentData().toInt(), int(choice));
        };

        int previousPaints = probe.paints;
        select(ThemeOverride::HighContrastLight);
        const auto light = Qafl::HighContrastLightTokens;
        QVERIFY(Qafl::isHighContrast());
        QCOMPARE(Qafl::current().accent, light.accent);
        QCOMPARE(settings->palette().color(QPalette::Window), QColor(light.bgWindow));
        QTRY_VERIFY(probe.paints > previousPaints);
        QCOMPARE(probe.painted, QColor(light.bgWindow));
        QVERIFY(probe.painted != regularWindowColor);
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("light"));

        QLineEdit edit;
        QImage frame(100, 32, QImage::Format_RGB32);
        frame.fill(QColor(light.bgSurface));
        QStyleOptionFrame option;
        option.initFrom(&edit);
        option.rect = frame.rect();
        option.lineWidth = 1;
        option.state |= QStyle::State_HasFocus;
        {
            QPainter painter(&frame);
            edit.style()->drawPrimitive(QStyle::PE_FrameLineEdit, &option, &painter, &edit);
        }
        for (int y = 0; y < 4; ++y) {
            QCOMPARE(frame.pixelColor(frame.width() / 2, y), QColor(y < 3 ? light.accent : light.bgSurface));
        }

        settingsAction->setChecked(false);
        QApplication::processEvents();
        QVERIFY(saveShot(window, QStringLiteral("hc-light-main.png")));
        settingsAction->trigger();
        settings->setCurrentPage(look);
        previousPaints = probe.paints;
        select(ThemeOverride::HighContrastDark);
        const auto dark = Qafl::HighContrastDarkTokens;
        QVERIFY(Qafl::isHighContrast() && Qafl::isDark());
        QCOMPARE(Qafl::current().accent, dark.accent);
        QTRY_VERIFY(probe.paints > previousPaints);
        QCOMPARE(probe.painted, QColor(dark.bgWindow));
        QCOMPARE(settings->palette().color(QPalette::Window), QColor(dark.bgWindow));
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("light"));
        QApplication::processEvents();
        QVERIFY(saveShot(window, QStringLiteral("hc-dark-settings.png")));

        QSettings ini(QFileInfo(config()->getFileName()).absoluteDir().filePath("qafl.ini"), QSettings::IniFormat);
        ini.sync();
        QCOMPARE(ini.value("Appearance/ThemeOverride").toString(), QStringLiteral("high-contrast-dark"));
        QCOMPARE(themeOverride(), ThemeOverride::HighContrastDark);
        ApplicationSettingsWidget reopened;
        reopened.loadSettings();
        const auto* saved = reopened.findChild<QComboBox*>("qaflHighContrast");
        QVERIFY(saved);
        QCOMPARE(saved->currentData().toInt(), int(ThemeOverride::HighContrastDark));

        settingsAction->setChecked(false);
        QApplication::processEvents();
        QVERIFY(saveShot(window, QStringLiteral("hc-dark-main.png")));
        const auto lightAction = window.findChild<QAction*>("actionThemeLight");
        QVERIFY(lightAction);
        lightAction->trigger();
        QCOMPARE(themeOverride(), ThemeOverride::None);
        QVERIFY(!Qafl::isHighContrast());

        setThemeOverride(ThemeOverride::HighContrastLight);
        kpxcApp->applyTheme();
        setLanguage(QStringLiteral("ar"));
        QTRY_COMPARE(window.layoutDirection(), Qt::RightToLeft);
        ApplicationSettingsWidget arabic;
        arabic.loadSettings();
        const auto* choice = arabic.findChild<QComboBox*>("qaflHighContrast");
        QVERIFY(choice);
        QCOMPARE(choice->currentText(), QString::fromUtf8("دائمًا، فاتح"));
        QVERIFY(saveShot(window, QStringLiteral("hc-light-ar.png")));
    }

    void highContrastSystem()
    {
        const auto restore = qScopeGuard([] {
            Qafl::setSystemHighContrastForTesting(std::nullopt);
            config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
            kpxcApp->applyTheme();
        });
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("auto"));
        kpxcApp->applyTheme();
        Qafl::setSystemHighContrastForTesting(true, false);
        QVERIFY(Qafl::isHighContrast() && !Qafl::isDark());
        QCOMPARE(qApp->palette().color(QPalette::Window), QColor(Qafl::HighContrastLightTokens.bgWindow));
        Qafl::setSystemHighContrastForTesting(true, true);
        QVERIFY(Qafl::isHighContrast() && Qafl::isDark());
        QCOMPARE(qApp->palette().color(QPalette::Window), QColor(Qafl::HighContrastDarkTokens.bgWindow));
        Qafl::setSystemHighContrastForTesting(false);
        QVERIFY(!Qafl::isHighContrast());
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("auto"));

        Qafl::setSystemHighContrastForTesting(true, true);
        for (const auto* choice : {"light", "dark", "classic"}) {
            config()->set(Config::GUI_ApplicationTheme, QString::fromLatin1(choice));
            kpxcApp->applyTheme();
            QVERIFY(!Qafl::isHighContrast());
        }
        QVERIFY(!Qafl::isActive());
    }

    void aboutDialog_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::addColumn<QString>("language");
        QTest::newRow("light") << QString("light") << QString("en_US");
        QTest::newRow("dark") << QString("dark") << QString("en_US");
        QTest::newRow("arabic") << QString("light") << QString("ar");
        QTest::newRow("classic") << QString("classic") << QString("en_US");
    }

    void aboutDialog()
    {
        QFETCH(QString, theme);
        QFETCH(QString, language);
        const bool arabic = language == "ar";
        setLanguage(language);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        AboutDialog about;
        about.setAttribute(Qt::WA_DeleteOnClose, false);
        about.show();
        QApplication::processEvents();
        QCOMPARE(about.layoutDirection(), arabic ? Qt::RightToLeft : Qt::LeftToRight);

        auto* tabs = about.findChild<QTabWidget*>("tabWidget");
        auto* originalIcon = about.findChild<QLabel*>("iconLabel");
        QVERIFY(tabs && originalIcon);
        QCOMPARE(tabs->count(), 3);
        if (theme == "classic") {
            QCOMPARE(about.windowTitle(), QStringLiteral("About Qafl"));
            QVERIFY(originalIcon->isVisible());
            const auto* basedOn = about.findChild<QLabel*>("label_2");
            const auto* license = about.findChild<QLabel*>("label_3");
            QVERIFY(basedOn && basedOn->isVisible() && basedOn->text().contains("Based on KeePassXC"));
            QVERIFY(license && license->isVisible() && license->text().contains("GNU General Public License (GPL)"));
            QVERIFY(!about.findChild<QLabel*>("qaflAboutCrest"));
            return;
        }

        auto* title = about.findChild<QLabel*>("qaflAboutTitle");
        auto* caption = about.findChild<QLabel*>("qaflAboutCaption");
        auto* story = about.findChild<QLabel*>("qaflAboutStory");
        auto* credit = about.findChild<QLabel*>("qaflAboutCredit");
        auto* links = about.findChild<QLabel*>("qaflAboutLinks");
        auto* crest = about.findChild<QLabel*>("qaflAboutCrest");
        QVERIFY(title && caption && story && credit && links && crest);
        QVERIFY(title->isVisible() && caption->isVisible() && story->isVisible() && credit->isVisible()
                && links->isVisible() && crest->isVisible());
        QVERIFY(!originalIcon->isVisible());
        QCOMPARE(credit->layoutDirection(), about.layoutDirection());
        QVERIFY(credit->alignment().testFlag(arabic ? Qt::AlignRight : Qt::AlignLeft));
        QCOMPARE(crest->size(), QSize(76, 76));
        QCOMPARE(crest->pixmap().toImage(),
                 icons()->applicationIcon().pixmap(QSize(56, 56), crest->devicePixelRatioF()).toImage());
        QVERIFY(credit->openExternalLinks() && links->openExternalLinks());
        QVERIFY(credit->text().contains("href=\"https://keepassxc.org\""));
        QVERIFY(credit->text().contains("href=\"https://www.gnu.org/licenses/\""));
        QVERIFY(credit->text().contains("GNU GPL"));
        for (const auto* url : {Qafl::qaflRepo, Qafl::qaflIssues, "https://keepassxc.org/donate"}) {
            QVERIFY(links->text().contains(QStringLiteral("href=\"%1\"").arg(QString::fromLatin1(url))));
        }

        auto* maintainers = about.findChild<QLabel*>("maintainers");
        auto* thanks = about.findChild<QLabel*>("label_7");
        QVERIFY(maintainers && maintainers->isVisible() && maintainers->text().contains("Jonathan White"));
        QVERIFY(thanks && thanks->isVisible() && thanks->text().contains("debfx"));
        for (int tab = 1; tab < tabs->count(); ++tab) {
            tabs->setCurrentIndex(tab);
            QVERIFY(originalIcon->isVisible());
        }
        tabs->setCurrentIndex(0);
        QApplication::processEvents();
        QVERIFY(!originalIcon->isVisible());
        for (auto* label : {caption, story, credit, links, maintainers, thanks}) {
            QVERIFY2(label->height() >= label->heightForWidth(label->width()), qPrintable(label->objectName()));
        }

        if (arabic) {
            QVERIFY(title->text().contains(QStringLiteral("قفل <span")));
            QCOMPARE(caption->text(),
                     QStringLiteral("قفل \u20660.1.0 تجريبي\u2069 · مبني على \u2066KeePassXC %1\u2069")
                         .arg(KEEPASSXC_VERSION));
            QVERIFY(story->text().startsWith(QStringLiteral("مدير كلمات مرور هادئ وخاص")));
            QVERIFY(credit->text().contains(QStringLiteral("مبني على KeePassXC")));
            QVERIFY(links->text().contains(QStringLiteral("قفل على GitHub")));
            QVERIFY(links->text().contains(QStringLiteral("الإبلاغ عن مشكلة")));
            QVERIFY(links->text().contains(QStringLiteral("ادعم KeePassXC (المشروع الأصلي)")));
        } else {
            QVERIFY(title->text().contains(QStringLiteral("Qafl <span")));
            QVERIFY(title->text().contains(QStringLiteral("</span> قفل")));
            QCOMPARE(caption->text(), QStringLiteral("Qafl 0.1.0 beta · based on KeePassXC ") + KEEPASSXC_VERSION);
            QCOMPARE(story->text(),
                     QStringLiteral("Qafl means \"lock\" in Arabic. A calm, private password manager: your vault stays "
                                    "on your device, no account, works offline, at home in Arabic and English."));
            QVERIFY(credit->text().contains("Built on KeePassXC."));
            QVERIFY(credit->text().contains("Vault files (.kdbx) stay fully compatible."));
            QVERIFY(links->text().contains("Qafl on GitHub"));
            QVERIFY(links->text().contains("Report a problem"));
            QVERIFY(links->text().contains("Support KeePassXC (upstream)"));
        }
        QVERIFY(saveShot(about, arabic ? "about-ar.png" : QString("about-%1.png").arg(theme)));
    }

    void helpMenu_data()
    {
        QTest::addColumn<bool>("arabic");
        QTest::newRow("english") << false;
        QTest::newRow("arabic") << true;
    }

    void helpMenu()
    {
        QFETCH(bool, arabic);
        setLanguage(arabic ? "ar" : "en_US");
        config()->set(Config::GUI_ApplicationTheme, "light");
        kpxcApp->applyTheme();
        // Construct under the chosen catalog so Qt Designer resolves QAction labels before menu layout.
        auto& window = *m_helpWindows.emplace_back(std::make_unique<MainWindow>());
        window.setAllowScreenCapture(true);
        auto* help = window.findChild<QMenu*>("menuHelp");
        auto* update = window.findChild<QAction*>("actionCheckForUpdates");
        QVERIFY(help && update);
        QVERIFY(!update->isVisible());
        QCOMPARE(help->layoutDirection(), arabic ? Qt::RightToLeft : Qt::LeftToRight);

        const struct
        {
            const char* action;
            const char* source;
            const char* english;
            const char* arabic;
        } labels[] = {
            {"actionGettingStarted", "&Getting Started", "&Getting Started (KeePassXC)", "دليل البدء (KeePassXC)"},
            {"actionUserGuide", "&User Guide", "&User Guide (KeePassXC)", "دليل المستخدم (KeePassXC)"},
            {"actionKeyboardShortcutsGuide", "&Keyboard Shortcuts", "&Keyboard Shortcuts (KeePassXC)",
             "اختصارات لوحة المفاتيح (KeePassXC)"},
            {"actionOnlineHelp", "&Online Help", "KeePassXC documentation (upstream)", "وثائق KeePassXC (المشروع الأصلي)"},
            {"actionDonate", "&Donate", "Support KeePassXC (upstream)", "ادعم KeePassXC (المشروع الأصلي)"},
        };
        for (const auto& label : labels) {
            auto* action = window.findChild<QAction*>(label.action);
            QVERIFY(action && help->actions().contains(action));
            QCOMPARE(action->text(), QString::fromUtf8(arabic ? label.arabic : label.english));
            // Include the manuals in the review shot even on builds configured without generated docs.
            action->setVisible(true);
        }

        window.resize(960, 660);
        window.show();
        help->popup(window.mapToGlobal(QPoint(12, 48)));
        QApplication::processEvents();
        QVERIFY(saveShot(*help, arabic ? "help-menu-ar.png" : "help-menu-en.png"));
        help->hide();
        window.hide();

        if (!arabic) {
            QDesktopServices::setUrlHandler("https", this, "captureUrl");
            QDesktopServices::setUrlHandler("file", this, "captureUrl");
            const auto restoreHandlers = qScopeGuard([] {
                QDesktopServices::unsetUrlHandler("https");
                QDesktopServices::unsetUrlHandler("file");
            });
            const QList<QPair<const char*, QUrl>> routes{
                {"actionBugReport", QUrl(Qafl::qaflIssues)},
                {"actionDonate", QUrl("https://keepassxc.org/donate")},
                {"actionOnlineHelp", QUrl("https://keepassxc.org/docs/")},
                {"actionGettingStarted", QUrl("file:///" + resources()->dataPath("docs/KeePassXC_GettingStarted.html"))},
                {"actionUserGuide", QUrl("file:///" + resources()->dataPath("docs/KeePassXC_UserGuide.html"))},
                {"actionKeyboardShortcutsGuide",
                 QUrl("file:///" + resources()->dataPath("docs/KeePassXC_KeyboardShortcuts.html"))},
            };
            for (const auto& [name, expected] : routes) {
                m_openedUrl.clear();
                auto* action = window.findChild<QAction*>(name);
                QVERIFY(action && action->isEnabled());
                action->trigger();
                QCOMPARE(m_openedUrl, expected);
            }
        }
    }

    void catalogBrandDecisions()
    {
        setLanguage("en_US");
        const QRegularExpression runningApp(QStringLiteral("\\bKeePassXC\\b(?!-Browser)"));
        const struct
        {
            const char* context;
            const char* source;
            bool rebrand;
        } messages[] = {
            {"AutoType",
             "KeePassXC requires the Accessibility permission in order to perform entry level Auto-Type. "
             "If you already granted permission, you may have to restart KeePassXC.", true},
            {"AutoType",
             "KeePassXC requires the Accessibility and Screen Recorder permission in order to perform global "
             "Auto-Type. Screen Recording is necessary to use the window title to find entries. If you already "
             "granted permission, you may have to restart KeePassXC.", true},
            {"BrowserService", "KeePassXC - Create a new group", true},
            {"BrowserService", "KeePassXC - New key association request", true},
            {"BrowserService", "KeePassXC - Overwrite existing key?", true},
            {"BrowserService", "KeePassXC - Passkey credentials", true},
            {"BrowserService", "KeePassXC - Update passkey", true},
            {"BrowserService", "KeePassXC - Update Entry", true},
            {"BrowserService", "KeePassXC - Delete entry", true},
            {"QObject", "KeePassXC association failed, try again", true},
            {"BrowserSettingsWidget",
             "Updates KeePassXC or keepassxc-proxy binary path automatically to native messaging scripts on startup.",
             true},
            {"BrowserSettingsWidget", "This is required for accessing your databases with KeePassXC-Browser", false},
            {"BrowserSettingsWidget",
             "KeePassXC-Browser is needed for the browser integration to work. <br />Download it for %1 and %2 and %3.",
             false},
            {"Application", "Import settings from KeePassXC?", false},
            {"UpdateCheckDialog",
             "<strong>A new version is available.</strong><br/>KeePassXC %1 can be "
             "<a href=\"https://keepassxc.org/download/\">downloaded here</a>.", false},
            {"UpdateCheckDialog", "You have the latest version of KeePassXC", false},
            {"EditGroupWidgetKeeShare",
             "Your KeePassXC version does not support sharing this container type.\nSupported extensions are: %1.",
             true},
            {"QObject", "Failed to init KeePassXC crypto.", true},
            {"QObject",
             "WARNING: You are using an old key file format which KeePassXC may\n"
             "stop supporting in the future.\n\nPlease consider generating a new key file.", true},
            {"AutoTypeSelectDialog", "Auto-Type - KeePassXC", true},
            {"PickcharsDialog", "KeePassXC - Pick Characters", true},
            {"BrowserAccessControlDialog", "KeePassXC - Browser Access Request", true},
            {"BrowserEntrySaveDialog", "KeePassXC - Select Database", true},
            {"BrowserPasskeysConfirmationDialog", "KeePassXC - Passkey credentials", true},
            {"AccessControlDialog", "KeePassXC -  Access Request", true},
            {"AccessControlDialog",
             "Your decision will be remembered for the duration while both the requesting client AND KeePassXC are running.",
             true},
            {"DatabaseSettingsWidgetBrowser", "KeePassXC-Browser settings", false},
            {"DatabaseSettingsWidgetBrowser",
             "Convert legacy KeePassHTTP attributes to KeePassXC-Browser compatible custom data", false},
        };
        for (const auto& message : messages) {
            // The words themselves may be Qafl's own by now. What counts is whose name is in them.
            const auto words = QCoreApplication::translate(message.context, message.source);
            QVERIFY(!words.isEmpty());
            if (message.rebrand) {
                QVERIFY2(!words.contains(runningApp), qPrintable(words));
            } else {
                QVERIFY2(words.contains("KeePass"), qPrintable(words));
            }
        }
    }

    void installerIdentity()
    {
        const QDir base(QStringLiteral(QAFL_SOURCE_DIR));
        const auto cmake = QString::fromUtf8(readFile(base.filePath("src/CMakeLists.txt")));
        const auto cpack = [&](const QString& key) {
            const QRegularExpression assignment(QStringLiteral("\\bset\\(%1\\s+\"?([^\"\\)\\r\\n]+)\"?\\)").arg(key));
            return assignment.match(cmake).captured(1).trimmed();
        };
        const QString qaflUpgrade = "2EB941CF-5D4F-4966-BE87-FD9F62CAC85D";
        QCOMPARE(cpack("CPACK_WIX_UPGRADE_GUID").toUpper(), qaflUpgrade);
        QCOMPARE(cpack("CPACK_PACKAGE_INSTALL_DIRECTORY"), QString("Qafl"));
        QCOMPARE(cpack("CPACK_PACKAGE_VENDOR"), QString("Qafl"));
        QCOMPARE(cpack("CPACK_WIX_PROPERTY_ARPURLINFOABOUT"), QString::fromLatin1(Qafl::qaflRepo));
        QCOMPARE(cpack("CPACK_NSIS_URL_INFO_ABOUT"), QString::fromLatin1(Qafl::qaflRepo));
        const QString assetDir = "${CMAKE_SOURCE_DIR}/share/windows/";
        QCOMPARE(cpack("CPACK_WIX_UI_BANNER"), assetDir + "qafl-wix-banner.bmp");
        QCOMPARE(cpack("CPACK_WIX_UI_DIALOG"), assetDir + "qafl-wix-dialog.bmp");
        for (const auto* key : {"CPACK_NSIS_MUI_WELCOMEFINISHPAGE_BITMAP", "CPACK_NSIS_MUI_UNWELCOMEFINISHPAGE_BITMAP"}) {
            QCOMPARE(cpack(key), assetDir + "qafl-nsis-wizard.bmp");
        }

        const QRegularExpression upstreamExecutable(R"(\b(?:keepassxc|keepassxc-proxy)\.exe\b)",
                                                     QRegularExpression::CaseInsensitiveOption);
        bool closeCommand = false;
        bool closeAction = false;
        bool startMenuFolder = false;
        bool qaflRegistry = false;
        bool desktopShortcut = false;
        bool progId = false;
        for (const auto* name : {"share/windows/wix-template.xml", "share/windows/wix-patch.xml"}) {
            QXmlStreamReader wix(readFile(base.filePath(name)));
            while (!wix.atEnd()) {
                if (wix.readNext() != QXmlStreamReader::StartElement) {
                    continue;
                }
                const auto attributes = wix.attributes();
                const auto id = attributes.value("Id");
                const auto value = attributes.value("Value");
                const auto key = attributes.value("Key");
                const auto element = wix.name();
                if (element == u"CloseApplication" || element.startsWith(u"Remove") || element == u"CustomAction"
                    || element == u"Custom" || id.endsWith(u"ExecCmdLine")) {
                    for (const auto& attr : attributes) {
                        QVERIFY(!upstreamExecutable.matchView(attr.value()).hasMatch());
                    }
                }
                QVERIFY(!key.toString().startsWith("Software\\KeePassXC", Qt::CaseInsensitive));
                if (wix.name() == u"Property" && id == u"WixQuietExecCmdLine") {
                    closeCommand = value == u"\"[SystemFolder]taskkill.exe\" /IM Qafl.exe";
                } else if (wix.name() == u"Custom" && attributes.value("Before") == u"InstallValidate") {
                    closeAction = attributes.value("Action") == u"KillQafl";
                } else if (wix.name() == u"Directory" && id == u"ApplicationProgramsFolder") {
                    startMenuFolder = attributes.value("Name") == u"Qafl";
                } else if (wix.name() == u"RegistryValue" && key == u"Software\\Qafl") {
                    qaflRegistry = attributes.value("Root") == u"HKCU";
                } else if (wix.name() == u"Component" && id == u"DesktopShortcut") {
                    const auto guid = attributes.value("Guid").toString();
                    desktopShortcut = !QUuid(guid).isNull()
                                      && guid.compare("F8AFBA1C-296C-41AA-B968-60323A206665", Qt::CaseInsensitive) != 0;
                } else if (wix.name() == u"ProgId") {
                    progId = id == u"Qafl.kdbx";
                }
            }
            QVERIFY2(!wix.hasError(), qPrintable(wix.errorString()));
        }
        QVERIFY(closeCommand && closeAction && startMenuFolder && qaflRegistry && desktopShortcut && progId);

        // Inno Setup installer uses Qafl's emerald-teal icons everywhere (never legacy keepassxc*.ico).
        const auto iss = QString::fromUtf8(readFile(base.filePath("share/windows/qafl-setup.iss")));
        QVERIFY2(!iss.contains(QStringLiteral("keepassxc.ico"), Qt::CaseInsensitive),
                 "qafl-setup.iss must not reference legacy keepassxc.ico");
        QVERIFY2(!iss.contains(QStringLiteral("keepassxc-kdbx.ico"), Qt::CaseInsensitive),
                 "qafl-setup.iss must not reference legacy keepassxc-kdbx.ico");
        QVERIFY(iss.contains(QStringLiteral(R"(SetupIconFile={#RepoRoot}\docs\design\qafl-logo\qafl.ico)")));
        QVERIFY(iss.contains(QStringLiteral(R"(WizardSmallImageFile={#RepoRoot}\share\windows\qafl-inno-small.bmp)")));
        QVERIFY(iss.contains(QStringLiteral(R"(docs\design\qafl-logo\qafl-kdbx.ico)")));
        QVERIFY(iss.contains(QStringLiteral(R"({app}\share\icons\qafl-kdbx.ico,0)")));
        QVERIFY2(iss.contains(QStringLiteral("PrepareToInstall")),
                 "qafl-setup.iss must define PrepareToInstall to stop locked proxy processes");
        QVERIFY2(iss.contains(QStringLiteral("keepassxc-proxy.exe")),
                 "qafl-setup.iss must deploy and stop keepassxc-proxy.exe");
        QVERIFY2(iss.contains(QStringLiteral("restartreplace")),
                 "qafl-setup.iss must mark keepassxc-proxy.exe with restartreplace");

        // Release workflow configures stable releases with -DKEEPASSXC_BUILD_TYPE=Release (not Snapshot)
        // and packages the Chromium MV3 browser extension when present.
        const auto releaseWorkflow = QString::fromUtf8(readFile(base.filePath(".github/workflows/qafl-release.yml")));
        QVERIFY2(releaseWorkflow.contains(QStringLiteral("-DKEEPASSXC_BUILD_TYPE=")),
                 "qafl-release.yml must pass -DKEEPASSXC_BUILD_TYPE= to CMake");
        QVERIFY2(releaseWorkflow.contains(QStringLiteral("Qafl-Browser-")),
                 "qafl-release.yml must package Qafl-Browser Chromium extension archive");

        for (const auto* rel : {"docs/design/qafl-logo/qafl.ico", "docs/design/qafl-logo/qafl-kdbx.ico"}) {
            const QFileInfo icoInfo(base.filePath(rel));
            QVERIFY2(icoInfo.exists() && icoInfo.size() > 0, rel);
        }
        const QImage smallBmp(base.filePath("share/windows/qafl-inno-small.bmp"));
        QVERIFY(!smallBmp.isNull());
        QCOMPARE(smallBmp.size(), QSize(55, 55));

        // System tray icons use Qafl's emerald-teal ق tile with clear locked vs unlocked distinction.
        const QImage trayUnlocked = icons()->trayIcon(true).pixmap(32).toImage();
        const QImage trayLocked = icons()->trayIcon(false).pixmap(32).toImage();
        QVERIFY(!trayUnlocked.isNull() && !trayLocked.isNull());
        QVERIFY(trayUnlocked != trayLocked);
        bool foundTealPixel = false;
        for (int y = 0; y < trayUnlocked.height() && !foundTealPixel; ++y) {
            for (int x = 0; x < trayUnlocked.width(); ++x) {
                const QColor px = trayUnlocked.pixelColor(x, y);
                if (px.alpha() > 200 && px.green() > 100 && px.green() > px.red() * 2 && px.blue() > 70) {
                    foundTealPixel = true;
                    break;
                }
            }
        }
        QVERIFY2(foundTealPixel, "Tray icon must use Qafl's emerald-teal ق tile");
    }

    void importPrompt()
    {
        setLanguage(QStringLiteral("en"));
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        kpxcApp->applyTheme();
        bool correct = false;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!dialog) {
                QApplication::closeAllWindows();
                return;
            }
            correct = dialog->text() == QStringLiteral("KeePassXC is on this computer. Bring its settings over?")
                      && dialog->buttons().size() == 2 && dialog->defaultButton()->text() == "Start fresh"
                      && saveShot(*dialog, QStringLiteral("import-prompt.png"));
            dialog->defaultButton()->click();
        });
        QVERIFY(!Application::confirmLegacySettingsImport());
        QVERIFY(correct);
    }

private:
    Q_INVOKABLE void captureUrl(const QUrl& url)
    {
        m_openedUrl = url;
    }

    std::unique_ptr<MainWindow> m_window;
    std::vector<std::unique_ptr<MainWindow>> m_helpWindows;
    QUrl m_openedUrl;
};

int main(int argc, char** argv)
{
    QTemporaryDir settings;
    if (!settings.isValid()) {
        return 1;
    }
    qputenv("KPXC_CONFIG", QFile::encodeName(settings.filePath("roaming/keepassxc.ini")));
    qputenv("KPXC_CONFIG_LOCAL", QFile::encodeName(settings.filePath("local/keepassxc.ini")));
    QStandardPaths::setTestModeEnabled(true);
    Application app(argc, argv, QStringLiteral("Qafl"));
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    Config::createConfigFromFile(settings.filePath("roaming/keepassxc.ini"), settings.filePath("local/keepassxc.ini"));
    TestQaflBrand test;
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflBrand.moc"
