/*
 *  Copyright (C) 2011 Felix Geyer <debfx@fobos.de>
 *  Copyright (C) 2017 KeePassXC Team <team@keepassxc.org>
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

#include "DatabaseOpenWidget.h"
#include "ui_DatabaseOpenWidget.h"

#include "config-keepassx.h"
#ifdef KPXC_FEATURE_NETWORK
#include "cloud/CloudSyncManager.h"
#include "gui/qafl/vault/QaflOpenFromCloud.h" // QAFL-HOOK: open existing cloud vault from unlock error
#endif
#include "core/Database.h"
#include "format/KeePass2.h"
#include "gui/FileDialog.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/styles/qafl/QaflIcons.h" // QAFL-HOOK: live public unlock icon
#include "gui/qafl/onboarding/QaflOnboarding.h" // QAFL-HOOK: unlock presentation
#include "gui/styles/qafl/QaflPalette.h" // QAFL-HOOK: gate unlock presentation on the Qafl theme
#include "gui/qafl/settings/QaflSettings.h" // QAFL-HOOK: UnlockPreset policy & live refresh
#include "keys/ChallengeResponseKey.h"
#include "keys/FileKey.h"
#include "keys/drivers/YubiKeyInterfaceUSB.h"
#include "quickunlock/QuickUnlockInterface.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QEventLoop>
#include <QFileInfo>
#include <QFont>
#include <QPromise>
#include <QThread>

#include <memory>

namespace
{
    constexpr int clearFormsDelay = 30000;

    bool isQuickUnlockAvailable()
    {
        try {
            if (Qafl::isActive() && Qafl::Settings::unlockPreset() == Qafl::Settings::UnlockPreset::Strict) {
                return false;
            }
            if (config()->get(Config::Security_QuickUnlock).toBool()) {
                return getQuickUnlock()->isAvailable();
            }
            return false;
        } catch (...) {
            return false;
        }
    }

    QString formatQuickUnlockFallbackMessage(const QString& err)
    {
        const QString trimmed = err.trimmed();
        if (trimmed.isEmpty()) {
#if defined(Q_OS_MACOS)
            return DatabaseOpenWidget::tr("Touch ID didn't work. Enter your master password instead.");
#elif defined(Q_OS_WIN)
            return DatabaseOpenWidget::tr("Windows Hello didn't work. Enter your master password instead.");
#else
            return DatabaseOpenWidget::tr("Quick Unlock didn't work. Enter your master password instead.");
#endif
        }
        if (trimmed.contains(QLatin1String("master password"), Qt::CaseInsensitive)) {
            return trimmed;
        }
        const QString clean = trimmed.endsWith(QLatin1Char('.')) ? trimmed : trimmed + QLatin1Char('.');
#if defined(Q_OS_MACOS)
        return DatabaseOpenWidget::tr("Touch ID didn't work: %1 Enter your master password instead.").arg(clean);
#elif defined(Q_OS_WIN)
        return DatabaseOpenWidget::tr("Windows Hello didn't work: %1 Enter your master password instead.").arg(clean);
#else
        return DatabaseOpenWidget::tr("Quick Unlock didn't work: %1 Enter your master password instead.").arg(clean);
#endif
    }
} // namespace

DatabaseOpenWidget::DatabaseOpenWidget(QWidget* parent)
    : DialogyWidget(parent)
    , m_ui(new Ui::DatabaseOpenWidget())
    , m_db(nullptr)
    , m_deviceListener(new DeviceListener(this))
{
    m_ui->setupUi(this);
    Qafl::IconTheme::watchPublicUnlockIcon(m_ui->dbIconLabel, m_db); // QAFL-HOOK: live public unlock icon

    m_ui->messageWidget->setHidden(true);
    m_ui->messageWidget->setWordWrap(true);
    m_ui->messageWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

    m_hideTimer.setInterval(clearFormsDelay);
    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, [this] {
        // Reset the password field after being hidden for a set time
        m_ui->editPassword->setText("");
        m_ui->editPassword->setShowPassword(false);
    });

    QFont font;
    font.setPointSize(font.pointSize() + 4);
    font.setBold(true);
    m_ui->labelHeadline->setFont(font);

    m_ui->quickUnlockButton->setFont(font);
    m_ui->quickUnlockButton->setIcon(
        icons()->icon("fingerprint", true, palette().color(QPalette::Active, QPalette::HighlightedText)));
    m_ui->quickUnlockButton->setIconSize({32, 32});

    connect(m_ui->buttonBrowseFile, SIGNAL(clicked()), SLOT(browseKeyFile()));

    auto okBtn = m_ui->buttonBox->button(QDialogButtonBox::Ok);
    okBtn->setText(tr("Unlock"));
    okBtn->setDefault(true);
    connect(m_ui->buttonBox, SIGNAL(accepted()), SLOT(openDatabase()));
    connect(m_ui->buttonBox, SIGNAL(rejected()), SLOT(reject()));

    m_ui->addKeyFileLinkLabel->setText(QStringLiteral("<a href=\"#\" style=\"text-decoration: underline\">%1</a>")
                                           .arg(tr("I have a key file").toHtmlEscaped()));
    connect(m_ui->addKeyFileLinkLabel, &QLabel::linkActivated, this, &DatabaseOpenWidget::browseKeyFile);
    connect(m_ui->keyFileLineEdit, &PasswordWidget::textChanged, this, [&](const QString& text) {
        bool state = !text.isEmpty();
        m_ui->addKeyFileLinkLabel->setVisible(!state);
        m_ui->selectKeyFileComponent->setVisible(state);
    });
    connect(m_ui->useHardwareKeyCheckBox, &QCheckBox::toggled, m_ui->hardwareKeyCombo, &QComboBox::setEnabled);

    m_ui->selectKeyFileComponent->setVisible(false);
    toggleHardwareKeyComponent(false);

    QSizePolicy sp = m_ui->hardwareKeyProgress->sizePolicy();
    sp.setRetainSizeWhenHidden(true);
    m_ui->hardwareKeyProgress->setSizePolicy(sp);

    connect(m_deviceListener, &DeviceListener::devicePlugged, this, [this] { pollHardwareKey(false, 500); });
    connect(YubiKey::instance(), SIGNAL(detectComplete(bool)), SLOT(hardwareKeyResponse(bool)), Qt::QueuedConnection);

    connect(YubiKey::instance(), &YubiKey::userInteractionRequest, this, [this] {
        // Show the press notification if we are in an independent window (e.g., DatabaseOpenDialog)
        if (window() != getMainWindow()) {
            m_ui->messageWidget->showMessage(tr("Please present or touch your YubiKey to continue…"),
                                             MessageWidget::Information,
                                             MessageWidget::DisableAutoHide);
        }
    });
    connect(YubiKey::instance(), &YubiKey::challengeCompleted, this, [this] { m_ui->messageWidget->hide(); });

    m_ui->noHardwareKeysFoundLabel->setVisible(false);
    m_ui->refreshHardwareKeys->setIcon(icons()->icon("yubikey-refresh", true));
    connect(m_ui->refreshHardwareKeys, &QPushButton::clicked, this, [this] { pollHardwareKey(true); });
    m_hideNoHardwareKeysFoundTimer.setInterval(2000);
    connect(&m_hideNoHardwareKeysFoundTimer, &QTimer::timeout, this, [this] {
        m_ui->noHardwareKeysFoundLabel->setVisible(false);
    });

    // QuickUnlock actions
    connect(m_ui->quickUnlockButton, &QPushButton::clicked, this, [this] { triggerQuickUnlock(); });
    connect(m_ui->resetQuickUnlockButton, &QPushButton::clicked, this, [this] { resetQuickUnlock(); });
    m_ui->resetQuickUnlockButton->setShortcut(Qt::Key_Escape);
    connect(&m_openWatcher, &QFutureWatcher<OpenResult>::finished, this, &DatabaseOpenWidget::onDatabaseOpenFinished);
    connect(&Qafl::Settings::changes(), &Qafl::Settings::Changes::unlockPresetChanged, this, [this] {
        if (Qafl::isActive() && Qafl::Settings::unlockPreset() == Qafl::Settings::UnlockPreset::Strict) {
            ++m_loadGeneration;
            if (m_awaitingQuickUnlock && !m_openWatcher.isRunning()) {
                m_awaitingQuickUnlock = false;
                setUserInteractionLock(false);
            }
        }
        toggleQuickUnlockScreen();
    });
    connect(config(), &Config::changed, this, [this](Config::ConfigKey key) {
        if (key == Config::Security_QuickUnlock && !config()->get(Config::Security_QuickUnlock).toBool()) {
            ++m_loadGeneration;
            if (m_awaitingQuickUnlock && !m_openWatcher.isRunning()) {
                m_awaitingQuickUnlock = false;
                setUserInteractionLock(false);
            }
            toggleQuickUnlockScreen();
        }
    });
    if (Qafl::isActive()) Qafl::Onboarding::installUnlock(this, *m_ui); // QAFL-HOOK: arrange the existing unlock controls
}

DatabaseOpenWidget::~DatabaseOpenWidget()
{
    m_openWatcher.disconnect(this);
    if (m_openWatcher.isRunning()) {
        m_openWatcher.cancel();
    }
}

void DatabaseOpenWidget::toggleHardwareKeyComponent(bool state)
{
    m_ui->hardwareKeyProgress->setVisible(false);
    m_ui->hardwareKeyComponent->setVisible(state);
    m_ui->hardwareKeyCombo->setVisible(state && m_ui->hardwareKeyCombo->count() != 1);

    m_ui->noHardwareKeysFoundLabel->setVisible(!state && m_manualHardwareKeyRefresh);
    m_ui->noHardwareKeysFoundLabel->setText(YubiKey::instance()->connectedKeys() > 0
                                                ? tr("Hardware keys found, but no slots are configured.")
                                                : tr("No hardware keys found."));

    if (!state) {
        m_ui->useHardwareKeyCheckBox->setChecked(false);
    }
    if (m_ui->hardwareKeyCombo->count() == 1) {
        m_ui->useHardwareKeyCheckBox->setText(
            tr("Use hardware key [Serial: %1]")
                .arg(m_ui->hardwareKeyCombo->itemData(m_ui->hardwareKeyCombo->currentIndex())
                         .value<YubiKeySlot>()
                         .first));
    } else {
        m_ui->useHardwareKeyCheckBox->setText(tr("Use hardware key"));
    }
}
void DatabaseOpenWidget::closeDatabase()
{
    int closeWarningInterval = 3000;

    if (!m_triedToQuit && window() == getMainWindow()) {
        m_triedToQuit = true;
        m_ui->messageWidget->showMessage(
            tr("Press ESC again to close this database"), MessageWidget::Warning, closeWarningInterval);

        QTimer::singleShot(closeWarningInterval, this, [this]() { m_triedToQuit = false; });
        return;
    }
    reject();
}

void DatabaseOpenWidget::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        closeDatabase();
    } else {
        DialogyWidget::keyPressEvent(event);
    }
}

bool DatabaseOpenWidget::event(QEvent* event)
{
    bool ret = DialogyWidget::event(event);
    auto type = event->type();

    if (type == QEvent::Show || type == QEvent::WindowActivate) {
        if (isOnQuickUnlockScreen() && (m_db.isNull() || !canPerformQuickUnlock())) {
            resetQuickUnlock();
        }
        toggleQuickUnlockScreen();

        if (type == QEvent::Show) {
#ifdef Q_OS_WIN
            m_deviceListener->registerHotplugCallback(true,
                                                      true,
                                                      YubiKeyInterfaceUSB::YUBICO_USB_VID,
                                                      DeviceListener::MATCH_ANY,
                                                      &DeviceListenerWin::DEV_CLS_KEYBOARD);
            m_deviceListener->registerHotplugCallback(true,
                                                      true,
                                                      YubiKeyInterfaceUSB::ONLYKEY_USB_VID,
                                                      DeviceListener::MATCH_ANY,
                                                      &DeviceListenerWin::DEV_CLS_KEYBOARD);
#else
            m_deviceListener->registerHotplugCallback(true, true, YubiKeyInterfaceUSB::YUBICO_USB_VID);
            m_deviceListener->registerHotplugCallback(true, true, YubiKeyInterfaceUSB::ONLYKEY_USB_VID);
#endif
        }

        if (isVisible()) {
            m_hideTimer.stop();
            // Avoid re-polling hardware keys (and spinning the 60 FPS indeterminate progress bar)
            // on every WindowActivate when we already completed an initial poll for this unlock view.
            // Device hotplug callbacks and manual refresh still trigger pollHardwareKey().
            if (type == QEvent::Show || !m_hasPolledHardwareKey) {
                pollHardwareKey();
            }
            maybeAutoPromptQuickUnlock();
        }

        ret = true;
    } else if (type == QEvent::Hide || type == QEvent::WindowDeactivate) {
        // If auto-prompt was suppressed after a manual lock, leaving/minimizing re-arms it
        // so returning to the window later offers Quick Unlock once.
        if (m_suppressAutoPromptUntilDeactivate) {
            m_suppressAutoPromptUntilDeactivate = false;
            m_helloAutoPromptedForLoad = false;
        }

        // Schedule form clearing if we are hidden
        if (!m_hideTimer.isActive()) {
            m_hideTimer.start();
        }

        if (type == QEvent::Hide) {
            m_deviceListener->deregisterAllHotplugCallbacks();
        }

        ret = true;
    }

    return ret;
}

bool DatabaseOpenWidget::unlockingDatabase()
{
    return m_unlockingDatabase;
}

void DatabaseOpenWidget::showMessage(const QString& text, MessageWidget::MessageType type, int autoHideTimeout)
{
    m_ui->messageWidget->showMessage(text, type, autoHideTimeout);
}

void DatabaseOpenWidget::load(const QString& filename,
                              bool deferCloudDownload,
                              const QUuid& knownPublicUuid,
                              bool suppressAutoPrompt)
{
    ++m_loadGeneration;
    if (!knownPublicUuid.isNull()) {
        m_lastPublicUuid = knownPublicUuid;
    } else if (filename != m_filename) {
        m_lastPublicUuid = QUuid();
    }
    m_publicHeadersLoaded = false;
    m_deferCloudDownload = deferCloudDownload;
    m_helloAutoPromptedForLoad = suppressAutoPrompt;
    m_suppressAutoPromptUntilDeactivate = suppressAutoPrompt;
    m_pendingUnlockKey.clear();
    m_pendingUnlockBlockQuickUnlock = false;
    m_pendingUnlockFromQuickUnlock = false;
    m_shouldOfferQuickUnlockSetup = false;

    clearForms();
    m_downloadingCloudVault = false;
    const auto existingActions = m_ui->messageWidget->actions();
    for (QAction* act : existingActions) {
        if (act == m_cloudRetryAction || act->property("qaflCloudMessageAction").toBool()) {
            m_ui->messageWidget->removeAction(act);
            act->deleteLater();
        }
    }
    m_cloudRetryAction.clear();

    m_filename = filename;

    refreshPublicHeaders();

    if (config()->get(Config::RememberLastKeyFiles).toBool()) {
        auto lastKeyFiles = config()->get(Config::LastKeyFiles).toHash();
        if (lastKeyFiles.contains(m_filename)) {
            m_ui->keyFileLineEdit->setText(lastKeyFiles[m_filename].toString());
        }
    }

    toggleQuickUnlockScreen();

    // Do initial auto-poll
    pollHardwareKey();

#ifdef KPXC_FEATURE_NETWORK
    if (!m_filename.isEmpty() && !QFileInfo::exists(m_filename)
        && Qafl::Cloud::CloudSyncManager::instance()->isCloudRecoverableProfilePath(m_filename)) {
        if (!m_deferCloudDownload) {
            ensureCloudOnlyVaultReady(false);
        }
        return;
    }
#endif

    maybeAutoPromptQuickUnlock();
}

void DatabaseOpenWidget::refreshPublicHeaders()
{
    // Read public headers only when the vault file actually exists on disk;
    // missing/wiped CloudOnly caches must preserve m_lastPublicUuid instead of
    // overwriting it with Database::publicUuid()'s synthetic path hash fallback.
    m_publicHeadersLoaded = false;
    m_db.reset(new Database());
    if (!m_filename.isEmpty() && QFileInfo::exists(m_filename)) {
        QString error;
        m_db->open(m_filename, nullptr, &error);
        m_publicHeadersLoaded = true;
        const QUuid existingUuid = existingPublicUuid(m_db.data());
        if (!existingUuid.isNull()) {
            m_lastPublicUuid = existingUuid;
        }
    }

    m_ui->fileNameLabel->setRawText(m_filename);

    // Set the public name if defined
    auto label = tr("Unlock Qafl Database");
    if (!m_db->publicName().isEmpty()) {
        label.append(QStringLiteral(": %1").arg(m_db->publicName()));
    }
    m_ui->labelHeadline->setText(label);
    if (Qafl::isActive()) {
        Qafl::Onboarding::setUnlockTitle(*m_ui, m_filename, *m_db); // QAFL-HOOK: display the public vault name, sign and path
    }

    // Apply the public color to the central unlock stack if defined
    auto color = m_db->publicColor();
    if (!color.isEmpty() && !Qafl::isActive()) { // QAFL-HOOK: the color is on the sign over the name
        m_ui->centralStack->setStyleSheet(QStringLiteral("QStackedWidget {border: 4px solid %1}").arg(color));
    } else {
        m_ui->centralStack->setStyleSheet(QString());
    }

    // Show the database icon if defined
    auto iconIndex = m_db->publicIcon();
    if (iconIndex >= 0 && iconIndex < databaseIcons()->count()) {
        m_ui->dbIconLabel->setPixmap(databaseIcons()->icon(iconIndex, IconSize::Large));
        m_ui->dbIconLabel->setVisible(true);
    } else {
        m_ui->dbIconLabel->setPixmap({});
        m_ui->dbIconLabel->setVisible(false);
    }
}

void DatabaseOpenWidget::ensureCloudOnlyVaultReady(bool unlockAfterDownload)
{
#ifdef KPXC_FEATURE_NETWORK
    if (m_downloadingCloudVault || m_filename.isEmpty()) {
        return;
    }
    auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
    if (!mgr->isCloudRecoverableProfilePath(m_filename)) {
        return;
    }

    const auto oldActions = m_ui->messageWidget->actions();
    for (QAction* act : oldActions) {
        if (act == m_cloudRetryAction || act->property("qaflCloudMessageAction").toBool()) {
            m_ui->messageWidget->removeAction(act);
            act->deleteLater();
        }
    }
    m_cloudRetryAction.clear();

    m_downloadingCloudVault = true;
    setUserInteractionLock(true);

    const QString targetPath = m_filename;
    const QString providerName = mgr->providerDisplayNameForPath(targetPath);
    const QString displayProvider = providerName.isEmpty() ? tr("cloud") : providerName;
    m_ui->messageWidget->showMessage(
        tr("Downloading encrypted vault from %1…").arg(displayProvider),
        MessageWidget::Information,
        MessageWidget::DisableAutoHide);
    m_ui->messageWidget->updateGeometry();
    m_ui->messageWidget->adjustSize();

    QPointer<DatabaseOpenWidget> self(this);
    mgr->ensureCloudVaultReady(
        targetPath, [self, targetPath, providerName, unlockAfterDownload](bool ok, const QString& error) {
            if (!self || self->m_filename != targetPath) {
                return;
            }
            self->m_downloadingCloudVault = false;
            self->m_deferCloudDownload = false;
            if (ok) {
                self->m_ui->messageWidget->hideMessage();
                self->refreshPublicHeaders();
                self->toggleQuickUnlockScreen();
                if (unlockAfterDownload && self->m_pendingUnlockKey) {
                    auto key = self->m_pendingUnlockKey;
                    const bool blockQuick = self->m_pendingUnlockBlockQuickUnlock;
                    const bool fromQuick = self->m_pendingUnlockFromQuickUnlock;
                    self->m_pendingUnlockKey.clear();
                    self->m_pendingUnlockBlockQuickUnlock = false;
                    self->m_pendingUnlockFromQuickUnlock = false;
                    self->setUserInteractionLock(false);
                    self->startDatabaseUnlockWithKey(key, blockQuick, fromQuick);
                    return;
                }
                self->setUserInteractionLock(false);
                if (unlockAfterDownload) {
                    self->openDatabase();
                } else {
                    self->m_ui->editPassword->setFocus();
                    self->maybeAutoPromptQuickUnlock();
                }
                return;
            }

            self->m_pendingUnlockKey.clear();
            self->m_pendingUnlockBlockQuickUnlock = false;
            self->m_pendingUnlockFromQuickUnlock = false;
            self->setUserInteractionLock(false);

            auto* retryAction = new QAction(tr("Retry"), self);
            retryAction->setProperty("qaflCloudMessageAction", true);
            connect(retryAction, &QAction::triggered, self, [self, unlockAfterDownload]() {
                if (self) {
                    self->ensureCloudOnlyVaultReady(unlockAfterDownload);
                }
            });
            self->m_cloudRetryAction = retryAction;
            self->m_ui->messageWidget->addAction(retryAction);

            auto* openFromCloudAction = new QAction(tr("Open from cloud…"), self);
            openFromCloudAction->setProperty("qaflCloudMessageAction", true);
            connect(openFromCloudAction, &QAction::triggered, self, [self]() {
                if (!self) {
                    return;
                }
                const QString picked = Qafl::OpenFromCloud::promptAndDownloadVault(self->window());
                if (!picked.isEmpty()) {
                    if (auto* mw = qobject_cast<MainWindow*>(self->window())) {
                        mw->openDatabase(picked);
                    }
                }
            });
            self->m_ui->messageWidget->addAction(openFromCloudAction);

            const QString msg = !providerName.isEmpty()
                                    ? tr("Could not load cloud vault from %1 — %2").arg(providerName, error)
                                    : tr("Could not load cloud vault — %1").arg(error);
            self->m_ui->messageWidget->showMessage(msg, MessageWidget::Error, MessageWidget::DisableAutoHide);
            self->m_ui->messageWidget->updateGeometry();
            self->m_ui->messageWidget->adjustSize();
            if (unlockAfterDownload) {
                emit self->openOperationFinished();
            }
        });
#else
    Q_UNUSED(unlockAfterDownload)
#endif
}

void DatabaseOpenWidget::clearForms()
{
    m_shouldOfferQuickUnlockSetup = false;
    setUserInteractionLock(false);
    m_hasPolledHardwareKey = false;
    m_ui->editPassword->setText("");
    m_ui->editPassword->setShowPassword(false);
    m_ui->keyFileLineEdit->clear();
    m_ui->keyFileLineEdit->setShowPassword(false);
    m_ui->keyFileLineEdit->setClearButtonEnabled(true);
    m_ui->hardwareKeyCombo->clear();
    toggleHardwareKeyComponent(false);
    toggleQuickUnlockScreen();

    m_db.reset(new Database(m_filename));
}

QSharedPointer<Database> DatabaseOpenWidget::database()
{
    return m_db;
}

QString DatabaseOpenWidget::filename()
{
    return m_filename;
}

void DatabaseOpenWidget::enterKey(const QString& pw, const QString& keyFile)
{
    if (unlockingDatabase()) {
        qWarning("Ignoring unlock request for %s because of running unlock action.", qPrintable(m_filename));
        return;
    }

    m_ui->editPassword->setText(pw);
    m_ui->keyFileLineEdit->setText(keyFile);
    m_blockQuickUnlock = true;
    openDatabase();
    if (m_openWatcher.isRunning()) {
        QEventLoop waitLoop;
        connect(this, &DatabaseOpenWidget::openOperationFinished, &waitLoop, &QEventLoop::quit);
        waitLoop.exec(QEventLoop::ExcludeUserInputEvents);
    }
}

void DatabaseOpenWidget::openDatabase()
{
    if (m_unlockingDatabase || m_awaitingQuickUnlock) {
        return;
    }

    if (isOnQuickUnlockScreen()) {
        startAsyncQuickUnlock();
        return;
    }

    // Cache this variable for future use then reset
    const bool blockQuickUnlock = m_blockQuickUnlock;
    m_blockQuickUnlock = false;

    setUserInteractionLock(true);
    m_ui->editPassword->setShowPassword(false);
    m_ui->messageWidget->hide();

    const auto databaseKey = buildDatabaseKey();
    if (!databaseKey) {
        setUserInteractionLock(false);
        emit openOperationFinished();
        return;
    }

    startDatabaseUnlockWithKey(databaseKey, blockQuickUnlock);
}

void DatabaseOpenWidget::startDatabaseUnlockWithKey(const QSharedPointer<CompositeKey>& databaseKey,
                                                    bool blockQuickUnlock,
                                                    bool fromQuickUnlock)
{
    if (!databaseKey) {
        setUserInteractionLock(false);
        emit openOperationFinished();
        return;
    }
    if (!m_unlockingDatabase) {
        setUserInteractionLock(true);
    }

    // Fast-fail synchronously for missing/empty paths without spawning a worker thread,
    // unless this is a cloud-recoverable vault whose local file/cache needs to be downloaded first.
    if (m_filename.isEmpty() || !QFileInfo::exists(m_filename)) {
#ifdef KPXC_FEATURE_NETWORK
        if (!m_filename.isEmpty()
            && Qafl::Cloud::CloudSyncManager::instance()->isCloudRecoverableProfilePath(m_filename)) {
            m_pendingUnlockKey = databaseKey;
            m_pendingUnlockBlockQuickUnlock = blockQuickUnlock;
            m_pendingUnlockFromQuickUnlock = fromQuickUnlock;
            setUserInteractionLock(false);
            ensureCloudOnlyVaultReady(true);
            return;
        }
#endif
        OpenResult result;
        result.db.reset(new Database());
        result.key = databaseKey;
        result.blockQuickUnlock = blockQuickUnlock;
        result.fromQuickUnlock = fromQuickUnlock;
        result.ok = result.db->open(m_filename, databaseKey, &result.error);
        handleOpenResult(result);
        return;
    }

    // Construct Database on the GUI thread to keep Database::s_uuidMap thread-safe,
    // then move it to a dedicated worker thread for Argon2id KDF & KDBX decryption.
    auto db = QSharedPointer<Database>::create();
    const QString filename = m_filename;
    QThread* guiThread = QCoreApplication::instance()->thread();

    auto promise = std::make_shared<QPromise<OpenResult>>();
    QFuture<OpenResult> future = promise->future();
    promise->start();

    QThread* worker =
        QThread::create([promise, db, filename, databaseKey, blockQuickUnlock, fromQuickUnlock, guiThread]() mutable {
            QString error;
            const bool ok = db->open(filename, databaseKey, &error);
            db->moveToThread(guiThread);
            if (promise->isCanceled()) {
                // Destroy Database back on the GUI thread if DatabaseOpenWidget was closed mid-unlock.
                QMetaObject::invokeMethod(
                    QCoreApplication::instance(),
                    [db = std::move(db)]() mutable { db.reset(); },
                    Qt::QueuedConnection);
                promise->finish();
                return;
            }
            OpenResult result;
            result.db = std::move(db);
            result.key = databaseKey;
            result.error = std::move(error);
            result.ok = ok;
            result.blockQuickUnlock = blockQuickUnlock;
            result.fromQuickUnlock = fromQuickUnlock;
            promise->addResult(std::move(result));
            promise->finish();
        });
    db->moveToThread(worker);
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    m_openWatcher.setFuture(future);
    worker->start();
}

void DatabaseOpenWidget::onDatabaseOpenFinished()
{
    if (m_openWatcher.isCanceled() || m_openWatcher.future().resultCount() == 0) {
        setUserInteractionLock(false);
        emit openOperationFinished();
        return;
    }
    handleOpenResult(m_openWatcher.result());
}

void DatabaseOpenWidget::handleOpenResult(const OpenResult& result)
{
    m_db = result.db;

    if (result.ok) {
        // Warn user about minor version mismatch to halt loading if necessary
        if (m_db->hasMinorVersionMismatch()) {
            QScopedPointer<QMessageBox> msgBox(new QMessageBox(this));
            msgBox->setIcon(QMessageBox::Warning);
            msgBox->setWindowTitle(tr("Database Version Mismatch"));
            msgBox->setText(tr("The database you are trying to open was most likely\n"
                               "created by a newer version of Qafl.\n\n"
                               "You can try to open it anyway, but it may be incomplete\n"
                               "and saving any changes may incur data loss.\n\n"
                               "We recommend you update your Qafl installation."));
            auto btn = msgBox->addButton(tr("Open database anyway"), QMessageBox::ButtonRole::AcceptRole);
            msgBox->setDefaultButton(btn);
            msgBox->addButton(QMessageBox::Cancel);
            msgBox->layout()->setSizeConstraint(QLayout::SetMinimumSize);
            msgBox->exec();
            if (msgBox->clickedButton() != btn) {
                QString error;
                m_db.reset(new Database());
                m_db->open(m_filename, nullptr, &error);

                m_ui->messageWidget->showMessage(tr("Database unlock canceled."), MessageWidget::MessageType::Error);
                setUserInteractionLock(false);
                emit openOperationFinished();
                return;
            }
        }

        // Open the vault FIRST; never block or risk failing password unlock on Windows Hello.
        // Inspect existing public UUID read-only so unmodified vaults stay clean unless the user
        // actually enrolls Windows Hello via the post-unlock setup banner.
        m_shouldOfferQuickUnlockSetup = false;
        const QUuid existingUuid = existingPublicUuid(m_db.data());
        if (!existingUuid.isNull()) {
            m_lastPublicUuid = existingUuid;
        }
        if (!result.blockQuickUnlock && isQuickUnlockAvailable()) {
            bool alreadyHasKey = false;
            if (!existingUuid.isNull()) {
                try {
                    alreadyHasKey = getQuickUnlock()->hasKey(existingUuid);
                } catch (...) {
                    alreadyHasKey = false;
                }
            }
            m_shouldOfferQuickUnlockSetup = !alreadyHasKey;
            m_ui->messageWidget->hideMessage();
        }

        emit dialogFinished(true);
        clearForms();
        emit openOperationFinished();
    } else {
        if (Qafl::isActive() && Qafl::Onboarding::isFileTrouble(m_filename, result.error)) { // QAFL-HOOK: the file is away or damaged, whatever the key
            setUserInteractionLock(false);
            m_retryUnlockWithEmptyPassword = false;
            Qafl::Onboarding::showFileTrouble(this, result.error, result.key);
            emit openOperationFinished();
            return;
        }

        // Database::open() records a hash as soon as it has read the file, before trying the key.
        const bool fileWasRead = result.db && !result.db->fileBlockHash().isEmpty();
        if (result.fromQuickUnlock && !fileWasRead) {
            // The vault could not be read at all (drive unplugged, network share offline, file in use).
            // That says nothing about the key, so keep it: Windows Hello works again once the file is back.
            setUserInteractionLock(false);
            m_retryUnlockWithEmptyPassword = false;
            refreshQuickUnlockUi();
            m_ui->messageWidget->showMessage(result.error, MessageWidget::MessageType::Error);
            emit openOperationFinished();
            return;
        }

        if (result.fromQuickUnlock) {
            // The sealed key unlocked by Windows Hello no longer matches this vault (e.g., the
            // master password was changed on another device). Wipe the stale key and fall back cleanly.
            const QUuid staleUuid = effectiveQuickUnlockUuid();
            if (!staleUuid.isNull()) {
                try {
                    getQuickUnlock()->reset(staleUuid);
                } catch (...) {
                }
            }
            setUserInteractionLock(false);
            m_retryUnlockWithEmptyPassword = false;
            refreshQuickUnlockUi();
#if defined(Q_OS_MACOS)
            const QString fallbackMsg = tr("Touch ID couldn't unlock this vault. Enter your master password instead.");
#elif defined(Q_OS_WIN)
            const QString fallbackMsg =
                tr("Windows Hello couldn't unlock this vault. Enter your master password instead.");
#else
            const QString fallbackMsg =
                tr("Quick Unlock couldn't unlock this vault. Enter your master password instead.");
#endif
            m_ui->messageWidget->showMessage(fallbackMsg, MessageWidget::MessageType::Error);
            if (m_ui->editPassword->isVisible()) {
                m_ui->editPassword->setFocus();
            }
            emit openOperationFinished();
            return;
        }

        if (!isOnQuickUnlockScreen() && m_ui->editPassword->text().isEmpty() && !m_retryUnlockWithEmptyPassword) {
            QScopedPointer<QMessageBox> msgBox(new QMessageBox(this));
            msgBox->setIcon(QMessageBox::Critical);
            msgBox->setWindowTitle(tr("Unlock failed and no password given"));
            msgBox->setText(tr("Unlocking the database failed and you did not enter a password.\n"
                               "Do you want to retry with an \"empty\" password instead?\n\n"
                               "To prevent this error from appearing, you must go to "
                               "\"Database Settings / Security\" and reset your password."));
            auto btn = msgBox->addButton(tr("Retry with empty password"), QMessageBox::ButtonRole::AcceptRole);
            msgBox->setDefaultButton(btn);
            msgBox->addButton(QMessageBox::Cancel);
            msgBox->exec();

            if (msgBox->clickedButton() == btn) {
                m_retryUnlockWithEmptyPassword = true;
                setUserInteractionLock(false);
                openDatabase();
                return;
            }
        }

        setUserInteractionLock(false);

        m_retryUnlockWithEmptyPassword = false;
        if (Qafl::isActive()) {
            Qafl::Onboarding::showUnlockFailure(*m_ui, result.error); // QAFL-HOOK: calm wrong-password copy and visual feedback
        } else {
            m_ui->messageWidget->showMessage(result.error, MessageWidget::MessageType::Error);
        }

        if (!isOnQuickUnlockScreen()) {
            // Focus on the password field and select the input for easy retry
            m_ui->editPassword->selectAll();
            m_ui->editPassword->setFocus();
        }
        emit openOperationFinished();
    }
}

QSharedPointer<CompositeKey> DatabaseOpenWidget::buildDatabaseKey()
{
    auto databaseKey = QSharedPointer<CompositeKey>::create();

    if (!m_ui->editPassword->text().isEmpty() || m_retryUnlockWithEmptyPassword) {
        databaseKey->addKey(QSharedPointer<PasswordKey>::create(m_ui->editPassword->text()));
    }

    auto lastKeyFiles = config()->get(Config::LastKeyFiles).toHash();
    lastKeyFiles.remove(m_filename);

    auto key = QSharedPointer<FileKey>::create();
    QString keyFilename = m_ui->keyFileLineEdit->text();
    if (!keyFilename.isEmpty()) {
        QString errorMsg;
        if (!key->load(keyFilename, &errorMsg)) {
            m_ui->messageWidget->showMessage(tr("Failed to open key file: %1").arg(errorMsg), MessageWidget::Error);
            return {};
        }
        if (key->type() != FileKey::KeePass2XMLv2 && key->type() != FileKey::Hashed
            && !config()->get(Config::Messages_NoLegacyKeyFileWarning).toBool()) {
            QMessageBox legacyWarning;
            legacyWarning.setWindowTitle(tr("Old key file format"));
            legacyWarning.setText(tr("You are using an old key file format which Qafl may<br>"
                                     "stop supporting in the future.<br><br>"
                                     "Please consider generating a new key file by going to:<br>"
                                     "<strong>Database &gt; Database Security &gt; Change Key File.</strong><br>"));
            legacyWarning.setIcon(QMessageBox::Icon::Warning);
            legacyWarning.addButton(QMessageBox::Ok);
            legacyWarning.setDefaultButton(QMessageBox::Ok);
            legacyWarning.setCheckBox(new QCheckBox(tr("Don't show this warning again")));

            connect(legacyWarning.checkBox(), &QCheckBox::toggled, this, [](bool checked) {
                config()->set(Config::Messages_NoLegacyKeyFileWarning, checked);
            });

            legacyWarning.exec();
        }
        databaseKey->addKey(key);
        lastKeyFiles.insert(m_filename, keyFilename);
    }

    if (config()->get(Config::RememberLastKeyFiles).toBool()) {
        config()->set(Config::LastKeyFiles, lastKeyFiles);
    }

    auto lastChallengeResponse = config()->get(Config::LastChallengeResponse).toHash();
    lastChallengeResponse.remove(m_filename);

    int selectionIndex = m_ui->hardwareKeyCombo->currentIndex();
    if (m_ui->useHardwareKeyCheckBox->isChecked()) {
        auto slot = m_ui->hardwareKeyCombo->itemData(selectionIndex).value<YubiKeySlot>();
        auto crKey = QSharedPointer<ChallengeResponseKey>(new ChallengeResponseKey(slot));
        databaseKey->addChallengeResponseKey(crKey);

        // Qt doesn't read custom types in settings so stuff into a QString
        lastChallengeResponse.insert(m_filename, QStringLiteral("%1:%2").arg(slot.first).arg(slot.second));
    }

    if (config()->get(Config::RememberLastKeyFiles).toBool()) {
        config()->set(Config::LastChallengeResponse, lastChallengeResponse);
    }

    return databaseKey;
}

void DatabaseOpenWidget::reject()
{
    emit dialogFinished(false);
}

bool DatabaseOpenWidget::browseKeyFile()
{
    QString filters = QString("%1 (*);;%2 (*.keyx; *.key)").arg(tr("All files"), tr("Key files"));
    QString filename =
        fileDialog()->getOpenFileName(this, tr("Select key file"), FileDialog::getLastDir("keyfile"), filters);
    if (filename.isEmpty()) {
        return false;
    }
    if (config()->get(Config::RememberLastKeyFiles).toBool()) {
        FileDialog::saveLastDir("keyfile", filename, true);
    } else {
        FileDialog::saveLastDir("keyfile", {});
    }

    if (QFileInfo(filename).canonicalFilePath() == QFileInfo(m_filename).canonicalFilePath()) {
        MessageBox::warning(this,
                            tr("Cannot use database file as key file"),
                            tr("Your database file is NOT a key file!\nIf you don't have a key file or don't know what "
                               "that is, you don't have to select one."),
                            MessageBox::Button::Ok);
        return false;
    }
    if (filename.endsWith(".kdbx")
        && MessageBox::warning(this,
                               tr("KeePassXC database file selected"),
                               tr("The file you selected looks like a database file.\nA database file is NOT a key "
                                  "file!\n\nAre you sure you want to continue with this file?."),
                               MessageBox::Button::Yes | MessageBox::Button::Cancel,
                               MessageBox::Button::Cancel)
               != MessageBox::Yes) {
        return false;
    }

    m_ui->keyFileLineEdit->setText(filename);
    return true;
}

void DatabaseOpenWidget::pollHardwareKey(bool manualTrigger, int delay)
{
    if (m_pollingHardwareKey) {
        return;
    }

    m_ui->hardwareKeyCombo->setEnabled(false);
    m_ui->useHardwareKeyCheckBox->setEnabled(false);
    m_ui->hardwareKeyProgress->setVisible(true);
    m_ui->refreshHardwareKeys->setEnabled(false);
    m_ui->noHardwareKeysFoundLabel->setVisible(false);
    m_pollingHardwareKey = true;
    m_hasPolledHardwareKey = true;
    m_manualHardwareKeyRefresh = manualTrigger;

    QTimer::singleShot(delay, this, [] { YubiKey::instance()->findValidKeysAsync(); });
}

void DatabaseOpenWidget::hardwareKeyResponse(bool found)
{
    m_ui->useHardwareKeyCheckBox->setEnabled(true);
    m_ui->hardwareKeyProgress->setVisible(false);
    m_ui->refreshHardwareKeys->setEnabled(true);
    m_ui->hardwareKeyCombo->clear();
    m_pollingHardwareKey = false;

    if (!found) {
        toggleHardwareKeyComponent(false);
        return;
    }

    YubiKeySlot lastUsedSlot;
    if (config()->get(Config::RememberLastKeyFiles).toBool()) {
        auto lastChallengeResponse = config()->get(Config::LastChallengeResponse).toHash();
        if (lastChallengeResponse.contains(m_filename)) {
            // Qt doesn't read custom types in settings so extract from QString
            auto split = lastChallengeResponse.value(m_filename).toString().split(":");
            if (split.size() > 1) {
                lastUsedSlot = YubiKeySlot(split[0].toUInt(), split[1].toInt());
            }
            m_ui->useHardwareKeyCheckBox->setChecked(true);
        }
    }

    int selectedIndex = 0;
    const auto foundKeys = YubiKey::instance()->foundKeys();
    for (auto i = foundKeys.cbegin(); i != foundKeys.cend(); ++i) {
        // add detected YubiKey to combo box
        m_ui->hardwareKeyCombo->addItem(i.value(), QVariant::fromValue(i.key()));
        // Select this YubiKey + Slot if we used it in the past
        if (lastUsedSlot == i.key()) {
            selectedIndex = m_ui->hardwareKeyCombo->count() - 1;
        }
    }

    toggleHardwareKeyComponent(true);
    m_ui->hardwareKeyCombo->setEnabled(m_ui->useHardwareKeyCheckBox->isChecked());
    m_ui->hardwareKeyCombo->setCurrentIndex(selectedIndex);
}

void DatabaseOpenWidget::setUserInteractionLock(bool state)
{
    if (state) {
        QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
        m_ui->centralStack->setEnabled(false);
    } else {
        // Ensure no override cursors remain
        while (QApplication::overrideCursor()) {
            QApplication::restoreOverrideCursor();
        }
        m_ui->centralStack->setEnabled(true);
    }
    m_unlockingDatabase = state;
}

QUuid DatabaseOpenWidget::existingPublicUuid(const Database* db)
{
    if (!db) {
        return {};
    }
    if (db->formatVersion() < KeePass2::FILE_VERSION_4) {
        if (db->formatVersion() == 0 && db->filePath().isEmpty()) {
            return {};
        }
        QCryptographicHash hasher(QCryptographicHash::Sha256);
        hasher.addData(db->filePath().toUtf8());
        return QUuid::fromRfc4122(hasher.result().left(16));
    }
    const auto& customData = db->publicCustomData();
    if (!customData.contains(QStringLiteral("KPXC_PUBLIC_UUID"))) {
        return {};
    }
    return QUuid::fromRfc4122(customData.value(QStringLiteral("KPXC_PUBLIC_UUID")).toByteArray());
}

void DatabaseOpenWidget::setLastPublicUuid(const QUuid& uuid)
{
    m_lastPublicUuid = uuid;
}

QUuid DatabaseOpenWidget::effectiveQuickUnlockUuid() const
{
    if (m_publicHeadersLoaded && !m_db.isNull()) {
        const QUuid existingUuid = existingPublicUuid(m_db.data());
        if (!existingUuid.isNull()) {
            return existingUuid;
        }
    }
    return m_lastPublicUuid;
}

bool DatabaseOpenWidget::canPerformQuickUnlock() const
{
    try {
        const QUuid uuid = effectiveQuickUnlockUuid();
        return !uuid.isNull() && isQuickUnlockAvailable() && getQuickUnlock()->hasKey(uuid);
    } catch (...) {
        return false;
    }
}

bool DatabaseOpenWidget::isOnQuickUnlockScreen() const
{
    return m_ui->centralStack->currentIndex() == 1;
}

bool DatabaseOpenWidget::isQuickUnlockPromptActive() const
{
    return m_awaitingQuickUnlock;
}

bool DatabaseOpenWidget::shouldOfferQuickUnlockSetup() const
{
    return m_shouldOfferQuickUnlockSetup;
}

void DatabaseOpenWidget::suppressAutoPromptForCurrentLoad(bool rearmOnDeactivate)
{
    m_helloAutoPromptedForLoad = true;
    m_suppressAutoPromptUntilDeactivate = rearmOnDeactivate;
}

void DatabaseOpenWidget::refreshQuickUnlockUi()
{
    if (!Qafl::isActive()) {
        return;
    }
    const QUuid uuid = effectiveQuickUnlockUuid();
    const bool helloReady = canPerformQuickUnlock();
    QString hint;
#ifdef KPXC_FEATURE_NETWORK
    if (m_deferCloudDownload && !m_filename.isEmpty() && !QFileInfo::exists(m_filename)) {
        auto* mgr = Qafl::Cloud::CloudSyncManager::instance();
        if (mgr->isCloudRecoverableProfilePath(m_filename)) {
            const QString provider = mgr->providerDisplayNameForPath(m_filename);
            hint = tr("Cloud-only vault (%1) — downloads when you unlock")
                       .arg(provider.isEmpty() ? tr("cloud") : provider);
        }
    }
#endif
    if (hint.isEmpty() && !helloReady && !uuid.isNull() && isQuickUnlockAvailable()) {
        bool needsRefresh = false;
        try {
            needsRefresh = getQuickUnlock()->needsMasterPasswordRefresh(uuid);
        } catch (...) {
            needsRefresh = false;
        }
        if (needsRefresh) {
#if defined(Q_OS_MACOS)
            hint = tr("Enter your master password to refresh Touch ID");
#elif defined(Q_OS_WIN)
            hint = tr("Enter your master password to refresh Windows Hello");
#else
            hint = tr("Enter your master password to refresh Quick Unlock");
#endif
        }
    }
    Qafl::Onboarding::setUnlockQuickUnlockState(*m_ui, helloReady, hint);
}

void DatabaseOpenWidget::toggleQuickUnlockScreen()
{
    if (Qafl::isActive()) {
        // Unified Qafl unlock card: keep password input visible with inline Windows Hello button.
        m_ui->centralStack->setCurrentIndex(0);
        refreshQuickUnlockUi();
        if (!m_awaitingQuickUnlock && m_ui->editPassword->isVisible()) {
            m_ui->editPassword->setFocus();
        }
        return;
    }

    if (canPerformQuickUnlock()) {
        m_ui->centralStack->setCurrentIndex(1);
        // Work around qt issue where focus is stolen even if not visible
        if (m_ui->quickUnlockButton->isVisible()) {
            m_ui->quickUnlockButton->setFocus();
        }
    } else {
        m_ui->centralStack->setCurrentIndex(0);
        // Work around qt issue where focus is stolen even if not visible
        if (m_ui->editPassword->isVisible()) {
            m_ui->editPassword->setFocus();
        }
    }
}

void DatabaseOpenWidget::maybeAutoPromptQuickUnlock()
{
    if (!Qafl::isActive() || m_helloAutoPromptedForLoad || m_unlockingDatabase || m_awaitingQuickUnlock
        || m_downloadingCloudVault || !canPerformQuickUnlock()) {
        return;
    }
    QWidget* top = window();
    if (!isVisible() || !top || !top->isVisible() || !top->isActiveWindow() || top->isMinimized()) {
        return;
    }

    m_helloAutoPromptedForLoad = true;
    const quint64 generation = m_loadGeneration;
    QPointer<DatabaseOpenWidget> self(this);
    QTimer::singleShot(80, this, [self, generation] {
        if (!self || self->m_loadGeneration != generation || self->m_unlockingDatabase
            || self->m_awaitingQuickUnlock || self->m_downloadingCloudVault) {
            return;
        }
        QWidget* w = self->window();
        if (!self->isVisible() || !w || !w->isVisible() || !w->isActiveWindow() || w->isMinimized()
            || !self->canPerformQuickUnlock()) {
            self->m_helloAutoPromptedForLoad = false;
            return;
        }
        self->startAsyncQuickUnlock();
    });
}

void DatabaseOpenWidget::startAsyncQuickUnlock()
{
    if (m_unlockingDatabase || m_awaitingQuickUnlock || !canPerformQuickUnlock()) {
        return;
    }
    const QUuid uuid = effectiveQuickUnlockUuid();
    if (uuid.isNull()) {
        return;
    }

    m_helloAutoPromptedForLoad = true;
    m_suppressAutoPromptUntilDeactivate = false;
    m_awaitingQuickUnlock = true;
    setUserInteractionLock(true);
    m_ui->messageWidget->hide();

    const quint64 generation = m_loadGeneration;
    const quintptr parentWinId = window() ? static_cast<quintptr>(window()->winId()) : 0;
    const QString vaultName = (!m_db.isNull() && !m_db->publicName().isEmpty())
                                  ? m_db->publicName()
                                  : QFileInfo(m_filename).completeBaseName();
#if defined(Q_OS_MACOS)
    const QString prompt = vaultName.isEmpty() ? tr("Unlock Qafl with Touch ID")
                                               : tr("Unlock %1 with Touch ID").arg(vaultName);
#elif defined(Q_OS_WIN)
    const QString prompt = vaultName.isEmpty() ? tr("Unlock Qafl with Windows Hello")
                                               : tr("Unlock %1 with Windows Hello").arg(vaultName);
#else
    const QString prompt = vaultName.isEmpty() ? tr("Unlock Qafl with Quick Unlock")
                                               : tr("Unlock %1 with Quick Unlock").arg(vaultName);
#endif

    QPointer<DatabaseOpenWidget> self(this);
    auto onQuickUnlockDone = [self, generation, uuid](QuickUnlockInterface::Outcome outcome,
                                                      const QByteArray& keyData,
                                                      const QString& err) {
        if (!self) {
            return;
        }
        self->m_awaitingQuickUnlock = false;

        // Discard stale async callback if a different vault/load superseded this prompt.
        if (self->m_loadGeneration != generation || self->effectiveQuickUnlockUuid() != uuid) {
            return;
        }

        if (outcome == QuickUnlockInterface::Outcome::Success && !keyData.isEmpty()) {
            auto databaseKey = QSharedPointer<CompositeKey>::create();
            databaseKey->setRawKey(keyData);
            // blockQuickUnlock=true so Balanced's 24h master-password timestamp is NOT reset by Hello.
            self->startDatabaseUnlockWithKey(databaseKey, true, true);
            return;
        }

        self->setUserInteractionLock(false);

        if (outcome == QuickUnlockInterface::Outcome::UserCanceled) {
            // Clean cancel: zero error banner, keep Hello key intact, focus password field.
            self->m_ui->messageWidget->hide();
            if (!Qafl::isActive()) {
                self->m_ui->centralStack->setCurrentIndex(0);
            }
            self->refreshQuickUnlockUi();
            if (self->m_ui->editPassword->isVisible()) {
                self->m_ui->editPassword->setFocus();
            }
            emit self->openOperationFinished();
            return;
        }

        if (!Qafl::isActive()) {
            self->m_ui->centralStack->setCurrentIndex(0);
        }
        self->refreshQuickUnlockUi();
        if (outcome != QuickUnlockInterface::Outcome::Expired) {
            self->m_ui->messageWidget->showMessage(formatQuickUnlockFallbackMessage(err), MessageWidget::Error);
        }
        if (self->m_ui->editPassword->isVisible()) {
            self->m_ui->editPassword->setFocus();
        }
        emit self->openOperationFinished();
    };

    try {
        getQuickUnlock()->requestKeyAsync(uuid, parentWinId, prompt, onQuickUnlockDone);
    } catch (...) {
        onQuickUnlockDone(QuickUnlockInterface::Outcome::Error, {}, {});
    }
}

void DatabaseOpenWidget::triggerQuickUnlock()
{
    if (m_unlockingDatabase || m_awaitingQuickUnlock) {
        return;
    }
    if (Qafl::isActive()) {
        if (canPerformQuickUnlock()) {
            startAsyncQuickUnlock();
        }
        return;
    }
    if (isOnQuickUnlockScreen()) {
        startAsyncQuickUnlock();
    }
}

/**
 * Reset installed quick unlock secrets.
 *
 * It's safe to call this method even if quick unlock is unavailable.
 */
void DatabaseOpenWidget::resetQuickUnlock()
{
    const QUuid uuid = effectiveQuickUnlockUuid();
    if (!uuid.isNull()) {
        try {
            getQuickUnlock()->reset(uuid);
        } catch (...) {
        }
    }
    load(m_filename, m_deferCloudDownload, m_lastPublicUuid);
}
