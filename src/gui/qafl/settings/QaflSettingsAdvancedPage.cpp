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

        // Power tool tile button on the Advanced overview grid.
        class PowerTileButton final : public QAbstractButton
        {
        public:
            PowerTileButton(const QString& objectName,
                            const QString& iconName,
                            const QString& title,
                            const QString& subtitle,
                            QWidget* parent)
                : QAbstractButton(parent)
                , m_iconName(iconName)
                , m_subtitle(subtitle)
            {
                setObjectName(objectName);
                setText(title);
                setAccessibleName(title);
                setAccessibleDescription(subtitle);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setMinimumHeight(Metrics::s(68));
                installThemeRefresh(this, [this] { update(); });
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
                    setMinimumHeight(Metrics::s(68));
                    updateGeometry();
                });
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(260), Metrics::s(68)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                const bool enabled = isEnabled();
                const bool hover = enabled && underMouse();
                const bool rtl = isRightToLeft();

                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);

                const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                p.setBrush(QColor(hover ? t.bgControl : t.bgSurface));
                p.setPen(QPen(QColor(hover ? t.borderStrong : t.borderSubtle), 1.0));
                p.drawRoundedRect(outer, Metrics::sf(Metrics::RadiusContainer), Metrics::sf(Metrics::RadiusContainer));

                const int iconSide = Metrics::s(20);
                const QRect iconRect = QStyle::visualRect(
                    layoutDirection(), rect(), QRect(Metrics::s(14), Metrics::s(14), iconSide, iconSide));
                const QIcon ic = icons()->icon(m_iconName);
                const auto mode = enabled ? QIcon::Normal : QIcon::Disabled;
                if (ic.isMask()) {
                    auto pm = ic.pixmap(iconRect.size(), devicePixelRatioF(), mode);
                    QPainter tint(&pm);
                    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tint.fillRect(pm.rect(), QColor(enabled ? t.textSecondary : t.iconDisabled));
                    tint.end();
                    p.drawPixmap(iconRect, pm);
                } else {
                    ic.paint(&p, iconRect, Qt::AlignCenter, mode);
                }

                const QRect textArea = QStyle::visualRect(
                    layoutDirection(),
                    rect(),
                    rect().adjusted(14 + iconSide + 10, Metrics::s(10), Metrics::s(-12), Metrics::s(-10)));
                const Qt::Alignment align = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignTop);

                const QFont titleFont = Type::bodyStrong();
                const QFontMetrics titleFm(titleFont);
                p.setFont(titleFont);
                p.setPen(QColor(enabled ? t.textPrimary : t.textDisabled));
                const QRect titleRect(textArea.left(), textArea.top(), textArea.width(), titleFm.height() + 2);
                p.drawText(titleRect, align, titleFm.elidedText(text(), Qt::ElideRight, titleRect.width()));

                const QFont subFont = Type::caption();
                p.setFont(subFont);
                p.setPen(QColor(enabled ? t.textSecondary : t.textDisabled));
                const QRect subRect(textArea.left(),
                                    titleRect.bottom() + 2,
                                    textArea.width(),
                                    qMax(0, textArea.bottom() - titleRect.bottom() - 2));
                p.drawText(subRect, align | Qt::TextWordWrap, m_subtitle);

                if (hasFocus()) {
                    const qreal ring = focusRingWidth(2.0);
                    p.setPen(QPen(QColor(t.accent), ring));
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0),
                                      Metrics::sf(Metrics::RadiusContainer),
                                      Metrics::sf(Metrics::RadiusContainer));
                }
                Q_UNUSED(rtl);
            }

        private:
            QString m_iconName;
            QString m_subtitle;
        };
    } // namespace

    namespace detail
    {
            void SettingsController::buildAdvancedPage(QWidget* generalWidget,
                                                       QWidget* generalContents,
                                                       QWidget* securityWidget,
                                                       QPushButton* importSettingsBtn,
                                                       QPushButton* exportSettingsBtn,
                                                       QPushButton* resetSettingsBtn,
                                                       const QVector<DetachedPage>& initialExtras)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAdvancedScroll", "qaflSettingsAdvancedPage");
                m_advancedHost = page.host;

                // Header with optional in-place breadcrumb back button.
                auto* headerRow = new QHBoxLayout();
                headerRow->setContentsMargins(0, 0, 0, 0);
                headerRow->setSpacing(Metrics::s(Metrics::Space2));
                m_advancedBackBtn = new QPushButton(Text::tr("Back to Advanced"), page.column);
                m_advancedBackBtn->setObjectName(QStringLiteral("qaflAdvancedBackButton"));
                m_advancedBackBtn->setProperty("qaflSettingsBack", true);
                m_advancedBackBtn->setAccessibleName(Text::tr("Back to Advanced"));
                m_advancedBackBtn->setAccessibleDescription(Text::tr("Return to the Advanced power tools overview."));
                Type::apply(m_advancedBackBtn, Type::captionStrong);
                m_advancedBackBtn->hide();
                connect(m_advancedBackBtn, &QPushButton::clicked, this, [this] {
                    showAdvancedSubPage(0, Text::tr("Advanced"));
                });
                m_advancedTitle = new QLabel(Text::tr("Advanced"), page.column);
                m_advancedTitle->setObjectName(QStringLiteral("qaflSettingsPageTitle"));
                m_advancedTitle->setTextFormat(Qt::PlainText);
                m_advancedTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_advancedTitle, Type::pageTitle);
                headerRow->addWidget(m_advancedBackBtn, 0);
                headerRow->addWidget(m_advancedTitle, 1);
                page.layout->addLayout(headerRow);

                m_advancedStack = new QStackedWidget(page.column);
                m_advancedStack->setObjectName(QStringLiteral("qaflAdvancedStack"));
                page.layout->addWidget(m_advancedStack);

                // Sub-page 0: Power tools overview grid.
                auto* overview = new QWidget(m_advancedStack);
                overview->setObjectName(QStringLiteral("qaflAdvancedOverview"));
                auto* ovLayout = new QVBoxLayout(overview);
                ovLayout->setContentsMargins(0, 0, 0, 0);
                ovLayout->setSpacing(Metrics::s(Metrics::Space4));

                auto* intro = new QLabel(
                    Text::tr("Specialist KeePassXC features. Nothing here is needed for everyday use."), overview);
                intro->setObjectName(QStringLiteral("qaflAdvancedIntro"));
                intro->setTextFormat(Qt::PlainText);
                intro->setWordWrap(true);
                intro->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                intro->setProperty("qaflSecondary", true);
                Type::apply(intro, Type::body);
                ovLayout->addWidget(intro);

                CalmPage overviewSections;
                overviewSections.column = new QWidget(overview);
                overviewSections.column->setObjectName(QStringLiteral("qaflAdvancedSections"));
                overviewSections.layout = new QVBoxLayout(overviewSections.column);
                overviewSections.layout->setContentsMargins(0, 0, 0, 0);
                overviewSections.layout->setSpacing(Metrics::s(SectionSpacing));
                ovLayout->addWidget(overviewSections.column);

                buildStartupAndSavingSection(overviewSections, generalWidget, generalContents);
                buildLockingAndPrivacySection(overviewSections, securityWidget);
                buildDisplaySection(overviewSections, generalContents);
                buildSiteLogosSection(overviewSections, generalContents);
                auto* autoTypeSections = buildAutoTypeSubPage(generalWidget, overviewSections.column);
                overviewSections.layout->addWidget(autoTypeSections);
                buildFilesSection(overviewSections, generalWidget, generalContents);
                buildApplicationSettingsSection(overviewSections, importSettingsBtn, exportSettingsBtn, resetSettingsBtn);
                recordTabOrder(overviewSections.tabOrder);

                auto* moreHeading = new QLabel(Text::tr("More in Advanced"), overview);
                moreHeading->setObjectName(QStringLiteral("qaflAdvancedMoreHeading"));
                moreHeading->setTextFormat(Qt::PlainText);
                moreHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(moreHeading, Type::subtitle);
                ovLayout->addWidget(moreHeading);

                auto* gridHost = new QWidget(overview);
                gridHost->setObjectName(QStringLiteral("qaflPowerGrid"));
                m_powerGrid = new QGridLayout(gridHost);
                m_powerGrid->setContentsMargins(0, 0, 0, 0);
                m_powerGrid->setHorizontalSpacing(10);
                m_powerGrid->setVerticalSpacing(10);
                ovLayout->addWidget(gridHost);
                ovLayout->addStretch(1);
                m_advancedStack->addWidget(overview);

                // Sub-page 1: Legacy KeePassXC power tabs (General leftovers, Security leftovers, Shortcuts, SSH Agent,
                // KeeShare, FDO).
                auto* tabsHost = new QWidget(m_advancedStack);
                tabsHost->setObjectName(QStringLiteral("qaflAdvancedTabsHost"));
                auto* tabsHostLayout = new QVBoxLayout(tabsHost);
                tabsHostLayout->setContentsMargins(0, 0, 0, 0);
                tabsHostLayout->setSpacing(0);
                m_advancedTabs = new QTabWidget(tabsHost);
                m_advancedTabs->setObjectName(QStringLiteral("qaflAdvancedTabs"));
                styleProperty(m_advancedTabs, "qaflSettingsTabs", true);
                tabsHostLayout->addWidget(m_advancedTabs);
                m_advancedStack->addWidget(tabsHost);

                if (generalContents) {
                    if (auto* generalGroup = generalContents->findChild<QGroupBox*>(QStringLiteral("generalGroup"))) {
                        // Keep gridLayout_3 alive for load/saveAppearanceControls, while Classic toolbar/tray remain
                        // accessible.
                        pruneEmptySubLayouts(generalGroup->layout());
                    }
                    for (const auto* groupName : {"startupGroup", "saveGroup", "entryGroup"}) {
                        if (auto* group = generalContents->findChild<QGroupBox*>(QLatin1String(groupName))) {
                            pruneEmptySubLayouts(group->layout());
                        }
                    }
                    if (auto* contentsLayout = generalContents->layout()) {
                        pruneEmptySubLayouts(contentsLayout);
                        contentsLayout->setContentsMargins(Metrics::margins(0, 12));
                        contentsLayout->setSpacing(Metrics::s(SectionSpacing));
                    }
                    addAdvancedTab(Text::tr("General"), generalContents);
                }

                if (generalWidget) {
                    generalWidget->setParent(m_advancedHost);
                    generalWidget->hide();
                }

                if (securityWidget) {
                    if (auto* lockGroup = securityWidget->findChild<QGroupBox*>(QStringLiteral("lockOptionsGroup"))) {
                        lockGroup->hide();
                    }
                    if (auto* timeoutsGrid = securityWidget->findChild<QGridLayout*>(QStringLiteral("gridLayout"))) {
                        for (int i = 0; i < timeoutsGrid->count(); ++i) {
                            if (auto* spacer = timeoutsGrid->itemAt(i)->spacerItem()) {
                                spacer->changeSize(40, 0, QSizePolicy::Expanding, QSizePolicy::Fixed);
                            }
                        }
                    }
                    if (auto* secLayout = securityWidget->layout()) {
                        secLayout->setContentsMargins(Metrics::margins(0, 12));
                        secLayout->setSpacing(Metrics::s(SectionSpacing));
                    }
                    addAdvancedTab(Text::tr("Security"), securityWidget);
                }

                for (const auto& extra : initialExtras) {
                    addAdvancedTab(extra.title, extra.widget);
                }

                // Sub-page 2: About Qafl & credits.
                auto* aboutSub = buildAboutSubPage(m_advancedStack);
                m_advancedStack->addWidget(aboutSub);

                // Populate the 2-column Power tools tile grid.
                addPowerTile(QStringLiteral("qaflPowerVaultSettings"),
                             QStringLiteral("database-settings"),
                             Text::tr("Vault settings & encryption"),
                             Text::tr("Cipher, Argon2id rounds, key files, and vault maintenance."),
                             [this] {
                                 if (auto* mw = qobject_cast<MainWindow*>(m_dialog->window())) {
                                     if (auto* act = mw->findChild<QAction*>(QStringLiteral("actionDatabaseSettings"));
                                         act && act->isEnabled()) {
                                         act->trigger();
                                     }
                                 }
                             });
                addPowerTile(QStringLiteral("qaflPowerClassicGeneral"),
                             QStringLiteral("configure"),
                             Text::tr("Classic UI & file mechanics"),
                             Text::tr("Atomic saves, updates, double-click actions, and classic toolbars."),
                             [this] { openAdvancedTabByTitle(Text::tr("General")); });
                addPowerTile(QStringLiteral("qaflPowerSecurityAdvanced"),
                             QStringLiteral("security-high"),
                             Text::tr("Search timeout & advanced security"),
                             Text::tr("Auto-clear search, empty placeholders, and favicon fallback."),
                             [this] { openAdvancedTabByTitle(Text::tr("Security")); });
                addPowerTile(QStringLiteral("qaflPowerExtras"),
                             QStringLiteral("keyboard-shortcuts"),
                             Text::tr("Shortcuts, SSH Agent & KeeShare"),
                             Text::tr("Custom shortcuts, SSH keys, KeeShare groups, and Secret Service."),
                             [this] {
                                 if (m_advancedTabs && m_advancedTabs->count() > 2) {
                                     m_advancedTabs->setCurrentIndex(2);
                                 }
                                 showAdvancedSubPage(1, Text::tr("Power settings"));
                             });
                addPowerTile(QStringLiteral("qaflPowerAbout"),
                             QStringLiteral("help-about"),
                             Text::tr("About Qafl & credits"),
                             Text::tr("Version, KeePassXC attribution, safety notes, and GPL license."),
                             [this] { showAdvancedSubPage(2, Text::tr("About Qafl")); });

                m_advancedStack->setCurrentIndex(0);
                registerPage(Text::tr("Advanced"), "database-settings", page.scroll);
            }

            void SettingsController::addPowerTile(const QString& objectName,
                                                  const QString& iconName,
                                                  const QString& title,
                                                  const QString& subtitle,
                                                  std::function<void()> onClick)
            {
                auto* tile = new PowerTileButton(objectName, iconName, title, subtitle, m_powerGrid->parentWidget());
                connect(tile, &QAbstractButton::clicked, this, std::move(onClick));
                const int idx = m_powerTileCount++;
                m_powerGrid->addWidget(tile, idx / 2, idx % 2);
            }

            void SettingsController::showAdvancedSubPage(int subIndex, const QString& heading)
            {
                if (!m_advancedStack) {
                    return;
                }
                m_advancedStack->setCurrentIndex(subIndex);
                if (m_advancedBackBtn) {
                    m_advancedBackBtn->setVisible(subIndex != 0);
                }
                if (m_advancedTitle) {
                    m_advancedTitle->setText(heading);
                }
            }

            void SettingsController::openAdvancedTabByTitle(const QString& title)
            {
                if (m_advancedTabs) {
                    for (int i = 0; i < m_advancedTabs->count(); ++i) {
                        if (m_advancedTabs->tabText(i) == title) {
                            m_advancedTabs->setCurrentIndex(i);
                            break;
                        }
                    }
                }
                showAdvancedSubPage(1, title);
            }

            /// Builds the Auto-Type section of the Advanced page from the existing Auto-Type settings widgets.
            QWidget* SettingsController::buildAutoTypeSubPage(QWidget* generalWidget, QWidget* parent)
            {
                auto* container = new QWidget(parent);
                container->setObjectName(QStringLiteral("qaflAdvancedAutoTypePage"));
                CalmPage subPage;
                subPage.column = container;
                subPage.layout = new QVBoxLayout(container);
                subPage.layout->setContentsMargins(0, 0, 0, 0);
                subPage.layout->setSpacing(Metrics::s(SectionSpacing));

                const bool available = autoType()->isAvailable();
                if (!available) {
                    auto* unavailable = makeCaption(container, Text::tr("Auto-Type is not available on this platform."));
                    unavailable->setObjectName(QStringLiteral("qaflAutoTypeUnavailable"));
                    subPage.layout->addWidget(unavailable);
                }

                // Global shortcut card
                auto shortcuts = addSection(subPage, Text::tr("Keyboard shortcut"), "qaflSectionShortcuts");
                auto* shortcutLabel = findWidget<QLabel>(generalWidget, "autoTypeShortcutLabel");
                m_shortcutWidget = findWidget<QLineEdit>(generalWidget, "autoTypeShortcutWidget");
                auto* configureWidget = findWidget<QWidget>(generalWidget, "autoTypeShortcutConfigureWidget");
                auto* configureLabel = findWidget<QLabel>(generalWidget, "autoTypeShortcutConfigureLabel");
                m_shortcutConfigureButton = findWidget<QPushButton>(generalWidget, "autoTypeShortcutConfigureButton");

                const QString shortcutDesc =
                    Text::tr("Fill in the last window from anywhere on your computer using global Auto-Type.");
                auto* shortcutRow = new QWidget(shortcuts.card);
                auto* shortcutRowLayout = new QVBoxLayout(shortcutRow);
                shortcutRowLayout->setContentsMargins(Metrics::margins(0, 4));
                shortcutRowLayout->setSpacing(Metrics::s(Metrics::Space1));

                auto* top = new QHBoxLayout();
                top->setContentsMargins(0, 0, 0, 0);
                top->setSpacing(Metrics::s(Metrics::Space3));
                if (shortcutLabel) {
                    shortcutLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                    Type::apply(shortcutLabel, Type::bodyStrong);
                    if (m_shortcutWidget) {
                        shortcutLabel->setBuddy(m_shortcutWidget);
                    }
                    top->addWidget(shortcutLabel, 1);
                }
                if (m_shortcutWidget) {
                    m_shortcutWidget->setLayoutDirection(Qt::LeftToRight);
                    m_shortcutWidget->setMinimumWidth(qMax(m_shortcutWidget->minimumWidth(), Metrics::s(ComboMinWidth)));
                    m_shortcutWidget->setAccessibleDescription(shortcutDesc);
                    top->addWidget(m_shortcutWidget, 0);
                    subPage.tabOrder.append(m_shortcutWidget);
                }
                if (configureWidget) {
                    if (configureLabel) {
                        configureLabel->setLayoutDirection(Qt::LeftToRight);
                    }
                    if (m_shortcutConfigureButton) {
                        m_shortcutConfigureButton->setAccessibleDescription(shortcutDesc);
                        subPage.tabOrder.append(m_shortcutConfigureButton);
                    }
                    top->addWidget(configureWidget, 0);
                }
                shortcutRowLayout->addLayout(top);
                shortcutRowLayout->addWidget(makeCaption(shortcutRow, shortcutDesc));
                addOptionRow(shortcuts, shortcutRow, false, !available);
                if (available) {
                    ++shortcuts.visibleOptions;
                } else {
                    shortcutRow->hide();
                }
                finalizeSection(shortcuts);

                auto matching = addSection(subPage, Text::tr("Confirmation and matching"), "qaflSectionAutoTypeMatching");
                addCheckOption(subPage,
                               matching,
                               findWidget<QCheckBox>(generalWidget, "autoTypeAskCheckBox"),
                               Text::tr("Show a confirmation dialog before typing credentials into another window."));
                addCheckOption(subPage,
                               matching,
                               findWidget<QCheckBox>(generalWidget, "autoTypeSkipMainWindowConfirmationCheckBox"),
                               Text::tr("Type right away when you trigger Auto-Type directly from the Qafl window."),
                               true);
                addCheckOption(subPage,
                               matching,
                               findWidget<QCheckBox>(generalWidget, "autoTypeEntryTitleMatchCheckBox"),
                               Text::tr("Match items whose title appears in the target window's title bar."));
                addCheckOption(subPage,
                               matching,
                               findWidget<QCheckBox>(generalWidget, "autoTypeEntryURLMatchCheckBox"),
                               Text::tr("Match items whose website address appears in the target window's title."));
                addCheckOption(subPage,
                               matching,
                               findWidget<QCheckBox>(generalWidget, "autoTypeHideExpiredEntryCheckBox"),
                               Text::tr("Exclude expired items when picking a match for Auto-Type."));
                addCheckOption(
                    subPage,
                    matching,
                    findWidget<QCheckBox>(generalWidget, "autoTypeRelockDatabaseCheckBox"),
                    Text::tr("Lock the vault again automatically if it was unlocked only to complete Auto-Type."));
                if (!available) {
                    matching.widget->hide();
                } else {
                    finalizeSection(matching);
                }

                auto timing = addSection(subPage, Text::tr("Timing"), "qaflSectionAutoTypeTiming");
                addLabeledOption(subPage,
                                 timing,
                                 findWidget<QLabel>(generalWidget, "autoTypeStartDelayLabel"),
                                 findWidget<QSpinBox>(generalWidget, "autoTypeStartDelaySpinBox"),
                                 Text::tr("Wait this many milliseconds after switching windows before typing begins."),
                                 true);
                addLabeledOption(subPage,
                                 timing,
                                 findWidget<QLabel>(generalWidget, "autoTypeDelayLabel"),
                                 findWidget<QSpinBox>(generalWidget, "autoTypeDelaySpinBox"),
                                 Text::tr("Pause this many milliseconds between each typed keystroke."),
                                 true);
                addLabeledOption(subPage,
                                 timing,
                                 findWidget<QLabel>(generalWidget, "autoTypeRetypeLabel"),
                                 findWidget<QSpinBox>(generalWidget, "autoTypeRetypeTimeSpinBox"),
                                 Text::tr("Allow repeating the last Auto-Type item within this many seconds."),
                                 true);
                if (!available) {
                    timing.widget->hide();
                } else {
                    finalizeSection(timing);
                }

                auto portals = addSection(subPage, Text::tr("Desktop portals"), "qaflSectionAutoTypePortals");
                addCheckOption(subPage,
                               portals,
                               findWidget<QCheckBox>(generalWidget, "autoTypePreferDesktopPortalsCheckBox"),
                               Text::tr("Use the Wayland desktop portal backend instead of X11 for Auto-Type."));
                addCheckOption(subPage,
                               portals,
                               findWidget<QCheckBox>(generalWidget, "autoTypeDesktopPortalPersistConnectionCheckBox"),
                               Text::tr("Keep the remote desktop portal session open after Auto-Type finishes."));
                addCheckOption(subPage,
                               portals,
                               findWidget<QCheckBox>(generalWidget, "autoTypeDesktopPortalUseClipboardCheckBox"),
                               Text::tr("Use the remote desktop portal when accessing the clipboard during Auto-Type."));
                addLabeledOption(subPage,
                                 portals,
                                 findWidget<QLabel>(generalWidget, "autoTypeDesktopPortalPersistModeLabel"),
                                 findWidget<QComboBox>(generalWidget, "autoTypeDesktopPortalPersistModeComboBox"),
                                 Text::tr("Choose how long the desktop remembers your remote desktop permission."));
                if (!available) {
                    portals.widget->hide();
                } else {
                    finalizeSection(portals);
                }

                subPage.layout->addStretch(1);
                recordTabOrder(subPage.tabOrder);
                return container;
            }

            /// Builds the About section: the Qafl version and the KeePassXC version it is based on.
            QWidget* SettingsController::buildAboutSubPage(QWidget* parent)
            {
                auto* container = new QWidget(parent);
                container->setObjectName(QStringLiteral("qaflAdvancedAboutPage"));
                auto* layout = new QVBoxLayout(container);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(Metrics::s(Metrics::Space4));

                auto* headerRow = new QHBoxLayout();
                headerRow->setContentsMargins(0, 0, 0, 0);
                headerRow->setSpacing(Metrics::s(Metrics::Space4));
                headerRow->addWidget(Dialogs::createAboutCrest(container), 0, Qt::AlignTop);

                auto* identityCol = new QVBoxLayout();
                identityCol->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                identityCol->setSpacing(Metrics::s(Metrics::Space1));

                m_aboutTitle = new QLabel(container);
                m_aboutTitle->setObjectName(QStringLiteral("qaflSettingsAboutTitle"));
                m_aboutTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(m_aboutTitle, Type::title);
                identityCol->addWidget(m_aboutTitle);

                auto* versionLabel =
                    new QLabel(Text::tr("Version %1").arg(ltrIsolate(QStringLiteral(QAFL_VERSION_DISPLAY))), container);
                versionLabel->setObjectName(QStringLiteral("qaflSettingsAboutVersion"));
                versionLabel->setTextFormat(Qt::PlainText);
                versionLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(versionLabel, Type::bodyStrong);
                identityCol->addWidget(versionLabel);

                auto* baseLabel = new QLabel(
                    Text::tr("Based on KeePassXC %1").arg(ltrIsolate(QStringLiteral(KEEPASSXC_VERSION))), container);
                baseLabel->setObjectName(QStringLiteral("qaflSettingsAboutBase"));
                baseLabel->setTextFormat(Qt::PlainText);
                baseLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                baseLabel->setProperty("qaflSecondary", true);
                Type::apply(baseLabel, Type::caption);
                identityCol->addWidget(baseLabel);
                identityCol->addStretch(1);

                headerRow->addLayout(identityCol, 1);
                layout->addLayout(headerRow);

                auto* summary = new QLabel(
                    Text::tr("Open your encrypted KeePassXC-compatible vault offline, without a Qafl account."), container);
                summary->setObjectName(QStringLiteral("qaflSettingsAboutSummary"));
                summary->setTextFormat(Qt::PlainText);
                summary->setWordWrap(true);
                summary->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                Type::apply(summary, Type::body);
                layout->addWidget(summary);

                auto* safetyHeading = new QLabel(Text::tr("How Qafl keeps you safe"), container);
                safetyHeading->setTextFormat(Qt::PlainText);
                safetyHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(safetyHeading, Type::subtitle);
                layout->addWidget(safetyHeading);

                const auto addSafetyNote = [container, layout](const char* name, const QString& text) {
                    auto* label = new QLabel(text, container);
                    label->setObjectName(QString::fromLatin1(name));
                    label->setTextFormat(Qt::PlainText);
                    label->setWordWrap(true);
                    label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                    Type::apply(label, Type::body);
                    layout->addWidget(label);
                };
                addSafetyNote("qaflAboutNetworkNote",
                              Text::tr("Fetching site logos can contact websites. Turn off Fetch site logos in "
                                       "Site logos if you do not want those requests. Browser integration shares "
                                       "approved entries with the connected extension."));
                addSafetyNote("qaflAboutBetaNote",
                              Text::tr("Windows beta: keep a separate backup of your vault. Start with sample entries."));

                auto* divider = new QFrame(container);
                divider->setProperty("qaflSettingsDivider", true);
                divider->setFrameShape(QFrame::NoFrame);
                layout->addWidget(divider);

                auto* linksHeading = new QLabel(Text::tr("Links"), container);
                linksHeading->setTextFormat(Qt::PlainText);
                linksHeading->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(linksHeading, Type::subtitle);
                layout->addWidget(linksHeading);

                m_aboutLinks = new QLabel(container);
                m_aboutLinks->setObjectName(QStringLiteral("qaflSettingsAboutLinks"));
                m_aboutLinks->setWordWrap(true);
                m_aboutLinks->setAlignment(Qt::AlignLeading | Qt::AlignTop);
                m_aboutLinks->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
                m_aboutLinks->setOpenExternalLinks(true);
                Type::apply(m_aboutLinks, Type::body);
                layout->addWidget(m_aboutLinks);

                auto* creditsRow = new QHBoxLayout();
                creditsRow->setContentsMargins(0, Metrics::s(Metrics::Space2), 0, 0);
                creditsRow->setSpacing(Metrics::s(10));
    #ifdef KPXC_FEATURE_NETWORK
                auto* checkUpdatesButton = new QPushButton(Text::tr("Check for updates"), container);
                checkUpdatesButton->setObjectName(QStringLiteral("qaflSettingsCheckUpdates"));
                checkUpdatesButton->setAccessibleName(Text::tr("Check for updates"));
                checkUpdatesButton->setAccessibleDescription(
                    Text::tr("Check GitHub Releases for a newer SHA-256 verified version of Qafl."));
                connect(checkUpdatesButton, &QPushButton::clicked, this, [this] {
                    Updater::UpdateDialog::openForCheck(m_dialog->window());
                });
                creditsRow->addWidget(checkUpdatesButton, 0);
    #endif
                auto* creditsButton = new QPushButton(Text::tr("Credits and license…"), container);
                creditsButton->setObjectName(QStringLiteral("qaflSettingsAboutDialogButton"));
                creditsButton->setAccessibleName(Text::tr("Credits and license"));
                creditsButton->setAccessibleDescription(
                    Text::tr("Open the full About dialog with contributors, license, and debug information."));
                connect(creditsButton, &QPushButton::clicked, this, [this] {
                    if (auto* mainWindow = qobject_cast<MainWindow*>(m_dialog->window())) {
                        if (auto* action = mainWindow->findChild<QAction*>(QStringLiteral("actionAbout"))) {
                            action->trigger();
                            return;
                        }
                    }
                    auto* about = new AboutDialog(m_dialog);
                    about->open();
                });
                creditsRow->addWidget(creditsButton, 0);
                creditsRow->addStretch(1);
                layout->addLayout(creditsRow);
                layout->addStretch(1);
                return container;
            }

            void SettingsController::addAdvancedTab(const QString& title, QWidget* content)
            {
                if (!content || !m_advancedTabs) {
                    return;
                }
                content->setParent(m_advancedTabs);
                content->show();
                polishUpstreamWidgets(content);
                if (auto* layout = content->layout()) {
                    const auto margins = layout->contentsMargins();
                    layout->setContentsMargins(0, qMax(margins.top(), Metrics::s(12)), 0, margins.bottom());
                }
                m_advancedTabs->addTab(content, title);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
