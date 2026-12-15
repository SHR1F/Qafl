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

#pragma once

#include "gui/qafl/entry/QaflTypeCards.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "gui/Clipboard.h"
#include "gui/Icons.h"

#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRadialGradient>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <functional>

namespace Qafl::TypeCards
{
    namespace detail
    {
        struct TemplateFieldSpec
        {
            const char* key;
            bool protect;
            bool mono;
        };

        inline constexpr TemplateFieldSpec CardFields[] = {
            {"Cardholder name", false, false},
            {"Card number", true, true},
            {"Expiry date", false, true},
            {"Security code", true, true},
            {"PIN", true, true},
        };

        inline constexpr TemplateFieldSpec WifiFields[] = {
            {"Network name", false, false},
            {"Security type", false, false},
        };

        inline constexpr TemplateFieldSpec ApiKeyFields[] = {
            {"Key ID", false, true},
        };

        inline constexpr TemplateFieldSpec IdentityFields[] = {
            {"First name", false, false},
            {"Last name", false, false},
            {"Email", false, true},
            {"Phone", false, true},
            {"Address", false, false},
            {"Date of birth", false, true},
        };

        inline constexpr TemplateFieldSpec BankAccountFields[] = {
            {"Account holder", false, false},
            {"Account number", true, true},
            {"IBAN", false, true},
            {"SWIFT/BIC", false, true},
            {"PIN", true, true},
        };

        inline constexpr TemplateFieldSpec PassportFields[] = {
            {"Full name", false, false},
            {"Passport number", true, true},
            {"Country", false, false},
            {"Issue date", false, true},
            {"Expiry date", false, true},
        };

        inline constexpr TemplateFieldSpec ServerFields[] = {
            {"Hostname", false, true},
            {"Port", false, true},
        };

        inline constexpr TemplateFieldSpec SoftwareLicenceFields[] = {
            {"Licensed to", false, false},
            {"Licence key", true, true},
            {"Version", false, true},
        };

        inline const QString MaskedSecret = QStringLiteral("\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022");
        inline const QString MaskedCvv = QStringLiteral("\u2022\u2022\u2022");
        inline const QString MaskedPin = QStringLiteral("\u2022\u2022\u2022\u2022");
        inline const QString MaskedQuad = QStringLiteral("\u2022\u2022\u2022\u2022");

        inline bool hasRtl(QStringView text)
        {
            for (const QChar ch : text) {
                const auto dir = ch.direction();
                if (dir == QChar::DirR || dir == QChar::DirAL) {
                    return true;
                }
            }
            return false;
        }

        inline void applyLabelColor(QWidget* widget, QRgb color)
        {
            auto palette = widget->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(color));
            palette.setColor(QPalette::All, QPalette::Text, QColor(color));
            widget->setPalette(palette);
        }

        inline void copyWithFeedback(QToolButton* button, const QString& value, bool primaryTint = false)
        {
            if (value.isEmpty()) {
                return;
            }
            Clipboard::instance()->setText(value);
            if (!button) {
                return;
            }
            const auto colors = current();
            button->setIcon(icons()->icon("dialog-ok", true, QColor(colors.accent)));
            QPointer<QToolButton> guard(button);
            QTimer::singleShot(1400, button, [guard, primaryTint] {
                if (guard) {
                    const auto c = current();
                    guard->setIcon(
                        icons()->icon("attributes-copy", true, QColor(primaryTint ? c.textPrimary : c.textSecondary)));
                }
            });
        }

        class AdaptiveStack final : public QStackedWidget
        {
        public:
            explicit AdaptiveStack(QWidget* parent = nullptr)
                : QStackedWidget(parent)
            {
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
            }

            QSize sizeHint() const override
            {
                return currentWidget() ? currentWidget()->sizeHint() : QStackedWidget::sizeHint();
            }

            QSize minimumSizeHint() const override
            {
                return currentWidget() ? currentWidget()->minimumSizeHint() : QStackedWidget::minimumSizeHint();
            }
        };

        inline QString stripCardSpacesIfNumeric(const QString& raw)
        {
            QString digits;
            digits.reserve(raw.size());
            for (const QChar ch : raw) {
                if (ch.isDigit()) {
                    digits.append(ch);
                } else if (ch.isSpace() || ch == QLatin1Char('-')) {
                    continue;
                } else {
                    return raw.trimmed();
                }
            }
            return digits.isEmpty() ? raw.trimmed() : digits;
        }

        inline QString networkFromTitle(const QString& titleHint)
        {
            const auto lower = titleHint.toCaseFolded();
            if (lower.contains(QStringLiteral("amex")) || lower.contains(QStringLiteral("american express"))) {
                return QStringLiteral("AMEX");
            }
            if (lower.contains(QStringLiteral("mastercard")) || lower.contains(QStringLiteral("master card"))) {
                return QStringLiteral("MASTERCARD");
            }
            if (lower.contains(QStringLiteral("visa"))) {
                return QStringLiteral("VISA");
            }
            if (lower.contains(QStringLiteral("discover"))) {
                return QStringLiteral("DISCOVER");
            }
            if (lower.contains(QStringLiteral("mada"))) {
                return QStringLiteral("MADA");
            }
            if (lower.contains(QStringLiteral("meeza"))) {
                return QStringLiteral("MEEZA");
            }
            return {};
        }

        inline QString resolvedAttribute(const Entry* entry, const char* key)
        {
            if (!entry || !entry->attributes()) {
                return {};
            }
            const auto k = QString::fromLatin1(key);
            if (!entry->attributes()->contains(k)) {
                return {};
            }
            return entry->resolveMultiplePlaceholders(entry->attributes()->value(k));
        }

        inline QString escapeEnvDoubleQuoted(const QString& secret)
        {
            QString out;
            out.reserve(secret.size() + 4);
            for (const QChar ch : secret) {
                if (ch == QLatin1Char('\\') || ch == QLatin1Char('"')) {
                    out.append(QLatin1Char('\\'));
                }
                out.append(ch);
            }
            return out;
        }

        template <size_t N>
        inline QStringList keysFromSpecs(const TemplateFieldSpec (&specs)[N])
        {
            QStringList out;
            out.reserve(static_cast<int>(N));
            for (const auto& spec : specs) {
                out.append(QString::fromLatin1(spec.key));
            }
            return out;
        }

        inline QList<TemplateFieldSpec> templateSpecsForType(const QString& typeId)
        {
            auto toList = [](const auto& arr) {
                QList<TemplateFieldSpec> list;
                list.reserve(static_cast<int>(std::size(arr)));
                for (const auto& item : arr) {
                    list.append(item);
                }
                return list;
            };
            if (typeId == QLatin1String("identity")) {
                return toList(IdentityFields);
            }
            if (typeId == QLatin1String("bank-account")) {
                return toList(BankAccountFields);
            }
            if (typeId == QLatin1String("passport")) {
                return toList(PassportFields);
            }
            if (typeId == QLatin1String("server")) {
                return toList(ServerFields);
            }
            if (typeId == QLatin1String("software-licence")) {
                return toList(SoftwareLicenceFields);
            }
            return {};
        }

        inline void polishIconButton(QToolButton* button)
        {
            button->setAutoRaise(true);
            button->setFocusPolicy(Qt::TabFocus);
            button->setFixedSize(Metrics::s(28), Metrics::s(28));
            button->setIconSize(Metrics::size(16, 16));
        }

        inline void polishActionChip(QToolButton* button)
        {
            button->setProperty("qaflShellButton", true);
            button->setProperty("qaflFilterChip", true);
            button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            button->setFocusPolicy(Qt::TabFocus);
            button->setMinimumHeight(Metrics::s(30));
            button->setIconSize(Metrics::size(15, 15));
            Type::apply(button, Type::controlLabelRegular);
        }

        inline QString normalizeWifiSecurity(const QString& securityType, bool hasPassword)
        {
            const auto trimmed = securityType.trimmed();
            const auto upper = trimmed.toUpper();
            if (upper.isEmpty()) {
                return hasPassword ? QStringLiteral("WPA") : QStringLiteral("nopass");
            }
            if (upper == QStringLiteral("NONE") || upper == QStringLiteral("OPEN")
                || upper == QStringLiteral("NOPASS")) {
                return QStringLiteral("nopass");
            }
            if (upper.contains(QStringLiteral("WEP"))) {
                return QStringLiteral("WEP");
            }
            if (upper == QStringLiteral("SAE")) {
                return QStringLiteral("SAE");
            }
            if (upper.contains(QStringLiteral("WPA"))) {
                return QStringLiteral("WPA");
            }
            return escapeWifiField(trimmed);
        }
    } // namespace detail

    using namespace detail;

    // -------------------------------------------------------------------------
    // Internal helper widgets
    // -------------------------------------------------------------------------

    class VisualHost::SurfaceCard final : public QFrame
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
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            painter.setBrush(QColor(colors.bgElevated));
            painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
            painter.drawRoundedRect(
                QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(10.0), Metrics::sf(10.0));
        }
    };

    class VisualHost::HairlineDivider final : public QWidget
    {
    public:
        explicit HairlineDivider(QWidget* parent)
            : QWidget(parent)
        {
            setFixedHeight(1);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.fillRect(rect(), QColor(current().borderSubtle));
        }
    };

    class VisualHost::PillBadge final : public QLabel
    {
    public:
        enum class Tone
        {
            Accent,
            Warning,
            Danger,
        };

        explicit PillBadge(QWidget* parent)
            : QLabel(parent)
        {
            setTextFormat(Qt::PlainText);
            setAlignment(Qt::AlignCenter);
            setContentsMargins(Metrics::margins(9, 3));
            setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
            Type::apply(this, Type::captionStrong);
            applyPalette();
        }

        void setTone(Tone tone)
        {
            m_tone = tone;
            applyPalette();
            update();
        }

        void applyPalette()
        {
            const auto colors = current();
            const QRgb fg = m_tone == Tone::Danger ? colors.danger
                                                   : (m_tone == Tone::Warning ? colors.warning : colors.accentSubtleText);
            applyLabelColor(this, fg);
        }

    protected:
        void paintEvent(QPaintEvent* event) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            const QRgb bg = m_tone == Tone::Danger ? colors.bannerDanger
                                                   : (m_tone == Tone::Warning ? colors.bannerWarning : colors.accentSubtle);
            const QRgb border = m_tone == Tone::Danger ? colors.danger
                                                       : (m_tone == Tone::Warning ? colors.warning : colors.borderSubtle);
            painter.setBrush(QColor(bg));
            painter.setPen(isHighContrast() ? QPen(QColor(border), 1.0) : QPen(Qt::NoPen));
            const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
            painter.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);
            QLabel::paintEvent(event);
        }

    private:
        Tone m_tone = Tone::Accent;
    };

    class VisualHost::PaymentCardVisual final : public QWidget
    {
    public:
        explicit PaymentCardVisual(QWidget* parent)
            : QWidget(parent)
        {
            setObjectName(QStringLiteral("qaflPaymentCardVisual"));
            setAccessibleName(QCoreApplication::translate("Qafl::TypeCards", "Payment card preview"));
            setMinimumHeight(Metrics::s(188));
            setMaximumWidth(Metrics::s(420));
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }

        void setCardData(const QString& network,
                         const QString& displayNumber,
                         const QString& holder,
                         const QString& expiry,
                         const QString& displayCvv)
        {
            m_network = network;
            m_displayNumber = displayNumber;
            m_holder = holder;
            m_expiry = expiry;
            m_displayCvv = displayCvv;
            update();
        }

        void clear()
        {
            m_network.clear();
            m_displayNumber.clear();
            m_holder.clear();
            m_expiry.clear();
            m_displayCvv.clear();
            update();
        }

        QString displayNumber() const
        {
            return m_displayNumber;
        }

        QString displayCvv() const
        {
            return m_displayCvv;
        }

        QString network() const
        {
            return m_network;
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);

            const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
            constexpr qreal Radius = 18.0;
            QPainterPath clip;
            clip.addRoundedRect(bounds, Radius, Radius);

            // Deep teal-obsidian gradient from centralized payment card tokens
            const auto cardTokens = paymentCardTokens(isDark(), isHighContrast());
            QLinearGradient grad(bounds.topLeft(), bounds.bottomRight());
            grad.setColorAt(0.0, QColor(cardTokens.gradStart));
            grad.setColorAt(0.55, QColor(cardTokens.gradMid));
            grad.setColorAt(1.0, QColor(cardTokens.gradEnd));

            painter.save();
            painter.setClipPath(clip);
            painter.fillRect(bounds, grad);

            // Subtle corner ambient sheen
            const QPointF glowCenter = isRightToLeft() ? QPointF(bounds.left() + 24.0, bounds.top() + 24.0)
                                                       : QPointF(bounds.right() - 24.0, bounds.top() + 24.0);
            QRadialGradient glow(glowCenter, 130.0);
            QColor glowStart(cardTokens.glow);
            glowStart.setAlpha(cardTokens.glowAlpha);
            QColor glowEnd(cardTokens.glow);
            glowEnd.setAlpha(0);
            glow.setColorAt(0.0, glowStart);
            glow.setColorAt(1.0, glowEnd);
            painter.fillRect(bounds, glow);
            painter.restore();

            const auto colors = current();
            painter.setBrush(Qt::NoBrush);
            QColor borderColor(isHighContrast() ? colors.borderStrong : cardTokens.border);
            if (!isHighContrast()) {
                borderColor.setAlpha(cardTokens.borderAlpha);
            }
            painter.setPen(QPen(borderColor, isHighContrast() ? 1.5 : 1.0));
            painter.drawRoundedRect(bounds, Radius, Radius);

            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            const auto leadingAlign = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter);
            const auto trailingAlign = QStyle::visualAlignment(layoutDirection(), Qt::AlignTrailing | Qt::AlignVCenter);

            // Metallic EMV chip
            const QRect chipRect = visual(QRect(Metrics::s(22), Metrics::s(20), Metrics::s(38), Metrics::s(28)));
            QLinearGradient chipGrad(chipRect.topLeft(), chipRect.bottomRight());
            chipGrad.setColorAt(0.0, QColor(cardTokens.chipStart));
            chipGrad.setColorAt(1.0, QColor(cardTokens.chipEnd));
            QColor chipOutline(cardTokens.chipLine);
            chipOutline.setAlpha(110);
            painter.setPen(QPen(chipOutline, 1.0));
            painter.setBrush(chipGrad);
            painter.drawRoundedRect(
                QRectF(chipRect), Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
            painter.setBrush(Qt::NoBrush);
            QColor chipGroove(cardTokens.chipLine);
            chipGroove.setAlpha(95);
            painter.setPen(QPen(chipGroove, 0.9));
            painter.drawLine(chipRect.left() + 12, chipRect.top() + 2, chipRect.left() + 12, chipRect.bottom() - 2);
            painter.drawLine(chipRect.right() - 12, chipRect.top() + 2, chipRect.right() - 12, chipRect.bottom() - 2);
            painter.drawLine(chipRect.left() + 2, chipRect.center().y(), chipRect.right() - 2, chipRect.center().y());

            // Network badge
            const QColor inkPrimary(cardTokens.inkPrimary);
            QColor inkMuted(cardTokens.inkMuted);
            inkMuted.setAlpha(cardTokens.inkMutedAlpha);
            if (!m_network.isEmpty()) {
                painter.setFont(Type::keycapMono());
                painter.setPen(inkPrimary);
                const QRect netRect =
                    visual(QRect(Metrics::s(76), Metrics::s(20), qMax(60, width() - 98), Metrics::s(28)));
                painter.drawText(netRect, trailingAlign | Qt::TextSingleLine, m_network);
            }

            // Card number (always LTR sequence, aligned to leading edge)
            if (!m_displayNumber.isEmpty()) {
                painter.setFont(Type::verificationCode());
                painter.setPen(inkPrimary);
                const QRect numRect =
                    visual(QRect(Metrics::s(22), Metrics::s(74), qMax(80, width() - 44), Metrics::s(34)));
                const QString elided = painter.fontMetrics().elidedText(m_displayNumber, Qt::ElideRight, numRect.width());
                painter.drawText(numRect, leadingAlign | Qt::TextSingleLine, elided);
            }

            // Footer strip: Cardholder | Expires | CVV
            const int innerW = qMax(140, width() - 44);
            const int cvvW = 52;
            const int expW = 74;
            const int holderW = qMax(60, innerW - cvvW - expW - 24);
            const int capY = 128;
            const int valY = 146;

            const QRect holderCap = visual(QRect(Metrics::s(22), capY, holderW, Metrics::s(16)));
            const QRect holderVal = visual(QRect(Metrics::s(22), valY, holderW, Metrics::s(24)));
            const QRect expCap = visual(QRect(22 + holderW + 12, capY, expW, Metrics::s(16)));
            const QRect expVal = visual(QRect(22 + holderW + 12, valY, expW, Metrics::s(24)));
            const QRect cvvCap = visual(QRect(22 + holderW + 12 + expW + 12, capY, cvvW, Metrics::s(16)));
            const QRect cvvVal = visual(QRect(22 + holderW + 12 + expW + 12, valY, cvvW, Metrics::s(24)));

            painter.setFont(Type::captionStrong());
            painter.setPen(inkMuted);
            painter.drawText(holderCap, leadingAlign | Qt::TextSingleLine, QCoreApplication::translate("Qafl::TypeCards", "CARDHOLDER"));
            painter.drawText(expCap, leadingAlign | Qt::TextSingleLine, QCoreApplication::translate("Qafl::TypeCards", "EXPIRES"));
            painter.drawText(cvvCap, leadingAlign | Qt::TextSingleLine, QCoreApplication::translate("Qafl::TypeCards", "CVV"));

            painter.setPen(inkPrimary);
            painter.setFont(Type::bodyStrong());
            const QString holderText = m_holder.isEmpty() ? QStringLiteral("\u2014") : m_holder;
            painter.drawText(holderVal,
                             leadingAlign | Qt::TextSingleLine,
                             painter.fontMetrics().elidedText(holderText, Qt::ElideRight, holderVal.width()));

            painter.setFont(Type::fieldValueMono());
            const QString expText = m_expiry.isEmpty() ? QStringLiteral("\u2014") : m_expiry;
            painter.drawText(expVal,
                             leadingAlign | Qt::TextSingleLine,
                             painter.fontMetrics().elidedText(expText, Qt::ElideRight, expVal.width()));
            painter.drawText(cvvVal,
                             leadingAlign | Qt::TextSingleLine,
                             painter.fontMetrics().elidedText(m_displayCvv, Qt::ElideRight, cvvVal.width()));
        }

    private:
        QString m_network;
        QString m_displayNumber;
        QString m_holder;
        QString m_expiry;
        QString m_displayCvv;
    };

    class VisualHost::QrPlate final : public QFrame
    {
    public:
        explicit QrPlate(QWidget* parent)
            : QFrame(parent)
        {
            setObjectName(QStringLiteral("qaflWifiQrPlate"));
            setFrameShape(QFrame::NoFrame);
            setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto colors = current();
            painter.setBrush(QColor(colors.logoPlate));
            painter.setPen(QPen(QColor(colors.borderStrong), 1.0));
            painter.drawRoundedRect(
                QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(12.0), Metrics::sf(12.0));
        }
    };

    class VisualHost::FieldRow final : public QWidget
    {
    public:
        FieldRow(const QString& labelText,
                 bool isProtected,
                 bool mono,
                 bool syntaxColorWhenRevealed,
                 const QString& objectPrefix,
                 QWidget* parent)
            : QWidget(parent)
            , m_protected(isProtected)
            , m_mono(mono)
            , m_syntaxColor(syntaxColorWhenRevealed)
            , m_maskText(MaskedSecret)
        {
            if (!objectPrefix.isEmpty()) {
                setObjectName(objectPrefix + QStringLiteral("Row"));
            }
            setMinimumHeight(Metrics::s(44));

            auto* rowLayout = new QHBoxLayout(this);
            rowLayout->setContentsMargins(Metrics::margins(16, 7));
            rowLayout->setSpacing(Metrics::s(Metrics::Space3));

            auto* col = new QVBoxLayout;
            col->setContentsMargins(0, 0, 0, 0);
            col->setSpacing(Metrics::s(2));

            m_title = new QLabel(labelText, this);
            m_title->setTextFormat(Qt::PlainText);
            Type::apply(m_title, Type::fieldLabel);
            col->addWidget(m_title);

            m_value = new QLabel(this);
            if (!objectPrefix.isEmpty()) {
                m_value->setObjectName(objectPrefix + QStringLiteral("Value"));
            }
            m_value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            m_value->setWordWrap(!mono);
            Type::apply(m_value, mono ? Type::fieldValueMono : Type::fieldValue);
            if (mono) {
                m_value->setLayoutDirection(Qt::LeftToRight);
            }
            col->addWidget(m_value);

            auto* actions = new QHBoxLayout;
            actions->setContentsMargins(0, 0, 0, 0);
            actions->setSpacing(Metrics::s(Metrics::Space1));

            if (m_protected) {
                m_toggle = new QToolButton(this);
                if (!objectPrefix.isEmpty()) {
                    m_toggle->setObjectName(objectPrefix + QStringLiteral("Toggle"));
                }
                polishIconButton(m_toggle);
                m_toggle->setCheckable(true);
                m_toggle->setChecked(false);
                m_toggle->setIcon(icons()->onOffIcon("password-show", false));
                m_toggle->setToolTip(QCoreApplication::translate("Qafl::TypeCards", "Show %1").arg(labelText));
                m_toggle->setAccessibleName(QCoreApplication::translate("Qafl::TypeCards", "Show %1").arg(labelText));
                actions->addWidget(m_toggle, 0, Qt::AlignVCenter);
                connect(m_toggle, &QToolButton::toggled, this, [this, labelText](bool checked) {
                    m_revealed = checked;
                    m_toggle->setIcon(icons()->onOffIcon("password-show", checked));
                    const auto tip = checked ? QCoreApplication::translate("Qafl::TypeCards", "Hide %1").arg(labelText) : QCoreApplication::translate("Qafl::TypeCards", "Show %1").arg(labelText);
                    m_toggle->setToolTip(tip);
                    m_toggle->setAccessibleName(tip);
                    refreshDisplay();
                    if (m_onRevealChanged) {
                        m_onRevealChanged(checked);
                    }
                });
            }

            m_copy = new QToolButton(this);
            if (!objectPrefix.isEmpty()) {
                m_copy->setObjectName(objectPrefix + QStringLiteral("Copy"));
            }
            polishIconButton(m_copy);
            m_copy->setToolTip(QCoreApplication::translate("Qafl::TypeCards", "Copy %1").arg(labelText));
            m_copy->setAccessibleName(QCoreApplication::translate("Qafl::TypeCards", "Copy %1").arg(labelText));
            actions->addWidget(m_copy, 0, Qt::AlignVCenter);
            connect(m_copy, &QToolButton::clicked, this, [this] {
                const QString payload = m_copyTransform ? m_copyTransform(m_rawValue) : m_rawValue;
                copyWithFeedback(m_copy, payload);
            });

            rowLayout->addLayout(col, 1);
            rowLayout->addLayout(actions);
            applyColors();
        }

        void setMaskText(const QString& maskText)
        {
            m_maskText = maskText;
        }

        void setDisplayFormatter(std::function<QString(const QString&, bool)> formatter)
        {
            m_displayFormatter = std::move(formatter);
        }

        void setCopyTransform(std::function<QString(const QString&)> transform)
        {
            m_copyTransform = std::move(transform);
        }

        void setOnRevealChanged(std::function<void(bool)> callback)
        {
            m_onRevealChanged = std::move(callback);
        }

        void setValue(const QString& rawValue)
        {
            m_rawValue = rawValue;
            m_revealed = false;
            if (m_toggle) {
                const QSignalBlocker blocker(m_toggle);
                m_toggle->setChecked(false);
                m_toggle->setIcon(icons()->onOffIcon("password-show", false));
                m_toggle->setVisible(!m_rawValue.isEmpty());
            }
            m_copy->setVisible(!m_rawValue.isEmpty());
            refreshDisplay();
        }

        void clearSecret()
        {
            m_rawValue.clear();
            m_revealed = false;
            if (m_toggle) {
                const QSignalBlocker blocker(m_toggle);
                m_toggle->setChecked(false);
                m_toggle->setIcon(icons()->onOffIcon("password-show", false));
            }
            m_value->setTextFormat(Qt::PlainText);
            m_value->clear();
        }

        bool isRevealed() const
        {
            return m_revealed;
        }

        void refreshDisplay()
        {
            if (m_rawValue.isEmpty()) {
                m_value->setTextFormat(Qt::PlainText);
                m_value->clear();
                return;
            }
            if (m_displayFormatter) {
                m_value->setTextFormat(Qt::PlainText);
                m_value->setText(m_displayFormatter(m_rawValue, !m_protected || m_revealed));
            } else if (m_protected && !m_revealed) {
                m_value->setTextFormat(Qt::PlainText);
                m_value->setText(m_maskText);
            } else if (m_syntaxColor) {
                m_value->setTextFormat(Qt::RichText);
                m_value->setText(formatSyntaxPasswordHtml(m_rawValue));
            } else {
                m_value->setTextFormat(Qt::PlainText);
                m_value->setText(m_rawValue);
            }

            if (!m_mono) {
                m_value->setLayoutDirection(hasRtl(m_rawValue) ? Qt::RightToLeft : Qt::LeftToRight);
            }
        }

        void applyColors()
        {
            const auto colors = current();
            applyLabelColor(m_title, colors.textSecondary);
            applyLabelColor(m_value, colors.textPrimary);
            m_copy->setIcon(icons()->icon("attributes-copy", true, QColor(colors.textSecondary)));
            if (m_toggle) {
                m_toggle->setIcon(icons()->onOffIcon("password-show", m_revealed));
            }
            if (m_syntaxColor && m_revealed && !m_rawValue.isEmpty()) {
                refreshDisplay();
            }
        }

    private:
        const bool m_protected;
        const bool m_mono;
        const bool m_syntaxColor;
        QString m_maskText;
        QString m_rawValue;
        bool m_revealed = false;
        QLabel* m_title = nullptr;
        QLabel* m_value = nullptr;
        QToolButton* m_toggle = nullptr;
        QToolButton* m_copy = nullptr;
        std::function<QString(const QString&, bool)> m_displayFormatter;
        std::function<QString(const QString&)> m_copyTransform;
        std::function<void(bool)> m_onRevealChanged;
    };
} // namespace Qafl::TypeCards
