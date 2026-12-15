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
#include "gui/styles/qafl/QaflMetrics.h"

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

    // -------------------------------------------------------------------------
    // VisualHost
    // -------------------------------------------------------------------------

    VisualHost::VisualHost(QWidget* parent)
        : QWidget(parent)
        , m_stack(new AdaptiveStack(this))
    {
        setObjectName(QStringLiteral("qaflTypeCardsHost"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, Metrics::s(10));
        root->setSpacing(0);
        root->addWidget(m_stack);

        buildPaymentCardPage();
        buildWifiPage();
        buildApiKeyPage();
        buildTemplatePage();

        applyThemeColors();
        installThemeRefresh(this, [this] { applyThemeColors(); });
        hide();
    }

    VisualHost::~VisualHost()
    {
        clearSecrets();
    }

    void VisualHost::buildPaymentCardPage()
    {
        m_cardPage = new QWidget(m_stack);
        m_cardPage->setObjectName(QStringLiteral("qaflPaymentCardPage"));
        auto* layout = new QVBoxLayout(m_cardPage);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(Metrics::s(Metrics::Space3));

        m_cardVisual = new PaymentCardVisual(m_cardPage);
        layout->addWidget(m_cardVisual);

        m_cardFieldsSurface = new SurfaceCard(m_cardPage);
        auto* fieldsLayout = new QVBoxLayout(m_cardFieldsSurface);
        fieldsLayout->setContentsMargins(0, 0, 0, 0);
        fieldsLayout->setSpacing(0);

        m_cardNumberRow = new FieldRow(
            Text::tr("Card number"), true, true, false, QStringLiteral("qaflCardNumber"), m_cardFieldsSurface);
        m_cardNumberRow->setDisplayFormatter([](const QString& raw, bool revealed) {
            return formatCardNumber(raw, revealed);
        });
        m_cardNumberRow->setCopyTransform(&stripCardSpacesIfNumeric);
        m_cardNumberRow->setOnRevealChanged([this](bool revealed) {
            m_cardNumberRevealed = revealed;
            refreshPaymentCardDisplay();
        });
        fieldsLayout->addWidget(m_cardNumberRow);

        m_cardDiv1 = new HairlineDivider(m_cardFieldsSurface);
        fieldsLayout->addWidget(m_cardDiv1);

        m_cardExpiryRow = new FieldRow(
            Text::tr("Expiry date"), false, true, false, QStringLiteral("qaflCardExpiry"), m_cardFieldsSurface);
        fieldsLayout->addWidget(m_cardExpiryRow);

        m_cardDiv2 = new HairlineDivider(m_cardFieldsSurface);
        fieldsLayout->addWidget(m_cardDiv2);

        m_cardCvvRow = new FieldRow(
            Text::tr("Security code (CVV)"), true, true, false, QStringLiteral("qaflCardCvv"), m_cardFieldsSurface);
        m_cardCvvRow->setMaskText(MaskedCvv);
        m_cardCvvRow->setOnRevealChanged([this](bool revealed) {
            m_cardCvvRevealed = revealed;
            refreshPaymentCardDisplay();
        });
        fieldsLayout->addWidget(m_cardCvvRow);

        m_cardDiv3 = new HairlineDivider(m_cardFieldsSurface);
        fieldsLayout->addWidget(m_cardDiv3);

        m_cardPinRow = new FieldRow(
            Text::tr("PIN"), true, true, false, QStringLiteral("qaflCardPin"), m_cardFieldsSurface);
        m_cardPinRow->setMaskText(MaskedPin);
        m_cardPinRow->setOnRevealChanged([this](bool revealed) { m_cardPinRevealed = revealed; });
        fieldsLayout->addWidget(m_cardPinRow);

        m_cardDiv4 = new HairlineDivider(m_cardFieldsSurface);
        fieldsLayout->addWidget(m_cardDiv4);

        m_cardHolderRow = new FieldRow(
            Text::tr("Cardholder name"), false, false, false, QStringLiteral("qaflCardHolder"), m_cardFieldsSurface);
        fieldsLayout->addWidget(m_cardHolderRow);

        layout->addWidget(m_cardFieldsSurface);
        m_stack->addWidget(m_cardPage);
    }

    void VisualHost::buildWifiPage()
    {
        m_wifiPage = new QWidget(m_stack);
        m_wifiPage->setObjectName(QStringLiteral("qaflWifiCardPage"));
        auto* pageLayout = new QVBoxLayout(m_wifiPage);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(Metrics::s(10));

        m_wifiSurface = new SurfaceCard(m_wifiPage);
        auto* surfaceLayout = new QVBoxLayout(m_wifiSurface);
        surfaceLayout->setContentsMargins(0, 0, 0, 0);
        surfaceLayout->setSpacing(0);

        // SSID + security badge header row
        auto* headerWrap = new QWidget(m_wifiSurface);
        auto* headerLayout = new QHBoxLayout(headerWrap);
        headerLayout->setContentsMargins(Metrics::margins(16, 10));
        headerLayout->setSpacing(Metrics::s(10));

        auto* ssidCol = new QVBoxLayout;
        ssidCol->setContentsMargins(0, 0, 0, 0);
        ssidCol->setSpacing(Metrics::s(2));

        m_wifiSsidTitle = new QLabel(Text::tr("Network name (SSID)"), headerWrap);
        m_wifiSsidTitle->setTextFormat(Qt::PlainText);
        Type::apply(m_wifiSsidTitle, Type::fieldLabel);
        ssidCol->addWidget(m_wifiSsidTitle);

        m_wifiSsidValue = new QLabel(headerWrap);
        m_wifiSsidValue->setObjectName(QStringLiteral("qaflWifiSsidValue"));
        m_wifiSsidValue->setTextFormat(Qt::PlainText);
        m_wifiSsidValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_wifiSsidValue->setWordWrap(true);
        Type::apply(m_wifiSsidValue, Type::subtitle);
        ssidCol->addWidget(m_wifiSsidValue);

        m_wifiSecurityBadge = new PillBadge(headerWrap);
        m_wifiSecurityBadge->setObjectName(QStringLiteral("qaflWifiSecurityBadge"));

        m_wifiSsidCopy = new QToolButton(headerWrap);
        m_wifiSsidCopy->setObjectName(QStringLiteral("qaflWifiSsidCopy"));
        polishIconButton(m_wifiSsidCopy);
        m_wifiSsidCopy->setToolTip(Text::tr("Copy network name"));
        m_wifiSsidCopy->setAccessibleName(Text::tr("Copy network name"));
        connect(m_wifiSsidCopy, &QToolButton::clicked, this, [this] {
            copyWithFeedback(m_wifiSsidCopy, m_wifiSsid);
        });

        headerLayout->addLayout(ssidCol, 1);
        headerLayout->addWidget(m_wifiSecurityBadge, 0, Qt::AlignVCenter);
        headerLayout->addWidget(m_wifiSsidCopy, 0, Qt::AlignVCenter);
        surfaceLayout->addWidget(headerWrap);

        m_wifiDivPass = new HairlineDivider(m_wifiSurface);
        surfaceLayout->addWidget(m_wifiDivPass);

        // Passphrase row
        m_wifiPassWrap = new QWidget(m_wifiSurface);
        m_wifiPassWrap->setObjectName(QStringLiteral("qaflWifiPasswordRow"));
        auto* passLayout = new QHBoxLayout(m_wifiPassWrap);
        passLayout->setContentsMargins(Metrics::margins(16, 8));
        passLayout->setSpacing(Metrics::s(10));

        auto* passCol = new QVBoxLayout;
        passCol->setContentsMargins(0, 0, 0, 0);
        passCol->setSpacing(Metrics::s(2));

        m_wifiPassTitle = new QLabel(Text::tr("Passphrase"), m_wifiPassWrap);
        m_wifiPassTitle->setTextFormat(Qt::PlainText);
        Type::apply(m_wifiPassTitle, Type::fieldLabel);
        passCol->addWidget(m_wifiPassTitle);

        m_wifiPassValue = new QLabel(m_wifiPassWrap);
        m_wifiPassValue->setObjectName(QStringLiteral("qaflWifiPasswordValue"));
        m_wifiPassValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_wifiPassValue->setWordWrap(true);
        m_wifiPassValue->setLayoutDirection(Qt::LeftToRight);
        Type::apply(m_wifiPassValue, Type::fieldValueMono);
        passCol->addWidget(m_wifiPassValue);

        m_wifiPassToggle = new QToolButton(m_wifiPassWrap);
        m_wifiPassToggle->setObjectName(QStringLiteral("qaflWifiRevealButton"));
        polishIconButton(m_wifiPassToggle);
        m_wifiPassToggle->setCheckable(true);
        m_wifiPassToggle->setChecked(false);
        m_wifiPassToggle->setToolTip(Text::tr("Show passphrase"));
        m_wifiPassToggle->setAccessibleName(Text::tr("Show passphrase"));
        connect(m_wifiPassToggle, &QToolButton::toggled, this, [this](bool checked) {
            m_wifiPassRevealed = checked;
            const auto tip = checked ? Text::tr("Hide passphrase") : Text::tr("Show passphrase");
            m_wifiPassToggle->setToolTip(tip);
            m_wifiPassToggle->setAccessibleName(tip);
            refreshWifiDisplay();
        });

        m_wifiPassCopy = new QToolButton(m_wifiPassWrap);
        m_wifiPassCopy->setObjectName(QStringLiteral("qaflWifiCopyButton"));
        polishIconButton(m_wifiPassCopy);
        m_wifiPassCopy->setToolTip(Text::tr("Copy passphrase"));
        m_wifiPassCopy->setAccessibleName(Text::tr("Copy passphrase"));
        connect(m_wifiPassCopy, &QToolButton::clicked, this, [this] {
            copyWithFeedback(m_wifiPassCopy, m_wifiPassword);
        });

        passLayout->addLayout(passCol, 1);
        passLayout->addWidget(m_wifiPassToggle, 0, Qt::AlignVCenter);
        passLayout->addWidget(m_wifiPassCopy, 0, Qt::AlignVCenter);
        surfaceLayout->addWidget(m_wifiPassWrap);

        m_wifiDivActions = new HairlineDivider(m_wifiSurface);
        surfaceLayout->addWidget(m_wifiDivActions);

        // Action strip (Show QR code + Large type)
        auto* actionsWrap = new QWidget(m_wifiSurface);
        auto* actionsLayout = new QHBoxLayout(actionsWrap);
        actionsLayout->setContentsMargins(Metrics::margins(16, 10));
        actionsLayout->setSpacing(Metrics::s(Metrics::Space2));

        m_wifiQrToggle = new QToolButton(actionsWrap);
        m_wifiQrToggle->setObjectName(QStringLiteral("qaflWifiQrToggleButton"));
        polishActionChip(m_wifiQrToggle);
        m_wifiQrToggle->setCheckable(true);
        m_wifiQrToggle->setChecked(false);
        m_wifiQrToggle->setText(Text::tr("Show QR code"));
        m_wifiQrToggle->setAccessibleName(Text::tr("Show QR code"));
        connect(m_wifiQrToggle, &QToolButton::toggled, this, [this](bool checked) {
            refreshWifiQr(checked);
        });
        actionsLayout->addWidget(m_wifiQrToggle);

        m_wifiLargeType = new QToolButton(actionsWrap);
        m_wifiLargeType->setObjectName(QStringLiteral("qaflWifiLargeTypeButton"));
        polishActionChip(m_wifiLargeType);
        m_wifiLargeType->setText(Text::tr("Show in large type"));
        m_wifiLargeType->setAccessibleName(Text::tr("Show in large type"));
        connect(m_wifiLargeType, &QToolButton::clicked, this, &VisualHost::openWifiLargeType);
        actionsLayout->addWidget(m_wifiLargeType);
        actionsLayout->addStretch(1);

        surfaceLayout->addWidget(actionsWrap);
        pageLayout->addWidget(m_wifiSurface);

        // Offline QR plate (hidden until user clicks "Show QR code")
        m_wifiQrPlate = new QrPlate(m_wifiPage);
        auto* plateLayout = new QVBoxLayout(m_wifiQrPlate);
        plateLayout->setContentsMargins(Metrics::s(14), Metrics::s(14), Metrics::s(14), Metrics::s(10));
        plateLayout->setSpacing(Metrics::s(Metrics::Space2));

        // Dedicated fixed square container so SquareSvgWidget::resizeEvent stays within bounds
        auto* qrCanvas = new QWidget(m_wifiQrPlate);
        qrCanvas->setFixedSize(Metrics::s(168), Metrics::s(168));
        m_wifiQrWidget = new SquareSvgWidget(qrCanvas);
        m_wifiQrWidget->setObjectName(QStringLiteral("qaflWifiQrWidget"));
        m_wifiQrWidget->setGeometry(0, 0, Metrics::s(168), Metrics::s(168));
        plateLayout->addWidget(qrCanvas, 0, Qt::AlignHCenter);

        m_wifiQrCaption = new QLabel(Text::tr("Scan to join \u00b7 offline"), m_wifiQrPlate);
        m_wifiQrCaption->setObjectName(QStringLiteral("qaflWifiQrCaption"));
        m_wifiQrCaption->setTextFormat(Qt::PlainText);
        m_wifiQrCaption->setAlignment(Qt::AlignCenter);
        Type::apply(m_wifiQrCaption, Type::captionStrong);
        applyLabelColor(m_wifiQrCaption,
                        isHighContrast() ? HighContrastLightTokens.textPrimary : WarmLightTokens.textPrimary);
        plateLayout->addWidget(m_wifiQrCaption);

        m_wifiQrPlate->hide();
        pageLayout->addWidget(m_wifiQrPlate, 0, Qt::AlignLeading);

        m_stack->addWidget(m_wifiPage);
    }

    void VisualHost::buildApiKeyPage()
    {
        m_apiPage = new QWidget(m_stack);
        m_apiPage->setObjectName(QStringLiteral("qaflApiKeyCardPage"));
        auto* pageLayout = new QVBoxLayout(m_apiPage);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(0);

        m_apiSurface = new SurfaceCard(m_apiPage);
        auto* surfaceLayout = new QVBoxLayout(m_apiSurface);
        surfaceLayout->setContentsMargins(0, 0, 0, 0);
        surfaceLayout->setSpacing(0);

        // Header row: Key ID + optional Expiry badge + Copy Key ID
        m_apiHeaderRow = new QWidget(m_apiSurface);
        m_apiHeaderRow->setObjectName(QStringLiteral("qaflApiKeyIdRow"));
        m_apiHeaderRow->setMinimumHeight(Metrics::s(44));
        auto* headerLayout = new QHBoxLayout(m_apiHeaderRow);
        headerLayout->setContentsMargins(Metrics::margins(16, 8));
        headerLayout->setSpacing(Metrics::s(10));

        auto* keyCol = new QVBoxLayout;
        keyCol->setContentsMargins(0, 0, 0, 0);
        keyCol->setSpacing(Metrics::s(2));

        m_apiKeyIdTitle = new QLabel(Text::tr("Key ID"), m_apiHeaderRow);
        m_apiKeyIdTitle->setTextFormat(Qt::PlainText);
        Type::apply(m_apiKeyIdTitle, Type::fieldLabel);
        keyCol->addWidget(m_apiKeyIdTitle);

        m_apiKeyIdValue = new QLabel(m_apiHeaderRow);
        m_apiKeyIdValue->setObjectName(QStringLiteral("qaflApiKeyIdValue"));
        m_apiKeyIdValue->setTextFormat(Qt::PlainText);
        m_apiKeyIdValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_apiKeyIdValue->setLayoutDirection(Qt::LeftToRight);
        Type::apply(m_apiKeyIdValue, Type::fieldValueMono);
        keyCol->addWidget(m_apiKeyIdValue);

        m_apiExpiryBadge = new PillBadge(m_apiHeaderRow);
        m_apiExpiryBadge->setObjectName(QStringLiteral("qaflApiExpiryBadge"));

        m_apiKeyIdCopy = new QToolButton(m_apiHeaderRow);
        m_apiKeyIdCopy->setObjectName(QStringLiteral("qaflApiKeyIdCopy"));
        polishIconButton(m_apiKeyIdCopy);
        m_apiKeyIdCopy->setToolTip(Text::tr("Copy Key ID"));
        m_apiKeyIdCopy->setAccessibleName(Text::tr("Copy Key ID"));
        connect(m_apiKeyIdCopy, &QToolButton::clicked, this, [this] {
            copyWithFeedback(m_apiKeyIdCopy, m_apiKeyId);
        });

        headerLayout->addLayout(keyCol, 1);
        headerLayout->addWidget(m_apiExpiryBadge, 0, Qt::AlignVCenter);
        headerLayout->addWidget(m_apiKeyIdCopy, 0, Qt::AlignVCenter);
        surfaceLayout->addWidget(m_apiHeaderRow);

        m_apiDiv1 = new HairlineDivider(m_apiSurface);
        surfaceLayout->addWidget(m_apiDiv1);

        // Secret row
        m_apiSecretRow = new FieldRow(
            Text::tr("API secret"), true, true, true, QStringLiteral("qaflApiSecret"), m_apiSurface);
        m_apiSecretRow->setOnRevealChanged([this](bool revealed) { m_apiSecretRevealed = revealed; });
        surfaceLayout->addWidget(m_apiSecretRow);

        m_apiDiv2 = new HairlineDivider(m_apiSurface);
        surfaceLayout->addWidget(m_apiDiv2);

        // .env snippet row (preview ALWAYS masked; Copy copies real snippet via Clipboard)
        m_apiEnvRow = new QWidget(m_apiSurface);
        m_apiEnvRow->setObjectName(QStringLiteral("qaflApiEnvRow"));
        m_apiEnvRow->setMinimumHeight(Metrics::s(44));
        auto* envLayout = new QHBoxLayout(m_apiEnvRow);
        envLayout->setContentsMargins(Metrics::margins(16, 8));
        envLayout->setSpacing(Metrics::s(10));

        auto* envCol = new QVBoxLayout;
        envCol->setContentsMargins(0, 0, 0, 0);
        envCol->setSpacing(Metrics::s(2));

        m_apiEnvTitle = new QLabel(Text::tr(".env snippet"), m_apiEnvRow);
        m_apiEnvTitle->setTextFormat(Qt::PlainText);
        Type::apply(m_apiEnvTitle, Type::fieldLabel);
        envCol->addWidget(m_apiEnvTitle);

        m_apiEnvPreview = new QLabel(m_apiEnvRow);
        m_apiEnvPreview->setObjectName(QStringLiteral("qaflApiEnvPreview"));
        m_apiEnvPreview->setTextFormat(Qt::PlainText);
        m_apiEnvPreview->setLayoutDirection(Qt::LeftToRight);
        m_apiEnvPreview->setWordWrap(true);
        Type::apply(m_apiEnvPreview, Type::fieldValueMono);
        envCol->addWidget(m_apiEnvPreview);

        m_apiEnvCopy = new QToolButton(m_apiEnvRow);
        m_apiEnvCopy->setObjectName(QStringLiteral("qaflApiEnvCopy"));
        polishActionChip(m_apiEnvCopy);
        m_apiEnvCopy->setText(Text::tr("Copy .env"));
        m_apiEnvCopy->setToolTip(Text::tr("Copy .env snippet"));
        m_apiEnvCopy->setAccessibleName(Text::tr("Copy .env snippet"));
        connect(m_apiEnvCopy, &QToolButton::clicked, this, [this] {
            if (!m_apiSecret.isEmpty()) {
                copyWithFeedback(m_apiEnvCopy, buildEnvSnippet(m_apiTitle, m_apiSecret, false), true);
            }
        });

        envLayout->addLayout(envCol, 1);
        envLayout->addWidget(m_apiEnvCopy, 0, Qt::AlignVCenter);
        surfaceLayout->addWidget(m_apiEnvRow);

        pageLayout->addWidget(m_apiSurface);
        m_stack->addWidget(m_apiPage);
    }

    void VisualHost::buildTemplatePage()
    {
        m_templatePage = new QWidget(m_stack);
        m_templatePage->setObjectName(QStringLiteral("qaflTemplateCardPage"));
        auto* pageLayout = new QVBoxLayout(m_templatePage);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(0);

        m_templateSurface = new SurfaceCard(m_templatePage);
        m_templateLayout = new QVBoxLayout(m_templateSurface);
        m_templateLayout->setContentsMargins(0, 0, 0, 0);
        m_templateLayout->setSpacing(0);

        pageLayout->addWidget(m_templateSurface);
        m_stack->addWidget(m_templatePage);
    }

    void VisualHost::setEntry(const Entry* entry, DatabaseWidget* dbWidget)
    {
        clearSecrets();
        m_dbWidget = dbWidget;

        if (!entry) {
            m_typeId.clear();
            m_hasContent = false;
            hide();
            return;
        }

        m_typeId = QString::fromLatin1(NewItem::detectType(entry).id);

        if (m_typeId == QLatin1String("card")) {
            populatePaymentCard(entry);
            m_stack->setCurrentWidget(m_cardPage);
            m_hasContent = true;
        } else if (m_typeId == QLatin1String("wifi")) {
            populateWifi(entry);
            m_stack->setCurrentWidget(m_wifiPage);
            m_hasContent = true;
        } else if (m_typeId == QLatin1String("api-key")) {
            populateApiKey(entry);
            m_stack->setCurrentWidget(m_apiPage);
        } else if (m_typeId == QLatin1String("identity") || m_typeId == QLatin1String("bank-account")
                   || m_typeId == QLatin1String("passport") || m_typeId == QLatin1String("server")
                   || m_typeId == QLatin1String("software-licence")) {
            populateTemplate(entry, m_typeId);
            m_stack->setCurrentWidget(m_templatePage);
        } else {
            // "login" and "secure-note" have no specialized VisualHost card.
            m_hasContent = false;
        }

        setVisible(m_hasContent);
        m_stack->updateGeometry();
        updateGeometry();
    }

    void VisualHost::clearSecrets()
    {
        // Close any open Large Type dialog immediately on lock/switch.
        if (m_largeTypeDialog) {
            m_largeTypeDialog->close();
            m_largeTypeDialog = nullptr;
        }

        // Payment Card secrets
        m_cardTitle.clear();
        m_cardNumber.clear();
        m_cardExpiry.clear();
        m_cardCvv.clear();
        m_cardPin.clear();
        m_cardHolder.clear();
        m_cardNumberRevealed = false;
        m_cardCvvRevealed = false;
        m_cardPinRevealed = false;
        if (m_cardVisual) {
            m_cardVisual->clear();
        }
        for (auto* row : {m_cardNumberRow, m_cardExpiryRow, m_cardCvvRow, m_cardPinRow, m_cardHolderRow}) {
            if (row) {
                row->clearSecret();
            }
        }

        // Wi-Fi secrets + QR SVG unload
        m_wifiSsid.clear();
        m_wifiSecurity.clear();
        m_wifiPassword.clear();
        m_wifiPassRevealed = false;
        m_wifiQrLoaded = false;
        if (m_wifiSsidValue) {
            m_wifiSsidValue->clear();
        }
        if (m_wifiSecurityBadge) {
            m_wifiSecurityBadge->clear();
        }
        if (m_wifiPassValue) {
            m_wifiPassValue->setTextFormat(Qt::PlainText);
            m_wifiPassValue->clear();
        }
        if (m_wifiPassToggle) {
            const QSignalBlocker blocker(m_wifiPassToggle);
            m_wifiPassToggle->setChecked(false);
            m_wifiPassToggle->setIcon(icons()->onOffIcon("password-show", false));
        }
        if (m_wifiQrToggle) {
            const QSignalBlocker blocker(m_wifiQrToggle);
            m_wifiQrToggle->setChecked(false);
            m_wifiQrToggle->setText(Text::tr("Show QR code"));
        }
        if (m_wifiQrWidget) {
            m_wifiQrWidget->load(QByteArray());
        }
        if (m_wifiQrPlate) {
            m_wifiQrPlate->hide();
        }

        // API Key secrets
        m_apiTitle.clear();
        m_apiKeyId.clear();
        m_apiSecret.clear();
        m_apiSecretRevealed = false;
        if (m_apiKeyIdValue) {
            m_apiKeyIdValue->clear();
        }
        if (m_apiExpiryBadge) {
            m_apiExpiryBadge->clear();
            m_apiExpiryBadge->hide();
        }
        if (m_apiSecretRow) {
            m_apiSecretRow->clearSecret();
        }
        if (m_apiEnvPreview) {
            m_apiEnvPreview->clear();
        }

        // Generic non-login template rows
        for (auto* row : std::as_const(m_templateRows)) {
            row->clearSecret();
        }
    }

    QString VisualHost::currentTypeId() const
    {
        return m_typeId;
    }

    bool VisualHost::hasContent() const
    {
        return m_hasContent;
    }

    bool VisualHost::isWifiQrVisible() const
    {
        return m_wifiQrPlate && !m_wifiQrPlate->isHidden();
    }

    bool VisualHost::hasLoadedWifiQr() const
    {
        return m_wifiQrLoaded && m_wifiQrWidget && m_wifiQrWidget->renderer() && m_wifiQrWidget->renderer()->isValid();
    }
} // namespace Qafl::TypeCards
