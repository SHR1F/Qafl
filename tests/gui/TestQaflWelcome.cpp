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
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/widgets/ElidedLabel.h"
#include "gui/wizard/ImportWizard.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QAccessible>
#include <QAction>
#include <QDir>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QGraphicsEffect>
#include <QListWidget>
#include <QMetaProperty>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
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
        config()->set(Config::RememberLastKeyFiles, true);
        config()->set(Config::LastKeyFiles, QVariantHash());
        config()->set(Config::LastChallengeResponse, QVariantHash());
    }

    void selectedRecentVaultUsesSelectedCaptionToken()
    {
        applyTheme("dark");
        const auto restore = qScopeGuard([] { applyTheme("light"); });
        // Render the isolated delegate before tests that retain hidden MainWindows.
        WelcomeWidget welcome;
        QAction create(&welcome), open(&welcome), import(&welcome);
        Qafl::Onboarding::installWelcome(&welcome, &create, &open, &import);
        auto* recent = welcome.findChild<QListWidget*>("recentListWidget");
        QVERIFY(recent);
        recent->clear();
        recent->addItem(QStringLiteral("C:/WWWWWWWWWWWWWWWWWWWWWWWW/example.kdbx"));
        QStyleOptionViewItem option;
        option.initFrom(recent);
        option.widget = recent;
        option.rect = QRect(0, 0, 400, 56);
        option.state = QStyle::State_Enabled | QStyle::State_Selected;
        const auto colors = Qafl::current();
        QImage image(option.rect.size(), QImage::Format_RGB32);
        image.fill(QColor(colors.bgSurface));
        QPainter painter(&image);
        const auto index = recent->model()->index(0, 0);
        recent->itemDelegateForIndex(index)->paint(&painter, option, index);
        painter.end();

        const int captionHeight = QFontMetrics(Qafl::Type::caption()).height();
        const int titleHeight = QFontMetrics(Qafl::Type::bodyStrong()).height();
        const int captionTop = (image.height() - captionHeight + titleHeight) / 2;
        int maxCaptionRed = 0;
        for (int y = captionTop; y < captionTop + captionHeight; ++y) {
            for (int x = 12; x < image.width() - 12; ++x) {
                maxCaptionRed = qMax(maxCaptionRed, image.pixelColor(x, y).red());
            }
        }
        QVERIFY(maxCaptionRed > QColor(colors.textSecondary).red());
        QVERIFY(maxCaptionRed <= QColor(colors.textSelectedSecondary).red());
    }

    void unlockScreenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QSKIP("Set QAFL_SHOT_DIR to capture the identity C unlock screen.");
        }
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        const auto waitForHardwarePoll = [](DatabaseOpenWidget* open) {
            QTRY_VERIFY(open->findChild<QProgressBar*>("hardwareKeyProgress")->isHidden());
        };
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        waitForHardwarePoll(open);
        QVERIFY(takeShot(window, "unlock-warm-light.png"));
        auto more = open->findChild<QPushButton*>("qaflUnlockMore");
        more->click();
        QTRY_VERIFY(open->findChild<QWidget*>("qaflUnlockHardwareStatus")->isVisible());
        QVERIFY(takeShot(window, "unlock-more-ways-light.png"));
        more->click();
        passwordEdit(open)->setText("incorrect-fixture");
        open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QTRY_VERIFY(!open->unlockingDatabase() && open->findChild<MessageWidget*>("messageWidget")->isVisible());
        QVERIFY(takeShot(window, "unlock-wrong-password-light.png"));
        QVERIFY(tabs->closeDatabaseTab(0));
        applyTheme("dark");
        tabs->addDatabaseTab(m_fixture);
        waitForHardwarePoll(tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>());
        QVERIFY(takeShot(window, "unlock-night-dark.png"));
        QVERIFY(tabs->closeDatabaseTab(0));
        applyTheme("light");

        {
            Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Cool);
            const auto restore = qScopeGuard([] { Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm); });
            tabs->addDatabaseTab(m_fixture);
            open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
            waitForHardwarePoll(open);
            QTRY_COMPARE(open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->text(), QString("Unlock"));
            QVERIFY(takeShot(window, "unlock-cool-light.png"));
            QVERIFY(tabs->closeDatabaseTab(0));
        }

        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators("ar");
        const auto restore = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
        });
        window = makeWindow(Qt::RightToLeft);
        tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        waitForHardwarePoll(open);
        QCOMPARE(open->findChild<QLabel*>("qaflUnlockGreeting")->text(), QStringLiteral("أهلًا بعودتك"));
        QTRY_COMPARE(open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->text(),
                     QStringLiteral("افتح الخزنة"));
        QVERIFY(takeShot(window, "unlock-arabic-warm-light.png"));
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockPainting()
    {
        DatabaseOpenWidget open;
        open.load(m_fixture);
        open.resize(1000, 700);
        open.show();
        auto background = open.findChild<QWidget*>("qaflUnlockBackground");
        auto card = open.findChild<QWidget*>("formContainer");
        auto crest = open.findChild<QWidget*>("qaflUnlockCrest");
        QTRY_COMPARE(card->width(), 420);
        const auto grab = [](QWidget* widget) {
            QCoreApplication::processEvents();
            return widget->grab().toImage().scaled(widget->size());
        };
        const auto hasColor = [](const QImage& image, const QRect& region, const QColor& color) {
            for (int y = region.top(); y <= region.bottom(); ++y) {
                for (int x = region.left(); x <= region.right(); ++x) {
                    if (image.pixelColor(x, y) == color) {
                        return true;
                    }
                }
            }
            return false;
        };
        const auto outsideHasPattern = [&] {
            const auto image = grab(background);
            const QColor plain(Qafl::current().bgWindow);
            for (int y = 0; y < 70; ++y) {
                for (int x = 0; x < 70; ++x) {
                    if (image.pixelColor(x, y) != plain) {
                        return true;
                    }
                }
            }
            return false;
        };
        QVERIFY(outsideHasPattern());
        const auto image = grab(background);
        // Sample the blank gap below the crest inside the elevated .auth-card (32px top padding + 76px crest).
        const int gapTop = crest->geometry().bottom() + 3;
        const auto inside = card->geometry().adjusted(1, gapTop, -1, gapTop + 4 - card->height());
        for (int y = inside.top(); y <= inside.bottom(); ++y) {
            for (int x = inside.left(); x <= inside.right(); ++x) {
                QCOMPARE(image.pixelColor(x, y), QColor(Qafl::current().bgSurface));
            }
        }

        open.resize(599, 700);
        QCOMPARE(open.width(), 599);
        QVERIFY(!outsideHasPattern());
        open.resize(600, 700);
        QVERIFY(outsideHasPattern());
        QVERIFY(hasColor(grab(crest), QRect(0, 0, 76, 5), QColor(Qafl::current().brass)));
        applyTheme("dark");
        QVERIFY(hasColor(grab(crest), QRect(0, 0, 76, 5), QColor(Qafl::current().brass)));
        Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Cool);
        const auto cool = grab(crest);
        for (int y = 0; y < 5; ++y) {
            for (int x = 0; x < cool.width(); ++x) {
                QCOMPARE(cool.pixelColor(x, y), QColor(Qafl::current().bgSurface));
            }
        }
        Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
        applyTheme("light");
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
            QTRY_VERIFY(open->findChild<QProgressBar*>("hardwareKeyProgress")->isHidden());
            QVERIFY(takeShot(window, "unlock-" + suffix + ".png"));
            if (suffix == "light") {
                passwordEdit(open)->setText("wrong");
                open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                QTRY_VERIFY(!open->unlockingDatabase() && open->findChild<MessageWidget*>("messageWidget")->isVisible());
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
        QCOMPARE(card->maximumWidth(), 420);
        auto headline = open->findChild<QLabel*>("labelHeadline");
        QCOMPARE(headline->text(), QString("NewDatabase"));
        QCOMPARE(headline->toolTip(), m_fixture);
        auto path = open->findChild<ElidedLabel*>("fileNameLabel");
        QCOMPARE(path->rawText(), QFileInfo(m_fixture).fileName());
        QCOMPARE(path->toolTip(), m_fixture);
        auto message = card->findChild<MessageWidget*>("messageWidget");
        QVERIFY(message);
        auto unlock = card->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        auto edit = passwordEdit(open);
        QCOMPARE(edit->height(), 44);
        QCOMPARE(edit->echoMode(), QLineEdit::Password);
        const QString wrong = "incorrect-fixture-password-7f264";
        edit->setText(wrong);
        verifyPasswordIsOnlyInExistingControls(open, edit, wrong);
        QSignalSpy finished(open, &DatabaseOpenWidget::dialogFinished);
        QTest::mouseClick(unlock, Qt::LeftButton);
        QTRY_VERIFY(message->isVisible());
        QVERIFY(vault->isLocked());
        QCOMPARE(finished.count(), 0);
        QCOMPARE(message->messageType(), MessageWidget::Error);
        QCOMPARE(message->text(),
                 QStringLiteral("That password didn't unlock NewDatabase. Check Caps Lock and keyboard language (EN/ع)."));
        QVERIFY(!message->text().contains(QStringLiteral("Invalid credentials"), Qt::CaseInsensitive));
        QVERIFY(!message->text().contains(QStringLiteral("HMAC mismatch"), Qt::CaseInsensitive));
        QVERIFY(!message->text().contains(QStringLiteral("may be corrupt"), Qt::CaseInsensitive));
        QVERIFY(edit->property("qaflUnlockError").toBool());
        verifyPasswordIsOnlyInExistingControls(open, edit, wrong);
        QVERIFY(!card->graphicsEffect());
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

    void unlockLayoutAndKeyboard()
    {
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto card = open->findChild<QWidget*>("formContainer");
        auto edit = passwordEdit(open);
        auto eye = edit->findChild<QToolButton*>("qaflUnlockEye");
        auto unlock = open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        auto more = open->findChild<QPushButton*>("qaflUnlockMore");
        auto methods = open->findChild<QWidget*>("qaflUnlockMethods");
        auto another = open->findChild<QPushButton*>("qaflUnlockOpenAnother");
        auto crest = open->findChild<QWidget*>("qaflUnlockCrest");
        auto greeting = open->findChild<QLabel*>("qaflUnlockGreeting");
        auto vaultName = open->findChild<QLabel*>("labelHeadline");
        auto path = open->findChild<ElidedLabel*>("fileNameLabel");
        auto label = open->findChild<QLabel*>("passwordLabel");
        QVERIFY(eye && eye->isVisible());
        QVERIFY(another->isVisible() && another->isEnabled());
        QVERIFY(methods->isHidden());
        QCOMPARE(card->width(), 420);
        QTRY_COMPARE(unlock->width(), card->width() - 64);
        QCOMPARE(unlock->height(), 44);
        const std::array<QWidget*, 9> rows{crest, greeting, vaultName, path, label, edit, unlock, more, another};
        for (size_t i = 1; i < rows.size(); ++i) {
            const auto previous = rows[i - 1]->mapTo(card, QPoint(0, rows[i - 1]->height()));
            QVERIFY(previous.y() <= rows[i]->mapTo(card, QPoint()).y());
        }
        QCOMPARE(greeting->mapTo(card, QPoint()).y() - crest->mapTo(card, QPoint(0, crest->height())).y(), 18);
        QCOMPARE(label->mapTo(card, QPoint()).y() - path->mapTo(card, QPoint(0, path->height())).y(), 28);

        const auto nextTab = [] {
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
            return QApplication::focusWidget();
        };
        QTRY_VERIFY(edit->hasFocus());
        QCOMPARE(nextTab(), eye);
        QTest::keyClick(eye, Qt::Key_Space);
        QCOMPARE(edit->echoMode(), QLineEdit::Normal);
        QTest::keyClick(eye, Qt::Key_Space);
        QCOMPARE(edit->echoMode(), QLineEdit::Password);
        QCOMPARE(nextTab(), unlock);
        QCOMPARE(nextTab(), more);
        QCOMPARE(nextTab(), another);
        more->setFocus();
        QTest::keyClick(more, Qt::Key_Return);
        QVERIFY(methods->isVisible());
        auto refresh = open->findChild<QPushButton*>("refreshHardwareKeys");
        QTRY_VERIFY(refresh->isEnabled());
        QCOMPARE(nextTab(), open->findChild<QPushButton*>("buttonBrowseFile"));
        QCOMPARE(nextTab(), refresh);
        QCOMPARE(nextTab(), another);

        QSignalSpy action(window->findChild<QAction*>("actionDatabaseOpen"), &QAction::triggered);
        fileDialog()->setNextFileName(m_fixture);
        QTest::keyClick(another, Qt::Key_Return);
        QCOMPARE(action.count(), 1);
        QCOMPARE(tabs->count(), 1);
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockUsesChosenAndRememberedKeyFile()
    {
        const QDir fixtures(KEEPASSX_TEST_DATA_DIR);
        const auto keyPath = fixtures.filePath("FileKeyHashed.key");
        const auto dbPath = fixtures.filePath("FileKeyHashed.kdbx");

        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(dbPath);
        auto vault = tabs->currentDatabaseWidget();
        auto open = vault->findChild<DatabaseOpenWidget*>();
        auto methods = open->findChild<QWidget*>("qaflUnlockMethods");
        QVERIFY(methods->isHidden());
        open->findChild<QPushButton*>("qaflUnlockMore")->click();
        auto choose = open->findChild<QPushButton*>("buttonBrowseFile");
        QVERIFY(choose->isVisible());
        fileDialog()->setNextFileName(keyPath);
        QTest::mouseClick(choose, Qt::LeftButton);
        auto name = open->findChild<ElidedLabel*>("qaflUnlockKeyFileName");
        QVERIFY(name->isVisible());
        QCOMPARE(name->rawText(), QFileInfo(keyPath).fileName());
        auto edit = passwordEdit(open);
        edit->setFocus();
        QTRY_VERIFY(edit->hasFocus());
        QTest::keyClick(edit, Qt::Key_Return);
        QTRY_VERIFY(!vault->isLocked());
        QVERIFY(tabs->closeDatabaseTab(0));

        tabs->addDatabaseTab(dbPath);
        open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        QVERIFY(open->findChild<QWidget*>("qaflUnlockMethods")->isVisible());
        QCOMPARE(open->findChild<ElidedLabel*>("qaflUnlockKeyFileName")->rawText(), QFileInfo(keyPath).fileName());
        QVERIFY(tabs->closeDatabaseTab(0));

        const auto path = QDir::toNativeSeparators(dbPath);
        config()->set(Config::LastKeyFiles, QVariantHash());
        config()->set(Config::LastChallengeResponse, QVariantHash{{path, "123:1"}});
        tabs->addDatabaseTab(dbPath);
        open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        QVERIFY(open->findChild<QWidget*>("qaflUnlockMethods")->isVisible());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockHardwareRefreshShowsFocus()
    {
        auto window = makeWindow();
        auto* tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto* open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto* more = open->findChild<QPushButton*>("qaflUnlockMore");
        auto* refresh = open->findChild<QPushButton*>("refreshHardwareKeys");
        QVERIFY(more && refresh);
        more->setChecked(true);
        QTRY_VERIFY(refresh->isVisible() && refresh->isEnabled());
        more->setFocus(Qt::TabFocusReason);
        const auto idle = refresh->grab().toImage();
        refresh->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(refresh->hasFocus());
        const auto focused = refresh->grab().toImage();
        QCOMPARE(focused.pixelColor(focused.width() / 2, 0), QColor(Qafl::current().accent));
        QVERIFY(focused != idle);
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockKeyFileEditorHasNameAndLtrText()
    {
        auto window = makeWindow(Qt::RightToLeft);
        auto* tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto* open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto* field = open->findChild<PasswordWidget*>("keyFileLineEdit");
        QVERIFY(field);
        auto* edit = qobject_cast<QLineEdit*>(field->focusProxy());
        QVERIFY(edit);
        const auto* accessible = QAccessible::queryAccessibleInterface(edit);
        QVERIFY(accessible);
        QVERIFY(!accessible->text(QAccessible::Name).isEmpty());
        QCOMPARE(accessible->text(QAccessible::Name), field->accessibleName());
        QCOMPARE(edit->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(edit->alignment(), Qt::AlignLeft | Qt::AlignAbsolute);
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockCalmErrorsBadgesAndArabic()
    {
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto langBadge = open->findChild<QLabel*>("qaflUnlockLangBadge");
        auto capsBadge = open->findChild<QLabel*>("qaflUnlockCapsBadge");
        auto passwordWidget = open->findChild<PasswordWidget*>("editPassword");
        QVERIFY(langBadge && capsBadge && passwordWidget);
        QVERIFY(passwordWidget->property("qaflSuppressCapsWarning").toBool());
#ifdef Q_OS_WIN
        QVERIFY(langBadge->isVisible());
        QVERIFY(!langBadge->text().isEmpty());
#endif
        QVERIFY(tabs->closeDatabaseTab(0));

        // Genuine filesystem / unreadable-file errors must stay intact (not replaced with wrong-password copy).
        {
            DatabaseOpenWidget missingOpen;
            missingOpen.load(m_configDir.filePath("does-not-exist.kdbx"));
            missingOpen.show();
            passwordEdit(&missingOpen)->setText("some-password");
            missingOpen.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            auto message = missingOpen.findChild<MessageWidget*>("messageWidget");
            QVERIFY(message && message->isVisible());
            QVERIFY(!message->text().contains(QStringLiteral("That password didn't unlock")));
        }

        // Arabic RTL unlock: calm wrong-password copy and explicit Close localization.
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        const auto previousDir = QGuiApplication::layoutDirection();
        Translator::installTranslators("ar");
        const auto restore = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
            QGuiApplication::setLayoutDirection(previousDir);
        });
        auto arWindow = makeWindow(Qt::RightToLeft);
        auto arTabs = arWindow->findChild<DatabaseTabWidget*>();
        arTabs->addDatabaseTab(m_fixture);
        auto arOpen = arTabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto arBox = arOpen->findChild<QDialogButtonBox*>();
        QVERIFY(arBox);
        QCOMPARE(arBox->button(QDialogButtonBox::Close)->text(), QStringLiteral("إغلاق"));
        passwordEdit(arOpen)->setText("wrong-arabic-password");
        arBox->button(QDialogButtonBox::Ok)->click();
        auto arMessage = arOpen->findChild<MessageWidget*>("messageWidget");
        QTRY_VERIFY(arMessage && arMessage->isVisible());
        QVERIFY(arMessage->text().contains(QStringLiteral("NewDatabase")));
        QVERIFY(arMessage->text().contains(QStringLiteral("Caps Lock")));
        QVERIFY(arMessage->text().contains(QStringLiteral("(EN/ع)")));
        QVERIFY(!arMessage->text().contains(QStringLiteral("Invalid credentials"), Qt::CaseInsensitive));
        QVERIFY(!arMessage->text().contains(QStringLiteral("HMAC mismatch"), Qt::CaseInsensitive));
        QVERIFY(arTabs->closeDatabaseTab(0));
    }

    void unlockRtl()
    {
        auto window = makeWindow(Qt::RightToLeft);
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto edit = passwordEdit(open);
        auto eye = edit->findChild<QToolButton*>("qaflUnlockEye");
        QVERIFY(eye && eye->geometry().center().x() < edit->rect().center().x());
        QCOMPARE(edit->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(edit->alignment(), Qt::AlignLeft | Qt::AlignAbsolute);
        auto path = open->findChild<ElidedLabel*>("fileNameLabel");
        QCOMPARE(path->layoutDirection(), Qt::LeftToRight);
        const auto longPath = QStringLiteral("C:/Folder/") + QString(400, 'x') + "/vault.kdbx";
        path->setRawText(longPath);
        QVERIFY(path->text().startsWith("C:/"));
        QVERIFY(path->text().contains(QChar(0x2026)));
        QVERIFY(path->text().endsWith("/vault.kdbx"));
        open->findChild<QPushButton*>("qaflUnlockMore")->click();
        const auto choose = open->findChild<QPushButton*>("buttonBrowseFile");
        const auto label = open->findChild<QLabel*>("selectKeyFileLabel");
        QVERIFY(choose->mapTo(open, QPoint()).x() < label->mapTo(open, QPoint()).x());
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
        QVERIFY(!card->graphicsEffect());
        passwordEdit(open)->setText("wrong");
        card->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QTRY_VERIFY(card->findChild<QObject*>("qaflUnlockMotion"));
        QVERIFY(!card->graphicsEffect());
        auto motion = card->findChild<QObject*>("qaflUnlockMotion");
        auto animation = motion->findChild<QAbstractAnimation*>("qaflUnlockShake");
        QVERIFY(animation);
        QCOMPARE(animation->duration(), 200);
        open->hide();
        QTRY_VERIFY(!card->findChild<QObject*>("qaflUnlockMotion"));
        QVERIFY(!card->graphicsEffect());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void emptyVaultGroupAndSearch()
    {
        auto window = makeWindow();
        auto widget = showEmptyVault(*window);
        auto state = widget->findChild<QWidget*>("qaflEmptyState");
        auto create = state->findChild<QPushButton*>("qaflEmptyCreate");
        auto import = state->findChild<QPushButton*>("qaflEmptyImport");
        auto clear = state->findChild<QPushButton*>("qaflEmptyClearSearch");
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
        if (auto* qaflCancel = widget->findChild<QPushButton*>("qaflEditCancel"); qaflCancel && qaflCancel->isVisible()) {
            qaflCancel->click();
        } else {
            auto editor = widget->findChild<QWidget*>("editEntryWidget");
            QVERIFY(QMetaObject::invokeMethod(editor, "cancel"));
        }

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
        QVERIFY(clear && clear->isVisible());
        QTest::keyClick(clear, Qt::Key_Space);
        QTRY_VERIFY(!state->isVisible());
        QVERIFY(!widget->isSearchActive());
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
        QVERIFY(!open->findChild<QWidget*>("qaflUnlockBackground"));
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
