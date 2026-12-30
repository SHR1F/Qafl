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
class QFontMetrics;

namespace Qafl::Shell
{
    // Internal sidebar search queries (vault-wide, like Layout::typeQuery).
    QString codesQuery();
    QString passkeysQuery();
    bool isCodesQuery(const QString& query);
    bool isPasskeysQuery(const QString& query);

    // D1 browser status row: dotKind 0 = muted, 1 = accent, 2 = success.
    struct BrowserStatusInfo
    {
        QString text;
        int dotKind = 0;
    };
    BrowserStatusInfo browserStatusInfo(bool enabled, int activeProxies, const QString& browserName);

    // D1 sync chip: kind 0 = synced, 1 = syncing, 2 = paused, 3 = error.
    // syncState is a Qafl::Cloud::SyncState value.
    struct SyncChipInfo
    {
        bool visible = false;
        int kind = 2;
        QString text;
        QString toolTip;
    };
    SyncChipInfo syncChipInfo(int syncState, bool configured, const QString& lastError);

    void install(MainWindow* window, DatabaseTabWidget* tabs);
    bool moveFocus(MainWindow* window, DatabaseWidget* database, bool next);
    void insertSidebarInFocusOrder(QList<QWidget*>& sequence, QWidget* groupView);
    bool isHomeVisible(const DatabaseWidget* database);
    void showList(DatabaseWidget* database);
    // True while the vault is being listed with nothing chosen, so its first item must not open.
    bool isOpeningToday(const QWidget* view);
    void showSafety(DatabaseWidget* database);
    bool restoreSidebarSearch(DatabaseWidget* database);
    QString sidebarSearchTitle(const QString& query);
    QString formatLockCountdown(int remainingMs);
    // How long before the idle lock the mark starts to warn; negative for never.
    int lockWarningMs(int idleTimeoutMs);
    // The vault switcher's status line is narrow. A long cloud status such as
    // "Synced · Google Drive · Cloud only · just now" keeps as many whole " · " parts as fit
    // instead of being cut inside a word. The full line goes in the tooltip.
    QString compactStatus(const QString& full, const QFontMetrics& metrics, int width);
    void setCloudSyncStatus(DatabaseWidget* database, const QString& subtitle, int statusKind = 0);
    void setBrowserHubWidget(DatabaseWidget* database, QWidget* hubWidget);
    void showBrowserHub(DatabaseWidget* database);
}

#endif // QAFL_SHELL_H
