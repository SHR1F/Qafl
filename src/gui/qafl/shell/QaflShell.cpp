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
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/qafl/shell/QaflShortcuts.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMark.h"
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
#include "gui/styles/qafl/QaflTrace.h"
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

#include <QFontMetrics>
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
    using detail::ButtonHeight;
    using detail::EllipsisIconEngine;
    using detail::Sidebar;
    using detail::SyncChipButton;
    using detail::TopBarEnd;
    using detail::TopBarHeight;
    using detail::TopBarIconSize;
    using detail::TopBarStart;
    using detail::VaultSwitcherButton;
    using detail::bindButton;
    using detail::command;
    using detail::countdownMinutes;
    using detail::tooltip;
    using detail::installCommands;
    using detail::installSearch;
    using detail::installVaultSwitcher;
    using detail::sidebarFor;
    using detail::toolbarButton;
    using detail::toolbarFocusOrder;

        // The part of a bar that the door beside it covers. It lies under the bar's own buttons.
        class DoorEdge final : public QWidget
        {
        public:
            explicit DoorEdge(QWidget* bar)
                : QWidget(bar)
            {
                setAttribute(Qt::WA_TransparentForMouseEvents);
                bar->installEventFilter(this);
                hide();
            }

            void cover(int width)
            {
                m_width = isHighContrast() ? 0 : width;
                fit();
                setVisible(m_width > 0);
                lower();
                update();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutDirectionChange) {
                    fit();
                }
                return QWidget::eventFilter(watched, event);
            }

            void paintEvent(QPaintEvent* event) override
            {
                QPainter(this).fillRect(event->rect(), QColor(brandTokens(isDark()).door));
            }

        private:
            void fit()
            {
                const auto* bar = parentWidget();
                setGeometry(bar->isRightToLeft() ? bar->width() - m_width : 0, 0, m_width, bar->height());
            }

            int m_width = 0;
        };

        class DoorWatcher final : public QObject
        {
        public:
            DoorWatcher(QObject* parent, std::function<void()> changed)
                : QObject(parent)
                , m_changed(std::move(changed))
            {
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::Hide) {
                    m_changed();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            const std::function<void()> m_changed;
        };

    namespace
    {
        class SearchVisibility final : public QObject
        {
        public:
            SearchVisibility(DatabaseTabWidget* tabs,
                             QToolBar* toolbar,
                             QAction* searchItem,
                             QAction* spacerItem,
                             QAction* newItem,
                             QWidget* palette)
                : QObject(searchItem)
                , m_tabs(tabs)
                , m_toolbar(toolbar)
                , m_searchItem(searchItem)
                , m_spacerItem(spacerItem)
                , m_newItem(newItem)
            {
                if (palette) {
                    palette->installEventFilter(this);
                }
                connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &SearchVisibility::refresh);
                connect(tabs, &DatabaseTabWidget::databaseLocked, this, &SearchVisibility::refresh);
                connect(tabs, &DatabaseTabWidget::databaseUnlocked, this, &SearchVisibility::refresh);
                connect(&Settings::changes(), &Settings::Changes::themeActiveChanged, this, &SearchVisibility::refresh);
                refresh();
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::Show || event->type() == QEvent::Hide) {
                    // The palette uses the toolbar field for input and positioning.
                    m_paletteOpen = event->type() == QEvent::Show;
                    refresh();
                }
                return false;
            }

        private:
            void refresh()
            {
                const auto* vault = m_tabs->currentDatabaseWidget();
                const bool visible = !isActive() || m_paletteOpen || (vault && !vault->isLocked());
                const bool showSpacer = !visible && isActive();
                bool changed = false;
                if (visible != m_searchItem->isVisible()) {
                    m_searchItem->setVisible(visible);
                    changed = true;
                }
                if (m_spacerItem && showSpacer != m_spacerItem->isVisible()) {
                    m_spacerItem->setVisible(showSpacer);
                    changed = true;
                }
                const bool showNew = isActive() && vault && !vault->isLocked();
                if (showNew != m_newItem->isVisible()) {
                    m_newItem->setVisible(showNew);
                    changed = true;
                }
                if (changed) {
                    // A shortcut can focus and use the field before the next layout event.
                    m_toolbar->layout()->activate();
                }
            }

            DatabaseTabWidget* const m_tabs;
            QToolBar* const m_toolbar;
            QAction* const m_searchItem;
            QAction* const m_spacerItem;
            QAction* const m_newItem;
            bool m_paletteOpen = false;
        };
    } // namespace

    namespace
    {
        // Pressing the mark locks the vault. Its dots show the state, and shortly before the idle lock
        // one of them drops and the mark says so.
        void installLock(MainWindow* window, DatabaseTabWidget* tabs, Island* island)
        {
            auto* mark = island->mark();
            auto* lockAction = command(window, "actionLockDatabase");
            QObject::connect(mark, &QToolButton::clicked, lockAction, &QAction::trigger);
            auto* inactivity = window->findChild<InactivityTimer*>();
            const QPointer<QTimer> idleTimer = inactivity ? inactivity->findChild<QTimer*>() : nullptr;
            auto* poll = new QTimer(mark);
            const auto refresh = [tabs, island, mark, idleTimer, lockAction, poll] {
                const auto* vault = tabs->currentDatabaseWidget();
                const bool unlocked = isActive() && vault && !vault->isLocked();
                const bool idleLock = config()->get(Config::Security_LockDatabaseIdle).toBool();
                const int remaining = unlocked && idleLock && idleTimer ? idleTimer->remainingTime() : -1;
                const int timeout = config()->get(Config::Security_LockDatabaseIdleSeconds).toInt() * 1000;
                const bool warn = remaining >= 0 && remaining <= lockWarningMs(timeout);

                mark->setEnabled(unlocked && lockAction->isEnabled());
                mark->setBolt(!unlocked ? Mark::Locked : warn ? Mark::Half : Mark::Open);
                QString label = Text::tr("Vault locked");
                QString tip = label;
                if (unlocked) {
                    label = Text::tr("Lock vault");
                    tip = tooltip(Text::tr("Lock vault now"), lockAction->shortcut());
                    if (remaining >= 0) {
                        tip += QLatin1Char('\n') + formatLockCountdown(remaining);
                    }
                }
                if (mark->accessibleName() != label) {
                    mark->setAccessibleName(label);
                }
                if (mark->toolTip() != tip) {
                    mark->setToolTip(tip);
                }

                if (warn) {
                    Island::Message message;
                    message.kind = Island::Kind::Locking;
                    message.text = Text::tr("Locks in %1 s").arg(qMax(1, (remaining + 999) / 1000));
                    message.actionText = Text::tr("Stay open");
                    message.action = [idleTimer] {
                        // The press itself already counts as activity; this covers any other way in.
                        if (idleTimer) {
                            idleTimer->start();
                        }
                    };
                    message.stayMs = 0;
                    island->say(message);
                } else {
                    island->quiet(Island::Kind::Locking);
                }

                // Look often only when it matters: never while locked, every second near the end.
                if (remaining < 0) {
                    poll->stop();
                } else if (const int interval = remaining < 120000 ? 1000 : 5000;
                           !poll->isActive() || poll->interval() != interval) {
                    poll->start(interval);
                }
            };
            QObject::connect(poll, &QTimer::timeout, mark, refresh);
            QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, mark, refresh);
            QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, mark, refresh);
            QObject::connect(tabs, &DatabaseTabWidget::databaseUnlocked, mark, refresh);
            QObject::connect(config(), &Config::changed, mark, [refresh](Config::ConfigKey key) {
                if (key == Config::Security_LockDatabaseIdle || key == Config::Security_LockDatabaseIdleSeconds) {
                    refresh();
                }
            });
            QObject::connect(tabs, &QTabWidget::tabCloseRequested, mark, [mark, refresh](int) {
                QTimer::singleShot(0, mark, refresh);
            });
            QObject::connect(lockAction, &QAction::changed, mark, refresh);
            refresh();

            // What was copied, and how long it stays on the clipboard.
            const auto copied = [island](const QString& what) {
                Island::Message message;
                message.kind = Island::Kind::Copied;
                message.text = what;
                message.stayMs = 5000;
                if (config()->get(Config::Security_ClearClipboard).toBool()) {
                    message.actionText = Text::tr("Clear");
                    message.action = [] { clipboard()->clearCopiedText(); };
                }
                island->say(message);
            };
            Motion::setCopiedPresenter(window, copied);
            QObject::connect(clipboard(), &Clipboard::updateCountdown, island, [island, copied](int percentage, const QString&) {
                const int total = config()->get(Config::Security_ClearClipboardTimeout).toInt();
                const int left = percentage < 0 ? 0 : clipboard()->secondsToClear();
                island->setCountdown(left, total);
                if (left == total && total > 0 && isActive()) {
                    copied(Text::tr("Copied"));
                }
            });
        }
        // The room around the bar's parts. A tool bar takes its margins from the style again with every theme, so ours
        // go back in before it is laid out.
        class TopBarSpace final : public QObject
        {
        public:
            explicit TopBarSpace(QToolBar* bar)
                : QObject(bar)
                , m_bar(bar)
            {
                bar->installEventFilter(this);
                put();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show
                    || event->type() == QEvent::LayoutDirectionChange) {
                    put();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void put() const
            {
                const int above = (Metrics::s(TopBarHeight) - Metrics::vaultSwitcherHeight()) / 2;
                // The bar mirrors these itself.
                const QMargins margins(Metrics::s(TopBarStart), above, Metrics::s(TopBarEnd), above);
                auto* layout = m_bar->layout();
                if (layout->contentsMargins() != margins || layout->spacing() != Metrics::s(Metrics::Space2)) {
                    layout->setContentsMargins(margins);
                    layout->setSpacing(Metrics::s(Metrics::Space2));
                }
            }

            QToolBar* const m_bar;
        };
    } // namespace

    int lockWarningMs(int idleTimeoutMs)
    {
        // The last 40 seconds; less when the vault locks quickly anyway, and none under half a minute.
        return idleTimeoutMs < 30000 ? -1 : qMin(40000, idleTimeoutMs / 3);
    }

    void install(MainWindow* window, DatabaseTabWidget* tabs)
    {
        {
            const Qafl::Trace::Scope trace("cold-shell-menus-shortcuts");
            Menus::install(window, tabs);
            Shortcuts::install(window);
        }
#ifdef KPXC_FEATURE_BROWSER
        EnrollTotp::install(); // QAFL-HOOK: browser TOTP enrollment IPC
#endif
        auto* toolbar = window->findChild<QToolBar*>(QStringLiteral("toolBar"));
        auto* search = toolbar->findChild<SearchWidget*>();
        toolbar->setFixedHeight(Metrics::s(TopBarHeight));
        toolbar->setIconSize(Metrics::size(TopBarIconSize, TopBarIconSize));
        toolbar->setContentsMargins(0, 0, 0, 0);
        new TopBarSpace(toolbar);

        QAction* searchItem = nullptr;
        for (auto* action : toolbar->actions()) {
            if (toolbar->widgetForAction(action) == search) {
                searchItem = action;
            } else {
                if (!action->isSeparator()) {
                    // Preserve their window shortcut association when removing their toolbar buttons.
                    window->addAction(action);
                }
                toolbar->removeAction(action);
            }
        }

        class ToolbarSpacer final : public QWidget
        {
        public:
            explicit ToolbarSpacer(QWidget* parent)
                : QWidget(parent)
            {
                setObjectName(QStringLiteral("qaflToolbarSpacer"));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                setAttribute(Qt::WA_TransparentForMouseEvents);
            }

            QSize sizeHint() const override
            {
                return {1, 1};
            }
        };

        // The live logo and the vault's name (DESIGN.md section 13).
        auto* island = new Island(toolbar);
        auto* switcher = new VaultSwitcherButton(island);
        island->setNameButton(switcher);
        installVaultSwitcher(window, tabs, switcher);
        toolbar->insertWidget(searchItem, island);
        installSearch(search);
        auto* toolbarSpacer = new ToolbarSpacer(toolbar);
        auto* spacerItem = toolbar->addWidget(toolbarSpacer);

        // Shown only for vaults that sync with a cloud.
        auto* syncChip = new SyncChipButton(toolbar);
        toolbar->addWidget(syncChip);
        // At the end of the bar, so it is in the same place on every page of an open vault.
        auto* newItem = toolbar->addWidget(
            NewItem::createButton(toolbar, command(window, "actionEntryNew"), command(window, "actionImport")));
        new SearchVisibility(tabs,
                             toolbar,
                             searchItem,
                             spacerItem,
                             newItem,
                             window->findChild<QWidget*>(QStringLiteral("qaflCommandPalette")));
        const auto refreshSyncChip = [tabs, syncChip] {
            bool configured = false;
            int syncState = 0;
            QString lastError;
#ifdef KPXC_FEATURE_NETWORK
            if (auto* vault = tabs->currentDatabaseWidget();
                vault && !vault->isLocked() && vault->database() && !vault->database()->filePath().isEmpty()) {
                auto* manager = Qafl::Cloud::CloudSyncManager::instance();
                const QString path = vault->database()->filePath();
                configured = manager->profileForVault(path).has_value();
                if (auto* engine = manager->engineForVault(path)) {
                    configured = true;
                    syncState = static_cast<int>(engine->state());
                    lastError = engine->lastError();
                }
            }
#endif
            syncChip->setInfo(syncChipInfo(syncState, configured, lastError));
        };
        QObject::connect(syncChip, &QToolButton::clicked, tabs, [tabs] {
            if (auto* vault = tabs->currentDatabaseWidget()) {
                vault->switchToRemoteSettings();
            }
        });
        QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, syncChip, refreshSyncChip);
        QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, syncChip, refreshSyncChip);
        QObject::connect(tabs, &DatabaseTabWidget::databaseUnlocked, syncChip, refreshSyncChip);
        QObject::connect(tabs, &DatabaseTabWidget::tabNameChanged, syncChip, refreshSyncChip);
#ifdef KPXC_FEATURE_NETWORK
        QObject::connect(Qafl::Cloud::CloudSyncManager::instance(),
                         &Qafl::Cloud::CloudSyncManager::vaultSyncStateChanged,
                         syncChip,
                         [refreshSyncChip](const QString&, Qafl::Cloud::SyncState, const QString&) {
                             refreshSyncChip();
                         },
                         Qt::QueuedConnection);
        QObject::connect(Qafl::Cloud::CloudSyncManager::instance(),
                         &Qafl::Cloud::CloudSyncManager::profileChanged,
                         syncChip,
                         [refreshSyncChip](const QString&) { refreshSyncChip(); },
                         Qt::QueuedConnection);
#endif
        refreshSyncChip();

        installLock(window, tabs, island);

        auto* focusMode = new QAction(Text::tr("Focus mode"), window);
        focusMode->setObjectName(QStringLiteral("qaflFocusMode"));
        focusMode->setCheckable(true);
        focusMode->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
        focusMode->setShortcutContext(Qt::WindowShortcut);
        focusMode->setIcon(icons()->icon(QStringLiteral("panel-left")));
        window->addAction(focusMode);

        auto* scanQrAction = new QAction(Text::tr("Scan one-time code QR…"), window);
        scanQrAction->setObjectName(QStringLiteral("qaflActionScanQr"));
        scanQrAction->setIcon(icons()->icon(QStringLiteral("qrcode")));
        installThemeRefresh(window, [scanQrAction = QPointer<QAction>(scanQrAction)] {
            if (scanQrAction) {
                scanQrAction->setIcon(icons()->icon(QStringLiteral("qrcode")));
            }
        });
        window->addAction(scanQrAction);
        QObject::connect(scanQrAction, &QAction::triggered, window, [window, tabs, scanQrAction] {
            const QPointer<QLineEdit> otpTarget =
                qobject_cast<QLineEdit*>(scanQrAction->property("qaflOtpTarget").value<QObject*>());
            scanQrAction->setProperty("qaflOtpTarget", QVariant());

            const auto applyPayload = [window, tabs, otpTarget](const QString& payload) {
                if (payload.trimmed().isEmpty()) {
                    return;
                }
                if (otpTarget) {
                    otpTarget->setText(payload);
                    emit otpTarget->textEdited(payload);
                    Motion::showToast(window, Text::tr("One-time code QR scanned"));
                    return;
                }
#ifdef KPXC_FEATURE_BROWSER
                if (auto* current = tabs->currentDatabaseWidget(); current && !current->isLocked()) {
                    if (EnrollTotp::enrollFromUri(window, current, payload)) {
                        Motion::showToast(window, Text::tr("One-time code saved"));
                    }
                }
#else
                Q_UNUSED(tabs)
                Motion::showToast(window, Text::tr("One-time code QR read"));
#endif
            };

            QMenu qrMenu(window);
            qrMenu.setObjectName(QStringLiteral("qaflQrScanMenu"));
            const bool canDecode = QrScanner::isDecoderAvailable();
            auto* screenAct = qrMenu.addAction(icons()->icon(QStringLiteral("monitor")),
                                               Text::tr("Scan QR from screen"));
            auto* clipAct = qrMenu.addAction(icons()->icon(QStringLiteral("clipboard-text")),
                                             Text::tr("Read QR from clipboard"));
            auto* fileAct = qrMenu.addAction(icons()->icon(QStringLiteral("document-open")),
                                             Text::tr("Import QR image…"));
            screenAct->setEnabled(canDecode);
            clipAct->setEnabled(canDecode);
            fileAct->setEnabled(canDecode);

            QAction* chosen = qrMenu.exec(QCursor::pos());
            if (!chosen) {
                return;
            }
            if (chosen == screenAct) {
                auto* overlay = new QrScanner::ScreenSnipOverlay();
                QObject::connect(overlay, &QrScanner::ScreenSnipOverlay::qrDecoded, window,
                                 [overlay, applyPayload](const QString& payload) {
                                     applyPayload(payload);
                                     overlay->deleteLater();
                                 });
                QObject::connect(overlay, &QrScanner::ScreenSnipOverlay::scanFailed, window,
                                 [window, overlay](const QString& err) {
                                     Motion::showToast(window, err);
                                     overlay->deleteLater();
                                 });
                QObject::connect(overlay, &QrScanner::ScreenSnipOverlay::canceled, overlay, &QObject::deleteLater);
                overlay->startCapture();
            } else if (chosen == clipAct) {
                const auto res = QrScanner::scanFromClipboard();
                if (res.ok) {
                    applyPayload(res.payload);
                } else if (!res.error.isEmpty()) {
                    Motion::showToast(window, res.error);
                }
            } else if (chosen == fileAct) {
                const auto res = QrScanner::scanFromFile(window);
                if (res.ok) {
                    applyPayload(res.payload);
                } else if (!res.error.isEmpty()) {
                    Motion::showToast(window, res.error);
                }
            }
        });
        const auto applyFocusToVault = [focusMode](DatabaseWidget* db) {
            if (!db) {
                return;
            }
            if (auto* sidebar = sidebarFor(db); sidebar && sidebar->parentWidget()) {
                sidebar->parentWidget()->setVisible(!focusMode->isChecked() && !config()->get(Config::GUI_HideGroupPanel).toBool());
            }
        };
        QObject::connect(focusMode, &QAction::toggled, window, [tabs, applyFocusToVault](bool) {
            for (int index = 0; index < tabs->count(); ++index) {
                applyFocusToVault(tabs->databaseWidgetFromIndex(index));
            }
        });
        if (auto* showPanelAction = command(window, "actionShowGroupPanel")) {
            QObject::connect(showPanelAction, &QAction::toggled, focusMode, [focusMode](bool) {
                if (focusMode->isChecked()) {
                    const QSignalBlocker blocker(focusMode);
                    focusMode->setChecked(false);
                }
            });
        }

        auto* more = toolbarButton(toolbar, "qaflMore", Text::tr("All commands"));
        more->setToolButtonStyle(Qt::ToolButtonIconOnly);
        more->setFixedSize(Metrics::s(ButtonHeight), Metrics::s(ButtonHeight));
        const auto updateMoreIcon = [more, island] {
            const bool onDoor = island->isOnDoor() && island->property("qaflWholeDoor").toBool() && !isHighContrast();
            QIcon icon = icons()->icon(
                QStringLiteral("ellipsis"), true, onDoor ? QColor(brandTokens(isDark()).doorText) : QColor());
            more->setIcon(icon.isNull() ? QIcon(new EllipsisIconEngine()) : icon);
        };
        updateMoreIcon();
        installThemeRefresh(more, updateMoreIcon);
        more->setAccessibleName(Text::tr("All commands"));
        more->setToolTip(Text::tr("All commands"));
        {
            const Qafl::Trace::Scope trace("cold-shell-more-menu");
            installCommands(window, tabs, more);
        }
        toolbar->addWidget(more);
        more->setIconSize(Metrics::size(TopBarIconSize, TopBarIconSize));
        const auto focusOrder = toolbarFocusOrder(window);
        for (qsizetype i = 1; i < focusOrder.size(); ++i) {
            QWidget::setTabOrder(focusOrder[i - 1], focusOrder[i]);
        }

        auto* tabBar = tabs->findChild<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly);
        auto* separator = window->findChild<QWidget*>(QStringLiteral("toolbarSeparator"));
        const auto hideTabBar = [tabs, tabBar, separator] {
            if (tabBar) {
                tabBar->hide();
            }
            tabs->setFocusProxy(nullptr);
            tabs->setFocusPolicy(Qt::NoFocus);
            if (separator) {
                separator->setFixedHeight(0); // the sheet below draws its own edge when one is needed
                separator->setVisible(tabs->count() > 0);
            }
        };
        QObject::connect(tabs, &DatabaseTabWidget::tabVisibilityChanged, tabs, hideTabBar);
        hideTabBar();
        auto* safety = command(window, "actionWatchtower");
        auto* settingsAction = command(window, "actionSettings");
        auto* searchEdit = search ? search->findChild<QLineEdit*>(QStringLiteral("searchEdit")) : nullptr;
        const auto addSidebar = [tabs, safety, settingsAction, searchEdit, applyFocusToVault](DatabaseWidget* database) {
            if (!database || sidebarFor(database)) {
                return;
            }
            const Layout::KeepFocus keep;
            new Sidebar(database, tabs, safety, settingsAction, searchEdit);
            applyFocusToVault(database);
        };
        // Cold start shows the locked unlock screen first: the sidebar lives in the hidden main
        // view, so for a locked vault defer its construction until the first unlock. An already
        // unlocked vault (in-memory databases in tests, a vault restored open) keeps the immediate
        // construction. The databaseUnlocked slot runs synchronously during the unlock, before
        // the main view's next paint, so nothing visible changes.
        const auto ensureSidebar = [addSidebar](DatabaseWidget* database) {
            if (!database || sidebarFor(database)) {
                return;
            }
            if (database->isLocked()) {
                const QPointer<DatabaseWidget> vaultPtr(database);
                QObject::connect(database, &DatabaseWidget::databaseUnlocked, database, [vaultPtr, addSidebar] {
                    if (vaultPtr) {
                        addSidebar(vaultPtr);
                        // The sidebar was created during this very emission, so its own
                        // databaseUnlocked connection missed it: run its unlock handling now.
                        if (auto* sidebar = sidebarFor(vaultPtr)) {
                            sidebar->onDatabaseUnlocked();
                        }
                    }
                });
                return;
            }
            addSidebar(database);
        };
        QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, tabs, ensureSidebar);
        for (int index = 0; index < tabs->count(); ++index) {
            ensureSidebar(tabs->databaseWidgetFromIndex(index));
        }

        if (auto* sb = window->statusBar()) {
            // A quiet 28 px footer (polish guide D): item count and save state on the leading side,
            // a round "?" that opens the keyboard shortcuts sheet on the trailing side.
            auto* help = new QToolButton(sb);
            help->setObjectName(QStringLiteral("qaflFooterHelp"));
            help->setText(QStringLiteral("?"));
            help->setAccessibleName(Text::tr("Keyboard shortcuts"));
            help->setFocusPolicy(Qt::TabFocus);
            help->setCursor(Qt::PointingHandCursor);
            if (auto* shortcuts = command(window, "actionKeyboardShortcuts")) {
                help->setToolTip(detail::tooltip(Text::tr("Keyboard shortcuts"), shortcuts->shortcut()));
                QObject::connect(help, &QToolButton::clicked, shortcuts, &QAction::trigger);
            }
            sb->addPermanentWidget(help);
            const auto applyFooter = [sb, help, island] {
                const bool active = isActive();
                sb->setVisible(active);
                help->setVisible(active);
                if (!active) {
                    sb->setStyleSheet({});
                    help->setStyleSheet({});
                    sb->setFixedHeight(Metrics::s(24));
                    return;
                }
                auto t = current();
                if (sb->property("qaflWholeDoor").toBool() && !isHighContrast()) {
                    const auto brand = brandTokens(isDark());
                    t.bgWindow = brand.door;
                    t.textSecondary = t.textPrimary = t.borderStrong = brand.doorText;
                    t.bgControlHover = brand.doorRaised;
                    t.accent = brand.bolt;
                }
                const int side = Metrics::s(20);
                sb->setFixedHeight(Metrics::s(28));
                sb->setSizeGripEnabled(false);
                // Colours go through the palette: restyling the status bar with a style sheet on every
                // theme switch re-polished the whole bar and cost about 9 ms per switch.
                const QString sheet = QStringLiteral("QStatusBar { border: none; padding: 0 %1px; }"
                                                     "QStatusBar::item { border: none; }")
                                          .arg(Metrics::s(Metrics::Space2));
                if (sb->styleSheet() != sheet) {
                    sb->setStyleSheet(sheet);
                }
                auto palette = sb->palette();
                palette.setColor(QPalette::Window, QColor(t.bgWindow));
                palette.setColor(QPalette::WindowText, QColor(t.textSecondary));
                sb->setPalette(palette);
                sb->setAutoFillBackground(true);
                help->setFixedSize(side, side);
                Type::apply(help, Type::captionStrong);
                help->setStyleSheet(QStringLiteral("QToolButton { color: %1; background: transparent; border: 1px solid %2;"
                                                   " border-radius: %3px; }"
                                                   "QToolButton:hover { background: %4; color: %5; }"
                                                   "QToolButton:focus { border: %6px solid %7; }")
                                        .arg(QColor(t.textSecondary).name(), QColor(t.borderStrong).name(),
                                             QString::number(side / 2), QColor(t.bgControlHover).name(),
                                             QColor(t.textPrimary).name(), QString::number(focusRingWidth()),
                                             QColor(t.accent).name()));
                if (auto* label = sb->findChild<QLabel*>(QStringLiteral("statusBarLabel"))) {
                    Type::apply(label, Type::caption);
                    auto labelPalette = label->palette();
                    labelPalette.setColor(QPalette::WindowText, QColor(t.textSecondary));
                    label->setPalette(labelPalette);
                }
            };
            applyFooter();
            installThemeRefresh(sb, applyFooter);

            // A locked vault is a door as large as the window, so the bars above and below it are green too.
            // On the first screen the door stands beside the page: there each bar is green only as far as it goes.
            auto* topDoor = new DoorEdge(toolbar);
            auto* bottomDoor = new DoorEdge(sb);
            const auto paintBars = [toolbar, sb, island, topDoor, bottomDoor, updateMoreIcon, applyFooter](
                                       int top, int bottom) {
                island->setProperty("qaflWholeDoor", top < 0);
                sb->setProperty("qaflWholeDoor", bottom < 0);
                topDoor->cover(top);
                bottomDoor->cover(bottom);
                const bool green = top < 0 && !isHighContrast();
                const auto brand = brandTokens(isDark());
                toolbar->setStyleSheet(
                    green ? QStringLiteral("QToolBar#toolBar { background: %1; border: none; }"
                                           "QToolButton#qaflMore:hover { background: %2; }"
                                           "QToolButton#qaflMore:focus { border: %3px solid %4; }")
                                .arg(QColor(brand.door).name(), QColor(brand.doorRaised).name(),
                                     QString::number(focusRingWidth()), QColor(brand.bolt).name())
                          : QString());
                updateMoreIcon();
                applyFooter();
            };
            // How far the door reaches in the bars above and below it: all the way (-1), some pixels, or not at all.
            const auto doorReach = [window, tabs]() -> std::pair<int, int> {
                if (!isActive()) {
                    return {0, 0};
                }
                if (const auto* vault = tabs->currentDatabaseWidget()) {
                    return vault->isLocked() ? std::pair(-1, -1) : std::pair(0, 0);
                }
                const auto* side = window->findChild<Door::Side*>(QStringLiteral("qaflWelcomeDoor"));
                if (!side || !side->isVisible()) {
                    return {0, 0};
                }
                return side->isBand() ? std::pair(-1, 0) : std::pair(side->width(), side->width());
            };
            const auto lastReach = std::make_shared<std::pair<int, int>>(0, 0);
            const auto syncDoor = [island, paintBars, doorReach, lastReach] {
                const auto reach = doorReach();
                if (reach != *lastReach) {
                    *lastReach = reach;
                    island->setOnDoor(reach.first != 0);
                    paintBars(reach.first, reach.second);
                }
            };
            if (auto* side = window->findChild<Door::Side*>(QStringLiteral("qaflWelcomeDoor"))) {
                side->installEventFilter(new DoorWatcher(side, [side, syncDoor] {
                    if (!side->isVisible()) {
                        // The first vault is taking this page's place. Remembered for this one moment.
                        side->surface()->remember();
                        QTimer::singleShot(0, side, [side] { side->surface()->takeSight(); });
                    }
                    syncDoor();
                }));
                // Made or opened from the first screen, and open already: the door beside it opens.
                QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, side, [side, island](DatabaseWidget* vault) {
                    if (side->isVisible()) {
                        side->surface()->remember();
                    }
                    if (vault && !vault->isLocked()) {
                        Door::open(side->surface(), island->mark());
                    } else {
                        side->surface()->takeSight();
                    }
                });
            }
            QObject::connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, island, syncDoor);
            QObject::connect(tabs, &DatabaseTabWidget::databaseOpened, island, syncDoor);
            QObject::connect(tabs, &QTabWidget::currentChanged, island, syncDoor);
            QObject::connect(tabs, &DatabaseTabWidget::databaseUnlocked, island, [tabs, island, syncDoor](DatabaseWidget* vault) {
                syncDoor();
                if (vault == tabs->currentDatabaseWidget()) {
                    Onboarding::openDoor(vault, island->mark());
                }
            });
            QObject::connect(tabs, &DatabaseTabWidget::databaseLocked, island, [syncDoor](DatabaseWidget* vault) {
                syncDoor();
                Onboarding::closeDoor(vault);
            });
            installThemeRefresh(toolbar, [paintBars, lastReach] {
                if (lastReach->first != 0) {
                    paintBars(lastReach->first, lastReach->second);
                }
            });
            syncDoor();
        }

#ifndef Q_OS_MACOS
        // Hide the legacy menubar once on first launch without forcing a synchronous config()->sync() disk flush.
        if (!config()->isManaged(Config::GUI_HideMenubar) && !config()->get(Config::GUI_HideMenubar).toBool()) {
            QSettings preferences(config()->getFileName(), QSettings::IniFormat);
            if (!preferences.contains(QStringLiteral("GUI/HideMenubar"))) {
                if (auto* showMenubar = command(window, "actionShowMenubar")) {
                    showMenubar->setChecked(false);
                }
            }
        }
#endif
    }

    bool moveFocus(MainWindow* window, DatabaseWidget* database, bool next)
    {
        const auto order = toolbarFocusOrder(window);
        auto* focused = QApplication::focusWidget();
        const auto index = order.indexOf(focused);
        if (index < 0 && (!focused || !database->isAncestorOf(focused))) {
            return false;
        }

        const int step = next ? 1 : -1;
        const auto reason = next ? Qt::TabFocusReason : Qt::BacktabFocusReason;
        auto i = index >= 0 ? index + step : (next ? 0 : order.size() - 1);
        for (; i >= 0 && i < order.size(); i += step) {
            auto* control = order[i];
            if (control->isVisible() && control->isEnabled()) {
                control->setFocus(reason);
                return true;
            }
        }
        if (index >= 0) {
            // Leaving the toolbar enters the sidebar at its first row (D1: the
            // rows live inside the scroll area, so container tab traversal no
            // longer lands there by itself).
            if (next) {
                if (auto* vault = database->findChild<QWidget*>(QStringLiteral("qaflAllItems"))) {
                    vault->setFocus(reason);
                    if (vault->hasFocus()) {
                        return true;
                    }
                }
            }
            database->setFocus(reason);
            return true;
        }
        return false;
    }

    void insertSidebarInFocusOrder(QList<QWidget*>& sequence, QWidget* groupView)
    {
        // Sidebar is a local QWidget subclass with no Qt meta-object of its own.
        // D1: the group view lives inside the sidebar scroll content, so walk
        // ancestors instead of assuming the sidebar is the direct parent.
        for (auto* parent = groupView ? groupView->parentWidget() : nullptr; parent;
             parent = parent->parentWidget()) {
            if (auto* sidebar = dynamic_cast<Sidebar*>(parent)) {
                sidebar->insertFocusOrder(sequence);
                return;
            }
        }
    }

    bool isHomeVisible(const DatabaseWidget* database)
    {
        const auto* sidebar = sidebarFor(database);
        return sidebar && sidebar->isHomeVisible();
    }

    void showList(DatabaseWidget* database)
    {
        if (auto* sidebar = sidebarFor(database)) {
            sidebar->showList();
        }
    }

    bool reveal(DatabaseWidget* database, Entry* entry)
    {
        auto* sidebar = sidebarFor(database);
        return sidebar && sidebar->reveal(entry);
    }

    bool isOpeningToday(const QWidget* view)
    {
        for (auto* parent = view; parent; parent = parent->parentWidget()) {
            if (const auto* database = qobject_cast<const DatabaseWidget*>(parent)) {
                const auto* sidebar = sidebarFor(database);
                return sidebar && sidebar->isOpeningToday();
            }
        }
        return false;
    }

    std::shared_ptr<void> keepNothingChosen(const DatabaseWidget* database, bool hold)
    {
        auto* sidebar = hold && isActive() ? sidebarFor(database) : nullptr;
        if (!sidebar || sidebar->isOpeningToday()) {
            return {};
        }
        sidebar->setOpeningToday(true);
        return {nullptr, [sidebar = QPointer<Sidebar>(sidebar)](void*) {
                    if (sidebar) {
                        sidebar->setOpeningToday(false);
                    }
                }};
    }

    void showSafety(DatabaseWidget* database)
    {
        if (isActive()) {
            if (auto* sidebar = sidebarFor(database)) {
                sidebar->showSafety();
            }
        }
    }

    bool restoreSidebarSearch(DatabaseWidget* database)
    {
        if (auto* sidebar = sidebarFor(database); sidebar && sidebar->restoreSidebarSearch()) {
            return true;
        }
        return Layout::isSidebarQuery(database->getCurrentSearch());
    }

    QString codesQuery()
    {
        return QStringLiteral("qafl-totp");
    }

    QString passkeysQuery()
    {
        return QStringLiteral("qafl-passkey");
    }

    bool isCodesQuery(const QString& query)
    {
        return query == codesQuery();
    }

    bool isPasskeysQuery(const QString& query)
    {
        return query == passkeysQuery();
    }

    BrowserStatusInfo browserStatusInfo(bool enabled, int activeProxies, const QString& browserName)
    {
        if (!enabled) {
            return {Text::tr("Set up browser filling"), false};
        }
        if (activeProxies > 0) {
            const QString name = browserName.isEmpty() ? Text::tr("Browser") : browserName;
            return {Text::tr("%1 connected").arg(name), true};
        }
        return {Text::tr("Browser extension off"), false};
    }

    SyncChipInfo syncChipInfo(int syncState, bool configured, const QString& lastError)
    {
        if (!configured) {
            return {};
        }
        // Qafl::Cloud::SyncState: Disconnected=0, Synced=1, Checking=2, Downloading=3,
        // Merging=4, Uploading=5, OfflineQueued=6, AuthExpired=7, ConflictNeedsUser=8, Error=9.
        switch (syncState) {
        case 1:
            return {true, 0, Text::tr("Synced"), QString()};
        case 2:
        case 3:
        case 4:
        case 5:
            return {true, 1, Text::tr("Syncing…"), QString()};
        case 7:
        case 8:
        case 9:
            return {true, 3, Text::tr("Sync error"), lastError};
        default:
            return {true, 2, Text::tr("Sync paused"), QString()};
        }
    }

    QString sidebarSearchTitle(const QString& query)
    {
        if (query == u"*") {
            return Text::tr("All items");
        }
        if (Layout::isFavoritesQuery(query)) {
            return Text::tr("Favorites");
        }
        if (isCodesQuery(query)) {
            return Text::tr("Codes");
        }
        if (isPasskeysQuery(query)) {
            return Text::tr("Passkeys");
        }
        if (Watchtower::isListQuery(query)) {
            return Watchtower::listTitle(query);
        }
        const auto* type = Layout::typeFromQuery(query);
        return type ? NewItem::typeName(*type) : QString();
    }

    QString formatLockCountdown(int remainingMs)
    {
        const int minutes = countdownMinutes(remainingMs);
        return minutes ? Text::tr("Locks in %n min", nullptr, minutes) : Text::tr("Locks in under a minute");
    }

    QString compactStatus(const QString& full, const QFontMetrics& metrics, int width)
    {
        static const QString separator = QStringLiteral(" · ");
        if (metrics.horizontalAdvance(full) <= width) {
            return full;
        }
        const auto parts = full.split(separator);
        for (auto count = parts.size() - 1; count >= 1; --count) {
            const QString candidate = parts.mid(0, count).join(separator);
            if (metrics.horizontalAdvance(candidate) <= width) {
                return candidate;
            }
        }
        return metrics.elidedText(parts.value(0), Qt::ElideRight, width);
    }

    void setCloudSyncStatus(DatabaseWidget* database, const QString& subtitle, int statusKind)
    {
        if (!database || QCoreApplication::closingDown()) {
            return;
        }
        database->setProperty("qaflCloudSyncSubtitle", subtitle);
        database->setProperty("qaflCloudSyncKind", statusKind);
        if (auto* top = database->window(); top && top != database) {
            if (auto* switcher = top->findChild<QToolButton*>(QStringLiteral("qaflVaultSwitcher"))) {
                // Trigger a lightweight vault-label refresh if this database is active.
                if (auto* tabs = top->findChild<DatabaseTabWidget*>()) {
                    if (tabs->currentDatabaseWidget() == database) {
                        emit tabs->tabNameChanged();
                    }
                }
                switcher->update();
            }
        }
    }

    void setBrowserHubWidget(DatabaseWidget* database, QWidget* hubWidget)
    {
        if (auto* sidebar = sidebarFor(database)) {
            sidebar->setBrowserHubWidget(hubWidget);
        }
    }

    void showBrowserHub(DatabaseWidget* database)
    {
        if (isActive()) {
            if (auto* sidebar = sidebarFor(database)) {
                sidebar->showBrowserHub();
            }
        }
    }
} // namespace Qafl::Shell
