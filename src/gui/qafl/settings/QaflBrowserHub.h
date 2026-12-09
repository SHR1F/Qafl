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

#ifndef QAFL_BROWSERHUB_H
#define QAFL_BROWSERHUB_H

#include "browser/BrowserShared.h"

#include <QHash>
#include <QList>
#include <QPointer>
#include <QWidget>

class DatabaseWidget;
class Entry;
class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace Qafl::QrScanner
{
    class ScreenSnipOverlay;
}

namespace Qafl::BrowserHub
{
    /**
     * Dedicated "Browser & passkeys" sidebar destination.
     *
     * Wires together:
     * - Real BrowserService / BrowserSettings status & master/per-browser toggles
     * - Offline QR 2FA enrollment (Screen Snip, Clipboard Image, Image File, Manual key)
     * - Live Passkeys list for the active vault with click-to-open-entry & Import passkey
     * - Privacy & security boundary guarantees
     */
    class Widget final : public QWidget
    {
        Q_OBJECT

    public:
        explicit Widget(DatabaseWidget* database, QWidget* parent = nullptr);
        ~Widget() override;

        void setDatabaseWidget(DatabaseWidget* database);
        void refresh();

        int passkeyCount() const;
        int pairedVaultKeyCount() const;
        QString statusPillText() const;

    signals:
        void entryOpenRequested(Entry* entry);
        void browserSettingsRequested();

    protected:
        void showEvent(QShowEvent* event) override;

    private:
        void buildUi();
        void applyTheme();
        void refreshBrowserStatus();
        void refreshPasskeys();
        void showScanFeedback(const QString& text, bool isError);
        void startScreenQrScan();
        void scanClipboardQr();
        void scanImageFileQr();
        void enrollManualInput();
        void handleDecodedQrPayload(const QString& payload);
        void importPasskey();
        void connectDatabaseSignals();

        QPointer<DatabaseWidget> m_database;
        QScrollArea* m_scroll = nullptr;
        QWidget* m_column = nullptr;

        // Section 1: Browser connection
        QFrame* m_connectionCard = nullptr;
        QCheckBox* m_masterToggle = nullptr;
        QLabel* m_statusPill = nullptr;
        QLabel* m_connectionDetail = nullptr;
        QLabel* m_pairedKeysLabel = nullptr;
        QPushButton* m_browserSettingsBtn = nullptr;
        QHash<BrowserShared::SupportedBrowsers, QCheckBox*> m_browserChecks;

        // Section 2: 2FA QR setup & capabilities
        QFrame* m_qrCard = nullptr;
        QPushButton* m_scanScreenBtn = nullptr;
        QPushButton* m_scanClipboardBtn = nullptr;
        QPushButton* m_scanFileBtn = nullptr;
        QLineEdit* m_manualInput = nullptr;
        QPushButton* m_manualEnrollBtn = nullptr;
        QFrame* m_feedbackBanner = nullptr;
        QLabel* m_feedbackLabel = nullptr;
        QPointer<QrScanner::ScreenSnipOverlay> m_snipOverlay;

        // Section 3: Passkeys in this vault
        QFrame* m_passkeysCard = nullptr;
        QLabel* m_passkeyCountPill = nullptr;
        QPushButton* m_importPasskeyBtn = nullptr;
        QWidget* m_passkeysListHost = nullptr;
        QVBoxLayout* m_passkeysListLayout = nullptr;
        QLabel* m_passkeysEmptyLabel = nullptr;
        QList<QPointer<Entry>> m_passkeyEntries;

        // Section 4: Privacy boundaries
        QFrame* m_privacyCard = nullptr;

        QList<QFrame*> m_cards;
        QList<QLabel*> m_secondaryLabels;
        int m_pairedKeyCount = 0;
    };
} // namespace Qafl::BrowserHub

#endif // QAFL_BROWSERHUB_H
