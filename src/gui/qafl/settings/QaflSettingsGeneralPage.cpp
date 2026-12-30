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

#include "gui/qafl/settings/QaflSettingsPages.h"

#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSentence.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/qafl/quick/QaflQuickAccess.h"
#include "gui/osutils/OSUtils.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/widgets/ShortcutWidget.h"

#include "autotype/AutoType.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Tools.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "quickunlock/QuickUnlockInterface.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"
#endif

#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#ifdef KPXC_FEATURE_NETWORK
#include <QNetworkAccessManager>
#endif
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringList>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QVector>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <utility>

#include "gui/qafl/settings/QaflSettingsPages_p.h"

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };
    } // namespace
} // namespace Qafl::SettingsPages

namespace Qafl::SettingsPages::detail
{
    void SettingsController::buildGeneralPage(QWidget* generalWidget, QWidget* generalContents)
    {
        auto page = createScrollPage(m_stack, "qaflSettingsGeneralScroll", "qaflSettingsGeneralPage");
        m_generalScroll = page.scroll;
        makePageTitle(page, Text::tr("General"));
        const auto check = [=](const char* name) { return findWidget<QCheckBox>(generalContents, name, generalWidget); };

        auto* sentence = addSentence(page, "qaflSectionStartup");
        auto* starts = sentence->addPick(QStringLiteral("qaflStartsPick"),
                                         Text::tr("Start with Windows"),
                                         Text::tr("Whether Qafl opens by itself when you sign in to this computer."));
        auto* opensOn = sentence->addPick(QStringLiteral("qaflOpensOnPick"),
                                          Text::tr("First page"),
                                          Text::tr("The first page you see after unlocking a vault."));
        if (auto* launch = check("launchAtStartup")) {
            Picks::follow(starts, launch, Text::tr("with Windows"), Text::tr("when you open it"));
        }
        if (auto* openTo = findWidget<QComboBox>(generalContents, "qaflOpenTo")) {
            openTo->setItemText(0, Text::tr("Today"));
            connect(openTo, &QComboBox::currentIndexChanged, this, [openTo](int index) {
                if (index >= 0) {
                    Settings::setOpenTo(static_cast<Settings::OpenTo>(openTo->itemData(index).toInt()));
                }
            });
            Picks::follow(opensOn, openTo);
        }
        sentence->setText(Text::tr("Qafl starts %1 and opens on %2."));
        page.tabOrder.append(starts);
        page.tabOrder.append(opensOn);

        auto window = addSection(page, Text::tr("Window"), "qaflSectionTray");
        addSwitch(page,
                  window,
                  check("minimizeOnCloseCheckBox"),
                  Text::tr("Keep running when closed"),
                  Text::tr("Browser filling and sync keep working. Quit from the icon by the clock."));
        addSwitch(page,
                  window,
                  check("systrayShowCheckBox"),
                  Text::tr("Show by the clock"),
                  Text::tr("A small icon that shows whether the vault is open."));
        addSwitch(page,
                  window,
                  check("systrayMinimizeToTrayCheckBox"),
                  Text::tr("Hide there when minimized"),
                  Text::tr("The window leaves the taskbar too."),
                  true);
        addSwitch(page,
                  window,
                  check("systrayMinimizeOnStartup"),
                  Text::tr("Start hidden"),
                  Text::tr("Qafl starts without opening its window."));
        addQuickAccessRow(page, window);
        finalizeSection(window);

        buildItemsSection(page, generalWidget, generalContents);

        auto recent = addSection(page, Text::tr("Recent vaults"), "qaflSectionRecentVaults");
        if (auto* remember = check("rememberLastDatabasesCheckBox")) {
            auto* count = findWidget<QSpinBox>(generalContents, "rememberLastDatabasesSpinbox", generalWidget);
            Picks::follow(addChoice(page,
                                    recent,
                                    "qaflRecentVaultsPick",
                                    Text::tr("Remember the last vaults"),
                                    Text::tr("They wait on the first screen, ready to open.")),
                          remember,
                          count,
                          {{1, 3, 5, 10},
                           [](int number) { return Text::tr("%n vault(s)", nullptr, number); },
                           Text::tr("None"),
                           {},
                           Text::tr("Another number…"),
                           {{Text::tr("vaults"), 1}}});
        }
        addSwitch(page,
                  recent,
                  check("openPreviousDatabasesOnStartupCheckBox"),
                  Text::tr("Reopen them at start"),
                  Text::tr("The vaults that were open last time, locked until you open them."),
                  true);
        addSwitch(page,
                  recent,
                  check("rememberLastKeyFilesCheckBox"),
                  Text::tr("Remember key files and hardware keys"),
                  Text::tr("Only where the file is or which key it was, never what is in it."));
        finalizeSection(recent);

        recordTabOrder(page.tabOrder);
        registerPage(GeneralPage, Text::tr("General"), "preferences-other", page.scroll);
    }

    // The switch, the shortcut and what is wrong with it when Windows refuses it.
    void SettingsController::addQuickAccessRow(CalmPage& page, Section& section)
    {
        // The setting keeps the keys as text. The field and Windows want the key and its modifiers apart.
        const auto splitSequence = [](const QKeySequence& sequence,
                                      Qt::Key& key,
                                      Qt::KeyboardModifiers& modifiers) {
            if (sequence.isEmpty()) {
                key = Qt::Key_unknown;
                modifiers = Qt::NoModifier;
                return;
            }
            const int code = sequence[0];
            modifiers = static_cast<Qt::KeyboardModifiers>(code & Qt::KeyboardModifierMask);
            key = static_cast<Qt::Key>(code & ~static_cast<int>(Qt::KeyboardModifierMask));
        };
        // Quick Access registers its own shortcut. Without a main window, as in a test, Windows is asked directly.
        const auto quickPanel = []() -> Qafl::QaflQuickAccess* {
            return getMainWindow()
                ? getMainWindow()->findChild<Qafl::QaflQuickAccess*>(QStringLiteral("qaflQuickAccess"))
                : nullptr;
        };

        // The switch and the keys share the end of one row.
        auto* trailing = new QWidget(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        auto* trailingLayout = new QHBoxLayout(trailing);
        trailingLayout->setContentsMargins(0, 0, 0, 0);
        trailingLayout->setSpacing(Metrics::s(10));

        auto* enabledCheck = new QCheckBox(trailing);
        enabledCheck->setObjectName(QStringLiteral("qaflQuickAccessEnabled"));
        enabledCheck->setAccessibleName(Text::tr("Quick Access"));
        enabledCheck->setAccessibleDescription(Text::tr("Search and fill from any app."));
        enabledCheck->setCursor(Qt::PointingHandCursor);
        enabledCheck->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        const bool quickEnabled = config()->get(Config::QuickAccess_Enabled).toBool();
        enabledCheck->setChecked(quickEnabled);
        makeToggleSwitch(enabledCheck);
        trailingLayout->addWidget(enabledCheck, 0, Qt::AlignVCenter);

        auto* shortcutWidget = new ShortcutWidget(trailing);
        shortcutWidget->setObjectName(QStringLiteral("qaflQuickAccessShortcut"));
        shortcutWidget->setAccessibleName(Text::tr("Quick Access shortcut"));
        shortcutWidget->setAccessibleDescription(Text::tr("Search and fill from any app."));
        shortcutWidget->setLayoutDirection(Qt::LeftToRight);
        shortcutWidget->setMinimumWidth(Metrics::s(170));
        shortcutWidget->setPlaceholderText(Text::tr("Press the keys"));
        {
            Qt::Key key = Qt::Key_unknown;
            Qt::KeyboardModifiers modifiers = Qt::NoModifier;
            splitSequence(QKeySequence(config()->get(Config::QuickAccess_Shortcut).toString()),
                          key,
                          modifiers);
            if (key != Qt::Key_unknown) {
                shortcutWidget->setShortcut(key, modifiers);
            }
        }
        trailingLayout->addWidget(shortcutWidget, 0, Qt::AlignVCenter);

        addSettingsRow(page,
                       section,
                       Text::tr("Search from any app"),
                       Text::tr("Opens Quick Access, wherever you are."),
                       trailing);
        page.tabOrder.append(enabledCheck);
        page.tabOrder.append(shortcutWidget);

        // What went wrong stands under the row, and only while it is wrong.
        auto* errorLabel = new QLabel(section.card ? static_cast<QWidget*>(section.card) : section.widget);
        errorLabel->setObjectName(QStringLiteral("qaflQuickAccessError"));
        errorLabel->setWordWrap(true);
        const auto paintError = [errorLabel] {
            errorLabel->setStyleSheet(
                QStringLiteral("QLabel { color: %1; }").arg(QColor(current().danger).name()));
        };
        paintError();
        installThemeRefresh(errorLabel, paintError);
        errorLabel->hide();
        addOptionRow(section, errorLabel, true, true);

        const auto showError = [errorLabel](const QString& message) {
            errorLabel->setText(message);
            errorLabel->show();
        };
        const auto clearError = [errorLabel] {
            errorLabel->clear();
            errorLabel->hide();
        };

        connect(enabledCheck,
                &QCheckBox::toggled,
                this,
                [enabledCheck, showError, clearError, quickPanel](bool checked) {
            config()->set(Config::QuickAccess_Enabled, checked);
            if (!checked) {
                clearError();
                return;
            }
            if (auto* panel = quickPanel()) {
                QString error;
                if (!panel->refreshRegistration(&error)) {
                    showError(error.isEmpty() ? Text::tr("Could not register the shortcut") : error);
                    const QSignalBlocker blocker(enabledCheck);
                    enabledCheck->setChecked(false);
                    config()->set(Config::QuickAccess_Enabled, false);
                    return;
                }
            }
            clearError();
        });

        connect(shortcutWidget,
                &ShortcutWidget::shortcutChanged,
                this,
                [shortcutWidget, showError, clearError, splitSequence, quickPanel](Qt::Key key,
                                                                                      Qt::KeyboardModifiers modifiers) {
                    const auto sequence = QKeySequence(key | modifiers);
                    QString error;
                    bool ok = false;
                    if (auto* panel = quickPanel()) {
                        ok = panel->applyShortcut(sequence, &error);
                    } else {
                        ok = osUtils->registerGlobalShortcut(
                            QStringLiteral("quickaccess"), key, modifiers, &error);
                    }
                    if (!ok) { // taken by another program: say so, and show the keys that still work
                        showError(error.isEmpty() ? Text::tr("Could not register the shortcut") : error);
                        Qt::Key prevKey = Qt::Key_unknown;
                        Qt::KeyboardModifiers prevModifiers = Qt::NoModifier;
                        splitSequence(
                            QKeySequence(config()->get(Config::QuickAccess_Shortcut).toString()),
                            prevKey,
                            prevModifiers);
                        if (prevKey != Qt::Key_unknown) {
                            const QSignalBlocker blocker(shortcutWidget);
                            shortcutWidget->setShortcut(prevKey, prevModifiers);
                        }
                        return;
                    }
                    clearError();
                    config()->set(Config::QuickAccess_Shortcut, sequence.toString());
                });
    }
} // namespace Qafl::SettingsPages::detail
