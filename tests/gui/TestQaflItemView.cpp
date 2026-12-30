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

// The item view shows only fields that have a value, the website as a clean domain, and the
// vault switcher keeps a long sync status readable.

#include "config-keepassx-tests.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryModel.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/widgets/ElidedLabel.h"
#include "core/Totp.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflScreenshotFont.h"

#include <QApplication>
#include <QDir>
#include <QFontMetrics>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QLayout>
#include <QLocale>
#include <QPushButton>
#include <QStandardPaths>
#include <QScopeGuard>
#include <QTreeView>
#include <QHeaderView>
#include <QTemporaryDir>
#include <QImage>
#include <QTest>
#include <QStackedWidget>
#include <QToolButton>

#include <memory>

namespace
{
    Entry* addEntry(Group* group, const QString& title, const QString& username, const QString& password, const QString& url)
    {
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setPassword(password);
        entry->setUrl(url);
        entry->setGroup(group);
        return entry;
    }
} // namespace

class TestQaflItemView final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath(QStringLiteral("keepassxc.ini")),
                                     m_configDir.filePath(QStringLiteral("keepassxc-local.ini")));
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::AllItems);
        kpxcApp->bootstrap(QStringLiteral("en_US"));
        kpxcApp->applyTheme();
        QVERIFY(Qafl::isActive());

        m_window = std::make_unique<MainWindow>();
        m_window->resize(1280, 800);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

        m_db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("test-master-password")));
        m_db->setKey(key);
        m_db->metadata()->setName(QStringLiteral("Item view vault"));
        auto* root = m_db->rootGroup();
        m_full = addEntry(root,
                          QStringLiteral("A GitHub"),
                          QStringLiteral("sherif@example.com"),
                          QStringLiteral("correct horse battery staple"),
                          QStringLiteral("https://github.com/sessions/verified-device"));
        m_noPassword = addEntry(root,
                                QStringLiteral("B Forum"),
                                QStringLiteral("sherif"),
                                QString(),
                                QStringLiteral("https://www.forum.example.org/login?next=%2Fhome"));
        m_onlyPassword = addEntry(root, QStringLiteral("C Router"), QString(), QStringLiteral("s3cret-value"), QString());
        m_localPath = addEntry(root,
                               QStringLiteral("D Script"),
                               QStringLiteral("admin"),
                               QStringLiteral("another-secret"),
                               QStringLiteral("cmd://notepad.exe"));
        m_untitled = addEntry(root, QString(), QStringLiteral("nameless@example.com"), QStringLiteral("untitled-secret"), QString());
        m_plainHttp = addEntry(root,
                               QStringLiteral("E Shop"),
                               QStringLiteral("buyer"),
                               QStringLiteral("shop-secret"),
                               QStringLiteral("http://shop.example.net/account"));
        m_code = addEntry(root,
                          QStringLiteral("F Mail"),
                          QStringLiteral("mail"),
                          QStringLiteral("mail-secret"),
                          QStringLiteral("https://mail.example.net"));
        m_code->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"), 6, 86400));
        m_db->markAsClean();

        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        m_vault = new DatabaseWidget(m_db, tabs);
        tabs->addDatabaseTab(m_vault);
        auto* all = m_vault->findChild<QToolButton*>(QStringLiteral("qaflAllItems"));
        QVERIFY(all);
        all->click();
        QCoreApplication::processEvents();
    }

    void testEmptyFieldsAreHidden()
    {
        select(m_onlyPassword);
        QVERIFY(!visible("qaflUsernameRow"));
        QVERIFY(visible("qaflPasswordRow"));
        QVERIFY(!visible("qaflNoPasswordRow"));
        QVERIFY(!visible("qaflWebsiteBlock"));

        select(m_noPassword);
        QVERIFY(visible("qaflUsernameRow"));
        QVERIFY(!visible("qaflPasswordRow"));
        QVERIFY2(visible("qaflNoPasswordRow"), "a login without a password offers one Add password link");
        auto* add = m_vault->findChild<QPushButton*>(QStringLiteral("qaflNoPasswordBtn"));
        QVERIFY(add);
        QCOMPARE(add->text(), QStringLiteral("Add password"));

        select(m_full);
        QVERIFY(visible("qaflUsernameRow"));
        QVERIFY(visible("qaflPasswordRow"));
        QVERIFY(!visible("qaflNoPasswordRow"));
    }

    // "179 312" must never read "312 179" when the window runs right to left: the code draws the same
    // picture in both directions.
    void testCodeReadsLeftToRightInArabic()
    {
        QVERIFY(m_code->hasValidTotp());
        const auto cleanUp = qScopeGuard([&] {
            QApplication::setLayoutDirection(Qt::LeftToRight);
            QCoreApplication::processEvents();
        });
        const auto ink = [this] {
            auto* code = m_vault->findChild<QLabel*>(QStringLiteral("qaflTotpValue"));
            const QImage image = code->grab().toImage().convertToFormat(QImage::Format_RGB32);
            const QRgb paper = image.pixel(image.width() - 1, 0) == image.pixel(0, 0) ? image.pixel(0, 0) : 0;
            QRect box;
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    if (image.pixel(x, y) != paper) {
                        box |= QRect(x, y, 1, 1);
                    }
                }
            }
            return image.copy(box);
        };
        select(m_code);
        QVERIFY(visible("qaflTotpRow"));
        const QImage english = ink();
        QVERIFY(english.width() > 40);
        QApplication::setLayoutDirection(Qt::RightToLeft);
        QCoreApplication::processEvents();
        select(m_onlyPassword);
        select(m_code);
        const QImage arabic = ink();

        // Letters land on slightly different pixel fractions, so compare: the Arabic window's code must look
        // far more like the English one than like one with its halves swapped.
        const auto unlike = [](const QImage& a, const QImage& b) {
            const QSize size(60, 12);
            const QImage first = a.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            const QImage second = b.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            int sum = 0;
            for (int y = 0; y < size.height(); ++y) {
                for (int x = 0; x < size.width(); ++x) {
                    sum += qAbs(qGray(first.pixel(x, y)) - qGray(second.pixel(x, y)));
                }
            }
            return sum;
        };
        QImage swapped(english.size(), english.format());
        const int half = english.width() / 2;
        QPainter painter(&swapped);
        painter.drawImage(0, 0, english.copy(english.width() - half, 0, half, english.height()));
        painter.drawImage(half, 0, english.copy(0, 0, english.width() - half, english.height()));
        painter.end();
        QVERIFY2(unlike(arabic, english) * 2 < unlike(arabic, swapped),
                 qPrintable(QStringLiteral("%1 against %2").arg(unlike(arabic, english)).arg(unlike(arabic, swapped))));
    }

    // Each pair of neighbouring rows in the fields card has exactly one gap between them, also
    // when the item was chosen while the item pane was hidden.
    void testDividersBetweenEveryRow()
    {
        auto* preview = m_vault->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"));
        QVERIFY(preview);
        for (const auto& [entry, hiddenWhileChosen] : {std::pair{m_full, false},
                                                      std::pair{m_full, true},
                                                      std::pair{m_noPassword, false},
                                                      std::pair{m_noPassword, true}}) {
            if (hiddenWhileChosen) {
                preview->hide();
                m_vault->entryView()->setCurrentEntry(m_onlyPassword);
                QCoreApplication::processEvents();
                m_vault->entryView()->setCurrentEntry(entry);
                QCoreApplication::processEvents();
                preview->show();
                QCoreApplication::processEvents();
            } else {
                select(entry);
            }
            auto* card = m_vault->findChild<QWidget*>(QStringLiteral("qaflFieldsCard"));
            QVERIFY(card && card->isVisible() && card->layout());
            int rows = 0;
            int dividers = 0;
            for (int i = 0; i < card->layout()->count(); ++i) {
                auto* widget = card->layout()->itemAt(i)->widget();
                if (!widget || !widget->isVisible()) {
                    continue;
                }
                (dynamic_cast<Qafl::RowGap*>(widget) ? dividers : rows) += 1;
            }
            QVERIFY2(rows >= 3, qPrintable(QString::number(rows)));
            QVERIFY2(dividers == rows - 1,
                     qPrintable(QStringLiteral("%1: %2 rows, %3 dividers (chosen while hidden: %4)")
                                    .arg(entry->title())
                                    .arg(rows)
                                    .arg(dividers)
                                    .arg(hiddenWhileChosen)));
        }
    }

    void testAddPasswordOpensEditor()
    {
        select(m_noPassword);
        auto* add = m_vault->findChild<QPushButton*>(QStringLiteral("qaflNoPasswordBtn"));
        QVERIFY(add && add->isVisible());
        add->click();
        QCoreApplication::processEvents();
        QTRY_VERIFY(m_vault->isEntryEditActive() || m_vault->findChild<QWidget*>(QStringLiteral("qaflEditBody")));
        if (auto* cancel = m_vault->findChild<QPushButton*>(QStringLiteral("qaflEditCancel")); cancel && cancel->isVisible()) {
            cancel->click();
        } else {
            m_vault->switchToMainView();
        }
        QCoreApplication::processEvents();
        QCOMPARE(m_noPassword->password(), QString());
    }

    void testWebsiteShowsDomain()
    {
        select(m_full);
        auto* link = m_vault->findChild<ElidedLabel*>(QStringLiteral("qaflWebsiteLink"));
        QVERIFY(link && link->isVisible());
        QCOMPARE(stripBidi(link->rawText()), QStringLiteral("github.com"));
        QCOMPARE(link->toolTip(), QStringLiteral("https://github.com/sessions/verified-device"));
        QVERIFY2(!link->font().underline(), "the domain is not underlined until hover or focus");
        auto* upstreamUrl = m_vault->findChild<ElidedLabel*>(QStringLiteral("entryUrlLabel"));
        QVERIFY(upstreamUrl);
        QVERIFY2(!upstreamUrl->isVisible(), "the raw underlined URL is replaced");
        QVERIFY2(!upstreamUrl->url().isEmpty(), "opening the site still goes through the original URL");

        select(m_noPassword);
        QCOMPARE(stripBidi(link->rawText()), QStringLiteral("forum.example.org"));

        // A target that is not a web address keeps its own text.
        select(m_localPath);
        QVERIFY(link->isVisible());
        QCOMPARE(stripBidi(link->rawText()), QStringLiteral("cmd://notepad.exe"));
    }

    // An item with no title showed its folder path ("Item view vault") as the heading of the
    // details card (desktop audit, round 2). It now reads "Untitled", like Home and Quick Access.
    void testUntitledItemHeading()
    {
        select(m_untitled);
        QCOMPARE(m_vault->currentSelectedEntry(), m_untitled);
        auto* title = m_vault->findChild<ElidedLabel*>(QStringLiteral("entryTitleLabel"));
        QVERIFY(title);
        QCOMPARE(title->rawText(), QStringLiteral("Untitled"));
        QVERIFY(!title->rawText().contains(QStringLiteral("Item view vault")));

        select(m_full);
        QCOMPARE(title->rawText(), QStringLiteral("A GitHub"));
    }

    // An empty vault showed the old KeePassXC folder details (General/Share tabs, "Searching:
    // Enabled", "Autotype: Enabled") next to the empty list (desktop audit, round 2).
    void testEmptyListHasNoFolderDetails()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("empty-master-password")));
        db->setKey(key);
        db->metadata()->setName(QStringLiteral("Empty vault"));
        db->markAsClean();
        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        auto* empty = new DatabaseWidget(db, tabs);
        tabs->addDatabaseTab(empty);
        const auto closeTab = qScopeGuard([tabs, empty] {
            tabs->closeDatabaseTab(empty);
            QCoreApplication::processEvents();
        });
        auto* all = empty->findChild<QToolButton*>(QStringLiteral("qaflAllItems"));
        QVERIFY(all);
        all->click();
        QCoreApplication::processEvents();
        auto* preview = empty->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"));
        QVERIFY(preview);
        QVERIFY(!preview->isVisible());
        auto* folderTitle = preview->findChild<QLabel*>(QStringLiteral("groupTitleLabel"));
        QVERIFY(folderTitle);
        QVERIFY(!folderTitle->isVisible());

        // Asking for passkeys says where they come from instead of only "No passkeys yet."
        auto* title = empty->findChild<QToolButton*>(QStringLiteral("qaflTypeFilter"));
        auto* menu = empty->findChild<QMenu*>(QStringLiteral("qaflTypeFilterMenu"));
        QVERIFY(title && menu);
        title->click();
        auto* passkeys = menu->findChild<QAction*>(QStringLiteral("qaflAttributeFilter_passkey"));
        QVERIFY(passkeys);
        passkeys->trigger();
        menu->hide();
        QCoreApplication::processEvents();
        auto* message = empty->findChild<QLabel*>(QStringLiteral("qaflEmptyMessage"));
        QVERIFY(message);
        QTRY_VERIFY(message->isVisible());
        QVERIFY2(message->text().contains(QStringLiteral("browser extension")), qPrintable(message->text()));
        QVERIFY(!preview->isVisible());
    }

    // A long folder name ran past the sidebar instead of ending in "…" (round 2 audit). With
    // "stretch last section" also on, Qt keeps the folder tree's only column as wide as its
    // longest name once it has laid out a vault opened from its file; the column must only stretch.
    // With nothing chosen in a list that has items, the item's place shows Today instead of collapsing.
    void testNothingSelectedShowsToday()
    {
        auto* view = m_vault->entryView();
        auto* preview = m_vault->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"));
        QVERIFY(view && preview);
        m_vault->findChild<QToolButton*>(QStringLiteral("qaflAllItems"))->click();
        QCoreApplication::processEvents();
        view->selectionModel()->clear();
        QCoreApplication::processEvents();
        auto* stack = preview->findChild<QStackedWidget*>(QStringLiteral("stackedWidget"));
        QVERIFY(stack);
        QTRY_VERIFY(preview->isVisible());
        QTRY_COMPARE(stack->currentWidget()->objectName(), QStringLiteral("qaflHomePage"));

        // Choosing an item puts the item there.
        view->setCurrentEntry(m_full);
        QCoreApplication::processEvents();
        QTRY_VERIFY(stack->currentWidget()->objectName() != QStringLiteral("qaflHomePage"));

        // A very wide pane keeps the item's content in a centred column of at most 720 px.
        auto* body = preview->findChild<QWidget*>(QStringLiteral("qaflDetailsBody"));
        QVERIFY(body);
        m_window->resize(1900, 900);
        QCoreApplication::processEvents();
        if (body->width() > 720 + 2 * 24) {
            const auto margins = body->layout()->contentsMargins();
            QVERIFY(qAbs(margins.left() - margins.right()) <= 1);
            QVERIFY2(body->width() - margins.left() - margins.right() <= 720,
                     qPrintable(QString::number(body->width() - margins.left() - margins.right())));
        }
        m_window->resize(1280, 800);
        QCoreApplication::processEvents();
    }

    void testLongFolderNameFitsSidebar()
    {
        auto* tree = m_vault->findChild<QTreeView*>(QStringLiteral("groupView"));
        QVERIFY(tree);
        QCOMPARE(tree->header()->sectionResizeMode(0), QHeaderView::Stretch);
        QVERIFY(!tree->header()->stretchLastSection());
        QCOMPARE(tree->textElideMode(), Qt::ElideRight);
        QVERIFY(tree->header()->sectionSize(0) <= tree->viewport()->width());
    }

    // A public website saved with http:// offers one link to switch it to https:// (1Password's
    // "Use HTTPS"; round 2, D3). The old address stays in the item's history.
    void testUseHttpsLink()
    {
        select(m_full);
        QVERIFY(!visible("qaflUseHttpsBtn"));
        select(m_localPath);
        QVERIFY(!visible("qaflUseHttpsBtn"));

        select(m_plainHttp);
        QVERIFY(visible("qaflUseHttpsBtn"));
        const int historyBefore = m_plainHttp->historyItems().size();
        auto* button = m_vault->findChild<QPushButton*>(QStringLiteral("qaflUseHttpsBtn"));
        QVERIFY(button);
        QCOMPARE(button->text(), QStringLiteral("Use https"));
        button->click();
        QCoreApplication::processEvents();
        QCOMPARE(m_plainHttp->url(), QStringLiteral("https://shop.example.net/account"));
        QCOMPARE(m_plainHttp->historyItems().size(), historyBefore + 1);
        QCOMPARE(m_plainHttp->historyItems().last()->url(), QStringLiteral("http://shop.example.net/account"));
        QTRY_VERIFY(!visible("qaflUseHttpsBtn"));
    }

    // In Arabic the website address sits on the right like every other field value. QLabel
    // aligned the LTR-isolated address by its own direction, so it ended up on the left.
    void testWebsiteFollowsLayoutDirection()
    {
        select(m_full);
        auto* link = m_vault->findChild<ElidedLabel*>(QStringLiteral("qaflWebsiteLink"));
        QVERIFY(link && link->isVisible());
        const auto inkSpan = [link] {
            const QImage image = link->grab().toImage();
            const QRgb background = image.pixel(image.width() - 1, 0);
            int first = image.width();
            int last = -1;
            for (int x = 0; x < image.width(); ++x) {
                for (int y = 0; y < image.height(); ++y) {
                    if (image.pixel(x, y) != background && image.pixel(x, y) != image.pixel(0, 0)) {
                        first = std::min(first, x);
                        last = std::max(last, x);
                        break;
                    }
                }
            }
            return std::pair<int, int>{first, last};
        };

        link->setLayoutDirection(Qt::RightToLeft);
        QCoreApplication::processEvents();
        QVERIFY(link->alignment().testFlag(Qt::AlignAbsolute));
        QVERIFY(link->alignment().testFlag(Qt::AlignRight));
        const auto rtl = inkSpan();
        QVERIFY2(rtl.second >= 0, "the address is drawn");
        QVERIFY2(link->width() - 1 - rtl.second < rtl.first, "right-to-left: the address hugs the right edge");

        link->setLayoutDirection(Qt::LeftToRight);
        QCoreApplication::processEvents();
        QVERIFY(link->alignment().testFlag(Qt::AlignLeft));
        const auto ltr = inkSpan();
        QVERIFY2(ltr.first < link->width() - 1 - ltr.second, "left-to-right: the address hugs the left edge");
        link->unsetLayoutDirection();
    }

    void testCompactSyncStatus()
    {
        const QFontMetrics metrics(QApplication::font());
        const QString full = QStringLiteral("Synced · Google Drive · Cloud only · just now");
        QCOMPARE(Qafl::Shell::compactStatus(full, metrics, metrics.horizontalAdvance(full)), full);
        const QString two = QStringLiteral("Synced · Google Drive");
        QCOMPARE(Qafl::Shell::compactStatus(full, metrics, metrics.horizontalAdvance(two) + 2), two);
        QCOMPARE(Qafl::Shell::compactStatus(full, metrics, metrics.horizontalAdvance(QStringLiteral("Synced")) + 2),
                 QStringLiteral("Synced"));
        // Never cut inside a word except when even the first part cannot fit.
        const QString tiny = Qafl::Shell::compactStatus(full, metrics, metrics.horizontalAdvance(QStringLiteral("Syn")));
        QVERIFY(tiny.endsWith(QChar(0x2026)));

        // The switcher's tooltip always carries the whole line.
        Qafl::Shell::setCloudSyncStatus(m_vault, full, 1);
        QCoreApplication::processEvents();
        auto* switcher = m_window->findChild<QToolButton*>(QStringLiteral("qaflVaultSwitcher"));
        QVERIFY(switcher);
        QTRY_VERIFY(switcher->toolTip().contains(full));
        Qafl::Shell::setCloudSyncStatus(m_vault, QString(), 0);
    }

    void cleanupTestCase()
    {
        if (m_db) {
            m_db->markAsClean();
        }
        m_window.release();
    }

private:
    static QString stripBidi(QString text)
    {
        for (const QChar mark : {QChar(0x2066), QChar(0x2067), QChar(0x2068), QChar(0x2069), QChar(0x200E), QChar(0x200F)}) {
            text.remove(mark);
        }
        return text;
    }

    void select(Entry* entry)
    {
        auto* view = m_vault->entryView();
        view->setCurrentEntry(entry);
        QCoreApplication::processEvents();
        QCOMPARE(m_vault->currentSelectedEntry(), entry);
        auto* preview = m_vault->findChild<EntryPreviewWidget*>(QStringLiteral("previewWidget"));
        QVERIFY(preview);
        preview->show();
        QCoreApplication::processEvents();
        // With QAFL_SHOT_DIR set, keep a picture of the item pane for before/after review.
        if (const auto dir = qEnvironmentVariable("QAFL_SHOT_DIR"); !dir.isEmpty()) {
            QDir().mkpath(dir);
            QString name = entry->title().toLower();
            name.replace(QLatin1Char(' '), QLatin1Char('-'));
            preview->grab().save(QDir(dir).filePath(QStringLiteral("item-view-%1.png").arg(name)));
        }
    }

    bool visible(const char* name) const
    {
        auto* widget = m_vault->findChild<QWidget*>(QLatin1String(name));
        return widget && widget->isVisible();
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
    QSharedPointer<Database> m_db;
    DatabaseWidget* m_vault = nullptr;
    Entry* m_full = nullptr;
    Entry* m_untitled = nullptr;
    Entry* m_plainHttp = nullptr;
    Entry* m_code = nullptr;
    Entry* m_noPassword = nullptr;
    Entry* m_onlyPassword = nullptr;
    Entry* m_localPath = nullptr;
};

int main(int argc, char** argv)
{
    QStandardPaths::setTestModeEnabled(true);
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflItemView test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflItemView.moc"
