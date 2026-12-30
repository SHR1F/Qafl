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
#include "QaflTextFields.h"
#include "gui/Application.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/FileDialog.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/WelcomeWidget.h"
#include "gui/group/GroupView.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMark.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/widgets/ElidedLabel.h"
#include "gui/wizard/ImportWizard.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "crypto/kdf/AesKdf.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "quickunlock/WindowsHello.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QAccessible>
#include <QAction>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDir>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QGraphicsEffect>
#include <QListWidget>
#include <QMetaProperty>
#include <QPainter>
#include <QPointer>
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
#include <cmath>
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
        QTRY_VERIFY(!open->unlockingDatabase());
        QTRY_VERIFY(open->findChild<QLabel*>("qaflUnlockErrorLabel")->isVisible());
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
        QCOMPARE(passwordEdit(open)->placeholderText(), QStringLiteral("كلمة المرور الرئيسية"));
        QTRY_COMPARE(open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->text(),
                     QStringLiteral("افتح الخزنة"));
        QVERIFY(takeShot(window, "unlock-arabic-warm-light.png"));
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    // The unlock page is a door: the deep green in every theme, the locked logo with its bolt running from
    // edge to edge, and one mint-edged field.
    void unlockPainting()
    {
        const auto restore = qScopeGuard([] { applyTheme("light"); });
        for (const QString& theme : {QStringLiteral("light"), QStringLiteral("dark")}) {
            applyTheme(theme);
            DatabaseOpenWidget open;
            open.load(m_fixture);
            open.resize(1000, 700);
            open.show();
            auto* door = open.findChild<Qafl::Door::Surface*>("qaflUnlockBackground");
            auto* card = open.findChild<QWidget*>("formContainer");
            auto* field = open.findChild<QWidget*>("qaflUnlockField");
            QVERIFY(door && card && field);
            QTRY_COMPARE(card->width(), 400);
            QTRY_VERIFY(passwordEdit(&open)->hasFocus() || !open.isActiveWindow());
            const auto brand = Qafl::brandTokens(theme == QLatin1String("dark"));
            for (const int width : {1000, 599}) {
                open.resize(width, 700);
                QCoreApplication::processEvents();
                const auto image = open.grab().toImage();
                QCOMPARE(image.pixelColor(2, 2), QColor(brand.door));
                QCOMPARE(image.pixelColor(2, image.height() - 3), QColor(brand.door));
                // The bolt reaches both edges at the height of the pins.
                const auto lock = door->lockBox();
                const auto pin = Qafl::Mark::rightPin() * (lock.width() / 256.0) + lock.topLeft();
                QCOMPARE(image.pixelColor(pin.toPoint()), QColor(brand.pin));
                QCOMPARE(image.pixelColor(1, qRound(pin.y())), image.pixelColor(width - 2, qRound(pin.y())));
                QVERIFY(image.pixelColor(1, qRound(pin.y())) != QColor(brand.door));
                // Inside the field is the page's own surface.
                const auto inside = field->mapTo(&open, QPoint(field->width() / 2, 8));
                QCOMPARE(image.pixelColor(inside), QColor(Qafl::current().bgSurface));
            }
        }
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
                QTRY_VERIFY(!open->unlockingDatabase());
        QTRY_VERIFY(open->findChild<QLabel*>("qaflUnlockErrorLabel")->isVisible());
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
        auto* createButton = page->findChild<QPushButton*>("qaflWelcomeCreate");
        auto* openButton = page->findChild<QPushButton*>("qaflWelcomeOpen");
        auto* importLink = page->findChild<QPushButton*>("qaflWelcomeImport");
        QVERIFY(createButton && createButton->isVisible());
        QVERIFY(openButton && openButton->isVisible());
        QVERIFY(importLink && importLink->isVisible());
        QCOMPARE(createButton->text(), QStringLiteral("Create a new vault"));
        QCOMPARE(openButton->text(), QStringLiteral("Open a vault file…"));
        QCOMPARE(importLink->text(), QStringLiteral("Import from another app"));
        // Each choice says in a line what it leads to; the first one is the largest.
        QCOMPARE(createButton->height(), 72);
        QCOMPARE(openButton->height(), 60);
        for (auto* choice : {createButton, openButton, importLink}) {
            QVERIFY(!choice->accessibleDescription().isEmpty());
        }
        QVERIFY(recent->isHidden());
        createButton->setFocus();
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget()->objectName(), QStringLiteral("qaflWelcomeImport"));
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget()->objectName(), QStringLiteral("qaflWelcomeOpen"));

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
        QTest::keyClick(createButton, Qt::Key_Return);
        QCOMPARE(create.count(), 1);
        QVERIFY(sawNewWizard);
        dismissWizard.stop();

        QSignalSpy open(window->findChild<QAction*>("actionDatabaseOpen"), &QAction::triggered);
        fileDialog()->setNextFileName(m_fixture);
        QTest::mouseClick(openButton, Qt::LeftButton);
        QCOMPARE(open.count(), 1);
        QCOMPARE(tabs->count(), 1);
        QVERIFY(tabs->closeDatabaseTab(0));

        QSignalSpy import(window->findChild<QAction*>("actionImport"), &QAction::triggered);
        QTest::mouseClick(importLink, Qt::LeftButton);
        QCOMPARE(import.count(), 1);
        auto wizard = window->findChild<ImportWizard*>();
        QVERIFY(wizard && wizard->isVisible());
        wizard->reject();

        config()->set(Config::LastDatabases, QStringList{m_fixture});
        QCOMPARE(recent->count(), 1);
        QVERIFY(recent->isVisible());
        {
            // The recents block must sit inside the card (no overflow below its border).
            auto* welcomeCard = page->findChild<QWidget*>("qaflWelcomeCard");
            QVERIFY(welcomeCard);
            QTRY_VERIFY(recent->mapTo(welcomeCard, QPoint(0, recent->height())).y() <= welcomeCard->height());
        }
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
        QCOMPARE(card->maximumWidth(), 400);
        auto headline = open->findChild<QLabel*>("labelHeadline");
        QCOMPARE(headline->text(), QString("NewDatabase"));
        QCOMPARE(headline->toolTip(), m_fixture);
        auto path = open->findChild<ElidedLabel*>("fileNameLabel");
        QCOMPARE(path->rawText(), QFileInfo(m_fixture).fileName());
        QCOMPARE(path->toolTip(), m_fixture);
        // The vault name already says "NewDatabase", so the file name is not repeated.
        QVERIFY(!path->isVisible());
        auto message = card->findChild<MessageWidget*>("messageWidget");
        QVERIFY(message);
        auto unlock = card->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        auto edit = passwordEdit(open);
        QCOMPARE(edit->height(), 40);
        QCOMPARE(edit->echoMode(), QLineEdit::Password);
        const QString wrong = "incorrect-fixture-password-7f264";
        edit->setText(wrong);
        verifyPasswordIsOnlyInExistingControls(open, edit, wrong);
        QSignalSpy finished(open, &DatabaseOpenWidget::dialogFinished);
        QTest::mouseClick(unlock, Qt::LeftButton);
        auto* inlineError = card->findChild<QLabel*>("qaflUnlockErrorLabel");
        QTRY_VERIFY(inlineError && inlineError->isVisible());
        QCOMPARE(inlineError->text(), QStringLiteral("Wrong password. Check Caps Lock and try again."));
        QVERIFY(vault->isLocked());
        QCOMPARE(finished.count(), 0);
        QVERIFY(!message->isVisible());
        QTRY_VERIFY(edit->hasFocus());
        QTRY_COMPARE(edit->selectedText(), edit->text());
        QVERIFY(edit->property("qaflUnlockError").toBool());
        verifyPasswordIsOnlyInExistingControls(open, edit, wrong);
        QVERIFY(!card->graphicsEffect());
        for (auto animation : open->findChildren<QAbstractAnimation*>()) {
            QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        }

        edit->setFocus();
        QTest::keyClicks(edit, "a");
        QTRY_VERIFY(!edit->property("qaflUnlockError").toBool());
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
        auto field = open->findChild<QWidget*>("qaflUnlockField");
        auto vaultName = open->findChild<QLabel*>("labelHeadline");
        auto path = open->findChild<ElidedLabel*>("fileNameLabel");
        auto label = open->findChild<QLabel*>("passwordLabel");
        QVERIFY(eye && eye->isVisible());
        QVERIFY(another->isVisible() && another->isEnabled());
        QVERIFY(methods->isHidden());
        QCOMPARE(card->width(), 400);
        // One shape holds the password and the arrow that opens; the arrow is round and stays inside it.
        QTRY_COMPARE(field->width(), card->width());
        QCOMPARE(field->height(), 54);
        QCOMPARE(unlock->size(), QSize(42, 42));
        QVERIFY(field->isAncestorOf(edit) && field->isAncestorOf(unlock));
        QVERIFY(edit->mapTo(field, QPoint(edit->width(), 0)).x() <= unlock->mapTo(field, QPoint()).x());
        QVERIFY(QRect(QPoint(), field->size()).contains(QRect(unlock->mapTo(field, QPoint()), unlock->size())));
        QVERIFY(label->isHidden());
        QVERIFY(!edit->placeholderText().isEmpty());
        QCOMPARE(edit->accessibleName(), edit->placeholderText());
        QVERIFY(!path->isVisible());
        const std::array<QWidget*, 4> rows{crest, vaultName, field, more};
        for (size_t i = 1; i < rows.size(); ++i) {
            QTRY_VERIFY2(rows[i - 1]->mapTo(card, QPoint(0, rows[i - 1]->height())).y()
                             <= rows[i]->mapTo(card, QPoint()).y(),
                         qPrintable(rows[i]->objectName()));
        }
        // The quiet choices share one centred row.
        QCOMPARE(more->mapTo(card, more->rect().center()).y(), another->mapTo(card, another->rect().center()).y());
        const int left = more->mapTo(card, QPoint()).x();
        const int right = another->mapTo(card, QPoint(another->width(), 0)).x();
        QVERIFY(qAbs(left + right - card->width()) <= 2);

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
        // The event spin above can deliver queued activation handling that returns
        // focus to the password field; restore it to "More ways" before tabbing on.
        more->setFocus();
        QTRY_VERIFY(more->hasFocus());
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
        QVERIFY(Qafl::Test::readsLtrFromItsLabel(edit));
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockCalmErrorsBadgesAndArabic()
    {
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto* langButton = open->findChild<QToolButton*>("qaflUnlockLangButton");
        auto* capsHint = open->findChild<QLabel*>("qaflUnlockCapsHint");
        auto passwordWidget = open->findChild<PasswordWidget*>("editPassword");
        QVERIFY(langButton && capsHint && passwordWidget);
        QVERIFY(passwordWidget->property("qaflSuppressCapsWarning").toBool());
#ifdef Q_OS_WIN
        QVERIFY(langButton->isVisible());
        QVERIFY(langButton->defaultAction() && !langButton->defaultAction()->text().isEmpty());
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
        auto* arError = arOpen->findChild<QLabel*>("qaflUnlockErrorLabel");
        QTRY_VERIFY(arError && arError->isVisible());
        QCOMPARE(arError->text(), QStringLiteral("كلمة المرور غير صحيحة. تحقق من مفتاح Caps Lock وحاول مرة أخرى."));
        QVERIFY(arMessage && !arMessage->isVisible());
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
        // The words start where Arabic starts, away from the icons; what is typed stays left to right.
        QCOMPARE(edit->alignment(), Qt::AlignRight | Qt::AlignAbsolute);
        auto path = open->findChild<ElidedLabel*>("fileNameLabel");
        QCOMPARE(path->layoutDirection(), Qt::LeftToRight);
        const auto longPath = QStringLiteral("C:/Folder/") + QString(400, 'x') + "/vault.kdbx";
        // The file-name row is hidden for this vault (name matches the file base);
        // show it so the elision behavior can be exercised at its laid-out width.
        path->show();
        QCoreApplication::processEvents();
        path->setRawText(longPath);
        QTRY_VERIFY(path->text().startsWith("C:/"));
        QTRY_VERIFY(path->text().contains(QChar(0x2026)));
        QTRY_VERIFY(path->text().endsWith("/vault.kdbx"));
        open->findChild<QPushButton*>("qaflUnlockMore")->click();
        const auto choose = open->findChild<QPushButton*>("buttonBrowseFile");
        const auto label = open->findChild<QLabel*>("selectKeyFileLabel");
        QVERIFY(choose->mapTo(open, QPoint()).x() < label->mapTo(open, QPoint()).x());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockFailureDoesNotShake()
    {
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto card = open->findChild<QWidget*>("formContainer");
        QVERIFY(!card->graphicsEffect());
        passwordEdit(open)->setText("wrong");
        card->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QTRY_VERIFY(open->findChild<QLabel*>("qaflUnlockErrorLabel")->isVisible());
        QVERIFY(!card->graphicsEffect());
        // With motion off the pins do not move either.
        QVERIFY(!open->findChild<Qafl::Door::Surface*>()->isMoving());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockPasswordFocusedOnShow()
    {
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        QTRY_VERIFY(passwordEdit(open)->hasFocus());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockCapsLockHintVisibility()
    {
        const auto restore = qScopeGuard([] { Qafl::Onboarding::setCapsLockOverrideForTesting(std::nullopt); });
        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(m_fixture);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        auto edit = passwordEdit(open);
        auto* hint = open->findChild<QLabel*>("qaflUnlockCapsHint");
        auto* unlock = open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        QVERIFY(hint && unlock);
        Qafl::Onboarding::setCapsLockOverrideForTesting(true);
        edit->setFocus();
        QTRY_VERIFY(edit->hasFocus());
        // The field may already hold focus, so setFocus() alone raises no FocusIn;
        // a key press drives the same watcher refresh a real Caps Lock toggle would.
        QTest::keyClick(edit, Qt::Key_Shift);
        QTRY_VERIFY(hint->isVisible());
        QCOMPARE(hint->text(), QStringLiteral("Caps Lock is on"));
        unlock->setFocus();
        QTRY_VERIFY(unlock->hasFocus());
        QTRY_VERIFY(!hint->isVisible());
        Qafl::Onboarding::setCapsLockOverrideForTesting(false);
        edit->setFocus();
        QTRY_VERIFY(edit->hasFocus());
        QTest::keyClick(edit, Qt::Key_Shift);
        QTRY_VERIFY(!hint->isVisible());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void unlockFileNameVisibilityRules()
    {
        QVERIFY(!Qafl::Onboarding::shouldShowUnlockFileName(QStringLiteral("NewDatabase"),
                                                           QStringLiteral("NewDatabase.kdbx")));
        QVERIFY(!Qafl::Onboarding::shouldShowUnlockFileName(QStringLiteral("NewDatabase"),
                                                            QStringLiteral("C:/vaults/NewDatabase.KDBX")));
        QVERIFY(Qafl::Onboarding::shouldShowUnlockFileName(QStringLiteral("My Vault"),
                                                           QStringLiteral("NewDatabase.kdbx")));
        QVERIFY(!Qafl::Onboarding::shouldShowUnlockFileName(QStringLiteral("Shared"),
                                                            QStringLiteral("Google Drive/Team/Shared.kdbx")));
        QVERIFY(Qafl::Onboarding::shouldShowUnlockFileName(QStringLiteral("Shared accounts"),
                                                           QStringLiteral("Google Drive/Team/Shared.kdbx")));
        QVERIFY(Qafl::Onboarding::shouldShowUnlockFileName(QStringLiteral(""), QStringLiteral("NewDatabase.kdbx")));
        QVERIFY(!Qafl::Onboarding::shouldShowUnlockFileName(QStringLiteral("NewDatabase"), QStringLiteral("")));
    }

    void latticeContrastWithinLimit()
    {
        const auto luminance = [](const QColor& color) {
            const auto linear = [](int channel) {
                const qreal c = channel / 255.0;
                return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * linear(color.red()) + 0.7152 * linear(color.green()) + 0.0722 * linear(color.blue());
        };
        const auto contrastOf = [&luminance](const QColor& a, const QColor& b) {
            const qreal la = luminance(a);
            const qreal lb = luminance(b);
            return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
        };
        const auto composited = [](QRgb bg, QRgb accent, qreal alpha) {
            const QColor b(bg);
            const QColor a(accent);
            const auto blend = [alpha](int accentChannel, int bgChannel) {
                return qRound(alpha * accentChannel + (1.0 - alpha) * bgChannel);
            };
            return QColor(blend(a.red(), b.red()), blend(a.green(), b.green()), blend(a.blue(), b.blue()));
        };
        QVERIFY2(Qafl::Onboarding::latticeOpacity(false) <= 0.15 / 2.0 + 1e-9,
                 "light lattice opacity must stay halved");
        QVERIFY2(Qafl::Onboarding::latticeOpacity(true) <= 0.10,
                 "dark lattice opacity must stay at or below the halved value");
        qreal worst = 0;
        const auto check = [&](QRgb bgWindow, QRgb accent, qreal alpha) {
            worst = qMax(worst, contrastOf(composited(bgWindow, accent, alpha), QColor(bgWindow)));
        };
        for (const auto& theme : {Qafl::CoolLightTokens, Qafl::WarmLightTokens}) {
            for (const auto& preset : Qafl::LightAccentPresets) {
                check(theme.bgWindow, preset.accent, Qafl::Onboarding::latticeOpacity(false));
            }
        }
        for (const auto& theme : {Qafl::CoolDarkTokens, Qafl::NightDarkTokens}) {
            for (const auto& preset : Qafl::DarkAccentPresets) {
                check(theme.bgWindow, preset.accent, Qafl::Onboarding::latticeOpacity(true));
            }
        }
        QVERIFY2(worst <= 1.15, qPrintable(QStringLiteral("worst lattice contrast %1").arg(worst, 0, 'f', 3)));
    }

    void unlockQuickUnlockPrimaryAndFallback()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("hello-vault.kdbx"));
        const QString pass = QStringLiteral("hello-fixture-pass");
        QUuid uuid;
        {
            auto db = QSharedPointer<Database>::create();
            auto kdf = QSharedPointer<AesKdf>::create();
            kdf->setRounds(10);
            QVERIFY(db->changeKdf(kdf));
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(pass));
            QVERIFY(db->setKey(key, false, false));
            uuid = db->publicUuid();
            QString err;
            QVERIFY2(db->saveAs(vaultPath, Database::Atomic, {}, &err), qPrintable(err));
        }
        QVERIFY(!uuid.isNull());

        auto* hello = dynamic_cast<WindowsHello*>(getQuickUnlock());
        QVERIFY(hello);
        WindowsHello::SessionIdentity session;
        session.authLuid = 0x9001;
        session.logonTime = 133800000000000009ULL;
        session.logonSid = QByteArrayLiteral("S-1-5-5-0-9001");
        qint64 now = 1770000000;
        WindowsHello::ConsentCallback pending;
        hello->setStorageDirForTesting(dir.filePath(QStringLiteral("hello-store")));
        hello->setAvailabilityProviderForTesting([] { return true; });
        hello->setSessionProviderForTesting([&session] { return session; });
        hello->setClockProviderForTesting([&now] { return now; });
        hello->setSignerForTesting([](const QByteArray& challenge) {
            WindowsHello::SignResult r;
            r.ok = true;
            QCryptographicHash hash(QCryptographicHash::Sha256);
            hash.addData(QByteArrayLiteral("fake-hello-signer-v1"));
            hash.addData(challenge);
            r.signature = hash.result() + challenge;
            return r;
        });
        hello->setConsentProviderForTesting(
            [&pending](quintptr, const QString&, WindowsHello::ConsentCallback done) { pending = std::move(done); });
        const auto cleanup = qScopeGuard([hello] {
            hello->setStorageDirForTesting({});
            hello->setAvailabilityProviderForTesting({});
            hello->setSessionProviderForTesting({});
            hello->setClockProviderForTesting({});
            hello->setConsentProviderForTesting({});
            hello->setSignerForTesting({});
            config()->set(Config::Security_QuickUnlock, false);
        });
        config()->set(Config::Security_QuickUnlock, true);
        Qafl::Settings::setUnlockPreset(Qafl::Settings::UnlockPreset::Balanced);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(pass));
        QVERIFY(hello->setKey(uuid, key->serialize()));

        auto window = makeWindow();
        auto tabs = window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(vaultPath);
        auto open = tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        QVERIFY(open);
        auto* unlock = open->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        auto* enterComponent = open->findChild<QWidget*>("enterPasswordComponent");
        auto* usePassword = open->findChild<QPushButton*>("qaflUnlockUsePassword");
        QVERIFY(enterComponent && usePassword);
        QTRY_COMPARE(unlock->text(), QStringLiteral("Unlock with Windows Hello"));
        QVERIFY(!enterComponent->isVisible());
        QVERIFY(usePassword->isVisible());

        // The drive with the vault is unplugged: Hello succeeds but there is no file. The key must survive.
        const QString awayPath = vaultPath + QStringLiteral(".away");
        QVERIFY(QFile::rename(vaultPath, awayPath));
        if (!pending) {
            unlock->click();
        }
        QTRY_VERIFY(pending);
        {
            const auto done = std::move(pending);
            pending = nullptr;
            done(QuickUnlockInterface::Outcome::Success, {});
        }
        auto* message = open->findChild<MessageWidget*>("messageWidget");
        QVERIFY(message);
        QTRY_VERIFY(message->isVisible() && message->text().contains(QStringLiteral("hello-vault.kdbx")));
        QVERIFY(hello->hasKey(uuid));
        // After any failed attempt the password field returns, with Windows Hello still offered inside it.
        auto* helloAction = open->findChild<QAction*>("qaflUnlockHelloAction");
        QVERIFY(helloAction);
        QVERIFY(helloAction->isVisible());
        QVERIFY(enterComponent->isVisible());
        QVERIFY(QFile::rename(awayPath, vaultPath));

        if (!open->isQuickUnlockPromptActive() && usePassword->isEnabled()) {
            usePassword->click();
        }
        if (pending) {
            pending(QuickUnlockInterface::Outcome::UserCanceled, {});
            pending = nullptr;
        }
        QTRY_VERIFY(enterComponent->isVisible());
        QTRY_COMPARE(unlock->text(), QStringLiteral("Unlock"));
        QVERIFY(!usePassword->isVisible());
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    void welcomeRecentRowsCappedAtThree()
    {
        auto window = makeWindow();
        auto page = window->findChild<WelcomeWidget*>();
        auto* recent = page->findChild<QListWidget*>("recentListWidget");
        QVERIFY(recent);
        config()->set(Config::LastDatabases,
                      QStringList{m_fixture,
                                  QStringLiteral("C:/vaults/one.kdbx"),
                                  QStringLiteral("C:/vaults/two.kdbx"),
                                  QStringLiteral("C:/vaults/three.kdbx"),
                                  QStringLiteral("C:/vaults/four.kdbx")});
        QCOMPARE(recent->count(), 5);
        QVERIFY(recent->isVisible());
        QCOMPARE(recent->height(), 3 * 44 + 2);
    }

    void importKeepsTheExportFileUntilItIsInAVault()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString csvPath = dir.filePath(QStringLiteral("export.csv"));
        {
            QFile file(csvPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("Group,Title,Username,Password,URL,Notes\nWork,Acme,alice,fixture,https://acme.example,\n");
        }
        auto window = makeWindow();
        window->findChild<QAction*>("actionImport")->trigger();
        QPointer<ImportWizard> wizard = window->findChild<ImportWizard*>();
        QVERIFY(wizard && wizard->isVisible());
        wizard->currentPage()->findChild<QAbstractButton*>("qaflImportTile_other")->click();
        wizard->next();
        wizard->currentPage()->findChild<QLineEdit*>("importFileEdit")->setText(csvPath);
        wizard->next();
        QTRY_COMPARE(wizard->currentId(), 2);
        auto* trashCheck = wizard->currentPage()->findChild<QCheckBox*>("qaflImportTrashCheck");
        QVERIFY(trashCheck);
        trashCheck->setChecked(true);

        // The new vault it was meant for is cancelled: the passwords are nowhere else yet.
        bool sawNewWizard = false;
        QTimer dismissWizard;
        dismissWizard.setInterval(20);
        connect(&dismissWizard, &QTimer::timeout, this, [&] {
            if (auto* newVault = window->findChild<NewDatabaseWizard*>()) {
                sawNewWizard = true;
                newVault->reject();
            }
        });
        dismissWizard.start();
        wizard->accept();
        dismissWizard.stop();
        QVERIFY(sawNewWizard);
        QCOMPARE(window->findChild<DatabaseTabWidget*>()->count(), 0);
        QVERIFY(QFileInfo::exists(csvPath));
    }

    void emptyVaultGroupAndSearch()
    {
        auto window = makeWindow();
        auto widget = showEmptyVault(*window);
        auto state = widget->findChild<QWidget*>("qaflEmptyState");
        auto create = state->findChild<QPushButton*>("qaflEmptyCreate");
        auto import = state->findChild<QPushButton*>("qaflEmptyImport");
        auto clear = state->findChild<QPushButton*>("qaflEmptyClearSearch");
        auto add = state->findChild<QPushButton*>("qaflEmptyAdd");
        auto title = state->findChild<QLabel*>("qaflEmptyPlaceTitle");
        QTRY_VERIFY(state->isVisible());
        QCOMPARE(title->text(), QString("Nothing in the vault yet"));
        QVERIFY(create->isVisible() && import->isVisible());
        QVERIFY(!add->isVisible() && !clear->isVisible());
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
        widget->groupView()->setCurrentGroup(root);
        QTRY_COMPARE(title->text(), QString("This folder is empty"));
        QVERIFY(!create->isVisible() && !import->isVisible() && add->isVisible());
        widget->groupView()->setCurrentGroup(group);
        QTRY_VERIFY(!state->isVisible());
        widget->search("unknown <b> account");
        QTRY_VERIFY(state->isVisible());
        QCOMPARE(title->text(), QStringLiteral("No matches for “unknown <b> account”"));
        QCOMPARE(title->textFormat(), Qt::PlainText);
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
