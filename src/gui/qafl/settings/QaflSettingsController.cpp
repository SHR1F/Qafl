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
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"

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
            SettingsController::SettingsController(ApplicationSettingsWidget* dialog)
                : QObject(dialog)
                , m_dialog(dialog)
                , m_categories(dialog->findChild<QListWidget*>(QStringLiteral("categoryList")))
                , m_stack(dialog->findChild<QStackedWidget*>(QStringLiteral("stackedWidget")))
            {
                m_dialog->installEventFilter(this);
                m_stack->installEventFilter(this);

                frameDialog(m_dialog, m_stack);
                configureCategoryList(m_categories);
                m_categories->setAccessibleName(QCoreApplication::translate("MainWindow", "Settings"));
                if (m_categories->parentWidget()) {
                    styleProperty(m_categories->parentWidget(), "qaflSettingsNav", true);
                }

                // Hide the legacy headline and Save/Cancel modal bar on ApplicationSettingsWidget in Qafl mode.
                if (auto* headline = m_dialog->headlineLabel()) {
                    headline->hide();
                }
                if (auto* buttons = m_dialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
                    buttons->hide();
                }

                installSearchAndDoneChrome();
                // The 7 pages are built on first show (ensurePagesBuilt): building them in the
                // constructor made every cold start pay for settings nobody has opened yet. The
                // Show event runs before the first paint, so the swap is never visible.

                connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, this, [this] {
                    // loadSettings() never runs during cold-start construction, so building
                    // here keeps the deferral while making a loaded-but-never-shown settings
                    // widget (tests, theme switches while Settings is open) fully populated.
                    ensurePagesBuilt();
                    syncDynamicControls();
                    m_backupsDirty = true;
                    if (m_stack && m_stack->currentIndex() == BackupPage && m_dialog->isVisible()) {
                        m_backupsDirty = false;
                        refreshBackupsAsync();
                    }
                    if (m_languageRestartBanner) {
                        m_languageRestartBanner->hide();
                    }
                });
                connect(m_stack, &QStackedWidget::currentChanged, this, [this](int index) {
                    if (index == BackupPage && m_backupsDirty) {
                        m_backupsDirty = false;
                        refreshBackupsAsync();
                    }
                });
                connect(m_dialog, &ApplicationSettingsWidget::languageChangePending, this, [this](const QString& lang) {
                    if (m_languageRestartBanner) {
                        m_languageRestartBanner->setVisible(!lang.isEmpty());
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::densityChanged, this, [this] {
                    refreshRowDensities();
                    if (m_categories) {
                        m_categories->doItemsLayout();
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    refreshRowDensities();
                    updateSidebarWidth(m_categories);
                    if (m_categories) {
                        m_categories->doItemsLayout();
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::themeChanged, this, [this] {
                    syncAccentState();
                });
                connect(&Settings::changes(), &Settings::Changes::accentChanged, this, [this] { syncAccentState(); });
            }

            void SettingsController::openBackups()
            {
                ensurePagesBuilt();
                openSectionById(QStringLiteral("saving"));
                if (auto* choice = m_stack->findChild<QComboBox*>(QStringLiteral("qaflBacksUpPick"))) {
                    choice->setFocus(Qt::OtherFocusReason);
                }
            }

            void SettingsController::openSectionById(const QString& sectionId)
            {
                ensurePagesBuilt();
                struct Place
                {
                    int page;
                    const char* section;
                };
                static const QHash<QString, Place> places{
                    {QStringLiteral("general"), {GeneralPage, "qaflSectionStartup"}},
                    {QStringLiteral("appearance"), {LookPage, "qaflSectionTheme"}},
                    {QStringLiteral("logos"), {LookPage, "qaflSectionLogos"}},
                    {QStringLiteral("sitelogos"), {LookPage, "qaflSectionLogos"}},
                    {QStringLiteral("language"), {LookPage, "qaflSectionLook"}},
                    {QStringLiteral("accessibility"), {LookPage, "qaflSectionAccessMotion"}},
                    {QStringLiteral("access"), {LookPage, "qaflSectionAccessMotion"}},
                    {QStringLiteral("security"), {LockingPage, "qaflSectionUnlock"}},
                    {QStringLiteral("browser"), {BrowserPage, "qaflSectionBrowserFilling"}},
                    {QStringLiteral("backups"), {BackupPage, "qaflSectionBackups"}},
                    {QStringLiteral("backup"), {BackupPage, "qaflSectionBackups"}},
                    {QStringLiteral("saving"), {BackupPage, "qaflSectionSaving"}},
                    {QStringLiteral("sync"), {BackupPage, "qaflSectionCloudSync"}},
                    {QStringLiteral("import"), {MovingPage, "qaflSectionVaultTransfer"}},
                    {QStringLiteral("advanced"), {AdvancedPage, "qaflSectionAdvancedClicks"}},
                    {QStringLiteral("about"), {AboutPage, "qaflSettingsAboutHeader"}},
                };
                const QString key = sectionId.toLower();
                const auto place = places.constFind(key);
                if (place == places.cend()) {
                    return;
                }
                clearSearchIfActive();
                m_categories->setCurrentRow(place->page);
                m_stack->setCurrentIndex(place->page);
                auto* scroll = qobject_cast<QScrollArea*>(m_stack->widget(place->page));
                if (!scroll || !scroll->widget() || !scroll->widget()->layout()) {
                    return;
                }
                // Lay the page out now instead of spinning the event loop, so the target
                // section has its real position before it is scrolled into view.
                scroll->widget()->layout()->activate();
                auto* target = scroll->findChild<QWidget*>(QLatin1String(place->section));
                if (!target) {
                    return;
                }
                scroll->ensureWidgetVisible(target, 0, 0);
                for (auto* control : target->findChildren<QWidget*>()) {
                    if (control->focusPolicy() != Qt::NoFocus && control->isVisible() && control->isEnabled()) {
                        control->setFocus(Qt::OtherFocusReason);
                        break;
                    }
                }
            }

            QFrame* SettingsController::cloudSyncSlotFrame() const
            {
                return m_cloudSyncSlot;
            }

            bool SettingsController::eventFilter(QObject* watched, QEvent* event)
            {
                if (watched == m_stack) {
                    if (event->type() == QEvent::ChildAdded && !m_absorbQueued) {
                        m_absorbQueued = true;
                        QMetaObject::invokeMethod(
                            this,
                            [this] {
                                m_absorbQueued = false;
                                absorbExtraPages();
                            },
                            Qt::QueuedConnection);
                    }
                    return false;
                }
                if (watched == m_dialog) {
                    switch (event->type()) {
                    case QEvent::Show:
                        ensurePagesBuilt();
                        absorbExtraPages();
                        if (m_stack && m_stack->currentIndex() == BackupPage && m_backupsDirty) {
                            m_backupsDirty = false;
                            refreshBackupsAsync();
                        }
                        refreshDoneButtonDirection();
                        break;
                    case QEvent::Hide:
                        m_backupsDirty = true;
                        break;
                    case QEvent::FontChange:
                        updateSidebarWidth(m_categories);
                        refreshGroupBoxMargins();
                        break;
                    case QEvent::PaletteChange:
                    case QEvent::LayoutDirectionChange:
                        refreshDoneButtonDirection();
                        m_categories->viewport()->update();
                        break;
                    default:
                        break;
                    }
                }
                return QObject::eventFilter(watched, event);
            }

            void SettingsController::clearSearchIfActive()
            {
                if (m_search && !m_search->text().isEmpty()) {
                    m_search->clear();
                    applySearchFilter(QString());
                }
            }

            void SettingsController::ensurePagesBuilt()
            {
                if (m_pagesBuilt) {
                    return;
                }
                m_pagesBuilt = true;
            {
                    const Qafl::Trace::Scope trace("cold-settings-buildpages");
                    buildPages();
                }
                updateSidebarWidth(m_categories);
                // loadSettings() may already have run before the first show; catch the dynamic
                // controls up now that they exist.
                syncDynamicControls();
            }

            void SettingsController::buildPages()
            {
                const QSignalBlocker stackBlocker(m_stack);
                const QSignalBlocker listBlocker(m_categories);

                QWidget* generalWidget = nullptr;
                QWidget* securityWidget = nullptr;
                QWidget* browserWidget = nullptr;
                QVector<DetachedPage> initialExtras;

                const int initialCount = m_stack->count();
                for (int i = 0; i < initialCount; ++i) {
                    QWidget* stacked = m_stack->widget(0);
                    QString title;
                    if (m_categories->count() > 0) {
                        std::unique_ptr<QListWidgetItem> item(m_categories->takeItem(0));
                        title = item->text();
                    }
                    m_stack->removeWidget(stacked);

                    QWidget* content = stacked;
                    auto* wrapper = qobject_cast<QScrollArea*>(stacked);
                    if (wrapper && wrapper->widget()) {
                        content = wrapper->takeWidget();
                    }
                    content->setParent(m_dialog);

                    if (i == 0) {
                        generalWidget = content;
                    } else if (i == 1) {
                        securityWidget = content;
                    } else if (content->objectName() == QLatin1String("BrowserSettingsWidget")) {
                        browserWidget = content;
                    } else {
                        initialExtras.append({title, content});
                    }

                    if (wrapper && wrapper != content) {
                        delete wrapper;
                    }
                }
                m_categories->clear();

                QWidget* generalContents = nullptr;
                if (generalWidget) {
                    if (auto* innerScroll = generalWidget->findChild<QScrollArea*>(QStringLiteral("scrollArea"))) {
                        generalContents = innerScroll->takeWidget();
                    }
                    if (!generalContents) {
                        generalContents = generalWidget->findChild<QWidget*>(QStringLiteral("scrollAreaWidgetContents"));
                    }
                }

                // Extract Reset/Import/Export buttons for the import and export rows before Advanced consumes generalContents.
                QPushButton* resetButton =
                    generalContents ? generalContents->findChild<QPushButton*>(QStringLiteral("resetSettingsButton"))
                                    : nullptr;
                QPushButton* importButton =
                    generalContents ? generalContents->findChild<QPushButton*>(QStringLiteral("importSettingsButton"))
                                    : nullptr;
                QPushButton* exportButton =
                    generalContents ? generalContents->findChild<QPushButton*>(QStringLiteral("exportSettingsButton"))
                                    : nullptr;

                // Build the 8 settings pages. registerPage() files each one at its spec position
                // (PageIndex). Advanced claims the less-used rows moved off the primary pages, so it is
                // built after them.
                m_registeredPages.clear();
                buildGeneralPage(generalWidget, generalContents);
                buildAppearancePage(generalWidget, generalContents);
                buildSecurityPage(securityWidget);
                buildBrowserPage(browserWidget);
                buildBackupPage(generalWidget, generalContents);
                buildMovingPage(importButton, exportButton, resetButton);
                buildAdvancedPage(generalWidget, generalContents, securityWidget, initialExtras);
                buildAboutPage();
                reapplyTabOrders();

                m_categories->setCurrentRow(GeneralPage);
                m_stack->setCurrentIndex(GeneralPage);
            }

            void SettingsController::recordTabOrder(const QVector<QWidget*>& order)
            {
                QVector<QPointer<QWidget>> tracked;
                tracked.reserve(order.size());
                for (QWidget* w : order) {
                    if (w) {
                        tracked.append(w);
                    }
                }
                if (!tracked.isEmpty()) {
                    m_pageTabOrders.append(std::move(tracked));
                }
                applyTabOrder(order, true);
            }

            void SettingsController::reapplyTabOrders()
            {
                for (const auto& tracked : std::as_const(m_pageTabOrders)) {
                    QVector<QWidget*> live;
                    live.reserve(tracked.size());
                    for (const auto& w : tracked) {
                        if (w) {
                            live.append(w.data());
                        }
                    }
                    applyTabOrder(live, true);
                }
            }

            void SettingsController::registerPage(PageIndex id,
                                                  const QString& title,
                                                  const char* iconName,
                                                  QScrollArea* page)
            {
                // Pages are built in dependency order but listed in spec order.
                int position = 0;
                for (const int registered : std::as_const(m_registeredPages)) {
                    if (registered < id) {
                        ++position;
                    }
                }
                m_registeredPages.append(id);
                m_stack->insertWidget(position, page);
                auto* item = new QListWidgetItem(icons()->icon(QLatin1String(iconName)), title);
                m_categories->insertItem(position, item);
            }

            void SettingsController::absorbExtraPages()
            {
                if (m_absorbing || m_stack->count() <= PageCount) {
                    return;
                }
                m_absorbing = true;
                const int previousRow = m_categories->currentRow();
                const QSignalBlocker stackBlocker(m_stack);
                const QSignalBlocker listBlocker(m_categories);

                while (m_stack->count() > PageCount) {
                    QWidget* stacked = m_stack->widget(PageCount);
                    QString title;
                    if (m_categories->count() > PageCount) {
                        std::unique_ptr<QListWidgetItem> item(m_categories->takeItem(PageCount));
                        title = item->text();
                    }
                    m_stack->removeWidget(stacked);

                    QWidget* content = stacked;
                    auto* wrapper = qobject_cast<QScrollArea*>(stacked);
                    if (wrapper && wrapper->widget()) {
                        content = wrapper->takeWidget();
                    }
                    if (title.isEmpty()) {
                        title = content->windowTitle();
                    }
                    if (title.isEmpty()) {
                        title = Text::tr("Extra");
                    }

                    if (content->objectName() == QLatin1String("BrowserSettingsWidget") && !m_browserWidget) {
                        attachBrowserWidget(content);
                    } else {
                        addAdvancedExtra(title, content);
                    }

                    if (wrapper && wrapper != content) {
                        wrapper->deleteLater();
                    }
                }
                while (m_categories->count() > PageCount) {
                    delete m_categories->takeItem(PageCount);
                }

                const int targetRow = (previousRow >= 0 && previousRow < PageCount) ? previousRow : GeneralPage;
                m_categories->setCurrentRow(targetRow);
                m_stack->setCurrentIndex(targetRow);
                m_absorbing = false;
                reapplyTabOrders();
            }

            void SettingsController::syncDynamicControls()
            {
                if (m_neutrals) {
                    const QSignalBlocker blocker(m_neutrals);
                    m_neutrals->setCurrentIndex(m_neutrals->findData(int(Settings::neutrals())));
                }
                if (m_densitySeg) {
                    m_densitySeg->setCurrentValue(int(Settings::density()));
                }
                if (m_appearanceZoom) {
                    m_appearanceZoom->syncFromSettings();
                }
                if (m_reduceMotionCheck) {
                    const QSignalBlocker blocker(m_reduceMotionCheck);
                    m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                }
                if (m_focusRingsCheck) {
                    const QSignalBlocker blocker(m_focusRingsCheck);
                    m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                }
                if (m_highContrastCombo) {
                    const QSignalBlocker blocker(m_highContrastCombo);
                    m_highContrastCombo->setCurrentIndex(m_highContrastCombo->findData(int(Settings::themeOverride())));
                }
                nameLanguages();
                syncAccentState();
                syncUnlockPresetState();
            }

            void SettingsController::refreshRowDensities()
            {
                for (auto* w : m_dialog->findChildren<QWidget*>()) {
                    const auto described = w->property("qaflRowHasDescription");
                    if (described.isValid()) {
                        w->setMinimumHeight(Metrics::s(described.toBool() ? TallRowHeight : RowHeight));
                    }
                }
            }

            void SettingsController::refreshGroupBoxMargins()
            {
                if (m_browserWidget) {
                    for (auto* group : m_browserWidget->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
                for (const auto& extra : std::as_const(m_advancedExtras)) {
                    if (extra) {
                        for (auto* group : extra->findChildren<QGroupBox*>()) {
                            updateGroupBoxLayoutMargin(group);
                        }
                    }
                }
            }

            void SettingsController::refreshDoneButtonDirection()
            {
                for (auto* back : {m_doneBtn, m_advancedBackBtn.data()}) {
                    if (back) {
                        showBackArrow(back);
                    }
                }
            }

            void SettingsController::installSearchAndDoneChrome()
            {
                if (!m_categories || !m_categories->parentWidget()) {
                    return;
                }
                auto* railLayout = qobject_cast<QVBoxLayout*>(m_categories->parentWidget()->layout());
                if (!railLayout) {
                    return;
                }

                m_doneBtn = addBackLine(railLayout, m_categories->parentWidget());
                m_doneBtn->setObjectName(QStringLiteral("qaflSettingsDoneButton"));
                connect(m_doneBtn, &QPushButton::clicked, this, [this] {
                    m_dialog->flushExtraPages();
                    emit m_dialog->rejected();
                });

                auto* headerWrap = new QWidget(m_categories->parentWidget());
                auto* headerLayout = new QVBoxLayout(headerWrap);
                headerLayout->setContentsMargins(0, Metrics::s(6), 0, Metrics::s(Metrics::Space2));
                headerLayout->setSpacing(0);

                m_search = new QLineEdit(headerWrap);
                m_search->setObjectName(QStringLiteral("qaflSettingsSearch"));
                const auto placeholder = Text::tr("Search settings");
                m_search->setPlaceholderText(placeholder);
                m_search->setAccessibleName(placeholder);
                m_search->setAccessibleDescription(Text::tr("Filter settings across all categories."));
                m_search->setClearButtonEnabled(true);
                m_search->setMinimumHeight(Metrics::buttonHeight());
                Type::apply(m_search, Type::caption);
                auto* searchLine = new QHBoxLayout;
                searchLine->setContentsMargins(Metrics::margins(Metrics::Space2, 0));
                searchLine->addWidget(m_search);
                headerLayout->addLayout(searchLine);
                railLayout->insertWidget(1, headerWrap);

                // Empty-search label shown inside nav rail when zero categories match.
                m_searchEmptyLabel = new QLabel(Text::tr("No matching settings"), m_categories->parentWidget());
                m_searchEmptyLabel->setObjectName(QStringLiteral("qaflSettingsSearchEmpty"));
                m_searchEmptyLabel->setProperty("qaflSecondary", true);
                m_searchEmptyLabel->setAlignment(Qt::AlignCenter);
                m_searchEmptyLabel->setWordWrap(true);
                m_searchEmptyLabel->setContentsMargins(Metrics::margins(8, 16));
                Type::apply(m_searchEmptyLabel, Type::caption);
                m_searchEmptyLabel->hide();
                railLayout->insertWidget(2, m_searchEmptyLabel);

                m_searchTimer = new QTimer(this);
                m_searchTimer->setSingleShot(true);
                m_searchTimer->setInterval(80);
                connect(m_searchTimer, &QTimer::timeout, this, [this] {
                    applySearchFilter(m_search ? m_search->text() : QString());
                });
                connect(m_search, &QLineEdit::textChanged, this, [this](const QString& text) {
                    if (text.isEmpty()) {
                        m_searchTimer->stop();
                        applySearchFilter(QString());
                    } else {
                        m_searchTimer->start();
                    }
                });
                connect(m_search, &QLineEdit::returnPressed, this, [this] {
                    m_searchTimer->stop();
                    applySearchFilter(m_search ? m_search->text() : QString());
                });
                refreshDoneButtonDirection();
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
