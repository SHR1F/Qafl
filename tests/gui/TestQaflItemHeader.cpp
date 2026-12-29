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

// Item header and field card details from the December 2026 desktop audit
// (docs/design/desktop-audit-2026-12.md, findings 11, 14, 15 and 17).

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
#include "gui/MainWindow.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "QaflScreenshotFont.h"

#include <QApplication>
#include <QFile>
#include <QFontMetrics>
#include <QImage>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>

#include <cmath>

#include <memory>

namespace
{
    double luminance(const QColor& color)
    {
        auto channel = [](double value) {
            value /= 255.0;
            return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(color.red()) + 0.7152 * channel(color.green()) + 0.0722 * channel(color.blue());
    }

    double contrast(const QColor& a, const QColor& b)
    {
        const double la = luminance(a);
        const double lb = luminance(b);
        return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
    }
} // namespace

class TestQaflItemHeader final : public QObject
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
        Qafl::Settings::setFetchSiteLogos(false);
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
        m_db->metadata()->setName(QStringLiteral("Header vault"));
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(QStringLiteral("Cedar Health Portal"));
        entry->setUsername(QStringLiteral("alex.morgan"));
        entry->setPassword(QStringLiteral("not-a-real-password"));
        entry->setUrl(QStringLiteral("https://cedar.example"));
        entry->setGroup(m_db->rootGroup());
        m_db->markAsClean();

        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);
        m_vault = new DatabaseWidget(m_db, tabs);
        tabs->addDatabaseTab(m_vault);
        QCoreApplication::processEvents();
        auto* all = m_vault->findChild<QWidget*>(QStringLiteral("qaflAllItems"));
        QVERIFY(all);
        QMetaObject::invokeMethod(all, "click");
        QCoreApplication::processEvents();
        m_vault->entryView()->setCurrentIndex(m_vault->entryView()->model()->index(0, 0));
        QCoreApplication::processEvents();
    }

    // Field rows ran together in Dark once, so the cut between two rows is measured: 2 px at least.
    void testRowGapsAreVisible()
    {
        for (const auto& [mode, minimum] : {std::pair{"dark", 1.15}, std::pair{"light", 1.1}}) {
            Qafl::applyThemeMode(QLatin1String(mode));
            QCoreApplication::processEvents();
            m_window->repaint();
            auto* card = m_vault->findChild<QWidget*>(QStringLiteral("qaflFieldsCard"));
            QVERIFY(card && card->isVisible());
            QWidget* gap = nullptr;
            for (auto* child : card->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (child->isVisible() && dynamic_cast<Qafl::RowGap*>(child)) {
                    gap = child;
                    break;
                }
            }
            QVERIFY2(gap && gap->height() >= 2 && gap->width() > 100, mode);
            const QPoint line = gap->mapTo(m_window.get(), QPoint(gap->width() / 2, 0));
            const QImage shot = m_window->grab(QRect(line - QPoint(0, 6), QSize(1, 7))).toImage();
            const QColor cut = shot.pixelColor(0, shot.height() - 1);
            const QColor row = shot.pixelColor(0, 0);
            QVERIFY2(contrast(cut, row) >= minimum,
                     qPrintable(QStringLiteral("%1: gap %2 beside row %3 is %4:1")
                                    .arg(QLatin1String(mode), cut.name(), row.name())
                                    .arg(contrast(cut, row), 0, 'f', 2)));
        }
    }

    // The primary Fill button used the 12px body font next to 13.5px Open site and Edit.
    void testFillMatchesTheButtonsBesideIt()
    {
        auto* fill = m_vault->findChild<QPushButton*>(QStringLiteral("qaflFillButton"));
        auto* openSite = m_vault->findChild<QPushButton*>(QStringLiteral("qaflOpenSiteButton"));
        QVERIFY(fill && openSite);
        QCOMPARE(fill->font().pixelSize(), openSite->font().pixelSize());
        QCOMPARE(fill->font().pointSizeF(), openSite->font().pointSizeF());
        QVERIFY(fill->font().weight() >= openSite->font().weight());
        QCOMPARE(fill->font().family(), openSite->font().family());
    }

    // "alex.morgan  · cedar.example": the username label keeps 3px of slack after its text,
    // so the space before the dot was wider than after it.
    void testSubtitleDotIsCentered()
    {
        for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
            m_window->setLayoutDirection(direction);
            QCoreApplication::processEvents();
            auto* user = m_vault->findChild<QLabel*>(QStringLiteral("qaflSubtitleUsername"));
            auto* dot = m_vault->findChild<QLabel*>(QStringLiteral("qaflSubtitleSeparator"));
            auto* domain = m_vault->findChild<QLabel*>(QStringLiteral("qaflSubtitleDomain"));
            QVERIFY(user && dot && domain);
            QTRY_VERIFY(user->isVisible() && dot->isVisible() && domain->isVisible());
            const int userText = QFontMetrics(user->font()).horizontalAdvance(QStringLiteral("alex.morgan"));
            const int dotText = QFontMetrics(dot->font()).horizontalAdvance(dot->text());
            int before = 0;
            int after = 0;
            if (direction == Qt::LeftToRight) {
                before = dot->x() - (user->x() + userText);
                after = domain->x() - (dot->x() + dotText);
            } else {
                // Right to left: the username's text hugs its right edge, the dot's text its right edge too.
                before = (user->x() + user->width() - userText) - (dot->x() + dot->width());
                after = (dot->x() + dot->width() - dotText) - (domain->x() + domain->width());
            }
            QVERIFY2(qAbs(before - after) <= 1,
                     qPrintable(QStringLiteral("%1: %2px before the dot, %3px after")
                                    .arg(direction == Qt::LeftToRight ? "LTR" : "RTL")
                                    .arg(before)
                                    .arg(after)));
        }
        m_window->setLayoutDirection(Qt::LeftToRight);
    }

    // A spin box suffix like " recent files" starts with a space; the Arabic text lost it and
    // read "5أحدث ملفات". Every Arabic translation keeps the leading and trailing spaces of its source.
    void testArabicKeepsSourceSpaces()
    {
        QFile file(QStringLiteral(QAFL_SOURCE_DIR "/share/translations/keepassxc_ar.ts"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QXmlStreamReader xml(&file);
        QString source;
        QStringList broken;
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement()) {
                continue;
            }
            if (xml.name() == QLatin1String("source")) {
                source = xml.readElementText();
            } else if (xml.name() == QLatin1String("translation")) {
                const auto type = xml.attributes().value(QLatin1String("type"));
                const QString translation = xml.readElementText(QXmlStreamReader::IncludeChildElements);
                if (translation.isEmpty() || !type.isEmpty()) {
                    continue;
                }
                const bool lead = source.startsWith(QLatin1Char(' ')) && !translation.startsWith(QLatin1Char(' '));
                const bool trail = source.endsWith(QLatin1Char(' ')) && !translation.endsWith(QLatin1Char(' '));
                if (lead || trail) {
                    broken.append(QStringLiteral("\"%1\"").arg(source));
                }
            }
        }
        QVERIFY(!xml.hasError());
        QVERIFY2(broken.isEmpty(), qPrintable(broken.join(QStringLiteral(", "))));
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
    TestQaflItemHeader test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflItemHeader.moc"
