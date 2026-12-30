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
} // namespace Qafl::SettingsPages

namespace Qafl::SettingsPages::detail
{
    void SettingsController::buildAccessibilitySection(CalmPage& page)
    {
        auto section = addSection(page, Text::tr("Easier to use"), "qaflSectionAccessMotion");
        m_reduceMotionCheck = new QCheckBox(section.card);
        m_reduceMotionCheck->setObjectName(QStringLiteral("qaflReduceMotionCheckBox"));
        m_reduceMotionCheck->setChecked(Settings::reduceMotion());
        connect(m_reduceMotionCheck, &QCheckBox::toggled, this, &Settings::setReduceMotion);
        connect(&Settings::changes(), &Settings::Changes::reduceMotionChanged, m_reduceMotionCheck, [this] {
            const QSignalBlocker blocker(m_reduceMotionCheck);
            m_reduceMotionCheck->setChecked(Settings::reduceMotion());
        });
        addSwitch(page,
                  section,
                  m_reduceMotionCheck,
                  Text::tr("Less motion"),
                  Text::tr("The lock opens and closes at once. Follows the computer unless you turn it on."));

        m_focusRingsCheck = new QCheckBox(section.card);
        m_focusRingsCheck->setObjectName(QStringLiteral("qaflAlwaysShowFocusRingsCheckBox"));
        m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
        connect(m_focusRingsCheck, &QCheckBox::toggled, this, &Settings::setAlwaysShowFocusRings);
        connect(&Settings::changes(), &Settings::Changes::accessibilityChanged, m_focusRingsCheck, [this] {
            const QSignalBlocker blocker(m_focusRingsCheck);
            m_focusRingsCheck->setChecked(Settings::alwaysShowFocusRings());
        });
        addSwitch(page,
                  section,
                  m_focusRingsCheck,
                  Text::tr("Always outline the focused control"),
                  Text::tr("Also while you use the mouse."));

        m_highContrastCombo = addChoice(page,
                                        section,
                                        "qaflHighContrast",
                                        Text::tr("High contrast"),
                                        Text::tr("Stronger colors and lines around everything."));
        m_highContrastCombo->addItem(Text::tr("Like the computer"), int(Settings::ThemeOverride::None));
        m_highContrastCombo->addItem(Text::tr("Always, light"), int(Settings::ThemeOverride::HighContrastLight));
        m_highContrastCombo->addItem(Text::tr("Always, dark"), int(Settings::ThemeOverride::HighContrastDark));
        const auto read = [this] {
            const QSignalBlocker blocker(m_highContrastCombo);
            m_highContrastCombo->setCurrentIndex(m_highContrastCombo->findData(int(Settings::themeOverride())));
        };
        read();
        connect(&Settings::changes(), &Settings::Changes::themeOverrideChanged, m_highContrastCombo, read);
        connect(m_highContrastCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
            Settings::setThemeOverride(
                static_cast<Settings::ThemeOverride>(m_highContrastCombo->itemData(index).toInt()));
            if (kpxcApp) {
                kpxcApp->applyTheme();
            }
        });
        finalizeSection(section);
    }
} // namespace Qafl::SettingsPages::detail
