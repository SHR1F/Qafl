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

#ifndef QAFL_TYPE_CARDS_H
#define QAFL_TYPE_CARDS_H

#include <QByteArray>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

class DatabaseWidget;
class Entry;
class QDialog;
class QLabel;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;
class SquareSvgWidget;

namespace Qafl::TypeCards
{
    // Format a card number into 4-digit groups (revealed) or masked with trailing last 4 digits.
    QString formatCardNumber(const QString& raw, bool revealed);

    // Detect card network (VISA / MASTERCARD / AMEX / DISCOVER) from BIN prefix (only when revealed)
    // or from non-secret title hint.
    QString detectCardNetwork(const QString& rawNumber, bool revealed, const QString& titleHint = {});

    // Escape special Wi-Fi QR payload characters (\, ;, ,, :, ").
    QString escapeWifiField(const QString& value);

    // Build standard offline Wi-Fi QR payload: WIFI:T:<type>;S:<ssid>;P:<pass>;;
    QString buildWifiQrPayload(const QString& ssid, const QString& password, const QString& securityType);

    // Convert an entry title into an UPPER_SNAKE_CASE environment variable name.
    QString buildEnvVarName(const QString& title);

    // Build an .env assignment snippet (<VAR>="<secret>") or masked preview (<VAR>="••••••••").
    QString buildEnvSnippet(const QString& title, const QString& secret, bool masked = false);

    // Render a secret as syntax-colored HTML using Qafl's pw.letter / pw.digit / pw.symbol tokens.
    QString formatSyntaxPasswordHtml(const QString& secret);

    // Generate a local offline QR code SVG for a Wi-Fi payload using KeePassXC's built-in QrCode encoder.
    QByteArray generateWifiQrSvg(const QString& payload, int dpi = 96, int margin = 2);

    // Custom attribute keys already handled by VisualHost for this entry, so the generic custom
    // attributes table can hide duplicates while still surfacing any extra user-added fields.
    QStringList handledCustomAttributes(const Entry* entry);

    // True when VisualHost renders the entry's password itself (Wi-Fi passphrase, API key secret).
    bool handlesPassword(const Entry* entry);

    class VisualHost final : public QWidget
    {
        Q_OBJECT

    public:
        explicit VisualHost(QWidget* parent = nullptr);
        ~VisualHost() override;

        void setEntry(const Entry* entry, DatabaseWidget* dbWidget);
        void clearSecrets();

        QString currentTypeId() const;
        bool hasContent() const;
        bool isWifiQrVisible() const;
        bool hasLoadedWifiQr() const;

    protected:
        void changeEvent(QEvent* event) override;

    private:
        class SurfaceCard;
        class HairlineDivider;
        class PillBadge;
        class PaymentCardVisual;
        class QrPlate;
        class FieldRow;

        void buildPaymentCardPage();
        void buildWifiPage();
        void buildApiKeyPage();
        void buildTemplatePage();

        void populatePaymentCard(const Entry* entry);
        void populateWifi(const Entry* entry);
        void populateApiKey(const Entry* entry);
        void populateTemplate(const Entry* entry, const QString& typeId);

        void refreshPaymentCardDisplay();
        void refreshWifiDisplay();
        void refreshWifiQr(bool show);
        void openWifiLargeType();
        void refreshApiKeyDisplay();
        void applyThemeColors();

        QPointer<DatabaseWidget> m_dbWidget;
        QStackedWidget* m_stack = nullptr;
        QString m_typeId;
        bool m_hasContent = false;

        // Payment Card page
        QWidget* m_cardPage = nullptr;
        PaymentCardVisual* m_cardVisual = nullptr;
        SurfaceCard* m_cardFieldsSurface = nullptr;
        FieldRow* m_cardNumberRow = nullptr;
        HairlineDivider* m_cardDiv1 = nullptr;
        FieldRow* m_cardExpiryRow = nullptr;
        HairlineDivider* m_cardDiv2 = nullptr;
        FieldRow* m_cardCvvRow = nullptr;
        HairlineDivider* m_cardDiv3 = nullptr;
        FieldRow* m_cardPinRow = nullptr;
        HairlineDivider* m_cardDiv4 = nullptr;
        FieldRow* m_cardHolderRow = nullptr;
        QString m_cardTitle;
        QString m_cardNumber;
        QString m_cardExpiry;
        QString m_cardCvv;
        QString m_cardPin;
        QString m_cardHolder;
        bool m_cardNumberRevealed = false;
        bool m_cardCvvRevealed = false;
        bool m_cardPinRevealed = false;

        // Wi-Fi page
        QWidget* m_wifiPage = nullptr;
        SurfaceCard* m_wifiSurface = nullptr;
        QLabel* m_wifiSsidTitle = nullptr;
        QLabel* m_wifiSsidValue = nullptr;
        PillBadge* m_wifiSecurityBadge = nullptr;
        QToolButton* m_wifiSsidCopy = nullptr;
        HairlineDivider* m_wifiDivPass = nullptr;
        QWidget* m_wifiPassWrap = nullptr;
        QLabel* m_wifiPassTitle = nullptr;
        QLabel* m_wifiPassValue = nullptr;
        QToolButton* m_wifiPassToggle = nullptr;
        QToolButton* m_wifiPassCopy = nullptr;
        HairlineDivider* m_wifiDivActions = nullptr;
        QToolButton* m_wifiQrToggle = nullptr;
        QToolButton* m_wifiLargeType = nullptr;
        QrPlate* m_wifiQrPlate = nullptr;
        SquareSvgWidget* m_wifiQrWidget = nullptr;
        QLabel* m_wifiQrCaption = nullptr;
        QPointer<QDialog> m_largeTypeDialog;
        QString m_wifiSsid;
        QString m_wifiSecurity;
        QString m_wifiPassword;
        bool m_wifiPassRevealed = false;
        bool m_wifiQrLoaded = false;

        // API Key page
        QWidget* m_apiPage = nullptr;
        SurfaceCard* m_apiSurface = nullptr;
        QWidget* m_apiHeaderRow = nullptr;
        QLabel* m_apiKeyIdTitle = nullptr;
        QLabel* m_apiKeyIdValue = nullptr;
        PillBadge* m_apiExpiryBadge = nullptr;
        QToolButton* m_apiKeyIdCopy = nullptr;
        HairlineDivider* m_apiDiv1 = nullptr;
        FieldRow* m_apiSecretRow = nullptr;
        HairlineDivider* m_apiDiv2 = nullptr;
        QWidget* m_apiEnvRow = nullptr;
        QLabel* m_apiEnvTitle = nullptr;
        QLabel* m_apiEnvPreview = nullptr;
        QToolButton* m_apiEnvCopy = nullptr;
        QString m_apiTitle;
        QString m_apiKeyId;
        QString m_apiSecret;
        bool m_apiSecretRevealed = false;

        // Non-login generic template page (identity, bank-account, passport, server, software-licence)
        QWidget* m_templatePage = nullptr;
        SurfaceCard* m_templateSurface = nullptr;
        QVBoxLayout* m_templateLayout = nullptr;
        QList<FieldRow*> m_templateRows;
        QList<HairlineDivider*> m_templateDividers;
    };
} // namespace Qafl::TypeCards

#endif // QAFL_TYPE_CARDS_H
