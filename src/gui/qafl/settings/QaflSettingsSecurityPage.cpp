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

            /// Builds the Security & privacy page: the unlock policy presets (Convenient, Balanced, Strict),
            /// Windows Hello unlock and the related options, bound to the existing application settings widgets.
            void SettingsController::buildSecurityPage(QWidget* securityWidget)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsSecurityScroll", "qaflSettingsSecurityPage");
                makePageTitle(page, Text::tr("Security & privacy"));

                auto unlockSec = addSection(page, Text::tr("Unlock and Windows Hello"), "qaflSectionUnlock");
                m_unlockPresetSeg = new SettingsSegmented(unlockSec.card);
                m_unlockPresetSeg->setObjectName(QStringLiteral("qaflUnlockPresetSegmented"));
                auto* convenientBtn = m_unlockPresetSeg->addSegment(
                    QStringLiteral("qaflUnlockPresetConvenient"),
                    Text::tr("Convenient"),
                    int(Settings::UnlockPreset::Convenient),
                    unlockPresetDescription(Settings::UnlockPreset::Convenient));
                auto* balancedBtn = m_unlockPresetSeg->addSegment(
                    QStringLiteral("qaflUnlockPresetBalanced"),
                    Text::tr("Balanced"),
                    int(Settings::UnlockPreset::Balanced),
                    unlockPresetDescription(Settings::UnlockPreset::Balanced));
                auto* strictBtn = m_unlockPresetSeg->addSegment(
                    QStringLiteral("qaflUnlockPresetStrict"),
                    Text::tr("Strict"),
                    int(Settings::UnlockPreset::Strict),
                    unlockPresetDescription(Settings::UnlockPreset::Strict));

                m_quickUnlockCheck = findWidget<QCheckBox>(securityWidget, "quickUnlockCheckBox");
                const auto applyPresetChoice = [this](Settings::UnlockPreset preset) {
                    if (preset != Settings::UnlockPreset::Strict) {
                        m_lastBiometricPreset = preset;
                    }
                    Settings::setUnlockPreset(preset);
                    if (m_quickUnlockCheck && !config()->isManaged(Config::Security_QuickUnlock)
                        && getQuickUnlock()->isAvailable()) {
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

                auto* presetRow = addSettingsRow(
                    page,
                    unlockSec,
                    Text::tr("Unlock policy"),
                    unlockPresetDescription(Settings::unlockPreset()),
                    m_unlockPresetSeg);
                m_unlockPresetCaption = presetRow->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
                page.tabOrder.append(convenientBtn);
                page.tabOrder.append(balancedBtn);
                page.tabOrder.append(strictBtn);

                if (m_quickUnlockCheck) {
                    connect(m_quickUnlockCheck, &QCheckBox::toggled, this, [this](bool checked) {
                        if (!checked) {
                            if (Settings::unlockPreset() != Settings::UnlockPreset::Strict) {
                                Settings::setUnlockPreset(Settings::UnlockPreset::Strict);
                            }
                        } else if (Settings::unlockPreset() == Settings::UnlockPreset::Strict) {
                            Settings::setUnlockPreset(m_lastBiometricPreset);
                        }
                        syncUnlockPresetState();
                    });
                }
                addCheckOption(
                    page,
                    unlockSec,
                    m_quickUnlockCheck,
                    Text::tr("Unlock an already-opened vault with Windows Hello or Touch ID instead of retyping your master password."));
                syncUnlockPresetState();
                finalizeSection(unlockSec);

                auto locking = addSection(page, Text::tr("Clipboard and locking"), "qaflSectionLocking");
                addCheckSpinOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "clearClipboardCheckBox"),
                    findWidget<QSpinBox>(securityWidget, "clearClipboardSpinBox"),
                    Text::tr("Erase copied usernames and passwords from the clipboard after this many seconds."));
                addCheckSpinOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseIdleCheckBox"),
                    findWidget<QSpinBox>(securityWidget, "lockDatabaseIdleSpinBox"),
                    Text::tr("Lock all open vaults after you stop using your computer for this long."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseOnScreenLockCheckBox"),
                    Text::tr("Lock your vaults immediately when your computer locks, sleeps, or you close the lid."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabasesOnUserSwitchCheckBox"),
                    Text::tr("Lock your vaults when switching to another user account."));
                addCheckOption(
                    page,
                    locking,
                    findWidget<QCheckBox>(securityWidget, "lockDatabaseMinimizeCheckBox"),
                    Text::tr("Lock open vaults whenever you minimize Qafl."));
                finalizeSection(locking);

                auto privacy = addSection(page, Text::tr("Privacy and masking"), "qaflSectionPrivacy");
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "passwordsHiddenCheckBox"),
                    Text::tr("Keep passwords masked by default while creating or editing an item."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "passwordPreviewCleartextCheckBox"),
                    Text::tr("Hide passwords in the details card until you reveal them."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "hideTotpCheckBox"),
                    Text::tr("Hide one-time verification codes in the details card until you reveal them."));
                addCheckOption(
                    page,
                    privacy,
                    findWidget<QCheckBox>(securityWidget, "hideNotesCheckBox"),
                    Text::tr("Hide item notes in the details card until you choose to view them."));
                finalizeSection(privacy);

                // Post-quantum reassurance callout.
                auto* pqCard = new QFrame(page.column);
                pqCard->setObjectName(QStringLiteral("qaflQuantumCallout"));
                pqCard->setProperty("qaflSettingsCallout", QStringLiteral("info"));
                auto* pqLayout = new QVBoxLayout(pqCard);
                pqLayout->setContentsMargins(Metrics::margins(16, 14));
                pqLayout->setSpacing(Metrics::s(Metrics::Space1));
                auto* pqTitle = new QLabel(Text::tr("About quantum computers"), pqCard);
                pqTitle->setTextFormat(Qt::PlainText);
                pqTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                Type::apply(pqTitle, Type::bodyStrong);
                pqLayout->addWidget(pqTitle);
                pqLayout->addWidget(makeCaption(
                    pqCard,
                    Text::tr("Your vault file uses symmetric encryption (AES-256 or ChaCha20 with Argon2id). "
                             "Known quantum attacks do not break these at this key size, so there is nothing to change.")));
                page.layout->addWidget(pqCard);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Security & privacy"), "security-high", page.scroll);
            }

            void SettingsController::syncUnlockPresetState()
            {
                if (!m_unlockPresetSeg) {
                    return;
                }
                const bool bioAvailable = getQuickUnlock()->isAvailable();
                const bool managed = config()->isManaged(Config::Security_QuickUnlock);
                const bool managedOff = managed && !config()->get(Config::Security_QuickUnlock).toBool();
                const bool allowBiometric = bioAvailable && !managedOff;
                const Settings::UnlockPreset preset = allowBiometric ? Settings::unlockPreset() : Settings::UnlockPreset::Strict;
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
                if (m_unlockPresetCaption) {
                    m_unlockPresetCaption->setText(
                        bioAvailable
                            ? unlockPresetDescription(preset)
                            : Text::tr("Windows Hello is not set up on this PC. Set up a PIN or fingerprint in "
                                       "Windows Settings to use Convenient or Balanced unlock."));
                }
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
