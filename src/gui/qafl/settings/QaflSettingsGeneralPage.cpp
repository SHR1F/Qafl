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
#include "gui/qafl/settings/QaflSettings.h"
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

    namespace detail
    {
            void SettingsController::buildGeneralPage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsGeneralScroll", "qaflSettingsGeneralPage");
                m_generalScroll = page.scroll;
                makePageTitle(page, Text::tr("General"));

                auto startup = addSection(page, Text::tr("Startup"), "qaflSectionStartup");
                if (auto* openToCombo = findWidget<QComboBox>(generalContents, "qaflOpenTo")) {
                    connect(openToCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [openToCombo](int idx) {
                        if (idx >= 0) {
                            Settings::setOpenTo(static_cast<Settings::OpenTo>(openToCombo->itemData(idx).toInt()));
                        }
                    });
                    auto* openToLabel = findWidget<QLabel>(generalContents, "qaflOpenToLabel");
                    if (openToLabel) {
                        openToLabel->setText(Text::tr("Open to"));
                    }
                    addLabeledOption(page,
                                     startup,
                                     openToLabel,
                                     openToCombo,
                                     Text::tr("The first screen you see after unlocking a vault."));
                }
                if (auto* launch = findWidget<QCheckBox>(generalContents, "launchAtStartup", generalWidget)) {
                    launch->setText(Text::tr("Start when you sign in"));
                    addCheckOption(page, startup, launch, Text::tr("Open Qafl when you sign in to this computer."));
                }
                if (auto* minimizeOnStartup =
                        findWidget<QCheckBox>(generalContents, "systrayMinimizeOnStartup", generalWidget)) {
                    minimizeOnStartup->setText(Text::tr("Start minimized"));
                    addCheckOption(page,
                                   startup,
                                   minimizeOnStartup,
                                   Text::tr("Start in the background instead of opening the window."));
                }
                finalizeSection(startup);

                auto tray = addSection(page, Text::tr("Window and tray"), "qaflSectionTray");
                if (auto* systrayShow = findWidget<QCheckBox>(generalContents, "systrayShowCheckBox", generalWidget)) {
                    systrayShow->setText(Text::tr("Show in system tray"));
                    addCheckOption(page,
                                   tray,
                                   systrayShow,
                                   Text::tr("Keep a Qafl icon by the clock for quick locking and opening."));
                }
                if (auto* minimizeOnClose =
                        findWidget<QCheckBox>(generalContents, "minimizeOnCloseCheckBox", generalWidget)) {
                    minimizeOnClose->setText(Text::tr("Keep running when closed"));
                    addCheckOption(page,
                                   tray,
                                   minimizeOnClose,
                                   Text::tr("Browser autofill and cloud sync keep working. Quit from the tray."),
                                   true);
                }
                if (auto* minimizeToTray =
                        findWidget<QCheckBox>(generalContents, "systrayMinimizeToTrayCheckBox", generalWidget)) {
                    minimizeToTray->setText(Text::tr("Hide to tray when minimized"));
                    addCheckOption(page,
                                   tray,
                                   minimizeToTray,
                                   Text::tr("Minimizing hides the window to the tray instead of the taskbar."),
                                   true);
                }
                finalizeSection(tray);

                auto quick = addSection(page, Text::tr("Quick Access"), "qaflSectionQuickAccess");

                // Quick Access: enable switch, shortcut recorder and inline registration error.
                {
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
                    const auto quickPanel = []() -> Qafl::QaflQuickAccess* {
                        return getMainWindow()
                            ? getMainWindow()->findChild<Qafl::QaflQuickAccess*>(QStringLiteral("qaflQuickAccess"))
                            : nullptr;
                    };

                    auto* trailing = new QWidget(quick.card ? static_cast<QWidget*>(quick.card) : quick.widget);
                    auto* trailingLayout = new QHBoxLayout(trailing);
                    trailingLayout->setContentsMargins(0, 0, 0, 0);
                    trailingLayout->setSpacing(Metrics::s(10));

                    auto* enabledCheck = new QCheckBox(trailing);
                    enabledCheck->setObjectName(QStringLiteral("qaflQuickAccessEnabled"));
                    enabledCheck->setAccessibleName(Text::tr("Quick Access"));
                    enabledCheck->setAccessibleDescription(Text::tr("Search and fill from any app."));
                    enabledCheck->setCursor(Qt::PointingHandCursor);
                    enabledCheck->setProperty("qaflToggleSwitch", true);
                    enabledCheck->setProperty("qaflToggleOnly", true);
                    enabledCheck->setFixedSize(Metrics::s(44), Metrics::s(28));
                    enabledCheck->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
                    const bool quickEnabled = config()->get(Config::QuickAccess_Enabled).toBool();
                    enabledCheck->setChecked(quickEnabled);
                    enabledCheck->setProperty("qaflToggleProgress", quickEnabled ? 1.0 : 0.0);
                    trailingLayout->addWidget(enabledCheck, 0, Qt::AlignVCenter);

                    auto* shortcutWidget = new ShortcutWidget(trailing);
                    shortcutWidget->setObjectName(QStringLiteral("qaflQuickAccessShortcut"));
                    shortcutWidget->setAccessibleName(Text::tr("Quick Access shortcut"));
                    shortcutWidget->setAccessibleDescription(Text::tr("Search and fill from any app."));
                    shortcutWidget->setLayoutDirection(Qt::LeftToRight);
                    shortcutWidget->setMinimumWidth(Metrics::s(170));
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
                                   quick,
                                   Text::tr("Search from anywhere"),
                                   Text::tr("Press the shortcut in any app to search your vault and fill or copy."),
                                   trailing);
                    page.tabOrder.append(enabledCheck);
                    page.tabOrder.append(shortcutWidget);

                    auto* errorLabel = new QLabel(quick.card ? static_cast<QWidget*>(quick.card) : quick.widget);
                    errorLabel->setObjectName(QStringLiteral("qaflQuickAccessError"));
                    errorLabel->setWordWrap(true);
                    const auto paintError = [errorLabel] {
                        errorLabel->setStyleSheet(
                            QStringLiteral("QLabel { color: %1; }").arg(QColor(current().danger).name()));
                    };
                    paintError();
                    installThemeRefresh(errorLabel, paintError);
                    errorLabel->hide();
                    addOptionRow(quick, errorLabel, true, true);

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
                        enabledCheck->setProperty("qaflToggleProgress", checked ? 1.0 : 0.0);
                        Qafl::repolish(enabledCheck);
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
                                enabledCheck->setProperty("qaflToggleProgress", 0.0);
                                Qafl::repolish(enabledCheck);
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
                                if (!ok) {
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
                finalizeSection(quick);

                auto saving = addSection(page, Text::tr("Saving"), "qaflSectionVaults");
                if (auto* autoSave =
                        findWidget<QCheckBox>(generalContents, "autoSaveAfterEveryChangeCheckBox", generalWidget)) {
                    autoSave->setText(Text::tr("Save changes automatically"));
                    addCheckOption(page, saving, autoSave, Text::tr("Write every change to the vault file right away."));
                }
                if (auto* saveOnExit = findWidget<QCheckBox>(generalContents, "autoSaveOnExitCheckBox", generalWidget)) {
                    saveOnExit->setText(Text::tr("Save before locking"));
                    addCheckOption(
                        page, saving, saveOnExit, Text::tr("Save unsaved changes before a vault locks or closes."), true);
                }
                if (auto* autoReload =
                        findWidget<QCheckBox>(generalContents, "autoReloadOnChangeCheckBox", generalWidget)) {
                    autoReload->setText(Text::tr("Reload when the file changes on disk"));
                    addCheckOption(page,
                                   saving,
                                   autoReload,
                                   Text::tr("Reload your vault automatically when it changes on disk from another device."));
                }
                finalizeSection(saving);

                auto recent = addSection(page, Text::tr("Recent vaults"), "qaflSectionRecentVaults");
                if (auto* remember =
                        findWidget<QCheckBox>(generalContents, "rememberLastDatabasesCheckBox", generalWidget)) {
                    remember->setText(Text::tr("Remember recent vaults"));
                    auto* count = findWidget<QSpinBox>(generalContents, "rememberLastDatabasesSpinbox", generalWidget);
                    if (count) {
                        count->setAccessibleName(Text::tr("Number of recent vaults"));
                    }
                    addCheckSpinOption(page,
                                       recent,
                                       remember,
                                       count,
                                       Text::tr("List this many recently opened vaults on the start screen."));
                }
                if (auto* reopen =
                        findWidget<QCheckBox>(generalContents, "openPreviousDatabasesOnStartupCheckBox", generalWidget)) {
                    reopen->setText(Text::tr("Reopen them at startup"));
                    addCheckOption(
                        page, recent, reopen, Text::tr("Open the vaults you had open last time when Qafl starts."), true);
                }
                if (auto* rememberKeyFiles =
                        findWidget<QCheckBox>(generalContents, "rememberLastKeyFilesCheckBox", generalWidget)) {
                    rememberKeyFiles->setText(Text::tr("Remember key files and hardware keys"));
                    addCheckOption(page,
                                   recent,
                                   rememberKeyFiles,
                                   Text::tr("Pre-fill the last key file or hardware key used to unlock each vault."),
                                   true);
                }
                finalizeSection(recent);

                buildItemsSection(page, generalWidget, generalContents);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("General"), "preferences-other", page.scroll);
            }

    } // namespace detail
} // namespace Qafl::SettingsPages
