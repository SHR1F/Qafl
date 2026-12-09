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

#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/qafl/entry/QaflTypeCards_p.h"

#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/TimeInfo.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/SquareSvgWidget.h"
#include "qrcode/QrCode.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QSvgRenderer>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <functional>

namespace Qafl::TypeCards
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::TypeCards)
        };
    }

    void VisualHost::populatePaymentCard(const Entry* entry)
    {
        m_cardTitle = entry->resolveMultiplePlaceholders(entry->title());
        m_cardHolder = resolvedAttribute(entry, "Cardholder name");
        m_cardNumber = resolvedAttribute(entry, "Card number");
        m_cardExpiry = resolvedAttribute(entry, "Expiry date");
        m_cardCvv = resolvedAttribute(entry, "Security code");
        m_cardPin = resolvedAttribute(entry, "PIN");
        m_cardNumberRevealed = false;
        m_cardCvvRevealed = false;
        m_cardPinRevealed = false;

        m_cardNumberRow->setValue(m_cardNumber);
        m_cardExpiryRow->setValue(m_cardExpiry);
        m_cardCvvRow->setValue(m_cardCvv);
        m_cardPinRow->setValue(m_cardPin);
        m_cardHolderRow->setValue(m_cardHolder);

        const std::array<std::pair<FieldRow*, bool>, 5> rows = {{
            {m_cardNumberRow, !m_cardNumber.isEmpty()},
            {m_cardExpiryRow, !m_cardExpiry.isEmpty()},
            {m_cardCvvRow, !m_cardCvv.isEmpty()},
            {m_cardPinRow, !m_cardPin.isEmpty()},
            {m_cardHolderRow, !m_cardHolder.isEmpty()},
        }};
        const std::array<HairlineDivider*, 4> dividers = {m_cardDiv1, m_cardDiv2, m_cardDiv3, m_cardDiv4};

        bool anyVisible = false;
        for (const auto& row : rows) {
            row.first->setVisible(row.second);
            if (row.second) {
                anyVisible = true;
            }
        }
        // Show dividers strictly between adjacent visible rows.
        for (auto* divider : dividers) {
            divider->hide();
        }
        int prevVisible = -1;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].second) {
                if (prevVisible >= 0) {
                    dividers[static_cast<size_t>(prevVisible)]->show();
                }
                prevVisible = static_cast<int>(i);
            }
        }
        m_cardFieldsSurface->setVisible(anyVisible);

        refreshPaymentCardDisplay();
    }

    void VisualHost::refreshPaymentCardDisplay()
    {
        const QString net = detectCardNetwork(m_cardNumber, m_cardNumberRevealed, m_cardTitle);
        const QString displayNum = m_cardNumber.isEmpty()
            ? QStringLiteral("%1 %1 %1 %1").arg(MaskedQuad)
            : formatCardNumber(m_cardNumber, m_cardNumberRevealed);
        const QString displayCvv = m_cardCvv.isEmpty()
            ? QStringLiteral("\u2014")
            : (m_cardCvvRevealed ? m_cardCvv : MaskedCvv);
        m_cardVisual->setCardData(net, displayNum, m_cardHolder, m_cardExpiry, displayCvv);
    }

    void VisualHost::populateWifi(const Entry* entry)
    {
        m_wifiSsid = resolvedAttribute(entry, "Network name");
        if (m_wifiSsid.isEmpty()) {
            m_wifiSsid = entry->resolveMultiplePlaceholders(entry->title());
        }
        m_wifiSecurity = resolvedAttribute(entry, "Security type");
        m_wifiPassword = entry->resolveMultiplePlaceholders(entry->password());
        m_wifiPassRevealed = false;
        m_wifiQrLoaded = false;

        m_wifiSsidValue->setText(m_wifiSsid.isEmpty() ? QStringLiteral("\u2014") : m_wifiSsid);
        m_wifiSsidValue->setLayoutDirection(hasRtl(m_wifiSsid) ? Qt::RightToLeft : Qt::LeftToRight);
        m_wifiSsidCopy->setVisible(!m_wifiSsid.isEmpty());

        const QString badgeText = !m_wifiSecurity.trimmed().isEmpty()
            ? m_wifiSecurity.trimmed()
            : (m_wifiPassword.isEmpty() ? Text::tr("Open") : QStringLiteral("WPA"));
        m_wifiSecurityBadge->setText(badgeText);
        m_wifiSecurityBadge->setTone(PillBadge::Tone::Accent);
        m_wifiSecurityBadge->setVisible(!badgeText.isEmpty());

        const bool hasPass = !m_wifiPassword.isEmpty();
        m_wifiDivPass->setVisible(hasPass);
        m_wifiPassWrap->setVisible(hasPass);
        m_wifiLargeType->setVisible(hasPass);
        m_wifiQrToggle->setEnabled(!m_wifiSsid.isEmpty());

        refreshWifiDisplay();
        refreshWifiQr(false);
    }

    void VisualHost::refreshWifiDisplay()
    {
        m_wifiPassToggle->setIcon(icons()->onOffIcon("password-show", m_wifiPassRevealed));
        if (m_wifiPassword.isEmpty()) {
            m_wifiPassValue->setTextFormat(Qt::PlainText);
            m_wifiPassValue->clear();
            return;
        }
        if (m_wifiPassRevealed) {
            m_wifiPassValue->setTextFormat(Qt::RichText);
            m_wifiPassValue->setText(formatSyntaxPasswordHtml(m_wifiPassword));
        } else {
            m_wifiPassValue->setTextFormat(Qt::PlainText);
            m_wifiPassValue->setText(MaskedSecret);
        }
    }

    void VisualHost::refreshWifiQr(bool show)
    {
        if (!show || m_wifiSsid.isEmpty()) {
            m_wifiQrLoaded = false;
            m_wifiQrWidget->load(QByteArray());
            m_wifiQrPlate->hide();
            m_wifiQrToggle->setText(Text::tr("Show QR code"));
            m_wifiQrToggle->setAccessibleName(Text::tr("Show QR code"));
            m_stack->updateGeometry();
            updateGeometry();
            return;
        }

        const QString payload = buildWifiQrPayload(m_wifiSsid, m_wifiPassword, m_wifiSecurity);
        const QByteArray svg = generateWifiQrSvg(payload, qMax(96, logicalDpiX()), 2);
        if (svg.isEmpty()) {
            m_wifiQrLoaded = false;
            m_wifiQrWidget->load(QByteArray());
            m_wifiQrPlate->hide();
            m_stack->updateGeometry();
            updateGeometry();
            return;
        }

        m_wifiQrWidget->load(svg);
        m_wifiQrLoaded = m_wifiQrWidget->renderer() && m_wifiQrWidget->renderer()->isValid();
        m_wifiQrPlate->setVisible(m_wifiQrLoaded);
        m_wifiQrToggle->setText(Text::tr("Hide QR code"));
        m_wifiQrToggle->setAccessibleName(Text::tr("Hide QR code"));
        m_stack->updateGeometry();
        updateGeometry();
    }

    void VisualHost::openWifiLargeType()
    {
        if (m_wifiPassword.isEmpty()) {
            return;
        }
        m_largeTypeDialog = Cockpit::showLargeType(
            this,
            m_wifiSsid.isEmpty() ? Text::tr("Wi-Fi passphrase") : m_wifiSsid,
            m_wifiPassword,
            m_dbWidget);
    }

    void VisualHost::populateApiKey(const Entry* entry)
    {
        m_apiTitle = entry->resolveMultiplePlaceholders(entry->title());
        m_apiKeyId = resolvedAttribute(entry, "Key ID");
        m_apiSecret = entry->resolveMultiplePlaceholders(entry->password());
        m_apiSecretRevealed = false;

        const bool hasKeyId = !m_apiKeyId.isEmpty();
        const bool hasExpiry = entry->timeInfo().expires() && entry->timeInfo().expiryTime().isValid();
        const bool hasHeader = hasKeyId || hasExpiry;
        const bool hasSecret = !m_apiSecret.isEmpty();

        m_apiHeaderRow->setVisible(hasHeader);
        m_apiKeyIdTitle->setVisible(hasKeyId);
        m_apiKeyIdValue->setVisible(hasKeyId);
        m_apiKeyIdValue->setText(m_apiKeyId);
        m_apiKeyIdCopy->setVisible(hasKeyId);

        if (hasExpiry) {
            const auto locale = Settings::uiLocale();
            const QDateTime expiryLocal = entry->timeInfo().expiryTime().toLocalTime();
            const QDateTime now = QDateTime::currentDateTime();
            const QString dateStr = locale.toString(expiryLocal.date(), QLocale::ShortFormat);
            if (expiryLocal <= now) {
                m_apiExpiryBadge->setTone(PillBadge::Tone::Danger);
                m_apiExpiryBadge->setText(Text::tr("Expired %1").arg(dateStr));
            } else if (now.daysTo(expiryLocal) <= 30) {
                m_apiExpiryBadge->setTone(PillBadge::Tone::Warning);
                m_apiExpiryBadge->setText(Text::tr("Expires %1").arg(dateStr));
            } else {
                m_apiExpiryBadge->setTone(PillBadge::Tone::Accent);
                m_apiExpiryBadge->setText(Text::tr("Expires %1").arg(dateStr));
            }
            m_apiExpiryBadge->show();
        } else {
            m_apiExpiryBadge->hide();
        }

        m_apiSecretRow->setValue(m_apiSecret);
        m_apiSecretRow->setVisible(hasSecret);

        // Preview MUST stay masked and never include raw m_apiSecret.
        m_apiEnvPreview->setText(hasSecret ? buildEnvSnippet(m_apiTitle, {}, true) : QString());
        m_apiEnvRow->setVisible(hasSecret);

        m_apiDiv1->setVisible(hasHeader && hasSecret);
        m_apiDiv2->setVisible(hasSecret);

        m_hasContent = hasHeader || hasSecret;
        refreshApiKeyDisplay();
    }

    void VisualHost::refreshApiKeyDisplay()
    {
        m_apiSecretRow->refreshDisplay();
    }

    void VisualHost::populateTemplate(const Entry* entry, const QString& typeId)
    {
        for (auto* row : std::as_const(m_templateRows)) {
            m_templateLayout->removeWidget(row);
            row->clearSecret();
            delete row;
        }
        m_templateRows.clear();
        for (auto* div : std::as_const(m_templateDividers)) {
            m_templateLayout->removeWidget(div);
            delete div;
        }
        m_templateDividers.clear();

        const auto specs = templateSpecsForType(typeId);
        const auto* attributes = entry->attributes();
        for (const auto& spec : specs) {
            const QString value = resolvedAttribute(entry, spec.key);
            if (value.isEmpty()) {
                continue;
            }
            if (!m_templateRows.isEmpty()) {
                auto* div = new HairlineDivider(m_templateSurface);
                m_templateLayout->addWidget(div);
                m_templateDividers.append(div);
            }
            const bool isProtected = spec.protect || (attributes && attributes->isProtected(QString::fromLatin1(spec.key)));
            auto* row = new FieldRow(QString::fromLatin1(spec.key),
                                     isProtected,
                                     spec.mono,
                                     false,
                                     QString(),
                                     m_templateSurface);
            row->setValue(value);
            m_templateLayout->addWidget(row);
            m_templateRows.append(row);
        }

        m_hasContent = !m_templateRows.isEmpty();
    }

    void VisualHost::applyThemeColors()
    {
        const auto colors = current();
        for (auto* row : {m_cardNumberRow, m_cardExpiryRow, m_cardCvvRow, m_cardPinRow, m_cardHolderRow, m_apiSecretRow}) {
            if (row) {
                row->applyColors();
            }
        }
        for (auto* row : std::as_const(m_templateRows)) {
            row->applyColors();
        }
        for (auto* label : {m_wifiSsidTitle, m_wifiPassTitle, m_apiKeyIdTitle, m_apiEnvTitle}) {
            if (label) {
                applyLabelColor(label, colors.textSecondary);
            }
        }
        for (auto* label : {m_wifiSsidValue, m_wifiPassValue, m_apiKeyIdValue, m_apiEnvPreview}) {
            if (label) {
                applyLabelColor(label, colors.textPrimary);
            }
        }
        if (m_wifiSecurityBadge) {
            m_wifiSecurityBadge->applyPalette();
        }
        if (m_apiExpiryBadge) {
            m_apiExpiryBadge->applyPalette();
        }
        const QColor iconTint(colors.textSecondary);
        if (m_wifiSsidCopy) {
            m_wifiSsidCopy->setIcon(icons()->icon("attributes-copy", true, iconTint));
        }
        if (m_wifiPassCopy) {
            m_wifiPassCopy->setIcon(icons()->icon("attributes-copy", true, iconTint));
        }
        if (m_wifiPassToggle) {
            m_wifiPassToggle->setIcon(icons()->onOffIcon("password-show", m_wifiPassRevealed));
        }
        if (m_wifiQrToggle) {
            m_wifiQrToggle->setIcon(icons()->icon("qrcode", true, QColor(colors.textPrimary)));
        }
        if (m_wifiLargeType) {
            m_wifiLargeType->setIcon(icons()->icon("monitor", true, QColor(colors.textPrimary)));
        }
        if (m_apiKeyIdCopy) {
            m_apiKeyIdCopy->setIcon(icons()->icon("attributes-copy", true, iconTint));
        }
        if (m_apiEnvCopy) {
            m_apiEnvCopy->setIcon(icons()->icon("attributes-copy", true, QColor(colors.textPrimary)));
        }
        if (m_wifiPassRevealed && !m_wifiPassword.isEmpty()) {
            refreshWifiDisplay();
        }
        update();
    }

    void VisualHost::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
            applyThemeColors();
        }
    }
} // namespace Qafl::TypeCards
