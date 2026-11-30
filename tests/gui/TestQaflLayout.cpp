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

#include "config-keepassx.h"
#include "core/Database.h"
#include "core/EntryAttachments.h"
#include "core/Metadata.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseIcons.h"
#include "gui/DatabaseWidgetStateSync.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/MessageWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflSettings.h"
#include "gui/widgets/ElidedLabel.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFontInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenuBar>
#include <QPainter>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSplitter>
#include <QStyleFactory>
#include <QStyleOptionMenuItem>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTranslator>
#include <QTreeView>

#include <algorithm>
#include <array>
#include <memory>

namespace
{
    using Qafl::Settings::ListStyle;
    using Qafl::Settings::IconStyle;
    using Qafl::Settings::LetterTiles;
    using Qafl::Settings::setIconStyle;
    using Qafl::Settings::setListStyle;
    using Qafl::Settings::setLetterTiles;
    const QVariantList ClassicGroupSizes{550, 145};

    auto installTestLanguage(const QString& language)
    {
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators(language);
        return qScopeGuard([previous] {
            const auto translators = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
            for (auto it = translators.crbegin(); it != translators.crend(); ++it) {
                if (!previous.contains(*it)) {
                    delete *it;
                }
            }
        });
    }

    QSharedPointer<Database> makeDatabase()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("layout-test"));
        db->setKey(key, false, false, false);
        db->rootGroup()->setName(QStringLiteral("Passwords %1").arg(QString(200, QLatin1Char('x'))));
        auto branch = new Group();
        branch->setName("Internet");
        branch->setParent(db->rootGroup());
        return db;
    }

    Entry* addEntry(Group* group, const QString& title, const QString& username = {}, int icon = 0)
    {
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setIcon(icon);
        entry->setGroup(group);
        return entry;
    }

    QSharedPointer<Database> makeCardsDatabase(Entry*& selected)
    {
        auto db = makeDatabase();
        auto personal = db->rootGroup();
        personal->setName("Personal");
        auto work = personal->children().constFirst();
        work->setName("Work");
        auto selectedEntry = addEntry(personal, "Cedar Health Portal", "alex.morgan", 9);
        selectedEntry->setPassword("sample-password");
        selectedEntry->setUrl("https://cedar.example");
        selectedEntry->setTags("Health; Personal");
        selectedEntry->setNotes("Use the member portal to view appointments.\nRecovery instructions are attached.");
        selectedEntry->attachments()->set("recovery.txt", "Sample recovery instructions.");
        addEntry(personal, "Cloudberry Drive", "alex@northstar.example", 12);
        addEntry(personal, "Northstar Mail", "alex@northstar.example", 19);
        addEntry(personal, "Rivermark Bank", "amorgan", 29);
        addEntry(personal, "Trailhead Rewards", {}, 1);
        addEntry(work, "Beacon Admin Portal", {}, 3);
        addEntry(work, "Domain Registry", "alex.ops", 1);
        addEntry(work, "Studio Portal", "alex@studio.example", 48);
        selected = selectedEntry;
        return db;
    }

    struct Column
    {
        int visualIndex;
        bool hidden;
        int width;
        QHeaderView::ResizeMode resizeMode;

        bool operator==(const Column& other) const
        {
            return visualIndex == other.visualIndex && hidden == other.hidden && width == other.width
                   && resizeMode == other.resizeMode;
        }
    };

    QList<Column> columns(const QHeaderView* header)
    {
        QList<Column> result;
        for (int column = 0; column < header->count(); ++column) {
            result.append({header->visualIndex(column),
                           header->isSectionHidden(column),
                           header->sectionSize(column),
                           header->sectionResizeMode(column)});
        }
        return result;
    }
} // namespace

class TestQaflLayout : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        Config::instance()->set(Config::GUI_ApplicationTheme, "light");
        Config::instance()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::GUI_GroupSplitterState, ClassicGroupSizes);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        Application::bootstrap(qEnvironmentVariable("QAFL_TEST_LANGUAGE", "system"));
        kpxcApp->applyTheme();
        // The demo entry's tags use the main window palette.
        m_mainWindow = std::make_unique<MainWindow>();
    }

    void init()
    {
        // The Batch 7 layout assertions exercise Columns.
        setListStyle(ListStyle::Columns);
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/CardWidth");
        ini.remove("MainWindow/TagsExpanded");
    }

    void testListStyleSettings()
    {
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/ListStyle");
        QCOMPARE(Qafl::Settings::listStyle(), ListStyle::Cards);

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        const auto combo = settings.findChild<QComboBox*>("qaflListStyle");
        QVERIFY(combo);
        QCOMPARE(combo->currentText(), QString("Cards"));
        QCOMPARE(combo->itemText(1), QString("Columns"));
        QCOMPARE(combo->parentWidget()->objectName(), QString("generalGroup"));
        QVERIFY(!combo->isHidden());
        QVERIFY(combo->isEnabled());

        DatabaseWidget preview(makeDatabase());
        QVERIFY(preview.entryView()->header()->isHidden());
        setListStyle(ListStyle::Columns);
        QCOMPARE(ini.value("MainWindow/ListStyle").toString(), QString("columns"));
        QVERIFY(!preview.entryView()->header()->isHidden());
        settings.loadSettings();
        QCOMPARE(combo->currentText(), QString("Columns"));
    }

    void testIconStyleSettings()
    {
        ApplicationSettingsWidget settings;
        setIconStyle(IconStyle::Outline);
        const auto restore = qScopeGuard([] { setIconStyle(IconStyle::Outline); });
        settings.loadSettings();
        const auto combo = settings.findChild<QComboBox*>("qaflIconStyle");
        const auto listStyle = settings.findChild<QComboBox*>("qaflListStyle");
        QVERIFY(combo && listStyle);
        QCOMPARE(combo->currentText(), QString("Outline"));
        QCOMPARE(combo->itemText(1), QString("Classic"));
        QCOMPARE(combo->parentWidget(), listStyle->parentWidget());
        const auto grid = combo->parentWidget()->findChild<QGridLayout*>("gridLayout_3");
        QVERIFY(grid);
        QCOMPARE(grid->itemAtPosition(grid->rowCount() - 3, 1)->widget(), listStyle);
        QCOMPARE(grid->itemAtPosition(grid->rowCount() - 2, 1)->widget(), combo);
        QVERIFY(!combo->isHidden());
        combo->setCurrentIndex(1);
        Qafl::Settings::saveAppearanceControls(grid);
        QCOMPARE(Qafl::Settings::iconStyle(), IconStyle::Classic);
        settings.loadSettings();
        QCOMPARE(combo->currentIndex(), 1);
    }

    void testClearSearchAppearance_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<Qt::LayoutDirection>("direction");
        QTest::newRow("ltr") << QString("en") << Qt::LeftToRight;
        QTest::newRow("rtl") << QString("ar") << Qt::RightToLeft;
    }

    void testClearSearchAppearance()
    {
        QFETCH(QString, language);
        QFETCH(Qt::LayoutDirection, direction);
        const auto translators = installTestLanguage(language);
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        DatabaseWidget widget(makeDatabase());
        widget.resize(900, 650);
        widget.show();

        const auto view = widget.findChild<QListView*>("tagView");
        QVERIFY(view);
        QCOMPARE(view->layoutDirection(), direction);
        const auto clear = view->model()->index(0, 0);
        const auto all = view->model()->index(1, 0);
        QCOMPARE(view->currentIndex(), clear);
        QTRY_VERIFY(view->visualRect(clear).isValid());

        const auto paint = [view](const QModelIndex& index, bool selected) {
            QStyleOptionViewItem option;
            option.initFrom(view);
            option.widget = view;
            option.rect = view->visualRect(index);
            option.decorationSize = QSize(16, 16);
            option.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus);
            if (selected) {
                option.state |= QStyle::State_Selected | QStyle::State_HasFocus;
            }
            QImage image(view->viewport()->width(), option.rect.height(), QImage::Format_RGB32);
            image.fill(QColor(Qafl::current().bgWindow));
            QPainter painter(&image);
            painter.translate(0, -option.rect.y());
            view->itemDelegate()->paint(&painter, option, index);
            return image;
        };
        QCOMPARE(paint(clear, true), paint(clear, false));
        QVERIFY(paint(all, true) != paint(all, false));

        // The real row remains selectable so existing click and keyboard handling can clear a search.
        QSignalSpy request(&widget, &DatabaseWidget::requestSearch);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(clear).center());
        QCOMPARE(request.size(), 1);
        QCOMPARE(request.takeFirst().constFirst().toString(), QString());
        QTest::keyClick(view, Qt::Key_Return);
        QCOMPARE(request.size(), 1);
        QCOMPARE(request.takeFirst().constFirst().toString(), QString());
    }

    void testLanguageDirection_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("locale");
        QTest::addColumn<QString>("theme");
        QTest::addColumn<Qt::LayoutDirection>("direction");
        QTest::newRow("ar-qafl") << QString("ar") << QString("C") << QString("light") << Qt::RightToLeft;
        QTest::newRow("ar-classic") << QString("ar") << QString("C") << QString("classic") << Qt::RightToLeft;
        QTest::newRow("en") << QString("en") << QString("ar_EG") << QString("light") << Qt::LeftToRight;
        QTest::newRow("system-ar") << QString("system") << QString("ar_EG") << QString("light") << Qt::RightToLeft;
        QTest::newRow("system-fallback")
            << QString("system") << QString("fa_IR") << QString("light") << Qt::LeftToRight;
    }

    void testLanguageDirection()
    {
        QFETCH(QString, language);
        QFETCH(QString, locale);
        QFETCH(QString, theme);
        QFETCH(Qt::LayoutDirection, direction);
        const auto restore = qScopeGuard([previousLocale = QLocale(), previousTheme = config()->get(Config::GUI_ApplicationTheme)] {
            QLocale::setDefault(previousLocale);
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            kpxcApp->applyTheme();
        });
        QLocale::setDefault(QLocale(locale));
        const auto translators = installTestLanguage(language);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        QCOMPARE(QApplication::layoutDirection(), direction);
        DatabaseWidget widget(makeDatabase());
        QCOMPARE(widget.layoutDirection(), direction);
        const auto searchLabel = QCoreApplication::translate("TagModel", "Clear Search");
        QCOMPARE(searchLabel == QStringLiteral("Clear Search"), direction == Qt::LeftToRight);
    }

    void testCardColumnStateRoundTrip()
    {
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        DatabaseWidget widget(db);
        widget.resize(1000, 700);
        widget.show();
        QCoreApplication::processEvents();

        auto view = widget.entryView();
        auto header = view->header();
        DatabaseWidgetStateSync sync;
        sync.setActive(&widget);
        header->resizeSection(EntryModel::Title, 137);
        header->resizeSection(EntryModel::Username, 113);
        header->moveSection(header->visualIndex(EntryModel::Username), header->visualIndex(EntryModel::Title));
        header->hideSection(EntryModel::Notes);
        header->showSection(EntryModel::Password);
        header->setSortIndicator(EntryModel::Url, Qt::DescendingOrder);
        const auto listColumns = columns(header);
        const auto listState = view->viewState();

        widget.search("title:Portal");
        QVERIFY(widget.isSearchActive());
        header->resizeSection(EntryModel::ParentGroup, 161);
        header->resizeSection(EntryModel::Title, 179);
        header->hideSection(EntryModel::Username);
        header->moveSection(header->visualIndex(EntryModel::ParentGroup), header->visualIndex(EntryModel::Title));
        const auto searchColumns = columns(header);
        const auto searchState = view->viewState();
        QVERIFY(QMetaObject::invokeMethod(&sync, "sync"));
        QCOMPARE(config()->get(Config::GUI_ListViewState).toByteArray(), listState);
        QCOMPARE(config()->get(Config::GUI_SearchViewState).toByteArray(), searchState);

        setListStyle(ListStyle::Cards);
        QVERIFY(header->isHidden());
        QCOMPARE(view->viewState(), searchState);
        QCOMPARE(header->hiddenSectionCount(), header->count() - 1);
        widget.search({});
        QVERIFY(!widget.isSearchActive());
        QCOMPARE(view->viewState(), listState);
        QCOMPARE(header->hiddenSectionCount(), header->count() - 1);
        sync.setActive(nullptr);
        QVERIFY(QMetaObject::invokeMethod(&sync, "sync"));
        QCOMPARE(config()->get(Config::GUI_ListViewState).toByteArray(), listState);
        QCOMPARE(config()->get(Config::GUI_SearchViewState).toByteArray(), searchState);
        sync.setActive(&widget);

        setListStyle(ListStyle::Columns);
        QVERIFY(!header->isHidden());
        QCOMPARE(columns(header), listColumns);
        QCOMPARE(header->sortIndicatorSection(), int(EntryModel::Url));
        QCOMPARE(header->sortIndicatorOrder(), Qt::DescendingOrder);
        setListStyle(ListStyle::Cards);
        widget.search("title:Portal");
        QCOMPARE(view->viewState(), searchState);
        setListStyle(ListStyle::Columns);
        QCOMPARE(columns(header), searchColumns);
        QCOMPARE(header->sortIndicatorSection(), int(EntryModel::ParentGroup));
        sync.setActive(nullptr);
        config()->remove(Config::GUI_ListViewState);
        config()->remove(Config::GUI_SearchViewState);
    }

    void testCardWidthAndMasking()
    {
        config()->set(Config::GUI_HideUsernames, true);
        config()->set(Config::Security_HidePasswordPreviewPanel, true);
        const auto restoreConfig = qScopeGuard([] {
            config()->remove(Config::GUI_HideUsernames);
            config()->remove(Config::Security_HidePasswordPreviewPanel);
        });
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        DatabaseWidget widget(db);
        widget.resize(1000, 700);
        widget.show();
        auto view = widget.entryView();
        view->setCurrentEntry(sample);
        auto preview = widget.findChild<EntryPreviewWidget*>();
        auto splitter = qobject_cast<QSplitter*>(view->parentWidget());
        QVERIFY(preview);
        QVERIFY(splitter);
        QTRY_VERIFY(preview->isVisible());
        widget.setSplitterSizes({{Config::GUI_PreviewSplitterState, {430, 265}}});
        QCOMPARE(splitter->sizes().at(1), 265);

        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/CardWidth");
        setListStyle(ListStyle::Cards);
        QCOMPARE(splitter->orientation(), Qt::Horizontal);
        QCOMPARE(preview->minimumWidth(), 300);
        QTRY_COMPARE(preview->width(), 360);

        auto title = preview->findChild<ElidedLabel*>("entryTitleLabel");
        auto path = preview->findChild<ElidedLabel*>("qaflEntryGroupPath");
        QCOMPARE(title->rawText(), sample->title());
        QCOMPARE(path->rawText(), QString("Personal"));
        auto user = preview->findChild<QLineEdit*>("entryUsernameLabel");
        auto password = preview->findChild<QLabel*>("entryPasswordLabel");
        const auto mask = QString(QChar(0x25cf)).repeated(6);
        QCOMPARE(user->text(), mask);
        QCOMPARE(password->text(), mask);
        QCOMPARE(view->indexFromEntry(sample).siblingAtColumn(EntryModel::Username).data().toString(), mask);
        auto reveal = preview->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(reveal->isVisible());
        reveal->click();
        QVERIFY(!password->text().isEmpty());
        QVERIFY(password->text() != mask);
        const auto revealed = password->text();

        // Send the same splitterMoved signal as a drag after sizing the panes.
        splitter->setSizes({splitter->width() - splitter->handleWidth() - 402, 402});
        Q_EMIT splitter->splitterMoved(splitter->sizes().at(0), 1);
        QCOMPARE(ini.value("MainWindow/CardWidth").toInt(), 402);
        QCOMPARE(widget.splitterSizes().value(Config::GUI_PreviewSplitterState).at(1), 265);
        setListStyle(ListStyle::Columns);
        QCOMPARE(splitter->orientation(), Qt::Vertical);
        QCOMPARE(preview->height(), 265);
        QCOMPARE(title->rawText(), QString("Personal / Cedar Health Portal"));
        QVERIFY(path->isHidden());
        QCOMPARE(password->text(), revealed);
        setListStyle(ListStyle::Cards);
        QTRY_COMPARE(preview->width(), 402);
        QCOMPARE(password->text(), revealed);
        reveal->click();
        QCOMPARE(password->text(), mask);
        auto passwordArea = preview->findChild<QScrollArea*>("passwordScrollArea");
        QVERIFY(passwordArea);
        QCOMPARE(passwordArea->frameShape(), QFrame::NoFrame);
        QCOMPARE(passwordArea->viewport()->palette().color(QPalette::Base), QColor(Qafl::current().bgSurface));
        QVERIFY(!passwordArea->horizontalScrollBar()->isVisible());
        const auto longPassword = QString(160, QLatin1Char('x'));
        sample->setPassword(longPassword);
        reveal->click();
        QCOMPARE(password->text(), longPassword);
        QTRY_VERIFY(passwordArea->horizontalScrollBar()->isVisible());
        QVERIFY(passwordArea->horizontalScrollBar()->maximum() > 0);
        reveal->click();
        QCOMPARE(password->text(), mask);
        QTRY_VERIFY(!passwordArea->horizontalScrollBar()->isVisible());
        ini.remove("MainWindow/CardWidth");
    }

    void testSingleLineCardTitleIsCentered()
    {
        config()->set(Config::GUI_ApplicationTheme, "light");
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        sample->setTitle("HHHH");
        sample->setUsername({});
        DatabaseWidget widget(db);
        auto view = widget.entryView();
        const auto index = view->indexFromEntry(sample);
        QVERIFY(index.isValid());
        const auto delegate = view->itemDelegateForIndex(index);
        QVERIFY(delegate);
        QStyleOptionViewItem option;
        option.initFrom(view);
        option.rect = QRect(0, 0, 300, delegate->sizeHint(option, index).height());
        QCOMPARE(option.rect.height(), 48);
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        delegate->paint(&painter, option, index);
        painter.end();

        const QColor titleColor(Qafl::current().textPrimary);
        int firstInk = image.height();
        int lastInk = -1;
        for (int row = 0; row < image.height(); ++row) {
            for (int column = 42; column < 110; ++column) {
                if (image.pixelColor(column, row) == titleColor) {
                    firstInk = qMin(firstInk, row);
                    lastInk = qMax(lastInk, row);
                }
            }
        }
        QVERIFY(lastInk >= firstInk);
        QVERIFY(qAbs((firstInk + lastInk) / 2 - option.rect.center().y()) <= 3);
    }

    void testCardAppearance_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::addColumn<Qt::LayoutDirection>("direction");
        QTest::addColumn<bool>("search");
        QTest::addColumn<bool>("expanded");
        QTest::addColumn<QString>("filename");
        QTest::newRow("light") << QString("light") << Qt::LeftToRight << false << true << QString("cards-light.png");
        QTest::newRow("dark") << QString("dark") << Qt::LeftToRight << false << true << QString("cards-dark.png");
        QTest::newRow("rtl") << QString("light") << Qt::RightToLeft << false << true << QString("cards-rtl.png");
        QTest::newRow("collapsed")
            << QString("light") << Qt::LeftToRight << false << false << QString("sidebar-tags-collapsed-light.png");
        QTest::newRow("search") << QString("light") << Qt::LeftToRight << true << true << QString("cards-search-light.png");
    }

    void testCardAppearance()
    {
        QFETCH(QString, theme);
        QFETCH(Qt::LayoutDirection, direction);
        QFETCH(bool, search);
        QFETCH(bool, expanded);
        QFETCH(QString, filename);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        Qafl::Settings::setTagsExpanded(expanded);

        const auto translators = installTestLanguage(direction == Qt::RightToLeft ? "ar" : "en");
        QCOMPARE(QApplication::layoutDirection(), direction);
        QCOMPARE(m_mainWindow->layoutDirection(), direction);

        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto widget = std::make_unique<DatabaseWidget>(db);
        auto tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1000, 700);
        m_mainWindow->show();
        QCoreApplication::processEvents();

        if (search) {
            const auto searchEdit = m_mainWindow->findChild<QLineEdit*>("searchEdit");
            QVERIFY(searchEdit);
            searchEdit->setText("title:Portal");
            QTRY_VERIFY(widget->isSearchActive());
        }
        auto view = widget->entryView();
        view->selectionModel()->clear();
        view->setCurrentEntry(sample);
        auto preview = widget->findChild<EntryPreviewWidget*>();
        QCOMPARE(widget->currentSelectedEntry(), sample);
        QTRY_VERIFY(preview && preview->isVisible() && preview->width() == 360);
        QCOMPARE(widget->isSearchActive(), search);
        QCOMPARE(view->model()->rowCount(), search ? 3 : 5);
        QCOMPARE(preview->x() > view->x(), direction == Qt::LeftToRight);
        QVERIFY(view->uniformRowHeights());
        QVERIFY(view->header()->isHidden());
        const auto row = view->visualRect(view->indexFromEntry(sample));
        QCOMPARE(row.height(), 48);
        QCOMPARE(row.width(), view->viewport()->width());
        QCOMPARE(view->horizontalScrollBar()->maximum(), 0);
        const auto tagView = widget->findChild<QListView*>("tagView");
        QVERIFY(tagView);
        QCOMPARE(tagView->isVisible(), expanded);
        QTRY_COMPARE(tagView->model()->rowCount(), 7);
        const auto tagsSection = tagView->parentWidget();
        const auto sidebar = tagsSection->parentWidget();
        QTRY_COMPARE(sidebar->height(), sidebar->parentWidget()->contentsRect().height());
        QTRY_COMPARE(tagsSection->geometry().bottom(), sidebar->contentsRect().bottom());
        if (expanded) {
            QCOMPARE(tagView->verticalScrollBar()->maximum(), 0);
        }

        const auto title = preview->findChild<ElidedLabel*>("entryTitleLabel");
        QCOMPARE(title->alignment().testFlag(Qt::AlignRight), direction == Qt::RightToLeft);
        verifyPreviewControls(preview, direction);

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!directory.isEmpty()) {
            QVERIFY2(QDir().mkpath(directory), qPrintable(directory));
            const auto path = QDir(directory).filePath(filename);
            QVERIFY2(m_mainWindow->grab().save(path), qPrintable(path));
        }
    }

    void testDatabaseIconModes()
    {
        const auto previousTheme = config()->get(Config::GUI_ApplicationTheme);
        const auto restore = qScopeGuard([previousTheme] {
            setIconStyle(IconStyle::Outline);
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            kpxcApp->applyTheme();
        });
        const auto translators = installTestLanguage("en");
        config()->set(Config::GUI_ApplicationTheme, "light");
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        setIconStyle(IconStyle::Outline);

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        const auto capture = m_mainWindow->findChild<QAction*>("actionAllowScreenCapture");
        QVERIFY(capture);
        const auto restoreCapture = qScopeGuard([capture, checked = capture->isChecked()] {
            capture->setChecked(checked);
        });
        if (!directory.isEmpty()) {
            QVERIFY(QDir().mkpath(directory));
            capture->setChecked(true);
            const auto banner = m_mainWindow->findChild<MessageWidget*>("globalMessageWidget");
            QVERIFY(banner);
            banner->hideMessage();
        }

        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto group = db->rootGroup();
        group->setIcon(48);
        addEntry(group, "Artwork Archive", {}, 55);
        addEntry(group, "Backup Key", {}, 13);
        addEntry(group, "Home Automation", {}, 60);
        addEntry(group, "Office Printer", {}, 31);
        addEntry(group, "Signing Certificate", {}, 67);
        addEntry(group, "Studio Network", {}, 27);
        addEntry(group, "Video Library", {}, 28);

        auto widget = std::make_unique<DatabaseWidget>(db);
        const auto tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1080, 800);
        m_mainWindow->show();
        const auto view = widget->entryView();
        view->setCurrentEntry(sample);
        const auto preview = widget->findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        const auto entryIcon = preview->findChild<QLabel*>("entryIcon");
        QVERIFY(entryIcon);
        QTRY_VERIFY(!entryIcon->pixmap().isNull());
        QCOMPARE(view->model()->rowCount(), 12);

        const auto shot = [this, &directory](const QString& name) {
            if (!directory.isEmpty()) {
                const auto path = QDir(directory).filePath(name);
                QVERIFY2(m_mainWindow->grab().save(path), qPrintable(path));
            }
        };
        const auto light = entryIcon->pixmap().toImage();
        QCOMPARE(light, databaseIcons()->icon(sample->iconNumber(), Large).toImage());
        QCoreApplication::processEvents();
        shot("icons-outline-light.png");

        config()->set(Config::GUI_ApplicationTheme, "dark");
        kpxcApp->applyTheme();
        QTRY_COMPARE(entryIcon->pixmap().toImage(), databaseIcons()->icon(sample->iconNumber(), Large).toImage());
        QVERIFY(entryIcon->pixmap().toImage() != light);
        QCoreApplication::processEvents();
        shot("icons-outline-dark.png");

        config()->set(Config::GUI_ApplicationTheme, "light");
        kpxcApp->applyTheme();
        QTRY_COMPARE(entryIcon->pixmap().toImage(), light);
        setIconStyle(IconStyle::Classic);
        QTRY_COMPARE(entryIcon->pixmap().toImage(), databaseIcons()->icon(sample->iconNumber(), Large).toImage());
        QVERIFY(entryIcon->pixmap().toImage() != light);
        const auto groups = widget->groupView()->model();
        QCOMPARE(groups->index(0, 0).data(Qt::DecorationRole).value<QPixmap>().toImage(),
                 databaseIcons()->icon(group->iconNumber()).toImage());
        QCoreApplication::processEvents();
        shot("icons-classic-light.png");

        const auto searchEdit = m_mainWindow->findChild<QLineEdit*>("searchEdit");
        QVERIFY(searchEdit);
        searchEdit->setText("title:Portal");
        QTRY_VERIFY(widget->isSearchActive());
        setIconStyle(IconStyle::Outline);
        const auto index = view->indexFromEntry(sample);
        QVERIFY(index.isValid());
        QCOMPARE(index.data(Qt::DecorationRole).value<QPixmap>().toImage(),
                 databaseIcons()->icon(sample->iconNumber()).toImage());
    }

    void testLetterTilesInMainWindow_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("theme");
        QTest::addColumn<bool>("cards");
        QTest::addColumn<QString>("filename");
        QTest::newRow("light") << QString("en") << QString("light") << true << QString("tiles-light.png");
        QTest::newRow("dark") << QString("en") << QString("dark") << true << QString("tiles-dark.png");
        QTest::newRow("rtl") << QString("ar") << QString("light") << true << QString("tiles-rtl.png");
        QTest::newRow("columns") << QString("en") << QString("light") << false << QString("tiles-columns-light.png");
    }

    void testLetterTilesInMainWindow()
    {
        QFETCH(QString, language);
        QFETCH(QString, theme);
        QFETCH(bool, cards);
        QFETCH(QString, filename);
        const auto translators = installTestLanguage(language);
        const auto previousTheme = config()->get(Config::GUI_ApplicationTheme);
        const auto restore = qScopeGuard([previousTheme] {
            setLetterTiles(LetterTiles::Default);
            setIconStyle(IconStyle::Outline);
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            kpxcApp->applyTheme();
        });
        setListStyle(cards ? ListStyle::Cards : ListStyle::Columns);
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/LetterTiles");
        QCOMPARE(Qafl::Settings::letterTiles(), LetterTiles::Default);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        QCOMPARE(qApp->layoutDirection(), language == "ar" ? Qt::RightToLeft : Qt::LeftToRight);

        const auto db = makeDatabase();
        const auto root = db->rootGroup();
        root->setName("Personal");
        auto sample = addEntry(root, "GitHub", "alex.morgan");
        sample->setUrl("https://example.test/github");
        addEntry(root, "Cedar Health", "alex.morgan");
        addEntry(root, "Grove", "alex.g");
        addEntry(root, "Daisy", "alex.d");
        addEntry(root, "Harbor", "alex@harbor.example");
        addEntry(root, "Cloud", "alex.cloud");
        addEntry(root, QStringLiteral("🔑 Vault"), "alex");
        addEntry(root, QStringLiteral("قفل"));
        addEntry(root, QStringLiteral("بنك مصر"));
        addEntry(root, QStringLiteral("Gmail حساب"), "alex.mail");
        auto builtIn = addEntry(root, "Studio Tools", "alex.ops", 5);
        auto custom = addEntry(root, "Northstar Website", "alex@northstar.example");
        QImage logo(32, 32, QImage::Format_ARGB32_Premultiplied);
        logo.fill(QColor("#255BE1"));
        QPainter logoPainter(&logo);
        logoPainter.setRenderHint(QPainter::Antialiasing);
        logoPainter.setPen(Qt::NoPen);
        logoPainter.setBrush(Qt::white);
        logoPainter.drawPolygon(QPolygon({QPoint(16, 5), QPoint(21, 14), QPoint(27, 16), QPoint(21, 19),
                                          QPoint(16, 27), QPoint(12, 19), QPoint(5, 16), QPoint(12, 13)}));
        logoPainter.end();
        const auto customUuid = QUuid::createUuid();
        db->metadata()->addCustomIcon(customUuid, Icons::saveToBytes(logo));
        custom->setIcon(customUuid);

        auto widget = std::make_unique<DatabaseWidget>(db);
        auto tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1120, 860);
        m_mainWindow->show();
        auto view = widget->entryView();
        view->setCurrentEntry(sample);
        QTRY_COMPARE(view->model()->rowCount(), 12);
        const auto preview = widget->findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        const auto label = preview->findChild<QLabel*>("entryIcon");
        QVERIFY(label);
        using namespace Qafl::IconTheme;
        const auto listIcon = [view](Entry* entry, QIcon::Mode mode = QIcon::Normal) {
            const auto decoration = view->indexFromEntry(entry).data(Qt::DecorationRole);
            if (decoration.metaType() == QMetaType::fromType<QIcon>()) {
                return decoration.value<QIcon>().pixmap({ColumnTileSize, ColumnTileSize},
                                                       view->devicePixelRatioF(),
                                                       mode);
            }
            return decoration.value<QPixmap>();
        };
        const auto expectedTile = [](const Entry* entry, const QWidget* host, int size) {
            return letterTile(letters(entry->title()), letterTileHue(entry->title()), size, host->devicePixelRatioF());
        };
        QCOMPARE(label->size(), cards ? QSize(32, 32) : QSize(24, 24));
        QTRY_COMPARE(label->pixmap().toImage(), expectedTile(sample, label, label->width()).toImage());
        QCOMPARE(listIcon(sample).toImage(), expectedTile(sample, view, ColumnTileSize).toImage());
        QCOMPARE(listIcon(sample, QIcon::Selected).toImage(), listIcon(sample).toImage());
        QCOMPARE(listIcon(builtIn).toImage(), databaseIcons()->icon(5).toImage());
        QCOMPARE(listIcon(custom).toImage(), Icons::entryIconPixmap(custom).toImage());

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!directory.isEmpty()) {
            QVERIFY(QDir().mkpath(directory));
            const auto capture = m_mainWindow->findChild<QAction*>("actionAllowScreenCapture");
            QVERIFY(capture);
            const auto restoreCapture = qScopeGuard([capture, checked = capture->isChecked()] {
                capture->setChecked(checked);
            });
            capture->setChecked(true);
            const auto banner = m_mainWindow->findChild<MessageWidget*>("globalMessageWidget");
            QVERIFY(banner);
            banner->hideMessage();
            QCoreApplication::processEvents();
            const auto path = QDir(directory).filePath(filename);
            QVERIFY2(m_mainWindow->grab().save(path), qPrintable(path));
        }

        // The same open list, search results and details header respond to saving the control.
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        const auto choice = settings.findChild<QComboBox*>("qaflLetterTiles");
        const auto iconStyle = settings.findChild<QComboBox*>("qaflIconStyle");
        QVERIFY(choice && iconStyle);
        QCOMPARE(choice->parentWidget(), iconStyle->parentWidget());
        QVERIFY(!choice->isHidden());
        QCOMPARE(choice->count(), 3);
        QCOMPARE(choice->currentIndex(), 0);
        if (language == "en") {
            QCOMPARE(choice->itemText(0), QString("Default-icon entries"));
            QCOMPARE(choice->itemText(1), QString("Always"));
            QCOMPARE(choice->itemText(2), QString("Never"));
        }
        const auto grid = choice->parentWidget()->findChild<QGridLayout*>("gridLayout_3");
        QVERIFY(grid);
        choice->setCurrentIndex(1);
        Qafl::Settings::saveAppearanceControls(grid);
        QCOMPARE(ini.value("MainWindow/LetterTiles").toString(), QString("always"));
        QCOMPARE(listIcon(builtIn).toImage(), expectedTile(builtIn, view, ColumnTileSize).toImage());
        QCOMPARE(listIcon(custom).toImage(), Icons::entryIconPixmap(custom).toImage());
        view->setCurrentEntry(builtIn);
        QTRY_COMPARE(label->pixmap().toImage(), expectedTile(builtIn, label, label->width()).toImage());
        choice->setCurrentIndex(2);
        Qafl::Settings::saveAppearanceControls(grid);
        QTRY_COMPARE(label->pixmap().toImage(), databaseIcons()->icon(5, Large).toImage());
        QCOMPARE(ini.value("MainWindow/LetterTiles").toString(), QString("never"));

        choice->setCurrentIndex(0);
        Qafl::Settings::saveAppearanceControls(grid);
        QCOMPARE(ini.value("MainWindow/LetterTiles").toString(), QString("default"));
        widget->search("title:GitHub");
        QTRY_COMPARE(view->model()->rowCount(), 1);
        view->setCurrentEntry(sample);
        QCOMPARE(listIcon(sample).toImage(), expectedTile(sample, view, ColumnTileSize).toImage());
        QCOMPARE(sample->iconNumber(), 0);
        QCOMPARE(builtIn->iconNumber(), 5);
        QCOMPARE(custom->iconUuid(), customUuid);

        setListStyle(cards ? ListStyle::Columns : ListStyle::Cards);
        QTRY_COMPARE(label->size(), cards ? QSize(24, 24) : QSize(32, 32));
        QTRY_COMPARE(label->pixmap().toImage(), expectedTile(sample, label, label->width()).toImage());

        // Tiles continue to follow the Qafl palette when the built-in icon style is Classic.
        setIconStyle(IconStyle::Classic);
        const auto restorePalette = qScopeGuard([&theme] { Qafl::setTheme(true, theme == "dark"); });
        const auto original = label->pixmap().toImage();
        QVERIFY(!original.isNull());
        Qafl::setTheme(true, theme != "dark");
        QVERIFY(label->pixmap().toImage() != original);
        Qafl::setTheme(false, false);
        QCOMPARE(label->pixmap().toImage(), databaseIcons()->icon(0, Large).toImage());
        QCOMPARE(listIcon(sample).toImage(), databaseIcons()->icon(0).toImage());
    }

    void testCardKeyboardAndCopyAction()
    {
        setListStyle(ListStyle::Cards);
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto widget = std::make_unique<DatabaseWidget>(db);
        auto tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1000, 700);
        m_mainWindow->show();
        auto view = widget->entryView();
        view->setFocus();
        QTRY_VERIFY(view->isVisible());
        QTest::keyClick(view, Qt::Key_End);
        QCOMPARE(view->currentIndex().row(), view->model()->rowCount() - 1);
        QTest::keyClick(view, Qt::Key_Home);
        QCOMPARE(view->currentIndex().row(), 0);
        QTest::keyClick(view, Qt::Key_Down);
        QCOMPARE(view->currentIndex().row(), 1);
        QTest::keyClick(view, Qt::Key_Up);
        QCOMPARE(view->currentIndex().row(), 0);
        QTest::keyClick(view, Qt::Key_PageDown);
        QCOMPARE(view->currentIndex().row(), view->model()->rowCount() - 1);
        QTest::keyClick(view, Qt::Key_PageUp);
        QCOMPARE(view->currentIndex().row(), 0);
        view->setCurrentEntry(sample);
        QCOMPARE(widget->currentSelectedEntry(), sample);
        const auto action = m_mainWindow->findChild<QAction*>("actionEntryCopyPassword");
        QVERIFY(action);
        QVERIFY(action->isEnabled());
        auto clipboard = QApplication::clipboard();
        const auto clearClipboard = qScopeGuard([clipboard] { clipboard->clear(); });
        action->trigger();
        QCOMPARE(clipboard->text(), sample->password());
        QTest::keyClick(view, Qt::Key_Return);
        QVERIFY(widget->isEntryEditActive());
    }

    void testListPerformance_data()
    {
        QTest::addColumn<bool>("cards");
        QTest::newRow("cards") << true;
        QTest::newRow("columns") << false;
    }

    void testListPerformance()
    {
        QFETCH(bool, cards);
        setListStyle(cards ? ListStyle::Cards : ListStyle::Columns);
        auto db = makeDatabase();
        auto group = db->rootGroup()->children().constFirst();
        for (int i = 0; i < 5000; ++i) {
            addEntry(group, QString(i % 2 ? "Quarterly account %1" : "Annual account %1").arg(i), "benchmark-user");
        }

        DatabaseWidget widget(db);
        widget.resize(1000, 700);
        widget.show();
        auto view = widget.entryView();
        QCOMPARE(view->header()->isHidden(), cards);
        const auto paintList = [view] {
            QCoreApplication::processEvents();
            view->viewport()->repaint();
        };
        paintList();

        QElapsedTimer timer;
        timer.start();
        widget.groupView()->setCurrentGroup(group);
        paintList();
        const auto displayMs = timer.restart();
        QCOMPARE(view->model()->rowCount(), 5000);

        auto bar = view->verticalScrollBar();
        view->scrollToBottom();
        const int end = bar->maximum();
        QVERIFY(end > 0);
        QCOMPARE(bar->value(), end);
        paintList();
        for (int step = 0; step <= 6; ++step) {
            bar->setValue(end * step / 6);
            paintList();
        }
        const auto scrollMs = timer.restart();

        widget.search("title:Quarterly");
        paintList();
        const auto searchMs = timer.elapsed();
        QCOMPARE(view->model()->rowCount(), 2500);
        qInfo().nospace() << "5000 entries (" << (cards ? "cards" : "columns") << "): display " << displayMs
                          << " ms, scroll " << scrollMs << " ms, search " << searchMs << " ms";
        // Peak times from three local UCRT64 runs, with headroom for shared CI workers.
        constexpr int SlowdownAllowance = 5;
        const auto [displayBaseline, scrollBaseline, searchBaseline] =
            cards ? std::array{449, 402, 275} : std::array{346, 425, 263};
        QVERIFY(displayMs <= displayBaseline * SlowdownAllowance);
        QVERIFY(scrollMs <= scrollBaseline * SlowdownAllowance);
        QVERIFY(searchMs <= searchBaseline * SlowdownAllowance);
    }

    void testTagsSidebar()
    {
        QCOMPARE(config()->get(Config::GUI_GroupSplitterState).toList(), ClassicGroupSizes);
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        QVERIFY(!ini.contains("MainWindow/TagsExpanded"));
        QVERIFY(Qafl::Settings::tagsExpanded());

        Entry* sample = nullptr;
        DatabaseWidget widget(makeCardsDatabase(sample));
        widget.resize(1000, 700);
        widget.show();
        DatabaseWidgetStateSync sync;
        sync.setActive(&widget);

        const auto tags = widget.findChild<QListView*>("tagView");
        const auto header = widget.findChild<QAbstractButton*>("qaflTagsHeader");
        QVERIFY(tags);
        QVERIFY(header);
        const auto accessibleHeader = QAccessible::queryAccessibleInterface(header);
        QVERIFY(accessibleHeader);
        QCOMPARE(accessibleHeader->text(QAccessible::Name), QStringLiteral("Searches and Tags"));
        QVERIFY(accessibleHeader->state().focusable);
        const auto section = tags->parentWidget();
        const auto splitter = qobject_cast<QSplitter*>(section->parentWidget());
        QVERIFY(splitter);
        QVERIFY(header->isChecked());
        QVERIFY(tags->isVisible());
        QTRY_COMPARE(tags->model()->rowCount(), 7);
        const std::array searchIcons{"dialog-close", "list", "entry-expire", "shield-alert", "totp", "tag", "tag"};
        QList<QImage> renderedSearchIcons;
        for (int row = 0; row < int(searchIcons.size()); ++row) {
            QStyleOptionViewItem item;
            item.initFrom(tags);
            item.widget = tags;
            item.index = tags->model()->index(row, 0);
            item.icon = item.index.data(Qt::DecorationRole).value<QIcon>();
            Qafl::Painter::OptionStorage storage;
            const auto decorated = qstyleoption_cast<const QStyleOptionViewItem*>(
                Qafl::Painter::adjustControlOption(QStyle::CE_ItemViewItem, &item, storage));
            QVERIFY(decorated);
            const QSize size(16, 16);
            const auto actual = decorated->icon.pixmap(size).toImage();
            const auto expected = icons()->icon(searchIcons[row]).pixmap(size).toImage();
            QVERIFY(!actual.isNull());
            QCOMPARE(actual, expected);
            if (row < 5) {
                QVERIFY(!renderedSearchIcons.contains(actual));
                renderedSearchIcons.append(actual);
            }
        }
        QTRY_COMPARE(tags->verticalScrollBar()->maximum(), 0);
        const auto lastRow = tags->model()->index(tags->model()->rowCount() - 1, 0);
        QTRY_VERIFY(tags->viewport()->rect().contains(tags->visualRect(lastRow).bottomLeft()));
        const int expandedHeight = section->height();

        QApplication::setActiveWindow(&widget);
        widget.groupView()->setFocus();
        QVERIFY(widget.groupView()->hasFocus());
        QTest::keyClick(widget.groupView(), Qt::Key_Tab);
        QTRY_VERIFY(header->hasFocus());
        QTest::keyClick(header, Qt::Key_Space);
        QVERIFY(!header->isChecked());
        QVERIFY(!tags->isVisible());
        QTRY_COMPARE(section->height(), 28);
        QVERIFY(!Qafl::Settings::tagsExpanded());
        QVERIFY(ini.contains("MainWindow/TagsExpanded"));
        QCOMPARE(ini.value("MainWindow/TagsExpanded").toBool(), false);

        DatabaseWidget reopened(makeDatabase());
        const auto reopenedTags = reopened.findChild<QListView*>("tagView");
        QVERIFY(reopenedTags);
        QVERIFY(reopenedTags->isHidden());
        setListStyle(ListStyle::Cards);
        setListStyle(ListStyle::Columns);
        QVERIFY(!tags->isVisible());
        QTest::keyClick(header, Qt::Key_Return);
        QVERIFY(header->isChecked());
        QVERIFY(tags->isVisible());
        QVERIFY(!reopenedTags->isHidden());
        QTRY_COMPARE(section->height(), expandedHeight);
        QVERIFY(Qafl::Settings::tagsExpanded());
        QCOMPARE(ini.value("MainWindow/TagsExpanded").toBool(), true);
        QTest::mouseClick(header, Qt::LeftButton);
        QVERIFY(!tags->isVisible());
        QTest::mouseClick(header, Qt::LeftButton);
        QVERIFY(tags->isVisible());

        QStringList manyTags;
        for (int i = 0; i < 40; ++i) {
            manyTags.append(QStringLiteral("Tag %1").arg(i));
        }
        sample->setTags(manyTags.join(QLatin1Char(';')));
        QTRY_COMPARE(tags->model()->rowCount(), 45);
        QTRY_COMPARE(tags->height(), splitter->contentsRect().height() * 2 / 5);
        QTRY_VERIFY(tags->verticalScrollBar()->maximum() > 0);
        widget.resize(1000, 550);
        QTRY_COMPARE(tags->height(), splitter->contentsRect().height() * 2 / 5);
        sample->setTags("Health; Personal");
        QTRY_COMPARE(tags->model()->rowCount(), 7);
        QTRY_COMPARE(section->height(), expandedHeight);
        QTRY_COMPARE(tags->verticalScrollBar()->maximum(), 0);

        sync.setActive(nullptr);
        QVERIFY(QMetaObject::invokeMethod(&sync, "sync"));
        QCOMPARE(config()->get(Config::GUI_GroupSplitterState).toList(), ClassicGroupSizes);
    }

    void testQaflLayout_data()
    {
        QTest::addColumn<Qt::LayoutDirection>("direction");
        QTest::newRow("LTR") << Qt::LeftToRight;
        QTest::newRow("RTL") << Qt::RightToLeft;
    }

    void testQaflLayout()
    {
        QFETCH(Qt::LayoutDirection, direction);
        Qafl::setTheme(true, false);
        DatabaseWidget widget(makeDatabase());
        widget.setLayoutDirection(direction);
        widget.resize(1000, 700);
        widget.show();

        const auto groupView = widget.findChild<QTreeView*>("groupView");
        const auto tagView = widget.findChild<QListView*>("tagView");
        const auto entryView = widget.findChild<QTreeView*>("entryView");
        QVERIFY(groupView);
        QVERIFY(tagView);
        QVERIFY(entryView);
        for (auto view : {static_cast<QAbstractItemView*>(groupView), static_cast<QAbstractItemView*>(tagView)}) {
            QCOMPARE(view->frameShape(), QFrame::NoFrame);
            QCOMPARE(view->textElideMode(), Qt::ElideRight);
            QCOMPARE(view->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
            QCOMPARE(view->viewport()->palette().color(QPalette::Base), QColor(Qafl::current().bgWindow));
        }
        QCOMPARE(entryView->frameShape(), QFrame::NoFrame);
        QTRY_COMPARE(groupView->header()->sectionSize(0), groupView->viewport()->width());
        QCOMPARE(groupView->horizontalScrollBar()->maximum(), 0);

        const auto tagsHeader = widget.findChild<QAbstractButton*>("qaflTagsHeader");
        QVERIFY(tagsHeader);
        QCOMPARE(tagsHeader->font().weight(), QFont::DemiBold);
        QCOMPARE(tagsHeader->height(), 28);
        QCOMPARE(tagsHeader->accessibleName(), QStringLiteral("Searches and Tags"));

        const auto root = groupView->model()->index(0, 0);
        QVERIFY(root.isValid());
        QVERIFY(groupView->model()->hasChildren(root));
        groupView->collapse(root);
        groupView->selectionModel()->select(root, QItemSelectionModel::ClearAndSelect);
        const auto groupImage = groupView->viewport()->grab().toImage();
        const int leading = direction == Qt::LeftToRight ? 0 : groupView->viewport()->width() - 1;
        const int inward = direction == Qt::LeftToRight ? 1 : -1;
        const int rowCenter = groupView->visualRect(root).center().y();
        const auto groupPixel = [&groupImage, leading, inward, rowCenter](int inset, int yOffset = 0) {
            const qreal dpr = groupImage.devicePixelRatio();
            return groupImage.pixelColor(qRound((leading + inward * inset) * dpr), qRound((rowCenter + yOffset) * dpr));
        };
        QCOMPARE(groupPixel(2), QColor(Qafl::current().bgWindow));
        QCOMPARE(groupPixel(6, -5), QColor(Qafl::current().accentSelected));
        QCOMPARE(groupPixel(groupView->indentation() - 2), QColor(Qafl::current().accentSelected));

        QTreeView otherTree;
        otherTree.setLayoutDirection(direction);
        auto renderChevron = [&otherTree, direction](bool expanded) {
            QImage image(20, 20, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QStyleOptionViewItem option;
            option.initFrom(&otherTree);
            option.direction = direction;
            option.rect = image.rect();
            option.state = QStyle::State_Enabled | QStyle::State_Children;
            option.state.setFlag(QStyle::State_Open, expanded);
            QPainter painter(&image);
            otherTree.style()->drawPrimitive(QStyle::PE_IndicatorBranch, &option, &painter, &otherTree);
            painter.end();
            return image;
        };
        const auto collapsed = renderChevron(false);
        const auto expanded = renderChevron(true);
        const bool rtl = direction == Qt::RightToLeft;
        QVERIFY(collapsed.pixelColor(rtl ? 8 : 11, 10).alpha() > 0);
        QCOMPARE(collapsed.pixelColor(rtl ? 11 : 8, 10).alpha(), 0);
        QVERIFY(expanded.pixelColor(10, 11).alpha() > 0);
        QCOMPARE(expanded.pixelColor(10, 8).alpha(), 0);

        const auto mainSplitter = widget.currentWidget()->findChild<QSplitter*>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(mainSplitter);
        QCOMPARE(mainSplitter->geometry(), widget.currentWidget()->rect());
        const auto groupSplitter = qobject_cast<QSplitter*>(mainSplitter->widget(0));
        const auto previewSplitter = qobject_cast<QSplitter*>(entryView->parentWidget());
        QVERIFY(groupSplitter);
        QVERIFY(previewSplitter);
        QCOMPARE(groupSplitter->minimumWidth(), 180);
        for (auto splitter : {mainSplitter, groupSplitter, previewSplitter}) {
            QCOMPARE(splitter->handleWidth(), 5);
        }

        const auto message = widget.currentWidget()->findChild<MessageWidget*>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(message);
        message->setAnimate(false);
        message->showMessage("Layout test", MessageWidget::Information, MessageWidget::DisableAutoHide);
        QTRY_COMPARE(message->geometry().topLeft(), QPoint(8, 8));
        QCOMPARE(message->width(), widget.currentWidget()->width() - 16);
        message->hideMessage();
        QTRY_COMPARE(mainSplitter->geometry(), widget.currentWidget()->rect());

        for (const auto name : {"SearchBanner", "KeeShareBanner"}) {
            const auto label = widget.findChild<QLabel*>(name);
            QVERIFY(label);
            label->show();
            QTRY_COMPARE(label->geometry().topLeft(), QPoint(0, 0));
            QCOMPARE(label->width(), mainSplitter->widget(1)->width());
            label->hide();
        }

        const auto preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        QToolButton* copyUsername = nullptr;
        QToolButton* copyPassword = nullptr;
        for (auto button : preview->findChildren<QToolButton*>()) {
            if (button->accessibleName() == QStringLiteral("Copy username")) {
                copyUsername = button;
            } else if (button->accessibleName() == QStringLiteral("Copy password")) {
                copyPassword = button;
            }
        }
        QVERIFY(copyUsername);
        QVERIFY(copyPassword);
        for (auto button : {copyUsername, copyPassword}) {
            QCOMPARE(button->toolTip(), button->accessibleName());
            QCOMPARE(button->size(), QSize(24, 24));
            QVERIFY(button->autoRaise());
        }

        const auto username = preview->findChild<QLineEdit*>("entryUsernameLabel");
        const auto password = preview->findChild<QLabel*>("entryPasswordLabel");
        QVERIFY(username);
        QVERIFY(password);
        Entry entry;
        entry.setGroup(widget.database()->rootGroup());
        entry.setUsername("example");
        entry.setPassword("layout-test");
        preview->setEntry(&entry);
        QTRY_VERIFY(preview->height() >= 200);
        QVERIFY(username->isVisible());
        QVERIFY(password->isVisible());
        QVERIFY(copyUsername->isVisible());
        QVERIFY(copyPassword->isVisible());
        QCOMPARE(copyUsername->geometry().center().x() > username->geometry().center().x(),
                 direction == Qt::LeftToRight);
        username->hide();
        password->hide();
        QVERIFY(!copyUsername->isVisible());
        QVERIFY(!copyPassword->isVisible());
        username->show();
        password->show();
        QVERIFY(copyUsername->isVisible());
        QVERIFY(copyPassword->isVisible());

        widget.setSplitterSizes({{Config::GUI_SplitterState, {}},
                                 {Config::GUI_GroupSplitterState, {}},
                                 {Config::GUI_PreviewSplitterState, {}}});
        QCOMPARE(mainSplitter->sizes().at(0), 240);
        const int tagsHeight = tagView->parentWidget()->height();
        QCOMPARE(groupSplitter->sizes().at(1), tagsHeight);
        QCOMPARE(previewSplitter->sizes().at(1), 240);

        const int mainWidth = mainSplitter->width() - mainSplitter->handleWidth();
        const int groupHeight = groupSplitter->height() - groupSplitter->handleWidth();
        const int previewHeight = previewSplitter->height() - previewSplitter->handleWidth();
        widget.setSplitterSizes({{Config::GUI_SplitterState, {280, mainWidth - 280}},
                                 {Config::GUI_GroupSplitterState, {groupHeight - 180, 180}},
                                 {Config::GUI_PreviewSplitterState, {previewHeight - 300, 300}}});
        QCOMPARE(mainSplitter->sizes().at(0), 280);
        QCOMPARE(groupSplitter->sizes().at(1), tagsHeight);
        QCOMPARE(previewSplitter->sizes().at(1), 300);
        preview->clear();
    }

    void testPreviewHeight_data()
    {
        QTest::addColumn<QList<int>>("savedSizes");
        QTest::addColumn<int>("expectedHeight");
        QTest::newRow("default") << QList<int>{} << 240;
        QTest::newRow("saved-while-hidden") << QList<int>{695, 0} << 240;
        QTest::newRow("saved-height") << QList<int>{435, 260} << 260;
    }

    void testPreviewHeight()
    {
        QFETCH(QList<int>, savedSizes);
        QFETCH(int, expectedHeight);

        const auto path = QFINDTESTDATA("../../share/demo.kdbx");
        QVERIFY(!path.isEmpty());
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("secret"));
        QVERIFY(db->open(path, key));
        Entry* sample = nullptr;
        for (auto entry : db->rootGroup()->entriesRecursive()) {
            if (entry->title() == QLatin1String("Sample Entry")) {
                sample = entry;
                break;
            }
        }
        QVERIFY(sample);

        DatabaseWidget widget(db);
        widget.resize(1000, 700);
        widget.show();
        widget.groupView()->setCurrentGroup(sample->group());
        auto view = widget.entryView();
        view->setFocus();
        QVERIFY(view->indexFromEntry(sample).isValid());
        view->selectionModel()->clear();
        QCoreApplication::processEvents();

        auto preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        preview->clear();
        QVERIFY(preview->isHidden());
        widget.setSplitterSizes({{Config::GUI_PreviewSplitterState, savedSizes}});

        QTest::keyClick(view, Qt::Key_Home);
        for (int row = 1; row < view->model()->rowCount() && view->entryFromIndex(view->currentIndex()) != sample;
             ++row) {
            QTest::keyClick(view, Qt::Key_Down);
        }
        QCOMPARE(view->entryFromIndex(view->currentIndex()), sample);
        if (!widget.currentSelectedEntry()) {
            QTest::keyClick(view, Qt::Key_Space);
        }
        QCOMPARE(widget.currentSelectedEntry(), sample);
        QTRY_COMPARE(preview->height(), expectedHeight);

        auto splitter = qobject_cast<QSplitter*>(preview->parentWidget());
        QVERIFY(splitter);
        const int remaining = splitter->height() - splitter->handleWidth() - 220;
        widget.setSplitterSizes({{Config::GUI_PreviewSplitterState, {remaining, 220}}});
        QCOMPARE(preview->height(), 220);
        config()->set(Config::GUI_HidePreviewPanel, true);
        QVERIFY(preview->isHidden());
        QCoreApplication::processEvents();
        QCOMPARE(widget.splitterSizes().value(Config::GUI_PreviewSplitterState).value(1), 220);
        config()->set(Config::GUI_HidePreviewPanel, false);
        QTRY_COMPARE(preview->height(), 220);
    }

    void testMenuBar_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::newRow("light") << QStringLiteral("light");
        QTest::newRow("dark") << QStringLiteral("dark");
    }

    void testMenuBar()
    {
        QFETCH(QString, theme);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        QMenuBar bar;
        bar.setNativeMenuBar(false);
        bar.addMenu("&Entries");
        bar.resize(280, bar.sizeHint().height());
        bar.show();

        const auto t = Qafl::current();
        const auto barImage = bar.grab().toImage();
        QCOMPARE(barImage.pixelColor(barImage.width() / 2, barImage.height() / 2), QColor(t.bgWindow));

        for (auto state : {QStyle::State_MouseOver, QStyle::State_Selected, QStyle::State_Sunken}) {
            QImage image(100, 28, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QStyleOptionMenuItem item;
            item.initFrom(&bar);
            item.rect = image.rect();
            item.state = QStyle::State_Enabled | state;
            item.text = "&Entries";
            QPainter painter(&image);
            bar.style()->drawControl(QStyle::CE_MenuBarItem, &item, &painter, &bar);
            painter.end();

            QCOMPARE(image.pixelColor(50, 1), QColor(t.bgWindow));
            QCOMPARE(image.pixelColor(50, 26), QColor(t.bgWindow));
            QCOMPARE(image.pixelColor(4, 14), QColor(t.bgControlHover));
            QCOMPARE(image.pixelColor(0, 2), QColor(t.bgWindow));
            bool hasPrimaryText = false;
            for (int y = 5; y < 23 && !hasPrimaryText; ++y) {
                for (int x = 25; x < 75 && !hasPrimaryText; ++x) {
                    hasPrimaryText = image.pixelColor(x, y) == QColor(t.textPrimary);
                }
            }
            QVERIFY(hasPrimaryText);
        }
    }

    void testEntryPreviewAppearance_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::addColumn<Qt::LayoutDirection>("direction");
        QTest::addColumn<QString>("filename");
        QTest::newRow("light") << QStringLiteral("light") << Qt::LeftToRight << QStringLiteral("preview-light.png");
        QTest::newRow("dark") << QStringLiteral("dark") << Qt::LeftToRight << QStringLiteral("preview-dark.png");
        QTest::newRow("rtl") << QStringLiteral("light") << Qt::RightToLeft << QStringLiteral("preview-rtl.png");
    }

    void testEntryPreviewAppearance()
    {
        QFETCH(QString, theme);
        QFETCH(Qt::LayoutDirection, direction);
        QFETCH(QString, filename);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();

        auto db = makeDatabase();
        auto group = db->rootGroup();
        group->setName("Passwords");
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle("Example account");
        entry->setUsername("example-user");
        entry->setPassword("example-password");
        entry->setUrl("https://example.com");
        entry->setGroup(group);

        DatabaseWidget widget(db);
        widget.setLayoutDirection(direction);
        widget.resize(1000, 700);
        widget.show();
        auto preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        preview->setGroup(group);
        group->setNotes("Example group notes");
        QCoreApplication::processEvents();

        widget.entryView()->selectionModel()->clear();
        widget.entryView()->setCurrentEntry(entry);
        QCOMPARE(widget.currentSelectedEntry(), entry);
        QTRY_VERIFY(preview->isVisible() && preview->height() >= 200);
        entry->setNotes("Example entry notes");
        QCoreApplication::processEvents();

        for (const auto name : {"entryUsernameTitleLabel",
                                "entryPasswordTitleLabel",
                                "entryExpirationTitleLabel",
                                "groupAutotypeTitleLabel",
                                "groupSearchingTitleLabel",
                                "groupNotesTitleLabel",
                                "groupShareTypeLabel"}) {
            auto label = preview->findChild<QLabel*>(name);
            QVERIFY2(label, name);
            label->ensurePolished();
            QVERIFY2(label->font().weight() == QFont::Normal, name);
            QVERIFY2(!QFontInfo(label->font()).bold(), name);
            QCOMPARE(label->palette().color(QPalette::WindowText), QColor(Qafl::current().textSecondary));
        }
        for (const auto name : {"entryCloseButton", "groupCloseButton"}) {
            auto button = preview->findChild<QToolButton*>(name);
            QVERIFY2(button, name);
            QVERIFY2(button->autoRaise(), name);
            QCOMPARE(button->size(), QSize(28, 28));
        }

        verifyPreviewControls(preview, direction);

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!directory.isEmpty()) {
            QVERIFY2(QDir().mkpath(directory), qPrintable(directory));
            const auto path = QDir(directory).filePath(filename);
            QVERIFY2(widget.grab().save(path), qPrintable(path));
        }

        config()->set(Config::GUI_ApplicationTheme, theme == "light" ? "dark" : "light");
        kpxcApp->applyTheme();
        preview->setGroup(group);
        preview->setEntry(entry);
        verifyPreviewControls(preview, direction);
    }

    void testClassicLayout()
    {
        Qafl::setTheme(false, false);
        qApp->setStyleSheet({});
        QApplication::setStyle(QStyleFactory::create("Fusion"));
        QTreeView upstreamView;
        ApplicationSettingsWidget settings;
        QVERIFY(!settings.findChild<QComboBox*>("qaflIconStyle"));
        QVERIFY(!settings.findChild<QComboBox*>("qaflListStyle"));
        QVERIFY(!settings.findChild<QComboBox*>("qaflLetterTiles"));
        DatabaseWidget widget(makeDatabase());
        const auto groupView = widget.findChild<QTreeView*>("groupView");
        QVERIFY(groupView);
        QCOMPARE(groupView->frameShape(), upstreamView.frameShape());
        QCOMPARE(groupView->textElideMode(), Qt::ElideNone);
        QVERIFY(!widget.findChild<QAbstractButton*>("qaflTagsHeader"));
        widget.resize(1000, 700);
        widget.show();
        auto tagView = widget.findChild<QListView*>("tagView");
        QVERIFY(tagView);
        auto splitter = qobject_cast<QSplitter*>(tagView->parentWidget()->parentWidget());
        QVERIFY(splitter);
        const int height = splitter->height() - splitter->handleWidth();
        widget.setSplitterSizes({{Config::GUI_GroupSplitterState, {height - 180, 180}}});
        QCOMPARE(splitter->sizes().at(1), 180);

        const auto preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        for (auto button : preview->findChildren<QToolButton*>()) {
            QVERIFY(button->accessibleName() != QStringLiteral("Copy username"));
            QVERIFY(button->accessibleName() != QStringLiteral("Copy password"));
            QVERIFY(button->accessibleName() != QStringLiteral("Copy URL"));
        }
    }

private:
    static void verifyPreviewControls(EntryPreviewWidget* preview, Qt::LayoutDirection direction)
    {
        const auto tabWidget = preview->findChild<QTabWidget*>("entryTabWidget");
        const auto autoTypeTab = preview->findChild<QWidget*>("entryAutotypeTab");
        QVERIFY(tabWidget && autoTypeTab);
        QCOMPARE(tabWidget->tabText(tabWidget->indexOf(autoTypeTab)), QObject::tr("Auto-Type"));

        for (const auto name : {"entryCloseButton", "groupCloseButton"}) {
            const auto button = preview->findChild<QToolButton*>(name);
            QVERIFY2(button, name);
            const auto expected = icons()->icon("dialog-close").pixmap(button->iconSize()).toImage();
            QVERIFY(!expected.isNull());
            QCOMPARE(button->icon().pixmap(button->iconSize()).toImage(), expected);
        }

        const QSize iconSize(16, 16);
        const auto icon = icons()->icon("attributes-copy", true, QColor(Qafl::current().textSecondary));
        const auto expected = icon.pixmap(iconSize).toImage();
        QVERIFY(!expected.isNull());
        const auto buttons = preview->findChildren<QToolButton*>();
        const auto reveal = preview->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(reveal);
        QVERIFY(reveal->autoRaise());
        QCOMPARE(reveal->iconSize(), iconSize);
        const std::array fields{std::pair{"Copy username", "entryUsernameLabel"},
                                std::pair{"Copy password", "passwordScrollArea"},
                                std::pair{"Copy URL", "entryUrlLabel"}};
        QCoreApplication::processEvents();
        for (const auto& [name, valueName] : fields) {
            const auto text = EntryPreviewWidget::tr(name);
            const auto it = std::find_if(buttons.cbegin(), buttons.cend(), [&text](const auto button) {
                return button->accessibleName() == text;
            });
            QVERIFY2(it != buttons.cend(), name);
            const auto button = *it;
            QVERIFY2(button->isVisible(), name);
            QCOMPARE(button->toolTip(), button->accessibleName());
            QCOMPARE(button->size(), QSize(24, 24));
            QCOMPARE(button->iconSize(), iconSize);
            QVERIFY(button->autoRaise());
            QCOMPARE(button->icon().pixmap(iconSize).toImage(), expected);
            auto value = preview->findChild<QWidget*>(valueName);
            QVERIFY(value);
            QCOMPARE(button->x() > value->x(), direction == Qt::LeftToRight);
            if (valueName == QLatin1String("passwordScrollArea")) {
                QCOMPARE(reveal->size(), button->size());
                QVERIFY(!button->geometry().intersects(reveal->geometry()));
                value = preview->findChild<QLabel*>("entryPasswordLabel");
                QVERIFY(value);
            }
            value->hide();
            QVERIFY(!button->isVisible());
            value->show();
            QVERIFY(button->isVisible());
        }
        QCoreApplication::processEvents();
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_mainWindow;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    app.setApplicationName("KeePassXC");
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflLayout test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflLayout.moc"
