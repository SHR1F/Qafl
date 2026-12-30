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
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/Argon2Kdf.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/safety/QaflChange.h"
#include "gui/qafl/safety/QaflSafetyList.h"
#include "gui/qafl/safety/QaflSafetyPins.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/reports/ReportsDialog.h"
#include "gui/reports/ReportsWidgetHibp.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractButton>
#include <QComboBox>
#include <QAbstractItemModel>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QVBoxLayout>
#include <QTimer>

#ifdef KPXC_FEATURE_NETWORK
#include <QNetworkAccessManager>
#include <QNetworkReply>

// Replace the upstream manager for the test so that consenting always uses a deterministic local reply.
extern QNetworkAccessManager* g_netMgr;
#endif

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

namespace
{
    namespace Radar = Qafl::Watchtower;
    using Radar::Category;

    QString strong(const QString& tag)
    {
        return tag + QStringLiteral("-Zq7!vR2#mK9$tL4@xW8&nP5^");
    }

    QSharedPointer<Database> makeDatabase()
    {
        auto database = QSharedPointer<Database>::create();
        database->rootGroup()->setName("Passwords");
        return database;
    }

    Entry* addEntry(const QSharedPointer<Database>& database,
                    const QString& title,
                    const QString& password,
                    const QString& url = {})
    {
        auto* entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setGroup(database->rootGroup());
        entry->setTitle(title);
        entry->setUsername(QStringLiteral("sam"));
        entry->setPassword(password);
        entry->setUrl(url);
        return entry;
    }

    void expiry(Entry* entry, int days)
    {
        auto time = entry->timeInfo();
        time.setExpires(true);
        time.setExpiryTime(QDateTime::currentDateTime().addDays(days));
        entry->setTimeInfo(time);
    }

    QByteArray sha1(const QString& password)
    {
        return QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Sha1).toHex().toUpper();
    }

    QMutex logMutex;
    QStringList capturedMessages;

    void captureMessage(QtMsgType, const QMessageLogContext&, const QString& message)
    {
        const QMutexLocker lock(&logMutex);
        capturedMessages.append(message);
    }

    void collectModelTexts(const QAbstractItemModel* model, QStringList& texts, const QModelIndex& parent = {})
    {
        for (int row = 0; row < model->rowCount(parent); ++row) {
            for (int column = 0; column < model->columnCount(parent); ++column) {
                const auto index = model->index(row, column, parent);
                const auto data = model->itemData(index);
                for (const auto& value : data) {
                    texts.append(value.toString());
                }
                if (column == 0) {
                    collectModelTexts(model, texts, index);
                }
            }
        }
    }

    int countDifferingPixels(const QImage& first, const QImage& second)
    {
        const QImage a = first.convertToFormat(QImage::Format_ARGB32);
        const QImage b = second.convertToFormat(QImage::Format_ARGB32);
        if (a.size() != b.size()) {
            return -1;
        }
        int differing = 0;
        for (int y = 0; y < a.height(); ++y) {
            const auto* lineA = reinterpret_cast<const QRgb*>(a.constScanLine(y));
            const auto* lineB = reinterpret_cast<const QRgb*>(b.constScanLine(y));
            for (int x = 0; x < a.width(); ++x) {
                if (lineA[x] != lineB[x]) {
                    ++differing;
                }
            }
        }
        return differing;
    }

    QString headingOf(const QWidget& page)
    {
        return page.findChild<QLabel*>("qaflSafetyHeading")->text();
    }

    QString pinName(const QWidget& page, const char* key)
    {
        const auto* pin = page.findChild<QAbstractButton*>(QStringLiteral("qaflSafetyPin") + QLatin1String(key));
        return pin ? pin->accessibleName() : QString();
    }

    QStringList collectTexts(const Radar::Widget& page)
    {
        QStringList texts;
        auto widgets = page.findChildren<QWidget*>();
        widgets.append(const_cast<Radar::Widget*>(&page));
        for (auto* widget : widgets) {
            texts << widget->toolTip() << widget->statusTip() << widget->whatsThis() << widget->accessibleName()
                  << widget->accessibleDescription() << widget->windowTitle();
            if (auto* label = qobject_cast<QLabel*>(widget)) {
                texts << label->text();
            }
            if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
                texts << button->text();
            }
            if (auto* accessible = QAccessible::queryAccessibleInterface(widget)) {
                for (auto role : {QAccessible::Name,
                                  QAccessible::Description,
                                  QAccessible::Value,
                                  QAccessible::Help,
                                  QAccessible::Accelerator}) {
                    texts << accessible->text(role);
                }
            }
        }
        for (auto* model : page.findChildren<QAbstractItemModel*>()) {
            collectModelTexts(model, texts);
        }
        return texts;
    }

#ifdef KPXC_FEATURE_NETWORK
    class FakeReply final : public QNetworkReply
    {
    public:
        FakeReply(const QNetworkRequest& request, QByteArray response, bool offline, QObject* parent)
            : QNetworkReply(parent)
            , m_response(std::move(response))
        {
            setRequest(request);
            setUrl(request.url());
            open(ReadOnly | Unbuffered);
            QTimer::singleShot(0, this, [this, offline] {
                if (isFinished()) {
                    return;
                }
                if (offline) {
                    setError(HostNotFoundError, QStringLiteral("Network fixture could not connect"));
                }
                emit readyRead();
                setFinished(true);
                emit finished();
            });
        }

        void abort() override
        {
            if (!isFinished()) {
                setError(OperationCanceledError, QStringLiteral("Canceled"));
                setFinished(true);
                emit finished();
            }
        }

        qint64 bytesAvailable() const override
        {
            return m_response.size() + QNetworkReply::bytesAvailable();
        }

    protected:
        qint64 readData(char* data, qint64 maxSize) override
        {
            const auto count = qMin<qint64>(maxSize, m_response.size());
            if (count > 0) {
                std::memcpy(data, m_response.constData(), count);
                m_response.remove(0, count);
            }
            return count > 0 ? count : -1;
        }

    private:
        QByteArray m_response;
    };

    class FakeNetwork final : public QNetworkAccessManager
    {
    public:
        QList<QUrl> urls;
        QByteArray response;
        bool offline = false;

    protected:
        QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice*) override
        {
            urls.append(request.url());
            return new FakeReply(request, response, offline, this);
        }
    };
#endif
} // namespace

class TestQaflWatchtower : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::AutoSaveNonDataChanges, false);
        config()->set(Config::HideWindowOnCopy, false);
        config()->set(Config::BackupBeforeSave, false);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
    }

    void prioritiesAndReuseChains()
    {
        auto database = makeDatabase();
        const auto shared = strong("same");
        auto* first = addEntry(database, "First", shared);
        auto* second = addEntry(database, "Second", shared);
        auto* third = addEntry(database, "Third", shared);
        addEntry(database, "Different case", shared.toUpper());
        auto* ignored = addEntry(database, "Ignored", shared);
        ignored->setExcludeFromReports(true);
        addEntry(database, "Other cluster A", strong("other"));
        addEntry(database, "Other cluster B", strong("other"));
        addEntry(database, "Weak", "password");
        expiry(addEntry(database, "Expired", {}), -2);
        expiry(addEntry(database, "Soon", {}), 10);
        expiry(addEntry(database, "Later", {}), 60);
        auto* old = addEntry(database, "Old", strong("old"));
        auto time = old->timeInfo();
        time.setCreationTime(QDateTime::currentDateTime().addDays(-400));
        old->setTimeInfo(time);
        database->markAsClean();

        const auto report = Radar::analyze(database);
        QCOMPARE(report.count(Category::Reused), 5);
        QSet<Entry*> members;
        const auto id = report.of(Category::Reused).first().cluster;
        for (const auto& item : report.of(Category::Reused)) {
            QVERIFY(item.cluster > 0);
            QVERIFY(item.reason.isEmpty());
            if (item.cluster == id) {
                members.insert(item.entry.data());
            }
        }
        const QSet<Entry*> expected{first, second, third};
        QCOMPARE(members, expected);
        QCOMPARE(report.count(Category::Weak), 1);
        QCOMPARE(report.count(Category::Expired), 1);
        QCOMPARE(report.count(Category::Expiring), 1);
        QCOMPARE(report.count(Category::Old), 1);
        QCOMPARE(report.count(Category::Ignored), 1);
        QCOMPARE(report.count(Category::Breached), 0);
        QVERIFY(!database->isModified());

        Radar::Widget page;
        page.resize(420, 580);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        QCOMPARE(page.currentCategory(), Category::Reused);
        auto* view = page.findChild<QListView*>("qaflRadarItems");
        QVERIFY(view);
        QCOMPARE(view->model()->rowCount(), 7);
        QCOMPARE(view->model()->index(0, 0).data().toString(), QStringLiteral("3 items share one password"));
        QCOMPARE(view->model()->index(4, 0).data().toString(), QStringLiteral("2 items share one password"));
        for (auto row : {1, 2, 3, 5, 6}) {
            const auto index = view->model()->index(row, 0);
            QVERIFY(index.data(Qt::AccessibleDescriptionRole).toString().contains("Change it"));
            QVERIFY(!view->indexWidget(index));
        }
        QCOMPARE(report.uniqueAttention, 8);
        QCOMPARE(page.report().uniqueAttention, report.uniqueAttention);
        QCOMPARE(headingOf(page), QStringLiteral("8 places to close"));
        // Each check stands on its pin with its own number; an end that came and one that comes share a pin.
        QCOMPARE(pinName(page, "Leaked"), QStringLiteral("Leaked, Not checked yet"));
        QCOMPARE(pinName(page, "Reused"), QStringLiteral("Reused, 5 items"));
        QCOMPARE(pinName(page, "Weak"), QStringLiteral("Weak, 1 item"));
        QCOMPARE(pinName(page, "Ending"), QStringLiteral("Ending, 2 items"));
        QCOMPARE(pinName(page, "SignIn"), QStringLiteral("Sign-in, Nothing open"));
        QCOMPARE(pinName(page, "Old"), QStringLiteral("Old, 1 item"));
        page.findChild<QAbstractButton*>("qaflSafetyPinEnding")->click();
        QCOMPARE(page.currentCategory(), Category::Expiring);
        QCOMPARE(view->model()->rowCount(), 2);
        QCOMPARE(view->model()->index(0, 0).data().toString(), QStringLiteral("Expired"));
        QCOMPARE(view->model()->index(1, 0).data().toString(), QStringLiteral("Soon"));
        // One group needs no line of its own above its items.
        page.findChild<QAbstractButton*>("qaflSafetyPinReused")->click();
        page.setLayoutDirection(Qt::RightToLeft);
        QCoreApplication::processEvents();
        const auto rowIndex = view->model()->index(1, 0);
        auto* list = page.findChild<Radar::IssueList*>("qaflRadarItems");
        QVERIFY(list->buttonRect(rowIndex).center().x() < view->visualRect(rowIndex).center().x());
        QVERIFY(list->moreRect(rowIndex).isEmpty() || !list->moreRect(rowIndex).intersects(list->buttonRect(rowIndex)));
    }

    void virtualizedFiveThousandReusedEntries()
    {
        constexpr int entryCount = 5000;
        auto database = makeDatabase();
        const auto shared = strong("large reuse");
        for (int i = 0; i < entryCount; ++i) {
            auto* entry = addEntry(database, QStringLiteral("Account %1").arg(i), shared);
            if (i == 0) {
                expiry(entry, -2);
            }
        }
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 750);
        auto* view = page.findChild<QListView*>("qaflRadarItems");
        QVERIFY(view);
        const auto widgets = page.findChildren<QWidget*>().size();
        page.load(database);
        page.show();
        QVERIFY(!page.isLoaded());
        QCOMPARE(headingOf(page), QStringLiteral("Checking…"));
        bool eventDelivered = false;
        QTimer::singleShot(0, &page, [&] { eventDelivered = true; });

        QTRY_VERIFY(page.isLoaded());
        QVERIFY(eventDelivered);
        QCOMPARE(page.report().uniqueAttention, entryCount);
        QCOMPARE(view->model()->rowCount(), entryCount);
        QCOMPARE(page.findChild<QLabel*>("qaflSafetyTitle")->text(), QStringLiteral("5000 items share one password"));
        view->scrollToBottom();
        QVERIFY(!view->indexWidget(view->model()->index(entryCount - 1, 0)));
        page.selectCategory(Category::Expired);
        QCOMPARE(view->model()->rowCount(), 1);
        page.selectCategory(Category::Reused);
        QCOMPARE(view->model()->rowCount(), entryCount);
        QCOMPARE(page.findChildren<QWidget*>().size(), widgets);

        page.hide();
        QVERIFY(!page.isLoaded());
        page.show();
        QVERIFY(page.isLoaded()); // Same vault revision uses the completed report immediately.
        QCOMPARE(view->model()->rowCount(), entryCount);
    }

    void offlineDirectoryMatchesOnlyWebsiteLogins()
    {
        QVERIFY(Radar::siteForWebsite("HTTPS://login.GitHub.COM.:443/session").passkey);
        QVERIFY(Radar::siteForWebsite("github.com/path").totp);
        QVERIFY(Radar::siteForWebsite("https://www.mercadolivre.com.br").totp);
        QVERIFY(Radar::siteForWebsite("https://github.com").security.isValid());
        QVERIFY(Radar::siteForWebsite("https://github.com").changePassword.isValid());
        QFile directory(":/qafl/sites/2fa-passkeys.json");
        QVERIFY(directory.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(directory.readAll()).object().value("sites").toObject().size() >= 120);
        for (const auto& url : {"https://github.com.invalid",
                                "https://evilgithub.com",
                                "https://github.com@evil.com",
                                "ftp://github.com",
                                "{REF:U@T:GitHub}",
                                ""}) {
            const auto site = Radar::siteForWebsite(QString::fromLatin1(url));
            QVERIFY(!site.totp && !site.passkey);
        }

        auto database = makeDatabase();
        auto* missingBoth = addEntry(database, "Both", strong("both"), "https://github.com");
        auto* onlyPasskey = addEntry(database, "Has TOTP", strong("totp"), "https://github.com");
        auto* onlyTotp = addEntry(database, "Has passkey", strong("passkey"), "https://github.com");
        auto* covered = addEntry(database, "Covered", strong("covered"), "https://github.com");
        auto* nonLogin = addEntry(database, "Unrelated", strong("non-login"), "https://github.com");
        nonLogin->attributes()->set(Qafl::NewItem::TypeAttribute, QStringLiteral("wifi"));
        addEntry(database, "No URL", strong("no-url"));
        addEntry(database, "Unknown", strong("unknown"), "https://unknown.example");
        for (auto* entry : {onlyPasskey, covered}) {
            entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        }
        for (auto* entry : {onlyTotp, covered}) {
            entry->attributes()->set(EntryAttributes::PasskeyAttribute, QStringLiteral("test-passkey-key"), true);
            QVERIFY(entry->hasPasskey());
        }
        const auto report = Radar::analyze(database);
        QCOMPARE(report.count(Category::Upgrades), 3);
        for (const auto& item : report.of(Category::Upgrades)) {
            QCOMPARE(item.suggestTotp, item.entry == missingBoth || item.entry == onlyTotp);
            QCOMPARE(item.suggestPasskey, item.entry == missingBoth || item.entry == onlyPasskey);
        }
    }

    void survivalAndIgnore()
    {
        const auto database = makeDatabase();
        auto kdf = QSharedPointer<Argon2Kdf>::create(Argon2Kdf::Type::Argon2id);
        QVERIFY(kdf->setRounds(3));
        QVERIFY(kdf->setMemory(64 * 1024));
        database->setKdf(kdf);
        database->markAsClean();
        auto facts = Radar::vaultSurvival(*database);
        QVERIFY(facts.kdf.contains("Argon2id"));
        QVERIFY(facts.cipher.contains("AES"));
        QVERIFY(facts.strongKdf);
        QVERIFY(!facts.backupsOn);
        QVERIFY(!database->isModified());
        QVERIFY(kdf->setRounds(2));
        QVERIFY(!Radar::vaultSurvival(*database).strongKdf);
        QVERIFY(kdf->setRounds(3));
        QVERIFY(kdf->setMemory(16 * 1024));
        QVERIFY(!Radar::vaultSurvival(*database).strongKdf);
        QVERIFY(kdf->setMemory(64 * 1024));
        auto* weak = addEntry(database, "Ignore then restore", "password");

        const auto restoreConfig = qScopeGuard([] { config()->set(Config::BackupBeforeSave, false); });
        config()->set(Config::BackupBeforeSave, true);
        QVERIFY(Radar::vaultSurvival(*database).backupsOn);

        Radar::Widget page;
        page.resize(780, 650);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        auto* leftOut = page.findChild<QPushButton*>("qaflSafetyLeftOut");
        QVERIFY(leftOut && leftOut->isHidden());

        auto* view = page.findChild<QListView*>("qaflRadarItems");
        QVERIFY(view);
        auto index = view->model()->index(0, 0);
        QVERIFY(index.data(Qt::AccessibleDescriptionRole).toString().contains("Leave it out"));
        view->setCurrentIndex(index);
        QTest::keyClick(view, Qt::Key_Delete); // Delete leaves the focused item out.
        QTRY_VERIFY(weak->excludeFromReports());
        QTRY_COMPARE(page.report().count(Category::Weak), 0);
        QCOMPARE(page.report().count(Category::Ignored), 1);
        QVERIFY(leftOut->isVisible());
        QCOMPARE(leftOut->text(), QStringLiteral("Items left out (1)"));

        // They wait in a small window of their own, and one press takes an item back in.
        leftOut->click();
        auto* sheet = page.findChild<QDialog*>("qaflSafetyLeftOutSheet");
        QVERIFY(sheet && sheet->isVisible());
        auto* left = sheet->findChild<QListView*>("qaflSafetyLeftOutItems");
        QVERIFY(left);
        QCOMPARE(left->model()->rowCount(), 1);
        QVERIFY(left->model()->index(0, 0).data(Qt::AccessibleDescriptionRole).toString().contains("Check it again"));
        left->setCurrentIndex(left->model()->index(0, 0));
        QPointer<QDialog> open(sheet);
        QTest::keyClick(left, Qt::Key_Space);
        QTRY_VERIFY(!weak->excludeFromReports());
        QTRY_COMPARE(page.report().count(Category::Weak), 1);
        QTRY_VERIFY(!open || !open->isVisible()); // nothing is left in it
        QVERIFY(leftOut->isHidden());

        // The toast takes it back as well.
        view->setCurrentIndex(view->model()->index(0, 0));
        QTest::keyClick(view, Qt::Key_Delete);
        QTRY_VERIFY(weak->excludeFromReports());
        weak->setExcludeFromReports(false);
        QTRY_COMPARE(page.report().count(Category::Weak), 1);
        page.hide();
        QVERIFY(!page.isLoaded());
        QCOMPARE(page.report().attention, 0);
        QCOMPARE(view->model()->rowCount(), 0);
    }

    void optInAndSecretConfinement()
    {
        auto database = makeDatabase();
        const auto shared = strong("shared-sentinel");
        const auto oldPassword = strong("history-sentinel");
        const auto protectedTitle = QStringLiteral("protected-title-sentinel");
        const auto protectedUser = QStringLiteral("protected-user-sentinel");
        const auto seed = QStringLiteral("JBSWY3DPEHPK3PXP");
        const auto notes = QStringLiteral("notes-sentinel");
        const auto attribute = QStringLiteral("protected-attribute-sentinel");
        auto* first = addEntry(database, "Public", oldPassword, "https://github.com");
        first->beginUpdate();
        first->setPassword(shared);
        first->endUpdate();
        auto* second = addEntry(database, protectedTitle, shared, "https://github.com");
        second->attributes()->set(EntryAttributes::TitleKey, protectedTitle, true);
        second->attributes()->set(EntryAttributes::UserNameKey, protectedUser, true);
        second->attributes()->set("Protected Sentinel", attribute, true);
        second->setNotes(notes);
        second->setTotp(Totp::createSettings(seed));
        expiry(second, 2);
        addEntry(database, "Weak item", "password");
        addEntry(database, "Ignored", strong("ignored"))->setExcludeFromReports(true);
        QStringList secrets{shared,
                            oldPassword,
                            protectedTitle,
                            protectedUser,
                            seed,
                            second->totp(),
                            notes,
                            attribute,
                            QString::fromLatin1(sha1(shared)),
                            QString::fromLatin1(sha1(shared).mid(5)),
                            QString::fromLatin1(sha1(shared).left(5)),
                            QString::fromLatin1(sha1(oldPassword)),
                            QStringLiteral("Protected Sentinel")};
        const auto previousLogger = qInstallMessageHandler(captureMessage);
        const auto restoreLogger = qScopeGuard([&] {
            qInstallMessageHandler(previousLogger);
            const QMutexLocker lock(&logMutex);
            capturedMessages.clear();
        });

#ifdef KPXC_FEATURE_NETWORK
        FakeNetwork network;
        network.response = sha1(shared).mid(5) + ":2\r\n";
        const auto previous = g_netMgr;
        g_netMgr = &network;
        const auto restoreManager = qScopeGuard([&] { g_netMgr = previous; });
#endif

        Radar::Widget page;
        page.resize(780, 650);
        QSignalSpy started(&page, &Radar::Widget::breachCheckStarted);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        QCOMPARE(started.size(), 0);
        QCOMPARE(page.report().count(Category::Breached), 0);

#ifdef KPXC_FEATURE_NETWORK
        // The pin sleeps until someone reads what the check sends and presses its button.
        page.findChild<QAbstractButton*>("qaflSafetyPinLeaked")->click();
        auto* note = page.findChild<Qafl::Note*>("qaflSafetyLeakNote");
        auto* run = page.findChild<QPushButton*>("qaflSafetyLeakCheck");
        QVERIFY(note && note->isVisible() && run && run->isVisible());
        QVERIFY(note->detail().contains(QStringLiteral("first 5 characters")));
        QVERIFY(note->detail().contains(QStringLiteral("Have I Been Pwned")));
        QCOMPARE(network.urls.size(), 0);
        QCOMPARE(started.size(), 0);
        run->click();
        QCOMPARE(started.size(), 1);
        QTRY_COMPARE(page.report().count(Category::Breached), 2);
        QCOMPARE(network.urls.size(), 2); // Only one request for the shared password.
        for (const auto& url : network.urls) {
            QCOMPARE(url.host(), QStringLiteral("api.pwnedpasswords.com"));
            QVERIFY(url.query().isEmpty());
            QVERIFY(url.path() == "/range/" + QString::fromLatin1(sha1(shared).left(5))
                    || url.path() == "/range/5BAA6");
        }
        QCOMPARE(pinName(page, "Leaked"), QStringLiteral("Leaked, 2 items"));
        // Everywhere that counts sees the same, not only this page.
        QCOMPARE(Radar::Analysis::forDatabase(database.data())->shown()->count(Category::Breached), 2);
#else
        QVERIFY(!page.findChild<QAbstractButton*>("qaflSafetyPinLeaked"));
#endif
        for (std::size_t i = 0; i < Radar::CategoryCount; ++i) {
            const auto category = static_cast<Category>(i);
            if (category != Category::Ignored) {
                page.selectCategory(category);
            }
            auto texts = collectTexts(page);
            for (const auto& item : page.report().of(category)) {
                texts << item.reason;
            }
            for (const auto& text : texts) {
                for (const auto& secret : secrets) {
                    QVERIFY2(secret.isEmpty() || !text.contains(secret, Qt::CaseInsensitive),
                             "Radar text includes a secret fixture value");
                }
            }
        }

#ifdef KPXC_FEATURE_NETWORK
        // Leaving the page keeps the answer, a changed password drops out of it by itself.
        page.hide();
        for (std::size_t i = 0; i < Radar::CategoryCount; ++i) {
            QCOMPARE(page.report().count(static_cast<Category>(i)), 0);
        }
        page.show();
        QTRY_COMPARE(page.report().count(Category::Breached), 2);
        first->beginUpdate();
        first->setPassword(strong("not-leaked"));
        first->endUpdate();
        QTRY_COMPARE(page.report().count(Category::Breached), 1);
        QCOMPARE(network.urls.size(), 2);

        // A lock forgets it. Without the internet nothing is kept, and the message of the network is not shown.
        page.clear();
        page.load(database);
        QTRY_VERIFY(page.isLoaded());
        QCOMPARE(page.report().count(Category::Breached), 0);
        QCOMPARE(pinName(page, "Leaked"), QStringLiteral("Leaked, Not checked yet"));
        page.selectCategory(Category::Breached);
        network.offline = true;
        network.response = shared.toUtf8();
        run->click();
        QTRY_COMPARE(note->title(), QStringLiteral("The leak check could not finish"));
        QVERIFY(!note->detail().contains(shared));
        QCOMPARE(page.report().count(Category::Breached), 0);
        // Stopping one that runs leaves the pin asleep.
        network.offline = false;
        run->click();
        QCOMPARE(note->otherButton()->text(), QStringLiteral("Stop"));
        QCOMPARE(pinName(page, "Leaked"), QStringLiteral("Leaked, Checking…"));
        note->otherButton()->click();
        QTest::qWait(50);
        QCOMPARE(pinName(page, "Leaked"), QStringLiteral("Leaked, Not checked yet"));
#endif
        QStringList messages;
        {
            const QMutexLocker lock(&logMutex);
            messages = capturedMessages;
        }
        for (const auto& message : messages) {
            for (const auto& secret : secrets) {
                QVERIFY2(secret.isEmpty() || !message.contains(secret, Qt::CaseInsensitive),
                         "Radar log includes a secret fixture value");
            }
        }
    }

    void classicReportsUnchanged()
    {
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        const auto restore = qScopeGuard([] {
            config()->set(Config::GUI_ApplicationTheme, "light");
            kpxcApp->applyTheme();
        });
        ReportsDialog reports;
        reports.load(makeDatabase());
        auto* stack = reports.findChild<QStackedWidget*>("stackedWidget");
        QVERIFY(stack);
        QCOMPARE(stack->currentIndex(), 0);
        QVERIFY(!reports.findChild<Radar::Widget*>());
        QVERIFY(reports.findChild<ReportsWidgetHibp*>());
    }

    void shellRoutesAndLock()
    {
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1000, 700);
        m_window->show();
        QApplication::setActiveWindow(m_window.get());
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        auto* action = m_window->findChild<QAction*>("actionWatchtower");
        QVERIFY(tabs && action && !action->isEnabled());

        const auto database = makeDatabase();
        auto composite = QSharedPointer<CompositeKey>::create();
        composite->addKey(QSharedPointer<PasswordKey>::create("test"));
        database->setKey(composite, false, false, false);
        auto* weak = addEntry(database, "Rotate from Radar", "password");
        const auto originalPassword = weak->password();
        const auto path = QStringLiteral(KEEPASSX_TEST_DATA_DIR "/NewDatabase.kdbx");
        QVERIFY(QFile::exists(path));
        database->setFilePath(path);
        database->markAsClean();
        auto* vault = new DatabaseWidget(database, tabs);
        tabs->addDatabaseTab(vault);
        QTRY_VERIFY(action->isEnabled());

        auto* stack = vault->findChild<QStackedWidget*>("qaflContentStack");
        auto* sidebar = vault->findChild<QAbstractButton*>("qaflSafetyCheck");
        auto* home = vault->findChild<QAbstractButton*>("qaflAllItems");
        QVERIFY(stack && sidebar && home);
        QCOMPARE(stack->count(), 2); // the vault and Safety; Codes is made when it is first opened
        auto* page = stack->findChild<Radar::Widget*>();
        QVERIFY(page && page->parentWidget() == stack);
        const auto inShell = [&] {
            return stack->currentWidget() == page && sidebar->isVisible() && page->isVisible()
                   && vault->currentMode() == DatabaseWidget::Mode::ViewMode && page->isLoaded();
        };
        action->trigger();
        QTRY_VERIFY(inShell());
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(page->report().count(Category::Weak), 1);

        auto* settings = m_window->findChild<ApplicationSettingsWidget*>("settingsWidget");
        QVERIFY(settings);
        const auto fromMenu = [page](const char* name) {
            page->findChild<QPushButton*>("qaflSafetyMore")->click();
            auto* menu = page->findChild<QMenu*>("qaflSafetyMenu");
            auto* step = menu ? menu->findChild<QAction*>(QLatin1String(name)) : nullptr;
            if (step) {
                step->trigger();
                menu->close();
            }
            return step != nullptr;
        };
        QVERIFY(fromMenu("qaflSafetyBackups"));
        auto* backup = settings->findChild<QComboBox*>("qaflBacksUpPick");
        QVERIFY(backup);
        QTRY_VERIFY(settings->isVisible() && backup->isVisible() && backup->hasFocus());
        m_window->findChild<QAction*>("actionSettings")->setChecked(false);
        QTRY_VERIFY(inShell());

        home->click();
        QVERIFY(!page->isLoaded() && !page->isVisible());
        // Today tells of the weak password first, and leads back here.
        auto* advice = vault->findChild<Qafl::Note*>("qaflHomeAdvice");
        QVERIFY(advice);
        QTRY_VERIFY(advice->isVisible() && advice->title().contains(QStringLiteral("easy to guess")));
        advice->mainButton()->click();
        QTRY_VERIFY(inShell());

        home->click();
        sidebar->click();
        QTRY_VERIFY(inShell());
        QVERIFY(fromMenu("qaflSafetyReports"));
        QCOMPARE(vault->currentMode(), DatabaseWidget::Mode::ReportsMode);
        auto* reportsPage = vault->findChild<ReportsDialog*>("reportsDialog");
        QVERIFY(reportsPage && reportsPage->isVisible());
        QVERIFY(!reportsPage->findChild<Radar::Widget*>());
        QVERIFY(!page->isLoaded());

        action->trigger();
        QTRY_VERIFY(inShell());
        auto* safetyItems = page->findChild<QListView*>("qaflRadarItems");
        QVERIFY(safetyItems);
        safetyItems->setCurrentIndex(safetyItems->model()->index(0, 0));
        QTest::keyClick(safetyItems, Qt::Key_Return);
        auto* back = vault->findChild<QPushButton*>("qaflSafetyReturn");
        QTRY_VERIFY(back && back->isVisible());
        QCOMPARE(vault->currentSelectedEntry(), weak);
        back->click();
        QTRY_VERIFY(inShell());
        QCOMPARE(page->currentCategory(), Category::Weak);
        QCOMPARE(safetyItems->currentIndex().row(), 0);

        // "Show items" filters the main item list to this category, with the way back.
        auto* showItems = page->findChild<QPushButton*>("qaflRadarShowItems");
        QVERIFY(showItems && showItems->isVisible());
        showItems->click();
        QTRY_VERIFY(back->isVisible());
        QCOMPARE(vault->getCurrentSearch(), Radar::listQuery(Category::Weak));
        QVERIFY(vault->entryView()->indexFromEntry(weak).isValid());
        QCOMPARE(Qafl::Shell::sidebarSearchTitle(vault->getCurrentSearch()), QStringLiteral("Weak passwords"));
        back->click();
        QTRY_VERIFY(inShell());
        safetyItems->setFocus();
        safetyItems->setCurrentIndex(safetyItems->model()->index(0, 0));
        QTest::keyClick(safetyItems, Qt::Key_Return);
        // Enter opens the item without rotating it.
        QTRY_VERIFY(back && back->isVisible());
        QCOMPARE(vault->currentSelectedEntry(), weak);
        QVERIFY(!vault->isEntryEditActive());
        back->click();
        QTRY_VERIFY(inShell());
        // The button changes the password on top of the page. The new one waits in the vault from the moment the
        // site opens, and the item keeps its old one until the person says that it worked.
        QTest::keyClick(safetyItems, Qt::Key_Space);
        QTRY_VERIFY(vault->findChild<QDialog*>("qaflChange"));
        QPointer<QDialog> change = vault->findChild<QDialog*>("qaflChange");
        QVERIFY(change->isVisible() && inShell() && !vault->isEntryEditActive());
        QVERIFY(Qafl::Change::waitingPassword(weak).isEmpty());
        auto* main = change->findChild<QPushButton*>("qaflChangeMain");
        main->click();
        const auto waiting = Qafl::Change::waitingPassword(weak);
        QCOMPARE(waiting.size(), 20);
        QCOMPARE(weak->password(), originalPassword);
        QCOMPARE(QApplication::clipboard()->text(), originalPassword);
        change->findChild<QPushButton*>("qaflChangeCopy")->click();
        QCOMPARE(QApplication::clipboard()->text(), waiting);
        main->click();
        QTRY_VERIFY(!change || !change->isVisible());
        QCOMPARE(weak->password(), waiting);
        QVERIFY(Qafl::Change::waitingPassword(weak).isEmpty());
        QVERIFY(!weak->historyItems().isEmpty());
        QCOMPARE(weak->historyItems().last()->password(), originalPassword);
        QTRY_COMPARE(page->report().count(Category::Weak), 0);
        clipboard()->clearCopiedText();

        // A cancelled inline draft keeps the editor and its changes when the Radar action is invoked.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(Qafl::Shell::reveal(vault, weak));
        vault->switchToEntryEdit();
        auto* field = vault->findChild<QLineEdit*>("qaflEditPassword");
        QVERIFY(field && field->isVisible());
        field->setText(strong("unsaved"));
        bool prompted = false;
        QTimer cancelDraftPrompt;
        cancelDraftPrompt.setSingleShot(true);
        connect(&cancelDraftPrompt, &QTimer::timeout, vault, [&] {
            if (auto* prompt = vault->findChild<QDialog*>("qaflEditUnsavedSheet")) {
                prompted = true;
                if (auto* cancel = prompt->findChild<QPushButton*>("qaflEditUnsavedCancel")) {
                    cancel->click();
                }
            }
        });
        cancelDraftPrompt.start(0);
        action->trigger();
        cancelDraftPrompt.stop();
        QVERIFY(prompted && vault->isEntryEditActive() && !page->isVisible());
        // Cancel asks too, because the draft has a change in it.
        QTimer::singleShot(0, vault, [vault] {
            auto* prompt = vault->findChild<QDialog*>("qaflEditUnsavedSheet");
            QVERIFY(prompt);
            prompt->findChild<QPushButton*>("qaflEditUnsavedDiscard")->click();
        });
        vault->findChild<QPushButton*>("qaflEditCancel")->click();
        QVERIFY(!vault->isEntryEditActive());
        QCoreApplication::processEvents();
        m_window->activateWindow();
        QCoreApplication::processEvents();

        auto* search = m_window->findChild<QLineEdit*>("searchEdit");
        QVERIFY(search);
        auto* focused = QApplication::focusWidget();
        QTest::keyClick(focused ? focused : m_window.get(), Qt::Key_K, Qt::ControlModifier);
        auto* palette = m_window->findChild<Qafl::QaflCommandPalette*>();
        QTRY_VERIFY(palette && palette->isVisible());
        search->setText("safety check");
        auto* results = palette->findChild<QListView*>("qaflCommandResults");
        QTRY_COMPARE(results->currentIndex().data().toString(), QStringLiteral("Check my passwords"));
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(inShell());
        QVERIFY(!palette->isVisible());

        auto* pins = page->findChild<QWidget*>("qaflSafetyPins");
        for (const auto& size : {QSize(1000, 700), QSize(1028, 749), QSize(790, 650)}) {
            m_window->resize(size);
            QCoreApplication::processEvents();
            QVERIFY(sidebar->isVisible());
            QVERIFY(page->minimumSizeHint().width() <= page->width());
            QCOMPARE(pins->width(), page->width());
        }
        const auto shotDirectory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!shotDirectory.isEmpty()) {
            QDir directory(shotDirectory);
            QVERIFY(directory.exists() || QDir().mkpath(directory.absolutePath()));
            QVERIFY(m_window->grab().save(directory.filePath("security-radar-light.png")));
        }

        database->markAsClean();
        QVERIFY(vault->lock());
        QTRY_VERIFY(!action->isEnabled());
        QVERIFY(!page->isVisible() && !page->isLoaded());
        QCOMPARE(page->report().attention, 0);
        QVERIFY(tabs->closeDatabaseTab(tabs->indexOf(vault)));
        QTRY_VERIFY(!action->isEnabled());
    }

    void testRecoveryCodesAndUpgrades()
    {
        const QString raw = QStringLiteral("[x] 1111-2222\n3333-4444\n[X] 5555-6666\n[ ] 7777-8888");
        const auto parsed = Radar::parseRecoveryCodes(raw);
        QCOMPARE(parsed.size(), 4);
        QVERIFY(parsed[0].used && parsed[0].code == QStringLiteral("1111-2222"));
        QVERIFY(!parsed[1].used && parsed[1].code == QStringLiteral("3333-4444"));
        QVERIFY(parsed[2].used && parsed[2].code == QStringLiteral("5555-6666"));
        QVERIFY(!parsed[3].used && parsed[3].code == QStringLiteral("7777-8888"));

        auto database = makeDatabase();
        auto* entry =
            addEntry(database, QStringLiteral("Cloud"), strong("cloud"), QStringLiteral("https://cloud.example"));
        entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        entry->attributes()->set(
            QLatin1String(Radar::RecoveryCodesAttribute), Radar::serializeRecoveryCodes(parsed), true);

        int remaining = 0;
        int total = 0;
        Radar::recoveryCodeStats(entry, remaining, total);
        QCOMPARE(remaining, 2);
        QCOMPARE(total, 4);

        const auto report = Radar::analyze(database, QDateTime::currentDateTimeUtc());
        const auto upgrades = report.of(Category::Upgrades);
        QCOMPARE(upgrades.size(), 1);
        QVERIFY(upgrades.first().entry == entry);
        QVERIFY(!upgrades.first().reason.contains(QStringLiteral("3333-4444")));
        QVERIFY(!upgrades.first().reason.contains(QStringLiteral("7777-8888")));

        // Shared SSO domain family suppresses false-positive Reused warnings.
        auto ssoDb = makeDatabase();
        const QString ssoPass = strong(QStringLiteral("google-sso"));
        addEntry(ssoDb, QStringLiteral("Google"), ssoPass, QStringLiteral("https://accounts.google.com"));
        addEntry(ssoDb, QStringLiteral("YouTube"), ssoPass, QStringLiteral("https://www.youtube.com"));
        const auto ssoReport = Radar::analyze(ssoDb, QDateTime::currentDateTimeUtc());
        QVERIFY(ssoReport.of(Category::Reused).isEmpty());

        addEntry(ssoDb, QStringLiteral("GitHub"), ssoPass, QStringLiteral("https://github.com"));
        const auto mixedReport = Radar::analyze(ssoDb, QDateTime::currentDateTimeUtc());
        QCOMPARE(mixedReport.of(Category::Reused).size(), 3);
    }

    void firstOpenPinIsChosen()
    {
        auto database = makeDatabase();
        addEntry(database, "Weak one", "password");
        addEntry(database, "Strong one", strong("alpha"));
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());

        QCOMPARE(page.currentCategory(), Category::Weak);
        QCOMPARE(headingOf(page), QStringLiteral("1 place to close"));
        QVERIFY(page.findChild<QAbstractButton*>("qaflSafetyPinWeak")->isChecked());
        QCOMPARE(page.findChild<QLabel*>("qaflSafetyTitle")->text(), QStringLiteral("Passwords that are easy to guess"));

        // A pin that is home says so, and the page leads on to the one that is still up.
        page.findChild<QAbstractButton*>("qaflSafetyPinReused")->click();
        QCOMPARE(page.findChild<QLabel*>("qaflSafetyExplain")->text(),
                 QStringLiteral("Every item has a password of its own."));
        QVERIFY(!page.findChild<QListView*>("qaflRadarItems")->isVisible());
        auto* next = page.findChild<QPushButton*>("qaflSafetyNext");
        QVERIFY(next->isVisible());
        next->click();
        QCOMPARE(page.currentCategory(), Category::Weak);
        QVERIFY(next->isHidden());

        // The next time the page opens it starts with what is left, not with a pin that is home.
        page.selectCategory(Category::Reused);
        page.hide();
        page.show();
        QTRY_VERIFY(page.isLoaded());
        QCOMPARE(page.currentCategory(), Category::Weak);

        // The arrows go from pin to pin, and the Tab key stops at the chosen one only.
        auto* weak = page.findChild<QAbstractButton*>("qaflSafetyPinWeak");
        weak->setFocus();
        QTest::keyClick(weak, Qt::Key_Left);
        QCOMPARE(page.currentCategory(), Category::Reused);
        auto* reused = page.findChild<QAbstractButton*>("qaflSafetyPinReused");
        QCOMPARE(page.focusWidget(), reused);
        QVERIFY((reused->focusPolicy() & Qt::TabFocus) && !(weak->focusPolicy() & Qt::TabFocus));
    }

    void rowActionsRevealOnFocusEnterDelete()
    {
        auto database = makeDatabase();
        auto* weak = addEntry(database, "Row action item", "password");
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());

        auto* view = page.findChild<QListView*>("qaflRadarItems");
        QVERIFY(view && view->isVisible());
        view->setCurrentIndex(view->model()->index(0, 0));
        const QRect rowRect = view->visualRect(view->model()->index(0, 0));
        QCOMPARE(rowRect.height(), 62); // the row and the gap under it

        page.findChild<QPushButton*>("qaflSafetyMore")->setFocus();
        view->viewport()->repaint();
        QCoreApplication::processEvents();
        const QImage hidden = view->viewport()->grab().toImage().copy(rowRect);

        view->setFocus(Qt::TabFocusReason);
        QTest::keyClick(view, Qt::Key_Down);
        QCoreApplication::processEvents();
        const QImage focused = view->viewport()->grab().toImage().copy(rowRect);
        QVERIFY2(countDifferingPixels(hidden, focused) > 50,
                 "The focused row looks like the others");

        QSignalSpy activated(&page, &Radar::Widget::entryActivated);
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_COMPARE(activated.count(), 1);
        QCOMPARE(activated.at(0).at(0).value<Entry*>(), weak);
        QCOMPARE(activated.at(0).at(1).toBool(), false);

        QTest::keyClick(view, Qt::Key_Delete);
        QTRY_VERIFY(weak->excludeFromReports());
    }

    // The ring follows the keys: not after a click, and not when the page only puts the focus into the list.
    void ringFollowsTheKeys()
    {
        QListWidget view;
        view.addItems({QStringLiteral("one"), QStringLiteral("two")});
        Qafl::Painter::followKeys(&view);
        view.show();
        QStyleOptionViewItem option;
        option.widget = &view;
        option.state = QStyle::State_Enabled | QStyle::State_HasFocus;
        const auto focus = [&view](Qt::FocusReason reason) {
            QFocusEvent out(QEvent::FocusOut, reason);
            QFocusEvent in(QEvent::FocusIn, reason);
            QApplication::sendEvent(&view, &out);
            QApplication::sendEvent(&view, &in);
        };
        focus(Qt::OtherFocusReason);
        QVERIFY(!Qafl::Painter::shouldDrawRowRing(option));
        focus(Qt::TabFocusReason);
        QVERIFY(Qafl::Painter::shouldDrawRowRing(option));
        focus(Qt::PopupFocusReason);
        QVERIFY(Qafl::Painter::shouldDrawRowRing(option));
        QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, QPoint(5, 5));
        QVERIFY(!Qafl::Painter::shouldDrawRowRing(option));
        QTest::keyClick(&view, Qt::Key_Down);
        QVERIFY(Qafl::Painter::shouldDrawRowRing(option));
        option.state &= ~QStyle::State_HasFocus;
        QVERIFY(!Qafl::Painter::shouldDrawRowRing(option));
    }

    // Beside long buttons the words of a note keep room of their own; in a wide window they share one line.
    void noteStacksWhenItsWordsRunOut()
    {
        QWidget host;
        auto* column = new QVBoxLayout(&host);
        column->setContentsMargins(0, 0, 0, 0);
        auto* note = new Qafl::Note(&host);
        column->addWidget(note);
        column->addStretch(1);
        note->set(Qafl::Note::Kind::Warning,
                  QStringLiteral("dialog-password"),
                  QStringLiteral("Did the new password for The Long Name of a Bank work?"),
                  QStringLiteral("Qafl kept it for you. Confirm it, or go back to the old one."));
        note->setMainButton(QStringLiteral("It worked, save it"));
        note->setOtherButton(QStringLiteral("It didn't, drop it"));
        host.show();
        const auto stacked = [&](int width) {
            host.resize(width, 400);
            QCoreApplication::processEvents();
            const auto* words = note->findChild<QLabel*>("qaflNoteTitle");
            return note->mainButton()->mapTo(note, QPoint()).y() >= words->mapTo(note, QPoint()).y() + words->height();
        };
        QVERIFY(!stacked(760));
        QVERIFY(stacked(420));
        QVERIFY(!stacked(760));
        QVERIFY(stacked(420));
        for (const auto* button : {note->mainButton(), note->otherButton()}) {
            QVERIFY(note->rect().contains(QRect(button->mapTo(note, QPoint()), button->size())));
        }
    }

    void rowActionsRevealOnHover()
    {
        auto database = makeDatabase();
        addEntry(database, "Hover action item", "password");
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());

        auto* view = page.findChild<QListView*>("qaflRadarItems");
        QVERIFY(view && view->isVisible());
        view->setCurrentIndex(view->model()->index(0, 0));
        const QRect rowRect = view->visualRect(view->model()->index(0, 0));

        page.findChild<QPushButton*>("qaflSafetyMore")->setFocus();
        view->viewport()->repaint();
        QCoreApplication::processEvents();
        const QImage hidden = view->viewport()->grab().toImage().copy(rowRect);

        QMouseEvent hover(QEvent::MouseMove, QPointF(rowRect.center()), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(view->viewport(), &hover);
        QCoreApplication::processEvents();
        const QImage hovered = view->viewport()->grab().toImage().copy(rowRect);
        QVERIFY2(countDifferingPixels(hidden, hovered) > 50, "The hovered row looks like the others");

        // A press on the words opens the item, one on its button changes the password.
        auto* list = page.findChild<Radar::IssueList*>("qaflRadarItems");
        QSignalSpy activated(&page, &Radar::Widget::entryActivated);
        const auto index = view->model()->index(0, 0);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, rowRect.center());
        QTRY_COMPARE(activated.size(), 1);
        QCOMPARE(activated.at(0).at(1).toBool(), false);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, list->buttonRect(index).center());
        QTRY_COMPARE(activated.size(), 2);
        QCOMPARE(activated.at(1).at(1).toBool(), true);
        // A press that is let go somewhere else does nothing.
        QTest::mousePress(view->viewport(), Qt::LeftButton, {}, list->buttonRect(index).center());
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, rowRect.topLeft() + QPoint(60, 10));
        QTest::qWait(20);
        QCOMPARE(activated.size(), 2);
    }

    void everyRowPaintsItsOwnTile()
    {
        auto database = makeDatabase();
        addEntry(database, "First weak item", "password");
        addEntry(database, "Second weak item", "password");
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());

        auto* view = page.findChild<QListView*>("qaflRadarItems");
        QVERIFY(view && view->isVisible());
        QVERIFY(view->model()->rowCount() >= 2);
        page.findChild<QPushButton*>("qaflSafetyMore")->setFocus();
        view->viewport()->repaint();
        QCoreApplication::processEvents();

        // The tile of a row below the first is drawn inside that row, not over the first one.
        const QImage frame = view->viewport()->grab().toImage();
        const qreal ratio = frame.devicePixelRatio();
        const QRect second = view->visualRect(view->model()->index(1, 0));
        QVERIFY(second.top() > 0);
        const int tileSide = Qafl::Metrics::s(36);
        const int tileLeft = second.left() + Qafl::Metrics::s(14);
        const QRect tile(tileLeft, second.top() + (second.height() - tileSide) / 2, tileSide, tileSide);
        const QColor background = frame.pixelColor(QPoint(second.left() + 2, second.center().y()) * ratio);
        int inked = 0;
        for (int y = tile.top(); y <= tile.bottom(); ++y) {
            for (int x = tile.left(); x <= tile.right(); ++x) {
                const QColor pixel = frame.pixelColor(QPoint(x, y) * ratio);
                if (qAbs(pixel.red() - background.red()) + qAbs(pixel.green() - background.green())
                        + qAbs(pixel.blue() - background.blue())
                    > 30) {
                    ++inked;
                }
            }
        }
        QVERIFY2(inked > tileSide * tileSide / 4, "The second row's tile is not painted in its own row");
    }

    void theBoltGoesOverEveryPin()
    {
        auto database = makeDatabase();
        addEntry(database, "Strong unique", strong("only"));
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());

        QCOMPARE(headingOf(page), QStringLiteral("Closed tight"));
        auto* clean = page.findChild<QWidget*>("qaflSafetyClean");
        QVERIFY(clean && clean->isVisible());
        QVERIFY(!page.findChild<QWidget*>("qaflRadarItems")->isVisible());
        auto* pins = page.findChild<Radar::Pins*>("qaflSafetyPins");
        QVERIFY(pins && pins->isClosed());
        QCOMPARE(pins->bolt(), 1.0); // it was closed before the page opened, so nothing moves
        QCOMPARE(pins->chosen(), -1);

        // Something new stands open: the bolt leaves and one pin rises. Once it is gone, all of it goes home.
        Qafl::Motion::setEnabledOverride(true);
        const auto restoreMotion = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
        auto* weak = addEntry(database, "Weak again", "password");
        QTRY_VERIFY(!pins->isClosed());
        QTRY_VERIFY(pins->isMoving());
        QTRY_VERIFY(!pins->isMoving());
        QCOMPARE(pins->bolt(), 0.0);
        QCOMPARE(headingOf(page), QStringLiteral("1 place to close"));
        const int raised = 2; // Leaked, Reused, Weak
        const qreal high = pins->raised(raised);
        QVERIFY(high > 0.0);
        weak->setPassword(strong("fixed"));
        QTRY_VERIFY(pins->isClosed() && pins->isMoving());
        qreal last = high;
        while (pins->isMoving()) {
            QTest::qWait(5);
            QVERIFY(pins->raised(raised) <= high && pins->bolt() >= 0.0 && pins->bolt() <= 1.0);
            // The bolt waits until the pin is down.
            QVERIFY(pins->bolt() == 0.0 || pins->raised(raised) == 0.0);
            last = pins->raised(raised);
        }
        QCOMPARE(last, 0.0);
        QCOMPARE(pins->bolt(), 1.0);
        QVERIFY(clean->isVisible());
    }

    // The page once said "343 items need attention" while the sidebar and Home said 294 (round 2 audit). Its heading
    // is the badge's number; advice has a number on its own pin and is not counted as something open.
    void summaryMatchesBadgeNumber()
    {
        auto database = makeDatabase();
        addEntry(database, "Weak one", "password");
        auto* old = addEntry(database, "Old one", strong("old-summary"));
        auto time = old->timeInfo();
        time.setCreationTime(QDateTime::currentDateTime().addDays(-400));
        old->setTimeInfo(time);
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        QCOMPARE(page.report().uniqueAttention, 1);
        QCOMPARE(headingOf(page), QStringLiteral("1 place to close"));
        QCOMPARE(pinName(page, "Old"), QStringLiteral("Old, 1 item"));
        page.report().of(Category::Weak).first().entry->setPassword(strong("no-longer-weak"));
        QTRY_COMPARE(headingOf(page), QStringLiteral("Nothing urgent"));
        QCOMPARE(page.currentCategory(), Category::Old);
    }

    // An empty vault showed a green tick and "Everything looks good" (round 2 audit).
    void emptyVaultHasNothingToCheck()
    {
        auto database = makeDatabase();
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        QCOMPARE(headingOf(page), QStringLiteral("Nothing to check yet"));
        QVERIFY(page.findChild<QWidget*>("qaflSafetyClean")->isVisible());
        QVERIFY(!page.findChild<Radar::Pins*>("qaflSafetyPins")->isClosed());
    }

    // Logins saved with http:// on a public website are listed under the suggestions, with the
    // reason. Local addresses, typed IPs and one-word intranet names are left alone (round 2, D3).
    void plainHttpWebsitesSuggested()
    {
        QVERIFY(Radar::usesPlainHttp(QStringLiteral("http://shop.example.net/login")));
        QVERIFY(Radar::usesPlainHttp(QStringLiteral("HTTP://Example.org")));
        QVERIFY(!Radar::usesPlainHttp(QStringLiteral("https://shop.example.net")));
        QVERIFY(!Radar::usesPlainHttp(QStringLiteral("http://192.168.1.1")));
        QVERIFY(!Radar::usesPlainHttp(QStringLiteral("http://router")));
        QVERIFY(!Radar::usesPlainHttp(QStringLiteral("http://localhost:8080")));
        QVERIFY(!Radar::usesPlainHttp(QStringLiteral("http://nas.local")));
        QVERIFY(!Radar::usesPlainHttp(QStringLiteral("cmd://notepad.exe")));
        QCOMPARE(Radar::httpsVersion(QStringLiteral("http://shop.example.net/a?b=1")),
                 QStringLiteral("https://shop.example.net/a?b=1"));
        QVERIFY(Radar::httpsVersion(QStringLiteral("http://192.168.1.1")).isEmpty());

        auto database = makeDatabase();
        auto* plain = addEntry(database, "Plain shop", strong("plain-http"), QStringLiteral("http://shop.example.net"));
        addEntry(database, "Router", strong("router-http"), QStringLiteral("http://192.168.1.1"));
        addEntry(database, "Secure shop", strong("secure-https"), QStringLiteral("https://secure.example.net"));
        database->markAsClean();
        const auto report = Radar::analyze(database);
        QStringList reasons;
        for (const auto& item : report.of(Category::Upgrades)) {
            if (!item.reason.isEmpty()) {
                QCOMPARE(item.entry.data(), plain);
                reasons << item.reason;
            }
        }
        QCOMPARE(reasons, QStringList{QStringLiteral("Website uses http, not https")});

        // The row's button puts it right in one press.
        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        QCOMPARE(page.currentCategory(), Category::Upgrades);
        auto* items = page.findChild<QListView*>("qaflRadarItems");
        items->setCurrentIndex(items->model()->index(0, 0));
        QTest::keyClick(items, Qt::Key_Space);
        QTRY_COMPARE(plain->url(), QStringLiteral("https://shop.example.net"));
        QTRY_COMPARE(page.report().count(Category::Upgrades), 0);
    }

    // The pins and the list stay usable down to the smallest window, also at 200% on a small screen.
    void shortWindowKeepsRowsOnScreen()
    {
        auto database = makeDatabase();
        for (int i = 0; i < 8; ++i) {
            addEntry(database, QStringLiteral("Weak %1").arg(i), "password");
        }
        database->markAsClean();

        Radar::Widget page;
        page.resize(520, 420);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        QCoreApplication::processEvents();
        auto* list = page.findChild<Radar::IssueList*>("qaflRadarItems");
        QVERIFY(list->isVisible());
        QVERIFY2(list->viewport()->height() >= 2 * 62, qPrintable(QString::number(list->viewport()->height())));
        const auto index = list->model()->index(0, 0);
        QVERIFY(list->viewport()->rect().contains(list->buttonRect(index)));
        page.resize(1100, 900);
        QTRY_VERIFY(page.findChild<QWidget*>("qaflSafetyPins")->height() > 150);
    }

    // The new password outlives the window, the lock and a restart, because the site may already have it. An end
    // date moves on by as long as it was set for, and nothing of it is left behind in the earlier versions.
    void newPasswordWaitsInTheVault()
    {
        using namespace Qafl;
        auto database = makeDatabase();
        auto* entry = addEntry(database, "Lab", "password", "https://lab.example");
        auto time = entry->timeInfo();
        time.setCreationTime(QDateTime::currentDateTimeUtc().addDays(-85));
        time.setLastModificationTime(QDateTime::currentDateTimeUtc().addDays(-85));
        time.setExpires(true);
        time.setExpiryTime(QDateTime::currentDateTimeUtc().addDays(5));
        entry->setTimeInfo(time);
        QVERIFY(Change::canChange(entry));
        QVERIFY(!Change::waitingIn(database.data()));
        const auto key = QString::fromLatin1(Change::NewPasswordAttribute);
        entry->attributes()->set(key, strong("waiting"), true);
        QCOMPARE(Change::waitingIn(database.data()), entry);
        QVERIFY(!Layout::visibleCustomAttributes(entry->attributes()).contains(key));

        // Safety asks about it before anything else.
        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());
        auto* note = page.findChild<Qafl::Note*>("qaflSafetyChanging");
        QVERIFY(note && note->isVisible());
        QVERIFY(note->title().contains(QStringLiteral("Lab")));

        // Another edit in between keeps a version that holds the waiting password too.
        entry->beginUpdate();
        entry->setNotes("note");
        entry->endUpdate();
        QVERIFY(entry->historyItems().last()->attributes()->contains(key));
        const auto next = Change::renewedExpiry(entry, QDateTime::currentDateTimeUtc());
        QCOMPARE(QDateTime::currentDateTimeUtc().daysTo(next), 90);
        note->mainButton()->click();
        QCOMPARE(entry->password(), strong("waiting"));
        QVERIFY(!entry->attributes()->contains(key));
        for (const auto* old : entry->historyItems()) {
            QVERIFY(!old->attributes()->contains(key));
        }
        QCOMPARE(entry->historyItems().last()->password(), QStringLiteral("password"));
        QCOMPARE(QDateTime::currentDateTimeUtc().daysTo(entry->timeInfo().expiryTime()), 90);
        QTRY_VERIFY(note->isHidden());

        // Dropped, it leaves the old password alone.
        entry->attributes()->set(key, strong("refused"), true);
        QTRY_VERIFY(note->isVisible());
        note->otherButton()->click();
        QCOMPARE(entry->password(), strong("waiting"));
        QVERIFY(!entry->attributes()->contains(key));
        QTRY_VERIFY(note->isHidden());
        // A date that is far away stays where it is, and an item without one gets none.
        QVERIFY(!Change::renewedExpiry(entry, QDateTime::currentDateTimeUtc()).isValid());
    }

    void recheckRerunsAnalysis()
    {
        auto database = makeDatabase();
        addEntry(database, "Weak recheck", "password");
        database->markAsClean();

        Radar::Widget page;
        page.resize(900, 700);
        page.load(database);
        page.show();
        QTRY_VERIFY(page.isLoaded());

        // What was found stays on screen while the vault is checked again.
        QSignalSpy checked(Radar::Analysis::forDatabase(database.data()), &Radar::Analysis::reportChanged);
        const auto serial = page.report().serial;
        page.findChild<QPushButton*>("qaflSafetyMore")->click();
        auto* menu = page.findChild<QMenu*>("qaflSafetyMenu");
        QVERIFY(menu);
        menu->findChild<QAction*>("qaflSafetyRecheck")->trigger();
        menu->close();
        QCOMPARE(headingOf(page), QStringLiteral("1 place to close"));
        QTRY_VERIFY(checked.size() > 0 && page.report().serial != serial);
        QCOMPARE(headingOf(page), QStringLiteral("1 place to close"));
        QCOMPARE(page.report().count(Category::Weak), 1);
    }

    void cleanupTestCase()
    {
        // MainWindow actions live in the process-wide collection.
        m_window.release();
    }

private:
    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflWatchtower test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflWatchtower.moc"
