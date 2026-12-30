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
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryModel.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "gui/styles/qafl/QaflFieldRow.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/widgets/ElidedLabel.h"
#include "core/Totp.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflScreenshotFont.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFontMetrics>
#include <QImage>
#include <QLabel>
#include <QMap>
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
        m_longName = addEntry(root,
                              QStringLiteral("G The account with a rather long name"),
                              QStringLiteral("long"),
                              QStringLiteral("long-secret"),
                              QStringLiteral("https://long.example.net"));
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
        QVERIFY(!visible("qaflWebsiteRow"));

        select(m_noPassword);
        QVERIFY(visible("qaflUsernameRow"));
        QVERIFY(!visible("qaflPasswordRow"));
        QVERIFY2(visible("qaflNoPasswordRow"), "a login without a password offers one row that adds it");
        QCOMPARE(row("qaflNoPasswordRow")->text(), QStringLiteral("Add password"));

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
            for (const char* name : {"qaflFieldsCard", "qaflItemFacts"}) {
                auto* card = m_vault->findChild<QWidget*>(QLatin1String(name));
                QVERIFY(card && card->isVisible() && card->layout());
                int rows = 0;
                int dividers = 0;
                bool lastWasGap = true; // a gap above the first row would be a hole
                for (int i = 0; i < card->layout()->count(); ++i) {
                    auto* widget = card->layout()->itemAt(i)->widget();
                    if (!widget || !widget->isVisible()) {
                        continue;
                    }
                    const bool gap = qobject_cast<Qafl::RowGap*>(widget);
                    QVERIFY2(!gap || !lastWasGap, "two gaps, or a gap above the first row");
                    lastWasGap = gap;
                    (gap ? dividers : rows) += 1;
                }
                QVERIFY2(rows >= (entry == m_full ? 2 : 1), qPrintable(QString::number(rows)));
                QVERIFY2(dividers == rows - 1,
                         qPrintable(QStringLiteral("%1 %2: %3 rows, %4 dividers (chosen while hidden: %5)")
                                        .arg(entry->title(), QLatin1String(name))
                                        .arg(rows)
                                        .arg(dividers)
                                        .arg(hiddenWhileChosen)));
            }
        }
    }

    void testAddPasswordOpensEditor()
    {
        select(m_noPassword);
        auto* add = row("qaflNoPasswordRow");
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
        auto* website = row("qaflWebsiteRow");
        QVERIFY(website && website->isVisible());
        QCOMPARE(website->text(), QStringLiteral("github.com"));
        QCOMPARE(website->detail(), QStringLiteral("Website"));
        QCOMPARE(website->toolTip(), QStringLiteral("https://github.com/sessions/verified-device"));
        // The same address stands under the name, as the short way to it.
        auto* underName = m_vault->findChild<QLabel*>(QStringLiteral("qaflSubtitleDomain"));
        QVERIFY(underName && underName->isVisible());
        QCOMPARE(stripBidi(underName->text()), QStringLiteral("github.com"));
        auto* upstreamUrl = m_vault->findChild<ElidedLabel*>(QStringLiteral("entryUrlLabel"));
        QVERIFY(upstreamUrl);
        QVERIFY2(!upstreamUrl->isVisible(), "the raw underlined URL is replaced");
        QVERIFY2(!upstreamUrl->url().isEmpty(), "opening the site still goes through the original URL");

        select(m_noPassword);
        QCOMPARE(website->text(), QStringLiteral("forum.example.org"));

        // A target that is not a web address keeps its own text.
        select(m_localPath);
        QVERIFY(website->isVisible());
        QCOMPARE(website->text(), QStringLiteral("cmd://notepad.exe"));
    }

    // Copied shows only for what was copied: another item never starts with somebody else's tick.
    void testCopiedGoesWithTheItem()
    {
        select(m_full);
        auto* password = m_vault->findChild<Qafl::FieldRow*>(QStringLiteral("qaflPasswordRow"));
        auto* word = m_vault->findChild<Qafl::CopyWord*>(QStringLiteral("qaflCopyPassword"));
        QVERIFY(password && word);
        QTest::mouseClick(password, Qt::LeftButton, {}, QPoint(password->width() / 2, 6));
        QCOMPARE(QApplication::clipboard()->text(), m_full->password());
        QVERIFY(word->isVisible());
        QVERIFY(word->isCopied());
        select(m_onlyPassword);
        QVERIFY(!word->isCopied());
        Clipboard::instance()->clearCopiedText();
    }

    // The buttons stand beside the name while it fits, and under it when it does not.
    void testButtonsGiveTheNameRoom()
    {
        select(m_full);
        auto* title = m_vault->findChild<ElidedLabel*>(QStringLiteral("entryTitleLabel"));
        auto* open = m_vault->findChild<QWidget*>(QStringLiteral("qaflOpenSiteButton"));
        QVERIFY(title && open);
        const auto top = [this](QWidget* widget) { return widget->mapTo(m_vault, QPoint(0, 0)).y(); };
        QVERIFY(top(open) < top(title) + title->height());
        const auto restore = qScopeGuard([&] {
            m_window->resize(1280, 800);
            QCoreApplication::processEvents();
        });
        m_window->resize(m_window->minimumSizeHint().expandedTo(QSize(860, 620)));
        QCoreApplication::processEvents();
        select(m_longName);
        QTRY_VERIFY(top(open) >= top(title) + title->height());
        QVERIFY(open->isVisible());
    }

    // An item with no title showed its folder path ("Item view vault") as the heading of the
    // details card (desktop audit, round 2). It now reads "Untitled", like Home and Quick Access.
    // At no width and no height may the page keep changing its own mind: two shapes that chase each other
    // hang the whole window. The counter cuts such a chase short, so the test fails instead of hanging.
    void testPageSettlesAtEverySize()
    {
        class Counter final : public QObject
        {
        public:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() != QEvent::LayoutRequest) {
                    return false;
                }
                if (++m_count > 3000) {
                    ++m_names[QStringLiteral("%1 %2").arg(QString::fromLatin1(watched->metaObject()->className()),
                                                          watched->objectName())];
                    return m_count > 3400;
                }
                return false;
            }
            int m_count = 0;
            QMap<QString, int> m_names;
        } counter;

        const QSize before = m_window->size();
        const auto cleanUp = qScopeGuard([&] {
            qApp->removeEventFilter(&counter);
            m_window->resize(before);
            QCoreApplication::processEvents();
        });
        for (auto* entry : {m_full, m_code, m_plainHttp, m_longName, m_onlyPassword}) {
            select(entry);
            qApp->installEventFilter(&counter);
            for (int height = 560; height <= 860; height += 60) {
                for (int width = 860; width <= 1420; width += 14) {
                    counter.m_count = 0;
                    m_window->resize(width, height);
                    QCoreApplication::processEvents();
                    QVERIFY2(counter.m_count < 3000,
                             qPrintable(QStringLiteral("%1 at %2 x %3 never settles: %4")
                                            .arg(entry->title())
                                            .arg(width)
                                            .arg(height)
                                            .arg(counter.m_names.keys().join(QStringLiteral(", ")))));
                }
            }
            qApp->removeEventFilter(&counter);
        }
    }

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

        // A very wide pane keeps lines readable: the content stays by the list and the rest stays empty.
        auto* body = preview->findChild<QWidget*>(QStringLiteral("qaflDetailsBody"));
        QVERIFY(body);
        m_window->resize(1900, 900);
        QCoreApplication::processEvents();
        const auto margins = body->layout()->contentsMargins();
        QVERIFY2(body->width() - margins.left() - margins.right() <= 720,
                 qPrintable(QString::number(body->width() - margins.left() - margins.right())));
        QVERIFY(margins.left() <= 40);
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
        QVERIFY(!visible("qaflUseHttpsRow"));
        select(m_localPath);
        QVERIFY(!visible("qaflUseHttpsRow"));

        select(m_plainHttp);
        QVERIFY(visible("qaflUseHttpsRow"));
        const int historyBefore = m_plainHttp->historyItems().size();
        auto* button = row("qaflUseHttpsRow");
        QVERIFY(button);
        QCOMPARE(button->text(), QStringLiteral("Use https"));
        button->click();
        QCoreApplication::processEvents();
        QCOMPARE(m_plainHttp->url(), QStringLiteral("https://shop.example.net/account"));
        QCOMPARE(m_plainHttp->historyItems().size(), historyBefore + 1);
        QCOMPARE(m_plainHttp->historyItems().last()->url(), QStringLiteral("http://shop.example.net/account"));
        QTRY_VERIFY(!visible("qaflUseHttpsRow"));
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

    Qafl::ListRow* row(const char* name) const
    {
        return m_vault->findChild<Qafl::ListRow*>(QLatin1String(name));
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
    Entry* m_longName = nullptr;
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
