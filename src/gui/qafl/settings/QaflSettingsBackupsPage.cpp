/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Tools.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/qafl/settings/QaflSentence.h"
#include "gui/qafl/settings/QaflSettingsPages_p.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/qafl/settings/QaflSyncPanel.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"
#ifdef KPXC_FEATURE_NETWORK
#include "cloud/BackupNames.h"
#include "cloud/CloudSyncManager.h"
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#endif

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QtConcurrent/QtConcurrentRun>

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
    namespace
    {
        constexpr int MostBackups = 5;

        QString fileSize(qint64 bytes)
        {
            constexpr qint64 Kilo = 1024;
            constexpr qint64 Mega = Kilo * Kilo;
            if (bytes < Mega) {
                return Text::tr("%1 KB").arg(formatNumber(int(qMax<qint64>(1, (bytes + Kilo / 2) / Kilo))));
            }
            return Text::tr("%1 MB").arg(isolateLtr(QString::number(double(bytes) / double(Mega), 'f', 1)));
        }
    } // namespace

    void SettingsController::buildBackupPage(QWidget* generalWidget, QWidget* generalContents)
    {
        auto page = createScrollPage(m_stack, "qaflSettingsBackupsScroll", "qaflSettingsBackupsPage");
        makePageTitle(page, Text::tr("Backup and sync"));
        addSavingSentence(page, generalWidget, generalContents);
        addSyncSection(page);
        addBackupsSection(page, generalWidget, generalContents);
        addSavingSection(page, generalWidget, generalContents);
        recordTabOrder(page.tabOrder);
        registerPage(BackupPage, Text::tr("Backup and sync"), "document-save", page.scroll);
    }

    void SettingsController::addSavingSentence(CalmPage& page, QWidget* generalWidget, QWidget* generalContents)
    {
        auto* sentence = addSentence(page, "qaflSectionSaving");
        auto* saves = sentence->addPick(QStringLiteral("qaflSavesPick"),
                                        Text::tr("Save changes automatically"),
                                        Text::tr("When what you change is written to the vault's file."));
        auto* backs = sentence->addPick(QStringLiteral("qaflBacksUpPick"),
                                        Text::tr("Back up before every save"),
                                        Text::tr("Whether the version before each save is kept."));
        Picks::follow(saves,
                      findWidget<QCheckBox>(generalContents, "autoSaveAfterEveryChangeCheckBox", generalWidget),
                      Text::tr("at once"),
                      Text::tr("when you press Save"));
        Picks::follow(backs,
                      findWidget<QCheckBox>(generalContents, "backupBeforeSaveCheckBox", generalWidget),
                      Text::tr("keeps a backup"),
                      Text::tr("keeps no backup"));
        sentence->setText(Text::tr("Changes are saved %1. Before each save, Qafl %2."));
        page.tabOrder.append(saves);
        page.tabOrder.append(backs);
    }

    void SettingsController::addSyncSection(CalmPage& page)
    {
        auto sync = addSection(page, Text::tr("Sync"), "qaflSectionCloudSync");
        sync.card->setObjectName(QStringLiteral("qaflCloudSyncSlot"));
        m_cloudSyncSlot = sync.card;
#ifdef KPXC_FEATURE_NETWORK
        sync.visibleOptions = 1;
        new SyncPanel(m_dialog, page, sync);
        auto* fetch = addActionRow(page,
                                   sync,
                                   "qaflSettingsOpenFromCloudButton",
                                   QStringLiteral("document-open"),
                                   Text::tr("Open a vault that is already in the cloud"),
                                   Text::tr("One you put there from another device."));
        connect(fetch, &ListRow::clicked, this, [this] {
            const auto path = OpenFromCloud::promptAndDownloadVault(m_dialog);
            auto* window = qobject_cast<MainWindow*>(m_dialog->window());
            if (!path.isEmpty() && window) {
                leave();
                window->openDatabase(path);
            }
        });
#endif
        finalizeSection(sync);
    }

    void SettingsController::addBackupsSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents)
    {
        m_backups = addSection(page, Text::tr("Backups"), "qaflSectionBackups");
        auto* where = findWidget<QLineEdit>(generalContents, "backupFilePath", generalWidget);
        auto* choose = findWidget<QPushButton>(generalContents, "backupFilePathPicker", generalWidget);
        auto* keeps = findWidget<QCheckBox>(generalContents, "backupBeforeSaveCheckBox", generalWidget);
        if (where && choose && keeps) {
            auto* row = new QWidget(m_backups.card);
            auto* lines = new QVBoxLayout(row);
            lines->setContentsMargins(Metrics::margins(RowPadding, 10));
            lines->setSpacing(Metrics::s(Metrics::Space2));
            auto* title = new QLabel(Text::tr("Where they go"), row);
            title->setObjectName(QStringLiteral("qaflRowTitle"));
            Type::apply(title, Type::bodyMedium);
            title->setBuddy(where);
            lines->addWidget(title);
            const auto text = Text::tr("{DB_FILENAME} stands for the vault's own name.");
            auto* path = new QHBoxLayout;
            path->setSpacing(Metrics::s(Metrics::Space2));
            Qafl::setLtrText(where);
            where->setAccessibleName(title->text());
            where->setAccessibleDescription(text);
            choose->setText(Text::tr("Choose…"));
            path->addWidget(where, 1);
            path->addWidget(choose);
            lines->addLayout(path);
            lines->addWidget(makeCaption(row, text));
            addOptionRow(m_backups, row, false, !keeps->isChecked());
            row->setVisible(keeps->isChecked());
            connect(keeps, &QCheckBox::toggled, row, [row](bool on) { setRowShown(row, on); });
            page.tabOrder.append(where);
            page.tabOrder.append(choose);
        }

        auto* none = new ListRow(m_backups.card);
        none->setObjectName(QStringLiteral("qaflNoBackups"));
        none->setGlyph(QStringLiteral("view-history"));
        none->setPressable(false);
        addOptionRow(m_backups, none, false);
        m_noBackups = none;
        for (int i = 0; i < MostBackups; ++i) {
            auto* row = addActionRow(page, m_backups, "qaflBackupRow", QStringLiteral("view-history"), {}, {});
            row->setEnd(ListRow::End::Nothing);
            row->setEndText(Text::tr("Open a copy"));
            setRowShown(row, false);
            m_backupRows.append(row);
            connect(row, &ListRow::clicked, this, [this, row] { openBackupCopy(row->property("qaflBackup").toString()); });
        }
        opens(addActionRow(page,
                           m_backups,
                           "qaflSettingsEmergencySheet",
                           QStringLiteral("document-export"),
                           Text::tr("Emergency sheet"),
                           Text::tr("One printed page for someone you trust.")),
              "actionEmergencySheet");
        finalizeSection(m_backups);
    }

    void SettingsController::addSavingSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents)
    {
        const auto check = [=](const char* name) { return findWidget<QCheckBox>(generalContents, name, generalWidget); };
        auto saving = addSection(page, Text::tr("The vault's file"), "qaflSectionVaults");
        addSwitch(page,
                  saving,
                  check("autoReloadOnChangeCheckBox"),
                  Text::tr("Take changes from other devices"),
                  Text::tr("When the file changes, Qafl reads it again and merges. Nothing is overwritten."));
        if (auto* beforeLocking = check("autoSaveOnExitCheckBox")) {
            const auto text = Text::tr("Whatever is not saved yet.");
            addSwitch(page, saving, beforeLocking, Text::tr("Save before locking"), text);
            // KeePassXC rests this one while every change is saved at once. Say why instead of only greying it.
            auto* atOnce = check("autoSaveAfterEveryChangeCheckBox");
            auto* detail = beforeLocking->parentWidget()->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
            const auto say = [=] {
                detail->setText(atOnce->isChecked() ? Text::tr("Not needed while changes are saved at once.") : text);
            };
            say();
            connect(atOnce, &QCheckBox::toggled, detail, say);
        }
        opens(addActionRow(page,
                           saving,
                           "qaflPowerVaultSettings",
                           QStringLiteral("database-settings"),
                           Text::tr("Vault settings"),
                           Text::tr("Its name, master password and encryption.")),
              "actionDatabaseSettings");
        finalizeSection(saving);
    }

    // Copies the backup beside itself and opens the copy, so that neither the vault nor the backup changes.
    void SettingsController::openBackupCopy(const QString& backup)
    {
#ifdef KPXC_FEATURE_NETWORK
        const auto copy = Cloud::BackupNames::restoredCopyPath(backup);
        // Off the main thread: a backup on a slow or synced drive can take a while.
        auto* watcher = new QFutureWatcher<bool>(this);
        connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, copy] {
            watcher->deleteLater();
            auto* window = qobject_cast<MainWindow*>(m_dialog->window());
            if (!watcher->result()) {
                QMessageBox::warning(m_dialog,
                                     Text::tr("Open a copy"),
                                     Text::tr("Could not copy the backup. Check that the vault's folder "
                                              "allows saving and has free space."));
            } else if (window) {
                leave();
                window->openDatabase(copy);
            }
        });
        watcher->setFuture(QtConcurrent::run([backup, copy] { return QFile::copy(backup, copy); }));
#else
        Q_UNUSED(backup)
#endif
    }

    void SettingsController::showBackups(const QVector<BackupFile>& backups)
    {
        for (int i = 0; i < m_backupRows.size(); ++i) {
            auto* row = m_backupRows.at(i).data();
            const bool used = i < backups.size();
            if (used) {
                const auto& backup = backups.at(i);
                row->setWords(formatDateTime(backup.time),
                              isolateLtr(QFileInfo(backup.path).fileName()) + QStringLiteral(" · ")
                                  + fileSize(backup.bytes));
                row->setProperty("qaflBackup", backup.path);
            }
            setRowShown(row, used);
        }
        setRowShown(m_noBackups, backups.isEmpty());
    }

    // Looks for backups off the main thread and shows the newest ones when the search is done.
    void SettingsController::refreshBackupsAsync()
    {
        if (!m_noBackups) {
            return;
        }
        const auto* window = qobject_cast<MainWindow*>(m_dialog->window());
        auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
        const auto* open = tabs ? tabs->currentDatabaseWidget() : nullptr;
        const auto vault = open && open->database() ? open->database()->filePath() : QString();
        auto* none = static_cast<ListRow*>(m_noBackups.data());
        const auto generation = ++m_backupScanGen;
        if (vault.isEmpty()) {
            none->setWords(Text::tr("No open vault"), Text::tr("Open a vault to see its backups."));
            showBackups({});
            return;
        }
        none->setWords(Text::tr("No backups yet"), Text::tr("The first one is made with the next save."));
#ifdef KPXC_FEATURE_NETWORK
        const auto pattern = config()->get(Config::BackupFilePathPattern).toString();
        auto* watcher = new QFutureWatcher<QVector<BackupFile>>(this);
        connect(watcher, &QFutureWatcher<QVector<BackupFile>>::finished, this, [this, watcher, generation] {
            watcher->deleteLater();
            if (generation == m_backupScanGen) {
                showBackups(watcher->result());
            }
        });
        watcher->setFuture(QtConcurrent::run([vault, pattern] {
            QVector<BackupFile> newest;
            const auto found =
                Cloud::BackupNames::findBackups(vault, Tools::substituteBackupFilePath(pattern, vault));
            for (const auto& file : found.mid(0, MostBackups)) {
                newest.append({file.absoluteFilePath(), file.lastModified(), file.size()});
            }
            return newest;
        }));
#endif
    }
} // namespace Qafl::SettingsPages::detail
