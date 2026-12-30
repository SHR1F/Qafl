/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/shell/QaflTray.h"

#include "core/Config.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/qafl/quick/QaflQuickAccess.h"

#include <QAction>
#include <QCoreApplication>
#include <QKeySequence>
#include <QMenu>
#include <QTimer>

#include <algorithm>

namespace Qafl::Tray
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Tray)
        };

        // Keys are only shown here. Giving them to the action would bind them a second time.
        QString withKeys(const QString& words, const QKeySequence& keys)
        {
            return keys.isEmpty() ? words : words + QLatin1Char('\t') + keys.toString(QKeySequence::NativeText);
        }

        QAction* add(QMenu* menu, const char* name, const char* icon, const QString& words)
        {
            auto* action = menu->addAction(icons()->icon(QLatin1String(icon)), words);
            action->setObjectName(QLatin1String(name));
            return action;
        }
    } // namespace

    QMenu* makeMenu(MainWindow* window)
    {
        auto* menu = new QMenu(window);
        menu->setObjectName(QStringLiteral("qaflTrayMenu"));

        auto* open = add(menu, "qaflTrayOpen", "vault", Text::tr("Open Qafl"));
        QObject::connect(open, &QAction::triggered, window, &MainWindow::bringToFront);

        auto* quick = add(menu, "qaflTrayQuickAccess", "system-search", Text::tr("Quick Access"));
        QObject::connect(quick, &QAction::triggered, window, [window] {
            // The menu closes first, so the panel does not take it for the app that was in front.
            QTimer::singleShot(0, window, [window] {
                if (auto* panel = window->findChild<QaflQuickAccess*>(QStringLiteral("qaflQuickAccess"))) {
                    panel->showForActiveWindow();
                }
            });
        });

        auto* password = add(menu, "qaflTrayPassword", "password-generator", Text::tr("Make a password"));
        QObject::connect(password, &QAction::triggered, window, [window] {
            window->bringToFront();
            auto* generator = window->findChild<QAction*>(QStringLiteral("actionPasswordGenerator"));
            if (generator && generator->isEnabled()) {
                generator->setChecked(true);
            }
        });

        menu->addSeparator();
        auto* lock = add(menu, "qaflTrayLock", "database-lock", Text::tr("Lock now"));
        QObject::connect(lock, &QAction::triggered, window, [window] {
            if (auto* tabs = window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                tabs->lockDatabases();
            }
        });
        menu->addAction(window->findChild<QAction*>(QStringLiteral("actionQuit")));

        const auto refresh = [window, quick, lock] {
            quick->setVisible(config()->get(Config::QuickAccess_Enabled).toBool());
            quick->setText(withKeys(Text::tr("Quick Access"),
                                    QKeySequence(config()->get(Config::QuickAccess_Shortcut).toString())));
            const auto vaults = window->getOpenDatabases();
            const auto unlocked = std::count_if(
                vaults.cbegin(), vaults.cend(), [](const DatabaseWidget* vault) { return vault && !vault->isLocked(); });
            // The keys of the same step in the window: one vault, or all of them.
            const auto* same = window->findChild<QAction*>(unlocked > 1 ? QStringLiteral("actionLockAllDatabases")
                                                                        : QStringLiteral("actionLockDatabase"));
            lock->setEnabled(unlocked > 0);
            lock->setText(withKeys(unlocked > 1 ? Text::tr("Lock all vaults") : Text::tr("Lock now"),
                                   same ? same->shortcut() : QKeySequence()));
        };
        QObject::connect(menu, &QMenu::aboutToShow, menu, refresh);
        refresh();
        return menu;
    }
} // namespace Qafl::Tray
