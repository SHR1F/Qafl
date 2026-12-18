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

#ifndef KEEPASSX_DATABASEOPENWIDGET_H
#define KEEPASSX_DATABASEOPENWIDGET_H

#include <QFutureWatcher>
#include <QPointer>
#include <QScopedPointer>
#include <QSharedPointer>
#include <QTimer>
#include <QUuid>

#include "gui/DialogyWidget.h"
#include "gui/MessageWidget.h"
#include "osutils/DeviceListener.h"

class CompositeKey;
class Database;
class QAction;
class QFile;

namespace Ui
{
    class DatabaseOpenWidget;
}

class DatabaseOpenWidget : public DialogyWidget
{
    Q_OBJECT

public:
    explicit DatabaseOpenWidget(QWidget* parent = nullptr);
    ~DatabaseOpenWidget() override;
    void load(const QString& filename,
              bool deferCloudDownload = false,
              const QUuid& knownPublicUuid = QUuid(),
              bool suppressAutoPrompt = false);
    QString filename();
    void clearForms();
    void enterKey(const QString& pw, const QString& keyFile);
    QSharedPointer<Database> database();
    bool unlockingDatabase();
    void showMessage(const QString& text, MessageWidget::MessageType type, int autoHideTimeout);

    // Quick Unlock helper functions
    static QUuid existingPublicUuid(const Database* db);
    void setLastPublicUuid(const QUuid& uuid);
    QUuid effectiveQuickUnlockUuid() const;
    bool canPerformQuickUnlock() const;
    bool isOnQuickUnlockScreen() const;
    bool isQuickUnlockPromptActive() const;
    bool shouldOfferQuickUnlockSetup() const;
    void suppressAutoPromptForCurrentLoad(bool rearmOnDeactivate = false);
    void maybeAutoPromptQuickUnlock();
    void toggleQuickUnlockScreen();
    void triggerQuickUnlock();
    void resetQuickUnlock();

signals:
    void dialogFinished(bool accepted);
    void openOperationFinished();

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    QSharedPointer<CompositeKey> buildDatabaseKey();
    void setUserInteractionLock(bool state);

    const QScopedPointer<Ui::DatabaseOpenWidget> m_ui;
    QSharedPointer<Database> m_db;
    QString m_filename;
    bool m_retryUnlockWithEmptyPassword = false;

protected slots:
    virtual void openDatabase();
    void reject();

private slots:
    bool browseKeyFile();
    void toggleHardwareKeyComponent(bool state);
    void closeDatabase();
    void pollHardwareKey(bool manualTrigger = false, int delay = 0);
    void hardwareKeyResponse(bool found);
    void onDatabaseOpenFinished();

private:
    struct OpenResult
    {
        QSharedPointer<Database> db;
        QSharedPointer<const CompositeKey> key;
        QString error;
        bool ok = false;
        bool blockQuickUnlock = false;
        bool fromQuickUnlock = false;
    };

    void handleOpenResult(const OpenResult& result);
    void refreshPublicHeaders();
    void refreshQuickUnlockUi();
    void startAsyncQuickUnlock();
    void startDatabaseUnlockWithKey(const QSharedPointer<CompositeKey>& databaseKey,
                                    bool blockQuickUnlock,
                                    bool fromQuickUnlock = false);
    void ensureCloudOnlyVaultReady(bool unlockAfterDownload);

    QPointer<DeviceListener> m_deviceListener;
    QUuid m_lastPublicUuid;
    quint64 m_loadGeneration = 0;
    QSharedPointer<CompositeKey> m_pendingUnlockKey;
    bool m_publicHeadersLoaded = false;
    bool m_pendingUnlockBlockQuickUnlock = false;
    bool m_pendingUnlockFromQuickUnlock = false;
    bool m_shouldOfferQuickUnlockSetup = false;
    bool m_deferCloudDownload = false;
    bool m_helloAutoPromptedForLoad = false;
    bool m_suppressAutoPromptUntilDeactivate = false;
    bool m_awaitingQuickUnlock = false;
    bool m_pollingHardwareKey = false;
    bool m_hasPolledHardwareKey = false;
    bool m_manualHardwareKeyRefresh = false;
    bool m_blockQuickUnlock = false;
    bool m_unlockingDatabase = false;
    bool m_downloadingCloudVault = false;
    bool m_triedToQuit = false;
    QPointer<QAction> m_cloudRetryAction;
    QTimer m_hideTimer;
    QTimer m_hideNoHardwareKeysFoundTimer;
    QFutureWatcher<OpenResult> m_openWatcher;

    Q_DISABLE_COPY(DatabaseOpenWidget)
};

#endif // KEEPASSX_DATABASEOPENWIDGET_H
