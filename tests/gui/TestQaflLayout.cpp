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
#include "core/Clock.h"
#include "core/Database.h"
#include "core/EntryAttachments.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "QaflScreenshotFont.h"
#include "QaflTextFields.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseIcons.h"
#include "gui/DatabaseWidgetStateSync.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/EditWidgetIcons.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/MessageWidget.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/TotpSetupDialog.h"
#include "gui/entry/EditEntryWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/reports/ReportsDialog.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/styles/qafl/QaflCode.h"
#include "gui/styles/qafl/QaflFieldRow.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/tag/TagsEdit.h"
#include "gui/widgets/ElidedLabel.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QBuffer>
#include <QRadioButton>
#include <QHoverEvent>
#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QElapsedTimer>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QDateTimeEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QStyleOptionViewItem>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyleFactory>
#include <QStyleOptionMenuItem>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QTranslator>
#include <QTreeView>
#include <QtMath>

#include <algorithm>
#include <array>
#include <memory>

namespace
{
    // The splitter that holds the list and the item beside it.
    QSplitter* listSplitter(const QWidget* view)
    {
        for (auto* parent = view->parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto* splitter = qobject_cast<QSplitter*>(parent)) {
                return splitter;
            }
        }
        return nullptr;
    }

    using Qafl::Settings::ListStyle;
    using Qafl::Settings::IconStyle;
    using Qafl::Settings::LetterTiles;
    using Qafl::Settings::Neutrals;
    using Qafl::Settings::CardSort;
    using Qafl::Settings::setCardSort;
    using Qafl::Settings::setIconStyle;
    using Qafl::Settings::setListStyle;
    using Qafl::Settings::setLetterTiles;
    using Qafl::Settings::setNeutrals;
    const QVariantList ClassicGroupSizes{550, 145};

    class CardClock final : public Clock
    {
    public:
        static auto install()
        {
            setInstance(new CardClock);
            return qScopeGuard([] { resetInstance(); });
        }

 private:
        QDateTime currentDateTimeImpl() const override
        {
            return datetime(2026, 6, 18, 12, 0, 0);
        }

        QDateTime currentDateTimeUtcImpl() const override
        {
            return currentDateTimeImpl().toUTC();
        }
    };

    void setEntryDates(Entry* entry, const QDateTime& modified, const QDateTime& created)
    {
        auto dates = entry->timeInfo();
        dates.setLastModificationTime(modified.toUTC());
        dates.setCreationTime(created.toUTC());
        entry->setTimeInfo(dates);
    }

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
        personal->setUuid(QUuid::createUuid());
        work->setUuid(QUuid::createUuid());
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

    void applyListSearch(MainWindow* window, const QString& query)
    {
        auto* searchEdit = window->findChild<QLineEdit*>("searchEdit");
        QVERIFY(searchEdit);
        window->raise();
        window->activateWindow();
        if (!window->isActiveWindow()) {
            QApplication::setActiveWindow(window);
        }
        searchEdit->setFocus();
        searchEdit->setText(query);
        QCoreApplication::processEvents();
        if (auto* palette = window->findChild<QWidget*>("qaflCommandPalette"); palette && palette->isVisible()) {
            auto* footer = palette->findChild<QLabel*>("qaflCommandFooter");
            if (footer && footer->isHidden()) {
                QTest::keyClick(searchEdit, Qt::Key_End);
                QTest::keyClick(searchEdit, Qt::Key_Return);
            } else {
                QTest::keyClick(searchEdit, Qt::Key_Escape);
                QTest::keyClick(searchEdit, Qt::Key_Return);
            }
        } else {
            QTest::keyClick(searchEdit, Qt::Key_Return);
        }
        QCoreApplication::processEvents();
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
        Qafl::Settings::setFetchSiteLogos(false); // The layout fixtures use synthetic site URLs.
        // These geometry checks are written for Comfortable rows; a fresh test profile now starts on Balanced.
        Qafl::Settings::setDensity(Qafl::Settings::Density::Comfortable);
        Config::instance()->set(Config::GUI_ApplicationTheme, "light");
        Config::instance()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::GUI_GroupSplitterState, ClassicGroupSizes);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        Application::bootstrap(qEnvironmentVariable("QAFL_TEST_LANGUAGE", "system"));
        Qafl::applyUiLayoutDirection();
        kpxcApp->applyTheme();
        // The demo entry's tags use the main window palette.
        m_mainWindow = std::make_unique<MainWindow>();
        if (qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            m_mainWindow->findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
        }
    }

    void init()
    {
        // The Batch 7 layout assertions exercise Columns.
        setListStyle(ListStyle::Columns);
        setCardSort(CardSort::Title);
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/CardWidth");
        ini.remove("MainWindow/TagsExpanded");
        ini.remove("MainWindow/ClassicSidebarSearches");
    }

    void testIdentityPalette()
    {
        const auto restore = qScopeGuard([] {
            setNeutrals(Neutrals::Warm);
            config()->set(Config::GUI_ApplicationTheme, "light");
            kpxcApp->applyTheme();
        });
        struct ThemeCase
        {
            const char* theme;
            Neutrals neutrals;
            std::array<QRgb, 21> expected;
            QRgb selectedSecondary;
            QRgb warningIcon;
        };
        const ThemeCase cases[] = {
            {"light", Neutrals::Warm,
             {0xF7F4EE, 0xF8F5EE, 0xFFFDF9, 0xF5F1E9, 0xF5F1E9, 0xFFFDF9, 0xEFE9DF, 0xE6DED1,
              0xE8E1D5, 0xD3C8B6, 0x857B6C, 0x1F1B16, 0x5E574D, 0x6B6357,
              0x007866, 0x00695A, 0xFFFFFF, 0xDDF1E9, 0x0A5C4E, 0xCDE9DE, 0x8A6A28},
             0x5E574D, 0xA86C00},
            {"dark", Neutrals::Warm,
             {0x0D1919, 0x0F1C1C, 0x122121, 0x182A2A, 0x182A2A, 0x182A2A, 0x1E3333, 0x284141,
              0x223737, 0x2E4545, 0x6F837F, 0xE6EEEC, 0x9DB1AD, 0x8FA39F,
              0x2CC9A0, 0x49D8B2, 0x04261C, 0x16382F, 0xA7F0D6, 0x174337, 0xCDB27A},
             0xB4C7C3, 0xF2C14E},
            {"light", Neutrals::Cool,
             {0xF6F7F7, 0xF9FAFA, 0xFFFFFF, 0xF9FAFA, 0xF9FAFA, 0xFFFFFF, 0xF0F2F3, 0xE7EAEC,
              0xE4E7E9, 0xCDD2D6, 0x80898F,
              0x1A1D1F, 0x596167, 0x687076, 0x007866, 0x00695A, 0xFFFFFF, 0xDDF3EC, 0x0A5C4E, 0xC6E6DA, 0x007866},
             0x596167, 0xB87500},
            {"dark", Neutrals::Cool,
             {0x151719, 0x181A1C, 0x1C1F21, 0x1F2224, 0x1F2224, 0x24282B, 0x262A2D, 0x2E3337,
              0x2A2F32, 0x3A4044, 0x6C747A,
              0xE7E9EA, 0x9CA4A9, 0x8A9297, 0x2CC9A0, 0x49D8B2, 0x04261C, 0x16382F, 0xA7F0D6, 0x1D4A3E, 0x2CC9A0},
             0xB3BBC0, 0xF2C14E},
        };
        for (const auto& test : cases) {
            config()->set(Config::GUI_ApplicationTheme, QString::fromLatin1(test.theme));
            kpxcApp->applyTheme();
            setNeutrals(test.neutrals);
            const auto t = Qafl::current();
            const std::array actual{t.bgWindow, t.bgShell, t.bgSurface, t.bgSurfaceAlt, t.bgSurface2,
                                    t.bgElevated, t.bgControl, t.bgControlHover,
                                    t.borderSubtle, t.borderStrong, t.borderInput, t.textPrimary, t.textSecondary,
                                    t.textPlaceholder, t.accent, t.accentHover, t.accentOn, t.accentSubtle,
                                    t.accentSubtleText, t.accentSelected, t.favoriteStar};
            QCOMPARE(actual, test.expected);
            QCOMPARE(t.textSelectedSecondary, test.selectedSecondary);
            QCOMPARE(t.warningIcon, test.warningIcon);
            const std::array statuses{t.danger, t.warning, t.info, t.success,
                                      t.bannerDanger, t.bannerWarning, t.bannerInfo, t.bannerSuccess};
            const std::array<QRgb, 8> lightStatuses{
                0xC23434, 0x8F5B00, 0x1F6FB2, 0x007866, 0xFBEAEA, 0xFBF2DE, 0xE6F0F9, 0xE3F3EE};
            const std::array<QRgb, 8> warmStatuses{
                0xA6261C, 0x7A4B00, 0x1F6FB2, 0x007866, 0xFBE4E1, 0xFBEFD3, 0xE6F0F9, 0xE3F3EE};
            const std::array<QRgb, 8> darkStatuses{
                0xF47C7C, 0xF2C14E, 0x6CB2F0, 0x2CC9A0, 0x3A1F20, 0x3B2A14, 0x1A2C3D, 0x173A31};
            const std::array<QRgb, 8> nightStatuses{
                0xF6A29A, 0xF2C14E, 0x6CB7F5, 0x2CC9A0, 0x3A1D1B, 0x33290F, 0x1A2C3D, 0x173A31};
            if (Qafl::isDark()) {
                QCOMPARE(statuses, test.neutrals == Neutrals::Warm ? nightStatuses : darkStatuses);
            } else {
                QCOMPARE(statuses, test.neutrals == Neutrals::Warm ? warmStatuses : lightStatuses);
            }
            const auto palette = qApp->palette();
            QCOMPARE(palette.color(QPalette::Window), QColor(t.bgWindow));
            QCOMPARE(palette.color(QPalette::Base), QColor(t.bgSurface));
            QCOMPARE(palette.color(QPalette::Text), QColor(t.textPrimary));
            QCOMPARE(palette.color(QPalette::PlaceholderText), QColor(t.textPlaceholder));
            QCOMPARE(palette.color(QPalette::Highlight), QColor(t.accent));
            QCOMPARE(palette.color(QPalette::HighlightedText), QColor(t.accentOn));
        }
    }

    void testIdentityNeutralsLive()
    {
        const auto translators = installTestLanguage("en");
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("Appearance/Neutrals");
        QVERIFY(!ini.contains("Appearance/Neutrals"));
        QCOMPARE(Qafl::Settings::neutrals(), Neutrals::Warm);
        config()->set(Config::GUI_ApplicationTheme, "light");
        kpxcApp->applyTheme();

        auto& window = *m_mainWindow;
        auto settingsAction = window.findChild<QAction*>("actionSettings");
        QVERIFY(settingsAction);
        const auto closeSettings = qScopeGuard([&window, settingsAction] {
            settingsAction->setChecked(false);
            window.hide();
        });
        window.resize(1080, 860);
        window.show();
        settingsAction->trigger();
        auto settings = window.findChild<ApplicationSettingsWidget*>("settingsWidget");
        QVERIFY(settings);
        settings->setCurrentPage(3); // Appearance
        auto choice = settings->findChild<QComboBox*>("qaflNeutrals");
        auto theme = settings->findChild<QComboBox*>("qaflTheme");
        QVERIFY(choice && theme);
        QTRY_VERIFY(choice->isVisible());
        QCOMPARE(choice->currentText(), QString("Warm sand / Night teal"));
        QCOMPARE(theme->currentData().toString(), QString("light"));
        QCOMPARE(choice->itemText(1), QString("Cool grey / Charcoal"));
        const auto label = settings->findChild<QLabel*>("qaflNeutralsLabel");
        QVERIFY(label && label->buddy() == choice);
        QCOMPARE(label->text(), QString("Surface style"));
        const auto themeLabel = settings->findChild<QLabel*>("qaflThemeLabel");
        QVERIFY(themeLabel && themeLabel->buddy() == theme);
        QCOMPARE(themeLabel->text(), QString("Theme"));
        QCOMPARE(settings->palette().color(QPalette::Window), QColor("#F7F4EE"));

        const auto restore = qScopeGuard([choice] { choice->setCurrentIndex(0); });
        choice->setCurrentIndex(1);
        QCOMPARE(Qafl::Settings::neutrals(), Neutrals::Cool);
        QCOMPARE(ini.value("Appearance/Neutrals").toString(), QString("cool"));
        QCOMPARE(settings->palette().color(QPalette::Window), QColor("#F6F7F7"));
        QCOMPARE(qApp->palette().color(QPalette::BrightText), QColor("#DDF3EC"));
        const auto darkAction = window.findChild<QAction*>("actionThemeDark");
        QVERIFY(darkAction);
        // Select Dark through Settings and verify the View menu action follows.
        const int dark = theme->findData(QString("dark"));
        QVERIFY(dark >= 0);
        theme->setCurrentIndex(dark);
        emit theme->activated(dark);
        QVERIFY(darkAction->isChecked());
        QCOMPARE(settings->palette().color(QPalette::Window), QColor("#151719"));
        choice->setCurrentIndex(0);
        QCOMPARE(ini.value("Appearance/Neutrals").toString(), QString("warm"));
        QCOMPARE(settings->palette().color(QPalette::Window), QColor("#0D1919"));
        const auto lightAction = window.findChild<QAction*>("actionThemeLight");
        QVERIFY(lightAction);
        lightAction->trigger();
        QCOMPARE(theme->currentData().toString(), QString("light"));
        QCOMPARE(settings->palette().color(QPalette::Window), QColor("#F7F4EE"));

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!directory.isEmpty()) {
            QVERIFY(QDir().mkpath(directory));
            const auto capture = window.findChild<QAction*>("actionAllowScreenCapture");
            QVERIFY(capture);
            capture->setChecked(true);
            for (auto parent = choice->parentWidget(); parent; parent = parent->parentWidget()) {
                if (auto scroll = qobject_cast<QScrollArea*>(parent)) {
                    scroll->ensureWidgetVisible(choice, 20, 100);
                }
            }
            QCoreApplication::processEvents();
            const auto path = QDir(directory).filePath("settings-neutrals.png");
            QVERIFY2(settings->grab().save(path), qPrintable(path));
        }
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
        const auto appearance = settings.findChild<QWidget*>("qaflSettingsAppearancePage");
        QVERIFY(appearance && appearance->isAncestorOf(combo));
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
        const auto appearance = settings.findChild<QWidget*>("qaflSettingsAppearancePage");
        QVERIFY(appearance && appearance->isAncestorOf(combo) && appearance->isAncestorOf(listStyle));
        const auto grid = settings.findChild<QGridLayout*>("gridLayout_3");
        QVERIFY(grid);
        QVERIFY(!combo->isHidden());
        combo->setCurrentIndex(1);
        Qafl::Settings::saveAppearanceControls(grid);
        QCOMPARE(Qafl::Settings::iconStyle(), IconStyle::Classic);
        settings.loadSettings();
        QCOMPARE(combo->currentIndex(), 1);
    }

    void testClassicSidebarSearchesSetting()
    {
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        const auto* appearance = settings.findChild<QWidget*>("qaflSettingsAppearancePage");
        auto* toggle = settings.findChild<QCheckBox*>("qaflClassicSidebarSearches");
        QVERIFY(appearance && toggle && appearance->isAncestorOf(toggle));
        QVERIFY(!toggle->isChecked());
        toggle->setChecked(true);
        QVERIFY(Qafl::Settings::classicSidebarSearches());
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        QCOMPARE(ini.value("MainWindow/ClassicSidebarSearches").toBool(), true);
        toggle->setChecked(false);
        QVERIFY(!Qafl::Settings::classicSidebarSearches());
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

        Qafl::Settings::setClassicSidebarSearches(true);
        const auto view = widget.findChild<QListView*>("qaflClassicSearches");
        QVERIFY(view);
        QCOMPARE(view->layoutDirection(), direction);
        const auto clear = view->model()->index(1, 0);
        const auto expired = view->model()->index(3, 0);
        QTRY_VERIFY(view->visualRect(clear).isValid());

        const auto paint = [view](const QModelIndex& index, bool selected) {
            QStyleOptionViewItem option;
            option.initFrom(view);
            option.widget = view;
            option.rect = view->visualRect(index);
            option.decorationSize = QSize(16, 16);
            option.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus);
            // Compare selection alone. The native Windows style draws keyboard focus,
            // which Clear Search deliberately keeps even when selection tint is suppressed.
            if (selected) {
                option.state |= QStyle::State_Selected;
            }
            QImage image(view->viewport()->width(), option.rect.height(), QImage::Format_RGB32);
            image.fill(QColor(Qafl::current().bgWindow));
            QPainter painter(&image);
            painter.translate(0, -option.rect.y());
            view->itemDelegate()->paint(&painter, option, index);
            return image;
        };
        QCOMPARE(paint(clear, true), paint(clear, false));
        QVERIFY(paint(expired, true) != paint(expired, false));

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
        widget.resize(1280, 750);
        widget.show();
        auto view = widget.entryView();
        view->setCurrentEntry(sample);
        auto preview = widget.findChild<EntryPreviewWidget*>();
        auto splitter = listSplitter(view);
        QVERIFY(preview);
        QVERIFY(splitter);
        QTRY_VERIFY(preview->isVisible());
        widget.setSplitterSizes({{Config::GUI_SplitterState, {240, 1035}},
                                 {Config::GUI_PreviewSplitterState, {430, 265}}});
        QCOMPARE(splitter->sizes().at(1), 265);

        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/CardWidth");
        setListStyle(ListStyle::Cards);
        QCOMPARE(splitter->orientation(), Qt::Horizontal);
        QCOMPARE(preview->minimumWidth(), 300);
        const auto available = [splitter] { return splitter->contentsRect().width() - splitter->handleWidth(); };
        // Spec 2.1: the list column defaults to 320-400 px; the item pane takes the rest.
        QTRY_COMPARE(preview->width(), qMax(300, available() - qBound(320, qRound(available() * 0.34), 400)));

        auto title = preview->findChild<ElidedLabel*>("entryTitleLabel");
        QCOMPARE(title->rawText(), sample->title());
        auto* subtitleDomain = preview->findChild<QLabel*>("qaflSubtitleDomain");
        QVERIFY(subtitleDomain);
        QVERIFY(subtitleDomain->isVisible());
        QVERIFY(subtitleDomain->text().contains(QStringLiteral("cedar.example")));
        auto user = preview->findChild<QLineEdit*>("entryUsernameLabel");
        // The page draws the password itself, so a long one wraps; the list layout keeps the label it came with.
        auto password = preview->findChild<QLabel*>("entryPasswordLabel");
        auto value = preview->findChild<Qafl::ValueText*>("qaflPasswordValue");
        QVERIFY(value);
        const auto mask = QString(QChar(0x25cf)).repeated(6);
        QCOMPARE(user->text(), mask);
        QVERIFY(value->isMasked());
        QVERIFY(!password->isVisible());
        QCOMPARE(view->indexFromEntry(sample).siblingAtColumn(EntryModel::Username).data().toString(), mask);
        auto reveal = preview->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(reveal->isVisible());
        reveal->click();
        QVERIFY(!value->isMasked());
        QCOMPARE(value->text(), sample->password());

        // Send the same splitterMoved signal as a drag after sizing the panes.
        splitter->setSizes({splitter->width() - splitter->handleWidth() - 402, 402});
        Q_EMIT splitter->splitterMoved(splitter->sizes().at(0), 1);
        QCOMPARE(ini.value("MainWindow/CardWidth").toInt(), 402);
        QCOMPARE(widget.splitterSizes().value(Config::GUI_PreviewSplitterState).at(1), 265);
        setListStyle(ListStyle::Columns);
        QCOMPARE(splitter->orientation(), Qt::Vertical);
        QCOMPARE(preview->height(), 265);
        QCOMPARE(title->rawText(), QString("Personal / Cedar Health Portal"));
        QVERIFY(preview->findChild<QWidget*>("qaflSubtitleDomain")->isHidden());
        // What was shown stays shown, and what is covered stays covered, in both layouts.
        QTRY_VERIFY(password->isVisible());
        QVERIFY(!value->isVisible());
        QTextDocument inList;
        inList.setHtml(password->text());
        QCOMPARE(inList.toPlainText(), sample->password());
        reveal->click();
        QCOMPARE(password->text(), mask);
        setListStyle(ListStyle::Cards);
        QTRY_COMPARE(preview->width(), 402);
        QTRY_VERIFY(value->isVisible() && value->isMasked());
        QVERIFY(!password->isVisible());
        auto passwordArea = preview->findChild<QScrollArea*>("passwordScrollArea");
        QVERIFY(passwordArea);
        QVERIFY(!passwordArea->isVisible());
        const int oneLine = value->height();
        const auto longPassword = QString(160, QLatin1Char('x'));
        sample->setPassword(longPassword);
        reveal->click();
        QCOMPARE(value->text(), longPassword);
        // A long password takes more lines instead of running out of sight.
        QTRY_VERIFY(value->height() >= 3 * oneLine);
        auto* page = preview->findChild<QScrollArea*>("entryGeneralWidgetScroll");
        QVERIFY(page && !page->horizontalScrollBar()->isVisible());
        reveal->click();
        QVERIFY(value->isMasked());
        QTRY_COMPARE(value->height(), oneLine);

        Qafl::Settings::setCardWidth(530);
        widget.resize(820, 750);
        QTRY_VERIFY(splitter->sizes().at(0) >= 240);
        QCOMPARE(ini.value("MainWindow/CardWidth").toInt(), 530);
        widget.resize(1280, 750);
        QTRY_COMPARE(preview->width(), qMin(530, qMax(300, available() - 240)));
        QCOMPARE(ini.value("MainWindow/CardWidth").toInt(), 530);
        ini.remove("MainWindow/CardWidth");
    }

    void testSingleLineCardTitleIsCentered()
    {
        config()->set(Config::GUI_ApplicationTheme, "light");
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        // Second in the "C" letter group (after Cloudberry), so no D1 letter
        // strip is added above this row and the card stays 58px tall.
        sample->setTitle("Cloudshine");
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
        QCOMPARE(option.rect.height(), 58);
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        delegate->paint(&painter, option, index);
        painter.end();

        const QColor titleColor(Qafl::current().textPrimary);
        int firstInk = image.height();
        int lastInk = -1;
        for (int row = 0; row < image.height(); ++row) {
            for (int column = 64; column < 150; ++column) {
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
        // D1: Tags disclosure is per-vault and collapsed by default; the
        // "expanded" row below expands it by clicking its header instead of
        // writing the old global MainWindow/TagsExpanded setting.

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
        m_mainWindow->resize(1200, 760); // wider than the 1100 px auto-collapse breakpoint
        m_mainWindow->show();
        QCoreApplication::processEvents();

        if (search) {
            applyListSearch(m_mainWindow.get(), QStringLiteral("title:Portal"));
            QTRY_VERIFY(widget->isSearchActive());
        }
        auto view = widget->entryView();
        view->selectionModel()->clear();
        view->setCurrentEntry(sample);
        auto preview = widget->findChild<EntryPreviewWidget*>();
        QCOMPARE(widget->currentSelectedEntry(), sample);
        auto* entrySplitter = preview ? qobject_cast<QSplitter*>(preview->parentWidget()) : nullptr;
        QVERIFY(entrySplitter);
        const int available = entrySplitter->contentsRect().width() - entrySplitter->handleWidth();
        const int expectedWidth =
            qMax(Qafl::Settings::MinimumCardWidth, available - qBound(320, qRound(available * 0.34), 400));
        QTRY_VERIFY(preview && preview->isVisible() && preview->width() == expectedWidth);
        QCOMPARE(widget->isSearchActive(), search);
        QCOMPARE(view->model()->rowCount(), search ? 3 : 5);
        const auto left = [&widget](QWidget* part) { return part->mapTo(widget.get(), QPoint()).x(); };
        QCOMPARE(left(preview) > left(view), direction == Qt::LeftToRight);
        // D1: letter-group strips make title-sort rows non-uniform. During search the strips are
        // absent, rows return to the plain height and the view uses uniform heights (no per-row sizeHint).
        QCOMPARE(view->uniformRowHeights(), search);
        QVERIFY(view->header()->isHidden());
        const auto row = view->visualRect(view->indexFromEntry(sample));
        QCOMPARE(row.height(), search ? 58 : 58 + 28);
        QCOMPARE(row.width(), view->viewport()->width());
        QCOMPARE(view->horizontalScrollBar()->maximum(), 0);
        const auto tagView = widget->findChild<QListView*>("tagView");
        const auto tagsHeader = widget->findChild<QAbstractButton*>("qaflTagsHeader");
        const auto settings = widget->findChild<QToolButton*>("qaflRailSettings");
        QVERIFY(tagView && tagsHeader && settings);
        QVERIFY(!widget->findChild<QWidget*>("qaflRailTabFolders"));
        QVERIFY(!widget->findChild<QWidget*>("qaflRailTabTags"));
        QVERIFY(!tagsHeader->isChecked());
        QVERIFY(!tagView->isVisible());
        // Tags are read in the title of the list; the sidebar has them once they are asked for.
        QVERIFY(!tagsHeader->isVisible());
        const auto hideTags = qScopeGuard([] { Qafl::Settings::setSidebarTags(false); });
        if (expanded) {
            Qafl::Settings::setSidebarTags(true);
            QTRY_VERIFY(tagsHeader->isVisible());
            tagsHeader->click();
            QCoreApplication::processEvents();
        }
        QCOMPARE(tagView->isVisible(), expanded);
        QTRY_COMPARE(tagView->model()->rowCount(), 8);
        const auto tagsSection = tagView->parentWidget();
        // Settings shares its footer row with the collapse toggle.
        QCOMPARE(settings->parentWidget()->objectName(), QStringLiteral("qaflSidebarFooterRow"));
        const auto sidebar = settings->parentWidget()->parentWidget();
        QTRY_COMPARE(sidebar->height(), sidebar->parentWidget()->contentsRect().height());
        // D1: the tags section lives in the scroll content after the folder tree;
        // the footer (settings) is pinned below the scroll area.
        const auto* scrollContent = widget->groupView()->parentWidget();
        QCOMPARE(tagsSection->parentWidget(), scrollContent);
        QVERIFY(!expanded
                || tagsSection->mapTo(scrollContent, QPoint(0, 0)).y()
                       > widget->groupView()->mapTo(scrollContent, QPoint(0, 0)).y());
        QCOMPARE(settings->parentWidget()->geometry().bottom(), sidebar->contentsRect().bottom());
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
        const auto clearSearch = qScopeGuard([searchEdit] {
            searchEdit->clear();
            QCoreApplication::processEvents();
        });
        applyListSearch(m_mainWindow.get(), QStringLiteral("title:Portal"));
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
        QTest::addColumn<bool>("cool");
        QTest::addColumn<QString>("filename");
        QTest::newRow("light") << QString("en") << QString("light") << true << false << QString("main-warm-light.png");
        QTest::newRow("dark") << QString("en") << QString("dark") << true << false << QString("main-night-dark.png");
        QTest::newRow("cool") << QString("en") << QString("light") << true << true << QString("main-cool-light.png");
        QTest::newRow("rtl") << QString("ar") << QString("light") << true << false << QString("main-arabic-warm-light.png");
        QTest::newRow("columns") << QString("en") << QString("light") << false << false << QString();
        QTest::newRow("rtl columns") << QString("ar") << QString("light") << false << false
                                     << QString("main-arabic-columns.png");
    }

    void testLetterTilesInMainWindow()
    {
        QFETCH(QString, language);
        QFETCH(QString, theme);
        QFETCH(bool, cards);
        QFETCH(bool, cool);
        QFETCH(QString, filename);
        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        const auto translators = installTestLanguage(language);
        const auto previousTheme = config()->get(Config::GUI_ApplicationTheme);
        const auto restore = qScopeGuard([previousTheme] {
            setLetterTiles(LetterTiles::Default);
            setIconStyle(IconStyle::Outline);
            setNeutrals(Neutrals::Warm);
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            kpxcApp->applyTheme();
        });
        setListStyle(cards ? ListStyle::Cards : ListStyle::Columns);
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/LetterTiles");
        QCOMPARE(Qafl::Settings::letterTiles(), LetterTiles::Default);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        setNeutrals(cool ? Neutrals::Cool : Neutrals::Warm);
        QCOMPARE(qApp->layoutDirection(), language == "ar" ? Qt::RightToLeft : Qt::LeftToRight);

        const auto db = makeDatabase();
        const auto root = db->rootGroup();
        const bool rtl = language == "ar";
        root->setName(rtl ? QStringLiteral("شخصي") : QStringLiteral("Personal"));
        addEntry(root, "GitHub", "alex.morgan");
        addEntry(root, "Cedar Health", "alex.morgan");
        addEntry(root, "Grove", "alex.g");
        addEntry(root, "Daisy", "alex.d");
        auto harbor = addEntry(root, "Harbor", "alex@harbor.example");
        auto cloud = addEntry(root, "Cloud", "alex.cloud");
        addEntry(root, QStringLiteral("🔑 Vault"), "alex");
        addEntry(root, QStringLiteral("شبكة المنزل"));
        auto bank = addEntry(root, QStringLiteral("البنك الأهلي"), "alex.morgan");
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
        auto sample = rtl ? bank : (theme == "dark" ? harbor : cloud);
        sample->setUrl(QStringLiteral("https://example.test/%1").arg(rtl ? QStringLiteral("bank") : sample->title().toLower()));
        sample->setTags("Favorite");
        db->markAsClean();

        auto& window = *m_mainWindow;
        const auto searchEdit = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(searchEdit);
        auto widget = std::make_unique<DatabaseWidget>(db);
        auto tabs = window.findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([tabs, &widget, &window, searchEdit] {
            searchEdit->clear();
            tabs->removeTab(tabs->indexOf(widget.get()));
            window.hide();
        });
        window.resize(1120, 860);
        window.show();
        if (filename == QStringLiteral("main-arabic-warm-light.png")) {
            const auto switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
            const auto settings = widget->findChild<QToolButton*>("qaflRailSettings");
            QVERIFY(switcher && settings && settings->isVisible());
            QCOMPARE(switcher->accessibleDescription(), QString());
            QCOMPARE(settings->text(), QStringLiteral("الإعدادات"));
        }
        auto view = widget->entryView();
        view->setCurrentEntry(sample);
        view->scrollTo(view->indexFromEntry(sample));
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
        QCOMPARE(label->size(), cards ? QSize(64, 64) : QSize(24, 24));
        QTRY_COMPARE(label->pixmap().toImage(), expectedTile(sample, label, label->width()).toImage());
        QCOMPARE(listIcon(sample).toImage(), expectedTile(sample, view, ColumnTileSize).toImage());
        QCOMPARE(listIcon(sample, QIcon::Selected).toImage(), listIcon(sample).toImage());
        QCOMPARE(listIcon(builtIn).toImage(), databaseIcons()->icon(5).toImage());
        QCOMPARE(listIcon(custom).toImage(), entryIconPixmap(custom, Default, view, ColumnTileSize).toImage());
        QCOMPARE(listIcon(custom, QIcon::Selected).toImage(), listIcon(custom).toImage());

        const auto row = view->visualRect(view->indexFromEntry(sample));
        QVERIFY(view->viewport()->rect().contains(QPoint(row.center().x(), row.top())));
        if (rtl) {
            const auto* hint = searchEdit->findChild<QWidget*>("qaflSearchHint");
            QVERIFY(hint && hint->isVisible());
            searchEdit->setText(QStringLiteral("GitHub"));
            const auto* saveAction = window.findChild<QAction*>("saveIcon");
            const QToolButton* clearButton = nullptr;
            for (const auto* button : searchEdit->findChildren<QToolButton*>()) {
                if (button->isVisible() && button->defaultAction() != saveAction
                    && button->geometry().center().x() < searchEdit->width() / 2) {
                    clearButton = button;
                    break;
                }
            }
            QVERIFY(clearButton);
            searchEdit->clear();
            QVERIFY(hint->isVisible());
            QVERIFY(!clearButton->isVisible() || !hint->geometry().intersects(clearButton->geometry()));
        }
        const auto viewport = view->viewport()->grab();
        const auto image = viewport.toImage();
        const auto scale = viewport.devicePixelRatio();
        const auto accent = QColor(Qafl::current().accent);
        const auto pixel = [&](int fromStart, int y) {
            const int x = qFloor((fromStart + 0.5) * scale);
            return image.pixelColor(rtl ? image.width() - 1 - x : x, qFloor((y + 0.5) * scale));
        };
        if (cards) {
            const QColor listBg(Qafl::current().bgWindow);
            const QColor sheet(Qafl::current().bgSurface);
            // The open item's row is one surface with its sheet: inset where it starts, open where it ends.
            QCOMPARE(pixel(2, row.center().y()), listBg);
            QCOMPARE(pixel(14, row.center().y()), sheet);
            QCOMPARE(pixel(view->viewport()->width() - 1, row.center().y()), sheet);
        } else {
            for (const int y : {row.top(), row.center().y(), row.bottom()}) {
                for (int x = 0; x < 3; ++x) {
                    QCOMPARE(pixel(x, y), accent);
                }
                QVERIFY(pixel(3, y) != accent);
                QVERIFY(pixel(view->viewport()->width() - 1, y) != accent);
            }
        }

        if (!directory.isEmpty() && !filename.isEmpty()) {
            QVERIFY(QDir().mkpath(directory));
            const auto capture = window.findChild<QAction*>("actionAllowScreenCapture");
            QVERIFY(capture);
            const auto restoreCapture = qScopeGuard([capture, checked = capture->isChecked()] {
                capture->setChecked(checked);
            });
            capture->setChecked(true);
            const auto banner = window.findChild<MessageWidget*>("globalMessageWidget");
            QVERIFY(banner);
            banner->hideMessage();
            QCoreApplication::processEvents();
            const auto path = QDir(directory).filePath(filename);
            QVERIFY2(window.grab().save(path), qPrintable(path));
        }

        const auto originalTile = label->pixmap().toImage();
        setNeutrals(cool ? Neutrals::Warm : Neutrals::Cool);
        QTRY_COMPARE(label->pixmap().toImage(), expectedTile(sample, label, label->width()).toImage());
        QCOMPARE(listIcon(sample).toImage(), expectedTile(sample, view, ColumnTileSize).toImage());
        if (theme == "light") {
            QCOMPARE(label->pixmap().toImage(), originalTile);
        } else {
            QVERIFY(label->pixmap().toImage() != originalTile);
        }

        // The same open list, search results and details header respond to saving the control.
        ApplicationSettingsWidget settings;
        settings.loadSettings();
        const auto choice = settings.findChild<QComboBox*>("qaflLetterTiles");
        const auto iconStyle = settings.findChild<QComboBox*>("qaflIconStyle");
        QVERIFY(choice && iconStyle);
        const auto appearance = settings.findChild<QWidget*>("qaflSettingsAppearancePage");
        QVERIFY(appearance && appearance->isAncestorOf(choice) && appearance->isAncestorOf(iconStyle));
        QVERIFY(!choice->isHidden());
        QCOMPARE(choice->count(), 3);
        QCOMPARE(choice->currentIndex(), 0);
        if (language == "en") {
            QCOMPARE(choice->itemText(0), QString("Default-icon entries"));
            QCOMPARE(choice->itemText(1), QString("Always"));
            QCOMPARE(choice->itemText(2), QString("Never"));
        } else {
            auto neutrals = settings.findChild<QComboBox*>("qaflNeutrals");
            auto neutralsLabel = settings.findChild<QLabel*>("qaflNeutralsLabel");
            QVERIFY(neutrals && neutralsLabel);
            QCOMPARE(neutralsLabel->text(), QStringLiteral("نمط الأسطح"));
            const auto themeLabel = settings.findChild<QLabel*>("qaflThemeLabel");
            QVERIFY(themeLabel);
            QCOMPARE(themeLabel->text(), QStringLiteral("المظهر"));
            QCOMPARE(neutrals->itemText(0), QStringLiteral("رملي دافئ / أزرق ليلي"));
            QCOMPARE(neutrals->itemText(1), QStringLiteral("رمادي بارد / فحمي"));
        }
        const auto grid = settings.findChild<QGridLayout*>("gridLayout_3");
        QVERIFY(grid);
        choice->setCurrentIndex(1);
        Qafl::Settings::saveAppearanceControls(grid);
        QCOMPARE(ini.value("MainWindow/LetterTiles").toString(), QString("always"));
        QCOMPARE(listIcon(builtIn).toImage(), expectedTile(builtIn, view, ColumnTileSize).toImage());
        QCOMPARE(listIcon(custom).toImage(), entryIconPixmap(custom, Default, view, ColumnTileSize).toImage());
        view->setCurrentEntry(builtIn);
        QTRY_COMPARE(label->pixmap().toImage(), expectedTile(builtIn, label, label->width()).toImage());
        choice->setCurrentIndex(2);
        Qafl::Settings::saveAppearanceControls(grid);
        QTRY_COMPARE(label->pixmap().toImage(), databaseIcons()->icon(5, Large).toImage());
        QCOMPARE(ini.value("MainWindow/LetterTiles").toString(), QString("never"));

        choice->setCurrentIndex(0);
        Qafl::Settings::saveAppearanceControls(grid);
        QCOMPARE(ini.value("MainWindow/LetterTiles").toString(), QString("default"));
        applyListSearch(&window, QStringLiteral("title:\"%1\"").arg(sample->title()));
        QTRY_COMPARE(view->model()->rowCount(), 1);
        view->setCurrentEntry(sample);
        QCOMPARE(listIcon(sample).toImage(), expectedTile(sample, view, ColumnTileSize).toImage());
        QCOMPARE(sample->iconNumber(), 0);
        QCOMPARE(builtIn->iconNumber(), 5);
        QCOMPARE(custom->iconUuid(), customUuid);

        setListStyle(cards ? ListStyle::Columns : ListStyle::Cards);
        QTRY_COMPARE(label->size(), cards ? QSize(24, 24) : QSize(64, 64));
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

    void testVaultViewsHaveAccessibleNames()
    {
        EditFixture fixture(m_mainWindow.get());
        for (const auto& item : {qMakePair(static_cast<QWidget*>(fixture.widget->entryView()), QStringLiteral("Items")),
                                 qMakePair(fixture.widget->findChild<QWidget*>("groupView"), QStringLiteral("Folders")),
                                 qMakePair(fixture.widget->findChild<QWidget*>("tagView"), QStringLiteral("Tags"))}) {
            QVERIFY(item.first);
            auto* accessible = QAccessible::queryAccessibleInterface(item.first);
            QVERIFY(accessible);
            QCOMPARE(accessible->text(QAccessible::Name), item.second);
        }
    }

    void testSelectedCardShowsKeyboardFocus()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* view = fixture.widget->entryView();
        const auto index = view->indexFromEntry(fixture.entry);
        QVERIFY(index.isValid());
        QStyleOptionViewItem option;
        option.initFrom(view);
        option.widget = view;
        option.rect = QRect(0, 0, 500, 56);
        // D1: this sample is first in its letter group, so the row carries a
        // 28px letter strip above the card; size the manual rect from the delegate.
        option.rect.setHeight(view->itemDelegateForIndex(index)->sizeHint(option, index).height());
        option.state = QStyle::State_Enabled | QStyle::State_Selected | QStyle::State_HasFocus;
        const auto render = [&] {
            QImage image(option.rect.size(), QImage::Format_RGB32);
            image.fill(QColor(Qafl::current().bgWindow));
            QPainter painter(&image);
            view->itemDelegateForIndex(index)->paint(&painter, option, index);
            painter.end();
            return image;
        };
        const auto idle = render();
        option.state |= QStyle::State_KeyboardFocusChange;
        const auto focused = render();
        // Focus ring sits on the card pill, below any letter strip: scan the
        // centre column for the accent ring near the top of the card.
        bool foundRing = false;
        for (int y = 0; y < qMin(40, focused.height()) && !foundRing; ++y) {
            foundRing = focused.pixelColor(option.rect.center().x(), y) == QColor(Qafl::current().accent);
        }
        QVERIFY(foundRing);
        QVERIFY(focused != idle);
    }

    void testClearSearchKeepsKeyboardFocusIndicator()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* tags = fixture.widget->findChild<QAbstractItemView*>("tagView");
        QVERIFY(tags);
        QModelIndex clearSearch;
        for (int row = 0; row < tags->model()->rowCount(); ++row) {
            const auto index = tags->model()->index(row, 0);
            if (index.data(Qt::UserRole).toString().isEmpty()) {
                clearSearch = index;
                break;
            }
        }
        QVERIFY(clearSearch.isValid());

        QStyleOptionViewItem option;
        option.initFrom(tags);
        option.index = clearSearch;
        option.widget = tags;
        option.state = QStyle::State_Enabled | QStyle::State_Selected | QStyle::State_HasFocus
                       | QStyle::State_KeyboardFocusChange;
        Qafl::Painter::OptionStorage storage;
        const auto* styled = Qafl::Painter::adjustControlOption(QStyle::CE_ItemViewItem, &option, storage);
        QVERIFY(styled->state.testFlag(QStyle::State_HasFocus));
        QVERIFY(!styled->state.testFlag(QStyle::State_Selected));
    }

    void testSortAndTypeFilterInTabOrder()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* sort = fixture.widget->findChild<QToolButton*>("qaflCardSort");
        auto* view = fixture.widget->entryView();
        auto* typeFilter = fixture.widget->findChild<QToolButton*>("qaflTypeFilter");
        auto* several = fixture.widget->findChild<QToolButton*>("qaflSelectSeveral");
        QVERIFY(sort && typeFilter && several);
        QTRY_VERIFY(sort->isVisible() && typeFilter->isVisible() && several->isVisible());
        sort->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(sort->hasFocus());
        QTest::keyClick(sort, Qt::Key_Space);
        auto* menu = sort->findChild<QMenu*>();
        QTRY_VERIFY(menu && menu->isVisible());
        QCOMPARE(menu->actions().size(), 4); // Title, Last modified, Date created, Recently used
        QTest::keyClick(menu, Qt::Key_Escape);
        QTRY_VERIFY(!menu->isVisible());
        // The head of the list in the order it is read: its title, the sort, choosing several.
        typeFilter->setFocus(Qt::TabFocusReason);
        QTest::keyClick(typeFilter, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), sort);
        QTest::keyClick(sort, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), several);
        QTest::keyClick(several, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), view);
        QTest::keyClick(view, Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(QApplication::focusWidget(), several);
    }

    void testFavorites_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::newRow("light") << QStringLiteral("light");
        QTest::newRow("dark") << QStringLiteral("dark");
    }

    void testFavorites()
    {
        QFETCH(QString, theme);
        const auto previousTheme = config()->get(Config::GUI_ApplicationTheme);
        const auto restoreTheme = qScopeGuard([previousTheme] {
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            kpxcApp->applyTheme();
        });
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        const auto clock = CardClock::install();

        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto work = db->rootGroup()->children().constFirst();
        auto legacy = work->entries().constFirst();
        legacy->setTags("favorite; FAVORITE; Work");
        auto nearMatch = work->entries().constLast();
        nearMatch->setTags("Favorites");
        setEntryDates(sample, Clock::currentDateTime().addDays(-1), Clock::currentDateTime().addDays(-2));
        db->markAsClean();

        auto widget = std::make_unique<DatabaseWidget>(db);
        auto tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1120, 760);
        m_mainWindow->show();
        auto view = widget->entryView();
        auto sidebar = widget->findChild<QListView*>("tagView");
        auto preview = widget->findChild<EntryPreviewWidget*>();
        QVERIFY(sidebar && preview);
        auto star = preview->findChild<QToolButton*>("qaflFavoriteButton");
        auto chips = preview->findChild<TagsEdit*>("entryTagsList");
        auto copyUser = preview->findChild<QToolButton*>("qaflCopyUsername");
        auto copyPassword = preview->findChild<QToolButton*>("qaflCopyPassword");
        auto copyUrl = preview->findChild<QToolButton*>("qaflCopyWebsite");
        QVERIFY(star && chips && copyUser && copyPassword && copyUrl);
        auto banner = widget->findChild<QLabel*>("SearchBanner");
        QVERIFY(banner);

        view->clearSelection();
        view->setCurrentEntry(sample);
        QTRY_VERIFY(star->isVisible());
        QVERIFY(star->isEnabled());
        QCOMPARE(star->size(), QSize(36, 36));
        QVERIFY(!star->isChecked());
        QCOMPARE(star->accessibleName(), QStringLiteral("Add to Favorites"));
        QCOMPARE(star->accessibleName(), star->toolTip());
        QVERIFY(copyUser->isHidden() && copyPassword->isHidden() && copyUrl->isHidden());
        auto* usernameRow = preview->findChild<QWidget*>(QStringLiteral("qaflUsernameRow"));
        auto* passwordRow = preview->findChild<QWidget*>(QStringLiteral("qaflPasswordRow"));
        auto* websiteRow = preview->findChild<QWidget*>(QStringLiteral("qaflWebsiteRow"));
        QVERIFY(usernameRow && passwordRow && websiteRow);
        const auto focusRow = [](QWidget* row) {
            for (int i = 0; i < 100; ++i) {
                QTest::mouseMove(row, QPoint(8, 8));
                row->setFocus();
                QCoreApplication::processEvents();
                if (row->hasFocus()) {
                    break;
                }
                QTest::qWait(20);
            }
        };
        focusRow(usernameRow);
        QTRY_VERIFY(copyUser->isVisible());
        focusRow(passwordRow);
        QTRY_VERIFY(copyPassword->isVisible());
        focusRow(websiteRow);
        QTRY_VERIFY(copyUrl->isVisible());

        const auto originalTags = sample->tagList();
        const auto previousModified = sample->timeInfo().lastModificationTime();
        const auto historyCount = sample->historyItems().size();
        QTest::mouseClick(star, Qt::LeftButton);
        QCOMPARE(sample->tagList(), QStringList({"Favorite", "Health", "Personal"}));
        QCOMPARE(sample->historyItems().size(), historyCount + 1);
        QCOMPARE(sample->historyItems().constLast()->tagList(), originalTags);
        QVERIFY(sample->timeInfo().lastModificationTime() > previousModified);
        QTRY_VERIFY(db->isModified());
        QVERIFY(star->isChecked());
        QCOMPARE(star->accessibleName(), QStringLiteral("Remove from Favorites"));
        QCOMPARE(star->accessibleName(), star->toolTip());
        QCOMPARE(chips->tags(), originalTags);

        widget->switchToEntryEdit();
        auto edit = widget->findChild<QWidget*>("qaflEditCard");
        QVERIFY(edit && edit->isVisible());
        auto tagEdit = edit->findChild<TagsEdit*>("qaflEditTags");
        QVERIFY(tagEdit);
        QCOMPARE(tagEdit->tags(), originalTags);
        QVERIFY(Qafl::Layout::isFavorite(sample));
        QTest::keyClick(edit->findChild<QLineEdit*>("qaflEditTitle"), Qt::Key_Escape);
        QTRY_VERIFY(!widget->isEntryEditActive());

        // Favorites are the first choice in the title of the list.
        const auto showFavorites = [&widget] {
            auto* all = widget->findChild<QToolButton*>("qaflAllItems");
            QVERIFY(all);
            all->click();
            auto* title = widget->findChild<QToolButton*>("qaflTypeFilter");
            auto* menu = widget->findChild<QMenu*>("qaflTypeFilterMenu");
            QVERIFY(title && menu);
            title->click();
            QCoreApplication::processEvents();
            auto* favorites = menu->findChild<QAction*>("qaflAttributeFilter_favorite");
            QVERIFY(favorites);
            favorites->trigger();
            menu->hide();
            QCoreApplication::processEvents();
        };
        QCOMPARE(sidebar->model()->index(0, 0).data().toString(), QStringLiteral("Favorites"));
        for (int row = 1; row < sidebar->model()->rowCount(); ++row) {
            QVERIFY(sidebar->model()->index(row, 0).data().toString().compare("Favorite", Qt::CaseInsensitive) != 0);
        }
        widget->setSearchLimitGroup(true);
        showFavorites();
        QTRY_COMPARE(Qafl::Cards::entryCount(view), 2);
        QVERIFY(view->indexFromEntry(sample).isValid());
        QVERIFY(view->indexFromEntry(legacy).isValid());
        QVERIFY(!view->indexFromEntry(nearMatch).isValid());
        view->setCurrentEntry(sample);
        QTRY_VERIFY(star->isVisible() && star->isChecked());

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!directory.isEmpty()) {
            QVERIFY(QDir().mkpath(directory));
            QCoreApplication::processEvents();
            QVERIFY(m_mainWindow->grab().save(QDir(directory).filePath(QStringLiteral("favorites-%1.png").arg(theme))));
        }

        QTest::mouseClick(star, Qt::LeftButton);
        QCOMPARE(sample->tagList(), originalTags);
        QCOMPARE(sample->historyItems().size(), historyCount + 2);
        QTRY_COMPARE(Qafl::Cards::entryCount(view), 1);
        // The one beside it opens.
        QTRY_COMPARE(view->currentEntry(), legacy);
        QTRY_VERIFY(star->isChecked());
        QCOMPARE(chips->tags(), QStringList({"Work"}));
        QVERIFY(copyUser->isHidden() && copyPassword->isHidden() && copyUrl->isHidden());

        QTest::mouseClick(star, Qt::LeftButton);
        QCOMPARE(legacy->tagList(), QStringList({"Work"}));
        QCOMPARE(legacy->historyItems().size(), 1);
        QTRY_COMPARE(Qafl::Cards::entryCount(view), 0);
        QVERIFY(banner->isHidden());
        auto* message = widget->findChild<QLabel*>("qaflEmptyMessage");
        QVERIFY(message);
        QTRY_VERIFY(message->isVisible());
        QCOMPARE(message->text(), QStringLiteral("No favorites yet. Use the star in an item's details to add one."));
    }

    void testFavoriteDisabled()
    {
        setListStyle(ListStyle::Cards);
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        DatabaseWidget widget(db);
        widget.resize(1000, 720);
        widget.show();
        auto view = widget.entryView();
        auto star = widget.findChild<QToolButton*>("qaflFavoriteButton");
        QVERIFY(star);
        view->setCurrentEntry(sample);
        QTRY_VERIFY(star->isVisible() && star->isEnabled());
        const auto tags = sample->tagList();

        QFile file(QDir::temp().filePath(QStringLiteral("qafl-read-only-%1").arg(QUuid::createUuid().toString())));
        QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
        file.close();
        QVERIFY(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::ReadUser));
        const auto restorePermissions = qScopeGuard([&file] {
            file.setPermissions(QFileDevice::ReadOwner | QFileDevice::ReadUser | QFileDevice::WriteOwner
                                | QFileDevice::WriteUser);
            file.remove();
        });
        QVERIFY(!QFileInfo(file.fileName()).isWritable());
        db->setFilePath(file.fileName());
        QVERIFY(!star->isEnabled());
        star->click();
        QCOMPARE(sample->tagList(), tags);
        db->setFilePath(QString());
        QVERIFY(star->isEnabled());

        db->recycleEntry(sample);
        auto bin = db->metadata()->recycleBin();
        QVERIFY(bin);
        widget.groupView()->setCurrentGroup(bin);
        view->clearSelection();
        view->setCurrentEntry(sample);
        auto* restore = widget.findChild<QPushButton*>("qaflRestoreButton");
        QTRY_VERIFY(restore && restore->isVisible());
        QVERIFY(star->isHidden());
        QVERIFY(!star->isEnabled());
        star->click();
        QCOMPARE(sample->tagList(), tags);

        db->markAsClean();
        QVERIFY(widget.lock());
        QVERIFY(widget.isLocked());
        QVERIFY(!star->isEnabled());
    }

    void testDateSections_data()
    {
        QTest::addColumn<QString>("language");
        QTest::newRow("light") << QStringLiteral("en_US");
        QTest::newRow("rtl") << QStringLiteral("ar_EG");
    }

    void testDateSections()
    {
        QFETCH(QString, language);
        const QLocale locale(language);
        const bool rtl = locale.textDirection() == Qt::RightToLeft;
        const auto previousLanguage = config()->get(Config::GUI_Language);
        const auto previousLocale = QLocale();
        const auto previousDirection = qApp->layoutDirection();
        const auto restoreLanguage = qScopeGuard([previousLanguage, previousLocale, previousDirection] {
            config()->set(Config::GUI_Language, previousLanguage);
            QLocale::setDefault(previousLocale);
            QApplication::setLayoutDirection(previousDirection);
        });
        const auto translators = installTestLanguage(rtl ? "ar" : "en");
        config()->set(Config::GUI_Language, language);
        QLocale::setDefault(locale);
        QApplication::setLayoutDirection(locale.textDirection());
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        const auto clock = CardClock::install();

        auto db = makeDatabase();
        auto root = db->rootGroup();
        root->setName(rtl ? QStringLiteral("حساباتي") : QStringLiteral("My vault"));
        root->children().constFirst()->setName(rtl ? QStringLiteral("العمل") : QStringLiteral("Work"));
        const QStringList titles = rtl ? QStringList({"حساب البريد", "البوابة الطبية", "مساحة العمل", "حساب السفر",
                                                      "حساب الجامعة", "خدمة الاستضافة", "خزانة المستندات"})
                                       : QStringList({"Northstar Mail", "Cedar Health Portal", "Studio Portal",
                                                      "Trailhead Rewards", "Beacon University", "Cloudberry Drive",
                                                      "Document Library"});
        const QList<QDate> dates{QDate(2026, 6, 18), QDate(2026, 6, 18), QDate(2026, 6, 17), QDate(2026, 6, 16),
                                 QDate(2026, 6, 8), QDate(2026, 3, 2), QDate(2025, 11, 4)};
        QList<Entry*> entries;
        for (int i = 0; i < titles.size(); ++i) {
            auto entry = addEntry(root, titles.at(i), QStringLiteral("alex"));
            if (i == 1) {
                entry->setPassword("example-only");
                entry->setUrl("https://cedar.example");
                entry->setTags(rtl ? QStringLiteral("الصحة") : QStringLiteral("Health"));
            }
            setEntryDates(entry,
                          dates.at(i).startOfDay().addSecs(3600 * (12 - i)),
                          dates.at(titles.size() - i - 1).startOfDay().addSecs(3600 * i));
            entries.append(entry);
        }

        auto widget = std::make_unique<DatabaseWidget>(db);
        auto tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1120, 800);
        m_mainWindow->show();
        auto view = widget->entryView();
        auto sort = widget->findChild<QToolButton*>("qaflCardSort");
        QVERIFY(sort);
        QTRY_VERIFY(sort->isVisible());
        QCOMPARE(view->layoutDirection(), locale.textDirection());
        QCOMPARE(view->model()->rowCount(), entries.size());
        auto menu = sort->findChild<QMenu*>();
        QVERIFY(menu);
        QVERIFY(!sort->menu()); // opened by hand, so Qt never draws its menu indicator under the text
        QCOMPARE(menu->actions().size(), 4); // Title, Last modified, Date created, Recently used
        menu->actions().at(1)->trigger();
        QCOMPARE(Qafl::Settings::cardSort(), CardSort::Modified);
        // D1: the icon-only sort button shows the current sort in its tooltip
        // (localized "Sort: <choice>" in the RTL row).
        QCOMPARE(sort->toolTip(), sort->accessibleName());
        QVERIFY(sort->toolTip().contains(menu->actions().at(1)->text()));
        QCOMPARE(sort->text(), QString());
        QSettings ini(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
        QCOMPARE(ini.value("MainWindow/CardSort").toString(), QStringLiteral("modified"));

        auto model = view->model();
        const auto status = m_mainWindow->findChild<QLabel*>("statusBarLabel");
        QVERIFY(status);
        // The footer leads with the item count, then the save state.
        QVERIFY2(status->text().endsWith(MainWindow::tr("Unsaved changes")), qPrintable(status->text()));
        QVERIFY2(status->text().startsWith(MainWindow::tr("%n item(s)", "", int(entries.size()))),
                 qPrintable(status->text()));
        QCOMPARE(Qafl::Cards::entryCount(view), entries.size());
        QCOMPARE(model->rowCount(), entries.size() + 6);
        const auto year = locale.language() == QLocale::Arabic ? QStringLiteral("٢٠٢٥") : QStringLiteral("2025");
        const QStringList sections = rtl ? QStringList({"اليوم", "أمس", "هذا الأسبوع", "هذا الشهر"})
                                         : QStringList({"Today", "Yesterday", "This week", "This month"});
        QStringList labels;
        QList<Entry*> ordered;
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, EntryModel::Title);
            if (Qafl::Cards::isSectionHeader(index)) {
                QCOMPARE(index.flags(), Qt::NoItemFlags);
                QVERIFY(view->entryFromIndex(index) == nullptr);
                QCOMPARE(view->sizeHintForRow(row), 28);
                labels.append(index.data().toString());
            } else {
                ordered.append(view->entryFromIndex(index));
            }
        }
        QCOMPARE(ordered, entries);
        QCOMPARE(labels, sections + QStringList({locale.standaloneMonthName(3, QLocale::LongFormat), year}));

        view->setFocus();
        QTest::keyClick(view, Qt::Key_End);
        QCOMPARE(view->currentEntry(), entries.constLast());
        QTest::keyClick(view, Qt::Key_Home);
        QCOMPARE(view->currentEntry(), entries.constFirst());
        QTest::keyClick(view, Qt::Key_Down);
        QTest::keyClick(view, Qt::Key_Down);
        QCOMPARE(view->currentEntry(), entries.at(2));
        QTest::keyClick(view, Qt::Key_Up);
        QCOMPARE(view->currentEntry(), entries.at(1));
        QTest::keyClick(view, Qt::Key_PageDown);
        QVERIFY(view->currentEntry() && view->currentEntry() != entries.at(1));
        QTest::keyClick(view, Qt::Key_PageUp);
        QVERIFY(view->currentEntry());
        view->selectAll();
        QCOMPARE(view->numberOfSelectedEntries(), entries.size());
        QCOMPARE(view->selectedEntries().size(), entries.size());
        QVERIFY(view->selectedEntries().contains(entries.constFirst()));
        view->setCurrentEntry(entries.at(1));
        view->scrollToTop();

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!directory.isEmpty()) {
            QVERIFY(QDir().mkpath(directory));
            QCoreApplication::processEvents();
            const QDir shots(directory);
            QVERIFY(m_mainWindow->grab().save(shots.filePath(rtl ? "dates-rtl.png" : "dates-light.png")));
            if (!rtl) {
                const auto origin = sort->mapToGlobal(QPoint(0, sort->height()));
                menu->popup(origin);
                QTRY_VERIFY(menu->isVisible());
                auto windowShot = m_mainWindow->grab();
                QPainter painter(&windowShot);
                painter.drawPixmap(m_mainWindow->mapFromGlobal(menu->mapToGlobal(QPoint())), menu->grab());
                painter.end();
                QVERIFY(windowShot.save(shots.filePath("sort-menu-light.png")));
                menu->hide();
            }
        }

        widget->search("alex");
        QVERIFY(view->inSearchMode());
        QCOMPARE(Qafl::Cards::entryCount(view), 7);
        QCOMPARE(view->model()->index(0, EntryModel::Title).data().toString(), labels.constFirst());
        QCOMPARE(view->currentEntry(), entries.constFirst());
        menu->actions().at(2)->trigger();
        QCOMPARE(Qafl::Settings::cardSort(), CardSort::Created);
        QCOMPARE(view->entryFromIndex(view->model()->index(1, EntryModel::Title)), entries.constLast());
        QCOMPARE(view->currentEntry(), entries.constFirst());
        setListStyle(ListStyle::Columns);
        QVERIFY(sort->isHidden() || !sort->isVisible());
        QCOMPARE(view->model()->rowCount(), 7);
        QCOMPARE(view->currentEntry(), entries.constFirst());
        setListStyle(ListStyle::Cards);
        QVERIFY(sort->isVisible());
        QCOMPARE(view->model()->rowCount(), 13);
        menu->actions().constFirst()->trigger();
        QCOMPARE(view->model()->rowCount(), 7);
        QCOMPARE(view->currentEntry(), entries.constFirst());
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

    void testDateSortPerformance()
    {
        setListStyle(ListStyle::Cards);
        const auto clock = CardClock::install();
        auto db = makeDatabase();
        auto group = db->rootGroup()->children().constFirst();
        const auto now = Clock::currentDateTime();
        for (int i = 0; i < 5000; ++i) {
            auto entry = addEntry(group, QString(i % 2 ? "Quarterly account %1" : "Annual account %1").arg(i), "alex");
            const auto modified = now.addDays(-((i * 79) % 720)).addSecs(-i);
            setEntryDates(entry, modified, modified);
        }

        // Alternate the order of the two sorts to reduce the effect of UI cache warming.
        std::array<std::array<QList<qint64>, 3>, 2> samples;
        for (int run = 0; run <= 7; ++run) {
            for (int pass = 0; pass < 2; ++pass) {
                const int mode = (run + pass) % 2;
                setCardSort(mode == 0 ? CardSort::Title : CardSort::Modified);
                DatabaseWidget widget(db);
                widget.resize(1000, 700);
                widget.show();
                auto view = widget.entryView();
                const auto draw = [view] {
                    QCoreApplication::processEvents();
                    view->viewport()->repaint();
                };
                draw();
                QElapsedTimer timer;
                timer.start();
                widget.groupView()->setCurrentGroup(group);
                draw();
                const auto display = timer.nsecsElapsed();
                QCOMPARE(Qafl::Cards::entryCount(view), 5000);

                const int last = view->model()->rowCount() - 1;
                timer.restart();
                for (int step = 0; step <= 8; ++step) {
                    auto index = view->model()->index(last * step / 8, EntryModel::Title);
                    if (Qafl::Cards::isSectionHeader(index)) {
                        index = index.siblingAtRow(index.row() + 1);
                    }
                    view->scrollTo(index, QAbstractItemView::PositionAtTop);
                    draw();
                }
                const auto scroll = timer.nsecsElapsed();

                timer.restart();
                widget.search("title:Quarterly");
                draw();
                const auto search = timer.nsecsElapsed();
                QCOMPARE(Qafl::Cards::entryCount(view), 2500);
                if (run > 0) {
                    samples[mode][0].append(display);
                    samples[mode][1].append(scroll);
                    samples[mode][2].append(search);
                }
            }
        }

        const auto median = [](QList<qint64>& times) {
            std::sort(times.begin(), times.end());
            return times.at(times.size() / 2) / 1000000.0;
        };
        for (int operation = 0; operation < 3; ++operation) {
            const auto title = median(samples[0][operation]);
            const auto modified = median(samples[1][operation]);
            constexpr std::array names{"display", "scroll", "search"};
            qInfo("5000 entries %s (7-run median): Title %.2f ms, Last modified %.2f ms (%+.1f%%)",
                  names[operation],
                  title,
                  modified,
                  (modified / title - 1) * 100);
        }
    }

    void testRecycleUndoAndRestore()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* database = fixture.widget.get();
        auto* entry = fixture.entry;
        auto* original = new Group;
        original->setUuid(QUuid::createUuid());
        original->setName(QStringLiteral("Personal"));
        original->setParent(fixture.db->rootGroup());
        entry->setGroup(original);
        database->groupView()->setCurrentGroup(original);
        database->entryView()->setCurrentEntry(entry);
        database->entryView()->setFocus();

        const auto currentToast = [&] {
            for (auto* toast : fixture.window->findChildren<QWidget*>("qaflActionToast")) {
                if (toast->isVisible()) {
                    return toast;
                }
            }
            return static_cast<QWidget*>(nullptr);
        };
        database->deleteEntries({entry}, false);
        QVERIFY(entry->isRecycled());
        QTRY_VERIFY(currentToast());
        auto* undo = currentToast()->findChild<QPushButton*>("qaflToastUndo");
        QVERIFY(undo);
        QCOMPARE(undo->text(), QStringLiteral("Undo"));
        undo->click();
        QCOMPARE(entry->group(), original);
        QVERIFY(!currentToast());

        database->entryView()->setFocus();
        database->deleteEntries({entry}, false);
        QTRY_VERIFY(currentToast());
        QTest::keyClick(database->entryView(), Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(entry->group(), original);

        database->deleteEntries({entry}, false);
        auto* recycle = database->findChild<QToolButton*>("qaflRecycleBin");
        QVERIFY(recycle);
        QTRY_VERIFY(recycle->isVisible());
        recycle->click();
        QCoreApplication::processEvents();
        database->entryView()->clearSelection();
        database->entryView()->setCurrentEntry(entry);
        QCoreApplication::processEvents();
        auto* restore = database->findChild<QPushButton*>("qaflRestoreButton");
        QTRY_VERIFY(restore && restore->isVisible());
        QCOMPARE(restore->text(), QStringLiteral("Restore to Personal"));
        for (const auto* name : {"qaflFillButton", "qaflFavoriteButton", "qaflEditButton"}) {
            QVERIFY(database->findChild<QWidget*>(name)->isHidden());
        }
        const auto* itemDelete = fixture.window->findChild<QAction*>("actionEntryDelete");
        QCOMPARE(itemDelete->text(), QStringLiteral("Delete permanently"));
        restore->click();
        QCOMPARE(entry->group(), original);

        database->deleteEntries({entry}, false);
        entry->setPreviousParentGroupUuid(QUuid::createUuid());
        database->entryView()->setCurrentEntry(entry);
        QTRY_VERIFY(restore->isVisible());
        QCOMPARE(restore->text(), QStringLiteral("Restore"));
        restore->click();
        QCOMPARE(entry->group(), fixture.db->rootGroup());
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

        const auto tagsVaultKey = [&widget] {
            const auto db = widget.database();
            const QString identity = !db->filePath().isEmpty()
                                         ? QFileInfo(db->filePath()).absoluteFilePath()
                                         : QStringLiteral("uuid:%1").arg(db->uuid().toString());
            return QStringLiteral("Sidebar/TagsExpanded/%1")
                .arg(QString::fromLatin1(
                    QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(16)));
        };

        const auto tags = widget.findChild<QListView*>("tagView");
        const auto header = widget.findChild<QAbstractButton*>("qaflTagsHeader");
        QVERIFY(tags);
        QVERIFY(header);
        const auto accessibleHeader = QAccessible::queryAccessibleInterface(header);
        QVERIFY(accessibleHeader);
        QCOMPARE(accessibleHeader->text(QAccessible::Name), QStringLiteral("Tags"));
        QVERIFY(accessibleHeader->state().focusable);
        const auto section = tags->parentWidget();
        const auto splitter = qobject_cast<QSplitter*>(section->parentWidget());
        QVERIFY(splitter);
        // D1: collapsed by default for this vault.
        QVERIFY(!header->isChecked());
        QVERIFY(!tags->isVisible());
        header->click();
        QCoreApplication::processEvents();
        QVERIFY(header->isChecked());
        QVERIFY(tags->isVisible());
        QTRY_COMPARE(tags->model()->rowCount(), 8);
        const std::array searchIcons{"dialog-close", "list", "entry-expire", "shield-alert", "totp", "tag", "tag"};
        QList<QImage> renderedSearchIcons;
        for (int row = 0; row < int(searchIcons.size()); ++row) {
            QStyleOptionViewItem item;
            item.initFrom(tags);
            item.widget = tags;
            item.index = tags->model()->index(row + 1, 0);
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
        QTRY_COMPARE(section->height(), header->sizeHint().height() + 4);
        {
            // D1: remembered per vault, not in the old global key.
            QSettings checkIni(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
            QVERIFY(checkIni.contains(tagsVaultKey()));
            QCOMPARE(checkIni.value(tagsVaultKey()).toBool(), false);
            QVERIFY(!checkIni.contains("MainWindow/TagsExpanded"));
        }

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
        QVERIFY(reopenedTags->isHidden());
        QTRY_COMPARE(section->height(), expandedHeight);
        {
            QSettings checkIni(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
            QVERIFY(checkIni.contains(tagsVaultKey()));
            QCOMPARE(checkIni.value(tagsVaultKey()).toBool(), true);
            QVERIFY(!checkIni.contains("MainWindow/TagsExpanded"));
        }
        QTest::mouseClick(header, Qt::LeftButton);
        QVERIFY(!tags->isVisible());
        QTest::mouseClick(header, Qt::LeftButton);
        QVERIFY(tags->isVisible());

        QStringList manyTags;
        for (int i = 0; i < 40; ++i) {
            manyTags.append(QStringLiteral("Tag %1").arg(i));
        }
        sample->setTags(manyTags.join(QLatin1Char(';')));
        QTRY_COMPARE(tags->model()->rowCount(), 46);
        QTRY_VERIFY(tags->height() <= splitter->contentsRect().height() * 2 / 5);
        QCOMPARE(tags->viewport()->height() % 34, 0);
        QTRY_VERIFY(tags->verticalScrollBar()->maximum() > 0);
        widget.resize(1000, 550);
        QTRY_VERIFY(tags->height() <= splitter->contentsRect().height() * 2 / 5);
        QCOMPARE(tags->viewport()->height() % 34, 0);
        sample->setTags("Health; Personal");
        QTRY_COMPARE(tags->model()->rowCount(), 8);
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
        const auto db = makeDatabase();
        addEntry(db->rootGroup()->children().constFirst(), QStringLiteral("Tagged item"))->setTags(QStringLiteral("Work"));
        DatabaseWidget widget(db);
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
        QTRY_VERIFY(tagsHeader->isVisible());
        QCOMPARE(tagsHeader->font().weight(), QFont::DemiBold);
        QTRY_COMPARE(tagsHeader->height(), qMax(28, tagsHeader->fontMetrics().height() + 8));
        QCOMPARE(tagsHeader->accessibleName(), QStringLiteral("Tags"));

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
        // The strip is flush with the window's edge: the place you are in continues into the page.
        QCOMPARE(groupPixel(0), QColor(Qafl::current().accentSubtle));
        QCOMPARE(groupPixel(6, -5), QColor(Qafl::current().accentSubtle));
        QCOMPARE(groupPixel(groupView->indentation() - 2), QColor(Qafl::current().accentSubtle));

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
        const auto previewSplitter = listSplitter(entryView);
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
            const auto detailsBody = preview->findChild<QWidget*>("qaflDetailsBody");
            const QSize expectedActionSize = (detailsBody && !detailsBody->isHidden()) ? QSize(28, 28) : QSize(24, 24);
            QCOMPARE(button->size(), expectedActionSize);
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
                    // Thin strokes are blended with the background, so close is enough.
                    const auto pixel = image.pixelColor(x, y);
                    const QColor text(t.textPrimary);
                    hasPrimaryText = qAbs(pixel.red() - text.red()) < 48 && qAbs(pixel.green() - text.green()) < 48
                                     && qAbs(pixel.blue() - text.blue()) < 48;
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
        // Qafl never shows a folder's KeePassXC details in the item pane (round 2 audit).
        QVERIFY(!preview->findChild<QWidget*>("pageGroup")->isVisible());

        widget.entryView()->selectionModel()->clear();
        widget.entryView()->setCurrentEntry(entry);
        QCOMPARE(widget.currentSelectedEntry(), entry);
        QTRY_VERIFY(preview->isVisible() && preview->height() >= 200);
        entry->setNotes("Example entry notes");
        QCoreApplication::processEvents();

        for (const auto name : {"entryUsernameTitleLabel", "entryPasswordTitleLabel", "entryExpirationTitleLabel"}) {
            auto label = preview->findChild<QLabel*>(name);
            QVERIFY2(label, name);
            label->ensurePolished();
            QCOMPARE(label->font().weight(), Qafl::Type::bodyStrong().weight());
            QCOMPARE(label->font().pointSizeF(), Qafl::Type::bodyStrong().pointSizeF());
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

    void testBulkSelection_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("filename");
        QTest::newRow("light") << QString("light") << QString("en") << QString("bulk-light.png");
        QTest::newRow("dark") << QString("dark") << QString("en") << QString("bulk-dark.png");
        QTest::newRow("arabic") << QString("light") << QString("ar") << QString("bulk-ar.png");
    }

    void testBulkSelection()
    {
        QFETCH(QString, theme);
        QFETCH(QString, language);
        QFETCH(QString, filename);
        const auto previousTheme = config()->get(Config::GUI_ApplicationTheme);
        const auto previousConfirm = config()->get(Config::Security_NoConfirmMoveEntryToRecycleBin);
        const auto previousPreview = config()->get(Config::GUI_HidePreviewPanel);
        const auto restore = qScopeGuard([=] {
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            config()->set(Config::Security_NoConfirmMoveEntryToRecycleBin, previousConfirm);
            config()->set(Config::GUI_HidePreviewPanel, previousPreview);
            kpxcApp->applyTheme();
        });
        config()->set(Config::GUI_ApplicationTheme, theme);
        config()->set(Config::Security_NoConfirmMoveEntryToRecycleBin, false);
        config()->set(Config::GUI_HidePreviewPanel, false);
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);
        const auto translators = installTestLanguage(language);
        const bool rtl = language == QStringLiteral("ar");

        const auto db = makeDatabase();
        db->metadata()->setRecycleBinEnabled(true);
        auto* root = db->rootGroup();
        root->setName(rtl ? QStringLiteral("خزنتي") : QStringLiteral("Personal vault"));
        auto* folder = root->children().first();
        folder->setUuid(QUuid::createUuid());
        folder->setName(rtl ? QStringLiteral("الأرشيف") : QStringLiteral("Archive"));
        const auto titles = rtl ? QStringList{QStringLiteral("البنك"),
                                              QStringLiteral("البريد"),
                                              QStringLiteral("الجامعة"),
                                              QStringLiteral("التخزين السحابي"),
                                              QStringLiteral("بوابة الصحة"),
                                              QStringLiteral("منتدى القراءة")}
                                : QStringList{"Aurora Bank", "Bluejay Mail", "Cedar Campus", "Daybreak Drive", "Elm Health", "Fern Library"};
        for (const auto& title : titles) {
            addEntry(root, title);
        }
        const auto entries = root->entries();
        entries.first()->setTags("favorite; Work");
        const auto clock = CardClock::install();
        setEntryDates(entries.first(), Clock::currentDateTime().addDays(-9), Clock::currentDateTime().addDays(-10));
        db->markAsClean();

        auto widget = std::make_unique<DatabaseWidget>(db);
        auto* tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1000, 700);
        m_mainWindow->show();
        m_mainWindow->activateWindow();
        QApplication::setActiveWindow(m_mainWindow.get());

        auto* view = widget->entryView();
        auto* preview = widget->findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        view->selectionModel()->clear();
        view->setCurrentEntry(entries.first());
        auto* bulk = preview->findChild<QWidget*>("qaflBulkSelection");
        auto* details = preview->findChild<QStackedWidget*>("stackedWidget", Qt::FindDirectChildrenOnly);
        auto* star = preview->findChild<QToolButton*>("qaflFavoriteButton");
        QVERIFY(bulk && details && star);
        auto* count = bulk->findChild<QLabel*>("qaflBulkCount");
        auto* overflow = bulk->findChild<QLabel*>("qaflBulkOverflow");
        auto* favorite = bulk->findChild<Qafl::ListRow*>("qaflBulkFavorite");
        auto* move = bulk->findChild<Qafl::ListRow*>("qaflBulkMove");
        auto* tag = bulk->findChild<Qafl::ListRow*>("qaflBulkTag");
        auto* remove = bulk->findChild<Qafl::ListRow*>("qaflBulkDelete");
        auto* done = bulk->findChild<QPushButton*>("qaflBulkDone");
        QVERIFY(count && overflow && favorite && move && tag && remove && done);
        QTRY_VERIFY(view->isVisible());
        const auto selectRow = [view](int row, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            const auto index = view->model()->index(row, EntryModel::Title);
            QTest::mouseClick(view->viewport(), Qt::LeftButton, modifiers, view->visualRect(index).center());
        };
        const auto leftOf = [&widget](QWidget* part) { return part->mapTo(widget.get(), QPoint()).x(); };
        selectRow(0);
        QVERIFY(bulk->isHidden());
        selectRow(1, Qt::ControlModifier);
        QTRY_VERIFY(bulk->isVisible() && !details->isVisible());
        QTRY_VERIFY(preview->width() >= Qafl::Settings::MinimumCardWidth
                    && (rtl ? leftOf(preview) + preview->width() <= leftOf(view)
                            : leftOf(preview) >= leftOf(view) + view->width()));
        QCOMPARE(count->text(), rtl ? QStringLiteral("تم تحديد عنصرين") : QStringLiteral("2 items selected"));
        QVERIFY(overflow->isHidden());
        selectRow(0);
        selectRow(2, Qt::ShiftModifier);
        QCOMPARE(view->selectedEntries().size(), 3);
        QTest::keyClick(view, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(view->selectedEntries().size(), entries.size());
        QCOMPARE(count->text(), rtl ? QStringLiteral("تم تحديد 6 عناصر") : QStringLiteral("6 items selected"));
        QVERIFY(overflow->isVisible());
        QCOMPARE(overflow->text(), QStringLiteral("+%1").arg(QLocale().toString(1)));
        // The first item lies on top of the pile, so it is the last child.
        auto tiles = bulk->findChildren<QLabel*>("qaflBulkTile");
        std::reverse(tiles.begin(), tiles.end());
        QCOMPARE(tiles.size(), 5);
        for (auto* tile : tiles) {
            QVERIFY(tile->isVisible() && !tile->pixmap().isNull());
        }
        QTRY_COMPARE(tiles.first()->x() > tiles.last()->x(), rtl);
        QCOMPARE(tiles.first()->geometry().intersected(tiles.at(1)->geometry()).width(), 14);
        QTRY_VERIFY(move->y() < tag->y() && tag->y() < favorite->y() && favorite->y() < remove->y());
        for (auto* action : {move, tag, favorite, remove}) {
            QVERIFY(action->height() >= 40);
            QVERIFY(!action->accessibleName().isEmpty());
        }
        QCoreApplication::processEvents();
        QTRY_VERIFY(bulk->isVisible() && bulk->width() >= Qafl::Settings::MinimumCardWidth
                    && m_mainWindow->rect().contains(QRect(bulk->mapTo(m_mainWindow.get(), QPoint()), bulk->size())));

        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!directory.isEmpty()) {
            QVERIFY(QDir().mkpath(directory));
            const auto path = QDir(directory).filePath(filename);
            QVERIFY2(m_mainWindow->grab().save(path), qPrintable(path));
        }

        view->setFocus();
        QTest::keyClick(view, Qt::Key_Tab);
        QTRY_COMPARE(qApp->focusWidget(), move);
        QTest::keyClick(move, Qt::Key_Tab);
        QCOMPARE(qApp->focusWidget(), tag);
        QTest::keyClick(tag, Qt::Key_Tab);
        QCOMPARE(qApp->focusWidget(), favorite);
        QTest::keyClick(favorite, Qt::Key_Tab);
        QCOMPARE(qApp->focusWidget(), remove);
        QTest::keyClick(remove, Qt::Key_Tab);
        QCOMPARE(qApp->focusWidget(), done);
        QTest::keyClick(done, Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(qApp->focusWidget(), remove);
        favorite->setFocus(Qt::OtherFocusReason);

        QCOMPARE(favorite->accessibleName(), EntryPreviewWidget::tr("Add to favorites"));
        QTest::keyClick(favorite, Qt::Key_Return);
        for (auto* entry : entries) {
            QVERIFY(entry->tagList().contains(QStringLiteral("Favorite"), Qt::CaseInsensitive));
            QCOMPARE(entry->historyItems().size(), entry == entries.first() ? 0 : 1);
        }
        QVERIFY(db->isModified());
        QCOMPARE(favorite->accessibleName(), EntryPreviewWidget::tr("Remove from favorites"));
        QTest::keyClick(favorite, Qt::Key_Escape);
        QCOMPARE(view->selectedEntries().size(), 1);
        QVERIFY(bulk->isHidden() && details->isVisible());
        QVERIFY(star->isVisible());
        QVERIFY(star->isChecked());
        QCOMPARE(qApp->focusWidget(), view);

        QTest::keyClick(view, Qt::Key_A, Qt::ControlModifier);
        favorite->click();
        for (auto* entry : entries) {
            QVERIFY(!entry->tagList().contains(QStringLiteral("Favorite"), Qt::CaseInsensitive));
        }
        QCOMPARE(entries.first()->tagList(), QStringList{"Work"});
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(star->isVisible() && !star->isChecked());
        QTest::keyClick(view, Qt::Key_A, Qt::ControlModifier);

        QTimer::singleShot(0, this, [&] {
            auto* popup = qobject_cast<QDialog*>(QApplication::activePopupWidget());
            QVERIFY(popup);
            const auto dismiss = qScopeGuard([popup] {
                if (popup->isVisible()) {
                    popup->reject();
                }
            });
            QCOMPARE(popup->objectName(), QStringLiteral("qaflBulkTagPopup"));
            auto* field = popup->findChild<QLineEdit*>("qaflBulkTagField");
            QVERIFY(field);
            QTest::keyClicks(field, " Review ");
            QTest::keyClick(field, Qt::Key_Return);
        });
        tag->click();
        for (auto* entry : entries) {
            QVERIFY(entry->tagList().contains(QStringLiteral("Review")));
            QVERIFY(entry->historyItems().size() >= 2);
        }

        setCardSort(CardSort::Modified);
        QTRY_VERIFY(Qafl::Cards::hasDateSections(view));
        QTest::keyClick(view, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(view->selectedEntries().size(), entries.size());
        QTimer::singleShot(0, this, [&] {
            auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(picker);
            const auto dismiss = qScopeGuard([picker] {
                if (picker->isVisible()) {
                    picker->reject();
                }
            });
            QCOMPARE(picker->objectName(), QStringLiteral("qaflBulkFolderPicker"));
            auto* folders = picker->findChild<QTreeView*>("qaflBulkFolders");
            auto* buttons = picker->findChild<QDialogButtonBox*>();
            QVERIFY(folders && buttons);
            auto* model = qobject_cast<GroupModel*>(folders->model());
            QVERIFY(model);
            folders->setCurrentIndex(model->index(folder));
            QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        move->click();
        QVERIFY(root->entries().isEmpty());
        QCOMPARE(folder->entries().size(), entries.size());
        for (auto* entry : entries) {
            QCOMPARE(entry->group(), folder);
            QCOMPARE(entry->previousParentGroup(), root);
        }

        widget->groupView()->setCurrentGroup(folder);
        view->setFocus();
        QTest::keyClick(view, Qt::Key_A, Qt::ControlModifier);
        QTRY_VERIFY(remove->isVisible() && remove->isEnabled());
        MessageBox::setNextAnswer(MessageBox::Cancel);
        remove->click();
        QCOMPARE(folder->entries().size(), entries.size());
        MessageBox::setNextAnswer(MessageBox::Move);
        remove->click();
        QVERIFY(folder->entries().isEmpty());
        auto* recycle = db->metadata()->recycleBin();
        QVERIFY(recycle);
        QCOMPARE(recycle->entries().size(), entries.size());
        for (auto* entry : entries) {
            QCOMPARE(entry->group(), recycle);
            QCOMPARE(entry->previousParentGroup(), folder);
        }
    }

    void testClassicLayout()
    {
        qApp->setStyleSheet({});
        QApplication::setStyle(QStyleFactory::create("Fusion"));
        qApp->setPalette(qApp->style()->standardPalette());
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        const auto classicPalette = qApp->palette();
        setNeutrals(Neutrals::Cool);
        QCOMPARE(qApp->palette(), classicPalette);
        setNeutrals(Neutrals::Warm);
        QCOMPARE(qApp->palette(), classicPalette);
        QTreeView upstreamView;
        ApplicationSettingsWidget settings;
        QVERIFY(!settings.findChild<QComboBox*>("qaflIconStyle"));
        QVERIFY(!settings.findChild<QComboBox*>("qaflListStyle"));
        QVERIFY(!settings.findChild<QComboBox*>("qaflLetterTiles"));
        QVERIFY(!settings.findChild<QComboBox*>("qaflNeutrals"));
        QVERIFY(!settings.findChild<QComboBox*>("qaflTheme"));
        const auto db = makeDatabase();
        const auto sample = addEntry(db->rootGroup(), "GitHub");
        addEntry(db->rootGroup(), "Mail");
        DatabaseWidget widget(db);
        const auto groupView = widget.findChild<QTreeView*>("groupView");
        QVERIFY(groupView);
        QCOMPARE(groupView->frameShape(), upstreamView.frameShape());
        QCOMPARE(groupView->textElideMode(), Qt::ElideNone);
        QVERIFY(!widget.findChild<QAbstractButton*>("qaflTagsHeader"));
        widget.resize(1000, 700);
        widget.show();
        widget.entryView()->setCurrentEntry(sample);
        const auto decoration = widget.entryView()->indexFromEntry(sample).data(Qt::DecorationRole);
        QCOMPARE(decoration.value<QPixmap>().toImage(), Icons::entryIconPixmap(sample).toImage());
        auto tagView = widget.findChild<QListView*>("tagView");
        QVERIFY(tagView);
        auto splitter = qobject_cast<QSplitter*>(tagView->parentWidget()->parentWidget());
        QVERIFY(splitter);
        const int height = splitter->height() - splitter->handleWidth();
        widget.setSplitterSizes({{Config::GUI_GroupSplitterState, {height - 180, 180}}});
        QCOMPARE(splitter->sizes().at(1), 180);

        const auto preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        QVERIFY(!preview->findChild<QWidget*>("qaflDetailsTopBar"));
        QVERIFY(!preview->findChild<QWidget*>("qaflFieldsCard"));
        QVERIFY(!preview->findChild<QWidget*>("qaflEditButton"));
        QVERIFY(!preview->findChild<QWidget*>("qaflItemMoreButton"));
        QVERIFY(!preview->findChild<QWidget*>("qaflLastEditedToggle"));
        for (auto button : preview->findChildren<QToolButton*>()) {
            QVERIFY(button->accessibleName() != QStringLiteral("Copy username"));
            QVERIFY(button->accessibleName() != QStringLiteral("Copy password"));
            QVERIFY(button->accessibleName() != QStringLiteral("Copy URL"));
        }
        widget.entryView()->setFocus();
        QTest::keyClick(widget.entryView(), Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(widget.entryView()->selectedEntries().size(), 2);
        QVERIFY(!preview->findChild<QWidget*>("qaflBulkSelection"));
        QVERIFY(preview->findChild<QWidget*>("pageGroup")->isVisible());
    }

    void testDetailsCardAndListRedesign()
    {
        const auto previousTheme = config()->get(Config::GUI_ApplicationTheme);
        const auto previousHidePw = config()->get(Config::Security_HidePasswordPreviewPanel);
        const auto previousHideTotp = config()->get(Config::Security_HideTotpPreviewPanel);
        const auto previousHideNotes = config()->get(Config::Security_HideNotes);
        const auto previousClearClip = config()->get(Config::Security_ClearClipboard);
        const auto previousClipTimeout = config()->get(Config::Security_ClearClipboardTimeout);
        const auto restore = qScopeGuard([&] {
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            config()->set(Config::Security_HidePasswordPreviewPanel, previousHidePw);
            config()->set(Config::Security_HideTotpPreviewPanel, previousHideTotp);
            config()->set(Config::Security_HideNotes, previousHideNotes);
            config()->set(Config::Security_ClearClipboard, previousClearClip);
            config()->set(Config::Security_ClearClipboardTimeout, previousClipTimeout);
            clipboard()->clearCopiedText();
            kpxcApp->applyTheme();
        });
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::Security_HidePasswordPreviewPanel, true);
        config()->set(Config::Security_HideTotpPreviewPanel, true);
        config()->set(Config::Security_HideNotes, true);
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 8);
        const auto enTranslators = installTestLanguage("en");
        kpxcApp->applyTheme();
        setListStyle(ListStyle::Cards);

        const auto clock = CardClock::install();
        Entry* withTotp = nullptr;
        auto db = makeCardsDatabase(withTotp);
        auto* work = db->rootGroup()->children().constFirst();
        auto* nested = new Group();
        nested->setName("Health");
        nested->setParent(work);
        withTotp->setGroup(nested);
        withTotp->setIcon(0);
        withTotp->setUsername("alex.morgan@northstar.example");
        withTotp->setPassword("SuperSecret!Pass#99");
        withTotp->setNotes("HiddenRecoveryNote99");
        withTotp->attributes()->set("PIN", "4242", true);
        const auto totpSettings = Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"));
        withTotp->setTotp(totpSettings);
        setEntryDates(withTotp, Clock::currentDateTime().addDays(-1), Clock::currentDateTime().addDays(-10));

        auto* noTotp = addEntry(work, "Plain Item", "plain@example.com");
        noTotp->setPassword("Another#Pass77!");
        noTotp->setUrl("https://plain.example");
        noTotp->setTags("Work");
        setEntryDates(noTotp, Clock::currentDateTime().addDays(-2), Clock::currentDateTime().addDays(-20));

        auto widget = std::make_unique<DatabaseWidget>(db);
        auto* tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1280, 800);
        m_mainWindow->show();
        auto* view = widget->entryView();
        auto* preview = widget->findChild<EntryPreviewWidget*>();
        QVERIFY(view && preview);

        // 1. List row height 56 px with 32 px tile; instant hover & selection pills.
        widget->groupView()->setCurrentGroup(nested);
        view->clearSelection();
        view->setCurrentEntry(withTotp);
        QTRY_VERIFY(preview->isVisible());
        const auto idx = view->indexFromEntry(withTotp);
        QVERIFY(idx.isValid());
        // D1: the only entry in this group is first in its letter group, so its
        // row carries the 28px letter strip (58 + 28).
        QCOMPARE(view->visualRect(idx).height(), 58 + 28);
        // The manual delegate paints below assume a bare 56px card; turn the
        // letter strips off for the rest of this details-focused test.
        view->setProperty("qaflLetterHeaders", false);
        const auto* delegate = view->itemDelegateForIndex(idx);
        QVERIFY(delegate);
        {
            QStyleOptionViewItem opt;
            opt.initFrom(view);
            opt.rect = QRect(0, 0, 320, 56);
            opt.state = QStyle::State_Enabled | QStyle::State_MouseOver;
            QImage hoverImg(opt.rect.size(), QImage::Format_ARGB32_Premultiplied);
            hoverImg.fill(Qt::transparent);
            QPainter p(&hoverImg);
            delegate->paint(&p, opt, idx);
            p.end();
            const QColor hoverPixel = hoverImg.pixelColor(12, 28);
            QVERIFY(hoverPixel.alpha() > 0);
            QVERIFY(hoverPixel != QColor(Qafl::current().accentSelected));
            QCOMPARE(hoverImg.pixelColor(2, 28).alpha(), 0);
            // 32px letter tile sits at x = 20..52, y = 12..44.
            const QColor tileBg(Qafl::current().letterTiles[Qafl::IconTheme::letterTileHue(withTotp->title())].background);
            QCOMPARE(hoverImg.pixelColor(36, 15), tileBg);

            opt.state |= QStyle::State_Selected;
            QImage selImg(opt.rect.size(), QImage::Format_ARGB32_Premultiplied);
            selImg.fill(Qt::transparent);
            QPainter sp(&selImg);
            delegate->paint(&sp, opt, idx);
            sp.end();
            // Open in its sheet it is one surface with it; among several chosen ones it is a green row.
            QCOMPARE(selImg.pixelColor(14, 28), QColor(Qafl::current().bgSurface));
        }

        // 2. The picture and the name, the buttons, and the fields right under them.
        auto* star = preview->findChild<QToolButton*>("qaflFavoriteButton");
        auto* fill = preview->findChild<QPushButton*>("qaflFillButton");
        auto* openSite = preview->findChild<QPushButton*>("qaflOpenSiteButton");
        auto* edit = preview->findChild<QPushButton*>("qaflEditButton");
        auto* more = preview->findChild<QToolButton*>("qaflItemMoreButton");
        auto* icon = preview->findChild<QLabel*>("entryIcon");
        auto* title = preview->findChild<ElidedLabel*>("entryTitleLabel");
        auto* domain = preview->findChild<QLabel*>("qaflSubtitleDomain");
        auto* fieldsCard = preview->findChild<QWidget*>("qaflFieldsCard");
        auto* usernameRow = preview->findChild<QWidget*>("qaflUsernameRow");
        auto* passwordRow = preview->findChild<QWidget*>("qaflPasswordRow");
        auto* totpRow = preview->findChild<QWidget*>("qaflTotpRow");
        auto* totpValue = preview->findChild<QLabel*>("qaflTotpValue");
        auto* totpBar = preview->findChild<Qafl::TimeBar*>("qaflTotpBar");
        auto* strengthWord = preview->findChild<QLabel*>("qaflStrengthBadge");
        auto* notesRow = preview->findChild<QWidget*>("qaflNotesRow");
        auto* safety = preview->findChild<QWidget*>("qaflSafetySummary");
        auto* facts = preview->findChild<QWidget*>("qaflItemFacts");
        auto* websiteRow = preview->findChild<Qafl::ListRow*>("qaflWebsiteRow");
        auto* folderRow = preview->findChild<Qafl::ListRow*>("qaflFolderRow");
        auto* historyRow = preview->findChild<Qafl::ListRow*>("qaflHistoryRow");
        QVERIFY(star && fill && openSite && edit && more && icon && title && domain && fieldsCard && usernameRow
                && passwordRow && totpRow && totpValue && totpBar && strengthWord && notesRow && safety && facts
                && websiteRow && folderRow && historyRow);

        const auto xOf = [preview](QWidget* w) { return w->mapTo(preview, QPoint(0, 0)).x(); };
        const auto yOf = [preview](QWidget* w) { return w->mapTo(preview, QPoint(0, 0)).y(); };
        const auto middle = [&yOf](QWidget* w) { return yOf(w) + w->height() / 2; };
        QVERIFY(yOf(title) < yOf(domain));
        QVERIFY(xOf(openSite) < xOf(edit));
        QVERIFY(xOf(edit) < xOf(star));
        QVERIFY(xOf(star) < xOf(more));
        if (fill->isVisible()) {
            QVERIFY(xOf(openSite) < xOf(fill) && xOf(fill) < xOf(edit));
        }
        for (auto* button : {static_cast<QWidget*>(openSite), static_cast<QWidget*>(edit), static_cast<QWidget*>(star),
                             static_cast<QWidget*>(more)}) {
            QVERIFY(qAbs(middle(button) - middle(openSite)) <= 1);
        }
        // Beside the name while there is room for both, under it otherwise.
        QVERIFY(qAbs(middle(openSite) - middle(icon)) <= 2 ? xOf(openSite) >= xOf(title) + title->width()
                                                           : yOf(openSite) >= yOf(icon) + icon->height());
        // One filled button, and it is the one people come for.
        QVERIFY(openSite->property("qaflPrimaryButton").toBool());
        QVERIFY(!edit->property("qaflPrimaryButton").toBool());
        QVERIFY(!fill->property("qaflPrimaryButton").toBool());

        // 3. The name in the title type over rows that are tall enough to press.
        QCOMPARE(icon->size(), QSize(64, 64));
        QCOMPARE(title->font().weight(), QFont::DemiBold);
        QVERIFY(title->font().pointSizeF() > Qafl::Type::body().pointSizeF());
        QVERIFY(fieldsCard->isVisible());
        QVERIFY(usernameRow->height() >= 44);
        QVERIFY(passwordRow->height() >= 44);
        QVERIFY(totpRow->isVisible() && totpRow->height() >= 44);
        QVERIFY(strengthWord->isVisible() && passwordRow->isAncestorOf(strengthWord));

        // 4. What people copy comes first, top to bottom; what the item says about itself comes after.
        auto* customRow = preview->findChild<Qafl::ValueRow*>("qaflCustomFieldRow");
        QVERIFY(customRow && customRow->isVisible());
        QWidget* above = nullptr;
        for (auto* part : {usernameRow, passwordRow, totpRow, static_cast<QWidget*>(customRow), notesRow, facts}) {
            QVERIFY2(part->isVisible(), qPrintable(part->objectName()));
            QVERIFY2(!above || yOf(above) + above->height() <= yOf(part), qPrintable(part->objectName()));
            above = part;
        }
        for (auto* row : {static_cast<QWidget*>(websiteRow), static_cast<QWidget*>(folderRow), static_cast<QWidget*>(historyRow)}) {
            QVERIFY(facts->isAncestorOf(row) && row->isVisible());
        }
        // The folder tells its name, and its whole path when asked.
        QCOMPARE(folderRow->text(), QStringLiteral("In \u2068Health\u2069"));
        QCOMPARE(folderRow->toolTip(), Qafl::formatBreadcrumb(withTotp->group()->hierarchy(), false));
        QVERIFY(historyRow->text().startsWith(QStringLiteral("Edited")));
        QVERIFY(historyRow->detail().contains(QStringLiteral("Added on")));
        // The boxes this page replaced are not on it any more.
        for (const char* old : {"entryUrlLabel", "entryAttributesTable", "entryTagsList", "entryAttachmentsWidget",
                                "entryExpirationLabel", "passwordScrollArea"}) {
            auto* widget = preview->findChild<QWidget*>(QLatin1String(old));
            QVERIFY2(widget && !widget->isVisible(), old);
        }

        // 5. No secret text in any label, tooltip or accessible name when masked.
        const QString code = withTotp->totp();
        QString groupedCode = code;
        groupedCode.insert(groupedCode.size() / 2, QLatin1Char(' '));
        const QStringList secrets{"SuperSecret!Pass#99", "JBSWY3DPEHPK3PXP", code, groupedCode, "HiddenRecoveryNote99", "4242"};
        for (const auto* w : preview->findChildren<QWidget*>()) {
            const QStringList texts{w->toolTip(), w->accessibleName(), w->accessibleDescription()};
            for (const auto& t : texts) {
                for (const auto& secret : secrets) {
                    QVERIFY2(!t.contains(secret), qPrintable(w->objectName() + ":" + t));
                }
            }
            if (const auto* lbl = qobject_cast<const QLabel*>(w)) {
                for (const auto& secret : secrets) {
                    QVERIFY2(!lbl->text().contains(secret), qPrintable(lbl->objectName() + ":" + lbl->text()));
                }
            }
        }

        // 6. Copy password through existing DatabaseWidget action & clipboard clear timer unchanged.
        auto* copyPw = preview->findChild<QToolButton*>("qaflCopyPassword");
        QVERIFY(copyPw);
        QTest::mouseClick(passwordRow, Qt::LeftButton, {}, QPoint(passwordRow->width() / 2, 8));
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("SuperSecret!Pass#99"));
        QCOMPARE(clipboard()->secondsToClear(), 8);

        // 7. Widget reuse across selections (exact same pointers; TOTP row hides when entry has no TOTP).
        widget->groupView()->setCurrentGroup(work);
        view->clearSelection();
        view->setCurrentEntry(noTotp);
        QTRY_VERIFY(!totpRow->isVisible());
        QVERIFY(!preview->findChild<Qafl::ValueRow*>("qaflCustomFieldRow"));
        const QList<QPair<const char*, QWidget*>> kept{{"qaflFavoriteButton", star},
                                                       {"qaflOpenSiteButton", openSite},
                                                       {"qaflFillButton", fill},
                                                       {"qaflEditButton", edit},
                                                       {"qaflItemMoreButton", more},
                                                       {"qaflFieldsCard", fieldsCard},
                                                       {"qaflTotpRow", totpRow},
                                                       {"qaflTotpValue", totpValue},
                                                       {"qaflStrengthBadge", strengthWord},
                                                       {"qaflSafetySummary", safety},
                                                       {"qaflItemFacts", facts},
                                                       {"qaflHistoryRow", historyRow}};
        const auto sameWidgets = [&] {
            return std::all_of(kept.cbegin(), kept.cend(), [&](const auto& pair) {
                return preview->findChild<QWidget*>(QLatin1String(pair.first)) == pair.second;
            });
        };
        QVERIFY(sameWidgets());

        widget->groupView()->setCurrentGroup(nested);
        view->clearSelection();
        view->setCurrentEntry(withTotp);
        QTRY_VERIFY(totpRow->isVisible());
        QVERIFY(sameWidgets());

        // 8. RTL mirroring with LTR values, and no folder at the vault's root.
        {
            const auto translators = installTestLanguage("ar");
            db->rootGroup()->setName(QStringLiteral("الخزنة الشخصية"));
            withTotp->setGroup(db->rootGroup());
            widget->groupView()->setCurrentGroup(db->rootGroup());
            view->clearSelection();
            view->setCurrentEntry(withTotp);
            QCoreApplication::processEvents();
            if (auto* previewSplitter = qobject_cast<QSplitter*>(preview->parentWidget())) {
                previewSplitter->setSizes({previewSplitter->width() - 560, 560});
            }
            preview->refresh();
            QCoreApplication::processEvents();
            QCOMPARE(m_mainWindow->layoutDirection(), Qt::RightToLeft);
            QTRY_VERIFY(xOf(icon) > xOf(title));
            QVERIFY(xOf(title) > xOf(openSite) || yOf(openSite) > yOf(title));
            QVERIFY(xOf(openSite) > xOf(edit));
            QVERIFY(xOf(edit) > xOf(star));
            QVERIFY(xOf(star) > xOf(more));
            QCOMPARE(preview->findChild<QLineEdit*>("entryUsernameLabel")->layoutDirection(), Qt::LeftToRight);
            QCOMPARE(totpValue->layoutDirection(), Qt::LeftToRight);
            QCOMPARE(websiteRow->text(), QStringLiteral("cedar.example"));
            QVERIFY2(!folderRow->text().contains(QStringLiteral("الخزنة")), qPrintable(folderRow->text()));
        }
    }

    void testEditInPlaceEntryPoints()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* widget = fixture.widget.get();
        auto* edit = widget->findChild<QPushButton*>("qaflEditButton");
        // The full upstream editor is built lazily on first use, so it may not exist yet.
        const auto upstreamVisible = [widget] {
            auto* found = widget->findChild<QWidget*>("editEntryWidget");
            return found && found->isVisible();
        };
        QVERIFY(edit);
        QTRY_VERIFY(edit->isVisible());
        const auto detailsGeometry = widget->findChild<EntryPreviewWidget*>()->geometry();
        QElapsedTimer timer;
        timer.start();
        edit->click();
        QTRY_VERIFY(fixture.card() && fixture.card()->isVisible());
        qInfo("Qafl enter edit: %.2f ms", timer.nsecsElapsed() / 1e6);
        QVERIFY(widget->isEntryEditActive());
        QVERIFY(!upstreamVisible());
        QCOMPARE(widget->findChild<EntryPreviewWidget*>()->geometry(), detailsGeometry);
        fixture.cancel();

        widget->entryView()->setFocus();
        QTest::keyClick(widget->entryView(), Qt::Key_E, Qt::ControlModifier);
        QTRY_VERIFY(fixture.card());
        QVERIFY(!upstreamVisible());
        fixture.cancel();

        auto* view = widget->entryView();
        const auto row = view->visualRect(view->indexFromEntry(fixture.entry)).center();
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, row);
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, row);
        QTRY_VERIFY(fixture.card());
        QVERIFY(!upstreamVisible());
        fixture.cancel();

        widget->createEntry();
        QTRY_VERIFY(fixture.card() && fixture.card()->isVisible());
        QVERIFY(!upstreamVisible());
        Qafl::Edit::openFullEditor(widget);
        auto* upstream = widget->findChild<QWidget*>("editEntryWidget");
        QTRY_VERIFY(upstream && upstream->isVisible());
        auto* categories = upstream->findChild<QListWidget*>("categoryList");
        auto* actions = upstream->findChild<QDialogButtonBox*>("buttonBox");
        QVERIFY(categories && categories->property("qaflSettingsCategories").toBool());
        QVERIFY(actions && actions->button(QDialogButtonBox::Ok));
        QVERIFY(!actions->button(QDialogButtonBox::Apply));
        QCOMPARE(actions->button(QDialogButtonBox::Ok)->text(), QStringLiteral("Save"));
        QCOMPARE(upstream->findChild<QLabel*>("urlLabel")->text(), QStringLiteral("&Website"));
        QCOMPARE(upstream->findChild<QCheckBox*>("excludeReportsCheckBox")->text(),
                 QStringLiteral("Exclude from Safety check"));
        QCOMPARE(upstream->findChild<QGroupBox*>("attributesBox")->title(), QStringLiteral("Extra fields"));
        QCOMPARE(upstream->findChild<QLineEdit*>("urlEdit")->layoutDirection(), Qt::LeftToRight);
        auto* notes = upstream->findChild<QPlainTextEdit*>("notesEdit");
        QVERIFY(notes && notes->property("qaflEditorField").toBool());
        // Desktop audit 2026-12, finding 13: no framed menu, a rounded Tags box, no colons.
        QCOMPARE(categories->frameShape(), QFrame::NoFrame);
        QVERIFY(!categories->viewport()->autoFillBackground());
        auto* expiry = upstream->findChild<QDateTimeEdit*>("expireDatePicker");
        QVERIFY(expiry);
        QCOMPARE(expiry->layoutDirection(), Qt::LeftToRight);
        QVERIFY(expiry->findChild<QLineEdit*>());
        QCOMPARE(expiry->findChild<QLineEdit*>()->layoutDirection(), Qt::LeftToRight);
        QCOMPARE(expiry->displayFormat(), QString("yyyy-MM-dd HH:mm"));
        auto* tags = upstream->findChild<QAbstractScrollArea*>("tagsList");
        QVERIFY(tags && tags->property("qaflEditorField").toBool());
        for (auto* label : upstream->findChildren<QLabel*>()) {
            if (label->buddy() && label->isVisibleTo(upstream)) {
                QVERIFY2(!label->text().endsWith(QLatin1Char(':')), qPrintable(label->text()));
            }
        }
        QCOMPARE(notes->maximumHeight(), 224);
        categories->setCurrentRow(1);
        QTRY_VERIFY(upstream->findChild<QListView*>("attributesView")->isVisible());
        QVERIFY(actions->button(QDialogButtonBox::Ok)->isVisible());
        QVERIFY(QMetaObject::invokeMethod(upstream, "cancel"));

        const auto restore = qScopeGuard([] {
            config()->set(Config::GUI_ApplicationTheme, "light");
            kpxcApp->applyTheme();
        });
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        widget->entryView()->setCurrentEntry(fixture.entry);
        widget->switchToEntryEdit();
        QVERIFY(upstream->isVisible());
        QVERIFY(!fixture.card());
    }

    void testTabEntersAndLeavesEditCard()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* view = fixture.widget->entryView();
        fixture.widget->switchToEntryEdit();
        auto* card = fixture.card();
        QVERIFY(card);
        auto* picture = card->findChild<QAbstractButton*>("qaflEditPicture");
        QVERIFY(picture);
        view->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(view->hasFocus());
        QTest::keyClick(view, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), picture);
        QTest::keyClick(picture, Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(QApplication::focusWidget(), view);
        QVERIFY(fixture.card());
    }

    void testEditInPlaceSaveAndCancel()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* widget = fixture.widget.get();
        auto* entry = fixture.entry;
        const auto oldDate = Clock::currentDateTime().addDays(-2);
        setEntryDates(entry, oldDate, oldDate);
        const auto oldHistoryCount = entry->historyItems().size();
        const auto oldPassword = entry->password();
        fixture.db->markAsClean();
        widget->switchToEntryEdit();
        QVERIFY(fixture.card());
        const auto line = [&fixture](const char* name) { return fixture.card()->findChild<QLineEdit*>(name); };
        auto* title = line("qaflEditTitle");
        auto* user = line("qaflEditUsername");
        auto* password = line("qaflEditPassword");
        auto* strength = fixture.card()->findChild<QProgressBar*>("qaflEditStrength");
        auto* strengthLabel = fixture.card()->findChild<QLabel*>("qaflEditStrengthLabel");
        auto* tags = fixture.card()->findChild<TagsEdit*>("qaflEditTags");
        QVERIFY(title && user && password && strength && strengthLabel && tags);
        QVERIFY(!fixture.card()->findChild<QWidget*>("qaflEditAddTag"));
        QCoreApplication::processEvents();
        QCOMPARE(password->width(), user->width());
        QVERIFY2(!tags->isVisible(), "tags wait under their row");
        fixture.open("qaflEditPlaceRow");
        QVERIFY(tags->isVisible());
        QCOMPARE(tags->accessibleDescription(), QString("Add tag"));
        QCOMPARE(strength->height(), 3);
        QLabel* userLabel = nullptr;
        for (auto* label : fixture.card()->findChildren<QLabel*>()) {
            if (label->buddy() == user) {
                userLabel = label;
                break;
            }
        }
        QVERIFY(userLabel);
        QVERIFY(userLabel->mapTo(fixture.card(), QPoint()).y()
                    - (title->mapTo(fixture.card(), QPoint()).y() + title->height())
                >= 16);
        QCOMPARE(userLabel->palette().color(QPalette::WindowText), QColor(Qafl::current().textSecondary));
        password->setText("1234");
        QVERIFY(strengthLabel->isVisible());
        QVERIFY(strengthLabel->text() == QString("Very weak") || strengthLabel->text() == QString("Weak"));
        QCOMPARE(strengthLabel->palette().color(QPalette::WindowText), QColor(Qafl::current().danger));
        QTest::keyClick(title, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), user);
        title->setFocus();
        QTest::keyClick(title, Qt::Key_Return);
        QCOMPARE(QApplication::focusWidget(), user);
        title->setText("Revised portal");
        user->setText("new@example.test");
        const QString newPassword = QStringLiteral("Qafl-test-edited-4M2");
        password->setText(newPassword);
        QVERIFY(strengthLabel->text() == QString("Good") || strengthLabel->text() == QString("Strong"));
        QCOMPARE(strengthLabel->palette().color(QPalette::WindowText), QColor(Qafl::current().accent));
        line("qaflEditWebsite")->setText("https://example.test/new");
        fixture.card()->findChild<QTextEdit*>("qaflEditNotes")->setPlainText("Line one\nLine two");
        tags->tags({});
        tags->setFocus();
        QTest::keyClicks(tags, "Revised");
        QTest::keyClick(tags, Qt::Key_Comma);
        QTest::keyClicks(tags, "Work");
        QTest::keyClick(tags, Qt::Key_Return);
        QCOMPARE(tags->tags(), QStringList({"Revised", "Work"}));
        user->setFocus();
        line("qaflEditAttributeValue")->setText("Protected fixture replacement");
        QVERIFY(widget->isEditWidgetModified());
        QTest::keyClick(user, Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(!fixture.card());
        QCOMPARE(widget->currentSelectedEntry(), entry);
        QCOMPARE(entry->title(), QString("Revised portal"));
        QCOMPARE(entry->username(), QString("new@example.test"));
        QVERIFY(entry->password() == newPassword);
        QCOMPARE(entry->url(), QString("https://example.test/new"));
        QCOMPARE(entry->notes(), QString("Line one\nLine two"));
        QCOMPARE(entry->tagList(), QStringList({"Revised", "Work"}));
        QVERIFY(entry->attributes()->value("Recovery ID") == QString("Protected fixture replacement"));
        QVERIFY(entry->attributes()->isProtected("Recovery ID"));
        QCOMPARE(entry->historyItems().size(), oldHistoryCount + 1);
        QVERIFY(entry->historyItems().constLast()->password() == oldPassword);
        QVERIFY(entry->timeInfo().lastModificationTime() > oldDate);
        QVERIFY(fixture.db->isModified());

        fixture.db->markAsClean();
        widget->switchToEntryEdit();
        QVERIFY(fixture.card());
        line("qaflEditTitle")->setText("Discard this with the button");
        fixture.cancel();
        QCOMPARE(entry->title(), QString("Revised portal"));
        QCOMPARE(entry->historyItems().size(), oldHistoryCount + 1);
        QVERIFY(!fixture.db->isModified());

        widget->switchToEntryEdit();
        QTest::keyClick(line("qaflEditTitle"), Qt::Key_Escape);
        QVERIFY(!fixture.card());
        widget->switchToEntryEdit();
        line("qaflEditTitle")->setText("Discard this with Escape");
        answerEditPrompt(QMessageBox::Discard);
        QTest::keyClick(line("qaflEditTitle"), Qt::Key_Escape);
        QVERIFY(!fixture.card());
        QCOMPARE(entry->title(), QString("Revised portal"));
        QCOMPARE(entry->historyItems().size(), oldHistoryCount + 1);
        QVERIFY(!fixture.db->isModified());
    }

    void testEditInPlaceFieldsAndAttachments()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* entry = fixture.entry;
        fixture.widget->switchToEntryEdit();
        QVERIFY(fixture.card());
        auto* existingValue = fixture.card()->findChild<QLineEdit*>("qaflEditAttributeValue");
        auto* existingReveal =
            existingValue ? existingValue->findChild<QToolButton*>("qaflEditAttributeReveal", Qt::FindDirectChildrenOnly)
                          : nullptr;
        auto* existingMore = fixture.card()->findChild<QToolButton*>("qaflEditFieldMore");
        QVERIFY(existingValue && existingReveal && existingMore);
        QCOMPARE(existingReveal->size(), QSize(32, 32));
        QVERIFY(existingReveal->autoRaise());
        QVERIFY(!existingReveal->icon().isNull());
        QCOMPARE(existingReveal->accessibleName(), QString("Show Recovery ID"));
        QCOMPARE(existingReveal->toolTip(), QString("Show Recovery ID"));
        QCOMPARE(existingMore->size(), QSize(32, 32));
        QVERIFY(existingMore->autoRaise());
        QVERIFY(!existingMore->icon().isNull());
        QCOMPARE(existingMore->accessibleName(), QString("More for Recovery ID"));
        QCOMPARE(existingMore->toolTip(), QString("More for Recovery ID"));
        QVERIFY(!existingValue->isAncestorOf(existingMore));
        auto* fieldMenu = fixture.card()->findChild<QMenu*>("qaflEditFieldMenu");
        QVERIFY(fieldMenu);
        QCOMPARE(fieldMenu->actions().size(), 8);
        for (auto* action : fieldMenu->actions()) {
            QVERIFY2(!action->icon().isNull(), qPrintable(action->text()));
        }
        fixture.fieldMenuAction(0, "qaflEditRemoveAttribute");
        QCOMPARE(fixture.card()->findChildren<QToolButton*>("qaflEditFieldMore").size(), 0);
        QVERIFY(entry->attributes()->contains("Recovery ID"));
        fixture.cancel();
        QVERIFY(entry->attributes()->contains("Recovery ID"));

        fixture.widget->switchToEntryEdit();
        fixture.fieldMenuAction(0, "qaflEditRemoveAttribute");
        for (const auto& type : {"Text", "Hidden text", "Password", "Text"}) {
            auto* item = fixture.fieldAction(QString::fromLatin1(type));
            QVERIFY(item);
            item->trigger();
            auto* name = qobject_cast<QLineEdit*>(m_mainWindow->focusWidget());
            QVERIFY(name && name->objectName() == QString("qaflEditAttributeName"));
            auto* value = name->parentWidget()->findChild<QLineEdit*>("qaflEditAttributeValue");
            QVERIFY(value);
            const bool protectedValue = QString::fromLatin1(type) != QString("Text");
            QCOMPARE(value->echoMode(), protectedValue ? QLineEdit::Password : QLineEdit::Normal);
            auto* reveal = value->findChild<QToolButton*>("qaflEditAttributeReveal", Qt::FindDirectChildrenOnly);
            QCOMPARE(reveal != nullptr, protectedValue);
            value->setText("Fixture attribute");
        }
        QVERIFY(!entry->attributes()->contains("Text"));
        QTemporaryFile attachment(QDir::temp().filePath("qafl-edit-attachment-XXXXXX.txt"));
        QVERIFY2(attachment.open(), qPrintable(attachment.errorString()));
        const auto path = attachment.fileName();
        const auto filename = QFileInfo(path).fileName();
        QVERIFY(attachment.write("Fixture attachment") > 0);
        attachment.close();
        auto* attach = fixture.card()->findChild<QPushButton*>("qaflEditAttachFile");
        QVERIFY(attach);
        const auto nativeDialogs = qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([nativeDialogs] {
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogs);
        });
        QTimer::singleShot(0, this, [path] {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            QVERIFY(picker);
            picker->selectFile(path);
            QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
        });
        attach->click();
        QVERIFY(!entry->attachments()->hasKey(filename));

        auto* totp = fixture.fieldAction("One-time code");
        QVERIFY(totp);
        totp->trigger();
        auto* setup = fixture.card()->findChild<TotpSetupDialog*>();
        QVERIFY(setup);
        auto* seed = setup->findChild<QLineEdit*>("seedEdit");
        QVERIFY(seed);
        QCOMPARE(seed->echoMode(), QLineEdit::Password);
        seed->setText("JBSWY3DPEHPK3PXP");
        setup->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QVERIFY(!entry->hasTotp());
        QVERIFY(entry->attributes()->contains("Recovery ID"));
        const auto history = entry->historyItems().size();
        fixture.card()->findChild<QPushButton*>("qaflEditSave")->click();
        QVERIFY(!fixture.card());
        QCOMPARE(entry->historyItems().size(), history + 1);
        QVERIFY(entry->hasTotp());
        QVERIFY(!entry->attributes()->contains("Recovery ID"));
        QVERIFY(entry->attributes()->contains("Text"));
        QVERIFY(!entry->attributes()->isProtected("Text"));
        QVERIFY(entry->attributes()->contains("Text 2"));
        QVERIFY(entry->attributes()->isProtected("Hidden text"));
        QVERIFY(entry->attributes()->isProtected("Password 2"));
        QCOMPARE(entry->attachments()->value(filename), QByteArray("Fixture attachment"));
    }

    void testEditInPlaceNavigation()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* widget = fixture.widget.get();
        auto* view = widget->entryView();
        auto* other = fixture.db->rootGroup()->entries().at(1);
        for (const auto answer : {QMessageBox::Cancel, QMessageBox::Discard, QMessageBox::Save}) {
            widget->switchToEntryEdit();
            QVERIFY(fixture.card());
            fixture.card()->findChild<QLineEdit*>("qaflEditTitle")->setText("Pending title");
            answerEditPrompt(answer);
            view->setCurrentEntry(other);
            if (answer == QMessageBox::Cancel) {
                QCOMPARE(widget->currentSelectedEntry(), fixture.entry);
                QVERIFY(fixture.card()->isVisible());
            } else {
                QCOMPARE(widget->currentSelectedEntry(), other);
                QVERIFY(!fixture.card());
                view->setCurrentEntry(fixture.entry);
            }
            QCOMPARE(fixture.entry->title(), answer == QMessageBox::Save ? QString("Pending title")
                                                                        : QString("Cedar Health Portal"));
        }

        widget->switchToEntryEdit();
        QVERIFY(fixture.card());
        fixture.card()->findChild<QLineEdit*>("qaflEditTitle")->setText("Keep editing");
        answerEditPrompt(QMessageBox::Cancel);
        widget->groupView()->setCurrentGroup(fixture.db->rootGroup()->children().first());
        QCOMPARE(widget->currentGroup(), fixture.db->rootGroup());
        QCOMPARE(widget->currentSelectedEntry(), fixture.entry);

        answerEditPrompt(QMessageBox::Cancel);
        auto* search = m_mainWindow->findChild<QLineEdit*>("searchEdit");
        search->setFocus();
        search->setText("Cloudberry");
        QVERIFY(search->text().isEmpty());
        QVERIFY(!widget->isSearchActive());
        QCOMPARE(widget->currentSelectedEntry(), fixture.entry);

        answerEditPrompt(QMessageBox::Cancel);
        auto* settings = m_mainWindow->findChild<QAction*>("actionSettings");
        QVERIFY(settings && settings->isEnabled());
        settings->trigger();
        QVERIFY(!settings->isChecked());
        QVERIFY(fixture.card()->isVisible());

        answerEditPrompt(QMessageBox::Cancel);
        QVERIFY(!widget->close());
        QVERIFY(fixture.card()->isVisible());

        answerEditPrompt(QMessageBox::Discard);
        auto* more = fixture.card()->findChild<QAbstractButton*>("qaflEditMore");
        QVERIFY(more);
        more->click();
        QVERIFY(!fixture.card());
        QVERIFY(widget->findChild<QWidget*>("editEntryWidget")->isVisible());
    }

    void testEditInPlaceKeepsSearchSelection()
    {
        EditFixture fixture(m_mainWindow.get());
        fixture.db->markAsClean();
        auto* widget = fixture.widget.get();
        widget->search("Cedar");
        QVERIFY(widget->isSearchActive());
        QCOMPARE(widget->currentSelectedEntry(), fixture.entry);
        widget->switchToEntryEdit();
        QVERIFY(fixture.card());
        fixture.card()->findChild<QLineEdit*>("qaflEditTitle")->setText("Renamed portal");
        QSignalSpy modified(fixture.db.get(), &Database::modified);
        fixture.card()->findChild<QPushButton*>("qaflEditSave")->click();
        QTRY_COMPARE(modified.size(), 1);
        QCOMPARE(widget->currentSelectedEntry(), fixture.entry);
        QVERIFY(widget->isSearchActive());
    }

    void testEditInPlaceMaskingAndLock()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* widget = fixture.widget.get();
        const QString passwordToken = QStringLiteral("Qafl-fixture-password-cd23");
        const QString attributeToken = QStringLiteral("Qafl-fixture-private-a82f");
        fixture.entry->setPassword(passwordToken);
        fixture.entry->attributes()->set("Recovery ID", attributeToken, true);
        fixture.db->markAsClean();
        auto* previewReveal = widget->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(previewReveal && previewReveal->isVisible());
        previewReveal->click();
        widget->switchToEntryEdit();
        QVERIFY(fixture.card());
        auto* password = fixture.card()->findChild<QLineEdit*>("qaflEditPassword");
        auto* attribute = fixture.card()->findChild<QLineEdit*>("qaflEditAttributeValue");
        QVERIFY(password && attribute);
        for (auto* field : {password, attribute}) {
            QCOMPARE(field->echoMode(), QLineEdit::Password);
            auto* accessible = QAccessible::queryAccessibleInterface(field);
            QVERIFY(accessible && accessible->state().passwordEdit);
            QVERIFY(!accessible->text(QAccessible::Value).contains(field->text()));
        }
        const auto containsToken = [&passwordToken, &attributeToken](const QString& text) {
            return text.contains(passwordToken) || text.contains(attributeToken);
        };
        for (auto* child : widget->findChildren<QWidget*>()) {
            QVERIFY(!containsToken(child->toolTip()));
            QVERIFY(!containsToken(child->accessibleName()));
            QVERIFY(!containsToken(child->accessibleDescription()));
            if (auto* label = qobject_cast<QLabel*>(child)) {
                QVERIFY(!containsToken(label->text()));
            }
        }

        auto* passwordReveal = password->findChild<QToolButton*>("qaflEditPasswordReveal", Qt::FindDirectChildrenOnly);
        auto* generate = password->findChild<QToolButton*>("qaflEditGenerate", Qt::FindDirectChildrenOnly);
        auto* attributeReveal = attribute->findChild<QToolButton*>("qaflEditAttributeReveal", Qt::FindDirectChildrenOnly);
        QVERIFY(passwordReveal && generate && attributeReveal);
        QCOMPARE(passwordReveal->size(), QSize(32, 32));
        QCOMPARE(generate->size(), QSize(32, 32));
        QVERIFY(passwordReveal->autoRaise() && generate->autoRaise());
        QVERIFY(!passwordReveal->icon().isNull() && !generate->icon().isNull());
        QCOMPARE(passwordReveal->accessibleName(), QString("Show password"));
        QCOMPARE(passwordReveal->toolTip(), QString("Show password"));
        QCOMPARE(generate->accessibleName(), QString("Generate password"));
        QCOMPARE(generate->toolTip(), QString("Generate password"));
        generate->click();
        auto* generator = fixture.card()->findChild<PasswordGeneratorWidget*>();
        QVERIFY(generator && !generator->isPasswordVisible());
        auto* apply = generator->findChild<QPushButton*>("buttonApply");
        QVERIFY(apply && apply->isEnabled());
        apply->click();
        QVERIFY(!password->text().isEmpty() && password->text() != passwordToken);
        QCOMPARE(password->echoMode(), QLineEdit::Password);
        password->setText(passwordToken);
        fixture.card()->findChild<QLineEdit*>("qaflEditTitle")->setText("Pending");
        MessageBox::setNextAnswer(MessageBox::Cancel);
        QVERIFY(!widget->lock());
        QVERIFY(fixture.card()->isVisible());
        passwordReveal->click();
        attributeReveal->click();
        QCOMPARE(password->echoMode(), QLineEdit::Normal);
        QCOMPARE(passwordReveal->accessibleName(), QString("Hide password"));
        QCOMPARE(passwordReveal->toolTip(), QString("Hide password"));
        QCOMPARE(attribute->echoMode(), QLineEdit::Normal);
        QCOMPARE(attributeReveal->accessibleName(), QString("Hide Recovery ID"));
        QCOMPARE(attributeReveal->toolTip(), QString("Hide Recovery ID"));
        MessageBox::setNextAnswer(MessageBox::Discard);
        QVERIFY(widget->lock());
        QVERIFY(widget->isLocked());
        QVERIFY(!widget->isEntryEditActive());
        for (auto* edit : widget->findChildren<QLineEdit*>()) {
            QVERIFY(!containsToken(edit->text()));
        }
        for (auto* label : widget->findChildren<QLabel*>()) {
            QVERIFY(!containsToken(label->text()));
        }
        for (auto* edit : widget->findChildren<QTextEdit*>()) {
            QVERIFY(!containsToken(edit->toPlainText()));
        }
    }

    void testEditInPlaceRtlAndScreenshots()
    {
        const auto shots = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!shots.isEmpty()) {
            QVERIFY(QDir().mkpath(shots));
        }
        const auto restore = qScopeGuard([] {
            config()->set(Config::GUI_ApplicationTheme, "light");
            kpxcApp->applyTheme();
        });
        for (const auto& theme : {QString("light"), QString("dark"), QString("ar")}) {
            const bool rtl = theme == "ar";
            const auto language = installTestLanguage(rtl ? "ar" : "en");
            QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
            config()->set(Config::GUI_ApplicationTheme, theme == "dark" ? "dark" : "light");
            kpxcApp->applyTheme();
            EditFixture fixture(m_mainWindow.get(), theme == "dark" ? QStringLiteral("dark") : QStringLiteral("light"));
            if (rtl) {
                fixture.entry->setTitle(QStringLiteral("بوابة سيدار الصحية"));
                fixture.entry->setNotes(QStringLiteral("استخدم بوابة الأعضاء لعرض مواعيدك."));
            }
            fixture.widget->switchToEntryEdit();
            auto* card = fixture.card();
            QVERIFY(card);
            auto* save = card->findChild<QPushButton*>("qaflEditSave");
            auto* cancel = card->findChild<QPushButton*>("qaflEditCancel");
            QVERIFY(save && cancel);
            QCoreApplication::processEvents();
            QCOMPARE(save->x() > cancel->x(), rtl);
            fixture.open("qaflEditExtrasRow");
            for (const auto name : {"qaflEditUsername", "qaflEditPassword", "qaflEditWebsite"}) {
                auto* field = card->findChild<QLineEdit*>(name);
                QVERIFY(field);
                QVERIFY(Qafl::Test::readsLtrFromItsLabel(field));
            }
            auto* username = card->findChild<QLineEdit*>("qaflEditUsername");
            auto* password = card->findChild<QLineEdit*>("qaflEditPassword");
            auto* passwordReveal =
                password->findChild<QToolButton*>("qaflEditPasswordReveal", Qt::FindDirectChildrenOnly);
            auto* generate = password->findChild<QToolButton*>("qaflEditGenerate", Qt::FindDirectChildrenOnly);
            auto* strength = card->findChild<QProgressBar*>("qaflEditStrength");
            auto* strengthLabel = card->findChild<QLabel*>("qaflEditStrengthLabel");
            auto* attrValue = card->findChild<QLineEdit*>("qaflEditAttributeValue");
            auto* attrReveal =
                attrValue ? attrValue->findChild<QToolButton*>("qaflEditAttributeReveal", Qt::FindDirectChildrenOnly)
                          : nullptr;
            auto* attrMore = card->findChild<QToolButton*>("qaflEditFieldMore");
            QVERIFY(username && password && passwordReveal && generate && strength && strengthLabel && attrValue
                    && attrReveal && attrMore);
            QCOMPARE(password->width(), username->width());
            QVERIFY(password->rect().contains(passwordReveal->geometry()));
            QVERIFY(password->rect().contains(generate->geometry()));
            QCOMPARE(generate->x() < passwordReveal->x(), rtl);
            QCOMPARE(passwordReveal->geometry().center().x() < password->width() / 2, rtl);
            QVERIFY(strengthLabel->isVisible());
            QCOMPARE(strength->height(), 3);
            QCOMPARE(strengthLabel->x() < strength->x(), rtl);
            QVERIFY(attrValue->rect().contains(attrReveal->geometry()));
            QCOMPARE(attrReveal->geometry().center().x() < attrValue->width() / 2, rtl);
            QCOMPARE(attrMore->x() < attrValue->x(), rtl);
            if (!shots.isEmpty()) {
                const QDir directory(shots);
                QVERIFY(m_mainWindow->grab().save(directory.filePath(QString("edit-in-place-%1.png").arg(theme))));
                if (theme == "light") {
                    auto* add = card->findChild<QPushButton*>("qaflEditAddField");
                    auto* menu = card->findChild<QMenu*>("qaflEditFieldMenu");
                    QVERIFY(add && menu);
                    auto* scroll = card->findChild<QScrollArea*>();
                    scroll->ensureWidgetVisible(add);
                    add->click();
                    QTRY_VERIFY(menu->isVisible());
                    const auto anchor = add->mapTo(m_mainWindow.get(), QPoint(0, -menu->height()));
                    QVERIFY(saveEditPopup(menu, directory.filePath("edit-add-field-menu-light.png"), anchor));
                    menu->hide();
                    card->findChild<QLineEdit*>("qaflEditTitle")->setText("A draft title");
                    answerEditPrompt(QMessageBox::Cancel, directory.filePath("edit-unsaved-prompt-light.png"));
                    QTest::keyClick(card->findChild<QLineEdit*>("qaflEditTitle"), Qt::Key_Escape);
                    QVERIFY(fixture.card());
                    card->findChild<QLineEdit*>("qaflEditTitle")->setText(fixture.entry->title());
                }

                auto* more = card->findChild<QAbstractButton*>("qaflEditMore");
                QVERIFY(more);
                more->click();
                auto* editor = fixture.widget->findChild<QWidget*>("editEntryWidget");
                QVERIFY(editor && editor->isVisible());
                auto* categories = editor->findChild<QListWidget*>("categoryList");
                QVERIFY(categories && categories->property("qaflSettingsCategories").toBool());
                const auto savePage = [&](const QString& name) {
                    QCoreApplication::processEvents();
                    return m_mainWindow->grab().save(directory.filePath(name.arg(theme)));
                };
                // Desktop audit 2026-12: the expiry date stays one left-to-right run in Arabic too.
                auto* expiry = editor->findChild<QDateTimeEdit*>("expireDatePicker");
                QVERIFY(expiry && expiry->findChild<QLineEdit*>());
                QCOMPARE(expiry->findChild<QLineEdit*>()->layoutDirection(), Qt::LeftToRight);
                QCOMPARE(expiry->displayFormat(), QString("yyyy-MM-dd HH:mm"));
                QVERIFY(savePage(QStringLiteral("editor-full-%1.png")));
                categories->setCurrentRow(1);
                QTRY_VERIFY(editor->findChild<QListView*>("attributesView")->isVisible());
                QVERIFY(savePage(QStringLiteral("editor-advanced-%1.png")));
                QVERIFY(QMetaObject::invokeMethod(editor, "cancel"));
            }
        }
    }

    void testItemViewHeaderMetaAndCopyReveal()
    {
        setListStyle(ListStyle::Cards);
        const auto clock = CardClock::install();
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        DatabaseWidget widget(db);
        widget.resize(1280, 800);
        widget.show();
        widget.entryView()->setCurrentEntry(sample);
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        QTRY_VERIFY(preview->isVisible());
        QCoreApplication::processEvents();

        // No type word in the header.
        for (auto* label : preview->findChildren<QLabel*>()) {
            if (label->isVisible()) {
                QVERIFY2(label->text() != QStringLiteral("Login"), qPrintable(label->objectName()));
            }
        }
        auto* title = preview->findChild<ElidedLabel*>(QStringLiteral("entryTitleLabel"));
        auto* subtitleDomain = preview->findChild<QLabel*>(QStringLiteral("qaflSubtitleDomain"));
        QVERIFY(title && subtitleDomain);
        QCOMPARE(title->toolTip(), QStringLiteral("Cedar Health Portal"));
        QCOMPARE(title->elideMode(), Qt::ElideRight);
        QVERIFY(subtitleDomain->text().contains(QStringLiteral("cedar.example")));
        QCOMPARE(preview->findChild<QLabel*>(QStringLiteral("entryIcon"))->size(), QSize(64, 64));

        // Every tag is named, in one line. The sample sits at the vault's root, so there is no folder to name.
        auto* folderRow = preview->findChild<Qafl::ListRow*>(QStringLiteral("qaflFolderRow"));
        QVERIFY(folderRow && folderRow->isVisible());
        const auto plain = [](QString text) {
            return text.remove(QChar(0x2068)).remove(QChar(0x2069));
        };
        QCOMPARE(plain(folderRow->text()), QStringLiteral("Tags: Health, Personal"));
        sample->setTags(QStringLiteral("One; Two; Three; Four; Five"));
        preview->setEntry(sample);
        QCoreApplication::processEvents();
        for (const char* tag : {"One", "Two", "Three", "Four", "Five"}) {
            QVERIFY2(folderRow->text().contains(QLatin1String(tag)), tag);
        }

        // Copy stays hidden until the row is hovered/focused; the eye is always shown.
        auto* copyUser = preview->findChild<QToolButton*>(QStringLiteral("qaflCopyUsername"));
        auto* copyPassword = preview->findChild<QToolButton*>(QStringLiteral("qaflCopyPassword"));
        auto* eye = preview->findChild<QToolButton*>(QStringLiteral("togglePasswordButton"));
        auto* usernameRow = preview->findChild<QWidget*>(QStringLiteral("qaflUsernameRow"));
        auto* passwordRow = preview->findChild<QWidget*>(QStringLiteral("qaflPasswordRow"));
        QVERIFY(copyUser && copyPassword && eye && usernameRow && passwordRow);
        const auto reveal = [](QWidget* row, QToolButton* button) {
            for (int i = 0; i < 100 && !button->isVisible(); ++i) {
                QTest::mouseMove(row, QPoint(8, 8));
                row->setFocus();
                QCoreApplication::processEvents();
                QTest::qWait(20);
            }
        };
        QTRY_VERIFY(!copyUser->isVisible() && !copyPassword->isVisible());
        QVERIFY(eye->isVisible());
        reveal(usernameRow, copyUser);
        QVERIFY(copyUser->isVisible());

        // Enter and Ctrl+C on a focused row copy its value.
        clipboard()->clearCopiedText();
        reveal(passwordRow, copyPassword);
        QVERIFY(copyPassword->isVisible());
        passwordRow->setFocus();
        QTest::keyClick(passwordRow, Qt::Key_Return);
        QCOMPARE(QApplication::clipboard()->text(), sample->password());
        clipboard()->clearCopiedText();
        reveal(usernameRow, copyUser);
        usernameRow->setFocus();
        QTest::keyClick(usernameRow, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), sample->username());
    }

    void testItemHeaderIdentity()
    {
        setListStyle(ListStyle::Cards);
        const auto restoreClip = qScopeGuard([] {
            config()->remove(Config::Security_ClearClipboard);
            config()->remove(Config::Security_ClearClipboardTimeout);
            clipboard()->clearCopiedText();
        });
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 8);

        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto* finance = new Group();
        finance->setName(QStringLiteral("Finance"));
        finance->setParent(db->rootGroup());
        auto* leaf = new Group();
        leaf->setName(QStringLiteral("Leaf 14"));
        leaf->setParent(finance);
        auto* both = addEntry(leaf, QStringLiteral("Both Item"), QStringLiteral("alex.morgan"));
        both->setPassword(QStringLiteral("Both#Pass77!"));
        both->setUrl(QStringLiteral("https://www.cedar.example:8443/login?next=1"));
        both->setTags(QStringLiteral("Work; Travel"));
        auto* userOnly = addEntry(leaf, QStringLiteral("User Only"), QStringLiteral("solo@example.com"));
        userOnly->setPassword(QStringLiteral("User#Pass77!"));
        auto* domainOnly = addEntry(leaf, QStringLiteral("Domain Only"), QString());
        domainOnly->setPassword(QStringLiteral("Dom#Pass77!"));
        domainOnly->setUrl(QStringLiteral("https://bank.example"));
        addEntry(leaf, QStringLiteral("Plain Item"), QString());

        DatabaseWidget widget(db);
        widget.resize(1280, 800);
        widget.show();
        widget.groupView()->setCurrentGroup(leaf);
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        QTRY_VERIFY(preview->isVisible());
        auto* view = widget.entryView();
        const auto select = [&view](Entry* entry) {
            // Focus the list first: switching entries while a subtitle link that
            // is about to hide holds focus trips a re-entrant preview refresh.
            view->setFocus();
            view->setCurrentEntry(entry);
            QCoreApplication::processEvents();
        };
        const auto plainText = [](const QString& text) {
            QString result = text;
            for (const QChar ch : {QChar(0x2066), QChar(0x2068), QChar(0x2069), QChar(0x200E), QChar(0x200F)}) {
                result.remove(ch);
            }
            return result;
        };

        auto* domainLabel = preview->findChild<QLabel*>("qaflSubtitleDomain");
        auto* kindLabel = preview->findChild<QLabel*>("qaflItemKind");
        auto* icon = preview->findChild<QLabel*>("entryIcon");
        auto* star = preview->findChild<QToolButton*>("qaflFavoriteButton");
        auto* folderRow = preview->findChild<Qafl::ListRow*>("qaflFolderRow");
        QVERIFY(domainLabel && kindLabel && icon && star && folderRow);

        // The line under the name is the website: www., port and path are stripped from it.
        select(both);
        QTRY_VERIFY(domainLabel->isVisible());
        QCOMPARE(plainText(domainLabel->text()), QStringLiteral("cedar.example"));
        QCOMPARE(domainLabel->accessibleName(), QStringLiteral("Open cedar.example"));
        QCOMPARE(domainLabel->cursor().shape(), Qt::PointingHandCursor);
        QVERIFY(kindLabel->isHidden());
        QCOMPARE(icon->size(), QSize(Qafl::Metrics::s(64), Qafl::Metrics::s(64)));

        // The star stands with the other buttons: centred on the tile, or on a line of their own under it.
        const auto centreY = [preview](QWidget* w) { return w->mapTo(preview, QPoint(0, 0)).y() + w->height() / 2; };
        const auto xOf = [preview](QWidget* w) { return w->mapTo(preview, QPoint(0, 0)).x(); };
        QVERIFY(qAbs(centreY(star) - centreY(icon)) <= 2
                || star->mapTo(preview, QPoint(0, 0)).y() >= icon->mapTo(preview, QPoint(0, 0)).y() + icon->height());
        QVERIFY(xOf(star) > xOf(icon));

        // The folder: its own name, the full path as tooltip, and the tags under it.
        QVERIFY(folderRow->isVisible());
        QCOMPARE(plainText(folderRow->text()), QStringLiteral("In Leaf 14"));
        QCOMPARE(plainText(folderRow->detail()), QStringLiteral("Tags: Travel, Work"));
        QCOMPARE(folderRow->toolTip(), Qafl::formatBreadcrumb(both->group()->hierarchy(), false));

        // Clicking the domain activates the Open site button.
        auto* openSite = preview->findChild<QPushButton*>("qaflOpenSiteButton");
        QVERIFY(openSite);
        QObject::disconnect(openSite, &QPushButton::clicked, nullptr, nullptr);
        QSignalSpy openSpy(openSite, &QPushButton::clicked);
        QTest::mouseClick(domainLabel, Qt::LeftButton);
        QCOMPARE(openSpy.size(), 1);

        // Without a website there is nothing to open, and no line that repeats the username.
        select(userOnly);
        QTRY_VERIFY(domainLabel->isHidden());
        QVERIFY(openSite->isHidden());
        QVERIFY(kindLabel->isHidden() || !kindLabel->text().contains(QStringLiteral("solo")));

        select(domainOnly);
        QTRY_VERIFY(domainLabel->isVisible());
        QCOMPARE(plainText(domainLabel->text()), QStringLiteral("bank.example"));
        QVERIFY(openSite->isVisible());

        // Pressing the folder's row chooses the item's folder in the sidebar. The DatabaseWidget reaction is
        // disconnected so the item stays up while the sidebar selection is moved away first.
        select(both);
        QVERIFY(QObject::disconnect(widget.groupView(), &GroupView::groupSelectionChanged, &widget, nullptr));
        widget.groupView()->setCurrentGroup(finance);
        QCoreApplication::processEvents();
        QCOMPARE(widget.groupView()->currentGroup(), finance);
        QVERIFY(folderRow->isVisible());
        folderRow->click();
        QCoreApplication::processEvents();
        QCOMPARE(widget.groupView()->currentGroup(), leaf);

        // RTL: tile on the right, star on the left, values stay isolated LTR.
        {
            const auto translators = installTestLanguage("ar");
            preview->refresh();
            QCoreApplication::processEvents();
            QVERIFY(domainLabel->text().contains(QStringLiteral("cedar.example")));
            QVERIFY(xOf(icon) > xOf(star));
        }
    }

    void testItemHeaderRootSubtitleHidden()
    {
        setListStyle(ListStyle::Cards);
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto* rootItem = addEntry(db->rootGroup(), QStringLiteral("Root Item"), QString());
        rootItem->setPassword(QStringLiteral("Root#Pass77!"));

        DatabaseWidget widget(db);
        widget.resize(1280, 800);
        widget.show();
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        QTRY_VERIFY(preview->isVisible());
        widget.entryView()->setCurrentEntry(rootItem);
        QCoreApplication::processEvents();
        // Nothing is said about a place, a website or tags it does not have.
        QVERIFY(preview->findChild<QWidget*>("qaflSubtitleDomain")->isHidden());
        QVERIFY(preview->findChild<QWidget*>("qaflFolderRow")->isHidden());
        QVERIFY(preview->findChild<QWidget*>("qaflWebsiteRow")->isHidden());
    }

    void testItemViewAddTotpRowAndSafetyRow()
    {
        setListStyle(ListStyle::Cards);
        const auto clock = CardClock::install();
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto* personal = db->rootGroup();
        auto* weak = addEntry(personal, QStringLiteral("Weak Login"), QStringLiteral("weak@example.com"));
        weak->setPassword(QStringLiteral("password"));
        weak->setUrl(QStringLiteral("https://weak.example"));
        auto* strongLogin = addEntry(personal, QStringLiteral("Strong Login"), QStringLiteral("strong@example.com"));
        strongLogin->setPassword(QStringLiteral("Zq7!vR2#mK9$tL4@xW8&nP5^"));
        strongLogin->setUrl(QStringLiteral("https://strong.example"));

        DatabaseWidget widget(db);
        widget.resize(1280, 800);
        widget.show();
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);

        // Weak password: one note above the fields, and its button starts the change.
        widget.entryView()->setCurrentEntry(weak);
        QCoreApplication::processEvents();
        auto* safety = preview->findChild<Qafl::SafetySummary::Section*>(QStringLiteral("qaflSafetySummary"));
        auto* fieldsCard = preview->findChild<QWidget*>(QStringLiteral("qaflFieldsCard"));
        QVERIFY(safety && fieldsCard && !fieldsCard->isAncestorOf(safety));
        QTRY_VERIFY(safety->isVisible());
        QCOMPARE(safety->rowCount(), 1);
        QCOMPARE(preview->findChild<QLabel*>(QStringLiteral("qaflNoteTitle"))->text(),
                 QStringLiteral("This password is very easy to guess"));
        QVERIFY(safety->mapTo(preview, QPoint()).y()
                < preview->findChild<QWidget*>(QStringLiteral("qaflUsernameRow"))->mapTo(preview, QPoint()).y());
        QSignalSpy rotateSpy(safety, &Qafl::SafetySummary::Section::rotatePasswordRequested);
        auto* action = preview->findChild<QPushButton*>(QStringLiteral("qaflSafetyAction"));
        QVERIFY(action && action->isVisible());
        QCOMPARE(action->text(), QStringLiteral("Change it"));
        action->click();
        QCOMPARE(rotateSpy.size(), 1);
        auto* change = preview->window()->findChild<QDialog*>(QStringLiteral("qaflChange"));
        QVERIFY(change && change->isVisible());
        change->reject();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

        // Strong password with no code: no safety row, no blue callout, quiet add row.
        widget.entryView()->setCurrentEntry(strongLogin);
        QCoreApplication::processEvents();
        QTRY_VERIFY(!safety->isVisible());
        QCOMPARE(safety->rowCount(), 0);
        for (auto* label : preview->findChildren<QLabel*>()) {
            if (label->isVisible()) {
                QVERIFY2(!label->text().contains(QStringLiteral("No verification code saved")),
                         qPrintable(label->objectName()));
            }
        }
        auto* addButton = preview->findChild<Qafl::ListRow*>(QStringLiteral("qaflNoTotpRow"));
        QVERIFY(addButton && addButton->isVisible());
        QCOMPARE(addButton->text(), QStringLiteral("Add one-time code"));

        // The add row opens the existing set-up menu.
        QStringList menuActions;
        QTimer::singleShot(0, [&menuActions] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            QVERIFY(menu);
            QCOMPARE(menu->objectName(), QStringLiteral("qaflNoTotpSetupMenu"));
            for (auto* menuAction : menu->actions()) {
                if (!menuAction->text().isEmpty()) {
                    menuActions << menuAction->text();
                }
            }
            menu->close();
        });
        addButton->click();
        QCOMPARE(menuActions,
                 (QStringList{QStringLiteral("Scan QR from screen"),
                              QStringLiteral("Read QR from clipboard"),
                              QStringLiteral("Import QR image…"),
                              QStringLiteral("Enter setup key manually")}));
    }

    void testItemViewNotesCollapse()
    {
        setListStyle(ListStyle::Cards);
        const auto clock = CardClock::install();
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        QStringList lines;
        for (int i = 1; i <= 12; ++i) {
            lines << QStringLiteral("Note line %1").arg(i);
        }
        sample->setNotes(lines.join(QChar('\n')));
        DatabaseWidget widget(db);
        widget.resize(1280, 800);
        widget.show();
        widget.entryView()->setCurrentEntry(sample);
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        QCoreApplication::processEvents();
        auto* notes = preview->findChild<QTextEdit*>(QStringLiteral("entryNotesTextEdit"));
        auto* showMore = preview->findChild<QPushButton*>(QStringLiteral("qaflNotesShowMore"));
        QVERIFY(notes && showMore);
        QTRY_VERIFY(showMore->isVisible());
        QCOMPARE(showMore->text(), QStringLiteral("Show more"));
        const int collapsedHeight = notes->height();
        showMore->click();
        QCoreApplication::processEvents();
        QCOMPARE(showMore->text(), QStringLiteral("Show less"));
        QVERIFY(notes->height() > collapsedHeight);
        showMore->click();
        QCoreApplication::processEvents();
        QCOMPARE(showMore->text(), QStringLiteral("Show more"));
        QCOMPARE(notes->height(), collapsedHeight);
    }

    void testItemViewMoreMenuContents()
    {
        setListStyle(ListStyle::Cards);
        const auto clock = CardClock::install();
        Entry* sample = nullptr;
        auto db = makeCardsDatabase(sample);
        auto widget = std::make_unique<DatabaseWidget>(db);
        auto* tabs = m_mainWindow->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        tabs->addDatabaseTab(widget.get());
        const auto detach = qScopeGuard([this, tabs, &widget] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_mainWindow->hide();
        });
        m_mainWindow->resize(1280, 800);
        m_mainWindow->show();
        widget->entryView()->setCurrentEntry(sample);
        auto* preview = widget->findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        preview->show();
        QCoreApplication::processEvents();

        auto* attach = preview->findChild<QAction*>(QStringLiteral("qaflMoreAttachFile"));
        auto* autoType = preview->findChild<QAction*>(QStringLiteral("qaflMoreAutoType"));
        auto* advanced = preview->findChild<QAction*>(QStringLiteral("qaflMoreAdvancedProperties"));
        auto* largeType = preview->findChild<QAction*>(QStringLiteral("qaflMoreLargeType"));
        QVERIFY(attach && autoType && advanced && largeType);
        QCOMPARE(attach->text(), QStringLiteral("Attach a file"));
        QCOMPARE(advanced->text(), QStringLiteral("Advanced item properties"));

        auto* more = preview->findChild<QToolButton*>(QStringLiteral("qaflItemMoreButton"));
        QVERIFY(more);
        QTRY_VERIFY(more->isVisible());
        more->click();
        QCoreApplication::processEvents();
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        QVERIFY(menu);
        QVERIFY(menu->actions().contains(attach));
        QVERIFY(menu->actions().contains(autoType));
        QVERIFY(menu->actions().contains(advanced));
        QVERIFY(menu->actions().contains(largeType));
        menu->close();
        QCoreApplication::processEvents();
        QVERIFY(!menu->actions().contains(attach));
    }

    void testEditCardOrderHeaderAndTotp()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* widget = fixture.widget.get();
        widget->switchToEntryEdit();
        auto* card = fixture.card();
        QVERIFY(card);
        auto* title = card->findChild<QLineEdit*>(QStringLiteral("qaflEditTitle"));
        auto* user = card->findChild<QLineEdit*>(QStringLiteral("qaflEditUsername"));
        auto* password = card->findChild<QLineEdit*>(QStringLiteral("qaflEditPassword"));
        auto* website = card->findChild<QLineEdit*>(QStringLiteral("qaflEditWebsite"));
        QVERIFY(title && user && password && website);
        QCoreApplication::processEvents();
        QVERIFY(title->mapTo(card, QPoint()).y() < user->mapTo(card, QPoint()).y());
        QVERIFY(user->mapTo(card, QPoint()).y() < password->mapTo(card, QPoint()).y());
        QVERIFY(password->mapTo(card, QPoint()).y() < website->mapTo(card, QPoint()).y());
        QCOMPARE(title->height(), 36);
        QCOMPARE(card->findChild<QProgressBar*>(QStringLiteral("qaflEditStrength"))->height(), 3);

        QCOMPARE(card->accessibleName(), QStringLiteral("Edit item"));
        QVERIFY2(!card->findChild<QLabel*>(QStringLiteral("qaflEditHeading")), "the item's own name is heading enough");
        auto* save = card->findChild<QPushButton*>(QStringLiteral("qaflEditSave"));
        QVERIFY(save);
        QVERIFY(save->toolTip().contains(QStringLiteral("Ctrl+S")));

        // No code yet: the row says what one is, and opens one paste field with the scan button and the
        // step-by-step link.
        auto* codeRow = card->findChild<Qafl::ListRow*>(QStringLiteral("qaflEditCodeRow"));
        QVERIFY(codeRow && codeRow->isVisible());
        QCOMPARE(codeRow->detail(), QStringLiteral("The six digits a site asks for after the password."));
        fixture.open("qaflEditCodeRow");
        auto* paste = card->findChild<QLineEdit*>(QStringLiteral("qaflEditOtpPaste"));
        auto* scan = card->findChild<QToolButton*>(QStringLiteral("qaflEditTotpScanQr"));
        auto* stepLink = card->findChild<QLabel*>(QStringLiteral("qaflEditTotpSetup"));
        QVERIFY(paste && paste->isVisible());
        QCOMPARE(paste->placeholderText(), QStringLiteral("Paste a setup key or otpauth:// link"));
        QVERIFY(scan && scan->isVisible());
        QCOMPARE(scan->toolTip(), QStringLiteral("Scan QR code"));
        QVERIFY(stepLink && stepLink->isVisible());
        QVERIFY(stepLink->text().contains(QStringLiteral("Set up step by step")));
        QVERIFY(!card->findChild<QLabel*>(QStringLiteral("qaflEditTotpStatus"))->isVisible());

        // The step-by-step link runs the existing set-up flow.
        QMetaObject::invokeMethod(stepLink,
                                  "linkActivated",
                                  Qt::DirectConnection,
                                  Q_ARG(QString, QStringLiteral("setup")));
        QCoreApplication::processEvents();
        auto* dialog = card->findChild<TotpSetupDialog*>();
        QVERIFY(dialog);
        dialog->reject();
        QCoreApplication::processEvents();

        // Pasting a valid setup key switches to the saved state.
        paste->setFocus();
        QTest::keyClicks(paste, QStringLiteral("JBSWY3DPEHPK3PXP"));
        QCoreApplication::processEvents();
        auto* status = card->findChild<QLabel*>(QStringLiteral("qaflEditTotpStatus"));
        QVERIFY(status && status->isVisible());
        QCOMPARE(status->text(), QStringLiteral("One-time code saved"));
        QVERIFY(!paste->isVisible());
        QVERIFY(card->findChild<QLabel*>(QStringLiteral("qaflEditTotpChange"))->isVisible());
        QCOMPARE(codeRow->detail(), QStringLiteral("On"));
        fixture.cancel();
    }

    // The rare things wait under rows that say what they hold. Nothing opens by itself.
    void testEditRowsSayWhatTheyHold()
    {
        EditFixture fixture(m_mainWindow.get());
        fixture.widget->switchToEntryEdit();
        auto* card = fixture.card();
        QVERIFY(card);
        const auto detail = [card](const char* name) {
            auto* row = card->findChild<Qafl::ListRow*>(QLatin1String(name));
            return row ? row->detail() : QString();
        };
        const auto body = [card](const char* name) { return card->findChild<QWidget*>(QLatin1String(name)); };
        for (const auto* name : {"qaflEditCodeBody", "qaflEditPlaceBody", "qaflEditExtrasBody", "qaflEditFillingBody"}) {
            QVERIFY2(body(name) && !body(name)->isVisible(), name);
        }
        QVERIFY2(detail("qaflEditPlaceRow").contains("Health, Personal"), qPrintable(detail("qaflEditPlaceRow")));
        QCOMPARE(detail("qaflEditExtrasRow"), QString("1 file, 1 extra field"));
        QCOMPARE(detail("qaflEditFillingRow"), QString("The usual way"));

        // The keyboard opens and closes a row, and what it opened is next in the tab order.
        auto* row = card->findChild<QAbstractButton*>("qaflEditExtrasRow");
        row->setFocus();
        QTest::keyClick(row, Qt::Key_Return);
        QVERIFY(row->isChecked() && body("qaflEditExtrasBody")->isVisible());
        QTest::keyClick(row, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), card->findChild<QComboBox*>("qaflEditExpires"));

        // The row under a closed one keeps up with what is chosen inside.
        auto* expires = card->findChild<QComboBox*>("qaflEditExpires");
        expires->setCurrentIndex(expires->findData(12));
        QVERIFY(card->findChild<QDateTimeEdit*>("qaflEditExpiryDate")->isVisible());
        card->findChild<QCheckBox*>("qaflEditExcluded")->click();
        QCOMPARE(detail("qaflEditExtrasRow"), QString("Expires: In a year, 1 file, 1 extra field, Left out of Safety"));
        expires->setCurrentIndex(expires->findData(0));
        QVERIFY(!card->findChild<QDateTimeEdit*>("qaflEditExpiryDate")->isVisible());
        card->findChild<QCheckBox*>("qaflEditExcluded")->click();
        QVERIFY(!fixture.widget->isEditWidgetModified());

        row->setFocus();
        QTest::keyClick(row, Qt::Key_Space);
        QVERIFY(!row->isChecked() && !body("qaflEditExtrasBody")->isVisible());
        fixture.cancel();
    }

    // Everything the old editor's pages could change is still here, is saved, and lands in the same place.
    void testEveryOldFieldIsStillSaved()
    {
        const auto browser = config()->get(Config::Browser_Enabled);
        const auto restore = qScopeGuard([browser] { config()->set(Config::Browser_Enabled, browser); });
        config()->set(Config::Browser_Enabled, true);
        EditFixture fixture(m_mainWindow.get());
        auto* widget = fixture.widget.get();
        auto* entry = fixture.entry;
        entry->attributes()->set("KP2A_URL", "https://old.cedar.example");
        entry->attributes()->set("Plain", "shown value");
        AutoTypeAssociations before;
        before.add({"Cedar*", ""});
        entry->autoTypeAssociations()->copyDataFrom(&before);
        const auto uuid = entry->uuid();
        auto* work = fixture.db->rootGroup()->children().first();
        const QUuid picture = QUuid::createUuid();
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && QImage(16, 16, QImage::Format_RGB32).save(&buffer, "PNG"));
        fixture.db->metadata()->addCustomIcon(picture, png);
        fixture.db->markAsClean();
        const auto history = entry->historyItems().size();

        widget->switchToEntryEdit();
        auto* card = fixture.card();
        QVERIFY(card);
        const auto line = [card](const char* name, int index = 0) {
            return card->findChildren<QLineEdit*>(QLatin1String(name)).value(index);
        };
        // Nothing is changed by only looking at it, with every row open.
        for (const auto* row : {"qaflEditCodeRow", "qaflEditPlaceRow", "qaflEditExtrasRow", "qaflEditFillingRow"}) {
            fixture.open(row);
        }
        QVERIFY(!widget->isEditWidgetModified());

        // Page "Entry"
        line("qaflEditTitle")->setText("New title");
        line("qaflEditUsername")->setText("new.user");
        line("qaflEditPassword")->setText("new-password-7!");
        line("qaflEditWebsite")->setText("https://new.example");
        card->findChild<TagsEdit*>("qaflEditTags")->tags({"One", "Two"});
        card->findChild<QTextEdit*>("qaflEditNotes")->setPlainText("New notes");
        const QDateTime expiry(QDate(2031, 4, 5), QTime(6, 7, 8));
        auto* expires = card->findChild<QComboBox*>("qaflEditExpires");
        expires->setCurrentIndex(expires->findData(-1));
        card->findChild<QDateTimeEdit*>("qaflEditExpiryDate")->setDateTime(expiry);
        // Page "Advanced"
        QCOMPARE(line("qaflEditAttributeValue", 0)->parentWidget()->isVisible(), true);
        for (auto* value : card->findChildren<QLineEdit*>("qaflEditAttributeValue")) {
            value->setText(value->accessibleName() + " changed");
        }
        card->findChild<QToolButton*>("qaflEditRemoveFile")->click();
        QCoreApplication::processEvents();
        QVERIFY(!card->findChild<QToolButton*>("qaflEditRemoveFile"));
        card->findChild<QCheckBox*>("qaflEditExcluded")->click();
        // Page "Auto-Type"
        card->findChild<QCheckBox*>("qaflEditAutoType")->click();
        card->findChild<QComboBox*>("qaflEditOrder")->setCurrentIndex(1);
        QVERIFY(line("qaflEditSequence")->isVisible());
        QVERIFY2(!line("qaflEditSequence")->text().isEmpty(), "starts from the order it had");
        line("qaflEditSequence")->setText("{PASSWORD}{ENTER}");
        card->findChild<QPushButton*>("qaflEditAddWindow")->click();
        const auto windows = card->findChildren<QComboBox*>("qaflEditWindow");
        QCOMPARE(windows.size(), 2);
        QCOMPARE(windows[0]->currentText(), QString("Cedar*"));
        windows[1]->lineEdit()->setText("Terminal*");
        line("qaflEditWindowSequence", 1)->setText("{USERNAME}");
        // Page "Browser Integration"
        QCOMPARE(line("qaflEditMoreWebsite")->text(), QString("https://old.cedar.example"));
        line("qaflEditMoreWebsite")->setText("https://second.example");
        line("qaflEditWebsite")->findChild<QToolButton*>("qaflEditAddWebsite")->click();
        line("qaflEditMoreWebsite", 1)->setText("https://third.example");
        card->findChild<QCheckBox*>("qaflEditOffer")->click();
        card->findChild<QCheckBox*>("qaflEditSubmit")->click();
        card->findChild<QComboBox*>("qaflEditBasicSignIn")->setCurrentIndex(1);
        // Page "Icon"
        card->findChild<QAbstractButton*>("qaflEditPicture")->click();
        QTRY_VERIFY(QApplication::activeModalWidget());
        auto* pictures = QApplication::activeModalWidget()->findChild<EditWidgetIcons*>();
        QVERIFY(pictures);
        auto* own = pictures->findChild<QListView*>("customIconsView");
        QVERIFY(own && own->model()->rowCount() == 1);
        pictures->findChild<QRadioButton*>("customIconsRadio")->click();
        own->setCurrentIndex(own->model()->index(0, 0));
        QApplication::activeModalWidget()->findChild<QPushButton*>("qaflEditPictureDone")->click();
        // And one the old editor never had: the folder.
        auto* folder = card->findChild<QComboBox*>("qaflEditFolder");
        folder->setCurrentIndex(folder->findData(work->uuid()));

        QVERIFY(widget->isEditWidgetModified());
        QTest::keyClick(line("qaflEditTitle"), Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(!fixture.card());

        auto* saved = fixture.db->rootGroup()->findEntryByUuid(uuid);
        QCOMPARE(saved, entry);
        QCOMPARE(entry->title(), QString("New title"));
        QCOMPARE(entry->username(), QString("new.user"));
        QCOMPARE(entry->password(), QString("new-password-7!"));
        QCOMPARE(entry->url(), QString("https://new.example"));
        QCOMPARE(entry->notes(), QString("New notes"));
        QCOMPARE(entry->tagList(), QStringList({"One", "Two"}));
        QVERIFY(entry->timeInfo().expires());
        QCOMPARE(entry->timeInfo().expiryTime(), expiry.toUTC());
        QCOMPARE(entry->attributes()->value("Recovery ID"), QString("Recovery ID changed"));
        QVERIFY(entry->attributes()->isProtected("Recovery ID"));
        QCOMPARE(entry->attributes()->value("Plain"), QString("Plain changed"));
        QVERIFY(entry->attachments()->isEmpty());
        QVERIFY(entry->excludeFromReports());
        QVERIFY(!entry->autoTypeEnabled());
        QCOMPARE(entry->defaultAutoTypeSequence(), QString("{PASSWORD}{ENTER}"));
        QCOMPARE(entry->autoTypeAssociations()->size(), 2);
        QCOMPARE(entry->autoTypeAssociations()->get(0).window, QString("Cedar*"));
        QCOMPARE(entry->autoTypeAssociations()->get(1).window, QString("Terminal*"));
        QCOMPARE(entry->autoTypeAssociations()->get(1).sequence, QString("{USERNAME}"));
        QCOMPARE(entry->attributes()->value("KP2A_URL"), QString("https://second.example"));
        QCOMPARE(entry->attributes()->value("KP2A_URL_1"), QString("https://third.example"));
        QCOMPARE(entry->customData()->value("BrowserHideEntry"), QString("true"));
        QCOMPARE(entry->customData()->value("BrowserSkipAutoSubmit"), QString("true"));
        QCOMPARE(entry->customData()->value("BrowserOnlyHttpAuth"), QString("true"));
        QVERIFY(!entry->customData()->contains("BrowserNotHttpAuth"));
        QCOMPARE(entry->iconUuid(), picture);
        QCOMPARE(entry->group(), work);
        QCOMPARE(widget->currentSelectedEntry(), entry);
        QCOMPARE(entry->historyItems().size(), history + 1);

        // The pages that stayed as they were are one press away: history, colours, the SSH key and the dates.
        widget->switchToEntryEdit();
        QVERIFY(fixture.card());
        fixture.card()->findChild<QAbstractButton*>("qaflEditMore")->click();
        QVERIFY(!fixture.card());
        auto* full = widget->findChild<QWidget*>("editEntryWidget");
        QTRY_VERIFY(full && full->isVisible());
        for (const auto* name : {"historyView", "fgColorCheckBox", "bgColorCheckBox", "uuidEdit"}) {
            QVERIFY2(full->findChild<QWidget*>(QLatin1String(name)), name);
        }
        QVERIFY(QMetaObject::invokeMethod(full, "cancel"));
    }

    // Renaming a field, hiding it and showing it again, without losing a letter of it.
    void testExtraFieldActions()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* entry = fixture.entry;
        entry->attributes()->remove("Recovery ID");
        entry->attributes()->set("Lines", "first\r\nsecond", false);
        fixture.widget->switchToEntryEdit();
        fixture.open("qaflEditExtrasRow");
        QVERIFY(fixture.card()->findChild<QTextEdit*>("qaflEditAttributeValue"));

        fixture.fieldMenuAction(0, "qaflEditHideAttribute");
        auto* hidden = fixture.card()->findChild<QLineEdit*>("qaflEditAttributeValue");
        QVERIFY(hidden);
        QCOMPARE(hidden->echoMode(), QLineEdit::Password);
        QVERIFY(fixture.widget->isEditWidgetModified());
        fixture.fieldMenuAction(0, "qaflEditShowAttribute");
        auto* text = fixture.card()->findChild<QTextEdit*>("qaflEditAttributeValue");
        QVERIFY(text);
        QCOMPARE(text->toPlainText(), QString("first\nsecond"));

        fixture.fieldMenuAction(0, "qaflEditRenameAttribute");
        auto* name = fixture.card()->findChild<QLineEdit*>("qaflEditAttributeName");
        QVERIFY(name);
        QCOMPARE(m_mainWindow->focusWidget(), name);
        QCOMPARE(name->text(), QString("Lines"));
        name->setText("");
        fixture.card()->findChild<QPushButton*>("qaflEditSave")->click();
        auto* problem = fixture.card()->findChild<QLabel*>("qaflEditProblem");
        QVERIFY(problem && problem->isVisible());
        QCOMPARE(problem->text(), QString("Give this field a name."));
        name->setText("Verses");
        fixture.card()->findChild<QPushButton*>("qaflEditSave")->click();
        QVERIFY(!fixture.card());
        QVERIFY(!entry->attributes()->contains("Lines"));
        QCOMPARE(entry->attributes()->value("Verses").remove('\r'), QString("first\nsecond"));
        QVERIFY(!entry->attributes()->isProtected("Verses"));
    }

    // A mistake in a typing order is said where the person is looking, once, and never blocks for good.
    void testTypingOrderMistakeIsSaidOnce()
    {
        EditFixture fixture(m_mainWindow.get());
        fixture.widget->switchToEntryEdit();
        auto* card = fixture.card();
        fixture.open("qaflEditFillingRow");
        card->findChild<QComboBox*>("qaflEditOrder")->setCurrentIndex(1);
        auto* sequence = card->findChild<QLineEdit*>("qaflEditSequence");
        sequence->setText("{USERNAME}{NOTHING");
        card->findChild<QAbstractButton*>("qaflEditFillingRow")->click();
        QVERIFY(!sequence->isVisible());
        auto* save = card->findChild<QPushButton*>("qaflEditSave");
        save->click();
        QCOMPARE(fixture.card(), card);
        QVERIFY2(sequence->isVisible(), "the row with the mistake opens");
        QCOMPARE(QApplication::focusWidget(), sequence);
        auto* problem = card->findChild<QLabel*>("qaflEditProblem");
        QVERIFY(problem->isVisible() && problem->text().contains("mistake"));
        QVERIFY(fixture.entry->defaultAutoTypeSequence().isEmpty());
        save->click();
        QVERIFY(!fixture.card());
        QCOMPARE(fixture.entry->defaultAutoTypeSequence(), QString("{USERNAME}{NOTHING"));
    }

    // What a folder settles for everything in it shows, and cannot be changed here.
    void testFolderDecidesFilling()
    {
        const auto browser = config()->get(Config::Browser_Enabled);
        const auto restore = qScopeGuard([browser] { config()->set(Config::Browser_Enabled, browser); });
        config()->set(Config::Browser_Enabled, true);
        EditFixture fixture(m_mainWindow.get());
        fixture.db->rootGroup()->setCustomDataTriState("BrowserHideEntry", Group::Enable);
        fixture.widget->switchToEntryEdit();
        auto* card = fixture.card();
        fixture.open("qaflEditFillingRow");
        auto* offer = card->findChild<QCheckBox*>("qaflEditOffer");
        QVERIFY(!offer->isChecked() && !offer->isEnabled());
        QVERIFY(card->findChild<QCheckBox*>("qaflEditSubmit")->isEnabled());
        QVERIFY(card->findChild<QLabel*>("qaflEditFolderDecides")->isVisible());
        QVERIFY(!fixture.widget->isEditWidgetModified());
        card->findChild<QLineEdit*>("qaflEditTitle")->setText("Saved anyway");
        card->findChild<QPushButton*>("qaflEditSave")->click();
        QVERIFY(!fixture.card());
        QVERIFY(!fixture.entry->customData()->contains("BrowserHideEntry"));
    }

    // The question names what would be lost, and a new item can be put in any folder.
    void testUnsavedQuestionAndNewItemFolder()
    {
        EditFixture fixture(m_mainWindow.get());
        fixture.widget->switchToEntryEdit();
        fixture.card()->findChild<QLineEdit*>("qaflEditUsername")->setText("somebody.else");
        QStringList said;
        QTimer::singleShot(0, fixture.widget.get(), [&said] {
            auto* prompt = QApplication::activeModalWidget();
            QVERIFY(prompt);
            for (auto* label : prompt->findChildren<QLabel*>()) {
                said << label->text().remove(QChar(0x2068)).remove(QChar(0x2069));
            }
            prompt->findChild<QPushButton*>("qaflEditUnsavedCancel")->click();
        });
        fixture.card()->findChild<QPushButton*>("qaflEditCancel")->click();
        QVERIFY2(fixture.card(), "Keep editing keeps it open");
        QVERIFY2(said.contains("Keep the changes to Cedar Health Portal?"), qPrintable(said.join('|')));
        QVERIFY2(said.contains("You changed: username."), qPrintable(said.join('|')));
        fixture.cancel();
        QCOMPARE(fixture.entry->username(), QString("alex.morgan"));

        fixture.widget->createEntry();
        auto* card = fixture.card();
        QVERIFY(card);
        QCOMPARE(card->findChild<QLabel*>("qaflEditHeading")->text(), QString("New Login"));
        card->findChild<QLineEdit*>("qaflEditTitle")->setText("Put away");
        fixture.open("qaflEditPlaceRow");
        auto* work = fixture.db->rootGroup()->children().first();
        auto* folder = card->findChild<QComboBox*>("qaflEditFolder");
        folder->setCurrentIndex(folder->findData(work->uuid()));
        card->findChild<QPushButton*>("qaflEditSave")->click();
        QVERIFY(!fixture.card());
        auto* made = work->findEntryByPath("Put away");
        QVERIFY(made);
        QCOMPARE(fixture.widget->currentSelectedEntry(), made);
    }

    void testEditCardKeyboardSaveAndEscape()
    {
        EditFixture fixture(m_mainWindow.get());
        auto* widget = fixture.widget.get();
        auto* entry = fixture.entry;
        widget->switchToEntryEdit();
        auto* card = fixture.card();
        QVERIFY(card);
        auto* title = card->findChild<QLineEdit*>(QStringLiteral("qaflEditTitle"));
        QVERIFY(title);
        title->setFocus();
        title->setText(QStringLiteral("Keyboard Saved Title"));
        QTest::keyClick(title, Qt::Key_S, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(!fixture.card());
        QCOMPARE(entry->title(), QStringLiteral("Keyboard Saved Title"));

        widget->switchToEntryEdit();
        card = fixture.card();
        QVERIFY(card);
        title = card->findChild<QLineEdit*>(QStringLiteral("qaflEditTitle"));
        title->setFocus();
        title->setText(QStringLiteral("Unsaved Title"));
        bool prompted = false;
        QTimer::singleShot(0, [&prompted] {
            auto* sheet = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(sheet && sheet->objectName() == QStringLiteral("qaflEditUnsavedSheet"));
            auto* keep = sheet->findChild<QPushButton*>(QStringLiteral("qaflEditUnsavedCancel"));
            QVERIFY(keep);
            prompted = true;
            keep->click();
        });
        QTest::keyClick(title, Qt::Key_Escape);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(prompted);
        QVERIFY(fixture.card() != nullptr);
        QCOMPARE(entry->title(), QStringLiteral("Keyboard Saved Title"));
        fixture.cancel();
    }
    void rtlBidiNumeralsAndArabicTranslations()
    {
        const auto hasEasternArabicDigits = [](const QString& text) {
            for (const QChar ch : text) {
                if (ch.unicode() >= 0x0660 && ch.unicode() <= 0x0669) {
                    return true;
                }
            }
            return false;
        };

        // 1. Breadcrumb mirroring & bidi isolation helpers.
        const QStringList pathParts{QStringLiteral("Passwords"), QStringLiteral("Internet"), QStringLiteral("Shopping")};
        const QString ltrPath = Qafl::formatBreadcrumb(pathParts, false);
        QVERIFY(!ltrPath.startsWith(QChar(0x200F)));
        QVERIFY(ltrPath.contains(QStringLiteral(" \u203A ")));
        QVERIFY(ltrPath.contains(QStringLiteral("\u2068Passwords\u2069")));

        const QString rtlPath = Qafl::formatBreadcrumb(pathParts, true);
        QVERIFY(rtlPath.startsWith(QChar(0x200F)));
        QVERIFY(rtlPath.contains(QStringLiteral(" \u2039 ")));
        QVERIFY(rtlPath.contains(QStringLiteral("\u2068Passwords\u2069")));
        QVERIFY(rtlPath.contains(QStringLiteral("\u2068Shopping\u2069")));

        const QString rtlTitle = Qafl::formatTitleParts(
            {QStringLiteral("Personal"), QStringLiteral("بوابة سيدار الصحية"), QStringLiteral("تعديل الإدخال")}, true);
        QVERIFY(rtlTitle.startsWith(QChar(0x200F)));
        QVERIFY(rtlTitle.contains(QStringLiteral("\u2068Personal\u2069")));
        QVERIFY(rtlTitle.contains(QStringLiteral("\u2068بوابة سيدار الصحية\u2069")));
        QVERIFY(rtlTitle.contains(QStringLiteral(" \u2022 ")));

        // 2. Consistent Latin digits & LTR isolates even when the process locale is Arabic.
        const auto previousLocale = QLocale();
        const auto restoreLocale = qScopeGuard([previousLocale] { QLocale::setDefault(previousLocale); });
        QLocale::setDefault(QLocale(QLocale::Arabic, QLocale::Egypt));
        const QDate sampleDate(2026, 12, 3);
        const QDateTime sampleDt(sampleDate, QTime(13, 58, 0));
        const QString formattedDate = Qafl::formatDate(sampleDate);
        const QString formattedDateTime = Qafl::formatDateTime(sampleDt);
        const QString formattedScore = Qafl::formatNumber(85);
        QCOMPARE(formattedDate, QStringLiteral("\u20662026-12-03\u2069"));
        QCOMPARE(formattedDateTime, QStringLiteral("\u20662026-12-03 13:58\u2069"));
        QCOMPARE(formattedScore, QStringLiteral("85"));
        QVERIFY(!hasEasternArabicDigits(formattedDate));
        QVERIFY(!hasEasternArabicDigits(formattedDateTime));
        QVERIFY(!hasEasternArabicDigits(formattedScore));

        // 3. Arabic translator completeness + PreviewCard / EditEntryWidget / ReportsDialog RTL checks.
        const auto restoreLang = installTestLanguage(QStringLiteral("ar"));
        QCOMPARE(QCoreApplication::translate("QObject", "HIBP"), QStringLiteral("فحص التسريبات (HIBP)"));
        QCOMPARE(QCoreApplication::translate("QObject", "Passkeys"), QStringLiteral("مفاتيح المرور"));
        QCOMPARE(QCoreApplication::translate("MainWindow", "Passkeys…"), QStringLiteral("مفاتيح المرور…"));
        QCOMPARE(QCoreApplication::translate("ReportsWidgetPasskeys", "No entries with passkeys."),
                 QStringLiteral("لا توجد عناصر تحتوي على مفاتيح مرور."));
        QCOMPARE(QCoreApplication::translate("ReportsWidgetStatistics", "Number of passkeys"),
                 QStringLiteral("عدد مفاتيح المرور"));
        QCOMPARE(QCoreApplication::translate("EditEntryWidgetMain", "UR&L:"), QStringLiteral("الموقع الإلكتروني:"));
        QCOMPARE(QCoreApplication::translate("Entry", "URL"), QStringLiteral("الموقع الإلكتروني"));
        QCOMPARE(QCoreApplication::translate("Qafl::Dialogs", "Close"), QStringLiteral("إغلاق"));

        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("rtl-test"));
        db->setKey(key, false, false, false);
        db->rootGroup()->setName(QStringLiteral("Passwords"));
        auto* internet = new Group();
        internet->setName(QStringLiteral("Internet"));
        internet->setParent(db->rootGroup());
        auto* shopping = new Group();
        shopping->setName(QStringLiteral("Shopping"));
        shopping->setParent(internet);
        auto* entry = addEntry(shopping, QStringLiteral("بوابة سيدار الصحية"), QStringLiteral("alex.morgan"));
        entry->setPassword(QStringLiteral("SuperSecret!99"));
        entry->setUrl(QStringLiteral("https://cedar.example/portal"));
        auto timeInfo = entry->timeInfo();
        timeInfo.setExpires(true);
        timeInfo.setExpiryTime(sampleDt.toUTC());
        timeInfo.setCreationTime(sampleDt.addDays(-10).toUTC());
        timeInfo.setLastModificationTime(sampleDt.addDays(-1).toUTC());
        entry->setTimeInfo(timeInfo);

        setListStyle(ListStyle::Cards);
        QVERIFY(Qafl::isActive());
        DatabaseWidget widget(db);
        widget.setLayoutDirection(Qt::RightToLeft);
        widget.resize(1000, 680);
        widget.show();
        widget.groupView()->setCurrentGroup(shopping);
        widget.entryView()->setCurrentEntry(entry);
        QCoreApplication::processEvents();

        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        // The folder's row carries the full RTL path as its tooltip.
        auto* folderRow = preview->findChild<Qafl::ListRow*>("qaflFolderRow");
        QVERIFY(folderRow && folderRow->isVisible());
        QVERIFY(folderRow->text().contains(QStringLiteral("Shopping")));
        QVERIFY(folderRow->toolTip().startsWith(QChar(0x200F)));
        QVERIFY(folderRow->toolTip().contains(QStringLiteral(" \u2039 ")));

        auto* expiry = preview->findChild<Qafl::ListRow*>("qaflExpiryRow");
        QVERIFY(expiry && expiry->isVisible());
        QVERIFY(expiry->text().contains(QStringLiteral("\u20662026-12-03")));
        QVERIFY(!hasEasternArabicDigits(expiry->text()));

        auto* history = preview->findChild<Qafl::ListRow*>("qaflHistoryRow");
        QVERIFY(history && history->isVisible());
        QVERIFY(history->detail().contains(QChar(0x2066)));
        QVERIFY2(!hasEasternArabicDigits(history->text() + history->detail()), qPrintable(history->text() + history->detail()));

        auto* passwordLabel = preview->findChild<QLabel*>("entryPasswordLabel");
        auto* urlLabel = preview->findChild<ElidedLabel*>("entryUrlLabel");
        QVERIFY(passwordLabel && urlLabel);
        QCOMPARE(passwordLabel->layoutDirection(), Qt::LeftToRight);
        QCOMPARE(urlLabel->layoutDirection(), Qt::LeftToRight);

        // Full editor headline bidi isolation in RTL.
        EditEntryWidget editor;
        editor.setLayoutDirection(Qt::RightToLeft);
        editor.loadEntry(entry, false, false, QStringLiteral("Personal"), db);
        const QString headline = editor.headlineLabel()->text();
        QVERIFY(headline.startsWith(QChar(0x200F)));
        QVERIFY(headline.contains(QStringLiteral("\u2068Personal\u2069")));
        QVERIFY(headline.contains(QStringLiteral("\u2068بوابة سيدار الصحية\u2069")));

        // ReportsDialog Close button localization.
        ReportsDialog reports;
        reports.setLayoutDirection(Qt::RightToLeft);
        auto* reportsBox = reports.findChild<QDialogButtonBox*>("buttonBox");
        QVERIFY(reportsBox && reportsBox->button(QDialogButtonBox::Close));
        QCOMPARE(reportsBox->button(QDialogButtonBox::Close)->text(), QStringLiteral("إغلاق"));
    }

private:
    struct EditFixture
    {
        explicit EditFixture(MainWindow* window, const QString& theme = QStringLiteral("light"))
            : window(window)
            , tabs(window->findChild<DatabaseTabWidget*>())
            , previousTheme(config()->get(Config::GUI_ApplicationTheme))
        {
            config()->set(Config::GUI_ApplicationTheme, theme);
            kpxcApp->applyTheme();
            setListStyle(ListStyle::Cards);
            db = makeCardsDatabase(entry);
            entry->attributes()->set("Recovery ID", "Protected fixture value", true);
            widget = std::make_unique<DatabaseWidget>(db);
            tabs->addDatabaseTab(widget.get());
            window->resize(1280, 850);
            window->show();
            window->activateWindow();
            QApplication::setActiveWindow(window);
            widget->entryView()->setCurrentEntry(entry);
            widget->entryView()->setFocus();
            QCoreApplication::processEvents();
        }

        ~EditFixture()
        {
            tabs->removeTab(tabs->indexOf(widget.get()));
            window->hide();
            widget.reset();
            config()->set(Config::GUI_ApplicationTheme, previousTheme);
            kpxcApp->applyTheme();
        }

        QWidget* card() const
        {
            for (auto* editor : widget->findChildren<QWidget*>("qaflEditCard")) {
                if (!editor->isHidden()) {
                    return editor;
                }
            }
            return nullptr;
        }

        // Cancel asks when something changed; here the answer is always to drop it.
        void cancel() const
        {
            QTimer::singleShot(0, widget.get(), [] {
                auto* prompt = QApplication::activeModalWidget();
                if (prompt && prompt->objectName() == QStringLiteral("qaflEditUnsavedSheet")) {
                    prompt->findChild<QPushButton*>("qaflEditUnsavedDiscard")->click();
                }
            });
            card()->findChild<QPushButton*>("qaflEditCancel")->click();
        }

        // Opens the actions of the extra field at "index" and runs one.
        void fieldMenuAction(int index, const char* name) const
        {
            const auto buttons = card()->findChildren<QToolButton*>("qaflEditFieldMore");
            QVERIFY(index < buttons.size());
            buttons.at(index)->click();
            auto* menu = buttons.at(index)->findChild<QMenu*>("qaflEditFieldActions");
            QVERIFY(menu);
            auto* action = menu->findChild<QAction*>(QLatin1String(name));
            QVERIFY2(action, name);
            action->trigger();
            menu->close();
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }

        void open(const char* row) const
        {
            auto* button = card()->findChild<QAbstractButton*>(QLatin1String(row));
            QVERIFY2(button && !button->isHidden(), row);
            if (!button->isChecked()) {
                button->click();
            }
            QCoreApplication::processEvents();
        }

        QAction* fieldAction(const QString& text) const
        {
            const auto actions = card()->findChild<QMenu*>("qaflEditFieldMenu")->actions();
            for (auto* action : actions) {
                if (action->text() == text) {
                    return action;
                }
            }
            return nullptr;
        }

        MainWindow* const window;
        DatabaseTabWidget* const tabs;
        const QVariant previousTheme;
        QSharedPointer<Database> db;
        Entry* entry = nullptr;
        std::unique_ptr<DatabaseWidget> widget;
    };

    class EditArabicTranslation : public QTranslator
    {
    public:
        bool loadStrings(const QString& path)
        {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                return false;
            }
            while (!file.atEnd()) {
                const auto parts = QString::fromUtf8(file.readLine()).trimmed().split(u'\t');
                if (parts.size() == 3 && parts[0] == QString("Qafl::Edit::Card")) {
                    m_strings.insert(parts[1], parts[2]);
                }
            }
            return !m_strings.isEmpty();
        }

        bool isEmpty() const override
        {
            return m_strings.isEmpty();
        }

        QString translate(const char* context, const char* source, const char*, int) const override
        {
            return qstrcmp(context, "Qafl::Edit::Card") == 0 ? m_strings.value(QString::fromUtf8(source)) : QString();
        }

    private:
        QHash<QString, QString> m_strings;
    };

    bool saveEditPopup(QWidget* popup, const QString& path, const QPoint& anchor = {-1, -1}) const
    {
        auto image = m_mainWindow->grab();
        QPainter painter(&image);
        auto point = anchor.x() >= 0 ? anchor : m_mainWindow->mapFromGlobal(popup->mapToGlobal(QPoint()));
        point.setX(qBound(0, point.x(), qMax(0, m_mainWindow->width() - popup->width())));
        point.setY(qBound(0, point.y(), qMax(0, m_mainWindow->height() - popup->height())));
        painter.drawPixmap(point, popup->grab());
        painter.end();
        return image.save(path);
    }

    void answerEditPrompt(QMessageBox::StandardButton answer, const QString& shot = {})
    {
        QTimer::singleShot(0, this, [this, answer, shot] {
            auto* prompt = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(prompt);
            QVERIFY(!qobject_cast<QMessageBox*>(prompt));
            QCOMPARE(prompt->objectName(), QString("qaflEditUnsavedSheet"));
            const bool saved = shot.isEmpty() || saveEditPopup(prompt, shot);
            const char* buttonName = answer == QMessageBox::Save
                                         ? "qaflEditUnsavedSave"
                                         : (answer == QMessageBox::Discard ? "qaflEditUnsavedDiscard"
                                                                           : "qaflEditUnsavedCancel");
            auto* button = prompt->findChild<QPushButton*>(QLatin1String(buttonName));
            QVERIFY(button);
            button->click();
            QVERIFY(saved);
        });
    }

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

        QCoreApplication::processEvents();
        const auto detailsBody = preview->findChild<QWidget*>("qaflDetailsBody");
        const bool cardsMode = detailsBody && !detailsBody->isHidden();
        const auto reveal = preview->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(reveal);
        QVERIFY(reveal->autoRaise());
        QCOMPARE(reveal->iconSize(), cardsMode ? QSize(18, 18) : QSize(16, 16));
        struct Field
        {
            const char* button;
            const char* name;
            const char* row;
            const char* value;
        };
        const std::array fields{Field{"qaflCopyUsername", "Copy username", "qaflUsernameRow", "entryUsernameLabel"},
                                Field{"qaflCopyPassword",
                                      "Copy password",
                                      "qaflPasswordRow",
                                      cardsMode ? "qaflPasswordValue" : "entryPasswordLabel"},
                                cardsMode ? Field{"qaflCopyWebsite", "Copy URL", "qaflWebsiteRow", ""}
                                          : Field{"qaflCopyUrl", "Copy URL", "", "entryUrlLabel"}};
        for (const auto& field : fields) {
            const auto* name = field.name;
            auto* button = preview->findChild<QToolButton*>(QLatin1String(field.button));
            QVERIFY2(button, name);
            QCOMPARE(button->accessibleName(), EntryPreviewWidget::tr(name));
            QCOMPARE(button->toolTip(), button->accessibleName());
            if (cardsMode) {
                // "Copy" stays hidden until its row is hovered or focused.
                auto* row = preview->findChild<QWidget*>(QLatin1String(field.row));
                QVERIFY(row);
                // QTest keeps the pointer where earlier tests left it (the item header sits just
                // above these rows), so park it outside the preview and drop focus before checking.
                if (auto* focused = QApplication::focusWidget(); focused && preview->isAncestorOf(focused)) {
                    focused->clearFocus();
                }
                QTest::mouseMove(preview->window(), QPoint(1, 1));
                sendRowHover(row, QEvent::HoverLeave);
                QTRY_VERIFY2(!button->isVisible(), name);
                QTest::mouseMove(row, QPoint(8, 8));
                QCoreApplication::processEvents();
                if (!button->isVisible()) {
                    // The offscreen platform does not always turn a synthetic move into a hover
                    // (a loaded CI runner drops it); deliver the row's hover directly, which is what
                    // the reveal reacts to.
                    sendRowHover(row, QEvent::HoverEnter);
                }
                QTRY_VERIFY2(button->isVisible(), name);
                // It stands at the row's far end and never over the words.
                const int centre = button->mapTo(row, button->rect().center()).x();
                QCOMPARE(centre > row->width() / 2, direction == Qt::LeftToRight);
                QVERIFY(button->height() <= row->height());
            } else {
                QVERIFY2(button->isVisible(), name);
                QCOMPARE(button->size(), QSize(24, 24));
                QVERIFY(button->autoRaise());
                auto* value = preview->findChild<QWidget*>(QLatin1String(field.value));
                QVERIFY(value);
                QCOMPARE(button->mapTo(preview, QPoint()).x() > value->mapTo(preview, QPoint()).x(),
                         direction == Qt::LeftToRight);
                value->hide();
                QVERIFY(!button->isVisible());
                value->show();
                QTRY_VERIFY(button->isVisible());
            }
            if (QLatin1String(field.button) == QLatin1String("qaflCopyPassword")) {
                QVERIFY(!button->geometry().intersects(reveal->geometry()));
            }
        }
        QCoreApplication::processEvents();
    }

    // Delivers a hover enter or leave straight to a detail row, independent of where the
    // platform believes the pointer is.
    static void sendRowHover(QWidget* row, QEvent::Type type)
    {
        const QPointF inside(8, 8);
        const QPointF outside(-1, -1);
        const bool enter = type == QEvent::HoverEnter;
        QHoverEvent hover(type, enter ? inside : outside, row->mapToGlobal(enter ? inside : outside),
                          enter ? outside : inside);
        QCoreApplication::sendEvent(row, &hover);
        QCoreApplication::processEvents();
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_mainWindow;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setApplicationName("KeePassXC");
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflLayout test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflLayout.moc"
