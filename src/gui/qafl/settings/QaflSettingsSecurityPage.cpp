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
#include "gui/qafl/settings/QaflSentence.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/osutils/OSUtils.h"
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
    QString SettingsController::unlockPresetDescription(Settings::UnlockPreset preset)
    {
        switch (preset) {
        case Settings::UnlockPreset::Convenient:
            return Text::tr("Only after the computer restarts or you sign out of it.");
        case Settings::UnlockPreset::Balanced:
            return Text::tr("Once a day and after a restart, so that you never forget it.");
        case Settings::UnlockPreset::Strict:
            return Text::tr("Every time a vault opens.");
        }
        return {};
    }

    void SettingsController::buildSecurityPage(QWidget* securityWidget)
    {
        auto page = createScrollPage(m_stack, "qaflSettingsSecurityScroll", "qaflSettingsSecurityPage");
        makePageTitle(page, Text::tr("Locking and privacy"));
        addLockingSentence(page, securityWidget);
        addUnlockSection(page, securityWidget);
        const auto check = [=](const char* name) { return findWidget<QCheckBox>(securityWidget, name); };

        auto locking = addSection(page, Text::tr("Also lock when"), "qaflSectionLocking");
        addSwitch(page,
                  locking,
                  check("lockDatabaseOnScreenLockCheckBox"),
                  Text::tr("The computer locks"),
                  Text::tr("Or goes to sleep."));
        addSwitch(page,
                  locking,
                  check("lockDatabaseMinimizeCheckBox"),
                  Text::tr("Qafl is minimized"),
                  Text::tr("Every time you put its window away."));
        addSwitch(page,
                  locking,
                  check("lockDatabasesOnUserSwitchCheckBox"),
                  Text::tr("Another user signs in"),
                  Text::tr("On the same computer."));
        finalizeSection(locking);

        auto shown = addSection(page, Text::tr("Hide until I ask"), "qaflSectionAdvancedLocking");
        addSwitch(page,
                  shown,
                  check("passwordPreviewCleartextCheckBox"),
                  Text::tr("Passwords"),
                  Text::tr("Dots on an item's page, until you press the eye."));
        addSwitch(page,
                  shown,
                  check("passwordsHiddenCheckBox"),
                  Text::tr("Passwords while I edit"),
                  Text::tr("Dots while you write or change one."));
        addSwitch(page,
                  shown,
                  check("hideTotpCheckBox"),
                  Text::tr("One-time codes"),
                  Text::tr("They can still be copied while hidden."));
        addSwitch(page, shown, check("hideNotesCheckBox"), Text::tr("Notes"), Text::tr("For notes that hold secrets."));
        addScreenshotRow(page, shown);
        finalizeSection(shown);

        recordTabOrder(page.tabOrder);
        registerPage(LockingPage, Text::tr("Locking and privacy"), "security-high", page.scroll);
    }

    void SettingsController::addLockingSentence(CalmPage& page, QWidget* securityWidget)
    {
        auto* sentence = addSentence(page, "qaflSectionUnlock");
        auto* lock = sentence->addPick(QStringLiteral("qaflLockAfterPick"),
                                       Text::tr("Lock after inactivity"),
                                       Text::tr("How long the computer can wait unused before your vaults lock."));
        auto* clear = sentence->addPick(QStringLiteral("qaflClearAfterPick"),
                                        Text::tr("Clear the clipboard"),
                                        Text::tr("How long a copied password or code stays on the clipboard."));
        auto* lockCheck = findWidget<QCheckBox>(securityWidget, "lockDatabaseIdleCheckBox");
        auto* clearCheck = findWidget<QCheckBox>(securityWidget, "clearClipboardCheckBox");
        Picks::follow(lock,
                      lockCheck,
                      findWidget<QSpinBox>(securityWidget, "lockDatabaseIdleSpinBox"),
                      Picks::times({60, 300, 600, 900, 1800, 3600}, Text::tr("Never"), Text::tr("until you lock it")));
        Picks::follow(clear,
                      clearCheck,
                      findWidget<QSpinBox>(securityWidget, "clearClipboardSpinBox"),
                      Picks::times({10, 20, 30, 60, 120}, Text::tr("Never"), Text::tr("until you copy something else")));
        const auto say = [=] {
            // Whole sentences, so that each language can order its words.
            const auto first = lockCheck->isChecked() ? Text::tr("The vault locks after %1 without use.")
                                                      : Text::tr("The vault stays open %1.");
            const auto second = clearCheck->isChecked() ? Text::tr("What you copy is cleared after %2.")
                                                        : Text::tr("What you copy stays %2.");
            sentence->setText(first + QLatin1Char(' ') + second);
        };
        say();
        connect(lockCheck, &QCheckBox::toggled, sentence, say);
        connect(clearCheck, &QCheckBox::toggled, sentence, say);
        page.tabOrder.append(lock);
        page.tabOrder.append(clear);
    }

    void SettingsController::addUnlockSection(CalmPage& page, QWidget* securityWidget)
    {
        auto unlock = addSection(page, Text::tr("Opening"), "qaflSectionOpening");
        m_quickUnlockCheck = findWidget<QCheckBox>(securityWidget, "quickUnlockCheckBox");
        if (m_quickUnlockCheck) {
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
#ifdef Q_OS_MACOS
        addSwitch(page, unlock, m_quickUnlockCheck, Text::tr("Touch ID"), Text::tr("Open a locked vault with your finger."));
#else
        addSwitch(page,
                  unlock,
                  m_quickUnlockCheck,
                  Text::tr("Windows Hello"),
                  Text::tr("Face, fingerprint or PIN. The key stays in this computer's security chip."));
#endif

        m_unlockPresetSeg = new SettingsSegmented(unlock.card);
        m_unlockPresetSeg->setObjectName(QStringLiteral("qaflUnlockPresetSegmented"));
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

        struct Preset
        {
            const char* objectName;
            QString name;
            Settings::UnlockPreset preset;
        };
        const std::array<Preset, 3> presets{{
            {"qaflUnlockPresetConvenient", Text::tr("After a restart"), Settings::UnlockPreset::Convenient},
            {"qaflUnlockPresetBalanced", Text::tr("Once a day"), Settings::UnlockPreset::Balanced},
            {"qaflUnlockPresetStrict", Text::tr("Every time"), Settings::UnlockPreset::Strict},
        }};
        for (const auto& one : presets) {
            auto* button = m_unlockPresetSeg->addSegment(
                QLatin1String(one.objectName), one.name, int(one.preset), unlockPresetDescription(one.preset));
            connect(button, &QToolButton::clicked, this, [applyPresetChoice, preset = one.preset] {
                applyPresetChoice(preset);
            });
            page.tabOrder.append(button);
        }
        connect(&Settings::changes(), &Settings::Changes::unlockPresetChanged, m_unlockPresetSeg, [this] {
            syncUnlockPresetState();
        });
        const auto* row = addSettingsRow(page,
                                         unlock,
                                         Text::tr("Ask for the master password"),
                                         unlockPresetDescription(Settings::unlockPreset()),
                                         m_unlockPresetSeg);
        m_unlockPresetCaption = row->findChild<QLabel*>(QStringLiteral("qaflRowDescription"));
        syncUnlockPresetState();
        finalizeSection(unlock);
    }

    // Not a saved setting: the window's own switch, which goes back to off when Qafl closes.
    void SettingsController::addScreenshotRow(CalmPage& page, Section& section)
    {
        const auto* window = qobject_cast<MainWindow*>(m_dialog->window());
        auto* action = window ? window->findChild<QAction*>(QStringLiteral("actionAllowScreenCapture")) : nullptr;
        if (!action || !osUtils->canPreventScreenCapture()) {
            return;
        }
        auto* allow = new QCheckBox(section.card);
        allow->setObjectName(QStringLiteral("qaflAllowScreenshots"));
        const auto read = [allow, action] {
            const QSignalBlocker blocker(allow);
            allow->setChecked(!action->isChecked());
        };
        read();
        connect(action, &QAction::changed, allow, read);
        connect(allow, &QCheckBox::clicked, action, [action](bool hide) { action->setChecked(!hide); });
        addSwitch(page,
                  section,
                  allow,
                  Text::tr("Qafl's window in screenshots"),
                  Text::tr("And in recordings and shared screens. Hidden again each time Qafl starts."));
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
#ifdef Q_OS_MACOS
            const auto unavailable = Text::tr("Every time, because Touch ID is not set up on this Mac.");
#else
            const auto unavailable = Text::tr("Every time, because Windows Hello is not set up on this computer.");
#endif
            m_unlockPresetCaption->setText(bioAvailable ? unlockPresetDescription(preset) : unavailable);
        }
    }
} // namespace Qafl::SettingsPages::detail
