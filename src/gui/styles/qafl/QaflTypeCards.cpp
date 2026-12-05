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

#include "QaflTypeCards.h"

#include "QaflNewItem.h"
#include "QaflPalette.h"
#include "QaflSettings.h"
#include "QaflType.h"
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

        struct TemplateFieldSpec
        {
            const char* key;
            bool protect;
            bool mono;
        };

        constexpr TemplateFieldSpec CardFields[] = {
            {"Cardholder name", false, false},
            {"Card number", true, true},
            {"Expiry date", false, true},
            {"Security code", true, true},
            {"PIN", true, true},
        };

        constexpr TemplateFieldSpec WifiFields[] = {
            {"Network name", false, false},
            {"Security type", false, false},
        };

        constexpr TemplateFieldSpec ApiKeyFields[] = {
            {"Key ID", false, true},
        };

        constexpr TemplateFieldSpec IdentityFields[] = {
            {"First name", false, false},
            {"Last name", false, false},
            {"Email", false, true},
            {"Phone", false, true},
            {"Address", false, false},
            {"Date of birth", false, true},
        };

        constexpr TemplateFieldSpec BankAccountFields[] = {
            {"Account holder", false, false},
            {"Account number", true, true},
            {"IBAN", false, true},
            {"SWIFT/BIC", false, true},
            {"PIN", true, true},
        };

        constexpr TemplateFieldSpec PassportFields[] = {
            {"Full name", false, false},
            {"Passport number", true, true},
            {"Country", false, false},
            {"Issue date", false, true},
            {"Expiry date", false, true},
        };

        constexpr TemplateFieldSpec ServerFields[] = {
            {"Hostname", false, true},
            {"Port", false, true},
        };

        constexpr TemplateFieldSpec SoftwareLicenceFields[] = {
            {"Licensed to", false, false},
            {"Licence key", true, true},
            {"Version", false, true},
        };

        const QString MaskedSecret = QStringLiteral("\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022");
        const QString MaskedCvv = QStringLiteral("\u2022\u2022\u2022");
        const QString MaskedPin = QStringLiteral("\u2022\u2022\u2022\u2022");
        const QString MaskedQuad = QStringLiteral("\u2022\u2022\u2022\u2022");

        bool hasRtl(QStringView text)
        {
            for (const QChar ch : text) {
                const auto dir = ch.direction();
                if (dir == QChar::DirR || dir == QChar::DirAL) {
                    return true;
                }
            }
            return false;
        }

        void applyLabelColor(QWidget* widget, QRgb color)
        {
            auto palette = widget->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(color));
            palette.setColor(QPalette::All, QPalette::Text, QColor(color));
            widget->setPalette(palette);
        }

        void copyWithFeedback(QToolButton* button, const QString& value, bool primaryTint = false)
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

        QString stripCardSpacesIfNumeric(const QString& raw)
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

        QString networkFromTitle(const QString& titleHint)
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

        QString resolvedAttribute(const Entry* entry, const char* key)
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

        QString normalizeWifiSecurity(const QString& securityType, bool hasPassword)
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

        QString escapeEnvDoubleQuoted(const QString& secret)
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
        QStringList keysFromSpecs(const TemplateFieldSpec (&specs)[N])
        {
            QStringList out;
            out.reserve(static_cast<int>(N));
            for (const auto& spec : specs) {
                out.append(QString::fromLatin1(spec.key));
            }
            return out;
        }

        QList<TemplateFieldSpec> templateSpecsForType(const QString& typeId)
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

        void polishIconButton(QToolButton* button)
        {
            button->setAutoRaise(true);
            button->setFocusPolicy(Qt::TabFocus);
            button->setFixedSize(28, 28);
            button->setIconSize({16, 16});
        }

        void polishActionChip(QToolButton* button)
        {
            button->setProperty("qaflShellButton", true);
            button->setProperty("qaflFilterChip", true);
            button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            button->setFocusPolicy(Qt::TabFocus);
            button->setMinimumHeight(30);
            button->setIconSize({15, 15});
            Type::apply(button, Type::controlLabelRegular);
        }

        class LargeTypeTile final : public QFrame
        {
        public:
            LargeTypeTile(int index, QChar ch, QWidget* parent)
                : QFrame(parent)
                , m_index(index)
                , m_ch(ch)
            {
                setFrameShape(QFrame::NoFrame);
                setFixedSize(46, 58);
                setLayoutDirection(Qt::LeftToRight);
            }

            void clearChar()
            {
                m_ch = QChar();
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const auto colors = current();
                painter.setBrush(QColor(colors.bgElevated));
                painter.setPen(QPen(QColor(colors.borderSubtle), 1.0));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);

                painter.setFont(Type::caption());
                painter.setPen(QColor(colors.textSecondary));
                painter.drawText(QRect(0, 4, width(), 16), Qt::AlignCenter, QString::number(m_index));

                if (!m_ch.isNull()) {
                    const QRgb ink = m_ch.isDigit() ? colors.pwDigit
                                                    : (m_ch.isLetter() ? colors.pwLetter : colors.pwSymbol);
                    painter.setFont(Type::title());
                    painter.setPen(QColor(ink));
                    const QString display = m_ch == QLatin1Char(' ') ? QStringLiteral("\u2423") : QString(m_ch);
                    painter.drawText(QRect(0, 18, width(), height() - 20), Qt::AlignCenter, display);
                }
            }

        private:
            int m_index = 0;
            QChar m_ch;
        };
    } // namespace

    QString formatCardNumber(const QString& raw, bool revealed)
    {
        const auto trimmed = raw.trimmed();
        if (trimmed.isEmpty()) {
            return {};
        }

        QString digits;
        bool numericOnly = true;
        for (const QChar ch : trimmed) {
            if (ch.isDigit()) {
                digits.append(ch);
            } else if (!ch.isSpace() && ch != QLatin1Char('-')) {
                numericOnly = false;
                break;
            }
        }

        if (!numericOnly || digits.isEmpty()) {
            return revealed ? trimmed
                            : QStringLiteral("%1 %1 %1 %1").arg(MaskedQuad);
        }

        if (revealed) {
            QStringList groups;
            for (int i = 0; i < digits.size(); i += 4) {
                groups.append(digits.mid(i, 4));
            }
            return groups.join(QLatin1Char(' '));
        }

        if (digits.size() <= 4) {
            return MaskedQuad;
        }

        const int maskedGroups = qMax(1, (digits.size() - 4 + 3) / 4);
        QStringList parts;
        parts.reserve(maskedGroups + 1);
        for (int i = 0; i < maskedGroups; ++i) {
            parts.append(MaskedQuad);
        }
        parts.append(digits.right(4));
        return parts.join(QLatin1Char(' '));
    }

    QString detectCardNetwork(const QString& rawNumber, bool revealed, const QString& titleHint)
    {
        if (revealed) {
            QString digits;
            for (const QChar ch : rawNumber) {
                if (ch.isDigit()) {
                    digits.append(ch);
                }
            }
            if (digits.startsWith(QLatin1Char('4'))) {
                return QStringLiteral("VISA");
            }
            if (digits.startsWith(QStringLiteral("34")) || digits.startsWith(QStringLiteral("37"))) {
                return QStringLiteral("AMEX");
            }
            if (digits.size() >= 2) {
                const int p2 = digits.left(2).toInt();
                if (p2 >= 51 && p2 <= 55) {
                    return QStringLiteral("MASTERCARD");
                }
            }
            if (digits.size() >= 4) {
                const int p4 = digits.left(4).toInt();
                if (p4 >= 2221 && p4 <= 2720) {
                    return QStringLiteral("MASTERCARD");
                }
            }
            if (digits.startsWith(QStringLiteral("6011")) || digits.startsWith(QStringLiteral("65"))) {
                return QStringLiteral("DISCOVER");
            }
            if (digits.size() >= 3) {
                const int p3 = digits.left(3).toInt();
                if (p3 >= 644 && p3 <= 649) {
                    return QStringLiteral("DISCOVER");
                }
            }
        }

        const auto fromTitle = networkFromTitle(titleHint);
        return fromTitle.isEmpty() ? QStringLiteral("CARD") : fromTitle;
    }

    QString escapeWifiField(const QString& value)
    {
        QString out;
        out.reserve(value.size() + 8);
        for (const QChar ch : value) {
            if (ch == QLatin1Char('\\') || ch == QLatin1Char(';') || ch == QLatin1Char(',')
                || ch == QLatin1Char(':') || ch == QLatin1Char('"')) {
                out.append(QLatin1Char('\\'));
            }
            out.append(ch);
        }
        return out;
    }

    QString buildWifiQrPayload(const QString& ssid, const QString& password, const QString& securityType)
    {
        const QString type = normalizeWifiSecurity(securityType, !password.isEmpty());
        return QStringLiteral("WIFI:T:%1;S:%2;P:%3;;")
            .arg(type, escapeWifiField(ssid), escapeWifiField(password));
    }

    QString buildEnvVarName(const QString& title)
    {
        QString out;
        out.reserve(title.size() + 8);
        bool prevUnderscore = true;
        for (const QChar ch : title) {
            if (ch.isLetterOrNumber() && ch.unicode() < 128) {
                out.append(ch.toUpper());
                prevUnderscore = false;
            } else if (!prevUnderscore) {
                out.append(QLatin1Char('_'));
                prevUnderscore = true;
            }
        }
        while (out.endsWith(QLatin1Char('_'))) {
            out.chop(1);
        }
        if (out.isEmpty()) {
            return QStringLiteral("API_KEY");
        }
        if (out.front().isDigit()) {
            out.prepend(QStringLiteral("API_KEY_"));
        }
        return out;
    }

    QString buildEnvSnippet(const QString& title, const QString& secret, bool masked)
    {
        const QString varName = buildEnvVarName(title);
        if (masked) {
            return QStringLiteral("%1=\"%2\"").arg(varName, MaskedSecret);
        }
        return QStringLiteral("%1=\"%2\"").arg(varName, escapeEnvDoubleQuoted(secret));
    }

    QString formatSyntaxPasswordHtml(const QString& secret)
    {
        const auto colors = current();
        const QString letterColor = QColor(colors.pwLetter).name();
        const QString digitColor = QColor(colors.pwDigit).name();
        const QString symbolColor = QColor(colors.pwSymbol).name();

        QString html;
        html.reserve(secret.size() * 36 + 32);
        html.append(QStringLiteral("<span style=\"white-space: pre-wrap;\">"));
        for (const QChar ch : secret) {
            const QString& color = ch.isDigit() ? digitColor : (ch.isLetter() ? letterColor : symbolColor);
            html.append(QStringLiteral("<span style=\"color: %1;\">%2</span>")
                            .arg(color, QString(ch).toHtmlEscaped()));
        }
        html.append(QStringLiteral("</span>"));
        return html;
    }

    QByteArray generateWifiQrSvg(const QString& payload, int dpi, int margin)
    {
        if (payload.isEmpty()) {
            return {};
        }
        const QrCode qrc(payload.toUtf8(), QrCode::Version::AUTO, QrCode::ErrorCorrectionLevel::HIGH);
        if (!qrc.isValid()) {
            return {};
        }
        QBuffer buffer;
        qrc.writeSvg(&buffer, qMax(72, dpi), qMax(0, margin));
        return buffer.data();
    }

    QStringList handledCustomAttributes(const Entry* entry)
    {
        if (!entry) {
            return {};
        }
        const QString typeId = QString::fromLatin1(NewItem::detectType(entry).id);
        if (typeId == QLatin1String("card")) {
            return keysFromSpecs(CardFields);
        }
        if (typeId == QLatin1String("wifi")) {
            return keysFromSpecs(WifiFields);
        }
        if (typeId == QLatin1String("api-key")) {
            return keysFromSpecs(ApiKeyFields);
        }
        if (typeId == QLatin1String("identity")) {
            return keysFromSpecs(IdentityFields);
        }
        if (typeId == QLatin1String("bank-account")) {
            return keysFromSpecs(BankAccountFields);
        }
        if (typeId == QLatin1String("passport")) {
            return keysFromSpecs(PassportFields);
        }
        if (typeId == QLatin1String("server")) {
            return keysFromSpecs(ServerFields);
        }
        if (typeId == QLatin1String("software-licence")) {
            return keysFromSpecs(SoftwareLicenceFields);
        }
        return {};
    }

    bool handlesPassword(const Entry* entry)
    {
        if (!entry) {
            return false;
        }
        const QString typeId = QString::fromLatin1(NewItem::detectType(entry).id);
        return typeId == QLatin1String("wifi") || typeId == QLatin1String("api-key");
    }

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
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0, 10.0);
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
            setContentsMargins(9, 3, 9, 3);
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
            setAccessibleName(Text::tr("Payment card preview"));
            setMinimumHeight(188);
            setMaximumWidth(420);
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

            // Deep teal-obsidian gradient (--bank-grad)
            QLinearGradient grad(bounds.topLeft(), bounds.bottomRight());
            if (isHighContrast()) {
                grad.setColorAt(0.0, QColor(0x0B2420));
                grad.setColorAt(0.55, QColor(0x0D1E1E));
                grad.setColorAt(1.0, QColor(0x132624));
            } else if (isDark()) {
                grad.setColorAt(0.0, QColor(0x0D352E));
                grad.setColorAt(0.52, QColor(0x102629));
                grad.setColorAt(1.0, QColor(0x1E2E2B));
            } else {
                grad.setColorAt(0.0, QColor(0x0A594C));
                grad.setColorAt(0.52, QColor(0x0D3A35));
                grad.setColorAt(1.0, QColor(0x162B2B));
            }

            painter.save();
            painter.setClipPath(clip);
            painter.fillRect(bounds, grad);

            // Subtle corner ambient sheen
            const QPointF glowCenter = isRightToLeft() ? QPointF(bounds.left() + 24.0, bounds.top() + 24.0)
                                                       : QPointF(bounds.right() - 24.0, bounds.top() + 24.0);
            QRadialGradient glow(glowCenter, 130.0);
            glow.setColorAt(0.0, QColor(44, 201, 160, isDark() ? 56 : 46));
            glow.setColorAt(1.0, QColor(44, 201, 160, 0));
            painter.fillRect(bounds, glow);
            painter.restore();

            const auto colors = current();
            painter.setBrush(Qt::NoBrush);
            painter.setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.5)
                                            : QPen(QColor(44, 201, 160, 68), 1.0));
            painter.drawRoundedRect(bounds, Radius, Radius);

            const auto visual = [this](const QRect& logical) {
                return QStyle::visualRect(layoutDirection(), rect(), logical);
            };
            const auto leadingAlign = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter);
            const auto trailingAlign = QStyle::visualAlignment(layoutDirection(), Qt::AlignTrailing | Qt::AlignVCenter);

            // Metallic EMV chip
            const QRect chipRect = visual(QRect(22, 20, 38, 28));
            QLinearGradient chipGrad(chipRect.topLeft(), chipRect.bottomRight());
            chipGrad.setColorAt(0.0, QColor(0xE7CE94));
            chipGrad.setColorAt(1.0, QColor(0xB5924A));
            painter.setPen(QPen(QColor(92, 68, 22, 110), 1.0));
            painter.setBrush(chipGrad);
            painter.drawRoundedRect(QRectF(chipRect), 6.0, 6.0);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(92, 68, 22, 95), 0.9));
            painter.drawLine(chipRect.left() + 12, chipRect.top() + 2, chipRect.left() + 12, chipRect.bottom() - 2);
            painter.drawLine(chipRect.right() - 12, chipRect.top() + 2, chipRect.right() - 12, chipRect.bottom() - 2);
            painter.drawLine(chipRect.left() + 2, chipRect.center().y(), chipRect.right() - 2, chipRect.center().y());

            // Network badge
            const QColor inkPrimary(0xF7FFFB);
            const QColor inkMuted = isHighContrast() ? QColor(0xD8EFEA) : QColor(214, 236, 231, 190);
            if (!m_network.isEmpty()) {
                painter.setFont(Type::keycapMono());
                painter.setPen(inkPrimary);
                const QRect netRect = visual(QRect(76, 20, qMax(60, width() - 98), 28));
                painter.drawText(netRect, trailingAlign | Qt::TextSingleLine, m_network);
            }

            // Card number (always LTR sequence, aligned to leading edge)
            if (!m_displayNumber.isEmpty()) {
                painter.setFont(Type::verificationCode());
                painter.setPen(inkPrimary);
                const QRect numRect = visual(QRect(22, 74, qMax(80, width() - 44), 34));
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

            const QRect holderCap = visual(QRect(22, capY, holderW, 16));
            const QRect holderVal = visual(QRect(22, valY, holderW, 24));
            const QRect expCap = visual(QRect(22 + holderW + 12, capY, expW, 16));
            const QRect expVal = visual(QRect(22 + holderW + 12, valY, expW, 24));
            const QRect cvvCap = visual(QRect(22 + holderW + 12 + expW + 12, capY, cvvW, 16));
            const QRect cvvVal = visual(QRect(22 + holderW + 12 + expW + 12, valY, cvvW, 24));

            painter.setFont(Type::captionStrong());
            painter.setPen(inkMuted);
            painter.drawText(holderCap, leadingAlign | Qt::TextSingleLine, Text::tr("CARDHOLDER"));
            painter.drawText(expCap, leadingAlign | Qt::TextSingleLine, Text::tr("EXPIRES"));
            painter.drawText(cvvCap, leadingAlign | Qt::TextSingleLine, Text::tr("CVV"));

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
            painter.setBrush(QColor(0xFFFFFF));
            painter.setPen(QPen(QColor(colors.borderStrong), 1.0));
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12.0, 12.0);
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
            setMinimumHeight(44);

            auto* rowLayout = new QHBoxLayout(this);
            rowLayout->setContentsMargins(16, 7, 16, 7);
            rowLayout->setSpacing(12);

            auto* col = new QVBoxLayout;
            col->setContentsMargins(0, 0, 0, 0);
            col->setSpacing(2);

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
            actions->setSpacing(4);

            if (m_protected) {
                m_toggle = new QToolButton(this);
                if (!objectPrefix.isEmpty()) {
                    m_toggle->setObjectName(objectPrefix + QStringLiteral("Toggle"));
                }
                polishIconButton(m_toggle);
                m_toggle->setCheckable(true);
                m_toggle->setChecked(false);
                m_toggle->setIcon(icons()->onOffIcon("password-show", false));
                m_toggle->setToolTip(Text::tr("Show %1").arg(labelText));
                m_toggle->setAccessibleName(Text::tr("Show %1").arg(labelText));
                actions->addWidget(m_toggle, 0, Qt::AlignVCenter);
                connect(m_toggle, &QToolButton::toggled, this, [this, labelText](bool checked) {
                    m_revealed = checked;
                    m_toggle->setIcon(icons()->onOffIcon("password-show", checked));
                    const auto tip = checked ? Text::tr("Hide %1").arg(labelText) : Text::tr("Show %1").arg(labelText);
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
            m_copy->setToolTip(Text::tr("Copy %1").arg(labelText));
            m_copy->setAccessibleName(Text::tr("Copy %1").arg(labelText));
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

    // -------------------------------------------------------------------------
    // VisualHost
    // -------------------------------------------------------------------------

    VisualHost::VisualHost(QWidget* parent)
        : QWidget(parent)
        , m_stack(new AdaptiveStack(this))
    {
        setObjectName(QStringLiteral("qaflTypeCardsHost"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 10);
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
        layout->setSpacing(12);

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
        pageLayout->setSpacing(10);

        m_wifiSurface = new SurfaceCard(m_wifiPage);
        auto* surfaceLayout = new QVBoxLayout(m_wifiSurface);
        surfaceLayout->setContentsMargins(0, 0, 0, 0);
        surfaceLayout->setSpacing(0);

        // SSID + security badge header row
        auto* headerWrap = new QWidget(m_wifiSurface);
        auto* headerLayout = new QHBoxLayout(headerWrap);
        headerLayout->setContentsMargins(16, 10, 16, 10);
        headerLayout->setSpacing(10);

        auto* ssidCol = new QVBoxLayout;
        ssidCol->setContentsMargins(0, 0, 0, 0);
        ssidCol->setSpacing(2);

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
        passLayout->setContentsMargins(16, 8, 16, 8);
        passLayout->setSpacing(10);

        auto* passCol = new QVBoxLayout;
        passCol->setContentsMargins(0, 0, 0, 0);
        passCol->setSpacing(2);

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
        actionsLayout->setContentsMargins(16, 10, 16, 10);
        actionsLayout->setSpacing(8);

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
        m_wifiLargeType->setText(Text::tr("Large type"));
        m_wifiLargeType->setAccessibleName(Text::tr("Large type"));
        connect(m_wifiLargeType, &QToolButton::clicked, this, &VisualHost::openWifiLargeType);
        actionsLayout->addWidget(m_wifiLargeType);
        actionsLayout->addStretch(1);

        surfaceLayout->addWidget(actionsWrap);
        pageLayout->addWidget(m_wifiSurface);

        // Offline QR plate (hidden until user clicks "Show QR code")
        m_wifiQrPlate = new QrPlate(m_wifiPage);
        auto* plateLayout = new QVBoxLayout(m_wifiQrPlate);
        plateLayout->setContentsMargins(14, 14, 14, 10);
        plateLayout->setSpacing(8);

        // Dedicated fixed square container so SquareSvgWidget::resizeEvent stays within bounds
        auto* qrCanvas = new QWidget(m_wifiQrPlate);
        qrCanvas->setFixedSize(168, 168);
        m_wifiQrWidget = new SquareSvgWidget(qrCanvas);
        m_wifiQrWidget->setObjectName(QStringLiteral("qaflWifiQrWidget"));
        m_wifiQrWidget->setGeometry(0, 0, 168, 168);
        plateLayout->addWidget(qrCanvas, 0, Qt::AlignHCenter);

        m_wifiQrCaption = new QLabel(Text::tr("Scan to join \u00b7 offline"), m_wifiQrPlate);
        m_wifiQrCaption->setObjectName(QStringLiteral("qaflWifiQrCaption"));
        m_wifiQrCaption->setTextFormat(Qt::PlainText);
        m_wifiQrCaption->setAlignment(Qt::AlignCenter);
        Type::apply(m_wifiQrCaption, Type::captionStrong);
        applyLabelColor(m_wifiQrCaption, 0x1B1814);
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
        m_apiHeaderRow->setMinimumHeight(44);
        auto* headerLayout = new QHBoxLayout(m_apiHeaderRow);
        headerLayout->setContentsMargins(16, 8, 16, 8);
        headerLayout->setSpacing(10);

        auto* keyCol = new QVBoxLayout;
        keyCol->setContentsMargins(0, 0, 0, 0);
        keyCol->setSpacing(2);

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
        m_apiEnvRow->setMinimumHeight(44);
        auto* envLayout = new QHBoxLayout(m_apiEnvRow);
        envLayout->setContentsMargins(16, 8, 16, 8);
        envLayout->setSpacing(10);

        auto* envCol = new QVBoxLayout;
        envCol->setContentsMargins(0, 0, 0, 0);
        envCol->setSpacing(2);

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
            for (auto* child : m_largeTypeDialog->findChildren<QWidget*>()) {
                if (auto* tile = dynamic_cast<LargeTypeTile*>(child)) {
                    tile->clearChar();
                }
            }
            m_largeTypeDialog->close();
            m_largeTypeDialog->deleteLater();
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
        if (m_largeTypeDialog) {
            m_largeTypeDialog->close();
            m_largeTypeDialog->deleteLater();
        }

        auto* dialog = new QDialog(window());
        dialog->setObjectName(QStringLiteral("qaflLargeTypeDialog"));
        dialog->setWindowTitle(Text::tr("Large type"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        m_largeTypeDialog = dialog;

        auto* layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(20, 18, 20, 16);
        layout->setSpacing(12);

        auto* heading = new QLabel(m_wifiSsid.isEmpty() ? Text::tr("Wi-Fi passphrase") : m_wifiSsid, dialog);
        heading->setTextFormat(Qt::PlainText);
        Type::apply(heading, Type::subtitle);
        applyLabelColor(heading, current().textPrimary);
        layout->addWidget(heading);

        auto* gridHost = new QWidget(dialog);
        auto* grid = new QGridLayout(gridHost);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(6);
        constexpr int Columns = 10;
        for (int i = 0; i < m_wifiPassword.size(); ++i) {
            auto* tile = new LargeTypeTile(i + 1, m_wifiPassword.at(i), gridHost);
            grid->addWidget(tile, i / Columns, i % Columns);
        }
        layout->addWidget(gridHost);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
        layout->addWidget(buttons);

        connect(dialog, &QDialog::finished, dialog, [dialog] {
            for (auto* child : dialog->findChildren<QWidget*>()) {
                if (auto* tile = dynamic_cast<LargeTypeTile*>(child)) {
                    tile->clearChar();
                }
            }
        });

        dialog->show();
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
