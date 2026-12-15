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

// Design review captures: every main screen with a generated large vault (640 items, about 360
// flagged by Safety Check, English and Arabic titles, empty and very long values, emoji, missing
// fields) and with an empty vault. Never real data. Runs only when QAFL_SCREENS_OUT is set:
//
//   QAFL_SCREENS_OUT=<dir> QAFL_SCREENS_THEME=light|dark QAFL_SCREENS_LANG=en|ar \
//   QT_SCALE_FACTOR=1|1.25|1.5 testqaflscreens
//
// Optional: QAFL_SCREENS_NAME=<name> sets the Home greeting name, QAFL_SCREENS_WIDTH=<px> and
// QAFL_SCREENS_HEIGHT=<px> the window size (spec section 5 asks for 1280x800 and 900x600).
//
// Files are named <theme>-<lang>-<scale>-<vault>-<screen>.png.

#include "config-keepassx.h"
#include "core/Config.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/AesKdf.h"
#include "format/KeePass2Writer.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/qafl/quick/QaflQuickAccess.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QAbstractItemView>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QRandomGenerator>
#include <QScreen>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QScrollArea>
#include <QTest>
#include <QTimer>
#include <QTranslator>

#include <memory>

namespace
{
    constexpr auto VaultPassword = "screens-fixture";

    QSize windowSize()
    {
        const int width = qEnvironmentVariableIntValue("QAFL_SCREENS_WIDTH");
        const int height = qEnvironmentVariableIntValue("QAFL_SCREENS_HEIGHT");
        return {width > 0 ? width : 1280, height > 0 ? height : 800};
    }

    QString outDir()
    {
        return qEnvironmentVariable("QAFL_SCREENS_OUT");
    }

    QString prefix()
    {
        const auto scale = qEnvironmentVariable("QT_SCALE_FACTOR", QStringLiteral("1"));
        return QStringLiteral("%1-%2-%3x-%4x%5-")
            .arg(qEnvironmentVariable("QAFL_SCREENS_THEME", QStringLiteral("light")),
                 qEnvironmentVariable("QAFL_SCREENS_LANG", QStringLiteral("en")),
                 QString(scale).replace(QLatin1Char('.'), QLatin1Char('_')),
                 QString::number(windowSize().width()),
                 QString::number(windowSize().height()));
    }

    // 640 items. Deterministic, made-up values only.
    QSharedPointer<Database> makeLargeVault()
    {
        QRandomGenerator rng(20261212);
        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create(false);
        kdf->setRounds(1);
        db->setKdf(kdf);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QString::fromLatin1(VaultPassword)));
        db->setKey(key);
        db->metadata()->setName(QStringLiteral("Review Vault"));
        auto* root = db->rootGroup();
        root->setName(QStringLiteral("Review Vault"));

        const QStringList groupNames = {QStringLiteral("Personal"), QStringLiteral("Work"), QStringLiteral("Banking"),
                                        QStringLiteral("العائلة"), QStringLiteral("الجامعة"), QStringLiteral("Shopping 🛒"),
                                        QStringLiteral("Games"), QStringLiteral("A very long folder name that keeps going past the sidebar")};
        QList<Group*> groups;
        for (const auto& name : groupNames) {
            auto* g = new Group();
            g->setUuid(QUuid::createUuid());
            g->setName(name);
            g->setParent(root);
            groups.append(g);
        }
        const QStringList sites = {QStringLiteral("example.com"), QStringLiteral("mail.example.org"), QStringLiteral("shop.example.net"),
                                   QStringLiteral("bank.example.eg"), QStringLiteral("forum.example.dev"), QStringLiteral("games.example.io"),
                                   QStringLiteral("news.example.co"), QStringLiteral("cloud.example.app")};
        const QStringList english = {QStringLiteral("Mail"), QStringLiteral("Bank"), QStringLiteral("Forum"), QStringLiteral("Store"),
                                     QStringLiteral("Router"), QStringLiteral("Cloud"), QStringLiteral("Game"), QStringLiteral("Library")};
        const QStringList arabic = {QStringLiteral("البريد"), QStringLiteral("البنك"), QStringLiteral("المنتدى"), QStringLiteral("المتجر"),
                                    QStringLiteral("الراوتر"), QStringLiteral("السحابة"), QStringLiteral("اللعبة"), QStringLiteral("المكتبة")};
        const QStringList weak = {QStringLiteral("123456"), QStringLiteral("password"), QStringLiteral("qwerty1"), QStringLiteral("letmein")};
        const auto strong = [&rng] {
            static const char alphabet[] = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789!#%&*+-=?@";
            QString p;
            for (int i = 0; i < 20; ++i) {
                p.append(QChar::fromLatin1(alphabet[rng.bounded(int(sizeof(alphabet) - 1))]));
            }
            return p;
        };
        const auto old = QDateTime::currentDateTimeUtc().addYears(-3);
        for (int i = 0; i < 640; ++i) {
            auto* e = new Entry();
            e->setUuid(QUuid::createUuid());
            const int site = i % sites.size();
            QString title = (i % 3 == 1) ? arabic.at(i % arabic.size()) : english.at(i % english.size());
            title += QStringLiteral(" %1").arg(i);
            if (i % 37 == 0) {
                title += QStringLiteral(" 🔐✨");
            }
            if (i % 53 == 0) {
                title = QStringLiteral("An item with a really long title that will not fit in any list row at all %1").arg(i);
            }
            if (i % 97 == 0) {
                title.clear(); // untitled item
            }
            e->setTitle(title);
            if (i % 11 != 0) {
                e->setUsername(i % 5 == 0 ? QStringLiteral("user%1").arg(i) : QStringLiteral("person%1@%2").arg(i).arg(sites.at(site)));
            }
            if (i % 13 != 0) {
                // About 360 items are flagged: weak (every 4th), reused (every 4th + 1), old (every 4th + 2 when also i%3==0).
                if (i % 4 == 0) {
                    e->setPassword(weak.at(i % weak.size()));
                } else if (i % 4 == 1) {
                    e->setPassword(QStringLiteral("Reused-Fixture-Pass-%1").arg(i % 6));
                } else {
                    e->setPassword(strong());
                }
            }
            if (i % 7 != 0) {
                e->setUrl(QStringLiteral("https://%1/%2").arg(sites.at(site)).arg(i));
            }
            if (i % 9 == 0) {
                e->setNotes(QStringLiteral("Line one of a note.\nسطر ثانٍ بالعربية.\nA third line that is quite a bit longer than the others."));
            }
            if (i % 20 == 0) {
                e->attributes()->set(Totp::ATTRIBUTE_OTP,
                                     QStringLiteral("otpauth://totp/Fixture:%1?secret=JBSWY3DPEHPK3PXP&issuer=Fixture").arg(i),
                                     true);
            }
            if (i % 25 == 0) {
                e->setTags(QStringLiteral("favorite"));
            } else if (i % 6 == 0) {
                e->setTags(QStringLiteral("work,urgent"));
            }
            e->setGroup(groups.at(i % groups.size()));
            if (i % 4 == 2 && i % 3 == 0) {
                auto times = e->timeInfo();
                times.setLastModificationTime(old);
                times.setCreationTime(old);
                e->setTimeInfo(times);
            }
        }
        return db;
    }

    QSharedPointer<Database> makeEmptyVault()
    {
        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create(false);
        kdf->setRounds(1);
        db->setKdf(kdf);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QString::fromLatin1(VaultPassword)));
        db->setKey(key);
        db->metadata()->setName(QStringLiteral("Empty Vault"));
        db->rootGroup()->setName(QStringLiteral("Empty Vault"));
        return db;
    }

    bool writeVault(const QSharedPointer<Database>& db, const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            return false;
        }
        KeePass2Writer writer;
        return writer.writeDatabase(&file, db.data());
    }

    void settle(int ms = 120)
    {
        QTest::qWait(ms);
        QCoreApplication::processEvents();
    }
} // namespace

class TestQaflScreens : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (outDir().isEmpty()) {
            QSKIP("Design captures run only with QAFL_SCREENS_OUT set.");
        }
        QVERIFY(Crypto::init());
        QVERIFY(m_dir.isValid());
        QVERIFY(QDir().mkpath(outDir()));
        Config::createConfigFromFile(m_dir.filePath(QStringLiteral("keepassxc.ini")),
                                     m_dir.filePath(QStringLiteral("keepassxc-local.ini")));
        config()->set(Config::GUI_ApplicationTheme, qEnvironmentVariable("QAFL_SCREENS_THEME", QStringLiteral("light")));
        config()->set(Config::GUI_CheckForUpdates, false);
        if (const auto name = qEnvironmentVariable("QAFL_SCREENS_NAME"); !name.isEmpty()) {
            Qafl::Settings::setHomeUserName(name);
            Qafl::Settings::setHomeNameAsked(true);
        }
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::QuickAccess_Enabled, false);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        config()->set(Config::GUI_Language, arabic ? QStringLiteral("ar") : QStringLiteral("en_US"));
        Application::bootstrap(arabic ? "ar" : "en_US");
        Qafl::applyUiLayoutDirection();
        kpxcApp->applyTheme();
        QVERIFY(writeVault(makeLargeVault(), m_dir.filePath(QStringLiteral("large.kdbx"))));
        QVERIFY(writeVault(makeEmptyVault(), m_dir.filePath(QStringLiteral("empty.kdbx"))));
        m_closer.setInterval(30);
        connect(&m_closer, &QTimer::timeout, this, [this] {
            if (m_capturePending && QApplication::activeModalWidget()) {
                auto* modal = QApplication::activeModalWidget();
                shot(modal, m_pendingName);
                m_capturePending = false;
                modal->close();
            }
        });
        m_closer.start();
    }

    void welcomeAndUnlock()
    {
        auto window = newWindow();
        shot(window.get(), QStringLiteral("none-welcome"));
        window->openDatabase(m_dir.filePath(QStringLiteral("large.kdbx")));
        settle(400);
        shot(window.get(), QStringLiteral("large-unlock"));
        // Wrong password: the error state.
        // The unlock field is a PasswordWidget named "editPassword"; its inner QLineEdit is "passwordEdit".
        // Other hidden widgets also hold a "passwordEdit"; take the unlock card's visible one.
        QLineEdit* edit = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(
            [&] {
                for (auto* candidate : window->findChildren<QLineEdit*>(QStringLiteral("passwordEdit"))) {
                    if (candidate->isVisible() && candidate->parentWidget()
                        && candidate->parentWidget()->objectName() == QLatin1String("editPassword")) {
                        edit = candidate;
                        return true;
                    }
                }
                return false;
            }(),
            5000);
        QVERIFY2(edit, "unlock password field not found");
        edit->setText(QStringLiteral("not-the-password"));
        QTest::keyClick(edit, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(edit->property("qaflUnlockError").toBool(), 15000);
        settle(400);
        shot(window.get(), QStringLiteral("large-unlock-error"));
    }

    void largeVault()
    {
        vaultScreens(QStringLiteral("large"));
    }

    void emptyVault()
    {
        vaultScreens(QStringLiteral("empty"));
    }

    void settingsPages()
    {
        auto window = newWindow();
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(windowSize());
        settings.show();
        settle(200);
        auto* list = settings.findChild<QListWidget*>(QStringLiteral("categoryList"));
        QVERIFY(list);
        for (int i = 0; i < list->count(); ++i) {
            list->setCurrentRow(i);
            settle(80);
            shot(&settings, QStringLiteral("none-settings-%1").arg(i, 2, 10, QLatin1Char('0')));
            // The whole page, scrolled or not, for the review.
            if (auto* stack = settings.findChild<QStackedWidget*>(QStringLiteral("stackedWidget"))) {
                if (auto* scroll = qobject_cast<QScrollArea*>(stack->currentWidget()); scroll && scroll->widget()) {
                    shot(scroll->widget(), QStringLiteral("none-settings-%1-full").arg(i, 2, 10, QLatin1Char('0')));
                }
            }
        }
    }

private:
    std::unique_ptr<MainWindow> newWindow()
    {
        auto window = std::make_unique<MainWindow>();
        window->setAllowScreenCapture(true);
        window->resize(windowSize());
        window->show();
        window->activateWindow();
        settle(250);
        return window;
    }

    void vaultScreens(const QString& vault)
    {
        auto window = newWindow();
        window->openDatabase(m_dir.filePath(vault + QStringLiteral(".kdbx")), QString::fromLatin1(VaultPassword));
        settle(800);
        const auto click = [&](const char* name) {
            if (auto* b = window->findChild<QAbstractButton*>(QLatin1String(name))) {
                if (b->isVisible() || true) {
                    b->click();
                    settle(250);
                    return true;
                }
            }
            return false;
        };
        click("qaflHome");
        shot(window.get(), vault + QStringLiteral("-home"));
        click("qaflAllItems");
        shot(window.get(), vault + QStringLiteral("-all-items"));
        if (auto* tabs = window->findChild<DatabaseTabWidget*>()) {
            if (auto* dbw = tabs->currentDatabaseWidget()) {
                const auto entries = dbw->database()->rootGroup()->entriesRecursive();
                if (!entries.isEmpty()) {
                    // A login with every field, and one with missing fields.
                    for (auto* e : entries) {
                        if (e->title().startsWith(QStringLiteral("Bank 9")) || e->title() == QStringLiteral("Mail 8")) {
                            dbw->setCurrentWidget(dbw); // keep the list
                            break;
                        }
                    }
                }
            }
        }
        if (auto* view = window->findChild<QAbstractItemView*>(QStringLiteral("entryView"))) {
            if (view->model() && view->model()->rowCount() > 2) {
                view->setCurrentIndex(view->model()->index(2, 0));
                settle(300);
                shot(window.get(), vault + QStringLiteral("-item-view"));
                view->setCurrentIndex(view->model()->index(1, 0));
                settle(300);
                shot(window.get(), vault + QStringLiteral("-item-view-missing-fields"));
                if (click("qaflEditButton") || click("qaflItemEdit")) {
                    shot(window.get(), vault + QStringLiteral("-editor"));
                    click("qaflEditCancel");
                }
            }
        }
        if (click("qaflListNewItem")) {
            shot(window.get(), vault + QStringLiteral("-new-item"));
            QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : window.get(), Qt::Key_Escape);
            settle();
        }
        click("qaflSafetyCheck");
        settle(1200);
        shot(window.get(), vault + QStringLiteral("-safety-check"));
        click("qaflOneTimeCodes");
        shot(window.get(), vault + QStringLiteral("-one-time-codes"));
        click("qaflPasskeys");
        shot(window.get(), vault + QStringLiteral("-passkeys"));
        click("qaflFavorites");
        shot(window.get(), vault + QStringLiteral("-favorites"));
        click("qaflRecycleBin");
        shot(window.get(), vault + QStringLiteral("-recycle-bin"));
        click("qaflAllItems");

        // Command palette.
        QTest::keyClick(window.get(), Qt::Key_K, Qt::ControlModifier);
        settle(250);
        if (auto* palette = window->findChild<QWidget*>(QStringLiteral("qaflCommandPalette")); palette && palette->isVisible()) {
            shot(palette->window() == window.get() ? static_cast<QWidget*>(window.get()) : palette, vault + QStringLiteral("-command-palette"));
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
            settle();
        }
        // Quick Access.
        if (auto* quick = window->findChild<Qafl::QaflQuickAccess*>(QStringLiteral("qaflQuickAccess"))) {
            quick->showForWindowTitle(QStringLiteral("Example Mail - Browser"));
            settle(300);
            shot(quick, vault + QStringLiteral("-quick-access"));
            quick->hidePanel();
            settle();
        }
        // The ⋯ menu.
        if (auto* more = window->findChild<QAbstractButton*>(QStringLiteral("qaflMore"))) {
            QTimer::singleShot(250, this, [this, vault] {
                if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                    shot(menu, vault + QStringLiteral("-more-menu"));
                    menu->close();
                }
            });
            more->click();
            settle(400);
        }
    }

    void shot(QWidget* widget, const QString& name)
    {
        if (!widget) {
            return;
        }
        const auto path = QDir(outDir()).filePath(prefix() + name + QStringLiteral(".png"));
        widget->grab().save(path);
    }

    QTemporaryDir m_dir;
    QTimer m_closer;
    bool m_capturePending = false;
    QString m_pendingName;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflScreens test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflScreens.moc"
