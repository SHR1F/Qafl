/*
 * Copyright (C) 2026 KeePassXC Team <team@keepassxc.org>
 * Copyright (C) 2010 Felix Geyer <debfx@fobos.de>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 or (at your option)
 * version 3 of the License.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "DatabaseWidget.h"

#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDesktopServices>
#include <QHostInfo>
#include <QInputDialog>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QProcess>
#include <QScopeGuard>
#include <QSplitter>
#include <QTextDocumentFragment>
#include <QTextEdit>

#include "autotype/AutoType.h"
#include "core/EntrySearcher.h"
#include "core/Merger.h"
#include "core/Tools.h"
#include "gui/Clipboard.h"
#include "gui/CloneDialog.h"
#include "gui/DatabaseOpenDialog.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/FileDialog.h"
#include "gui/GuiTools.h"
#include "gui/MainWindow.h"
#include "gui/MergeDialog.h"
#include "gui/MessageBox.h"
#include "gui/TotpDialog.h"
#include "gui/TotpExportSettingsDialog.h"
#include "gui/TotpSetupDialog.h"
#include "gui/dbsettings/DatabaseSettingsDialog.h"
#include "gui/entry/EntryView.h"
#include "gui/group/EditGroupWidget.h"
#include "gui/group/GroupView.h"
#include "gui/reports/ReportsDialog.h"
#include "gui/qafl/shell/QaflLayout.h" // QAFL-HOOK: Qafl layout
#include "gui/styles/qafl/QaflMotion.h" // QAFL-HOOK: recycle undo toast
#include "gui/qafl/home/QaflNewItem.h" // QAFL-HOOK: New item template
#include "gui/qafl/entry/QaflEdit.h" // QAFL-HOOK: declare the in-place editor
#include "gui/qafl/entry/QaflFolder.h" // QAFL-HOOK: a folder is edited in a small window
#include "gui/qafl/onboarding/QaflOnboarding.h" // QAFL-HOOK: card list empty state
#include "gui/styles/qafl/QaflPalette.h" // QAFL-HOOK: gate the empty state on the Qafl theme
#include "gui/styles/qafl/QaflTrace.h" // QAFL-HOOK: search/unlock trace scopes
#include "gui/qafl/settings/QaflSettings.h" // QAFL-HOOK: respect UnlockPreset on vault close
#include "gui/qafl/shell/QaflShell.h" // QAFL-HOOK: restore the sidebar view when search is cleared
#include "gui/tag/TagView.h"
#include "gui/widgets/ElidedLabel.h"
#include "keeshare/KeeShare.h"
#include "keys/CompositeKey.h"
#include "quickunlock/QuickUnlockInterface.h"
#include "remote/RemoteHandler.h"
#include "remote/RemoteSettings.h"

#include <botan/mem_ops.h>

#ifdef KPXC_FEATURE_NETWORK
#include "cloud/CloudSyncManager.h" // QAFL-HOOK: zero-knowledge cloud sync lifecycle
#include "gui/IconDownloaderDialog.h"
#endif

#ifdef KPXC_FEATURE_SSHAGENT
#include "sshagent/SSHAgent.h"
#endif

#ifdef KPXC_FEATURE_BROWSER
#include "gui/passkeys/PasskeyImporter.h"
#endif

namespace
{
    // An already-initialized vault never shows the locked screen, and the Qafl preview
    // card expects these two widgets to have been built during member initialization
    // (building them later in the constructor body makes its layout observers loop in
    // a standalone DatabaseWidget). Locked vaults build them lazily instead.
    EntryPreviewWidget* createInitializedPreview(const QSharedPointer<Database>& db, QWidget* parent)
    {
        return db && db->isInitialized() ? new EntryPreviewWidget(parent) : nullptr;
    }

    DatabaseSettingsDialog* createInitializedDatabaseSettings(const QSharedPointer<Database>& db, QWidget* parent)
    {
        return db && db->isInitialized() ? new DatabaseSettingsDialog(parent) : nullptr;
    }
} // namespace

DatabaseWidget::DatabaseWidget(QSharedPointer<Database> db, QWidget* parent)
    : QStackedWidget(parent)
    , m_db(std::move(db))
    , m_mainWidget(new QWidget(this))
    , m_mainSplitter(new QSplitter(m_mainWidget))
    , m_groupSplitter(new QSplitter(this))
    , m_messageWidget(new MessageWidget(this))
    , m_saveMessageWidget(new MessageWidget(this))
    , m_helloSetupBanner(new MessageWidget(this))
    , m_previewView(createInitializedPreview(m_db, this))
    , m_previewSplitter(new QSplitter(m_mainWidget))
    , m_searchingLabel(new QLabel(this))
    , m_shareLabel(new ElidedLabel(this))
    , m_databaseSettingDialog(createInitializedDatabaseSettings(m_db, this))
    , m_databaseOpenWidget(new DatabaseOpenWidget(this))
    , m_groupView(new GroupView(m_db.data(), this))
    , m_tagView(new TagView(this))
    , m_remoteSettings(new RemoteSettings(m_db, this))
    , m_entrySearcher(new EntrySearcher(false))
{
    Q_ASSERT(m_db);

    // Read public headers if the database hasn't been opened yet
    if (!m_db->isInitialized()) {
        m_db->open(nullptr);
    }

    m_messageWidget->setHidden(true);
    m_saveMessageWidget->setObjectName("databaseSaveMessage");
    m_saveMessageWidget->setCloseButtonVisible(true);
    m_saveMessageWidget->setHidden(true);

    auto* retry = new QAction(tr("Retry save"), m_saveMessageWidget);
    connect(retry, &QAction::triggered, this, [this] { save(); });
    m_saveMessageWidget->addAction(retry);
    auto* saveCopy = new QAction(tr("Save a copy elsewhere…"), m_saveMessageWidget);
    connect(saveCopy, &QAction::triggered, this, [this] { saveBackup(); });
    m_saveMessageWidget->addAction(saveCopy);

    m_helloSetupBanner->setObjectName("qaflHelloSetupBanner");
    m_helloSetupBanner->setCloseButtonVisible(true);
    m_helloSetupBanner->setWordWrap(true);
    m_helloSetupBanner->setAnimate(false);
    m_helloSetupBanner->setHidden(true);
#if defined(Q_OS_MACOS)
    m_helloSetupAction = new QAction(tr("Set up Touch ID"), m_helloSetupBanner);
#elif defined(Q_OS_WIN)
    m_helloSetupAction = new QAction(tr("Set up Windows Hello"), m_helloSetupBanner);
#else
    m_helloSetupAction = new QAction(tr("Set up Quick Unlock"), m_helloSetupBanner);
#endif
    m_helloSetupAction->setObjectName("qaflHelloSetupAction");
    connect(m_helloSetupAction, &QAction::triggered, this, [this] { startQuickUnlockSetup(); });
    m_helloSetupBanner->addAction(m_helloSetupAction);

    auto mainLayout = new QVBoxLayout();
    mainLayout->addWidget(m_messageWidget);
    auto hbox = new QHBoxLayout();
    mainLayout->addLayout(hbox);
    hbox->addWidget(m_mainSplitter);
    m_mainWidget->setLayout(mainLayout);

    // Setup searches and tags view and place under groups
    m_tagView->setObjectName("tagView");
    m_tagView->setDatabase(m_db);
    connect(m_tagView, SIGNAL(activated(QModelIndex)), this, SLOT(filterByTag()));
    connect(m_tagView, SIGNAL(clicked(QModelIndex)), this, SLOT(filterByTag()));

    auto tagsWidget = new QWidget();
    auto tagsLayout = new QVBoxLayout();
    auto tagsTitle = new QLabel(tr("Searches and Tags"));
    tagsTitle->setProperty("title", true);
    tagsWidget->setObjectName("tagWidget");
    tagsWidget->setLayout(tagsLayout);
    tagsLayout->addWidget(tagsTitle);
    tagsLayout->addWidget(m_tagView);
    tagsLayout->setContentsMargins(0, 0, 0, 0);

    m_groupSplitter->setOrientation(Qt::Vertical);
    m_groupSplitter->setChildrenCollapsible(true);
    m_groupSplitter->addWidget(m_groupView);
    m_groupSplitter->addWidget(tagsWidget);
    m_groupSplitter->setStretchFactor(0, 100);
    m_groupSplitter->setStretchFactor(1, 0);
    m_groupSplitter->setSizes({1, 1});
    // Initial visibility based on config value
    m_groupSplitter->setVisible(!config()->get(Config::GUI_HideGroupPanel).toBool());

    auto rightHandSideWidget = new QWidget(m_mainSplitter);
    auto rightHandSideVBox = new QVBoxLayout();
    rightHandSideVBox->setContentsMargins(0, 0, 0, 0);
    rightHandSideVBox->addWidget(m_searchingLabel);
    rightHandSideVBox->addWidget(m_shareLabel);
    rightHandSideVBox->addWidget(m_previewSplitter);
    rightHandSideWidget->setLayout(rightHandSideVBox);
    m_entryView = new EntryView(rightHandSideWidget);

    m_mainSplitter->setChildrenCollapsible(false);
    m_mainSplitter->addWidget(m_groupSplitter);
    m_mainSplitter->addWidget(rightHandSideWidget);
    m_mainSplitter->setStretchFactor(0, 0);
    m_mainSplitter->setStretchFactor(1, 100);
    m_mainSplitter->setSizes({1, 1});

    m_previewSplitter->setOrientation(Qt::Vertical);
    m_previewSplitter->setChildrenCollapsible(true);

    m_groupView->setObjectName("groupView");
    m_groupView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_groupView, SIGNAL(customContextMenuRequested(QPoint)), SLOT(emitGroupContextMenuRequested(QPoint)));

    m_entryView->setObjectName("entryView");
    m_entryView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_entryView->displayGroup(m_db->rootGroup());
    connect(m_entryView, SIGNAL(customContextMenuRequested(QPoint)), SLOT(emitEntryContextMenuRequested(QPoint)));

    // Add a notification for when we are searching
    m_searchingLabel->setObjectName("SearchBanner");
    m_searchingLabel->setText(tr("Searching…"));
    m_searchingLabel->setAlignment(Qt::AlignCenter);
    m_searchingLabel->setVisible(false);
    if (Qafl::isActive()) Qafl::Onboarding::installEmptyState(this, m_entryView, m_searchingLabel); // QAFL-HOOK: display empty vault, group, and search states

    m_shareLabel->setObjectName("KeeShareBanner");
    m_shareLabel->setRawText(tr("Shared group…"));
    m_shareLabel->setAlignment(Qt::AlignCenter);
    m_shareLabel->setVisible(false);

    m_previewSplitter->addWidget(m_entryView);
    if (m_db->isInitialized()) {
        // An already-unlocked vault never shows the locked screen, and the Qafl layout
        // polish below expects the preview in the splitter, so build it now.
        previewWidget();
    }
    Qafl::Layout::polishDatabaseWidget(m_mainSplitter, m_groupSplitter, m_previewSplitter, m_groupView, m_tagView, tagsTitle, m_entryView, mainLayout, hbox, m_messageWidget); // QAFL-HOOK: Qafl layout
    mainLayout->insertWidget(0, m_helloSetupBanner);
    mainLayout->insertWidget(0, m_saveMessageWidget);

    m_databaseOpenWidget->setObjectName("databaseOpenWidget");

    // Cheap placeholders keep the stacked pages at their original indices until the
    // real widgets are built on first use (see the lazy accessors below).
    m_editEntryPlaceholder = new QWidget(this);
    m_editGroupPlaceholder = new QWidget(this);
    m_reportsPlaceholder = new QWidget(this);
    m_databaseSettingsPlaceholder = new QWidget(this);
    m_historyEditEntryPlaceholder = new QWidget(this);

    addChildWidget(m_mainWidget);
    addChildWidget(m_editEntryPlaceholder);
    addChildWidget(m_editGroupPlaceholder);
    addChildWidget(m_reportsPlaceholder);
    addChildWidget(m_databaseSettingsPlaceholder);
    addChildWidget(m_historyEditEntryPlaceholder);
    addChildWidget(m_databaseOpenWidget);

    // clang-format off
    connect(m_mainSplitter, SIGNAL(splitterMoved(int,int)), SIGNAL(splitterSizesChanged()));
    connect(m_groupSplitter, SIGNAL(splitterMoved(int,int)), SIGNAL(splitterSizesChanged()));
    connect(m_previewSplitter, SIGNAL(splitterMoved(int,int)), SIGNAL(splitterSizesChanged()));
    connect(m_entryView, SIGNAL(viewStateChanged()), SIGNAL(entryViewStateChanged()));
    connect(m_groupView, SIGNAL(groupSelectionChanged()), SLOT(onGroupChanged()));
    connect(m_entryView, SIGNAL(entryActivated(Entry*,EntryModel::ModelColumn)),
        SLOT(entryActivationSignalReceived(Entry*,EntryModel::ModelColumn)));
    connect(m_entryView, SIGNAL(entrySelectionChanged(Entry*)), SLOT(onEntryChanged(Entry*)));
    connect(m_databaseOpenWidget, SIGNAL(dialogFinished(bool)), SLOT(loadDatabase(bool)));
    connect(this, SIGNAL(currentChanged(int)), SLOT(emitCurrentModeChanged()));
    connect(this, SIGNAL(requestGlobalAutoType(const QString&)), parent, SLOT(performGlobalAutoType(const QString&)));
    connect(config(), &Config::changed, this, &DatabaseWidget::onConfigChanged);
    connect(&Qafl::Settings::changes(), &Qafl::Settings::Changes::unlockPresetChanged, this, [this] {
        if (Qafl::isActive() && Qafl::Settings::unlockPreset() == Qafl::Settings::UnlockPreset::Strict) {
            dismissQuickUnlockSetup();
        }
    });
    // clang-format on

    connectDatabaseSignals();

    m_blockAutoSave = false;
    m_reloading = false;

    m_autosaveTimer = new QTimer(this);
    m_autosaveTimer->setSingleShot(true);
    connect(m_autosaveTimer, SIGNAL(timeout()), this, SLOT(onAutosaveDelayTimeout()));

    m_searchLimitGroup = config()->get(Config::SearchLimitGroup).toBool();

    // We need to reregister the database to allow exports
    // from a newly created database
    KeeShare::instance()->connectDatabase(m_db, {});

    if (m_db->isInitialized()) {
        switchToMainView();
#ifdef KPXC_FEATURE_NETWORK
        attachCloudSync(); // QAFL-HOOK: attach cloud sync if a profile is configured for this vault
#endif
    } else {
        switchToOpenDatabase();
    }
#ifdef KPXC_FEATURE_NETWORK
    connect(Qafl::Cloud::CloudSyncManager::instance(),
            &Qafl::Cloud::CloudSyncManager::profileChanged,
            this,
            [this](const QString& changedPath) {
                if (!m_db || m_db->filePath().isEmpty() || isLocked()) {
                    return;
                }
                const QString current = QDir::fromNativeSeparators(QFileInfo(m_db->filePath()).absoluteFilePath());
                const QString target = QDir::fromNativeSeparators(QFileInfo(changedPath).absoluteFilePath());
                if (current.compare(target, Qt::CaseInsensitive) == 0) {
                    detachCloudSync();
                    attachCloudSync();
                }
            });
#endif
}

DatabaseWidget::DatabaseWidget(const QString& filePath, QWidget* parent)
    : DatabaseWidget(QSharedPointer<Database>::create(filePath), parent)
{
}

DatabaseWidget::~DatabaseWidget()
{
    dismissQuickUnlockSetup();
#ifdef KPXC_FEATURE_NETWORK
    detachCloudSync(); // QAFL-HOOK: stop background sync before clearing database
#endif
    // Trigger any Database deletion related signals manually by
    // explicitly clearing the Database pointer, instead of leaving it to ~QSharedPointer.
    // QSharedPointer may behave differently depending on whether it is cleared by the `clear` method
    // or by its destructor. In the latter case, the ref counter may not be correctly maintained
    // if a copy of the QSharedPointer is created in any slots activated by the Database destructor.
    // More details: https://github.com/keepassxreboot/keepassxc/issues/6393.
    disconnect(m_db.data(), nullptr, this, nullptr);
    m_db.clear();
}

QSharedPointer<Database> DatabaseWidget::database() const
{
    return m_db;
}

void DatabaseWidget::insertLazyWidget(QWidget* widget, QWidget* placeholder)
{
    const int index = indexOf(placeholder);
    if (index < 0) {
        addChildWidget(widget);
        return;
    }
    removeWidget(placeholder);
    delete placeholder;
    widget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    insertWidget(index, widget);
    adjustSize();
}

EditEntryWidget* DatabaseWidget::editEntryWidget() // QAFL-HOOK: lazy m_editEntryWidget for cold start
{
    if (m_editEntryWidget) {
        return m_editEntryWidget;
    }
    const Qafl::Trace::Scope trace("cold-dbw-edit-entry");
    m_editEntryWidget = new EditEntryWidget(this);
    m_editEntryWidget->setObjectName("editEntryWidget");
    insertLazyWidget(m_editEntryWidget, m_editEntryPlaceholder);
    connect(m_editEntryWidget, &EditEntryWidget::editFinished, this, &DatabaseWidget::switchToMainView);
    connect(m_editEntryWidget, &EditEntryWidget::historyEntryActivated, this, &DatabaseWidget::switchToHistoryView);
    return m_editEntryWidget;
}

EditEntryWidget* DatabaseWidget::historyEditEntryWidget() // QAFL-HOOK: lazy m_historyEditEntryWidget for cold start
{
    if (m_historyEditEntryWidget) {
        return m_historyEditEntryWidget;
    }
    const Qafl::Trace::Scope trace("cold-dbw-history-edit-entry");
    m_historyEditEntryWidget = new EditEntryWidget(this);
    m_historyEditEntryWidget->setObjectName("editEntryHistoryWidget");
    insertLazyWidget(m_historyEditEntryWidget, m_historyEditEntryPlaceholder);
    connect(m_historyEditEntryWidget, &EditEntryWidget::editFinished, this, &DatabaseWidget::switchBackToEntryEdit);
    return m_historyEditEntryWidget;
}

EditGroupWidget* DatabaseWidget::editGroupWidget() // QAFL-HOOK: lazy m_editGroupWidget for cold start
{
    if (m_editGroupWidget) {
        return m_editGroupWidget;
    }
    const Qafl::Trace::Scope trace("cold-dbw-edit-group");
    m_editGroupWidget = new EditGroupWidget(this);
    m_editGroupWidget->setObjectName("editGroupWidget");
    insertLazyWidget(m_editGroupWidget, m_editGroupPlaceholder);
    connect(m_editGroupWidget, &EditGroupWidget::editFinished, this, &DatabaseWidget::switchToMainView);
    return m_editGroupWidget;
}

EntryPreviewWidget* DatabaseWidget::previewWidget() // QAFL-HOOK: lazy m_previewView for cold start
{
    if (m_previewView && m_previewInserted) {
        return m_previewView;
    }
    if (!m_previewView) {
        const Qafl::Trace::Scope trace("cold-dbw-preview");
        m_previewView = new EntryPreviewWidget(this);
    }
    m_previewView->setObjectName("previewWidget");
    m_previewView->hide();
    m_previewSplitter->insertWidget(1, m_previewView);
    m_previewSplitter->setStretchFactor(0, 100);
    m_previewSplitter->setStretchFactor(1, 0);
    m_previewSplitter->setSizes({1, 1});
    connect(this, &DatabaseWidget::currentModeChanged, m_previewView, &EntryPreviewWidget::setDatabaseMode);
    connect(m_previewView, &EntryPreviewWidget::entryUrlActivated, this, &DatabaseWidget::openUrlForEntry);
    connect(m_previewView, &EntryPreviewWidget::copyTextRequested, this, &DatabaseWidget::setClipboardTextAndMinimize);
    connect(m_groupView, &GroupView::groupFocused, this, [this] {
        if (!Qafl::isActive() || (!Qafl::Edit::isEditing(this) && !currentSelectedEntry())) {
            m_previewView->setGroup(currentGroup());
        }
    }); // QAFL-HOOK: keep the editor and the chosen item when the folder tree receives focus
    m_previewInserted = true;
    if (currentWidget()) {
        m_previewView->setDatabaseMode(currentMode());
    }
    return m_previewView;
}

ReportsDialog* DatabaseWidget::reportsDialog() // QAFL-HOOK: lazy m_reportsDialog for cold start
{
    if (m_reportsDialog) {
        return m_reportsDialog;
    }
    const Qafl::Trace::Scope trace("cold-dbw-reports");
    m_reportsDialog = new ReportsDialog(this);
    m_reportsDialog->setObjectName("reportsDialog");
    insertLazyWidget(m_reportsDialog, m_reportsPlaceholder);
    connect(m_reportsDialog, &ReportsDialog::editFinished, this, &DatabaseWidget::switchToMainView);
    return m_reportsDialog;
}

DatabaseSettingsDialog*
DatabaseWidget::databaseSettingsDialog() // QAFL-HOOK: lazy m_databaseSettingDialog for cold start
{
    if (m_databaseSettingDialog && m_databaseSettingsInserted) {
        return m_databaseSettingDialog;
    }
    if (!m_databaseSettingDialog) {
        const Qafl::Trace::Scope trace("cold-dbw-dbsettings");
        m_databaseSettingDialog = new DatabaseSettingsDialog(this);
    }
    m_databaseSettingDialog->setObjectName("databaseSettingsDialog");
    insertLazyWidget(m_databaseSettingDialog, m_databaseSettingsPlaceholder);
    connect(m_databaseSettingDialog, &DatabaseSettingsDialog::editFinished, this, [this](bool accepted) {
        if (accepted && m_db->keySavePending()) {
            QString error;
            const bool ok = m_db->flushKeyChange(saveAction(), backupFilePath(m_db->filePath()), &error);
            if (!ok) {
                switchToMainView(false);
                showMessage(tr("Writing the database failed: %1").arg(error),
                            MessageWidget::Error,
                            true,
                            MessageWidget::LongAutoHideTimeout);
                return;
            }
            // The synchronous flush marks the database clean before the delayed databaseModified signal fires,
            // so pick up remote-sync settings edited in the same dialog here.
            refreshRemoteSettings();
        }
        switchToMainView(accepted);
    });
    m_databaseSettingsInserted = true;
    return m_databaseSettingDialog;
}

DatabaseWidget::Mode DatabaseWidget::currentMode() const
{
    auto mode = Mode::None;
    auto widget = currentWidget();
    if (!widget) {
        return mode;
    }
    if (widget == m_mainWidget) {
        mode = Mode::ViewMode;
    } else if (widget == m_databaseOpenWidget) {
        mode = Mode::LockedMode;
    } else if (widget == m_reportsDialog) {
        mode = Mode::ReportsMode;
    } else if (widget == m_databaseSettingDialog) {
        mode = Mode::DatabaseSettingsMode;
    } else if (widget == m_editEntryWidget || widget == m_historyEditEntryWidget) {
        mode = Mode::EditEntryMode;
    } else if (widget == m_editGroupWidget) {
        mode = Mode::EditGroupMode;
    } else {
        // We are missing a condition if we reach here
        Q_ASSERT(false);
    }

    return mode;
}

bool DatabaseWidget::isLocked() const
{
    return currentMode() == Mode::LockedMode;
}

bool DatabaseWidget::isSaving() const
{
    return m_db->isSaving();
}

bool DatabaseWidget::isSorted() const
{
    return m_entryView->isSorted();
}

bool DatabaseWidget::isSearchActive() const
{
    return m_entryView->inSearchMode();
}

bool DatabaseWidget::isEntryViewActive() const
{
    return currentWidget() == m_mainWidget;
}

bool DatabaseWidget::isEntryEditActive() const
{
    if (Qafl::isActive() && Qafl::Edit::isEditing(this)) return true; // QAFL-HOOK: report the in-place editor
    return m_editEntryWidget && currentWidget() == m_editEntryWidget;
}

bool DatabaseWidget::isGroupEditActive() const
{
    return m_editGroupWidget && currentWidget() == m_editGroupWidget;
}

bool DatabaseWidget::isEditWidgetModified() const
{
    if (Qafl::isActive() && Qafl::Edit::isEditing(this)) return Qafl::Edit::isModified(this); // QAFL-HOOK: include in-place edits in the upstream lock prompt
    if (m_editEntryWidget && currentWidget() == m_editEntryWidget) {
        return m_editEntryWidget->isModified();
    } else if (m_editGroupWidget && currentWidget() == m_editGroupWidget) {
        return m_editGroupWidget->isModified();
    }
    return false;
}

QString DatabaseWidget::displayName() const
{
    if (!m_db) {
        return {};
    }

    auto displayName = m_db->metadata()->name();
    if (!m_db->filePath().isEmpty()) {
        if (displayName.isEmpty()) {
            displayName = displayFileName();
        }
    } else {
        if (displayName.isEmpty()) {
            displayName = tr("New Database");
        } else {
            displayName = tr("%1 [New Database]", "Database tab name modifier").arg(displayName);
        }
    }

    return displayName;
}

QString DatabaseWidget::displayFileName() const
{
    if (m_db) {
        QFileInfo fileinfo(m_db->filePath());
        return fileinfo.fileName();
    }
    return {};
}

QString DatabaseWidget::displayFilePath() const
{
    if (m_db) {
        return m_db->canonicalFilePath();
    }
    return {};
}

QHash<Config::ConfigKey, QList<int>> DatabaseWidget::splitterSizes() const
{
    return {{Config::GUI_SplitterState, m_mainSplitter->sizes()},
            {Config::GUI_PreviewSplitterState, Qafl::Layout::previewSplitterSizes(m_previewSplitter)}, // QAFL-HOOK: persist preview height
            {Config::GUI_GroupSplitterState, m_groupSplitter->sizes()}};
}

void DatabaseWidget::setSplitterSizes(const QHash<Config::ConfigKey, QList<int>>& sizes)
{
    // Set the splitter sizes, if the size is invalid set a default ratio based on this widget size
    for (auto itr = sizes.constBegin(); itr != sizes.constEnd(); ++itr) {
        auto value = itr.value();
        Qafl::Layout::prepareSplitterSizes(itr.key(), value, m_mainSplitter, m_previewSplitter); // QAFL-HOOK: Qafl splitter defaults
        switch (itr.key()) {
        case Config::GUI_SplitterState:
            if (value.size() < 2) {
                value = QList({static_cast<int>(width() * 0.25), static_cast<int>(width() * 0.75)});
            }
            m_mainSplitter->setSizes(value);
            break;
        case Config::GUI_PreviewSplitterState:
            if (value.size() < 2) {
                value = QList({static_cast<int>(height() * 0.8), static_cast<int>(height() * 0.2)});
            }
            m_previewSplitter->setSizes(value);
            break;
        case Config::GUI_GroupSplitterState:
            if (value.size() < 2) {
                value = QList({static_cast<int>(height() * 0.6), static_cast<int>(height() * 0.4)});
            }
            Qafl::Layout::restoreGroupSplitterSizes(m_groupSplitter, value); // QAFL-HOOK: let Qafl size the tags section
            break;
        default:
            break;
        }
    }
}

void DatabaseWidget::onConfigChanged(Config::ConfigKey key)
{
    if (key == Config::GUI_HideGroupPanel) {
        // Toggle the group splitter visibility and reset the size
        m_groupSplitter->setVisible(!config()->get(Config::GUI_HideGroupPanel).toBool());
        setSplitterSizes({{Config::GUI_SplitterState, QList<int>({})}});
    } else if (key == Config::Security_QuickUnlock && !config()->get(Config::Security_QuickUnlock).toBool()) {
        dismissQuickUnlockSetup();
    }
}

void DatabaseWidget::setSearchStringForAutoType(const QString& search)
{
    m_searchStringForAutoType = search;
}

/**
 * Get current view state of entry view
 */
QByteArray DatabaseWidget::entryViewState() const
{
    return m_entryView->viewState();
}

/**
 * Set view state of entry view
 */
bool DatabaseWidget::setEntryViewState(const QByteArray& state) const
{
    return m_entryView->setViewState(state);
}

void DatabaseWidget::clearAllWidgets()
{
    dismissQuickUnlockSetup();
    if (m_editEntryWidget) {
        m_editEntryWidget->clear();
    }
    if (m_historyEditEntryWidget) {
        m_historyEditEntryWidget->clear();
    }
    if (m_editGroupWidget) {
        m_editGroupWidget->clear();
    }
    if (m_previewView) {
        m_previewView->clear();
    }
}

void DatabaseWidget::emitCurrentModeChanged()
{
    emit currentModeChanged(currentMode());
    if (m_conflictPending && isEntryViewActive()) {
        QMetaObject::invokeMethod(this, [this] {
            if (m_conflictPending && m_saveState == SaveState::Conflict) {
                reloadDatabaseFile(true);
            }
        }, Qt::QueuedConnection);
    }
}

void DatabaseWidget::createEntry()
{
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before creating an item
    Q_ASSERT(m_groupView->currentGroup());
    if (!m_groupView->currentGroup()) {
        return;
    }

    m_newEntry.reset(new Entry());

    m_newEntry->setUuid(QUuid::createUuid());
    m_newEntry->setUsername(m_db->metadata()->defaultUserName());
    m_newParent = m_groupView->currentGroup();
    m_newParent->applyGroupIconOnCreateTo(m_newEntry.data());
    Qafl::NewItem::applyPending(m_newEntry.data()); // QAFL-HOOK: apply New item template
    switchToEntryEdit(m_newEntry.data(), true);
}

void DatabaseWidget::replaceDatabase(QSharedPointer<Database> db)
{
    Q_ASSERT(!isEntryEditActive() && !isGroupEditActive());

    // Save off new parent UUID which will be valid when creating a new entry
    QUuid newParentUuid;
    if (m_newParent) {
        newParentUuid = m_newParent->uuid();
    }

    // TODO: instead of increasing the ref count temporarily, there should be a clean
    // break from the old database. Without this crashes occur due to the change
    // signals triggering dangling pointers.
    auto oldDb = m_db;
    disconnect(oldDb.data(), nullptr, this, nullptr);
    m_autosaveTimer->stop();
    m_saveMessageWidget->hideMessage();
    m_saveState = SaveState::Saved;
    m_conflictPending = false;
    m_db = std::move(db);
    connectDatabaseSignals();
    m_groupView->changeDatabase(m_db);
    m_tagView->setDatabase(m_db);
    m_remoteSettings->setDatabase(m_db);

    // Restore the new parent group pointer, if not found default to the root group
    // this prevents data loss when merging a database while creating a new entry
    if (!newParentUuid.isNull()) {
        m_newParent = m_db->rootGroup()->findGroupByUuid(newParentUuid);
        if (!m_newParent) {
            m_newParent = m_db->rootGroup();
        }
    }

    emit databaseReplaced(oldDb, m_db);

    KeeShare::instance()->connectDatabase(m_db, oldDb);

    oldDb->releaseData();
}

void DatabaseWidget::cloneEntry()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return;
    }

    auto cloneDialog = new CloneDialog(this, m_db.data(), currentEntry);
    connect(cloneDialog, &CloneDialog::entryCloned, this, [this](auto entry) {
        refreshSearch();
        m_entryView->setCurrentEntry(entry);
    });

    cloneDialog->show();
}

void DatabaseWidget::showTotp()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return;
    }

    auto totpDialog = new TotpDialog(this, currentEntry);
    connect(this, &DatabaseWidget::databaseLockRequested, totpDialog, &TotpDialog::close);
    totpDialog->open();
}

void DatabaseWidget::copyTotp()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return;
    }

    // If the entry has no TOTP set, open the setup dialog first
    if (!currentEntry->hasValidTotp()) {
        setupTotp();
        return;
    }

    setClipboardTextAndMinimize(currentEntry->totp());
}

void DatabaseWidget::setupTotp()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return;
    }

    auto setupTotpDialog = new TotpSetupDialog(this, currentEntry);
    connect(setupTotpDialog, SIGNAL(totpUpdated()), SIGNAL(entrySelectionChanged()));
    if (m_editEntryWidget && currentWidget() == m_editEntryWidget) {
        // Entry is being edited, tell it when we are finished updating TOTP
        connect(setupTotpDialog, SIGNAL(totpUpdated()), editEntryWidget(), SLOT(updateTotp()));
    }
    connect(this, &DatabaseWidget::databaseLockRequested, setupTotpDialog, &TotpSetupDialog::close);
    setupTotpDialog->open();
}

void DatabaseWidget::expireSelectedEntries()
{
    const QModelIndexList selected = m_entryView->selectionModel()->selectedRows();
    for (const auto& index : selected) {
        auto entry = m_entryView->entryFromIndex(index);
        if (entry) {
            entry->expireNow();
        }
    }
}

void DatabaseWidget::deleteSelectedEntries()
{
    // Prevent deletion when a modal dialog (e.g., file save dialog) is active
    if (QApplication::activeModalWidget()) {
        return;
    }

    const QModelIndexList selected = m_entryView->selectionModel()->selectedRows();
    if (selected.isEmpty()) {
        return;
    }

    // Resolve entries from the selection model
    QList<Entry*> selectedEntries;
    for (const QModelIndex& index : selected) {
        selectedEntries.append(m_entryView->entryFromIndex(index));
    }

    deleteEntries(std::move(selectedEntries));
}

void DatabaseWidget::restoreSelectedEntries()
{
    const QModelIndexList selected = m_entryView->selectionModel()->selectedRows();
    if (selected.isEmpty()) {
        return;
    }

    // Resolve entries from the selection model
    QList<Entry*> selectedEntries;
    for (auto& index : selected) {
        selectedEntries.append(m_entryView->entryFromIndex(index));
    }

    for (auto* entry : selectedEntries) {
        if (Qafl::isActive()) { // QAFL-HOOK: restore to the original folder or the vault root
            Qafl::Layout::restoreRecycledEntry(this, entry);
        } else if (entry->previousParentGroup()) {
            entry->setGroup(entry->previousParentGroup());
        }
    }
}

void DatabaseWidget::deleteEntries(QList<Entry*> selectedEntries, bool confirm)
{
    if (selectedEntries.isEmpty()) {
        return;
    }

    // Find the index above the first entry for selection after deletion
    auto index = m_entryView->indexFromEntry(selectedEntries.first());
    index = m_entryView->indexAbove(index);

    // Confirm entry removal before moving forward
    auto recycleBin = m_db->metadata()->recycleBin();
    bool permanent = (recycleBin && recycleBin->findEntryByUuid(selectedEntries.first()->uuid()))
                     || !m_db->metadata()->recycleBinEnabled();

    if (confirm && !GuiTools::confirmDeleteEntries(this, selectedEntries, permanent)) {
        return;
    }

    QList<QPointer<Entry>> undoEntries;
    if (Qafl::isActive() && !permanent) { // QAFL-HOOK: retain guarded handles for recycle undo
        for (auto* entry : selectedEntries) {
            if (!entry->isRecycled()) {
                undoEntries.append(QPointer<Entry>(entry));
            }
        }
    }
    GuiTools::deleteEntriesResolveReferences(this, selectedEntries, permanent);

    if (!undoEntries.isEmpty() && !isLocked()) { // QAFL-HOOK: offer Undo for entries moved to the recycle bin
        undoEntries.removeIf([](const auto& entry) { return !entry || !entry->isRecycled(); });
        if (!undoEntries.isEmpty()) {
            const auto* first = undoEntries.first().data();
            const bool showTitle = undoEntries.size() == 1 && !first->title().isEmpty()
                                   && !m_db->metadata()->protectTitle()
                                   && !first->attributes()->isProtected(EntryAttributes::TitleKey);
            const auto message = showTitle
                ? tr("Moved '%1' to Recycle bin").arg(first->title())
                : tr("Moved %n item(s) to Recycle bin", nullptr, undoEntries.size());
            if (auto* toast = Qafl::Motion::showActionToast(this, message, tr("Undo"), [this, undoEntries] {
                    for (const auto& entry : undoEntries) {
                        Qafl::Layout::restoreRecycledEntry(this, entry);
                    }
                })) {
                connect(this, &DatabaseWidget::databaseLocked, toast, &QWidget::close);
                connect(this, &DatabaseWidget::databaseReplaced, toast, &QWidget::close);
            }
        }
    }

    // Select the row above the deleted entries
    if (index.isValid()) {
        m_entryView->setCurrentIndex(index);
    } else {
        m_entryView->setFirstEntryActive();
    }
}

void DatabaseWidget::setFocus(Qt::FocusReason reason)
{
    focusNextPrevChild(reason == Qt::TabFocusReason);
}

void DatabaseWidget::focusOnEntries(bool editIfFocused)
{
    if (isEntryViewActive()) {
        if (editIfFocused && m_entryView->hasFocus()) {
            switchToEntryEdit();
        } else {
            m_entryView->setFocus();
        }
    }
}

void DatabaseWidget::focusOnGroups(bool editIfFocused)
{
    if (isEntryViewActive()) {
        if (editIfFocused && m_groupView->hasFocus()) {
            switchToGroupEdit();
        } else {
            m_groupView->setFocus();
        }
    }
}

void DatabaseWidget::moveEntryUp()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        currentEntry->moveUp();
        m_entryView->setCurrentEntry(currentEntry);
    }
}

void DatabaseWidget::moveEntryDown()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        currentEntry->moveDown();
        m_entryView->setCurrentEntry(currentEntry);
    }
}

void DatabaseWidget::copyTitle()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        setClipboardTextAndMinimize(currentEntry->resolveMultiplePlaceholders(currentEntry->title()));
    }
}

void DatabaseWidget::copyUsername()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        setClipboardTextAndMinimize(currentEntry->resolveMultiplePlaceholders(currentEntry->username()));
    }
}

void DatabaseWidget::copyPassword()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        setClipboardTextAndMinimize(currentEntry->resolveMultiplePlaceholders(currentEntry->password()));
    }
}

void DatabaseWidget::copyPasswordTotp()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        setClipboardTextAndMinimize(
            currentEntry->resolveMultiplePlaceholders(currentEntry->password()).append(currentEntry->totp()));
    }
}

void DatabaseWidget::copyURL()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        setClipboardTextAndMinimize(currentEntry->resolveMultiplePlaceholders(currentEntry->url()));
    }
}

void DatabaseWidget::copyNotes()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        setClipboardTextAndMinimize(currentEntry->resolveMultiplePlaceholders(currentEntry->notes()));
    }
}

void DatabaseWidget::copyAttribute(QAction* action)
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        setClipboardTextAndMinimize(
            currentEntry->resolveMultiplePlaceholders(currentEntry->attributes()->value(action->data().toString())));
    }
}

bool DatabaseWidget::copyFocusedTextSelection()
{
    // If a focused child widget has text selected, copy that text to the clipboard
    // and return true. Otherwise, return false.

    const bool clearClipboard = config()->get(Config::Security_ClearClipboard).toBool();

    const auto plainTextEdit = qobject_cast<QPlainTextEdit*>(focusWidget());
    if (plainTextEdit && plainTextEdit->textCursor().hasSelection()) {
        clipboard()->setText(plainTextEdit->textCursor().selectedText(), clearClipboard);
        return true;
    }

    const auto label = qobject_cast<QLabel*>(focusWidget());
    if (label && label->hasSelectedText()) {
        clipboard()->setText(label->selectedText(), clearClipboard);
        return true;
    }

    const auto textEdit = qobject_cast<QTextEdit*>(focusWidget());
    if (textEdit && textEdit->textCursor().hasSelection()) {
        clipboard()->setText(textEdit->textCursor().selection().toPlainText(), clearClipboard);
        return true;
    }

    return false;
}

void DatabaseWidget::filterByTag()
{
    QStringList searchTerms;
    const auto selections = m_tagView->selectionModel()->selectedIndexes();
    for (const auto& index : selections) {
        searchTerms << index.data(Qt::UserRole).toString();
    }
    emit requestSearch(searchTerms.join(" "));
}

void DatabaseWidget::setTag(QAction* action)
{
    auto tag = action->text();
    auto state = action->isChecked();
    for (auto entry : m_entryView->selectedEntries()) {
        state ? entry->addTag(tag) : entry->removeTag(tag);
    }
}

void DatabaseWidget::showTotpKeyQrCode()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        auto totpDisplayDialog = new TotpExportSettingsDialog(this, currentEntry);
        connect(this, &DatabaseWidget::databaseLockRequested, totpDisplayDialog, &TotpExportSettingsDialog::close);
        totpDisplayDialog->open();
    }
}

void DatabaseWidget::setClipboardTextAndMinimize(const QString& text)
{
    clipboard()->setText(text);
    if (config()->get(Config::HideWindowOnCopy).toBool()) {
        if (config()->get(Config::MinimizeOnCopy).toBool()) {
            getMainWindow()->minimizeOrHide();
        } else if (config()->get(Config::DropToBackgroundOnCopy).toBool()) {
            window()->lower();
        }
    }
}

#ifdef KPXC_FEATURE_SSHAGENT
void DatabaseWidget::addToAgent()
{
    Entry* currentEntry = m_entryView->currentEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return;
    }

    KeeAgentSettings settings;
    if (!settings.fromEntry(currentEntry)) {
        return;
    }

    SSHAgent* agent = SSHAgent::instance();
    OpenSSHKey key;
    if (settings.toOpenSSHKey(currentEntry, key, true)) {
        if (!agent->addIdentity(key, settings, database()->uuid())) {
            m_messageWidget->showMessage(agent->errorString(), MessageWidget::Error);
        }
    } else {
        m_messageWidget->showMessage(settings.errorString(), MessageWidget::Error);
    }
}

void DatabaseWidget::removeFromAgent()
{
    Entry* currentEntry = m_entryView->currentEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return;
    }

    KeeAgentSettings settings;
    if (!settings.fromEntry(currentEntry)) {
        return;
    }

    SSHAgent* agent = SSHAgent::instance();
    OpenSSHKey key;
    if (settings.toOpenSSHKey(currentEntry, key, false)) {
        if (!agent->removeIdentity(key)) {
            m_messageWidget->showMessage(agent->errorString(), MessageWidget::Error);
        }
    } else {
        m_messageWidget->showMessage(settings.errorString(), MessageWidget::Error);
    }
}
#endif

void DatabaseWidget::performAutoType(const QString& sequence)
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        // Check if we need to ask for confirmation
        bool shouldAsk = config()->get(Config::Security_AutoTypeAsk).toBool();
        bool skipMainWindowConfirmation = config()->get(Config::Security_AutoTypeSkipMainWindowConfirmation).toBool();

        // Show confirmation if Security_AutoTypeAsk is true AND Security_AutoTypeSkipMainWindowConfirmation is false
        if (shouldAsk && !skipMainWindowConfirmation) {
            // TODO: Include name of previously active window in confirmation question
            if (MessageBox::question(
                    this, tr("Confirm Auto-Type"), tr("Perform Auto-Type into the previously active window?"))
                != MessageBox::Yes) {
                return;
            }
        }

        if (sequence.isEmpty()) {
            autoType()->performAutoType(currentEntry);
        } else {
            autoType()->performAutoTypeWithSequence(currentEntry, sequence);
        }
    }
}

void DatabaseWidget::performAutoTypeUsername()
{
    performAutoType(QStringLiteral("{USERNAME}"));
}

void DatabaseWidget::performAutoTypeUsernameEnter()
{
    performAutoType(QStringLiteral("{USERNAME}{ENTER}"));
}

void DatabaseWidget::performAutoTypePassword()
{
    performAutoType(QStringLiteral("{PASSWORD}"));
}

void DatabaseWidget::performAutoTypePasswordEnter()
{
    performAutoType(QStringLiteral("{PASSWORD}{ENTER}"));
}

void DatabaseWidget::performAutoTypeTOTP()
{
    performAutoType(QStringLiteral("{TOTP}"));
}

void DatabaseWidget::performAutoTypeURL()
{
    performAutoType(QStringLiteral("{URL}"));
}

void DatabaseWidget::performAutoTypeURLEnter()
{
    performAutoType(QStringLiteral("{URL}{ENTER}"));
}

void DatabaseWidget::openUrl()
{
    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        openUrlForEntry(currentEntry);
    }
}

void DatabaseWidget::downloadSelectedFavicons()
{
#ifdef KPXC_FEATURE_NETWORK
    QList<Entry*> selectedEntries;
    for (const auto& index : m_entryView->selectionModel()->selectedRows()) {
        selectedEntries.append(m_entryView->entryFromIndex(index));
    }

    // Force download even if icon already exists
    performIconDownloads(selectedEntries, true);
#endif
}

void DatabaseWidget::downloadAllFavicons()
{
#ifdef KPXC_FEATURE_NETWORK
    auto currentGroup = m_groupView->currentGroup();
    if (currentGroup) {
        performIconDownloads(currentGroup->entries());
    }
#endif
}

void DatabaseWidget::downloadFaviconInBackground(Entry* entry)
{
#ifdef KPXC_FEATURE_NETWORK
    performIconDownloads({entry}, true, true);
#else
    Q_UNUSED(entry);
#endif
}

void DatabaseWidget::performIconDownloads(const QList<Entry*>& entries, bool force, bool downloadInBackground)
{
#ifdef KPXC_FEATURE_NETWORK
    auto* iconDownloaderDialog = new IconDownloaderDialog(this);
    connect(this, SIGNAL(databaseLockRequested()), iconDownloaderDialog, SLOT(close()));

    if (downloadInBackground && entries.count() > 0) {
        iconDownloaderDialog->downloadFaviconInBackground(m_db, entries.first());
    } else {
        iconDownloaderDialog->downloadFavicons(m_db, entries, force);
    }
#else
    Q_UNUSED(entries);
    Q_UNUSED(force);
    Q_UNUSED(downloadInBackground);
#endif
}

void DatabaseWidget::openUrlForEntry(Entry* entry)
{
    Q_ASSERT(entry);
    if (!entry) {
        return;
    }

    QString cmdString = entry->resolveMultiplePlaceholders(entry->url());
    if (cmdString.startsWith("cmd://")) {
        // check if decision to execute command was stored
        bool launch = (entry->attributes()->value(EntryAttributes::RememberCmdExecAttr) == "1");

        // otherwise ask user
        if (!launch && cmdString.length() > 6) {
            QString cmdTruncated =
                entry->resolveMultiplePlaceholders(EntryPlaceholders::maskPasswordPlaceholders(entry->url()));
            cmdTruncated = cmdTruncated.mid(6);
            if (cmdTruncated.length() > 400) {
                cmdTruncated = cmdTruncated.left(400) + " […]";
            }
            QMessageBox msgbox(QMessageBox::Icon::Question,
                               tr("Execute command?"),
                               tr("Do you really want to execute the following command?<br><br>%1<br>")
                                   .arg(cmdTruncated.toHtmlEscaped()),
                               QMessageBox::Yes | QMessageBox::No,
                               this);
            msgbox.setDefaultButton(QMessageBox::No);

            auto checkbox = new QCheckBox(tr("Remember my choice"), &msgbox);
            msgbox.setCheckBox(checkbox);
            bool remember = false;
            QObject::connect(checkbox, &QCheckBox::toggled, [&](bool checked) { remember = checked; });

            int result = msgbox.exec();
            launch = (result == QMessageBox::Yes);

            if (remember) {
                entry->attributes()->set(EntryAttributes::RememberCmdExecAttr, result == QMessageBox::Yes ? "1" : "0");
            }
        }

        if (launch) {
            const QString cmd = cmdString.mid(6);
            QStringList cmdList = QProcess::splitCommand(cmd);
            if (!cmdList.isEmpty()) {
                const QString program = cmdList.takeFirst();
                QProcess::startDetached(program, cmdList);
            }

            if (config()->get(Config::MinimizeOnOpenUrl).toBool()) {
                getMainWindow()->minimizeOrHide();
            }
        }
    } else if (cmdString.startsWith("kdbx://")) {
        openDatabaseFromEntry(entry, false);
    } else {
        QUrl url = QUrl::fromUserInput(entry->resolveMultiplePlaceholders(entry->url()));
        if (!url.isEmpty()) {
#ifdef KEEPASSXC_DIST_APPIMAGE
            QProcess::execute("xdg-open", {url.toString(QUrl::FullyEncoded)});
#else
            QDesktopServices::openUrl(url);
#endif

            if (config()->get(Config::MinimizeOnOpenUrl).toBool()) {
                getMainWindow()->minimizeOrHide();
            }
        }
    }
}

Entry* DatabaseWidget::currentSelectedEntry() const
{
    if (m_editEntryWidget && currentWidget() == m_editEntryWidget) {
        return m_editEntryWidget->currentEntry();
    }

    return m_entryView->currentEntry();
}

void DatabaseWidget::createGroup()
{
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before creating a folder
    Q_ASSERT(m_groupView->currentGroup());
    if (!m_groupView->currentGroup()) {
        return;
    }

    m_newGroup.reset(new Group());
    m_newGroup->setUuid(QUuid::createUuid());
    m_newParent = m_groupView->currentGroup();
    switchToGroupEdit(m_newGroup.data(), true);
}

void DatabaseWidget::cloneGroup()
{
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before duplicating a folder
    Group* currentGroup = m_groupView->currentGroup();
    Q_ASSERT(currentGroup && canCloneCurrentGroup());
    if (!currentGroup || !canCloneCurrentGroup()) {
        return;
    }

    m_newGroup.reset(currentGroup->clone(Entry::CloneCopy, Group::CloneDefault | Group::CloneRenameTitle));
    m_newParent = currentGroup->parentGroup();
    switchToGroupEdit(m_newGroup.data(), true);
}

void DatabaseWidget::deleteGroup()
{
    // Prevent deletion when a modal dialog is active
    if (QApplication::activeModalWidget()) {
        return;
    }

    Group* currentGroup = m_groupView->currentGroup();
    Q_ASSERT(currentGroup && canDeleteCurrentGroup());
    if (!currentGroup || !canDeleteCurrentGroup()) {
        return;
    }

    auto* recycleBin = m_db->metadata()->recycleBin();
    bool inRecycleBin = recycleBin && recycleBin->findGroupByUuid(currentGroup->uuid());
    bool isRecycleBin = recycleBin && (currentGroup == recycleBin);
    bool isRecycleBinSubgroup = recycleBin && currentGroup->findGroupByUuid(recycleBin->uuid());
    if (inRecycleBin || isRecycleBin || isRecycleBinSubgroup || !m_db->metadata()->recycleBinEnabled()) {
        auto result = MessageBox::question(
            this,
            tr("Confirm Delete Group"),
            tr("Do you really want to permanently delete the group \"%1\"?").arg(currentGroup->name().toHtmlEscaped()),
            MessageBox::Delete | MessageBox::Cancel,
            MessageBox::Cancel);

        if (result == MessageBox::Delete) {
            delete currentGroup;
        }
    } else {
        auto result = MessageBox::question(this,
                                           tr("Confirm Recycle Group"),
                                           tr("Do you really want to move the group "
                                              "\"%1\" to the recycle bin?")
                                               .arg(currentGroup->name().toHtmlEscaped()),
                                           MessageBox::Move | MessageBox::Cancel,
                                           MessageBox::Cancel);
        if (result == MessageBox::Move) {
            m_db->recycleGroup(currentGroup);
        }
    }
}

int DatabaseWidget::addChildWidget(QWidget* w)
{
    w->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    int index = QStackedWidget::addWidget(w);
    adjustSize();
    return index;
}

void DatabaseWidget::syncWithRemote(const RemoteParams* params)
{
    setDisabled(true);
    emit databaseSyncInProgress();

    QScopedPointer<RemoteHandler> remoteHandler(new RemoteHandler(this));
    RemoteHandler::RemoteResult result;
    result.success = false;
    result.errorMessage = tr("Remote Sync did not contain any download or upload commands.");

    // Download the database
    if (!params->downloadCommand.isEmpty()) {
        emit updateSyncProgress(25, tr("Downloading..."));
        // Start a download first then merge and upload in the callback
        result = remoteHandler->download(params);
        if (result.success) {
            QString error;
            QSharedPointer<Database> remoteDb = QSharedPointer<Database>::create();
            if (!remoteDb->open(result.filePath, m_db->key(), &error)) {
                // Failed to open downloaded remote database with same key
                // Unlock downloaded remote database via dialog
                syncDatabaseWithLockedDatabase(result.filePath, params);
                return;
            }
            remoteDb->markAsTemporaryDatabase();
            if (!syncWithDatabase(remoteDb, error)) {
                // Something failed during the sync process
                result.success = false;
                result.errorMessage = error;
            }
        } else {
            // Download failed: nothing to merge or upload
            finishSync(params, result);
            return;
        }
    }

    uploadAndFinishSync(params, result);
}

void DatabaseWidget::syncDatabaseWithLockedDatabase(const QString& filePath, const RemoteParams* params)
{
    // disconnect any previously added slots to these signal
    disconnect(this, &DatabaseWidget::databaseSyncUnlocked, nullptr, nullptr);
    disconnect(this, &DatabaseWidget::databaseSyncUnlockFailed, nullptr, nullptr);

    connect(this, &DatabaseWidget::databaseSyncUnlocked, [this, params](const RemoteHandler::RemoteResult& result) {
        uploadAndFinishSync(params, result);
    });
    connect(this, &DatabaseWidget::databaseSyncUnlockFailed, [this, params](const RemoteHandler::RemoteResult& result) {
        finishSync(params, result);
    });

    emit unlockDatabaseInDialogForSync(filePath);
}

void DatabaseWidget::uploadAndFinishSync(const RemoteParams* params, RemoteHandler::RemoteResult result)
{
    QScopedPointer<RemoteHandler> remoteHandler(new RemoteHandler(this));
    if (result.success && !params->uploadCommand.isEmpty()) {
        emit updateSyncProgress(75, tr("Uploading..."));
        result = remoteHandler->upload(result.filePath, params);
    }

    finishSync(params, result);
}

void DatabaseWidget::finishSync(const RemoteParams* params, RemoteHandler::RemoteResult result)
{
    setDisabled(false);
    emit updateSyncProgress(-1, "");
    if (result.success) {
        emit databaseSyncCompleted(params->name);
        showMessage(tr("Remote sync '%1' completed successfully!").arg(params->name), MessageWidget::Positive, false);
    } else {
        emit databaseSyncFailed(params->name, result.errorMessage);
        showMessage(
            tr("Remote sync '%1' failed:\n%2").arg(params->name, result.errorMessage), MessageWidget::Error, true, 0);
    }
}

QList<RemoteParams*> DatabaseWidget::getRemoteParams() const
{
    return m_remoteSettings->getAllRemoteParams();
}

void DatabaseWidget::switchToMainView(bool previousDialogAccepted)
{
    previewWidget();
    // Build the settings dialog at first unlock too, together with the preview: in a
    // standalone DatabaseWidget the preview-card layout observers loop forever when
    // refreshing the preview if the dialog was never constructed (testqaflcockpit
    // passkeyStrip). A locked vault never reaches this far, so cold start still skips it.
    databaseSettingsDialog();
    setCurrentWidget(m_mainWidget);

    if (m_newGroup) {
        if (previousDialogAccepted) {
            m_newGroup->setParent(m_newParent);
            m_groupView->setCurrentGroup(m_newGroup.take());
            m_groupView->expandGroup(m_newParent);
        } else {
            m_newGroup.reset();
        }

        m_newParent = nullptr;
    } else if (m_newEntry) {
        if (previousDialogAccepted) {
            m_newEntry->setGroup(m_newParent);
            m_entryView->setFocus();
            m_entryView->setCurrentEntry(m_newEntry.take());
        } else {
            m_newEntry.reset();
        }

        m_newParent = nullptr;
    } else {
        // Workaround: ensure entries are focused so search doesn't reset
        m_entryView->setFocus();
    }
}

void DatabaseWidget::switchToHistoryView(Entry* entry)
{
    auto* editor = editEntryWidget();
    auto entryTitle = editor->currentEntry() ? editor->currentEntry()->title() : "";
    auto* historyEditor = historyEditEntryWidget();
    historyEditor->loadEntry(entry, false, true, entryTitle, m_db);
    setCurrentWidget(historyEditor);
}

void DatabaseWidget::switchBackToEntryEdit()
{
    setCurrentWidget(editEntryWidget());
}

void DatabaseWidget::switchToEntryEdit(Entry* entry)
{
    switchToEntryEdit(entry, false);
}

void DatabaseWidget::switchToEntryEdit(Entry* entry, bool create)
{
    if (Qafl::isActive()
        && Qafl::Edit::beginInPlace(
            this,
            entry,
            [this, entry, create] { switchToEntryEdit(entry, create); },
            create,
            create ? std::function<void(bool)>([self = QPointer<DatabaseWidget>(this)](bool accepted) {
                if (self) {
                    self->switchToMainView(accepted);
                }
            })
                   : std::function<void(bool)>{})) {
        return; // QAFL-HOOK: create and edit entries in place
    }
    // If creating an entry, it will be in `currentGroup()` so it's
    // okay to use but when editing, the entry may not be in
    // `currentGroup()` so we get the entry's group.
    Group* group;
    if (create) {
        group = currentGroup();
    } else {
        group = entry->group();
        // Ensure we have only this entry selected
        m_entryView->setCurrentEntry(entry);
    }

    Q_ASSERT(group);

    // Setup the entry edit widget and display
    auto* editor = editEntryWidget();
    editor->loadEntry(entry, create, false, group->name(), m_db);
    setCurrentWidget(editor);
}

void DatabaseWidget::switchToGroupEdit(Group* group, bool create)
{
    if (!create && Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before editing a folder
    if (Qafl::isActive()) { // QAFL-HOOK: a folder is edited in a small window over the vault
        Qafl::Folder::edit(this, group, create ? m_newParent.data() : group->parentGroup(), create,
                           [self = QPointer<DatabaseWidget>(this), create](bool accepted) {
                               if (self && create) {
                                   self->switchToMainView(accepted);
                               }
                           });
        return;
    }
    auto* editor = editGroupWidget();
    editor->loadGroup(group, create, m_db);
    setCurrentWidget(editor);
}

void DatabaseWidget::connectDatabaseSignals()
{
    m_remoteProgramSettings = m_db->metadata()->customData()->value(CustomData::RemoteProgramSettings);

    // relayed Database events
    connect(m_db.data(),
            SIGNAL(filePathChanged(QString, QString)),

            SIGNAL(databaseFilePathChanged(QString, QString)));
    connect(m_db.data(), &Database::modified, this, &DatabaseWidget::databaseModified);
    connect(m_db.data(), &Database::modified, this, &DatabaseWidget::onDatabaseModified);
    const auto groupPathsChanged = [this] { m_searchGroupPathsDirty = true; };
    connect(m_db.data(), &Database::groupDataChanged, this, groupPathsChanged);
    connect(m_db.data(), &Database::groupMoved, this, groupPathsChanged);
    connect(m_db.data(), &Database::databaseSaved, this, &DatabaseWidget::databaseSaved);
    connect(m_db.data(), &Database::backupFailed, this, &DatabaseWidget::backupFailed);
    connect(m_db.data(), &Database::backupFailed, this, [this](const QString&, const QString& error) {
        if (!m_db) {
            return;
        }
        m_saveMessageWidget->showMessage(
            tr("Backup failed; the database was still saved. %1").arg(error),
            MessageWidget::Warning,
            MessageWidget::LongAutoHideTimeout);
    });
    connect(m_db.data(), &Database::saveStateChanged, this, &DatabaseWidget::onSaveStateChanged);
    connect(m_db.data(), &Database::databaseFileChanged, this, &DatabaseWidget::reloadDatabaseFile);
    connect(m_db.data(), &Database::databaseNonDataChanged, this, &DatabaseWidget::databaseNonDataChanged);
    connect(m_db.data(), &Database::databaseNonDataChanged, this, &DatabaseWidget::onDatabaseNonDataChanged);
#ifdef KPXC_FEATURE_NETWORK
    connect(m_db.data(), &Database::filePathChanged, this, [this](const QString& oldPath, const QString&) {
        if (!oldPath.isEmpty()) {
            detachCloudSync(oldPath);
        }
        attachCloudSync();
    });
#endif
}

void DatabaseWidget::loadDatabase(bool accepted)
{
    const Qafl::Trace::Scope trace("database-unlock"); // QAFL-HOOK: database-unlock trace scope
    auto* openWidget = qobject_cast<DatabaseOpenWidget*>(sender());
    Q_ASSERT(openWidget);
    if (!openWidget) {
        return;
    }

    if (accepted) {
        const bool shouldOfferHelloSetup = openWidget->shouldOfferQuickUnlockSetup();
        emit databaseAboutToUnlock();
        replaceDatabase(openWidget->database());
        switchToMainView();
        processAutoOpen();

        restoreGroupEntryFocus(m_groupBeforeLock, m_entryBeforeLock);

        // Only show expired entries if first unlock and option is enabled
        if (m_groupBeforeLock.isNull() && config()->get(Config::GUI_ShowExpiredEntriesOnDatabaseUnlock).toBool()) {
            int expirationOffset = config()->get(Config::GUI_ShowExpiredEntriesOnDatabaseUnlockOffsetDays).toInt();
            if (expirationOffset <= 0) {
                m_nextSearchLabelText = tr("Expired entries");
            } else {
                m_nextSearchLabelText =
                    tr("Entries expiring within %1 day(s)", "", expirationOffset).arg(expirationOffset);
            }
            requestSearch(QString("is:expired-%1").arg(expirationOffset));
        }

        m_groupBeforeLock = QUuid();
        m_entryBeforeLock = QUuid();
        emit databaseUnlocked();
#ifdef KPXC_FEATURE_NETWORK
        attachCloudSync(); // QAFL-HOOK: resume cloud sync for unlocked vault if configured
#endif
#ifdef KPXC_FEATURE_SSHAGENT
        sshAgent()->databaseUnlocked(m_db);
#endif
        offerQuickUnlockSetupIfNeeded(shouldOfferHelloSetup);
        if (config()->get(Config::MinimizeAfterUnlock).toBool()) {
            getMainWindow()->minimizeOrHide();
        }
    } else {
        if (m_databaseOpenWidget->database()) {
            m_databaseOpenWidget->database().reset();
        }
        emit closeRequest();
    }
}

void DatabaseWidget::mergeDatabase(bool accepted)
{
    if (accepted) {
        if (!m_db) {
            showMessage(tr("No current database."), MessageWidget::Error);
            return;
        }

        auto* senderDialog = qobject_cast<DatabaseOpenDialog*>(sender());

        Q_ASSERT(senderDialog);
        if (!senderDialog) {
            return;
        }
        auto srcDb = senderDialog->database();

        if (!srcDb) {
            showMessage(tr("No source database, nothing to do."), MessageWidget::Error);
            return;
        }

#ifdef WITH_XC_KEESHARE
        // Disable KeeShare while merging to avoid conflicts with incoming changes
        KeeShare::instance()->setSharingEnabled(m_db, false);
#endif

        auto* mergeDialog = new MergeDialog(srcDb, m_db, this);
        connect(mergeDialog, &MergeDialog::databaseMerged, [this](bool changed) {
            if (changed) {
                showMessage(tr("Successfully merged the selected database."), MessageWidget::Positive);
                emit databaseMerged(m_db);
            } else {
                showMessage(tr("No changes were made by the merge operation."), MessageWidget::Information);
            }
        });
        connect(mergeDialog, &MergeDialog::finished, [this](int result) {
            if (result == QDialog::Rejected) {
                showMessage(tr("Merge canceled, no changes were made."), MessageWidget::Information);
            }
#ifdef WITH_XC_KEESHARE
            KeeShare::instance()->setSharingEnabled(m_db, true);
#endif
        });
        mergeDialog->open();
    }
}

void DatabaseWidget::syncUnlockedDatabase(bool accepted)
{
    if (accepted) {
        if (!m_db) {
            showMessage(tr("No current database."), MessageWidget::Error);
            return;
        }

        auto* senderDialog = qobject_cast<DatabaseOpenDialog*>(sender());

        Q_ASSERT(senderDialog);
        if (!senderDialog) {
            return;
        }
        auto destinationDb = senderDialog->database();

        if (!destinationDb) {
            showMessage(tr("No source database, nothing to do."), MessageWidget::Error);
            return;
        }

        RemoteHandler::RemoteResult result;
        QString error;
        result.success = syncWithDatabase(destinationDb, error);
        result.errorMessage = error;
        result.filePath = destinationDb->filePath();

        emit databaseSyncUnlocked(result);
    }
    switchToMainView();
}

bool DatabaseWidget::syncWithDatabase(const QSharedPointer<Database>& otherDb, QString& error)
{
    emit updateSyncProgress(50, tr("Syncing..."));
    Merger firstMerge(m_db.data(), otherDb.data());
    Merger secondMerge(otherDb.data(), m_db.data());
    auto changeList = firstMerge.merge() + secondMerge.merge();

    if (!changeList.isEmpty()) {
        // Save synced databases
        const bool saved = m_db->filePath().isEmpty() ? saveAs() : performSave(error);
        if (!saved) {
            error = tr("Error while saving database %1: %2").arg(m_db->filePath(), error);
            return false;
        }
        if (!otherDb->save(Database::Atomic, {}, &error)) {
            error = tr("Error while saving database %1: %2").arg(otherDb->filePath(), error);
            return false;
        }
    }
    return true;
}

bool DatabaseWidget::mergeRemoteDatabase(const QSharedPointer<Database>& remoteDb,
                                         int& changeCountOut,
                                         QString& errorOut)
{
    changeCountOut = 0;
    errorOut.clear();

    if (!m_db || !m_db->isInitialized() || isLocked()) {
        errorOut = tr("Vault is locked.");
        return false;
    }
    const bool editing = isEntryEditActive() || isGroupEditActive()
                         || (Qafl::isActive() && Qafl::Edit::isEditing(this));
    if (editing || isSaving() || m_reloading) {
        errorOut = tr("Cannot merge while editing or saving.");
        return false;
    }
    if (!remoteDb || !remoteDb->isInitialized()) {
        errorOut = tr("Remote vault is not initialized.");
        return false;
    }

    const QUuid currentGroupUuid = currentGroup() ? currentGroup()->uuid() : QUuid();
    const QUuid currentEntryUuid = currentSelectedEntry() ? currentSelectedEntry()->uuid() : QUuid();

#ifdef WITH_XC_KEESHARE
    KeeShare::instance()->setSharingEnabled(m_db, false);
    const auto restoreKeeShare = qScopeGuard([this] {
        if (m_db) {
            KeeShare::instance()->setSharingEnabled(m_db, true);
        }
    });
#endif

#ifdef KPXC_FEATURE_NETWORK
    changeCountOut = Qafl::Cloud::CloudSyncEngine::mergeRemoteInto(remoteDb.data(), m_db.data());
#else
    Merger merger(remoteDb.data(), m_db.data());
    changeCountOut = static_cast<int>(merger.merge().size());
#endif

    if (changeCountOut > 0 || m_db->isModified()) {
        const bool saved = m_db->filePath().isEmpty() ? saveAs() : performSave(errorOut);
        if (!saved) {
            if (errorOut.isEmpty()) {
                errorOut = tr("Could not save merged vault locally.");
            }
            return false;
        }
    }

    if (changeCountOut > 0) {
        m_groupView->changeDatabase(m_db);
        m_tagView->setDatabase(m_db);
        restoreGroupEntryFocus(currentGroupUuid, currentEntryUuid);
        if (isSearchActive()) {
            refreshSearch();
        }
        emit databaseMerged(m_db);
    }

    return true;
}

#ifdef KPXC_FEATURE_NETWORK
void DatabaseWidget::attachCloudSync()
{
    if (!m_db || !m_db->isInitialized() || isLocked() || m_db->filePath().isEmpty()) {
        return;
    }

    auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
    const QString vaultPath = m_db->filePath();
    const auto profile = mgr->profileForVault(vaultPath);
    if (!profile.has_value() || !profile->enabled || profile->provider == Qafl::Cloud::ProviderType::None) {
        if (!m_cloudSyncedVaultPath.isEmpty()) {
            detachCloudSync();
        }
        return;
    }

    if (!m_cloudSyncedVaultPath.isEmpty() && m_cloudSyncedVaultPath != vaultPath) {
        detachCloudSync();
    }

    auto editGuard = [self = QPointer<DatabaseWidget>(this)]() -> bool {
        if (!self) {
            return true;
        }
        return self->isEntryEditActive() || self->isGroupEditActive()
               || (Qafl::isActive() && Qafl::Edit::isEditing(self)) || self->isSaving() || self->m_reloading;
    };
    auto mergeHook = [self = QPointer<DatabaseWidget>(this)](
                         const QSharedPointer<Database>& remoteDb, int& changeCountOut, QString& errorOut) -> bool {
        if (!self) {
            errorOut = tr("Vault window closed.");
            return false;
        }
        return self->mergeRemoteDatabase(remoteDb, changeCountOut, errorOut);
    };

    auto* engine = mgr->attachDatabase(m_db, std::move(editGuard), std::move(mergeHook));
    if (engine) {
        m_cloudSyncedVaultPath = vaultPath;
        engine->notifyVaultUnlocked();
    }
}

void DatabaseWidget::detachCloudSync(const QString& vaultFilePath)
{
    const QString target = vaultFilePath.isEmpty() ? m_cloudSyncedVaultPath : vaultFilePath;
    if (target.isEmpty()) {
        return;
    }
    Qafl::Cloud::CloudSyncManager::instance()->detachDatabase(target);
    if (vaultFilePath.isEmpty() || target == m_cloudSyncedVaultPath) {
        m_cloudSyncedVaultPath.clear();
    }
}
#endif

/**
 * Unlock the database.
 *
 * @param accepted true if the unlock dialog or widget was confirmed with OK
 */
void DatabaseWidget::unlockDatabase(bool accepted)
{
    const Qafl::Trace::Scope trace("database-unlock"); // QAFL-HOOK: database-unlock trace scope
    auto* senderDialog = qobject_cast<DatabaseOpenDialog*>(sender());

    if (!accepted) {
        if (!senderDialog && (!m_db || !m_db->isInitialized())) {
            emit closeRequest();
        }
        if (senderDialog && senderDialog->intent() == DatabaseOpenDialog::Intent::RemoteSync) {
            RemoteHandler::RemoteResult result;
            result.success = false;
            result.errorMessage = "Remote database unlock cancelled.";
            emit databaseSyncUnlockFailed(result);
        }
        return;
    }

    if (senderDialog) {
        if (senderDialog->intent() == DatabaseOpenDialog::Intent::Merge) {
            mergeDatabase(accepted);
            return;
        } else if (senderDialog->intent() == DatabaseOpenDialog::Intent::RemoteSync) {
            syncUnlockedDatabase(accepted);
            return;
        }
    }

    const bool shouldOfferHelloSetup = senderDialog ? senderDialog->shouldOfferQuickUnlockSetup()
                                                    : m_databaseOpenWidget->shouldOfferQuickUnlockSetup();
    emit databaseAboutToUnlock();
    QSharedPointer<Database> db;
    if (senderDialog) {
        db = senderDialog->database();
    } else {
        db = m_databaseOpenWidget->database();
    }
    replaceDatabase(db);

    restoreGroupEntryFocus(m_groupBeforeLock, m_entryBeforeLock);
    m_groupBeforeLock = QUuid();
    m_entryBeforeLock = QUuid();

    switchToMainView();
    processAutoOpen();
    emit databaseUnlocked();
#ifdef KPXC_FEATURE_NETWORK
    attachCloudSync(); // QAFL-HOOK: resume cloud sync for unlocked vault if configured
#endif

#ifdef KPXC_FEATURE_SSHAGENT
    sshAgent()->databaseUnlocked(m_db);
#endif
    offerQuickUnlockSetupIfNeeded(shouldOfferHelloSetup);

    if (config()->get(Config::MinimizeAfterUnlock).toBool()) {
        getMainWindow()->minimizeOrHide();
    }

    if (senderDialog && senderDialog->intent() == DatabaseOpenDialog::Intent::AutoType) {
        // Rather than starting AutoType directly for this database, signal the parent DatabaseTabWidget to
        // restart AutoType now that this database is unlocked, so that other open+unlocked databases
        // can be included in the search.
        emit requestGlobalAutoType(m_searchStringForAutoType);
    }
}

void DatabaseWidget::entryActivationSignalReceived(Entry* entry, EntryModel::ModelColumn column)
{
    Q_ASSERT(entry);
    if (!entry) {
        return;
    }

    // Implement 'copy-on-doubleclick' functionality for certain columns
    switch (column) {
    case EntryModel::Username:
        if (config()->get(Config::Security_EnableCopyOnDoubleClick).toBool()) {
            setClipboardTextAndMinimize(entry->resolveMultiplePlaceholders(entry->username()));
        } else {
            switchToEntryEdit(entry);
        }
        break;
    case EntryModel::Password:
        if (config()->get(Config::Security_EnableCopyOnDoubleClick).toBool()) {
            setClipboardTextAndMinimize(entry->resolveMultiplePlaceholders(entry->password()));
        } else {
            switchToEntryEdit(entry);
        }
        break;
    case EntryModel::Totp:
        if (entry->hasValidTotp()) {
            setClipboardTextAndMinimize(entry->totp());
        } else {
            setupTotp();
        }
        break;
    case EntryModel::ParentGroup:
        // Call this first to clear out of search mode, otherwise
        // the desired entry is not properly selected
        endSearch();
        m_groupView->setCurrentGroup(entry->group());
        m_entryView->setCurrentEntry(entry);
        break;
    // TODO: switch to 'Notes' tab in details view/pane
    // case EntryModel::Notes:
    //    break;
    // TODO: switch to 'Attachments' tab in details view/pane
    // case EntryModel::Attachments:
    //    break;
    case EntryModel::Url:
        if (!entry->url().isEmpty()) {
            switch (config()->get(Config::URLDoubleClickAction).toInt()) {
            case 2: // Edit entry
                switchToEntryEdit(entry);
                break;
            case 1: // Copy entry URL to clipboard
                setClipboardTextAndMinimize(entry->resolveMultiplePlaceholders(entry->url()));
                break;
            case 0: // Open entry URL in browser (default)
            default:
                openUrlForEntry(entry);
                break;
            }
        }
        break;
    default:
        switchToEntryEdit(entry);
    }
}

void DatabaseWidget::switchToDatabaseReports()
{
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before opening reports
    if (currentMode() != Mode::ReportsMode) {
        auto* reports = reportsDialog();
        reports->load(m_db);
        setCurrentWidget(reports);
    }
}

void DatabaseWidget::switchToDatabaseSettings()
{
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before opening vault settings
    if (currentMode() != Mode::DatabaseSettingsMode) {
        auto* settings = databaseSettingsDialog();
        settings->load(m_db);
        setCurrentWidget(settings);
    }
}

void DatabaseWidget::switchToOpenDatabase()
{
    if (currentWidget() != m_databaseOpenWidget || m_databaseOpenWidget->filename() != m_db->filePath()) {
        switchToOpenDatabase(m_db->filePath());
    }
}

void DatabaseWidget::switchToOpenDatabase(const QString& filePath)
{
    m_databaseOpenWidget->load(filePath);
    setCurrentWidget(m_databaseOpenWidget);
}

void DatabaseWidget::switchToOpenDatabase(const QString& filePath, const QString& password, const QString& keyFile)
{
    switchToOpenDatabase(filePath);
    m_databaseOpenWidget->enterKey(password, keyFile);
}

void DatabaseWidget::switchToEntryEdit()
{
    auto entry = m_entryView->currentEntry();
    if (!entry) {
        return;
    }

    switchToEntryEdit(entry, false);
}

void DatabaseWidget::switchToGroupEdit()
{
    auto group = m_groupView->currentGroup();
    if (!group) {
        return;
    }

    switchToGroupEdit(group, false);
}

void DatabaseWidget::sortGroupsAsc()
{
    m_groupView->sortGroups();
}

void DatabaseWidget::sortGroupsDesc()
{
    m_groupView->sortGroups(true);
}

void DatabaseWidget::switchToDatabaseSecurity()
{
    switchToDatabaseSettings();
    databaseSettingsDialog()->showDatabaseKeySettings();
}

void DatabaseWidget::switchToRemoteSettings()
{
    switchToDatabaseSettings();
    databaseSettingsDialog()->showRemoteSettings();
}

#ifdef KPXC_FEATURE_BROWSER
void DatabaseWidget::switchToPasskeys()
{
    switchToDatabaseReports();
    reportsDialog()->activatePasskeysPage();
}

void DatabaseWidget::showImportPasskeyDialog(bool isEntry)
{
    PasskeyImporter passkeyImporter(this);

    if (isEntry) {
        auto currentEntry = currentSelectedEntry();
        if (!currentEntry) {
            return;
        }

        passkeyImporter.importPasskey(m_db, currentEntry);
    } else {
        passkeyImporter.importPasskey(m_db);
    }
}

void DatabaseWidget::removePasskeyFromEntry()
{
    auto currentEntry = currentSelectedEntry();
    if (!currentEntry) {
        return;
    }

    auto result = MessageBox::question(this,
                                       tr("Remove passkey from entry"),
                                       tr("Do you want to remove the passkey from this entry?"),
                                       MessageBox::Remove | MessageBox::Cancel);
    if (result == MessageBox::Remove) {
        currentEntry->removePasskey();
    }
}
#endif

void DatabaseWidget::performUnlockDatabase(const QString& password, const QString& keyfile)
{
    if (password.isEmpty() && keyfile.isEmpty()) {
        return;
    }

    if (!m_db->isInitialized() || isLocked()) {
        switchToOpenDatabase();
        m_databaseOpenWidget->enterKey(password, keyfile);
    }
}

void DatabaseWidget::refreshSearch()
{
    if (Qafl::isActive() && Qafl::Edit::deferSearchRefresh(this)) return; // QAFL-HOOK: keep automatic search refresh from changing the edit selection
    if (isSearchActive()) {
        runSearch(m_lastSearchText, true);
    }
}

void DatabaseWidget::search(const QString& searchtext)
{
    runSearch(searchtext, false);
}

void DatabaseWidget::runSearch(const QString& searchtext, bool refreshing)
{
    const Qafl::Trace::Scope trace("search-filter-apply"); // QAFL-HOOK: search-filter trace scope
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before changing search results
    if (searchtext.isEmpty()) {
        if (Qafl::isActive() && Qafl::Shell::restoreSidebarSearch(this)) return; // QAFL-HOOK: keep or restore the sidebar view on empty search
        endSearch();
        return;
    }

    auto searchGroup = m_db->rootGroup();
    if (m_searchLimitGroup && m_nextSearchLabelText.isEmpty()) {
        searchGroup = currentGroup();
    }

    auto results = Qafl::Layout::searchEntries(m_entrySearcher.data(), searchtext, searchGroup, m_db->rootGroup()); // QAFL-HOOK: exact vault-wide favorites search

    // Display a label detailing our search results
    if (!m_nextSearchLabelText.isEmpty()) {
        // Custom searches don't display if there are no results
        if (results.isEmpty()) {
            endSearch();
            return;
        }
        m_searchingLabel->setText(m_nextSearchLabelText);
        m_nextSearchLabelText.clear();
    } else if (!results.isEmpty()) {
        m_searchingLabel->setText(tr("Search Results (%1)").arg(results.size()));
    } else {
        m_searchingLabel->setText(Qafl::Layout::emptySearchText(searchtext, tr("No Results"))); // QAFL-HOOK: Favorites empty state
    }

    if (refreshing && m_entryView->searchResultsMatch(results)) {
        if (m_searchGroupPathsDirty) {
            m_searchGroupPathsDirty = false;
            m_entryView->refreshSearchGroupPaths();
        }
        return;
    }

    auto* selectedEntry = refreshing ? m_entryView->currentEntry() : nullptr;
    const auto nothingChosen = Qafl::Shell::keepNothingChosen(this, refreshing && !selectedEntry); // QAFL-HOOK: Today stays when the browser saves a login
    m_searchGroupPathsDirty = false;
    emit searchModeAboutToActivate();
    m_entryView->displaySearch(results);
    m_lastSearchText = searchtext;

    m_searchingLabel->setVisible(!Qafl::isActive() || !Qafl::Layout::isSidebarQuery(searchtext)); // QAFL-HOOK: hide the search banner for sidebar views
    m_shareLabel->setVisible(false);

    emit searchModeActivated();
    if (refreshing) {
        m_entryView->setCurrentEntry(selectedEntry);
    }
}

void DatabaseWidget::saveSearch(const QString& searchtext)
{
    if (!m_db->isInitialized()) {
        return;
    }

    // Pull the existing searches and prepend an empty string to allow
    // the user to input a new search name without seeing the first one
    QStringList searches(m_db->metadata()->savedSearches().keys());
    searches.prepend("");

    QInputDialog dialog(this);
    connect(this, &DatabaseWidget::databaseLockRequested, &dialog, &QInputDialog::reject);

    dialog.setComboBoxEditable(true);
    dialog.setComboBoxItems(searches);
    dialog.setOkButtonText(tr("Save"));
    dialog.setLabelText(tr("Enter a unique name or overwrite an existing search from the list:"));
    dialog.setWindowTitle(tr("Save Search"));
    dialog.exec();

    auto name = dialog.textValue();
    if (!name.isEmpty()) {
        m_db->metadata()->addSavedSearch(name, searchtext);
    }
}

void DatabaseWidget::deleteSearch(const QString& name)
{
    if (m_db->isInitialized()) {
        m_db->metadata()->deleteSavedSearch(name);
    }
}

void DatabaseWidget::setSearchCaseSensitive(bool state)
{
    m_entrySearcher->setCaseSensitive(state);
    refreshSearch();
}

void DatabaseWidget::setSearchLimitGroup(bool state)
{
    m_searchLimitGroup = state;
    refreshSearch();
}

void DatabaseWidget::onGroupChanged()
{
    if (Qafl::isActive() && !Qafl::Edit::allowGroupSelection(this)) return; // QAFL-HOOK: preserve the folder selection on Cancel
    auto group = m_groupView->currentGroup();

    // Intercept group changes if in search mode
    if (isSearchActive() && m_searchLimitGroup) {
        search(m_lastSearchText);
    } else {
        endSearch();
        m_entryView->displayGroup(group);
    }

    previewWidget()->setGroup(group);

    auto shareLabel = KeeShare::sharingLabel(group);
    if (!shareLabel.isEmpty()) {
        m_shareLabel->setRawText(shareLabel);
        m_shareLabel->setVisible(true);
    } else {
        m_shareLabel->setVisible(false);
    }

    emit groupChanged();
}

void DatabaseWidget::refreshRemoteSettings()
{
    const auto remoteProgramSettings = m_db->metadata()->customData()->value(CustomData::RemoteProgramSettings);
    if (m_remoteProgramSettings != remoteProgramSettings) {
        m_remoteProgramSettings = remoteProgramSettings;
        m_remoteSettings->loadSettings();
    }
}

void DatabaseWidget::onDatabaseModified()
{
    refreshSearch();
    refreshRemoteSettings();
    if (m_conflictPending && !isEntryEditActive() && !isGroupEditActive()) {
        reloadDatabaseFile(true);
        return;
    }
    int autosaveDelayMs = m_db->metadata()->autosaveDelayMin() * 60 * 1000; // min to msec for QTimer
    bool autosaveAfterEveryChangeConfig = config()->get(Config::AutoSaveAfterEveryChange).toBool();
    if (autosaveDelayMs > 0 && autosaveAfterEveryChangeConfig) {
        // reset delay when modified
        m_autosaveTimer->start(autosaveDelayMs);
        return;
    }
    if (!m_blockAutoSave && autosaveAfterEveryChangeConfig) {
        autosave();
    } else {
        // Only block once, then reset
        m_blockAutoSave = false;
    }
}

void DatabaseWidget::onAutosaveDelayTimeout()
{
    const bool isAutosaveDelayEnabled = m_db->metadata()->autosaveDelayMin() > 0;
    const bool autosaveAfterEveryChangeConfig = config()->get(Config::AutoSaveAfterEveryChange).toBool();
    if (!(isAutosaveDelayEnabled && autosaveAfterEveryChangeConfig)) {
        // User might disable the delay/autosave while the timer is running
        return;
    }
    if (!m_blockAutoSave) {
        autosave();
    } else {
        // Only block once, then reset
        m_blockAutoSave = false;
    }
}

void DatabaseWidget::autosave()
{
    if (m_attemptingLock || m_reloading || isLocked() || m_saveState == SaveState::Failed
        || m_saveState == SaveState::Conflict || !m_db->isModified()) {
        return;
    }
    save();
}

void DatabaseWidget::triggerAutosaveTimer()
{
    m_autosaveTimer->stop();
    QMetaObject::invokeMethod(m_autosaveTimer, "timeout");
}

void DatabaseWidget::onDatabaseNonDataChanged()
{
    // Force mark the database modified if we are not auto-saving non-data changes
    if (!config()->get(Config::AutoSaveNonDataChanges).toBool()) {
        m_db->markAsModified();
    }
}

QString DatabaseWidget::getCurrentSearch()
{
    return m_lastSearchText;
}

void DatabaseWidget::endSearch()
{
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) return; // QAFL-HOOK: resolve the current draft before leaving search results
    if (isSearchActive()) {
        // Show the normal entry view of the current group
        emit listModeAboutToActivate();
        m_entryView->displayGroup(currentGroup());
        emit listModeActivated();
        m_entryView->setFirstEntryActive();
        // Enforce preview view update (prevents stale information if focus group is empty)
        previewWidget()->setEntry(currentSelectedEntry());
        // Reset selection on tag view
        m_tagView->selectionModel()->clearSelection();
    }

    m_searchingLabel->setVisible(false);
    m_searchingLabel->setText(tr("Searching…"));

    m_lastSearchText.clear();
    m_nextSearchLabelText.clear();

    // Tell the search widget to clear
    emit clearSearch();
}

void DatabaseWidget::emitGroupContextMenuRequested(const QPoint& pos)
{
    emit groupContextMenuRequested(m_groupView->viewport()->mapToGlobal(pos));
}

void DatabaseWidget::emitEntryContextMenuRequested(const QPoint& pos)
{
    if (Qafl::Layout::isEntrySectionHeader(m_entryView, pos)) return; // QAFL-HOOK: leave date headers inert
    emit entryContextMenuRequested(m_entryView->viewport()->mapToGlobal(pos));
}

void DatabaseWidget::onEntryChanged(Entry* entry)
{
    if (Qafl::isActive() && !Qafl::Edit::allowEntrySelection(this, entry)) return; // QAFL-HOOK: preserve the item selection on Cancel
    if (entry) {
        previewWidget()->setEntry(entry);
    } else {
        previewWidget()->setGroup(groupView()->currentGroup());
    }

    emit entrySelectionChanged();
}

bool DatabaseWidget::canCloneCurrentGroup() const
{
    auto currentGroup = m_groupView->currentGroup();
    return currentGroup != m_db->rootGroup() && currentGroup != m_db->metadata()->recycleBin();
}

bool DatabaseWidget::canDeleteCurrentGroup() const
{
    return currentGroup() != m_db->rootGroup();
}

Group* DatabaseWidget::currentGroup() const
{
    return m_groupView->currentGroup();
}

void DatabaseWidget::closeEvent(QCloseEvent* event)
{
    if (Qafl::isActive() && !Qafl::Edit::allowLeaving(this)) { event->ignore(); return; } // QAFL-HOOK: resolve the current draft before closing the vault
    if (!lock() || m_databaseOpenWidget->unlockingDatabase()) {
        event->ignore();
        return;
    }

    if (!Qafl::isActive() || Qafl::Settings::unlockPreset() == Qafl::Settings::UnlockPreset::Strict) {
        m_databaseOpenWidget->resetQuickUnlock();
    }
    event->accept();
}

void DatabaseWidget::showEvent(QShowEvent* event)
{
    if (!m_db->isInitialized() || isLocked()) {
        switchToOpenDatabase();
    }

    event->accept();
}

bool DatabaseWidget::focusNextPrevChild(bool next)
{
    if (Qafl::isActive() && !isEntryViewActive()) return QStackedWidget::focusNextPrevChild(next); // QAFL-HOOK: let vault dialogs and reports use their own tab chains
    // [parent] <-> GroupView <-> TagView <-> EntryView <-> EntryPreview <-> [parent]
    QList<QWidget*> sequence = {m_groupView, m_tagView, m_entryView, m_previewView};
    if (!m_previewView) {
        sequence.removeLast();
    }
    Qafl::Layout::insertTagsHeaderInFocusOrder(sequence, m_tagView); // QAFL-HOOK: include the sidebar header in keyboard navigation
    Qafl::Layout::insertSortInFocusOrder(sequence, m_entryView); // QAFL-HOOK: include card sorting in keyboard navigation
    if (Qafl::isActive()) return Qafl::Layout::moveFocus(sequence, next) || QStackedWidget::focusNextPrevChild(next); // QAFL-HOOK: traverse Qafl controls with keyboard focus
    auto widget = qApp->focusWidget();
    if (!widget) {
        return QStackedWidget::focusNextPrevChild(next);
    }

    // Find the nearest parent widget in the sequence list
    int idx;
    do {
        idx = sequence.indexOf(widget);
        widget = widget->parentWidget();
    } while (idx == -1 && widget);

    // Determine next/previous or wrap around
    if (idx == -1) {
        idx = next ? 0 : sequence.size() - 1;
    } else {
        idx = next ? idx + 1 : idx - 1;
    }

    // Find the next visible element in the sequence and set the focus
    while (idx >= 0 && idx < sequence.size()) {
        widget = sequence[idx];
        if (widget && widget->isVisible() && widget->isEnabled() && widget->height() > 0 && widget->width() > 0) {
            widget->setFocus();
            return widget;
        }
        idx = next ? idx + 1 : idx - 1;
    }

    // Ran out of options, defer to the parent widget
    return QStackedWidget::focusNextPrevChild(next);
}

bool DatabaseWidget::lock()
{
    if (isLocked() || m_attemptingLock) {
        return isLocked();
    }

    // ignore when reloading
    if (m_reloading) {
        return false;
    }

    m_attemptingLock = true;

    emit databaseLockRequested();

    // Force close any modal widgets associated with this widget
    auto modalWidget = QApplication::activeModalWidget();
    if (modalWidget) {
        auto parent = modalWidget->parentWidget();
        while (parent) {
            if (parent == this) {
                modalWidget->close();
                break;
            }
            parent = parent->parentWidget();
        }
    }

    clipboard()->clearCopiedText();

    if (isEditWidgetModified()) {
        auto result = MessageBox::question(this,
                                           tr("Lock Database?"),
                                           tr("You are editing an entry. Discard changes and lock anyway?"),
                                           MessageBox::Discard | MessageBox::Cancel,
                                           MessageBox::Cancel);
        if (result == MessageBox::Cancel) {
            m_attemptingLock = false;
            return false;
        }
    }

    // Hide vault contents before draining a captured write or flushing edits on lock.
    const auto flush = [this] {
        if (m_db->filePath().isEmpty()) {
            return saveAs();
        }
        auto* previousWidget = currentWidget();
        m_databaseOpenWidget->setEnabled(false);
        setCurrentWidget(m_databaseOpenWidget);
        repaint();

        QString error;
        const bool saved = m_db->flushPendingSave(saveAction(), backupFilePath(m_db->filePath()), &error);
        m_databaseOpenWidget->setEnabled(true);
        if (!saved) {
            setCurrentWidget(previousWidget);
        }
        return saved;
    };

    const bool autoSave = config()->get(Config::AutoSaveOnExit).toBool()
                          || config()->get(Config::AutoSaveAfterEveryChange).toBool();
    if (m_db->isSaving() || (m_db->isModified() && autoSave)) {
        flush();
    }

    if (m_db->isModified()) {
        const auto name = m_db->metadata()->name().toHtmlEscaped();
        const auto message = name.isEmpty() ? tr("Database was modified.\nSave changes?")
                                            : tr("\"%1\" was modified.\nSave changes?").arg(name);
        const auto result = MessageBox::question(this,
                                                 tr("Save changes?"),
                                                 message,
                                                 MessageBox::Save | MessageBox::Discard | MessageBox::Cancel,
                                                 MessageBox::Save);
        if (result == MessageBox::Discard) {
            m_db->discardPendingSave();
        }
        if (result == MessageBox::Cancel || (result == MessageBox::Save && !flush())) {
            m_attemptingLock = false;
            return false;
        }
    } else if (m_db->hasNonDataChanges() && config()->get(Config::AutoSaveNonDataChanges).toBool()) {
        // Changes to view state are optional at lock.
        flush();
    }

    if (m_groupView->currentGroup()) {
        m_groupBeforeLock = m_groupView->currentGroup()->uuid();
    } else {
        m_groupBeforeLock = m_db->rootGroup()->uuid();
    }

    auto currentEntry = currentSelectedEntry();
    if (currentEntry) {
        m_entryBeforeLock = currentEntry->uuid();
    }

#ifdef KPXC_FEATURE_SSHAGENT
    sshAgent()->databaseLocked(m_db);
#endif
#ifdef KPXC_FEATURE_NETWORK
    detachCloudSync(); // QAFL-HOOK: stop background cloud sync when locking vault
#endif

    if (Qafl::isActive()) Qafl::Edit::clear(this); // QAFL-HOOK: clear the edit card after lock is confirmed
    const QUuid lockedUuid = DatabaseOpenWidget::existingPublicUuid(m_db.data());
    endSearch();
    clearAllWidgets();
    m_databaseOpenWidget->load(m_db->filePath(), true, lockedUuid, true);
    setCurrentWidget(m_databaseOpenWidget);

    auto newDb = QSharedPointer<Database>::create(m_db->filePath());
    newDb->open(nullptr);
    replaceDatabase(newDb);

    m_attemptingLock = false;
    emit databaseLocked();

    return true;
}

void DatabaseWidget::reloadDatabaseFile(bool triggeredBySave)
{
    if (!m_db || isLocked() || m_reloading || m_attemptingLock) {
        return;
    }
    if (!triggeredBySave && m_saveState == SaveState::Conflict) {
        return; // The save conflict has its own prompt.
    }
    if (isEntryEditActive() || isGroupEditActive() || isSaving()) {
        m_conflictPending |= triggeredBySave;
        return;
    }
    m_conflictPending = false;

    m_blockAutoSave = true;
    m_reloading = true;

    emit reloadBegin();

    if (!triggeredBySave && !config()->get(Config::AutoReloadOnChange).toBool()) {
        // Ask if we want to reload the db
        auto result = MessageBox::question(
            this,
            tr("File has changed"),
            QString("%1.\n%2").arg(tr("The database file \"%1\" was modified externally").arg(displayFileName()),
                                   tr("Do you want to load the changes?")),
            MessageBox::Yes | MessageBox::No);

        if (result == MessageBox::No) {
            // Notify everyone the database does not match the file
            m_db->markAsModified();
            m_reloading = false;

            emit reloadEnd();
            return;
        }
    }

    // Remove any latent error messages and switch to progress updates
    hideMessage();
    emit updateSyncProgress(0, tr("Reloading database…"));

    // Lock out interactions
    m_entryView->setDisabled(true);
    m_groupView->setDisabled(true);
    m_tagView->setDisabled(true);
    QApplication::processEvents();

    auto reloadFinish = [this](bool hideMsg = true) {
        // Return control
        m_entryView->setDisabled(false);
        m_groupView->setDisabled(false);
        m_tagView->setDisabled(false);

        m_reloading = false;

        // Keep the previous message visible for 2 seconds if not hiding
        QTimer::singleShot(hideMsg ? 0 : 2000, this, [this] { emit updateSyncProgress(-1, ""); });

        emit reloadEnd();
    };
    auto reloadCanceled = [this, reloadFinish] {
        // Mark db as modified since existing data may differ from file or file was deleted
        m_db->markAsModified();

        emit updateSyncProgress(100, tr("Reload canceled"));
        reloadFinish(false);
    };
    auto reloadContinue = [this, triggeredBySave, reloadFinish](QSharedPointer<Database> db, bool merge) {
        if (merge) {
            // Merge the old database into the new one
            Merger merger(m_db.data(), db.data());
            merger.merge();
        }

        QUuid groupBeforeReload = m_db->rootGroup()->uuid();
        if (m_groupView && m_groupView->currentGroup()) {
            groupBeforeReload = m_groupView->currentGroup()->uuid();
        }

        QUuid entryBeforeReload;
        if (m_entryView && m_entryView->currentEntry()) {
            entryBeforeReload = m_entryView->currentEntry()->uuid();
        }

        replaceDatabase(db);
        processAutoOpen();
        restoreGroupEntryFocus(groupBeforeReload, entryBeforeReload);
        m_blockAutoSave = false;

        emit updateSyncProgress(100, tr("Reload successful"));
        reloadFinish(false);

#ifdef KPXC_FEATURE_NETWORK
        attachCloudSync(); // QAFL-HOOK: cloud sync must follow the reloaded database, the old one is released
#endif

        // If triggered by save, attempt another save
        if (triggeredBySave) {
            save();
        }
    };

    auto db = QSharedPointer<Database>::create(m_db->filePath());
    bool openResult = db->open(database()->key());

    if (triggeredBySave && !QFileInfo::exists(m_db->filePath())) {
        const auto result = MessageBox::question(
            this,
            tr("Database file missing"),
            tr("The database file \"%1\" was removed. Save your changes to recreate it?").arg(displayFileName()),
            MessageBox::Save | MessageBox::Cancel,
            MessageBox::Cancel);
        if (result == MessageBox::Save) {
            m_db->setIgnoreFileChangesUntilSaved(true);
            m_blockAutoSave = false;
            reloadFinish();
            save();
        } else {
            reloadCanceled();
        }
        return;
    }

    // skip if the db is unchanged, or the db file is gone or for sure not a kp-db
    if (bool sameHash = db->fileBlockHash() == m_db->fileBlockHash() || db->fileBlockHash().isEmpty()) {
        if (!sameHash) {
            // db file gone or invalid so mark modified
            m_db->markAsModified();
        }
        m_blockAutoSave = false;
        reloadFinish();
        return;
    }

    bool merge = false;
    QString changesActionStr;
    if (triggeredBySave || m_db->isModified() || m_db->hasNonDataChanges()) {
        emit updateSyncProgress(50, tr("Reload pending user action…"));

        // Ask how to proceed
        auto message = tr("The database file \"%1\" was modified externally.<br>"
                          "How would you like to proceed?<br><br>"
                          "Merge all changes<br>"
                          "Ignore the changes on disk until save<br>"
                          "Discard unsaved changes")
                           .arg(displayFileName());
        auto buttons = MessageBox::Merge | MessageBox::Discard | MessageBox::Ignore | MessageBox::Cancel;
        // Different message if we are attempting to save
        if (triggeredBySave) {
            message = tr("The database file \"%1\" was modified externally.<br>"
                         "How would you like to proceed?<br><br>"
                         "Merge all changes then save<br>"
                         "Overwrite the changes on disk<br>"
                         "Discard unsaved changes")
                          .arg(displayFileName());
            buttons = MessageBox::Merge | MessageBox::Discard | MessageBox::Overwrite | MessageBox::Cancel;
        }

        auto result = MessageBox::question(this, tr("Reload database"), message, buttons, MessageBox::Merge);
        switch (result) {
        case MessageBox::Cancel:
            reloadCanceled();
            return;
        case MessageBox::Overwrite:
        case MessageBox::Ignore:
            m_db->setIgnoreFileChangesUntilSaved(true);
            m_blockAutoSave = false;
            reloadFinish(!triggeredBySave);
            // If triggered by save, attempt another save
            if (triggeredBySave) {
                save();
            }
            return;
        case MessageBox::Merge:
            merge = true;
        default:
            break;
        }
    }

    // Database file on disk previously opened successfully
    if (openResult) {
        reloadContinue(std::move(db), merge);
        return;
    }

    // The user needs to provide credentials
    auto dbWidget = new DatabaseWidget(std::move(db));
    auto openDialog = new DatabaseOpenDialog(this);
    connect(openDialog, &QObject::destroyed, [=](QObject*) { dbWidget->deleteLater(); });
    connect(openDialog, &DatabaseOpenDialog::dialogFinished, this, [=](bool accepted, DatabaseWidget*) {
        if (accepted) {
            reloadContinue(openDialog->database(), merge);
        } else {
            reloadCanceled();
        }
    });
    openDialog->setAttribute(Qt::WA_DeleteOnClose);
    openDialog->addDatabaseTab(dbWidget);
    openDialog->setActiveDatabaseTab(dbWidget);
    openDialog->showMessage(tr("Database file on disk cannot be unlocked with current credentials.<br>"
                               "Enter new credentials and/or present hardware key to continue."),
                            MessageWidget::Error,
                            MessageWidget::DisableAutoHide);

    // ensure the main window is visible for this
    if (auto* mainWindow = getMainWindow()) {
        mainWindow->bringToFront();
    }
    // show the unlock dialog
    openDialog->show();
    openDialog->raise();
    openDialog->activateWindow();
}

int DatabaseWidget::numberOfSelectedEntries() const
{
    return m_entryView->numberOfSelectedEntries();
}

int DatabaseWidget::currentEntryIndex() const
{
    return m_entryView->currentEntryIndex();
}

QStringList DatabaseWidget::customEntryAttributes() const
{
    Entry* entry = m_entryView->currentEntry();
    if (!entry) {
        return {};
    }

    if (Qafl::isActive()) return Qafl::Layout::visibleCustomAttributes(entry->attributes()); // QAFL-HOOK: hide item type metadata from copy menus
    return entry->attributes()->customKeys();
}

/*
 * Restores the focus on the group and entry provided
 */
void DatabaseWidget::restoreGroupEntryFocus(const QUuid& groupUuid, const QUuid& entryUuid)
{
    auto group = m_db->rootGroup()->findGroupByUuid(groupUuid);
    if (group) {
        m_groupView->setCurrentGroup(group);
        auto entry = group->findEntryByUuid(entryUuid, false);
        if (entry) {
            m_entryView->setCurrentEntry(entry);
        }
    }
}

bool DatabaseWidget::isGroupSelected() const
{
    return m_groupView->currentGroup();
}

bool DatabaseWidget::currentEntryHasTitle()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return false;
    }
    return !currentEntry->title().isEmpty();
}

bool DatabaseWidget::currentEntryHasUsername()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return false;
    }
    return !currentEntry->resolveMultiplePlaceholders(currentEntry->username()).isEmpty();
}

bool DatabaseWidget::currentEntryHasPassword()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return false;
    }
    return !currentEntry->resolveMultiplePlaceholders(currentEntry->password()).isEmpty();
}

bool DatabaseWidget::currentEntryHasUrl()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return false;
    }
    return !currentEntry->resolveMultiplePlaceholders(currentEntry->url()).isEmpty();
}

bool DatabaseWidget::currentEntryHasTotp()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return false;
    }
    return currentEntry->hasValidTotp();
}

#ifdef KPXC_FEATURE_SSHAGENT
bool DatabaseWidget::currentEntryHasSshKey()
{
    Entry* currentEntry = m_entryView->currentEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return false;
    }

    return KeeAgentSettings::inEntryAttachments(currentEntry->attachments());
}
#endif

#ifdef KPXC_FEATURE_BROWSER
bool DatabaseWidget::currentEntryHasPasskey()
{
    auto currentEntry = m_entryView->currentEntry();
    return currentEntry && currentEntry->hasPasskey();
}
#endif

bool DatabaseWidget::currentEntryHasNotes()
{
    auto currentEntry = currentSelectedEntry();
    Q_ASSERT(currentEntry);
    if (!currentEntry) {
        return false;
    }
    return !currentEntry->resolveMultiplePlaceholders(currentEntry->notes()).isEmpty();
}

bool DatabaseWidget::currentEntryHasAutoTypeEnabled()
{
    auto currentEntry = currentSelectedEntry();
    if (!currentEntry) {
        return false;
    }

    return currentEntry->autoTypeEnabled() && currentEntry->groupAutoTypeEnabled();
}

GroupView* DatabaseWidget::groupView()
{
    return m_groupView;
}

EntryView* DatabaseWidget::entryView()
{
    return m_entryView;
}

/**
 * Queue a routine save. Save As and lifecycle barriers report durable success synchronously.
 */
bool DatabaseWidget::save()
{
    if (isLocked()) {
        return true;
    }
    if (m_reloading || m_attemptingLock) {
        return false;
    }
    if (m_db->filePath().isEmpty()) {
        return saveAs();
    }
    m_autosaveTimer->stop();
    if (m_saveState == SaveState::Conflict && !m_db->ignoreFileChangesUntilSaved()) {
        reloadDatabaseFile(true);
        return false;
    }
    return m_db->saveAsync(saveAction(), backupFilePath(m_db->filePath()));
}

void DatabaseWidget::onSaveStateChanged(Database::SaveState state, quint64 pendingChanges, const QString& error)
{
    switch (state) {
    case Database::SaveState::Saved:
        m_saveState = SaveState::Saved;
        m_conflictPending = false;
        m_autosaveTimer->stop();
        m_saveMessageWidget->hideMessage();
        break;
    case Database::SaveState::Saving:
        m_saveState = SaveState::Saving;
        break;
    case Database::SaveState::Failed:
    case Database::SaveState::Conflict:
        m_saveState = state == Database::SaveState::Failed ? SaveState::Failed : SaveState::Conflict;
        m_saveMessageWidget->showMessage(
            state == Database::SaveState::Conflict
                ? tr("The database file changed on disk. Resolve the conflict or save a copy.")
                : tr("Writing the database failed: %1").arg(error.toHtmlEscaped()),
            MessageWidget::Error,
            MessageWidget::DisableAutoHide);
        break;
    }
    emit saveStateChanged(m_saveState, pendingChanges, error);
}

/**
 * Save database under a new user-selected filename.
 *
 * @return true on success
 */
bool DatabaseWidget::saveAs()
{
    // Never allow saving a locked database; it causes corruption
    Q_ASSERT(!isLocked());
    // Release build interlock
    if (isLocked()) {
        // We return true since a save is not required
        return true;
    }

    // Do no try to save if the database is being reloaded
    if (m_reloading) {
        return false;
    }

    QString oldFilePath = m_db->filePath();
    if (!QFileInfo::exists(oldFilePath)) {
        QString defaultFileName = config()->get(Config::DefaultDatabaseFileName).toString();
        oldFilePath =
            QDir::toNativeSeparators(FileDialog::getLastDir("db") + "/"
                                     + (defaultFileName.isEmpty() ? tr("Passwords").append(".kdbx") : defaultFileName));
    }
    const QString newFilePath = fileDialog()->getSaveFileName(
        this, tr("Save database as"), oldFilePath, tr("KeePass 2 Database").append(" (*.kdbx)"));

    bool ok = false;
    if (!newFilePath.isEmpty()) {
        QString errorMessage;
        ok = performSave(errorMessage, newFilePath);
        if (!ok) {
            showMessage(tr("Writing the database failed: %1").arg(errorMessage),
                        MessageWidget::Error,
                        true,
                        MessageWidget::LongAutoHideTimeout);
        }
    }

    return ok;
}

Database::SaveAction DatabaseWidget::saveAction()
{
    if (config()->get(Config::UseAtomicSaves).toBool()) {
        return Database::Atomic;
    }
    return config()->get(Config::UseDirectWriteSaves).toBool() ? Database::DirectWrite : Database::TempFile;
}

QString DatabaseWidget::backupFilePath(const QString& fileName)
{
    if (!config()->get(Config::BackupBeforeSave).toBool()) {
        return {};
    }

    auto pattern = config()->get(Config::BackupFilePathPattern).toString();
    if (pattern.isEmpty()) {
        pattern = config()->getDefault(Config::BackupFilePathPattern).toString();
    }
    const QFileInfo info(fileName);
    auto path = Tools::substituteBackupFilePath(pattern, info.absoluteFilePath());
    if (!path.isEmpty() && QDir::isRelativePath(path)) {
        path = QDir::cleanPath(info.absolutePath() + QDir::separator() + path);
    }
    return path;
}

bool DatabaseWidget::performSave(QString& errorMessage, const QString& fileName)
{
    const auto path = fileName.isEmpty() ? m_db->filePath() : fileName;
    return m_db->saveAs(path, saveAction(), backupFilePath(path), &errorMessage);
}

/**
 * Save copy of database under a new user-selected filename.
 *
 * @return true on success
 */
bool DatabaseWidget::saveBackup()
{
    QString oldFilePath = m_db->filePath();
    if (!QFileInfo::exists(oldFilePath)) {
        QString defaultFileName = config()->get(Config::DefaultDatabaseFileName).toString();
        oldFilePath =
            QDir::toNativeSeparators(FileDialog::getLastDir("db") + "/"
                                     + (defaultFileName.isEmpty() ? tr("Passwords").append(".kdbx") : defaultFileName));
    }

    const QString newFilePath = fileDialog()->getSaveFileName(this,
                                                              tr("Save Database Backup"),
                                                              FileDialog::getLastDir("backup", oldFilePath),
                                                              tr("KeePass 2 Database").append(" (*.kdbx)"));

    // Early out if we canceled the file selection
    if (newFilePath.isEmpty()) {
        return false;
    }

    QString error;
    const bool ok = m_db->saveCopy(newFilePath, &error);
    if (!ok) {
        // Failed to save backup, post the error
        showErrorMessage(tr("Failed to save backup database: %1").arg(error));
        return false;
    }

    FileDialog::saveLastDir("backup", newFilePath, true);
    return true;
}

void DatabaseWidget::showMessage(const QString& text,
                                 MessageWidget::MessageType type,
                                 bool showClosebutton,
                                 int autoHideTimeout)
{
    m_messageWidget->setCloseButtonVisible(showClosebutton);
    m_messageWidget->showMessage(text, type, autoHideTimeout);
}

void DatabaseWidget::showErrorMessage(const QString& errorMessage)
{
    showMessage(errorMessage, MessageWidget::MessageType::Error);
}

void DatabaseWidget::hideMessage()
{
    if (m_messageWidget->isVisible()) {
        m_messageWidget->animatedHide();
    }
}

void DatabaseWidget::dismissQuickUnlockSetup()
{
    ++m_helloEnrollGeneration;
    const bool wasEnrolling = m_enrollingHello;
    const QUuid pendingUuid = m_pendingEnrollUuid;
    m_enrollingHello = false;
    m_pendingEnrollUuid = QUuid();
    if (wasEnrolling && !pendingUuid.isNull()) {
        try {
            getQuickUnlock()->reset(pendingUuid);
        } catch (...) {
        }
    }
    if (m_helloSetupAction) {
        m_helloSetupAction->setEnabled(true);
    }
    if (m_helloSetupBanner) {
        m_helloSetupBanner->hideMessage();
    }
}

void DatabaseWidget::offerQuickUnlockSetupIfNeeded(bool shouldOffer)
{
    if (!shouldOffer || isLocked() || !m_db || !m_db->key() || !m_helloSetupBanner) {
        return;
    }

    bool enabledAndAvailable = false;
    try {
        if ((!Qafl::isActive() || Qafl::Settings::unlockPreset() != Qafl::Settings::UnlockPreset::Strict)
            && config()->get(Config::Security_QuickUnlock).toBool()) {
            enabledAndAvailable = getQuickUnlock()->isAvailable();
        }
    } catch (...) {
        enabledAndAvailable = false;
    }
    if (!enabledAndAvailable) {
        return;
    }

    const QUuid existingUuid = DatabaseOpenWidget::existingPublicUuid(m_db.data());
    if (!existingUuid.isNull()) {
        bool alreadyEnrolled = false;
        try {
            alreadyEnrolled = getQuickUnlock()->hasKey(existingUuid);
        } catch (...) {
            alreadyEnrolled = false;
        }
        if (alreadyEnrolled) {
            return;
        }
    }

    if (m_helloSetupAction) {
        m_helloSetupAction->setEnabled(true);
    }
#if defined(Q_OS_MACOS)
    const QString message = tr("Set up Touch ID so next time you can unlock with your fingerprint.");
#elif defined(Q_OS_WIN)
    const QString message =
        tr("Set up Windows Hello so next time you can unlock with your face, fingerprint or PIN.");
#else
    const QString message = tr("Set up Quick Unlock so next time you can unlock faster.");
#endif
    m_helloSetupBanner->showMessage(message, MessageWidget::Information, MessageWidget::DisableAutoHide);
}

void DatabaseWidget::startQuickUnlockSetup()
{
    if (m_enrollingHello || isLocked() || !m_db || !m_db->key()) {
        return;
    }

    QUuid uuid = DatabaseOpenWidget::existingPublicUuid(m_db.data());
    bool needsPersistPublicUuid = false;
    if (uuid.isNull()) {
        if (m_db->formatVersion() >= KeePass2::FILE_VERSION_4) {
            // Generate a candidate public UUID locally so cancelling or failing enrollment
            // never mutates or dirties a clean KDBX 4 vault.
            uuid = QUuid::createUuid();
            needsPersistPublicUuid = true;
        } else {
            dismissQuickUnlockSetup();
            return;
        }
    }

    QByteArray keyData = m_db->key()->serialize();
    const auto scrubKeyData = qScopeGuard([&keyData] {
        if (!keyData.isEmpty() && keyData.isDetached()) {
            Botan::secure_scrub_memory(keyData.data(), static_cast<size_t>(keyData.size()));
        }
        keyData.clear();
    });
    if (keyData.isEmpty()) {
        dismissQuickUnlockSetup();
        return;
    }

    m_enrollingHello = true;
    m_pendingEnrollUuid = uuid;
    const quint64 generation = ++m_helloEnrollGeneration;
    if (m_helloSetupAction) {
        m_helloSetupAction->setEnabled(false);
    }
    if (m_helloSetupBanner) {
#if defined(Q_OS_MACOS)
        m_helloSetupBanner->setText(tr("Setting up Touch ID…"));
#elif defined(Q_OS_WIN)
        m_helloSetupBanner->setText(tr("Setting up Windows Hello…"));
#else
        m_helloSetupBanner->setText(tr("Setting up Quick Unlock…"));
#endif
    }

    const quintptr parentWinId = window() ? static_cast<quintptr>(window()->winId()) : 0;
    QPointer<DatabaseWidget> self(this);
    const QWeakPointer<Database> weakDb = m_db.toWeakRef();
    auto onEnrollDone = [self, weakDb, generation, uuid, needsPersistPublicUuid](
                            QuickUnlockInterface::Outcome outcome, const QString& err) {
        auto targetDb = weakDb.toStrongRef();
        if (!self || self->m_helloEnrollGeneration != generation || self->isLocked() || !targetDb
            || self->m_db != targetDb) {
            if (outcome == QuickUnlockInterface::Outcome::Success) {
                try {
                    getQuickUnlock()->reset(uuid);
                } catch (...) {
                }
            }
            return;
        }
        self->m_enrollingHello = false;
        self->m_pendingEnrollUuid = QUuid();
        if (self->m_helloSetupAction) {
            self->m_helloSetupAction->setEnabled(true);
        }
        if (self->m_helloSetupBanner) {
            self->m_helloSetupBanner->hideMessage();
        }
        if (outcome == QuickUnlockInterface::Outcome::Success) {
            if (needsPersistPublicUuid) {
                if (!self->m_db->publicCustomData().contains(QStringLiteral("KPXC_PUBLIC_UUID"))) {
                    self->m_db->publicCustomData().insert(QStringLiteral("KPXC_PUBLIC_UUID"), uuid.toRfc4122());
                    self->m_db->markAsModified();
                } else if (DatabaseOpenWidget::existingPublicUuid(self->m_db.data()) != uuid) {
                    try {
                        getQuickUnlock()->reset(uuid);
                    } catch (...) {
                    }
                    outcome = QuickUnlockInterface::Outcome::Error;
                }
            }
            if (outcome == QuickUnlockInterface::Outcome::Success) {
                if (self->m_databaseOpenWidget) {
                    self->m_databaseOpenWidget->setLastPublicUuid(uuid);
                }
#if defined(Q_OS_MACOS)
                const QString readyMsg = tr("Touch ID is set up. Next time you can unlock with your fingerprint.");
#elif defined(Q_OS_WIN)
                const QString readyMsg =
                    tr("Windows Hello is set up. Next time you can unlock with your face, fingerprint or PIN.");
#else
                const QString readyMsg = tr("Quick Unlock is set up.");
#endif
                self->showMessage(readyMsg, MessageWidget::Positive, true, MessageWidget::DefaultAutoHideTimeout);
                return;
            }
        }
        if (outcome == QuickUnlockInterface::Outcome::UserCanceled) {
            // Cancelled: keep the vault open with zero error banner.
            return;
        }
        QString detail = err.trimmed();
        while (detail.endsWith(QLatin1Char('.'))) {
            detail.chop(1);
        }
#if defined(Q_OS_MACOS)
        const QString fallback = detail.isEmpty()
                                     ? tr("Couldn't set up Touch ID. Use your master password to unlock.")
                                     : tr("Couldn't set up Touch ID (%1). Use your master password to unlock.")
                                           .arg(detail);
#elif defined(Q_OS_WIN)
        const QString fallback = detail.isEmpty()
                                     ? tr("Couldn't set up Windows Hello. Use your master password to unlock.")
                                     : tr("Couldn't set up Windows Hello (%1). Use your master password to unlock.")
                                           .arg(detail);
#else
        const QString fallback = detail.isEmpty()
                                     ? tr("Couldn't set up Quick Unlock. Use your master password to unlock.")
                                     : tr("Couldn't set up Quick Unlock (%1). Use your master password to unlock.")
                                           .arg(detail);
#endif
        self->showMessage(fallback, MessageWidget::Warning, true, MessageWidget::LongAutoHideTimeout);
    };

    try {
        getQuickUnlock()->setKeyAsync(uuid, keyData, parentWinId, onEnrollDone);
    } catch (...) {
        onEnrollDone(QuickUnlockInterface::Outcome::Error, {});
    }
}

bool DatabaseWidget::isRecycleBinSelected() const
{
    auto group = currentGroup();
    auto entry = currentSelectedEntry();
    return (group && group->isRecycled()) || (entry && entry->isRecycled());
}

bool DatabaseWidget::hasRecycledSelectedEntries() const
{
    if (!m_entryView) {
        return false;
    }

    // Check if any of the selected entries are actually recycled
    for (auto* entry : m_entryView->selectedEntries()) {
        if (entry && entry->isRecycled()) {
            return true;
        }
    }

    return false;
}

void DatabaseWidget::emptyRecycleBin()
{
    if (!isRecycleBinSelected()) {
        return;
    }

    auto result =
        MessageBox::question(this,
                             tr("Empty recycle bin?"),
                             tr("Are you sure you want to permanently delete everything from your recycle bin?"),
                             MessageBox::Empty | MessageBox::Cancel,
                             MessageBox::Cancel);

    if (result == MessageBox::Empty) {
        m_db->emptyRecycleBin();
    }
}

void DatabaseWidget::processAutoOpen()
{
    Q_ASSERT(m_db);

    auto* autoopenGroup = m_db->rootGroup()->findGroupByPath("/AutoOpen");
    if (!autoopenGroup) {
        return;
    }

    for (const auto* entry : autoopenGroup->entries()) {
        if (entry->isExpired() || entry->url().isEmpty()
            || (entry->password().isEmpty() && entry->username().isEmpty())) {
            continue;
        }

        // Support ifDevice advanced entry, a comma separated list of computer names
        // that control whether to perform AutoOpen on this entry or not. Can be
        // negated using '!'
        auto ifDevice = entry->attribute("IfDevice");
        if (!ifDevice.isEmpty()) {
            bool loadDb = false;
            auto hostName = QHostInfo::localHostName();
            for (auto& device : ifDevice.split(",")) {
                device = device.trimmed();
                if (device.startsWith("!")) {
                    if (device.mid(1).compare(hostName, Qt::CaseInsensitive) == 0) {
                        // Machine name matched an exclusion, don't load this database
                        loadDb = false;
                        break;
                    } else {
                        // Not matching an exclusion allows loading on all machines
                        loadDb = true;
                    }
                } else if (device.compare(hostName, Qt::CaseInsensitive) == 0) {
                    // Explicitly named for loading
                    loadDb = true;
                }
            }
            if (!loadDb) {
                continue;
            }
        }

        openDatabaseFromEntry(entry);
    }
}

void DatabaseWidget::openDatabaseFromEntry(const Entry* entry, bool inBackground)
{
    auto keyFile = entry->resolveMultiplePlaceholders(entry->username());
    auto password = entry->resolveMultiplePlaceholders(entry->password());
    auto databaseUrl = entry->resolveMultiplePlaceholders(entry->url());
    if (databaseUrl.startsWith("kdbx://")) {
        databaseUrl = databaseUrl.mid(7);
    }

    QFileInfo dbFileInfo;
    if (databaseUrl.startsWith("file://")) {
        QUrl url(databaseUrl);
        dbFileInfo.setFile(url.toLocalFile());
    } else {
        dbFileInfo.setFile(databaseUrl);
        if (dbFileInfo.isRelative()) {
            QFileInfo currentpath(m_db->filePath());
            dbFileInfo.setFile(currentpath.absoluteDir(), databaseUrl);
        }
    }

    if (!dbFileInfo.isFile()) {
        showErrorMessage(tr("Could not find database file: %1").arg(databaseUrl));
        return;
    }

    QFileInfo keyFileInfo;
    if (!keyFile.isEmpty()) {
        if (keyFile.startsWith("file://")) {
            QUrl keyfileUrl(keyFile);
            keyFileInfo.setFile(keyfileUrl.toLocalFile());
        } else {
            keyFileInfo.setFile(keyFile);
            if (keyFileInfo.isRelative()) {
                QFileInfo currentpath(m_db->filePath());
                keyFileInfo.setFile(currentpath.absoluteDir(), keyFile);
            }
        }
    }

    // Request to open the database file in the background with a password and keyfile
    emit requestOpenDatabase(dbFileInfo.canonicalFilePath(), inBackground, password, keyFileInfo.canonicalFilePath());
}
