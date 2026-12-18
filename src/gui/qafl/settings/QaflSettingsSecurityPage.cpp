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
            QString SettingsController::unlockPresetDescription(Settings::UnlockPreset preset)
            {
                switch (preset) {
                case Settings::UnlockPreset::Convenient:
                    return Text::tr("Unlock with Windows Hello after closing or locking Qafl. Master password "
                                    "required only after PC reboot or Windows sign-out.");
                case Settings::UnlockPreset::Balanced:
                    return Text::tr("Unlock with Windows Hello for quick access, and confirm your master password "
                                    "every 24 hours or after PC reboot.");
                case Settings::UnlockPreset::Strict:
                    return Text::tr("Always require your master password whenever a vault is locked or Qafl is reopened.");
                }
                return {};
            }

            /// Builds the Security page: the unlock policy presets (Convenient, Balanced, Strict),
            /// Windows Hello unlock and the related options, bound to the existing application settings widgets.
            void SettingsController::buildSecurityPage(QWidget* securityWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsSecurityScroll", "qaflSettingsSecurityPage");
                makePageTitle(page, Text::tr("Security"));

                auto unlockSec = addSection(page, Text::tr("Unlock"), "qaflSectionUnlock");
                m_unlockPresetSeg = new SettingsSegmented(unlockSec.card);
                m_unlockPresetSeg->setObjectName(QStringLiteral("qaflUnlockPresetSegmented"));
                auto* convenientBtn =
                    m_unlockPresetSeg->addSegment(QStringLiteral("qaflUnlockPresetConvenient"),
                                                  Text::tr("Convenient"),
                                                  int(Settings::UnlockPreset::Convenient),
                                                  unlockPresetDescription(Settings::UnlockPreset::Convenient));
                auto* balancedBtn =
                    m_unlockPresetSeg->addSegment(QStringLiteral("qaflUnlockPresetBalanced"),
                                                  Text::tr("Balanced"),
                                                  int(Settings::UnlockPreset::Balanced),
                                                  unlockPresetDescription(Settings::UnlockPreset::Balanced));
                auto* strictBtn = m_unlockPresetSeg->addSegment(QStringLiteral("qaflUnlockPresetStrict"),
                                                                Text::tr("Strict"),
                                                                int(Settings::UnlockPreset::Strict),
                                                                unlockPresetDescription(Settings::UnlockPreset::Strict));

                m_quickUnlockCheck = findWidget<QCheckBox>(securityWidget, "quickUnlockCheckBox");
                const auto applyPresetChoice = [this](Settings::UnlockPreset preset) {
                    if (preset != Settings::UnlockPreset::Strict) {
                        m_lastBiometricPreset = preset;
                    }
                    Settings::setUnlockPreset(preset);
                    bool bioAvailable = false;
                    try {
                        bioAvailable = getQuickUnlock()->isAvailable();
                    } catch (...) {
                        bioAvailable = false;
                    }
                    if (m_quickUnlockCheck && !config()->isManaged(Config::Security_QuickUnlock) && bioAvailable) {
                        const bool wantQuick = preset != Settings::UnlockPreset::Strict;
                        if (m_quickUnlockCheck->isChecked() != wantQuick) {
                            const QSignalBlocker blocker(m_quickUnlockCheck);
                            m_quickUnlockCheck->setChecked(wantQuick);
                        }
                        config()->set(Config::Security_QuickUnlock, wantQuick);
                    }
                    syncUnlockPresetState();
                };
                connect(convenientBtn, &QToolButton::clicked, this, [applyPresetChoice] {
                    applyPresetChoice(Settings::UnlockPreset::Convenient);
                });
                connect(balancedBtn, &QToolButton::clicked, this, [applyPresetChoice] {
                    applyPresetChoice(Settings::UnlockPreset::Balanced);
                });
                connect(strictBtn, &QToolButton::clicked, this, [applyPresetChoice] {
                    applyPresetChoice(Settings::UnlockPreset::Strict);
                });
                connect(&Settings::changes(), &Settings::Changes::unlockPresetChanged, m_unlockPresetSeg, [this] {
                    syncUnlockPresetState();
                });

                auto* presetRow = addSettingsRow(page,
                                                 unlockSec,
                                                 Text::tr("Unlock policy"),
                                                 unlockPresetDescription(Settings::unlockPreset()),
                                                 m_unlockPresetSeg);
                m_unlockPresetCaption = presetRow->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
                page.tabOrder.append(convenientBtn);
                page.tabOrder.append(balancedBtn);
                page.tabOrder.append(strictBtn);

                if (m_quickUnlockCheck) {
    #if defined(Q_OS_MAC)
                    m_quickUnlockCheck->setText(Text::tr("Unlock with Touch ID"));
    #else
                    m_quickUnlockCheck->setText(Text::tr("Unlock with Windows Hello"));
    #endif
                    // React to user clicks (not programmatic loadSettings() updates) so opening
                    // Settings never side-effects Quick Unlock keys.
                    connect(m_quickUnlockCheck, &QCheckBox::clicked, this, [this](bool checked) {
                        bool bioAvailable = false;
                        try {
                            bioAvailable = getQuickUnlock()->isAvailable();
                        } catch (...) {
                            bioAvailable = false;
                        }
                        if (!bioAvailable || config()->isManaged(Config::Security_QuickUnlock)) {
                            syncUnlockPresetState();
                            return;
                        }
                        if (!checked) {
                            if (Settings::unlockPreset() != Settings::UnlockPreset::Strict) {
                                Settings::setUnlockPreset(Settings::UnlockPreset::Strict);
                            } else {
                                config()->set(Config::Security_QuickUnlock, false);
                            }
                        } else if (Settings::unlockPreset() == Settings::UnlockPreset::Strict) {
                            Settings::setUnlockPreset(m_lastBiometricPreset);
                        } else {
                            config()->set(Config::Security_QuickUnlock, true);
                        }
                        syncUnlockPresetState();
                    });
                }
    #if defined(Q_OS_MAC)
                addCheckOption(page, unlockSec, m_quickUnlockCheck, Text::tr("Open a locked vault with your fingerprint."));
    #else
                addCheckOption(page,
                               unlockSec,
                               m_quickUnlockCheck,
                               Text::tr("Open a locked vault with your face, fingerprint or PIN."));
    #endif
                syncUnlockPresetState();
                finalizeSection(unlockSec);

                auto locking = addSection(page, Text::tr("Locking"), "qaflSectionLocking");
                if (auto* lockIdle = findWidget<QCheckBox>(securityWidget, "lockDatabaseIdleCheckBox")) {
                    lockIdle->setText(Text::tr("Lock after inactivity"));
                    addCheckSpinOption(page,
                                       locking,
                                       lockIdle,
                                       findWidget<QSpinBox>(securityWidget, "lockDatabaseIdleSpinBox"),
                                       Text::tr("Lock your vaults when you have not used your computer for this long."));
                }
                if (auto* lockOnLock = findWidget<QCheckBox>(securityWidget, "lockDatabaseOnScreenLockCheckBox")) {
                    lockOnLock->setText(Text::tr("Lock when the computer locks"));
                    addCheckOption(page,
                                   locking,
                                   lockOnLock,
                                   Text::tr("Lock your vaults when the screen locks or the computer goes to sleep."));
                }
                if (auto* lockOnMinimize = findWidget<QCheckBox>(securityWidget, "lockDatabaseMinimizeCheckBox")) {
                    lockOnMinimize->setText(Text::tr("Lock when minimized"));
                    addCheckOption(page, locking, lockOnMinimize, Text::tr("Lock open vaults whenever you minimize Qafl."));
                }
                if (auto* lockOnSwitch = findWidget<QCheckBox>(securityWidget, "lockDatabasesOnUserSwitchCheckBox")) {
                    lockOnSwitch->setText(Text::tr("Lock when switching users"));
                    addCheckOption(
                        page, locking, lockOnSwitch, Text::tr("Lock your vaults when switching to another user account."));
                }
                finalizeSection(locking);

                auto clipboard = addSection(page, Text::tr("Clipboard"), "qaflSectionClipboard");
                if (auto* clearClipboard = findWidget<QCheckBox>(securityWidget, "clearClipboardCheckBox")) {
                    clearClipboard->setText(Text::tr("Clear clipboard after"));
                    addCheckSpinOption(page,
                                       clipboard,
                                       clearClipboard,
                                       findWidget<QSpinBox>(securityWidget, "clearClipboardSpinBox"),
                                       Text::tr("Remove a copied password or code from the clipboard after this many seconds."));
                }
                finalizeSection(clipboard);

                buildLockingAndPrivacySection(page, securityWidget);
                buildSiteLogosSection(page, generalContents);

                recordTabOrder(page.tabOrder);
                registerPage(SecurityPage, Text::tr("Security"), "security-high", page.scroll);
            }

            void SettingsController::buildLockingAndPrivacySection(CalmPage& page, QWidget* securityWidget)
            {
                auto locking = addSection(page, Text::tr("Showing secrets"), "qaflSectionAdvancedLocking");
                if (auto* passwordsHidden = findWidget<QCheckBox>(securityWidget, "passwordsHiddenCheckBox")) {
                    passwordsHidden->setText(Text::tr("Mask passwords while editing"));
                    addCheckOption(page,
                                   locking,
                                   passwordsHidden,
                                   Text::tr("Keep passwords masked by default while creating or editing an item."));
                }
                if (auto* passwordPreview = findWidget<QCheckBox>(securityWidget, "passwordPreviewCleartextCheckBox")) {
                    passwordPreview->setText(Text::tr("Hide passwords in item details"));
                    addCheckOption(page,
                                   locking,
                                   passwordPreview,
                                   Text::tr("Hide passwords in the details card until you reveal them."));
                }
                if (auto* hideTotp = findWidget<QCheckBox>(securityWidget, "hideTotpCheckBox")) {
                    hideTotp->setText(Text::tr("Hide one-time codes in item details"));
                    addCheckOption(page,
                                   locking,
                                   hideTotp,
                                   Text::tr("Hide one-time verification codes in the details card until you reveal them."));
                }
                if (auto* hideNotes = findWidget<QCheckBox>(securityWidget, "hideNotesCheckBox")) {
                    hideNotes->setText(Text::tr("Hide notes in item details"));
                    addCheckOption(page,
                                   locking,
                                   hideNotes,
                                   Text::tr("Hide item notes in the details card until you choose to view them."));
                }
                finalizeSection(locking);
            }

            void SettingsController::syncUnlockPresetState()
            {
                if (!m_unlockPresetSeg) {
                    return;
                }
                bool bioAvailable = false;
                try {
                    bioAvailable = getQuickUnlock()->isAvailable();
                } catch (...) {
                    bioAvailable = false;
                }
                const bool managed = config()->isManaged(Config::Security_QuickUnlock);
                const bool quickEnabled = !config() || config()->get(Config::Security_QuickUnlock).toBool();
                const bool managedOff = managed && !quickEnabled;
                const bool allowBiometric = bioAvailable && !managedOff;
                const Settings::UnlockPreset preset =
                    (allowBiometric && quickEnabled) ? Settings::unlockPreset() : Settings::UnlockPreset::Strict;
                if (preset != Settings::UnlockPreset::Strict) {
                    m_lastBiometricPreset = preset;
                }
                m_unlockPresetSeg->setCurrentValue(int(preset));
                for (auto* btn : m_unlockPresetSeg->buttons()) {
                    if (!btn) {
                        continue;
                    }
                    const auto val = static_cast<Settings::UnlockPreset>(btn->property("qaflSegmentValue").toInt());
                    if (val == Settings::UnlockPreset::Strict) {
                        btn->setEnabled(!managed || managedOff);
                    } else {
                        btn->setEnabled(allowBiometric && !managed);
                    }
                }
                if (m_quickUnlockCheck) {
                    const QSignalBlocker blocker(m_quickUnlockCheck);
                    m_quickUnlockCheck->setEnabled(bioAvailable && !managed);
                    m_quickUnlockCheck->setChecked(allowBiometric && preset != Settings::UnlockPreset::Strict);
                }
                if (m_unlockPresetCaption) {
    #if defined(Q_OS_MAC)
                    const QString unavailableText =
                        Text::tr("Touch ID is not set up on this Mac. Set up Touch ID in System Settings "
                                 "to use Convenient or Balanced unlock.");
    #else
                    const QString unavailableText =
                        Text::tr("Windows Hello is not set up on this PC. Set up a PIN or fingerprint in "
                                 "Windows Settings to use Convenient or Balanced unlock.");
    #endif
                    m_unlockPresetCaption->setText(bioAvailable ? unlockPresetDescription(preset) : unavailableText);
                }
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
