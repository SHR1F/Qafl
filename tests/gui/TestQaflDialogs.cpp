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
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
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
#include "gui/wizard/ImportWizard.h"

#include <QAbstractAnimation>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessible>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QGroupBox>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleOptionGroupBox>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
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

    QString writeCsvFixture(const QTemporaryDir& dir, const QString& secretToken)
    {
        const QString path = dir.filePath(QStringLiteral("import-fixture.csv"));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            return {};
        }
        const QString csv = QStringLiteral(
            "Group,Title,Username,Password,URL,Notes\n"
            "Work,Acme Portal,alice@acme.example,%1-pass-1,https://acme.example,Recovery %1-note-1\n"
            "Personal,Cedar Bank,bob.smith,%1-pass-2,https://cedarbank.example,Pin %1-note-2\n"
            "Social,Forum Login,carol,%1-pass-3,https://forum.example,Memo %1-note-3\n")
                                .arg(secretToken);
        file.write(csv.toUtf8());
        file.close();
        return path;
    }

    QStringList describeImportedEntries(const QSharedPointer<Database>& db)
    {
        QStringList rows;
        if (!db || !db->rootGroup()) {
            return rows;
        }
        for (const auto* entry : db->rootGroup()->entriesRecursive()) {
            rows << QStringLiteral("%1|%2|%3|%4|%5|%6|%7")
                        .arg(entry->group() ? entry->group()->name() : QString{},
                             entry->title(),
                             entry->username(),
                             entry->password(),
                             entry->url(),
                             entry->notes(),
                             entry->tags());
        }
        rows.sort();
        return rows;
    }

    void verifyTokenAbsentFromWizard(QWidget& root, const QString& token)
    {
        QList<QObject*> objects = root.findChildren<QObject*>();
        objects.append(&root);
        for (QObject* object : objects) {
            for (const auto& name : object->dynamicPropertyNames()) {
                QVERIFY2(!object->property(name.constData()).toString().contains(token), name.constData());
            }
            if (object->isWidgetType()) {
                for (const char* prop : {"objectName", "text", "toolTip", "statusTip", "whatsThis", "accessibleName",
                                         "accessibleDescription", "windowTitle", "placeholderText", "plainText"}) {
                    const auto context = QByteArray(object->metaObject()->className()) + "::" + prop;
                    QVERIFY2(!object->property(prop).toString().contains(token), context.constData());
                }
                auto* widget = qobject_cast<QWidget*>(object);
                if (auto* info = QAccessible::queryAccessibleInterface(widget)) {
                    for (auto role : {QAccessible::Name, QAccessible::Description, QAccessible::Help, QAccessible::Value}) {
                        QVERIFY2(!info->text(role).contains(token), widget->objectName().toUtf8().constData());
                    }
                    if (auto* table = info->tableInterface()) {
                        for (int r = 0; r < table->rowCount(); ++r) {
                            for (int c = 0; c < table->columnCount(); ++c) {
                                if (auto* cell = table->cellAt(r, c)) {
                                    for (auto role : {QAccessible::Name, QAccessible::Description, QAccessible::Help,
                                                      QAccessible::Value}) {
                                        QVERIFY2(!cell->text(role).contains(token),
                                                 qPrintable(QStringLiteral("accessible cell (%1,%2)").arg(r).arg(c)));
                                    }
                                }
                            }
                        }
                    }
                }
                if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                    for (int i = 0; i < combo->count(); ++i) {
                        QVERIFY2(!combo->itemText(i).contains(token), combo->objectName().toUtf8().constData());
                    }
                }
                if (auto* view = qobject_cast<QAbstractItemView*>(widget); view && view->model()) {
                    const auto* model = view->model();
                    for (int r = 0; r < model->rowCount(); ++r) {
                        for (int c = 0; c < model->columnCount(); ++c) {
                            const QModelIndex idx = model->index(r, c);
                            for (int role : {Qt::DisplayRole, Qt::ToolTipRole, Qt::StatusTipRole, Qt::WhatsThisRole,
                                             Qt::AccessibleTextRole, Qt::AccessibleDescriptionRole}) {
                                QVERIFY2(!idx.data(role).toString().contains(token),
                                         qPrintable(QStringLiteral("model cell (%1,%2) role %3").arg(r).arg(c).arg(role)));
                            }
                        }
                    }
                }
            }
        }
    }

    void verifyVisibleControlsAccessible(QWidget& page)
    {
        for (auto* widget : page.findChildren<QWidget*>()) {
            if (!widget->isVisibleTo(&page) || !widget->isEnabled()
                || widget->objectName().startsWith(QLatin1String("qt_"))
                || qobject_cast<QHeaderView*>(widget)) {
                continue;
            }
            const bool interactive = qobject_cast<QAbstractButton*>(widget) || qobject_cast<QLineEdit*>(widget)
                || qobject_cast<QComboBox*>(widget) || qobject_cast<QAbstractItemView*>(widget)
                || qobject_cast<QSpinBox*>(widget) || qobject_cast<QPlainTextEdit*>(widget);
            if (!interactive) {
                continue;
            }
            QString name = widget->accessibleName();
            if (name.isEmpty()) {
                if (auto* info = QAccessible::queryAccessibleInterface(widget)) {
                    name = info->text(QAccessible::Name);
                }
            }
            if (name.isEmpty()) {
                if (auto* btn = qobject_cast<QAbstractButton*>(widget)) {
                    name = btn->text();
                }
            }
            QVERIFY2(!name.trimmed().isEmpty(),
                     qPrintable(QStringLiteral("Missing accessible name on %1 (%2)")
                                    .arg(QLatin1String(widget->metaObject()->className()), widget->objectName())));
        }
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

    void generatorAndSettingsAreInstant()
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
        for (auto animation : animations) {
            QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        }
        QVERIFY(!field->findChild<QAbstractAnimation*>());
        QVERIFY(!field->graphicsEffect());

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.show();
        auto stack = settings.findChild<QStackedWidget*>("stackedWidget");
        settings.setCurrentPage(1);
        QCOMPARE(stack->currentIndex(), 1);
        QVERIFY(!stack->findChild<QAbstractAnimation*>());
        QVERIFY(!stack->graphicsEffect());
    }

    void importSourceTilesAndKeyboard()
    {
        applyTheme("light");
        ImportWizard wizard;
        wizard.show();
        QCoreApplication::processEvents();

        QCOMPARE(wizard.pageIds(), (QList<int>{0, 1, 2}));
        QCOMPARE(wizard.currentId(), 0);
        QCOMPARE(wizard.currentPage()->findChild<QLabel*>("qaflStepLabel")->text(), QStringLiteral("Step 1 of 3"));
        QCOMPARE(wizard.currentPage()->findChild<QLabel*>("qaflStepTitle")->text(),
                 QStringLiteral("Where are your passwords now?"));
        verifyVisibleControlsAccessible(*wizard.currentPage());

        auto* typeList = wizard.page(1)->findChild<QListWidget*>("importTypeList");
        QVERIFY(typeList);
        QVERIFY(typeList->isHidden());

        const QList<std::pair<QString, ImportWizard::ImportType>> expected{
            {QStringLiteral("qaflImportTile_1pux"), ImportWizard::IMPORT_OPUX},
            {QStringLiteral("qaflImportTile_opvault"), ImportWizard::IMPORT_OPVAULT},
            {QStringLiteral("qaflImportTile_bitwarden"), ImportWizard::IMPORT_BITWARDEN},
            {QStringLiteral("qaflImportTile_protonpass"), ImportWizard::IMPORT_PROTONPASS},
            {QStringLiteral("qaflImportTile_chrome"), ImportWizard::IMPORT_CSV},
            {QStringLiteral("qaflImportTile_edge"), ImportWizard::IMPORT_CSV},
            {QStringLiteral("qaflImportTile_firefox"), ImportWizard::IMPORT_CSV},
            {QStringLiteral("qaflImportTile_safari"), ImportWizard::IMPORT_CSV},
            {QStringLiteral("qaflImportTile_keepass1"), ImportWizard::IMPORT_KEEPASS1},
            {QStringLiteral("qaflImportTile_remote"), ImportWizard::IMPORT_REMOTE},
            {QStringLiteral("qaflImportTile_other"), ImportWizard::IMPORT_CSV},
        };

        for (const auto& entry : expected) {
            auto* tile = wizard.currentPage()->findChild<QAbstractButton*>(entry.first);
            QVERIFY2(tile, qPrintable(entry.first));
            QCOMPARE(tile->height(), 64);
            QVERIFY(!tile->accessibleName().isEmpty());
            tile->click();
            QCoreApplication::processEvents();
            QVERIFY(tile->isChecked());
            QVERIFY(typeList->currentItem());
            QCOMPARE(typeList->currentItem()->data(Qt::UserRole).toInt(), static_cast<int>(entry.second));
            QCOMPARE(wizard.field("ImportType").toInt(), static_cast<int>(entry.second));
        }

        // Arrow navigation moves between tiles and Enter continues to Step 2.
        auto* firstTile = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_1pux");
        auto* secondTile = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_opvault");
        auto* thirdTile = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_bitwarden");
        auto* fourthTile = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_protonpass");
        firstTile->click();
        firstTile->setFocus();
        QTest::keyClick(firstTile, Qt::Key_Right);
        QVERIFY(secondTile->isChecked());
        QTest::keyClick(secondTile, Qt::Key_Down);
        QVERIFY(fourthTile->isChecked());
        QTest::keyClick(fourthTile, Qt::Key_Left);
        QVERIFY(thirdTile->isChecked());
        QTest::keyClick(thirdTile, Qt::Key_Up);
        QVERIFY(firstTile->isChecked());
        QTest::keyClick(firstTile, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(wizard.currentId(), 1);
        QCOMPARE(wizard.currentPage()->findChild<QLabel*>("qaflStepLabel")->text(), QStringLiteral("Step 2 of 3"));
        QCOMPARE(wizard.currentPage()->findChild<QLabel*>("qaflStepTitle")->text(),
                 QStringLiteral("Export from 1Password"));

        // Double-click on a tile selects its format and continues.
        wizard.back();
        QCoreApplication::processEvents();
        QCOMPARE(wizard.currentId(), 0);
        auto* firefoxTile = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_firefox");
        QTest::mouseDClick(firefoxTile, Qt::LeftButton);
        QCoreApplication::processEvents();
        QCOMPARE(wizard.currentId(), 1);
        QCOMPARE(wizard.field("ImportType").toInt(), static_cast<int>(ImportWizard::IMPORT_CSV));
        QCOMPARE(wizard.currentPage()->findChild<QLabel*>("qaflStepTitle")->text(), QStringLiteral("Export from Firefox"));
        wizard.reject();
    }

    void importContinueRequiresFileAndEscCancels()
    {
        applyTheme("light");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString csvPath = writeCsvFixture(dir, QStringLiteral("QAFL-ESC-TOKEN-4411"));
        QVERIFY(!csvPath.isEmpty());

        // Step 1 Esc cancels without changes (even when a tile has focus).
        {
            ImportWizard wizard;
            wizard.show();
            QCoreApplication::processEvents();
            auto* firstTile = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_1pux");
            QVERIFY(firstTile);
            firstTile->setFocus();
            QTest::keyClick(firstTile, Qt::Key_Escape);
            QCoreApplication::processEvents();
            QCOMPARE(wizard.result(), static_cast<int>(QDialog::Rejected));
            QVERIFY(wizard.database().isNull());
        }

        // Step 2 Continue stays disabled until a file is chosen; Esc cancels.
        {
            ImportWizard wizard;
            wizard.show();
            QCoreApplication::processEvents();
            wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_chrome")->click();
            wizard.next();
            QCoreApplication::processEvents();
            QCOMPARE(wizard.currentId(), 1);
            verifyVisibleControlsAccessible(*wizard.currentPage());

            auto* warning = wizard.currentPage()->findChild<QLabel*>("qaflImportWarningText");
            QVERIFY(warning && warning->isVisible());
            QCOMPARE(warning->text(),
                     QStringLiteral("Export files are not encrypted. Delete the file after importing."));

            auto* nextBtn = wizard.button(QWizard::NextButton);
            QCOMPARE(nextBtn->text(), QStringLiteral("Continue"));
            QVERIFY(!nextBtn->isEnabled());

            auto* fileEdit = wizard.currentPage()->findChild<QLineEdit*>("importFileEdit");
            QVERIFY(fileEdit);
            QVERIFY(fileEdit->height() >= 40);
            fileEdit->setText(csvPath);
            QCoreApplication::processEvents();
            QVERIFY(nextBtn->isEnabled());

            // Advance to Step 3 and cancel with Esc without producing a database.
            wizard.next();
            QCoreApplication::processEvents();
            QCOMPARE(wizard.currentId(), 2);
            QTest::keyClick(&wizard, Qt::Key_Escape);
            QCoreApplication::processEvents();
            QCOMPARE(wizard.result(), static_cast<int>(QDialog::Rejected));
            QVERIFY(wizard.database().isNull());
        }

        // Remote vault requires a download command before Continue is enabled.
        {
            ImportWizard wizard;
            wizard.show();
            QCoreApplication::processEvents();
            wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_remote")->click();
            wizard.next();
            QCoreApplication::processEvents();
            QCOMPARE(wizard.currentId(), 1);
            QVERIFY(!wizard.button(QWizard::NextButton)->isEnabled());
            wizard.currentPage()->findChild<QLineEdit*>("downloadCommand")->setText(QStringLiteral("scp host:db.kdbx {TEMP_DATABASE}"));
            QCoreApplication::processEvents();
            QVERIFY(wizard.button(QWizard::NextButton)->isEnabled());
            wizard.reject();
        }
    }

    void importCsvParityAndSecretSafety()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString plantedToken = QStringLiteral("QAFL-SECRET-TOKEN-918273");
        const QString csvPath = writeCsvFixture(dir, plantedToken);
        QVERIFY(!csvPath.isEmpty());

        // Classic theme: upstream 2-page wizard unchanged.
        QStringList classicEntries;
        {
            applyTheme("classic");
            ImportWizard classic;
            classic.show();
            QCoreApplication::processEvents();
            QCOMPARE(classic.pageIds(), (QList<int>{0, 1}));
            QVERIFY(!classic.findChild<QLabel*>("qaflStepLabel"));
            QVERIFY(!classic.findChild<QAbstractButton*>("qaflImportTile_chrome"));
            auto* typeList = classic.currentPage()->findChild<QListWidget*>("importTypeList");
            QVERIFY(typeList && typeList->isVisible());
            classic.currentPage()->findChild<QLineEdit*>("importFileEdit")->setText(csvPath);
            QCoreApplication::processEvents();
            classic.next();
            QCoreApplication::processEvents();
            QCOMPARE(classic.currentId(), 1);
            classic.accept();
            QCOMPARE(classic.result(), static_cast<int>(QDialog::Accepted));
            QVERIFY(classic.database());
            classicEntries = describeImportedEntries(classic.database());
            QCOMPARE(classicEntries.size(), 3);
        }

        // Qafl Light theme: 3 steps, identical imported entries, and planted secret token never leaks.
        {
            applyTheme("light");
            ImportWizard wizard;
            wizard.show();
            QCoreApplication::processEvents();
            QCOMPARE(wizard.pageIds(), (QList<int>{0, 1, 2}));
            verifyTokenAbsentFromWizard(wizard, plantedToken);

            wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_other")->click();
            wizard.next();
            QCoreApplication::processEvents();
            QCOMPARE(wizard.currentId(), 1);
            wizard.currentPage()->findChild<QLineEdit*>("importFileEdit")->setText(csvPath);
            QCoreApplication::processEvents();
            verifyTokenAbsentFromWizard(wizard, plantedToken);

            wizard.next();
            QCoreApplication::processEvents();
            QCOMPARE(wizard.currentId(), 2);
            QCOMPARE(wizard.currentPage()->findChild<QLabel*>("qaflStepLabel")->text(), QStringLiteral("Step 3 of 3"));
            QCOMPARE(wizard.currentPage()->findChild<QLabel*>("qaflStepTitle")->text(), QStringLiteral("Review"));
            QCOMPARE(wizard.button(QWizard::FinishButton)->text(), QStringLiteral("Import"));
            QVERIFY(wizard.currentPage()->findChild<QLabel*>("qaflImportCountLabel")->text().contains(QStringLiteral("3")));
            verifyVisibleControlsAccessible(*wizard.currentPage());

            auto* table = wizard.currentPage()->findChild<QTableView*>("tableViewFields");
            QVERIFY(table && table->isVisible());
            QCOMPARE(table->model()->rowCount(), 3);
            QCOMPARE(table->verticalHeader()->defaultSectionSize(), 40);
            QCOMPARE(table->rowHeight(0), 40);
            QVERIFY(!table->showGrid());

            // Planted token must never appear in any visible text, tooltip, model cell, or accessible text.
            verifyTokenAbsentFromWizard(wizard, plantedToken);

            // Expanding CSV options must still never expose the planted token.
            auto* csvToggle = wizard.currentPage()->findChild<QPushButton*>("qaflCsvOptionsToggle");
            QVERIFY(csvToggle && csvToggle->isVisible());
            csvToggle->click();
            QCoreApplication::processEvents();
            verifyTokenAbsentFromWizard(wizard, plantedToken);
            verifyNoRunningAnimations();

            // Finish and compare imported database entries with classic import.
            wizard.accept();
            QCOMPARE(wizard.result(), static_cast<int>(QDialog::Accepted));
            auto db = wizard.database();
            QVERIFY(db);
            QCOMPARE(wizard.importIntoType(), ImportWizard::NEW_DATABASE);
            const QStringList qaflEntries = describeImportedEntries(db);
            QCOMPARE(qaflEntries.size(), 3);
            QCOMPARE(qaflEntries, classicEntries);
            QVERIFY(qaflEntries.first().contains(plantedToken));
        }
    }

    void importRtlMirroring()
    {
        applyTheme("light");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString csvPath = writeCsvFixture(dir, QStringLiteral("QAFL-RTL-TOKEN-7788"));
        QVERIFY(!csvPath.isEmpty());

        ImportWizard wizard;
        wizard.setLayoutDirection(Qt::RightToLeft);
        wizard.show();
        QCoreApplication::processEvents();

        auto* tile0 = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_1pux");
        auto* tile1 = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_opvault");
        QVERIFY(tile0 && tile1);
        QVERIFY(tile0->mapTo(&wizard, QPoint()).x() > tile1->mapTo(&wizard, QPoint()).x());

        // In RTL, Left arrow moves from column 0 (right) to column 1 (left).
        tile0->click();
        tile0->setFocus();
        QTest::keyClick(tile0, Qt::Key_Left);
        QVERIFY(tile1->isChecked());

        wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_chrome")->click();
        wizard.next();
        QCoreApplication::processEvents();
        auto* fileEdit = wizard.currentPage()->findChild<QLineEdit*>("importFileEdit");
        QVERIFY(fileEdit);
        QCOMPARE(fileEdit->layoutDirection(), Qt::LeftToRight);
        fileEdit->setText(csvPath);
        QCoreApplication::processEvents();

        wizard.next();
        QCoreApplication::processEvents();
        auto* table = wizard.currentPage()->findChild<QTableView*>("tableViewFields");
        QVERIFY(table);
        QCOMPARE(table->layoutDirection(), Qt::RightToLeft);
        wizard.reject();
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

        QTemporaryDir importDir;
        QVERIFY(importDir.isValid());
        const QString csvPath = writeCsvFixture(importDir, QStringLiteral("QAFL-SHOT-SECRET-5599"));
        QVERIFY(!csvPath.isEmpty());

        applyTheme("light");
        generatorShot("generator-light.png", false, false, Qt::LeftToRight);
        generatorShot("generator-passphrase-light.png", true, true, Qt::LeftToRight);
        settingsShot("settings-general-light.png", 0, Qt::LeftToRight);
        settingsShot("settings-security-light.png", 1, Qt::LeftToRight);
        {
            ImportWizard wizard;
            wizard.show();
            QVERIFY(takeShot(wizard, "import-sources-light.png"));
            wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_chrome")->click();
            wizard.next();
            QCoreApplication::processEvents();
            QVERIFY(takeShot(wizard, "import-file-light.png"));
            wizard.currentPage()->findChild<QLineEdit*>("importFileEdit")->setText(csvPath);
            QCoreApplication::processEvents();
            wizard.next();
            QCoreApplication::processEvents();
            QVERIFY(takeShot(wizard, "import-review-light.png"));
            wizard.reject();
        }
        applyTheme("dark");
        generatorShot("generator-dark.png", false, false, Qt::LeftToRight);
        settingsShot("settings-dark.png", 0, Qt::LeftToRight);
        {
            ImportWizard wizard;
            wizard.show();
            QVERIFY(takeShot(wizard, "import-sources-dark.png"));
            wizard.reject();
        }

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
        {
            ImportWizard wizard;
            wizard.setLayoutDirection(Qt::RightToLeft);
            wizard.show();
            QVERIFY(takeShot(wizard, "import-sources-ar.png"));
            wizard.reject();
        }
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

