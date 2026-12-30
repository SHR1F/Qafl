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

#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "gui/DatabaseWidget.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "qrcode/QrCode.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSvgRenderer>
#include <QSvgWidget>
#include <QVBoxLayout>

namespace Qafl::TypeCards
{
    using namespace detail;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::TypeCards)
        };

        QString typeIdOf(const Entry* entry)
        {
            return entry ? QString::fromLatin1(NewItem::detectType(entry).id) : QString();
        }

        // A phone camera reads a dark code on a light plate, also in the dark theme.
        class CodePlate final : public QWidget
        {
        public:
            using QWidget::QWidget;

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(Qt::white);
                painter.drawRoundedRect(rect(), Metrics::sf(16.0), Metrics::sf(16.0));
            }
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
        const auto typeId = typeIdOf(entry);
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

    QList<ValueRow::Value> valuesOf(const Entry* entry, bool afterPassword)
    {
        QList<ValueRow::Value> values;
        const auto type = typeIdOf(entry);
        if (type.isEmpty()) {
            return values;
        }
        const auto* attributes = entry->attributes();
        const auto add = [&](const TemplateFieldSpec& spec) {
            const auto text = resolvedAttribute(entry, spec.key);
            if (text.isEmpty()) {
                return;
            }
            ValueRow::Value value;
            // The saved name is the key; the words on screen are the editor's.
            value.name = QCoreApplication::translate("Qafl::Edit::Card", spec.key);
            value.text = text;
            value.mono = spec.look == Look::Code;
            value.leftToRight = spec.look != Look::Words;
            value.secret = spec.protect || (attributes && attributes->isProtected(QString::fromLatin1(spec.key)));
            value.objectName = QStringLiteral("qaflField") + QString::fromLatin1(spec.key).remove(QLatin1Char(' '));
            if (type == QLatin1String("card") && QLatin1String(spec.key) == QLatin1String("Card number")) {
                // The last four digits tell cards apart and give nothing away.
                value.display = [](const QString& number, bool revealed) { return formatCardNumber(number, revealed); };
                value.copied = [](const QString& number) { return stripCardSpacesIfNumeric(number); };
            }
            values.append(value);
        };
        const auto addAll = [&](const auto& specs) {
            for (const auto& spec : specs) {
                add(spec);
            }
        };
        if (afterPassword) {
            if (type == QLatin1String("wifi")) {
                add(WifiFields[1]);
            } else if (type == QLatin1String("api-key") && !entry->password().isEmpty()) {
                ValueRow::Value line;
                line.name = Text::tr("Line for an .env file");
                line.text = entry->resolveMultiplePlaceholders(entry->password());
                line.mono = true;
                line.objectName = QStringLiteral("qaflFieldEnvLine");
                const auto title = entry->resolveMultiplePlaceholders(entry->title());
                line.display = [title](const QString&, bool) { return buildEnvSnippet(title, {}, true); };
                line.copied = [title](const QString& secret) { return buildEnvSnippet(title, secret); };
                values.append(line);
            }
            return values;
        }
        if (type == QLatin1String("card")) {
            addAll(CardFields);
        } else if (type == QLatin1String("wifi")) {
            add(WifiFields[0]);
        } else if (type == QLatin1String("api-key")) {
            addAll(ApiKeyFields);
        } else if (type == QLatin1String("identity")) {
            addAll(IdentityFields);
        } else if (type == QLatin1String("bank-account")) {
            addAll(BankAccountFields);
        } else if (type == QLatin1String("passport")) {
            addAll(PassportFields);
        } else if (type == QLatin1String("server")) {
            addAll(ServerFields);
        } else if (type == QLatin1String("software-licence")) {
            addAll(SoftwareLicenceFields);
        }
        return values;
    }

    QString kindLine(const Entry* entry)
    {
        if (!entry) {
            return {};
        }
        const auto& type = NewItem::detectType(entry);
        const auto name = NewItem::typeName(type);
        if (QLatin1String(type.id) == QLatin1String("card")) {
            // The network is printed on the card, so it is no secret.
            const auto network = detectCardNetwork(
                resolvedAttribute(entry, "Card number"), true, entry->resolveMultiplePlaceholders(entry->title()));
            if (network != QLatin1String("CARD")) {
                return name + QStringLiteral(" · ") + network;
            }
        }
        return name;
    }

    bool isWifi(const Entry* entry)
    {
        return typeIdOf(entry) == QLatin1String("wifi");
    }

    QDialog* showWifiCode(QWidget* parent, const Entry* entry, DatabaseWidget* database)
    {
        if (!isWifi(entry)) {
            return nullptr;
        }
        auto network = resolvedAttribute(entry, "Network name");
        if (network.isEmpty()) {
            network = entry->resolveMultiplePlaceholders(entry->title());
        }
        const auto svg = generateWifiQrSvg(buildWifiQrPayload(network,
                                                              entry->resolveMultiplePlaceholders(entry->password()),
                                                              resolvedAttribute(entry, "Security type")));
        if (network.isEmpty() || svg.isEmpty()) {
            return nullptr;
        }
        auto* window =
            new SmallWindow(parent, Text::tr("Point a phone camera here"), SmallWindow::Width::Narrow);
        window->setObjectName(QStringLiteral("qaflWifiCode"));
        window->setAttribute(Qt::WA_DeleteOnClose);
        auto* plate = new CodePlate(window);
        auto* inside = new QVBoxLayout(plate);
        inside->setContentsMargins(Metrics::margins(10, 10));
        auto* picture = new QSvgWidget(plate);
        picture->setObjectName(QStringLiteral("qaflWifiCodePicture"));
        picture->setFixedSize(Metrics::size(240, 240));
        picture->load(svg);
        picture->renderer()->setAspectRatioMode(Qt::KeepAspectRatio);
        inside->addWidget(picture, 0, Qt::AlignHCenter);
        window->body()->addWidget(plate);
        window->addText(
            Text::tr("Joins %1. The code holds the network password.").arg(QChar(0x2068) + network + QChar(0x2069)));
        QObject::connect(window->addButton(Text::tr("Close")), &QPushButton::clicked, window, &QDialog::reject);
        window->closeWith(database);
        window->open();
        return window;
    }
} // namespace Qafl::TypeCards
