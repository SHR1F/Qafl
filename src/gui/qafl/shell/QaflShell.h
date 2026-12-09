/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SHELL_H
#define QAFL_SHELL_H

#include <QList>
#include <QString>

class DatabaseTabWidget;
class DatabaseWidget;
class MainWindow;
class QWidget;

namespace Qafl::Shell
{
    void install(MainWindow* window, DatabaseTabWidget* tabs);
    bool moveFocus(MainWindow* window, DatabaseWidget* database, bool next);
    void insertSidebarInFocusOrder(QList<QWidget*>& sequence, QWidget* groupView);
    bool isHomeVisible(const DatabaseWidget* database);
    void hideHome(DatabaseWidget* database);
    void showSafety(DatabaseWidget* database);
    bool restoreSidebarSearch(DatabaseWidget* database);
    QString sidebarSearchTitle(const QString& query);
    void refreshCategoriesNow(DatabaseWidget* database);
    QString formatLockCountdown(int remainingMs);
    void setCloudSyncStatus(DatabaseWidget* database, const QString& subtitle, int statusKind = 0);
    void setBrowserHubWidget(DatabaseWidget* database, QWidget* hubWidget);
    void showBrowserHub(DatabaseWidget* database);
}

#endif // QAFL_SHELL_H
