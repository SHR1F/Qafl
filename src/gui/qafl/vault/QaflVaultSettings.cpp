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

#include "gui/qafl/vault/QaflVaultSettings.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/PasswordWidget.h"
#include "gui/databasekey/KeyComponentWidget.h"
#include "gui/databasekey/KeyFileEditWidget.h"
#include "gui/databasekey/PasswordEditWidget.h"
#include "gui/databasekey/YubiKeyEditWidget.h"
#include "gui/dbsettings/DatabaseSettingsDialog.h"
#include "gui/dbsettings/DatabaseSettingsWidgetDatabaseKey.h"
#include "gui/dbsettings/DatabaseSettingsWidgetEncryption.h"

#include <QAbstractButton>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItem>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>
#include <QVector>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <functional>
#include <memory>

namespace Qafl::VaultSettings
{
    namespace
    {
        using namespace Qafl::SettingsPages;

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::VaultSettings)
        };

        class StoredBrowserKeyItem final : public QStandardItem
        {
        public:
            using QStandardItem::QStandardItem;

            QVariant data(int role) const override
            {
                if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
                    return QStringLiteral("••••••••");
                }
                return QStandardItem::data(role);
            }
        };

        class StoredBrowserKeyEditor final : public QStyledItemDelegate
        {
        public:
            using QStyledItemDelegate::QStyledItemDelegate;

            QWidget* createEditor(QWidget* parent,
                                  const QStyleOptionViewItem&,
                                  const QModelIndex&) const override
            {
                auto* editor = new QLineEdit(parent);
                editor->setEchoMode(QLineEdit::Password);
                return editor;
            }
        };

        void addLineEditOption(CalmPage& page,
                               Section& section,
                               QLabel* label,
                               QLineEdit* edit,
                               const QString& description,
                               bool forceLtr = false)
        {
            if (!edit) {
                return;
            }
            const bool hidden = edit->isHidden();
            auto* row = new QWidget(section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->setSpacing(Metrics::s(Metrics::Space1));

            if (label) {
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                label->setBuddy(edit);
                rowLayout->addWidget(label);
            }
            if (forceLtr) {
                edit->setLayoutDirection(Qt::LeftToRight);
            }
            edit->setAccessibleDescription(description);
            rowLayout->addWidget(edit);
            rowLayout->addWidget(makeCaption(row, description));

            section.optionsLayout->addWidget(row);
            if (hidden) {
                row->hide();
            } else {
                ++section.visibleOptions;
            }
            page.tabOrder.append(edit);
        }

        void addPickerOption(CalmPage& page,
                             Section& section,
                             QLabel* label,
                             QPushButton* pickerButton,
                             QPushButton* clearButton,
                             const QString& description)
        {
            if (!pickerButton) {
                return;
            }
            auto* row = new QWidget(section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->setSpacing(Metrics::s(Metrics::Space1));

            auto* top = new QHBoxLayout();
            top->setContentsMargins(0, 0, 0, 0);
            top->setSpacing(Metrics::s(Metrics::Space2));
            if (label) {
                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                label->setBuddy(pickerButton);
                top->addWidget(label, 1);
            }
            pickerButton->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
            pickerButton->setMinimumHeight(Metrics::s(32));
            pickerButton->setIconSize(Metrics::size(18, 18));
            pickerButton->setText(Text::tr("Choose…"));
            Type::apply(pickerButton, Type::controlLabelRegular);
            pickerButton->setAccessibleDescription(description);
            top->addWidget(pickerButton, 0);
            if (clearButton) {
                clearButton->setAccessibleDescription(description);
                top->addWidget(clearButton, 0);
            }
            rowLayout->addLayout(top);
            rowLayout->addWidget(makeCaption(row, description));

            section.optionsLayout->addWidget(row);
            ++section.visibleOptions;
            page.tabOrder.append(pickerButton);
            if (clearButton) {
                page.tabOrder.append(clearButton);
            }
        }

        void addActionOption(CalmPage& page, Section& section, QPushButton* button, const QString& description)
        {
            if (!button) {
                return;
            }
            auto* row = new QWidget(section.widget);
            auto* rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->setSpacing(Metrics::s(Metrics::Space1));

            button->setAccessibleDescription(description);
            rowLayout->addWidget(button, 0, Qt::AlignLeading);
            rowLayout->addWidget(makeCaption(row, description));

            section.optionsLayout->addWidget(row);
            ++section.visibleOptions;
            page.tabOrder.append(button);
        }

        QFrame* makeDivider(QWidget* parent)
        {
            auto* divider = new QFrame(parent);
            divider->setProperty("qaflSettingsDivider", true);
            divider->setFrameShape(QFrame::NoFrame);
            return divider;
        }

        void polishCredentialEditArea(KeyComponentWidget* comp)
        {
            if (!comp) {
                return;
            }
            if (qobject_cast<PasswordEditWidget*>(comp)) {
                auto* enterEdit = comp->findChild<PasswordWidget*>("enterPasswordEdit");
                auto* repeatEdit = comp->findChild<PasswordWidget*>("repeatPasswordEdit");
                if (auto* enterLabel = comp->findChild<QLabel*>("enterPasswordLabel"); enterLabel && enterEdit) {
                    enterLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    enterLabel->setBuddy(enterEdit);
                }
                if (auto* repeatLabel = comp->findChild<QLabel*>("repeatPasswordLabel"); repeatLabel && repeatEdit) {
                    repeatLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    repeatLabel->setBuddy(repeatEdit);
                }
                for (auto* pw : {enterEdit, repeatEdit}) {
                    if (!pw) {
                        continue;
                    }
                    pw->setMinimumWidth(Metrics::s(220));
                    if (auto* line = pw->findChild<QLineEdit*>("passwordEdit")) {
                        Type::applyMono(line);
                    }
                }
            } else if (qobject_cast<KeyFileEditWidget*>(comp)) {
                if (auto* line = comp->findChild<QLineEdit*>("keyFileLineEdit")) {
                    line->setLayoutDirection(Qt::LeftToRight);
                    if (line->accessibleName().isEmpty()) {
                        line->setAccessibleName(Text::tr("Key file path"));
                    }
                }
                for (const auto* name : {"instructions", "instructions_2"}) {
                    if (auto* label = comp->findChild<QLabel*>(QLatin1String(name))) {
                        label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                        label->setProperty("qaflSecondary", true);
                        Type::apply(label, Type::caption);
                        Qafl::repolish(label);
                    }
                }
            } else if (qobject_cast<YubiKeyEditWidget*>(comp)) {
                if (auto* combo = comp->findChild<QComboBox*>("comboChallengeResponse")) {
                    combo->setMinimumWidth(qMax(combo->minimumWidth(), Metrics::s(ComboMinWidth)));
                }
            }
        }

        class VaultSettingsController final : public QObject
        {
        public:
            explicit VaultSettingsController(DatabaseSettingsDialog* dialog)
                : QObject(dialog)
                , m_dialog(dialog)
                , m_categories(dialog->findChild<QListWidget*>("categoryList"))
                , m_stack(dialog->findChild<QStackedWidget*>("stackedWidget"))
            {
                setObjectName(QStringLiteral("qaflVaultSettingsController"));
                m_dialog->installEventFilter(this);

                configureCategoryList(m_categories);
                m_categories->setProperty("qaflVaultSettingsCategories", true);
                m_categories->setFrameShape(QFrame::NoFrame);
                m_categories->viewport()->setAutoFillBackground(false);
                // Pages build on first show (ensurePagesBuilt): every DatabaseWidget constructs
                // a DatabaseSettingsDialog, and building its pages at cold start cost ~70 ms
                // for a dialog nobody has opened yet. Show runs before the first paint.
            }

            void ensurePagesBuilt()
            {
                if (m_pagesBuilt) {
                    return;
                }
                m_pagesBuilt = true;
                buildPages();
                updateSidebarWidth(m_categories);
            }

            void showSecurityPage(int index)
            {
                ensurePagesBuilt();
                const int target = (index == 1 && m_encryptionPageIndex >= 0) ? m_encryptionPageIndex
                                                                              : m_securityPageIndex;
                if (target >= 0) {
                    m_dialog->setCurrentPage(target);
                }
            }

            void showRemoteSection()
            {
                ensurePagesBuilt();
                if (m_maintenancePageIndex >= 0) {
                    m_dialog->setCurrentPage(m_maintenancePageIndex);
                    if (m_maintenanceScroll && m_remoteSectionWidget) {
                        m_maintenanceScroll->ensureWidgetVisible(m_remoteSectionWidget, 20, 40);
                    }
                }
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_dialog) {
                    switch (event->type()) {
                    case QEvent::Show:
                        ensurePagesBuilt();
                        for (const auto& sync : m_credentialSyncCallbacks) {
                            sync();
                        }
                        refreshSecurityTabOrder();
                        refreshSliderDirection();
                        break;
                    case QEvent::FontChange:
                        updateSidebarWidth(m_categories);
                        refreshGroupBoxMargins();
                        break;
                    case QEvent::PaletteChange:
                    case QEvent::LayoutDirectionChange:
                        refreshSliderDirection();
                        m_categories->viewport()->update();
                        break;
                    default:
                        break;
                    }
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            struct CredentialEntry
            {
                QPointer<KeyComponentWidget> component;
                QPointer<QPushButton> addButton;
                QPointer<QPushButton> changeButton;
                QPointer<QPushButton> removeButton;
                QPointer<QPushButton> cancelButton;
            };

            void buildPages()
            {
                const QSignalBlocker stackBlocker(m_stack);
                const QSignalBlocker listBlocker(m_categories);

                QWidget* generalWidget = nullptr;
                QTabWidget* securityTabs = nullptr;
                QWidget* remoteWidget = nullptr;
                QWidget* browserWidget = nullptr;
                QWidget* keeShareWidget = nullptr;
                QWidget* fdoSecretsWidget = nullptr;
                QWidget* maintenanceWidget = nullptr;

                const int initialCount = m_stack->count();
                for (int i = 0; i < initialCount; ++i) {
                    QWidget* stacked = m_stack->widget(0);
                    if (m_categories->count() > 0) {
                        delete m_categories->takeItem(0);
                    }
                    m_stack->removeWidget(stacked);

                    QWidget* content = stacked;
                    auto* wrapper = qobject_cast<QScrollArea*>(stacked);
                    if (wrapper && wrapper->widget()) {
                        content = wrapper->takeWidget();
                    }
                    content->setParent(m_dialog);

                    const auto name = content->objectName();
                    if (name == QLatin1String("DatabaseSettingsWidgetGeneral")) {
                        generalWidget = content;
                    } else if (name == QLatin1String("securityTabWidget")) {
                        securityTabs = qobject_cast<QTabWidget*>(content);
                    } else if (name == QLatin1String("DatabaseSettingsWidgetRemote")) {
                        remoteWidget = content;
                    } else if (name == QLatin1String("DatabaseSettingsWidgetBrowser")) {
                        browserWidget = content;
                    } else if (name == QLatin1String("DatabaseSettingsWidgetKeeShare")) {
                        keeShareWidget = content;
                    } else if (name == QLatin1String("DatabaseSettingsWidgetFdoSecrets")) {
                        fdoSecretsWidget = content;
                    } else if (name == QLatin1String("DatabaseSettingsWidgetMaintenance")) {
                        maintenanceWidget = content;
                    }

                    if (wrapper && wrapper != content) {
                        delete wrapper;
                    }
                }
                m_categories->clear();

                DatabaseSettingsWidgetDatabaseKey* keyWidget = nullptr;
                DatabaseSettingsWidgetEncryption* encryptionWidget = nullptr;
                if (securityTabs) {
                    keyWidget = securityTabs->findChild<DatabaseSettingsWidgetDatabaseKey*>();
                    encryptionWidget = securityTabs->findChild<DatabaseSettingsWidgetEncryption*>();

                    QScrollArea* keyScroll = nullptr;
                    if (securityTabs->count() > 0) {
                        keyScroll = qobject_cast<QScrollArea*>(securityTabs->widget(0));
                        if (keyScroll && keyScroll->widget() == keyWidget) {
                            keyScroll->takeWidget();
                        }
                    }
                    while (securityTabs->count() > 0) {
                        securityTabs->removeTab(0);
                    }
                    if (keyScroll) {
                        delete keyScroll;
                    }
                    if (keyWidget) {
                        keyWidget->setParent(m_dialog);
                    }
                    if (encryptionWidget) {
                        encryptionWidget->setParent(m_dialog);
                    }
                }

                buildGeneralPage(generalWidget);
                buildSecurityPage(keyWidget, securityTabs);
                buildEncryptionPage(encryptionWidget);
                if (browserWidget) {
                    buildBrowserPage(browserWidget);
                }
                buildMaintenancePage(maintenanceWidget, remoteWidget, keeShareWidget, fdoSecretsWidget);

                m_categories->setCurrentRow(0);
                m_stack->setCurrentIndex(0);
            }

            int registerPage(const QString& title, const char* iconName, QScrollArea* page)
            {
                const int index = m_stack->addWidget(page);
                auto* item = new QListWidgetItem(icons()->icon(QLatin1String(iconName)), title);
                m_categories->addItem(item);
                return index;
            }

            void buildGeneralPage(QWidget* generalWidget)
            {
                auto page = createScrollPage(m_stack, "qaflVaultGeneralScroll", "qaflVaultGeneralPage");

                // Section 1: Vault details
                auto details = addSection(page, Text::tr("Vault details"), "qaflVaultSectionDetails");
                addLineEditOption(page,
                                  details,
                                  findWidget<QLabel>(generalWidget, "dbNameLabel"),
                                  findWidget<QLineEdit>(generalWidget, "dbNameEdit"),
                                  Text::tr("Name shown in the vault switcher and window title."));
                addLineEditOption(page,
                                  details,
                                  findWidget<QLabel>(generalWidget, "dbDescriptionLabel"),
                                  findWidget<QLineEdit>(generalWidget, "dbDescriptionEdit"),
                                  Text::tr("Optional notes about what this vault is used for."));
                addLineEditOption(page,
                                  details,
                                  findWidget<QLabel>(generalWidget, "defaultUsernameLabel"),
                                  findWidget<QLineEdit>(generalWidget, "defaultUsernameEdit"),
                                  Text::tr("Pre-filled as the username when you create a new item."));
                finalizeSection(details);

                // Section 2: Unlock screen display (public metadata)
                auto publicMeta = addSection(page, Text::tr("Unlock screen display"), "qaflVaultSectionPublic");
                if (auto* warningLabel = findWidget<QLabel>(generalWidget, "warningLabel")) {
                    warningLabel->setWordWrap(true);
                    warningLabel->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                    warningLabel->setProperty("qaflSecondary", true);
                    Type::apply(warningLabel, Type::caption);
                    Qafl::repolish(warningLabel);
                    publicMeta.optionsLayout->addWidget(warningLabel);
                }
                addLineEditOption(page,
                                  publicMeta,
                                  findWidget<QLabel>(generalWidget, "dbPublicSummaryLabel"),
                                  findWidget<QLineEdit>(generalWidget, "dbPublicName"),
                                  Text::tr("Visible before you unlock the vault, such as on the unlock screen."));
                addPickerOption(page,
                                publicMeta,
                                findWidget<QLabel>(generalWidget, "dbPublicColorLabel"),
                                findWidget<QPushButton>(generalWidget, "dbPublicColorButton"),
                                findWidget<QPushButton>(generalWidget, "dbPublicColorClearButton"),
                                Text::tr("Accent color shown for this vault before it is unlocked."));
                auto* iconButton = findWidget<QPushButton>(generalWidget, "dbPublicIconButton");
                if (iconButton && iconButton->accessibleName().isEmpty()) {
                    iconButton->setAccessibleName(Text::tr("Database public display icon chooser"));
                }
                addPickerOption(page,
                                publicMeta,
                                findWidget<QLabel>(generalWidget, "dbPublicIconLabel"),
                                iconButton,
                                findWidget<QPushButton>(generalWidget, "dbPublicIconClearButton"),
                                Text::tr("Icon shown for this vault before it is unlocked."));
                finalizeSection(publicMeta);

                // Section 3: Recycle bin and history
                auto history = addSection(page, Text::tr("Recycle bin and history"), "qaflVaultSectionHistory");
                addCheckOption(page,
                               history,
                               findWidget<QCheckBox>(generalWidget, "recycleBinEnabledCheckBox"),
                               Text::tr("Move deleted items to the recycle bin instead of removing them right away."));
                addCheckSpinOption(page,
                                   history,
                                   findWidget<QCheckBox>(generalWidget, "historyMaxItemsCheckBox"),
                                   findWidget<QSpinBox>(generalWidget, "historyMaxItemsSpinBox"),
                                   Text::tr("Keep up to this many previous versions of each item when you edit it."));
                addCheckSpinOption(page,
                                   history,
                                   findWidget<QCheckBox>(generalWidget, "historyMaxSizeCheckBox"),
                                   findWidget<QSpinBox>(generalWidget, "historyMaxSizeSpinBox"),
                                   Text::tr("Remove the oldest item history when an item's history exceeds this size."));
                finalizeSection(history);

                // Section 4: Saving and storage
                auto storage = addSection(page, Text::tr("Saving and storage"), "qaflVaultSectionStorage");
                addCheckOption(page,
                               storage,
                               findWidget<QCheckBox>(generalWidget, "compressionCheckbox"),
                               Text::tr("Compress vault data with GZip to keep the file smaller."));
                addCheckSpinOption(page,
                                   storage,
                                   findWidget<QCheckBox>(generalWidget, "autosaveDelayCheckBox"),
                                   findWidget<QSpinBox>(generalWidget, "autosaveDelaySpinBox"),
                                   Text::tr("Wait this many minutes after a change before saving automatically."));
                finalizeSection(storage);

                if (generalWidget) {
                    generalWidget->setParent(page.host);
                    generalWidget->hide();
                }

                // Tier 1 Sync & Mobile Companion guidance.
                DatabaseWidget* dbWidget = nullptr;
                for (QObject* p = m_dialog; p; p = p->parent()) {
                    if (auto* candidate = qobject_cast<DatabaseWidget*>(p)) {
                        dbWidget = candidate;
                        break;
                    }
                }
                if (!dbWidget && m_dialog->window()) {
                    if (auto* tabs = m_dialog->window()->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                        dbWidget = tabs->currentDatabaseWidget();
                    }
                }
                const auto db = dbWidget ? dbWidget->database() : QSharedPointer<Database>();
                const QString vaultPath = db ? db->filePath() : QString();

                auto syncSection = addSection(page, Text::tr("Sync and mobile"), "qaflVaultSectionSyncMobile");
                const QString normPath = QDir::fromNativeSeparators(vaultPath).toLower();
                QString syncProvider;
                if (normPath.contains(QLatin1String("/onedrive"))) {
                    syncProvider = QStringLiteral("OneDrive");
                } else if (normPath.contains(QLatin1String("/dropbox"))) {
                    syncProvider = QStringLiteral("Dropbox");
                } else if (normPath.contains(QLatin1String("/google drive"))
                           || normPath.contains(QLatin1String("/my drive"))) {
                    syncProvider = QStringLiteral("Google Drive");
                } else if (normPath.contains(QLatin1String("/syncthing"))) {
                    syncProvider = QStringLiteral("Syncthing");
                } else if (normPath.contains(QLatin1String("/icloud"))) {
                    syncProvider = QStringLiteral("iCloud Drive");
                }
                auto* syncStatus = new QLabel(syncSection.widget);
                syncStatus->setObjectName(QStringLiteral("qaflVaultSyncStatus"));
                syncStatus->setTextFormat(Qt::PlainText);
                syncStatus->setWordWrap(true);
                Type::apply(syncStatus, Type::body);
                syncStatus->setText(syncProvider.isEmpty()
                                        ? Text::tr("Save this vault in your OneDrive, Dropbox, or Google Drive folder "
                                                   "to keep an encrypted copy synced across devices.")
                                        : Text::tr("Tier 1 Cloud Sync active via %1. Your encrypted .kdbx file syncs "
                                                   "automatically with conflict-safe entry merging.")
                                              .arg(syncProvider));
                syncSection.optionsLayout->addWidget(syncStatus);
                ++syncSection.visibleOptions;
                syncSection.optionsLayout->addWidget(
                    makeCaption(syncSection.widget,
                                Text::tr("Mobile companions: open the same .kdbx vault with KeePassDX (Android) "
                                         "or Strongbox (iOS).")));
                auto* mergeBtn = new QPushButton(Text::tr("Merge another copy…"), syncSection.widget);
                mergeBtn->setObjectName(QStringLiteral("qaflVaultMergeCopyButton"));
                mergeBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
                mergeBtn->setEnabled(dbWidget != nullptr);
                connect(mergeBtn, &QPushButton::clicked, syncSection.widget, [this, dbWidget] {
                    if (QWidget* win = dbWidget ? dbWidget->window() : nullptr) {
                        if (auto* mergeAction = win->findChild<QAction*>(QStringLiteral("actionDatabaseMerge"));
                            mergeAction && mergeAction->isEnabled()) {
                            mergeAction->trigger();
                        }
                    }
                });
                syncSection.optionsLayout->addWidget(mergeBtn, 0, Qt::AlignLeading);
                page.tabOrder.append(mergeBtn);
                finalizeSection(syncSection);

                // Backup History with non-destructive "Open backup as copy..." (scanned off the GUI thread).
                auto backupsSection = addSection(page, Text::tr("Backup history"), "qaflVaultSectionBackups");
                auto* backupList = new QListWidget(backupsSection.widget);
                backupList->setObjectName(QStringLiteral("qaflVaultBackupList"));
                backupList->setMinimumHeight(Metrics::s(88));
                backupList->setMaximumHeight(Metrics::s(160));
                backupsSection.optionsLayout->addWidget(backupList);
                ++backupsSection.visibleOptions;
                page.tabOrder.append(backupList);

                auto* openCopyBtn = new QPushButton(Text::tr("Open backup as copy…"), backupsSection.widget);
                openCopyBtn->setObjectName(QStringLiteral("qaflVaultOpenBackupButton"));
                openCopyBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
                openCopyBtn->setEnabled(false);

                struct VaultBackupEntry
                {
                    QString fileName;
                    QString absolutePath;
                    QDateTime lastModified;
                };

                if (vaultPath.isEmpty()) {
                    auto* emptyItem = new QListWidgetItem(
                        Text::tr("No local backup files found next to this vault yet."), backupList);
                    emptyItem->setFlags(Qt::NoItemFlags);
                } else {
                    auto* loadingItem = new QListWidgetItem(Text::tr("Checking for local backups…"), backupList);
                    loadingItem->setFlags(Qt::NoItemFlags);

                    const QString backupPattern = config()->get(Config::BackupFilePathPattern).toString();
                    auto* watcher = new QFutureWatcher<QVector<VaultBackupEntry>>(backupsSection.widget);
                    QPointer<QListWidget> safeList(backupList);
                    QPointer<QPushButton> safeBtn(openCopyBtn);
                    connect(watcher, &QFutureWatcher<QVector<VaultBackupEntry>>::finished, backupsSection.widget, [watcher, safeList, safeBtn] {
                        const QVector<VaultBackupEntry> foundBackups = watcher->result();
                        watcher->deleteLater();
                        if (!safeList || !safeBtn) {
                            return;
                        }
                        safeList->clear();
                        const int limit = qMin<int>(5, foundBackups.size());
                        for (int i = 0; i < limit; ++i) {
                            const auto& fi = foundBackups.at(i);
                            auto* item = new QListWidgetItem(
                                QStringLiteral("%1  ·  %2")
                                    .arg(Qafl::isolateLtr(fi.fileName), Qafl::formatDateTime(fi.lastModified)),
                                safeList);
                            item->setData(Qt::UserRole, fi.absolutePath);
                        }
                        if (limit == 0) {
                            auto* emptyItem = new QListWidgetItem(
                                Text::tr("No local backup files found next to this vault yet."), safeList);
                            emptyItem->setFlags(Qt::NoItemFlags);
                            safeBtn->setEnabled(false);
                        } else {
                            safeList->setCurrentRow(0);
                            safeBtn->setEnabled(true);
                        }
                    });
                    watcher->setFuture(QtConcurrent::run([vaultPath, backupPattern]() -> QVector<VaultBackupEntry> {
                        QVector<VaultBackupEntry> foundBackups;
                        const QFileInfo vaultInfo(vaultPath);
                        QSet<QString> seenPaths;
                        const QString resolvedPattern = Tools::substituteBackupFilePath(backupPattern, vaultPath);
                        QList<QDir> dirs{vaultInfo.dir()};
                        if (!resolvedPattern.isEmpty()) {
                            const QFileInfo patternInfo(resolvedPattern);
                            if (patternInfo.dir().exists() && !dirs.contains(patternInfo.dir())) {
                                dirs.append(patternInfo.dir());
                            }
                        }
                        const QString basePrefix = vaultInfo.completeBaseName();
                        for (const QDir& dir : dirs) {
                            for (const QFileInfo& candidate :
                                 dir.entryInfoList({basePrefix + QStringLiteral("*.kdbx")},
                                                   QDir::Files | QDir::Readable,
                                                   QDir::Time)) {
                                const QString abs = candidate.absoluteFilePath();
                                if (abs != vaultInfo.absoluteFilePath() && !seenPaths.contains(abs)) {
                                    seenPaths.insert(abs);
                                    foundBackups.append({candidate.fileName(), abs, candidate.lastModified()});
                                }
                            }
                        }
                        std::sort(foundBackups.begin(),
                                  foundBackups.end(),
                                  [](const VaultBackupEntry& a, const VaultBackupEntry& b) {
                                      return a.lastModified > b.lastModified;
                                  });
                        return foundBackups;
                    }));
                }

                connect(openCopyBtn, &QPushButton::clicked, backupsSection.widget, [backupList, dbWidget] {
                    const auto* item = backupList->currentItem();
                    const QString srcPath = item ? item->data(Qt::UserRole).toString() : QString();
                    if (srcPath.isEmpty() || !QFileInfo::exists(srcPath)) {
                        return;
                    }
                    const QFileInfo srcInfo(srcPath);
                    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
                    const QString copyPath = srcInfo.dir().filePath(
                        QStringLiteral("%1-restored-copy-%2.kdbx").arg(srcInfo.completeBaseName(), stamp));
                    if (QFile::copy(srcPath, copyPath) && dbWidget && dbWidget->window()) {
                        if (auto* tabs = dbWidget->window()->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                            tabs->addDatabaseTab(copyPath);
                        }
                    }
                });
                backupsSection.optionsLayout->addWidget(openCopyBtn, 0, Qt::AlignLeading);
                page.tabOrder.append(openCopyBtn);
                finalizeSection(backupsSection);

                applyTabOrder(page.tabOrder, true);
                registerPage(Text::tr("General"), "preferences-other", page.scroll);
            }

            void addCredentialRow(Section& section,
                                  KeyComponentWidget* comp,
                                  const char* keyId,
                                  const QString& title,
                                  const QString& helpText,
                                  bool addTopDivider)
            {
                if (!comp) {
                    return;
                }
                if (addTopDivider) {
                    section.optionsLayout->addWidget(makeDivider(section.widget));
                }

                comp->setParent(section.widget);
                comp->show();
                section.optionsLayout->addWidget(comp);
                ++section.visibleOptions;

                auto* group = comp->findChild<QGroupBox*>("groupBox");
                auto* compStack = comp->findChild<QStackedWidget*>("stackedWidget");
                auto* addBtn = comp->findChild<QPushButton*>("addButton");
                auto* changeBtn = comp->findChild<QPushButton*>("changeButton");
                auto* removeBtn = comp->findChild<QPushButton*>("removeButton");
                auto* cancelBtn = comp->findChild<QPushButton*>("cancelButton");
                auto* descLabel = comp->findChild<QLabel*>("componentDescription");
                auto* changeLabel = comp->findChild<QLabel*>("changeOrRemoveLabel");
                auto* editPage = comp->findChild<QWidget*>("editPage");
                auto* editButtonsRow = editPage ? editPage->findChild<QHBoxLayout*>("horizontalLayout_2") : nullptr;

                if (!group || !compStack) {
                    return;
                }

                group->setStyleSheet({});
                group->setTitle({});
                styleProperty(group, "qaflFlatGroup", true);
                group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                if (auto* groupLayout = qobject_cast<QVBoxLayout*>(group->layout())) {
                    groupLayout->setContentsMargins(0, 0, 0, 0);
                    groupLayout->setSpacing(Metrics::s(10));
                }

                if (descLabel) {
                    descLabel->hide();
                }
                if (changeLabel) {
                    changeLabel->hide();
                }

                auto* rowWidget = new QWidget(group);
                rowWidget->setObjectName(QStringLiteral("qaflCredentialRow_%1").arg(QLatin1String(keyId)));
                auto* rowLayout = new QHBoxLayout(rowWidget);
                rowLayout->setContentsMargins(0, 0, 0, 0);
                rowLayout->setSpacing(Metrics::s(Metrics::Space3));

                auto* infoCol = new QVBoxLayout();
                infoCol->setContentsMargins(0, 0, 0, 0);
                infoCol->setSpacing(Metrics::s(2));

                auto* titleRow = new QHBoxLayout();
                titleRow->setContentsMargins(0, 0, 0, 0);
                titleRow->setSpacing(Metrics::s(Metrics::Space2));

                auto* titleLabel = new QLabel(title, rowWidget);
                titleLabel->setTextFormat(Qt::PlainText);
                titleLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(titleLabel, Type::bodyStrong);
                titleRow->addWidget(titleLabel, 0);

                auto* statusLabel = new QLabel(rowWidget);
                statusLabel->setObjectName(QStringLiteral("qaflCredentialStatus_%1").arg(QLatin1String(keyId)));
                statusLabel->setTextFormat(Qt::PlainText);
                statusLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                statusLabel->setProperty("qaflSecondary", true);
                Type::apply(statusLabel, Type::caption);
                titleRow->addWidget(statusLabel, 0);
                titleRow->addStretch(1);

                infoCol->addLayout(titleRow);
                infoCol->addWidget(makeCaption(rowWidget, helpText));
                rowLayout->addLayout(infoCol, 1);

                if (addBtn) {
                    addBtn->setAccessibleDescription(helpText);
                    rowLayout->addWidget(addBtn, 0, Qt::AlignVCenter);
                }
                if (changeBtn) {
                    changeBtn->setAccessibleDescription(helpText);
                    rowLayout->addWidget(changeBtn, 0, Qt::AlignVCenter);
                }
                if (removeBtn && editButtonsRow) {
                    styleProperty(removeBtn, "qaflDialogAction", "ghost");
                    removeBtn->setAccessibleDescription(Text::tr("Remove this credential from the vault key."));
                    editButtonsRow->insertWidget(0, removeBtn);
                }
                if (cancelBtn) {
                    cancelBtn->setAccessibleDescription(Text::tr("Discard changes to this credential."));
                }

                if (auto* groupLayout = qobject_cast<QVBoxLayout*>(group->layout())) {
                    groupLayout->insertWidget(0, rowWidget);
                }

                auto wasSetBeforeEdit = std::make_shared<bool>(comp->visiblePage() == KeyComponentWidget::Page::LeaveOrRemove);
                auto sync = [this, comp, compStack, statusLabel, addBtn, changeBtn, removeBtn, wasSetBeforeEdit] {
                    const auto currentPage = comp->visiblePage();
                    const bool editing = (currentPage == KeyComponentWidget::Page::Edit);
                    if (!editing) {
                        *wasSetBeforeEdit = (currentPage == KeyComponentWidget::Page::LeaveOrRemove);
                    }
                    const bool isSet = editing ? *wasSetBeforeEdit
                                               : (currentPage == KeyComponentWidget::Page::LeaveOrRemove);

                    statusLabel->setText(isSet ? Text::tr("Set") : Text::tr("Not set"));
                    if (addBtn) {
                        addBtn->setVisible(!editing && !isSet);
                    }
                    if (changeBtn) {
                        changeBtn->setVisible(!editing && isSet);
                    }
                    if (removeBtn) {
                        removeBtn->setVisible(editing && *wasSetBeforeEdit);
                    }
                    compStack->setVisible(editing);
                    if (editing) {
                        polishCredentialEditArea(comp);
                    }
                    refreshSecurityTabOrder();
                };

                m_credentials.append({comp, addBtn, changeBtn, removeBtn, cancelBtn});
                m_credentialSyncCallbacks.append(sync);

                connect(comp, &KeyComponentWidget::componentAddChanged, this, [sync](bool) { sync(); });
                connect(compStack, &QStackedWidget::currentChanged, this, [sync](int) { sync(); });
                sync();
            }

            void refreshSecurityTabOrder()
            {
                QVector<QWidget*> order;
                for (const auto& entry : m_credentials) {
                    if (!entry.component) {
                        continue;
                    }
                    if (entry.addButton) {
                        order.append(entry.addButton);
                    }
                    if (entry.changeButton) {
                        order.append(entry.changeButton);
                    }
                    if (entry.component->visiblePage() == KeyComponentWidget::Page::Edit) {
                        if (auto* enterEdit = entry.component->findChild<PasswordWidget*>("enterPasswordEdit")) {
                            if (auto* line = enterEdit->findChild<QLineEdit*>("passwordEdit")) {
                                order.append(line);
                            }
                        }
                        if (auto* repeatEdit = entry.component->findChild<PasswordWidget*>("repeatPasswordEdit")) {
                            if (auto* line = repeatEdit->findChild<QLineEdit*>("passwordEdit")) {
                                order.append(line);
                            }
                        }
                        if (auto* createBtn = entry.component->findChild<QPushButton*>("createKeyFileButton")) {
                            order.append(createBtn);
                        }
                        if (auto* pathEdit = entry.component->findChild<QLineEdit*>("keyFileLineEdit")) {
                            order.append(pathEdit);
                        }
                        if (auto* browseBtn = entry.component->findChild<QPushButton*>("browseKeyFileButton")) {
                            order.append(browseBtn);
                        }
                        if (auto* combo = entry.component->findChild<QComboBox*>("comboChallengeResponse")) {
                            order.append(combo);
                        }
                        if (auto* refreshBtn = entry.component->findChild<QPushButton*>("refreshHardwareKeys")) {
                            order.append(refreshBtn);
                        }
                    }
                    if (entry.removeButton) {
                        order.append(entry.removeButton);
                    }
                    if (entry.cancelButton) {
                        order.append(entry.cancelButton);
                    }
                }
                applyTabOrder(order, true);
            }

            void buildSecurityPage(DatabaseSettingsWidgetDatabaseKey* keyWidget, QTabWidget* securityTabs)
            {
                auto page = createScrollPage(m_stack, "qaflVaultSecurityScroll", "qaflVaultSecurityPage");

                auto credentials = addSection(page, Text::tr("Database credentials"), "qaflVaultSectionCredentials");
                if (keyWidget) {
                    auto* passwordWidget = keyWidget->findChild<PasswordEditWidget*>();
                    auto* keyFileWidget = keyWidget->findChild<KeyFileEditWidget*>();
                    auto* hardwareWidget = keyWidget->findChild<YubiKeyEditWidget*>();

                    addCredentialRow(credentials,
                                     passwordWidget,
                                     "password",
                                     Text::tr("Password"),
                                     Text::tr("Primary way to unlock this vault."),
                                     false);
                    addCredentialRow(credentials,
                                     keyFileWidget,
                                     "keyfile",
                                     Text::tr("Key file"),
                                     Text::tr("An extra file required alongside your password to unlock this vault."),
                                     true);
                    addCredentialRow(credentials,
                                     hardwareWidget,
                                     "hardware",
                                     Text::tr("Hardware key"),
                                     Text::tr("A YubiKey or OnlyKey programmed for challenge-response."),
                                     true);

                    keyWidget->setParent(page.host);
                    keyWidget->hide();
                }
                if (securityTabs) {
                    securityTabs->setParent(page.host);
                    securityTabs->hide();
                }
                finalizeSection(credentials);

                refreshSecurityTabOrder();
                m_securityPageIndex = registerPage(Text::tr("Security"), "security-high", page.scroll);
            }

            void buildEncryptionPage(DatabaseSettingsWidgetEncryption* encryptionWidget)
            {
                auto page = createScrollPage(m_stack, "qaflVaultEncryptionScroll", "qaflVaultEncryptionPage");

                QWidget* encContents = nullptr;
                if (encryptionWidget) {
                    if (auto* innerScroll = encryptionWidget->findChild<QScrollArea*>("scrollArea")) {
                        encContents = innerScroll->takeWidget();
                    }
                    if (!encContents) {
                        encContents = encryptionWidget->findChild<QWidget*>("scrollAreaWidgetContents");
                    }
                }

                // Section 1: Database format
                auto format = addSection(page, Text::tr("Database format"), "qaflVaultSectionFormat");
                auto* compatLabel = findWidget<QLabel>(encContents, "compatibilityLabel", encryptionWidget);
                if (compatLabel) {
                    Type::apply(compatLabel, Type::body);
                }
                addLabeledOption(page,
                                 format,
                                 compatLabel,
                                 findWidget<QComboBox>(encContents, "compatibilitySelection", encryptionWidget),
                                 Text::tr("Use KDBX 4 unless you need to open this vault in an older app."));
                if (auto* cannotChange = findWidget<QLabel>(encContents, "formatCannotBeChanged", encryptionWidget)) {
                    cannotChange->setWordWrap(true);
                    cannotChange->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                    cannotChange->setProperty("qaflSecondary", true);
                    Type::apply(cannotChange, Type::caption);
                    Qafl::repolish(cannotChange);
                    format.optionsLayout->addWidget(cannotChange);
                }
                finalizeSection(format);

                // Section 2: Encryption settings (keeps upstream Basic / Advanced toggle)
                auto encryption = addSection(page, Text::tr("Encryption settings"), "qaflVaultSectionEncryption");
                if (auto* oldLabel = findWidget<QLabel>(encContents, "label", encryptionWidget)) {
                    oldLabel->hide();
                }

                auto* warning = makeCaption(
                    encryption.widget,
                    Text::tr("Changing these can make your vault slower to open or unreadable by other apps."));
                warning->setObjectName(QStringLiteral("qaflEncryptionWarning"));
                encryption.optionsLayout->addWidget(warning);

                auto* encTabs = findWidget<QTabWidget>(encContents, "encryptionSettingsTabWidget", encryptionWidget);
                if (encTabs) {
                    styleProperty(encTabs, "qaflSettingsTabs", true);
                    encryption.optionsLayout->addWidget(encTabs);
                    ++encryption.visibleOptions;
                    page.tabOrder.append(encTabs->tabBar());

                    if (auto* basicTab = encTabs->findChild<QWidget*>("basicTab")) {
                        if (auto* layout = basicTab->layout()) {
                            layout->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
                            layout->setSpacing(Metrics::s(10));
                        }
                        if (auto* dtLabel = basicTab->findChild<QLabel*>("decryptionTimeLabel")) {
                            dtLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                            Type::apply(dtLabel, Type::bodyStrong);
                        }
                        if (auto* dtValue = basicTab->findChild<QLabel*>("decryptionTimeValueLabel")) {
                            dtValue->setLayoutDirection(Qt::LeftToRight);
                            Type::apply(dtValue, Type::body);
                        }
                        if (auto* sliderHost = basicTab->findChild<QWidget*>("decryptionTimeSettings")) {
                            if (auto* sliderLayout = sliderHost->layout()) {
                                sliderLayout->setContentsMargins(0, 0, 0, 0);
                                sliderLayout->setSpacing(Metrics::s(Metrics::Space2));
                            }
                        }
                        m_decryptionSlider = basicTab->findChild<QSlider*>("decryptionTimeSlider");
                        if (m_decryptionSlider) {
                            m_decryptionSlider->setTickPosition(QSlider::NoTicks);
                            m_decryptionSlider->setProperty("qaflGeneratorSlider", true);
                            m_decryptionSlider->setAccessibleDescription(
                                Text::tr("Target time spent deriving your vault key each time you unlock."));
                            refreshSliderDirection();
                            page.tabOrder.append(m_decryptionSlider);
                        }
                        for (const auto* name : {"minTimeLabel", "maxTimeLabel"}) {
                            if (auto* bound = basicTab->findChild<QLabel*>(QLatin1String(name))) {
                                bound->setLayoutDirection(Qt::LeftToRight);
                                bound->setProperty("qaflSecondary", true);
                                Type::apply(bound, Type::caption);
                                Qafl::repolish(bound);
                            }
                        }
                        if (auto* basicHelp = basicTab->findChild<QLabel*>("label_2")) {
                            basicHelp->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                            basicHelp->setProperty("qaflSecondary", true);
                            Type::apply(basicHelp, Type::caption);
                            Qafl::repolish(basicHelp);
                        }
                    }

                    if (auto* advancedTab = encTabs->findChild<QWidget*>("advancedTab")) {
                        if (auto* grid = qobject_cast<QGridLayout*>(advancedTab->layout())) {
                            grid->setContentsMargins(0, Metrics::s(Metrics::Space3), 0, 0);
                            grid->setHorizontalSpacing(12);
                            grid->setVerticalSpacing(12);
                        }
                        auto* algLabel = advancedTab->findChild<QLabel*>("algorithmLabel");
                        auto* algCombo = advancedTab->findChild<QComboBox*>("algorithmComboBox");
                        auto* kdfLabel = advancedTab->findChild<QLabel*>("kdfLabel");
                        auto* kdfCombo = advancedTab->findChild<QComboBox*>("kdfComboBox");
                        auto* roundsLabel = advancedTab->findChild<QLabel*>("transformRoundsLabel");
                        auto* roundsSpin = advancedTab->findChild<QSpinBox*>("transformRoundsSpinBox");
                        auto* benchBtn = advancedTab->findChild<QToolButton*>("transformBenchmarkButton");
                        auto* memLabel = advancedTab->findChild<QLabel*>("memoryUsageLabel");
                        auto* memSpin = advancedTab->findChild<QSpinBox*>("memorySpinBox");
                        auto* parLabel = advancedTab->findChild<QLabel*>("parallelismLabel");
                        auto* parSpin = advancedTab->findChild<QSpinBox*>("parallelismSpinBox");

                        const auto wireLabel = [](QLabel* label, QWidget* buddy) {
                            if (label) {
                                label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                                if (buddy) {
                                    label->setBuddy(buddy);
                                }
                            }
                        };
                        wireLabel(algLabel, algCombo);
                        wireLabel(kdfLabel, kdfCombo);
                        wireLabel(roundsLabel, roundsSpin);
                        wireLabel(memLabel, memSpin);
                        wireLabel(parLabel, parSpin);

                        for (auto* combo : {algCombo, kdfCombo}) {
                            if (combo) {
                                combo->setMinimumWidth(qMax(combo->minimumWidth(), Metrics::s(ComboMinWidth)));
                                combo->setAccessibleDescription(warning->text());
                            }
                        }
                        for (auto* spin : {roundsSpin, memSpin, parSpin}) {
                            if (spin) {
                                spin->setLayoutDirection(Qt::LeftToRight);
                                spin->setAccessibleDescription(warning->text());
                            }
                        }
                        if (benchBtn) {
                            benchBtn->setAccessibleDescription(warning->text());
                        }
                        for (QWidget* w : {static_cast<QWidget*>(algCombo),
                                           static_cast<QWidget*>(kdfCombo),
                                           static_cast<QWidget*>(roundsSpin),
                                           static_cast<QWidget*>(benchBtn),
                                           static_cast<QWidget*>(memSpin),
                                           static_cast<QWidget*>(parSpin)}) {
                            if (w) {
                                page.tabOrder.append(w);
                            }
                        }
                    }
                }
                finalizeSection(encryption);

                auto cryptoPQ = addSection(
                    page, Text::tr("Cryptographic and post-quantum posture"), "qaflVaultSectionCryptoPQ");
                auto* pqSummary = new QLabel(
                    Text::tr("KDBX 4 protects your vault with symmetric encryption (AES-256 or ChaCha20), "
                             "Argon2 key derivation, and HMAC-SHA-256 via Botan 3 (~128-bit post-quantum "
                             "symmetric security margin against Grover's algorithm). Fully compatible with "
                             "KeePassXC, KeePassDX, and Strongbox."),
                    cryptoPQ.widget);
                pqSummary->setObjectName(QStringLiteral("qaflVaultCryptoSummary"));
                pqSummary->setTextFormat(Qt::PlainText);
                pqSummary->setWordWrap(true);
                pqSummary->setProperty("qaflSecondary", true);
                Type::apply(pqSummary, Type::body);
                cryptoPQ.optionsLayout->addWidget(pqSummary);
                ++cryptoPQ.visibleOptions;
                finalizeSection(cryptoPQ);

                if (encContents) {
                    encContents->setParent(page.host);
                    encContents->hide();
                }
                if (encryptionWidget) {
                    encryptionWidget->setParent(page.host);
                    encryptionWidget->hide();
                }

                applyTabOrder(page.tabOrder, true);
                m_encryptionPageIndex = registerPage(Text::tr("Encryption"), "lock", page.scroll);
            }

            void buildBrowserPage(QWidget* browserWidget)
            {
                auto page = createScrollPage(m_stack, "qaflVaultBrowserScroll", "qaflVaultBrowserPage");

                if (auto* warning = findWidget<QWidget>(browserWidget, "warningWidget")) {
                    page.layout->addWidget(warning);
                }

                auto actions = addSection(page, Text::tr("Browser actions"), "qaflVaultSectionBrowserActions");
                addActionOption(page,
                                actions,
                                findWidget<QPushButton>(browserWidget, "removeSharedEncryptionKeys"),
                                Text::tr("Disconnect all paired browsers so they must pair with this vault again."));
                addActionOption(page,
                                actions,
                                findWidget<QPushButton>(browserWidget, "removeStoredPermissions"),
                                Text::tr("Clear saved site-specific browser permissions from every item in this vault."));
                addActionOption(page,
                                actions,
                                findWidget<QPushButton>(browserWidget, "refreshDatabaseID"),
                                Text::tr("Generate a new root group ID if this vault is a copy and the browser "
                                         "extension cannot connect."));
                finalizeSection(actions);

                auto keys = addSection(page, Text::tr("Stored browser keys"), "qaflVaultSectionBrowserKeys");
                keys.optionsLayout->addWidget(
                    makeCaption(keys.widget, Text::tr("Encryption keys shared with connected browser extensions.")));
                if (auto* table = findWidget<QTableView>(browserWidget, "customDataTable")) {
                    table->setMinimumHeight(Metrics::s(160));
                    table->setMaximumHeight(Metrics::s(260));
                    table->setShowGrid(false);
                    table->horizontalHeader()->setStretchLastSection(true);
                    table->setItemDelegateForColumn(1, new StoredBrowserKeyEditor(table));
                    table->setAccessibleDescription(
                        Text::tr("Encryption keys shared with connected browser extensions."));
                    keys.optionsLayout->addWidget(table);
                    ++keys.visibleOptions;
                    page.tabOrder.append(table);
                }
                if (auto* removeBtn = findWidget<QPushButton>(browserWidget, "removeCustomDataButton")) {
                    removeBtn->setAccessibleDescription(
                        Text::tr("Remove the selected browser encryption key from this vault."));
                    keys.optionsLayout->addWidget(removeBtn, 0, Qt::AlignLeading);
                    ++keys.visibleOptions;
                    page.tabOrder.append(removeBtn);
                }
                finalizeSection(keys);

                browserWidget->setParent(page.host);
                browserWidget->hide();

                applyTabOrder(page.tabOrder, true);
                registerPage(Text::tr("Browser integration"), "internet-web-browser", page.scroll);
            }

            void buildMaintenancePage(QWidget* maintenanceWidget,
                                      QWidget* remoteWidget,
                                      QWidget* keeShareWidget,
                                      QWidget* fdoSecretsWidget)
            {
                auto page = createScrollPage(m_stack, "qaflVaultMaintenanceScroll", "qaflVaultMaintenancePage");
                m_maintenanceScroll = page.scroll;

                // Section 1: Custom icons
                auto iconsSection = addSection(page, Text::tr("Custom icons"), "qaflVaultSectionCustomIcons");
                iconsSection.optionsLayout->addWidget(
                    makeCaption(iconsSection.widget, Text::tr("Manage custom icons stored inside this vault.")));
                if (auto* iconsView = findWidget<QListView>(maintenanceWidget, "customIconsView")) {
                    iconsView->setMinimumHeight(Metrics::s(140));
                    iconsView->setMaximumHeight(Metrics::s(240));
                    if (iconsView->accessibleName().isEmpty()) {
                        iconsView->setAccessibleName(Text::tr("Custom icons"));
                    }
                    iconsView->setAccessibleDescription(Text::tr("Manage custom icons stored inside this vault."));
                    iconsSection.optionsLayout->addWidget(iconsView);
                    ++iconsSection.visibleOptions;
                    page.tabOrder.append(iconsView);
                }
                auto* deleteBtn = findWidget<QPushButton>(maintenanceWidget, "deleteButton");
                auto* purgeBtn = findWidget<QPushButton>(maintenanceWidget, "purgeButton");
                if (deleteBtn || purgeBtn) {
                    auto* btnRow = new QHBoxLayout();
                    btnRow->setContentsMargins(0, 0, 0, 0);
                    btnRow->setSpacing(Metrics::s(Metrics::Space2));
                    if (deleteBtn) {
                        deleteBtn->setAccessibleDescription(
                            Text::tr("Delete the selected custom icons from this vault."));
                        btnRow->addWidget(deleteBtn, 0);
                        page.tabOrder.append(deleteBtn);
                    }
                    if (purgeBtn) {
                        purgeBtn->setAccessibleDescription(
                            Text::tr("Remove all custom icons not currently used by any item or folder."));
                        btnRow->addWidget(purgeBtn, 0);
                        page.tabOrder.append(purgeBtn);
                    }
                    btnRow->addStretch(1);
                    iconsSection.optionsLayout->addLayout(btnRow);
                    ++iconsSection.visibleOptions;
                }
                finalizeSection(iconsSection);
                if (maintenanceWidget) {
                    maintenanceWidget->setParent(page.host);
                    maintenanceWidget->hide();
                }

                // Section 2: Remote sync
                if (remoteWidget) {
                    auto remote = addSection(page, Text::tr("Remote sync"), "qaflVaultSectionRemoteSync");
                    m_remoteSectionWidget = remote.widget;
                    remote.optionsLayout->addWidget(
                        makeCaption(remote.widget,
                                    Text::tr("Configure commands to download and upload this vault to a remote server.")));

                    remoteWidget->setParent(remote.widget);
                    remoteWidget->setMinimumWidth(0);
                    remoteWidget->show();
                    polishUpstreamWidgets(remoteWidget);
                    if (auto* layout = remoteWidget->layout()) {
                        layout->setContentsMargins(0, 0, 0, 0);
                        layout->setSpacing(Metrics::s(Metrics::Space3));
                    }
                    if (auto* list = remoteWidget->findChild<QListWidget*>("settingsListWidget")) {
                        list->setMinimumHeight(Metrics::s(96));
                        list->setMaximumHeight(Metrics::s(160));
                        page.tabOrder.append(list);
                    }
                    if (auto* removeBtn = remoteWidget->findChild<QPushButton*>("removeSettingsButton")) {
                        page.tabOrder.append(removeBtn);
                    }
                    if (auto* nameEdit = remoteWidget->findChild<QLineEdit*>("nameLineEdit")) {
                        if (nameEdit->accessibleName().isEmpty()) {
                            nameEdit->setAccessibleName(Text::tr("Sync command name"));
                        }
                        page.tabOrder.append(nameEdit);
                    }
                    if (auto* saveBtn = remoteWidget->findChild<QPushButton*>("saveSettingsButton")) {
                        page.tabOrder.append(saveBtn);
                    }
                    if (auto* cmdTabs = remoteWidget->findChild<QTabWidget*>("commandTabWidget")) {
                        page.tabOrder.append(cmdTabs->tabBar());
                    }
                    for (const auto* name : {"downloadCommand", "uploadCommand"}) {
                        if (auto* edit = remoteWidget->findChild<QLineEdit*>(QLatin1String(name))) {
                            edit->setLayoutDirection(Qt::LeftToRight);
                        }
                    }
                    for (const auto* name : {"inputForDownload", "inputForUpload"}) {
                        if (auto* edit = remoteWidget->findChild<QPlainTextEdit*>(QLatin1String(name))) {
                            edit->setLayoutDirection(Qt::LeftToRight);
                            edit->setMinimumHeight(Metrics::s(88));
                            edit->setMaximumHeight(Metrics::s(140));
                        }
                    }
                    if (auto* spin = remoteWidget->findChild<QSpinBox*>("downloadTimeoutSec")) {
                        spin->setLayoutDirection(Qt::LeftToRight);
                        if (spin->accessibleName().isEmpty()) {
                            spin->setAccessibleName(Text::tr("Download timeout"));
                        }
                    }
                    if (auto* spin = remoteWidget->findChild<QSpinBox*>("uploadTimeoutSec")) {
                        spin->setLayoutDirection(Qt::LeftToRight);
                        if (spin->accessibleName().isEmpty()) {
                            spin->setAccessibleName(Text::tr("Upload timeout"));
                        }
                    }
                    for (const auto* name : {"downloadCommand",
                                             "testDownloadCommandButton",
                                             "inputForDownload",
                                             "downloadTimeoutSec",
                                             "uploadCommand",
                                             "inputForUpload",
                                             "uploadTimeoutSec"}) {
                        if (auto* w = remoteWidget->findChild<QWidget*>(QLatin1String(name))) {
                            page.tabOrder.append(w);
                        }
                    }

                    remote.optionsLayout->addWidget(remoteWidget);
                    ++remote.visibleOptions;
                    finalizeSection(remote);
                    m_polishedRoots.append(remoteWidget);
                }

                // Section 3: KeeShare
                if (keeShareWidget) {
                    auto keeShare = addSection(page, Text::tr("KeeShare"), "qaflVaultSectionKeeShare");
                    keeShare.optionsLayout->addWidget(
                        makeCaption(keeShare.widget,
                                    Text::tr("Groups in this vault that are configured for KeeShare sharing.")));
                    keeShareWidget->setParent(keeShare.widget);
                    keeShareWidget->setMinimumWidth(0);
                    keeShareWidget->show();
                    polishUpstreamWidgets(keeShareWidget);
                    if (auto* table = keeShareWidget->findChild<QTableView*>("sharedGroupsView")) {
                        table->setMinimumHeight(Metrics::s(110));
                        table->setMaximumHeight(Metrics::s(200));
                        table->setShowGrid(false);
                        if (table->accessibleName().isEmpty()) {
                            table->setAccessibleName(Text::tr("Shared groups"));
                        }
                        page.tabOrder.append(table);
                    }
                    keeShare.optionsLayout->addWidget(keeShareWidget);
                    ++keeShare.visibleOptions;
                    finalizeSection(keeShare);
                    m_polishedRoots.append(keeShareWidget);
                }

                // Section 4: Secret Service integration (Linux builds with KPXC_FEATURE_FDOSECRETS)
                if (fdoSecretsWidget) {
                    auto fdo = addSection(page, Text::tr("Secret Service integration"), "qaflVaultSectionFdoSecrets");
                    fdo.optionsLayout->addWidget(
                        makeCaption(fdo.widget,
                                    Text::tr("Choose whether this vault exposes a group through the desktop Secret Service.")));
                    fdoSecretsWidget->setParent(fdo.widget);
                    fdoSecretsWidget->setMinimumWidth(0);
                    fdoSecretsWidget->show();
                    polishUpstreamWidgets(fdoSecretsWidget);
                    if (auto* r1 = fdoSecretsWidget->findChild<QRadioButton*>("radioDonotExpose")) {
                        page.tabOrder.append(r1);
                    }
                    if (auto* r2 = fdoSecretsWidget->findChild<QRadioButton*>("radioExpose")) {
                        page.tabOrder.append(r2);
                    }
                    if (auto* tree = fdoSecretsWidget->findChild<QTreeView*>("selectGroup")) {
                        tree->setMinimumHeight(Metrics::s(110));
                        tree->setMaximumHeight(Metrics::s(200));
                        page.tabOrder.append(tree);
                    }
                    fdo.optionsLayout->addWidget(fdoSecretsWidget);
                    ++fdo.visibleOptions;
                    finalizeSection(fdo);
                    m_polishedRoots.append(fdoSecretsWidget);
                }

                applyTabOrder(page.tabOrder, true);
                m_maintenancePageIndex = registerPage(Text::tr("Maintenance"), "hammer-wrench", page.scroll);
            }

            void refreshSliderDirection()
            {
                if (m_decryptionSlider) {
                    styleProperty(m_decryptionSlider, "qaflSliderRtl", m_decryptionSlider->isRightToLeft());
                }
            }

            void refreshGroupBoxMargins()
            {
                for (const auto& root : m_polishedRoots) {
                    if (!root) {
                        continue;
                    }
                    for (auto* group : root->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
            }

            DatabaseSettingsDialog* const m_dialog;
            QListWidget* const m_categories;
            QStackedWidget* const m_stack;
            int m_securityPageIndex = -1;
            int m_encryptionPageIndex = -1;
            int m_maintenancePageIndex = -1;
            QPointer<QScrollArea> m_maintenanceScroll;
            QPointer<QWidget> m_remoteSectionWidget;
            QPointer<QSlider> m_decryptionSlider;
            QVector<CredentialEntry> m_credentials;
            QVector<std::function<void()>> m_credentialSyncCallbacks;
            QVector<QPointer<QWidget>> m_polishedRoots;
            bool m_pagesBuilt = false;
        };
    } // namespace

    void install(DatabaseSettingsDialog* dialog)
    {
        const Qafl::Trace::Scope trace("cold-vaultsettings-install");
        if (!dialog) {
            return;
        }
        SettingsPages::configureDialogChrome(dialog);
        new VaultSettingsController(dialog);
    }

    void setHeading(DatabaseSettingsDialog* dialog, const Database& database)
    {
        const auto canonicalPath = database.canonicalFilePath();
        const auto path = canonicalPath.isEmpty() ? database.filePath() : canonicalPath;
        const auto name = database.metadata()->name().trimmed();
        const auto title = name.isEmpty() ? QFileInfo(path).completeBaseName() : name;
        const auto displayName = dialog->isRightToLeft() ? isolateBidi(title) : title;
        dialog->setHeadline(title.isEmpty() ? Text::tr("Vault settings")
                                            : Text::tr("%1 · Vault settings").arg(displayName));
        dialog->headlineLabel()->setToolTip(path);
    }

    void setPublicColorPreview(QPushButton* button, const QColor& color)
    {
        button->setStyleSheet({});
        const qreal scale = button->devicePixelRatioF();
        QPixmap swatch(qRound(18 * scale), qRound(18 * scale));
        swatch.setDevicePixelRatio(scale);
        swatch.fill(Qt::transparent);
        {
            QPainter painter(&swatch);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QColor(current().borderInput));
            if (color.isValid()) {
                painter.setBrush(color);
            }
            painter.drawRoundedRect(QRectF(1.5, 1.5, 15, 15), Metrics::sf(3), Metrics::sf(3));
            if (!color.isValid()) {
                painter.drawLine(QPointF(4, 14), QPointF(14, 4));
            }
        }
        button->setIcon(QIcon(swatch));
    }

    QStandardItem* storedBrowserKeyItem(const QString& value)
    {
        return new StoredBrowserKeyItem(value);
    }

    void showSecurityPage(DatabaseSettingsDialog* dialog, int index)
    {
        if (!dialog) {
            return;
        }
        if (auto* obj = dialog->findChild<QObject*>(QStringLiteral("qaflVaultSettingsController"),
                                                    Qt::FindDirectChildrenOnly)) {
            static_cast<VaultSettingsController*>(obj)->showSecurityPage(index);
        }
    }

    void showRemoteSection(DatabaseSettingsDialog* dialog)
    {
        if (!dialog) {
            return;
        }
        if (auto* obj = dialog->findChild<QObject*>(QStringLiteral("qaflVaultSettingsController"),
                                                    Qt::FindDirectChildrenOnly)) {
            static_cast<VaultSettingsController*>(obj)->showRemoteSection();
        }
    }
} // namespace Qafl::VaultSettings
