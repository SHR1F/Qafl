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
#include "autotype/AutoType.h"
#include "autotype/test/AutoTypeTest.h"
#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/EntrySearcher.h"
#include "core/Group.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/AesKdf.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/PasswordWidget.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EditEntryWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/reports/ReportsDialog.h"
#include "gui/tag/TagView.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/qafl/home/QaflHome.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/shell/QaflShortcuts.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QGraphicsEffect>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QTableWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSignalSpy>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTime>
#include <QMessageBox>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTranslator>
#include <QUrl>

#include <memory>
#include <vector>

namespace
{
    auto installTestLanguage(const QString& language)
    {
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        const auto previousDirection = QGuiApplication::layoutDirection();
        Translator::installTranslators(language);
        Qafl::applyUiLayoutDirection();
        return qScopeGuard([previous, previousDirection] {
            const auto translators = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
            for (auto it = translators.crbegin(); it != translators.crend(); ++it) {
                if (!previous.contains(*it)) {
                    delete *it;
                }
            }
            QGuiApplication::setLayoutDirection(previousDirection);
        });
    }

    QSharedPointer<Database> makeVault(const QString& name, bool withRecycleBin = true, bool arabic = false)
    {
        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(1);
        db->setKdf(kdf);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("shell-test"));
        db->setKey(key, false, false, false);
        db->metadata()->setName(name);
        db->rootGroup()->setName(name);
        if (withRecycleBin) {
            db->metadata()->setRecycleBinEnabled(true);
            auto* bin = new Group();
            bin->setName(arabic ? QStringLiteral("سلة المحذوفات") : QStringLiteral("Recycle Bin"));
            bin->setParent(db->rootGroup());
            db->metadata()->setRecycleBin(bin);
        } else {
            db->metadata()->setRecycleBinEnabled(false);
        }
        return db;
    }

    Entry* addEntry(Group* group,
                    const QString& title,
                    const QString& username,
                    const QString& password = QStringLiteral("Strong#Pass99!"),
                    const QString& url = {},
                    const QString& tags = {},
                    int icon = 0)
    {
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setPassword(password);
        entry->setUrl(url);
        entry->setTags(tags);
        entry->setIcon(icon);
        entry->setGroup(group);
        return entry;
    }

    QSharedPointer<Database> makeDemoVault(const QString& name, Entry*& primaryEntry, bool arabic = false)
    {
        auto db = makeVault(name, true, arabic);
        auto* root = db->rootGroup();
        auto* work = new Group();
        work->setName(arabic ? QStringLiteral("العمل") : QStringLiteral("Work"));
        work->setParent(root);
        auto* finance = new Group();
        finance->setName(arabic ? QStringLiteral("المالية") : QStringLiteral("Finance"));
        finance->setParent(root);

        if (arabic) {
            primaryEntry = addEntry(root,
                                    QStringLiteral("بوابة النور البريدية"),
                                    QStringLiteral("sara@noor.example"),
                                    QStringLiteral("Noor#2026!Secure"),
                                    QStringLiteral("https://mail.noor.example"),
                                    QStringLiteral("Favorite; بريد"),
                                    0);
            addEntry(root, QStringLiteral("حساب السحابة"), QStringLiteral("sara.m"), QStringLiteral("weak"),
                     QStringLiteral("https://cloud.example"), {}, 0);
            addEntry(work, QStringLiteral("لوحة المطورين"), QStringLiteral("dev@company.example"),
                     QStringLiteral("Work#Pass88!"), QStringLiteral("https://dev.company.example"), {}, 0);
            addEntry(finance, QStringLiteral("البنك الأهلي"), QStringLiteral("sara.bank"),
                     QStringLiteral("Bank#Vault77!"), QStringLiteral("https://bank.example"),
                     QStringLiteral("Favorite"), 0);
        } else {
            primaryEntry = addEntry(root,
                                    QStringLiteral("Cedar Health Portal"),
                                    QStringLiteral("alex.morgan"),
                                    QStringLiteral("Cedar#Health2026!"),
                                    QStringLiteral("https://cedar.example"),
                                    QStringLiteral("Favorite; Health"),
                                    0);
            addEntry(root, QStringLiteral("Cloudberry Drive"), QStringLiteral("alex@northstar.example"),
                     QStringLiteral("Cloud#Drive42!"), QStringLiteral("https://drive.northstar.example"), {}, 0);
            addEntry(root, QStringLiteral("Northstar Mail"), QStringLiteral("alex@northstar.example"),
                     QStringLiteral("weak"), QStringLiteral("https://mail.northstar.example"), {}, 0);
            addEntry(work, QStringLiteral("Beacon Admin"), QStringLiteral("alex.ops"),
                     QStringLiteral("Ops#Admin91!"), QStringLiteral("https://admin.beacon.example"), {}, 0);
            addEntry(finance, QStringLiteral("Rivermark Bank"), QStringLiteral("amorgan"),
                     QStringLiteral("River#Bank88!"), QStringLiteral("https://rivermark.example"),
                     QStringLiteral("Favorite"), 0);
        }
        db->updateTagList();
        db->markAsClean();
        return db;
    }

    QList<QWidget*> visibleToolbarWidgets(QToolBar* toolbar)
    {
        QList<QWidget*> widgets;
        for (QAction* action : toolbar->actions()) {
            if (action->isSeparator() || !action->isVisible()) {
                continue;
            }
            if (auto* widget = toolbar->widgetForAction(action); widget && !widget->isHidden()) {
                widgets.append(widget);
            }
        }
        return widgets;
    }

    void collectActions(const QMenu* menu, QSet<const QAction*>& out)
    {
        if (!menu) {
            return;
        }
        for (const QAction* action : menu->actions()) {
            if (action->isSeparator()) {
                continue;
            }
            if (const QMenu* sub = action->menu()) {
                collectActions(sub, out);
            } else {
                out.insert(action);
            }
        }
    }

    QHash<QString, QKeySequence> collectShortcuts(const MainWindow* window)
    {
        QHash<QString, QKeySequence> shortcuts;
        for (const QAction* action : window->findChildren<QAction*>()) {
            if (!action->objectName().isEmpty()) {
                shortcuts.insert(action->objectName(), action->shortcut());
            }
        }
        return shortcuts;
    }

    DatabaseWidget* addOpenVault(MainWindow& window, const QSharedPointer<Database>& db)
    {
        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        auto* widget = new DatabaseWidget(db, tabs);
        tabs->addDatabaseTab(widget);
        QCoreApplication::processEvents();
        return widget;
    }

    void cancelEntryEditor(EditEntryWidget* editor)
    {
        auto* buttons = editor->findChild<QDialogButtonBox*>("buttonBox");
        buttons->button(QDialogButtonBox::Cancel)->click();
    }

    void saveCompositeShot(MainWindow& window, QWidget* popup, const QString& path, const QPoint& overrideOffset = {-1, -1})
    {
        QCoreApplication::processEvents();
        QPixmap canvas = window.grab();
        if (popup && popup->isVisible()) {
            QPixmap menuShot = popup->grab();
            QPainter painter(&canvas);
            const QPoint offset = overrideOffset.x() >= 0
                                      ? overrideOffset
                                      : popup->mapToGlobal(QPoint(0, 0)) - window.mapToGlobal(QPoint(0, 0));
            painter.drawPixmap(offset, menuShot);
        }
        QVERIFY2(canvas.save(path), qPrintable(path));
    }

    class FixedClock final : public Clock
    {
    public:
        static auto install(const QDateTime& fixedTime)
        {
            setInstance(new FixedClock(fixedTime));
            return qScopeGuard([] { resetInstance(); });
        }

    private:
        explicit FixedClock(const QDateTime& fixedTime)
            : m_time(fixedTime)
        {
        }

        QDateTime currentDateTimeImpl() const override
        {
            return m_time;
        }

        QDateTime currentDateTimeUtcImpl() const override
        {
            return m_time.toUTC();
        }

        QDateTime m_time;
    };

    void setLastAccessTime(Entry* entry, const QDateTime& accessTime)
    {
        auto ti = entry->timeInfo();
        ti.setLastAccessTime(accessTime.toUTC());
        entry->setTimeInfo(ti);
    }

    void setEntryTimes(Entry* entry, const QDateTime& created, const QDateTime& modified)
    {
        auto ti = entry->timeInfo();
        ti.setCreationTime(created.toUTC());
        ti.setLastModificationTime(modified.toUTC());
        entry->setTimeInfo(ti);
    }

    QSharedPointer<Database> makeTypedVault(const QString& name,
                                            Entry*& primaryEntry,
                                            Group*& workOut,
                                            Group*& financeOut,
                                            bool arabic = false)
    {
        auto db = makeVault(name, true, arabic);
        auto* root = db->rootGroup();
        workOut = new Group();
        workOut->setName(arabic ? QStringLiteral("العمل") : QStringLiteral("Work"));
        workOut->setParent(root);
        financeOut = new Group();
        financeOut->setName(arabic ? QStringLiteral("المالية") : QStringLiteral("Finance"));
        financeOut->setParent(root);

        const QDateTime now = Clock::currentDateTime();
        const QDateTime old = now.addDays(-60);

        auto addTyped = [&](Group* group,
                            const QString& title,
                            const QString& username,
                            const QString& password,
                            const QString& url,
                            const QString& notes,
                            const QString& typeId,
                            const QDateTime& created,
                            const QDateTime& modified,
                            const QString& tags = {}) {
            auto* entry = addEntry(group, title, username, password, url, tags);
            entry->setNotes(notes);
            if (!typeId.isEmpty()) {
                entry->attributes()->set(QStringLiteral("Qafl type"), typeId);
            }
            setEntryTimes(entry, created, modified);
            return entry;
        };

        // 3 Logins (2 tagged + 1 untagged legacy)
        primaryEntry = addTyped(root,
                                arabic ? QStringLiteral("بوابة النور البريدية") : QStringLiteral("Cedar Health Portal"),
                                arabic ? QStringLiteral("sara@noor.example") : QStringLiteral("alex.morgan"),
                                QStringLiteral("Cedar#Health2026!"),
                                QStringLiteral("https://cedar.example"),
                                {},
                                QStringLiteral("login"),
                                now.addDays(-2),
                                now.addSecs(-3600),
                                QStringLiteral("Favorite"));
        addTyped(root,
                 arabic ? QStringLiteral("حساب السحابة") : QStringLiteral("Northstar Mail"),
                 arabic ? QStringLiteral("sara.m") : QStringLiteral("alex@northstar.example"),
                 QStringLiteral("North#Mail42!"),
                 QStringLiteral("https://mail.northstar.example"),
                 {},
                 QStringLiteral("login"),
                 old,
                 old);
        addTyped(workOut,
                 arabic ? QStringLiteral("لوحة المطورين") : QStringLiteral("Legacy Admin"),
                 QStringLiteral("ops@company.example"),
                 QStringLiteral("Legacy#Admin91!"),
                 QStringLiteral("https://admin.company.example"),
                 {},
                 {}, // untagged -> inferred login
                 old.addDays(-5),
                 now.addDays(-3));

        // 2 Secure notes (1 tagged + 1 untagged notes-only)
        addTyped(root,
                 arabic ? QStringLiteral("ملاحظة النسخ الاحتياطي") : QStringLiteral("Recovery Codes"),
                 {},
                 {},
                 {},
                 QStringLiteral("Stored in home safe."),
                 QStringLiteral("secure-note"),
                 now.addDays(-1),
                 now.addSecs(-7200));
        addTyped(root,
                 arabic ? QStringLiteral("ملاحظة قديمة") : QStringLiteral("Legacy Travel Note"),
                 {},
                 {},
                 {},
                 QStringLiteral("Passport renewal reminders."),
                 {}, // untagged notes-only -> inferred secure-note
                 old,
                 old);

        // 2 Cards (root + Finance, distinct timestamps for date headers)
        addTyped(root,
                 arabic ? QStringLiteral("البطاقة الرئيسية") : QStringLiteral("Cedar Visa Card"),
                 {},
                 {},
                 {},
                 {},
                 QStringLiteral("card"),
                 now.addSecs(-1800),
                 now.addSecs(-1800));
        addTyped(financeOut,
                 arabic ? QStringLiteral("بطاقة العمل") : QStringLiteral("Rivermark Debit Card"),
                 {},
                 {},
                 {},
                 {},
                 QStringLiteral("card"),
                 old.addDays(-10),
                 old.addDays(-10));

        // 1 Wi-Fi (Work)
        addTyped(workOut,
                 arabic ? QStringLiteral("شبكة المكتب") : QStringLiteral("Office Wi-Fi"),
                 {},
                 QStringLiteral("Wifi#Pass88!"),
                 {},
                 {},
                 QStringLiteral("wifi"),
                 now.addDays(-4),
                 now.addDays(-4));

        // 1 API key (Work)
        addTyped(workOut,
                 arabic ? QStringLiteral("مفتاح الخادم") : QStringLiteral("Deploy API Key"),
                 {},
                 QStringLiteral("api_tok_001"),
                 {},
                 {},
                 QStringLiteral("api-key"),
                 old.addDays(-15),
                 now.addDays(-2));

        // Recycled entries (must NOT appear in Categories counts or category filtering)
        auto* bin = db->metadata()->recycleBin();
        addTyped(bin,
                 QStringLiteral("Expired Card"),
                 {},
                 {},
                 {},
                 {},
                 QStringLiteral("card"),
                 old,
                 old);
        addTyped(bin,
                 QStringLiteral("Old Passport"),
                 {},
                 {},
                 {},
                 {},
                 QStringLiteral("passport"),
                 old,
                 old);

        db->updateTagList();
        db->markAsClean();
        return db;
    }

    QStringList collectActionTexts(const QMenu* menu)
    {
        QStringList texts;
        if (!menu) {
            return texts;
        }
        for (const QAction* act : menu->actions()) {
            texts.append(act->text());
            texts.append(act->toolTip());
            texts.append(act->statusTip());
            texts.append(act->whatsThis());
            if (const QMenu* sub = act->menu()) {
                texts.append(collectActionTexts(sub));
            }
        }
        return texts;
    }

    QStringList collectWidgetTexts(QWidget* root)
    {
        QStringList texts;
        if (!root) {
            return texts;
        }
        auto gather = [&texts](QWidget* w) {
            texts.append(w->toolTip());
            texts.append(w->statusTip());
            texts.append(w->whatsThis());
            texts.append(w->accessibleName());
            texts.append(w->accessibleDescription());
            if (auto* label = qobject_cast<QLabel*>(w)) {
                texts.append(label->text());
            } else if (auto* button = qobject_cast<QAbstractButton*>(w)) {
                texts.append(button->text());
            } else if (auto* edit = qobject_cast<QLineEdit*>(w)) {
                texts.append(edit->text());
                texts.append(edit->placeholderText());
            }
            if (auto* iface = QAccessible::queryAccessibleInterface(w)) {
                texts.append(iface->text(QAccessible::Name));
                texts.append(iface->text(QAccessible::Description));
                texts.append(iface->text(QAccessible::Value));
                texts.append(iface->text(QAccessible::Help));
            }
        };
        gather(root);
        for (auto* child : root->findChildren<QWidget*>()) {
            gather(child);
        }
        return texts;
    }
} // namespace

class TestQaflShell : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        Qafl::Settings::setFetchSiteLogos(false); // The shell fixtures use synthetic site URLs.
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        AutoType::createTestInstance();
        Application::bootstrap("en");
        Qafl::applyUiLayoutDirection();
        Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        kpxcApp->applyTheme();
    }

    void init()
    {
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::GUI_HideToolbar, false);
        config()->set(Config::GUI_HideGroupPanel, false);
        config()->set(Config::GUI_HidePreviewPanel, false);
        config()->set(Config::GUI_HideUsernames, false);
        config()->set(Config::BackupBeforeSave, false);
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 900);
        config()->remove(Config::GUI_HideMenubar);
        config()->sync();
        QSettings ini(config()->getFileName(), QSettings::IniFormat);
        ini.remove(QStringLiteral("GUI/HideMenubar"));
        ini.sync();
        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::Home);
        Qafl::Settings::setHomeUserName({});
        Qafl::Settings::setHomeNameAsked(false);
        Qafl::Settings::setCategoriesExpanded(true);
        Qafl::Settings::setClassicSidebarSearches(false);
        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);
        Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        kpxcApp->applyTheme();
    }

    void cleanupTestCase()
    {
        for (auto& window : m_windows) {
            window->hide();
        }
        m_windows.clear();
    }

    void testToolbarAndClassicParity()
    {
        auto& qaflWindow = createWindow();
        const auto hideQafl = qScopeGuard([&] { qaflWindow.hide(); });
        qaflWindow.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        addOpenVault(qaflWindow, db);
        qaflWindow.show();
        QCoreApplication::processEvents();

        auto* toolbar = qaflWindow.findChild<QToolBar*>("toolBar");
        QVERIFY(toolbar);
        QCOMPARE(toolbar->height(), 52);

        const auto cleanWidgets = visibleToolbarWidgets(toolbar);
        QCOMPARE(cleanWidgets.size(), 6);
        QCOMPARE(cleanWidgets.at(0)->objectName(), QString("qaflVaultSwitcher"));
        QCOMPARE(cleanWidgets.at(1)->objectName(), QString("SearchWidget"));
        QCOMPARE(cleanWidgets.at(2)->objectName(), QString("qaflNewItem"));
        QCOMPARE(cleanWidgets.at(3)->objectName(), QString("qaflLock"));
        QCOMPARE(cleanWidgets.at(4)->objectName(), QString("qaflLockCountdown"));
        QCOMPARE(cleanWidgets.at(5)->objectName(), QString("qaflMore"));

        QVERIFY(!qaflWindow.findChild<QWidget*>("qaflCommandChip"));
        QVERIFY(!qaflWindow.findChild<QWidget*>("qaflSave"));
        // The theme switch lives in the "..." menu submenu and Settings, not the top bar.
        for (const auto* themeWidget : {"qaflThemeSwitcher", "qaflThemeLight", "qaflThemeDark", "qaflThemeAuto", "qaflThemeCycle"}) {
            QVERIFY2(!qaflWindow.findChild<QWidget*>(themeWidget), themeWidget);
        }

        auto* switcher = qaflWindow.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* searchField = qaflWindow.findChild<QWidget*>("qaflSearchField");
        auto* searchEdit = qaflWindow.findChild<QLineEdit*>("searchEdit");
        auto* searchHint = searchEdit ? searchEdit->findChild<QWidget*>("qaflSearchHint") : nullptr;
        auto* add = qaflWindow.findChild<QToolButton*>("qaflNewItem");
        auto* lock = qaflWindow.findChild<QToolButton*>("qaflLock");
        auto* more = qaflWindow.findChild<QToolButton*>("qaflMore");
        QVERIFY(switcher && searchField && searchEdit && searchHint && add && lock && more);

        QCOMPARE(switcher->text(), QStringLiteral("Personal"));
        // Saved vault: no subtitle at all (and no KDBX format label).
        QTRY_COMPARE(switcher->accessibleDescription(), QString());
        QVERIFY(!switcher->icon().isNull());
        QCOMPARE(switcher->width(), 248);
        QCOMPARE(switcher->height(), 42);
        QCOMPARE(searchField->maximumWidth(), 640);
        QCOMPARE(searchEdit->height(), 36);
        QCOMPARE(searchEdit->placeholderText(), QString("Search in Personal"));
        QVERIFY(searchHint->isVisible());
        QCOMPARE(searchHint->layoutDirection(), Qt::LeftToRight);
        QVERIFY(searchHint->x() > searchEdit->width() / 2);
        QCOMPARE(add->height(), 32);
        QCOMPARE(add->text(), QString("New item"));
        QVERIFY(!add->icon().isNull());
        QCOMPARE(add->iconSize(), QSize(14, 14));
        QCOMPARE(add->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
        QVERIFY(add->property("qaflPrimaryButton").toBool());
        QVERIFY(!add->property("qaflSoftButton").toBool());
        QCOMPARE(lock->height(), 32);
        QCOMPARE(lock->iconSize(), QSize(18, 18));
        QCOMPARE(lock->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
        QCOMPARE(lock->text(), QStringLiteral("Lock"));
        QCOMPARE(more->size(), QSize(32, 32));
        QCOMPARE(more->iconSize(), QSize(18, 18));
        QCOMPARE(more->toolButtonStyle(), Qt::ToolButtonIconOnly);
        QVERIFY(!more->icon().isNull());
        QCOMPARE(more->accessibleName(), QString("More"));

        // Ctrl+F focuses the search field.
        qaflWindow.raise();
        qaflWindow.activateWindow();
        if (!qaflWindow.isActiveWindow() && !QTest::qWaitForWindowActive(&qaflWindow, 1000)) {
            QApplication::setActiveWindow(&qaflWindow);
        }
        QTest::keyClick(&qaflWindow, Qt::Key_F, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(searchEdit->hasFocus());

        // Ctrl+K focuses the search field and opens the live results popover.
        switcher->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(switcher, Qt::Key_K, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(searchEdit->hasFocus());
        auto* palette = qaflWindow.findChild<QWidget*>("qaflCommandPalette");
        QVERIFY(palette && palette->isVisible());
        QTest::keyClick(searchEdit, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!palette->isVisible());

        // Save stays in the More menu while the vault has unsaved changes, and the
        // switcher subtitle shows "Unsaved changes" only in that state.
        db->markAsModified();
        QCoreApplication::processEvents();
        QCOMPARE(visibleToolbarWidgets(toolbar).size(), 6);
        QTRY_COMPARE(switcher->accessibleDescription(), QStringLiteral("Unsaved changes"));
        db->markAsClean();
        QCoreApplication::processEvents();
        QCOMPARE(visibleToolbarWidgets(toolbar).size(), 6);
        QTRY_COMPARE(switcher->accessibleDescription(), QString());

        auto* countdown = cleanWidgets.at(4);
        config()->set(Config::Security_LockDatabaseIdle, false);
        const auto restoreIdleLock = qScopeGuard([] { config()->set(Config::Security_LockDatabaseIdle, true); });
        QTRY_VERIFY(countdown->isHidden());
        QCOMPARE(visibleToolbarWidgets(toolbar).size(), 5);

        // Classic theme toolbar stays unchanged (upstream actions visible, no Qafl shell buttons).
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        QVERIFY(!Qafl::isActive());
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        classicWindow.show();
        QCoreApplication::processEvents();

        auto* classicToolbar = classicWindow.findChild<QToolBar*>("toolBar");
        QVERIFY(classicToolbar);
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflVaultSwitcher"));
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflNewItem"));
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflLockCountdown"));
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflMore"));
        for (const auto* actionName : {"actionDatabaseOpen",
                                       "actionDatabaseSave",
                                       "actionLockDatabaseToolbar",
                                       "actionEntryNew",
                                       "actionEntryEdit",
                                       "actionEntryDelete",
                                       "actionEntryCopyUsername",
                                       "actionEntryCopyPassword",
                                       "actionEntryCopyURL",
                                       "actionDatabaseSettings",
                                       "actionReports",
                                       "actionPasswordGenerator",
                                       "actionSettings"}) {
            auto* action = classicWindow.findChild<QAction*>(QLatin1String(actionName));
            QVERIFY2(action && classicToolbar->widgetForAction(action), actionName);
            QVERIFY2(classicToolbar->widgetForAction(action)->isVisible(), actionName);
        }
    }

    void testMoreMenuCoversAllMenubarActions()
    {
        auto& window = createWindow();
        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        QVERIFY(moreMenu);

        // Opus App Menu layout with Appearance row + Items/Vault/Help sections + Power tools + Session controls:
        const auto topActions = moreMenu->actions();
#ifdef KPXC_FEATURE_NETWORK
        QCOMPARE(topActions.size(), 24);
#else
        QCOMPARE(topActions.size(), 23);
#endif
        QList<QAction*> nonSeparators;
        QList<int> separatorIndexes;
        for (int i = 0; i < topActions.size(); ++i) {
            if (topActions.at(i)->isSeparator()) {
                separatorIndexes.append(i);
            } else {
                nonSeparators.append(topActions.at(i));
            }
        }
#ifdef KPXC_FEATURE_NETWORK
        QCOMPARE(nonSeparators.size(), 19);
        QCOMPARE(separatorIndexes, (QList<int>{1, 6, 14, 17, 19}));
#else
        QCOMPARE(nonSeparators.size(), 18);
        QCOMPARE(separatorIndexes, (QList<int>{1, 6, 13, 16, 18}));
#endif

        const auto itemId = [](const QAction* action) {
            return action->menu() ? action->menu()->objectName() : action->objectName();
        };
        const QStringList expectedOrder{
            QStringLiteral("qaflMoreThemeMenu"),
            QStringLiteral("qaflMoreNewItemMenu"),
            QStringLiteral("actionPasswordGenerator"),
            QStringLiteral("qaflMoreImportMenu"),
            QStringLiteral("menuExport"),
            QStringLiteral("actionDatabaseNew"),
            QStringLiteral("actionDatabaseOpen"),
#ifdef KPXC_FEATURE_NETWORK
            QStringLiteral("qaflOpenFromCloud"),
#endif
            QStringLiteral("actionDatabaseSaveBackup"),
            QStringLiteral("qaflRestoreBackupAsCopy"),
            QStringLiteral("actionDatabaseSettings"),
            QStringLiteral("actionSettings"),
            QStringLiteral("actionKeyboardShortcuts"),
            QStringLiteral("actionQaflHelp"),
            QStringLiteral("qaflMoreOverflowMenu"),
            QStringLiteral("actionLockDatabase"),
            QStringLiteral("actionLockAllDatabases"),
            QStringLiteral("actionDatabaseClose"),
            QStringLiteral("actionQuit"),
        };
        QStringList actualOrder;
        for (const QAction* action : nonSeparators) {
            actualOrder.append(itemId(action));
        }
        QCOMPARE(actualOrder, expectedOrder);
        QVERIFY(!window.findChild<QAction*>("qaflFocusMode")->icon().pixmap({16, 16}).isNull());

        // Items section: New item ▸, Password generator, Import ▸, Export ▸
        auto* newItemMenu = nonSeparators.at(1)->menu();
        QVERIFY(newItemMenu && !newItemMenu->icon().isNull());
        QVERIFY(newItemMenu->actions().contains(window.findChild<QAction*>("actionEntryNew")));
        QVERIFY(newItemMenu->actions().contains(window.findChild<QAction*>("actionGroupNew")));

        auto* importMenu = nonSeparators.at(3)->menu();
        auto* exportMenu = nonSeparators.at(4)->menu();
        QVERIFY(importMenu && !importMenu->icon().isNull());
        QVERIFY(importMenu->actions().contains(window.findChild<QAction*>("actionImport")));
        QVERIFY(exportMenu && !exportMenu->icon().isNull());

        // Power tools ▸ (containing Vault ▸, Help ▸, Watchtower, Emergency sheet, etc.).
        auto* overflowMenu = window.findChild<QMenu*>("qaflMoreOverflowMenu");
        QVERIFY(overflowMenu && !overflowMenu->icon().isNull());
        QMenu* helpMenu = window.findChild<QMenu*>("menuHelp");
        QVERIFY(helpMenu && !helpMenu->icon().isNull());
        QSet<const QAction*> overflowActions;
        collectActions(overflowMenu, overflowActions);
        auto* watchtower = window.findChild<QAction*>("actionWatchtower");
        auto* generator = window.findChild<QAction*>("actionPasswordGenerator");
        auto* emergencySheet = window.findChild<QAction*>("actionEmergencySheet");
        QVERIFY(watchtower && generator && emergencySheet);
        QVERIFY(overflowActions.contains(watchtower));
        QVERIFY(helpMenu->actions().contains(watchtower));
        QVERIFY(!window.findChild<QAction*>("actionLockAllDatabases")->isVisible());
        auto* vaultMenu = window.findChild<QMenu*>("qaflMoreVaultMenu");
        QVERIFY(vaultMenu);
        for (const auto* name : {"actionLockDatabase", "actionLockAllDatabases", "actionDatabaseClose"}) {
            QVERIFY(!vaultMenu->actions().contains(window.findChild<QAction*>(name)));
        }
        QCOMPARE(window.findChild<QAction*>("actionLockDatabase")->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_L));
        QCOMPARE(window.findChild<QAction*>("actionDatabaseClose")->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_F4));
#ifdef Q_OS_WIN
        QCOMPARE(window.findChild<QAction*>("actionSettings")->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Comma));
        QCOMPARE(window.findChild<QAction*>("actionQuit")->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Q));
#endif
        QVERIFY(nonSeparators.contains(generator));
        QVERIFY(overflowActions.contains(emergencySheet));

        // Walk both trees and verify every menubar action is reachable from More, while classic menubar stays intact.
        QStringList menubarNames;
        QSet<const QAction*> menubarActions;
        for (const QAction* top : window.menuBar()->actions()) {
            if (top->menu()) {
                menubarNames.append(top->menu()->objectName());
                collectActions(top->menu(), menubarActions);
            }
        }
        QCOMPARE(menubarNames,
                 (QStringList{"menuFile", "menuEntries", "menuGroups", "menuTools", "menuView", "menuHelp"}));

        QSet<const QAction*> moreActions;
        collectActions(moreMenu, moreActions);
        QVERIFY(!menubarActions.isEmpty());
        for (const QAction* action : menubarActions) {
            QVERIFY2(moreActions.contains(action), qPrintable(action->objectName() + " / " + action->text()));
        }

        // Arabic RTL mirroring and localized submenu labels.
        {
            const auto translators = installTestLanguage("ar");
            kpxcApp->applyTheme();
            auto& arWindow = createWindow();
            auto* arMore = arWindow.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(arMore);
            QCOMPARE(arMore->layoutDirection(), Qt::RightToLeft);
            auto* arNewItem = arWindow.findChild<QMenu*>("qaflMoreNewItemMenu");
            auto* arImport = arWindow.findChild<QMenu*>("qaflMoreImportMenu");
            auto* arOverflow = arWindow.findChild<QMenu*>("qaflMoreOverflowMenu");
            auto* arVault = arWindow.findChild<QMenu*>("qaflMoreVaultMenu");
            QVERIFY(arNewItem && arImport && arOverflow && arVault);
            QCOMPARE(arNewItem->title(), QStringLiteral("عنصر جديد"));
            QCOMPARE(arImport->title(), QStringLiteral("استيراد"));
            QCOMPARE(arOverflow->title(), QStringLiteral("أدوات متقدمة"));
            QCOMPARE(arVault->title(), QStringLiteral("الخزنة"));
        }

        // Classic theme has no Qafl More menu and keeps identical action shortcuts.
        QTest::qWait(20);
        const auto qaflShortcuts = collectShortcuts(&window);
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        QTest::qWait(20);
        QVERIFY(!classicWindow.findChild<QMenu*>("qaflMoreMenu"));
        for (const char* name : {"actionEntryNew",
                                 "actionDatabaseNew",
                                 "actionDatabaseOpen",
                                 "actionLockAllDatabases"}) {
            auto* classicAction = classicWindow.findChild<QAction*>(QLatin1String(name));
            QVERIFY2(classicAction, name);
            QCOMPARE(qaflShortcuts.value(QLatin1String(name)), classicAction->shortcut());
        }
    }

    void testShortcutParity()
    {
        auto& qaflWindow = createWindow();
        QTest::qWait(20);
        const auto qaflShortcuts = collectShortcuts(&qaflWindow);

        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        QTest::qWait(20);
        const auto classicShortcuts = collectShortcuts(&classicWindow);

        QVERIFY(!classicShortcuts.isEmpty());
        for (auto it = classicShortcuts.cbegin(); it != classicShortcuts.cend(); ++it) {
            QVERIFY2(qaflShortcuts.contains(it.key()), qPrintable(it.key()));
            if (it.key() == u"actionDatabaseClose"
#ifdef Q_OS_WIN
                || it.key() == u"actionSettings" || it.key() == u"actionQuit"
#endif
            ) {
                continue;
            }
            QCOMPARE(qaflShortcuts.value(it.key()), it.value());
        }
    }

    void testHiddenToolbarActionsStillTrigger()
    {
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 10);
        config()->set(Config::Security_NoConfirmMoveEntryToRecycleBin, false);

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);

        // Save a real temp vault so Save and Lock operate on a backed .kdbx file.
        Entry* selected = nullptr;
        auto db = makeDemoVault("FlowVault", selected);
        const QString vaultPath = m_configDir.filePath("flow-vault.kdbx");
        QVERIFY(db->saveAs(vaultPath));
        QVERIFY(!db->isModified());

        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* toolbar = window.findChild<QToolBar*>("toolBar");
        auto* newItemButton = window.findChild<QToolButton*>("qaflNewItem");
        auto* lockButton = window.findChild<QToolButton*>("qaflLock");
        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        auto* saveAction = window.findChild<QAction*>("actionDatabaseSave");
        auto* copyPassword = window.findChild<QAction*>("actionEntryCopyPassword");
        auto* editEntry = window.findChild<QAction*>("actionEntryEdit");
        auto* deleteEntry = window.findChild<QAction*>("actionEntryDelete");
        QVERIFY(toolbar && newItemButton && lockButton && moreMenu && saveAction && copyPassword && editEntry && deleteEntry);
        QVERIFY(!toolbar->actions().contains(saveAction));
        QVERIFY(!toolbar->actions().contains(copyPassword));
        QVERIFY(!toolbar->actions().contains(editEntry));
        QVERIFY(!toolbar->actions().contains(deleteEntry));

        // 1. Create an entry via the "+ New item" button (inline create card in Qafl Cards mode).
        const int beforeCount = db->rootGroup()->entries().size();
        newItemButton->click();
        auto* pickerSearch = newItemButton->findChild<QLineEdit*>("qaflNewItemSearch");
        QVERIFY(pickerSearch && pickerSearch->isVisible());
        QTest::keyClick(pickerSearch, Qt::Key_Return);
        QTRY_VERIFY(Qafl::Edit::isEditing(dbWidget));
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ViewMode);
        auto* editCard = dbWidget->findChild<QWidget*>("qaflEditCard");
        QVERIFY(editCard && editCard->isVisible());
        auto* titleEdit = editCard->findChild<QLineEdit*>("qaflEditTitle");
        auto* passwordEdit = editCard->findChild<QLineEdit*>("qaflEditPassword");
        auto* saveBtn = editCard->findChild<QPushButton*>("qaflEditSave");
        QVERIFY(titleEdit && passwordEdit && saveBtn);
        titleEdit->setText(QStringLiteral("Shell Created Item"));
        passwordEdit->setText(QStringLiteral("QaflShell#Secret99"));
        saveBtn->click();
        QTRY_VERIFY(!Qafl::Edit::isEditing(dbWidget));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ViewMode);
        QCOMPARE(db->rootGroup()->entries().size(), beforeCount + 1);

        Entry* created = nullptr;
        for (Entry* entry : db->rootGroup()->entries()) {
            if (entry->title() == QStringLiteral("Shell Created Item")) {
                created = entry;
                break;
            }
        }
        QVERIFY(created);

        // 2. Edit the entry via Ctrl+E (with Edit toolbar button hidden).
        dbWidget->entryView()->setCurrentEntry(created);
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(dbWidget->entryView(), Qt::Key_E, Qt::ControlModifier);
        QCoreApplication::processEvents();
        // Qafl edits existing items in place in the details card (Q2-EDIT), so the mode stays ViewMode.
        QTRY_VERIFY(Qafl::Edit::isEditing(dbWidget));
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ViewMode);
        auto* inlineTitle = dbWidget->findChild<QLineEdit*>("qaflEditTitle");
        auto* inlineSave = dbWidget->findChild<QPushButton*>("qaflEditSave");
        QVERIFY(inlineTitle && inlineSave);
        inlineTitle->setText(QStringLiteral("Shell Edited Item"));
        inlineSave->click();
        QCoreApplication::processEvents();
        QTRY_VERIFY(!Qafl::Edit::isEditing(dbWidget));
        QCOMPARE(created->title(), QStringLiteral("Shell Edited Item"));

        // 3. Copy the password via Ctrl+C with the toolbar button hidden; verify value + clear timer started.
        dbWidget->entryView()->setCurrentEntry(created);
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        clipboard()->clearCopiedText();
        QApplication::clipboard()->clear();
        QTest::keyClick(dbWidget->entryView(), Qt::Key_C, Qt::ControlModifier);
        QTRY_COMPARE(QApplication::clipboard()->text(), QStringLiteral("QaflShell#Secret99"));
        QVERIFY(clipboard()->secondsToClear() > 0);
        clipboard()->clearCopiedText();
        QApplication::clipboard()->clear();

        // 4. Delete the entry via the More menu (More > Entries > Delete).
        QMenu* overflowSubmenu = nullptr;
        for (QAction* act : moreMenu->actions()) {
            if (act->menu() && act->menu()->objectName() == QStringLiteral("qaflMoreOverflowMenu")) {
                overflowSubmenu = act->menu();
                break;
            }
        }
        QVERIFY(overflowSubmenu);
        QMenu* entriesSubmenu = nullptr;
        for (QAction* act : overflowSubmenu->actions()) {
            if (act->menu() && act->menu()->objectName() == QStringLiteral("menuEntries")) {
                entriesSubmenu = act->menu();
                break;
            }
        }
        QVERIFY(entriesSubmenu);
        QVERIFY(entriesSubmenu->actions().contains(deleteEntry));
        QVERIFY(deleteEntry->isEnabled());
        MessageBox::setNextAnswer(MessageBox::Move);
        deleteEntry->trigger();
        QCoreApplication::processEvents();
        QVERIFY(created->isRecycled());
        QCOMPARE(db->rootGroup()->entries().size(), beforeCount);

        // 5. Save via the More menu (More > Vault > Save) after changes.
        QMenu* vaultSubmenu = nullptr;
        for (QAction* act : overflowSubmenu->actions()) {
            if (act->menu() && act->menu()->objectName() == QStringLiteral("qaflMoreVaultMenu")) {
                vaultSubmenu = act->menu();
                break;
            }
        }
        QVERIFY(vaultSubmenu);
        QVERIFY(vaultSubmenu->actions().contains(saveAction));
        QVERIFY(db->isModified());
        QVERIFY(saveAction->isEnabled());
        saveAction->trigger();
        QTRY_VERIFY(!db->isModified());

        // 6. Lock via the Lock icon button.
        QVERIFY(lockButton->isEnabled());
        lockButton->click();
        QTRY_VERIFY(dbWidget->isLocked());
    }

    void testVaultSwitcherAndTabBar()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* entry1 = nullptr;
        Entry* entry2 = nullptr;
        auto db1 = makeDemoVault("Personal Vault", entry1);
        auto db2 = makeDemoVault("Work Vault", entry2);
        QVERIFY(db1->saveAs(m_configDir.filePath("personal-switcher.kdbx")));
        QVERIFY(db2->saveAs(m_configDir.filePath("work-switcher.kdbx")));
        addOpenVault(window, db1);
        addOpenVault(window, db2);
        window.show();
        QCoreApplication::processEvents();

        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        auto* tabBar = tabs->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
        auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* vaultMenu = window.findChild<QMenu*>("qaflVaultMenu");
        QVERIFY(tabs && tabBar && switcher && vaultMenu);
        QCOMPARE(tabs->count(), 2);
        QVERIFY(!tabBar->isVisible());
        QCOMPARE(switcher->text(), QString("Work Vault"));

        vaultMenu->popup(switcher->mapToGlobal(QPoint(0, switcher->height())));
        QCoreApplication::processEvents();
        const auto actions = vaultMenu->actions();
#ifdef KPXC_FEATURE_NETWORK
        QCOMPARE(actions.size(), 6);
#else
        QCOMPARE(actions.size(), 5);
#endif
        QVERIFY(window.findChild<QAction*>("actionLockAllDatabases")->isVisible());
        QVERIFY(actions.at(0)->isCheckable() && !actions.at(0)->isChecked());
        QVERIFY(actions.at(1)->isCheckable() && actions.at(1)->isChecked());
        QVERIFY(actions.at(2)->isSeparator());
        QVERIFY(actions.at(3)->text().startsWith(QStringLiteral("Open vault")));
#ifdef KPXC_FEATURE_NETWORK
        QCOMPARE(actions.at(4)->objectName(), QStringLiteral("qaflVaultMenuOpenFromCloud"));
        QVERIFY(actions.at(5)->text().startsWith(QStringLiteral("New vault")));
#else
        QVERIFY(actions.at(4)->text().startsWith(QStringLiteral("New vault")));
#endif

        actions.at(0)->trigger();
        vaultMenu->hide();
        QCoreApplication::processEvents();
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(switcher->text(), QString("Personal Vault"));

        // Ctrl+2 switches back to second vault.
        QTest::keyClick(&window, Qt::Key_2, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(switcher->text(), QString("Work Vault"));

        // Classic theme shows the tab bar when two vaults are open.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        addOpenVault(classicWindow, makeVault("First"));
        addOpenVault(classicWindow, makeVault("Second"));
        classicWindow.show();
        QCoreApplication::processEvents();
        auto* classicTabs = classicWindow.findChild<DatabaseTabWidget*>("tabWidget");
        auto* classicTabBar = classicTabs->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(classicTabBar && classicTabBar->isVisible());
    }

    void testMenubarDefaultHiddenAndAltAndSetting()
    {
        // Default in Qafl: menubar hidden.
        {
            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.resize(1100, 700);
            window.show();
            QCoreApplication::processEvents();

            auto* showMenubar = window.findChild<QAction*>("actionShowMenubar");
            QVERIFY(showMenubar);
            QCOMPARE(showMenubar->isChecked(), false);
            QCOMPARE(window.menuBar()->maximumHeight(), 0);

            // Pressing and releasing Alt shows the menu bar.
            // Note: QKeyEvent::modifiers() XORs Qt::AltModifier for Key_Alt, matching platform key events.
            window.activateWindow();
            QCoreApplication::processEvents();
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Alt, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Alt, Qt::AltModifier);
            QCoreApplication::sendEvent(&window, &press);
            QCoreApplication::sendEvent(&window, &release);
            QVERIFY(window.menuBar()->maximumHeight() > 0);
            QCoreApplication::processEvents();

            // Turning "Show menubar" on persists and wins on next launch.
            showMenubar->setChecked(true);
            QCoreApplication::processEvents();
            QVERIFY(window.menuBar()->maximumHeight() > 0);
        }

        // Next MainWindow respects the user's "Show menubar" = on choice.
        {
            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.show();
            QCoreApplication::processEvents();
            auto* showMenubar = window.findChild<QAction*>("actionShowMenubar");
            QVERIFY(showMenubar && showMenubar->isChecked());
            QVERIFY(window.menuBar()->maximumHeight() > 0);
        }
    }

    void testSidebarNavigationAndRecycleBin()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* home = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* all = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* favorites = dbWidget->findChild<QToolButton*>("qaflFavorites");
        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* foldersHeader = dbWidget->findChild<QLabel*>("qaflFoldersHeader");
        auto* recycle = dbWidget->findChild<QToolButton*>("qaflRecycleBin");
        auto* tagsHeader = dbWidget->findChild<QAbstractButton*>("qaflTagsHeader");
        auto* tagView = dbWidget->findChild<TagView*>("tagView");
        QVERIFY(home && all && favorites && safety && foldersHeader && recycle && tagsHeader && tagView);

        QCOMPARE(home->height(), 34);
        QCOMPARE(all->height(), 34);
        QCOMPARE(favorites->height(), 34);
        QCOMPARE(safety->height(), 34);
        QCOMPARE(recycle->height(), 34);
        QVERIFY(recycle->isVisible());
        QCOMPARE(tagsHeader->text(), QStringLiteral("Tags"));
        QCOMPARE(tagsHeader->accessibleName(), QStringLiteral("Tags"));

        // Recycle Bin row is hidden in the Folders tree view while still present in the model.
        auto* groupModel = qobject_cast<GroupModel*>(dbWidget->groupView()->model());
        QVERIFY(groupModel);
        auto* bin = db->metadata()->recycleBin();
        QVERIFY(bin);
        const QModelIndex binIndex = groupModel->index(bin);
        QVERIFY(binIndex.isValid());
        QVERIFY(dbWidget->groupView()->isRowHidden(binIndex.row(), binIndex.parent()));
        QVERIFY(dbWidget->groupView()->visualRect(binIndex).isEmpty());

        // Add a recycled entry and a saved search to verify both behaviors.
        auto* trashed = addEntry(bin, QStringLiteral("Old Account"), QStringLiteral("old.user"));
        QVERIFY(trashed);
        db->metadata()->addSavedSearch(QStringLiteral("Custom Search"), QStringLiteral("title:Cedar"));
        dbWidget->findChild<QToolButton*>("qaflRailTabTags")->click();
        QTRY_VERIFY(tagView->isVisible());

        const auto visibleRows = [](TagView* view) {
            QStringList result;
            for (int row = 0; row < view->model()->rowCount(); ++row) {
                if (!view->isRowHidden(row)) {
                    result.append(view->model()->index(row, 0).data().toString());
                }
            }
            return result;
        };
        auto* savedSearches = dbWidget->findChild<TagView*>("qaflSavedSearches");
        auto* classicSearches = dbWidget->findChild<TagView*>("qaflClassicSearches");
        QVERIFY(savedSearches && classicSearches);
        QCOMPARE(visibleRows(tagView), QStringList{"Health"});
        QCOMPARE(visibleRows(savedSearches), QStringList{"Custom Search"});
        QVERIFY(classicSearches->isHidden());
        QVERIFY(visibleRows(classicSearches).isEmpty());

        Qafl::Settings::setClassicSidebarSearches(true);
        QTRY_VERIFY(classicSearches->isVisible());
        QCOMPARE(visibleRows(classicSearches), (QStringList{"Clear search", "Expired", "Weak password", "Has 2FA code"}));
        Qafl::Settings::setClassicSidebarSearches(false);
        QTRY_VERIFY(classicSearches->isHidden());

        // Tags and saved searches sit above the pinned footer.
        const auto yOf = [&](QWidget* w) { return w->mapTo(&window, QPoint(0, 0)).y(); };
        QVERIFY(yOf(tagsHeader) < yOf(recycle));
        QVERIFY(yOf(savedSearches) < yOf(recycle));

        dbWidget->findChild<QToolButton*>("qaflRailTabFolders")->click();
        QTRY_VERIFY(dbWidget->groupView()->isVisible());
        QVERIFY(yOf(home) < yOf(all));
        QVERIFY(yOf(all) < yOf(favorites));
        QVERIFY(yOf(favorites) < yOf(safety));
        QVERIFY(yOf(safety) < yOf(foldersHeader));
        QVERIFY(yOf(foldersHeader) < yOf(dbWidget->groupView()));
        QVERIFY(yOf(dbWidget->groupView()) < yOf(recycle));

        // All items.
        all->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->getCurrentSearch(), QString("*"));
        QVERIFY(all->isChecked());
        QVERIFY(!favorites->isChecked());

        // Favorites.
        favorites->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->getCurrentSearch(), QString("tag:\"Favorite\""));
        QVERIFY(favorites->isChecked());
        QVERIFY(!all->isChecked());

        // Safety check opens in-shell Safety Check while keeping the sidebar visible.
        safety->click();
        QCoreApplication::processEvents();
        auto* watchtower = dbWidget->findChild<QWidget*>("qaflWatchtower");
        QVERIFY(watchtower && watchtower->isVisible());
        QVERIFY(all->isVisible());
        all->click();
        QCoreApplication::processEvents();

        // Recycle bin selects the recycle bin group and displays its items.
        recycle->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentGroup(), bin);
        QVERIFY(recycle->isChecked());
        QVERIFY(dbWidget->entryView()->indexFromEntry(trashed).isValid());

        // Vault without a recycle bin hides the Recycle bin row.
        auto noBinDb = makeVault("Minimal", false);
        auto* noBinWidget = addOpenVault(window, noBinDb);
        QCoreApplication::processEvents();
        auto* noBinRecycle = noBinWidget->findChild<QToolButton*>("qaflRecycleBin");
        QVERIFY(noBinRecycle);
        QVERIFY(noBinRecycle->isHidden());

        // Classic theme shows Recycle Bin in the folder tree and all upstream rows in Searches and Tags.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto* restoredSplitter = qobject_cast<QSplitter*>(tagView->parentWidget()->parentWidget());
        QVERIFY(restoredSplitter);
        QCOMPARE(restoredSplitter->widget(1), tagView->parentWidget());
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        Entry* classicSelected = nullptr;
        auto classicDb = makeDemoVault("ClassicVault", classicSelected);
        auto* classicDbWidget = addOpenVault(classicWindow, classicDb);
        classicWindow.show();
        QCoreApplication::processEvents();

        auto* classicGroupModel = qobject_cast<GroupModel*>(classicDbWidget->groupView()->model());
        QVERIFY(classicGroupModel);
        const QModelIndex classicBinIndex = classicGroupModel->index(classicDb->metadata()->recycleBin());
        QVERIFY(classicBinIndex.isValid());
        QVERIFY(!classicDbWidget->groupView()->isRowHidden(classicBinIndex.row(), classicBinIndex.parent()));
        QVERIFY(!classicDbWidget->groupView()->visualRect(classicBinIndex).isEmpty());

        auto* classicTagView = classicDbWidget->findChild<TagView*>("tagView");
        QVERIFY(classicTagView);
        bool sawClassicAllEntries = false;
        for (int row = 0; row < classicTagView->model()->rowCount(); ++row) {
            QVERIFY(!classicTagView->isRowHidden(row));
            if (classicTagView->model()->index(row, 0).data(Qt::DisplayRole).toString()
                == QStringLiteral("All Entries")) {
                sawClassicAllEntries = true;
            }
        }
        QVERIFY(sawClassicAllEntries);
        QVERIFY(!classicDbWidget->findChild<QAbstractButton*>("qaflTagsHeader"));
    }

    void testKeyboardTabOrderAndAccessibility()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db1 = makeDemoVault("Personal", selected);
        auto db2 = makeVault("Second", true);
        auto* dbWidget = addOpenVault(window, db1);
        window.show();
        QCoreApplication::processEvents();

        // Every toolbar button has accessible name & tooltip; shortcutted buttons include their shortcut.
        for (const auto* name : {"qaflVaultSwitcher", "qaflNewItem", "qaflLock", "qaflLockCountdown", "qaflMore"}) {
            auto* button = window.findChild<QToolButton*>(QLatin1String(name));
            QVERIFY2(button, name);
            QVERIFY2(!button->accessibleName().isEmpty(), name);
            QVERIFY2(!button->toolTip().isEmpty(), name);
        }
        auto* lock = window.findChild<QToolButton*>("qaflLock");
        auto* lockAction = window.findChild<QAction*>("actionLockDatabase");
        QVERIFY(lock->toolTip().contains(lockAction->shortcut().toString(QKeySequence::NativeText)));

        auto verifyCycle = [&] {
            auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
            auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
            auto* add = window.findChild<QToolButton*>("qaflNewItem");
            auto* more = window.findChild<QToolButton*>("qaflMore");
            auto* home = dbWidget->findChild<QToolButton*>("qaflHome");
            auto* all = dbWidget->findChild<QToolButton*>("qaflAllItems");
            auto* entryView = dbWidget->entryView();
            auto* preview = dbWidget->findChild<QWidget*>("previewWidget");
            QVERIFY(searchEdit && switcher && add && more && home && all && entryView && preview);

            auto* countdown = window.findChild<QToolButton*>("qaflLockCountdown");
            QVERIFY(countdown);
            QTest::keyClick(&window, Qt::Key_F6);
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(home));
            QList<QWidget*> firstStops{switcher, searchEdit, add};
            for (const auto* name : {"qaflThemeLight", "qaflThemeDark", "qaflThemeAuto", "qaflThemeCycle"}) {
                if (auto* themeBtn = window.findChild<QWidget*>(QLatin1String(name));
                    themeBtn && themeBtn->isVisible()) {
                    firstStops.append(themeBtn);
                }
            }
            firstStops.append(lock);
            if (countdown->isVisible()) {
                firstStops.append(countdown);
            }
            firstStops.append(QList<QWidget*>{more, home, all});
            switcher->setFocus();
            QTRY_VERIFY(switcher->hasFocus());
            for (qsizetype i = 1; i < firstStops.size(); ++i) {
                QTest::keyClick(firstStops[i - 1], Qt::Key_Tab);
                QCOMPARE(QApplication::focusWidget(), firstStops[i]);
                QTest::keyClick(firstStops[i], Qt::Key_Tab, Qt::ShiftModifier);
                QCOMPARE(QApplication::focusWidget(), firstStops[i - 1]);
                QTest::keyClick(firstStops[i - 1], Qt::Key_Tab);
                QCOMPARE(QApplication::focusWidget(), firstStops[i]);
            }

            bool sawList = false;
            bool sawDetails = false;
            bool wrappedToToolbar = false;
            for (int step = 0; step < 40; ++step) {
                QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
                QCoreApplication::processEvents();
                QWidget* focused = QApplication::focusWidget();
                if (focused == entryView) {
                    sawList = true;
                } else if (focused == preview || preview->isAncestorOf(focused)) {
                    QVERIFY(sawList);
                    sawDetails = true;
                } else if (focused == switcher && sawDetails) {
                    wrappedToToolbar = true;
                    break;
                }
            }
            QVERIFY(sawList);
            QVERIFY(sawDetails);
            QVERIFY(wrappedToToolbar);
        };

        dbWidget->entryView()->clearSelection();
        dbWidget->entryView()->setCurrentEntry(selected);
        QCoreApplication::processEvents();
        verifyCycle();

        // Add second vault, switch back to first, and verify Tab cycle still skips hidden tab bar cleanly.
        addOpenVault(window, db2);
        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        tabs->setCurrentWidget(dbWidget);
        QCoreApplication::processEvents();
        verifyCycle();
    }

    void testRtlMirroringAndArabic()
    {
        const auto translators = installTestLanguage("ar");
        kpxcApp->applyTheme();
        QCOMPARE(QApplication::layoutDirection(), Qt::RightToLeft);

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault(QStringLiteral("الخزنة الشخصية"), selected, true);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* add = window.findChild<QToolButton*>("qaflNewItem");
        auto* more = window.findChild<QToolButton*>("qaflMore");
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        auto* searchHint = searchEdit ? searchEdit->findChild<QWidget*>("qaflSearchHint") : nullptr;
        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* tagsHeader = dbWidget->findChild<QAbstractButton*>("qaflTagsHeader");
        auto* settings = dbWidget->findChild<QToolButton*>("qaflRailSettings");
        auto* foldersTab = dbWidget->findChild<QToolButton*>("qaflRailTabFolders");
        auto* typesTab = dbWidget->findChild<QToolButton*>("qaflRailTabTypes");
        auto* tagsTab = dbWidget->findChild<QToolButton*>("qaflRailTabTags");
        QVERIFY(switcher && add && more && searchEdit && searchHint && safety && tagsHeader
                && settings && foldersTab && typesTab && tagsTab);

        QCOMPARE(add->text(), QStringLiteral("عنصر جديد"));
        QVERIFY(!add->icon().isNull());
        QCOMPARE(add->iconSize(), QSize(14, 14));
        QCOMPARE(searchEdit->placeholderText(), QStringLiteral("ابحث في الخزنة الشخصية"));
        QCOMPARE(safety->text(), QStringLiteral("فحص الأمان"));
        QCOMPARE(tagsHeader->text(), QStringLiteral("الوسوم"));
        QCOMPARE(settings->text(), QStringLiteral("الإعدادات"));
        QCOMPARE(foldersTab->text(), QStringLiteral("المجلدات"));
        QCOMPARE(typesTab->text(), QStringLiteral("الأنواع"));
        QCOMPARE(tagsTab->text(), QStringLiteral("الوسوم"));
        QVERIFY(foldersTab->isChecked());
        QCOMPARE(searchHint->layoutDirection(), Qt::LeftToRight);
        QVERIFY(searchHint->isVisible());
        QVERIFY(searchHint->x() < searchEdit->width() / 2);

        const int switcherX = switcher->mapTo(&window, QPoint(0, 0)).x();
        const int moreX = more->mapTo(&window, QPoint(0, 0)).x();
        QVERIFY2(switcherX > moreX, qPrintable(QStringLiteral("switcherX=%1 moreX=%2").arg(switcherX).arg(moreX)));
    }

    void testFillHonorsAutoTypeConfirmation()
    {
        const auto askBeforeTest = config()->get(Config::Security_AutoTypeAsk);
        const auto skipBeforeTest = config()->get(Config::Security_AutoTypeSkipMainWindowConfirmation);
        const auto delayBeforeTest = config()->get(Config::AutoTypeStartDelay);
        const auto restore = qScopeGuard([&] {
            config()->set(Config::Security_AutoTypeAsk, askBeforeTest);
            config()->set(Config::Security_AutoTypeSkipMainWindowConfirmation, skipBeforeTest);
            config()->set(Config::AutoTypeStartDelay, delayBeforeTest);
            MessageBox::setNextAnswer(MessageBox::NoButton);
        });
        config()->set(Config::Security_AutoTypeSkipMainWindowConfirmation, false);
        config()->set(Config::AutoTypeStartDelay, 100);

        auto* platform = dynamic_cast<AutoTypePlatformTest*>(autoType()->platform());
        QVERIFY(platform);
        platform->clearActions();

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* entry = nullptr;
        const auto db = makeDemoVault("Confirmation", entry);
        entry->setDefaultAutoTypeSequence(QStringLiteral("fixture"));
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        auto* preview = dbWidget->findChild<QWidget*>("previewWidget");
        QVERIFY(preview);
        preview->show();
        dbWidget->entryView()->setCurrentEntry(entry);
        auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
        QVERIFY(fill);
        QTRY_VERIFY(fill->isVisible() && fill->isEnabled());

        // If the Fill confirmation consumed the injected answer, this probe opens a real dialog.
        // Dismiss it inside the nested event loop so the test can distinguish the two cases.
        const auto probeAnswer = [&] {
            QTimer dismiss;
            dismiss.setSingleShot(true);
            bool shown = false;
            connect(&dismiss, &QTimer::timeout, &window, [&] {
                if (auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    shown = true;
                    prompt->reject();
                }
            });
            dismiss.start(0);
            const auto answer = MessageBox::question(&window, "Test probe", "Was the test answer consumed?");
            return std::make_pair(shown, answer);
        };

        config()->set(Config::Security_AutoTypeAsk, true);
        MessageBox::setNextAnswer(MessageBox::No);
        fill->click();
        QCOMPARE(platform->actionCount(), 0);
        QVERIFY(probeAnswer().first);

        config()->set(Config::Security_AutoTypeAsk, false);
        MessageBox::setNextAnswer(MessageBox::No);
        fill->click();
        QVERIFY(platform->actionCount() > 0);
        const auto unusedAnswer = probeAnswer();
        QVERIFY(!unusedAnswer.first);
        QCOMPARE(unusedAnswer.second, MessageBox::No);
    }

    void testFillButtonInDetailsHeader()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        auto* noAutoType = addEntry(db->rootGroup(),
                                    QStringLiteral("Manual Login"),
                                    QStringLiteral("manual@example.com"),
                                    QStringLiteral("Manual#Pass77!"));
        noAutoType->setAutoTypeEnabled(false);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        if (auto* preview = dbWidget->findChild<QWidget*>("previewWidget")) {
            preview->show();
        }
        dbWidget->entryView()->clearSelection();
        dbWidget->entryView()->setCurrentEntry(selected);
        QCoreApplication::processEvents();

        auto* autoTypeAction = window.findChild<QAction*>("actionEntryAutoType");
        auto* editAction = window.findChild<QAction*>("actionEntryEdit");
        auto* fillButton = dbWidget->findChild<QPushButton*>("qaflFillButton");
        auto* editButton = dbWidget->findChild<QPushButton*>("qaflEditButton");
        auto* favoriteButton = dbWidget->findChild<QToolButton*>("qaflFavoriteButton");
        auto* moreButton = dbWidget->findChild<QToolButton*>("qaflItemMoreButton");
        auto* breadcrumb = dbWidget->findChild<QLabel*>("qaflEntryGroupPath");
        auto* newItemButton = window.findChild<QToolButton*>("qaflNewItem");
        QVERIFY(autoTypeAction && editAction && fillButton && editButton && favoriteButton && moreButton && breadcrumb
                && newItemButton);

        // The breadcrumb sits above the action bar, with Fill leading and the star trailing.
        QVERIFY(autoTypeAction->isEnabled());
        QVERIFY(fillButton->isVisible());
        QVERIFY(fillButton->isEnabled());
        QCOMPARE(fillButton->height(), 32);
        QCOMPARE(fillButton->iconSize(), QSize(15, 15));
        QVERIFY(!fillButton->icon().isNull());
        QCOMPARE(fillButton->text(), QStringLiteral("Fill"));
        QCOMPARE(fillButton->accessibleName(), QStringLiteral("Fill"));
        QCOMPARE(fillButton->toolTip(), QStringLiteral("Fill into the previous window (Ctrl+Shift+V)"));
        QVERIFY(fillButton->property("qaflPrimaryButton").toBool());
        QVERIFY(!fillButton->property("qaflSecondaryButton").toBool());

        QVERIFY(editAction->isEnabled());
        QVERIFY(editButton->isVisible());
        QVERIFY(editButton->isEnabled());
        QCOMPARE(editButton->height(), 32);
        QCOMPARE(editButton->iconSize(), QSize(15, 15));
        QVERIFY(!editButton->icon().isNull());
        QCOMPARE(editButton->text(), QStringLiteral("Edit"));
        QCOMPARE(editButton->accessibleName(), QStringLiteral("Edit"));
        QVERIFY(!editButton->property("qaflPrimaryButton").toBool());
        QVERIFY(editButton->property("qaflSecondaryButton").toBool());

        QTRY_VERIFY(breadcrumb->isVisible() && breadcrumb->width() > 0);
        const int crumbY = breadcrumb->mapTo(&window, QPoint(0, 0)).y();
        const int fillY = fillButton->mapTo(&window, QPoint(0, 0)).y();
        const int starX = favoriteButton->mapTo(&window, QPoint(0, 0)).x();
        const int fillX = fillButton->mapTo(&window, QPoint(0, 0)).x();
        const int editX = editButton->mapTo(&window, QPoint(0, 0)).x();
        const int moreX = moreButton->mapTo(&window, QPoint(0, 0)).x();
        QVERIFY(crumbY < fillY);
        QVERIFY(fillX < editX);
        QVERIFY(editX < starX);
        QVERIFY(starX < moreX);

        // Fill and New item are primary accent buttons. Edit uses the secondary style.
        QVERIFY(newItemButton->property("qaflPrimaryButton").toBool());
        QVERIFY(!newItemButton->property("qaflSoftButton").toBool());
        const QImage fillImg = fillButton->grab().toImage();
        const QImage editImg = editButton->grab().toImage();
        const QImage newItemImg = newItemButton->grab().toImage();
        const auto tokens = Qafl::current();
        QCOMPARE(fillImg.pixelColor(4, fillImg.height() / 2), QColor(tokens.accent));
        QVERIFY(editImg.pixelColor(4, editImg.height() / 2) != QColor(tokens.accent));
        QCOMPARE(newItemImg.pixelColor(4, newItemImg.height() / 2), QColor(tokens.accent));

        // Disconnect real Auto-Type execution and spy on actionEntryAutoType::triggered.
        QObject::disconnect(autoTypeAction, &QAction::triggered, nullptr, nullptr);
        QSignalSpy triggered(autoTypeAction, &QAction::triggered);

        fillButton->click();
        QCOMPARE(triggered.size(), 1);

        // The existing tab order runs from the item list through Favorite to Fill.
        auto* favorite = dbWidget->findChild<QToolButton*>("qaflFavoriteButton");
        QVERIFY(favorite && favorite->isVisible());
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        QVERIFY(dbWidget->entryView()->hasFocus());
        QTest::keyClick(dbWidget->entryView(), Qt::Key_Tab);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), favorite);
        QTest::keyClick(favorite, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), fillButton);

        QTest::keyClick(fillButton, Qt::Key_Return);
        QCOMPARE(triggered.size(), 2);
        QTest::keyClick(fillButton, Qt::Key_Space);
        QCOMPARE(triggered.size(), 3);

        // Fill mirrors actionEntryAutoType enabled state. Edit stays secondary.
        dbWidget->entryView()->setCurrentEntry(noAutoType);
        QCoreApplication::processEvents();
        QVERIFY(!autoTypeAction->isEnabled());
        QVERIFY(!fillButton->isVisible());
        QVERIFY(!editButton->property("qaflPrimaryButton").toBool());
        QVERIFY(editButton->property("qaflSecondaryButton").toBool());

        dbWidget->entryView()->clearSelection();
        dbWidget->entryView()->setCurrentEntry(selected);
        QCoreApplication::processEvents();
        QVERIFY(autoTypeAction->isEnabled());
        QVERIFY(fillButton->isVisible());
        QVERIFY(!editButton->property("qaflPrimaryButton").toBool());
        QVERIFY(editButton->property("qaflSecondaryButton").toBool());

        autoTypeAction->setEnabled(false);
        QVERIFY(!fillButton->isVisible());
        autoTypeAction->setEnabled(true);
        QVERIFY(fillButton->isVisible());

        // Arabic localization.
        {
            const auto translators = installTestLanguage("ar");
            QCoreApplication::processEvents();
            QCOMPARE(fillButton->text(), QStringLiteral("املأ"));
            QCOMPARE(fillButton->accessibleName(), QStringLiteral("املأ"));
            QCOMPARE(fillButton->toolTip(), QStringLiteral("املأ في النافذة السابقة (Ctrl+Shift+V)"));
            QCOMPARE(editButton->text(), QStringLiteral("تعديل"));
            QCOMPARE(editButton->accessibleName(), QStringLiteral("تعديل"));
        }

        // Classic theme has no Fill or Edit button.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        Entry* classicSelected = nullptr;
        auto classicDb = makeDemoVault("ClassicVault", classicSelected);
        auto* classicDbWidget = addOpenVault(classicWindow, classicDb);
        classicWindow.show();
        classicDbWidget->entryView()->setCurrentEntry(classicSelected);
        QCoreApplication::processEvents();
        QVERIFY(!classicDbWidget->findChild<QWidget*>("qaflFillButton"));
        QVERIFY(!classicDbWidget->findChild<QWidget*>("qaflEditButton"));
        QVERIFY(!classicDbWidget->findChild<QWidget*>("qaflItemMoreButton"));
    }

    void testLockCountdown()
    {
        // Unit-check formatting for English and Arabic plural forms.
        QCOMPARE(Qafl::Shell::formatLockCountdown(240000), QStringLiteral("Locks in 4 min"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(239000), QStringLiteral("Locks in 4 min"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(60000), QStringLiteral("Locks in 1 min"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(59999), QStringLiteral("Locks in under a minute"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(15000), QStringLiteral("Locks in under a minute"));
        {
            const auto translators = installTestLanguage("ar");
            QCOMPARE(Qafl::Shell::formatLockCountdown(45000), QStringLiteral("يُقفل خلال أقل من دقيقة"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(60000), QStringLiteral("يُقفل خلال دقيقة واحدة"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(120000), QStringLiteral("يُقفل خلال دقيقتين"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(240000), QStringLiteral("يُقفل خلال 4 دقائق"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(900000), QStringLiteral("يُقفل خلال 15 دقيقة"));
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "%1m").arg(15), QStringLiteral("15 د"));
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "< 1m"), QStringLiteral("< 1 د"));
        }

        // The pill reads the real idle timer and invokes the existing lock action.
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 240);

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        db->markAsClean();
        auto* vault = addOpenVault(window, db);
        window.show();

        auto* countdown = window.findChild<QToolButton*>("qaflLockCountdown");
        QVERIFY(countdown);
        QTRY_VERIFY(countdown->isVisible());
        QCOMPARE(countdown->text(), QStringLiteral("4m"));
        QCOMPARE(countdown->toolTip(), QStringLiteral("Locks in 4 min"));
        QCOMPARE(countdown->accessibleName(), countdown->toolTip());

        auto* inactivity = window.findChild<InactivityTimer*>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(inactivity);
        QTimer* inactivityTimer = nullptr;
        for (auto* timer : inactivity->findChildren<QTimer*>(QString(), Qt::FindDirectChildrenOnly)) {
            if (!timer->isSingleShot()) {
                inactivityTimer = timer;
                break;
            }
        }
        QVERIFY(inactivityTimer);
        QVERIFY(inactivityTimer->isActive());
        QCOMPARE(inactivityTimer->interval(), 240000);
        inactivityTimer->start(30000);
        QTRY_COMPARE(countdown->text(), QStringLiteral("< 1m"));
        QCOMPARE(countdown->toolTip(), QStringLiteral("Locks in under a minute"));
        QCOMPARE(countdown->accessibleName(), countdown->toolTip());
        config()->set(Config::Security_LockDatabaseIdle, false);
        QTRY_VERIFY(countdown->isHidden());
        config()->set(Config::Security_LockDatabaseIdle, true);
        QTRY_VERIFY(countdown->isVisible());
        countdown->click();
        QTRY_VERIFY(vault->isLocked());
        QTRY_VERIFY(countdown->isHidden());
        QCOMPARE(window.findChild<QLabel*>("statusBarLabel")->text(), QStringLiteral("Vault locked"));
    }

    void testNewItemPickerPlacement_data()
    {
        QTest::addColumn<QString>("language");
        QTest::newRow("LTR") << QStringLiteral("en");
        QTest::newRow("RTL") << QStringLiteral("ar");
    }

    void testNewItemPickerPlacement()
    {
        QFETCH(QString, language);
        const auto translators = installTestLanguage(language);
        const bool rtl = language == QStringLiteral("ar");
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        auto db = makeVault("New items");
        auto* database = addOpenVault(window, db);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());

        auto* button = window.findChild<QToolButton*>("qaflNewItem");
        auto* picker = button->findChild<QWidget*>("qaflNewItemPicker");
        auto* search = picker->findChild<QLineEdit*>("qaflNewItemSearch");
        auto* card = picker->findChild<QWidget*>("qaflNewItemCard");
        auto* login = picker->findChild<QAbstractButton*>("login");
        auto* note = picker->findChild<QAbstractButton*>("secure-note");
        QVERIFY(button && picker && search && card && login && note);
        QTest::mouseClick(button, Qt::LeftButton);
        QTRY_VERIFY(search->hasFocus());
        QVERIFY(picker->isVisible());
        QCOMPARE(card->width(), 420);
        QCOMPARE(card->layoutDirection(), rtl ? Qt::RightToLeft : Qt::LeftToRight);
        const int cardEdge = rtl ? 0 : card->width();
        const int buttonEdge = rtl ? 0 : button->width();
        QCOMPARE(card->mapToGlobal(QPoint(cardEdge, 0)),
                 button->mapToGlobal(QPoint(buttonEdge, button->height() + 4)));
        QCOMPARE(login->geometry().left() > note->geometry().left(), rtl);

        QTest::keyClick(search, Qt::Key_Escape);
        QTRY_VERIFY(button->hasFocus());
        QVERIFY(!picker->isVisible());

        auto collectFieldNames = [](QWidget* editCard) {
            QStringList names;
            for (auto* label : editCard->findChildren<QLabel*>()) {
                if (label->property("qaflEditFieldLabel").toBool()) {
                    names.append(label->text());
                }
            }
            for (auto* nameField : editCard->findChildren<QLineEdit*>("qaflEditAttributeName")) {
                names.append(nameField->text());
            }
            return names;
        };

        auto verifyInlineTypeAndCancel = [&](const QString& expectedTypeAttr, const QString& expectedField) {
            QTRY_VERIFY(database->isEntryEditActive());
            auto* editCard = database->findChild<QWidget*>("qaflEditCard");
            QVERIFY(editCard && editCard->isVisible());
            if (!expectedField.isEmpty()) {
                const QStringList attrNames = collectFieldNames(editCard);
                const QString localizedField =
                    QCoreApplication::translate("Qafl::Edit::Card", expectedField.toUtf8().constData());
                QVERIFY2(attrNames.contains(localizedField) || attrNames.contains(expectedField),
                         qPrintable(expectedTypeAttr + ": " + localizedField));
            }
            auto* cancelBtn = editCard->findChild<QPushButton*>("qaflEditCancel");
            QVERIFY(cancelBtn);
            cancelBtn->click();
            QTRY_VERIFY(!database->isEntryEditActive());
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        };

        button->click();
        QTest::keyClick(search, rtl ? Qt::Key_Left : Qt::Key_Right);
        QTest::keyClick(search, Qt::Key_Return);
        verifyInlineTypeAndCancel(QStringLiteral("secure-note"), {});

        button->click();
        QTest::keyClick(search, Qt::Key_Down);
        QTest::keyClick(search, Qt::Key_Return);
        verifyInlineTypeAndCancel(QStringLiteral("identity"), QStringLiteral("First name"));

        if (rtl) {
            button->click();
            search->setText(QStringLiteral("بطاقة"));
            QVERIFY(!login->isVisible());
            QCOMPARE(picker->findChild<QAbstractButton*>("card")->text(), QStringLiteral("بطاقة"));
            QTest::keyClick(search, Qt::Key_Return);
            verifyInlineTypeAndCancel(QStringLiteral("card"), QStringLiteral("Card number"));

            button->click();
            search->setText(QStringLiteral("https://x.y"));
            auto* website = picker->findChild<QAbstractButton*>("qaflNewItemWebsite");
            QVERIFY(website->isVisible());
            QCOMPARE(website->text(), QStringLiteral("تسجيل دخول إلى \u2066x.y\u2069"));
            QCOMPARE(search->layoutDirection(), Qt::LeftToRight);
            QTest::keyClick(search, Qt::Key_Escape);
        }
    }

    void testNewItemTemplates()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        auto db = makeVault("New items");
        db->metadata()->setDefaultUserName("default-user");
        auto* database = addOpenVault(window, db);
        window.resize(1200, 760);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());

        auto* button = window.findChild<QToolButton*>("qaflNewItem");
        auto* picker = button->findChild<QWidget*>("qaflNewItemPicker");
        auto* search = picker->findChild<QLineEdit*>("qaflNewItemSearch");
        auto* more = picker->findChild<QAbstractButton*>("qaflNewItemMore");
        // The full upstream editor is built lazily on first use, so it may not exist yet.
        const auto legacyEditorWidget = [database] { return database->findChild<EditEntryWidget*>("editEntryWidget"); };
        QVERIFY(button && picker && search && more);
        const auto count = db->rootGroup()->entries().size();

        auto cancelInlineCreate = [&] {
            auto* cancel = database->findChild<QPushButton*>("qaflEditCancel");
            QVERIFY(cancel);
            cancel->click();
            QTRY_VERIFY(!database->isEntryEditActive());
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        };

        struct TypeCase
        {
            const char* id;
            bool additional;
            QStringList fields;
            QStringList protectedFields;
        };
        const TypeCase types[] = {
            {"login", false, {}, {}},
            {"secure-note", false, {}, {}},
            {"card", false, {"Cardholder name", "Expiry date"}, {"Card number", "Security code", "PIN"}},
            {"identity", false, {"First name", "Last name", "Email", "Phone", "Address", "Date of birth"}, {}},
            {"api-key", false, {"Key ID"}, {}},
            {"wifi", false, {"Network name", "Security type"}, {}},
            {"bank-account", true, {"Account holder", "IBAN", "SWIFT/BIC"}, {"Account number", "PIN"}},
            {"passport", true, {"Full name", "Country", "Issue date", "Expiry date"}, {"Passport number"}},
            {"server", true, {"Hostname", "Port"}, {}},
            {"software-licence", true, {"Licensed to", "Version"}, {"Licence key"}},
        };
        for (const auto& type : types) {
            button->click();
            auto* choice = picker->findChild<QAbstractButton*>(QString::fromLatin1(type.id));
            QVERIFY2(choice, type.id);
            if (type.additional) {
                QVERIFY(!choice->isVisible());
                QTest::mouseClick(more, Qt::LeftButton);
            }
            QVERIFY2(choice->isVisible(), type.id);
            QTest::mouseClick(choice, Qt::LeftButton);
            QTRY_VERIFY(database->isEntryEditActive());
            QVERIFY(!picker->isVisible());
            auto* card = database->findChild<QWidget*>("qaflEditCard");
            QVERIFY2(card && card->isVisible(), type.id);
            QVERIFY(!legacyEditorWidget() || !legacyEditorWidget()->isVisible());

            if (QByteArray(type.id) == "login") {
                QCOMPARE(card->findChild<QLineEdit*>("qaflEditUsername")->text(), QStringLiteral("default-user"));
            } else if (QByteArray(type.id) == "card") {
                QVERIFY(!card->findChild<QLineEdit*>("qaflEditUsername")->isVisible());
                QVERIFY(!card->findChild<QLineEdit*>("qaflEditWebsite")->isVisible());
                QVERIFY(!card->findChild<QWidget*>("attributesView"));
            } else if (QByteArray(type.id) == "wifi") {
                auto* securityCombo = card->findChild<QComboBox*>("qaflEditWifiSecurity");
                QVERIFY(securityCombo && securityCombo->isVisible());
                QVERIFY(securityCombo->count() >= 3);
            }
            QStringList attrNames;
            for (auto* label : card->findChildren<QLabel*>()) {
                if (label->property("qaflEditFieldLabel").toBool()) {
                    attrNames.append(label->text());
                }
            }
            for (auto* nameField : card->findChildren<QLineEdit*>("qaflEditAttributeName")) {
                attrNames.append(nameField->text());
            }
            for (const auto& field : type.fields + type.protectedFields) {
                QVERIFY2(attrNames.contains(field), qPrintable(QStringLiteral("%1: %2").arg(type.id, field)));
            }
            cancelInlineCreate();
            QCOMPARE(db->rootGroup()->entries().size(), count);
        }

        // Inline Card create commits on Save without exposing raw Extra fields.
        button->click();
        QTest::mouseClick(picker->findChild<QAbstractButton*>("card"), Qt::LeftButton);
        QTRY_VERIFY(database->isEntryEditActive());
        auto* cardEditor = database->findChild<QWidget*>("qaflEditCard");
        QVERIFY(cardEditor);
        cardEditor->findChild<QLineEdit*>("qaflEditTitle")->setText(QStringLiteral("Corporate Visa"));
        cardEditor->findChild<QPushButton*>("qaflEditSave")->click();
        QTRY_VERIFY(!database->isEntryEditActive());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(db->rootGroup()->entries().size(), count + 1);
        Entry* createdCard = db->rootGroup()->entries().last();
        QCOMPARE(createdCard->title(), QStringLiteral("Corporate Visa"));
        QCOMPARE(createdCard->attributes()->value("Qafl type"), QStringLiteral("card"));
        QVERIFY(createdCard->attributes()->isProtected("Card number"));
        QVERIFY(createdCard->attributes()->isProtected("Security code"));
        const int afterSaveCount = count + 1;

        // Escalating via "More..." transfers the unsaved create draft into the full editor.
        button->click();
        QTest::keyClicks(search, "pAsSpOrT");
        QVERIFY(picker->findChild<QAbstractButton*>("passport")->isVisible());
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        auto* draftCard = database->findChild<QWidget*>("qaflEditCard");
        QVERIFY(draftCard);
        draftCard->findChild<QLineEdit*>("qaflEditTitle")->setText(QStringLiteral("Travel Passport"));
        auto* moreLink = draftCard->findChild<QLabel*>("qaflEditMore");
        QVERIFY(moreLink && moreLink->isVisible());
        QMetaObject::invokeMethod(moreLink, "linkActivated", Q_ARG(QString, QStringLiteral("editor")));
        QTRY_VERIFY(legacyEditorWidget() && legacyEditorWidget()->isVisible());
        auto* legacyEditor = legacyEditorWidget();
        QCOMPARE(legacyEditor->currentEntry()->title(), QStringLiteral("Travel Passport"));
        QCOMPARE(legacyEditor->currentEntry()->attributes()->value("Qafl type"), QStringLiteral("passport"));
        cancelEntryEditor(legacyEditor);
        QCOMPARE(db->rootGroup()->entries().size(), afterSaveCount);

        button->click();
        QTest::keyClicks(search, "cedar.example");
        auto* website = picker->findChild<QAbstractButton*>("qaflNewItemWebsite");
        QVERIFY(website && website->isVisible());
        QCOMPARE(website->text(), QStringLiteral("Login for \u2066cedar.example\u2069"));
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        auto* websiteCard = database->findChild<QWidget*>("qaflEditCard");
        QVERIFY(websiteCard);
        QCOMPARE(websiteCard->findChild<QLineEdit*>("qaflEditTitle")->text(), QStringLiteral("Cedar"));
        QCOMPARE(websiteCard->findChild<QLineEdit*>("qaflEditWebsite")->text(), QStringLiteral("https://cedar.example"));
        cancelInlineCreate();

        button->click();
        QVERIFY(search->text().isEmpty());
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        auto* defaultCard = database->findChild<QWidget*>("qaflEditCard");
        QVERIFY(defaultCard && defaultCard->findChild<QLineEdit*>("qaflEditWebsite")->text().isEmpty());
        cancelInlineCreate();

        auto* import = window.findChild<QAction*>("actionImport");
        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(import && tabs);
        QVERIFY(disconnect(import, SIGNAL(triggered()), tabs, SLOT(importFile())));
        QSignalSpy importSpy(import, &QAction::triggered);
        button->click();
        auto* importRow = picker->findChild<QAbstractButton*>("qaflNewItemImport");
        QVERIFY(importRow && importRow->isVisible());
        QTest::mouseClick(importRow, Qt::LeftButton);
        QCOMPARE(importSpy.count(), 1);
        QVERIFY(!picker->isVisible());
        QVERIFY(!database->isEntryEditActive());
        QCOMPARE(db->rootGroup()->entries().size(), afterSaveCount);
    }

    void testNewItemDirectCreation_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::newRow("Qafl Shortcut") << QStringLiteral("light");
        QTest::newRow("Classic Toolbar") << QStringLiteral("classic");
    }

    void testNewItemDirectCreation()
    {
        QFETCH(QString, theme);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        auto db = makeVault("New items");
        auto* database = addOpenVault(window, db);
        window.resize(1200, 760);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());

        auto* picker = window.findChild<QWidget*>("qaflNewItemPicker");
        if (theme == QStringLiteral("classic")) {
            QVERIFY(!picker);
            QVERIFY(!window.findChild<QToolButton*>("qaflNewItem"));
            auto* toolbar = window.findChild<QToolBar*>("toolBar");
            auto* action = window.findChild<QAction*>("actionEntryNew");
            auto* button = toolbar->widgetForAction(action);
            QVERIFY(button && button->isVisible());
            QTest::mouseClick(button, Qt::LeftButton);
        } else {
            QVERIFY(picker && !picker->isVisible());
            // Home is the default view after unlock; open All items so the list can take focus.
            if (Qafl::Home::isVisibleFor(database)) {
                auto* all = database->findChild<QToolButton*>("qaflAllItems");
                QVERIFY(all);
                all->click();
                QTRY_VERIFY(!Qafl::Home::isVisibleFor(database));
            }
            QTRY_VERIFY(database->entryView()->isVisible());
            database->entryView()->setFocus();
            QTRY_VERIFY(database->entryView()->hasFocus());
            QVERIFY(QTest::qWaitForWindowActive(&window));
            QTest::keyClick(database->entryView(), Qt::Key_N, Qt::ControlModifier);
            QVERIFY(!picker->isVisible());
        }
        QTRY_VERIFY(database->isEntryEditActive());
        if (theme == QStringLiteral("classic")) {
            auto* editor = database->findChild<EditEntryWidget*>("editEntryWidget");
            QVERIFY(editor && editor->currentEntry()->attributes()->customKeys().isEmpty());
            cancelEntryEditor(editor);
        } else {
            auto* card = database->findChild<QWidget*>("qaflEditCard");
            QVERIFY(card && card->isVisible());
            card->findChild<QPushButton*>("qaflEditCancel")->click();
            QTRY_VERIFY(!database->isEntryEditActive());
        }
        QVERIFY(db->rootGroup()->entries().isEmpty());
    }

    void testNewItemScreenshots()
    {
        const auto shotDir = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (shotDir.isEmpty()) {
            return;
        }
        QVERIFY(QDir().mkpath(shotDir));
        const QDir dir(shotDir);
        const QStringList variants{"light", "dark", "ar"};
        for (const auto& variant : variants) {
            const bool arabic = variant == QStringLiteral("ar");
            const auto translators = installTestLanguage(arabic ? "ar" : "en");
            config()->set(Config::GUI_ApplicationTheme, arabic ? "light" : variant);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault(arabic ? QStringLiteral("الخزنة الشخصية") : QStringLiteral("Personal"),
                                    selected,
                                    arabic);
            auto* database = addOpenVault(window, db);
            window.show();
            window.activateWindow();
            QTRY_VERIFY(window.isActiveWindow());
            database->entryView()->setCurrentEntry(selected);

            auto* button = window.findChild<QToolButton*>("qaflNewItem");
            auto* picker = button->findChild<QWidget*>("qaflNewItemPicker");
            auto* search = picker->findChild<QLineEdit*>("qaflNewItemSearch");
            QVERIFY(button && picker && search);
            button->click();
            QTRY_VERIFY(search->hasFocus());
            if (variant == QStringLiteral("dark")) {
                picker->findChild<QAbstractButton*>("qaflNewItemMore")->click();
            }
            saveCompositeShot(window, picker, dir.filePath(QStringLiteral("new-item-picker-%1.png").arg(variant)));

            if (variant == QStringLiteral("light")) {
                picker->findChild<QAbstractButton*>("card")->click();
                QTRY_VERIFY(database->isEntryEditActive());
                auto* card = database->findChild<QWidget*>("qaflEditCard");
                QVERIFY(card && card->isVisible());
                saveCompositeShot(window, nullptr, dir.filePath("new-item-card-editor-light.png"));
                card->findChild<QPushButton*>("qaflEditCancel")->click();
                QTRY_VERIFY(!database->isEntryEditActive());
            } else {
                QTest::keyClick(search, Qt::Key_Escape);
            }
        }
    }

    void testHomeUnlockDefaultAndSetting()
    {
        QCOMPARE(Qafl::Settings::openTo(), Qafl::Settings::OpenTo::Home);

        Entry* primary = nullptr;
        auto seedDb = makeDemoVault("HomeUnlock", primary);
        const QString vaultPath = m_configDir.filePath("home-unlock.kdbx");
        QVERIFY(seedDb->saveAs(vaultPath));

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        window.show();
        QCoreApplication::processEvents();

        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(tabs);
        tabs->addDatabaseTab(vaultPath, false, QStringLiteral("shell-test"));
        auto* dbWidget = tabs->currentDatabaseWidget();
        QVERIFY(dbWidget);
        QTRY_VERIFY(!dbWidget->isLocked());
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* allBtn = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
        auto* stack = dbWidget->findChild<QStackedWidget*>("qaflContentStack");
        auto* listPane = stack ? stack->widget(0) : nullptr; // the list + details pane (page 0)
        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow()) {
            QApplication::setActiveWindow(&window);
        }
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(homeBtn);
        QVERIFY(allBtn);
        QVERIFY(homePage);
        QVERIFY(stack);
        QVERIFY(listPane);
        QVERIFY(searchEdit);

        // Default after unlock: Home is shown in place of list + details.
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(stack->currentWidget(), homePage);
        QVERIFY(homePage->isVisible());
        QVERIFY(!listPane->isVisible());
        QVERIFY(homeBtn->isChecked());
        QVERIFY(!allBtn->isChecked());

        // Typing in top-bar search leaves Home and brings back list + details.
        searchEdit->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClicks(searchEdit, QStringLiteral("Cedar"));
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(stack->currentWidget(), listPane);
        QVERIFY(listPane->isVisible());
        QTest::keyClick(searchEdit, Qt::Key_Escape);
        searchEdit->clear();
        QCoreApplication::processEvents();

        // Clicking Home brings it back; clicking a folder leaves Home.
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(homePage->isVisible());
        auto* workGroup = dbWidget->database()->rootGroup()->children().constFirst();
        QVERIFY(workGroup);
        auto* groupModel = qobject_cast<GroupModel*>(dbWidget->groupView()->model());
        QVERIFY(groupModel);
        const QModelIndex workIdx = groupModel->index(workGroup);
        QVERIFY(workIdx.isValid());
        dbWidget->groupView()->setCurrentGroup(workGroup);
        emit dbWidget->groupView()->clicked(workIdx);
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(listPane->isVisible());

        // Clicking a tag/saved search leaves Home.
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        auto* tagView = dbWidget->findChild<TagView*>("tagView");
        QVERIFY(tagView && tagView->model() && tagView->model()->rowCount() > 0);
        dbWidget->findChild<QToolButton*>("qaflRailTabTags")->click();
        QTRY_VERIFY(tagView->isVisible());
        const auto tagIndex = tagView->indexAt(QPoint(5, 5));
        QVERIFY(tagIndex.isValid());
        QTest::mouseClick(tagView->viewport(), Qt::LeftButton, Qt::NoModifier, tagView->visualRect(tagIndex).center());
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(listPane->isVisible());

        // Locking clears/hides Home; setting OpenTo::AllItems opens to All items on unlock.
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(dbWidget->lock());
        QTRY_VERIFY(dbWidget->isLocked());
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));

        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::AllItems);
        QCOMPARE(Qafl::Settings::openTo(), Qafl::Settings::OpenTo::AllItems);
        {
            QSettings qaflIni(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
            QCOMPARE(qaflIni.value(QStringLiteral("Home/OpenTo")).toString(), QStringLiteral("all"));
        }

        dbWidget->performUnlockDatabase(QStringLiteral("shell-test"));
        QTRY_VERIFY(!dbWidget->isLocked());
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(stack->currentWidget(), listPane);
        QVERIFY(listPane->isVisible());
        QCOMPARE(dbWidget->getCurrentSearch(), QStringLiteral("*"));
        QVERIFY(allBtn->isChecked());
        QVERIFY(!homeBtn->isChecked());
        auto* palette = window.findChild<QWidget*>("qaflCommandPalette");
        QVERIFY(!palette || !palette->isVisible());
    }

    void testHomeGreetingAndNamePrompt()
    {
        // Fixed-time greeting boundary tests.
        QCOMPARE(Qafl::Home::greetingText(QTime(4, 59)), QStringLiteral("Good evening"));
        QCOMPARE(Qafl::Home::greetingText(QTime(4, 59), QStringLiteral("Sam")), QStringLiteral("Good evening, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(5, 0)), QStringLiteral("Good morning"));
        QCOMPARE(Qafl::Home::greetingText(QTime(5, 0), QStringLiteral("  Sam  ")), QStringLiteral("Good morning, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(11, 59)), QStringLiteral("Good morning"));
        QCOMPARE(Qafl::Home::greetingText(QTime(12, 0)), QStringLiteral("Good afternoon"));
        QCOMPARE(Qafl::Home::greetingText(QTime(12, 0), QStringLiteral("Sam")), QStringLiteral("Good afternoon, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(17, 59)), QStringLiteral("Good afternoon"));
        QCOMPARE(Qafl::Home::greetingText(QTime(18, 0)), QStringLiteral("Good evening"));
        QCOMPARE(Qafl::Home::greetingText(QTime(18, 0), QStringLiteral("Sam")), QStringLiteral("Good evening, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(23, 59)), QStringLiteral("Good evening"));
        QCOMPARE(Qafl::Home::greetingText(QTime(0, 0), QStringLiteral("   ")), QStringLiteral("Good evening"));

        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 9, 15, 0));

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* primary = nullptr;
        auto db = makeDemoVault("NamePromptVault", primary);
        const QStringList metadataKeysBefore = db->metadata()->customData()->keys();
        QHash<QUuid, QList<QString>> attrKeysBefore;
        for (const Entry* entry : db->rootGroup()->entriesRecursive()) {
            attrKeysBefore.insert(entry->uuid(), entry->attributes()->keys());
        }

        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        QVERIFY(homeBtn);
        homeBtn->click();
        QCoreApplication::processEvents();

        auto* greeting = dbWidget->findChild<QLabel*>("qaflHomeGreeting");
        auto* nameCard = dbWidget->findChild<QWidget*>("qaflHomeNameCard");
        auto* nameLinkRow = dbWidget->findChild<QWidget*>("qaflHomeNameLinkRow");
        auto* nameEditRow = dbWidget->findChild<QWidget*>("qaflHomeNameEditRow");
        auto* nameAdd = dbWidget->findChild<QPushButton*>("qaflHomeNameAdd");
        auto* nameEdit = dbWidget->findChild<QLineEdit*>("qaflHomeNameEdit");
        auto* nameSave = dbWidget->findChild<QPushButton*>("qaflHomeNameSave");
        auto* nameDismiss = dbWidget->findChild<QPushButton*>("qaflHomeNameDismiss");
        QVERIFY(greeting && nameCard && nameLinkRow && nameEditRow && nameAdd && nameEdit && nameSave && nameDismiss);

        QCOMPARE(greeting->text(), QStringLiteral("Good morning"));
        QVERIFY(nameCard->isVisible());
        QVERIFY(nameLinkRow->isVisible());
        QVERIFY(!nameEditRow->isVisible());
        QCOMPARE(nameAdd->text(), QStringLiteral("Add your name"));
        QCOMPARE(nameDismiss->text(), QStringLiteral("Not now"));

        // Esc cancels the inline field back to the quiet line without saving.
        nameAdd->click();
        QCoreApplication::processEvents();
        QVERIFY(nameEditRow->isVisible());
        QVERIFY(!nameLinkRow->isVisible());
        QVERIFY(!nameSave->isEnabled());
        nameEdit->setText(QStringLiteral("Temp"));
        QVERIFY(nameSave->isEnabled());
        QTest::keyClick(nameEdit, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!nameEditRow->isVisible());
        QVERIFY(nameLinkRow->isVisible());
        QVERIFY(!Qafl::Settings::homeNameAsked());
        QVERIFY(Qafl::Settings::homeUserName().isEmpty());

        // Add your name -> inline field -> Save stores the name.
        nameAdd->click();
        QCoreApplication::processEvents();
        nameEdit->setText(QStringLiteral("Layla"));
        QVERIFY(nameSave->isEnabled());
        nameSave->click();
        QCoreApplication::processEvents();

        QVERIFY(!nameCard->isVisible());
        QCOMPARE(greeting->text(), QStringLiteral("Good morning, Layla"));
        QCOMPARE(Qafl::Settings::homeUserName(), QStringLiteral("Layla"));
        QVERIFY(Qafl::Settings::homeNameAsked());

        // Name lives only in QSettings (qafl.ini), never in the database metadata or attributes.
        {
            QSettings qaflIni(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
            QCOMPARE(qaflIni.value(QStringLiteral("Home/UserName")).toString(), QStringLiteral("Layla"));
            QCOMPARE(qaflIni.value(QStringLiteral("Home/NameAsked")).toBool(), true);
        }
        QVERIFY(!db->isModified());
        QCOMPARE(db->metadata()->customData()->keys(), metadataKeysBefore);
        QVERIFY(!db->metadata()->customData()->containsValue(QStringLiteral("Layla")));
        for (const Entry* entry : db->rootGroup()->entriesRecursive()) {
            QCOMPARE(entry->attributes()->keys(), attrKeysBefore.value(entry->uuid()));
            QVERIFY(!entry->attributes()->containsValue(QStringLiteral("Layla")));
        }

        // Enter in the inline field also saves.
        Qafl::Settings::setHomeUserName({});
        Qafl::Settings::setHomeNameAsked(false);
        QCoreApplication::processEvents();
        QVERIFY(nameCard->isVisible());
        QVERIFY(nameLinkRow->isVisible());
        nameAdd->click();
        QCoreApplication::processEvents();
        nameEdit->setText(QStringLiteral("Layla"));
        QTest::keyClick(nameEdit, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(!nameCard->isVisible());
        QCOMPARE(greeting->text(), QStringLiteral("Good morning, Layla"));
        QCOMPARE(Qafl::Settings::homeUserName(), QStringLiteral("Layla"));

        // "Not now" dismisses once without storing a name and without touching the database.
        Qafl::Settings::setHomeUserName({});
        Qafl::Settings::setHomeNameAsked(false);
        QCoreApplication::processEvents();
        QVERIFY(nameCard->isVisible());
        QVERIFY(nameLinkRow->isVisible());
        nameDismiss->click();
        QCoreApplication::processEvents();
        QVERIFY(!nameCard->isVisible());
        QVERIFY(Qafl::Settings::homeNameAsked());
        QVERIFY(Qafl::Settings::homeUserName().isEmpty());
        QVERIFY(!db->isModified());
    }

    void testHomeAttentionRecentAndFavorites()
    {
        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 14, 0, 0));

        auto db = makeVault("HomeData", true);
        auto* root = db->rootGroup();
        auto* work = new Group();
        work->setName(QStringLiteral("Work"));
        work->setParent(root);
        auto* bin = db->metadata()->recycleBin();
        QVERIFY(bin);

        // Recycled entry has the newest lastAccessTime AND Favorite tag: must be excluded from both lists.
        auto* recycled = addEntry(bin,
                                  QStringLiteral("Trashed Account"),
                                  QStringLiteral("trash@example.com"),
                                  QStringLiteral("Strong#Trash01!"),
                                  QStringLiteral("https://trash.example"),
                                  QStringLiteral("Favorite"));
        setLastAccessTime(recycled, Clock::datetime(2026, 6, 18, 20, 0, 0));

        // 8 active entries with strictly ordered lastAccessTime (two in a subgroup).
        QList<Entry*> byAccessDesc;
        for (int i = 0; i < 8; ++i) {
            Group* target = (i == 1 || i == 2) ? work : root;
            const QString pw = (i == 0) ? QStringLiteral("weak")
                                        : QStringLiteral("Unique#HomePass%1!").arg(i + 10);
            const QString tags = (i < 5) ? QStringLiteral("Favorite") : QString();
            auto* entry = addEntry(target,
                                   QStringLiteral("Recent %1").arg(i + 1),
                                   QStringLiteral("user%1@example.com").arg(i + 1),
                                   pw,
                                   QStringLiteral("https://site%1.example").arg(i + 1),
                                   tags);
            if (i != 0 && i != 1) {
                entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
            }
            setLastAccessTime(entry, Clock::datetime(2026, 6, 18, 12, 0, 0).addSecs(-i * 3600));
            byAccessDesc.append(entry);
        }

        // Extra favorites (mixed case and multi-tag) to exceed cap of 8, plus near-match "Favorites".
        for (int i = 0; i < 5; ++i) {
            auto* fav = addEntry(root,
                                 QStringLiteral("Starred %1").arg(i + 1),
                                 QStringLiteral("star%1@example.com").arg(i + 1),
                                 QStringLiteral("Strong#StarPass%1!").arg(i + 20),
                                 {},
                                 (i % 2 == 0) ? QStringLiteral("favorite") : QStringLiteral("Work; Favorite"));
            setLastAccessTime(fav, Clock::datetime(2026, 6, 1, 8, 0, 0).addSecs(-i * 60));
        }
        auto* nearMatch = addEntry(root,
                                   QStringLiteral("Not A Favorite"),
                                   QStringLiteral("near@example.com"),
                                   QStringLiteral("Strong#NearMatch99!"),
                                   {},
                                   QStringLiteral("Favorites"));
        setLastAccessTime(nearMatch, Clock::datetime(2026, 5, 1, 8, 0, 0));
        db->updateTagList();
        db->markAsClean();

        // Pure helper assertions: recent order, cap at 6, Recycle Bin excluded.
        const auto recents = Qafl::Home::recentEntries(db);
        QCOMPARE(recents.size(), Qafl::Home::MaxRecentItems);
        for (int i = 0; i < Qafl::Home::MaxRecentItems; ++i) {
            QCOMPARE(recents.at(i), byAccessDesc.at(i));
        }
        QVERIFY(!recents.contains(recycled));

        // Pure helper assertions: favorites match FavoritesQuery rule, cap at 8, Recycle Bin excluded.
        const auto favs = Qafl::Home::favoriteEntries(db);
        QCOMPARE(favs.size(), Qafl::Home::MaxFavoriteItems);
        for (Entry* entry : favs) {
            QVERIFY(Qafl::Layout::isFavorite(entry));
            QVERIFY(!entry->isRecycled());
        }
        QVERIFY(!favs.contains(recycled));
        QVERIFY(!favs.contains(nearMatch));

        // UI verification in MainWindow.
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        QVERIFY(homeBtn);
        homeBtn->click();
        QCoreApplication::processEvents();

        auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
        auto* safetyHeading = homePage->findChild<QLabel*>("qaflHomeSafetyHeading");
        auto* safetySummary = homePage->findChild<QLabel*>("qaflHomeSafetySummary");
        auto* openSafety = homePage->findChild<QPushButton*>("qaflHomeOpenSafety");
        QVERIFY(homePage && safetyHeading && safetySummary && openSafety);
        QVERIFY(!homePage->findChild<QWidget*>("qaflHomeChipBackup"));
        QVERIFY(!homePage->findChild<QWidget*>("qaflHomeChipTotp"));
        QVERIFY(!homePage->findChild<QWidget*>("qaflHomeChipAutoLock"));

        const auto report = Qafl::Watchtower::analyze(db);
        QVERIFY(report.uniqueAttention > 0);
        QTRY_COMPARE(safetySummary->text(), Qafl::Watchtower::attentionText(report.uniqueAttention));
        QCOMPARE(safetyHeading->text(), QStringLiteral("Needs attention"));

        // Attention rows: at most three, passwords first, whole row clickable.
        QTRY_VERIFY(homePage->findChildren<QAbstractButton*>("qaflHomeAttentionRow").size() >= 1);
        const auto attentionRows = homePage->findChildren<QAbstractButton*>("qaflHomeAttentionRow");
        QVERIFY(attentionRows.size() <= Qafl::Home::MaxAttentionRows);
        QVERIFY(attentionRows.at(0)->text().contains(QStringLiteral("weak or reused passwords")));

        openSafety->click();
        QCoreApplication::processEvents();
        auto* watchtower = dbWidget->findChild<QWidget*>("qaflWatchtower");
        QVERIFY(watchtower && watchtower->isVisible());
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));

        const auto findAttentionRow = [&homePage](const QString& text) {
            for (auto* row : homePage->findChildren<QAbstractButton*>("qaflHomeAttentionRow")) {
                if (row->text() == text) {
                    return row;
                }
            }
            return static_cast<QAbstractButton*>(nullptr);
        };
        QTRY_VERIFY(findAttentionRow(QStringLiteral("Backups off")));
        {
            auto* settingsAction = window.findChild<QAction*>("actionSettings");
            QVERIFY(settingsAction);
            settingsAction->setChecked(false);
            QCoreApplication::processEvents();
            findAttentionRow(QStringLiteral("Backups off"))->click();
            QCoreApplication::processEvents();
            QVERIFY(settingsAction->isChecked());
            settingsAction->setChecked(false);
            QCoreApplication::processEvents();
        }
        config()->set(Config::BackupBeforeSave, true);
        QCoreApplication::processEvents();
        QVERIFY(!findAttentionRow(QStringLiteral("Backups off")));
        config()->set(Config::BackupBeforeSave, false);
        QCoreApplication::processEvents();
        QTRY_VERIFY(findAttentionRow(QStringLiteral("Backups off")));

        QVERIFY(!findAttentionRow(QStringLiteral("Auto-lock off")));
        config()->set(Config::Security_LockDatabaseIdle, false);
        QCoreApplication::processEvents();
        QTRY_VERIFY(findAttentionRow(QStringLiteral("Auto-lock off")));
        {
            auto* settingsAction = window.findChild<QAction*>("actionSettings");
            QVERIFY(settingsAction);
            settingsAction->setChecked(false);
            QCoreApplication::processEvents();
            findAttentionRow(QStringLiteral("Auto-lock off"))->click();
            QCoreApplication::processEvents();
            QVERIFY(settingsAction->isChecked());
            settingsAction->setChecked(false);
            QCoreApplication::processEvents();
        }
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 900);
        QCoreApplication::processEvents();

        // Recent rows: 6 rows at 52 px matching order, and no permanent Fill button.
        const auto recentRows = homePage->findChildren<QWidget*>("qaflHomeRecentRow");
        QCOMPARE(recentRows.size(), Qafl::Home::MaxRecentItems);
        for (int i = 0; i < recentRows.size(); ++i) {
            QCOMPARE(recentRows.at(i)->height(), 52);
            auto* itemBtn = recentRows.at(i)->findChild<QAbstractButton*>("qaflHomeRecentItem");
            QVERIFY(itemBtn);
            QCOMPARE(itemBtn->text(), byAccessDesc.at(i)->title());
        }
        QVERIFY(!homePage->findChild<QWidget*>("qaflHomeRecentFill"));

        // "Show all" appears only while capped at six recent items.
        auto* showAll = homePage->findChild<QPushButton*>("qaflHomeRecentShowAll");
        QVERIFY(showAll && showAll->isVisible());
        showAll->click();
        QCoreApplication::processEvents();
        const auto expandedRows = homePage->findChildren<QWidget*>("qaflHomeRecentRow");
        QCOMPARE(expandedRows.size(), Qafl::Home::recentEntries(db, Qafl::Home::MaxRecentExpandedItems).size());
        QVERIFY(expandedRows.size() > Qafl::Home::MaxRecentItems);
        QVERIFY(!showAll->isVisible());

        // Row actions stay hidden until the row has keyboard focus.
        {
            auto* firstRow = expandedRows.at(0);
            auto* itemBtn = firstRow->findChild<QAbstractButton*>("qaflHomeRecentItem");
            auto* copyUser = firstRow->findChild<QWidget*>("qaflHomeRowCopyUsername");
            auto* copyPass = firstRow->findChild<QWidget*>("qaflHomeRowCopyPassword");
            auto* openUrl = firstRow->findChild<QWidget*>("qaflHomeRowOpenUrl");
            QVERIFY(itemBtn && copyUser && copyPass && openUrl);
            QVERIFY(copyUser->isHidden() && copyPass->isHidden() && openUrl->isHidden());
            itemBtn->setFocus();
            QCoreApplication::processEvents();
            QVERIFY(copyUser->isVisible() && copyPass->isVisible() && openUrl->isVisible());
        }

        // Clicking a recent row selects that entry in All items and shows its details card.
        {
            auto* itemBtn = expandedRows.at(1)->findChild<QAbstractButton*>("qaflHomeRecentItem");
            QVERIFY(itemBtn);
            itemBtn->click();
            QCoreApplication::processEvents();
            QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
            QCOMPARE(dbWidget->getCurrentSearch(), QStringLiteral("*"));
            QCOMPARE(dbWidget->currentSelectedEntry(), byAccessDesc.at(1));
            auto* preview = dbWidget->findChild<QWidget*>("previewWidget");
            QVERIFY(preview && preview->isVisible());
        }

        // Ctrl+C / Ctrl+B on a focused recent row copy password / username, and the
        // hover/focus copy buttons do the same when clicked.
        homeBtn->click();
        QCoreApplication::processEvents();
        {
            const auto rowsNow = homePage->findChildren<QWidget*>("qaflHomeRecentRow");
            auto* itemBtn = rowsNow.at(1)->findChild<QAbstractButton*>("qaflHomeRecentItem");
            QVERIFY(itemBtn);
            itemBtn->setFocus();
            QCoreApplication::processEvents();
            QVERIFY(itemBtn->hasFocus());
            QApplication::clipboard()->clear();
            QTest::keyPress(itemBtn, Qt::Key_C, Qt::ControlModifier);
            QTRY_COMPARE(QGuiApplication::clipboard()->text(), byAccessDesc.at(1)->password());
            QApplication::clipboard()->clear();
            QTest::keyPress(itemBtn, Qt::Key_B, Qt::ControlModifier);
            QTRY_COMPARE(QGuiApplication::clipboard()->text(), byAccessDesc.at(1)->username());
            QTest::keyPress(itemBtn, Qt::Key_Return);
            QCoreApplication::processEvents();
            QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
            QCOMPARE(dbWidget->currentSelectedEntry(), byAccessDesc.at(1));
            homeBtn->click();
            QCoreApplication::processEvents();

            const auto rowsAgain = homePage->findChildren<QWidget*>("qaflHomeRecentRow");
            auto* copyPassBtn = rowsAgain.at(1)->findChild<QAbstractButton*>("qaflHomeRowCopyPassword");
            auto* copyUserBtn = rowsAgain.at(1)->findChild<QAbstractButton*>("qaflHomeRowCopyUsername");
            QVERIFY(copyPassBtn && copyUserBtn && copyPassBtn->isVisible() && copyUserBtn->isVisible());
            QApplication::clipboard()->clear();
            copyPassBtn->click();
            QTRY_COMPARE(QGuiApplication::clipboard()->text(), byAccessDesc.at(1)->password());
            QApplication::clipboard()->clear();
            copyUserBtn->click();
            QTRY_COMPARE(QGuiApplication::clipboard()->text(), byAccessDesc.at(1)->username());
        }

        // Favorites list rows: 8 rows matching favoriteEntries; clicking selects the entry.
        const auto favRows = homePage->findChildren<QWidget*>("qaflHomeFavoriteRow");
        QCOMPARE(favRows.size(), Qafl::Home::MaxFavoriteItems);
        for (int i = 0; i < favRows.size(); ++i) {
            auto* itemBtn = favRows.at(i)->findChild<QAbstractButton*>("qaflHomeFavoriteItem");
            QVERIFY(itemBtn);
            QCOMPARE(itemBtn->text(), favs.at(i)->title());
        }
        favRows.at(0)->findChild<QAbstractButton*>("qaflHomeFavoriteItem")->click();
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(dbWidget->getCurrentSearch(), QStringLiteral("*"));
        QCOMPARE(dbWidget->currentSelectedEntry(), favs.at(0));

        // Healthy vault: quiet all-good line, no card, favorites section hidden entirely.
        config()->set(Config::BackupBeforeSave, true);
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 900);
        auto healthyDb = makeVault("HealthyVault", true);
        auto* healthyEntry = addEntry(healthyDb->rootGroup(),
                                      QStringLiteral("Secure Mail"),
                                      QStringLiteral("safe@example.com"),
                                      QStringLiteral("X9#kL2$mP8!qR4vW"),
                                      QStringLiteral("https://safe.example"));
        healthyEntry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        auto* healthyWidget = addOpenVault(window, healthyDb);
        auto* healthyHomeBtn = healthyWidget->findChild<QToolButton*>("qaflHome");
        QVERIFY(healthyHomeBtn);
        healthyHomeBtn->click();
        QCoreApplication::processEvents();
        auto* healthyPage = healthyWidget->findChild<QWidget*>("qaflHomePage");
        auto* healthySummary = healthyPage->findChild<QLabel*>("qaflHomeSafetySummary");
        QVERIFY(healthySummary);
        QTRY_COMPARE(healthySummary->text(), QStringLiteral("Nothing to fix right now"));
        QCOMPARE(healthyPage->findChild<QLabel*>("qaflHomeSafetyHeading")->text(),
                 QStringLiteral("Needs attention"));
        auto* allGood = healthyPage->findChild<QWidget*>("qaflHomeAllGood");
        QVERIFY(allGood && allGood->isVisible());
        QCOMPARE(healthyPage->findChild<QLabel*>("qaflHomeAllGoodLabel")->text(),
                 QStringLiteral("Everything looks good"));
        QVERIFY(!healthyPage->findChild<QWidget*>("qaflHomeSafetyCard")->isVisible());
        QVERIFY(!healthyPage->findChild<QWidget*>("qaflHomeFavoritesSection")->isVisible());
        QVERIFY(!healthyPage->findChild<QLabel*>("qaflHomeFavoritesEmpty"));
        QVERIFY(healthyPage->findChildren<QAbstractButton*>("qaflHomeAttentionRow").isEmpty());
    }

    void testHomeNoSecretsAndKeyboardRtlClassic()
    {
        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 10, 0, 0));

        // 1. Secret safety: planted tokens must never appear in any Home widget text, tooltip, or accessible text.
        const QString pwToken = QStringLiteral("TKNhomePw91a2!");
        const QString notesToken = QStringLiteral("TKNhomeNotes82b3");
        const QString protAttrToken = QStringLiteral("TKNhomeProtAttr73c4");
        const QString plainAttrToken = QStringLiteral("TKNhomePlainAttr64d5");
        const QString totpSeed = QStringLiteral("ONSWG4TFOQQG63TH");
        const QString protTitleToken = QStringLiteral("TKNhomeProtTitle55e6");
        const QString protUserToken = QStringLiteral("TKNhomeProtUser46f7");
        const QString urlToken = QStringLiteral("TKNhomeUrl37g8");

        auto secretDb = makeVault("SecretHomeVault", true);
        auto* e1 = addEntry(secretDb->rootGroup(),
                            QStringLiteral("Visible Service"),
                            QStringLiteral("visible.user"),
                            pwToken,
                            QStringLiteral("https://%1.example").arg(urlToken),
                            QStringLiteral("Favorite"));
        e1->setNotes(notesToken);
        e1->attributes()->set(QStringLiteral("secret-attr"), protAttrToken, true);
        e1->attributes()->set(QStringLiteral("plain-attr"), plainAttrToken, false);
        e1->setTotp(Totp::createSettings(totpSeed));
        const QString totpCode = e1->totp();
        QVERIFY(!totpCode.isEmpty());

        auto* e2 = addEntry(secretDb->rootGroup(),
                            protTitleToken,
                            protUserToken,
                            QStringLiteral("TKNhomePwSecond11!"),
                            QStringLiteral("https://%1-two.example").arg(urlToken),
                            QStringLiteral("Favorite"));
        e2->attributes()->set(EntryAttributes::TitleKey, protTitleToken, true);
        e2->attributes()->set(EntryAttributes::UserNameKey, protUserToken, true);
        e2->setNotes(notesToken);
        secretDb->updateTagList();

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        auto* dbWidget = addOpenVault(window, secretDb);
        window.show();
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* allBtn = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
        QVERIFY(homeBtn && allBtn && homePage);
        homeBtn->click();
        auto* safetySummary = homePage->findChild<QLabel*>("qaflHomeSafetySummary");
        QVERIFY(safetySummary);
        QTRY_COMPARE(safetySummary->text(),
                     Qafl::Watchtower::attentionText(Qafl::Watchtower::analyze(secretDb).uniqueAttention));

        const QStringList forbidden{pwToken,
                                    notesToken,
                                    protAttrToken,
                                    plainAttrToken,
                                    totpSeed,
                                    totpCode,
                                    protTitleToken,
                                    protUserToken,
                                    urlToken,
                                    QStringLiteral("otpauth")};
        const QStringList homeTexts = collectWidgetTexts(homePage);
        QVERIFY(!homeTexts.isEmpty());
        for (const QString& text : homeTexts) {
            for (const QString& secret : forbidden) {
                QVERIFY2(!text.contains(secret, Qt::CaseInsensitive),
                         qPrintable(QStringLiteral("Home leaked %1 in %2").arg(secret, text)));
            }
        }

        // 2. Keyboard navigation and accessible names.
        QVERIFY(!homeBtn->accessibleName().isEmpty());
        for (auto* control : homePage->findChildren<QWidget*>()) {
            if (qobject_cast<QAbstractButton*>(control) || qobject_cast<QLineEdit*>(control)) {
                QVERIFY2(!control->accessibleName().isEmpty(), qPrintable(control->objectName()));
            }
        }

        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow()) {
            QApplication::setActiveWindow(&window);
        }
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(searchEdit);
        auto* more = window.findChild<QToolButton*>("qaflMore");
        QVERIFY(more);
        more->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(more, Qt::Key_Tab);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(homeBtn));

        // Arrow keys in sidebar move between Home and All items.
        QTest::keyClick(homeBtn, Qt::Key_Down);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(allBtn));
        QTest::keyClick(allBtn, Qt::Key_Up);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(homeBtn));

        // Tab walks inside Home in visual order.
        auto* nameAddBtn = homePage->findChild<QPushButton*>("qaflHomeNameAdd");
        auto* nameDismissBtn = homePage->findChild<QPushButton*>("qaflHomeNameDismiss");
        auto* openSafetyBtn = homePage->findChild<QPushButton*>("qaflHomeOpenSafety");
        const auto attentionRowsTab = homePage->findChildren<QAbstractButton*>("qaflHomeAttentionRow");
        const auto recentItemsTab = homePage->findChildren<QAbstractButton*>("qaflHomeRecentItem");
        QVERIFY(nameAddBtn && nameDismissBtn && openSafetyBtn);
        QVERIFY(!attentionRowsTab.isEmpty() && !recentItemsTab.isEmpty());

        nameAddBtn->setFocus();
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(nameAddBtn));
        QList<QWidget*> expectedHomeTabs{nameDismissBtn, openSafetyBtn};
        for (auto* row : attentionRowsTab) {
            expectedHomeTabs.append(row);
        }
        expectedHomeTabs.append(recentItemsTab.first());
        for (QWidget* expected : expectedHomeTabs) {
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), expected);
        }

        // 3. RTL mirroring in Arabic.
        {
            const auto translators = installTestLanguage("ar");
            Qafl::Settings::setHomeUserName(QStringLiteral("سارة"));
            Qafl::Settings::setHomeNameAsked(true);
            kpxcApp->applyTheme();

            auto& arWindow = createWindow();
            const auto hideAr = qScopeGuard([&] { arWindow.hide(); });
            arWindow.resize(1280, 800);
            Entry* arSelected = nullptr;
            auto arDb = makeDemoVault(QStringLiteral("الخزنة الشخصية"), arSelected, true);
            auto* arWidget = addOpenVault(arWindow, arDb);
            arWindow.show();
            QCoreApplication::processEvents();

            auto* arHomeBtn = arWidget->findChild<QToolButton*>("qaflHome");
            auto* arHomePage = arWidget->findChild<QWidget*>("qaflHomePage");
            QVERIFY(arHomeBtn && arHomePage);
            arHomeBtn->click();
            auto* arSummary = arHomePage->findChild<QLabel*>("qaflHomeSafetySummary");
            auto* arHeading = arHomePage->findChild<QLabel*>("qaflHomeSafetyHeading");
            auto* arOpenSafety = arHomePage->findChild<QPushButton*>("qaflHomeOpenSafety");
            QVERIFY(arSummary && arHeading && arOpenSafety);
            QTRY_COMPARE(arSummary->text(),
                         Qafl::Watchtower::attentionText(Qafl::Watchtower::analyze(arWidget->database()).uniqueAttention));

            QCOMPARE(arHomePage->layoutDirection(), Qt::RightToLeft);
            const int sidebarX = arHomeBtn->mapTo(&arWindow, QPoint(0, 0)).x();
            const int pageX = arHomePage->mapTo(&arWindow, QPoint(0, 0)).x();
            QVERIFY2(sidebarX > pageX, qPrintable(QStringLiteral("sidebarX=%1 pageX=%2").arg(sidebarX).arg(pageX)));
            QVERIFY(arOpenSafety->mapTo(&arWindow, QPoint(0, 0)).x() < arHeading->mapTo(&arWindow, QPoint(0, 0)).x());

            const auto arAttentionRows = arHomePage->findChildren<QAbstractButton*>("qaflHomeAttentionRow");
            QVERIFY(!arAttentionRows.isEmpty());
            for (auto* row : arAttentionRows) {
                QCOMPARE(row->layoutDirection(), Qt::RightToLeft);
            }

            auto* arRow = arHomePage->findChild<QWidget*>("qaflHomeRecentRow");
            QVERIFY(arRow);
            auto* arItem = arRow->findChild<QAbstractButton*>("qaflHomeRecentItem");
            auto* arCopyPassword = arRow->findChild<QWidget*>("qaflHomeRowCopyPassword");
            QVERIFY(arItem && arCopyPassword);
            arItem->setFocus();
            QCoreApplication::processEvents();
            QVERIFY(arCopyPassword->isVisible());
            QVERIFY(arCopyPassword->mapTo(&arWindow, QPoint(0, 0)).x() < arItem->mapTo(&arWindow, QPoint(0, 0)).x());
        }

        // 4. Classic theme has no Home button, Home page, or content stack.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        Entry* classicSelected = nullptr;
        auto classicDb = makeDemoVault("ClassicNoHome", classicSelected);
        auto* classicWidget = addOpenVault(classicWindow, classicDb);
        classicWindow.show();
        QCoreApplication::processEvents();
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflHome"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflHomePage"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflContentStack"));
    }

    void testItemTypeDetection()
    {
        auto db = makeVault("TypeDetection");
        auto* root = db->rootGroup();

        // 1. All 10 known Qafl type attributes map directly to their type table entry.
        const auto& types = Qafl::NewItem::itemTypes();
        QCOMPARE(int(types.size()), Qafl::NewItem::TypeCount);
        for (int i = 0; i < Qafl::NewItem::TypeCount; ++i) {
            auto* entry = addEntry(root, QStringLiteral("Tagged %1").arg(i), {}, {}, {}, {});
            entry->attributes()->set(QStringLiteral("Qafl type"), QString::fromLatin1(types[i].id));
            QCOMPARE(Qafl::NewItem::detectTypeIndex(entry), i);
            QCOMPARE(QByteArray(Qafl::NewItem::detectType(entry).id), QByteArray(types[i].id));
        }

        // Case-insensitive and trimmed attribute matching.
        auto* trimmedWifi = addEntry(root, QStringLiteral("Trimmed WiFi"), {}, {}, {}, {});
        trimmedWifi->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("  WiFi  "));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(trimmedWifi).id), QByteArray("wifi"));

        // 2. Unknown Qafl type falls back to untagged inference.
        auto* unknownNote = addEntry(root, QStringLiteral("Unknown Note"), {}, {}, {}, {});
        unknownNote->setNotes(QStringLiteral("Plain note text"));
        unknownNote->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("future-unknown-type"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(unknownNote).id), QByteArray("secure-note"));

        auto* unknownOther = addEntry(root, QStringLiteral("Unknown Other"), {}, {}, {}, {});
        unknownOther->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("future-unknown-type"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(unknownOther).id), QByteArray("login"));

        // 3. Protected "Qafl type" attribute is never read as a type; falls back to inference.
        auto* protectedType = addEntry(root, QStringLiteral("Protected Type"), {}, {}, {}, {});
        protectedType->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("card"), true);
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(protectedType).id), QByteArray("login"));

        // 4. Untagged legacy inference rules.
        auto* totpOnly = addEntry(root, QStringLiteral("TOTP Only"), {}, {}, {}, {});
        totpOnly->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(totpOnly).id), QByteArray("login"));

        auto* urlOnly = addEntry(root, QStringLiteral("URL Only"), {}, {}, QStringLiteral("https://example.invalid"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(urlOnly).id), QByteArray("login"));

        auto* userPass = addEntry(root, QStringLiteral("User+Pass"), QStringLiteral("u"), QStringLiteral("p"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(userPass).id), QByteArray("login"));

        auto* notesOnly = addEntry(root, QStringLiteral("Notes Only"), {}, {}, {}, {});
        notesOnly->setNotes(QStringLiteral("Only notes here."));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(notesOnly).id), QByteArray("secure-note"));

        auto* protectedNotesOnly = addEntry(root, QStringLiteral("Protected Notes Only"), {}, {}, {}, {});
        protectedNotesOnly->attributes()->set(EntryAttributes::NotesKey, QStringLiteral("Protected note"), true);
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(protectedNotesOnly).id), QByteArray("secure-note"));

        auto* notesWithTotp = addEntry(root, QStringLiteral("Notes+TOTP"), {}, {}, {}, {});
        notesWithTotp->setNotes(QStringLiteral("Has TOTP too."));
        notesWithTotp->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(notesWithTotp).id), QByteArray("login"));

        auto* userOnly = addEntry(root, QStringLiteral("User Only"), QStringLiteral("only-user"), {});
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(userOnly).id), QByteArray("login"));

        auto* passOnly = addEntry(root, QStringLiteral("Pass Only"), {}, QStringLiteral("only-pass"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(passOnly).id), QByteArray("login"));

        auto* userNotes = addEntry(root, QStringLiteral("User+Notes"), QStringLiteral("u"), {});
        userNotes->setNotes(QStringLiteral("With username"));
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(userNotes).id), QByteArray("login"));

        auto* emptyEntry = addEntry(root, QStringLiteral("Empty"), {}, {}, {}, {});
        QCOMPARE(QByteArray(Qafl::NewItem::detectType(emptyEntry).id), QByteArray("login"));

        // 5. Detection and counting are strictly read-only on entries and database.
        db->markAsClean();
        QVERIFY(!db->isModified());
        const auto counts = Qafl::NewItem::countByType(db.data());
        QVERIFY(!db->isModified());
        QVERIFY(!notesOnly->attributes()->contains(QStringLiteral("Qafl type")));
        QVERIFY(!userPass->attributes()->contains(QStringLiteral("Qafl type")));
        QCOMPARE(counts[0], 11); // 1 tagged login + 1 unknownOther + 1 protectedType + 8 inferred logins
        QCOMPARE(counts[1], 4);  // 1 tagged secure-note + 1 unknownNote + 2 inferred notes
        QCOMPARE(counts[5], 2);  // 1 tagged wifi + 1 trimmed wifi
    }

    void testSidebarSearchPresentation()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        Entry* entry = nullptr;
        Group* work = nullptr;
        Group* finance = nullptr;
        auto* database = addOpenVault(window, makeTypedVault("Sidebar Search", entry, work, finance));
        window.resize(1280, 800);
        window.show();
        window.activateWindow();
        QApplication::setActiveWindow(&window);

        auto* search = window.findChild<QLineEdit*>("searchEdit");
        auto* palette = window.findChild<QWidget*>("qaflCommandPalette");
        auto* banner = database->findChild<QLabel*>("SearchBanner");
        auto* title = database->findChild<QLabel*>("qaflListHeaderTitle");
        QVERIFY(search && palette && banner && title);

        const struct {
            const char* button;
            const char* title;
            int count;
        } views[] = {
            {"qaflAllItems", "All items", 9},
            {"qaflFavorites", "Favorites", 1},
            {"qaflCategory_card", "Card", 2},
        };
        for (const auto& view : views) {
            auto* button = database->findChild<QToolButton*>(view.button);
            QVERIFY(button);
            if (button->property("qaflCategoryType").isValid()) {
                database->findChild<QToolButton*>("qaflRailTabTypes")->click();
            }
            QTRY_VERIFY(button->isVisible());
            button->click();
            QTRY_COMPARE(title->accessibleName(), QStringLiteral("%1 · %2").arg(QLatin1String(view.title)).arg(view.count));
            QCOMPARE(Qafl::Cards::entryCount(database->entryView()), view.count);
            QVERIFY(search->text().isEmpty());
            QVERIFY(!search->placeholderText().isEmpty());
            QVERIFY(banner->isHidden());

            search->setFocus();
            QTest::keyClicks(search, "cedar");
            QTRY_VERIFY(palette->isVisible());
            QTest::keyClick(search, Qt::Key_Escape);
            QTest::keyClick(search, Qt::Key_Return);
            QTRY_COMPARE(database->getCurrentSearch(), QStringLiteral("cedar"));
            QCOMPARE(search->text(), QStringLiteral("cedar"));
            QCOMPARE(Qafl::Cards::entryCount(database->entryView()), 2);
            QVERIFY(banner->isVisible());

            QTest::keyClick(search, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(search, Qt::Key_Backspace);
            QTRY_VERIFY(button->isChecked());
            QCOMPARE(title->accessibleName(), QStringLiteral("%1 · %2").arg(QLatin1String(view.title)).arg(view.count));
            QCOMPARE(Qafl::Cards::entryCount(database->entryView()), view.count);
            QVERIFY(search->text().isEmpty());
            QVERIFY(banner->isHidden());
        }

        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        auto* second = addOpenVault(window, makeVault("Second Search Vault"));
        tabs->setCurrentIndex(tabs->indexOf(second));
        emit second->requestSearch(QStringLiteral("cedar"));
        QCOMPARE(search->text(), QStringLiteral("cedar"));
        tabs->setCurrentIndex(tabs->indexOf(database));
        QTRY_VERIFY(search->text().isEmpty());
        QCOMPARE(database->getCurrentSearch(), Qafl::Layout::typeQuery("card"));
        QCOMPARE(Qafl::Cards::entryCount(database->entryView()), 2);
        QVERIFY(banner->isHidden());
    }

    void testSidebarCategoriesAndHeaderFilter()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* primary = nullptr;
        Group* work = nullptr;
        Group* finance = nullptr;
        auto db = makeTypedVault("TypedVault", primary, work, finance, false);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* catHeader = dbWidget->findChild<QAbstractButton*>("qaflCategoriesHeader");
        auto* catList = dbWidget->findChild<QWidget*>("qaflCategoriesList");
        auto* foldersHeader = dbWidget->findChild<QLabel*>("qaflFoldersHeader");
        auto* allBtn = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* favBtn = dbWidget->findChild<QToolButton*>("qaflFavorites");
        auto* recycleBtn = dbWidget->findChild<QToolButton*>("qaflRecycleBin");
        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* headerTitle = dbWidget->findChild<QLabel*>("qaflListHeaderTitle");
        auto* typeFilterBtn = dbWidget->findChild<QToolButton*>("qaflTypeFilter");
        auto* typeFilterMenu = dbWidget->findChild<QMenu*>("qaflTypeFilterMenu");
        auto* view = dbWidget->entryView();
        QVERIFY(safety && catHeader && catList && foldersHeader && allBtn && favBtn && recycleBtn && homeBtn
                && headerTitle && typeFilterBtn && typeFilterMenu && view);

        // Types shows only non-empty, non-recycled categories.
        QVERIFY(catHeader->isHidden());
        dbWidget->findChild<QToolButton*>("qaflRailTabTypes")->click();
        QVERIFY(catHeader->isVisible());
        QVERIFY(catHeader->isChecked());
        QVERIFY(catList->isVisible());
        const auto yOf = [&](QWidget* w) { return w->mapTo(&window, QPoint(0, 0)).y(); };
        QVERIFY(yOf(safety) < yOf(catHeader));
        QVERIFY(yOf(catHeader) < yOf(catList));
        QVERIFY(foldersHeader->isHidden());

        auto* loginCat = dbWidget->findChild<QToolButton*>("qaflCategory_login");
        auto* noteCat = dbWidget->findChild<QToolButton*>("qaflCategory_secure-note");
        auto* cardCat = dbWidget->findChild<QToolButton*>("qaflCategory_card");
        auto* apiCat = dbWidget->findChild<QToolButton*>("qaflCategory_api-key");
        auto* wifiCat = dbWidget->findChild<QToolButton*>("qaflCategory_wifi");
        auto* passportCat = dbWidget->findChild<QToolButton*>("qaflCategory_passport");
        auto* identityCat = dbWidget->findChild<QToolButton*>("qaflCategory_identity");
        QVERIFY(loginCat && noteCat && cardCat && apiCat && wifiCat && passportCat && identityCat);

        QVERIFY(loginCat->isVisible());
        QVERIFY(noteCat->isVisible());
        QVERIFY(cardCat->isVisible());
        QVERIFY(apiCat->isVisible());
        QVERIFY(wifiCat->isVisible());
        // Passport exists only in Recycle Bin -> must stay hidden; Identity has 0 items -> hidden.
        QVERIFY(passportCat->isHidden());
        QVERIFY(identityCat->isHidden());
        const auto expectedCategoryA11y = [](const QString& name, int count) {
            return QCoreApplication::translate("Qafl::Shell", "%1, %n item(s)", nullptr, count).arg(name);
        };
        QCOMPARE(loginCat->accessibleName(), expectedCategoryA11y(QStringLiteral("Login"), 3));
        QCOMPARE(noteCat->accessibleName(), expectedCategoryA11y(QStringLiteral("Secure note"), 2));
        QCOMPARE(cardCat->accessibleName(), expectedCategoryA11y(QStringLiteral("Card"), 2));
        QCOMPARE(apiCat->accessibleName(), expectedCategoryA11y(QStringLiteral("API key"), 1));
        QCOMPARE(wifiCat->accessibleName(), expectedCategoryA11y(QStringLiteral("Wi-Fi"), 1));

        // 2. Collapse & expand Categories header persists in settings.
        catHeader->click();
        QCoreApplication::processEvents();
        QVERIFY(!catHeader->isChecked());
        QVERIFY(catList->isHidden());
        QCOMPARE(Qafl::Settings::categoriesExpanded(), false);

        catHeader->click();
        QCoreApplication::processEvents();
        QVERIFY(catHeader->isChecked());
        QVERIFY(catList->isVisible());
        QCOMPARE(Qafl::Settings::categoriesExpanded(), true);

        // 3. Selecting a category filters vault-wide (excluding Recycle Bin) and sets list header title.
        cardCat->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->getCurrentSearch(), Qafl::Layout::typeQuery("card"));
        QVERIFY(cardCat->isChecked());
        QVERIFY(!allBtn->isChecked());
        QCOMPARE(Qafl::Cards::entryCount(view), 2);
        QVERIFY(headerTitle->isVisible());
        QCOMPARE(headerTitle->accessibleName(), QStringLiteral("Card · 2"));
        QVERIFY(typeFilterBtn->isVisible());

        noteCat->click();
        QCoreApplication::processEvents();
        QCOMPARE(Qafl::Cards::entryCount(view), 2); // 1 tagged + 1 untagged legacy note
        QCOMPARE(headerTitle->accessibleName(), QStringLiteral("Secure note · 2"));

        // 4. All items shows the header type filter menu with non-empty counts; filters under Title & date sorts.
        allBtn->click();
        QCoreApplication::processEvents();
        QCOMPARE(Qafl::Cards::entryCount(view), 9);
        QVERIFY(headerTitle->isVisible());
        QCOMPARE(headerTitle->accessibleName(), QStringLiteral("All items · 9"));
        QVERIFY(typeFilterBtn->isVisible());
        QCOMPARE(typeFilterBtn->text(), QStringLiteral("Filter ▾"));
        QCOMPARE(typeFilterBtn->accessibleName(), QStringLiteral("Filter"));

        typeFilterBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(typeFilterMenu->isVisible());
        auto* cardAction = typeFilterMenu->findChild<QAction*>("qaflTypeFilterAction_card");
        auto* loginAction = typeFilterMenu->findChild<QAction*>("qaflTypeFilterAction_login");
        auto* passportAction = typeFilterMenu->findChild<QAction*>("qaflTypeFilterAction_passport");
        QVERIFY(cardAction && loginAction);
        QVERIFY(!passportAction);
        QCOMPARE(loginAction->text(), QStringLiteral("Login\t3"));
        QCOMPARE(cardAction->text(), QStringLiteral("Card\t2"));

        cardAction->trigger();
        typeFilterMenu->hide();
        QCoreApplication::processEvents();
        QCOMPARE(Qafl::Cards::entryCount(view), 2);
        QCOMPARE(typeFilterBtn->text(), QStringLiteral("Filter ▾"));
        QCOMPARE(typeFilterBtn->accessibleName(), QStringLiteral("Filter"));
        QVERIFY(Qafl::Cards::activeTypeFilter(view) != nullptr);

        // Date headers and sort keep working with the active type filter.
        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Modified);
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Cards::hasDateSections(view));
        QCOMPARE(Qafl::Cards::entryCount(view), 2);
        QVERIFY(view->model()->rowCount() > 2);
        QVERIFY(Qafl::Cards::isSectionHeader(view->model()->index(0, 0)));

        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Created);
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Cards::hasDateSections(view));
        QCOMPARE(Qafl::Cards::entryCount(view), 2);

        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Cards::hasDateSections(view));
        QCOMPARE(Qafl::Cards::entryCount(view), 2);

        // Attribute filters intersect with the selected type and render removable chips.
        auto* chips = dbWidget->findChild<QWidget*>("qaflFilterChips");
        QVERIFY(chips && chips->isVisible());
        typeFilterBtn->click();
        auto* expired = typeFilterMenu->findChild<QAction*>("qaflAttributeFilter_expired");
        QVERIFY(expired && expired->isCheckable());
        expired->trigger();
        typeFilterMenu->hide();
        QCOMPARE(Qafl::Cards::entryCount(view), 0);
        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Modified);
        QCOMPARE(Qafl::Cards::entryCount(view), 0);
        auto* expiredChip = chips->findChild<QToolButton*>("qaflFilterChip_expired");
        QVERIFY(expiredChip && expiredChip->isVisible());
        expiredChip->click();
        QCOMPARE(Qafl::Cards::entryCount(view), 2);
        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);

        primary->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        primary->setPassword(QStringLiteral("123"));
        chips->findChild<QToolButton*>("qaflFilterChip_type")->click();
        typeFilterBtn->click();
        auto* totp = typeFilterMenu->findChild<QAction*>("qaflAttributeFilter_totp");
        auto* weak = typeFilterMenu->findChild<QAction*>("qaflAttributeFilter_weak");
        QVERIFY(totp && weak && totp->isCheckable() && weak->isCheckable());
        totp->trigger();
        weak->trigger();
        typeFilterMenu->hide();
        QTRY_COMPARE(Qafl::Cards::entryCount(view), 1);
        QCOMPARE(view->entryFromIndex(view->model()->index(0, 0)), primary);
        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Created);
        QCOMPARE(Qafl::Cards::entryCount(view), 1);
        Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);

        // 5. Picking another sidebar entry resets the filters.
        favBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Cards::activeTypeFilter(view) == nullptr);
        QVERIFY(typeFilterBtn->isVisible());

        allBtn->click();
        QCoreApplication::processEvents();
        QCOMPARE(typeFilterBtn->text(), QStringLiteral("Filter ▾"));
        QCOMPARE(Qafl::Cards::entryCount(view), 9);

        // Folder filtering & reset when switching folders.
        dbWidget->endSearch();
        dbWidget->groupView()->setCurrentGroup(work);
        QCoreApplication::processEvents();
        QVERIFY(typeFilterBtn->isVisible());
        QCOMPARE(Qafl::Cards::entryCount(view), 3); // 1 legacy login + 1 wifi + 1 api-key
        typeFilterBtn->click();
        QCoreApplication::processEvents();
        auto* wifiAction = typeFilterMenu->findChild<QAction*>("qaflTypeFilterAction_wifi");
        auto* folderCardAction = typeFilterMenu->findChild<QAction*>("qaflTypeFilterAction_card");
        QVERIFY(wifiAction && !folderCardAction);
        QCOMPARE(wifiAction->text(), QStringLiteral("Wi-Fi\t1"));
        wifiAction->trigger();
        typeFilterMenu->hide();
        QCoreApplication::processEvents();
        QCOMPARE(Qafl::Cards::entryCount(view), 1);

        // Switching to Finance resets the filter back to All types.
        dbWidget->groupView()->setCurrentGroup(finance);
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Cards::activeTypeFilter(view) == nullptr);
        QCOMPARE(typeFilterBtn->text(), QStringLiteral("Filter ▾"));
        QCOMPARE(Qafl::Cards::entryCount(view), 1); // 1 card in Finance

        // Recycle Bin has its own list scope.
        recycleBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(typeFilterBtn->isVisible());

        // 6. Debounced refresh updates counts when entries are added or recycled.
        auto* addedPassport = addEntry(db->rootGroup(), QStringLiteral("New Passport"), {}, {}, {}, {});
        addedPassport->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("passport"));
        QTRY_VERIFY(passportCat->isVisible());
        QCOMPARE(passportCat->accessibleName(), expectedCategoryA11y(QStringLiteral("Passport"), 1));

        addedPassport->setGroup(db->metadata()->recycleBin());
        QTRY_VERIFY(passportCat->isHidden());

        // 7. Empty vault hides the Categories section completely.
        auto emptyDb = makeVault("EmptyTypedVault", true, false);
        auto* emptyWidget = addOpenVault(window, emptyDb);
        emptyWidget->findChild<QToolButton*>("qaflRailTabTypes")->click();
        QCoreApplication::processEvents();
        auto* emptyCatHeader = emptyWidget->findChild<QAbstractButton*>("qaflCategoriesHeader");
        auto* emptyCatList = emptyWidget->findChild<QWidget*>("qaflCategoriesList");
        QVERIFY(emptyCatHeader && emptyCatList);
        QVERIFY(emptyCatHeader->isHidden());
        QVERIFY(emptyCatList->isHidden());
    }

    void testAllItemsWildcardRespectsScope()
    {
        const auto database = makeVault("WildcardScope");
        auto* root = database->rootGroup();
        auto* work = new Group();
        work->setName("Work");
        work->setParent(root);
        work->setSearchingEnabled(Group::Disable);
        auto* finance = new Group();
        finance->setName("Finance");
        finance->setParent(root);
        auto* selected = addEntry(root, "Visible", "fixture");
        auto* unavailable = addEntry(work, "Excluded", "fixture");
        auto* recycled = addEntry(finance, "Removed", "fixture");
        addEntry(finance, "Scoped", "fixture");
        database->recycleEntry(recycled);

        EntrySearcher legacy;
        for (auto* scope : {root, work, finance}) {
            auto expected = legacy.search("*", scope);
            expected.removeIf([](const Entry* entry) { return entry->isRecycled(); });
            const auto actual = Qafl::Layout::searchEntries(&legacy, "  *  ", scope, root);
            QCOMPARE(actual, expected);
            QVERIFY(!actual.contains(unavailable));
            QVERIFY(!actual.contains(recycled));
        }
        QVERIFY(Qafl::Layout::searchEntries(&legacy, "*", root, root).contains(selected));
    }

    void testTypesKeyboardRtlSecretsClassic()
    {
        // 1. Keyboard navigation (Up/Down + Tab + Enter/Space) and secret-token confinement.
        {
            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.resize(1280, 800);
            Entry* primary = nullptr;
            Group* work = nullptr;
            Group* finance = nullptr;
            auto db = makeTypedVault("KeyboardSecretsVault", primary, work, finance, false);

            const QString secretPass = QStringLiteral("QAFL_SECRET_PASS_9182");
            const QString secretNote = QStringLiteral("QAFL_SECRET_NOTE_7364");
            const QString secretProtAttr = QStringLiteral("QAFL_SECRET_PROT_ATTR_5541");
            const QString secretProtType = QStringLiteral("QAFL_SECRET_PROT_TYPE_3319");
            const QString secretTotpSeed = QStringLiteral("JBSWY3DPEHPK3PXP");

            auto* secretEntry = addEntry(db->rootGroup(), QStringLiteral("Secret Vault Item"), QStringLiteral("user"), secretPass);
            secretEntry->setNotes(secretNote);
            secretEntry->attributes()->set(QStringLiteral("SecretCustom"), secretProtAttr, true);
            secretEntry->attributes()->set(QStringLiteral("Qafl type"), secretProtType, true);
            secretEntry->setTotp(Totp::createSettings(secretTotpSeed));
            const QString secretTotpCode = secretEntry->totp();
            QVERIFY(!secretTotpCode.isEmpty());
            db->markAsClean();

            auto* dbWidget = addOpenVault(window, db);
            window.show();
            window.raise();
            window.activateWindow();
            if (!window.isActiveWindow() && !QTest::qWaitForWindowActive(&window, 1000)) {
                QApplication::setActiveWindow(&window);
            }
            QCoreApplication::processEvents();

            auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
            auto* catHeader = dbWidget->findChild<QAbstractButton*>("qaflCategoriesHeader");
            auto* loginCat = dbWidget->findChild<QToolButton*>("qaflCategory_login");
            auto* noteCat = dbWidget->findChild<QToolButton*>("qaflCategory_secure-note");
            auto* cardCat = dbWidget->findChild<QToolButton*>("qaflCategory_card");
            auto* allBtn = dbWidget->findChild<QToolButton*>("qaflAllItems");
            auto* typeFilterBtn = dbWidget->findChild<QToolButton*>("qaflTypeFilter");
            auto* typeFilterMenu = dbWidget->findChild<QMenu*>("qaflTypeFilterMenu");
            auto* sortBar = dbWidget->findChild<QWidget*>("qaflCardSortBar");
            QVERIFY(safety && catHeader && loginCat && noteCat && cardCat && allBtn && typeFilterBtn && typeFilterMenu
                    && sortBar);
            dbWidget->findChild<QToolButton*>("qaflRailTabTypes")->click();

            // Arrow navigation from Safety check -> Categories header -> Login -> Secure note -> Card.
            safety->setFocus();
            QCoreApplication::processEvents();
            QTest::keyClick(safety, Qt::Key_Down);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(catHeader));

            QTest::keyClick(catHeader, Qt::Key_Down);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(loginCat));

            QTest::keyClick(loginCat, Qt::Key_Down);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(noteCat));

            QTest::keyClick(noteCat, Qt::Key_Up);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(loginCat));

            // Space collapses Categories; Down skips the hidden rows and reaches the footer.
            catHeader->setFocus();
            QCoreApplication::processEvents();
            QTest::keyClick(catHeader, Qt::Key_Space);
            QCoreApplication::processEvents();
            QVERIFY(!catHeader->isChecked());
            QTest::keyClick(catHeader, Qt::Key_Down);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), dbWidget->findChild<QWidget*>("qaflRecycleBin"));

            // Re-expand and activate a category with Return.
            catHeader->setFocus();
            QCoreApplication::processEvents();
            QTest::keyClick(catHeader, Qt::Key_Space);
            QCoreApplication::processEvents();
            QVERIFY(catHeader->isChecked());
            cardCat->setFocus();
            QCoreApplication::processEvents();
            QTest::keyClick(cardCat, Qt::Key_Return);
            QCoreApplication::processEvents();
            QCOMPARE(dbWidget->getCurrentSearch(), Qafl::Layout::typeQuery("card"));

            // Tab order includes Categories header, visible categories, and qaflTypeFilter.
            allBtn->click();
            QCoreApplication::processEvents();
            safety->setFocus();
            QCoreApplication::processEvents();
            bool sawCatHeader = false;
            bool sawLoginCat = false;
            bool sawTypeFilter = false;
            for (int step = 0; step < 20; ++step) {
                QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
                QCoreApplication::processEvents();
                QWidget* focused = QApplication::focusWidget();
                if (focused == catHeader) {
                    sawCatHeader = true;
                } else if (focused == loginCat) {
                    QVERIFY(sawCatHeader);
                    sawLoginCat = true;
                } else if (focused == typeFilterBtn) {
                    QVERIFY(sawLoginCat);
                    sawTypeFilter = true;
                    break;
                }
            }
            QVERIFY(sawCatHeader);
            QVERIFY(sawLoginCat);
            QVERIFY(sawTypeFilter);

            // Return on qaflTypeFilter opens the menu.
            typeFilterBtn->setFocus();
            QCoreApplication::processEvents();
            QTest::keyClick(typeFilterBtn, Qt::Key_Return);
            QCoreApplication::processEvents();
            QVERIFY(typeFilterMenu->isVisible());

            // Secret confinement: no planted secret appears in any category, header bar, or menu text/tooltip/a11y.
            QStringList allVisibleMeta = collectWidgetTexts(catHeader);
            allVisibleMeta.append(collectWidgetTexts(dbWidget->findChild<QWidget*>("qaflCategoriesList")));
            allVisibleMeta.append(collectWidgetTexts(sortBar));
            allVisibleMeta.append(collectWidgetTexts(typeFilterMenu));
            allVisibleMeta.append(collectActionTexts(typeFilterMenu));
            const QString combined = allVisibleMeta.join(QLatin1Char('\n'));
            for (const QString& token : {secretPass, secretNote, secretProtAttr, secretProtType, secretTotpSeed, secretTotpCode}) {
                QVERIFY2(!combined.contains(token), qPrintable(QStringLiteral("Leaked secret token: ") + token));
            }
            typeFilterMenu->hide();
        }

        // 2. Arabic RTL mirroring and all 6 Arabic plural forms.
        {
            const auto translators = installTestLanguage("ar");
            kpxcApp->applyTheme();
            QCOMPARE(QApplication::layoutDirection(), Qt::RightToLeft);

            // Verify all 6 Arabic plural forms via QCoreApplication::translate.
            const QString sampleType = QStringLiteral("بطاقة");
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "%1, %n item(s)", nullptr, 0).arg(sampleType),
                     QStringLiteral("بطاقة، لا توجد عناصر"));
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "%1, %n item(s)", nullptr, 1).arg(sampleType),
                     QStringLiteral("بطاقة، عنصر واحد"));
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "%1, %n item(s)", nullptr, 2).arg(sampleType),
                     QStringLiteral("بطاقة، عنصران"));
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "%1, %n item(s)", nullptr, 3).arg(sampleType),
                     QStringLiteral("بطاقة، 3 عناصر"));
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "%1, %n item(s)", nullptr, 11).arg(sampleType),
                     QStringLiteral("بطاقة، 11 عنصرًا"));
            QCOMPARE(QCoreApplication::translate("Qafl::Shell", "%1, %n item(s)", nullptr, 100).arg(sampleType),
                     QStringLiteral("بطاقة، 100 عنصر"));

            auto& arWindow = createWindow();
            const auto hideAr = qScopeGuard([&] { arWindow.hide(); });
            arWindow.resize(1280, 800);
            Entry* arPrimary = nullptr;
            Group* arWork = nullptr;
            Group* arFinance = nullptr;
            auto arDb = makeTypedVault(QStringLiteral("الخزنة الشخصية"), arPrimary, arWork, arFinance, true);
            auto* arWidget = addOpenVault(arWindow, arDb);
            arWindow.show();
            QCoreApplication::processEvents();

            auto* arCatHeader = arWidget->findChild<QAbstractButton*>("qaflCategoriesHeader");
            auto* arLoginCat = arWidget->findChild<QToolButton*>("qaflCategory_login");
            auto* arAllBtn = arWidget->findChild<QToolButton*>("qaflAllItems");
            auto* arSortBtn = arWidget->findChild<QToolButton*>("qaflCardSort");
            auto* arTypeBtn = arWidget->findChild<QToolButton*>("qaflTypeFilter");
            auto* arTypeMenu = arWidget->findChild<QMenu*>("qaflTypeFilterMenu");
            QVERIFY(arCatHeader && arLoginCat && arAllBtn && arSortBtn && arTypeBtn && arTypeMenu);

            arWidget->findChild<QToolButton*>("qaflRailTabTypes")->click();
            arAllBtn->click();
            QCoreApplication::processEvents();
            QCOMPARE(arCatHeader->text(), QStringLiteral("الفئات"));
            QCOMPARE(arTypeBtn->text(), EntryView::tr("Filter ▾"));
            QVERIFY(arLoginCat->accessibleName().contains(QStringLiteral("3 عناصر")));

            // RTL layout: sidebar on right of entry list; typeFilter button sits left of sort button in RTL header.
            const int catX = arCatHeader->mapTo(&arWindow, QPoint(0, 0)).x();
            const int listX = arWidget->entryView()->mapTo(&arWindow, QPoint(0, 0)).x();
            QVERIFY2(catX > listX, qPrintable(QStringLiteral("catX=%1 listX=%2").arg(catX).arg(listX)));
            const int sortX = arSortBtn->mapTo(&arWindow, QPoint(0, 0)).x();
            const int typeX = arTypeBtn->mapTo(&arWindow, QPoint(0, 0)).x();
            QVERIFY2(typeX < sortX, qPrintable(QStringLiteral("typeX=%1 sortX=%2").arg(typeX).arg(sortX)));

            arTypeBtn->click();
            QCoreApplication::processEvents();
            QCOMPARE(arTypeMenu->layoutDirection(), Qt::RightToLeft);
            arTypeMenu->hide();
        }

        // 3. Classic theme stays unchanged: no Categories widgets or type filter button.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        QVERIFY(!Qafl::isActive());
        QVERIFY(Qafl::Layout::typeFromQuery(Qafl::Layout::typeQuery("login")) == nullptr);
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        Entry* classicPrimary = nullptr;
        Group* classicWork = nullptr;
        Group* classicFinance = nullptr;
        auto classicDb = makeTypedVault("ClassicTypes", classicPrimary, classicWork, classicFinance, false);
        auto* classicWidget = addOpenVault(classicWindow, classicDb);
        classicWindow.show();
        QCoreApplication::processEvents();
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflCategoriesHeader"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflCategoriesList"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflCategory_login"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflTypeFilter"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflListHeaderTitle"));
    }

    void testHomeSafetyAttention()
    {
        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 10, 0, 0));

        const QString reusedSecret = QStringLiteral("TKNringReusedPw71#Zq9!mK4$");
        const QString strongSecret = QStringLiteral("TKNringStrongPw93#vR2!xW8$");
        const QString notesSecret = QStringLiteral("TKNringNotesSecret82");

        // Build a vault with known weak + reused passwords and planted secret tokens.
        auto seedDb = makeVault("HomeRingVault", true);
        auto* root = seedDb->rootGroup();
        const QString weakSecret = QStringLiteral("qwerty123");
        auto* weakEntrySeed = addEntry(root, QStringLiteral("Weak Portal"), QStringLiteral("sam"), weakSecret);
        weakEntrySeed->setNotes(notesSecret);
        auto* reusedA = addEntry(root, QStringLiteral("Shared Bank"), QStringLiteral("sam"), reusedSecret);
        reusedA->setNotes(notesSecret);
        addEntry(root, QStringLiteral("Shared Backup"), QStringLiteral("sam"), reusedSecret);
        addEntry(root, QStringLiteral("Strong Cloud"), QStringLiteral("sam"), strongSecret);
        addEntry(root, QStringLiteral("Strong Mail"), QStringLiteral("sam"), QStringLiteral("TKNringMailPw47#hJ5!nC9$"));

        const QString vaultPath = m_configDir.filePath("home-ring-unlock.kdbx");
        QVERIFY(seedDb->saveAs(vaultPath));

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        window.show();
        QCoreApplication::processEvents();

        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(tabs);
        auto* dbWidget = new DatabaseWidget(vaultPath, tabs);
        tabs->addDatabaseTab(dbWidget);
        QCoreApplication::processEvents();
        QVERIFY(dbWidget->isLocked());

        // Home is already visible when unlock returns, with the analysis still pending.
        dbWidget->performUnlockDatabase(QStringLiteral("shell-test"));
        QVERIFY(!dbWidget->isLocked());
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));

        auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
        auto* heading = homePage ? homePage->findChild<QLabel*>("qaflHomeSafetyHeading") : nullptr;
        auto* summary = homePage ? homePage->findChild<QLabel*>("qaflHomeSafetySummary") : nullptr;
        auto* openSafety = homePage ? homePage->findChild<QPushButton*>("qaflHomeOpenSafety") : nullptr;
        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* allBtn = dbWidget->findChild<QToolButton*>("qaflAllItems");
        QVERIFY(homePage && heading && summary && openSafety && homeBtn && allBtn);

        QCOMPARE(summary->text(), QStringLiteral("Checking your vault…"));
        QVERIFY(!homePage->findChild<QWidget*>("qaflHomeSafetyRing"));

        // Compare the deferred result directly against Watchtower::analyze.
        const auto expected = Qafl::Watchtower::analyze(dbWidget->database());
        QVERIFY(expected.count(Qafl::Watchtower::Category::Weak) >= 1);
        QVERIFY(expected.count(Qafl::Watchtower::Category::Reused) >= 2);
        QVERIFY(expected.uniqueAttention >= 2);

        QTRY_COMPARE(summary->text(), Qafl::Watchtower::attentionText(expected.uniqueAttention));
        QCOMPARE(heading->text(), QStringLiteral("Needs attention"));
        const auto attentionRowsNow = homePage->findChildren<QAbstractButton*>("qaflHomeAttentionRow");
        QVERIFY(!attentionRowsNow.isEmpty());
        QVERIFY(attentionRowsNow.size() <= Qafl::Home::MaxAttentionRows);
        QVERIFY(attentionRowsNow.at(0)->text().contains(QStringLiteral("weak or reused passwords")));
        QVERIFY(!summary->grab().isNull());

        QVERIFY(heading->mapTo(&window, QPoint(0, 0)).x() < openSafety->mapTo(&window, QPoint(0, 0)).x());

        // Navigating away and back while unmodified reuses the cached result immediately.
        allBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        homeBtn->click();
        QCOMPARE(summary->text(), Qafl::Watchtower::attentionText(expected.uniqueAttention));

        // Opening Safety check reuses the shared report cache for the unmodified database.
        openSafety->click();
        QCoreApplication::processEvents();
        auto* watchtower = dbWidget->findChild<Qafl::Watchtower::Widget*>("qaflWatchtower");
        QVERIFY(watchtower && watchtower->isVisible());
        QTRY_VERIFY(watchtower->isLoaded());
        QCOMPARE(watchtower->report().uniqueAttention, expected.uniqueAttention);
        QCOMPARE(watchtower->report().attention, expected.attention);
        homeBtn->click();
        QCoreApplication::processEvents();

        // Clicking the passwords attention row opens Safety Check as well.
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        const auto passwordRows = homePage->findChildren<QAbstractButton*>("qaflHomeAttentionRow");
        QVERIFY(!passwordRows.isEmpty());
        passwordRows.first()->click();
        QCoreApplication::processEvents();
        QVERIFY(watchtower && watchtower->isVisible());
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));

        // Secret safety: no planted password or note token may appear in any Home text, tooltip, or accessible text.
        const QStringList homeTexts = collectWidgetTexts(homePage);
        QVERIFY(!homeTexts.isEmpty());
        for (const QString& text : homeTexts) {
            for (const QString& secret : {reusedSecret, strongSecret, notesSecret, weakSecret}) {
                QVERIFY2(!text.contains(secret, Qt::CaseInsensitive),
                         qPrintable(QStringLiteral("Home Safety Check leaked %1 in %2").arg(secret, text)));
            }
        }

        // Updating a password refreshes the count after the 500 ms debounce.
        Entry* weakEntry = nullptr;
        for (Entry* entry : dbWidget->database()->rootGroup()->entriesRecursive()) {
            if (entry->title() == QStringLiteral("Weak Portal")) {
                weakEntry = entry;
                break;
            }
        }
        QVERIFY(weakEntry);
        weakEntry->beginUpdate();
        weakEntry->setPassword(QStringLiteral("TKNringFixedPw58#tY6!qB3$"));
        weakEntry->endUpdate();

        const auto updated = Qafl::Watchtower::analyze(dbWidget->database());
        QVERIFY(updated.uniqueAttention < expected.uniqueAttention);
        QTRY_COMPARE(summary->text(), Qafl::Watchtower::attentionText(updated.uniqueAttention));
        dbWidget->database()->markAsClean();

        // RTL mirroring in Arabic.
        {
            const auto translators = installTestLanguage("ar");
            kpxcApp->applyTheme();

            auto& arWindow = createWindow();
            const auto hideAr = qScopeGuard([&] { arWindow.hide(); });
            arWindow.resize(1280, 800);
            Entry* arSelected = nullptr;
            auto arDb = makeDemoVault(QStringLiteral("الخزنة الشخصية"), arSelected, true);
            auto* arWidget = addOpenVault(arWindow, arDb);
            arWindow.show();
            QCoreApplication::processEvents();

            auto* arHomeBtn = arWidget->findChild<QToolButton*>("qaflHome");
            auto* arHomePage = arWidget->findChild<QWidget*>("qaflHomePage");
            QVERIFY(arHomeBtn && arHomePage);
            arHomeBtn->click();

            auto* arSummary = arHomePage->findChild<QLabel*>("qaflHomeSafetySummary");
            auto* arHeading = arHomePage->findChild<QLabel*>("qaflHomeSafetyHeading");
            auto* arOpenSafety = arHomePage->findChild<QPushButton*>("qaflHomeOpenSafety");
            QVERIFY(arSummary && arHeading && arOpenSafety);

            const auto arExpected = Qafl::Watchtower::analyze(arDb);
            QTRY_COMPARE(arSummary->text(), Qafl::Watchtower::attentionText(arExpected.uniqueAttention));
            QCOMPARE(arHeading->layoutDirection(), Qt::RightToLeft);
            QVERIFY(arOpenSafety->mapTo(&arWindow, QPoint(0, 0)).x() < arHeading->mapTo(&arWindow, QPoint(0, 0)).x());
        }
    }

    void testTopBarThemeSubmenuAndPalette()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault("ThemeVault", selected);
        addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        for (const auto* name :
             {"qaflThemeSwitcher", "qaflThemeLight", "qaflThemeDark", "qaflThemeAuto", "qaflThemeCycle"}) {
            QVERIFY2(!window.findChild<QWidget*>(QLatin1String(name)), name);
        }

        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        auto* themeMenu = window.findChild<QMenu*>("qaflMoreThemeMenu");
        QVERIFY(moreMenu && themeMenu);
        QVERIFY(moreMenu->actions().contains(themeMenu->menuAction()));
        QCOMPARE(themeMenu->title(), QStringLiteral("Theme"));
        auto* lightAction = window.findChild<QAction*>("qaflMoreThemeLight");
        auto* darkAction = window.findChild<QAction*>("qaflMoreThemeDark");
        auto* autoAction = window.findChild<QAction*>("qaflMoreThemeAuto");
        QVERIFY(lightAction && darkAction && autoAction);
        QVERIFY(lightAction->isCheckable() && darkAction->isCheckable() && autoAction->isCheckable());
        QCOMPARE(lightAction->text(), QStringLiteral("Light"));
        QCOMPARE(darkAction->text(), QStringLiteral("Dark"));
        QCOMPARE(autoAction->text(), QStringLiteral("Match Windows"));

        darkAction->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("dark"));
        QVERIFY(Qafl::isDark());
        QVERIFY(darkAction->isChecked());

        // The command palette theme command switches back to light.
        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow()) {
            QApplication::setActiveWindow(&window);
        }
        auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        auto* results = window.findChild<QListView*>("qaflCommandResults");
        QVERIFY(switcher && searchEdit && results);
        switcher->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(switcher, Qt::Key_K, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(searchEdit->hasFocus());
        QTest::keyClicks(searchEdit, QStringLiteral(">theme"));
        QTRY_VERIFY(results->model() && results->model()->rowCount() > 0);
        int themeRow = -1;
        for (int row = 0; row < results->model()->rowCount(); ++row) {
            if (results->model()->index(row, 0).data().toString() == QStringLiteral("Switch to light theme")) {
                themeRow = row;
            }
        }
        QVERIFY(themeRow >= 0);
        results->setCurrentIndex(results->model()->index(themeRow, 0));
        QTest::keyClick(searchEdit, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("light"));
        QVERIFY(!Qafl::isDark());
        QVERIFY(lightAction->isChecked());

        autoAction->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(config()->get(Config::GUI_ApplicationTheme).toString(), QStringLiteral("auto"));
        QVERIFY(autoAction->isChecked());
    }

    void testHomeAndPreviewResizeSweep()
    {
        // Regression test for the stack-overflow resize loop seen on Windows CI: a
        // widgetResizable scroll body was resized alternately between two sizes because
        // its minimum width depended on its current width (preview password-row buttons
        // switching text/icon-only). Count body resizes per layout pass over a size sweep;
        // the counter breaks the recursion (by swallowing the resize) so a failure is
        // reported cleanly instead of overflowing the stack.
        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 10, 0, 0));
        const auto restoreZoom = qScopeGuard([] { Qafl::Settings::setUiZoomPercent(100); });
        Q_UNUSED(restoreZoom);

        auto seedDb = makeVault("HomeSweepVault", true);
        auto* root = seedDb->rootGroup();
        addEntry(root, QStringLiteral("Weak Portal"), QStringLiteral("sam"), QStringLiteral("qwerty123"));
        addEntry(root, QStringLiteral("Shared Bank"), QStringLiteral("sam"), QStringLiteral("TKNringReusedPw71#Zq9!mK4$"));
        addEntry(root, QStringLiteral("Shared Backup"), QStringLiteral("sam"), QStringLiteral("TKNringReusedPw71#Zq9!mK4$"));
        addEntry(root, QStringLiteral("Strong Cloud"), QStringLiteral("sam"), QStringLiteral("TKNringStrongPw93#vR2!xW8$"));
        addEntry(root, QStringLiteral("Strong Mail"), QStringLiteral("sam"), QStringLiteral("TKNringMailPw47#hJ5!nC9$"));
        const QString vaultPath = m_configDir.filePath("home-sweep.kdbx");
        QVERIFY(seedDb->saveAs(vaultPath));

        struct ResizeCounter final : public QObject
        {
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (bodies.contains(watched) && event->type() == QEvent::Resize) {
                    ++count;
                    if (sizes.size() < 40) {
                        sizes.append(static_cast<QResizeEvent*>(event)->size());
                    }
                    if (count > limit) {
                        tripped = true;
                        return true;
                    }
                }
                return QObject::eventFilter(watched, event);
            }
            void reset()
            {
                count = 0;
                tripped = false;
                sizes.clear();
            }
            QList<QObject*> bodies;
            int count = 0;
            int limit = 20;
            bool tripped = false;
            QList<QSize> sizes;
        };
        ResizeCounter counter;

        const auto unlockAndCollectBodies = [&counter, &vaultPath](DatabaseTabWidget* tabs,
                                                                  DatabaseWidget*& dbWidgetOut) {
            auto* dbWidget = new DatabaseWidget(vaultPath, tabs);
            tabs->addDatabaseTab(dbWidget);
            QCoreApplication::processEvents();
            dbWidget->performUnlockDatabase(QStringLiteral("shell-test"));
            dbWidgetOut = dbWidget;
            counter.bodies.clear();
            for (const auto* name : {"qaflHomeBody", "entryGeneralWidget", "groupGeneralWidget"}) {
                if (auto* body = dbWidget->findChild<QWidget*>(QLatin1String(name))) {
                    counter.bodies.append(body);
                    body->installEventFilter(&counter);
                }
            }
            counter.reset();
            auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
            auto* summary = homePage ? homePage->findChild<QLabel*>("qaflHomeSafetySummary") : nullptr;
            for (int i = 0; summary && i < 200 && summary->text() == QStringLiteral("Checking your vault…");
                 ++i) {
                QCoreApplication::processEvents();
                QTest::qWait(5);
            }
            QCoreApplication::processEvents();
        };

        QString firstFailure;
        for (const int zoom : {100, 125, 150}) {
            Qafl::Settings::setUiZoomPercent(zoom);
            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            Q_UNUSED(hideWindow);
            window.resize(1280, 800);
            window.show();
            QCoreApplication::processEvents();
            auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
            QVERIFY(tabs);

            DatabaseWidget* dbWidget = nullptr;
            unlockAndCollectBodies(tabs, dbWidget);
            QVERIFY(dbWidget && !dbWidget->isLocked());
            QVERIFY(!counter.bodies.isEmpty());

            const int widthStep = zoom == 100 ? 25 : 50;
            const int heightStep = zoom == 100 ? 25 : 50;
            for (int w = 900; w <= 1600 && firstFailure.isEmpty(); w += widthStep) {
                for (int h = 500; h <= 1000; h += heightStep) {
                    counter.reset();
                    window.resize(w, h);
                    QCoreApplication::processEvents();
                    QCoreApplication::processEvents();
                    if (counter.tripped || counter.count > counter.limit) {
                        QStringList sizeTexts;
                        for (const auto& countedSize : counter.sizes) {
                            sizeTexts.append(
                                QStringLiteral("%1x%2").arg(countedSize.width()).arg(countedSize.height()));
                        }
                        firstFailure = QStringLiteral("zoom=%1 w=%2 h=%3 resizes=%4 sizes=%5")
                                           .arg(zoom)
                                           .arg(w)
                                           .arg(h)
                                           .arg(counter.count)
                                           .arg(sizeTexts.join(QLatin1Char(',')));
                        for (auto* watched : counter.bodies) {
                            if (auto* body = qobject_cast<QWidget*>(watched)) {
                                if (body->layout()) {
                                    body->layout()->activate();
                                }
                            }
                        }
                        QCoreApplication::processEvents();
                        break;
                    }
                }
            }
            if (!firstFailure.isEmpty()) {
                break;
            }

            // Also unlock fresh (locked tab, window shown) at the sizes where the
            // original crash reproduced, not only resize an unlocked window.
            if (zoom == 100) {
                for (const auto size : {QSize(1000, 600), QSize(1100, 700), QSize(900, 900)}) {
                    counter.bodies.clear();
                    delete dbWidget;
                    dbWidget = nullptr;
                    QCoreApplication::processEvents();
                    window.resize(size);
                    window.show();
                    QCoreApplication::processEvents();
                    unlockAndCollectBodies(tabs, dbWidget);
                    QVERIFY(dbWidget && !dbWidget->isLocked());
                    if (counter.tripped || counter.count > counter.limit) {
                        firstFailure = QStringLiteral("unlock zoom=%1 w=%2 h=%3 resizes=%4")
                                           .arg(zoom)
                                           .arg(size.width())
                                           .arg(size.height())
                                           .arg(counter.count);
                        break;
                    }
                }
            }
            window.hide();
        }
        QVERIFY2(firstFailure.isEmpty(), qPrintable(firstFailure));
    }

    void testKeyboardShortcutsOverlay()
    {
        // Synthetic Qt keystrokes do not reset the Windows runner's idle
        // clock. This test exercises shortcuts, not locking on OS inactivity.
        config()->set(Config::Security_LockDatabaseIdle, false);
        // Pure token splitting checks (including macOS NativeText symbols and literal '+' keys).
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl+Shift+U")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("U")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl+/")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("/")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl+,")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral(",")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl++")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("+")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Del")),
                 (QStringList{QStringLiteral("Del")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("\u21e7\u2318U")),
                 (QStringList{QStringLiteral("\u21e7"), QStringLiteral("\u2318"), QStringLiteral("U")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("\u2318/")),
                 (QStringList{QStringLiteral("\u2318"), QStringLiteral("/")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("\u2318+")),
                 (QStringList{QStringLiteral("\u2318"), QStringLiteral("+")}));

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* selected = nullptr;
        auto db = makeDemoVault("ShortcutsVault", selected);
        selected->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        db->markAsClean();
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow() && !QTest::qWaitForWindowActive(&window, 1000)) {
            QApplication::setActiveWindow(&window);
        }
        // Leave Home so entryView can receive focus and selection.
        dbWidget->findChild<QToolButton*>("qaflAllItems")->click();
        QCoreApplication::processEvents();
        dbWidget->entryView()->setCurrentEntry(selected);
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();

        auto* overlay = window.findChild<QWidget*>("qaflShortcutsOverlay");
        QVERIFY(overlay);
        QVERIFY(!overlay->isVisible());
        auto* card = overlay->findChild<QWidget*>("qaflShortcutsCard");
        auto* title = overlay->findChild<QLabel*>("qaflShortcutsTitle");
        auto* search = overlay->findChild<QLineEdit*>("qaflShortcutsSearch");
        auto* list = overlay->findChild<QListView*>("qaflShortcutsList");
        auto* empty = overlay->findChild<QLabel*>("qaflShortcutsEmpty");
        QVERIFY(card && title && search && list && empty);
        QVERIFY(!overlay->graphicsEffect());
        QVERIFY(!card->graphicsEffect());

        auto findRowById = [list](const QString& id) {
            const auto* model = list->model();
            for (int r = 0; r < model->rowCount(); ++r) {
                const auto idx = model->index(r, 0);
                if (idx.data(Qafl::Shortcuts::ActionIdRole).toString() == id) {
                    return idx;
                }
            }
            return QModelIndex();
        };

        auto rowLabels = [list] {
            QStringList labels;
            const auto* model = list->model();
            for (int r = 0; r < model->rowCount(); ++r) {
                labels.append(model->index(r, 0).data(Qt::DisplayRole).toString());
            }
            return labels;
        };

        // 1. Opens with Ctrl+/, centered 640 px over main window, and Esc closes and returns focus.
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dbWidget->entryView()));
        auto* keyboardAction = window.findChild<QAction*>("actionKeyboardShortcuts");
        QVERIFY(keyboardAction && keyboardAction->isEnabled());
        QCOMPARE(keyboardAction->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Slash));
        QSignalSpy keyboardTriggered(keyboardAction, &QAction::triggered);
        QTest::keyClick(dbWidget->entryView(), Qt::Key_Slash, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QCOMPARE(keyboardTriggered.count(), 1);
        QVERIFY(overlay->isVisible());
        QCOMPARE(title->text(), QStringLiteral("Keyboard shortcuts"));
        QCOMPARE(card->width(), 640);
        const QPoint cardCenter = card->mapToGlobal(card->rect().center());
        const QPoint windowCenter = window.mapToGlobal(window.rect().center());
        QVERIFY2(qAbs(cardCenter.x() - windowCenter.x()) <= 2,
                 qPrintable(QStringLiteral("cardCenter.x=%1 windowCenter.x=%2").arg(cardCenter.x()).arg(windowCenter.x())));
        QVERIFY2(qAbs(cardCenter.y() - windowCenter.y()) <= 2,
                 qPrintable(QStringLiteral("cardCenter.y=%1 windowCenter.y=%2").arg(cardCenter.y()).arg(windowCenter.y())));
        QVERIFY(search->hasFocus());
        QVERIFY(!overlay->findChild<QAbstractAnimation*>("qaflWindowFade"));
        QCOMPARE(overlay->windowOpacity(), 1.0);

        // Groups and rows present; Password generator (no default shortcut) is hidden.
        const auto labels = rowLabels();
        for (const QString& expected : {QStringLiteral("Items"),
                                        QStringLiteral("New item"),
                                        QStringLiteral("Edit"),
                                        QStringLiteral("Delete"),
                                        QStringLiteral("Copy username"),
                                        QStringLiteral("Copy password"),
                                        QStringLiteral("Copy one-time code"),
                                        QStringLiteral("Open URL"),
                                        QStringLiteral("Auto-Type"),
                                        QStringLiteral("Vault"),
                                        QStringLiteral("Lock"),
                                        QStringLiteral("Search"),
                                        QStringLiteral("Command palette"),
                                        QStringLiteral("Save"),
                                        QStringLiteral("App"),
                                        QStringLiteral("Settings"),
                                        QStringLiteral("Keyboard shortcuts")}) {
            QVERIFY2(labels.contains(expected), qPrintable(expected));
        }
        QVERIFY(!labels.contains(QStringLiteral("Password generator")));

        // Esc closes and returns focus to entryView.
        QTest::keyClick(search, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dbWidget->entryView()));

        // Opening the shortcuts overlay is immediate, even with animations enabled.
        {
            Qafl::Motion::setEnabledOverride(true);
            const auto restoreMotion = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
            QTest::keyClick(dbWidget->entryView(), Qt::Key_Slash, Qt::ControlModifier);
            QVERIFY(overlay->isVisible());
            QVERIFY(!overlay->findChild<QAbstractAnimation*>("qaflWindowFade"));
            QCOMPARE(overlay->windowOpacity(), 1.0);
            QTest::keyClick(search, Qt::Key_Escape);
            QVERIFY(!overlay->isVisible());
            QVERIFY(!overlay->findChild<QAbstractAnimation*>("qaflWindowFade"));
        }

        // 2. Opens from top-bar ⋯ menu.
        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        auto* shortcutsAction = window.findChild<QAction*>("actionKeyboardShortcuts");
        QVERIFY(moreMenu && shortcutsAction);
        QVERIFY(moreMenu->actions().contains(shortcutsAction));
        shortcutsAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(overlay->isVisible());

        // Clicking outside closes.
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(8, 80));
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());

        // 3. Opens from Ctrl+K command palette.
        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow()) {
            QApplication::setActiveWindow(&window);
        }
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        auto* topSearch = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(topSearch);
        QTest::keyClick(dbWidget->entryView(), Qt::Key_K, Qt::ControlModifier);
        QCoreApplication::processEvents();
        auto* palette = window.findChild<QWidget*>("qaflCommandPalette");
        QVERIFY(palette && palette->isVisible());
        topSearch->setText(QStringLiteral("Keyboard shortcuts"));
        QCoreApplication::processEvents();
        auto* paletteResults = palette->findChild<QListView*>("qaflCommandResults");
        QVERIFY(paletteResults);
        QCOMPARE(paletteResults->currentIndex().data().toString(), QStringLiteral("Keyboard shortcuts"));
        QTest::keyClick(topSearch, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(!palette->isVisible());
        QVERIFY(overlay->isVisible());

        // 4. Live custom shortcuts: changing an action's shortcut updates the list; clearing hides it.
        auto* generatorAction = window.findChild<QAction*>("actionPasswordGenerator");
        auto* editAction = window.findChild<QAction*>("actionEntryEdit");
        QVERIFY(generatorAction && editAction);
        const auto origGenShortcut = generatorAction->shortcuts();
        const auto origEditShortcut = editAction->shortcuts();
        const auto restoreShortcuts = qScopeGuard([&] {
            generatorAction->setShortcuts(origGenShortcut);
            editAction->setShortcuts(origEditShortcut);
        });

        generatorAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_G));
        editAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_E));
        QCoreApplication::processEvents();
        const auto genIdx = findRowById(QStringLiteral("actionPasswordGenerator"));
        const auto editIdx = findRowById(QStringLiteral("actionEntryEdit"));
        QVERIFY(genIdx.isValid());
        QCOMPARE(genIdx.data(Qt::DisplayRole).toString(), QStringLiteral("Password generator"));
        QCOMPARE(genIdx.data(Qafl::Shortcuts::ShortcutTextRole).toString(),
                 QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_G).toString(QKeySequence::NativeText));
        QVERIFY(editIdx.isValid());
        QCOMPARE(editIdx.data(Qafl::Shortcuts::ShortcutTextRole).toString(),
                 QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_E).toString(QKeySequence::NativeText));

        // Clearing shortcut hides the row.
        generatorAction->setShortcut(QKeySequence());
        QCoreApplication::processEvents();
        QVERIFY(!findRowById(QStringLiteral("actionPasswordGenerator")).isValid());

        // 5. Search filter works, hides empty groups, and shows empty state when nothing matches.
        search->setText(QStringLiteral("Copy"));
        QCoreApplication::processEvents();
        const auto filtered = rowLabels();
        QCOMPARE(filtered, (QStringList{QStringLiteral("Items"),
                                        QStringLiteral("Copy username"),
                                        QStringLiteral("Copy password"),
                                        QStringLiteral("Copy one-time code")}));
        QVERIFY(!empty->isVisible());

        // Arrow keys move selection across filtered rows.
        QCOMPARE(list->currentIndex().data(Qt::DisplayRole).toString(), QStringLiteral("Copy username"));
        QTest::keyClick(search, Qt::Key_Down);
        QCOMPARE(list->currentIndex().data(Qt::DisplayRole).toString(), QStringLiteral("Copy password"));
        QTest::keyClick(search, Qt::Key_Up);
        QCOMPARE(list->currentIndex().data(Qt::DisplayRole).toString(), QStringLiteral("Copy username"));

        search->setText(QStringLiteral("zzzz-no-match"));
        QCoreApplication::processEvents();
        QCOMPARE(list->model()->rowCount(), 0);
        QVERIFY(empty->isVisible());

        // 6. Enter triggers an enabled action and closes.
        auto* settingsAction = window.findChild<QAction*>("actionSettings");
        QVERIFY(settingsAction && settingsAction->isEnabled() && !settingsAction->isChecked());
        search->setText(QStringLiteral("Settings"));
        QCoreApplication::processEvents();
        QCOMPARE(list->currentIndex().data(Qafl::Shortcuts::ActionIdRole).toString(), QStringLiteral("actionSettings"));
        QTest::keyClick(search, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());
        QVERIFY(settingsAction->isChecked());
        settingsAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!settingsAction->isChecked());

        // 7. Disabled actions are shown when they have a shortcut, and pressing Enter does NOT run them.
        auto* saveAction = window.findChild<QAction*>("actionDatabaseSave");
        QVERIFY(saveAction);
        db->markAsClean();
        saveAction->setEnabled(false);
        QSignalSpy saveSpy(saveAction, &QAction::triggered);

        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(dbWidget->entryView(), Qt::Key_Slash, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(overlay->isVisible());
        search->setText(QStringLiteral("Save"));
        QCoreApplication::processEvents();
        const auto saveIdx = list->currentIndex();
        QVERIFY(saveIdx.isValid());
        QCOMPARE(saveIdx.data(Qafl::Shortcuts::ActionIdRole).toString(), QStringLiteral("actionDatabaseSave"));
        QCOMPARE(saveIdx.data(Qafl::Shortcuts::ActionEnabledRole).toBool(), false);
        QTest::keyClick(search, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(saveSpy.size(), 0);
        QVERIFY(overlay->isVisible());
        QTest::keyClick(search, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());

        // 8. RTL mirroring (label on leading/right side, keycaps on trailing/left side, keycaps stay LTR inside).
        const QRect sampleRow(0, 0, 620, 34);
        const QStringList multiTokens{QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("U")};
        const auto ltrGeom = Qafl::Shortcuts::computeRowGeometry(sampleRow, Qt::LeftToRight, multiTokens);
        const auto rtlGeom = Qafl::Shortcuts::computeRowGeometry(sampleRow, Qt::RightToLeft, multiTokens);
        QVERIFY(ltrGeom.labelRect.left() < ltrGeom.keycapsGroupRect.left());
        QVERIFY(rtlGeom.labelRect.left() > rtlGeom.keycapsGroupRect.left());
        QCOMPARE(ltrGeom.keycapRects.size(), 3);
        QCOMPARE(rtlGeom.keycapRects.size(), 3);
        QVERIFY(ltrGeom.keycapRects.at(0).left() < ltrGeom.keycapRects.at(1).left());
        QVERIFY(ltrGeom.keycapRects.at(1).left() < ltrGeom.keycapRects.at(2).left());
        // Inside the trailing keycap cluster, order stays strictly LTR even in RTL!
        QVERIFY(rtlGeom.keycapRects.at(0).left() < rtlGeom.keycapRects.at(1).left());
        QVERIFY(rtlGeom.keycapRects.at(1).left() < rtlGeom.keycapRects.at(2).left());

        {
            const auto translators = installTestLanguage("ar");
            kpxcApp->applyTheme();
            auto& arWindow = createWindow();
            const auto hideAr = qScopeGuard([&] { arWindow.hide(); });
            arWindow.resize(1280, 800);
            Entry* arSelected = nullptr;
            auto arDb = makeDemoVault(QStringLiteral("الخزنة الشخصية"), arSelected, true);
            addOpenVault(arWindow, arDb);
            arWindow.show();
            arWindow.activateWindow();
            if (!arWindow.isActiveWindow()) {
                QApplication::setActiveWindow(&arWindow);
            }
            QCoreApplication::processEvents();

            auto* arAction = arWindow.findChild<QAction*>("actionKeyboardShortcuts");
            auto* arOverlay = arWindow.findChild<QWidget*>("qaflShortcutsOverlay");
            QVERIFY(arAction && arOverlay);
            arAction->trigger();
            QCoreApplication::processEvents();
            QVERIFY(arOverlay->isVisible());
            QCOMPARE(arOverlay->layoutDirection(), Qt::RightToLeft);
            auto* arTitle = arOverlay->findChild<QLabel*>("qaflShortcutsTitle");
            auto* arList = arOverlay->findChild<QListView*>("qaflShortcutsList");
            QVERIFY(arTitle && arList);
            QCOMPARE(arList->layoutDirection(), Qt::RightToLeft);
            QCOMPARE(arTitle->text(), QStringLiteral("اختصارات لوحة المفاتيح"));
            QTest::keyClick(arOverlay->findChild<QLineEdit*>("qaflShortcutsSearch"), Qt::Key_Escape);
            QCoreApplication::processEvents();
            QVERIFY(!arOverlay->isVisible());
        }

        // 9. Classic theme unchanged: no overlay installed and Ctrl+/ does nothing new.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        classicWindow.show();
        classicWindow.activateWindow();
        if (!classicWindow.isActiveWindow()) {
            QApplication::setActiveWindow(&classicWindow);
        }
        QCoreApplication::processEvents();
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflShortcutsOverlay"));
        QDesktopServices::setUrlHandler(QStringLiteral("file"), this, "ignoreClassicUrl");
        const auto unsetHandler = qScopeGuard([] { QDesktopServices::unsetUrlHandler(QStringLiteral("file")); });
        QTest::keyClick(&classicWindow, Qt::Key_Slash, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflShortcutsOverlay"));
    }

    void testTypeMetadataHiddenInQafl()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        Entry* entry = nullptr;
        Group* work = nullptr;
        Group* finance = nullptr;
        auto* database = addOpenVault(window, makeTypedVault("Item Type Metadata", entry, work, finance));
        window.resize(1280, 800);
        window.show();
        auto* all = database->findChild<QToolButton*>("qaflAllItems");
        QVERIFY(all);
        all->click();
        database->entryView()->setCurrentEntry(entry);
        QTRY_COMPARE(database->currentSelectedEntry(), entry);

        const auto key = QStringLiteral("Qafl type");
        const auto value = entry->attributes()->value(key);
        QVERIFY(value == QStringLiteral("login"));
        auto* attributes = database->findChild<QWidget*>("qaflAttributesBlock");
        auto* table = database->findChild<QTableWidget*>("entryAttributesTable");
        auto* copy = window.findChild<QMenu*>("menuEntryCopyAttribute");
        QVERIFY(attributes && table && copy);
        QVERIFY(attributes->isHidden());
        QCOMPARE(table->rowCount(), 0);
        QVERIFY(QMetaObject::invokeMethod(copy, "aboutToShow"));
        for (auto* action : copy->actions()) {
            QVERIFY(action->text() != key);
        }

        database->switchToEntryEdit();
        auto* card = database->findChild<QWidget*>("qaflEditCard");
        QVERIFY(card && card->isVisible());
        QVERIFY(card->findChildren<QWidget*>("qaflEditAttributeValue").isEmpty());
        auto* more = card->findChild<QLabel*>("qaflEditMore");
        QVERIFY(more);
        emit more->linkActivated(QStringLiteral("editor"));
        auto* editor = database->findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(editor && editor->isVisible());
        auto* fields = editor->findChild<QListView*>("attributesView");
        QVERIFY(fields && fields->model()->rowCount() == 1);
        QVERIFY(fields->isRowHidden(0));
        QVERIFY(!fields->currentIndex().isValid());
        cancelEntryEditor(editor);
        QVERIFY(entry->attributes()->contains(key));
        QVERIFY(entry->attributes()->value(key) == value);

        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        Entry* classicEntry = nullptr;
        auto* classic = addOpenVault(classicWindow, makeTypedVault("Classic Item Type", classicEntry, work, finance));
        classicWindow.show();
        emit classic->requestSearch(QStringLiteral("*"));
        auto* classicSearch = classicWindow.findChild<QLineEdit*>("searchEdit");
        auto* classicBanner = classic->findChild<QLabel*>("SearchBanner");
        QVERIFY(classicSearch && classicBanner);
        QCOMPARE(classicSearch->text(), QStringLiteral("*"));
        QVERIFY(classicBanner->isVisible());
        QVERIFY(classicBanner->text().startsWith(QStringLiteral("Search Results (")));

        classic->entryView()->setCurrentEntry(classicEntry);
        classic->switchToEntryEdit();
        auto* classicEditor = classic->findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(classicEditor && classicEditor->isVisible());
        auto* classicFields = classicEditor->findChild<QListView*>("attributesView");
        QVERIFY(classicFields && classicFields->model()->rowCount() == 1);
        QVERIFY(!classicFields->isRowHidden(0));
        QCOMPARE(classicFields->model()->index(0, 0).data().toString(), key);
        cancelEntryEditor(classicEditor);
    }

    void testCaptureScreenshots()
    {
        const auto shotDir = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (shotDir.isEmpty()) {
            return;
        }
        QVERIFY(QDir().mkpath(shotDir));
        const QDir dir(shotDir);

        auto showPreview = [](DatabaseWidget* dbWidget, Entry* selected) {
            if (auto* preview = dbWidget->findChild<QWidget*>("previewWidget")) {
                preview->show();
            }
            dbWidget->entryView()->clearSelection();
            dbWidget->entryView()->setCurrentEntry(selected);
            QCoreApplication::processEvents();
            QTest::qWait(20);
        };

        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 240);

        // 1. Main warm light
        {
            const auto translators = installTestLanguage("en");
            config()->set(Config::GUI_ApplicationTheme, "light");
            Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault("Personal", selected, false);
            auto* dbWidget = addOpenVault(window, db);
            window.show();
            showPreview(dbWidget, selected);
            auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
            QVERIFY(fill && fill->isVisible());

            saveCompositeShot(window, nullptr, dir.filePath("main-warm-light.png"));

            // 4. More menu open (light)
            auto* more = window.findChild<QToolButton*>("qaflMore");
            auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(more && moreMenu);
            moreMenu->popup(more->mapToGlobal(QPoint(0, more->height())));
            QCoreApplication::processEvents();
            const QPoint moreOffset =
                more->mapTo(&window, QPoint(more->width() - moreMenu->width(), more->height() + 2));
            saveCompositeShot(window, moreMenu, dir.filePath("more-menu-light.png"), moreOffset);
            moreMenu->hide();

            // 5. Vault switcher open with two vaults (light)
            Entry* workEntry = nullptr;
            auto workDb = makeDemoVault("Work", workEntry, false);
            addOpenVault(window, workDb);
            auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
            tabs->setCurrentWidget(dbWidget);
            showPreview(dbWidget, selected);
            auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
            auto* vaultMenu = window.findChild<QMenu*>("qaflVaultMenu");
            QVERIFY(switcher && vaultMenu);
            vaultMenu->popup(switcher->mapToGlobal(QPoint(0, switcher->height())));
            QCoreApplication::processEvents();
            const QPoint switcherOffset = switcher->mapTo(&window, QPoint(0, switcher->height() + 2));
            saveCompositeShot(window, vaultMenu, dir.filePath("vault-switcher-two-vaults-light.png"), switcherOffset);
            vaultMenu->hide();
        }

        // 2. Night dark
        {
            const auto translators = installTestLanguage("en");
            config()->set(Config::GUI_ApplicationTheme, "dark");
            Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault("Personal", selected, false);
            auto* dbWidget = addOpenVault(window, db);
            window.show();
            showPreview(dbWidget, selected);
            auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
            QVERIFY(fill && fill->isVisible());

            saveCompositeShot(window, nullptr, dir.filePath("main-night-dark.png"));

            // More menu open (dark)
            auto* more = window.findChild<QToolButton*>("qaflMore");
            auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(more && moreMenu);
            moreMenu->popup(more->mapToGlobal(QPoint(0, more->height())));
            QCoreApplication::processEvents();
            const QPoint moreOffset =
                more->mapTo(&window, QPoint(more->width() - moreMenu->width(), more->height() + 2));
            saveCompositeShot(window, moreMenu, dir.filePath("more-menu-dark.png"), moreOffset);
            moreMenu->hide();
        }

        // 3. Arabic warm light
        {
            const auto translators = installTestLanguage("ar");
            config()->set(Config::GUI_ApplicationTheme, "light");
            Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault(QStringLiteral("الخزنة الشخصية"), selected, true);
            auto* dbWidget = addOpenVault(window, db);
            window.show();
            showPreview(dbWidget, selected);
            auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
            QVERIFY(fill && fill->isVisible());

            auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
            auto* settings = dbWidget->findChild<QToolButton*>("qaflRailSettings");
            QVERIFY(switcher && settings && settings->isVisible());
            QCOMPARE(switcher->accessibleDescription(), QString());
            QCOMPARE(settings->text(), QStringLiteral("الإعدادات"));
            saveCompositeShot(window, nullptr, dir.filePath("main-arabic-warm-light.png"));

            // More menu open (Arabic RTL)
            auto* more = window.findChild<QToolButton*>("qaflMore");
            auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(more && moreMenu);
            moreMenu->popup(more->mapToGlobal(QPoint(0, more->height())));
            QCoreApplication::processEvents();
            const QPoint moreOffset = more->mapTo(&window, QPoint(0, more->height() + 2));
            saveCompositeShot(window, moreMenu, dir.filePath("more-menu-ar.png"), moreOffset);
            moreMenu->hide();
        }

        // 4. Home screenshots: home-light.png, home-dark.png, home-ar.png, home-name-prompt-light.png
        {
            const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 9, 30, 0));
            config()->set(Config::BackupBeforeSave, true);
            config()->set(Config::Security_LockDatabaseIdle, true);
            config()->set(Config::Security_LockDatabaseIdleSeconds, 900);

            auto populateHomeTimestamps = [](const QSharedPointer<Database>& db) {
                int step = 0;
                for (Entry* entry : db->rootGroup()->entriesRecursive()) {
                    if (!entry->isRecycled()) {
                        setLastAccessTime(entry, Clock::datetime(2026, 6, 18, 9, 15, 0).addSecs(-step * 1800));
                        ++step;
                    }
                }
            };

            // home-light.png + home-name-prompt-light.png
            {
                const auto translators = installTestLanguage("en");
                config()->set(Config::GUI_ApplicationTheme, "light");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setHomeUserName(QStringLiteral("Alex"));
                Qafl::Settings::setHomeNameAsked(true);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault("Personal", selected, false);
                populateHomeTimestamps(db);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflHome")->click();
                auto* summary = dbWidget->findChild<QLabel*>("qaflHomeSafetySummary");
                QVERIFY(summary);
                const auto expected = Qafl::Watchtower::analyze(db).uniqueAttention;
                QTRY_COMPARE(summary->text(), Qafl::Watchtower::attentionText(expected));
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-light.png"));
                saveCompositeShot(window, nullptr, dir.filePath("home-ring-light.png"));

                Qafl::Settings::setHomeUserName({});
                Qafl::Settings::setHomeNameAsked(false);
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-name-prompt-light.png"));
            }

            // home-dark.png + home-ring-dark.png
            {
                const auto translators = installTestLanguage("en");
                config()->set(Config::GUI_ApplicationTheme, "dark");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setHomeUserName(QStringLiteral("Alex"));
                Qafl::Settings::setHomeNameAsked(true);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault("Personal", selected, false);
                populateHomeTimestamps(db);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflHome")->click();
                auto* summary = dbWidget->findChild<QLabel*>("qaflHomeSafetySummary");
                QVERIFY(summary);
                const auto expected = Qafl::Watchtower::analyze(db).uniqueAttention;
                QTRY_COMPARE(summary->text(), Qafl::Watchtower::attentionText(expected));
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-dark.png"));
                saveCompositeShot(window, nullptr, dir.filePath("home-ring-dark.png"));
            }

            // home-ar.png + home-ring-ar.png
            {
                const auto translators = installTestLanguage("ar");
                config()->set(Config::GUI_ApplicationTheme, "light");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setHomeUserName(QStringLiteral("سارة"));
                Qafl::Settings::setHomeNameAsked(true);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault(QStringLiteral("الخزنة الشخصية"), selected, true);
                populateHomeTimestamps(db);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflHome")->click();
                auto* summary = dbWidget->findChild<QLabel*>("qaflHomeSafetySummary");
                QVERIFY(summary);
                const auto expected = Qafl::Watchtower::analyze(db).uniqueAttention;
                QTRY_COMPARE(summary->text(), Qafl::Watchtower::attentionText(expected));
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-ar.png"));
                saveCompositeShot(window, nullptr, dir.filePath("home-ring-ar.png"));
            }
        }

        // 5. Browse-by-type screenshots: types-sidebar-light.png, types-sidebar-dark.png,
        //    types-sidebar-ar.png, types-menu-light.png
        {
            // types-sidebar-light.png + types-menu-light.png
            {
                const auto translators = installTestLanguage("en");
                config()->set(Config::GUI_ApplicationTheme, "light");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setCategoriesExpanded(true);
                Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                Group* work = nullptr;
                Group* finance = nullptr;
                auto db = makeTypedVault("Personal", selected, work, finance, false);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflRailTabTypes")->click();
                dbWidget->findChild<QToolButton*>("qaflAllItems")->click();
                showPreview(dbWidget, selected);
                saveCompositeShot(window, nullptr, dir.filePath("types-sidebar-light.png"));

                auto* typeBtn = dbWidget->findChild<QToolButton*>("qaflTypeFilter");
                auto* typeMenu = dbWidget->findChild<QMenu*>("qaflTypeFilterMenu");
                QVERIFY(typeBtn && typeMenu);
                typeBtn->click();
                QCoreApplication::processEvents();
                const QPoint menuOffset = typeBtn->mapTo(&window, QPoint(0, typeBtn->height() + 2));
                saveCompositeShot(window, typeMenu, dir.filePath("types-menu-light.png"), menuOffset);
                typeMenu->hide();
            }

            // types-sidebar-dark.png
            {
                const auto translators = installTestLanguage("en");
                config()->set(Config::GUI_ApplicationTheme, "dark");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setCategoriesExpanded(true);
                Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                Group* work = nullptr;
                Group* finance = nullptr;
                auto db = makeTypedVault("Personal", selected, work, finance, false);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflRailTabTypes")->click();
                dbWidget->findChild<QToolButton*>("qaflCategory_card")->click();
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("types-sidebar-dark.png"));
            }

            // types-sidebar-ar.png
            {
                const auto translators = installTestLanguage("ar");
                config()->set(Config::GUI_ApplicationTheme, "light");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setCategoriesExpanded(true);
                Qafl::Settings::setCardSort(Qafl::Settings::CardSort::Title);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                Group* work = nullptr;
                Group* finance = nullptr;
                auto db = makeTypedVault(QStringLiteral("الخزنة الشخصية"), selected, work, finance, true);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflRailTabTypes")->click();
                dbWidget->findChild<QToolButton*>("qaflAllItems")->click();
                showPreview(dbWidget, selected);
                saveCompositeShot(window, nullptr, dir.filePath("types-sidebar-ar.png"));
            }
        }

        // 5. Keyboard shortcuts overlay screenshots: shortcuts-light.png, shortcuts-dark.png, shortcuts-ar.png
        {
            const QStringList variants{QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("ar")};
            for (const auto& variant : variants) {
                const bool arabic = variant == QStringLiteral("ar");
                const auto translators = installTestLanguage(arabic ? "ar" : "en");
                config()->set(Config::GUI_ApplicationTheme, arabic ? "light" : variant);
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault(arabic ? QStringLiteral("الخزنة الشخصية") : QStringLiteral("Personal"),
                                        selected,
                                        arabic);
                selected->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                window.activateWindow();
                if (!window.isActiveWindow()) {
                    QApplication::setActiveWindow(&window);
                }
                showPreview(dbWidget, selected);
                dbWidget->findChild<QToolButton*>("qaflAllItems")->click();
                QCoreApplication::processEvents();
                dbWidget->entryView()->setCurrentEntry(selected);
                QCoreApplication::processEvents();

                auto* shortcutsAction = window.findChild<QAction*>("actionKeyboardShortcuts");
                auto* overlay = window.findChild<QWidget*>("qaflShortcutsOverlay");
                QVERIFY(shortcutsAction && overlay);
                shortcutsAction->trigger();
                QCoreApplication::processEvents();
                QVERIFY(overlay->isVisible());
                QCOMPARE(overlay->windowOpacity(), 1.0);
                saveCompositeShot(window, overlay, dir.filePath(QStringLiteral("shortcuts-%1.png").arg(variant)));
                QTest::keyClick(overlay->findChild<QLineEdit*>("qaflShortcutsSearch"), Qt::Key_Escape);
                QCoreApplication::processEvents();
            }
        }
    }

    void testSidebarCountsAndNewFolderReveal()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault("CountVault", selected);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* all = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* favorites = dbWidget->findChild<QToolButton*>("qaflFavorites");
        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* newFolder = dbWidget->findChild<QToolButton*>("qaflNewFolderBtn");
        auto* foldersRow = dbWidget->findChild<QWidget*>("qaflFoldersHeaderRow");
        auto* foldersHeader = dbWidget->findChild<QLabel*>("qaflFoldersHeader");
        QVERIFY(all && favorites && safety && newFolder && foldersRow && foldersHeader);

        // The Browse-by label is gone.
        QVERIFY(!dbWidget->findChild<QWidget*>("qaflBrowseHeader"));
        for (auto* label : dbWidget->findChildren<QLabel*>()) {
            QVERIFY2(label->text() != QStringLiteral("Browse by"), "Browse by label still present");
        }

        // All items shows its count; Favorites never does.
        QCOMPARE(all->property("qaflCount").toInt(), 5);
        QCOMPARE(favorites->property("qaflCount").toInt(), -1);

        const auto darkPixelsInTrailing = [](QToolButton* button) {
            const QImage image = button->grab().toImage().convertToFormat(QImage::Format_ARGB32);
            int dark = 0;
            const int x0 = qMax(0, image.width() - 48);
            for (int y = 0; y < image.height(); ++y) {
                for (int x = x0; x < image.width(); ++x) {
                    const QColor color(image.pixelColor(x, y));
                    if (color.alpha() > 10 && color.lightness() < 128) {
                        ++dark;
                    }
                }
            }
            return dark;
        };
        QVERIFY2(darkPixelsInTrailing(all) > 0, "All items count is not painted");
        QCOMPARE(darkPixelsInTrailing(favorites), 0);

        // The new-folder button lives in the Folders heading row and reveals on focus.
        QCOMPARE(newFolder->parentWidget(), foldersRow);
        QVERIFY(newFolder->x() > foldersHeader->x());
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(searchEdit);
        searchEdit->setFocus();
        QCoreApplication::processEvents();
        QVERIFY2(newFolder->icon().isNull(), "New-folder button is revealed without hover or sidebar focus");
        newFolder->setFocus();
        QCoreApplication::processEvents();
        QVERIFY(!newFolder->icon().isNull());

        // The button still triggers the shared New Folder action.
        auto* action = window.findChild<QAction*>("actionGroupNew");
        QVERIFY(action);
        QSignalSpy triggered(action, &QAction::triggered);
        newFolder->click();
        QCOMPARE(triggered.count(), 1);

        // Safety Check shows its count only above zero (the demo vault has a weak item).
        safety->click();
        QCoreApplication::processEvents();
        QTRY_VERIFY(safety->property("qaflCount").toInt() > 0);

        // A zero count is never painted.
        auto emptyDb = makeVault("EmptyCountVault", true);
        auto* emptyWidget = addOpenVault(window, emptyDb);
        QCoreApplication::processEvents();
        auto* emptyAll = emptyWidget->findChild<QToolButton*>("qaflAllItems");
        QVERIFY(emptyAll);
        QCOMPARE(emptyAll->property("qaflCount").toInt(), 0);
        QCOMPARE(darkPixelsInTrailing(emptyAll), 0);
    }

    void testFolderCountsRevealAndCustomIcons()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault("FolderVault", selected);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* groups = dbWidget->groupView();
        auto* model = qobject_cast<GroupModel*>(groups->model());
        QVERIFY(groups && model);
        const QModelIndex rootIndex = model->index(db->rootGroup());
        QVERIFY(rootIndex.isValid());
        groups->expand(rootIndex);
        Group* work = nullptr;
        for (auto* child : db->rootGroup()->children()) {
            if (child->name() == QStringLiteral("Work")) {
                work = child;
            }
        }
        QVERIFY(work);
        const QModelIndex workIndex = model->index(work);
        QVERIFY(workIndex.isValid());

        QCOMPARE(groups->indentation(), 16);
        QCOMPARE(groups->visualRect(rootIndex).height(), 32);

        const auto trailingDarkPixels = [&groups](const QModelIndex& index) {
            const QRect rect = groups->visualRect(index);
            const QImage image = groups->viewport()->grab().toImage().convertToFormat(QImage::Format_ARGB32);
            int dark = 0;
            const int x0 = qMax(rect.left(), rect.right() - 48);
            for (int y = rect.top(); y <= rect.bottom() && y < image.height(); ++y) {
                for (int x = x0; x <= rect.right() - 4 && x < image.width(); ++x) {
                    const QColor color(image.pixelColor(x, y));
                    if (color.alpha() > 10 && color.lightness() < 128) {
                        ++dark;
                    }
                }
            }
            return dark;
        };

        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(searchEdit);
        groups->selectionModel()->clearSelection();
        searchEdit->setFocus();
        groups->viewport()->repaint();
        QCoreApplication::processEvents();
        QCOMPARE(trailingDarkPixels(rootIndex), 0);

        const QRect rootRect = groups->visualRect(rootIndex);
        QMouseEvent hover(QEvent::MouseMove, QPointF(rootRect.center()), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(groups->viewport(), &hover);
        QTest::qWait(160);
        QCoreApplication::processEvents();
        QVERIFY2(trailingDarkPixels(rootIndex) > 0, "Folder count stays hidden while the row is hovered");

        groups->selectionModel()->setCurrentIndex(rootIndex, QItemSelectionModel::NoUpdate);
        groups->setFocus();
        QCoreApplication::processEvents();
        QVERIFY(trailingDarkPixels(rootIndex) > 0);

        // Custom folder icons render only when the folder-icons setting is on.
        const auto restoreIcons = qScopeGuard([] { Qafl::Settings::setShowCustomFolderIcons(false); });
        work->setIcon(5);
        const QRect workRect = groups->visualRect(workIndex);
        const QRect iconRegion(workRect.left() + 8, workRect.top() + 4, 28, 24);
        Qafl::Settings::setShowCustomFolderIcons(false);
        groups->viewport()->repaint();
        QCoreApplication::processEvents();
        const QImage monochrome = groups->viewport()->grab().toImage().copy(iconRegion);
        Qafl::Settings::setShowCustomFolderIcons(true);
        groups->viewport()->repaint();
        QCoreApplication::processEvents();
        const QImage custom = groups->viewport()->grab().toImage().copy(iconRegion);
        int differing = 0;
        const QImage a = monochrome.convertToFormat(QImage::Format_ARGB32);
        const QImage b = custom.convertToFormat(QImage::Format_ARGB32);
        if (a.size() == b.size()) {
            for (int y = 0; y < a.height(); ++y) {
                const auto* lineA = reinterpret_cast<const QRgb*>(a.constScanLine(y));
                const auto* lineB = reinterpret_cast<const QRgb*>(b.constScanLine(y));
                for (int x = 0; x < a.width(); ++x) {
                    if (lineA[x] != lineB[x]) {
                        ++differing;
                    }
                }
            }
        }
        QVERIFY2(differing > 0, "Custom folder icon did not replace the monochrome folder icon");
    }

    void testSidebarRailTabsCollapseAndFocusMode()
    {
        auto& window = createWindow();
        window.resize(1200, 760);
        window.show();
        Entry* entry = nullptr;
        Group* work = nullptr;
        Group* finance = nullptr;
        auto* dbWidget = addOpenVault(window, makeTypedVault("Smart Rail", entry, work, finance));
        entry->setTags(QStringLiteral("Important"));
        QCoreApplication::processEvents();

        auto* tabFolders = dbWidget->findChild<QToolButton*>("qaflRailTabFolders");
        auto* tabTypes = dbWidget->findChild<QToolButton*>("qaflRailTabTypes");
        auto* tabTags = dbWidget->findChild<QToolButton*>("qaflRailTabTags");
        auto* collapseBtn = dbWidget->findChild<QToolButton*>("qaflRailCollapse");
        auto* railTabs = dbWidget->findChild<QWidget*>("qaflRailTabs");
        auto* catHeader = dbWidget->findChild<QWidget*>("qaflCategoriesHeader");
        auto* catList = dbWidget->findChild<QWidget*>("qaflCategoriesList");
        auto* foldersHeader = dbWidget->findChild<QWidget*>("qaflFoldersHeader");
        auto* tagsSection = dbWidget->findChild<QWidget*>("tagWidget");
        auto* recycle = dbWidget->findChild<QToolButton*>("qaflRecycleBin");
        auto* settings = dbWidget->findChild<QToolButton*>("qaflRailSettings");
        auto* groupView = dbWidget->groupView();
        auto* groupSplitter = qobject_cast<QSplitter*>(groupView->parentWidget()->parentWidget());
        auto* focusMode = window.findChild<QAction*>("qaflFocusMode");
        QVERIFY(tabFolders && tabTypes && tabTags && collapseBtn && railTabs && catHeader && catList
                && foldersHeader && groupView && groupSplitter && focusMode && tagsSection && recycle && settings);

        // Folders is the sole active tab at launch.
        QVERIFY(tabFolders->isChecked());
        QVERIFY(!tabTypes->isChecked());
        QVERIFY(!tabTags->isChecked());
        QVERIFY(foldersHeader->isVisible());
        QVERIFY(groupView->isVisible());
        QVERIFY(catHeader->isHidden());
        QVERIFY(catList->isHidden());
        QVERIFY(tagsSection->isHidden());
        const auto* sidebar = groupView->parentWidget();
        QCOMPARE(tagsSection->parentWidget(), sidebar);
        QCOMPARE(groupSplitter->minimumWidth(), 220);
        QCOMPARE(groupSplitter->maximumWidth(), 320);

        const auto activePill = tabFolders->grab();
        const auto pixelRatio = activePill.devicePixelRatio();
        QCOMPARE(activePill.toImage().pixelColor(activePill.width() / 2, qRound(3 * pixelRatio)),
                 QColor(Qafl::current().bgSurface));

        const auto footerY = settings->y();
        QCOMPARE(settings->geometry().bottom(), sidebar->contentsRect().bottom());

        tabTypes->click();
        QCoreApplication::processEvents();
        QVERIFY(!tabFolders->isChecked());
        QVERIFY(tabTypes->isChecked());
        QVERIFY(catHeader->isVisible());
        QVERIFY(catList->isVisible());
        QVERIFY(foldersHeader->isHidden());
        QVERIFY(groupView->isHidden());
        QVERIFY(tagsSection->isHidden());
        // The footer stays pinned to the sidebar bottom in every rail mode.
        QCOMPARE(settings->geometry().bottom(), sidebar->contentsRect().bottom());
        QVERIFY(settings->y() <= footerY);

        tabTags->click();
        QCoreApplication::processEvents();
        QVERIFY(!tabTypes->isChecked());
        QVERIFY(tabTags->isChecked());
        QVERIFY(foldersHeader->isHidden());
        QVERIFY(groupView->isHidden());
        QVERIFY(catHeader->isHidden());
        QVERIFY(catList->isHidden());
        QTRY_VERIFY(tagsSection->isVisible());
        QVERIFY(tagsSection->geometry().bottom() < recycle->geometry().top());
        QVERIFY(recycle->geometry().bottom() < settings->geometry().top());
        QCOMPARE(settings->geometry().bottom(), sidebar->contentsRect().bottom());
        QVERIFY(settings->y() <= footerY);

        tabTags->click();
        QCoreApplication::processEvents();
        QVERIFY(tabTags->isChecked());
        QVERIFY(tagsSection->isVisible());
        tabFolders->click();
        QVERIFY(!tabTags->isChecked());
        QVERIFY(tabFolders->isChecked());
        QVERIFY(foldersHeader->isVisible());
        QVERIFY(catHeader->isHidden());
        QVERIFY(tagsSection->isHidden());

        // 3. Collapsing locks sidebar to 60px rail and expanding restores resizable bounds.
        collapseBtn->click();
        QCoreApplication::processEvents();
        QCOMPARE(groupSplitter->width(), 60);
        QVERIFY(railTabs->isHidden());
        QVERIFY(groupView->isHidden());
        QVERIFY(dbWidget->findChild<QToolButton*>("qaflHome")->isVisible());

        collapseBtn->click();
        QCoreApplication::processEvents();
        QCOMPARE(groupSplitter->minimumWidth(), 220);
        QCOMPARE(groupSplitter->maximumWidth(), 320);
        QVERIFY(groupSplitter->width() >= 200);
        QVERIFY(railTabs->isVisible());
        QVERIFY(groupView->isVisible());

        // 4. Focus mode hides the sidebar and restores it cleanly on toggle-off.
        QVERIFY(groupSplitter->isVisible());
        focusMode->trigger();
        QCoreApplication::processEvents();
        QVERIFY(focusMode->isChecked());
        QVERIFY(!groupSplitter->isVisible());

        focusMode->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!focusMode->isChecked());
        QVERIFY(groupSplitter->isVisible());
    }

    void testLockAndNewItemHiddenWhenLocked()
    {
        auto& window = createWindow();
        window.resize(1100, 720);
        window.show();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        QCoreApplication::processEvents();

        auto* newItemBtn = window.findChild<QToolButton*>(QStringLiteral("qaflNewItem"));
        auto* lockBtn = window.findChild<QToolButton*>(QStringLiteral("qaflLock"));
        auto* countdownBtn = window.findChild<QToolButton*>(QStringLiteral("qaflLockCountdown"));
        auto* search = window.findChild<SearchWidget*>();
        QVERIFY(newItemBtn && lockBtn && countdownBtn && search);

        // On welcome screen (no unlocked vault), New Item, Lock, and countdown are hidden.
        QTRY_VERIFY(newItemBtn->isHidden());
        QVERIFY(lockBtn->isHidden());
        QVERIFY(countdownBtn->isHidden());
        QVERIFY(search->isHidden());

        // Unlock a vault -> New Item and Lock appear.
        auto db = makeVault(QStringLiteral("LockStateVault"));
        db->markAsClean();
        auto* dbWidget = addOpenVault(window, db);
        QVERIFY(dbWidget);
        QTRY_VERIFY(newItemBtn->isVisible());
        QVERIFY(lockBtn->isVisible());
        QVERIFY(search->isVisible());

        // Lock vault -> New Item, Lock, and countdown hide again.
        db->markAsClean();
        QVERIFY(dbWidget->lock());
        QCoreApplication::processEvents();
        QTRY_VERIFY(newItemBtn->isHidden());
        QVERIFY(lockBtn->isHidden());
        QVERIFY(countdownBtn->isHidden());
        QVERIFY(search->isHidden());
    }

private:
    Q_INVOKABLE void ignoreClassicUrl(const QUrl&)
    {
    }

    MainWindow& createWindow()
    {
        m_windows.push_back(std::make_unique<MainWindow>());
        return *m_windows.back();
    }

    QTemporaryDir m_configDir;
    std::vector<std::unique_ptr<MainWindow>> m_windows;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    TestQaflShell test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflShell.moc"
