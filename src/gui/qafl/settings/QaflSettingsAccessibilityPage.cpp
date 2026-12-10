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
            void SettingsController::buildAccessibilitySection(CalmPage& page)
            {
                auto accessSection = addSection(page, Text::tr("Accessibility"), "qaflSectionAccessMotion");
                m_reduceMotionCheck = new QCheckBox(Text::tr("Reduce motion"), accessSection.card);
                m_reduceMotionCheck->setObjectName(QStringLiteral("qaflReduceMotionCheckBox"));
                m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                connect(m_reduceMotionCheck, &QCheckBox::toggled, this, &Settings::setReduceMotion);
                connect(&Settings::changes(), &Settings::Changes::reduceMotionChanged, m_reduceMotionCheck, [this] {
                    const QSignalBlocker blocker(m_reduceMotionCheck);
                    m_reduceMotionCheck->setChecked(Settings::reduceMotion());
                });
                addCheckOption(page, accessSection, m_reduceMotionCheck, QString());

                m_focusRingsCheck = new QCheckBox(Text::tr("Always show focus outlines"), accessSection.card);
                m_focusRingsCheck->setObjectName(QStringLiteral("qaflAlwaysShowFocusRingsCheckBox"));
                m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                connect(m_focusRingsCheck, &QCheckBox::toggled, this, &Settings::setAlwaysShowFocusRings);
                connect(&Settings::changes(), &Settings::Changes::accessibilityChanged, m_focusRingsCheck, [this] {
                    const QSignalBlocker blocker(m_focusRingsCheck);
                    m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
                });
                addCheckOption(page, accessSection, m_focusRingsCheck, QString());

                m_highContrastCombo = new QComboBox(accessSection.card);
                m_highContrastCombo->setObjectName(QStringLiteral("qaflHighContrastCombo"));
                m_highContrastCombo->addItem(Text::tr("System"), int(Settings::ThemeOverride::None));
                m_highContrastCombo->addItem(MainWindow::tr("Light"), int(Settings::ThemeOverride::HighContrastLight));
                m_highContrastCombo->addItem(MainWindow::tr("Dark"), int(Settings::ThemeOverride::HighContrastDark));
                m_highContrastCombo->setCurrentIndex(m_highContrastCombo->findData(int(Settings::themeOverride())));
                connect(m_highContrastCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
                    const auto override =
                        static_cast<Settings::ThemeOverride>(m_highContrastCombo->itemData(index).toInt());
                    Settings::setThemeOverride(override);
                    if (auto* app = kpxcApp) {
                        app->applyTheme();
                    }
                });
                connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, m_highContrastCombo, [this] {
                    const QSignalBlocker blocker(m_highContrastCombo);
                    m_highContrastCombo->setCurrentIndex(m_highContrastCombo->findData(int(Settings::themeOverride())));
                });
                auto* highContrastLabel = new QLabel(Text::tr("High contrast"), accessSection.card);
                highContrastLabel->setObjectName(QStringLiteral("qaflHighContrastLabel"));
                addLabeledOption(page,
                                 accessSection,
                                 highContrastLabel,
                                 m_highContrastCombo,
                                 Text::tr("Follow your system, or override with a high-contrast theme."));
                finalizeSection(accessSection);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
