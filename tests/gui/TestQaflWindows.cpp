/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Every small window and every question of the app, one after the other: that each has Qafl's one shape, says
// what it is, and starts with the button that does it. With QAFL_SCREENS_OUT set it also takes their pictures:
//   QAFL_SCREENS_OUT=<dir> QAFL_SCREENS_THEME=light|dark|contrast|contrast-dark QAFL_SCREENS_LANG=en|ar
// Only made-up data.

#include "TestQaflQuestions.h"
#include "config-keepassx.h"

#include "autotype/AutoType.h"
#include "autotype/AutoTypeMatch.h"
#include "autotype/AutoTypeSelectDialog.h"
#include "autotype/PickcharsDialog.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/CloneDialog.h"
#include "gui/DatabaseOpenDialog.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/IconDownloaderDialog.h"
#include "gui/IconModels.h"
#include "gui/MainWindow.h"
#include "gui/MergeDialog.h"
#include "gui/MessageBox.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/TotpDialog.h"
#include "gui/TotpExportSettingsDialog.h"
#include "gui/TotpSetupDialog.h"
#include "gui/entry/EditEntryAttachmentsDialog.h"
#include "gui/entry/PreviewEntryAttachmentsDialog.h"
#include "gui/export/ExportDialog.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSheet.h"
#include "gui/widgets/ShortcutWidget.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#ifdef KPXC_FEATURE_BROWSER
#include "browser/BrowserAccessControlDialog.h"
#include "browser/BrowserEntrySaveDialog.h"
#include "browser/BrowserPasskeysConfirmationDialog.h"
#include "gui/passkeys/PasskeyExportDialog.h"
#include "gui/passkeys/PasskeyImportDialog.h"
#endif
#ifdef KPXC_FEATURE_SSHAGENT
#include "sshagent/OpenSSHKeyGenDialog.h"
#endif

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QInputDialog>
#include <QLabel>
#include <QListView>
#include <QMessageBox>
#include <QPainter>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopeGuard>
#include <QScreen>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

namespace
{
    constexpr auto Password = "window-test";

    QString setting(const char* name, const char* usual = "")
    {
        return qEnvironmentVariable(name, QString::fromLatin1(usual));
    }

    void settle(int ms = 60)
    {
        QTest::qWait(ms);
    }
} // namespace

class TestQaflWindows : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        AutoType::createTestInstance();
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_dir.isValid());
        Config::createConfigFromFile(m_dir.filePath("a.ini"), m_dir.filePath("b.ini"));
        const auto theme = setting("QAFL_SCREENS_THEME", "light");
        const bool contrast = theme.startsWith("contrast");
        config()->set(Config::GUI_ApplicationTheme, contrast ? QStringLiteral("auto") : theme);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::QuickAccess_Enabled, false);
        const auto language = setting("QAFL_SCREENS_LANG", "en") == "ar" ? "ar" : "en_US";
        config()->set(Config::GUI_Language, QString::fromLatin1(language));
        Application::bootstrap(language);
        Qafl::applyUiLayoutDirection();
        kpxcApp->applyTheme();
        if (contrast) {
            Qafl::setSystemHighContrastForTesting(true, theme.endsWith("dark"));
        }
        makeVault();
        for (const auto* locked : {"Family.kdbx", "Old laptop.kdbx"}) {
            QVERIFY(QFile::copy(m_dir.filePath("Personal.kdbx"), m_dir.filePath(QString::fromLatin1(locked))));
        }
        m_window.reset(new MainWindow);
        m_window->setAllowScreenCapture(true);
        m_window->resize(qEnvironmentVariableIntValue("QAFL_SCREENS_WIDTH") ? qEnvironmentVariableIntValue("QAFL_SCREENS_WIDTH") : 1000,
                         qEnvironmentVariableIntValue("QAFL_SCREENS_HEIGHT") ? qEnvironmentVariableIntValue("QAFL_SCREENS_HEIGHT") : 720);
        m_window->show();
        m_window->activateWindow();
        m_window->openDatabase(m_dir.filePath("Personal.kdbx"), QString::fromLatin1(Password));
        settle(400);
        m_tabs = m_window->findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(m_tabs && m_tabs->currentDatabaseWidget() && !m_tabs->currentDatabaseWidget()->isLocked());
        m_vault = m_tabs->currentDatabaseWidget();
        m_entry = m_vault->database()->rootGroup()->findEntryByPath("Lumen Bank");
        QVERIFY(m_entry);
    }

    void cleanupTestCase()
    {
        m_window.reset();
    }

    void windows_data()
    {
        QTest::addColumn<std::function<QWidget*()>>("make");
        const auto add = [](const char* name, std::function<QWidget*()> make) { QTest::newRow(name) << std::move(make); };
        add("ask-remember", [this]() -> QWidget* {
            auto* box = new QCheckBox(QCoreApplication::translate("DatabaseWidget", "Remember my choice"));
            MessageBox::question(m_vault, translated("DatabaseWidget", "Empty recycle bin?"), translated("DatabaseWidget", "Are you sure you want to permanently delete everything from your recycle bin?"), MessageBox::Empty | MessageBox::Cancel, MessageBox::Cancel, MessageBox::None, box);
            return nullptr;
        });
        add("clone", [this] { return new CloneDialog(m_vault, m_vault->database().data(), m_entry); });
        add("merge", [this] {
            auto other = QSharedPointer<Database>::create();
            QString error;
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(QString::fromLatin1(Password)));
            other->open(m_dir.filePath("Personal.kdbx"), key, &error);
            auto* changed = other->rootGroup()->findEntryByPath("Lumen Bank");
            changed->beginUpdate();
            changed->setUsername("sara.new@example.com");
            changed->endUpdate();
            auto times = changed->timeInfo();
            times.setLastModificationTime(times.lastModificationTime().addSecs(60));
            changed->setTimeInfo(times);
            auto* added = new Entry;
            added->setUuid(QUuid::createUuid());
            added->setTitle("Cedar Library");
            added->setGroup(other->rootGroup());
            return new MergeDialog(other, m_vault->database(), m_vault);
        });
        add("merge-nothing", [this] { return new MergeDialog(Merger::ChangeList{}, m_vault); });
        add("totp-setup", [this] { return new TotpSetupDialog(m_vault, m_entry); });
        add("totp-code", [this] { return new TotpDialog(m_vault, m_entry); });
        add("totp-qr", [this] { return new TotpExportSettingsDialog(m_vault, m_entry); });
        add("icons", [this] {
            auto* icons = new IconDownloaderDialog(m_vault);
            return icons;
        });
        add("export", [this] { return new ExportDialog(m_vault->database(), m_tabs); });
        add("attachment-preview", [this] {
            auto* preview = new PreviewEntryAttachmentsDialog(m_vault);
            preview->setAttachment({"recovery codes.txt", "4821-9930\n1174-6620\n8839-0021\n"});
            return preview;
        });
        add("attachment-edit", [this] {
            auto* edit = new EditEntryAttachmentsDialog(m_vault);
            edit->setAttachment({"recovery codes.txt", "4821-9930\n1174-6620\n8839-0021\n"});
            return edit;
        });
        add("emergency-sheet", [this]() -> QWidget* {
            return Qafl::EmergencySheet::showDialog(m_window.data(), Qafl::EmergencySheet::readFacts(m_vault->database().data()));
        });
        const auto enroll = [this](const QList<Entry*>& items, const char* origin, int steps) {
            auto* ask = new Qafl::EnrollTotp::Dialog(
                m_vault,
                m_vault->database(),
                items,
                "otpauth://totp/Lumen%20Bank:sara@example.com?secret=JBSWY3DPEHPK3PXP&issuer=Lumen%20Bank",
                QString::fromLatin1(origin));
            for (int i = 0; i < steps; ++i) {
                ask->advance();
            }
            return ask;
        };
        add("enroll-replace", [=] { return enroll({m_entry}, "https://lumenbank.example", 0); });
        add("enroll-confirm", [=] { return enroll({m_entry}, "https://lumenbank.example", 1); });
        add("enroll-choose", [=] { return enroll({}, "https://lumenbank.example", 0); });
        add("enroll-mismatch", [=] { return enroll({}, "https://lumenbank-login.example", 0); });
        add("enroll-invalid", [this] {
            return new Qafl::EnrollTotp::Dialog(m_vault, m_vault->database(), {}, "otpauth://hotp/x?secret=A", {});
        });
        add("open-from-cloud", [this]() -> QWidget* {
            Qafl::OpenFromCloud::promptAndDownloadVault(m_window.data());
            return nullptr;
        });
        const auto update = [this](auto show) {
            auto* dialog = new Qafl::Updater::UpdateDialog(m_window.data());
            show(dialog);
            return dialog;
        };
        add("update-checking", [=] { return update([](auto* d) { d->showChecking(); }); });
        add("update-none", [=] { return update([](auto* d) { d->showUpToDate(); }); });
        add("update-error", [=] { return update([](auto* d) { d->showError("The connection was closed."); }); });
        add("update-release", [=] {
            Qafl::Updater::ReleaseInfo info;
            info.version = "9.1.0";
            info.releaseNotes = "- Faster search\n- A page for every code\n- Fixes for long names";
            info.installerName = "Qafl-Setup.exe";
            info.installerSize = 41 * 1024 * 1024;
            info.installerUrl = QUrl("https://example.com/Qafl-Setup.exe");
            info.checksumsUrl = QUrl("https://example.com/SHA256SUMS.txt");
            return update([info](auto* d) { d->showRelease(info); });
        });
        add("about", [this] { return new AboutDialog(m_window.data()); });
        add("auto-type", [this] {
            auto* select = new AutoTypeSelectDialog;
            const auto entries = m_vault->database()->rootGroup()->entriesRecursive();
            QList<AutoTypeMatch> matches;
            for (auto* entry : entries.mid(0, 3)) {
                matches << AutoTypeMatch(entry, "{USERNAME}{TAB}{PASSWORD}{ENTER}");
            }
            select->setMatches(matches, {m_vault->database()}, {});
            return select;
        });
        add("pick-characters", [this] { return new PickcharsDialog("window-test", m_window.data()); });
        add("unlock", [this] {
            auto* unlock = new DatabaseOpenDialog(m_window.data());
            auto* locked = new DatabaseWidget(QSharedPointer<Database>::create(m_dir.filePath("Work.kdbx")), unlock);
            locked->hide();
            unlock->setTarget(locked, m_dir.filePath("Work.kdbx"));
            return unlock;
        });
        add("unlock-away", [this] {
            auto* unlock = new DatabaseOpenDialog(m_window.data());
            auto* away = new DatabaseWidget(QSharedPointer<Database>::create(m_dir.filePath("Unplugged/Work.kdbx")), unlock);
            away->hide();
            unlock->setTarget(away, m_dir.filePath("Unplugged/Work.kdbx"));
            return unlock;
        });
        add("unlock-many", [this] {
            auto* unlock = new DatabaseOpenDialog(m_window.data());
            DatabaseWidget* chosen = nullptr;
            for (const auto* name : {"Work.kdbx", "Family.kdbx", "Old laptop.kdbx"}) {
                auto* locked = new DatabaseWidget(QSharedPointer<Database>::create(m_dir.filePath(name)), unlock);
                locked->hide();
                unlock->addDatabaseTab(locked);
                chosen = locked;
            }
            unlock->setActiveDatabaseTab(chosen);
            return unlock;
        });
        add("save-search", [this] {
            auto* ask = new QInputDialog(m_vault);
            ask->setComboBoxEditable(true);
            ask->setComboBoxItems({"", "Work logins"});
            ask->setOkButtonText(translated("DatabaseWidget", "Save"));
            ask->setLabelText(translated("DatabaseWidget", "Enter a unique name or overwrite an existing search from the list:"));
            ask->setWindowTitle(translated("DatabaseWidget", "Save Search"));
            return ask;
        });
        add("rename", [this] {
            auto* ask = new QInputDialog(m_vault);
            ask->setWindowTitle(translated("TagView", "Rename tag…"));
            ask->setLabelText(translated("TagView", "Name"));
            ask->setTextValue("Travel");
            return ask;
        });
        add("new-keys", [this] {
            auto* ask = new QDialog(m_window.data());
            auto* lines = new QVBoxLayout(ask);
            lines->addWidget(new ShortcutWidget(ask));
            lines->addWidget(new QDialogButtonBox(
                QDialogButtonBox::Save | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, ask));
            ask->setWindowTitle("Lock the vault");
            return ask;
        });
        add("vault-icon", [this] {
            auto* ask = new QDialog(m_window.data());
            auto* lines = new QVBoxLayout(ask);
            auto* pictures = new QListView(ask);
            pictures->setFlow(QListView::LeftToRight);
            pictures->setWrapping(true);
            pictures->setResizeMode(QListView::Adjust);
            pictures->setModel(new DefaultIconModel(pictures));
            pictures->setCurrentIndex(pictures->model()->index(4, 0));
            lines->addWidget(pictures);
            lines->addWidget(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, ask));
            ask->setWindowTitle(translated("DatabaseSettingsWidgetGeneral", "Select Database Icon"));
            return ask;
        });
        add("progress", [this] {
            auto* wait = new QProgressDialog("Fetching logos 3 of 12…", "Cancel", 0, 12, m_window.data());
            wait->setWindowTitle("Getting website logos");
            wait->setMinimumDuration(0);
            wait->setAutoReset(false);
            wait->setValue(3);
            return wait;
        });
        add("generator", [this]() -> QWidget* { return PasswordGeneratorWidget::popupGenerator(m_window.data()); });
#ifdef KPXC_FEATURE_BROWSER
        add("browser-connect", [this] {
            auto* ask = new QInputDialog(m_vault);
            ask->setWindowTitle(QCoreApplication::translate("BrowserService", "KeePassXC - New key association request"));
            ask->setLabelText(QCoreApplication::translate("BrowserService", "You have received an association request for the following database:\n%1\n\n"
                                  "Give the connection a unique name or ID, for example:\nchrome-laptop.").arg("Personal"));
            ask->setOkButtonText(QCoreApplication::translate("BrowserService", "Save and allow access"));
            ask->setWindowFlags(ask->windowFlags() | Qt::WindowStaysOnTopHint);
            return ask;
        });
        add("browser-access", [this] {
            auto* access = new BrowserAccessControlDialog(m_vault);
            QList<EntryItem> items;
            for (auto* entry : m_vault->database()->rootGroup()->entriesRecursive().mid(0, 3)) {
                items << EntryItem{m_vault->database()->uuid(), entry->uuid(), entry->title(), entry->url(), entry->username()};
            }
            access->setEntries(items, "https://lumenbank.example/login", false);
            return access;
        });
        add("browser-save", [this] {
            auto* save = new BrowserEntrySaveDialog(m_vault);
            QList<DatabaseWidget*> vaults{m_vault, m_vault};
            save->setItems(vaults, m_vault);
            return save;
        });
        add("passkey-new", [this] {
            auto* ask = new BrowserPasskeysConfirmationDialog(m_vault);
            ask->registerCredential("sara@example.com", "lumenbank.example", {}, 60000);
            return ask;
        });
        add("passkey-update", [this] {
            auto* ask = new BrowserPasskeysConfirmationDialog(m_vault);
            ask->registerCredential("sara@example.com", "lumenbank.example", {m_entry}, 60000);
            return ask;
        });
        add("passkey-use", [this] {
            auto* ask = new BrowserPasskeysConfirmationDialog(m_vault);
            ask->authenticateCredential({m_entry}, "lumenbank.example", 60000);
            return ask;
        });
        add("passkey-export", [this] {
            auto* dialog = new PasskeyExportDialog(m_vault);
            dialog->setEntries({m_entry});
            return dialog;
        });
        add("passkey-import", [this] {
            auto* dialog = new PasskeyImportDialog(m_vault);
            dialog->setInfo("lumenbank.example", "sara@example.com", m_vault->database(), false);
            return dialog;
        });
#endif
#ifdef KPXC_FEATURE_SSHAGENT
        add("ssh-key", [this] { return new OpenSSHKeyGenDialog(m_vault); });
#endif
    }

    void windows()
    {
        QFETCH(std::function<QWidget*()>, make);
        const QString name = QString::fromLatin1(QTest::currentDataTag());
        bool seen = false;
        // A question waits for its answer, so it is looked at from a timer.
        QTimer look;
        look.setInterval(120);
        connect(&look, &QTimer::timeout, this, [&] {
            if (auto* window = small()) {
                look.stop();
                seen = true;
                picture(window, name);
                check(window);
                window->close();
            }
        });
        look.start();
        QPointer<QWidget> window = make();
        if (window && !window->isVisible()) {
            if (auto* dialog = qobject_cast<QDialog*>(window.data()); dialog && dialog->parentWidget()) {
                dialog->open();
            } else {
                window->show();
            }
        }
        QTRY_VERIFY_WITH_TIMEOUT(seen, 3000);
        settle(30);
        if (window) {
            window->hide();
            window->deleteLater();
        }
        settle(30);
    }

    void questions_data()
    {
        QTest::addColumn<int>("which");
        int which = 0;
        for (const auto& question : ::questions) {
            const auto name = QStringLiteral("%1-%2").arg(which, 2, 10, QLatin1Char('0')).arg(QLatin1String(question.context));
            QTest::newRow(qPrintable(name)) << which;
            ++which;
        }
    }

    // Each of them says what happens in its own words: no "Are you sure?" and no plain "Yes" and "No".
    void questions()
    {
        QFETCH(int, which);
        const auto& question = ::questions[which];
        const auto title = translated(question.context, question.title);
        QStringList text;
        for (const auto& part : QString::fromLatin1(question.text).split(QLatin1Char('|'))) {
            auto words = translated(question.context, qPrintable(part));
            for (const auto* with : {"Personal", part.contains("(s)") ? "1" : "sara@example.com"}) {
                if (words.contains(QLatin1String("%1")) || words.contains(QLatin1String("%2"))) {
                    words = words.arg(QLatin1String(with));
                }
            }
            text << words;
        }
        bool seen = false;
        QTimer look;
        look.setInterval(100);
        connect(&look, &QTimer::timeout, this, [&] {
            auto* window = qobject_cast<QMessageBox*>(small());
            if (!window) {
                return;
            }
            look.stop();
            seen = true;
            const auto answered = qScopeGuard([window = QPointer<QMessageBox>(window)] { // also when something is wrong
                if (window && window->isVisible()) {
                    window->findChildren<QPushButton*>().first()->click();
                }
            });
            picture(window, QStringLiteral("question-") + QString::fromLatin1(QTest::currentDataTag()));
            check(window);
            if (setting("QAFL_SCREENS_LANG", "en") == "en") {
                QVERIFY2(!title.contains("KeePassXC") && !title.startsWith("Confirm"), qPrintable(title));
                for (const auto* old : {"database", "entry", "entries", "recycle bin", "re you sure"}) {
                    QVERIFY2(!text.join(' ').contains(QLatin1String(old)), qPrintable(text.join(' ')));
                }
            }
            // The first button is the one the question is about, and the way out is the last.
            const auto* box = window->findChild<QDialogButtonBox*>();
            for (auto* button : box->buttons()) {
                if (button->property("qaflPrimaryButton").toBool()) {
                    const bool mirrored = window->isRightToLeft();
                    for (auto* other : box->buttons()) {
                        QVERIFY2(mirrored ? other->x() <= button->x() : other->x() >= button->x(), qPrintable("not first: " + button->text()));
                    }
                }
            }
            int filled = 0;
            for (auto* button : window->findChildren<QPushButton*>()) {
                const auto answer = button->property("qaflAnswer").toInt();
                QVERIFY2(!(answer & (MessageBox::Yes | MessageBox::No)) || button->text() != MessageBoxWords(answer), qPrintable(title));
                filled += button->property("qaflPrimaryButton").toBool();
                if (button->property("qaflDanger").toBool()) {
                    QVERIFY2(!button->isDefault() && !button->hasFocus(), "Enter must not lose anything");
                }
            }
            QCOMPARE(filled, 1);
            QTest::keyClick(window, Qt::Key_Escape);
            if (window->isVisible()) { // both answers matter, so there is no way around them
                QVERIFY2(QLatin1String(question.title) == QLatin1String("Attachment modified"), qPrintable(title));
            }
        });
        look.start();
        MessageBox::question(m_vault, title, text.join(QStringLiteral("<br><br>")), question.buttons, question.usual);
        QVERIFY(seen);
        settle(20);
    }

private:
    // The plural ones are asked for one thing.
    static QString translated(const char* context, const char* source)
    {
        const bool counts = QByteArray(source).contains("%n") || QByteArray(source).contains("(s)");
        return QCoreApplication::translate(context, source, nullptr, counts ? 1 : -1);
    }

    static QString MessageBoxWords(int answer)
    {
        QDialogButtonBox words;
        return words.addButton(answer & MessageBox::Yes ? QDialogButtonBox::Yes : QDialogButtonBox::No)->text();
    }

    // One shape, on the screen, with every word in its place.
    void check(QWidget* window)
    {
        QVERIFY(Qafl::Sheet::isDressed(window));
        const auto whole = window->geometry().adjusted(26, 26, -26, -26);
        QVERIFY2(window->screen()->availableGeometry().contains(whole),
                 qPrintable(QStringLiteral("past the screen: %1 to %2").arg(whole.top()).arg(whole.bottom())));
        for (auto* button : window->findChildren<QPushButton*>()) {
            if (window->property("qaflFillsSheet").toBool()) {
                break; // the small door has round buttons with a picture only
            }
            const bool words = button->property("qaflPrimaryButton").toBool() || button->property("qaflSecondaryButton").toBool() || button->property("qaflLinkButton").toBool();
            if (words && button->isVisible() && !button->text().isEmpty()) {
                QVERIFY2(button->width() >= button->fontMetrics().horizontalAdvance(button->text()), qPrintable("cut: " + button->text()));
                QVERIFY2(button->mapTo(window, button->rect().bottomRight()).x() <= window->width() - 26 && button->mapTo(window, QPoint()).x() >= 26, qPrintable("outside: " + button->text()));
            }
        }
        for (auto* label : window->findChildren<QLabel*>()) {
            if (!label->isVisible() || label->text().isEmpty()) {
                continue;
            }
            if (label->wordWrap()) {
                QVERIFY2(label->height() + 1 >= label->heightForWidth(label->width()), qPrintable("cut: " + label->text()));
            } else if (!label->property("qaflElided").toBool() && !label->inherits("ElidedLabel")) {
                QVERIFY2(label->width() + 1 >= label->sizeHint().width(), qPrintable("cut: " + label->text()));
            }
        }
    }

    QWidget* small() const
    {
        if (auto* modal = QApplication::activeModalWidget()) {
            return modal;
        }
        for (auto* window : QApplication::topLevelWidgets()) {
            if (window != m_window.data() && window->isVisible() && (qobject_cast<QDialog*>(window) || window->inherits("PasswordGeneratorWidget"))) {
                return window;
            }
        }
        return nullptr;
    }

    void picture(QWidget* over, const QString& name)
    {
        const auto place = setting("QAFL_SCREENS_OUT");
        if (place.isEmpty()) {
            return;
        }
        QVERIFY(QDir().mkpath(place));
        auto seen = m_window->grab();
        QPainter painter(&seen);
        auto small = over->grab();
        painter.drawPixmap(over->mapToGlobal(QPoint()) - m_window->mapToGlobal(QPoint()), small);
        painter.end();
        const auto start = QStringLiteral("%1-%2-%3x-window-%4").arg(setting("QAFL_SCREENS_THEME", "light"), setting("QAFL_SCREENS_LANG", "en"), QString::number(m_window->devicePixelRatioF()).replace('.', '_'), name);
        seen.save(QDir(place).filePath(start + ".png"));
    }

    void makeVault()
    {
        const bool arabic = setting("QAFL_SCREENS_LANG") == "ar";
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QString::fromLatin1(Password)));
        for (const auto* name : {"Personal", "Work"}) {
            auto db = QSharedPointer<Database>::create();
            db->metadata()->setName(QString::fromLatin1(name));
            QVERIFY(db->setKey(key));
            const auto add = [&](const char* title, const char* user, const char* site) {
                auto* entry = new Entry;
                entry->setUuid(QUuid::createUuid());
                entry->setTitle(QString::fromUtf8(title));
                entry->setUsername(QString::fromLatin1(user));
                entry->setPassword("kV7!made-up-2pQ");
                entry->setUrl(QString::fromLatin1(site));
                entry->setGroup(db->rootGroup());
                return entry;
            };
            add("Lumen Bank", "sara@example.com", "https://lumenbank.example")->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
            add(arabic ? "بريد نور" : "Noor Mail", "sara.noor@example.com", "https://noormail.example");
            add("Kestrel Air", "sara", "https://kestrel.example");
            QString error;
            QVERIFY2(db->saveAs(m_dir.filePath(QString::fromLatin1(name) + ".kdbx"), Database::Atomic, {}, &error), qPrintable(error));
        }
    }

    QTemporaryDir m_dir;
    QScopedPointer<MainWindow> m_window;
    QPointer<DatabaseTabWidget> m_tabs;
    QPointer<DatabaseWidget> m_vault;
    QPointer<Entry> m_entry;
};

Q_DECLARE_METATYPE(std::function<QWidget*()>)

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflWindows test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflWindows.moc"
