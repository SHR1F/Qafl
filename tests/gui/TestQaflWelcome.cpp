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
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/FileDialog.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/WelcomeWidget.h"
#include "gui/group/GroupView.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflSettings.h"
#include "gui/widgets/ElidedLabel.h"
#include "gui/wizard/ImportWizard.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QAction>
#include <QDir>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QGraphicsEffect>
#include <QMetaProperty>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTranslator>

#include <array>
#include <memory>
#include <vector>

namespace
{
    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
    }

    DatabaseWidget* showEmptyVault(MainWindow& window)
    {
        auto vault = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("onboarding-fixture"));
        vault->setKey(key, false, false, false);
        vault->rootGroup()->setName("Personal");
        auto tabs = window.findChild<DatabaseTabWidget*>();
        auto widget = new DatabaseWidget(vault, tabs);
        tabs->addDatabaseTab(widget);
        return widget;
    }

    QLineEdit* passwordEdit(DatabaseOpenWidget* open)
    {
        return open->findChild<PasswordWidget*>("editPassword")->findChild<QLineEdit*>("passwordEdit");
    }

    void verifyPasswordIsOnlyInExistingControls(DatabaseOpenWidget* open, QLineEdit* edit, const QString& password)
    {
        const auto passwordWidget = open->findChild<PasswordWidget*>("editPassword");
        auto objects = open->findChildren<QObject*>();
        objects.append(open);
        for (auto object : objects) {
            for (const auto& name : object->dynamicPropertyNames()) {
                QVERIFY(!object->property(name.constData()).toString().contains(password));
            }
            const auto meta = object->metaObject();
            for (int i = 0; i < meta->propertyCount(); ++i) {
                const auto property = meta->property(i);
                const QByteArray name(property.name());
                if (property.metaType().id() != QMetaType::QString
                    || (object == passwordWidget && name == "text")
                    || (object == edit && (name == "text" || name == "displayText" || name == "selectedText"))) {
                    continue;
                }
                QVERIFY(!property.read(object).toString().contains(password));
            }
        }
    }

    bool takeShot(QWidget* widget, const QString& name)
    {
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        QCoreApplication::processEvents();
        return (directory.exists() || QDir().mkpath(directory.absolutePath()))
            && widget->grab().save(directory.filePath(name));
    }
} // namespace

class TestQaflWelcome : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::GUI_ShowExpiredEntriesOnDatabaseUnlock, false);
        config()->set(Config::Security_QuickUnlock, false);
        config()->set(Config::RememberLastDatabases, true);
        Application::bootstrap("en_US");
        applyTheme("light");
        qputenv("QAFL_NO_MOTION", "1");
        m_fixture = QDir::toNativeSeparators(QDir(KEEPASSX_TEST_DATA_DIR).filePath("NewDatabase.kdbx"));
        QVERIFY(QFileInfo::exists(m_fixture));
    }

    void init()
    {
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        config()->set(Config::LastDatabases, QStringList());
    }

    // Runs first: later windows stay alive, and a theme switch crashes in Qt with stale hidden windows.
    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QSKIP("Set QAFL_SHOT_DIR to capture the onboarding screens.");
        }
        const auto shot = [this](const QString& suffix, Qt::LayoutDirection direction) {
            config()->set(Config::LastDatabases,
                          QStringList{m_fixture, "C:/Users/Alex Morgan/Documents/Team vaults/Shared accounts.kdbx"});
            // Reuse the light window for the dark pass: theme changes are applied to a live window.
            auto window = suffix == "dark" ? m_windows.back().get() : makeWindow(direction);
            auto tabs = window->findChild<DatabaseTabWidget*>();
            auto welcome = window->findChild<WelcomeWidget*>();
            if (direction == Qt::RightToLeft) {
                QCOMPARE(welcome->findChild<QLabel*>("welcomeLabel")->text(),
                         QStringLiteral("\u0645\u0631\u062d\u0628\u064b\u0627 \u0628\u0643 \u0641\u064a \u0642\u0641\u0644"));
            }
            QVERIFY(takeShot(window, "welcome-" + suffix + ".png"));
            tabs->addDatabaseTab(m_fixture);
            auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
            QVERIFY(open->isVisible());
            QVERIFY(takeShot(window, "unlock-" + suffix + ".png"));
            if (suffix == "light") {
                passwordEdit(open)->setText("wrong");
                open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                QVERIFY(takeShot(window, "unlock-error-light.png"));
            }
            QVERIFY(tabs->closeDatabaseTab(0));
            {
                auto vault = showEmptyVault(*window);
                QTRY_VERIFY(vault->findChild<QWidget*>("qaflEmptyState")->isVisible());
                QVERIFY(takeShot(window, "empty-" + suffix + ".png"));
                vault->database()->markAsClean();
                QVERIFY(tabs->closeDatabaseTab(0));
            }
        };
        shot("light", Qt::LeftToRight);
        applyTheme("dark");
        shot("dark", Qt::LeftToRight);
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
        shot("rtl", Qt::RightToLeft);
    }

    void welcomeActionsAndRecents()
    {
        auto window = makeWindow();
        auto page = window->findChild<WelcomeWidget*>();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        auto recent = page->findChild<QListWidget*>("recentListWidget");
        const std::array<const char*, 3> cards{"qaflWelcomeCreate", "qaflWelcomeOpen", "qaflWelcomeImport"};
        const std::array<const char*, 3> names{"Create a new vault", "Open an existing vault", "Import from another app"};
        for (size_t i = 0; i < cards.size(); ++i) {
            auto card = page->findChild<QPushButton*>(cards[i]);
            QVERIFY(card && card->isVisible());
            QCOMPARE(card->accessibleName(), QString::fromLatin1(names[i]));
            QVERIFY(card->height() >= 64);
        }
        QVERIFY(recent->isHidden());
        page->findChild<QPushButton*>(cards[0])->setFocus();
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget()->objectName(), QString::fromLatin1(cards[1]));
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget()->objectName(), QString::fromLatin1(cards[2]));

        bool sawNewWizard = false;
        QTimer dismissWizard;
        dismissWizard.setInterval(20);
        connect(&dismissWizard, &QTimer::timeout, window, [&] {
            if (auto wizard = window->findChild<NewDatabaseWizard*>()) {
                sawNewWizard = true;
                wizard->reject();
            }
        });
        dismissWizard.start();
        QSignalSpy create(window->findChild<QAction*>("actionDatabaseNew"), &QAction::triggered);
        QTest::keyClick(page->findChild<QPushButton*>(cards[0]), Qt::Key_Return);
        QCOMPARE(create.count(), 1);
        QVERIFY(sawNewWizard);
        dismissWizard.stop();

        QSignalSpy open(window->findChild<QAction*>("actionDatabaseOpen"), &QAction::triggered);
        fileDialog()->setNextFileName(m_fixture);
        QTest::mouseClick(page->findChild<QPushButton*>(cards[1]), Qt::LeftButton);
        QCOMPARE(open.count(), 1);
        QCOMPARE(tabs->count(), 1);
        QVERIFY(tabs->closeDatabaseTab(0));

        QSignalSpy import(window->findChild<QAction*>("actionImport"), &QAction::triggered);
        QTest::mouseClick(page->findChild<QPushButton*>(cards[2]), Qt::LeftButton);
        QCOMPARE(import.count(), 1);
        auto wizard = window->findChild<ImportWizard*>();
        QVERIFY(wizard && wizard->isVisible());
        wizard->reject();

        config()->set(Config::LastDatabases, QStringList{m_fixture});
        QCOMPARE(recent->count(), 1);
        QVERIFY(recent->isVisible());
        QCOMPARE(recent->item(0)->toolTip(), m_fixture);
        QCOMPARE(recent->sizeHintForRow(0), 44);
        recent->setCurrentRow(0);
        recent->setFocus();
        QTest::keyClick(recent, Qt::Key_Return);
        QCOMPARE(tabs->count(), 1);
        QVERIFY(tabs->closeDatabaseTab(0));
        QCOMPARE(recent->count(), 1);
        window->activateWindow();
        QApplication::setActiveWindow(window);
        recent->setCurrentRow(0);
        recent->setFocus();
        QTRY_VERIFY(recent->hasFocus());
        QTest::keyClick(recent, Qt::Key_Delete);
        QVERIFY(config()->get(Config::LastDatabases).toStringList().isEmpty());
        QVERIFY(!recent->isVisible());
    }

    void unlockUsesExistingFlow()
    {
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto vault = tabs->currentDatabaseWidget();
        auto open = vault->findChild<DatabaseOpenWidget*>();
        auto card = open->findChild<QWidget*>("formContainer");
        QVERIFY(card->isVisible());
        QVERIFY(card->property("qaflUnlockCard").toBool());
        QCOMPARE(card->maximumWidth(), 440);
        QCOMPARE(open->findChild<QLabel*>("labelHeadline")->text(), QString("Unlock NewDatabase"));
        auto path = open->findChild<ElidedLabel*>("fileNameLabel");
        QCOMPARE(path->toolTip(), path->rawText());
        auto message = card->findChild<MessageWidget*>("messageWidget");
        QVERIFY(message);
        auto unlock = card->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        auto edit = passwordEdit(open);
        QVERIFY(edit->height() >= 40);
        QCOMPARE(edit->echoMode(), QLineEdit::Password);
        const QString wrong = "incorrect-fixture-password-7f264";
        edit->setText(wrong);
        verifyPasswordIsOnlyInExistingControls(open, edit, wrong);
        QSignalSpy finished(open, &DatabaseOpenWidget::dialogFinished);
        QTest::mouseClick(unlock, Qt::LeftButton);
        QVERIFY(vault->isLocked());
        QCOMPARE(finished.count(), 0);
        QVERIFY(message->isVisible());
        QCOMPARE(message->messageType(), MessageWidget::Error);
        QVERIFY(!message->text().isEmpty());
        QVERIFY(edit->property("qaflUnlockError").toBool());
        verifyPasswordIsOnlyInExistingControls(open, edit, wrong);
        QVERIFY(!card->graphicsEffect()->isEnabled());
        for (auto animation : open->findChildren<QAbstractAnimation*>()) {
            QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        }

        QTest::keyClicks(edit, "a");
        QVERIFY(!edit->property("qaflUnlockError").toBool());
        QTest::keyClick(edit, Qt::Key_Return);
        QTRY_VERIFY(!vault->isLocked());
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.takeFirst().at(0).toBool(), true);
        QVERIFY(edit->text().isEmpty());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockMotionWhenEnabled()
    {
        Qafl::Motion::setEnabledOverride(true);
        const auto restore = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto card = open->findChild<QWidget*>("formContainer");
        auto effect = card->graphicsEffect();
        QVERIFY(effect->isEnabled());
        auto animation = effect->findChild<QAbstractAnimation*>();
        QCOMPARE(animation->duration(), 220);
        QTRY_VERIFY(!effect->isEnabled());
        passwordEdit(open)->setText("wrong");
        card->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QVERIFY(effect->isEnabled());
        QCOMPARE(animation->duration(), 300);
        open->hide();
        QVERIFY(!effect->isEnabled());
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void emptyVaultGroupAndSearch()
    {
        auto window = makeWindow();
        auto widget = showEmptyVault(*window);
        auto state = widget->findChild<QWidget*>("qaflEmptyState");
        auto create = state->findChild<QPushButton*>("qaflEmptyCreate");
        auto import = state->findChild<QPushButton*>("qaflEmptyImport");
        auto message = state->findChild<QLabel*>("qaflEmptyMessage");
        QTRY_VERIFY(state->isVisible());
        QVERIFY(create->isVisible() && import->isVisible());
        QSignalSpy imported(window->findChild<QAction*>("actionImport"), &QAction::triggered);
        QTest::mouseClick(import, Qt::LeftButton);
        QCOMPARE(imported.count(), 1);
        auto wizard = window->findChild<ImportWizard*>();
        QVERIFY(wizard && wizard->isVisible());
        wizard->reject();
        QSignalSpy created(window->findChild<QAction*>("actionEntryNew"), &QAction::triggered);
        QTest::keyClick(create, Qt::Key_Return);
        QCOMPARE(created.count(), 1);
        QVERIFY(widget->isEntryEditActive());
        auto editor = widget->findChild<QWidget*>("editEntryWidget");
        QVERIFY(QMetaObject::invokeMethod(editor, "cancel"));

        auto root = widget->database()->rootGroup();
        auto group = new Group;
        group->setName("Accounts");
        group->setParent(root);
        QVERIFY(state->isVisible());
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle("Example bank");
        entry->setGroup(group);
        QTRY_COMPARE(message->text(), QString("No items in this group"));
        QVERIFY(!create->isVisible() && !import->isVisible());
        widget->groupView()->setCurrentGroup(group);
        QTRY_VERIFY(!state->isVisible());
        widget->search("unknown <b> account");
        QTRY_VERIFY(state->isVisible());
        QCOMPARE(message->text(), QStringLiteral("No matches for “unknown <b> account”"));
        QCOMPARE(message->textFormat(), Qt::PlainText);
        QVERIFY(!create->isVisible() && !import->isVisible());
        widget->search("Example");
        QTRY_VERIFY(!state->isVisible());
        widget->endSearch();
        widget->database()->recycleEntry(entry);
        QTRY_VERIFY(state->isVisible() && create->isVisible());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Columns);
        QTRY_VERIFY(!state->isVisible());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        QTRY_VERIFY(state->isVisible());
        widget->database()->markAsClean();
        QVERIFY(window->findChild<DatabaseTabWidget*>()->closeDatabaseTab(0));
    }

    void classic()
    {
        applyTheme("classic");
        auto window = makeWindow();
        auto welcome = window->findChild<WelcomeWidget*>();
        QVERIFY(welcome->isVisible());
        QVERIFY(welcome->findChild<QPushButton*>("buttonNewDatabase")->isVisible());
        QVERIFY(welcome->findChild<QPushButton*>("buttonOpenDatabase")->isVisible());
        QVERIFY(welcome->findChild<QPushButton*>("buttonImport")->isVisible());
        QVERIFY(!welcome->findChild<QWidget*>("qaflWelcomeColumn"));
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        QVERIFY(open->isVisible());
        QVERIFY(!open->findChild<QWidget*>("formContainer")->property("qaflUnlockCard").isValid());
        QVERIFY(tabs->closeDatabaseTab(0));
        QVERIFY(!showEmptyVault(*window)->findChild<QWidget*>("qaflEmptyState"));
    }

private:
    MainWindow* makeWindow(Qt::LayoutDirection direction = Qt::LeftToRight)
    {
        // MainWindow registers its actions in the process-wide ActionCollection.
        if (!m_windows.empty()) {
            m_windows.back()->hide();
        }
        m_windows.push_back(std::make_unique<MainWindow>());
        auto window = m_windows.back().get();
        window->setLayoutDirection(direction);
        if (qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            window->setAllowScreenCapture(true);
        }
        window->resize(1080, 760);
        window->show();
        window->activateWindow();
        QApplication::setActiveWindow(window);
        QCoreApplication::processEvents();
        return window;
    }

    QTemporaryDir m_configDir;
    QString m_fixture;
    std::vector<std::unique_ptr<MainWindow>> m_windows;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflWelcome test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflWelcome.moc"
