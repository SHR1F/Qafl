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
        // Settings search folds case and Arabic spelling variants, so "اعدادات" finds "إعدادات"
        // and a word with or without short vowels matches the same row.
        QString foldForSearch(const QString& text)
        {
            QString folded = text.toCaseFolded();
            QString out;
            out.reserve(folded.size());
            for (const QChar ch : std::as_const(folded)) {
                const char16_t u = ch.unicode();
                if ((u >= 0x064B && u <= 0x0652) || u == 0x0640 || u == 0x0670) {
                    continue; // short vowels, tatweel, superscript alef
                }
                switch (u) {
                case 0x0622: case 0x0623: case 0x0625: case 0x0671: out.append(QChar(0x0627)); break; // alef forms
                case 0x0629: out.append(QChar(0x0647)); break; // taa marbuta -> haa
                case 0x0649: out.append(QChar(0x064A)); break; // alef maqsura -> yaa
                default: out.append(ch); break;
                }
            }
            return out;
        }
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
                    if (m_stack && m_stack->currentIndex() == BackupsPage && m_dialog->isVisible()) {
                        m_backupsDirty = false;
                        refreshBackupsAsync();
                    }
                    if (m_languageRestartBanner) {
                        m_languageRestartBanner->hide();
                    }
                });
                connect(m_stack, &QStackedWidget::currentChanged, this, [this](int index) {
                    if (index == BackupsPage && m_backupsDirty) {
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
                    refreshRichText();
                    syncAccentState();
                });
                connect(&Settings::changes(), &Settings::Changes::accentChanged, this, [this] { syncAccentState(); });
            }

            void SettingsController::openBackups()
            {
                ensurePagesBuilt();
                clearSearchIfActive();
                m_categories->setCurrentRow(BackupsPage);
                m_stack->setCurrentIndex(BackupsPage);
                if (m_backupsScroll) {
                    if (auto* target = m_backupsScroll->findChild<QCheckBox*>(QStringLiteral("backupBeforeSaveCheckBox"))) {
                        m_backupsScroll->ensureWidgetVisible(target, 20, 40);
                        target->setFocus(Qt::OtherFocusReason);
                    }
                }
            }

            void SettingsController::openSectionById(const QString& sectionId)
            {
                ensurePagesBuilt();
                static const QHash<QString, int> map{
                    {QStringLiteral("general"), GeneralPage},
                    {QStringLiteral("appearance"), AppearancePage},
                    {QStringLiteral("security"), SecurityPage},
                    {QStringLiteral("logos"), SecurityPage},
                    {QStringLiteral("sitelogos"), SecurityPage},
                    {QStringLiteral("browser"), BrowserPage},
                    {QStringLiteral("backups"), BackupsPage},
                    {QStringLiteral("backup"), BackupsPage},
                    {QStringLiteral("sync"), SyncPage},
                    {QStringLiteral("import"), AdvancedPage},
                    {QStringLiteral("about"), AboutPage},
                    {QStringLiteral("language"), GeneralPage},
                    {QStringLiteral("accessibility"), AppearancePage},
                    {QStringLiteral("access"), AppearancePage},
                    {QStringLiteral("advanced"), AdvancedPage},
                };
                static const QHash<QString, const char*> targets{
                    {QStringLiteral("general"), "qaflSectionStartup"},
                    {QStringLiteral("appearance"), "qaflSectionTheme"},
                    {QStringLiteral("security"), "qaflSectionUnlock"},
                    {QStringLiteral("logos"), "qaflSectionLogos"},
                    {QStringLiteral("sitelogos"), "qaflSectionLogos"},
                    {QStringLiteral("backups"), "qaflSectionBackups"},
                    {QStringLiteral("backup"), "qaflSectionBackups"},
                    {QStringLiteral("sync"), "qaflSectionCloudSync"},
                    {QStringLiteral("import"), "qaflSectionVaultTransfer"},
                    {QStringLiteral("language"), "qaflSectionLanguage"},
                    {QStringLiteral("accessibility"), "qaflSectionAccessMotion"},
                    {QStringLiteral("access"), "qaflSectionAccessMotion"},
                };
                const QString key = sectionId.toLower();
                const int idx = map.value(key, -1);
                if (idx >= 0 && idx < PageCount) {
                    clearSearchIfActive();
                    m_categories->setCurrentRow(idx);
                    m_stack->setCurrentIndex(idx);
                    if (auto* scroll = qobject_cast<QScrollArea*>(m_stack->widget(idx)); scroll && scroll->widget()
                                                                                         && scroll->widget()->layout()) {
                        // Lay the page out now instead of spinning the event loop, so the target
                        // section has its real position before it is scrolled into view.
                        scroll->widget()->layout()->activate();
                    }
                    if (const char* targetName = targets.value(key, nullptr)) {
                        if (auto* scroll = qobject_cast<QScrollArea*>(m_stack->widget(idx))) {
                            if (auto* target = scroll->findChild<QWidget*>(QLatin1String(targetName))) {
                                scroll->ensureWidgetVisible(target, 0, 0);
                                for (auto* control : target->findChildren<QWidget*>()) {
                                    if (control->focusPolicy() != Qt::NoFocus && control->isVisible()
                                        && control->isEnabled()) {
                                        control->setFocus(Qt::OtherFocusReason);
                                        break;
                                    }
                                }
                            }
                        }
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
                        if (m_stack && m_stack->currentIndex() == BackupsPage && m_backupsDirty) {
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
                        refreshRichText();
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
            {
                    const Qafl::Trace::Scope trace("cold-settings-searchindex");
                    buildSearchIndex();
                }
                updateSidebarWidth(m_categories);
                refreshRichText();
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
                buildSecurityPage(securityWidget, generalContents);
                buildBrowserPage(browserWidget);
                buildBackupsPage(generalWidget, generalContents);
                buildAdvancedPage(
                    generalWidget, generalContents, securityWidget, initialExtras, importButton, exportButton, resetButton);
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
                        addAdvancedTab(title, content);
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
                buildSearchIndex();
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
                syncAccentState();
                syncUnlockPresetState();
            }

            void SettingsController::refreshRowDensities()
            {
                for (auto* w : m_dialog->findChildren<QWidget*>()) {
                    if (!w->property("qaflSettingsRow").toBool()) {
                        continue;
                    }
                    const bool hasDescription =
                        w->property("qaflRowHasDescription").isValid()
                            ? w->property("qaflRowHasDescription").toBool()
                            : w->findChild<QLabel*>(QStringLiteral("qaflRowDescription")) != nullptr;
                    w->setMinimumHeight(hasDescription ? Metrics::s(60) : Metrics::s(48));
                }
            }

            void SettingsController::refreshGroupBoxMargins()
            {
                if (m_browserWidget) {
                    for (auto* group : m_browserWidget->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
                if (m_advancedTabs) {
                    for (auto* group : m_advancedTabs->findChildren<QGroupBox*>()) {
                        updateGroupBoxLayoutMargin(group);
                    }
                }
            }

            void SettingsController::refreshDoneButtonDirection()
            {
                const bool rtl = m_dialog->layoutDirection() == Qt::RightToLeft;
                const auto arrowIcon = icons()->icon(rtl ? QStringLiteral("arrow-right") : QStringLiteral("arrow-left"));
                if (m_doneBtn) {
                    m_doneBtn->setIcon(arrowIcon);
                }
                if (m_advancedBackBtn) {
                    m_advancedBackBtn->setIcon(arrowIcon);
                }
            }

            void SettingsController::refreshRichText()
            {
                const auto t = current();
                const bool rtl = m_dialog->layoutDirection() == Qt::RightToLeft;
                const QString dir = rtl ? QStringLiteral("rtl") : QStringLiteral("ltr");
                const QString accent = QColor(t.accent).name();
                const QString secondary = QColor(t.textSecondary).name();

                if (m_aboutTitle) {
                    QString titleText = Text::tr("Qafl · قفل").toHtmlEscaped();
                    titleText.replace(QStringLiteral("·"),
                                      QStringLiteral("<span style=\"color:%1\">·</span>").arg(secondary));
                    m_aboutTitle->setTextFormat(Qt::RichText);
                    m_aboutTitle->setText(QStringLiteral("<div dir=\"%1\">%2</div>").arg(dir, titleText));
                }

                if (m_aboutLinks) {
                    const auto link = [&accent](const char* url, const QString& label) {
                        return QStringLiteral("<a style=\"color:%1;\" href=\"%2\">%3</a>")
                            .arg(accent, QString::fromLatin1(url), label.toHtmlEscaped());
                    };
                    const QStringList destinations{
                        link(qaflRepo, Text::tr("Qafl on GitHub")),
                        link(qaflIssues, Text::tr("Report a problem")),
                        link("https://keepassxc.org/donate", Text::tr("Support KeePassXC (upstream)")),
                    };
                    m_aboutLinks->setTextFormat(Qt::RichText);
                    m_aboutLinks->setText(QStringLiteral("<div dir=\"%1\">%2</div>")
                                              .arg(dir, destinations.join(QStringLiteral("&nbsp; · &nbsp;"))));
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

                // Top "Back to vault" / Done button on nav rail.
                m_doneBtn = new QPushButton(Text::tr("Back to vault"), m_categories->parentWidget());
                m_doneBtn->setObjectName(QStringLiteral("qaflSettingsDoneButton"));
                m_doneBtn->setProperty("qaflSettingsBack", true);
                m_doneBtn->setAccessibleName(Text::tr("Back to vault"));
                m_doneBtn->setAccessibleDescription(Text::tr("Close settings and return to your vault."));
                m_doneBtn->setCursor(Qt::PointingHandCursor);
                Type::apply(m_doneBtn, Type::captionStrong);
                connect(m_doneBtn, &QPushButton::clicked, this, [this] {
                    m_dialog->flushExtraPages();
                    emit m_dialog->rejected();
                });

                auto* headerWrap = new QWidget(m_categories->parentWidget());
                auto* headerLayout = new QVBoxLayout(headerWrap);
                headerLayout->setContentsMargins(Metrics::margins(4, 4));
                headerLayout->setSpacing(Metrics::s(6));
                headerLayout->addWidget(m_doneBtn, 0, Qt::AlignLeading);

                m_search = new QLineEdit(headerWrap);
                m_search->setObjectName(QStringLiteral("qaflSettingsSearch"));
                const auto placeholder = Text::tr("Find a setting");
                m_search->setPlaceholderText(placeholder);
                m_search->setAccessibleName(placeholder);
                m_search->setAccessibleDescription(Text::tr("Filter settings across all categories."));
                m_search->setClearButtonEnabled(true);
                m_search->setMinimumHeight(Metrics::buttonHeight());
                Type::apply(m_search, Type::caption);
                headerLayout->addWidget(m_search);
                railLayout->insertWidget(0, headerWrap);

                // Empty-search label shown inside nav rail when zero categories match.
                m_searchEmptyLabel = new QLabel(Text::tr("No matching settings"), m_categories->parentWidget());
                m_searchEmptyLabel->setObjectName(QStringLiteral("qaflSettingsSearchEmpty"));
                m_searchEmptyLabel->setProperty("qaflSecondary", true);
                m_searchEmptyLabel->setAlignment(Qt::AlignCenter);
                m_searchEmptyLabel->setWordWrap(true);
                m_searchEmptyLabel->setContentsMargins(Metrics::margins(8, 16));
                Type::apply(m_searchEmptyLabel, Type::caption);
                m_searchEmptyLabel->hide();
                railLayout->addWidget(m_searchEmptyLabel);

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

            void SettingsController::buildSearchIndex()
            {
                m_searchIndex.clear();
                for (int pageIdx = 0; pageIdx < m_stack->count() && pageIdx < m_categories->count(); ++pageIdx) {
                    auto* pageWidget = m_stack->widget(pageIdx);
                    for (auto* sec : pageWidget->findChildren<QWidget*>()) {
                        if (!sec->property("qaflSettingsSectionContainer").toBool()) {
                            continue;
                        }
                        QString heading;
                        if (auto* h = sec->findChild<QLabel*>(QStringLiteral("qaflSettingsSectionHeading"),
                                                              Qt::FindDirectChildrenOnly)) {
                            heading = h->text();
                        }
                        for (auto* row : sec->findChildren<QWidget*>()) {
                            if (!row->property("qaflSettingsRow").toBool()) {
                                continue;
                            }
                            QStringList tokens{heading};
                            for (auto* btn : row->findChildren<QAbstractButton*>()) {
                                tokens.append(btn->text());
                                tokens.append(btn->accessibleName());
                            }
                            for (auto* lbl : row->findChildren<QLabel*>()) {
                                tokens.append(lbl->text());
                            }
                            // Dropdown choices are searchable too ("Compact" finds the density row).
                            for (auto* combo : row->findChildren<QComboBox*>()) {
                                for (int i = 0; i < combo->count(); ++i) {
                                    tokens.append(combo->itemText(i));
                                }
                            }
                            for (auto* control : row->findChildren<QWidget*>()) {
                                if (control->focusPolicy() != Qt::NoFocus) {
                                    tokens.append(control->accessibleDescription());
                                }
                            }
                            m_searchIndex.append({pageIdx, sec, row, foldForSearch(tokens.join(QLatin1Char(' ')))});
                        }
                    }
                }
            }

            void SettingsController::applySearchFilter(const QString& rawQuery)
            {
                const QString query = foldForSearch(rawQuery.trimmed());
                const bool filtering = !query.isEmpty();

                int firstMatchedPage = -1;
                const int currentRow = m_categories->currentRow();
                bool currentStillMatches = false;
                QSet<int> matchedPages;

                // Track per-section visibility cleanly.
                QHash<QWidget*, bool> sectionHasVisibleRow;
                for (const auto& entry : m_searchIndex) {
                    if (!entry.section || !entry.row) {
                        continue;
                    }
                    if (entry.section->property("qaflBaseHidden").toBool()) {
                        continue;
                    }
                    if (!filtering) {
                        const bool baseHidden = entry.row->property("qaflBaseHidden").toBool();
                        entry.row->setVisible(!baseHidden);
                        if (!baseHidden) {
                            sectionHasVisibleRow[entry.section] = true;
                        }
                        continue;
                    }
                    if (entry.row->property("qaflBaseHidden").toBool()) {
                        entry.row->setVisible(false);
                        continue;
                    }
                    auto* item = m_categories->item(entry.pageIndex);
                    const bool catMatch = item && foldForSearch(item->text()).contains(query);
                    const bool rowMatch = catMatch || entry.foldedText.contains(query);
                    entry.row->setVisible(rowMatch);
                    if (rowMatch) {
                        sectionHasVisibleRow[entry.section] = true;
                        matchedPages.insert(entry.pageIndex);
                    }
                }

                for (int pageIdx = 0; pageIdx < m_stack->count() && pageIdx < m_categories->count(); ++pageIdx) {
                    auto* pageWidget = m_stack->widget(pageIdx);
                    auto* item = m_categories->item(pageIdx);
                    bool pageMatches = !filtering || matchedPages.contains(pageIdx);
                    if (filtering && !pageMatches && item && foldForSearch(item->text()).contains(query)) {
                        pageMatches = true;
                    }

                    bool hasStructuredSections = false;
                    for (auto* sec : pageWidget->findChildren<QWidget*>()) {
                        if (!sec->property("qaflSettingsSectionContainer").toBool()) {
                            continue;
                        }
                        hasStructuredSections = true;
                        if (sec->property("qaflBaseHidden").toBool()) {
                            continue;
                        }
                        const bool secVisible = !filtering || sectionHasVisibleRow.value(sec, false);
                        sec->setVisible(secVisible);

                        // Single clean divider pass: never show a divider above the first visible row.
                        if (auto* card = sec->findChild<QFrame*>(QString(), Qt::FindDirectChildrenOnly)) {
                            bool seenRow = false;
                            if (auto* lay = card->layout()) {
                                for (int i = 0; i < lay->count(); ++i) {
                                    auto* w = lay->itemAt(i)->widget();
                                    if (!w) {
                                        if (auto* sub = lay->itemAt(i)->layout()) {
                                            for (int j = 0; j < sub->count(); ++j) {
                                                if (auto* sw = sub->itemAt(j)->widget(); sw && !sw->isHidden()) {
                                                    seenRow = true;
                                                }
                                            }
                                        }
                                        continue;
                                    }
                                    if (w->property("qaflSettingsDivider").toBool()) {
                                        auto* target =
                                            qobject_cast<QWidget*>(w->property("qaflDividerForRow").value<QObject*>());
                                        w->setVisible(seenRow && target && !target->isHidden());
                                    } else if (!w->isHidden()) {
                                        seenRow = true;
                                    }
                                }
                            }
                        }
                    }

                    // Fallback text search for upstream/power pages (Browser, Advanced tabs).
                    if (filtering && !pageMatches
                        && (!hasStructuredSections || pageIdx == AdvancedPage || pageIdx == BrowserPage)) {
                        for (auto* lbl : pageWidget->findChildren<QLabel*>()) {
                            if (foldForSearch(lbl->text()).contains(query)) {
                                pageMatches = true;
                                break;
                            }
                        }
                        if (!pageMatches) {
                            for (auto* btn : pageWidget->findChildren<QAbstractButton*>()) {
                                if (foldForSearch(btn->text()).contains(query)) {
                                    pageMatches = true;
                                    break;
                                }
                            }
                        }
                    }

                    if (item) {
                        item->setHidden(filtering && !pageMatches);
                    }
                    if (pageMatches) {
                        if (firstMatchedPage < 0) {
                            firstMatchedPage = pageIdx;
                        }
                        if (pageIdx == currentRow) {
                            currentStillMatches = true;
                        }
                    }
                }

                if (m_searchEmptyLabel) {
                    m_searchEmptyLabel->setVisible(filtering && firstMatchedPage < 0);
                }
                if (filtering && !currentStillMatches && firstMatchedPage >= 0) {
                    m_categories->setCurrentRow(firstMatchedPage);
                    m_stack->setCurrentIndex(firstMatchedPage);
                }
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
