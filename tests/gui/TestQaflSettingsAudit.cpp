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

// Walks every control in Settings, changes it, and checks what it stores: in this session,
// after Settings is closed and opened again, and after a restart (the config read again from disk).
// With QAFL_SETTINGS_AUDIT_OUT set it also writes the inventory as a tab-separated file.

#include "config-keepassx.h"
#include "core/Config.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/MainWindow.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>

#include <memory>

namespace
{
    using Snapshot = QMap<QString, QString>;

    struct Control
    {
        QString page;
        QString section;
        QString title;
        QString description;
        QString objectName;
        QString kind;
        QString path; // stable id: page index + object path, for finding it again in a new dialog
        bool visible = false;
        bool enabled = false;
        bool listRow = false;
    };

    QString kindOf(QWidget* w)
    {
        if (qobject_cast<QCheckBox*>(w)) {
            return QStringLiteral("switch");
        }
        if (qobject_cast<QRadioButton*>(w)) {
            return QStringLiteral("radio");
        }
        if (qobject_cast<QComboBox*>(w)) {
            return QStringLiteral("choice");
        }
        if (qobject_cast<QSpinBox*>(w) || qobject_cast<QDoubleSpinBox*>(w)) {
            return QStringLiteral("number");
        }
        if (auto* edit = qobject_cast<QLineEdit*>(w)) {
            return edit->isReadOnly() ? QString() : QStringLiteral("text");
        }
        if (qobject_cast<QSlider*>(w)) {
            return QStringLiteral("slider");
        }
        if (auto* button = qobject_cast<QAbstractButton*>(w)) {
            if (button->isCheckable() && w->property("qaflSettingsSegment").toBool()) {
                return QStringLiteral("segment");
            }
            if (button->isCheckable() && w->property("qaflSegmentValue").isValid()) {
                return QStringLiteral("segment");
            }
            if (button->isCheckable() && w->metaObject()->className() == QByteArray("Qafl::SettingsPages::detail::AccentSwatchButton")) {
                return QStringLiteral("swatch");
            }
            return button->isCheckable() ? QStringLiteral("segment") : QStringLiteral("button");
        }
        return {};
    }

    bool insideSpinOrCombo(QWidget* w)
    {
        for (auto* p = w->parentWidget(); p; p = p->parentWidget()) {
            if (qobject_cast<QAbstractSpinBox*>(p) || qobject_cast<QComboBox*>(p)) {
                return true;
            }
        }
        return false;
    }

    QString rowTitleFor(QWidget* w, QString* description)
    {
        for (auto* p = w; p; p = p->parentWidget()) {
            if (auto* title = p->findChild<QLabel*>(QStringLiteral("qaflRowTitle"), Qt::FindDirectChildrenOnly)) {
                if (auto* desc = p->findChild<QLabel*>(QStringLiteral("qaflRowDescription"), Qt::FindChildrenRecursively)) {
                    *description = desc->text();
                }
                return title->text();
            }
            if (p->property("qaflSettingsSectionContainer").toBool()) {
                break;
            }
        }
        // Rows built by addLabeledOption keep the upstream label as the buddy.
        if (auto* top = w->window()) {
            for (auto* label : top->findChildren<QLabel*>()) {
                if (label->buddy() == w) {
                    if (auto* row = label->parentWidget()) {
                        if (auto* desc = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"))) {
                            *description = desc->text();
                        }
                    }
                    return label->text().remove(QLatin1Char('&'));
                }
            }
        }
        if (auto* button = qobject_cast<QAbstractButton*>(w)) {
            if (!button->text().isEmpty()) {
                return button->text().remove(QLatin1Char('&'));
            }
        }
        return w->accessibleName();
    }

    QString sectionFor(QWidget* w)
    {
        QStringList parts;
        for (auto* p = w->parentWidget(); p; p = p->parentWidget()) {
            if (p->property("qaflSettingsSectionContainer").toBool()) {
                if (auto* h = p->findChild<QLabel*>(QStringLiteral("qaflSettingsSectionHeading"), Qt::FindDirectChildrenOnly)) {
                    parts.prepend(h->text());
                }
                break;
            }
            if (auto* group = qobject_cast<QGroupBox*>(p)) {
                if (!group->title().isEmpty()) {
                    parts.prepend(group->title().remove(QLatin1Char('&')));
                }
            }
            if (auto* tabs = qobject_cast<QTabWidget*>(p)) {
                for (int i = 0; i < tabs->count(); ++i) {
                    if (tabs->widget(i)->isAncestorOf(w)) {
                        parts.prepend(tabs->tabText(i).remove(QLatin1Char('&')));
                    }
                }
            }
        }
        return parts.join(QStringLiteral(" › "));
    }

    QString objectPath(QWidget* w, QWidget* root)
    {
        QStringList parts;
        for (auto* p = w; p && p != root; p = p->parentWidget()) {
            QString name = p->objectName();
            if (name.isEmpty()) {
                const auto siblings = p->parentWidget() ? p->parentWidget()->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)
                                                        : QList<QWidget*>();
                name = QStringLiteral("%1#%2").arg(QString::fromLatin1(p->metaObject()->className())).arg(siblings.indexOf(p));
            }
            parts.prepend(name);
        }
        return parts.join(QLatin1Char('/'));
    }

    Snapshot readIni(const QString& file, const QString& prefix)
    {
        Snapshot snap;
        if (!QFile::exists(file)) {
            return snap;
        }
        QSettings ini(file, QSettings::IniFormat);
        for (const auto& key : ini.allKeys()) {
            const auto value = ini.value(key);
            snap.insert(prefix + key, value.typeId() == QMetaType::QStringList ? value.toStringList().join(QLatin1Char(','))
                                                                              : value.toString());
        }
        return snap;
    }

    void closeStrayDialogs()
    {
        for (auto* w : QApplication::topLevelWidgets()) {
            if (w->isVisible() && w->isModal() && !qobject_cast<ApplicationSettingsWidget*>(w)) {
                w->close();
            }
        }
    }
} // namespace

class TestQaflSettingsAudit : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_dir.isValid());
        m_roaming = m_dir.filePath(QStringLiteral("keepassxc.ini"));
        m_local = m_dir.filePath(QStringLiteral("keepassxc-local.ini"));
        Config::createConfigFromFile(m_roaming, m_local);
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::QuickAccess_Enabled, false);
        config()->sync();
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        m_window = std::make_unique<MainWindow>();
        // Message boxes some switches open (restart needed, confirmations) must never block the walk.
        m_dialogCloser.setInterval(50);
        connect(&m_dialogCloser, &QTimer::timeout, this, [] { closeStrayDialogs(); });
        m_dialogCloser.start();
    }

    void cleanupTestCase()
    {
        m_dialogCloser.stop();
        m_window.reset();
    }

    // Every control in Settings: where it is, what it is called, whether it is shown.
    void inventoryHasATitleForEveryShownControl()
    {
        auto settings = openSettings();
        const auto controls = collect(*settings);
        QVERIFY2(controls.size() > 40, "too few controls found; did the Qafl pages build?");
        QStringList untitled;
        QStringList undescribed;
        for (const auto& c : controls) {
            if (!c.visible || c.kind == QStringLiteral("button")) {
                continue;
            }
            if (c.title.trimmed().isEmpty()) {
                untitled << QStringLiteral("%1 › %2 (%3)").arg(c.page, c.section, c.objectName);
            }
            // One clear sentence per setting. Choices inside a row (radio pairs, a list of browsers under a
            // section caption, the logo tester) are covered by their row or section text.
            if (c.description.trimmed().isEmpty() && c.kind != QStringLiteral("radio") && !c.listRow
                && c.objectName != QStringLiteral("qaflLogoLabInput") && !c.section.contains(QStringLiteral("Site logos"))) {
                undescribed << QStringLiteral("%1 › %2 › %3").arg(c.page, c.section, c.title);
            }
        }
        writeInventory(controls, {});
        QVERIFY2(untitled.isEmpty(), qPrintable(untitled.join(QStringLiteral("\n"))));
        QVERIFY2(undescribed.isEmpty(), qPrintable(QStringLiteral("No description:\n") + undescribed.join(QStringLiteral("\n"))));
    }

    // Every option the old KeePassXC tabs had now sits in a Qafl row, except the few that do nothing
    // in the Qafl themes. Nothing is left only in a hidden tab.
    void everyUpstreamOptionHasARow()
    {
        auto settings = openSettings();
        // Classic-theme toolbar options, an option upstream never implemented, and a KeePassHTTP-era prompt.
        const QSet<QString> dropped = {QStringLiteral("toolbarShowCheckBox"),
                                       QStringLiteral("toolbarMovableCheckBox"),
                                       QStringLiteral("toolButtonStyleComboBox"),
                                       QStringLiteral("showNotification"),
                                       QStringLiteral("noMigrationPrompt"),
                                       // Qafl never shows the browser access prompt, so these switches would do nothing.
                                       QStringLiteral("alwaysAllowAccess"),
                                       QStringLiteral("httpAuthPermission"),
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
                                       QStringLiteral("trayIconAppearance"),
                                       QStringLiteral("customBrowserSupport"),
                                       QStringLiteral("browserTypeComboBox"),
                                       QStringLiteral("customBrowserLocation"),
#endif
#ifdef Q_OS_WIN
                                       // On Windows these share Chrome's and Firefox's registration, so the
                                       // "Chrome, Brave and Vivaldi" and "Firefox and Tor Browser" rows cover them.
                                       QStringLiteral("braveSupport"),
                                       QStringLiteral("vivaldiSupport"),
                                       QStringLiteral("torBrowserSupport"),
#endif
                                       QStringLiteral("customExtensionId")};
        QStringList orphans;
        for (auto* w : settings->findChildren<QWidget*>()) {
            const bool input = qobject_cast<QCheckBox*>(w) || qobject_cast<QComboBox*>(w) || qobject_cast<QSpinBox*>(w)
                               || qobject_cast<QRadioButton*>(w);
            if (!input || w->objectName().isEmpty() || w->objectName().startsWith(QStringLiteral("qafl"))
                || dropped.contains(w->objectName()) || insideSpinOrCombo(w)) {
                continue;
            }
            bool inCard = false;
            for (auto* p = w->parentWidget(); p; p = p->parentWidget()) {
                if (p->property("qaflSettingsCard").toBool() || p->objectName() == QStringLiteral("qaflAdvancedTabs")) {
                    inCard = true;
                    break;
                }
            }
            if (!inCard) {
                orphans << w->objectName();
            }
        }
        QVERIFY2(orphans.isEmpty(), qPrintable(QStringLiteral("Options with no row: ") + orphans.join(QStringLiteral(", "))));
    }

    // Search reaches every page, including rows that used to sit in the old tabs.
    void searchFindsSettingsOnEveryPage_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("rowTitle");
        QTest::newRow("clipboard") << QStringLiteral("clipboard") << QStringLiteral("Clear clipboard after");
        QTest::newRow("tray") << QStringLiteral("tray") << QStringLiteral("Hide to tray when minimized");
        QTest::newRow("contrast") << QStringLiteral("contrast") << QStringLiteral("Theme");
        QTest::newRow("duckduckgo") << QStringLiteral("duckduckgo") << QStringLiteral("Ask DuckDuckGo for icons Qafl can't find");
        QTest::newRow("double-click") << QStringLiteral("double-click") << QStringLiteral("Copy a field by double-clicking it");
        QTest::newRow("expire") << QStringLiteral("expire") << QStringLiteral("Show items that expire soon");
        QTest::newRow("https") << QStringLiteral("https") << QStringLiteral("Keep http and https apart");
        QTest::newRow("one copy") << QStringLiteral("one copy") << QStringLiteral("Run only one copy of Qafl");
    }

    void searchFindsSettingsOnEveryPage()
    {
        QFETCH(QString, query);
        QFETCH(QString, rowTitle);
        auto settings = openSettings();
        auto* search = settings->findChild<QLineEdit*>(QStringLiteral("qaflSettingsSearch"));
        QVERIFY(search);
        search->setText(query);
        emit search->returnPressed();
        QCoreApplication::processEvents();
        auto* stack = settings->findChild<QStackedWidget*>(QStringLiteral("stackedWidget"));
        QVERIFY(stack);
        bool found = false;
        for (auto* title : stack->currentWidget()->findChildren<QLabel*>()) {
            if (title->text() == rowTitle && title->isVisibleTo(stack->currentWidget())) {
                found = true;
            }
        }
        QVERIFY2(found, qPrintable(QStringLiteral("\"%1\" did not show \"%2\"").arg(query, rowTitle)));
    }

    // Settings saved by older versions (KeePassXC keys and the first Qafl keys) still load into the controls.
    void oldSettingsStillLoad()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        {
            QSettings old(dir.filePath(QStringLiteral("keepassxc.ini")), QSettings::IniFormat);
            old.setValue(QStringLiteral("ConfigVersion"), 2);
            old.setValue(QStringLiteral("GUI/ApplicationTheme"), QStringLiteral("light"));
            old.setValue(QStringLiteral("AutoSaveAfterEveryChange"), false);
            old.setValue(QStringLiteral("AutoReloadOnChange"), false);
            old.setValue(QStringLiteral("RememberLastKeyFiles"), false);
            old.setValue(QStringLiteral("NumberOfRememberedLastDatabases"), 9);
            old.setValue(QStringLiteral("GUI/MinimizeOnStartup"), true);
            old.setValue(QStringLiteral("GUI/MinimizeToTray"), true);
            old.setValue(QStringLiteral("Security/LockDatabaseIdle"), true);
            old.setValue(QStringLiteral("Security/LockDatabaseIdleSeconds"), 321);
            old.setValue(QStringLiteral("Security/LockDatabaseMinimize"), true);
            old.setValue(QStringLiteral("Security/ClearClipboardTimeout"), 42);
            old.setValue(QStringLiteral("Security/Security_HideNotes"), true);
            old.setValue(QStringLiteral("Security/ClearSearch"), true);
            old.setValue(QStringLiteral("Security/EnableCopyOnDoubleClick"), true);
            old.setValue(QStringLiteral("AutoGeneratePasswordForNewEntries"), true);
            old.setValue(QStringLiteral("SingleInstance"), false);
            old.setValue(QStringLiteral("Browser/Enabled"), true);
            old.setValue(QStringLiteral("Browser/SearchInAllDatabases"), true);
            old.setValue(QStringLiteral("Browser/AlwaysAllowAccess"), true);
            old.sync();
            QSettings qafl(dir.filePath(QStringLiteral("qafl.ini")), QSettings::IniFormat);
            qafl.setValue(QStringLiteral("Appearance/DefaultsVersion"), 2);
            qafl.setValue(QStringLiteral("Appearance/Density"), QStringLiteral("compact"));
            qafl.setValue(QStringLiteral("MainWindow/ListStyle"), QStringLiteral("columns"));
            qafl.setValue(QStringLiteral("Accessibility/ReduceMotion"), true);
            qafl.sync();
        }
        Config::createConfigFromFile(dir.filePath(QStringLiteral("keepassxc.ini")), dir.filePath(QStringLiteral("local.ini")));
        const auto restore = qScopeGuard([this] { Config::createConfigFromFile(m_roaming, m_local); });
        auto settings = openSettings();
        const auto checked = [&](const char* name) {
            auto* box = settings->findChild<QAbstractButton*>(QLatin1String(name));
            return box && box->isChecked();
        };
        const auto number = [&](const char* name) {
            auto* spin = settings->findChild<QSpinBox*>(QLatin1String(name));
            return spin ? spin->value() : -1;
        };
        QVERIFY(!checked("autoSaveAfterEveryChangeCheckBox"));
        QVERIFY(!checked("autoReloadOnChangeCheckBox"));
        QVERIFY(!checked("rememberLastKeyFilesCheckBox"));
        QCOMPARE(number("rememberLastDatabasesSpinbox"), 9);
        QVERIFY(checked("systrayMinimizeOnStartup"));
        QVERIFY(checked("systrayMinimizeToTrayCheckBox"));
        QVERIFY(checked("lockDatabaseIdleCheckBox"));
        QCOMPARE(number("lockDatabaseIdleSpinBox"), 321);
        QVERIFY(checked("lockDatabaseMinimizeCheckBox"));
        QCOMPARE(number("clearClipboardSpinBox"), 42);
        QVERIFY(checked("hideNotesCheckBox"));
        QVERIFY(checked("clearSearchCheckBox"));
        QVERIFY(checked("EnableCopyOnDoubleClickCheckBox"));
        QVERIFY(checked("autoGeneratePasswordForNewEntriesCheckBox"));
        QVERIFY(!checked("singleInstanceCheckBox"));
        QVERIFY(checked("enableBrowserSupport"));
        QVERIFY(checked("searchInAllDatabases"));
        QVERIFY(checked("qaflDensityCompact"));
        QVERIFY(checked("qaflReduceMotionCheckBox"));
        auto* list = settings->findChild<QComboBox*>(QStringLiteral("qaflListStyle"));
        QVERIFY(list);
        QCOMPARE(list->currentData().toInt(), 1); // Columns
    }

    // Change each shown control, then check what it stored, and that the new value survives
    // closing Settings and a restart. Results go to the inventory file.
    void everyControlRoundTrips()
    {
        auto settings = openSettings();
        // Set the switches that other rows depend on, so those rows can be changed too.
        // "Save changes automatically" forces "Save before locking" on, so it starts off here.
        if (auto* autoSave = settings->findChild<QCheckBox*>(QStringLiteral("autoSaveAfterEveryChangeCheckBox"))) {
            autoSave->setChecked(false);
        }
        for (const char* parent : {"enableBrowserSupport",
                                   "backupBeforeSaveCheckBox",
                                   "useAlternativeSaveCheckBox",
                                   "clearSearchCheckBox",
                                   "useCustomProxy",
                                   "customBrowserSupport",
                                   "systrayShowCheckBox",
                                   "rememberLastDatabasesCheckBox"}) {
            if (auto* box = settings->findChild<QCheckBox*>(QLatin1String(parent))) {
                box->setChecked(true);
            }
        }
        QCoreApplication::processEvents();
        // The first save writes every default once; do it now so it is not blamed on the first row.
        QMetaObject::invokeMethod(settings.get(), "saveSettings");
        QCoreApplication::processEvents();
        config()->sync();
        auto controls = collect(*settings);
        QMap<QString, QString> results;
        QStringList lost;
        for (const auto& c : controls) {
            if (!c.visible || !c.enabled || c.kind.isEmpty() || c.kind == QStringLiteral("button")) {
                continue;
            }
            auto* w = find(*settings, c.path);
            if (!w) {
                results.insert(c.path, QStringLiteral("not found again"));
                continue;
            }
            const auto before = snapshot();
            const auto oldValue = valueOf(w);
            if (!mutate(w)) {
                results.insert(c.path, QStringLiteral("could not change"));
                continue;
            }
            const auto newValue = valueOf(w);
            QMetaObject::invokeMethod(settings.get(), "saveSettings");
            QCoreApplication::processEvents();
            config()->sync();
            const auto after = snapshot();
            QStringList changed;
            for (auto it = after.cbegin(); it != after.cend(); ++it) {
                if (before.value(it.key()) != it.value()) {
                    changed << it.key();
                }
            }
            for (auto it = before.cbegin(); it != before.cend(); ++it) {
                if (!after.contains(it.key())) {
                    changed << it.key() + QStringLiteral(" (removed)");
                }
            }

            // Close and reopen Settings, then restart (read the files again).
            QString reopenValue;
            {
                auto again = openSettings();
                if (auto* w2 = find(*again, c.path)) {
                    reopenValue = valueOf(w2);
                }
            }
            Config::createConfigFromFile(m_roaming, m_local);
            QString restartValue;
            {
                auto again = openSettings();
                if (auto* w3 = find(*again, c.path)) {
                    restartValue = valueOf(w3);
                }
            }
            const bool reopenOk = reopenValue == newValue;
            const bool restartOk = restartValue == newValue;
            results.insert(c.path,
                           QStringLiteral("%1\t%2\t%3\t%4")
                               .arg(changed.isEmpty() ? QStringLiteral("(nothing stored)") : changed.join(QStringLiteral(", ")),
                                    reopenOk ? QStringLiteral("yes") : QStringLiteral("NO (%1)").arg(reopenValue),
                                    restartOk ? QStringLiteral("yes") : QStringLiteral("NO (%1)").arg(restartValue),
                                    oldValue + QStringLiteral(" → ") + newValue));
            if (!changed.isEmpty() && (!reopenOk || !restartOk)) {
                lost << QStringLiteral("%1 › %2 › %3").arg(c.page, c.section, c.title);
            }
            // Put it back, so every row is checked from the same starting point.
            settings = openSettings();
            if (auto* w4 = find(*settings, c.path)) {
                restore(w4, oldValue);
                QMetaObject::invokeMethod(settings.get(), "saveSettings");
                QCoreApplication::processEvents();
                config()->sync();
            }
            settings = openSettings();
        }
        writeInventory(controls, results);
        QVERIFY2(lost.isEmpty(), qPrintable(QStringLiteral("Lost after reopen or restart:\n") + lost.join(QLatin1Char('\n'))));
    }

private:
    std::unique_ptr<ApplicationSettingsWidget> openSettings()
    {
        auto settings = std::make_unique<ApplicationSettingsWidget>();
        settings->loadSettings();
        settings->resize(1000, 760);
        settings->show();
        QCoreApplication::processEvents();
        // Build every page.
        if (auto* list = settings->findChild<QListWidget*>(QStringLiteral("categoryList"))) {
            for (int i = 0; i < list->count(); ++i) {
                list->setCurrentRow(i);
                QCoreApplication::processEvents();
            }
            list->setCurrentRow(0);
        }
        return settings;
    }

    QVector<Control> collect(ApplicationSettingsWidget& settings)
    {
        QVector<Control> out;
        auto* stack = settings.findChild<QStackedWidget*>(QStringLiteral("stackedWidget"));
        auto* list = settings.findChild<QListWidget*>(QStringLiteral("categoryList"));
        if (!stack || !list) {
            return out;
        }
        for (int i = 0; i < stack->count(); ++i) {
            auto* page = stack->widget(i);
            const QString pageTitle = i < list->count() ? list->item(i)->text() : QString::number(i);
            for (auto* w : page->findChildren<QWidget*>()) {
                const auto kind = kindOf(w);
                if (kind.isEmpty() || insideSpinOrCombo(w)) {
                    continue;
                }
                Control c;
                c.page = pageTitle;
                c.section = sectionFor(w);
                c.title = rowTitleFor(w, &c.description);
                bool inCloudPanel = false;
                for (auto* p = w->parentWidget(); p && !inCloudPanel; p = p->parentWidget()) {
                    inCloudPanel = p->objectName() == QStringLiteral("qaflCloudSyncPanel");
                }
                // Pickers and the cloud panel's own layout describe each control in its accessible description.
                if (c.description.isEmpty() && (kind == QStringLiteral("segment") || inCloudPanel)) {
                    c.description = w->accessibleDescription(); // each choice of a picker says what it does
                }
                c.objectName = w->objectName();
                c.kind = kind;
                c.path = QString::number(i) + QLatin1Char(':') + objectPath(w, page);
                c.visible = w->isVisibleTo(page);
                c.listRow = w->property("qaflListRow").toBool();
                c.enabled = w->isEnabled();
                out.append(c);
            }
        }
        return out;
    }

    QWidget* find(ApplicationSettingsWidget& settings, const QString& path)
    {
        auto* stack = settings.findChild<QStackedWidget*>(QStringLiteral("stackedWidget"));
        const int colon = path.indexOf(QLatin1Char(':'));
        const int pageIndex = path.left(colon).toInt();
        if (!stack || pageIndex >= stack->count()) {
            return nullptr;
        }
        auto* page = stack->widget(pageIndex);
        for (auto* w : page->findChildren<QWidget*>()) {
            if (objectPath(w, page) == path.mid(colon + 1)) {
                return w;
            }
        }
        return nullptr;
    }

    static QString valueOf(QWidget* w)
    {
        if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            return b->isChecked() ? QStringLiteral("on") : QStringLiteral("off");
        }
        if (auto* c = qobject_cast<QComboBox*>(w)) {
            return c->currentText();
        }
        if (auto* s = qobject_cast<QSpinBox*>(w)) {
            return QString::number(s->value());
        }
        if (auto* d = qobject_cast<QDoubleSpinBox*>(w)) {
            return QString::number(d->value());
        }
        if (auto* e = qobject_cast<QLineEdit*>(w)) {
            return e->text();
        }
        if (auto* s = qobject_cast<QSlider*>(w)) {
            return QString::number(s->value());
        }
        return {};
    }

    static bool mutate(QWidget* w)
    {
        if (auto* radio = qobject_cast<QRadioButton*>(w)) {
            if (radio->isChecked()) {
                return false; // the other choice of the pair is tested on its own row
            }
            radio->click();
            return radio->isChecked();
        }
        if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            if (b->isCheckable()) {
                if (b->isChecked() && b->group() && b->group()->exclusive()) {
                    return false; // a segment that is already chosen; its siblings are tested
                }
                b->click();
                return true;
            }
            return false;
        }
        if (auto* c = qobject_cast<QComboBox*>(w)) {
            if (c->count() < 2) {
                return false;
            }
            const int next = (c->currentIndex() + 1) % c->count();
            c->setCurrentIndex(next);
            emit c->activated(next); // what a mouse or keyboard pick sends
            return true;
        }
        if (auto* s = qobject_cast<QSpinBox*>(w)) {
            const int step = qMax(1, s->singleStep());
            s->setValue(s->value() + step <= s->maximum() ? s->value() + step : s->value() - step);
            emit s->editingFinished();
            return true;
        }
        if (auto* e = qobject_cast<QLineEdit*>(w)) {
            e->setText(e->text() + QStringLiteral("x"));
            emit e->editingFinished();
            return true;
        }
        if (auto* s = qobject_cast<QSlider*>(w)) {
            s->triggerAction(s->value() < s->maximum() ? QAbstractSlider::SliderPageStepAdd
                                                       : QAbstractSlider::SliderPageStepSub);
            emit s->sliderReleased();
            return true;
        }
        return false;
    }

    // Put a control back to the value it had, the way a person would.
    static void restore(QWidget* w, const QString& value)
    {
        if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            if ((value == QStringLiteral("on")) != b->isChecked() && !(b->group() && b->group()->exclusive() && b->isChecked())) {
                b->click();
            }
            return;
        }
        if (auto* c = qobject_cast<QComboBox*>(w)) {
            const int index = c->findText(value);
            if (index >= 0 && index != c->currentIndex()) {
                c->setCurrentIndex(index);
                emit c->activated(index);
            }
            return;
        }
        if (auto* s = qobject_cast<QSpinBox*>(w)) {
            s->setValue(value.toInt());
            emit s->editingFinished();
            return;
        }
        if (auto* e = qobject_cast<QLineEdit*>(w)) {
            e->setText(value);
            emit e->editingFinished();
            return;
        }
        if (auto* s = qobject_cast<QSlider*>(w)) {
            s->setValue(value.toInt());
            emit s->sliderReleased();
        }
    }

    Snapshot snapshot()
    {
        Snapshot snap = readIni(m_roaming, QStringLiteral("config:"));
        const auto local = readIni(m_local, QStringLiteral("local:"));
        for (auto it = local.cbegin(); it != local.cend(); ++it) {
            snap.insert(it.key(), it.value());
        }
        const auto qafl = readIni(m_dir.filePath(QStringLiteral("qafl.ini")), QStringLiteral("qafl:"));
        for (auto it = qafl.cbegin(); it != qafl.cend(); ++it) {
            snap.insert(it.key(), it.value());
        }
        // Window geometry and other bookkeeping the dialog writes on its own are not settings.
        for (auto it = snap.begin(); it != snap.end();) {
            if (it.key().contains(QStringLiteral("Geometry")) || it.key().contains(QStringLiteral("LastActiveDatabase"))
                || it.key().contains(QStringLiteral("SplitterState"))) {
                it = snap.erase(it);
            } else {
                ++it;
            }
        }
        return snap;
    }

    void writeInventory(const QVector<Control>& controls, const QMap<QString, QString>& results)
    {
        const auto out = qEnvironmentVariable("QAFL_SETTINGS_AUDIT_OUT");
        if (out.isEmpty()) {
            return;
        }
        QFile file(results.isEmpty() ? out + QStringLiteral(".inventory.tsv") : out);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return;
        }
        QTextStream stream(&file);
        stream << "page\tsection\ttitle\tdescription\tkind\tobject\tshown\tenabled\tstores\treopen\trestart\tchange\n";
        for (const auto& c : controls) {
            stream << c.page << '\t' << c.section << '\t' << c.title.simplified() << '\t' << c.description.simplified() << '\t'
                   << c.kind << '\t' << c.objectName << '\t' << (c.visible ? "yes" : "no") << '\t'
                   << (c.enabled ? "yes" : "no") << '\t' << results.value(c.path) << '\n';
        }
    }

    QTemporaryDir m_dir;
    QString m_roaming;
    QString m_local;
    std::unique_ptr<MainWindow> m_window;
    QTimer m_dialogCloser;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflSettingsAudit test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflSettingsAudit.moc"
