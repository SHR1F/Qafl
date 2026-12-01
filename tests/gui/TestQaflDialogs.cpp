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
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/PasswordWidget.h"
#include "gui/ShortcutSettingsPage.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractAnimation>
#include <QAccessible>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QGroupBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleOptionGroupBox>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QTest>
#include <QTranslator>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace
{
    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
    }

    QVariantMap generatorOptions(PasswordGeneratorWidget& generator)
    {
        QVariantMap options;
        for (auto button : generator.findChildren<QAbstractButton*>()) {
            if (button->isCheckable() && !button->objectName().isEmpty()) {
                options.insert(button->objectName(), button->isChecked());
            }
        }
        for (auto spin : generator.findChildren<QSpinBox*>()) {
            options.insert(spin->objectName(), spin->value());
        }
        for (auto slider : generator.findChildren<QSlider*>()) {
            options.insert(slider->objectName(), slider->value());
        }
        for (auto combo : generator.findChildren<QComboBox*>()) {
            options.insert(combo->objectName(), combo->currentData());
        }
        for (auto name : {"editWordSeparator", "editAdditionalChars", "editExcludedChars"}) {
            options.insert(name, generator.findChild<QLineEdit*>(name)->text());
        }
        options.insert("tabWidget", generator.findChild<QTabWidget*>("tabWidget")->currentIndex());
        return options;
    }

    QMap<Config::ConfigKey, QVariant> generatorConfig()
    {
        QMap<Config::ConfigKey, QVariant> values;
        for (int key = Config::PasswordGenerator_LowerCase; key <= Config::PasswordGenerator_Type; ++key) {
            auto configKey = static_cast<Config::ConfigKey>(key);
            values.insert(configKey, config()->get(configKey));
        }
        return values;
    }

    void restoreConfig(const QMap<Config::ConfigKey, QVariant>& values)
    {
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            config()->set(it.key(), it.value());
        }
    }

    void verifyPasswordConfinement(PasswordGeneratorWidget& generator)
    {
        const auto password = generator.getGeneratedPassword();
        QVERIFY(!password.isEmpty());
        const auto field = generator.findChild<PasswordWidget*>("editNewPassword");
        const auto line = field->findChild<QLineEdit*>("passwordEdit");
        QVERIFY(line->text() == password);

        for (auto object : generator.findChildren<QObject*>()) {
            if (object != line && (object->isWidgetType() || qobject_cast<QAction*>(object))) {
                for (auto name : {"objectName", "text", "toolTip", "statusTip", "whatsThis", "accessibleName",
                                  "accessibleDescription", "windowTitle"}) {
                    // PasswordWidget's existing text property delegates to the line edit.
                    if (object == field && qstrcmp(name, "text") == 0) {
                        continue;
                    }
                    const auto context = QByteArray(object->metaObject()->className()) + "::" + name;
                    QVERIFY2(!object->property(name).toString().contains(password), context.constData());
                }
                if (auto widget = qobject_cast<QWidget*>(object)) {
                    if (auto info = QAccessible::queryAccessibleInterface(widget)) {
                        for (auto role : {QAccessible::Name, QAccessible::Description, QAccessible::Help,
                                          QAccessible::Value}) {
                            if (object != field || role != QAccessible::Value) {
                                QVERIFY(!info->text(role).contains(password));
                            }
                        }
                    }
                }
            }
            for (const auto& name : object->dynamicPropertyNames()) {
                QVERIFY(!object->property(name).toString().contains(password));
            }
        }
        for (const auto& name : generator.dynamicPropertyNames()) {
            QVERIFY(!generator.property(name).toString().contains(password));
        }
    }

    void verifyNoRunningAnimations()
    {
        QVERIFY(!Qafl::Motion::enabled());
        for (auto animation : qApp->findChildren<QAbstractAnimation*>()) {
            QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        }
        for (auto topLevel : QApplication::topLevelWidgets()) {
            for (auto animation : topLevel->findChildren<QAbstractAnimation*>()) {
                QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
            }
        }
    }

    QList<QMap<QString, bool>> settingsControls(QStackedWidget* stack)
    {
        QList<QMap<QString, bool>> pages;
        for (int i = 0; i < stack->count(); ++i) {
            QMap<QString, bool> page;
            for (auto widget : stack->widget(i)->findChildren<QWidget*>()) {
                const auto name = widget->objectName();
                // These controls predate the dialog restyling and already exist only in Qafl.
                if (!name.isEmpty() && !name.startsWith("qt_") && !name.startsWith("qafl")) {
                    page.insert(name, widget->isEnabled());
                }
            }
            pages.append(page);
        }
        return pages;
    }

    bool takeShot(QWidget& dialog, const QString& name)
    {
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        QCoreApplication::processEvents();
        return (directory.exists() || QDir().mkpath(directory.absolutePath()))
            && dialog.grab().save(directory.filePath(name));
    }
} // namespace

class TestQaflDialogs : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY2(m_configFile.open(), qPrintable(m_configFile.errorString()));
        m_configFile.close();
        Config::createConfigFromFile(m_configFile.fileName(), m_configFile.fileName());
    }

    void generatorParity()
    {
        const auto defaults = generatorConfig();
        const auto restore = qScopeGuard([&] { restoreConfig(defaults); });
        applyTheme("classic");
        PasswordGeneratorWidget classic;
        const auto classicDefaults = generatorOptions(classic);
        const auto classicLoaded = generatorConfig();
        QVERIFY(!classic.findChild<QLineEdit*>("passwordEdit")->property("qaflGeneratorText").isValid());
        QCOMPARE(classic.findChild<QProgressBar*>("entropyProgressBar")->maximumHeight(), 5);

        restoreConfig(defaults);
        applyTheme("light");
        PasswordGeneratorWidget qafl;
        QCOMPARE(generatorOptions(qafl), classicDefaults);
        QCOMPARE(generatorConfig(), classicLoaded);

        const QMap<Config::ConfigKey, QVariant> configured{{Config::PasswordGenerator_Length, 36},
                                                           {Config::PasswordGenerator_AdvancedMode, true},
                                                           {Config::PasswordGenerator_SpecialChars, false},
                                                           {Config::PasswordGenerator_Logograms, false},
                                                           {Config::PasswordGenerator_LowerCase, true},
                                                           {Config::PasswordGenerator_UpperCase, true},
                                                           {Config::PasswordGenerator_Numbers, true},
                                                           {Config::PasswordGenerator_EnsureEvery, true}};
        QVariantMap classicOptions;
        auto checkGenerator = [&](PasswordGeneratorWidget& generator, bool themed) {
            const auto before = generatorConfig();
            const auto options = generatorOptions(generator);
            if (themed) {
                QCOMPARE(options, classicOptions);
            } else {
                classicOptions = options;
            }
            QCOMPARE(options.value("spinBoxLength").toInt(), 36);
            QVERIFY(options.value("checkBoxEnsureEvery").toBool());
            QVERIFY(!options.value("checkBoxSpecialChars").toBool());
            auto verifyOutput = [&] {
                const auto password = generator.getGeneratedPassword();
                QCOMPARE(password.size(), 36);
                const QRegularExpression allowed("^[a-zA-Z0-9]+$");
                QVERIFY(allowed.match(password).hasMatch());
                for (auto pattern : {"[a-z]", "[A-Z]", "[0-9]"}) {
                    QVERIFY(QRegularExpression(pattern).match(password).hasMatch());
                }
            };
            verifyOutput();
            const auto first = generator.getGeneratedPassword();
            generator.findChild<QPushButton*>("buttonGenerate")->click();
            verifyOutput();
            QVERIFY(first != generator.getGeneratedPassword());
            QCOMPARE(generatorOptions(generator), options);
            QCOMPARE(generatorConfig(), before);
            verifyPasswordConfinement(generator);
        };

        restoreConfig(defaults);
        restoreConfig(configured);
        applyTheme("classic");
        PasswordGeneratorWidget classicConfigured;
        checkGenerator(classicConfigured, false);
        restoreConfig(defaults);
        restoreConfig(configured);
        applyTheme("light");
        auto popup = std::unique_ptr<PasswordGeneratorWidget>(PasswordGeneratorWidget::popupGenerator());
        checkGenerator(*popup, true);
        QVERIFY(!popup->isPasswordVisible());
        QVERIFY(popup->findChild<QWidget*>("advancedContainer")->isVisible());
        QCOMPARE(popup->findChild<QProgressBar*>("entropyProgressBar")->height(), 6);
        auto apply = popup->findChild<QPushButton*>("buttonApply");
        QCOMPARE(apply->property("qaflDialogAction").toString(), QString("primary"));
        auto tabs = popup->findChild<QTabWidget*>("tabWidget");
        tabs->setCurrentIndex(PasswordGeneratorWidget::Diceware);
        QCoreApplication::processEvents();
        auto wordCase = popup->findChild<QComboBox*>("wordCaseComboBox");
        const auto passphrasePage = tabs->currentWidget();
        QVERIFY(passphrasePage->rect().contains(QRect(wordCase->mapTo(passphrasePage, QPoint()), wordCase->size())));

        qafl.setStandaloneMode(true);
        qafl.show();
        auto copy = qafl.findChild<QPushButton*>("buttonCopy");
        QCOMPARE(copy->property("qaflDialogAction").toString(), QString("primary"));
        QVERIFY(qafl.isPasswordVisible());
        verifyNoRunningAnimations();
    }

    void generatorCopyUsesExistingButton()
    {
        const auto oldClear = config()->get(Config::Security_ClearClipboard);
        const auto oldTimeout = config()->get(Config::Security_ClearClipboardTimeout);
        const auto restore = qScopeGuard([&] {
            clipboard()->clearCopiedText();
            config()->set(Config::Security_ClearClipboard, oldClear);
            config()->set(Config::Security_ClearClipboardTimeout, oldTimeout);
        });
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 17);
        applyTheme("light");
        PasswordGeneratorWidget generator;
        auto copy = generator.findChild<QPushButton*>("buttonCopy");
        QVERIFY(copy->isEnabled());
        QSignalSpy countdown(clipboard(), &Clipboard::updateCountdown);
        copy->click();
        QCOMPARE(countdown.count(), 1);
        QCOMPARE(countdown.first().first().toInt(), 100);
        QCOMPARE(clipboard()->secondsToClear(), 17);
    }

    void settingsParity()
    {
        const QMap<Config::ConfigKey, QVariant> previous{
            {Config::OpenPreviousDatabasesOnStartup, config()->get(Config::OpenPreviousDatabasesOnStartup)},
            {Config::Security_ClearSearch, config()->get(Config::Security_ClearSearch)}};
        const auto restore = qScopeGuard([&] { restoreConfig(previous); });
        QList<QMap<QString, bool>> classicControls;
        for (const QString& theme : {QStringLiteral("classic"), QStringLiteral("light")}) {
            // These tests exercise UI writes, with a fixture that already has the current
            // config version so creating it doesn't first run the migration writer.
            QTemporaryFile fixture(QDir::temp().filePath("qafl-dialog-settings-XXXXXX.ini"));
            QVERIFY2(fixture.open(), qPrintable(fixture.errorString()));
            const auto ini = QByteArray("[General]\nConfigVersion=2\n[GUI]\nApplicationTheme=") + theme.toUtf8()
                + '\n';
            QCOMPARE(fixture.write(ini), ini.size());
            fixture.close();
            Config::createConfigFromFile(fixture.fileName(), fixture.fileName());
            applyTheme(theme);
            restoreConfig(previous);
            ApplicationSettingsWidget settings;
            settings.addSettingsPage(new ShortcutSettingsPage());
            settings.loadSettings();
            settings.resize(880, 690);
            settings.show();
            QCoreApplication::processEvents();
            auto stack = settings.findChild<QStackedWidget*>("stackedWidget");
            auto categories = settings.findChild<QListWidget*>("categoryList");
            QCOMPARE(categories->count(), stack->count());
            const bool themed = theme == "light";
            if (themed) {
                QCOMPARE(settingsControls(stack), classicControls);
                QCOMPARE(categories->sizeHintForRow(0), 40);
                QVERIFY(qobject_cast<QScrollArea*>(stack->widget(stack->count() - 1))
                            ->property("qaflSettingsPage").toBool());
            } else {
                classicControls = settingsControls(stack);
                QCOMPARE(categories->sizeHintForRow(0), 96);
                QVERIFY(!stack->graphicsEffect());
            }
            for (auto group : stack->findChildren<QGroupBox*>()) {
                QCOMPARE(group->property("qaflSettingsSection").toBool(), themed);
            }

            for (int i = 0; i < categories->count(); ++i) {
                const auto row = categories->visualItemRect(categories->item(i));
                QTest::mouseClick(categories->viewport(), Qt::LeftButton, Qt::NoModifier, row.center());
                QCOMPARE(stack->currentIndex(), i);
            }
            auto general = settings.findChild<QCheckBox*>("openPreviousDatabasesOnStartupCheckBox");
            auto security = settings.findChild<QCheckBox*>("clearSearchCheckBox");
            QVERIFY(general->isEnabled());
            QVERIFY(security->isEnabled());
            general->click();
            security->click();
            QCOMPARE(general->isChecked(), !previous.value(Config::OpenPreviousDatabasesOnStartup).toBool());
            QCOMPARE(security->isChecked(), !previous.value(Config::Security_ClearSearch).toBool());
            QVERIFY2(!config()->hasAccessError(), "The settings fixture reported a config access error before saving.");
            const auto buttons = settings.findChild<QDialogButtonBox*>("buttonBox");
            buttons->button(QDialogButtonBox::Ok)->click();
            QCOMPARE(config()->get(Config::OpenPreviousDatabasesOnStartup).toBool(),
                     !previous.value(Config::OpenPreviousDatabasesOnStartup).toBool());
            QCOMPARE(config()->get(Config::Security_ClearSearch).toBool(),
                     !previous.value(Config::Security_ClearSearch).toBool());
            restoreConfig(previous);
            verifyNoRunningAnimations();
            Config::createConfigFromFile(m_configFile.fileName(), m_configFile.fileName());
        }
    }

    void settingsFlatSections()
    {
        for (const QString& theme : {QStringLiteral("light"), QStringLiteral("dark")}) {
            applyTheme(theme);
            ApplicationSettingsWidget settings;
            auto page = new QWidget;
            auto layout = new QVBoxLayout(page);
            auto section = new QGroupBox(tr("General"));
            auto checkable = new QGroupBox(tr("Security"));
            checkable->setCheckable(true);
            for (auto group : {section, checkable}) {
                auto rows = new QVBoxLayout(group);
                rows->addWidget(new QCheckBox(tr("Enabled")));
                layout->addWidget(group);
            }
            layout->addStretch();
            const int index = settings.findChild<QStackedWidget*>("stackedWidget")->count();
            settings.addPage(tr("Settings"), QIcon(), page);
            settings.setCurrentPage(index);
            settings.resize(880, 690);
            settings.show();

            for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
                settings.setLayoutDirection(direction);
                QCoreApplication::processEvents();
                QCOMPARE(section->geometry().left(), 24);
                QCOMPARE(page->width() - section->geometry().right() - 1, 24);
                QCOMPARE(checkable->y() - (section->y() + section->height()), 24);

                for (auto group : {section, checkable}) {
                    QVERIFY(group->property("qaflSettingsSection").toBool());
                    QCOMPARE(group->font().pointSizeF(), Qafl::Type::subtitle().pointSizeF());
                    QCOMPARE(group->font().weight(), QFont::DemiBold);
                    QStyleOptionGroupBox option;
                    option.initFrom(group);
                    option.text = group->title();
                    option.textAlignment = group->alignment();
                    option.subControls = QStyle::SC_GroupBoxFrame | QStyle::SC_GroupBoxLabel;
                    if (group->isCheckable()) {
                        option.subControls |= QStyle::SC_GroupBoxCheckBox;
                    }
                    const auto rect = [&](QStyle::SubControl control) {
                        return group->style()->subControlRect(QStyle::CC_GroupBox, &option, control, group);
                    };
                    const auto title = rect(QStyle::SC_GroupBoxLabel);
                    const auto indicator = group->isCheckable() ? rect(QStyle::SC_GroupBoxCheckBox) : QRect();
                    const auto heading = title.united(indicator);
                    QCOMPARE(direction == Qt::LeftToRight ? heading.left() : group->width() - heading.right() - 1,
                             0);
                    const int bodyTop = group->findChild<QCheckBox*>()->y();
                    QCOMPARE(bodyTop - heading.bottom() - 1, 8);

                    // Paint the section alone on a distinctive backing color. From the end of
                    // the title row through all four body edges, the backing must show through.
                    const QColor backing(Qt::magenta);
                    QImage rendered(group->size(), QImage::Format_ARGB32_Premultiplied);
                    rendered.fill(backing);
                    group->render(&rendered, QPoint(), QRegion(), QWidget::DrawWindowBackground);
                    const auto body = rendered.copy(rendered.rect().adjusted(0, heading.bottom() + 1, 0, 0));
                    QImage expected(body.size(), body.format());
                    expected.fill(backing);
                    QCOMPARE(body, expected);

                    if (group->isCheckable()) {
                        QVERIFY(title.top() <= indicator.center().y() && indicator.center().y() <= title.bottom());
                        QImage blankIndicator(indicator.size(), rendered.format());
                        blankIndicator.fill(backing);
                        QVERIFY(rendered.copy(indicator) != blankIndicator);
                        QSignalSpy toggled(group, &QGroupBox::toggled);
                        const bool wasChecked = group->isChecked();
                        QTest::mouseClick(group, Qt::LeftButton, Qt::NoModifier, indicator.center());
                        QCOMPARE(toggled.count(), 1);
                        QCOMPARE(group->isChecked(), !wasChecked);
                        QCOMPARE(group->findChild<QCheckBox*>()->isEnabled(), !wasChecked);
                    }
                }
            }
        }
    }

    void motionFinishes()
    {
        applyTheme("light");
        Qafl::Motion::setEnabledOverride(true);
        const auto restore = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
        PasswordGeneratorWidget generator;
        generator.setStandaloneMode(true);
        generator.show();
        auto field = generator.findChild<QLineEdit*>("passwordEdit");
        auto meter = generator.findChild<QProgressBar*>("entropyProgressBar");
        QCoreApplication::processEvents();
        QCOMPARE(field->font(), Qafl::Type::mono());
        QCOMPARE(field->layoutDirection(), Qt::LeftToRight);
        const auto firstValue = meter->value();
        generator.setPasswordLength(60);
        QVERIFY(meter->value() > firstValue);
        QVERIFY(!meter->grab().isNull());
        const auto animations = qApp->findChildren<QAbstractAnimation*>();
        QVERIFY(std::any_of(animations.cbegin(), animations.cend(), [](auto animation) {
            return animation->duration() == 180 && animation->state() == QAbstractAnimation::Running;
        }));
        auto fade = field->findChild<QAbstractAnimation*>();
        QVERIFY(fade);
        QCOMPARE(fade->duration(), 120);
        QCOMPARE(fade->state(), QAbstractAnimation::Running);
        QTRY_COMPARE(fade->state(), QAbstractAnimation::Stopped);

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.show();
        auto stack = settings.findChild<QStackedWidget*>("stackedWidget");
        settings.setCurrentPage(1);
        auto slide = stack->findChild<QAbstractAnimation*>();
        QVERIFY(slide);
        QCOMPARE(slide->duration(), 220);
        QCOMPARE(slide->state(), QAbstractAnimation::Running);
        QTRY_COMPARE(slide->state(), QAbstractAnimation::Stopped);
    }

    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QSKIP("Set QAFL_SHOT_DIR to capture generator and settings screenshots.");
        }
        auto generatorShot = [](const QString& name, bool standalone, bool passphrase, Qt::LayoutDirection direction) {
            PasswordGeneratorWidget generator;
            generator.setStandaloneMode(standalone);
            generator.setPasswordVisible(true);
            generator.setLayoutDirection(direction);
            if (passphrase) {
                generator.findChild<QTabWidget*>("tabWidget")->setCurrentIndex(PasswordGeneratorWidget::Diceware);
            }
            const int width = passphrase ? 800 : 640;
            generator.resize(width, generator.sizeHint().height());
            generator.show();
            QCoreApplication::processEvents();
            const auto footer = generator.findChild<QPushButton*>("buttonClose");
            generator.resize(width, footer->geometry().bottom() + 25);
            QVERIFY(takeShot(generator, name));
        };
        auto settingsShot = [](const QString& name, int page, Qt::LayoutDirection direction) {
            ApplicationSettingsWidget settings;
            settings.addSettingsPage(new ShortcutSettingsPage());
            settings.loadSettings();
            settings.setLayoutDirection(direction);
            settings.setCurrentPage(page);
            settings.resize(884, 734);
            settings.show();
            QVERIFY(takeShot(settings, name));
        };

        applyTheme("light");
        generatorShot("generator-light.png", false, false, Qt::LeftToRight);
        generatorShot("generator-passphrase-light.png", true, true, Qt::LeftToRight);
        settingsShot("settings-general-light.png", 0, Qt::LeftToRight);
        settingsShot("settings-security-light.png", 1, Qt::LeftToRight);
        applyTheme("dark");
        generatorShot("generator-dark.png", false, false, Qt::LeftToRight);
        settingsShot("settings-dark.png", 0, Qt::LeftToRight);

        applyTheme("light");
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators("ar");
        const auto restore = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
        });
        QVERIFY(QCoreApplication::translate("PasswordGeneratorWidget", "Password") != QLatin1String("Password"));
        generatorShot("generator-rtl.png", false, false, Qt::RightToLeft);
        settingsShot("settings-rtl.png", 0, Qt::RightToLeft);
    }

private:
    QTemporaryFile m_configFile{QDir::temp().filePath("qafl-dialogs-XXXXXX.ini")};
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setApplicationName("testqafldialogs");
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflDialogs test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflDialogs.moc"

