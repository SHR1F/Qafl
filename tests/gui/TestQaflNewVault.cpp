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
#include "core/Metadata.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/PasswordWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QCheckBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QMetaProperty>
#include <QPushButton>
#include <QScopeGuard>
#include <QSlider>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTranslator>

#include <memory>

namespace
{
    // A long random passphrase, so the existing weak-password prompt never appears.
    const QString FixturePassword = QStringLiteral("Tq7#vLm2$Wp9!zXc4Rk8&nBd-newvault-fixture");

    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
    }

    bool takeShot(QWidget* widget, const QString& name)
    {
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        QCoreApplication::processEvents();
        return (directory.exists() || QDir().mkpath(directory.absolutePath()))
            && widget->grab().save(directory.filePath(name));
    }

    std::unique_ptr<NewDatabaseWizard> showWizard(Qt::LayoutDirection direction = Qt::LeftToRight)
    {
        auto wizard = std::make_unique<NewDatabaseWizard>();
        wizard->setLayoutDirection(direction);
        wizard->show();
        if (!QTest::qWaitForWindowExposed(wizard.get())) {
            qWarning("New-vault wizard was not exposed.");
        }
        return wizard;
    }

    QLineEdit* passwordLine(QWidget* page, const char* name)
    {
        return page->findChild<PasswordWidget*>(name)->findChild<QLineEdit*>("passwordEdit");
    }

    void typePassword(QWidget* page, const QString& password)
    {
        QTest::keyClicks(passwordLine(page, "enterPasswordEdit"), password);
        QTest::keyClicks(passwordLine(page, "repeatPasswordEdit"), password);
    }

    QPushButton* nextButton(NewDatabaseWizard& wizard)
    {
        return qobject_cast<QPushButton*>(wizard.button(QWizard::NextButton));
    }

    // Continue on each upstream page: name -> security -> password.
    void toPasswordPage(NewDatabaseWizard& wizard)
    {
        QTest::mouseClick(nextButton(wizard), Qt::LeftButton);
        QTest::mouseClick(nextButton(wizard), Qt::LeftButton);
    }

    // Every security-relevant setting of a vault, as "key=value" lines. KDF rounds are left out on
    // purpose: the wizard benchmarks them on the current machine (see TestQaflNewVaultDefaults).
    QStringList describe(const QSharedPointer<Database>& db, int decryptionTimeTarget)
    {
        QStringList out;
        out << QStringLiteral("cipher=%1").arg(db->cipher().toString());
        out << QStringLiteral("compression=%1").arg(static_cast<int>(db->compressionAlgorithm()));
        const auto kdf = db->kdf();
        out << QStringLiteral("kdf=%1").arg(kdf ? kdf->uuid().toString() : QStringLiteral("none"));
        out << QStringLiteral("kdf.seedBytes=%1").arg(kdf ? kdf->seed().size() : -1);
        out << QStringLiteral("kdf.hasRounds=%1").arg(kdf && kdf->rounds() > 0);
        if (auto argon = kdf.dynamicCast<Argon2Kdf>()) {
            out << QStringLiteral("argon2.type=%1").arg(static_cast<int>(argon->type()));
            out << QStringLiteral("argon2.version=%1").arg(argon->version());
            out << QStringLiteral("argon2.memoryKiB=%1").arg(argon->memory());
            out << QStringLiteral("argon2.parallelism=%1").arg(argon->parallelism());
        }
        out << QStringLiteral("decryptionTimeTarget=%1").arg(decryptionTimeTarget);
        const auto meta = db->metadata();
        out << QStringLiteral("name=%1").arg(meta->name());
        out << QStringLiteral("description=%1").arg(meta->description());
        out << QStringLiteral("recycleBin=%1").arg(meta->recycleBinEnabled());
        out << QStringLiteral("historyMaxItems=%1").arg(meta->historyMaxItems());
        out << QStringLiteral("historyMaxSize=%1").arg(meta->historyMaxSize());
        out << QStringLiteral("maintenanceHistoryDays=%1").arg(meta->maintenanceHistoryDays());
        out << QStringLiteral("keyComponents=%1").arg(db->key() ? db->key()->keys().size() : -1);
        out << QStringLiteral("challengeResponseKeys=%1")
                   .arg(db->key() ? db->key()->challengeResponseKeys().size() : -1);
        return out;
    }

    // The password may only live in the existing password controls.
    bool passwordOnlyInPasswordControls(QWidget* root, const QString& password)
    {
        auto objects = root->findChildren<QObject*>();
        objects.append(root);
        for (auto object : objects) {
            for (const auto& name : object->dynamicPropertyNames()) {
                if (object->property(name.constData()).toString().contains(password)) {
                    qWarning() << "Password in dynamic property" << name << "of" << object;
                    return false;
                }
            }
            const bool existingEdit = object->inherits("QLineEdit") && object->parent()
                && object->parent()->inherits("PasswordWidget");
            const bool existingWidget = object->inherits("PasswordWidget");
            const auto meta = object->metaObject();
            for (int i = 0; i < meta->propertyCount(); ++i) {
                const auto property = meta->property(i);
                if (property.metaType().id() != QMetaType::QString) {
                    continue;
                }
                const QByteArray name(property.name());
                if ((existingEdit && (name == "text" || name == "displayText" || name == "selectedText"))
                    || (existingWidget && name == "text")) {
                    continue;
                }
                if (property.read(object).toString().contains(password)) {
                    qWarning() << "Password in property" << name << "of" << object;
                    return false;
                }
            }
        }
        return true;
    }
} // namespace

class TestQaflNewVault : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        Application::bootstrap("en_US");
        applyTheme("light");
        qputenv("QAFL_NO_MOTION", "1");
        m_backupBefore = config()->get(Config::BackupBeforeSave);
    }

    void cleanupTestCase()
    {
        config()->set(Config::BackupBeforeSave, m_backupBefore);
    }

    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QSKIP("Set QAFL_SHOT_DIR to capture the new-vault steps.");
        }
        config()->set(Config::BackupBeforeSave, false);
        {
            auto wizard = showWizard();
            QTest::keyClicks(wizard->currentPage()->findChild<QLineEdit*>("databaseName"), " Home");
            QVERIFY(takeShot(wizard.get(), "newvault-step1-light.png"));
            QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
            QCOMPARE(wizard->currentId(), 1);
            QVERIFY(takeShot(wizard.get(), "newvault-step2-light.png"));
            QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
            QCOMPARE(wizard->currentId(), 2);
            typePassword(wizard->currentPage(), FixturePassword);
            wizard->currentPage()->findChild<QCheckBox*>("qaflBackupCheck")->setChecked(true);
            QTest::qWait(700); // the pins have dropped
            QVERIFY(takeShot(wizard.get(), "newvault-step3-light.png"));
            wizard->reject();
        }
        applyTheme("dark");
        {
            auto wizard = showWizard();
            toPasswordPage(*wizard);
            typePassword(wizard->currentPage(), FixturePassword);
            QTest::qWait(700);
            QVERIFY(takeShot(wizard.get(), "newvault-step3-dark.png"));
            wizard->reject();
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
        {
            auto wizard = showWizard(Qt::RightToLeft);
            QVERIFY(wizard->currentPage()->findChild<QLabel*>("qaflStepTitle")->text().contains(
                QStringLiteral("خزنتك")));
            QVERIFY(takeShot(wizard.get(), "newvault-step1-rtl.png"));
            QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
            QVERIFY(takeShot(wizard.get(), "newvault-step2-rtl.png"));
            QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
            typePassword(wizard->currentPage(), FixturePassword);
            QTest::qWait(700);
            QVERIFY(takeShot(wizard.get(), "newvault-step3-rtl.png"));
            wizard->reject();
        }
    }

    void qaflShowsThreeSteps()
    {
        applyTheme("light");
        auto wizard = showWizard();
        QCOMPARE(wizard->pageIds(), (QList<int>{0, 1, 2}));
        const auto step = [&](int id) { return wizard->page(id)->findChild<QLabel*>("qaflStepLabel")->text(); };
        const auto title = [&](int id) { return wizard->page(id)->findChild<QLabel*>("qaflStepTitle")->text(); };
        QCOMPARE(step(0), QString("Step 1 of 3"));
        QCOMPARE(title(0), QString("Name your vault"));
        QCOMPARE(wizard->page(0)->findChild<QLabel*>("qaflStepSubtitle")->text(),
                 QString("Give your vault a name. You can change it later."));
        QCOMPARE(step(1), QString("Step 2 of 3"));
        QCOMPARE(title(1), QString("Security settings"));
        QCOMPARE(wizard->page(1)->findChild<QLabel*>("qaflStepSubtitle")->text(),
                 QString("The recommended settings are already chosen. Only change them if you know what you need."));
        QCOMPARE(step(2), QString("Step 3 of 3"));
        QCOMPARE(title(2), QString("Choose your master password"));
        QVERIFY(!wizard->findChild<QWidget*>("qaflNewVaultAdvanced"));

        auto name = wizard->currentPage()->findChild<QLineEdit*>("databaseName");
        QVERIFY(name->height() >= 40);
        QCOMPARE(nextButton(*wizard)->text(), QString("Continue"));
        QVERIFY(nextButton(*wizard)->isDefault());

        // Upstream navigation: every page, one at a time.
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 1);
        auto slider = wizard->currentPage()->findChild<QSlider*>("decryptionTimeSlider");
        QVERIFY(slider);
        QTRY_VERIFY(slider->isVisible());
        QCOMPARE(slider->value(), 10);
        QVERIFY(wizard->currentPage()->findChild<QTabWidget*>("encryptionSettingsTabWidget"));
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 2);
        QTRY_VERIFY(passwordLine(wizard->currentPage(), "enterPasswordEdit")->hasFocus());

        // The master password step has the plain, non-alarming warning.
        auto note = wizard->currentPage()->findChild<QWidget*>("qaflPasswordNote");
        QVERIFY(note && note->isVisible());
        QCOMPARE(note->property("qaflNote").toString(), QString("info"));
        QCOMPARE(note->findChild<QLabel*>("qaflPasswordNoteText")->text(),
                 QString("Qafl cannot recover this password. Write it down and keep it somewhere safe."));
        QVERIFY(passwordLine(wizard->currentPage(), "enterPasswordEdit")->height() >= 40);
        QVERIFY(wizard->currentPage()->findChild<QPushButton*>("additionalKeyOptionsToggle")->isVisible());
        QVERIFY(wizard->currentPage()->isFinalPage());
        QCOMPARE(wizard->button(QWizard::FinishButton)->text(), QString("Create vault"));
        QCOMPARE(wizard->currentPage()->findChild<QLabel*>("qaflBackupTitle")->text(), QString("Automatic backups"));
        QVERIFY(!wizard->currentPage()->findChild<QCheckBox*>("qaflBackupCheck")->isChecked());

        QTest::mouseClick(wizard->button(QWizard::BackButton), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 1);
        QTest::mouseClick(wizard->button(QWizard::BackButton), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 0);
        wizard->reject();
    }

    // The first pin drops for a strong password, the second once it was typed again. The door never gets
    // ahead of the fields: a change that breaks either lifts its pin.
    void pinsFollowThePassword()
    {
        applyTheme("light");
        auto wizard = showWizard();
        auto* door = wizard->findChild<Qafl::Door::Side*>("qaflNewVaultDoor");
        QVERIFY(door && door->isVisible());
        const auto pins = [&] {
            return std::pair(door->surface()->isPinHome(true), door->surface()->isPinHome(false));
        };
        const auto none = std::pair(false, false);
        QVERIFY(pins() == none);
        toPasswordPage(*wizard);
        auto* page = wizard->currentPage();
        QVERIFY(!page->findChild<PasswordWidget*>("enterPasswordEdit")->parentWidget()->findChild<QPushButton*>("cancelButton"));
        auto* enter = passwordLine(page, "enterPasswordEdit");
        auto* repeat = passwordLine(page, "repeatPasswordEdit");
        enter->setText("1234");
        repeat->setText("1234");
        QTest::qWait(400);
        QVERIFY(pins() == none);
        enter->setText(FixturePassword);
        QTRY_VERIFY(pins() == std::pair(true, false));
        repeat->setText(FixturePassword);
        QTRY_VERIFY(pins() == std::pair(true, true));
        repeat->setText(QString(FixturePassword) + "x");
        QTRY_VERIFY(pins() == std::pair(true, false));
        // The door stands beside the fields, never over them.
        for (auto* field : {enter, repeat}) {
            const auto left = field->mapTo(wizard.get(), QPoint()).x();
            QVERIFY(left >= door->mapTo(wizard.get(), QPoint(door->width(), 0)).x());
        }
        wizard->reject();
    }

    void passwordFieldsAreNamedAndLtr()
    {
        applyTheme("light");
        auto wizard = showWizard(Qt::RightToLeft);
        toPasswordPage(*wizard);
        QCOMPARE(wizard->currentId(), 2);
        auto* page = wizard->currentPage();
        for (auto name : {"enterPasswordEdit", "repeatPasswordEdit"}) {
            auto* field = page->findChild<PasswordWidget*>(name);
            QVERIFY(field);
            auto* line = passwordLine(page, name);
            QVERIFY(line);
            QVERIFY(!line->accessibleName().isEmpty());
            QCOMPARE(line->accessibleName(), field->accessibleName());
            QCOMPARE(line->layoutDirection(), Qt::RightToLeft);
            QVERIFY(line->alignment() & Qt::AlignLeft);
            QVERIFY(line->alignment() & Qt::AlignAbsolute);
        }
    }

    void backupTogglePrecedesAdvancedInTabOrder()
    {
        applyTheme("light");
        auto wizard = showWizard();
        toPasswordPage(*wizard);
        QCOMPARE(wizard->currentId(), 2);
        auto* backups = wizard->currentPage()->findChild<QCheckBox*>("qaflBackupCheck");
        auto* advanced = wizard->currentPage()->findChild<QPushButton*>("additionalKeyOptionsToggle");
        QVERIFY(backups && advanced);
        backups->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(backups->hasFocus());
        QTest::keyClick(backups, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), advanced);
    }

    void backupCheckboxUsesExistingConfigKey()
    {
        applyTheme("light");
        const auto restore = qScopeGuard([this] { config()->set(Config::BackupBeforeSave, m_backupBefore); });
        const auto finish = [](bool wantBackup, bool& before) {
            auto wizard = showWizard();
            toPasswordPage(*wizard);
            typePassword(wizard->currentPage(), FixturePassword);
            if (wizard->currentId() != 2) {
                return false;
            }
            auto check = wizard->currentPage()->findChild<QCheckBox*>("qaflBackupCheck");
            before = check->isChecked();
            // Nothing is written before the vault is created.
            if (check->isEnabled()) {
                check->setChecked(wantBackup);
            }
            if (config()->get(Config::BackupBeforeSave).toBool() != before) {
                return false;
            }
            wizard->accept();
            return wizard->result() == QDialog::Accepted;
        };

        bool initial = true;
        config()->set(Config::BackupBeforeSave, false);
        QVERIFY(finish(true, initial));
        QVERIFY(!initial);
        QCOMPARE(config()->get(Config::BackupBeforeSave).toBool(), true);

        QVERIFY(finish(false, initial));
        QVERIFY(initial); // read from the existing key
        QCOMPARE(config()->get(Config::BackupBeforeSave).toBool(), false);

        // Cancelling changes nothing.
        config()->set(Config::BackupBeforeSave, true);
        {
            auto wizard = showWizard();
            toPasswordPage(*wizard);
            typePassword(wizard->currentPage(), FixturePassword);
            auto check = wizard->currentPage()->findChild<QCheckBox*>("qaflBackupCheck");
            QVERIFY(check->isChecked());
            check->setChecked(false);
            wizard->reject();
        }
        QCOMPARE(config()->get(Config::BackupBeforeSave).toBool(), true);

        // The gray line shows the existing pattern setting.
        auto wizard = showWizard();
        toPasswordPage(*wizard);
        typePassword(wizard->currentPage(), FixturePassword);
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        auto where = wizard->currentPage()->findChild<QLabel*>("qaflBackupWhere");
        QVERIFY(where->text().contains(config()->get(Config::BackupFilePathPattern).toString()));
        QCOMPARE(where->property("qaflSecondary").toBool(), true);
        wizard->reject();
    }

    void finishedVaultMatchesClassicWizard()
    {
        const auto restore = qScopeGuard([this] { config()->set(Config::BackupBeforeSave, m_backupBefore); });
        const auto create = [](bool qafl) {
            applyTheme(qafl ? "light" : "classic");
            auto wizard = showWizard();
            auto name = wizard->currentPage()->findChild<QLineEdit*>("databaseName");
            name->selectAll();
            QTest::keyClicks(name, "Same vault");
            QTest::keyClicks(wizard->currentPage()->findChild<QLineEdit*>("databaseDescription"), "Same description");
            if (qafl) {
                toPasswordPage(*wizard);
            } else {
                wizard->next();
                wizard->next();
            }
            if (wizard->currentId() != 2) {
                return QStringList{"never reached the password page"};
            }
            auto slider = wizard->page(1)->findChild<QSlider*>("decryptionTimeSlider");
            const int target = slider ? slider->value() : -1;
            typePassword(wizard->currentPage(), FixturePassword);
            wizard->accept();
            if (wizard->result() != QDialog::Accepted) {
                return QStringList{"wizard did not finish"};
            }
            auto db = wizard->takeDatabase();
            if (!db || !db->key() || !db->kdf()) {
                return QStringList{"no database"};
            }
            auto out = describe(db, target);
            out << QStringLiteral("passwordKeyUnlocks=%1").arg(db->key()->keys().size() == 1);
            return out;
        };
        const auto classic = create(false);
        const auto qafl = create(true);
        qInfo().noquote() << "Classic wizard vault:\n " << classic.join(QStringLiteral("\n  "));
        QVERIFY2(classic.size() > 5, qPrintable(classic.join(',')));
        QCOMPARE(qafl, classic);
        QVERIFY(qafl.contains(QStringLiteral("decryptionTimeTarget=10")));
        QVERIFY(qafl.contains(QStringLiteral("kdf.hasRounds=1")));
        applyTheme("light");
    }

    void securitySettingsApply()
    {
        applyTheme("light");
        auto wizard = showWizard();
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 1);
        auto slider = wizard->currentPage()->findChild<QSlider*>("decryptionTimeSlider");
        QVERIFY(slider);
        slider->setValue(5);
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 2);
        typePassword(wizard->currentPage(), FixturePassword);
        wizard->accept();
        QCOMPARE(wizard->result(), static_cast<int>(QDialog::Accepted));
        auto db = wizard->takeDatabase();
        QVERIFY(db && db->kdf());
        QCOMPARE(db->metadata()->customData()->value("KPXC_DECRYPTION_TIME_PREFERENCE"), QString("500"));
    }

    void passwordStaysInPasswordControls()
    {
        applyTheme("light");
        auto wizard = showWizard();
        toPasswordPage(*wizard);
        typePassword(wizard->currentPage(), FixturePassword);
        QVERIFY(passwordOnlyInPasswordControls(wizard.get(), FixturePassword));
        wizard->accept();
        // The finished wizard does not keep the typed password in any non-password control either.
        QVERIFY(passwordOnlyInPasswordControls(wizard.get(), FixturePassword));
        QVERIFY(wizard->takeDatabase());
    }

    void classicIsUnchanged()
    {
        applyTheme("classic");
        const auto restore = qScopeGuard([] { applyTheme("light"); });
        auto wizard = showWizard();
        QCOMPARE(wizard->pageIds(), (QList<int>{0, 1, 2}));
        QVERIFY(!wizard->findChild<QWidget*>("qaflStepLabel"));
        QVERIFY(!wizard->findChild<QWidget*>("qaflNewVaultAdvanced"));
        QVERIFY(!wizard->findChild<QWidget*>("qaflBackupCheck"));
        QVERIFY(!wizard->findChild<QWidget*>("qaflPasswordNote"));
        QCOMPARE(wizard->page(0)->title(), QString("General Database Information"));
        QCOMPARE(wizard->page(1)->title(), QString("Encryption Settings"));
        QCOMPARE(wizard->page(2)->title(), QString("Database Credentials"));
        QCOMPARE(wizard->currentPage()->findChild<QLabel*>("databaseNameLabel")->text(), QString("Database Name:"));
        QVERIFY(wizard->button(QWizard::FinishButton)->text() != QString("Create vault"));
        // Next walks every upstream page, one at a time.
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 1);
        QVERIFY(wizard->currentPage()->findChild<QSlider*>("decryptionTimeSlider")->isVisible());
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 2);
        QVERIFY(wizard->currentPage()->isFinalPage());
        QVERIFY(!wizard->currentPage()->findChild<QWidget*>("qaflPasswordNote"));
        QCOMPARE(wizard->currentPage()->findChild<QPushButton*>("additionalKeyOptionsToggle")->text(),
                 QString("Add additional protection…"));
        wizard->reject();
    }

private:
    QTemporaryDir m_configDir;
    QVariant m_backupBefore;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflNewVault test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflNewVault.moc"
