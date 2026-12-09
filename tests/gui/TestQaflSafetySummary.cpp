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
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/PasswordHealth.h"
#include "core/Totp.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflPerfBudget.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/safety/QaflWatchtower.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QLabel>
#include <QPixmapCache>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTest>
#include <QTextEdit>
#include <QTranslator>

#include <algorithm>
#include <memory>

namespace
{
    namespace S = Qafl::SafetySummary;
    namespace W = Qafl::Watchtower;
    using Quality = PasswordHealth::Quality;
    using Tone = S::Tone;

    const QDateTime Now = QDateTime::currentDateTime();

    QString strong(const QString& tag)
    {
        return tag + QStringLiteral("-Zq7!vR2#mK9$tL4@xW8&nP5^");
    }

    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        QPixmapCache::clear();
    }

    bool takeShot(QWidget* widget, const QString& name)
    {
        QCoreApplication::processEvents();
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        return (directory.exists() || QDir().mkpath(directory.absolutePath()))
               && widget->grab().toImage().save(directory.filePath(name));
    }

    QSharedPointer<Database> makeDatabase()
    {
        auto database = QSharedPointer<Database>::create();
        database->rootGroup()->setName("Passwords");
        database->metadata()->setRecycleBinEnabled(true);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("safety-test"));
        database->setKey(key, false, false, false);
        database->setEmitModified(true); // as in an opened vault
        return database;
    }

    Group* addGroup(Group* parent, const QString& name)
    {
        auto group = new Group;
        group->setName(name);
        group->setParent(parent);
        return group;
    }

    Entry* addEntry(Group* group,
                    const QString& title,
                    const QString& password,
                    const QString& url = {},
                    const QString& username = QStringLiteral("sam@example.com"))
    {
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setGroup(group);
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setPassword(password);
        entry->setUrl(url);
        return entry;
    }

    void setTimes(Entry* entry, const QDateTime& created, const QDateTime& modified)
    {
        auto time = entry->timeInfo();
        time.setCreationTime(created);
        time.setLastModificationTime(modified);
        entry->setTimeInfo(time);
    }

    void setExpiry(Entry* entry, const QDateTime& expires)
    {
        auto time = entry->timeInfo();
        time.setExpires(true);
        time.setExpiryTime(expires);
        entry->setTimeInfo(time);
    }

    void changePassword(Entry* entry, const QString& password)
    {
        entry->beginUpdate();
        entry->setPassword(password);
        entry->endUpdate();
    }

    void setHistoryTime(Entry* entry, const QDateTime& modified)
    {
        auto item = entry->historyItems().last();
        auto time = item->timeInfo();
        time.setCreationTime(modified);
        time.setLastModificationTime(modified);
        item->setTimeInfo(time);
    }

    // A password of the wanted quality (and optional score band), found in a list of typical candidates.
    QString passwordOfQuality(Quality quality, int minScore = 0, int maxScore = 1000)
    {
        static const QStringList candidates = {
            "password",       "qwerty123",     "letmein1",          "abc12345",         "Summer2024",
            "Tr0ub4dor&3",    "hunter2hunter2", "Blue-Horse-42",     "correcthorsebattery", "P@ssw0rd!2024",
            "Spring-Rain-77", "kT9#mQ2$vL",    "kT9#mQ2$vL5!xR",   "Zebra-Quartz-Nine-4", "mZ8&wK3!pQ7@",
            "aB3$kP9!zX2#mQ", "aB3$kP9!zX2#mQ7%", "Tg5!hN8@cV2#bM4$",
            "Zq7!vR2#mK9$tL4@xW8&nP5^probe-Xc3!"};
        for (const auto& candidate : candidates) {
            for (qsizetype length = candidate.size(); length > 0; --length) {
                const auto value = candidate.left(length);
                const PasswordHealth health(value);
                if (health.quality() == quality && health.score() >= minScore && health.score() <= maxScore) {
                    return value;
                }
            }
        }
        return {};
    }

    QStringList rowsOf(const S::Summary& summary)
    {
        QStringList result;
        for (const auto& row : summary.rows) {
            result << row.text;
        }
        return result;
    }

    QStringList problemsOf(const S::Summary& summary)
    {
        QStringList result;
        for (const auto& problem : summary.problems) {
            result << problem.title;
        }
        return result;
    }

    QStringList chipTexts(QWidget* card)
    {
        QStringList result;
        for (const auto chip : card->findChildren<QWidget*>("qaflAttentionChip")) {
            if (chip->isVisible()) {
                result << chip->findChildren<QLabel*>().last()->text();
            }
        }
        return result;
    }

    // Every string and value a widget tree can show, announce or carry.
    QStringList everything(QWidget* root)
    {
        QStringList result;
        auto widgets = root->findChildren<QWidget*>();
        widgets << root;
        for (const auto widget : std::as_const(widgets)) {
            result << widget->toolTip() << widget->statusTip() << widget->whatsThis() << widget->accessibleName()
                   << widget->accessibleDescription() << widget->windowTitle() << widget->objectName();
            if (const auto accessible = QAccessible::queryAccessibleInterface(widget)) {
                result << accessible->text(QAccessible::Name) << accessible->text(QAccessible::Description)
                       << accessible->text(QAccessible::Value) << accessible->text(QAccessible::Help);
            }
            if (const auto notes = qobject_cast<QTextEdit*>(widget)) {
                result << notes->toPlainText();
            }
            if (const auto view = qobject_cast<QAbstractItemView*>(widget); view && view->model()) {
                const auto model = view->model();
                const auto rootIndex = view->rootIndex();
                for (int row = 0; row < model->rowCount(rootIndex); ++row) {
                    for (int column = 0; column < model->columnCount(rootIndex); ++column) {
                        const auto index = model->index(row, column, rootIndex);
                        for (const auto role : {Qt::DisplayRole, Qt::ToolTipRole, Qt::AccessibleTextRole,
                                                Qt::AccessibleDescriptionRole}) {
                            result << index.data(role).toString();
                        }
                    }
                }
            }
            for (const auto& name : widget->dynamicPropertyNames()) {
                result << QString::fromUtf8(name) << widget->property(name).toString();
            }
            const auto metaObject = widget->metaObject();
            for (int i = 0; i < metaObject->propertyCount(); ++i) {
                const auto value = widget->property(metaObject->property(i).name());
                if (value.metaType().id() == QMetaType::QString || value.metaType().id() == QMetaType::QByteArray) {
                    result << value.toString();
                }
            }
        }
        return result;
    }

    S::Section* sectionOf(EntryPreviewWidget* preview)
    {
        return preview->findChild<S::Section*>("qaflSafetySummary");
    }

} // namespace

class TestQaflSafetySummary : public QObject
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
        config()->set(Config::HideWindowOnCopy, false);
        config()->set(Config::BackupBeforeSave, false);
        config()->set(Config::GUI_HidePreviewPanel, false);
        config()->set(Config::Security_HidePasswordPreviewPanel, true);
        config()->set(Config::Security_HideNotes, true);
        config()->set(Config::Security_HideTotpPreviewPanel, true);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        // Creates the process-wide services (KeeShare, actions) a database widget needs.
        m_window = std::make_unique<MainWindow>();
    }

    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QSKIP("QAFL_SHOT_DIR is not set.");
        }
        auto database = makeDatabase();
        const auto group = database->rootGroup();
        group->setName("Personal");
        auto good = addEntry(group, "Mail", strong("mail"), "https://mail.example");
        good->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        setTimes(good, Now.addDays(-40), Now.addDays(-40));
        auto weak = addEntry(group, "Streaming", passwordOfQuality(Quality::Weak), "https://stream.example");
        setTimes(weak, Now.addDays(-700), Now.addDays(-700));
        setExpiry(weak, Now.addDays(-5));
        auto family = addEntry(group, "Family streaming", weak->password());
        auto old = addEntry(group, "Old streaming login", weak->password());
        auto healthy = addEntry(group, "Personal library", strong("library"));
        setTimes(healthy, Now.addDays(-40), Now.addDays(-40));

        const auto shoot = [&](const QString& name, Entry* entry, bool attention, bool rtl = false) {
            DatabaseWidget widget(database);
            if (rtl) {
                widget.setLayoutDirection(Qt::RightToLeft);
            }
            widget.resize(1100, 740);
            widget.show();
            QVERIFY(QTest::qWaitForWindowExposed(&widget));
            widget.groupView()->setCurrentGroup(group);
            widget.entryView()->selectionModel()->clearSelection();
            widget.entryView()->setCurrentEntry(entry);
            const auto preview = widget.findChild<EntryPreviewWidget*>();
            QTRY_VERIFY(preview->isVisible());
            QTRY_VERIFY(!widget.findChild<QWidget*>("qaflEmptyState")->isVisible());
            QTRY_COMPARE(preview->findChild<QWidget*>("qaflAttentionBanner")->isVisible(), attention);
            const auto scroll = preview->findChild<QScrollArea*>("entryGeneralWidgetScroll");
            QVERIFY(scroll);
            QTRY_VERIFY(!scroll->verticalScrollBar()->isVisible());
            if (rtl) {
                QCOMPARE(preview->findChild<QLabel*>("qaflAttentionTitle")->text(), QString("منتهي الصلاحية"));
                QCOMPARE(preview->findChild<QLabel*>("qaflStrengthBadge")->text(), QString("ضعيفة"));
                QCOMPARE(chipTexts(preview), (QStringList{"مستخدمة في 3 عناصر",
                                                          "لم تتغير منذ أكثر من سنة",
                                                          "المصادقة الثنائية غير محفوظة"}));
            }
            QVERIFY(takeShot(&widget, name));
        };

        applyTheme("light");
        shoot("details-attention-warm-light.png", weak, true);
        shoot("details-totp-hidden-light.png", good, false);
        shoot("details-healthy-light.png", healthy, false);
        applyTheme("dark");
        shoot("details-attention-night-dark.png", weak, true);
        applyTheme("light");

        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        const auto previousLanguage = config()->get(Config::GUI_Language);
        config()->set(Config::GUI_Language, "ar");
        Translator::installTranslators("ar");
        const auto restoreTranslators = qScopeGuard([&] {
            config()->set(Config::GUI_Language, previousLanguage);
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
        });
        group->setName(QString("شخصي"));
        good->setTitle(QString("البريد"));
        weak->setTitle(QString("اشتراك البث"));
        family->setTitle(QString("البث العائلي"));
        old->setTitle(QString("اشتراك قديم"));
        healthy->setTitle(QString("المكتبة الشخصية"));
        shoot("details-attention-arabic.png", weak, true, true);
    }

    void testStrengthBadge_data()
    {
        QTest::addColumn<int>("quality");
        QTest::addColumn<int>("minScore");
        QTest::addColumn<int>("maxScore");
        QTest::addColumn<QString>("label");
        QTest::addColumn<int>("tone");
        QTest::newRow("Very weak") << int(Quality::Poor) << 0 << 39 << QString("Very weak") << int(Tone::Bad);
        QTest::newRow("Weak") << int(Quality::Weak) << 40 << 59 << QString("Weak") << int(Tone::Bad);
        QTest::newRow("Fair") << int(Quality::Weak) << 60 << 74 << QString("Fair") << int(Tone::Attention);
        QTest::newRow("Good") << int(Quality::Good) << 75 << 99 << QString("Good") << int(Tone::Good);
        QTest::newRow("Excellent") << int(Quality::Excellent) << 100 << 1000 << QString("Excellent") << int(Tone::Good);
    }

    void testStrengthBadge()
    {
        QFETCH(int, quality);
        QFETCH(int, minScore);
        QFETCH(int, maxScore);
        QFETCH(QString, label);
        QFETCH(int, tone);
        const auto password = passwordOfQuality(Quality(quality), minScore, maxScore);
        QVERIFY(!password.isEmpty());
        const auto database = makeDatabase();
        auto entry = addEntry(database->rootGroup(), "Mail", password);
        QCOMPARE(S::summarize(entry, Now).strength.text, label);
        QCOMPARE(S::summarize(entry, Now).strength.tone, Tone(tone));

        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        auto preview = widget.findChild<EntryPreviewWidget*>();
        preview->setEntry(entry);
        const auto badge = preview->findChild<QLabel*>("qaflStrengthBadge");
        const auto ring = preview->findChild<QWidget*>("qaflStrengthRing");
        const auto reusePill = preview->findChild<QWidget*>("qaflReusePill");
        QTRY_VERIFY(badge && badge->isVisible());
        QVERIFY(ring && ring->isVisible());
        QVERIFY(reusePill && reusePill->isHidden());
        QCOMPARE(badge->text(), label);
        QCOMPARE(ring->size(), QSize(12, 12));
        const auto colors = Qafl::current();
        const bool weak = tone == int(Tone::Bad) || tone == int(Tone::Attention);
        const auto ringColor = tone == int(Tone::Good)
                                   ? colors.accent
                                   : (tone == int(Tone::Attention) ? colors.warningIcon : colors.danger);
        QCOMPARE(badge->palette().color(QPalette::WindowText), QColor(colors.textSecondary));
        QVERIFY(badge->styleSheet().isEmpty());
        const auto paintedRing = ring->grab().toImage();
        QVERIFY(paintedRing.pixelColor(paintedRing.width() / 2, paintedRing.height() / 2) != QColor(ringColor));
        bool foundRingStroke = false;
        for (int x = 0; x < paintedRing.width() && !foundRingStroke; ++x) {
            for (int y = 0; y < paintedRing.height(); ++y) {
                if (paintedRing.pixelColor(x, y) == QColor(ringColor)) {
                    foundRingStroke = true;
                    break;
                }
            }
        }
        QVERIFY(foundRingStroke);
        int instances = 0;
        for (auto item : preview->findChildren<QLabel*>()) {
            instances += item->text() == label ? 1 : 0;
        }
        QCOMPARE(instances, 1);
        if (weak) {
            QCOMPARE(preview->findChild<QLabel*>("qaflAttentionTitle")->text(), label + " password");
            QVERIFY(chipTexts(preview).isEmpty());
        }
        const auto eye = preview->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(ring->mapToGlobal(ring->rect().topRight()).x() < eye->mapToGlobal(QPoint()).x());

        // Adding a duplicate password surfaces the inline Reused (N) pill beside the strength badge.
        addEntry(database->rootGroup(), "Mail Copy", password);
        preview->refresh();
        QTRY_VERIFY(reusePill->isVisible());
        const auto reuseLabel = preview->findChild<QLabel*>("qaflReusePillLabel");
        QVERIFY(reuseLabel);
        QCOMPARE(reuseLabel->text(), QStringLiteral("Reused (2)"));
    }

    void testReuseCountsLikeWatchtower()
    {
        auto database = makeDatabase();
        const auto root = database->rootGroup();
        const auto group = addGroup(root, "G");
        auto a = addEntry(group, "A", strong("shared"));
        auto b = addEntry(group, "B", strong("shared"));
        auto lone = addEntry(group, "Lone", strong("lone"));
        QCOMPARE(S::otherUsers(a), 1);
        QCOMPARE(problemsOf(S::summarize(a, Now)), QStringList{"Used in 2 items"});
        QCOMPARE(S::summarize(a, Now).problems.first().tone, Tone::Bad);
        QCOMPARE(S::otherUsers(lone), 0);
        QVERIFY(S::summarize(lone, Now).problems.isEmpty());

        const auto reference = QStringLiteral("{REF:P@I:%1}").arg(a->uuidToHex());
        auto ref = addEntry(group, "Reference", reference);
        addEntry(group, "Second reference", reference);
        QCOMPARE(S::otherUsers(ref), 0);
        QVERIFY(problemsOf(S::summarize(ref, Now)).filter("Used in").isEmpty());

        // The Recycle Bin is never counted.
        auto bin = addGroup(root, "Deleted");
        auto binned = addEntry(bin, "Binned", strong("shared"));
        database->recycleGroup(bin);
        QVERIFY(binned->isRecycled());
        QCOMPARE(S::otherUsers(a), 1);
        // An excluded entry still counts as a user, as on the Health Check page and in Watchtower.
        auto excluded = addEntry(group, "Excluded", strong("shared"));
        excluded->setExcludeFromReports(true);
        QCOMPARE(S::otherUsers(a), 2);
        QCOMPARE(problemsOf(S::summarize(a, Now)), QStringList{"Used in 3 items"});
        // A binned entry itself reports the live users and does not count itself.
        QCOMPARE(S::otherUsers(binned), 3);
        Q_UNUSED(b);

        // The numbers match the Watchtower report: "Used in n items" means n - 1 others.
        const auto report = W::analyze(database, Now);
        QCOMPARE(report.count(W::Category::Reused), 2); // A and B; the excluded and the binned copy are not listed
    }

    void testTwoFactorRows()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto withTotp = addEntry(group, "T", strong("t"), "https://t.example");
        withTotp->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        auto urlOnly = addEntry(group, "U", strong("u"), "https://u.example");
        auto neither = addEntry(group, "N", strong("n"));
        auto totpNoUrl = addEntry(group, "TN", strong("tn"));
        totpNoUrl->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));

        QVERIFY(rowsOf(S::summarize(withTotp, Now)).contains("2FA code saved"));
        QCOMPARE(S::summarize(withTotp, Now).rows.first().tone, Tone::Good);
        QVERIFY(rowsOf(S::summarize(totpNoUrl, Now)).contains("2FA code saved"));
        const auto missing = S::summarize(urlOnly, Now).problems;
        QCOMPARE(missing.size(), 1);
        QCOMPARE(missing.first().title, QString("No verification code saved in Qafl"));
        QCOMPARE(missing.first().tone, Tone::Info);
        QVERIFY(S::summarize(neither, Now).problems.isEmpty());
    }

    void testAgeRows()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto fresh = addEntry(group, "Fresh", strong("fresh"));
        setTimes(fresh, Now.addDays(-30), Now.addDays(-30));
        auto old = addEntry(group, "Old", strong("old"));
        setTimes(old, Now.addDays(-500), Now.addDays(-500));
        auto anniversary = addEntry(group, "Anniversary", strong("anniversary"));
        setTimes(anniversary, Now.addYears(-1), Now.addYears(-1));
        // Changed recently although created long ago.
        auto recent = addEntry(group, "Recent", strong("recent-old"));
        changePassword(recent, strong("recent-new"));
        setTimes(recent, Now.addDays(-900), Now.addDays(-10));
        setHistoryTime(recent, Now.addDays(-900));

        const auto freshDate = Qafl::formatDate(Now.addDays(-30));
        const auto freshSummary = S::summarize(fresh, Now);
        QVERIFY(freshSummary.passwordChangedText.contains(freshDate));
        QVERIFY(freshSummary.passwordChangedText.startsWith("Password changed "));
        QCOMPARE(freshSummary.historyCount, 0);
        QVERIFY(freshSummary.rows.isEmpty());
        QCOMPARE(S::summarize(old, Now).problems.first().title, QString("Not changed for over a year"));
        QCOMPARE(S::summarize(old, Now).problems.first().tone, Tone::Attention);
        QCOMPARE(S::summarize(old, Now).problems.first().action, S::Action::RotatePassword);
        QCOMPARE(S::summarize(anniversary, Now).problems.first().tone, Tone::Attention);
        const auto recentSummary = S::summarize(recent, Now);
        QVERIFY(recentSummary.passwordChangedText.startsWith("Password changed "));
        QCOMPARE(recentSummary.historyCount, 1);
    }

    void testExcludedEntry()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        const auto password = passwordOfQuality(Quality::Weak);
        auto twin = addEntry(group, "Twin", password);
        auto excluded = addEntry(group, "Excluded", password, "https://x.example");
        excluded->setExcludeFromReports(true);
        QVERIFY(twin);
        const auto summary = S::summarize(excluded, Now);
        QCOMPARE(summary.rows.first().text, QString("Excluded from password reports"));
        QCOMPARE(summary.rows.first().tone, Tone::Neutral);
        QVERIFY(summary.problems.isEmpty());
    }

    void testNoPasswordNoRows()
    {
        auto database = makeDatabase();
        const auto summary = S::summarize(addEntry(database->rootGroup(), "Empty", {}, "https://x.example"), Now);
        QVERIFY(summary.rows.isEmpty());
        QVERIFY(summary.problems.isEmpty());
        QVERIFY(summary.strength.text.isEmpty());
    }

    void testClassificationMatchesWatchtower()
    {
        QCOMPARE(W::strengthOf(PasswordHealth(0.0)), W::Strength::VeryWeak);
        QCOMPARE(W::strengthOf(PasswordHealth(75.0)), W::Strength::Good);
        QCOMPARE(W::strengthOf(PasswordHealth(99.0)), W::Strength::Good);
        auto database = makeDatabase();
        const auto root = database->rootGroup();
        const auto group = addGroup(root, "G");
        const QStringList passwords = {"password",       "qwerty123",        "letmein1",     "abc12345",
                                       "Summer2024",     "Tr0ub4dor&3",      "Blue-Horse-42", strong("a"),
                                       "Zebra-Quartz-Nine-4", strong("shared"), strong("shared"), "hunter2hunter2"};
        int index = 0;
        for (const auto& password : passwords) {
            addEntry(group, QString("E%1").arg(index), password, index % 2 ? "https://x.example" : QString());
            ++index;
        }
        auto old = addEntry(group, "Old", strong("o"), "https://o.example");
        setTimes(old, Now.addDays(-600), Now.addDays(-600));

        auto knownSite = addEntry(group, "Known", strong("known"), "https://github.com");
        QVERIFY(knownSite);

        const auto report = W::analyze(database, Now);
        const auto itemOf = [&](W::Category category, const Entry* entry) -> const W::Item* {
            for (const auto& item : report.of(category)) {
                if (item.entry.data() == entry) {
                    return &item;
                }
            }
            return nullptr;
        };
        const auto reasonOf = [&](W::Category category, const Entry* entry) {
            const auto* item = itemOf(category, entry);
            return item ? item->reason : QString();
        };
        for (const auto entry : group->entries()) {
            const auto summary = S::summarize(entry, Now);
            const auto problems = problemsOf(summary);
            const auto weakReason = reasonOf(W::Category::Weak, entry);
            const bool isReused = itemOf(W::Category::Reused, entry) != nullptr;
            if (!weakReason.isEmpty()) {
                QCOMPARE(summary.strength.text, weakReason);
                QCOMPARE(problems.contains(weakReason + " password"), !isReused);
            } else {
                QCOMPARE(summary.strength.tone, Tone::Good);
            }
            const auto reusedProblems = problems.filter("Used in");
            QCOMPARE(!reusedProblems.isEmpty(), isReused);
            QCOMPARE(problems.contains("Not changed for over a year"),
                     itemOf(W::Category::Old, entry) != nullptr);
            QCOMPARE(problems.contains("No verification code saved in Qafl"), !entry->url().trimmed().isEmpty());
            if (entry == knownSite) {
                const auto* upgrade = itemOf(W::Category::Upgrades, entry);
                QVERIFY(upgrade && upgrade->suggestTotp);
            }
        }
    }

    void testCacheInvalidates()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto a = addEntry(group, "A", strong("shared"));
        auto b = addEntry(group, "B", strong("shared"));
        QCOMPARE(S::otherUsers(a), 1);
        const int builds = S::indexBuilds(database.data());
        // Selecting other entries does not rebuild.
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(S::otherUsers(b), 1);
            S::summarize(a, Now);
        }
        QCOMPARE(S::indexBuilds(database.data()), builds);

        // Editing another entry's password changes the answer.
        b->setPassword(strong("different"));
        QVERIFY(S::cachedDigests(database.data()).isEmpty());
        QCOMPARE(S::otherUsers(a), 0);
        QCOMPARE(S::indexBuilds(database.data()), builds + 1);
        // Adding a user changes it back.
        auto c = addEntry(group, "C", strong("shared"));
        QCOMPARE(S::otherUsers(a), 1);
        delete b;
        QCOMPARE(S::otherUsers(a), 1);
        delete c;
        QCOMPARE(S::otherUsers(a), 0);

        auto moved = addGroup(group, "Move to Recycle Bin");
        addEntry(moved, "Moved", strong("shared"));
        QCOMPARE(S::otherUsers(a), 1);
        database->recycleGroup(moved);
        QCOMPARE(S::otherUsers(a), 0);

        // Editing the entry on screen is seen at once, without waiting for the database's delayed signal.
        auto x = addEntry(group, "X", strong("x1"));
        addEntry(group, "Y", strong("y1"));
        QCOMPARE(S::otherUsers(x), 0);
        x->setPassword(strong("y1"));
        QCOMPARE(S::otherUsers(x), 1);
        x->setPassword(strong("x2"));
        QCOMPARE(S::otherUsers(x), 0);
    }

    void testCacheHoldsNoPlaintext()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        const auto token = QStringLiteral("TokPw-%1-Zq7!vR2#").arg(QRandomGenerator::global()->generate64());
        auto a = addEntry(group, "A", token);
        addEntry(group, "B", token);
        QCOMPARE(S::otherUsers(a), 1);

        const auto keys = S::cachedDigests(database.data());
        QCOMPARE(keys.size(), 3); // one count key and two entry digests
        const auto utf8 = token.toUtf8();
        const QByteArray utf16(reinterpret_cast<const char*>(token.utf16()), token.size() * sizeof(QChar));
        for (const auto& key : keys) {
            // A 32-byte digest, not the password, nor its plain hashes.
            QCOMPARE(key.size(), 32);
            QVERIFY(!key.contains(utf8));
            QVERIFY(!key.contains(utf16));
            for (const auto algorithm : {QCryptographicHash::Sha1, QCryptographicHash::Sha256, QCryptographicHash::Md5,
                                         QCryptographicHash::Sha512}) {
                const auto plain = QCryptographicHash::hash(utf8, algorithm);
                QVERIFY(key != plain);
                QVERIFY(key != QCryptographicHash::hash(utf16, algorithm));
            }
        }
    }

    void testCacheClearedWhenVaultReleases()
    {
        auto database = makeDatabase();
        auto otherDatabase = makeDatabase();
        auto entry = addEntry(database->rootGroup(), "A", strong("shared"));
        addEntry(database->rootGroup(), "B", strong("shared"));
        auto other = addEntry(otherDatabase->rootGroup(), "C", strong("shared"));
        QCOMPARE(S::otherUsers(entry), 1);
        QCOMPARE(S::otherUsers(other), 0);
        QVERIFY(S::cachedDigests(database.data()).first() != S::cachedDigests(otherDatabase.data()).first());

        const QPointer<QObject> index = database->rootGroup()->findChild<QObject*>("qaflReuseIndex");
        QVERIFY(index);
        // The clean lock/close path releases the root even when databaseDiscarded is not emitted.
        database->markAsClean();
        database->releaseData();
        QVERIFY(index.isNull());
        QVERIFY(S::cachedDigests(database.data()).isEmpty());
        QVERIFY(!S::cachedDigests(otherDatabase.data()).isEmpty());
    }

    void testNoSecretsInTheCard()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        const auto tag = QString::number(QRandomGenerator::global()->generate64());
        const auto password = QStringLiteral("SecretPw%1Zq7!vR2#mK9").arg(tag);
        const auto seed = QStringLiteral("KVKFKRCPNZQUYMLXJYPQ4LKY");
        auto entry = addEntry(group, "Mail", password, "https://mail.example");
        entry->setTotp(Totp::createSettings(seed));
        addEntry(group, "Twin", password);
        entry->setNotes(QStringLiteral("NoteSecret%1").arg(tag));
        entry->attributes()->set("pin", QStringLiteral("PinSecret%1").arg(tag), true);

        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        const auto preview = widget.findChild<EntryPreviewWidget*>();
        preview->setEntry(entry);
        QTRY_VERIFY(preview->isVisible());
        const auto section = sectionOf(preview);
        QVERIFY(section);
        QTRY_VERIFY(section->isVisible());
        QCOMPARE(section->rowCount(), 2);
        QVERIFY(section->findChildren<QAbstractButton*>().isEmpty());
        QVERIFY(section->findChildren<QAction*>().isEmpty());

        const auto all = everything(preview);
        QVERIFY(!all.isEmpty());
        const auto code = entry->totp();
        QVERIFY(!code.isEmpty());
        auto groupedCode = code;
        groupedCode.insert(groupedCode.size() / 2, QLatin1Char(' '));
        for (const auto& text : all) {
            QVERIFY(!text.contains(tag));
            QVERIFY(!text.contains("SecretPw"));
            QVERIFY(!text.contains(seed));
            QVERIFY(!text.contains("NoteSecret"));
            QVERIFY(!text.contains("PinSecret"));
            QVERIFY(!text.contains(code));
            QVERIFY(!text.contains(groupedCode));
        }
        QCOMPARE(preview->findChild<QLabel*>("qaflAttentionTitle")->text(), QString("Used in 2 items"));
    }

    void testAttentionPriority()
    {
        const auto database = makeDatabase();
        const auto group = database->rootGroup();
        const auto password = passwordOfQuality(Quality::Weak);
        QVERIFY(!password.isEmpty());
        auto urgent = addEntry(group, "Urgent", password, "https://mail.example");
        addEntry(group, "Twin", password);
        setTimes(urgent, Now.addYears(-2), Now.addYears(-2));
        setExpiry(urgent, Now.addDays(-1));
        auto later = addEntry(group, "Later", strong("later"), "https://mail.example");
        setTimes(later, Now.addYears(-2), Now.addYears(-2));
        setExpiry(later, Now.addDays(30));
        auto healthy = addEntry(group, "Healthy", strong("healthy"));
        auto excluded = addEntry(group, "Excluded", password);
        excluded->setExcludeFromReports(true);
        setExpiry(excluded, Now.addDays(-1));

        QCOMPARE(problemsOf(S::summarize(later, Now)),
                 (QStringList{"Not changed for over a year", "Expires soon", "No verification code saved in Qafl"}));
        DatabaseWidget widget(database);
        widget.resize(1100, 740);
        widget.show();
        const auto preview = widget.findChild<EntryPreviewWidget*>();
        const auto details = preview->findChild<QWidget*>("qaflNeedsAttention");
        const auto banner = details->findChild<QWidget*>("qaflAttentionBanner");
        const auto view = widget.entryView();
        view->setCurrentEntry(urgent);
        QTRY_VERIFY(banner->isVisible());
        QCOMPARE(banner->findChild<QLabel*>("qaflAttentionTitle")->text(), QString("Expired"));
        const QStringList expectedChips{"Used in 3 items", "Not changed for over a year", "No verification code saved in Qafl"};
        QCOMPARE(chipTexts(preview), expectedChips);
        const auto description = details->accessibleDescription();
        QVERIFY(description.startsWith("Expired\n"));
        QCOMPARE(description.split(QLatin1Char('\n')).mid(2), expectedChips);
        auto* actionButton = banner->findChild<QPushButton*>("qaflAttentionAction");
        QVERIFY(actionButton && actionButton->isVisible());
        QCOMPARE(actionButton->text(), QString("Guided Rotate"));
        QCOMPARE(actionButton->focusPolicy(), Qt::TabFocus);
        QTest::mouseClick(banner, Qt::LeftButton);
        QVERIFY(banner->isVisible());

        const auto scroll = preview->findChild<QScrollArea*>("entryGeneralWidgetScroll");
        QVERIFY(scroll);
        const auto scrollbar = scroll->verticalScrollBar();
        for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
            widget.setLayoutDirection(direction);
            QTRY_VERIFY(!scrollbar->isVisible());
            QCOMPARE(scrollbar->maximum(), 0);
        }
        widget.resize(1100, 400);
        QTRY_VERIFY(scrollbar->isVisible());
        widget.resize(1100, 740);
        QTRY_VERIFY(!scrollbar->isVisible());
        view->setCurrentEntry(healthy);
        QVERIFY(!banner->isVisible());
        QVERIFY(chipTexts(preview).isEmpty());
        QVERIFY(details->accessibleDescription().isEmpty());
        QVERIFY(S::summarize(healthy, Now).passwordChangedText.startsWith("Password changed "));
        view->setCurrentEntry(excluded);
        QVERIFY(!banner->isVisible());
        QVERIFY(chipTexts(preview).isEmpty());
        QVERIFY(rowsOf(S::summarize(excluded, Now)).contains("Excluded from password reports"));
    }

    void testTotpPreview()
    {
        const auto database = makeDatabase();
        const auto group = database->rootGroup();
        auto entry = addEntry(group, "Mail", {});
        auto other = addEntry(group, "Other", {});
        const auto settings = Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"));
        entry->setTotp(settings);
        other->setTotp(settings);
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 7);
        config()->set(Config::Security_HideTotpPreviewPanel, true);
        const auto restore = qScopeGuard([] {
            config()->set(Config::Security_HideTotpPreviewPanel, true);
            clipboard()->clearCopiedText();
        });

        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        const auto preview = widget.findChild<EntryPreviewWidget*>();
        preview->setEntry(entry);
        const auto value = preview->findChild<QLabel*>("qaflTotpValue");
        const auto eye = preview->findChild<QToolButton*>("entryTotpButton");
        const auto copy = preview->findChild<QToolButton*>("qaflCopyTotp");
        const auto ring = preview->findChild<QWidget*>("entryTotpProgress");
        QTRY_VERIFY(value && value->isVisible());
        QCOMPARE(value->text(), QString("••• •••"));
        QCOMPARE(value->palette().color(QPalette::WindowText), QColor(Qafl::current().textSecondary));
        QVERIFY(eye->isVisible());
        QVERIFY(copy->isVisible());
        QVERIFY(!ring->isVisible());
        QTest::qWait(1100); // The upstream one-second refresh must not reinsert a hidden code.
        QVERIFY(!preview->findChild<QLabel*>("entryTotpLabel"));
        const QString liveCode = entry->totp();
        QVERIFY(!liveCode.isEmpty());
        QString groupedCode = liveCode;
        groupedCode.insert(groupedCode.size() / 2, QLatin1Char(' '));
        const auto* nextValueCheck = preview->findChild<QLabel*>("qaflTotpNext");
        for (const QLabel* totpLabel : std::array<const QLabel*, 2>{value, nextValueCheck}) {
            if (totpLabel && totpLabel->isVisible()) {
                const auto text = totpLabel->text();
                QVERIFY(std::none_of(text.cbegin(), text.cend(), [](QChar c) { return c.isDigit(); }));
            }
        }
        for (const auto label : preview->findChildren<QLabel*>()) {
            const auto text = label->text();
            QVERIFY(!text.contains(liveCode) && !text.contains(groupedCode));
        }
        QVERIFY(!ring->isVisible());

        const auto before = entry->totp();
        QTest::mouseClick(copy, Qt::LeftButton);
        const auto copied = QApplication::clipboard()->text();
        QVERIFY(!copied.isEmpty() && (copied == before || copied == entry->totp()));
        QCOMPARE(clipboard()->secondsToClear(), 7);
        QTRY_COMPARE_WITH_TIMEOUT(clipboard()->secondsToClear(), 6, 2000);
        QCOMPARE(value->text(), QString("••• •••"));

        QTest::mouseClick(eye, Qt::LeftButton);
        QVERIFY(value->isVisible() && !value->text().isEmpty());
        QVERIFY(value->text().at(0).isDigit());
        auto* nextValue = preview->findChild<QLabel*>("qaflTotpNext");
        QVERIFY(nextValue && nextValue->isVisible() && nextValue->text().startsWith("Next: "));
        QVERIFY(ring->isVisible());
        preview->setEntry(other);
        QCOMPARE(value->text(), QString("••• •••"));
        QVERIFY(nextValue->text().isEmpty() && !nextValue->isVisible());
        QVERIFY(!ring->isVisible());
        QVERIFY(!preview->findChild<QLabel*>("entryTotpLabel"));

        config()->set(Config::Security_HideTotpPreviewPanel, false);
        QTRY_VERIFY(value->isVisible() && !value->text().isEmpty());
        QVERIFY(value->text().at(0).isDigit());
        QVERIFY(nextValue->isVisible() && nextValue->text().startsWith("Next: "));
        QVERIFY(ring->isVisible());
        preview->hide();
        QVERIFY(value->text().isEmpty());
        QVERIFY(nextValue->text().isEmpty());
        preview->show();
        QVERIFY(!value->text().isEmpty() && value->text().at(0).isDigit());
        QVERIFY(nextValue->isVisible() && nextValue->text().startsWith("Next: "));
    }

    void testSectionInTheCard()
    {
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto entry = addEntry(group, "Mail", strong("mail"), "https://mail.example");
        entry->setNotes("a note");
        auto empty = addEntry(group, "No password", QString(), "https://x.example");

        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        const auto preview = widget.findChild<EntryPreviewWidget*>();
        const auto section = sectionOf(preview);
        QVERIFY(section);
        QVERIFY(!section->isVisible());

        preview->setEntry(entry);
        QTRY_VERIFY(section->isVisible());
        QVERIFY(section->rowCount() >= 1);
        // Below website, notes, and tags, and above the collapsed "Last edited" line.
        const auto top = [&](QWidget* w) { return w->mapTo(preview, QPoint(0, 0)).y(); };
        QVERIFY(top(section) > top(preview->findChild<QWidget*>("entryUrlLabel")));
        QVERIFY(top(section) > top(preview->findChild<QWidget*>("entryNotesTextEdit")));
        QVERIFY(top(section) < top(preview->findChild<QWidget*>("qaflLastEditedToggle")));
        // The title matches the other field titles.
        const auto title = section->findChild<QLabel*>("qaflSafetyTitle");
        QCOMPARE(title->text(), QString("Account safety"));
        QCOMPARE(title->palette().color(QPalette::WindowText), QColor(Qafl::current().textSecondary));

        // No password, no section.

        preview->setEntry(empty);
        QTRY_VERIFY(!section->isVisible());

        // The list layout never shows it.
        preview->setEntry(entry);
        QTRY_VERIFY(section->isVisible());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Columns);
        QTRY_VERIFY(!section->isVisible());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        QTRY_VERIFY(section->isVisible());
    }

    void testClassicThemeHasNoSection()
    {
        applyTheme("classic");
        auto database = makeDatabase();
        const auto group = addGroup(database->rootGroup(), "G");
        auto entry = addEntry(group, "Mail", strong("mail"), "https://mail.example");
        {
            DatabaseWidget widget(database);
            widget.resize(1000, 700);
            widget.show();
            const auto preview = widget.findChild<EntryPreviewWidget*>();
            preview->setEntry(entry);
            QTRY_VERIFY(preview->isVisible());
            QVERIFY(!preview->findChild<QWidget*>("qaflSafetySummary"));
            QVERIFY(!preview->findChild<QLabel*>("qaflSafetyTitle"));
            QVERIFY(!preview->findChild<QLabel*>("qaflStrengthBadge"));
            QVERIFY(!preview->findChild<QWidget*>("qaflAttentionBanner"));
            QVERIFY(!preview->findChild<QToolButton*>("qaflCopyTotp"));
        }
        applyTheme("light");
    }

    void testNoteSecretDetectionAndRecoveryAlert()
    {
        QVERIFY(!S::detectNoteSecret(QStringLiteral("Remember to renew domain in October.")).found);

        const auto pemMatch = S::detectNoteSecret(
            QStringLiteral("Server key:\n-----BEGIN RSA PRIVATE KEY-----\nMIIEowIBAAKCAQEAtest\n-----END RSA PRIVATE KEY-----"),
            true);
        QVERIFY(pemMatch.found);
        QCOMPARE(pemMatch.fieldName, QStringLiteral("Private key"));
        QVERIFY(pemMatch.secretValue.contains(QStringLiteral("BEGIN RSA PRIVATE KEY")));

        const auto ghMatch = S::detectNoteSecret(QStringLiteral("CI token ghp_1234567890abcdef1234567890abcdef1234"), true);
        QVERIFY(ghMatch.found);
        QCOMPARE(ghMatch.fieldName, QStringLiteral("Secret token"));
        QCOMPARE(ghMatch.secretValue, QStringLiteral("ghp_1234567890abcdef1234567890abcdef1234"));

        const auto labeledMatch = S::detectNoteSecret(QStringLiteral("api_key: supersecretvalue42\nok"), true);
        QVERIFY(labeledMatch.found);
        QCOMPARE(labeledMatch.fieldName, QStringLiteral("Moved secret"));
        QCOMPARE(labeledMatch.secretValue, QStringLiteral("supersecretvalue42"));

        auto database = makeDatabase();
        auto* entry = addEntry(database->rootGroup(), QStringLiteral("GitHub"), strong("gh"), QStringLiteral("https://github.com"));
        entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        entry->setNotes(QStringLiteral("Backup token ghp_1234567890abcdef1234567890abcdef1234"));
        entry->attributes()->set(
            QLatin1String(W::RecoveryCodesAttribute),
            QStringLiteral("[x] aaaa-1111\n[x] bbbb-2222\n[ ] cccc-3333"),
            true);

        const auto summary = S::summarize(entry, Now);
        QVERIFY(std::any_of(summary.problems.cbegin(), summary.problems.cend(), [](const S::Problem& p) {
            return p.action == S::Action::MoveNoteSecret && p.title == QStringLiteral("Secret found in plaintext notes");
        }));
        QVERIFY(std::any_of(summary.problems.cbegin(), summary.problems.cend(), [](const S::Problem& p) {
            return p.title == QStringLiteral("Only 1 recovery code left")
                   || p.title == QStringLiteral("Only 1 recovery code(s) left");
        }));
        QVERIFY(std::any_of(summary.rows.cbegin(), summary.rows.cend(), [](const S::Row& r) {
            return r.text == QStringLiteral("1 of 3 recovery codes left") && r.tone == Tone::Attention;
        }));

        auto ssoDb = makeDatabase();
        const QString ssoPass = strong("sso");
        auto* google = addEntry(ssoDb->rootGroup(), QStringLiteral("Google"), ssoPass, QStringLiteral("https://google.com"));
        auto* youtube = addEntry(ssoDb->rootGroup(), QStringLiteral("YouTube"), ssoPass, QStringLiteral("https://youtube.com"));
        QVERIFY(youtube);
        QCOMPARE(S::otherUsers(google), 0);
        auto* unrelated = addEntry(ssoDb->rootGroup(), QStringLiteral("Github"), ssoPass, QStringLiteral("https://github.com"));
        QVERIFY(unrelated);
        QCOMPARE(S::otherUsers(google), 2);
    }

    void testPerformanceWith5000Entries()
    {
        auto database = makeDatabase();
        const auto root = database->rootGroup();
        QList<Entry*> entries;
        for (int g = 0; g < 10; ++g) {
            const auto group = addGroup(root, QString("Group %1").arg(g));
            for (int i = 0; i < 500; ++i) {
                // One in twenty entries shares a password with a neighbour.
                const int number = g * 500 + i;
                const auto password = strong(QString::number(i % 20 == 1 ? number - 1 : number));
                auto entry = addEntry(group, QString("Item %1").arg(number), password, "https://site.example");
                setTimes(entry, Now.addDays(-number % 700), Now.addDays(-number % 700));
                entries << entry;
            }
        }
        QCOMPARE(entries.size(), 5000);
        database->markAsClean();

        QElapsedTimer timer;
        timer.start();
        S::otherUsers(entries.first()); // first use builds the index
        const auto buildMs = timer.nsecsElapsed() / 1e6;

        // Warm up the strength cache once, untimed, before the measured attempts.
        static_cast<void>(S::summarize(entries.first(), Now));
        bool summariesOk = true;
        const auto summarySample = QaflPerf::withinBudget(QStringLiteral("Safety summary (5,000 entries)"), 5.0, [&] {
            summariesOk = true;
            QVector<double> samples;
            samples.reserve(100);
            for (int i = 0; i < 100; ++i) {
                const auto entry = entries[(i * 37) % entries.size()];
                timer.restart();
                const auto summary = S::summarize(entry, Now);
                samples << timer.nsecsElapsed() / 1e6;
                summariesOk &= !summary.strength.text.isEmpty();
            }
            return samples;
        });

        // The normal item-view selection path, including the details card refresh.
        DatabaseWidget widget(database);
        widget.resize(1100, 700);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        widget.groupView()->setCurrentGroup(entries.first()->group());
        const auto view = widget.entryView();
        view->selectionModel()->clearSelection();
        view->setCurrentEntry(entries.first());
        const auto section = sectionOf(widget.findChild<EntryPreviewWidget*>());
        QVERIFY(section);
        QTRY_VERIFY(section->isVisible());
        // Warm up the selection/details path once, untimed, before the measured attempts.
        view->setCurrentEntry(entries[1]);
        QCOMPARE(widget.currentSelectedEntry(), entries[1]);
        bool selectionsOk = true;
        const auto selectionSample =
            QaflPerf::withinBudget(QStringLiteral("Safety selection refresh (visible group)"), 5.0, [&] {
                selectionsOk = true;
                QVector<double> samples;
                samples.reserve(100);
                for (int i = 1; i <= 100; ++i) {
                    const auto entry = entries[(i * 91) % 500]; // stay within the visible group
                    timer.restart();
                    view->setCurrentEntry(entry);
                    samples << timer.nsecsElapsed() / 1e6;
                    selectionsOk &= widget.currentSelectedEntry() == entry;
                }
                return samples;
            });

        // After an edit, the large index rebuild is queued and then cached again.
        const auto builds = S::indexBuilds(database.data());
        entries[10]->setPassword(strong("edited"));
        timer.restart();
        view->setCurrentEntry(entries[10]);
        const auto editedSelection = timer.nsecsElapsed() / 1e6;
        QCOMPARE(S::indexBuilds(database.data()), builds);
        QTRY_COMPARE(S::indexBuilds(database.data()), builds + 1);

        qInfo() << "SAFETY PERF: index build" << buildMs << "ms; summary p50" << summarySample.p50 << "ms, p95"
                << summarySample.p95 << "ms, worst" << summarySample.max << "ms; cached selection p50"
                << selectionSample.p50 << "ms, p95" << selectionSample.p95 << "ms, worst" << selectionSample.max
                << "ms; selection after edit" << editedSelection << "ms";
        QVERIFY2(summariesOk, "Safety summary returned empty strength text");
        QVERIFY2(summarySample.p95 <= 5.0,
                 qPrintable(QStringLiteral("Safety summary p50=%1 p95=%2 max=%3 budget=5.00 ms")
                                .arg(summarySample.p50, 0, 'f', 2)
                                .arg(summarySample.p95, 0, 'f', 2)
                                .arg(summarySample.max, 0, 'f', 2)));
        QVERIFY2(selectionsOk, "Selection did not settle on the requested entry");
        QVERIFY2(selectionSample.p95 <= 5.0,
                 qPrintable(QStringLiteral("Cached selection p50=%1 p95=%2 max=%3 budget=5.00 ms")
                                .arg(selectionSample.p50, 0, 'f', 2)
                                .arg(selectionSample.p95, 0, 'f', 2)
                                .arg(selectionSample.max, 0, 'f', 2)));
    }

    void cleanupTestCase()
    {
        // MainWindow actions live in a process-wide collection; destroying a window at exit can crash.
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
    TestQaflSafetySummary test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflSafetySummary.moc"
