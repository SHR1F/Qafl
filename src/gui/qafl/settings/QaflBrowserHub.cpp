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

#include "gui/qafl/settings/QaflBrowserHub.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/qafl/entry/QaflEnrollTotp.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTrace.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "gui/styles/qafl/QaflType.h"

#include "browser/BrowserService.h"
#include "browser/BrowserSettings.h"
#include "browser/PasskeyUtils.h"
#include "core/Base32.h"
#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/passkeys/PasskeyImporter.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace Qafl::BrowserHub
{
    namespace
    {
        constexpr int MaxColumnWidth = 880;

        class SurfaceCard final : public QFrame
        {
        public:
            explicit SurfaceCard(QWidget* parent)
                : QFrame(parent)
            {
                setFrameShape(QFrame::NoFrame);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing, true);
                const Tokens tok = Qafl::current();
                painter.setBrush(QColor(tok.bgSurface));
                painter.setPen(QPen(QColor(tok.borderSubtle), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));
            }
        };

        class PasskeyRowButton final : public QAbstractButton
        {
        public:
            PasskeyRowButton(const QPixmap& icon,
                             const QString& title,
                             const QString& subtitle,
                             const QString& actionLabel,
                             QWidget* parent)
                : QAbstractButton(parent)
                , m_icon(icon)
                , m_title(title)
                , m_subtitle(subtitle)
                , m_actionLabel(actionLabel)
            {
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setFixedHeight(Metrics::s(56));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setText(title);
                setAccessibleName(subtitle.isEmpty() ? title : QStringLiteral("%1 — %2").arg(title, subtitle));
                Qafl::installThemeRefresh(this, [this] { update(); });
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(420), Metrics::s(56)};
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing, true);
                const Tokens tok = Qafl::current();

                if (isDown() || underMouse()) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(isDown() ? tok.accentSubtle : tok.bgControlHover));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }
                if (hasFocus()) {
                    const qreal ring = Qafl::focusRingWidth(1.5);
                    painter.setPen(QPen(QColor(tok.accent), ring));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(ring, ring, -ring, -ring),
                                            Metrics::sf(Metrics::RadiusControl),
                                            Metrics::sf(Metrics::RadiusControl));
                }

                const auto visual = [this](const QRect& r) { return QStyle::visualRect(layoutDirection(), rect(), r); };
                const int pad = 12;
                const int iconSize = 32;
                const QRect iconRect = visual(QRect(pad, (height() - iconSize) / 2, iconSize, iconSize));
                if (!m_icon.isNull()) {
                    painter.drawPixmap(iconRect, m_icon);
                }

                const QFont actionFont = Qafl::Type::captionStrong();
                const int actionW = QFontMetrics(actionFont).horizontalAdvance(m_actionLabel) + 16;
                const QRect actionRect = visual(QRect(width() - pad - actionW, 0, actionW, height()));

                const int textStart = pad + iconSize + 12;
                const int textW = qMax(0, width() - textStart - actionW - pad * 2);
                const QFont titleFont = Qafl::Type::bodyStrong();
                const QFont subFont = Qafl::Type::caption();
                const int titleH = QFontMetrics(titleFont).height();
                const int subH = m_subtitle.isEmpty() ? 0 : QFontMetrics(subFont).height();
                const int top = (height() - titleH - subH - (subH > 0 ? 2 : 0)) / 2;

                painter.setFont(titleFont);
                painter.setPen(QColor(tok.textPrimary));
                painter.drawText(visual(QRect(textStart, top, textW, titleH)),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                 QFontMetrics(titleFont).elidedText(m_title, Qt::ElideRight, textW));

                if (subH > 0) {
                    painter.setFont(subFont);
                    painter.setPen(QColor(tok.textSecondary));
                    painter.drawText(visual(QRect(textStart, top + titleH + 2, textW, subH)),
                                     QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter),
                                     QFontMetrics(subFont).elidedText(m_subtitle, Qt::ElideRight, textW));
                }

                painter.setFont(actionFont);
                painter.setPen(QColor(tok.accent));
                painter.drawText(actionRect, Qt::AlignCenter, m_actionLabel);
            }

        private:
            QPixmap m_icon;
            QString m_title;
            QString m_subtitle;
            QString m_actionLabel;
        };

        QFrame* makeHorizontalDivider(QWidget* parent)
        {
            auto* div = new QFrame(parent);
            div->setProperty("qaflSettingsDivider", true);
            div->setFixedHeight(1);
            return div;
        }
    } // namespace

    Widget::Widget(DatabaseWidget* database, QWidget* parent)
        : QWidget(parent)
        , m_database(database)
    {
        const Qafl::Trace::Scope trace("cold-browserhub-widget");
        setObjectName(QStringLiteral("qaflBrowserHubPage"));
        buildUi();
        connectDatabaseSignals();

        if (auto* svc = browserService()) {
            connect(svc, &BrowserService::connectionStatusChanged, this, &Widget::refreshBrowserStatus);
        }

        Qafl::installThemeRefresh(this, [this]() {
            applyTheme();
            refreshPasskeys();
        });
        applyTheme();
        refresh();
    }

    Widget::~Widget()
    {
        if (m_snipOverlay) {
            m_snipOverlay->close();
            m_snipOverlay->deleteLater();
        }
    }

    void Widget::setDatabaseWidget(DatabaseWidget* database)
    {
        if (m_database == database) {
            return;
        }
        m_database = database;
        connectDatabaseSignals();
        refresh();
    }

    void Widget::connectDatabaseSignals()
    {
        if (!m_database) {
            return;
        }
        connect(m_database, &DatabaseWidget::databaseUnlocked, this, &Widget::refresh, Qt::UniqueConnection);
        connect(m_database, &DatabaseWidget::databaseLocked, this, &Widget::refresh, Qt::UniqueConnection);
        connect(m_database, &DatabaseWidget::databaseModified, this, &Widget::refreshPasskeys, Qt::UniqueConnection);
        connect(m_database, &DatabaseWidget::databaseReplaced, this, &Widget::refresh, Qt::UniqueConnection);
    }

    void Widget::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        refresh();
    }

    int Widget::passkeyCount() const
    {
        return static_cast<int>(m_passkeyEntries.size());
    }

    int Widget::pairedVaultKeyCount() const
    {
        return m_pairedKeyCount;
    }

    QString Widget::statusPillText() const
    {
        return m_statusPill ? m_statusPill->text() : QString();
    }

    void Widget::buildUi()
    {
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        m_scroll = new QScrollArea(this);
        m_scroll->setObjectName(QStringLiteral("qaflBrowserHubScroll"));
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setWidgetResizable(true);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        outer->addWidget(m_scroll, 1);

        auto* host = new QWidget(m_scroll);
        auto* hostLayout = new QHBoxLayout(host);
        hostLayout->setContentsMargins(
            Metrics::s(Metrics::Space6), Metrics::s(Metrics::Space6), Metrics::s(Metrics::Space6), Metrics::s(40));
        hostLayout->addStretch(1);

        m_column = new QWidget(host);
        m_column->setMaximumWidth(Metrics::s(MaxColumnWidth));
        m_column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto* col = new QVBoxLayout(m_column);
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(Metrics::s(18));
        hostLayout->addWidget(m_column, 1);
        hostLayout->addStretch(1);
        m_scroll->setWidget(host);

        // Page Header
        auto* titleLabel = new QLabel(tr("Browser and passkeys"), m_column);
        titleLabel->setObjectName(QStringLiteral("qaflBrowserHubTitle"));
        titleLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Qafl::Type::apply(titleLabel, Qafl::Type::detailTitle);
        col->addWidget(titleLabel);

        auto* subtitleLabel = new QLabel(
            tr("Connect your browser extension over an encrypted local channel to fill logins, 2FA codes, and passkeys."),
            m_column);
        subtitleLabel->setWordWrap(true);
        subtitleLabel->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        Qafl::Type::apply(subtitleLabel, Qafl::Type::body);
        m_secondaryLabels.append(subtitleLabel);
        col->addWidget(subtitleLabel);

        // ------------------------------------------------------------------
        // Card 1: Browser Connection
        // ------------------------------------------------------------------
        m_connectionCard = new SurfaceCard(m_column);
        m_connectionCard->setObjectName(QStringLiteral("qaflBrowserConnectionCard"));
        m_cards.append(m_connectionCard);
        auto* connLayout = new QVBoxLayout(m_connectionCard);
        connLayout->setContentsMargins(Metrics::margins(16, 14));
        connLayout->setSpacing(Metrics::s(10));

        auto* connHead = new QHBoxLayout();
        connHead->setSpacing(Metrics::s(Metrics::Space3));
        auto* connTextCol = new QVBoxLayout();
        connTextCol->setSpacing(Metrics::s(2));
        auto* connTitle = new QLabel(tr("Browser integration"), m_connectionCard);
        connTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Qafl::Type::apply(connTitle, Qafl::Type::subtitle);
        connTextCol->addWidget(connTitle);

        m_connectionDetail = new QLabel(m_connectionCard);
        m_connectionDetail->setObjectName(QStringLiteral("qaflBrowserConnectionDetail"));
        m_connectionDetail->setWordWrap(true);
        m_connectionDetail->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        Qafl::Type::apply(m_connectionDetail, Qafl::Type::caption);
        m_secondaryLabels.append(m_connectionDetail);
        connTextCol->addWidget(m_connectionDetail);
        connHead->addLayout(connTextCol, 1);

        m_statusPill = new QLabel(m_connectionCard);
        m_statusPill->setObjectName(QStringLiteral("qaflBrowserStatusPill"));
        m_statusPill->setContentsMargins(Metrics::margins(8, 3));
        Qafl::Type::apply(m_statusPill, Qafl::Type::captionStrong);
        connHead->addWidget(m_statusPill, 0, Qt::AlignVCenter);

        m_masterToggle = new QCheckBox(tr("Enable"), m_connectionCard);
        m_masterToggle->setObjectName(QStringLiteral("qaflBrowserMasterToggle"));
        m_masterToggle->setProperty("qaflToggleSwitch", true);
        m_masterToggle->setAccessibleName(tr("Enable browser integration"));
        connect(m_masterToggle, &QCheckBox::toggled, this, [this](bool enabled) {
            browserSettings()->setEnabled(enabled);
            if (auto* svc = browserService()) {
                svc->setEnabled(enabled);
            }
            refreshBrowserStatus();
        });
        connHead->addWidget(m_masterToggle, 0, Qt::AlignVCenter);
        connLayout->addLayout(connHead);

        connLayout->addWidget(makeHorizontalDivider(m_connectionCard));

        // Per-browser checkboxes
        auto* browsersRow = new QHBoxLayout();
        browsersRow->setSpacing(Metrics::s(14));
        struct BrowserEntry
        {
            BrowserShared::SupportedBrowsers id;
            QString label;
        };
        QList<BrowserEntry> browserEntries;
#ifdef Q_OS_WIN
        browserEntries.append({BrowserShared::CHROME, tr("Chrome / Brave / Vivaldi / Opera")});
        browserEntries.append({BrowserShared::EDGE, tr("Microsoft Edge")});
        browserEntries.append({BrowserShared::FIREFOX, tr("Firefox / Tor")});
        browserEntries.append({BrowserShared::CHROMIUM, tr("Chromium")});
#else
        browserEntries.append({BrowserShared::CHROME, tr("Chrome")});
        browserEntries.append({BrowserShared::EDGE, tr("Edge")});
        browserEntries.append({BrowserShared::FIREFOX, tr("Firefox")});
        browserEntries.append({BrowserShared::BRAVE, tr("Brave")});
        browserEntries.append({BrowserShared::VIVALDI, tr("Vivaldi")});
        browserEntries.append({BrowserShared::CHROMIUM, tr("Chromium")});
#endif
        for (const auto& entry : browserEntries) {
            auto* cb = new QCheckBox(entry.label, m_connectionCard);
            cb->setObjectName(QStringLiteral("qaflBrowserCheck_%1").arg(static_cast<int>(entry.id)));
            Qafl::Type::apply(cb, Qafl::Type::body);
            connect(cb, &QCheckBox::toggled, this, [this, id = entry.id](bool checked) {
                browserSettings()->setBrowserSupport(id, checked);
                refreshBrowserStatus();
            });
            m_browserChecks.insert(entry.id, cb);
            browsersRow->addWidget(cb);
        }
        browsersRow->addStretch(1);
        connLayout->addLayout(browsersRow);

        connLayout->addWidget(makeHorizontalDivider(m_connectionCard));

        // Qafl Browser extension companion guidance
        auto* extRow = new QHBoxLayout();
        extRow->setSpacing(Metrics::s(Metrics::Space3));
        auto* extTextCol = new QVBoxLayout();
        extTextCol->setSpacing(Metrics::s(2));
        auto* extTitle = new QLabel(tr("Qafl Browser extension"), m_connectionCard);
        extTitle->setObjectName(QStringLiteral("qaflBrowserExtensionTitle"));
        extTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Qafl::Type::apply(extTitle, Qafl::Type::bodyStrong);
        extTextCol->addWidget(extTitle);

        auto* extDesc = new QLabel(
            tr("Install Qafl Browser for Chrome, Edge, Brave, Opera, Vivaldi, or Arc (load unpacked from the release "
               "package in chrome://extensions). KeePassXC-Browser also remains supported."),
            m_connectionCard);
        extDesc->setObjectName(QStringLiteral("qaflBrowserExtensionDesc"));
        extDesc->setWordWrap(true);
        extDesc->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        Qafl::Type::apply(extDesc, Qafl::Type::caption);
        m_secondaryLabels.append(extDesc);
        extTextCol->addWidget(extDesc);
        extRow->addLayout(extTextCol, 1);

        auto* extLinkBtn = new QPushButton(tr("Get Qafl Browser…"), m_connectionCard);
        extLinkBtn->setObjectName(QStringLiteral("qaflBrowserExtensionLinkBtn"));
        extLinkBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
        extLinkBtn->setAccessibleName(tr("Get Qafl Browser"));
        extLinkBtn->setAccessibleDescription(
            tr("Open the latest Qafl release page to download the Qafl Browser extension."));
        connect(extLinkBtn, &QPushButton::clicked, this, []() {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/latest")));
        });
        extRow->addWidget(extLinkBtn, 0, Qt::AlignVCenter);
        connLayout->addLayout(extRow);

        auto* connFoot = new QHBoxLayout();
        connFoot->setSpacing(Metrics::s(Metrics::Space3));
        m_pairedKeysLabel = new QLabel(m_connectionCard);
        m_pairedKeysLabel->setObjectName(QStringLiteral("qaflBrowserPairedKeysLabel"));
        m_pairedKeysLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Qafl::Type::apply(m_pairedKeysLabel, Qafl::Type::caption);
        m_secondaryLabels.append(m_pairedKeysLabel);
        connFoot->addWidget(m_pairedKeysLabel, 1);

        m_browserSettingsBtn = new QPushButton(tr("Browser settings…"), m_connectionCard);
        m_browserSettingsBtn->setObjectName(QStringLiteral("qaflBrowserOpenSettingsBtn"));
        m_browserSettingsBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
        connect(m_browserSettingsBtn, &QPushButton::clicked, this, &Widget::browserSettingsRequested);
        connFoot->addWidget(m_browserSettingsBtn, 0);
        connLayout->addLayout(connFoot);

        col->addWidget(m_connectionCard);

        // ------------------------------------------------------------------
        // Card 2: 2FA QR Code Setup & Capabilities
        // ------------------------------------------------------------------
        m_qrCard = new SurfaceCard(m_column);
        m_qrCard->setObjectName(QStringLiteral("qaflBrowserQrCard"));
        m_cards.append(m_qrCard);
        auto* qrLayout = new QVBoxLayout(m_qrCard);
        qrLayout->setContentsMargins(Metrics::margins(16, 14));
        qrLayout->setSpacing(Metrics::s(10));

        auto* qrTitle = new QLabel(tr("2FA QR code setup"), m_qrCard);
        qrTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Qafl::Type::apply(qrTitle, Qafl::Type::subtitle);
        qrLayout->addWidget(qrTitle);

        auto* qrDesc = new QLabel(
            tr("Enroll a time-based 2FA authenticator code directly from any QR code on your screen, clipboard, or image file — completely offline."),
            m_qrCard);
        qrDesc->setWordWrap(true);
        qrDesc->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        Qafl::Type::apply(qrDesc, Qafl::Type::caption);
        m_secondaryLabels.append(qrDesc);
        qrLayout->addWidget(qrDesc);

        auto* qrActions = new QHBoxLayout();
        qrActions->setSpacing(Metrics::s(Metrics::Space2));
        m_scanScreenBtn = new QPushButton(icons()->icon(QStringLiteral("qrcode")), tr("Scan QR from screen"), m_qrCard);
        m_scanScreenBtn->setObjectName(QStringLiteral("qaflBrowserScanScreenBtn"));
        m_scanScreenBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
        connect(m_scanScreenBtn, &QPushButton::clicked, this, &Widget::startScreenQrScan);
        qrActions->addWidget(m_scanScreenBtn);

        m_scanClipboardBtn = new QPushButton(tr("Read QR from clipboard"), m_qrCard);
        m_scanClipboardBtn->setObjectName(QStringLiteral("qaflBrowserScanClipboardBtn"));
        m_scanClipboardBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
        connect(m_scanClipboardBtn, &QPushButton::clicked, this, &Widget::scanClipboardQr);
        qrActions->addWidget(m_scanClipboardBtn);

        m_scanFileBtn = new QPushButton(tr("Import QR image…"), m_qrCard);
        m_scanFileBtn->setObjectName(QStringLiteral("qaflBrowserScanFileBtn"));
        m_scanFileBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
        connect(m_scanFileBtn, &QPushButton::clicked, this, &Widget::scanImageFileQr);
        qrActions->addWidget(m_scanFileBtn);
        qrActions->addStretch(1);
        qrLayout->addLayout(qrActions);

        auto* manualRow = new QHBoxLayout();
        manualRow->setSpacing(Metrics::s(Metrics::Space2));
        m_manualInput = new QLineEdit(m_qrCard);
        m_manualInput->setObjectName(QStringLiteral("qaflBrowserManualTotpInput"));
        m_manualInput->setPlaceholderText(tr("Paste otpauth:// link or Base32 setup key…"));
        Qafl::setLtrText(m_manualInput);
        Qafl::Type::applyMono(m_manualInput);
        connect(m_manualInput, &QLineEdit::returnPressed, this, &Widget::enrollManualInput);
        manualRow->addWidget(m_manualInput, 1);

        m_manualEnrollBtn = new QPushButton(tr("Set up code"), m_qrCard);
        m_manualEnrollBtn->setObjectName(QStringLiteral("qaflBrowserManualEnrollBtn"));
        m_manualEnrollBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
        connect(m_manualEnrollBtn, &QPushButton::clicked, this, &Widget::enrollManualInput);
        manualRow->addWidget(m_manualEnrollBtn, 0);
        qrLayout->addLayout(manualRow);

        m_feedbackBanner = new QFrame(m_qrCard);
        m_feedbackBanner->setObjectName(QStringLiteral("qaflBrowserFeedbackBanner"));
        m_feedbackBanner->setFrameShape(QFrame::NoFrame);
        m_feedbackBanner->setVisible(false);
        auto* fbLayout = new QHBoxLayout(m_feedbackBanner);
        fbLayout->setContentsMargins(Metrics::margins(10, 8));
        m_feedbackLabel = new QLabel(m_feedbackBanner);
        m_feedbackLabel->setWordWrap(true);
        Qafl::Type::apply(m_feedbackLabel, Qafl::Type::caption);
        fbLayout->addWidget(m_feedbackLabel, 1);
        qrLayout->addWidget(m_feedbackBanner);

        qrLayout->addWidget(makeHorizontalDivider(m_qrCard));

        const QStringList capabilities{
            tr("Fill logins and usernames on matching websites"),
            tr("Fill time-based 2FA verification codes"),
            tr("Create and sign in with WebAuthn passkeys"),
            tr("Save new or updated logins from your browser"),
        };
        for (const QString& cap : capabilities) {
            auto* capLabel = new QLabel(QStringLiteral("• ") + cap, m_qrCard);
            capLabel->setWordWrap(true);
            capLabel->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Qafl::Type::apply(capLabel, Qafl::Type::caption);
            m_secondaryLabels.append(capLabel);
            qrLayout->addWidget(capLabel);
        }

        col->addWidget(m_qrCard);

        // ------------------------------------------------------------------
        // Card 3: Passkeys in This Vault
        // ------------------------------------------------------------------
        m_passkeysCard = new SurfaceCard(m_column);
        m_passkeysCard->setObjectName(QStringLiteral("qaflBrowserPasskeysCard"));
        m_cards.append(m_passkeysCard);
        auto* pkLayout = new QVBoxLayout(m_passkeysCard);
        pkLayout->setContentsMargins(Metrics::margins(16, 14));
        pkLayout->setSpacing(Metrics::s(10));

        auto* pkHead = new QHBoxLayout();
        pkHead->setSpacing(Metrics::s(10));
        auto* pkTitle = new QLabel(tr("Passkeys in this vault"), m_passkeysCard);
        pkTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Qafl::Type::apply(pkTitle, Qafl::Type::subtitle);
        pkHead->addWidget(pkTitle);

        m_passkeyCountPill = new QLabel(m_passkeysCard);
        m_passkeyCountPill->setObjectName(QStringLiteral("qaflBrowserPasskeyCountPill"));
        m_passkeyCountPill->setContentsMargins(Metrics::margins(8, 2));
        Qafl::Type::apply(m_passkeyCountPill, Qafl::Type::captionStrong);
        pkHead->addWidget(m_passkeyCountPill);
        pkHead->addStretch(1);

        m_importPasskeyBtn = new QPushButton(tr("Import passkey…"), m_passkeysCard);
        m_importPasskeyBtn->setObjectName(QStringLiteral("qaflBrowserImportPasskeyBtn"));
        m_importPasskeyBtn->setProperty("qaflDialogAction", QStringLiteral("secondary"));
        connect(m_importPasskeyBtn, &QPushButton::clicked, this, &Widget::importPasskey);
        pkHead->addWidget(m_importPasskeyBtn);
        pkLayout->addLayout(pkHead);

        m_passkeysListHost = new QWidget(m_passkeysCard);
        m_passkeysListHost->setObjectName(QStringLiteral("qaflBrowserPasskeysList"));
        m_passkeysListLayout = new QVBoxLayout(m_passkeysListHost);
        m_passkeysListLayout->setContentsMargins(0, 0, 0, 0);
        m_passkeysListLayout->setSpacing(Metrics::s(2));
        pkLayout->addWidget(m_passkeysListHost);

        m_passkeysEmptyLabel = new QLabel(
            tr("No passkeys saved in this vault yet. When a website offers to create a passkey, Qafl can store and sync it inside your .kdbx vault."),
            m_passkeysCard);
        m_passkeysEmptyLabel->setObjectName(QStringLiteral("qaflBrowserPasskeysEmpty"));
        m_passkeysEmptyLabel->setWordWrap(true);
        m_passkeysEmptyLabel->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        Qafl::Type::apply(m_passkeysEmptyLabel, Qafl::Type::caption);
        m_secondaryLabels.append(m_passkeysEmptyLabel);
        pkLayout->addWidget(m_passkeysEmptyLabel);

        col->addWidget(m_passkeysCard);

        // ------------------------------------------------------------------
        // Card 4: Privacy & Security Boundaries
        // ------------------------------------------------------------------
        m_privacyCard = new SurfaceCard(m_column);
        m_privacyCard->setObjectName(QStringLiteral("qaflBrowserPrivacyCard"));
        m_cards.append(m_privacyCard);
        auto* privLayout = new QVBoxLayout(m_privacyCard);
        privLayout->setContentsMargins(Metrics::margins(16, 14));
        privLayout->setSpacing(Metrics::s(6));

        auto* privTitle = new QLabel(tr("Privacy and security boundaries"), m_privacyCard);
        privTitle->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Qafl::Type::apply(privTitle, Qafl::Type::subtitle);
        privLayout->addWidget(privTitle);

        const QStringList boundaries{
            tr("Browser traffic stays strictly local over an encrypted native messaging channel (X25519 + XSalsa20-Poly1305)."),
            tr("QR screen snips and clipboard images are decoded locally in memory and wiped immediately without touching disk."),
            tr("Passkeys and passwords are only offered to the exact website domain or Relying Party they belong to."),
            tr("When your vault is locked, browser extensions cannot read entries, codes, or passkeys."),
        };
        for (const QString& line : boundaries) {
            auto* lbl = new QLabel(QStringLiteral("• ") + line, m_privacyCard);
            lbl->setWordWrap(true);
            lbl->setAlignment(Qt::AlignLeading | Qt::AlignTop);
            Qafl::Type::apply(lbl, Qafl::Type::caption);
            m_secondaryLabels.append(lbl);
            privLayout->addWidget(lbl);
        }

        col->addWidget(m_privacyCard);
        col->addStretch(1);
    }

    void Widget::applyTheme()
    {
        const Tokens tok = Qafl::current();
        QPalette pal = palette();
        pal.setColor(QPalette::Window, QColor(tok.bgWindow));
        pal.setColor(QPalette::WindowText, QColor(tok.textPrimary));
        setPalette(pal);
        setAutoFillBackground(true);

        if (m_scroll && m_scroll->widget()) {
            m_scroll->widget()->setPalette(pal);
            m_scroll->widget()->setAutoFillBackground(true);
        }

        for (QLabel* lbl : m_secondaryLabels) {
            if (!lbl) {
                continue;
            }
            QPalette lp = lbl->palette();
            lp.setColor(QPalette::WindowText, QColor(tok.textSecondary));
            lbl->setPalette(lp);
        }

        if (m_passkeyCountPill) {
            m_passkeyCountPill->setAutoFillBackground(true);
            QPalette pp = m_passkeyCountPill->palette();
            pp.setColor(QPalette::Window, QColor(tok.bgControl));
            pp.setColor(QPalette::WindowText, QColor(tok.textSecondary));
            m_passkeyCountPill->setPalette(pp);
        }

        for (QFrame* card : m_cards) {
            if (card) {
                card->update();
            }
        }
        refreshBrowserStatus();
    }

    void Widget::refresh()
    {
        refreshBrowserStatus();
        refreshPasskeys();
    }

    void Widget::refreshBrowserStatus()
    {
        auto* settings = browserSettings();
        const bool enabled = settings->isEnabled();
        if (m_masterToggle) {
            const QSignalBlocker blocker(m_masterToggle);
            m_masterToggle->setChecked(enabled);
        }

        QStringList enabledBrowsers;
        for (auto it = m_browserChecks.cbegin(); it != m_browserChecks.cend(); ++it) {
            const bool supported = settings->browserSupport(it.key());
            const QSignalBlocker blocker(it.value());
            it.value()->setChecked(supported);
            it.value()->setEnabled(enabled);
            if (supported) {
                enabledBrowsers.append(it.value()->text());
            }
        }

        const QString proxyPath = settings->proxyLocation();
        const bool proxyPresent = !proxyPath.isEmpty() && QFileInfo::exists(proxyPath);
        const int activeProxies = browserService() ? browserService()->activeProxyCount() : 0;

        const Tokens tok = Qafl::current();
        QColor pillBg(tok.bgControl);
        QColor pillFg(tok.textSecondary);
        QString pillText;
        QString detailText;

        if (!enabled) {
            pillText = tr("Off");
            detailText = tr("Turn on browser integration to connect the KeePassXC-Browser extension.");
        } else if (!proxyPresent) {
            pillText = tr("Proxy missing");
            pillBg = QColor(tok.bannerDanger);
            pillFg = QColor(tok.danger);
            detailText = tr("Native messaging helper (%1) was not found. Check Browser settings.")
                             .arg(Qafl::isolateLtr(proxyPath));
        } else if (activeProxies > 0) {
            pillText = tr("Connected (%1)").arg(Qafl::formatNumber(activeProxies));
            pillBg = QColor(tok.bannerSuccess);
            pillFg = QColor(tok.accentSubtleText);
            detailText = enabledBrowsers.isEmpty()
                             ? tr("An active browser extension is connected.")
                             : tr("Active connection · Enabled for %1.").arg(enabledBrowsers.join(QStringLiteral(", ")));
        } else {
            pillText = tr("Ready");
            pillBg = QColor(tok.bannerInfo);
            pillFg = QColor(tok.info);
            detailText = enabledBrowsers.isEmpty()
                             ? tr("Select one or more browsers below, then install the KeePassXC-Browser extension.")
                             : tr("Listening for connections · Enabled for %1.")
                                   .arg(enabledBrowsers.join(QStringLiteral(", ")));
        }

        if (m_statusPill) {
            m_statusPill->setText(pillText);
            m_statusPill->setAutoFillBackground(true);
            QPalette pp = m_statusPill->palette();
            pp.setColor(QPalette::Window, pillBg);
            pp.setColor(QPalette::WindowText, pillFg);
            m_statusPill->setPalette(pp);
        }
        if (m_connectionDetail) {
            m_connectionDetail->setText(detailText);
        }

        // Count paired browser encryption keys stored in the current unlocked vault.
        m_pairedKeyCount = 0;
        if (m_database && !m_database->isLocked() && m_database->database() && m_database->database()->metadata()) {
            const auto* custom = m_database->database()->metadata()->customData();
            const QStringList keys = custom->keys();
            for (const QString& key : keys) {
                if (key.startsWith(CustomData::BrowserKeyPrefix)) {
                    ++m_pairedKeyCount;
                }
            }
        }
        if (m_pairedKeysLabel) {
            m_pairedKeysLabel->setText(m_pairedKeyCount == 0
                                           ? tr("No browser extensions paired with this vault yet.")
                                           : tr("%n browser connection(s) paired with this vault.", nullptr, m_pairedKeyCount));
        }

        const bool vaultUnlocked = m_database && !m_database->isLocked() && m_database->database();
        if (m_scanScreenBtn) {
            m_scanScreenBtn->setEnabled(vaultUnlocked && QrScanner::isDecoderAvailable());
        }
        if (m_scanClipboardBtn) {
            m_scanClipboardBtn->setEnabled(vaultUnlocked && QrScanner::isDecoderAvailable());
        }
        if (m_scanFileBtn) {
            m_scanFileBtn->setEnabled(vaultUnlocked && QrScanner::isDecoderAvailable());
        }
        if (m_manualInput) {
            m_manualInput->setEnabled(vaultUnlocked);
        }
        if (m_manualEnrollBtn) {
            m_manualEnrollBtn->setEnabled(vaultUnlocked);
        }
        if (m_importPasskeyBtn) {
            m_importPasskeyBtn->setEnabled(vaultUnlocked);
        }
    }

    void Widget::refreshPasskeys()
    {
        m_passkeyEntries.clear();
        while (QLayoutItem* item = m_passkeysListLayout->takeAt(0)) {
            if (QWidget* w = item->widget()) {
                w->deleteLater();
            }
            delete item;
        }

        if (m_database && !m_database->isLocked() && m_database->database() && m_database->database()->rootGroup()) {
            const QList<Entry*> entries = m_database->database()->rootGroup()->entriesRecursive();
            for (Entry* entry : entries) {
                if (!entry || entry->isRecycled() || !entry->hasPasskey()) {
                    continue;
                }
                m_passkeyEntries.append(entry);
            }
            std::sort(m_passkeyEntries.begin(), m_passkeyEntries.end(), [](const QPointer<Entry>& a, const QPointer<Entry>& b) {
                if (!a || !b) {
                    return static_cast<bool>(a);
                }
                return QString::localeAwareCompare(a->title(), b->title()) < 0;
            });
        }

        if (m_passkeyCountPill) {
            m_passkeyCountPill->setText(Qafl::formatNumber(static_cast<int>(m_passkeyEntries.size())));
        }

        const bool empty = m_passkeyEntries.isEmpty();
        if (m_passkeysEmptyLabel) {
            m_passkeysEmptyLabel->setVisible(empty);
        }
        m_passkeysListHost->setVisible(!empty);

        for (qsizetype i = 0; i < m_passkeyEntries.size(); ++i) {
            Entry* entry = m_passkeyEntries.at(i).data();
            if (!entry) {
                continue;
            }
            if (i > 0) {
                m_passkeysListLayout->addWidget(makeHorizontalDivider(m_passkeysListHost));
            }
            const QString rp = entry->attributes()->value(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY).trimmed();
            const QString user = passkeyUtils()->getUsernameFromEntry(entry).trimmed();
            QStringList subParts;
            if (!rp.isEmpty()) {
                subParts.append(Qafl::isolateLtr(rp));
            }
            if (!user.isEmpty()) {
                subParts.append(Qafl::isolateLtr(user));
            }
            const QPixmap icon = Qafl::IconTheme::entryIconPixmap(entry, IconSize::Default, this, 32);
            auto* row = new PasskeyRowButton(icon,
                                             entry->title().isEmpty() ? tr("Untitled passkey") : entry->title(),
                                             subParts.join(QStringLiteral(" · ")),
                                             tr("Open"),
                                             m_passkeysListHost);
            row->setObjectName(QStringLiteral("qaflPasskeyRow_%1").arg(i));
            connect(row, &QAbstractButton::clicked, this, [this, ptr = QPointer<Entry>(entry)]() {
                if (ptr) {
                    emit entryOpenRequested(ptr.data());
                }
            });
            m_passkeysListLayout->addWidget(row);
        }
    }

    void Widget::showScanFeedback(const QString& text, bool isError)
    {
        if (!m_feedbackBanner || !m_feedbackLabel) {
            return;
        }
        const Tokens tok = Qafl::current();
        m_feedbackBanner->setAutoFillBackground(true);
        QPalette pal = m_feedbackBanner->palette();
        pal.setColor(QPalette::Window, QColor(isError ? tok.bannerDanger : tok.bannerSuccess));
        pal.setColor(QPalette::WindowText, QColor(tok.textPrimary));
        m_feedbackBanner->setPalette(pal);
        m_feedbackLabel->setText(text);
        m_feedbackBanner->setVisible(!text.isEmpty());
    }

    void Widget::startScreenQrScan()
    {
        if (!QrScanner::isDecoderAvailable()) {
            showScanFeedback(tr("Offline QR decoding is not available in this build."), true);
            return;
        }
        if (!m_snipOverlay) {
            m_snipOverlay = new QrScanner::ScreenSnipOverlay();
            connect(m_snipOverlay, &QrScanner::ScreenSnipOverlay::qrDecoded, this, &Widget::handleDecodedQrPayload);
            connect(m_snipOverlay, &QrScanner::ScreenSnipOverlay::scanFailed, this, [this](const QString& err) {
                showScanFeedback(err, true);
            });
            connect(m_snipOverlay, &QrScanner::ScreenSnipOverlay::canceled, this, [this]() {
                showScanFeedback({}, false);
            });
        }
        m_snipOverlay->startCapture();
    }

    void Widget::scanClipboardQr()
    {
        const QrScanner::DecodeResult res = QrScanner::scanFromClipboard();
        if (!res.ok) {
            showScanFeedback(res.error, true);
            return;
        }
        handleDecodedQrPayload(res.payload);
    }

    void Widget::scanImageFileQr()
    {
        const QrScanner::DecodeResult res = QrScanner::scanFromFile(this);
        if (!res.ok) {
            if (!res.error.isEmpty()) {
                showScanFeedback(res.error, true);
            }
            return;
        }
        handleDecodedQrPayload(res.payload);
    }

    void Widget::enrollManualInput()
    {
        if (!m_manualInput) {
            return;
        }
        QString input = m_manualInput->text().trimmed();
        m_manualInput->clear();
        if (input.isEmpty()) {
            showScanFeedback(tr("Paste an otpauth:// link or Base32 setup key first."), true);
            return;
        }
        if (!input.startsWith(QLatin1String("otpauth://"), Qt::CaseInsensitive)) {
            const QByteArray clean = input.toUpper().remove(QLatin1Char(' ')).remove(QLatin1Char('-')).toLatin1();
            const QByteArray sanitized = Base32::sanitizeInput(clean);
            if (clean.isEmpty() || !sanitized.startsWith(clean)) {
                showScanFeedback(tr("That text is not a valid otpauth:// link or Base32 secret key."), true);
                return;
            }
            input = QStringLiteral("otpauth://totp/2FA?secret=%1").arg(QString::fromLatin1(clean));
        }
        handleDecodedQrPayload(input);
    }

    void Widget::handleDecodedQrPayload(const QString& payload)
    {
        QString err;
        const auto parsed = EnrollTotp::parseAndValidateUri(payload, err);
        if (!parsed) {
            showScanFeedback(err, true);
            return;
        }
        if (EnrollTotp::enrollFromUri(this, m_database, payload)) {
            showScanFeedback(tr("2FA verification code saved to your vault."), false);
            refresh();
        }
    }

    void Widget::importPasskey()
    {
        if (!m_database || m_database->isLocked() || !m_database->database()) {
            return;
        }
        auto db = m_database->database();
        PasskeyImporter importer(this);
        importer.importPasskey(db);
        refreshPasskeys();
    }
} // namespace Qafl::BrowserHub
