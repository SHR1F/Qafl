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

#include "QaflScreenshotFont.h"
#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QDebug>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

#include <algorithm>
#include <memory>

using namespace Qafl;
using Motion::Lock::Pose;

// The door and the lock's moves (DESIGN.md section 14).
class TestQaflDoor : public QObject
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
        config()->set(Config::GUI_ShowExpiredEntriesOnDatabaseUnlock, false);
        config()->set(Config::Security_QuickUnlock, false);
        const auto language = qEnvironmentVariable("QAFL_SHOT_LANG", QStringLiteral("en_US"));
        config()->set(Config::GUI_Language, language);
        Application::bootstrap(language);
        const auto theme = qEnvironmentVariable("QAFL_SHOT_THEME", QStringLiteral("light"));
        if (theme == QLatin1String("contrast")) {
            Settings::setThemeOverride(Settings::ThemeOverride::HighContrastDark);
        }
        config()->set(Config::GUI_ApplicationTheme, theme == QLatin1String("contrast") ? QStringLiteral("dark") : theme);
        kpxcApp->applyTheme();
        m_fixture = QDir(KEEPASSX_TEST_DATA_DIR).filePath("NewDatabase.kdbx");
    }

    void init()
    {
        Motion::setEnabledOverride(true);
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1000, 700);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        m_tabs = m_window->findChild<DatabaseTabWidget*>();
        m_tabs->addDatabaseTab(m_fixture);
        m_vault = m_tabs->currentDatabaseWidget();
        m_page = m_vault->findChild<DatabaseOpenWidget*>();
        m_door = m_page->findChild<Door::Surface*>();
        m_edit = m_page->findChild<PasswordWidget*>("editPassword")->findChild<QLineEdit*>("passwordEdit");
        m_go = m_page->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        QVERIFY(m_door && m_edit && m_go);
        QTRY_VERIFY(m_door->isVisible());
        QTest::qWait(100); // the page finds its place
    }

    void cleanup()
    {
        Motion::setEnabledOverride(std::nullopt);
        m_window.reset();
    }

    // The table in DESIGN.md 14.1 and 14.2. The phone and the browser are held to the same numbers.
    void theLockMovesAsWritten()
    {
        namespace L = Motion::Lock;
        QCOMPARE(L::Opening, 520);
        QCOMPARE(L::Refused, 360);
        QCOMPARE(L::Closing, 400);
        const auto near = [](qreal a, qreal b) { return qAbs(a - b) < 0.01; };

        // A pin reaches its height, and comes to rest after one small rebound.
        QVERIFY(near(L::rise(120, 0, 48), 48) && near(L::fall(0, 0, 48), 48));
        QVERIFY(near(L::fall(120, 0, 48), 0) && near(L::fall(160, 0, 48), 48 * 0.14) && near(L::fall(200, 0, 48), 0));

        // Opening: both pins are up before the bolt is gone, and the door starts to fold after the bolt moved.
        const Pose up = L::opening(200);
        QVERIFY(near(up.right, 48) && near(up.left, 48) && up.bolt > 0.5 && near(up.fold, 0));
        const Pose away = L::opening(280);
        QVERIFY(near(away.bolt, 1) && away.fold > 0.0 && away.fold < 1.0);
        const Pose done = L::opening(520);
        QVERIFY(near(done.right, 0) && near(done.left, 0) && near(done.bolt, 1) && near(done.fold, 1));
        // It takes over from wherever the waiting pins stand.
        const Pose half{13, 7, 0, 0};
        QVERIFY(near(L::opening(0, half).right, 13) && near(L::opening(0, half).left, 7));

        // Refused and waiting never move the bolt or the door.
        for (int ms = 0; ms <= 1000; ms += 20) {
            QCOMPARE(L::waiting(ms).bolt, 0.0);
            QCOMPARE(L::waiting(ms).fold, 0.0);
            QCOMPARE(L::refused(ms).bolt, 0.0);
            QVERIFY(L::refused(ms).right <= 22.01 && L::waiting(ms).right <= 26.01);
        }
        QVERIFY(near(L::refused(360).right, 0) && near(L::refused(360).left, 0));
        const Pose shut = L::closing(400);
        QVERIFY(near(shut.right, 0) && near(shut.left, 0) && near(shut.bolt, 0));
    }

    // Nobody watching the screen may learn anything about the password while it is being typed.
    void typingMovesNothing()
    {
        const auto still = [this] { return !m_door->isMoving() && m_door->pose().right == 0.0 && m_door->pose().left == 0.0; };
        QVERIFY(still());
        for (const QString& part : {QStringLiteral("a"), QStringLiteral("long password"), QStringLiteral("!")}) {
            QTest::keyClicks(m_edit, part);
            QVERIFY(still());
        }
        m_edit->clear();
        QVERIFY(still());
    }

    void aWrongPasswordLeavesTheBoltAlone()
    {
        const auto before = parts();
        m_edit->setText(QStringLiteral("wrong"));
        m_go->click();
        QVERIFY(m_door->isWaiting());
        const QPoint field = m_edit->mapTo(m_window.get(), QPoint());
        QTRY_VERIFY(!m_page->unlockingDatabase());
        QVERIFY(!m_door->isWaiting());
        QVERIFY(m_door->isMoving());
        while (m_door->isMoving()) {
            QCOMPARE(m_door->pose().bolt, 0.0);
            QVERIFY2(m_edit->mapTo(m_window.get(), QPoint()) == field, qPrintable(whatMoved(before)));
            QTest::qWait(10);
        }
        QCOMPARE(m_door->pose().right, 0.0);
        QVERIFY(!fold());
    }

    void theVaultIsReadyUnderTheDoor()
    {
        unlock();
        QVERIFY(fold() && fold()->isVisible());
        QVERIFY(fold()->testAttribute(Qt::WA_TransparentForMouseEvents));
        QCOMPARE(fold()->focusPolicy(), Qt::NoFocus);
        QCOMPARE(fold()->geometry(), m_window->rect());
        // Everything under it is open already.
        QVERIFY(!m_vault->isLocked());
        QTRY_VERIFY(!fold());
        QCOMPARE(m_door->pose().right, 0.0);
    }

    // The last frame has to be the window itself: no jump when the door is gone.
    void theDoorLandsOnTheLogo()
    {
        const QRect lock = m_door->lockBox().translated(m_door->mapTo(m_window.get(), QPoint())).toRect();
        const int before = middleOfTheLetter(lock);
        const auto places = parts();
        unlock();
        auto* clock = fold()->findChild<QAbstractAnimation*>();
        QVERIFY(clock);
        QTRY_COMPARE(clock->state(), QAbstractAnimation::Running);
        clock->pause();
        // The first frame shows the lock where the page had it.
        clock->setCurrentTime(0);
        QVERIFY2(qAbs(middleOfTheLetter(lock) - before) <= 1, qPrintable(whatMoved(places)));
        const QString shots = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!shots.isEmpty()) {
            QDir().mkpath(shots);
            for (const int ms : {0, 60, 120, 180, 240, 280, 320, 360, 420, 519}) {
                clock->setCurrentTime(ms);
                m_window->grab().save(QDir(shots).filePath(QStringLiteral("door-open-%1.png").arg(ms, 3, 10, QLatin1Char('0'))));
            }
        }
        // Well after the logo's own bolt has come to rest underneath.
        QTest::qWait(600);
        clock->setCurrentTime(519);
        const QImage last = m_window->grab().toImage();
        clock->resume();
        QTRY_VERIFY(!fold());
        const QImage real = m_window->grab().toImage();
        QCOMPARE(last.size(), real.size());
        auto* mark = m_window->findChild<QToolButton*>("qaflLock");
        const QRect logo = QRect(mark->mapTo(m_window.get(), QPoint()), mark->size());
        int far = 0;
        for (int y = logo.top(); y <= logo.bottom(); ++y) {
            for (int x = logo.left(); x <= logo.right(); ++x) {
                const QColor a = last.pixelColor(x, y);
                const QColor b = real.pixelColor(x, y);
                far += qAbs(a.green() - b.green()) > 48;
            }
        }
        QVERIFY2(far < logo.width() * logo.height() / 40, qPrintable(QStringLiteral("%1 pixels differ").arg(far)));
    }

    void anyKeyEndsTheMotion()
    {
        unlock();
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QVERIFY(!fold() || !fold()->isVisible());
        QTRY_VERIFY(!fold());
    }

    void lockingCoversFirst()
    {
        unlock();
        QTRY_VERIFY(!fold());
        QVERIFY(m_vault->lock());
        // The green is there in the first frame, before the bolt has moved.
        QVERIFY(m_page->isVisible());
        const QColor green(brandTokens(isDark()).door);
        const QImage first = m_window->grab().toImage();
        for (const QPoint& at : {QPoint(4, 4), QPoint(4, first.height() - 4), QPoint(500, 4)}) {
            QCOMPARE(first.pixelColor(at), green);
        }
        QVERIFY(m_door->isMoving());
        QVERIFY(m_door->pose().bolt > 0.5);
        QTRY_VERIFY(!m_door->isMoving());
        QCOMPARE(m_door->pose().bolt, 0.0);
    }

    // Locked again while the door is still folding: nothing of the vault may stay on the screen.
    void lockingWhileOpening()
    {
        unlock();
        QVERIFY(m_vault->lock());
        QVERIFY(!fold() || !fold()->isVisible());
        QVERIFY(m_page->isVisible());
    }

    void reducedMotionShowsTheEnd()
    {
        Motion::setEnabledOverride(false);
        m_edit->setText(QStringLiteral("a"));
        m_go->click();
        QVERIFY(!m_door->isMoving());
        QTRY_VERIFY(!m_vault->isLocked());
        QVERIFY(!fold());
        QVERIFY(m_vault->lock());
        QVERIFY(!m_door->isMoving());
        QCOMPARE(m_door->pose().bolt, 0.0);
    }

    // The first screen: the door beside the choices, above them in a narrow window. The letter is written on
    // it once in the life of this computer.
    void theFirstScreen()
    {
        m_window.reset();
        Settings::setDoorWritten(false);
        for (const bool first : {true, false}) {
            MainWindow window;
            window.resize(1000, 700);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto* side = window.findChild<Door::Side*>("qaflWelcomeDoor");
            QTRY_VERIFY(side && side->isVisible());
            QCOMPARE(side->surface()->isMoving(), first);
            QVERIFY(Settings::doorWritten());
            QTRY_VERIFY_WITH_TIMEOUT(!side->surface()->isMoving(), 2000);
            QTest::qWait(100);
            QVERIFY(!side->isBand());

            // The green runs from the top of the window to its foot, and the page beside it stays the page.
            const auto check = [&](bool band) {
                const QImage picture = window.grab().toImage();
                const QColor green(brandTokens(isDark()).door);
                const bool rtl = window.isRightToLeft();
                const auto at = [&](int x, int y) {
                    return picture.pixelColor(rtl ? picture.width() - 1 - x : x, y < 0 ? picture.height() + y : y);
                };
                QCOMPARE(at(3, 3), green);
                QCOMPARE(at(3, -3), band ? QColor(current().bgWindow) : green);
                QCOMPARE(at(picture.width() - 4, 3), band ? green : QColor(current().bgWindow));
                QCOMPARE(at(picture.width() - 4, picture.height() / 2), QColor(current().bgWindow));
            };
            if (!isHighContrast()) {
                check(false);
            }
            const QString shots = qEnvironmentVariable("QAFL_SHOT_DIR");
            if (!shots.isEmpty()) {
                QDir().mkpath(shots);
                window.grab().save(QDir(shots).filePath("first.png"));
            }
            window.setMinimumSize(0, 0);
            window.resize(700, 600);
            QTRY_VERIFY(side->isBand());
            QTest::qWait(50);
            if (!isHighContrast()) {
                check(true);
            }
            if (!shots.isEmpty()) {
                window.grab().save(QDir(shots).filePath("first-narrow.png"));
            }
        }
    }

    // A vault made from the first screen: the door beside the page opens, over a vault that is there already.
    void aNewVaultOpensTheDoorBesideThePage()
    {
        m_window.reset();
        Settings::setDoorWritten(true);
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1000, 700);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        auto* side = m_window->findChild<Door::Side*>("qaflWelcomeDoor");
        QTRY_VERIFY(side && side->isVisible());
        QTest::qWait(100);
        const int width = side->width();
        auto database = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("fixture"));
        database->setKey(key, false, false, false);
        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        tabs->addDatabaseTab(new DatabaseWidget(database, tabs));
        QVERIFY(fold());
        auto* clock = fold()->findChild<QAbstractAnimation*>();
        QTRY_COMPARE(clock->state(), QAbstractAnimation::Running);
        clock->pause();
        clock->setCurrentTime(0);
        const QImage first = m_window->isRightToLeft() ? m_window->grab().toImage().mirrored(true, false)
                                                       : m_window->grab().toImage();
        const QColor green(brandTokens(isDark()).door);
        QCOMPARE(first.pixelColor(width - 3, 3), green);
        QCOMPARE(first.pixelColor(3, first.height() - 3), green);
        QVERIFY(first.pixelColor(width + 3, first.height() / 2) != green);
        const QString shots = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!shots.isEmpty()) {
            for (const int ms : {0, 160, 300, 380}) {
                clock->setCurrentTime(ms);
                m_window->grab().save(QDir(shots).filePath(QStringLiteral("new-%1.png").arg(ms, 3, 10, QLatin1Char('0'))));
            }
        }
        clock->resume();
        QTRY_VERIFY(!fold());
        database->markAsClean();
    }

    // A vault's own color and icon are one small sign over its name, and nothing where there is neither.
    void aVaultHasItsSign_data()
    {
        QTest::addColumn<QString>("color");
        QTest::addColumn<int>("icon");
        QTest::newRow("both") << QStringLiteral("#8855cc") << 3;
        QTest::newRow("color") << QStringLiteral("#f0d040") << -1;
        QTest::newRow("icon") << QString() << 12;
        QTest::newRow("neither") << QString() << -1;
    }

    void aVaultHasItsSign()
    {
        QFETCH(QString, color);
        QFETCH(int, icon);
        auto database = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("fixture"));
        database->setKey(key, false, false, false);
        database->setPublicName(QStringLiteral("Family"));
        database->setPublicColor(color);
        database->setPublicIcon(icon);
        const auto path = m_configDir.filePath(QStringLiteral("signed-%1.kdbx").arg(QLatin1String(QTest::currentDataTag())));
        QVERIFY(database->saveAs(path));
        m_tabs->addDatabaseTab(path);
        auto* page = m_tabs->currentDatabaseWidget()->findChild<DatabaseOpenWidget*>();
        QTRY_VERIFY(page && page->isVisible());
        auto* sign = page->findChild<QWidget*>("qaflVaultSign");
        QVERIFY(sign);
        QCOMPARE(sign->isVisible(), !color.isEmpty() || icon >= 0);
        const auto labels = page->findChildren<QLabel*>();
        QVERIFY(std::any_of(labels.cbegin(), labels.cend(), [](const QLabel* label) {
            return label->isVisible() && label->text() == QStringLiteral("Family");
        }));
        if (!color.isEmpty()) {
            QTest::qWait(50);
            const auto picture = sign->grab().toImage();
            int own = 0;
            for (int x = 0; x < picture.width(); ++x) {
                own += picture.pixelColor(x, picture.height() / 2) == QColor(color) ? 1 : 0;
            }
            QVERIFY2(own > 3, qPrintable(QString::number(own)));
        }
    }

    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QSKIP("Set QAFL_SHOT_DIR to take pictures of the door.");
        }
        const QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        QVERIFY(directory.mkpath("."));
        const auto shot = [&](const char* name) {
            QTest::qWait(500);
            QVERIFY(m_window->grab().save(directory.filePath(QStringLiteral("door-%1.png").arg(QLatin1String(name)))));
        };
        shot("rest");
        m_page->findChild<QPushButton*>("qaflUnlockMore")->click();
        shot("more-ways");
        m_window->resize(620, 480);
        shot("more-ways-small");
        m_page->findChild<QPushButton*>("qaflUnlockMore")->click();
        shot("small");
        m_window->resize(1000, 700);
        m_edit->setText(QStringLiteral("wrong"));
        shot("typed");
        m_go->click();
        QTRY_VERIFY(!m_page->unlockingDatabase());
        shot("wrong");
        QVERIFY(QFile::exists(m_fixture));
        m_page->load(m_configDir.filePath("Family.kdbx"));
        m_edit->setText(QStringLiteral("a"));
        m_go->click();
        shot("missing");
        m_window->setMinimumSize(0, 0);
        m_window->resize(900, 600);
        m_page->findChild<QPushButton*>("qaflUnlockMore")->click();
        m_page->showMessage(tr("Please present or touch your YubiKey to continue…"), MessageWidget::Information, -1);
        shot("touch-small");
        m_page->findChild<QPushButton*>("qaflUnlockMore")->click();
        m_window->resize(1000, 700);
        m_page->load(m_fixture);
        m_edit->setText(QStringLiteral("a"));
        m_go->click();
        shot("open");
    }

private:
    QWidget* fold() const
    {
        return m_window->findChild<QWidget*>(QStringLiteral("qaflDoorFold"), Qt::FindDirectChildrenOnly);
    }

    // Where every part of the page stands, for a failure that says what moved.
    QMap<QString, QRect> parts() const
    {
        QMap<QString, QRect> places;
        for (const auto* part : m_page->findChildren<QWidget*>()) {
            if (part->isVisibleTo(m_page)) {
                const auto name = QStringLiteral("%1 %2").arg(QLatin1String(part->metaObject()->className()), part->objectName());
                places.insert(name, QRect(part->mapTo(m_window.get(), QPoint()), part->size()));
            }
        }
        places.insert(QStringLiteral("page"), QRect(m_page->mapTo(m_window.get(), QPoint()), m_page->size()));
        return places;
    }

    QString whatMoved(const QMap<QString, QRect>& before) const
    {
        QString told;
        QDebug say(&told);
        const auto now = parts();
        for (auto it = now.cbegin(); it != now.cend(); ++it) {
            if (before.value(it.key()) != it.value()) {
                say << it.key() << before.value(it.key()) << it.value() << "; ";
            }
        }
        return told;
    }

    int middleOfTheLetter(const QRect& lock) const
    {
        const QImage picture = m_window->grab(lock).toImage();
        int left = picture.width();
        int right = -1;
        for (int x = 0; x < picture.width(); ++x) {
            if (picture.pixelColor(x, picture.height() / 2) == QColor(Qt::white)) {
                left = std::min(left, x);
                right = x;
            }
        }
        return right < 0 ? -1000 : left + right;
    }

    void unlock()
    {
        m_edit->setText(QStringLiteral("a"));
        m_go->click();
        QTRY_VERIFY(!m_vault->isLocked());
        QVERIFY(fold());
    }

    QTemporaryDir m_configDir;
    QString m_fixture;
    std::unique_ptr<MainWindow> m_window;
    DatabaseTabWidget* m_tabs = nullptr;
    DatabaseWidget* m_vault = nullptr;
    DatabaseOpenWidget* m_page = nullptr;
    Door::Surface* m_door = nullptr;
    QLineEdit* m_edit = nullptr;
    QPushButton* m_go = nullptr;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflDoor test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflDoor.moc"
