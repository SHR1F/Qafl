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

#include "config-keepassx.h"
#include "autotype/AutoType.h"
#include "core/Config.h"
#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Resources.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/Kdf.h"
#include "format/KeePass2.h"
#include "QaflScreenshotFont.h"
#include "QaflTextFields.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/MainWindow.h"
#include "gui/PasswordGeneratorWidget.h"
#include "quickunlock/QuickUnlockInterface.h"
#ifdef Q_OS_WIN
#include "quickunlock/WindowsHello.h"
#endif
#include "gui/MessageBox.h"
#include "gui/PasswordWidget.h"
#include "gui/ShortcutSettingsPage.h"
#include "gui/dbsettings/DatabaseSettingsDialog.h"
#include "gui/dbsettings/DatabaseSettingsWidgetEncryption.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/qafl/shell/QaflTray.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/wizard/ImportWizard.h"
#include "keys/CompositeKey.h"
#include "keys/FileKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessible>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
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
#include <QMenu>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleOptionGroupBox>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTabBar>
#include <QTest>
#include <QToolButton>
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

    bool isInteractiveControl(const QWidget* widget)
    {
        return qobject_cast<const QAbstractButton*>(widget) || qobject_cast<const QSpinBox*>(widget)
            || qobject_cast<const QComboBox*>(widget) || qobject_cast<const QLineEdit*>(widget);
    }

    // The row on Advanced that opens a page another part of the app added.
    QAbstractButton* advancedRow(ApplicationSettingsWidget& settings, const QString& name)
    {
        for (auto* row : settings.findChildren<QAbstractButton*>("qaflAdvancedMoreRow")) {
            if (row->accessibleName().startsWith(name)) {
                return row;
            }
        }
        return nullptr;
    }

    QMap<QString, bool> collectNamedControls(QWidget* root)
    {
        QMap<QString, bool> controls;
        for (auto* widget : root->findChildren<QWidget*>()) {
            // A tab bar's own scroll arrows depend on the page width, not on a setting.
            if (!isInteractiveControl(widget) || qobject_cast<QTabBar*>(widget->parentWidget())) {
                continue;
            }
            const auto name = widget->objectName();
            if (!name.isEmpty() && !name.startsWith("qt_") && !name.startsWith("qafl")) {
                controls.insert(name, widget->isEnabled());
            }
        }
        return controls;
    }

    QMap<QString, bool> collectVaultControls(QWidget* root)
    {
        QMap<QString, bool> controls;
        for (auto* widget : root->findChildren<QWidget*>()) {
            const bool relevant = isInteractiveControl(widget) || qobject_cast<const QSlider*>(widget)
                || qobject_cast<const QPlainTextEdit*>(widget) || qobject_cast<const QAbstractItemView*>(widget);
            if (!relevant || qobject_cast<QTabBar*>(widget->parentWidget())) {
                continue;
            }
            const auto name = widget->objectName();
            if (!name.isEmpty() && !name.startsWith("qt_") && !name.startsWith("qafl")) {
                controls.insert(name, widget->isEnabled());
            }
        }
        return controls;
    }

    struct VaultFixture
    {
        QSharedPointer<Database> db;
        QString keyFilePath;
    };

    VaultFixture makeVaultFixture(const QTemporaryDir& dir,
                                  const QString& passwordToken,
                                  const QString& keyFileToken,
                                  bool withKeyFile)
    {
        VaultFixture fixture;
        fixture.db = QSharedPointer<Database>::create();

        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(passwordToken));
        if (withKeyFile) {
            const QString keyDir = dir.filePath(keyFileToken);
            QDir().mkpath(keyDir);
            fixture.keyFilePath = QDir(keyDir).filePath(keyFileToken + QStringLiteral(".keyx"));
            QString error;
            if (!FileKey::create(fixture.keyFilePath, &error)) {
                qWarning("Failed to create key file: %s", qPrintable(error));
            }
            auto fileKey = QSharedPointer<FileKey>::create();
            if (!fileKey->load(fixture.keyFilePath, &error)) {
                qWarning("Failed to load key file: %s", qPrintable(error));
            }
            key->addKey(fileKey);
        }
        fixture.db->setKey(key, false, false, false);

        auto kdf = KeePass2::uuidToKdf(KeePass2::KDF_ARGON2D);
        kdf->setRounds(4);
        fixture.db->setKdf(kdf);
        fixture.db->setCipher(KeePass2::CIPHER_AES256);

        fixture.db->metadata()->setName(QStringLiteral("Personal Vault"));
        fixture.db->metadata()->setDescription(QStringLiteral("Everyday logins and notes"));
        fixture.db->metadata()->setRecycleBinEnabled(true);
        fixture.db->metadata()->customData()->set(QStringLiteral("KPXC_DECRYPTION_TIME_PREFERENCE"),
                                                  QStringLiteral("1000"));

        const QString vaultPath = dir.filePath(QStringLiteral("Personal.kdbx"));
        QFile touch(vaultPath);
        if (touch.open(QIODevice::WriteOnly)) {
            touch.close();
        }
        fixture.db->setFilePath(vaultPath);
        return fixture;
    }

    void verifyVisualTabOrder(QWidget* page, const QString& label)
    {
        QList<QWidget*> orderedControls;
        for (auto* widget : page->findChildren<QWidget*>()) {
            const bool relevant = isInteractiveControl(widget) || qobject_cast<QSlider*>(widget)
                || qobject_cast<QAbstractItemView*>(widget);
            if (!relevant || !widget->isVisible() || !widget->isEnabled() || widget->objectName().startsWith("qt_")
                || qobject_cast<QTabBar*>(widget->parentWidget())) {
                continue;
            }
            if (widget->focusPolicy() != Qt::NoFocus) {
                orderedControls.append(widget);
            }
        }
        std::sort(orderedControls.begin(), orderedControls.end(), [page](QWidget* a, QWidget* b) {
            const QPoint ca = a->mapTo(page, a->rect().center());
            const QPoint cb = b->mapTo(page, b->rect().center());
            return qAbs(ca.y() - cb.y()) > 8 ? ca.y() < cb.y() : ca.x() < cb.x();
        });
        QVERIFY2(orderedControls.size() >= 2, qPrintable(QStringLiteral("Too few controls on %1").arg(label)));
        for (int i = 0; i + 1 < orderedControls.size(); ++i) {
            QWidget* cur = orderedControls.at(i);
            QWidget* target = orderedControls.at(i + 1);
            QWidget* start = cur->focusProxy() ? cur->focusProxy() : cur;
            QWidget* targetFocus = target->focusProxy() ? target->focusProxy() : target;
            bool reached = false;
            QWidget* probe = start->nextInFocusChain();
            for (; probe && probe != start; probe = probe->nextInFocusChain()) {
                if (probe == target || probe == targetFocus) {
                    reached = true;
                    break;
                }
                if (orderedControls.contains(probe) && probe != cur) {
                    break;
                }
            }
            QVERIFY2(reached,
                     qPrintable(QStringLiteral("Tab order mismatch on %1: %2 -> %3")
                                    .arg(label, cur->objectName(), target->objectName())));
        }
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
        AutoType::createTestInstance(); // its settings are only there where it works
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
        QVERIFY(popup->isPasswordVisible()); // it is new, and there to be looked at
        QVERIFY(popup->findChild<QWidget*>("advancedContainer")->isVisible());
        QCOMPARE(popup->findChild<QProgressBar*>("entropyProgressBar")->height(), 6);
        auto apply = popup->findChild<QPushButton*>("buttonApply");
        QVERIFY(apply->property("qaflPrimaryButton").toBool());
        QCOMPARE(apply->text(), QString("Use password"));
        QVERIFY(popup->findChild<QPushButton*>("buttonCopy")->property("qaflSecondaryButton").toBool());
        auto advancedBtn = popup->findChild<QPushButton*>("buttonAdvancedMode");
        QVERIFY(advancedBtn && advancedBtn->property("qaflGeneratorPill").toBool());
        auto strengthLbl = popup->findChild<QLabel*>("strengthLabel");
        QVERIFY(strengthLbl && strengthLbl->text().contains(QString("· 36 characters")));
        QVERIFY(strengthLbl->toolTip().contains(QString("Entropy:")));
        QVERIFY(popup->findChild<QLabel*>("entropyLabel")->isHidden());
        QVERIFY(popup->findChild<QLabel*>("passwordLengthLabel")->isHidden());
        auto tabs = popup->findChild<QTabWidget*>("tabWidget");
        tabs->setCurrentIndex(PasswordGeneratorWidget::Diceware);
        QCoreApplication::processEvents();
        auto wordCase = popup->findChild<QComboBox*>("wordCaseComboBox");
        const auto passphrasePage = tabs->currentWidget();
        QVERIFY(passphrasePage->rect().contains(QRect(wordCase->mapTo(passphrasePage, QPoint()), wordCase->size())));

        qafl.setStandaloneMode(true);
        qafl.show();
        auto copy = qafl.findChild<QPushButton*>("buttonCopy");
        QVERIFY(copy->property("qaflPrimaryButton").toBool());
        QVERIFY(qafl.isPasswordVisible());
        verifyNoRunningAnimations();
    }

    void generatorAccessibleNames()
    {
        applyTheme("light");
        PasswordGeneratorWidget generator;
        auto* tabs = generator.findChild<QTabWidget*>("tabWidget");
        QVERIFY(tabs);
        tabs->setCurrentIndex(PasswordGeneratorWidget::Diceware);
        for (const auto* name : {"passwordEdit",
                                 "buttonGenerate",
                                 "buttonCopy",
                                 "comboBoxWordList",
                                 "buttonDeleteWordList",
                                 "buttonAddWordList",
                                 "sliderWordCount",
                                 "spinBoxWordCount",
                                 "editWordSeparator",
                                 "wordCaseComboBox"}) {
            auto* control = generator.findChild<QWidget*>(QLatin1String(name));
            QVERIFY2(control, name);
            auto* accessible = QAccessible::queryAccessibleInterface(control);
            QVERIFY2(accessible && !accessible->text(QAccessible::Name).trimmed().isEmpty(), name);
        }
    }

    // "Advanced" sits in the same row as the character pills and toggles like them, so it uses
    // their type, not a larger button font (desktop audit 2026-12, finding 16).
    void generatorAdvancedMatchesCharacterPills()
    {
        PasswordGeneratorWidget generator;
        auto* advanced = generator.findChild<QPushButton*>("buttonAdvancedMode");
        QVERIFY(advanced);
        QPushButton* pill = nullptr;
        for (auto* button : generator.findChild<QGroupBox*>("groupBox")->findChildren<QPushButton*>()) {
            if (button->isCheckable()) {
                pill = button;
                break;
            }
        }
        QVERIFY(pill);
        QCOMPARE(advanced->font().pixelSize(), pill->font().pixelSize());
        QCOMPARE(advanced->font().pointSizeF(), pill->font().pointSizeF());
        QCOMPARE(advanced->font().weight(), pill->font().weight());
    }

    void generatorPasswordUsesLtrTextInRtl()
    {
        applyTheme("light");
        PasswordGeneratorWidget generator;
        generator.setLayoutDirection(Qt::RightToLeft);
        auto* edit = generator.findChild<QLineEdit*>("passwordEdit");
        QVERIFY(edit);
        QCOMPARE(edit->layoutDirection(), Qt::RightToLeft);
        QVERIFY(Qafl::Test::readsLtrFromItsLabel(edit));
    }

    void generatorSliderShowsKeyboardFocus()
    {
        applyTheme("light");
        PasswordGeneratorWidget generator;
        generator.show();
        QVERIFY(QTest::qWaitForWindowActive(&generator));
        auto* slider = generator.findChild<QSlider*>("sliderLength");
        auto* generate = generator.findChild<QPushButton*>("buttonGenerate");
        QVERIFY(slider && generate);
        generate->setFocus(Qt::TabFocusReason);
        const auto idle = slider->grab().toImage();
        slider->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(slider->hasFocus());
        QVERIFY(slider->grab().toImage() != idle);
    }

    void settingsCategoryAccessibleName()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        auto* categories = settings.findChild<QListWidget*>("categoryList");
        QVERIFY(categories);
        auto* accessible = QAccessible::queryAccessibleInterface(categories);
        QVERIFY(accessible && !accessible->text(QAccessible::Name).trimmed().isEmpty());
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

    void arabicTimingLabelsKeepNumericValues()
    {
        QTranslator translator;
        QVERIFY(translator.load("keepassxc_ar", resources()->dataPath("translations")));
        const auto previousDirection = QGuiApplication::layoutDirection();
        QVERIFY(qApp->installTranslator(&translator));
        const auto restoreTranslator = qScopeGuard([&] {
            qApp->removeTranslator(&translator);
            QGuiApplication::setLayoutDirection(previousDirection);
        });

        DatabaseSettingsWidgetEncryption encryption;
        auto* slider = encryption.findChild<QSlider*>("decryptionTimeSlider");
        auto* value = encryption.findChild<QLabel*>("decryptionTimeValueLabel");
        QVERIFY(slider && value);
        slider->setValue(15);
        QCOMPARE(value->text(), QStringLiteral("1.5 ث"));
        slider->setValue(25);
        QCOMPARE(value->text(), QStringLiteral("2.5 ث"));

        const auto oldClear = config()->get(Config::Security_ClearClipboard);
        const auto oldTimeout = config()->get(Config::Security_ClearClipboardTimeout);
        const auto restoreClipboard = qScopeGuard([&] {
            clipboard()->clearCopiedText();
            config()->set(Config::Security_ClearClipboard, oldClear);
            config()->set(Config::Security_ClearClipboardTimeout, oldTimeout);
        });
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 3);
        QSignalSpy countdown(clipboard(), &Clipboard::updateCountdown);
        clipboard()->setText(QStringLiteral("synthetic-clipboard-test"));
        QCOMPARE(countdown.size(), 1);
        QCOMPARE(countdown.first().at(1).toString(), QStringLiteral("مسح الحافظة خلال 3 ثوانٍ…"));
    }

    void settingsOpenToAndSiteLogos()
    {
        QTemporaryFile fixture(QDir::temp().filePath("qafl-dialog-settings-XXXXXX.ini"));
        QVERIFY2(fixture.open(), qPrintable(fixture.errorString()));
        const auto ini = QByteArray("[General]\nConfigVersion=2\n[GUI]\nApplicationTheme=light\n");
        QCOMPARE(fixture.write(ini), ini.size());
        fixture.close();
        Config::createConfigFromFile(fixture.fileName(), fixture.fileName());
        applyTheme("light");
        const auto previousOpenTo = Qafl::Settings::openTo();
        const auto previousLogos = Qafl::Settings::fetchSiteLogos();
        const auto restore = qScopeGuard([&] {
            Qafl::Settings::setOpenTo(previousOpenTo);
            Qafl::Settings::setFetchSiteLogos(previousLogos);
        });
        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::Home);
        Qafl::Settings::setFetchSiteLogos(true);

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(900, 720);
        settings.show();
        QCoreApplication::processEvents();
        auto* stack = settings.findChild<QStackedWidget*>("stackedWidget");
        QVERIFY(stack);

        // What opens first is said in the sentence on General; site logos are part of the look.
        auto* openTo = settings.findChild<QComboBox*>("qaflOpenTo");
        QVERIFY(openTo);
        auto* opensOn = settings.findChild<QComboBox*>("qaflOpensOnPick");
        QVERIFY(opensOn);
        QVERIFY(stack->widget(0)->isAncestorOf(opensOn));
        QVERIFY(settings.findChild<QWidget*>("qaflSectionStartup")->isAncestorOf(opensOn));
        QCOMPARE(openTo->currentData().toInt(), int(Qafl::Settings::OpenTo::Home));
        QCOMPARE(opensOn->currentIndex(), openTo->currentIndex());
        QVERIFY(!opensOn->accessibleDescription().isEmpty());
#ifdef KPXC_FEATURE_NETWORK
        auto* backfill = settings.findChild<QPushButton*>("qaflBackfillSiteLogosButton");
        QVERIFY(backfill);
        QVERIFY(stack->widget(1)->isAncestorOf(backfill));
        QVERIFY(!backfill->isEnabled());
        auto* logos = settings.findChild<QCheckBox*>("qaflFetchSiteLogos");
        QVERIFY(logos);
        QVERIFY(stack->widget(1)->isAncestorOf(logos));
        QVERIFY(settings.findChild<QWidget*>("qaflSectionLogos")->isAncestorOf(logos));
        QVERIFY(logos->isChecked());
        QVERIFY(logos->accessibleDescription().contains(QStringLiteral("Only its name is used")));
        logos->setChecked(false);
        // Instant-apply persists immediately without requiring Save.
        QVERIFY(!Qafl::Settings::fetchSiteLogos());
#endif

        opensOn->setCurrentIndex(openTo->findData(int(Qafl::Settings::OpenTo::AllItems)));
        QCOMPARE(Qafl::Settings::openTo(), Qafl::Settings::OpenTo::AllItems);
        QVERIFY(QMetaObject::invokeMethod(&settings, "saveSettings"));
        QCOMPARE(Qafl::Settings::openTo(), Qafl::Settings::OpenTo::AllItems);
#ifdef KPXC_FEATURE_NETWORK
        QVERIFY(!Qafl::Settings::fetchSiteLogos());
#endif
    }

    void settingsParity()
    {
        const QMap<Config::ConfigKey, QVariant> previous{
            {Config::OpenPreviousDatabasesOnStartup, config()->get(Config::OpenPreviousDatabasesOnStartup)},
            {Config::Security_ClearSearch, config()->get(Config::Security_ClearSearch)},
            {Config::Security_ClearClipboard, config()->get(Config::Security_ClearClipboard)},
            {Config::Security_ClearClipboardTimeout, config()->get(Config::Security_ClearClipboardTimeout)}};
        const auto restore = qScopeGuard([&] { restoreConfig(previous); });
        QMap<QString, bool> classicControls;
        int classicCategoryCount = 0;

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
            settings.resize(900, 720);
            settings.show();
            QCoreApplication::processEvents();

            auto* stack = settings.findChild<QStackedWidget*>("stackedWidget");
            auto* categories = settings.findChild<QListWidget*>("categoryList");
            QVERIFY(stack && categories);
            QCOMPARE(categories->count(), stack->count());

            const bool themed = theme == "light";
            if (!themed) {
                classicCategoryCount = categories->count();
                QCOMPARE(categories->item(0)->text(), QStringLiteral("General"));
                QCOMPARE(categories->item(1)->text(), QStringLiteral("Security"));
                QVERIFY(!settings.findChild<QWidget*>("qaflSettingsAppearancePage"));
                QCOMPARE(categories->sizeHintForRow(0), 96);
                QVERIFY(!stack->graphicsEffect());
                classicControls = collectNamedControls(stack);
                QVERIFY(!classicControls.isEmpty());
                for (auto* group : stack->findChildren<QGroupBox*>()) {
                    QVERIFY(!group->property("qaflSettingsSection").toBool());
                }
            } else {
                const QStringList expectedPages{QStringLiteral("General"),
                                                QStringLiteral("Look"),
                                                QStringLiteral("Locking and privacy"),
                                                QStringLiteral("Browsers and passkeys"),
                                                QStringLiteral("Backup and sync"),
                                                QStringLiteral("Import and export"),
                                                QStringLiteral("Advanced"),
                                                QStringLiteral("About Qafl")};
                QCOMPARE(categories->count(), expectedPages.size());
                QVERIFY(classicCategoryCount != expectedPages.size());
                for (int i = 0; i < expectedPages.size(); ++i) {
                    QCOMPARE(categories->item(i)->text(), expectedPages.at(i));
                    auto* scroll = qobject_cast<QScrollArea*>(stack->widget(i));
                    QVERIFY(scroll && scroll->property("qaflSettingsPage").toBool());
                }
                QCOMPARE(categories->sizeHintForRow(0), Qafl::Metrics::d(36, 30));

                // Every upstream interactive control must live inside one of the 8 pages with identical
                // enabled state, and every upstream control not placed on a primary page must live on Advanced (page 6).
                QMap<QString, bool> qaflControls;
                QSet<QString> primaryPagesControls;
                for (int i = 0; i < expectedPages.size(); ++i) {
                    const auto pageControls = collectNamedControls(stack->widget(i));
                    for (auto it = pageControls.cbegin(); it != pageControls.cend(); ++it) {
                        qaflControls.insert(it.key(), it.value());
                        if (i != 6) {
                            primaryPagesControls.insert(it.key());
                        }
                    }
                }
                const auto advancedControls = collectNamedControls(stack->widget(6));
                for (auto it = classicControls.cbegin(); it != classicControls.cend(); ++it) {
                    QVERIFY2(qaflControls.contains(it.key()), qPrintable("Missing control: " + it.key()));
                    QVERIFY2(qaflControls.value(it.key()) == it.value(),
                             qPrintable("Enabled state differs: " + it.key()));
                    if (!primaryPagesControls.contains(it.key())) {
                        QVERIFY2(advancedControls.contains(it.key()),
                                 qPrintable("Control not on primary pages and not on Advanced: " + it.key()));
                    }
                }

                // A page that another part of the app adds (shortcuts) opens from a row on Advanced, and closes again.
                auto* opener = advancedRow(settings, QStringLiteral("Shortcuts"));
                QVERIFY(opener);
                auto* table = stack->widget(6)->findChild<QTableView*>();
                auto* overview = stack->widget(6)->findChild<QWidget*>("qaflAdvancedSections");
                auto* back = stack->widget(6)->findChild<QPushButton*>("qaflAdvancedBackButton");
                QVERIFY(table && overview && back);
                QVERIFY(!table->isVisibleTo(stack->widget(6)));
                opener->click();
                QVERIFY(table->isVisibleTo(stack->widget(6)) && !overview->isVisibleTo(stack->widget(6)));
                back->click();
                QVERIFY(!table->isVisibleTo(stack->widget(6)) && overview->isVisibleTo(stack->widget(6)));

                // Controls live in their redesigned sections.
                QVERIFY(stack->widget(2)->findChild<QComboBox*>("qaflClearAfterPick"));
                QVERIFY(stack->widget(0)->findChild<QCheckBox*>("openPreviousDatabasesOnStartupCheckBox"));
                QVERIFY(stack->widget(6)->findChild<QComboBox*>("qaflClearSearchPick"));
                QVERIFY(stack->widget(5)->findChild<QAbstractButton*>("qaflSettingsFileReset"));
                QVERIFY(stack->widget(5)->findChild<QAbstractButton*>("qaflSettingsFileImport"));
                QVERIFY(stack->widget(5)->findChild<QAbstractButton*>("qaflSettingsFileExport"));
            }

            // Clicking every page in the left list switches immediately.
            for (int i = 0; i < categories->count(); ++i) {
                const auto row = categories->visualItemRect(categories->item(i));
                QTest::mouseClick(categories->viewport(), Qt::LeftButton, Qt::NoModifier, row.center());
                QCOMPARE(stack->currentIndex(), i);
            }

            // Up/Down in the page list switches pages immediately.
            categories->setCurrentRow(0);
            categories->setFocus();
            QTest::keyClick(categories, Qt::Key_Down);
            QCOMPARE(stack->currentIndex(), 1);
            QTest::keyClick(categories, Qt::Key_Down);
            QCOMPARE(stack->currentIndex(), 2);
            QTest::keyClick(categories, Qt::Key_Up);
            QCOMPARE(stack->currentIndex(), 1);

            // Editing existing upstream controls saves the exact same Config keys.
            auto* general = settings.findChild<QCheckBox*>("openPreviousDatabasesOnStartupCheckBox");
            auto* security = settings.findChild<QCheckBox*>("clearSearchCheckBox");
            auto* clearClip = settings.findChild<QCheckBox*>("clearClipboardCheckBox");
            auto* clearClipSpin = settings.findChild<QSpinBox*>("clearClipboardSpinBox");
            QVERIFY(general && security && clearClip && clearClipSpin);
            QVERIFY(general->isEnabled());
            QVERIFY(security->isEnabled());
            general->click();
            security->click();
            clearClip->setChecked(true);
            clearClipSpin->setValue(23);
            QCOMPARE(general->isChecked(), !previous.value(Config::OpenPreviousDatabasesOnStartup).toBool());
            QCOMPARE(security->isChecked(), !previous.value(Config::Security_ClearSearch).toBool());
            QVERIFY2(!config()->hasAccessError(), "The settings fixture reported a config access error before saving.");
            const auto buttons = settings.findChild<QDialogButtonBox*>("buttonBox");
            buttons->button(QDialogButtonBox::Ok)->click();
            QCOMPARE(config()->get(Config::OpenPreviousDatabasesOnStartup).toBool(),
                     !previous.value(Config::OpenPreviousDatabasesOnStartup).toBool());
            QCOMPARE(config()->get(Config::Security_ClearSearch).toBool(),
                     !previous.value(Config::Security_ClearSearch).toBool());
            QCOMPARE(config()->get(Config::Security_ClearClipboard).toBool(), true);
            QCOMPARE(config()->get(Config::Security_ClearClipboardTimeout).toInt(), 23);

            restoreConfig(previous);
            verifyNoRunningAnimations();
            Config::createConfigFromFile(m_configFile.fileName(), m_configFile.fileName());
        }
    }

    void settingsEightPagesAccessibilityAndRtl()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        settings.addSettingsPage(new ShortcutSettingsPage());
        settings.loadSettings();
        settings.resize(900, 720);
        settings.show();
        QCoreApplication::processEvents();

        auto* stack = settings.findChild<QStackedWidget*>("stackedWidget");
        auto* categories = settings.findChild<QListWidget*>("categoryList");
        QVERIFY(stack && categories);
        QCOMPARE(categories->count(), 8);
        QCOMPARE(stack->count(), 8);

        // Every visible option on structured calm pages has a non-empty accessibleDescription,
        // keeps a non-empty accessible name, and respects the 760 px column cap.
        for (const int pageIndex : {0, 1, 2, 4, 5, 7}) {
            settings.setCurrentPage(pageIndex);
            QCoreApplication::processEvents();
            QWidget* page = stack->widget(pageIndex);
            int visibleControls = 0;
            for (auto* widget : page->findChildren<QWidget*>()) {
                if (!isInteractiveControl(widget) || !widget->isVisible()) {
                    continue;
                }
                if (widget->objectName().startsWith("qt_")) {
                    continue;
                }
                ++visibleControls;
                QVERIFY2(!widget->accessibleDescription().isEmpty(),
                         qPrintable(QStringLiteral("Missing accessibleDescription on page %1: %2")
                                        .arg(pageIndex)
                                        .arg(widget->objectName())));
                if (auto* iface = QAccessible::queryAccessibleInterface(widget)) {
                    QVERIFY2(!iface->text(QAccessible::Name).isEmpty(),
                             qPrintable(QStringLiteral("Missing accessible name on page %1: %2")
                                            .arg(pageIndex)
                                            .arg(widget->objectName())));
                }
            }
            QVERIFY(visibleControls > 0);
        }

        // Column width is capped at 760 px.
        for (const auto* colName : {"qaflSettingsGeneralPage",
                                    "qaflSettingsAppearancePage",
                                    "qaflSettingsSecurityPage",
                                    "qaflSettingsBrowserPage",
                                    "qaflSettingsBackupsPage",
                                    "qaflSettingsMovingPage",
                                    "qaflSettingsAdvancedPage",
                                    "qaflSettingsAboutPage"}) {
            auto* col = settings.findChild<QWidget*>(QLatin1String(colName));
            QVERIFY2(col, colName);
            QCOMPARE(col->maximumWidth(), Qafl::SettingsPages::ColumnMaxWidth);
        }

        // Tab goes down the page in the order it is read.
        for (const int pageIndex : {0, 1, 2, 4}) {
            settings.setCurrentPage(pageIndex);
            QCoreApplication::processEvents();
            QWidget* page = stack->widget(pageIndex);
            QList<QWidget*> orderedControls;
            for (auto* widget : page->findChildren<QWidget*>()) {
                if ((!isInteractiveControl(widget) && !qobject_cast<QSlider*>(widget)) || !widget->isVisible()
                    || widget->objectName().startsWith("qt_")) {
                    continue;
                }
                if (widget->focusPolicy() != Qt::NoFocus) {
                    orderedControls.append(widget);
                }
            }
            std::sort(orderedControls.begin(), orderedControls.end(), [page](QWidget* a, QWidget* b) {
                const QPoint ca = a->mapTo(page, a->rect().center());
                const QPoint cb = b->mapTo(page, b->rect().center());
                return qAbs(ca.y() - cb.y()) > 8 ? ca.y() < cb.y() : ca.x() < cb.x();
            });
            QVERIFY(orderedControls.size() >= 2);
            for (int i = 0; i + 1 < orderedControls.size(); ++i) {
                QWidget* cur = orderedControls.at(i);
                QWidget* target = orderedControls.at(i + 1);
                QWidget* start = cur->focusProxy() ? cur->focusProxy() : cur;
                QWidget* targetFocus = target->focusProxy() ? target->focusProxy() : target;
                bool reached = false;
                QWidget* probe = start->nextInFocusChain();
                for (int hops = 0; hops < 64 && probe && probe != start; ++hops, probe = probe->nextInFocusChain()) {
                    if (probe == target || probe == targetFocus) {
                        reached = true;
                        break;
                    }
                    if (cur->isAncestorOf(probe) || probe->objectName().startsWith("qt_")) {
                        continue;
                    }
                    if (orderedControls.contains(probe) && probe != cur) {
                        break;
                    }
                    if (probe != cur && probe->isVisible() && (probe->focusPolicy() & Qt::TabFocus)) {
                        break;
                    }
                }
                QVERIFY2(reached,
                         qPrintable(QStringLiteral("Tab order mismatch on page %1: %2 -> %3")
                                        .arg(pageIndex)
                                        .arg(cur->objectName(), target->objectName())));
            }
        }

        // Advanced intro sentence and About sub-page.
        settings.setCurrentPage(6);
        QCoreApplication::processEvents();
        auto* intro = stack->widget(6)->findChild<QLabel*>("qaflAdvancedIntro");
        QVERIFY(intro);
        QCOMPARE(intro->text(),
                 QStringLiteral("Things most people never need. They are fine as they are."));

        settings.setCurrentPage(7);
        QCoreApplication::processEvents();
        auto* versionLabel = stack->widget(7)->findChild<QLabel*>("qaflSettingsAboutVersion");
        QVERIFY(versionLabel);
        QVERIFY(versionLabel->text().contains(QStringLiteral(QAFL_VERSION_DISPLAY)));
        const auto* networkNote = stack->widget(7)->findChild<QLabel*>("qaflAboutNetworkNote");
        QVERIFY(networkNote);
        QVERIFY(networkNote->text().contains(QStringLiteral("no accounts and no servers")));
        // What a bug report needs, and nothing about the person.
        auto* details = stack->widget(7)->findChild<QAbstractButton*>("qaflAboutCopyDetails");
        QVERIFY(details);
        details->click();
        const auto copied = QGuiApplication::clipboard()->text();
        QVERIFY(copied.contains(QStringLiteral(QAFL_VERSION_DISPLAY)));
        QVERIFY(copied.contains(QStringLiteral(KEEPASSXC_VERSION)));
        QVERIFY(!copied.contains(QDir::homePath()));
        auto* credits = stack->widget(7)->findChild<QAbstractButton*>("qaflSettingsAboutDialogButton");
        QVERIFY(credits);
        credits->click();
        QCoreApplication::processEvents();
        auto* aboutDialog = settings.findChild<AboutDialog*>();
        QVERIFY(aboutDialog && aboutDialog->isVisible());
        aboutDialog->close();
        QCoreApplication::processEvents();

        // RTL mirroring: category list moves to the right of the page stack, while numbers/paths/shortcuts stay LTR.
        settings.setCurrentPage(0);
        settings.setLayoutDirection(Qt::LeftToRight);
        QCoreApplication::processEvents();
        QVERIFY(categories->mapTo(&settings, QPoint()).x() < stack->mapTo(&settings, QPoint()).x());

        settings.setLayoutDirection(Qt::RightToLeft);
        QCoreApplication::processEvents();
        QVERIFY(categories->mapTo(&settings, QPoint()).x() > stack->mapTo(&settings, QPoint()).x());
        QCOMPARE(settings.findChild<QWidget*>("qaflSettingsGeneralPage")->layoutDirection(), Qt::RightToLeft);
        QVERIFY(Qafl::Test::readsLtrFromItsLabel(settings.findChild<QLineEdit*>("backupFilePath")));
        // A number with its unit reads from the right, like the lists beside it.
        QCOMPARE(settings.findChild<QSpinBox*>("autoTypeStartDelaySpinBox")->layoutDirection(), Qt::RightToLeft);
        if (auto* shortcutWidget = settings.findChild<QLineEdit*>("autoTypeShortcutWidget")) {
            QCOMPARE(shortcutWidget->layoutDirection(), Qt::LeftToRight);
        }
    }

    void settingsOptionIndentFollowsLayoutDirection()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(1280, 760);
        settings.show();
        QCoreApplication::processEvents();

        // 1. Centered column balance (zero RTL left void, zero LTR right void) + trailing-edge toggles.
        settings.setCurrentPage(0);
        auto* save = settings.findChild<QCheckBox*>("minimizeOnCloseCheckBox");
        auto* generalScroll = settings.findChild<QScrollArea*>("qaflSettingsGeneralScroll");
        auto* generalCol = settings.findChild<QWidget*>("qaflSettingsGeneralPage");
        QVERIFY(save && generalScroll && generalCol);
        auto* saveRow = save->parentWidget();
        auto* title = saveRow->findChild<QLabel*>("qaflRowTitle");
        QVERIFY(saveRow && title);

        for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
            settings.setLayoutDirection(direction);
            QCoreApplication::processEvents();

            const QRect vp = generalScroll->viewport()->rect();
            const QPoint colTopLeft = generalCol->mapTo(generalScroll->viewport(), QPoint(0, 0));
            int leftGap = colTopLeft.x();
            int rightGap = vp.width() - (colTopLeft.x() + generalCol->width());
            // The column stands in the middle of the sheet, and the scroll bar is on the sheet too.
            const auto* bar = generalScroll->verticalScrollBar();
            (direction == Qt::LeftToRight ? rightGap : leftGap) += bar->isVisible() ? bar->width() : 0;
            QVERIFY2(qAbs(leftGap - rightGap) <= 2,
                     qPrintable(QStringLiteral("Settings column not centered (dir=%1): leftGap=%2 rightGap=%3")
                                    .arg(int(direction))
                                    .arg(leftGap)
                                    .arg(rightGap)));

            // Toggle sits strictly on the trailing edge of its SettingsRow with pill-only compact width.
            QVERIFY2(save->width() <= Qafl::Metrics::s(Qafl::Metrics::ToggleWidthBase),
                     qPrintable(QStringLiteral("Toggle switch width %1 exceeds pill-only cap (duplicate label text?)")
                                    .arg(save->width())));
            if (direction == Qt::LeftToRight) {
                QTRY_VERIFY(save->geometry().left() > title->geometry().right());
            } else {
                QTRY_VERIFY(save->geometry().right() < title->geometry().left());
            }
        }

        // 2. The row that belongs to the one above it steps in from the side where the language starts.
        auto* hides = settings.findChild<QCheckBox*>("systrayMinimizeToTrayCheckBox");
        QVERIFY(hides);
        auto* pathRow = hides->parentWidget();
        auto* section = pathRow->parentWidget();
        settings.setLayoutDirection(Qt::LeftToRight);
        QCoreApplication::processEvents();
        QTRY_VERIFY(pathRow->geometry().left() - section->rect().left() >= Qafl::SettingsPages::SubOptionIndent);
        const int pathIndent = pathRow->geometry().left() - section->rect().left();
        settings.setLayoutDirection(Qt::RightToLeft);
        QCoreApplication::processEvents();
        QTRY_COMPARE(section->rect().right() - pathRow->geometry().right(), pathIndent);
    }

    void settingsModernPersonalizationAndAccessibility()
    {
        QTemporaryFile fixture(QDir::temp().filePath("qafl-modern-settings-XXXXXX.ini"));
        QVERIFY2(fixture.open(), qPrintable(fixture.errorString()));
        const auto ini = QByteArray("[General]\nConfigVersion=2\n[GUI]\nApplicationTheme=light\n");
        QCOMPARE(fixture.write(ini), ini.size());
        fixture.close();
        Config::createConfigFromFile(fixture.fileName(), fixture.fileName());
        applyTheme("light");

        const auto prevAccent = Qafl::Settings::accent();
        const auto prevDensity = Qafl::Settings::density();
        const int prevZoom = Qafl::Settings::uiZoomPercent();
        const bool prevReduceMotion = Qafl::Settings::reduceMotion();
        const bool hadMotionOverride = Qafl::Settings::hasReduceMotionOverride();
        const bool prevFocusRings = Qafl::Settings::alwaysShowFocusRings();
        const auto prevOverride = Qafl::Settings::themeOverride();
        const auto restore = qScopeGuard([&] {
            Qafl::Settings::setThemeOverride(prevOverride);
            Qafl::Settings::setAccent(prevAccent);
            Qafl::Settings::setDensity(prevDensity);
            Qafl::Settings::setUiZoomPercent(prevZoom);
            if (hadMotionOverride) {
                Qafl::Settings::setReduceMotion(prevReduceMotion);
            } else {
                Qafl::Settings::clearReduceMotionOverride();
            }
            Qafl::Settings::setAlwaysShowFocusRings(prevFocusRings);
            applyTheme("light");
            Config::createConfigFromFile(m_configFile.fileName(), m_configFile.fileName());
        });

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(1100, 760);
        settings.show();
        QCoreApplication::processEvents();

        // 1. Instant-apply without clicking Save/Ok (buttonBox is hidden in Qafl mode).
        auto* buttons = settings.findChild<QDialogButtonBox*>("buttonBox");
        QVERIFY(buttons && buttons->isHidden());
        auto* autoSave = settings.findChild<QCheckBox*>("autoSaveAfterEveryChangeCheckBox");
        QVERIFY(autoSave);
        const bool prevAutoSave = config()->get(Config::AutoSaveAfterEveryChange).toBool();
        autoSave->click();
        QCOMPARE(config()->get(Config::AutoSaveAfterEveryChange).toBool(), !prevAutoSave);
        autoSave->click();
        QCOMPARE(config()->get(Config::AutoSaveAfterEveryChange).toBool(), prevAutoSave);

        // 2. All 4 Accent presets + High Contrast override lock.
        settings.setCurrentPage(1);
        QCoreApplication::processEvents();
        const QList<std::pair<const char*, Qafl::Settings::Accent>> accents{
            {"qaflAccentBlue", Qafl::Settings::Accent::Blue},
            {"qaflAccentIndigo", Qafl::Settings::Accent::Indigo},
            {"qaflAccentSlate", Qafl::Settings::Accent::Slate},
            {"qaflAccentTeal", Qafl::Settings::Accent::Teal},
        };
        for (const auto& [name, expected] : accents) {
            auto* swatch = settings.findChild<QAbstractButton*>(QLatin1String(name));
            QVERIFY2(swatch && swatch->isEnabled(), name);
            swatch->click();
            QCOMPARE(Qafl::Settings::accent(), expected);
            QCOMPARE(Qafl::current().accent, Qafl::accentTokens(expected, false).accent);
        }
        Qafl::Settings::setThemeOverride(Qafl::Settings::ThemeOverride::HighContrastLight);
        kpxcApp->applyTheme();
        QCoreApplication::processEvents();
        QVERIFY(!settings.findChild<QAbstractButton*>("qaflAccentBlue")->isEnabled());
        Qafl::Settings::setThemeOverride(Qafl::Settings::ThemeOverride::None);
        kpxcApp->applyTheme();
        QCoreApplication::processEvents();
        QVERIFY(settings.findChild<QAbstractButton*>("qaflAccentBlue")->isEnabled());

        // 3. Density toggle (Comfortable <-> Compact).
        auto* compactBtn = settings.findChild<QToolButton*>("qaflDensityCompact");
        auto* comfortableBtn = settings.findChild<QToolButton*>("qaflDensityComfortable");
        QVERIFY(compactBtn && comfortableBtn);
        compactBtn->click();
        QCOMPARE(Qafl::Settings::density(), Qafl::Settings::Density::Compact);
        comfortableBtn->click();
        QCOMPARE(Qafl::Settings::density(), Qafl::Settings::Density::Comfortable);

        // 4. Interface Zoom 85%..150% + Reset.
        const qreal basePt = QApplication::font().pointSizeF();
        auto* zoomIn = settings.findChild<QToolButton*>("qaflZoomInButton");
        auto* zoomReset = settings.findChild<QPushButton*>("qaflZoomResetButton");
        auto* zoomSlider = settings.findChild<QSlider*>("qaflZoomSlider");
        QVERIFY(zoomIn && zoomReset && zoomSlider);
        zoomIn->click();
        QCOMPARE(Qafl::Settings::uiZoomPercent(), 105);
        zoomSlider->setValue(130);
        QCOMPARE(Qafl::Settings::uiZoomPercent(), 130);
        QVERIFY(QApplication::font().pointSizeF() > basePt);
        zoomReset->click();
        QCOMPARE(Qafl::Settings::uiZoomPercent(), 100);

        // 5. Accessibility switches, on the same page as the look.
        settings.setCurrentPage(1);
        QCoreApplication::processEvents();
        auto* reduceMotion = settings.findChild<QCheckBox*>("qaflReduceMotionCheckBox");
        auto* focusRings = settings.findChild<QCheckBox*>("qaflAlwaysShowFocusRingsCheckBox");
        QVERIFY(reduceMotion && focusRings);
        reduceMotion->setChecked(true);
        QVERIFY(Qafl::Settings::reduceMotion());
        focusRings->setChecked(true);
        QVERIFY(Qafl::Settings::alwaysShowFocusRings());

        // 6. Debounced search & empty state.
        auto* search = settings.findChild<QLineEdit*>("qaflSettingsSearch");
        auto* emptyLbl = settings.findChild<QLabel*>("qaflSettingsSearchEmpty");
        QVERIFY(search && emptyLbl);
        search->setText(QStringLiteral("zzzz-no-such-setting-zzzz"));
        QTest::keyClick(search, Qt::Key_Return);
        QVERIFY(emptyLbl->isVisible());
        auto* pages = settings.findChild<QStackedWidget*>("stackedWidget");
        QVERIFY(!pages->currentWidget()->isVisible()); // nothing of a page that doesn't have it either
        search->clear();
        QVERIFY(!emptyLbl->isVisible());
        QVERIFY(pages->currentWidget()->isVisible());

        // 7. Unlock Presets segmented control (Locking page 2) + Tray bidirectional linkage.
        settings.setCurrentPage(2);
        QCoreApplication::processEvents();
        auto* presetConvenient = settings.findChild<QToolButton*>("qaflUnlockPresetConvenient");
        auto* presetBalanced = settings.findChild<QToolButton*>("qaflUnlockPresetBalanced");
        auto* presetStrict = settings.findChild<QToolButton*>("qaflUnlockPresetStrict");
        QVERIFY(presetConvenient && presetBalanced && presetStrict);
        const auto prevPreset = Qafl::Settings::unlockPreset();
        const bool prevQuickUnlock = config()->get(Config::Security_QuickUnlock).toBool();
        const auto restoreUnlockPreset = qScopeGuard([&] {
#ifdef Q_OS_WIN
            if (auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock())) {
                hello->setAvailabilityProviderForTesting({});
            }
#endif
            config()->set(Config::Security_QuickUnlock, prevQuickUnlock);
            Qafl::Settings::setUnlockPreset(prevPreset);
        });
        // In test mode with no mocked Windows Hello, biometric presets are disabled and Strict stays available.
        QVERIFY(!presetConvenient->isEnabled());
        QVERIFY(!presetBalanced->isEnabled());
        QVERIFY(presetStrict->isEnabled());
#ifdef Q_OS_WIN
        if (auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock())) {
            hello->setAvailabilityProviderForTesting([] { return true; });
            Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
            settings.loadSettings();
            QCoreApplication::processEvents();
            QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Balanced);
            QVERIFY(presetConvenient->isEnabled() && presetBalanced->isEnabled() && presetStrict->isEnabled());
            QVERIFY(presetBalanced->isChecked());

            presetStrict->click();
            QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Strict);
            QVERIFY(!config()->get(Config::Security_QuickUnlock).toBool());

            presetConvenient->click();
            QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Convenient);
            QVERIFY(config()->get(Config::Security_QuickUnlock).toBool());

            presetBalanced->click();
            QCOMPARE(Qafl::Settings::unlockPreset(), Qafl::Settings::UnlockPreset::Balanced);
        }
#endif

        // Tray bidirectional linkage on General page 0.
        settings.setCurrentPage(0);
        QCoreApplication::processEvents();
        auto* showTray = settings.findChild<QCheckBox*>("systrayShowCheckBox");
        auto* closeToTray = settings.findChild<QCheckBox*>("minimizeOnCloseCheckBox");
        QVERIFY(showTray && closeToTray);
        showTray->setChecked(true);
        QVERIFY(closeToTray->isEnabled());
        closeToTray->setChecked(true);
        showTray->setChecked(false);
        QVERIFY(!closeToTray->isChecked());
        QVERIFY(closeToTray->isEnabled());
        closeToTray->click();
        QVERIFY(closeToTray->isChecked());
        QVERIFY(showTray->isChecked());
    }

    void mainWindowTrayMenuLabels()
    {
        QTemporaryFile fixture(QDir::temp().filePath("qafl-tray-menu-XXXXXX.ini"));
        QVERIFY2(fixture.open(), qPrintable(fixture.errorString()));
        const auto ini = QByteArray("[General]\nConfigVersion=2\n[GUI]\nApplicationTheme=light\nShowTrayIcon=true\n");
        QCOMPARE(fixture.write(ini), ini.size());
        fixture.close();
        Config::createConfigFromFile(fixture.fileName(), fixture.fileName());
        applyTheme("light");
        const auto restoreCfg = qScopeGuard([&] {
            Config::createConfigFromFile(m_configFile.fileName(), m_configFile.fileName());
            applyTheme("light");
        });

        MainWindow window;
        auto* quitAct = window.findChild<QAction*>("actionQuit");
        QVERIFY(quitAct);
        QCOMPARE(quitAct->text(), QStringLiteral("Quit Qafl"));

        // The menu next to the clock: open, search, a new password, lock and quit.
        auto* tray = window.findChild<QMenu*>("qaflTrayMenu");
        if (!tray) {
            tray = Qafl::Tray::makeMenu(&window);
        }
        const auto named = [tray](const char* name) { return tray->findChild<QAction*>(QLatin1String(name)); };
        QStringList shown;
        for (const auto* action : tray->actions()) {
            shown.append(action->isSeparator() ? QStringLiteral("-") : action->text().section(QLatin1Char('\t'), 0, 0));
        }
        QCOMPARE(shown,
                 QStringList({"Open Qafl", "Quick Access", "Make a password", "-", "Lock now", "Quit Qafl"}));
        QVERIFY(!named("qaflTrayLock")->isEnabled());

        config()->set(Config::QuickAccess_Enabled, false);
        emit tray->aboutToShow();
        QVERIFY(!named("qaflTrayQuickAccess")->isVisible());
        config()->set(Config::QuickAccess_Enabled, true);
        config()->set(Config::QuickAccess_Shortcut, QStringLiteral("Ctrl+Shift+Space"));
        emit tray->aboutToShow();
        QVERIFY(named("qaflTrayQuickAccess")->isVisible());
        QCOMPARE(named("qaflTrayQuickAccess")->text(), QStringLiteral("Quick Access\tCtrl+Shift+Space"));

        named("qaflTrayPassword")->trigger();
        QVERIFY(window.isVisible());
        QVERIFY(window.findChild<QAction*>("actionPasswordGenerator")->isChecked());
        window.hide();
        named("qaflTrayOpen")->trigger();
        QVERIFY(window.isVisible());
        window.hide();
    }

    // Every row title was as bold as its section heading, so a page had no hierarchy
    // (desktop audit 2026-12, finding 20). Headings stay DemiBold; row titles are Medium.
    void settingsRowTitlesAreLighterThanHeadings()
    {
        applyTheme(QStringLiteral("light"));
        ApplicationSettingsWidget settings;
        settings.resize(880, 690);
        settings.show();
        QCoreApplication::processEvents();
        const auto headings = settings.findChildren<QLabel*>(QStringLiteral("qaflSettingsSectionHeading"));
        const auto rows = settings.findChildren<QLabel*>(QStringLiteral("qaflRowTitle"));
        QVERIFY(!headings.isEmpty());
        QVERIFY(!rows.isEmpty());
        int buddyRows = 0;
        for (auto* label : settings.findChildren<QLabel*>()) {
            if (label->buddy() && label->font().weight() == QFont::Medium) {
                ++buddyRows;
            }
        }
        QVERIFY(buddyRows > 0);
        for (auto* row : rows) {
            QCOMPARE(row->font().weight(), QFont::Medium);
            for (auto* heading : headings) {
                QVERIFY2(row->font().weight() < heading->font().weight(), qPrintable(row->text()));
            }
        }
    }

    // A stylesheet rule meant for each page's content ("QScrollArea > QWidget > QWidget") also
    // matched the vertical scroll bar inside its container, so the bar was drawn as a black strip
    // in the light theme (desktop audit 2026-12, finding 21).
    void settingsScrollBarHasNoDarkTrack()
    {
        applyTheme(QStringLiteral("light"));
        ApplicationSettingsWidget settings;
        settings.resize(880, 690);
        settings.show();
        settings.setCurrentPage(1);
        QCoreApplication::processEvents();
        QScrollBar* bar = nullptr;
        for (auto* area : settings.findChildren<QScrollArea*>()) {
            if (area->property("qaflSettingsPage").toBool() && area->isVisible()
                && area->verticalScrollBar()->isVisible()) {
                bar = area->verticalScrollBar();
                break;
            }
        }
        QVERIFY2(bar, "no visible Settings scroll bar; make the window shorter");
        QVERIFY(bar->styleSheet().isEmpty());
        const QImage image = settings.grab(QRect(bar->mapTo(&settings, QPoint()), bar->size())).toImage();
        int dark = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                dark += qGray(image.pixel(x, y)) < 60 ? 1 : 0;
            }
        }
        const int total = image.width() * image.height();
        QVERIFY2(dark * 10 < total, qPrintable(QStringLiteral("%1 of %2 scroll bar pixels are near black").arg(dark).arg(total)));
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
            settings.addPage(tr("Settings"), QIcon(), page);
            settings.resize(880, 690);
            settings.show();
            QCoreApplication::processEvents();

            auto* stack = settings.findChild<QStackedWidget*>("stackedWidget");
            QCOMPARE(stack->count(), 8);
            settings.setCurrentPage(6);
            auto* opener = advancedRow(settings, tr("Settings"));
            QVERIFY(opener);
            opener->click();
            QVERIFY(page->isVisible());

            for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
                settings.setLayoutDirection(direction);
                QCoreApplication::processEvents();
                QCOMPARE(section->geometry().left(), 0);
                QCOMPARE(page->width() - section->geometry().right() - 1, 0);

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


    void settingsEightPagesInOrder()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(900, 720);
        settings.show();
        QCoreApplication::processEvents();

        auto* categories = settings.findChild<QListWidget*>("categoryList");
        auto* stack = settings.findChild<QStackedWidget*>("stackedWidget");
        QVERIFY(categories && stack);
        const QStringList expected{QStringLiteral("General"),
                                   QStringLiteral("Look"),
                                   QStringLiteral("Locking and privacy"),
                                   QStringLiteral("Browsers and passkeys"),
                                   QStringLiteral("Backup and sync"),
                                   QStringLiteral("Import and export"),
                                   QStringLiteral("Advanced"),
                                   QStringLiteral("About Qafl")};
        QCOMPARE(categories->count(), expected.size());
        QCOMPARE(stack->count(), expected.size());
        for (int i = 0; i < expected.size(); ++i) {
            QCOMPARE(categories->item(i)->text(), expected.at(i));
        }
        QVERIFY(!settings.findChild<QWidget*>("qaflSettingsLogosPage"));
        QVERIFY(!settings.findChild<QWidget*>("qaflSettingsSyncPage"));
        QVERIFY(!settings.findChild<QWidget*>("qaflSettingsLanguagePage"));
        QVERIFY(!settings.findChild<QWidget*>("qaflSettingsAccessPage"));
    }

    void settingsMovedRowsFoundBySearch()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(1100, 760);
        settings.show();
        QCoreApplication::processEvents();

        auto* stack = settings.findChild<QStackedWidget*>("stackedWidget");
        auto* search = settings.findChild<QLineEdit*>("qaflSettingsSearch");
        QVERIFY(stack && search);

        struct Case
        {
            const char* objectName;
            const char* query;
            int page;
        };
        const QList<Case> cases{
            {"systrayMinimizeOnStartup", "Start hidden", 0},
            {"hideTotpCheckBox", "one-time codes", 2},
            {"colorPasswordsCheckBox", "Color digits", 1},
            {"qaflFetchSiteLogos", "logos Qafl doesn't have", 1},
            {"autoReloadOnChangeCheckBox", "changes from other devices", 4},
            {"qaflClearSearchPick", "Clear the search", 6},
            {"qaflSettingsFileReset", "default settings", 5},
            // The words of a list and of a sentence are part of the search.
            {"qaflNeutrals", "Cool", 1},
            {"qaflLockAfterPick", "without use", 2},
            {"qaflBacksUpPick", "keeps no backup", 4},
        };
        for (const auto& c : cases) {
            auto* target = settings.findChild<QWidget*>(QLatin1String(c.objectName));
            QVERIFY2(target, c.objectName);
            search->setText(QString::fromLatin1(c.query));
            QTest::keyClick(search, Qt::Key_Return);
            QCoreApplication::processEvents();
            QCOMPARE(stack->currentIndex(), c.page);
            QVERIFY2(target->isVisibleTo(stack->widget(c.page)),
                     qPrintable(QStringLiteral("Row not visible after search: %1").arg(QLatin1String(c.objectName))));
            search->clear();
            QCoreApplication::processEvents();
        }

        // Arabic spelling variants match: taa marbuta typed as haa still finds "العربية".
        auto* languageCombo = settings.findChild<QComboBox*>("languageComboBox");
        QVERIFY(languageCombo);
        if (languageCombo->findText(QStringLiteral("العربية"), Qt::MatchContains) >= 0) {
            search->setText(QStringLiteral("العربيه"));
            QTest::keyClick(search, Qt::Key_Return);
            QCoreApplication::processEvents();
            QCOMPARE(stack->currentIndex(), 1);
            QVERIFY(languageCombo->isVisibleTo(stack->widget(1)));
            search->clear();
            QCoreApplication::processEvents();
        }
    }

    void settingsMovedRowsWriteSameConfigKeys()
    {
        QTemporaryFile fixture(QDir::temp().filePath("qafl-dialog-settings-XXXXXX.ini"));
        QVERIFY2(fixture.open(), qPrintable(fixture.errorString()));
        const auto ini = QByteArray("[General]\nConfigVersion=2\n[GUI]\nApplicationTheme=light\n");
        QCOMPARE(fixture.write(ini), ini.size());
        fixture.close();
        Config::createConfigFromFile(fixture.fileName(), fixture.fileName());
        applyTheme("light");
        const QMap<Config::ConfigKey, QVariant> previous{
            {Config::GUI_MinimizeOnStartup, config()->get(Config::GUI_MinimizeOnStartup)},
            {Config::Security_HideTotpPreviewPanel, config()->get(Config::Security_HideTotpPreviewPanel)},
            {Config::AutoReloadOnChange, config()->get(Config::AutoReloadOnChange)}};
        const auto restore = qScopeGuard([&] {
            restoreConfig(previous);
            Config::createConfigFromFile(m_configFile.fileName(), m_configFile.fileName());
        });

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(900, 720);
        settings.show();
        QCoreApplication::processEvents();

        auto* minimizeOnStartup = settings.findChild<QCheckBox*>("systrayMinimizeOnStartup");
        auto* hideTotp = settings.findChild<QCheckBox*>("hideTotpCheckBox");
        auto* autoReload = settings.findChild<QCheckBox*>("autoReloadOnChangeCheckBox");
        QVERIFY(minimizeOnStartup && hideTotp && autoReload);

        minimizeOnStartup->setChecked(!previous.value(Config::GUI_MinimizeOnStartup).toBool());
        hideTotp->setChecked(!previous.value(Config::Security_HideTotpPreviewPanel).toBool());
        autoReload->setChecked(!previous.value(Config::AutoReloadOnChange).toBool());

        const auto buttons = settings.findChild<QDialogButtonBox*>("buttonBox");
        QVERIFY(buttons && buttons->button(QDialogButtonBox::Ok));
        buttons->button(QDialogButtonBox::Ok)->click();

        QCOMPARE(config()->get(Config::GUI_MinimizeOnStartup).toBool(),
                 !previous.value(Config::GUI_MinimizeOnStartup).toBool());
        QCOMPARE(config()->get(Config::Security_HideTotpPreviewPanel).toBool(),
                 !previous.value(Config::Security_HideTotpPreviewPanel).toBool());
        QCOMPARE(config()->get(Config::AutoReloadOnChange).toBool(),
                 !previous.value(Config::AutoReloadOnChange).toBool());
    }

    void settingsGeneralTitlesAndDescriptions()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(900, 720);
        settings.show();
        QCoreApplication::processEvents();

        const auto rowFor = [](QWidget* widget) -> QWidget* {
            for (QWidget* w = widget; w; w = w->parentWidget()) {
                if (w->property("qaflSettingsRow").toBool()) {
                    return w;
                }
            }
            return nullptr;
        };
        // Every row carries one plain line under its title.
        struct Case
        {
            const char* objectName;
            const char* title;
            const char* description;
        };
        const QList<Case> cases{
            {"systrayShowCheckBox", "Show by the clock", "A small icon that shows whether the vault is open."},
            {"minimizeOnCloseCheckBox",
             "Keep running when closed",
             "Browser filling and sync keep working. Quit from the icon by the clock."},
            {"ConfirmMoveEntryToRecycleBinCheckBox", "Ask before deleting", nullptr},
            {"qaflRecentVaultsPick", "Remember the last vaults", nullptr},
            {"openPreviousDatabasesOnStartupCheckBox", "Reopen them at start", nullptr},
            {"autoReloadOnChangeCheckBox", "Take changes from other devices", nullptr},
        };
        for (const auto& c : cases) {
            auto* control = settings.findChild<QWidget*>(QLatin1String(c.objectName));
            QVERIFY2(control, c.objectName);
            auto* row = rowFor(control);
            QVERIFY2(row, c.objectName);
            QStringList rowLabelTexts;
            for (auto* label : row->findChildren<QLabel*>()) {
                rowLabelTexts << label->text();
            }
            QVERIFY2(rowLabelTexts.contains(QString::fromLatin1(c.title)), c.objectName);
            QVERIFY2(!QString::fromLatin1(c.title).endsWith(QLatin1Char(':')), c.objectName);
            auto* description = row->findChild<QLabel*>("qaflRowDescription");
            QVERIFY2(description && !description->text().trimmed().isEmpty(), c.objectName);
            QVERIFY2(description->text().trimmed().endsWith(QLatin1Char('.')), c.objectName);
            if (c.description) {
                QCOMPARE(description->text(), QString::fromLatin1(c.description));
            }
            QVERIFY2(row->minimumHeight() >= Qafl::Metrics::s(48), c.objectName);
        }
    }

    void settingsChildRowsDisabledWhileParentOff()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(900, 720);
        settings.show();
        QCoreApplication::processEvents();

        auto* remember = settings.findChild<QCheckBox*>("rememberLastDatabasesCheckBox");
        auto* reopen = settings.findChild<QCheckBox*>("openPreviousDatabasesOnStartupCheckBox");
        auto* rememberKeyFiles = settings.findChild<QCheckBox*>("rememberLastKeyFilesCheckBox");
        QVERIFY(remember && reopen && rememberKeyFiles);
        const bool wasRemember = remember->isChecked();
        remember->setChecked(false);
        QVERIFY(!reopen->isEnabled());
        QVERIFY(!rememberKeyFiles->isEnabled());
        remember->setChecked(wasRemember);

        auto* backup = settings.findChild<QCheckBox*>("backupBeforeSaveCheckBox");
        auto* backupPath = settings.findChild<QLineEdit*>("backupFilePath");
        auto* backupPicker = settings.findChild<QPushButton*>("backupFilePathPicker");
        QVERIFY(backup && backupPath && backupPicker);
        const bool wasBackup = backup->isChecked();
        backup->setChecked(false);
        QVERIFY(!backupPath->isEnabled());
        QVERIFY(!backupPicker->isEnabled());
        backup->setChecked(wasBackup);

        auto* systrayShow = settings.findChild<QCheckBox*>("systrayShowCheckBox");
        auto* minimizeToTray = settings.findChild<QCheckBox*>("systrayMinimizeToTrayCheckBox");
        QVERIFY(systrayShow && minimizeToTray);
        const bool wasTray = systrayShow->isChecked();
        systrayShow->setChecked(false);
        QVERIFY(!minimizeToTray->isEnabled());
        systrayShow->setChecked(wasTray);
    }

    void settingsRemovedPagesLandOnSections()
    {
        applyTheme("light");
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(1100, 760);
        settings.show();
        QCoreApplication::processEvents();

        auto* stack = settings.findChild<QStackedWidget*>("stackedWidget");
        QVERIFY(stack);

        // Links from other places in the app keep their names, wherever the settings moved to.
        const struct
        {
            const char* name;
            int page;
            const char* section;
        } places[] = {
            {"general", 0, "qaflSectionStartup"},
            {"logos", 1, "qaflSectionLogos"},
            {"language", 1, "qaflSectionLook"},
            {"accessibility", 1, "qaflSectionAccessMotion"},
            {"security", 2, "qaflSectionUnlock"},
            {"browser", 3, "qaflSectionBrowserFilling"},
            {"sync", 4, "qaflSectionCloudSync"},
            {"backups", 4, "qaflSectionBackups"},
            {"import", 5, "qaflSectionVaultTransfer"},
            {"advanced", 6, "qaflSectionAdvancedClicks"},
            {"about", 7, "qaflSettingsAboutHeader"},
        };
        for (const auto& place : places) {
            Qafl::SettingsPages::openSection(&settings, QString::fromLatin1(place.name));
            QCoreApplication::processEvents();
            QCOMPARE(stack->currentIndex(), place.page);
            auto* section = settings.findChild<QWidget*>(QString::fromLatin1(place.section));
            QVERIFY2(section && section->isVisibleTo(stack->widget(place.page)), place.section);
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

    void remoteImportCommandInputReleasesTab()
    {
        applyTheme("light");
        ImportWizard wizard;
        wizard.setLayoutDirection(Qt::RightToLeft);
        wizard.show();
        QVERIFY(QTest::qWaitForWindowActive(&wizard));
        auto* remote = wizard.currentPage()->findChild<QAbstractButton*>("qaflImportTile_remote");
        QVERIFY(remote);
        remote->click();
        wizard.next();
        QCOMPARE(wizard.currentId(), 1);
        auto* page = wizard.currentPage();
        auto* input = page->findChild<QPlainTextEdit*>("downloadCommandInput");
        QVERIFY(input && input->isVisible());
        auto* password = page->findChild<PasswordWidget*>("passwordEdit");
        QVERIFY(password);
        auto* line = password->findChild<QLineEdit*>("passwordEdit");
        QVERIFY(Qafl::Test::readsLtrFromItsLabel(line));
        QCOMPARE(line->layoutDirection(), Qt::RightToLeft);
        line->setFocus(Qt::TabFocusReason);
        const auto idle = input->grab().toImage();
        input->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(input->hasFocus());
        const auto focused = input->grab().toImage();
        QCOMPARE(focused.pixelColor(focused.width() / 2, 0), QColor(Qafl::current().accent));
        QVERIFY(focused != idle);
        QTest::keyClick(input, Qt::Key_Tab);
        QVERIFY(!input->hasFocus());
        QVERIFY(input->toPlainText().isEmpty());
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(QApplication::focusWidget(), input);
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

            auto* trashCheck = wizard.currentPage()->findChild<QCheckBox*>("qaflImportTrashCheck");
            QVERIFY(trashCheck && trashCheck->isVisible());
            QVERIFY(!trashCheck->isChecked());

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
        QVERIFY(Qafl::Test::readsLtrFromItsLabel(fileEdit));
        fileEdit->setText(csvPath);
        QCoreApplication::processEvents();

        wizard.next();
        QCoreApplication::processEvents();
        auto* table = wizard.currentPage()->findChild<QTableView*>("tableViewFields");
        QVERIFY(table);
        QCOMPARE(table->layoutDirection(), Qt::RightToLeft);
        wizard.reject();
    }

    void vaultSettingsParityAndSave()
    {
        QMap<QString, bool> classicControls;
        QString classicSavedName;
        bool classicSavedRecycleBin = true;
        Database::CompressionAlgorithm classicSavedCompression = Database::CompressionNone;

        for (const QString& theme : {QStringLiteral("classic"), QStringLiteral("light")}) {
            applyTheme(theme);
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            auto fixture = makeVaultFixture(dir,
                                            QStringLiteral("VaultPass-Parity-1"),
                                            QStringLiteral("KeyDir-Parity-1"),
                                            false);

            DatabaseSettingsDialog dialog;
            dialog.load(fixture.db);
            dialog.resize(900, 720);
            dialog.show();
            QCoreApplication::processEvents();

            auto* stack = dialog.findChild<QStackedWidget*>("stackedWidget");
            auto* categories = dialog.findChild<QListWidget*>("categoryList");
            QVERIFY(stack && categories);
            QCOMPARE(categories->count(), stack->count());

            const bool themed = (theme == QLatin1String("light"));
            if (!themed) {
                QCOMPARE(categories->sizeHintForRow(0), 96);
                QVERIFY(!dialog.findChild<QWidget*>("qaflVaultGeneralPage"));
                QVERIFY(!dialog.findChild<QLabel*>("qaflEncryptionWarning"));
                dialog.setCurrentPage(1);
                QCoreApplication::processEvents();
                auto* secTabs = dialog.findChild<QTabWidget*>("securityTabWidget");
                QVERIFY(secTabs && secTabs->isVisible());
                QCOMPARE(secTabs->count(), 2);
                classicControls = collectVaultControls(stack);
                QVERIFY(!classicControls.isEmpty());
            } else {
                const QStringList expectedPages{
                    QStringLiteral("This vault"), QStringLiteral("Opening"), QStringLiteral("Advanced")};

                QCOMPARE(categories->count(), expectedPages.size());
                QCOMPARE(categories->sizeHintForRow(0), Qafl::Metrics::d(36, 30));
                for (int i = 0; i < expectedPages.size(); ++i) {
                    QCOMPARE(categories->item(i)->text(), expectedPages.at(i));
                    auto* scroll = qobject_cast<QScrollArea*>(stack->widget(i));
                    QVERIFY(scroll && scroll->property("qaflSettingsPage").toBool());
                }

                // Every column is capped at ColumnMaxWidth (760 px).
                for (const auto* colName : {"qaflVaultGeneralPage",
                                            "qaflVaultSecurityPage",
                                            "qaflVaultMaintenancePage"}) {
                    auto* col = dialog.findChild<QWidget*>(QLatin1String(colName));
                    QVERIFY2(col, colName);
                    QCOMPARE(col->maximumWidth(), Qafl::SettingsPages::ColumnMaxWidth);
                }

                // Every upstream control still exists inside the stacked pages with identical enabled state.
                const auto qaflControls = collectVaultControls(&dialog); // some stand behind one choice, out of sight
                for (auto it = classicControls.cbegin(); it != classicControls.cend(); ++it) {
                    if (it.key() == QStringLiteral("additionalKeyOptionsToggle")) {
                        continue; // it unfolded the key file and the hardware key, which are always there now
                    }
                    QVERIFY2(qaflControls.contains(it.key()), qPrintable("Missing vault control: " + it.key()));
                    QVERIFY2(qaflControls.value(it.key()) == it.value(),
                             qPrintable("Enabled state differs on vault control: " + it.key()));
                }

                // Navigation helpers route to the right Qafl pages.
                dialog.showDatabaseKeySettings(0);
                QCOMPARE(stack->currentIndex(), 1);
                dialog.showDatabaseKeySettings(1);
                QCOMPARE(stack->currentIndex(), 1);
                dialog.showRemoteSettings();
                QCOMPARE(stack->currentIndex(), 2);
            }

            // Clicking every page in the left list switches immediately.
            for (int i = 0; i < categories->count(); ++i) {
                const auto row = categories->visualItemRect(categories->item(i));
                QTest::mouseClick(categories->viewport(), Qt::LeftButton, Qt::NoModifier, row.center());
                QCOMPARE(stack->currentIndex(), i);
            }

            // Up/Down in the page list switches pages immediately.
            categories->setCurrentRow(0);
            categories->setFocus();
            QTest::keyClick(categories, Qt::Key_Down);
            QCOMPARE(stack->currentIndex(), 1);
            QTest::keyClick(categories, Qt::Key_Down);
            QCOMPARE(stack->currentIndex(), 2);
            QTest::keyClick(categories, Qt::Key_Up);
            QCOMPARE(stack->currentIndex(), 1);

            // Change database name and recycle bin option and save through the upstream OK flow.
            dialog.setCurrentPage(0);
            QCoreApplication::processEvents();
            auto* nameEdit = dialog.findChild<QLineEdit*>("dbNameEdit");
            auto* recycleCheck = dialog.findChild<QCheckBox*>("recycleBinEnabledCheckBox");
            QVERIFY(nameEdit && recycleCheck);
            QCOMPARE(nameEdit->text(), QStringLiteral("Personal Vault"));
            QVERIFY(recycleCheck->isChecked());
            nameEdit->setText(QStringLiteral("Renamed Family Vault"));
            recycleCheck->click();
            QVERIFY(!recycleCheck->isChecked());

            auto* buttons = dialog.findChild<QDialogButtonBox*>("buttonBox");
            QVERIFY(buttons);
            QSignalSpy finished(&dialog, &DatabaseSettingsDialog::editFinished);
            buttons->button(QDialogButtonBox::Ok)->click();
            QCOMPARE(finished.count(), 1);
            QVERIFY(finished.first().first().toBool());

            if (!themed) {
                classicSavedName = fixture.db->metadata()->name();
                classicSavedRecycleBin = fixture.db->metadata()->recycleBinEnabled();
                classicSavedCompression = fixture.db->compressionAlgorithm();
                QCOMPARE(classicSavedName, QStringLiteral("Renamed Family Vault"));
                QVERIFY(!classicSavedRecycleBin);
            } else {
                QCOMPARE(fixture.db->metadata()->name(), classicSavedName);
                QCOMPARE(fixture.db->metadata()->recycleBinEnabled(), classicSavedRecycleBin);
                QCOMPARE(fixture.db->compressionAlgorithm(), classicSavedCompression);
            }
            verifyNoRunningAnimations();
        }
    }

    void vaultSettingsOpeningTabOrderRtlAndSecrets()
    {
        applyTheme("light");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString passwordToken = QStringLiteral("QAFL-VAULT-PASS-8472");
        const QString keyFileToken = QStringLiteral("QAFL-VAULT-KEYFILE-9513");
        auto fixture = makeVaultFixture(dir, passwordToken, keyFileToken, true);

#ifdef KPXC_FEATURE_BROWSER
        const auto browserEnabled = config()->get(Config::Browser_Enabled);
        const auto restoreBrowserSetting = qScopeGuard([browserEnabled] {
            config()->set(Config::Browser_Enabled, browserEnabled);
        });
        config()->set(Config::Browser_Enabled, true);
        const QString browserKey = QStringLiteral("synthetic-browser-key-value");
        fixture.db->metadata()->customData()->set(
            CustomData::getKeyWithPrefix(CustomData::BrowserKeyPrefix, QStringLiteral("test-browser")), browserKey);
#endif

        DatabaseSettingsDialog dialog;
        dialog.load(fixture.db);
        dialog.resize(900, 720);
        dialog.show();
        QCoreApplication::processEvents();

        const auto headline = dialog.headlineLabel()->text();
        const auto minimumWidth = dialog.minimumSizeHint().width();
        dialog.setHeadline(headline + '/' + QString(220, QLatin1Char('w')) + ".kdbx");
        QCoreApplication::processEvents();
        QCOMPARE(dialog.minimumSizeHint().width(), minimumWidth);
        dialog.setHeadline(headline);

        auto* stack = dialog.findChild<QStackedWidget*>("stackedWidget");
        auto* categories = dialog.findChild<QListWidget*>("categoryList");
        QVERIFY(stack && categories);

        // No password or key-file path content may appear anywhere in any page.
        for (int i = 0; i < stack->count(); ++i) {
            dialog.setCurrentPage(i);
            QCoreApplication::processEvents();
            verifyTokenAbsentFromWizard(dialog, passwordToken);
            verifyTokenAbsentFromWizard(dialog, keyFileToken);
        }

        // Opening: one sentence says what opens the vault, and each way has a row.
        dialog.setCurrentPage(1);
        QCoreApplication::processEvents();
        auto* page = stack->widget(1);
        auto* says = page->findChild<QLabel*>("qaflVaultOpensWith");
        QVERIFY(says);
        QCOMPARE(says->text(), QStringLiteral("It opens with your master password and a key file."));
        const auto button = [&](const char* row, const char* text) -> QPushButton* {
            auto* place = row ? page->findChild<QWidget*>(QLatin1String(row)) : page;
            for (auto* candidate : place->findChildren<QPushButton*>()) {
                if (candidate->text() == QLatin1String(text) && candidate->isVisible()) {
                    return candidate;
                }
            }
            return nullptr;
        };
        QVERIFY(button("qaflCredentialRow_password", "Change"));
        QVERIFY(button("qaflCredentialRow_keyfile", "Change"));
        QVERIFY(button("qaflCredentialRow_hardware", "Add"));
        QVERIFY(!button("qaflCredentialRow_hardware", "Change"));

        // Changing the password opens its fields in the same row, and leaving it as it is closes them.
        button("qaflCredentialRow_password", "Change")->click();
        QCoreApplication::processEvents();
        auto* enterPw = page->findChild<PasswordWidget*>("enterPasswordEdit");
        QVERIFY(enterPw && enterPw->isVisible());
        verifyTokenAbsentFromWizard(dialog, passwordToken);
        verifyTokenAbsentFromWizard(dialog, keyFileToken);
        QVERIFY(button(nullptr, "Leave as it is"));
        button(nullptr, "Leave as it is")->click();
        QCoreApplication::processEvents();
        QVERIFY(!enterPw->isVisible());
        QVERIFY(button("qaflCredentialRow_password", "Change"));

        // One choice for how long a guess takes, and the numbers behind it only for someone who asks for them.
        auto* time = page->findChild<QComboBox*>("qaflVaultOpeningTime");
        auto* rounds = page->findChild<QSpinBox*>("transformRoundsSpinBox");
        auto* slider = dialog.findChild<QSlider*>("decryptionTimeSlider");
        QVERIFY(time && rounds && slider);
        QVERIFY(!rounds->isVisible());
        time->setCurrentIndex(time->findData(20)); // tenths of a second
        QCOMPARE(slider->value(), 20);
        QVERIFY(!rounds->isVisible());
        time->setCurrentIndex(time->findText(QStringLiteral("Set the numbers myself")));
        QVERIFY(rounds->isVisible());

        // Tab goes down each page in the order it is read, with the numbers shown too.
        for (int i = 0; i < stack->count(); ++i) {
            dialog.setCurrentPage(i);
            QCoreApplication::processEvents();
            verifyVisualTabOrder(stack->widget(i), categories->item(i)->text());
        }

#ifdef KPXC_FEATURE_BROWSER
        // A connected browser is a name and a button. Its key is on no page.
        dialog.setCurrentPage(2);
        QCoreApplication::processEvents();
        const auto browsers = [&] {
            QList<QWidget*> rows;
            for (auto* row : stack->widget(2)->findChildren<QWidget*>("qaflVaultBrowser")) {
                if (row->isVisible()) {
                    rows.append(row);
                }
            }
            return rows;
        };
        QCOMPARE(browsers().size(), 1);
        verifyTokenAbsentFromWizard(dialog, browserKey);
        auto* gone = browsers().first()->findChild<QPushButton*>();
        QVERIFY(gone);
        QVERIFY(gone->accessibleName().contains(QStringLiteral("test-browser")));
        MessageBox::setNextAnswer(MessageBox::Yes);
        gone->click();
        QCoreApplication::processEvents();
        QVERIFY(browsers().isEmpty());
#endif

        // RTL mirroring: sidebar moves to the right while numeric/command controls stay LTR.
        dialog.setCurrentPage(0);
        dialog.setLayoutDirection(Qt::LeftToRight);
        QCoreApplication::processEvents();
        QVERIFY(categories->mapTo(&dialog, QPoint()).x() < stack->mapTo(&dialog, QPoint()).x());

        dialog.setLayoutDirection(Qt::RightToLeft);
        QCoreApplication::processEvents();
        QVERIFY(categories->mapTo(&dialog, QPoint()).x() > stack->mapTo(&dialog, QPoint()).x());
        QCOMPARE(dialog.findChild<QWidget*>("qaflVaultGeneralPage")->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(dialog.findChild<QSpinBox*>("transformRoundsSpinBox")->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(dialog.findChild<QSpinBox*>("memorySpinBox")->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(dialog.findChild<QSpinBox*>("parallelismSpinBox")->layoutDirection(), Qt::RightToLeft);
        QVERIFY(Qafl::Test::readsLtrFromItsLabel(dialog.findChild<QLineEdit*>("downloadCommand")));
        QVERIFY(Qafl::Test::readsLtrFromItsLabel(dialog.findChild<QLineEdit*>("uploadCommand")));
        QCOMPARE(dialog.findChild<QSpinBox*>("downloadTimeoutSec")->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(dialog.findChild<QSpinBox*>("uploadTimeoutSec")->layoutDirection(), Qt::RightToLeft);

        verifyNoRunningAnimations();
    }

    // Leaving without saving: at once when nothing changed, and never without asking when something did.
    void vaultSettingsAskBeforeLosingChanges()
    {
        applyTheme("light");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto fixture = makeVaultFixture(dir, QStringLiteral("VaultPass-Leave-1"), QStringLiteral("KeyDir-Leave-1"), false);
        DatabaseSettingsDialog dialog;
        dialog.load(fixture.db);
        dialog.resize(900, 720);
        dialog.show();
        QCoreApplication::processEvents();
        auto* back = dialog.findChild<QPushButton*>("qaflVaultSettingsBack");
        auto* cancel = dialog.findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Cancel);
        auto* name = dialog.findChild<QLineEdit*>("dbNameEdit");
        QVERIFY(back && cancel && name);
        QSignalSpy finished(&dialog, &DatabaseSettingsDialog::editFinished);
        QStringList asked;
        const auto answer = [&](QAbstractButton* pressed, const QString& with) {
            QTimer::singleShot(0, &dialog, [&, with] {
                auto* question = dialog.findChild<QDialog*>("qaflVaultSettingsUnsaved");
                if (!question) {
                    return;
                }
                for (auto* choice : question->findChildren<QPushButton*>()) {
                    if (choice->text() == with) {
                        asked << with;
                        choice->click();
                        return;
                    }
                }
                question->reject();
            });
            pressed->click();
            QCoreApplication::processEvents();
        };

        answer(cancel, QStringLiteral("Drop it"));
        QVERIFY(asked.isEmpty());
        QCOMPARE(finished.count(), 1);

        dialog.load(fixture.db);
        name->setText(QStringLiteral("A new name"));
        answer(back, QStringLiteral("Go on here"));
        QCOMPARE(asked.size(), 1);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(name->text(), QStringLiteral("A new name"));

        answer(back, QStringLiteral("Drop it"));
        QCOMPARE(asked.size(), 2);
        QCOMPARE(finished.count(), 2);
        QCOMPARE(fixture.db->metadata()->name(), QStringLiteral("Personal Vault"));

        dialog.load(fixture.db);
        name->setText(QStringLiteral("A new name"));
        answer(cancel, QStringLiteral("Save"));
        QCOMPARE(finished.count(), 3);
        QCOMPARE(fixture.db->metadata()->name(), QStringLiteral("A new name"));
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
        QTemporaryDir vaultDir;
        QVERIFY(vaultDir.isValid());
        auto vaultSettingsShot = [&vaultDir](const QString& name, int page, Qt::LayoutDirection direction) {
            auto fixture = makeVaultFixture(vaultDir,
                                            QStringLiteral("ShotVaultPass-01"),
                                            QStringLiteral("ShotKeyFile-01"),
                                            false);
            DatabaseSettingsDialog dialog;
            dialog.load(fixture.db);
            dialog.setLayoutDirection(direction);
            dialog.setCurrentPage(page);
            dialog.resize(884, 734);
            dialog.show();
            QVERIFY(takeShot(dialog, name));
        };

        QTemporaryDir importDir;
        QVERIFY(importDir.isValid());
        const QString csvPath = writeCsvFixture(importDir, QStringLiteral("QAFL-SHOT-SECRET-5599"));
        QVERIFY(!csvPath.isEmpty());

        applyTheme("light");
        generatorShot("generator-light.png", false, false, Qt::LeftToRight);
        generatorShot("generator-passphrase-light.png", true, true, Qt::LeftToRight);
        settingsShot("settings-general-light.png", 0, Qt::LeftToRight);
        settingsShot("settings-appearance-light.png", 1, Qt::LeftToRight);
        settingsShot("settings-advanced-light.png", 6, Qt::LeftToRight);
        vaultSettingsShot("vaultsettings-general-light.png", 0, Qt::LeftToRight);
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
        settingsShot("settings-appearance-dark.png", 1, Qt::LeftToRight);
        settingsShot("settings-security-dark.png", 2, Qt::LeftToRight);
        vaultSettingsShot("vaultsettings-security-dark.png", 1, Qt::LeftToRight);
        {
            ImportWizard wizard;
            wizard.show();
            QVERIFY(takeShot(wizard, "import-sources-dark.png"));
            wizard.reject();
        }

        applyTheme("light");
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        const auto previousDirection = QGuiApplication::layoutDirection();
        Translator::installTranslators("ar");
        Qafl::applyUiLayoutDirection();
        const auto restore = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
            QGuiApplication::setLayoutDirection(previousDirection);
        });
        QVERIFY(QCoreApplication::translate("PasswordGeneratorWidget", "Password") != QLatin1String("Password"));
        generatorShot("generator-rtl.png", false, false, Qt::RightToLeft);
        settingsShot("settings-general-ar.png", 0, Qt::RightToLeft);
        vaultSettingsShot("vaultsettings-encryption-ar.png", 2, Qt::RightToLeft);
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

