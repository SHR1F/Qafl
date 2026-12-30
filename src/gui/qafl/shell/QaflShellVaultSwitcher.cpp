/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */


#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/shell/QaflShell_p.h"
#include "config-keepassx.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/settings/QaflBrowserHub.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/entry/QaflQrScanner.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/qafl/shell/QaflShortcuts.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagView.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPixmapCache>
#include <QPushButton>
#include <QPointer>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <numeric>

namespace Qafl::Shell
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Shell)
        };
    }
} // namespace Qafl::Shell

namespace Qafl::Shell
{
    namespace detail
    {
#ifdef KPXC_FEATURE_NETWORK
        namespace
        {
            // The mark speaks when something starts or ends, never on a routine check.
            void speakSyncState(Island* island, Qafl::Cloud::SyncState state)
            {
                using Qafl::Cloud::SyncState;
                if (!island) {
                    return;
                }
                const auto last = static_cast<SyncState>(island->property("qaflSyncState").toInt());
                if (last == state) {
                    return;
                }
                island->setProperty("qaflSyncState", static_cast<int>(state));
                Island::Message message;
                switch (state) {
                case SyncState::Downloading:
                case SyncState::Merging:
                case SyncState::Uploading:
                    message.kind = Island::Kind::Syncing;
                    message.text = Text::tr("Syncing…");
                    message.stayMs = 0;
                    if (state == SyncState::Merging) {
                        island->setProperty("qaflMerged", true);
                    }
                    break;
                case SyncState::OfflineQueued:
                    message.kind = Island::Kind::Offline;
                    message.text = Text::tr("Offline copy");
                    message.stayMs = 4000;
                    break;
                case SyncState::Synced:
                    if (island->property("qaflMerged").toBool()) {
                        island->setProperty("qaflMerged", false);
                        message.kind = Island::Kind::Merged;
                        message.text = Text::tr("Merged, nothing lost");
                        message.stayMs = 3500;
                    }
                    break;
                case SyncState::Checking: return;
                default: break;
                }
                if (message.kind != Island::Kind::Syncing) {
                    island->quiet(Island::Kind::Syncing);
                }
                island->say(message);
            }
        } // namespace
#endif

        void installVaultSwitcher(MainWindow* window, DatabaseTabWidget* tabs, VaultSwitcherButton* button)
        {
            auto* menu = new QMenu(button);
            menu->setObjectName(QStringLiteral("qaflVaultMenu"));
            button->setMenu(menu);

            auto saveStates = QSharedPointer<QHash<const DatabaseWidget*, DatabaseWidget::SaveState>>::create();
            const auto refreshLabel = [tabs, button, saveStates] {
                const auto* current = tabs->currentDatabaseWidget();
                auto name = vaultName(current);
                if (name.isEmpty()) {
                    name = current ? Text::tr("Untitled vault") : Text::tr("Vaults");
                }
                if (current && current->isLocked()) {
                    // The door itself carries the vault's name, large; up here is the way to the others.
                    name = Text::tr("Vaults");
                }
                QString subtitle;
                auto status = VaultSwitcherButton::StatusKind::None;
                if (current && !current->isLocked()) {
                    const auto db = current->database();
                    const QString cloudSub = current->property("qaflCloudSyncSubtitle").toString();
                    if (!cloudSub.isEmpty()) {
                        const int kind = current->property("qaflCloudSyncKind").toInt();
                        status = static_cast<VaultSwitcherButton::StatusKind>(
                            std::clamp(kind, 0, static_cast<int>(VaultSwitcherButton::StatusKind::Failed)));
                        subtitle = cloudSub;
                    } else {
                        const auto state = saveStates->value(current,
                                                             current->isSaving() ? DatabaseWidget::SaveState::Saving
                                                                                 : DatabaseWidget::SaveState::Saved);
                        if (state == DatabaseWidget::SaveState::Failed || state == DatabaseWidget::SaveState::Conflict) {
                            status = VaultSwitcherButton::StatusKind::Failed;
                            subtitle = Text::tr("Not saved");
                        } else if (state == DatabaseWidget::SaveState::Saving || current->isSaving()) {
                            status = VaultSwitcherButton::StatusKind::Saving;
                            subtitle = Text::tr("Saving…");
                        } else if (db && db->isModified()) {
                            status = VaultSwitcherButton::StatusKind::Unsaved;
                            subtitle = Text::tr("Unsaved changes");
                        }
                    }
                }
                button->setVaultLabel(name, subtitle, status);
                button->setAccessibleName(current ? Text::tr("Switch vault (%1)").arg(name) : name);
                const QString switchTip = current ? Text::tr("Switch vault (%1, Ctrl+1–9)").arg(name)
                                                  : Text::tr("Open or create a vault");
                // The status line may be shortened to fit; the tooltip always carries all of it.
                button->setToolTip(subtitle.isEmpty() ? switchTip : switchTip + QLatin1Char('\n') + subtitle);
            };
            const auto watchVault = [tabs, button, saveStates, refreshLabel](DatabaseWidget* vault) {
                if (!vault || saveStates->contains(vault)) {
                    return;
                }
                (*saveStates)[vault] =
                    vault->isSaving() ? DatabaseWidget::SaveState::Saving : DatabaseWidget::SaveState::Saved;
                QObject::connect(
                    vault,
                    &DatabaseWidget::saveStateChanged,
                    button,
                    [vault, tabs, button, saveStates, refreshLabel](DatabaseWidget::SaveState state) {
                        const bool finished = saveStates->value(vault) == DatabaseWidget::SaveState::Saving
                                              && state == DatabaseWidget::SaveState::Saved;
                        (*saveStates)[vault] = state;
                        refreshLabel();
                        if (finished && button->island() && !vault->isLocked()
                            && tabs->currentDatabaseWidget() == vault) {
                            Island::Message message;
                            message.kind = Island::Kind::Saved;
                            message.text = Text::tr("Saved");
                            message.stayMs = 1800;
                            button->island()->say(message);
                        }
                    });
                QObject::connect(vault, &DatabaseWidget::databaseModified, button, refreshLabel);
                QObject::connect(vault, &DatabaseWidget::databaseSaved, button, refreshLabel);
                QObject::connect(vault, &QObject::destroyed, button, [vault, saveStates] {
                    saveStates->remove(vault);
                });
            };
            QObject::connect(tabs, &DatabaseTabWidget::tabNameChanged, button, refreshLabel);
            QObject::connect(tabs,
                             &DatabaseTabWidget::activeDatabaseChanged,
                             button,
                             [watchVault, refreshLabel](DatabaseWidget* vault) {
                                 watchVault(vault);
                                 refreshLabel();
                             });
            QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, button, refreshLabel);
            QObject::connect(tabs,
                             &DatabaseTabWidget::databaseUnlocked,
                             button,
                             [watchVault, refreshLabel](DatabaseWidget* vault) {
                                 watchVault(vault);
                                 refreshLabel();
                             });
            watchVault(tabs->currentDatabaseWidget());
            refreshLabel();

#ifdef KPXC_FEATURE_NETWORK
            const QPointer<DatabaseTabWidget> safeTabs(tabs);
            const QPointer<VaultSwitcherButton> safeButton(button);
            const auto applyCloudStateForPath = [safeTabs, safeButton, refreshLabel](const QString& vaultPath) {
                if (QCoreApplication::closingDown() || !safeTabs || !safeButton) {
                    return;
                }
                const QString normTarget = QDir::fromNativeSeparators(QFileInfo(vaultPath).absoluteFilePath());
                auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
                bool updatedCurrent = false;
                for (int i = 0; i < safeTabs->count(); ++i) {
                    auto* vault = safeTabs->databaseWidgetFromIndex(i);
                    if (!vault || !vault->database() || vault->database()->filePath().isEmpty()) {
                        continue;
                    }
                    const QString normVault =
                        QDir::fromNativeSeparators(QFileInfo(vault->database()->filePath()).absoluteFilePath());
                    if (normVault.compare(normTarget, Qt::CaseInsensitive) != 0) {
                        continue;
                    }
                    if (auto* engine = mgr->engineForVault(vault->database()->filePath())) {
                        int kind = static_cast<int>(VaultSwitcherButton::StatusKind::None);
                        switch (engine->state()) {
                        case Qafl::Cloud::SyncState::Synced:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Saved);
                            break;
                        case Qafl::Cloud::SyncState::Checking:
                        case Qafl::Cloud::SyncState::Uploading:
                        case Qafl::Cloud::SyncState::Downloading:
                        case Qafl::Cloud::SyncState::Merging:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Saving);
                            break;
                        case Qafl::Cloud::SyncState::OfflineQueued:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Unsaved);
                            break;
                        case Qafl::Cloud::SyncState::ConflictNeedsUser:
                        case Qafl::Cloud::SyncState::AuthExpired:
                        case Qafl::Cloud::SyncState::Error:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::Failed);
                            break;
                        case Qafl::Cloud::SyncState::Disconnected:
                            kind = static_cast<int>(VaultSwitcherButton::StatusKind::None);
                            break;
                        }
                        const QString sub = engine->state() == Qafl::Cloud::SyncState::Disconnected
                                                ? QString()
                                                : engine->statusSubtitle();
                        vault->setProperty("qaflCloudSyncSubtitle", sub);
                        vault->setProperty("qaflCloudSyncKind", kind);
                    } else {
                        vault->setProperty("qaflCloudSyncSubtitle", QString());
                        vault->setProperty("qaflCloudSyncKind",
                                           static_cast<int>(VaultSwitcherButton::StatusKind::None));
                    }
                    if (safeTabs->currentDatabaseWidget() == vault) {
                        updatedCurrent = true;
                        if (auto* engine = mgr->engineForVault(vault->database()->filePath())) {
                            speakSyncState(safeButton->island(), engine->state());
                        }
                    }
                }
                if (updatedCurrent) {
                    refreshLabel();
                }
            };
            QObject::connect(Qafl::Cloud::CloudSyncManager::instance(),
                             &Qafl::Cloud::CloudSyncManager::vaultSyncStateChanged,
                             button,
                             [applyCloudStateForPath](const QString& vaultPath, Qafl::Cloud::SyncState, const QString&) {
                                 applyCloudStateForPath(vaultPath);
                             },
                             Qt::QueuedConnection);
            QObject::connect(Qafl::Cloud::CloudSyncManager::instance(),
                             &Qafl::Cloud::CloudSyncManager::profileChanged,
                             button,
                             [applyCloudStateForPath](const QString& vaultPath) {
                                 applyCloudStateForPath(vaultPath);
                             },
                             Qt::QueuedConnection);
#endif

            QObject::connect(menu, &QMenu::aboutToShow, menu, [window, tabs, menu] {
                menu->clear();
                // The group owns no persistent state. Its rows are rebuilt in tab order at each opening.
                auto* group = new QActionGroup(menu);
                QObject::connect(menu, &QMenu::aboutToHide, group, &QObject::deleteLater);
                for (int index = 0; index < tabs->count(); ++index) {
                    const QPointer<QWidget> page = tabs->widget(index);
                    auto name = vaultName(tabs->databaseWidgetFromIndex(index));
                    auto* item = menu->addAction(tabs->tabIcon(index),
                                                 Tools::escapeAccelerators(name.isEmpty() ? Text::tr("Untitled vault") : name));
                    item->setCheckable(true);
                    item->setChecked(index == tabs->currentIndex());
                    group->addAction(item);
                    QObject::connect(item, &QAction::triggered, tabs, [window, tabs, page] {
                        if (page) {
                            showDatabasesPage(window);
                            tabs->setCurrentWidget(page);
                        }
                    });
                }
#ifdef KPXC_FEATURE_NETWORK
                if (auto* current = tabs->currentDatabaseWidget();
                    current && !current->isLocked() && current->database() && !current->database()->filePath().isEmpty()) {
                    if (auto* engine = Qafl::Cloud::CloudSyncManager::instance()->engineForVault(
                            current->database()->filePath());
                        engine && engine->state() != Qafl::Cloud::SyncState::Disconnected) {
                        menu->addSeparator();
                        auto* syncNow = menu->addAction(icons()->icon(QStringLiteral("view-refresh")),
                                                        Text::tr("Sync now"));
                        syncNow->setObjectName(QStringLiteral("qaflVaultMenuSyncNow"));
                        QObject::connect(syncNow, &QAction::triggered, engine, [window, engine] {
                            engine->syncNow();
                            Motion::showToast(window, Text::tr("Syncing vault…"));
                        });
                    }
                }
#endif
                if (tabs->count() > 0) {
                    menu->addSeparator();
                }
                addVaultCommand(menu, command(window, "actionDatabaseOpen"), Text::tr("Open vault…"));
#ifdef KPXC_FEATURE_NETWORK
                auto* openCloudItem = menu->addAction(IconTheme::outlineIcon(QStringLiteral("cloud")),
                                                      Text::tr("Open from cloud…"));
                openCloudItem->setObjectName(QStringLiteral("qaflVaultMenuOpenFromCloud"));
                QObject::connect(openCloudItem, &QAction::triggered, window, [window] {
                    const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(window);
                    if (!path.isEmpty()) {
                        showDatabasesPage(window);
                        window->openDatabase(path);
                    }
                });
#endif
                addVaultCommand(menu, command(window, "actionDatabaseNew"), Text::tr("New vault…"));
            });
        }

        QString vaultName(const DatabaseWidget* current)
        {
            if (!current || !current->database()) {
                return {};
            }
            const auto db = current->database();
            if (db->metadata()) {
                const QString name = db->metadata()->name().trimmed();
                if (!name.isEmpty()) {
                    return name;
                }
            }
            if (!db->filePath().isEmpty()) {
#ifdef KPXC_FEATURE_NETWORK
                const QString cloudName =
                    Qafl::Cloud::CloudSyncManager::instance()->displayNameForVaultPath(db->filePath()).trimmed();
                if (!cloudName.isEmpty()) {
                    return cloudName;
                }
#endif
                const QString base = QFileInfo(db->filePath()).completeBaseName().trimmed();
                if (!base.isEmpty()) {
                    return base;
                }
            }
            return {};
        }
    } // namespace detail
} // namespace Qafl::Shell
