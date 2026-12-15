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

// Small visual bugs found in the December 2026 desktop audit (docs/design/desktop-audit-2026-12.md).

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
#include "gui/entry/EntryView.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflScreenshotFont.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QFontMetricsF>
#include <QImage>
#include <QLocale>
#include <QPainter>
#include <QScopeGuard>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyleOptionButton>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

#include <algorithm>
#include <memory>

class TestQaflPolish final : public QObject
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
        m_db->metadata()->setName(QStringLiteral("Polish vault"));
        m_db->metadata()->setRecycleBinEnabled(true);
        for (const auto* title : {"Cedar Health Portal", "Cloudberry Drive", "Northstar Mail", "Beacon Admin"}) {
            auto* entry = new Entry();
            entry->setUuid(QUuid::createUuid());
            entry->setTitle(QLatin1String(title));
            entry->setUsername(QStringLiteral("alex.morgan"));
            entry->setPassword(QStringLiteral("not-a-real-password"));
            entry->setUrl(QStringLiteral("https://example.org"));
            entry->setGroup(m_db->rootGroup());
        }
        // A deleted item creates the Recycle Bin, so the sidebar shows its row.
        auto* deleted = new Entry();
        deleted->setUuid(QUuid::createUuid());
        deleted->setTitle(QStringLiteral("Old account"));
        deleted->setGroup(m_db->rootGroup());
        m_db->recycleEntry(deleted);
        QVERIFY(m_db->metadata()->recycleBin());
        m_db->markAsClean();

        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        m_vault = new DatabaseWidget(m_db, tabs);
        tabs->addDatabaseTab(m_vault);
        QCoreApplication::processEvents();
    }

    // The Recycle bin row kept no icon after a theme switch: the refresh asked for "user-trash",
    // which the Qafl icon theme doesn't have.
    void testRecycleBinIconSurvivesThemeSwitch()
    {
        auto* recycle = m_vault->findChild<QToolButton*>(QStringLiteral("qaflRecycleBin"));
        QVERIFY(recycle);
        for (const auto* mode : {"dark", "light"}) {
            Qafl::applyThemeMode(QLatin1String(mode));
            QCoreApplication::processEvents();
            QVERIFY2(recycle->isVisible(), mode);
            const QImage icon = recycle->icon().pixmap(QSize(16, 16)).toImage();
            QVERIFY2(!icon.isNull(), mode);
            int painted = 0;
            for (int y = 0; y < icon.height(); ++y) {
                for (int x = 0; x < icon.width(); ++x) {
                    painted += qAlpha(icon.pixel(x, y)) > 64 ? 1 : 0;
                }
            }
            QVERIFY2(painted > 10, qPrintable(QStringLiteral("%1: %2 painted pixels").arg(QLatin1String(mode)).arg(painted)));
        }
    }

    // "Last edited 2026-12-11 12:…": the disclosure asked for exactly the rounded text width, and
    // eliding compares fractional widths, so a label that fits was cut by a pixel.
    void testLastEditedIsNotCut()
    {
        auto* all = m_vault->findChild<QToolButton*>(QStringLiteral("qaflAllItems"));
        QVERIFY(all);
        all->click();
        QCoreApplication::processEvents();
        m_vault->entryView()->setCurrentIndex(m_vault->entryView()->model()->index(0, 0));
        QCoreApplication::processEvents();
        auto* toggle = m_vault->findChild<QToolButton*>(QStringLiteral("qaflLastEditedToggle"));
        QVERIFY(toggle && toggle->isVisible());
        QVERIFY(toggle->text().startsWith(QStringLiteral("Last edited")));
        // The label area is the button minus the chevron (26 px) and the trailing pad (8 px).
        const qreal labelWidth = toggle->width() - 34;
        const QFontMetricsF metrics(toggle->font());
        QVERIFY2(metrics.horizontalAdvance(toggle->text()) <= labelWidth,
                 qPrintable(QStringLiteral("text %1 px, room %2 px").arg(metrics.horizontalAdvance(toggle->text())).arg(labelWidth)));
        QCOMPARE(QFontMetrics(toggle->font()).elidedText(toggle->text(), Qt::ElideRight, int(labelWidth)), toggle->text());
    }

    // Home's Recently used list showed a rule under every other row. Each row after the first
    // now has one hairline on its top edge.
    void testHomeRowsAllHaveDividers()
    {
        auto* home = m_vault->findChild<QToolButton*>(QStringLiteral("qaflHome"));
        QVERIFY(home);
        home->click();
        QCoreApplication::processEvents();
        auto rows = m_vault->findChildren<QWidget*>(QStringLiteral("qaflHomeRecentRow"));
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](QWidget* row) { return !row->isVisible(); }), rows.end());
        QVERIFY2(rows.size() >= 3, qPrintable(QString::number(rows.size())));
        std::sort(rows.begin(), rows.end(), [](QWidget* a, QWidget* b) { return a->mapToGlobal(QPoint()).y() < b->mapToGlobal(QPoint()).y(); });
        const QColor rule(Qafl::current().borderSubtle);
        m_window->repaint();
        QCoreApplication::processEvents();
        // The first row sits under the card's own border, so start from the second.
        for (int i = 1; i < rows.size(); ++i) {
            auto* row = rows.at(i);
            const QPoint top = row->mapTo(m_window.get(), QPoint(row->width() / 2, 0));
            const QColor pixel = m_window->grab(QRect(top, QSize(1, 1))).toImage().pixelColor(0, 0);
            const bool isRule = qAbs(pixel.red() - rule.red()) <= 2 && qAbs(pixel.green() - rule.green()) <= 2
                                && qAbs(pixel.blue() - rule.blue()) <= 2;
            QVERIFY2(isRule,
                     qPrintable(QStringLiteral("row %1 top pixel %2, rule %3").arg(i).arg(pixel.name(), rule.name())));
        }
    }

    // Shared focus ring helper respects keyboard-only vs alwaysShowFocusRings and High Contrast width,
    // and toggle switches reserve enough space for 150% zoom + High Contrast focus rings.
    void testFocusRingAndToggleAndScrollbar()
    {
        auto restore = qScopeGuard([] {
            Qafl::Settings::setAlwaysShowFocusRings(false);
            Qafl::Settings::setThemeOverride(Qafl::Settings::ThemeOverride::None);
            Qafl::Settings::setUiZoomPercent(Qafl::Settings::DefaultUiZoomPercent);
            config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
            kpxcApp->applyTheme();
            QCoreApplication::processEvents();
        });

        QStyleOptionButton opt;
        opt.state = QStyle::State_Enabled | QStyle::State_HasFocus;
        Qafl::Settings::setAlwaysShowFocusRings(false);
        QVERIFY(!Qafl::Painter::shouldDrawFocusRing(&opt));
        opt.state |= QStyle::State_KeyboardFocusChange;
        QVERIFY(Qafl::Painter::shouldDrawFocusRing(&opt));
        opt.state &= ~QStyle::State_KeyboardFocusChange;
        Qafl::Settings::setAlwaysShowFocusRings(true);
        QVERIFY(Qafl::Painter::shouldDrawFocusRing(&opt));
        Qafl::Settings::setAlwaysShowFocusRings(false);

        QImage canvas(64, 48, QImage::Format_ARGB32);
        canvas.fill(Qt::transparent);
        {
            QPainter p(&canvas);
            Qafl::Painter::drawFocusRing(p, QRectF(8, 8, 48, 32), 6.0);
        }
        const QColor accent(Qafl::current().accent);
        int accentPixels = 0;
        for (int y = 0; y < canvas.height(); ++y) {
            for (int x = 0; x < canvas.width(); ++x) {
                if (canvas.pixelColor(x, y) == accent) {
                    ++accentPixels;
                }
            }
        }
        QVERIFY(accentPixels > 100);

        // Toggle switch sizing accommodates High Contrast 3 px focus ring + 2 px offset at 100% and 150% zoom.
        Qafl::Settings::setThemeOverride(Qafl::Settings::ThemeOverride::HighContrastLight);
        kpxcApp->applyTheme();
        QVERIFY(Qafl::isHighContrast());
        QCOMPARE(Qafl::focusRingWidth(), 3);
        QCheckBox toggle(m_window.get());
        toggle.setProperty("qaflToggleSwitch", true);
        toggle.setProperty("qaflToggleOnly", true);
        Qafl::repolish(&toggle);
        QVERIFY(toggle.sizeHint().width() >= Qafl::Metrics::ToggleWidthBase);
        QVERIFY(toggle.sizeHint().height() >= Qafl::Metrics::ToggleHeightBase);

        Qafl::Settings::setUiZoomPercent(150);
        kpxcApp->applyTheme();
        Qafl::repolish(&toggle);
        const QSize zoomedHint = toggle.sizeHint();
        QVERIFY(zoomedHint.width() >= Qafl::Metrics::s(Qafl::Metrics::ToggleWidthBase));
        QVERIFY(zoomedHint.height() >= Qafl::Metrics::s(Qafl::Metrics::ToggleHeightBase));

        // Verify the High Contrast 150%-zoom toggle paints its focus ring inside bounds without clipping.
        QImage toggleImg(zoomedHint, QImage::Format_ARGB32);
        toggleImg.fill(Qt::transparent);
        {
            QStyleOptionButton toggleOpt;
            toggleOpt.initFrom(&toggle);
            toggleOpt.rect = toggleImg.rect();
            toggleOpt.state = QStyle::State_Enabled | QStyle::State_Off | QStyle::State_HasFocus
                              | QStyle::State_KeyboardFocusChange;
            QPainter tp(&toggleImg);
            QVERIFY(Qafl::Painter::drawControl(QStyle::CE_CheckBox, &toggleOpt, &tp, &toggle));
        }
        const QColor hcAccent(Qafl::current().accent);
        int toggleRingPixels = 0;
        for (int y = 0; y < toggleImg.height(); ++y) {
            for (int x = 0; x < toggleImg.width(); ++x) {
                if (toggleImg.pixelColor(x, y) == hcAccent) {
                    ++toggleRingPixels;
                }
            }
        }
        QVERIFY(toggleRingPixels > 100);

        // Light scrollbar idle thumb uses borderStrong (calm subtle thumb, Round 2 #13).
        Qafl::Settings::setUiZoomPercent(Qafl::Settings::DefaultUiZoomPercent);
        Qafl::Settings::setThemeOverride(Qafl::Settings::ThemeOverride::None);
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        kpxcApp->applyTheme();
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::isHighContrast());
        QTest::mouseMove(m_window.get(), QPoint(m_window->width() - 10, m_window->height() - 10));
        QScrollBar bar(Qt::Vertical, m_window.get());
        bar.setRange(0, 100);
        bar.setPageStep(25);
        bar.resize(12, 120);
        bar.show();
        QCoreApplication::processEvents();
        const QImage barImg = bar.grab().toImage().convertToFormat(QImage::Format_RGB32);
        const QColor subtleThumb(Qafl::current().borderStrong);
        const QColor darkInput(Qafl::current().borderInput);
        int subtlePixels = 0;
        int darkInputPixels = 0;
        for (int y = 0; y < barImg.height(); ++y) {
            for (int x = 0; x < barImg.width(); ++x) {
                const QColor px = barImg.pixelColor(x, y);
                if (qAbs(px.red() - subtleThumb.red()) <= 2 && qAbs(px.green() - subtleThumb.green()) <= 2
                    && qAbs(px.blue() - subtleThumb.blue()) <= 2) {
                    ++subtlePixels;
                }
                if (qAbs(px.red() - darkInput.red()) <= 2 && qAbs(px.green() - darkInput.green()) <= 2
                    && qAbs(px.blue() - darkInput.blue()) <= 2) {
                    ++darkInputPixels;
                }
            }
        }
        QVERIFY2(subtlePixels > 20, qPrintable(QString::number(subtlePixels)));
        QCOMPARE(darkInputPixels, 0);
    }

    void cleanupTestCase()
    {
        if (m_db) {
            m_db->markAsClean();
        }
        m_window.release();
    }

private:
    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
    QSharedPointer<Database> m_db;
    DatabaseWidget* m_vault = nullptr;
};

int main(int argc, char** argv)
{
    QStandardPaths::setTestModeEnabled(true);
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflPolish test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflPolish.moc"
