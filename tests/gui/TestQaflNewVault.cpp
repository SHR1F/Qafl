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
#include "crypto/Crypto.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "QaflScreenshotFont.h"
#include "QaflTextFields.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/qafl/vault/QaflNewPassword.h"
#include "gui/qafl/vault/QaflNewVault.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMetaProperty>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSlider>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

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

    void toPasswordPage(NewDatabaseWizard& wizard)
    {
        QTest::mouseClick(nextButton(wizard), Qt::LeftButton);
    }

    QAbstractButton* placeTile(const NewDatabaseWizard& wizard, const QString& title)
    {
        for (auto* tile : wizard.findChildren<QAbstractButton*>(QRegularExpression("^qaflNewVaultPlace_"))) {
            if (tile->accessibleName().contains(title)) {
                return tile;
            }
        }
        return nullptr;
    }

    QString note(const NewDatabaseWizard& wizard)
    {
        auto* note = wizard.findChild<QWidget*>("qaflNewVaultProblem");
        return note && !note->isHidden() ? note->accessibleName() : QString();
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
        QVERIFY(m_configDir.isValid() && m_dir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        Application::bootstrap("en_US");
        applyTheme("light");
        qputenv("QAFL_NO_MOTION", "1");
        m_backupBefore = config()->get(Config::BackupBeforeSave);
        // The only synced folder there is.
        for (const char* other : {"OneDriveConsumer", "OneDriveCommercial"}) {
            qunsetenv(other);
        }
        QVERIFY(QDir().mkpath(m_dir.filePath("OneDrive")));
        qputenv("OneDrive", m_dir.filePath("OneDrive").toUtf8());
    }

    void cleanupTestCase()
    {
        config()->set(Config::BackupBeforeSave, m_backupBefore);
    }

    void twoSteps()
    {
        applyTheme("light");
        auto wizard = showWizard();
        QCOMPARE(wizard->pageIds(), (QList<int>{0, 2}));
        const auto step = [&](int id) { return wizard->page(id)->findChild<QLabel*>("qaflStepLabel")->text(); };
        const auto title = [&](int id) { return wizard->page(id)->findChild<QLabel*>("qaflStepTitle")->text(); };
        QCOMPARE(step(0), QString("Step 1 of 2"));
        QCOMPARE(title(0), QString("Name it and pick a place"));
        QCOMPARE(step(2), QString("Step 2 of 2"));
        QCOMPARE(title(2), QString("Choose the one password to remember"));

        auto* name = wizard->currentPage()->findChild<QLineEdit*>("databaseName");
        QVERIFY(name->isVisible() && name->height() >= 40);
        QTRY_VERIFY(name->hasFocus());
        QVERIFY(!wizard->currentPage()->findChild<QLineEdit*>("databaseDescription")->isVisible());
        QCOMPARE(nextButton(*wizard)->text(), QString("Next"));
        QVERIFY(nextButton(*wizard)->isDefault());
        name->clear();
        toPasswordPage(*wizard);
        QCOMPARE(wizard->currentId(), 2);
        QCOMPARE(name->text(), QString("Passwords")); // a vault always has a name
        auto* enter = passwordLine(wizard->currentPage(), "enterPasswordEdit");
        QTRY_VERIFY(enter->hasFocus());
        QVERIFY(enter->height() >= 40);
        QVERIFY(wizard->currentPage()->isFinalPage());
        QCOMPARE(wizard->button(QWizard::FinishButton)->text(), QString("Create the vault"));
        // What few people need is one press away.
        QVERIFY(!wizard->findChild<QWidget*>("qaflNewVaultKeys")->isVisible());
        wizard->findChild<QAbstractButton*>("qaflNewVaultAdvanced")->click();
        QVERIFY(wizard->findChild<QWidget*>("qaflNewVaultKeys")->isVisible());

        // Going back and forth keeps what was typed.
        typePassword(wizard->currentPage(), FixturePassword);
        QTest::mouseClick(wizard->button(QWizard::BackButton), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 0);
        toPasswordPage(*wizard);
        QCOMPARE(passwordLine(wizard->currentPage(), "enterPasswordEdit")->text(), FixturePassword);
        QCOMPARE(passwordLine(wizard->currentPage(), "repeatPasswordEdit")->text(), FixturePassword);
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

    void aPasswordIsMeasuredInTime_data()
    {
        QTest::addColumn<QString>("password");
        QTest::addColumn<int>("bars");
        QTest::addColumn<bool>("strong");
        QTest::addColumn<QString>("words");
        QTest::newRow("nothing") << "" << 0 << false << "";
        QTest::newRow("a word") << "sunshine" << 1 << false << "Guessed in seconds";
        QTest::newRow("four words") << "river lantern maple window" << 2 << false << "Almost";
        QTest::newRow("six words") << "felucca mango window seven canyon orbit" << 4 << true << "centuries";
        QTest::newRow("random") << FixturePassword << 4 << true << "centuries";
    }

    void aPasswordIsMeasuredInTime()
    {
        QFETCH(QString, password);
        QFETCH(QString, words);
        const auto guess = Qafl::guess(password);
        QTEST(guess.bars, "bars");
        QTEST(guess.strong, "strong");
        QVERIFY2(guess.words.contains(words) && guess.words.isEmpty() == password.isEmpty(), qPrintable(guess.words));
    }

    void aSuggestedPasswordIsStrong()
    {
        QSet<QString> seen;
        for (int i = 0; i < 40; ++i) {
            const auto password = Qafl::suggestPassword();
            QVERIFY2(Qafl::guess(password).strong, qPrintable(QString::number(password.count(' ') + 1)));
            QVERIFY(password.count(' ') >= 5);
            seen.insert(password);
        }
        QCOMPARE(seen.size(), 40);

        applyTheme("light");
        auto wizard = showWizard();
        toPasswordPage(*wizard);
        auto* page = wizard->currentPage();
        typePassword(page, "something else");
        page->findChild<QPushButton*>("qaflSuggestPassword")->click();
        // Shown, so that it can be written down, and still to be typed once more.
        auto* enter = passwordLine(page, "enterPasswordEdit");
        QVERIFY(Qafl::guess(enter->text()).strong);
        QCOMPARE(enter->echoMode(), QLineEdit::Normal);
        QVERIFY(passwordLine(page, "repeatPasswordEdit")->text().isEmpty());
        wizard->reject();
    }

    void whatIsMissingIsSaidInItsPlace()
    {
        applyTheme("light");
        auto wizard = showWizard();
        toPasswordPage(*wizard);
        auto* page = wizard->currentPage();
        auto* enter = passwordLine(page, "enterPasswordEdit");
        auto* repeat = passwordLine(page, "repeatPasswordEdit");
        auto* finish = wizard->button(QWizard::FinishButton);
        QTest::mouseClick(finish, Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 2);
        QVERIFY(wizard->isVisible());
        QCOMPARE(page->findChild<QWidget*>("qaflStrengthLine")->accessibleName(), QString("Choose a password first."));
        QTRY_VERIFY(enter->hasFocus());

        const auto* same = page->findChild<QLabel*>("qaflSamePassword");
        QTest::keyClicks(enter, FixturePassword);
        QTest::mouseClick(finish, Qt::LeftButton);
        QVERIFY(wizard->isVisible());
        QCOMPARE(same->text(), QString("Type it once more, to be sure of it."));
        QTRY_VERIFY(repeat->hasFocus());
        // Half of it is not wrong yet.
        QTest::keyClicks(repeat, FixturePassword.left(6));
        QTRY_COMPARE(same->text(), QString());
        QTest::keyClicks(repeat, "?");
        QTRY_COMPARE(same->text(), QString("Not the same yet"));
        QTest::mouseClick(finish, Qt::LeftButton);
        QVERIFY(wizard->isVisible());
        repeat->setText(FixturePassword);
        QTRY_COMPARE(same->text(), QString("The same"));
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
            QVERIFY(Qafl::Test::readsLtrFromItsLabel(line));
        }
        wizard->reject();
    }

    void backupTogglePrecedesAdvancedInTabOrder()
    {
        applyTheme("light");
        auto wizard = showWizard();
        toPasswordPage(*wizard);
        auto* backups = wizard->currentPage()->findChild<QCheckBox*>("qaflBackupCheck");
        auto* advanced = wizard->currentPage()->findChild<QAbstractButton*>("qaflNewVaultAdvanced");
        QVERIFY(backups && advanced);
        backups->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(backups->hasFocus());
        QTest::keyClick(backups, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), advanced);
        wizard->reject();
    }

    void backupSwitchUsesExistingConfigKey()
    {
        applyTheme("light");
        const auto recent = config()->get(Config::LastDatabases);
        const auto restore = qScopeGuard([&] {
            config()->set(Config::BackupBeforeSave, m_backupBefore);
            config()->set(Config::LastDatabases, recent);
        });
        const auto offered = [](const char* place = nullptr) {
            auto wizard = showWizard();
            if (place) {
                placeTile(*wizard, place)->click();
            }
            toPasswordPage(*wizard);
            const bool on = wizard->findChild<QCheckBox*>("qaflBackupCheck")->isChecked();
            wizard->reject();
            return on;
        };
        // On for the first vault there is and for one that other devices can change too. Otherwise as it was.
        config()->set(Config::BackupBeforeSave, false);
        config()->set(Config::LastDatabases, QStringList());
        QVERIFY(offered());
        config()->set(Config::LastDatabases, QStringList{m_dir.filePath("old.kdbx")});
        QVERIFY(!offered());
#ifdef KPXC_FEATURE_NETWORK
        QVERIFY(offered("OneDrive"));
#endif
        QCOMPARE(config()->get(Config::BackupBeforeSave).toBool(), false); // closing the window changes nothing

        const auto finish = [](bool wanted) {
            auto wizard = showWizard();
            toPasswordPage(*wizard);
            typePassword(wizard->currentPage(), FixturePassword);
            auto* backups = wizard->findChild<QCheckBox*>("qaflBackupCheck");
            const bool before = config()->get(Config::BackupBeforeSave).toBool();
            if (backups->isChecked() != wanted) {
                backups->click();
            }
            // Nothing is written before the vault is created.
            const bool untouched = config()->get(Config::BackupBeforeSave).toBool() == before;
            wizard->accept();
            return untouched && wizard->result() == QDialog::Accepted;
        };
        QVERIFY(finish(true));
        QCOMPARE(config()->get(Config::BackupBeforeSave).toBool(), true);
        QVERIFY(offered()); // read from the existing key
        QVERIFY(finish(false));
        QCOMPARE(config()->get(Config::BackupBeforeSave).toBool(), false);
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
            int target = -1;
            wizard->next();
            if (qafl) {
                target = wizard->findChild<QComboBox*>("qaflNewVaultOpeningTime")->currentData().toInt();
            } else {
                target = wizard->currentPage()->findChild<QSlider*>("decryptionTimeSlider")->value();
                wizard->next();
            }
            if (wizard->currentId() != 2) {
                return QStringList{"never reached the password page"};
            }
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

    void openingTimeApplies()
    {
        applyTheme("light");
        const auto rounds = [](int tenths, QString& saved) {
            auto wizard = showWizard();
            toPasswordPage(*wizard);
            auto* time = wizard->findChild<QComboBox*>("qaflNewVaultOpeningTime");
            time->setCurrentIndex(time->findData(tenths));
            typePassword(wizard->currentPage(), FixturePassword);
            wizard->accept();
            const auto vault = wizard->takeDatabase();
            saved = vault->metadata()->customData()->value("KPXC_DECRYPTION_TIME_PREFERENCE");
            return vault->kdf()->rounds();
        };
        QString quick;
        QString slow;
        const int few = rounds(5, quick);
        const int many = rounds(50, slow);
        QCOMPARE(quick, QString("500"));
        QCOMPARE(slow, QString("5000"));
        QVERIFY2(many > few, qPrintable(QString("%1 %2").arg(few).arg(many)));
    }

    void passwordStaysInPasswordControls()
    {
        applyTheme("light");
        auto wizard = showWizard();
        toPasswordPage(*wizard);
        typePassword(wizard->currentPage(), FixturePassword);
        QTest::qWait(300); // measured
        QVERIFY(passwordOnlyInPasswordControls(wizard.get(), FixturePassword));
        wizard->accept();
        // The finished wizard does not keep the typed password in any non-password control either.
        QVERIFY(passwordOnlyInPasswordControls(wizard.get(), FixturePassword));
        QVERIFY(wizard->takeDatabase());
    }

    void fileNamesFitEverySystem()
    {
        const auto name = [this](const QString& vault) {
            return QFileInfo(Qafl::NewVault::buildUniqueVaultPath(m_dir.path(), vault)).fileName();
        };
        QCOMPARE(name("Home"), QString("Home.kdbx"));
        QCOMPARE(name("  Home.kdbx "), QString("Home.kdbx"));
        QCOMPARE(name("a/b\\c:d*e?\"<>|"), QString("a_b_c_d_e_____.kdbx"));
        QCOMPARE(name("ends with dots. ."), QString("ends with dots.kdbx"));
        QCOMPARE(name(" "), QString("Passwords.kdbx"));
        QCOMPARE(name("..."), QString("Passwords.kdbx"));
        QCOMPARE(name(QString::fromUtf8("خزنة البيت")), QString::fromUtf8("خزنة البيت.kdbx"));
    }

    // Kept where it was chosen, without a file window, and never over a file that is there.
    void theVaultIsKeptInItsPlace()
    {
#ifndef KPXC_FEATURE_NETWORK
        QSKIP("There are no synced folders in this build.");
#endif
        applyTheme("light");
        const auto folder = m_dir.filePath("OneDrive/Qafl");
        QVERIFY(QDir().mkpath(folder));
        QFile taken(folder + "/Home.kdbx");
        QVERIFY(taken.open(QIODevice::WriteOnly));
        taken.write("someone's");
        taken.close();

        Qafl::NewVault::CreationIntent intent;
        intent.keepAtOnce = true;
        auto wizard = showWizard();
        Qafl::NewVault::follow(wizard.get(), &intent);
        wizard->findChild<QLineEdit*>("databaseName")->setText("Home");
        auto* tile = placeTile(*wizard, "OneDrive");
        QVERIFY(tile);
        tile->click();
        QVERIFY(wizard->findChild<QWidget*>("qaflNewVaultFile")->property("accessibleName").toString().contains("Home-2.kdbx"));
        toPasswordPage(*wizard);
        typePassword(wizard->currentPage(), FixturePassword);
        QTest::mouseClick(wizard->button(QWizard::FinishButton), Qt::LeftButton);
        QCOMPARE(wizard->result(), static_cast<int>(QDialog::Accepted));
        const auto vault = wizard->takeDatabase();
        QVERIFY2(intent.kept && intent.problem.isEmpty(), qPrintable(intent.problem));
        QVERIFY(intent.isCloudBacked());
        QCOMPARE(QFileInfo(vault->filePath()), QFileInfo(folder + "/Home-2.kdbx"));
        QVERIFY(taken.open(QIODevice::ReadOnly));
        QCOMPARE(taken.readAll(), QByteArray("someone's"));

        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(FixturePassword));
        Database again;
        QString error;
        QVERIFY2(again.open(vault->filePath(), key, &error), qPrintable(error));
        QCOMPARE(again.metadata()->name(), QString("Home"));
    }

    void aPlaceThatDoesNotWorkIsSaidAtOnce()
    {
#ifndef KPXC_FEATURE_NETWORK
        QSKIP("There are no cloud accounts in this build.");
#endif
        applyTheme("light");
        auto wizard = showWizard();
        placeTile(*wizard, "Cloud account")->click();
        QVERIFY(note(*wizard).isEmpty());
        toPasswordPage(*wizard);
        QCOMPARE(wizard->currentId(), 0);
        QCOMPARE(note(*wizard), QString("Sign in to Google Drive first."));
        auto* provider = wizard->findChild<QComboBox*>("qaflNewVaultProvider");
        provider->setCurrentIndex(2);
        QVERIFY(note(*wizard).isEmpty());
        toPasswordPage(*wizard);
        QCOMPARE(wizard->currentId(), 0);
        QVERIFY(!note(*wizard).isEmpty());
        // Another place needs none of it.
        placeTile(*wizard, "This computer")->click();
        QVERIFY(note(*wizard).isEmpty());

        // A file stands where the folder should be.
        QFile block(m_dir.filePath("block"));
        QVERIFY(block.open(QIODevice::WriteOnly));
        block.close();
        qputenv("OneDrive", m_dir.filePath("block").toUtf8());
        const auto back = qScopeGuard([this] { qputenv("OneDrive", m_dir.filePath("OneDrive").toUtf8()); });
        Qafl::NewVault::CreationIntent intent;
        intent.localDirectory = m_dir.filePath("block/Qafl");
        auto vault = QSharedPointer<Database>::create();
        vault->setKey(QSharedPointer<CompositeKey>::create());
        Qafl::NewVault::keep(vault, intent);
        QVERIFY(!intent.kept);
        QVERIFY(intent.problem.contains("could not write"));
        QVERIFY(vault->filePath().isEmpty());
        wizard->reject();
    }

    // The window closes, the vault is open and saved, and nothing asks for a file.
    void aNewVaultIsReadyToUse()
    {
        applyTheme("light");
        config()->set(Config::LastDatabases, QStringList());
        auto window = std::make_unique<MainWindow>();
        window->resize(1100, 760);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window.get()));
        auto* tabs = window->findChild<DatabaseTabWidget*>();
        QTimer::singleShot(200, window.get(), [&] {
            auto* wizard = window->findChild<NewDatabaseWizard*>();
            QVERIFY(wizard);
            wizard->findChild<QLineEdit*>("databaseName")->setText("Ready");
            if (auto* tile = placeTile(*wizard, "OneDrive")) {
                tile->click();
            }
            wizard->next();
            typePassword(wizard->currentPage(), FixturePassword);
            wizard->accept();
        });
        auto* vault = tabs->newDatabase();
        QVERIFY(vault && !vault->isLocked());
        QTRY_VERIFY(window->findChild<QDialog*>("qaflVaultReady"));
        auto* ready = window->findChild<QDialog*>("qaflVaultReady");
        QVERIFY(ready->isVisible());
        QVERIFY(ready->findChild<QAbstractButton*>("qaflReadySheet"));
        ready->accept();
        QCOMPARE(QFileInfo(vault->database()->filePath()).completeBaseName(), QString("Ready"));
        QVERIFY(!vault->database()->isModified());
        QTRY_VERIFY(vault->findChild<QWidget*>("qaflEmptyCreate")->isVisible());
        QVERIFY(tabs->closeDatabaseTab(0));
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
        QVERIFY(!wizard->findChild<QWidget*>("qaflSuggestPassword"));
        QCOMPARE(wizard->page(0)->title(), QString("General Vault Information"));
        QCOMPARE(wizard->page(1)->title(), QString("Encryption Settings"));
        QCOMPARE(wizard->page(2)->title(), QString("Vault Credentials"));
        QCOMPARE(wizard->currentPage()->findChild<QLabel*>("databaseNameLabel")->text(), QString("Vault Name:"));
        QVERIFY(wizard->button(QWizard::FinishButton)->text() != QString("Create the vault"));
        // Next walks every upstream page, one at a time.
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 1);
        QVERIFY(wizard->currentPage()->findChild<QSlider*>("decryptionTimeSlider")->isVisible());
        QTest::mouseClick(nextButton(*wizard), Qt::LeftButton);
        QCOMPARE(wizard->currentId(), 2);
        QVERIFY(wizard->currentPage()->isFinalPage());
        QVERIFY(!wizard->currentPage()->findChild<QWidget*>("qaflSuggestPassword"));
        QCOMPARE(wizard->currentPage()->findChild<QPushButton*>("additionalKeyOptionsToggle")->text(),
                 QString("Add additional protection…"));
        wizard->reject();
    }

private:
    QTemporaryDir m_configDir;
    QTemporaryDir m_dir;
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
