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

#include "autotype/AutoType.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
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
#include "gui/EntryPreviewWidget.h"
#include "gui/MainWindow.h"
#include "gui/databasekey/KeyComponentWidget.h"
#include "gui/databasekey/KeyFileEditWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/dbsettings/DatabaseSettingsDialog.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/qafl/entry/QaflPasskeys.h"
#include "gui/qafl/quick/QaflQuickAccess.h"
#include "gui/qafl/safety/QaflSafetyPins.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/shell/QaflIsland.h"
#include "gui/qafl/shell/QaflTray.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/wizard/NewDatabaseWizard.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDateTime>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QAbstractItemView>
#include <QDateTimeEdit>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QScreen>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolBar>
#include <QLayout>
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

    // The vault of the design's own pictures: 28 made-up items with a few things to fix.
    QSharedPointer<Database> makeSampleVault(bool arabic)
    {
        struct Item
        {
            const char *id, *en, *ar, *user, *site, *type, *flags, *folder;
        };
        static const Item items[] = {
            {"lumen", "Lumen Bank", "بنك لومن", "sara.khalid", "lumen.example", "login", "fch", "finance"},
            {"noor", "Noor Mail", "بريد النور", "sara@noor.example", "mail.noor.example", "login", "ch", "personal"},
            {"kestrel", "Kestrel Code", "كيستريل كود", "sara-k", "kestrel.example", "login", "cfhp", "work"},
            {"cedar", "Cedar Health", "بوابة الأرز الصحية", "sara.khalid", "cedar.example", "login", "ch", "personal"},
            {"tide", "Tide Airlines", "طيران المد", "SM2290", "tide.example", "login", "w", "travel"},
            {"nilemart", "Nile Mart", "نايل مارت", "sara@noor.example", "nilemart.example", "login", "r", "shopping"},
            {"debit", "Lumen debit card", "بطاقة بنك لومن", "4417", "lumen.example", "card", "f", "finance"},
            {"wifi", "Home Wi-Fi", "واي فاي البيت", "Khalid-5G", "", "wifi", "f", "personal"},
            {"atlas", "Atlas Travel", "سفريات الأطلس", "sara.m", "atlas.example", "login", "", "travel"},
            {"amber", "Amber Tickets", "تذاكر الكهرمان", "sara@noor.example", "amber.example", "login", "", "travel"},
            {"cloud", "Cloudberry Drive", "سحابة التوت", "sara@noor.example", "cloudberry.example", "login", "c", "work"},
            {"coral", "Coral Chat", "دردشة المرجان", "sara.k", "coral.example", "login", "", "personal"},
            {"ember", "Ember Games", "ألعاب الجمر", "sara_plays", "ember.example", "login", "c", "personal"},
            {"felucca", "Felucca Design", "فلوكة للتصميم", "sara@work.example", "felucca.example", "login", "p", "work"},
            {"halo", "Halo Music", "موسيقى الهالة", "sara_reads", "halo.example", "login", "", "personal"},
            {"harbor", "Harbor Insurance", "تأمين المرفأ", "sara.m", "harbor.example", "login", "x", "finance"},
            {"indigo", "Indigo Pay", "إنديجو للدفع", "0100 555 0142", "indigo.example", "login", "c", "finance"},
            {"juniper", "Juniper Films", "أفلام العرعر", "sara@noor.example", "juniper.example", "login", "", "personal"},
            {"api", "Kestrel API key", "مفتاح كيستريل البرمجي", "sara-k", "kestrel.example", "key", "", "work"},
            {"maple", "Maple Market", "سوق القيقب", "sara@noor.example", "maple.example", "login", "r", "shopping"},
            {"papyrus", "Papyrus Notes", "دفتر البردي", "sara@noor.example", "papyrus.example", "login", "", "work"},
            {"quartz", "Quartz Hosting", "استضافة الكوارتز", "sara-k", "quartz.example", "login", "c", "work"},
            {"tamr", "Tamr Delivery", "توصيل تمر", "sara@noor.example", "tamr.example", "login", "", "shopping"},
            {"trip", "Aswan trip notes", "ملاحظات رحلة أسوان", "", "", "note", "", "travel"},
            {"me", "Sara Khalid", "سارة خالد", "sara@noor.example", "", "id", "", "personal"},
            {"vista", "Vista Hotels", "فنادق الأفق", "sara.m", "vista.example", "login", "e", "travel"},
            {"willow", "Willow School", "مدرسة الصفصاف", "s.khalid", "willow.example", "login", "", "personal"},
            {"zephyr", "Zephyr Fit", "زفير للياقة", "sara_reads", "zephyr.example", "login", "", "personal"},
        };
        struct Folder
        {
            const char *id, *en, *ar;
        };
        static const Folder folders[] = {{"personal", "Personal", "شخصي"},
                                         {"work", "Work", "العمل"},
                                         {"finance", "Money", "المال"},
                                         {"travel", "Travel", "السفر"},
                                         {"shopping", "Shopping", "التسوّق"}};
        auto db = makeEmptyVault();
        const auto name = arabic ? QStringLiteral("شخصي") : QStringLiteral("Personal");
        db->metadata()->setName(name);
        db->rootGroup()->setName(name);
        QHash<QString, Group*> groups;
        for (const auto& folder : folders) {
            auto* group = new Group();
            group->setUuid(QUuid::createUuid());
            group->setName(QString::fromUtf8(arabic ? folder.ar : folder.en));
            group->setParent(db->rootGroup());
            groups.insert(QString::fromLatin1(folder.id), group);
        }
        QRandomGenerator rng(20261230);
        const auto now = QDateTime::currentDateTimeUtc();
        int index = 0;
        for (const auto& item : items) {
            const QString type = QString::fromLatin1(item.type);
            const QString flags = QString::fromLatin1(item.flags);
            const QString user = QString::fromUtf8(item.user);
            auto* entry = new Entry();
            entry->setUuid(QUuid::createUuid());
            entry->setTitle(QString::fromUtf8(arabic ? item.ar : item.en));
            entry->setUsername(type == u"card" ? QString() : user);
            if (*item.site) {
                entry->setUrl(QStringLiteral("https://") + QString::fromLatin1(item.site));
            }
            if (type == u"card") {
                entry->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("card"));
                entry->attributes()->set(QStringLiteral("Cardholder name"), QStringLiteral("SARA KHALID"));
                entry->attributes()->set(QStringLiteral("Card number"), QStringLiteral("4000 0012 3456 4417"), true);
                entry->attributes()->set(QStringLiteral("Expiry date"), QStringLiteral("08/29"));
                entry->attributes()->set(QStringLiteral("Security code"), QStringLiteral("417"), true);
                entry->attributes()->set(QStringLiteral("PIN"), QStringLiteral("2046"), true);
            } else if (type == u"wifi") {
                entry->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("wifi"));
                entry->attributes()->set(QStringLiteral("Network name"), user);
                entry->attributes()->set(QStringLiteral("Security type"), QStringLiteral("WPA2"));
                entry->setUsername({});
                entry->setPassword(QStringLiteral("blue-lantern-42-river"));
            } else if (type == u"note") {
                entry->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("secure-note"));
                entry->setNotes(arabic ? QStringLiteral("العبّارة 8:30 من المرسى القديم.\nمفتاح الغرفة عند الاستقبال.")
                                       : QStringLiteral("Ferry at 8:30 from the old pier.\nRoom key is at the desk."));
            } else if (type == u"id") {
                entry->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("identity"));
                entry->attributes()->set(QStringLiteral("First name"), QStringLiteral("Sara"));
                entry->attributes()->set(QStringLiteral("Last name"), QStringLiteral("Khalid"));
                entry->attributes()->set(QStringLiteral("Email"), user);
                entry->attributes()->set(QStringLiteral("Phone"), QStringLiteral("0100 555 0142"));
                entry->attributes()->set(QStringLiteral("Address"),
                                         arabic ? QStringLiteral("12 شارع اللوتس، شقة 7، القاهرة")
                                                : QStringLiteral("12 Lotus Street, Flat 7, Cairo"));
                entry->setUsername({});
            } else {
                QString password;
                static const char alphabet[] = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789-!#%";
                for (int i = 0; i < 19; ++i) {
                    password.append(QChar::fromLatin1(alphabet[rng.bounded(int(sizeof(alphabet) - 1))]));
                }
                if (type == u"key") {
                    entry->attributes()->set(QStringLiteral("Qafl type"), QStringLiteral("api-key"));
                    entry->attributes()->set(QStringLiteral("Key ID"), QStringLiteral("KST-77120"));
                }
                entry->setPassword(flags.contains(u'r')   ? QStringLiteral("Orchard-Lamp-7719")
                                   : flags.contains(u'w') ? QStringLiteral("travel2019")
                                                          : password);
            }
            if (flags.contains(u'c')) {
                entry->attributes()->set(Totp::ATTRIBUTE_OTP,
                                         QStringLiteral("otpauth://totp/%1:sara?secret=JBSWY3DPEHPK3PXP&issuer=%1")
                                             .arg(QString::fromLatin1(item.id)),
                                         true);
            }
            if (flags.contains(u'p')) {
                entry->attributes()->set(EntryAttributes::KPEX_PASSKEY_USERNAME, user);
                entry->attributes()->set(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY, QString::fromLatin1(item.site));
                entry->attributes()->set(EntryAttributes::KPEX_PASSKEY_CREDENTIAL_ID, QStringLiteral("c2FtcGxl"), true);
                entry->attributes()->set(
                    EntryAttributes::KPEX_PASSKEY_PRIVATE_KEY_PEM, QStringLiteral("made-up sample, not a key"), true);
            }
            QStringList tags;
            if (flags.contains(u'f')) {
                tags.append(QStringLiteral("favorite"));
            }
            if (type == u"card" || flags.contains(u'h')) {
                tags.append(arabic ? QStringLiteral("مشترك") : QStringLiteral("shared"));
            }
            entry->setTags(tags.join(u','));
            entry->setGroup(groups.value(QString::fromLatin1(item.folder)));
            auto times = entry->timeInfo();
            times.setCreationTime(now.addDays(flags.contains(u'x') ? -900 : -40 - index));
            times.setLastModificationTime(now.addDays(flags.contains(u'x') ? -820 : -12 - index));
            times.setLastAccessTime(now.addSecs(-3600 * (index + 1)));
            if (flags.contains(u'e')) {
                times.setExpires(true);
                times.setExpiryTime(now.addDays(12));
            }
            entry->setTimeInfo(times);
            ++index;
        }
        return db;
    }

    // One item with something in every place an item can have.
    void fillEverything(Entry* entry, bool arabic)
    {
        entry->setUrl(QStringLiteral("http://lumen.example/login"));
        entry->setNotes(arabic ? QStringLiteral("أول مدرسة: الأورمان.\nأول حيوان أليف: مشمش.\nرقم الفرع 0217.")
                               : QStringLiteral("First school: Orman.\nFirst pet: Mishmish.\nThe branch number is 0217."));
        entry->setTags(arabic ? QStringLiteral("مشترك,سنوي") : QStringLiteral("shared,yearly"));
        auto* attributes = entry->attributes();
        attributes->set(arabic ? QStringLiteral("رقم العميل") : QStringLiteral("Customer number"), QStringLiteral("88 2041 7"));
        attributes->set(arabic ? QStringLiteral("كلمة الهاتف") : QStringLiteral("Phone password"),
                        QStringLiteral("mango-river-19"),
                        true);
        attributes->set(EntryAttributes::AdditionalUrlAttribute, QStringLiteral("https://app.lumen.example"));
        attributes->set(QStringLiteral("Recovery Codes"), QStringLiteral("[x] 4821-7730\n[ ] 1190-5562\n[ ] 7043-2218"), true);
        entry->attachments()->set(QStringLiteral("contract.pdf"), QByteArray(214000, 'q'));
        entry->attachments()->set(QStringLiteral("recovery-codes.txt"), QByteArrayLiteral("made up"));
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
        AutoType::createTestInstance(); // the machine that takes the pictures has nothing to type into
        QVERIFY(m_dir.isValid());
        QVERIFY(QDir().mkpath(outDir()));
        Config::createConfigFromFile(m_dir.filePath(QStringLiteral("keepassxc.ini")),
                                     m_dir.filePath(QStringLiteral("keepassxc-local.ini")));
        // "contrast" and "contrast-dark" are the two contrast themes of Windows.
        const auto theme = qEnvironmentVariable("QAFL_SCREENS_THEME", QStringLiteral("light"));
        const bool contrast = theme.startsWith(QStringLiteral("contrast"));
        config()->set(Config::GUI_ApplicationTheme, contrast ? QStringLiteral("auto") : theme);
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
        if (contrast) {
            QStandardPaths::setTestModeEnabled(true); // a contrast theme can only be asked for in tests
            Qafl::setSystemHighContrastForTesting(true, theme.endsWith(QStringLiteral("dark")));
        }
        QVERIFY(writeVault(makeLargeVault(), m_dir.filePath(QStringLiteral("large.kdbx"))));
        QVERIFY(writeVault(makeEmptyVault(), m_dir.filePath(QStringLiteral("empty.kdbx"))));
        QVERIFY(writeVault(makeSampleVault(arabic), m_dir.filePath(QStringLiteral("sample.kdbx"))));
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

    void sampleVault()
    {
        vaultScreens(QStringLiteral("sample"));
    }

    void largeVault()
    {
        vaultScreens(QStringLiteral("large"));
    }

    void emptyVault()
    {
        vaultScreens(QStringLiteral("empty"));
    }

    // One picture of every kind of item, and of what its page can open.
    void itemPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("items.kdbx"));
        {
            auto db = makeSampleVault(arabic);
            for (auto* entry : db->rootGroup()->entriesRecursive()) {
                if (entry->url() == QStringLiteral("https://lumen.example") && entry->hasTotp()) {
                    fillEverything(entry, arabic);
                }
            }
            QVERIFY(writeVault(db, path));
        }
        if (qEnvironmentVariable("QAFL_SCREENS_LIST") == QStringLiteral("columns")) {
            Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Columns);
        }
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(800);
        auto* database = window->findChild<DatabaseWidget*>();
        auto* view = window->findChild<EntryView*>();
        auto* preview = window->findChild<EntryPreviewWidget*>();
        QVERIFY(database && view && preview);
        const auto find = [&](const QString& english, const QString& inArabic) -> Entry* {
            for (auto* entry : database->database()->rootGroup()->entriesRecursive()) {
                if (entry->title() == (arabic ? inArabic : english)) {
                    return entry;
                }
            }
            return nullptr;
        };
        const auto press = [&](const QString& name) {
            auto* button = preview->findChild<QAbstractButton*>(name);
            if (button) {
                button->click();
                settle(120);
            }
            return button != nullptr;
        };
        struct Page
        {
            const char *name, *en, *ar;
        };
        static const Page pages[] = {{"login", "Noor Mail", "بريد النور"},
                                     {"everything", "Lumen Bank", "بنك لومن"},
                                     {"weak", "Tide Airlines", "طيران المد"},
                                     {"passkey", "Felucca Design", "فلوكة للتصميم"},
                                     {"card", "Lumen debit card", "بطاقة بنك لومن"},
                                     {"wifi", "Home Wi-Fi", "واي فاي البيت"},
                                     {"api-key", "Kestrel API key", "مفتاح كيستريل البرمجي"},
                                     {"identity", "Sara Khalid", "سارة خالد"},
                                     {"note", "Aswan trip notes", "ملاحظات رحلة أسوان"}};
        for (const auto& page : pages) {
            view->setCurrentEntry(find(QString::fromUtf8(page.en), QString::fromUtf8(page.ar)));
            settle(300);
            shot(window.get(), QStringLiteral("item-") + QLatin1String(page.name));
            if (QLatin1String(page.name) == QLatin1String("login")) {
                press(QStringLiteral("togglePasswordButton"));
                press(QStringLiteral("qaflCopyPassword"));
                shot(window.get(), QStringLiteral("item-login-copied"));
                if (auto* action = preview->findChild<QAction*>(QStringLiteral("qaflMoreLargeType"))) {
                    action->trigger();
                    settle(200);
                    shotOver(window.get(), QStringLiteral("item-large-type"));
                }
            } else if (QLatin1String(page.name) == QLatin1String("wifi")) {
                press(QStringLiteral("qaflWifiRow"));
                shotOver(window.get(), QStringLiteral("item-wifi-code"));
            }
        }
        view->setCurrentEntry(find(QStringLiteral("Lumen Bank"), QStringLiteral("بنك لومن")));
        settle(200);
        if (auto* scroll = preview->findChild<QScrollArea*>(QStringLiteral("entryGeneralWidgetScroll"))) {
            scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
        }
        shot(window.get(), QStringLiteral("item-everything-end"));
        window->resize(820, windowSize().height());
        settle(300);
        shot(window.get(), QStringLiteral("item-narrow"));
    }

    void editPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("edit.kdbx"));
        {
            auto db = makeSampleVault(arabic);
            for (auto* entry : db->rootGroup()->entriesRecursive()) {
                if (entry->url() == QStringLiteral("https://lumen.example") && entry->hasTotp()) {
                    fillEverything(entry, arabic);
                    entry->setExpires(true);
                    entry->setExpiryTime(QDateTime(QDate(2027, 6, 30), QTime(12, 0), Qt::UTC));
                    AutoTypeAssociations windows;
                    windows.add({QStringLiteral("Lumen*"), QString()});
                    entry->autoTypeAssociations()->copyDataFrom(&windows);
                }
            }
            QVERIFY(writeVault(db, path));
        }
        config()->set(Config::Browser_Enabled, true);
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(800);
        auto* database = window->findChild<DatabaseWidget*>();
        auto* view = window->findChild<EntryView*>();
        QVERIFY(database && view);
        const auto card = [&] { return window->findChild<QWidget*>(QStringLiteral("qaflEditCard")); };
        const auto press = [&](const QString& name) {
            auto* button = card() ? card()->findChild<QAbstractButton*>(name) : nullptr;
            if (button) {
                button->click();
                settle(150);
            }
            return button != nullptr;
        };
        const auto edit = [&](const QString& english, const QString& inArabic) {
            for (auto* entry : database->database()->rootGroup()->entriesRecursive()) {
                if (entry->title() == (arabic ? inArabic : english)) {
                    view->setCurrentEntry(entry);
                    settle(150);
                    database->switchToEntryEdit();
                    settle(250);
                    return;
                }
            }
        };
        struct Page
        {
            const char *name, *en, *ar;
        };
        static const Page pages[] = {{"login", "Noor Mail", "بريد النور"},
                                     {"card", "Lumen debit card", "بطاقة بنك لومن"},
                                     {"wifi", "Home Wi-Fi", "واي فاي البيت"},
                                     {"note", "Aswan trip notes", "ملاحظات رحلة أسوان"}};
        for (const auto& page : pages) {
            edit(QString::fromUtf8(page.en), QString::fromUtf8(page.ar));
            QVERIFY(card());
            shot(window.get(), QStringLiteral("edit-") + QLatin1String(page.name));
            press(QStringLiteral("qaflEditCancel"));
        }
        edit(QStringLiteral("Lumen Bank"), QStringLiteral("بنك لومن"));
        QVERIFY(card());
        shot(window.get(), QStringLiteral("edit-everything"));
        const auto folds = {"qaflEditCodeRow", "qaflEditPlaceRow", "qaflEditExtrasRow", "qaflEditFillingRow"};
        for (const auto* fold : folds) {
            press(QString::fromLatin1(fold));
            shot(window.get(), QStringLiteral("edit-") + QString::fromLatin1(fold).mid(8).chopped(3).toLower());
            if (auto* date = card()->findChild<QDateTimeEdit*>(QStringLiteral("qaflEditExpiryDate"));
                date && date->isVisible()) {
                QTest::mouseClick(date, Qt::LeftButton, {}, QPoint(date->width() - 12, date->height() / 2));
                settle(150);
                shotOver(window.get(), QStringLiteral("edit-calendar"));
            }
            press(QString::fromLatin1(fold));
        }
        if (auto* title = card()->findChild<QLineEdit*>(QStringLiteral("qaflEditUsername"))) {
            title->setText(QStringLiteral("sara.k"));
        }
        QTimer::singleShot(400, [&] {
            shotOver(window.get(), QStringLiteral("edit-unsaved"));
            if (auto* sheet = QApplication::activeModalWidget()) {
                sheet->close();
            }
        });
        press(QStringLiteral("qaflEditCancel"));
        press(QStringLiteral("qaflEditPicture"));
        settle(200);
        shotOver(window.get(), QStringLiteral("edit-picture"));
        if (auto* sheet = QApplication::activeModalWidget()) {
            sheet->close();
        }
        settle(100);
        window->resize(820, windowSize().height());
        settle(300);
        shot(window.get(), QStringLiteral("edit-narrow"));
    }

    // The search under the top bar, the list of commands, and the small window over other apps.
    void searchPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("search.kdbx"));
        {
            auto db = makeSampleVault(arabic);
            for (int i = 0; i < 3; ++i) {
                auto* entry = new Entry();
                entry->setUuid(QUuid::createUuid());
                entry->setTitle(arabic ? QString::fromUtf8("الحساب الطويل جدًا لبوابة خدمات الطلاب والخريجين في الجامعة الأهلية رقم %1").arg(i)
                                       : QStringLiteral("Averylong account of the students and graduates portal of the public university number %1").arg(i));
                entry->setUsername(QStringLiteral("a.very.long.user.name.that.does.not.fit.anywhere.at.all@students.university.example"));
                entry->setUrl(QStringLiteral("https://portal.students.and.graduates.university.example"));
                entry->setPassword(QStringLiteral("fixture"));
                entry->setGroup(db->rootGroup());
            }
            QVERIFY(writeVault(db, path));
        }
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(800);
        auto* field = window->findChild<QLineEdit*>(QStringLiteral("searchEdit"));
        auto* sheet = window->findChild<QWidget*>(QStringLiteral("qaflCommandPalette"));
        QVERIFY(field && sheet);
        const auto look = [&](const QString& typed, const char* name) {
            field->setFocus();
            field->setText(QStringLiteral("x"));
            field->setText(typed);
            settle(200);
            QVERIFY(sheet->isVisible());
            shotWith(window.get(), sheet, QStringLiteral("search-") + QLatin1String(name));
        };
        look({}, "empty");
        look(arabic ? QString::fromUtf8("لومن") : QStringLiteral("lumen"), "items");
        look(arabic ? QStringLiteral("g,lk") : QString::fromUtf8("معةثى"), "layout");
        look(arabic ? QString::fromUtf8("زرافة") : QStringLiteral("giraffe"), "nothing");
        look(arabic ? QString::fromUtf8("الطويل") : QStringLiteral("averylong"), "long");
        look(QString(60, QLatin1Char('w')), "longwords");
        look(QStringLiteral(">"), "commands");
        look(arabic ? QString::fromUtf8("نسخ") : QStringLiteral("copy"), "words");
        field->clear();
        QTest::keyClick(field, Qt::Key_Escape);
        settle(100);

        auto* quick = window->findChild<Qafl::QaflQuickAccess*>();
        QVERIFY(quick);
        const auto small = [&](const QString& typed, const char* name) {
            if (auto* search = quick->findChild<QLineEdit*>()) {
                search->setText(typed);
            }
            settle(200);
            shot(quick, QStringLiteral("quick-") + QLatin1String(name));
        };
        quick->showForWindowTitle(QStringLiteral("Lumen Bank - Google Chrome"));
        settle(200);
        small({}, "empty");
        small(arabic ? QString::fromUtf8("نور") : QStringLiteral("noor"), "items");
        small(arabic ? QStringLiteral("g,lk") : QString::fromUtf8("معةثى"), "layout");
        small(arabic ? QString::fromUtf8("زرافة") : QStringLiteral("giraffe"), "nothing");
        small(arabic ? QString::fromUtf8("الطويل") : QStringLiteral("averylong"), "long");
        small(QString(60, QLatin1Char('w')), "longwords");
        small(arabic ? QString::fromUtf8("لومن") : QStringLiteral("lumen"), "one");
        auto* typed = quick->findChild<QLineEdit*>();
        QTest::keyClick(typed, Qt::Key_Tab);
        settle(100);
        shot(quick, QStringLiteral("quick-actions"));
        QTest::keyClick(typed, Qt::Key_C, Qt::ControlModifier);
        settle(150);
        shot(quick, QStringLiteral("quick-copying"));
        settle(500);
        shot(quick, QStringLiteral("quick-copied"));
        if (qEnvironmentVariableIsSet("QAFL_SCREENS_FRAMES")) {
            // The bolt frame by frame: out, said again half way, and what happens when the panel goes.
            settle(2500);
            quick->showForWindowTitle(QStringLiteral("Lumen Bank - Google Chrome"));
            settle(200);
            typed->setText(arabic ? QString::fromUtf8("لومن") : QStringLiteral("lumen"));
            settle(100);
            QElapsedTimer clock;
            clock.start();
            QTest::keyClick(typed, Qt::Key_C, Qt::ControlModifier);
            bool again = false;
            while (clock.elapsed() < 2500 && quick->isVisible()) {
                shot(quick, QStringLiteral("frame-%1").arg(clock.elapsed(), 5, 10, QLatin1Char('0')));
                if (!again && clock.elapsed() > 180) {
                    again = true;
                    QTest::keyClick(typed, Qt::Key_B, Qt::ControlModifier);
                }
                settle(16);
            }
        }
        quick->hidePanel();
        for (auto* database : window->findChildren<DatabaseWidget*>()) {
            database->lock();
        }
        settle(400);
        quick->showForWindowTitle(QStringLiteral("Lumen Bank - Google Chrome"));
        settle(300);
        if (auto* question = QApplication::activeModalWidget()) {
            shot(question, QStringLiteral("quick-locked"));
            question->close();
        }
    }

    // The codes, Safety with each of its pins, and the guided change.
    void safetyPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("safety.kdbx"));
        QVERIFY(writeVault(makeSampleVault(arabic), path));
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(800);
        const auto press = [&](const char* name) {
            auto* button = window->findChild<QAbstractButton*>(QLatin1String(name));
            if (button) {
                button->click();
                settle(150);
            }
            return button != nullptr;
        };
        QVERIFY(press("qaflOneTimeCodes"));
        shot(window.get(), QStringLiteral("safety-codes"));
        auto* codes = window->findChild<QListView*>(QStringLiteral("qaflCodesList"));
        QVERIFY(codes);
        QTest::keyClick(codes, Qt::Key_Down);
        QTest::keyClick(codes, Qt::Key_Return);
        settle(30);
        shot(window.get(), QStringLiteral("safety-codes-copied"));

        QVERIFY(press("qaflSafetyCheck"));
        settle(700);
        shot(window.get(), QStringLiteral("safety-page"));
        for (const auto* pin : {"Leaked", "Reused", "Weak", "Ending", "SignIn", "Old"}) {
            press((QByteArray("qaflSafetyPin") + pin).constData());
            shot(window.get(), QStringLiteral("safety-pin-") + QLatin1String(pin));
        }
        press("qaflSafetyPinReused");
        auto* items = window->findChild<QListView*>(QStringLiteral("qaflRadarItems"));
        QVERIFY(items && items->isVisible());
        items->setFocus(Qt::TabFocusReason);
        QTest::keyClick(items, Qt::Key_Down);
        settle(50);
        shot(window.get(), QStringLiteral("safety-focus"));
        QTest::keyClick(items, Qt::Key_Space);
        settle(150);
        auto* change = window->findChild<QDialog*>(QStringLiteral("qaflChange"));
        QVERIFY(change && change->isVisible());
        shotWith(window.get(), change, QStringLiteral("safety-change"));
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "ignoreAddress");
        change->findChild<QPushButton*>(QStringLiteral("qaflChangeMain"))->click();
        settle(50);
        shotWith(window.get(), change, QStringLiteral("safety-change-left"));
        change->findChild<QPushButton*>(QStringLiteral("qaflChangeOther"))->click();
        change->findChild<QPushButton*>(QStringLiteral("qaflChangeOther"))->click();
        change->findChild<QPushButton*>(QStringLiteral("qaflChangeCopy"))->click();
        settle(50);
        shotWith(window.get(), change, QStringLiteral("safety-change-copied"));
        change->reject();
        settle(1200);
        shot(window.get(), QStringLiteral("safety-asks"));
        items->setCurrentIndex(items->model()->index(0, 0));
        QTest::keyClick(items, Qt::Key_Return);
        settle(150);
        shot(window.get(), QStringLiteral("safety-asks-item"));
        press("qaflAllItems");
        shot(window.get(), QStringLiteral("safety-asks-today"));
    }

    // Making a vault: each step as it opens, filled in, with everything unfolded, with something missing, and
    // what comes after.
    void newVaultPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto synced = m_dir.filePath(QStringLiteral("OneDrive"));
        QVERIFY(QDir().mkpath(synced));
        qputenv("OneDrive", synced.toUtf8());
        const auto away = qScopeGuard([] { qunsetenv("OneDrive"); });
        auto window = newWindow();
        settle(300);
        const auto step = [&](NewDatabaseWizard* wizard, const char* name) {
            settle(500); // the pins have dropped
            shotWith(window.get(), wizard, QStringLiteral("new-vault-") + QLatin1String(name));
        };
        const auto place = [](NewDatabaseWizard* wizard, int index) {
            wizard->findChild<QAbstractButton*>(QStringLiteral("qaflNewVaultPlace_%1").arg(index))->click();
        };
        QTimer::singleShot(200, this, [&] {
            auto* wizard = window->findChild<NewDatabaseWizard*>();
            QVERIFY(wizard);
            auto stopped = qScopeGuard([wizard] { wizard->reject(); });
            step(wizard, "1");
            auto* name = wizard->findChild<QLineEdit*>(QStringLiteral("databaseName"));
            name->setText(arabic ? QString::fromUtf8("خزنة البيت") : QStringLiteral("Home"));
            place(wizard, 2);
            step(wizard, "1-account");
            wizard->next();
            step(wizard, "1-missing");
            auto* provider = wizard->findChild<QComboBox*>(QStringLiteral("qaflNewVaultProvider"));
            provider->setCurrentIndex(2);
            wizard->findChild<QCheckBox*>(QStringLiteral("qaflNewVaultKeepCopy"))->setChecked(false);
            step(wizard, "1-server");
            place(wizard, 1);
            step(wizard, "1-filled");
            wizard->next();
            QCOMPARE(wizard->currentId(), 2);
            step(wizard, "2");
            const auto field = [&](const char* object) {
                return wizard->findChild<QWidget*>(QLatin1String(object))->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
            };
            field("enterPasswordEdit")->setText(QStringLiteral("lantern48"));
            step(wizard, "2-weak");
            field("enterPasswordEdit")->setText(QStringLiteral("river lantern maple window"));
            step(wizard, "2-almost");
            wizard->findChild<QPushButton*>(QStringLiteral("qaflSuggestPassword"))->click();
            field("enterPasswordEdit")->setText(QStringLiteral("felucca mango window seven canyon orbit"));
            step(wizard, "2-suggested");
            field("repeatPasswordEdit")->setText(QStringLiteral("felucca mango windw"));
            step(wizard, "2-other");
            wizard->findChild<QAbstractButton*>(QStringLiteral("qaflNewVaultAdvanced"))->click();
            step(wizard, "2-advanced");
            wizard->findChild<QAbstractButton*>(QStringLiteral("qaflNewVaultAdvanced"))->click();
            field("repeatPasswordEdit")->setText(field("enterPasswordEdit")->text());
            step(wizard, "2-filled");
            stopped.dismiss();
            wizard->accept();
        });
        auto* tabs = window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs->newDatabase());
        settle(600);
        auto* ready = window->findChild<QDialog*>(QStringLiteral("qaflVaultReady"));
        QVERIFY(ready);
        shotWith(window.get(), ready, QStringLiteral("new-vault-ready"));
        ready->accept();
        settle(300);
        shot(window.get(), QStringLiteral("new-vault-open"));
    }

    // The door when the file is the trouble and not the password.
    void doorTrouble()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto folder = QDir(m_dir.filePath(QStringLiteral("Work")));
        QVERIFY(QDir().mkpath(folder.path()));
        const auto vault = folder.filePath(arabic ? QString::fromUtf8("العمل القديم.kdbx") : QStringLiteral("Old work.kdbx"));
        const auto backup = QString(vault).replace(QStringLiteral(".kdbx"), QStringLiteral(".old.kdbx"));
        QVERIFY(writeVault(makeSampleVault(arabic), backup));
        const auto damage = [&] {
            QVERIFY(QFile::exists(vault) || QFile::copy(backup, vault));
            QFile file(vault);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.seek(file.size() / 2) && file.write(QByteArray(64, 'x')) == 64);
        };
        auto window = newWindow();
        window->openDatabase(vault);
        settle(700);
        shot(window.get(), QStringLiteral("trouble-moved"));
        auto* tabs = window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs->closeDatabaseTab(0));
        window->openDatabase(m_dir.filePath(QStringLiteral("Unplugged/Private/Old work.kdbx")));
        settle(700);
        shot(window.get(), QStringLiteral("trouble-unplugged"));
        QVERIFY(tabs->closeDatabaseTab(0));

        damage();
        const auto open = [&](const char* password) {
            window->openDatabase(vault, QString::fromLatin1(password));
            auto* sentence = tabs->currentDatabaseWidget()->findChild<QLabel*>(QStringLiteral("qaflDoorTroubleSentence"));
            QTRY_VERIFY(sentence->isVisible());
        };
        open(VaultPassword);
        shot(window.get(), QStringLiteral("trouble-looking"));
        auto* main = tabs->currentDatabaseWidget()->findChild<QPushButton*>(QStringLiteral("qaflDoorTroubleMain"));
        QTRY_VERIFY_WITH_TIMEOUT(main->isVisible(), 20000);
        settle(700);
        shot(window.get(), QStringLiteral("trouble-backup"));
        main->click();
        QTRY_VERIFY_WITH_TIMEOUT(!tabs->currentDatabaseWidget()->isLocked(), 20000);
        settle(900);
        shot(window.get(), QStringLiteral("trouble-restored"));
        QVERIFY(tabs->closeDatabaseTab(0));

        damage();
        QVERIFY(QFile::remove(backup));
        for (const auto& aside : folder.entryInfoList({QStringLiteral("*-damaged-*")})) {
            QVERIFY(QFile::remove(aside.filePath()));
        }
        open(VaultPassword);
        settle(1500);
        shot(window.get(), QStringLiteral("trouble-no-backup"));
        QVERIFY(tabs->closeDatabaseTab(0));
    }

    // What no other round of pictures shows: the browser page, folders and more than one item.
    void otherPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("other.kdbx"));
        QVERIFY(writeVault(makeSampleVault(arabic), path));
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(800);

        auto* tabs = window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs && tabs->currentDatabaseWidget());
        auto* vault = tabs->currentDatabaseWidget();
        auto* tray = Qafl::Tray::makeMenu(window.get());
        tray->popup(window->mapToGlobal(QPoint(480, 300)));
        settle(200);
        shotWith(window.get(), tray, QStringLiteral("other-tray"));
        tray->close();
        delete tray;
        Qafl::Passkeys::open(vault);
        settle(300);
        auto* passkeys = QApplication::activeModalWidget();
        QVERIFY(passkeys);
        shotWith(window.get(), passkeys, QStringLiteral("other-passkeys"));
        passkeys->close();
        settle(100);

        if (auto* all = window->findChild<QAbstractButton*>(QStringLiteral("qaflAllItems"))) {
            all->click();
        }
        vault->entryView()->setFocus();
        QTest::keyClick(vault->entryView(), Qt::Key_A, Qt::ControlModifier);
        settle(200);
        shot(window.get(), QStringLiteral("other-many"));
        for (const auto* name : {"qaflBulkMove", "qaflBulkTag"}) {
            auto* row = window->findChild<Qafl::ListRow*>(QLatin1String(name));
            QVERIFY(row);
            QTimer::singleShot(400, this, [this, &window, name] {
                auto* sheet = QApplication::activeModalWidget();
                QVERIFY(sheet);
                shotWith(window.get(), sheet, QStringLiteral("other-") + QLatin1String(name));
                sheet->close();
            });
            row->click();
        }

        config()->set(Config::Browser_Enabled, true);
        vault->groupView()->setCurrentGroup(vault->database()->rootGroup()->children().at(1));
        vault->switchToGroupEdit();
        settle(300);
        auto* folder = QApplication::activeModalWidget();
        QVERIFY(folder);
        shotWith(window.get(), folder, QStringLiteral("other-folder"));
        folder->findChild<QAbstractButton*>(QStringLiteral("qaflFolderMore"))->click();
        settle(100);
        shotWith(window.get(), folder, QStringLiteral("other-folder-more"));
        if (auto* scroll = folder->findChild<QScrollArea*>()) {
            scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
            settle(100);
            shotWith(window.get(), folder, QStringLiteral("other-folder-more-end"));
        }
        folder->findChild<QAbstractButton*>(QStringLiteral("qaflFolderMore"))->click();
        settle(100);
        shotWith(window.get(), folder, QStringLiteral("other-folder-again"));
        folder->findChild<QAbstractButton*>(QStringLiteral("qaflFolderShare"))->click();
        settle(100);
        shotWith(window.get(), QApplication::activeModalWidget(), QStringLiteral("other-folder-share"));
        QApplication::activeModalWidget()->close();
        folder->close();
    }

    // Taking a delete back: one item, several, a folder, and what the logo says afterwards.
    void undoPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("undo.kdbx"));
        QVERIFY(writeVault(makeSampleVault(arabic), path));
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(800);
        auto* vault = window->findChild<DatabaseTabWidget*>()->currentDatabaseWidget();
        auto* island = window->findChild<Qafl::Shell::Island*>(QStringLiteral("qaflIsland"));
        QVERIFY(vault && island);
        if (auto* all = window->findChild<QAbstractButton*>(QStringLiteral("qaflAllItems"))) {
            all->click();
        }
        vault->entryView()->setFocus();
        vault->entryView()->setCurrentEntry(vault->entryView()->entryFromIndex(vault->entryView()->model()->index(2, 0)));
        settle(200);
        shot(window.get(), QStringLiteral("undo-before"));
        vault->deleteEntries(vault->entryView()->selectedEntries(), false);
        settle(500);
        shot(window.get(), QStringLiteral("undo-one"));
        QVERIFY(island->handlePress());
        settle(500);
        shot(window.get(), QStringLiteral("undo-back"));
        for (const int count : {2, 3, 14}) {
            QList<Entry*> some;
            for (auto* entry : vault->database()->rootGroup()->entriesRecursive()) {
                if (!entry->isRecycled() && some.size() < count) {
                    some << entry;
                }
            }
            vault->deleteEntries(some, false);
            settle(500);
            shot(window.get(), QStringLiteral("undo-many-%1").arg(count));
            QVERIFY(island->handlePress());
            settle(300);
        }
    }

    // The pins while they move: frame by frame, for a look at how one moment replaces another.
    void safetyMotion()
    {
        Qafl::Motion::setEnabledOverride(true);
        const auto restore = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
        const auto db = QSharedPointer<Database>::create();
        const auto add = [&db](const QString& title, const QString& password) {
            auto* entry = new Entry();
            entry->setUuid(QUuid::createUuid());
            entry->setTitle(title);
            entry->setPassword(password);
            entry->setGroup(db->rootGroup());
            return entry;
        };
        auto* weak = add(QStringLiteral("Weak"), QStringLiteral("password"));
        add(QStringLiteral("Strong"), QStringLiteral("Zq7!vR2#mK9$tL4@xW8&nP5^"));
        Qafl::Watchtower::Widget page;
        page.resize(760, 560);
        page.load(db);
        page.show();
        auto* pins = page.findChild<Qafl::Watchtower::Pins*>();
        QTRY_VERIFY(page.isLoaded());
        const auto film = [&](const char* name, int frames) {
            QList<QPair<qint64, QPixmap>> taken;
            QElapsedTimer clock;
            clock.start();
            for (int i = 0; i < frames; ++i) {
                taken.append({clock.elapsed(), pins->grab()});
                settle(16);
            }
            for (int i = 0; i < taken.size(); ++i) {
                taken.at(i).second.save(
                    QDir(outDir()).filePath(prefix()
                                            + QStringLiteral("motion-%1-%2-%3ms.png")
                                                  .arg(QLatin1String(name))
                                                  .arg(i, 2, 10, QLatin1Char('0'))
                                                  .arg(taken.at(i).first, 4, 10, QLatin1Char('0'))));
            }
        };
        settle(400);
        weak->setPassword(QStringLiteral("Bq7!vR2#mK9$tL4@xW8&nP5^"));
        QTRY_VERIFY(pins->isMoving());
        film("close", 24);
        QTRY_VERIFY(!pins->isMoving());
        weak->setPassword(QStringLiteral("password"));
        QTRY_VERIFY(pins->isMoving());
        film("open", 14);
        QTRY_VERIFY(!pins->isMoving());
        weak->setPassword(QStringLiteral("Bq7!vR2#mK9$tL4@xW8&nP5^"));
        QTRY_VERIFY(pins->bolt() > 0.4);
        weak->setPassword(QStringLiteral("password"));
        Qafl::Watchtower::Analysis::forDatabase(db.data())->request(true);
        film("turn", 24);
    }

    // The window under "New", empty, searched, and with a pasted message of every kind.
    void newItemPages()
    {
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("new.kdbx"));
        QVERIFY(writeVault(makeSampleVault(arabic), path));
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(800);
        auto* button = window->findChild<QToolButton*>(QStringLiteral("qaflListNewItem"));
        auto* picker = button->findChild<QWidget*>(QStringLiteral("qaflNewItemPicker"));
        auto* field = picker->findChild<QLineEdit*>(QStringLiteral("qaflNewItemSearch"));
        QVERIFY(button && picker && field);
        const auto look = [&](const char* name, const QString& text) {
            button->click();
            settle(150);
            field->setText(text);
            settle(150);
            shotWith(window.get(), picker, QStringLiteral("new-") + QLatin1String(name));
        };
        look("0-empty", {});
        picker->findChild<QAbstractButton*>(QStringLiteral("qaflNewItemMore"))->click();
        settle(100);
        shotWith(window.get(), picker, QStringLiteral("new-1-more"));
        look("2-search", arabic ? QStringLiteral("بطا") : QStringLiteral("ca"));
        look("3-website", QStringLiteral("accounts.cedar.example"));
        look("4-nothing", QStringLiteral("zzz"));
        look("5-login",
             arabic ? QStringLiteral("أهلًا سارة\nالموقع: https://portal.cedar.example/login\nاسم المستخدم: sara.khalid\n"
                                     "كلمة المرور: Tr!p-4Kx9-moon\nنراكِ يوم الاثنين الساعة 9 عند البوابة الرئيسية")
                    : QStringLiteral("Hi Sara,\nSign in at https://portal.cedar.example/login\nUsername: sara.khalid\n"
                                     "Password: Tr!p-4Kx9-moon\nSee you on Monday at 9 by the main gate"));
        if (auto* eye = picker->findChild<QToolButton*>(QStringLiteral("qaflNewItemEye")); eye && eye->isVisible()) {
            eye->click();
            settle(100);
            shotWith(window.get(), picker, QStringLiteral("new-5-login-seen"));
        }
        look("6-wifi", QStringLiteral("WIFI:T:WPA;S:Lotus Guest;P:tea with mint;;"));
        look("7-card", QStringLiteral("Sara Khalid\n4111 1111 1111 1111\n08/29\nCVV: 123"));
        look("8-note", arabic ? QStringLiteral("رقم الخزانة في النادي\nالدور الثاني، يسار السلم") : QStringLiteral("Locker at the club\nSecond floor, left of the stairs"));
        look("9-long", QStringLiteral("Username: sara\nPassword: a1b2c3d4\n") + QStringLiteral("One more line about the account and what it is for\n").repeated(40));
        look("5-login",
             arabic ? QStringLiteral("الموقع: portal.cedar.example\nاسم المستخدم: sara.khalid\nكلمة المرور: Tr!p-4Kx9-moon")
                    : QStringLiteral("Site: portal.cedar.example\nUsername: sara.khalid\nPassword: Tr!p-4Kx9-moon"));
        picker->findChild<QPushButton*>(QStringLiteral("qaflNewItemMake"))->click();
        settle(400);
        shot(window.get(), QStringLiteral("new-made"));
    }

    // The logo while it speaks: one message arriving, one over another, one leaving, and one cut short.
    void logoMotion()
    {
        Qafl::Motion::setEnabledOverride(true);
        const auto restore = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
        const bool arabic = qEnvironmentVariable("QAFL_SCREENS_LANG") == QStringLiteral("ar");
        const auto path = m_dir.filePath(QStringLiteral("logo.kdbx"));
        QVERIFY(writeVault(makeSampleVault(arabic), path));
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(1500);
        auto* vault = window->findChild<DatabaseTabWidget*>()->currentDatabaseWidget();
        auto* island = window->findChild<Qafl::Shell::Island*>(QStringLiteral("qaflIsland"));
        QVERIFY(vault && island);
        const auto film = [&](const char* name, int frames) {
            QList<QPair<qint64, QPixmap>> taken;
            QElapsedTimer clock;
            clock.start();
            for (int i = 0; i < frames; ++i) {
                taken.append({clock.elapsed(), island->grab()});
                settle(16);
            }
            for (int i = 0; i < taken.size(); ++i) {
                taken.at(i).second.save(
                    QDir(outDir()).filePath(prefix()
                                            + QStringLiteral("logo-%1-%2-%3ms.png")
                                                  .arg(QLatin1String(name))
                                                  .arg(i, 2, 10, QLatin1Char('0'))
                                                  .arg(taken.at(i).first, 4, 10, QLatin1Char('0'))));
            }
        };
        const auto remove = [&] {
            for (auto* entry : vault->database()->rootGroup()->entriesRecursive()) {
                if (!entry->isRecycled()) {
                    vault->deleteEntries({entry}, false);
                    return;
                }
            }
        };
        remove();
        film("1-says", 22);
        QVERIFY(island->handlePress());
        film("2-undone", 22);
        settle(2000);
        film("3-leaves", 8);
        remove();
        settle(60);
        QVERIFY(island->handlePress());
        film("4-cut-short", 22);
    }

    // Hundreds of items with long names in both languages, for rows and cards that run out of room.
    void safetyFull()
    {
        const auto db = QSharedPointer<Database>::create();
        const QStringList names = {QStringLiteral("The Extraordinarily Long Name of a Regional Savings Bank and Trust"),
                                   QStringLiteral("حساب الجمعية التعاونية للإسكان والتعمير فرع المحلة الكبرى الرئيسي"),
                                   QStringLiteral("GitHub"),
                                   QStringLiteral("بريد")};
        for (int i = 0; i < 320; ++i) {
            auto* entry = new Entry();
            entry->setUuid(QUuid::createUuid());
            entry->setTitle(names.at(i % names.size()) + QStringLiteral(" %1").arg(i));
            entry->setUsername(i % 3 ? QStringLiteral("a.very.long.address.for.one.person@subdomain.example.com")
                                     : QStringLiteral("سارة"));
            entry->setPassword(i % 2 ? QStringLiteral("password%1").arg(i % 40)
                                     : QStringLiteral("Zq7!vR2#mK9$tL4@xW8&nP5^%1").arg(i));
            entry->setUrl(QStringLiteral("https://accounts.long-company-name-%1.example.com/login").arg(i));
            if (i % 5 == 0) {
                entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"), i % 25 ? 6 : 8, i % 15 ? 30 : 60));
            }
            entry->setGroup(db->rootGroup());
        }
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QString::fromLatin1(VaultPassword)));
        db->setKey(key);
        const auto path = m_dir.filePath(QStringLiteral("full.kdbx"));
        QVERIFY(writeVault(db, path));
        auto window = newWindow();
        window->openDatabase(path, QString::fromLatin1(VaultPassword));
        settle(900);
        window->findChild<QAbstractButton*>(QStringLiteral("qaflOneTimeCodes"))->click();
        settle(150);
        shot(window.get(), QStringLiteral("safety-full-codes"));
        window->findChild<QAbstractButton*>(QStringLiteral("qaflSafetyCheck"))->click();
        settle(900);
        shot(window.get(), QStringLiteral("safety-full"));
        auto* items = window->findChild<QListView*>(QStringLiteral("qaflRadarItems"));
        QVERIFY(items && items->isVisible());
        items->setFocus(Qt::TabFocusReason);
        QTest::keyClick(items, Qt::Key_Down);
        settle(50);
        shot(window.get(), QStringLiteral("safety-full-focus"));
        QTest::keyClick(items, Qt::Key_Space);
        settle(150);
        auto* change = window->findChild<QDialog*>(QStringLiteral("qaflChange"));
        QVERIFY(change && change->isVisible());
        shotWith(window.get(), change, QStringLiteral("safety-full-change"));
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "ignoreAddress");
        change->findChild<QPushButton*>(QStringLiteral("qaflChangeMain"))->click();
        change->reject();
        settle(200);
        shot(window.get(), QStringLiteral("safety-full-asks"));
    }

    // A vault where every pin is home, and one with nothing in it.
    void safetyClosed()
    {
        const auto look = [&](const QSharedPointer<Database>& db, const char* name) {
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(QString::fromLatin1(VaultPassword)));
            db->setKey(key);
            const auto path = m_dir.filePath(QLatin1String(name) + QStringLiteral(".kdbx"));
            QVERIFY(writeVault(db, path));
            auto window = newWindow();
            window->openDatabase(path, QString::fromLatin1(VaultPassword));
            settle(900);
            auto* safety = window->findChild<QAbstractButton*>(QStringLiteral("qaflSafetyCheck"));
            QVERIFY(safety);
            safety->click();
            settle(700);
            shot(window.get(), QStringLiteral("safety-") + QLatin1String(name));
            if (auto* codes = window->findChild<QAbstractButton*>(QStringLiteral("qaflOneTimeCodes"))) {
                codes->click();
                settle(100);
                shot(window.get(), QStringLiteral("safety-") + QLatin1String(name) + QStringLiteral("-codes"));
            }
        };
        const auto strong = QSharedPointer<Database>::create();
        for (int i = 0; i < 3; ++i) {
            auto* entry = new Entry();
            entry->setUuid(QUuid::createUuid());
            entry->setTitle(QStringLiteral("Quartz %1").arg(i));
            entry->setUsername(QStringLiteral("sara"));
            entry->setPassword(QStringLiteral("Zq7!vR2#mK9$tL4@xW8&nP5^%1").arg(i));
            entry->setGroup(strong->rootGroup());
        }
        look(strong, "closed");
        look(QSharedPointer<Database>::create(), "nothing");
    }

    // Settings as people meet it: over an open vault, page by page, on screen and in full.
    void settingsPages()
    {
        auto window = newWindow();
        window->openDatabase(m_dir.filePath(QStringLiteral("sample.kdbx")), QString::fromLatin1(VaultPassword));
        settle(600);
        window->findChild<QAction*>(QStringLiteral("actionSettings"))->trigger();
        settle(300);
        auto* settings = window->findChild<ApplicationSettingsWidget*>(QStringLiteral("settingsWidget"));
        QVERIFY(settings && settings->isVisible());
        everyPage(window.get(), settings, QStringLiteral("settings"));
        settings->findChild<QListWidget*>(QStringLiteral("categoryList"))->setCurrentRow(6);
        int opened = 0;
        for (auto* more : settings->findChildren<QAbstractButton*>(QStringLiteral("qaflAdvancedMoreRow"))) {
            more->click();
            settle(150);
            shot(window.get(), QStringLiteral("settings-more-%1").arg(opened++));
            settings->findChild<QAbstractButton*>(QStringLiteral("qaflAdvancedBackButton"))->click();
        }
        auto* search = settings->findChild<QLineEdit*>(QStringLiteral("qaflSettingsSearch"));
        for (const auto& [name, words] : {std::pair{"password", tr("password")}, {"nothing", QStringLiteral("zzzz")}}) {
            search->setText(words);
            settle(250);
            shot(window.get(), QStringLiteral("settings-search-%1").arg(QLatin1String(name)));
        }
    }

    // What the vault's file says about itself before it is open.
    void doorWithItsOwnLook()
    {
        struct Look
        {
            const char* name;
            QString title;
            const char* color;
            int icon;
        };
        const Look looks[] = {
            {"both", QStringLiteral("Family"), "#8855cc", 3},
            {"color", QStringLiteral("خزنة العيلة والبيت"), "#f0d040", -1},
            {"icon", QStringLiteral("A vault with a name that is much too long for one line of any window"), "", 12},
            {"none", {}, "", -1},
        };
        for (const auto& look : looks) {
            auto db = makeEmptyVault();
            db->setPublicName(look.title);
            db->setPublicColor(QString::fromLatin1(look.color));
            db->setPublicIcon(look.icon);
            const auto path = m_dir.filePath(QStringLiteral("own-look-%1.kdbx").arg(QLatin1String(look.name)));
            QVERIFY(db->saveAs(path));
            auto window = newWindow();
            window->openDatabase(path);
            settle(600);
            shot(window.get(), QStringLiteral("door-own-look-%1").arg(QLatin1String(look.name)));
        }
    }

    // The settings that belong to one vault.
    void vaultSettingsPages()
    {
        auto window = newWindow();
        window->openDatabase(m_dir.filePath(QStringLiteral("sample.kdbx")), QString::fromLatin1(VaultPassword));
        settle(600);
        window->findChild<QAction*>(QStringLiteral("actionDatabaseSettings"))->trigger();
        settle(300);
        auto* settings = window->findChild<DatabaseSettingsDialog*>();
        QVERIFY(settings && settings->isVisible());
        everyPage(window.get(), settings, QStringLiteral("vault-settings"));
        auto* list = settings->findChild<QListWidget*>(QStringLiteral("categoryList"));
        list->setCurrentRow(1);
        settle(50);
        settings->findChild<PasswordEditWidget*>()->findChild<QPushButton*>(QStringLiteral("changeButton"))->click();
        settle(150);
        shot(window.get(), QStringLiteral("vault-settings-password"));
        settings->findChild<PasswordEditWidget*>()->findChild<QPushButton*>(QStringLiteral("cancelButton"))->click();
        settings->findChild<KeyFileEditWidget*>()->findChild<QPushButton*>(QStringLiteral("addButton"))->click();
        settle(150);
        shot(window.get(), QStringLiteral("vault-settings-keyfile"));
        settings->findChild<KeyFileEditWidget*>()->findChild<QPushButton*>(QStringLiteral("cancelButton"))->click();
        auto* time = settings->findChild<QComboBox*>(QStringLiteral("qaflVaultOpeningTime"));
        time->setCurrentIndex(time->count() - 1);
        settle(150);
        shot(window.get(), QStringLiteral("vault-settings-numbers"));
        list->setCurrentRow(2);
        for (const auto* row : {"qaflVaultCommands", "qaflVaultSecretService"}) {
            if (auto* folded = settings->findChild<QAbstractButton*>(QLatin1String(row))) {
                folded->click();
            }
        }
        settle(150);
        everyPage(window.get(), settings, QStringLiteral("vault-settings-open"));
        QTimer::singleShot(300, window.get(), [&] {
            shot(window.get(), QStringLiteral("vault-settings-leave"));
            if (auto* question = QApplication::activeModalWidget()) {
                shot(question, QStringLiteral("vault-settings-leave-question"));
                static_cast<QDialog*>(question)->reject();
            }
        });
        settings->findChild<QAbstractButton*>(QStringLiteral("qaflVaultSettingsBack"))->click();
    }

public slots:
    void ignoreAddress(const QUrl&)
    {
    }

private:
    void everyPage(QWidget* window, QWidget* dialog, const QString& name)
    {
        auto* list = dialog->findChild<QListWidget*>(QStringLiteral("categoryList"));
        auto* stack = dialog->findChild<QStackedWidget*>(QStringLiteral("stackedWidget"));
        for (int i = 0; i < list->count(); ++i) {
            list->setCurrentRow(i);
            settle(120);
            const auto page = QStringLiteral("%1-%2").arg(name).arg(i, 2, 10, QLatin1Char('0'));
            shot(window, page);
            const auto* scroll = qobject_cast<QScrollArea*>(stack->currentWidget());
            if (scroll && scroll->widget()) {
                QPixmap whole(scroll->widget()->size() * scroll->devicePixelRatioF());
                whole.setDevicePixelRatio(scroll->devicePixelRatioF());
                whole.fill(QColor(Qafl::current().bgSurface));
                scroll->widget()->render(&whole, {}, {}, QWidget::DrawChildren);
                whole.save(QDir(outDir()).filePath(prefix() + page + QStringLiteral("-full.png")));
            }
        }
    }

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
        click("qaflAllItems");
        settle(900);
        shot(window.get(), vault + QStringLiteral("-today"));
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
                if (click("qaflSelectSeveral")) {
                    for (const int row : {1, 2, 4}) {
                        view->selectionModel()->select(view->model()->index(row, 0),
                                                       QItemSelectionModel::Select | QItemSelectionModel::Rows);
                    }
                    settle(200);
                    shot(window.get(), vault + QStringLiteral("-select-several"));
                    click("qaflSelectSeveral");
                }
            }
        }
        for (const auto* name : {"qaflTypeFilter"}) {
            if (auto* button = window->findChild<QAbstractButton*>(QLatin1String(name))) {
                QTimer::singleShot(150, this, [this, vault, name] {
                    if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                        shot(menu, vault + QStringLiteral("-menu-") + QLatin1String(name));
                        menu->close();
                    }
                });
                button->click();
                settle(300);
            }
        }
        if (click("qaflListNewItem")) {
            if (auto* picker = QApplication::activePopupWidget()) {
                shotWith(window.get(), picker, vault + QStringLiteral("-new-item"));
            }
            QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : window.get(), Qt::Key_Escape);
            settle();
        }
        click("qaflSafetyCheck");
        settle(1200);
        shot(window.get(), vault + QStringLiteral("-safety-check"));
        click("qaflOneTimeCodes");
        shot(window.get(), vault + QStringLiteral("-one-time-codes"));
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
        // The narrow window: the sidebar is icons only.
        window->resize(820, windowSize().height());
        settle(300);
        shot(window.get(), vault + QStringLiteral("-narrow"));
        window->resize(windowSize());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Columns);
        settle(300);
        shot(window.get(), vault + QStringLiteral("-columns"));
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        settle(200);
    }

    // The window with the small window that is open over it, and closes that one.
    void shotOver(QWidget* window, const QString& name)
    {
        auto* over = QApplication::activePopupWidget() ? QApplication::activePopupWidget()
                                                       : QApplication::activeModalWidget();
        if (!over) {
            qWarning("no small window is open for %s", qPrintable(name));
            return;
        }
        auto picture = window->grab();
        QPainter painter(&picture);
        painter.drawPixmap(over->mapToGlobal(QPoint()) - window->mapToGlobal(QPoint()), over->grab());
        painter.end();
        picture.save(QDir(outDir()).filePath(prefix() + name + QStringLiteral(".png")));
        over->close();
        settle(100);
    }

    // The window with another of ours over it, as the screen shows them.
    void shotWith(QWidget* window, QWidget* over, const QString& name)
    {
        auto picture = window->grab();
        QPainter painter(&picture);
        painter.drawPixmap(over->mapToGlobal(QPoint()) - window->mapToGlobal(QPoint()), over->grab());
        painter.end();
        picture.save(QDir(outDir()).filePath(prefix() + name + QStringLiteral(".png")));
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
