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

#include "core/Entry.h"
#include "core/EntryAttributes.h"

#include <iterator>

namespace Qafl::TypeCards
{
    namespace detail
    {
        enum class Look
        {
            Words,
            Digits, // dates, phone numbers, addresses: left to right, in the ordinary letters
            Code, // read or typed one character at a time
        };

        struct TemplateFieldSpec
        {
            const char* key;
            bool protect;
            Look look;
        };

        inline constexpr TemplateFieldSpec CardFields[] = {
            {"Card number", true, Look::Code},
            {"Expiry date", false, Look::Digits},
            {"Security code", true, Look::Code},
            {"Cardholder name", false, Look::Words},
            {"PIN", true, Look::Code},
        };

        inline constexpr TemplateFieldSpec WifiFields[] = {
            {"Network name", false, Look::Words},
            {"Security type", false, Look::Words},
        };

        inline constexpr TemplateFieldSpec ApiKeyFields[] = {
            {"Key ID", false, Look::Code},
        };

        inline constexpr TemplateFieldSpec IdentityFields[] = {
            {"First name", false, Look::Words},
            {"Last name", false, Look::Words},
            {"Email", false, Look::Digits},
            {"Phone", false, Look::Digits},
            {"Address", false, Look::Words},
            {"Date of birth", false, Look::Digits},
        };

        inline constexpr TemplateFieldSpec BankAccountFields[] = {
            {"Account holder", false, Look::Words},
            {"Account number", true, Look::Code},
            {"IBAN", false, Look::Code},
            {"SWIFT/BIC", false, Look::Code},
            {"PIN", true, Look::Code},
        };

        inline constexpr TemplateFieldSpec PassportFields[] = {
            {"Full name", false, Look::Words},
            {"Passport number", true, Look::Code},
            {"Country", false, Look::Words},
            {"Issue date", false, Look::Digits},
            {"Expiry date", false, Look::Digits},
        };

        inline constexpr TemplateFieldSpec ServerFields[] = {
            {"Hostname", false, Look::Code},
            {"Port", false, Look::Code},
        };

        inline constexpr TemplateFieldSpec SoftwareLicenceFields[] = {
            {"Licensed to", false, Look::Words},
            {"Licence key", true, Look::Code},
            {"Version", false, Look::Digits},
        };

        inline const QString MaskedSecret = QStringLiteral("\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022");
        inline const QString MaskedQuad = QStringLiteral("\u2022\u2022\u2022\u2022");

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
} // namespace Qafl::TypeCards
