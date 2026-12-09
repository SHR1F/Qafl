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
    } // namespace

    namespace detail
    {
            void SettingsController::buildAccessibilityPage()
            {
                auto page = createScrollPage(m_stack, "qaflSettingsAccessScroll", "qaflSettingsAccessPage");
                makePageTitle(page, Text::tr("Accessibility"));

                auto motionSec = addSection(page, Text::tr("Motion and focus"), "qaflSectionAccessMotion");
                m_reduceMotionCheck = new QCheckBox(Text::tr("Reduce motion"), motionSec.card);
                m_reduceMotionCheck->setObjectName(QStringLiteral("qaflReduceMotionCheckBox"));
                m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                connect(m_reduceMotionCheck, &QCheckBox::toggled, this, &Settings::setReduceMotion);
                connect(&Settings::changes(), &Settings::Changes::reduceMotionChanged, m_reduceMotionCheck, [this] {
                    const QSignalBlocker blocker(m_reduceMotionCheck);
                    m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                });
                addCheckOption(
                    page,
                    motionSec,
                    m_reduceMotionCheck,
                    Text::tr("Turn off toggle animations, fades, and the unlock shake. Also follows Windows animation settings."));

                m_focusRingsCheck = new QCheckBox(Text::tr("Always show focus rings"), motionSec.card);
                m_focusRingsCheck->setObjectName(QStringLiteral("qaflAlwaysShowFocusRingsCheckBox"));
                m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                connect(m_focusRingsCheck, &QCheckBox::toggled, this, &Settings::setAlwaysShowFocusRings);
                connect(&Settings::changes(), &Settings::Changes::accessibilityChanged, m_focusRingsCheck, [this] {
                    const QSignalBlocker blocker(m_focusRingsCheck);
                    m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                });
                addCheckOption(
                    page,
                    motionSec,
                    m_focusRingsCheck,
                    Text::tr("Keep keyboard focus outlines visible on controls even after clicking with a mouse."));
                finalizeSection(motionSec);

                auto displaySec = addSection(page, Text::tr("Contrast and text size"), "qaflSectionAccessDisplay");
                m_highContrastSeg = new SettingsSegmented(displaySec.card);
                m_highContrastSeg->setObjectName(QStringLiteral("qaflHighContrastSegmented"));
                auto* hcAuto = m_highContrastSeg->addSegment(
                    QStringLiteral("qaflHighContrastAuto"),
                    Text::tr("System"),
                    int(Settings::ThemeOverride::None),
                    Text::tr("Follow system high-contrast settings automatically."));
                auto* hcLight = m_highContrastSeg->addSegment(
                    QStringLiteral("qaflHighContrastLight"),
                    MainWindow::tr("Light"),
                    int(Settings::ThemeOverride::HighContrastLight),
                    Text::tr("Use Qafl's AAA high-contrast light palette."));
                auto* hcDark = m_highContrastSeg->addSegment(
                    QStringLiteral("qaflHighContrastDark"),
                    MainWindow::tr("Dark"),
                    int(Settings::ThemeOverride::HighContrastDark),
                    Text::tr("Use Qafl's AAA high-contrast dark palette."));
                const auto applyHc = [](Settings::ThemeOverride ov) {
                    Settings::setThemeOverride(ov);
                    if (auto* app = kpxcApp) {
                        app->applyTheme();
                    }
                };
                connect(hcAuto, &QToolButton::clicked, this, [applyHc] { applyHc(Settings::ThemeOverride::None); });
                connect(hcLight, &QToolButton::clicked, this, [applyHc] { applyHc(Settings::ThemeOverride::HighContrastLight); });
                connect(hcDark, &QToolButton::clicked, this, [applyHc] { applyHc(Settings::ThemeOverride::HighContrastDark); });
                connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, m_highContrastSeg, [this] {
                    m_highContrastSeg->setCurrentValue(int(Settings::themeOverride()));
                });
                m_highContrastSeg->setCurrentValue(int(Settings::themeOverride()));
                addSettingsRow(
                    page,
                    displaySec,
                    Text::tr("High contrast"),
                    Text::tr("Windows contrast themes switch Qafl automatically, or override high contrast here."),
                    m_highContrastSeg);
                page.tabOrder.append(hcAuto);
                page.tabOrder.append(hcLight);
                page.tabOrder.append(hcDark);

                m_accessZoom = new ZoomControl(QStringLiteral("qaflAccessZoom"), displaySec.card);
                addSettingsRow(
                    page,
                    displaySec,
                    Text::tr("Text size and zoom"),
                    Text::tr("Adjust overall interface scale between 85% and 150%."),
                    m_accessZoom);
                m_accessZoom->appendToTabOrder(page.tabOrder);
                finalizeSection(displaySec);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Accessibility"), "password-show-on", page.scroll);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
