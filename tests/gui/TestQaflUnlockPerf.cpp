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

#include "QaflPerfBudget.h"
#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/AesKdf.h"
#include "format/KeePass2Writer.h"
#include "gui/Application.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/Icons.h"
#include "gui/PasswordWidget.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGraphicsEffect>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>

namespace
{
    class PaintCounter final : public QObject
    {
    public:
        int count = 0;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (event->type() == QEvent::Paint) {
                ++count;
            }
            return QObject::eventFilter(watched, event);
        }
    };
} // namespace

class TestQaflUnlockPerf : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath(QStringLiteral("settings.ini")),
                                     m_configDir.filePath(QStringLiteral("local.ini")));
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::Security_QuickUnlock, false);
        Application::bootstrap(QStringLiteral("en_US"));
        kpxcApp->applyTheme();
        m_fixture = QDir::toNativeSeparators(QDir(KEEPASSX_TEST_DATA_DIR).filePath(QStringLiteral("NewDatabase.kdbx")));
        QVERIFY(QFile::exists(m_fixture));
    }

    void hiddenQualityBarSkipsStrengthAndStylesheetWork()
    {
        PasswordWidget widget;
        auto* edit = widget.findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* bar = widget.findChild<QProgressBar*>(QStringLiteral("qualityProgressBar"));
        QVERIFY(edit && bar);
        QVERIFY(bar->isHidden());

        const QString initialStyle = bar->styleSheet();
        // Warm up once, untimed. Each attempt reports one total for the whole
        // 25-keystroke burst, so the attempt's p95 is that total itself.
        QTest::keyClick(edit, Qt::Key_A);
        QElapsedTimer timer;
        const auto sample =
            QaflPerf::withinBudget(QStringLiteral("Unlock quality bar hidden (25 keystrokes)"), 150.0, [&] {
                timer.start();
                for (int i = 0; i < 25; ++i) {
                    QTest::keyClick(edit, Qt::Key_A + (i % 26));
                }
                return QVector<double>{timer.nsecsElapsed() / 1000000.0};
            });

        QCOMPARE(bar->value(), 0);
        QVERIFY(bar->property("strengthTier").isNull());
        QCOMPARE(bar->styleSheet(), initialStyle);
        QVERIFY2(sample.p95 <= 150.0,
                 qPrintable(QStringLiteral("25 keystrokes took %1 ms (budget 150.00 ms)").arg(sample.p95, 0, 'f', 2)));

        // When explicitly shown, strength updates after debounce and only repolishes on tier transitions.
        widget.setQualityVisible(true);
        QTRY_VERIFY(bar->value() > 0);
        QVERIFY(!bar->property("strengthTier").toString().isEmpty());
    }

    void showHideClickLatencyAndCachedLattice()
    {
        DatabaseOpenWidget open;
        open.load(m_fixture);
        open.resize(1280, 800);
        open.show();
        QVERIFY(QTest::qWaitForWindowExposed(&open));

        auto* bg = open.findChild<QWidget*>(QStringLiteral("qaflUnlockBackground"));
        auto* card = open.findChild<QWidget*>(QStringLiteral("formContainer"));
        auto* pwWidget = open.findChild<PasswordWidget*>(QStringLiteral("editPassword"));
        QVERIFY(bg && card && pwWidget);
        auto* edit = pwWidget->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* eye = edit ? edit->findChild<QToolButton*>(QStringLiteral("qaflUnlockEye")) : nullptr;
        QVERIFY(edit && eye);
        // The rounded card paints its own fill; the background skips everything inside its corners.
        QVERIFY(!card->autoFillBackground());
        QCOMPARE(card->maximumWidth(), Qafl::Metrics::s(400));

        edit->setText(QStringLiteral("CorrectHorseBatteryStaple!42"));
        // Prime initial paint and lattice cache.
        open.repaint();
        QCoreApplication::processEvents();

        PaintCounter bgPaints;
        bg->installEventFilter(&bgPaints);

        // Warm up with one untimed Show/Hide pair (ends back on password echo).
        eye->click();
        QCoreApplication::processEvents();
        open.repaint();
        eye->click();
        QCoreApplication::processEvents();
        open.repaint();

        // With ten toggles the p95 is the worst toggle, as before.
        QElapsedTimer timer;
        bool togglesOk = true;
        const auto sample = QaflPerf::withinBudget(QStringLiteral("Unlock Show/Hide toggle"), 40.0, [&] {
            togglesOk = true;
            bgPaints.count = 0;
            const auto startMode = edit->echoMode();
            const auto toggledMode = startMode == QLineEdit::Normal ? QLineEdit::Password : QLineEdit::Normal;
            QVector<double> samples;
            samples.reserve(10);
            for (int i = 0; i < 10; ++i) {
                timer.start();
                eye->click();
                QCoreApplication::processEvents();
                open.repaint();
                samples << timer.nsecsElapsed() / 1000000.0;
                togglesOk &= edit->echoMode() == (i % 2 == 0 ? toggledMode : startMode);
            }
            return samples;
        });

        QVERIFY2(togglesOk, "Show/Hide toggle did not flip the echo mode on every click");
        // The card-interior fast-path keeps Show/Hide toggles from repainting the background.
        QVERIFY2(sample.p95 <= 40.0,
                 qPrintable(QStringLiteral("Show/Hide toggle p50=%1 p95=%2 max=%3 budget=40.00 ms")
                                .arg(sample.p50, 0, 'f', 2)
                                .arg(sample.p95, 0, 'f', 2)
                                .arg(sample.max, 0, 'f', 2)));
        QVERIFY2(bgPaints.count <= 20,
                 qPrintable(QStringLiteral("Unexpected background paints: %1").arg(bgPaints.count)));
    }

    void asyncUnlockKeepsGuiEventLoopResponsive()
    {
        // Build a temporary vault whose KDF takes ~120 ms so we can verify GUI timer ticks keep firing.
        const QString vaultPath = m_configDir.filePath(QStringLiteral("async-unlock.kdbx"));
        const QString password = QStringLiteral("async-unlock-secret-99");
        {
            auto db = QSharedPointer<Database>::create();
            auto key = QSharedPointer<CompositeKey>::create();
            key->addKey(QSharedPointer<PasswordKey>::create(password));
            db->setKey(key, false, false, false);
            auto kdf = QSharedPointer<AesKdf>::create();
            QVERIFY(kdf->setRounds(kdf->benchmark(120)));
            db->setKdf(kdf);
            QFile file(vaultPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            KeePass2Writer writer;
            QVERIFY(writer.writeDatabase(&file, db.data()));
        }

        DatabaseOpenWidget open;
        open.load(vaultPath);
        open.resize(1000, 700);
        open.show();
        QVERIFY(QTest::qWaitForWindowExposed(&open));

        auto* edit = open.findChild<PasswordWidget*>(QStringLiteral("editPassword"))
                         ->findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
        auto* okBtn = open.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        QVERIFY(edit && okBtn);

        // Spinner timer stays stopped while idle.
        auto* spinnerTimer = open.findChild<QTimer*>(QStringLiteral("qaflUnlockSpinnerTimer"));
        QVERIFY(spinnerTimer);
        QVERIFY(!spinnerTimer->isActive());

        // Wrong password triggers lightweight QVariantAnimation shake with NO QGraphicsEffect,
        // keeps the typed password selected, and stops the spinner timer after failure.
        Qafl::Motion::setEnabledOverride(true);
        const auto restoreMotion = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
        auto* card = open.findChild<QWidget*>(QStringLiteral("formContainer"));
        QVERIFY(card);

        QSignalSpy doneSpy(&open, &DatabaseOpenWidget::openOperationFinished);
        bool sawShake = false;
        const auto shakeWatch = connect(&open, &DatabaseOpenWidget::openOperationFinished, this, [&] {
            sawShake =
                card->findChild<QObject*>(QStringLiteral("qaflUnlockMotion"), Qt::FindDirectChildrenOnly) != nullptr;
        });
        const auto disconnectShakeWatch = qScopeGuard([&] { disconnect(shakeWatch); });
        const QString wrongPassword = QStringLiteral("wrong-password");
        edit->setText(wrongPassword);
        okBtn->click();
        QVERIFY(open.unlockingDatabase());
        QVERIFY(spinnerTimer->isActive());
        QTRY_COMPARE_WITH_TIMEOUT(doneSpy.count(), 1, 10000);
        QVERIFY(!open.unlockingDatabase());
        QVERIFY(!spinnerTimer->isActive());
        QVERIFY(!card->graphicsEffect());
        QCOMPARE(edit->text(), wrongPassword);
        QCOMPARE(edit->selectedText(), wrongPassword);
        QVERIFY(sawShake);
        QTRY_VERIFY(!card->findChild<QObject*>(QStringLiteral("qaflUnlockMotion"), Qt::FindDirectChildrenOnly));

        // Reduced motion: no shake and no spinner timer on failure, typed password still kept.
        sawShake = false;
        Qafl::Motion::setEnabledOverride(false);
        edit->setText(wrongPassword);
        okBtn->click();
        QVERIFY(open.unlockingDatabase());
        QVERIFY(!spinnerTimer->isActive());
        QTRY_COMPARE_WITH_TIMEOUT(doneSpy.count(), 2, 10000);
        QVERIFY(!open.unlockingDatabase());
        QVERIFY(!spinnerTimer->isActive());
        QVERIFY(!sawShake);
        QVERIFY(!card->findChild<QObject*>(QStringLiteral("qaflUnlockMotion"), Qt::FindDirectChildrenOnly));
        QCOMPARE(edit->text(), wrongPassword);
        Qafl::Motion::setEnabledOverride(true);

        // Correct password unlocks asynchronously while a 10 ms GUI timer continues ticking.
        int uiTicks = 0;
        QTimer tickTimer;
        tickTimer.setInterval(10);
        connect(&tickTimer, &QTimer::timeout, this, [&uiTicks] { ++uiTicks; });
        tickTimer.start();

        QSignalSpy acceptedSpy(&open, &DatabaseOpenWidget::dialogFinished);
        edit->setText(password);
        okBtn->click();
        QVERIFY(open.unlockingDatabase());
        QVERIFY(spinnerTimer->isActive());
        QTRY_COMPARE_WITH_TIMEOUT(acceptedSpy.count(), 1, 10000);
        tickTimer.stop();
        QCOMPARE(acceptedSpy.takeFirst().at(0).toBool(), true);
        QVERIFY(!spinnerTimer->isActive());
        QVERIFY2(uiTicks >= 2, qPrintable(QStringLiteral("GUI loop stalled during unlock (ticks=%1)").arg(uiTicks)));
        open.hide();
        QVERIFY(!spinnerTimer->isActive());
    }

    void overrideColorIconsHitCacheAndPlaceholdersFastPath()
    {
        const QColor tint(0xC0, 0x20, 0x30);
        const QIcon first = icons()->icon(QStringLiteral("shield-alert"), true, tint);
        const QIcon second = icons()->icon(QStringLiteral("shield-alert"), true, tint);
        QVERIFY(!first.isNull());
        QCOMPARE(first.cacheKey(), second.cacheKey());

        Entry entry;
        const QString plain = QStringLiteral("Plain title without placeholders");
        QCOMPARE(entry.resolveMultiplePlaceholders(plain), plain);
    }

private:
    QTemporaryDir m_configDir;
    QString m_fixture;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    TestQaflUnlockPerf test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}
#include "TestQaflUnlockPerf.moc"
