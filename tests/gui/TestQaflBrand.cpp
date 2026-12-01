#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "gui/AboutDialog.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/DatabaseOpenDialog.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"

#include <QAbstractButton>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>
#include <QStyleOptionTitleBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTranslator>

#include <memory>

namespace
{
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
    }

    bool saveShot(QWidget& widget, const QString& filename)
    {
        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (directory.isEmpty()) {
            return true;
        }
        const auto client = widget.grab();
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
        return QDir().mkpath(directory) && shot.save(QDir(directory).filePath(filename));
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
        for (const auto* scenario : {"copy", "decline", "existing-roaming", "existing-local", "failure", "no-source"}) {
            QTest::newRow(scenario) << QString::fromLatin1(scenario);
        }
    }

    void importSettings()
    {
        QFETCH(QString, scenario);
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto legacy = qMakePair(fixture.filePath("roaming/KeePassXC"), fixture.filePath("local/KeePassXC"));
        const auto qafl = qMakePair(fixture.filePath("roaming/Qafl"), fixture.filePath("local/Qafl"));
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
        } else if (scenario == "failure") {
            QVERIFY(writeFile(qafl.second, "not a directory"));
        }
        int prompts = 0;
        const auto confirm = [&] {
            ++prompts;
            return scenario != "decline";
        };
        QCOMPARE(Config::importLegacySettings(legacy, qafl, confirm), scenario != "failure");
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
        QVERIFY(Config::importLegacySettings(legacy, qafl, confirm));
        const bool expectsPrompt = scenario == "copy" || scenario == "decline" || scenario == "failure";
        QCOMPARE(prompts, expectsPrompt ? 1 : 0);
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
        for (const int size : {16, 24, 32, 48}) {
            const auto asset = size <= 24 ? ":/qafl-brand/qafl-app-small.svg" : ":/qafl-brand/qafl-app.svg";
            const auto rendered = icon.pixmap(size).toImage();
            QVERIFY(!rendered.isNull());
            QCOMPARE(rendered, QIcon(QString::fromLatin1(asset)).pixmap(size).toImage());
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
            QCOMPARE(unlock.windowTitle(), QStringLiteral("Unlock Database - Qafl"));
        }
        if (theme != "classic") {
            QVERIFY(saveShot(window, language == "ar" ? "main-rtl.png" : QString("main-%1.png").arg(theme)));
        }
        if (language == "en" && theme != "classic") {
            AboutDialog about(&window);
            about.setAttribute(Qt::WA_DeleteOnClose, false);
            QCOMPARE(about.windowTitle(), QStringLiteral("About Qafl"));
            QVERIFY(about.findChild<QLabel*>("label_2")->text().contains(QStringLiteral("Based on KeePassXC")));
            about.show();
            QApplication::processEvents();
            const auto path = theme == "dark" ? ":/qafl-brand/qafl-wordmark-dark.svg"
                                              : ":/qafl-brand/qafl-wordmark-light.svg";
            const auto logo = about.findChild<QLabel*>("iconLabel");
            QCOMPARE(logo->pixmap().toImage(),
                     QIcon(QString::fromLatin1(path)).pixmap(logo->minimumSize(), about.devicePixelRatioF()).toImage());
            QVERIFY(saveShot(about, QString("about-%1.png").arg(theme)));
        }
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
            correct = dialog->text() == QStringLiteral("Import settings from KeePassXC?")
                      && dialog->buttons().size() == 2 && dialog->defaultButton()->text() == "Start fresh"
                      && saveShot(*dialog, QStringLiteral("import-prompt.png"));
            dialog->defaultButton()->click();
        });
        QVERIFY(!Application::confirmLegacySettingsImport());
        QVERIFY(correct);
    }

private:
    std::unique_ptr<MainWindow> m_window;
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
