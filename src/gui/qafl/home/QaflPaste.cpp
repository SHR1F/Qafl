/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/home/QaflPaste.h"

#include "gui/UrlTools.h"

#include <QRegularExpression>
#include <QStringList>
#include <QUrl>

#include <algorithm>
#include <array>

namespace Qafl::Paste
{
    namespace
    {
        enum class Part
        {
            User,
            Password,
            Site,
            Service,
            Code,
            Network,
            Security,
            Number,
            Holder,
            Expiry,
            CardCode,
        };

        struct Name
        {
            Part part;
            const char* words;
        };

        // What people call each part, in English and in Arabic, with and without the article and in the
        // spellings of a quick message. The first one that fits wins, so the longer names come first.
        constexpr std::array Names{
            Name{Part::Code,
                 "(?:2fa|two[- ]?factor|authenticator|totp|otp|setup|secret)(?: setup)?(?: key| secret)"
                 "|totp|2fa|مفتاح (?:ال)?(?:إعداد|اعداد|تحقق|مصادقة)"},
            Name{Part::CardCode, "cvv2?|cvc2?|security code|رمز (?:ال)?(?:أمان|امان)"},
            Name{Part::Expiry,
                 "expiry(?: date)?|expiration(?: date)?|expires|exp|valid (?:thru|until)|(?:تاريخ "
                 ")?(?:ال)?(?:انتهاء|إنتهاء)"
                 "|تنتهي(?: في)?|صالحة حتى"},
            Name{Part::Holder, "card ?holder(?: name)?|name on (?:the )?card|(?:اسم )?حامل البطاق[ةه]"},
            Name{Part::Number, "card(?: number| no\\.?)?|رقم (?:ال)?(?:بطاق[ةه]|كارت|فيزا)"},
            Name{Part::Network,
                 "wi-?fi(?: name| network)?|network(?: name)?|ssid|(?:اسم )?(?:ال)?شبك[ةه](?: (?:ال)?واي ?فاي)?"
                 "|(?:اسم )?(?:ال)?واي ?فاي"},
            Name{Part::Security, "security type|encryption|نوع (?:ال)?(?:أمان|امان|تشفير|حماية)"},
            Name{Part::Password,
                 "(?:temporary |temp |new |initial |your )?pass ?(?:word|code|phrase)|passwd|pwd|pass|pw"
                 "|كلم[ةه] (?:ال)?(?:مرور|سر)|(?:ال)?باس ?وورد|(?:ال)?باس ?ورد|(?:ال)?باس|(?:ال)?رقم السري"},
            Name{Part::User,
                 "user ?(?:name|id)?|log ?in ?(?:name|id)|e-?mail(?: address)?|account(?: name| id)?"
                 "|member ?(?:id|number)|اسم (?:ال)?(?:مستخدم|دخول|حساب)|(?:ال)?مستخدم|(?:ال)?يوزر ?نيم|(?:ال)?يوزر"
                 "|(?:عنوان )?(?:ال)?بريد(?: (?:ال)?(?:إلكتروني|الكتروني))?|(?:ال)?(?:إيميل|ايميل)|(?:ال)?حساب"},
            Name{Part::Site,
                 "web ?(?:site|page)|site|url|link|portal|address|sign ?in(?: page| at| here)?|log ?in(?: page| at| "
                 "here)?"
                 "|(?:ال)?موقع|(?:ال)?رابط|(?:ال)?لينك|(?:ال)?عنوان|صفح[ةه] (?:ال)?(?:دخول|تسجيل)"},
            Name{Part::Service, "service|app|application|company|(?:ال)?خدم[ةه]|(?:ال)?تطبيق|(?:ال)?شرك[ةه]"},
        };

        constexpr auto Options =
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption;

        // A name, then a sign that its value follows: "Password: x", "user = x", "your password is x".
        const QRegularExpression& named()
        {
            static const QRegularExpression expression = [] {
                QStringList groups;
                for (const auto& name : Names) {
                    groups << QStringLiteral("(%1)").arg(QString::fromUtf8(name.words));
                }
                return QRegularExpression(
                    QStringLiteral("(?<![\\p{L}\\p{N}@._/-])(?:و)?(?:%1)(?![\\p{L}\\p{N}@])"
                                   "(?:\\s*(?<sign>[:=：]|->|→)|\\s+(?<soft>-|–|is|are|هي|هو)(?=\\s))\\s*")
                        .arg(groups.join(QLatin1Char('|'))),
                    Options);
            }();
            return expression;
        }

        // A name alone on its line, with or without a colon: the value is on the next one. Or a name and a
        // value with only a space between them.
        const QRegularExpression& nameFirst()
        {
            static const QRegularExpression expression = [] {
                QStringList groups;
                for (const auto& name : Names) {
                    groups << QStringLiteral("(%1)").arg(QString::fromUtf8(name.words));
                }
                return QRegularExpression(QStringLiteral("^[\\s•*\\-–]*(?:%1)(?:\\s*[:=：]?\\s*$|\\s+(?<value>\\S+)$)")
                                              .arg(groups.join(QLatin1Char('|'))),
                                          Options);
            }();
            return expression;
        }

        Part partOf(const QRegularExpressionMatch& match)
        {
            for (int i = 0; i < int(Names.size()); ++i) {
                if (match.capturedStart(i + 1) >= 0) {
                    return Names.at(size_t(i)).part;
                }
            }
            return Part::Service;
        }

        QString firstMatch(const QString& text, const QRegularExpression& expression)
        {
            const auto match = expression.match(text);
            return match.hasMatch() ? match.captured(match.lastCapturedIndex() > 0 ? 1 : 0) : QString();
        }

        const QRegularExpression& mailAddress()
        {
            static const QRegularExpression expression(
                QStringLiteral("[\\p{L}\\p{N}._%+-]+@[\\p{L}\\p{N}-]+(?:\\.[\\p{L}\\p{N}-]+)+"), Options);
            return expression;
        }

        // A web address. A bare name counts only when it stands alone, or "notes.txt" would be one.
        QString webAddress(const QString& text, bool alone)
        {
            static const QRegularExpression whole(
                QStringLiteral("(?<![\\p{L}\\p{N}@])((?:https?://|www\\.)[^\\s<>\"«»]+)"), Options);
            static const QRegularExpression bare(
                QStringLiteral(
                    "^((?:[\\p{L}\\p{N}](?:[\\p{L}\\p{N}-]*[\\p{L}\\p{N}])?\\.)+\\p{L}{2,}(?::\\d+)?(?:/\\S*)?)$"),
                Options);
            auto address = firstMatch(text, whole);
            if (address.isEmpty() && alone) {
                address = firstMatch(text.trimmed(), bare);
            }
            while (!address.isEmpty() && QStringLiteral(".,;:!?)]}'،؛؟").contains(address.back())) {
                address.chop(1);
            }
            if (address.isEmpty()) {
                return {};
            }
            if (!address.contains(QLatin1String("://"))) {
                address.prepend(QLatin1String("https://"));
            }
            const QUrl parsed(address, QUrl::StrictMode);
            return parsed.isValid() && parsed.host().contains(QLatin1Char('.')) ? address : QString();
        }

        // Quotes around a value, and the comma or the bar before the next one, are the message's, not the value's.
        QString bared(QString value)
        {
            static const QRegularExpression after(QStringLiteral("[\\s,;|،؛]+(?:and(?: your| the)?|و)?\\s*$"), Options);
            value = value.trimmed();
            value.remove(after);
            static const std::array<QPair<QChar, QChar>, 6> quotes{
                {{u'"', u'"'}, {u'\'', u'\''}, {u'`', u'`'}, {u'“', u'”'}, {u'«', u'»'}, {u'<', u'>'}}};
            for (const auto& [open, close] : quotes) {
                if (value.size() > 2 && value.front() == open && value.back() == close) {
                    return value.sliced(1, value.size() - 2);
                }
            }
            return value;
        }

        // In a running sentence the value is one word, and the sentence's full stop is not part of it.
        QString firstWord(const QString& value)
        {
            auto word = value.section(QRegularExpression(QStringLiteral("\\s")), 0, 0, QString::SectionSkipEmpty);
            while (word.size() > 1 && QStringLiteral(".,;،؛").contains(word.back())) {
                word.chop(1);
            }
            return bared(word);
        }

        // Letters and something else, and not too short: what a password looks like without a name in front.
        bool looksSecret(const QString& word)
        {
            static const QRegularExpression letter(QStringLiteral("\\p{L}"), Options);
            static const QRegularExpression other(QStringLiteral("[^\\p{L}]"), Options);
            return word.size() >= 6 && !word.contains(QLatin1Char(' ')) && word.contains(letter) && word.contains(other)
                   && !mailAddress().match(word).hasMatch() && webAddress(word, true).isEmpty();
        }

        bool isSetupKey(const QString& value)
        {
            static const QRegularExpression base32(QStringLiteral("^[A-Z2-7]{16,}=*$"),
                                                   QRegularExpression::CaseInsensitiveOption);
            auto key = value;
            key.remove(QLatin1Char(' ')).remove(QLatin1Char('-'));
            return base32.match(key).hasMatch();
        }

        // The digits of a payment card: 13 to 19 of them, with the check digit all cards have.
        QString cardDigits(const QString& text)
        {
            static const QRegularExpression run(QStringLiteral("(?<![\\d-])(\\d(?:[ -]?\\d){12,18})(?![\\d-])"));
            const auto adds = [](const QString& digits) {
                int sum = 0;
                for (qsizetype i = 0; i < digits.size(); ++i) {
                    int digit = digits.at(digits.size() - 1 - i).digitValue();
                    if (i % 2 == 1) {
                        digit = digit * 2 > 9 ? digit * 2 - 9 : digit * 2;
                    }
                    sum += digit;
                }
                return sum % 10 == 0 && digits.count(digits.front()) != digits.size();
            };
            // "4111 1111 1111 1111 08/29": the date's digits are not the card's.
            auto written = firstMatch(text, run);
            while (!written.isEmpty()) {
                auto digits = written;
                digits.remove(QLatin1Char(' ')).remove(QLatin1Char('-'));
                if (digits.size() < 13) {
                    break;
                }
                if (adds(digits)) {
                    return digits;
                }
                written.truncate(
                    std::max(written.lastIndexOf(QLatin1Char(' ')), written.lastIndexOf(QLatin1Char('-'))));
            }
            return {};
        }

        QString cardDate(const QString& text)
        {
            static const QRegularExpression date(
                QStringLiteral("(?<!\\d)(0?[1-9]|1[0-2])\\s?[/-]\\s?(20\\d\\d|\\d\\d)(?!\\d|\\s?[/-])"));
            const auto match = date.match(text);
            return match.hasMatch() ? QStringLiteral("%1/%2")
                                          .arg(match.captured(1), 2, QLatin1Char('0'))
                                          .arg(match.captured(2).right(2))
                                    : QString();
        }

        // What a phone reads from a network's QR code: WIFI:T:WPA;S:name;P:password;;
        bool readNetworkCode(QString& text, Sorted& found)
        {
            static const QRegularExpression whole(QStringLiteral("WIFI:((?:[^;\\\\]|\\\\.|;(?!;))*);;"), Options);
            const auto match = whole.match(text);
            if (!match.hasMatch()) {
                return false;
            }
            static const QRegularExpression field(QStringLiteral("(?:^|;)([TSPH]):((?:\\\\.|[^;\\\\])*)"), Options);
            static const QRegularExpression escaped(QStringLiteral("\\\\(.)"));
            auto fields = field.globalMatch(match.captured(1));
            while (fields.hasNext()) {
                const auto one = fields.next();
                auto value = one.captured(2);
                value.replace(escaped, QStringLiteral("\\1"));
                switch (one.captured(1).at(0).toUpper().unicode()) {
                case 'S':
                    found.network = value;
                    break;
                case 'P':
                    found.password = value;
                    break;
                case 'T':
                    found.security = value;
                    break;
                default:
                    break;
                }
            }
            text.remove(match.capturedStart(), match.capturedLength());
            return !found.network.isEmpty();
        }

        class Reader
        {
        public:
            explicit Reader(QString text)
            {
                // Marks that nobody sees turn a copied password into another one.
                static const QRegularExpression unseen(QStringLiteral(
                    "[\\x{200B}\\x{200E}\\x{200F}\\x{202A}-\\x{202E}\\x{2066}-\\x{2069}\\x{061C}\\x{FEFF}]"));
                static const QRegularExpression breaks(QStringLiteral("\\r\\n|[\\r\\x{2028}\\x{2029}\\x{0085}]"));
                text.remove(unseen).replace(breaks, QStringLiteral("\n")).replace(QChar::Nbsp, QLatin1Char(' '));
                static const QRegularExpression setup(QStringLiteral("otpauth://\\S+"), Options);
                if (const auto match = setup.match(text); match.hasMatch()) {
                    m_found.code = match.captured();
                    text.remove(match.capturedStart(), match.capturedLength());
                }
                readNetworkCode(text, m_found);
                for (const auto& line : text.split(QLatin1Char('\n'))) {
                    if (const auto trimmed = line.trimmed(); !trimmed.isEmpty()) {
                        m_lines << trimmed;
                    }
                }
            }

            Sorted read()
            {
                const auto written = m_lines.size();
                for (qsizetype i = 0; i < m_lines.size(); ++i) {
                    if (!readNames(m_lines.at(i))) {
                        i += readNameFirst(i);
                    }
                }
                readTheRest();
                m_found.rest = m_rest.join(QLatin1Char('\n'));
                finish(written);
                return m_found;
            }

        private:
            // Every name in the line, each with what stands before the next one.
            bool readNames(const QString& line)
            {
                QList<QRegularExpressionMatch> names;
                auto matches = named().globalMatch(line);
                while (matches.hasNext()) {
                    const auto match = matches.next();
                    // A password may look like a name itself: "password: pass:word".
                    const bool inPassword = !names.isEmpty() && partOf(names.constLast()) == Part::Password
                                            && names.constLast().capturedEnd() == match.capturedStart()
                                            && !match.captured().back().isSpace();
                    if (!inPassword) {
                        names << match;
                    }
                }
                if (names.isEmpty() || names.constFirst().capturedEnd() >= line.size()) {
                    return false;
                }
                bool any = false;
                const auto before = line.left(names.constFirst().capturedStart());
                const bool sentence = names.size() > 1 || !names.constFirst().captured(QStringLiteral("soft")).isEmpty()
                                      || before.contains(QRegularExpression(QStringLiteral("\\p{L}"), Options));
                for (qsizetype i = 0; i < names.size(); ++i) {
                    const auto from = names.at(i).capturedEnd();
                    const auto to = i + 1 < names.size() ? names.at(i + 1).capturedStart() : line.size();
                    any |= take(partOf(names.at(i)), line.sliced(from, to - from), sentence);
                }
                if (!any) {
                    return false;
                }
                static const QRegularExpression word(QStringLiteral("\\p{L}{2,}\\s+\\p{L}"), Options);
                if (word.match(before).hasMatch()) {
                    m_rest << before.trimmed();
                }
                return true;
            }

            // How many more lines were read.
            int readNameFirst(qsizetype index)
            {
                const auto& line = m_lines.at(index);
                const auto match = nameFirst().match(line);
                if (match.hasMatch()) {
                    const auto part = partOf(match);
                    const auto value = match.captured(QStringLiteral("value"));
                    if (!value.isEmpty()) {
                        static const QRegularExpression plain(QStringLiteral("^\\p{L}+$"), Options);
                        if (!plain.match(value).hasMatch() && take(part, value, true)) {
                            return 0;
                        }
                    } else if (index + 1 < m_lines.size() && !named().match(m_lines.at(index + 1)).hasMatch()
                               && !nameFirst().match(m_lines.at(index + 1)).hasMatch()
                               && take(part, m_lines.at(index + 1), false)) {
                        return 1;
                    }
                }
                m_rest << line;
                return 0;
            }

            bool take(Part part, const QString& written, bool sentence)
            {
                const auto value = sentence ? firstWord(written) : bared(written);
                if (value.isEmpty()) {
                    return false;
                }
                const auto keep = [](QString& place, const QString& what) {
                    if (what.isEmpty() || !place.isEmpty()) {
                        return false;
                    }
                    place = what;
                    return true;
                };
                switch (part) {
                case Part::User:
                    if (const auto address = webAddress(value, false); !address.isEmpty()) {
                        return keep(m_found.url, address);
                    }
                    if (const auto mail = firstMatch(value, mailAddress()); !mail.isEmpty()) {
                        return keep(m_found.username, mail);
                    }
                    return keep(m_found.username, value);
                case Part::Password: {
                    // "abc123 (change it after the first login)"
                    static const QRegularExpression aside(QStringLiteral("\\s+\\([^)]*\\)$"));
                    const auto match = aside.match(value);
                    if (match.hasMatch()) {
                        m_rest << match.captured().trimmed();
                    }
                    return keep(m_found.password, match.hasMatch() ? value.left(match.capturedStart()) : value);
                }
                case Part::Site:
                    return keep(m_found.url, webAddress(value.section(QLatin1Char(' '), 0, 0), true));
                case Part::Service:
                    return keep(m_found.title, sentence ? QString() : value);
                case Part::Code:
                    return keep(m_found.code, isSetupKey(bared(written)) ? bared(written) : QString());
                case Part::Network:
                    return keep(m_found.network, sentence ? value : bared(written));
                case Part::Security:
                    return keep(m_found.security, value);
                case Part::Number:
                    return keep(m_found.cardNumber, cardDigits(written));
                case Part::Holder:
                    return keep(m_found.cardHolder, bared(written));
                case Part::Expiry:
                    return keep(m_found.expiry, cardDate(written));
                case Part::CardCode: {
                    static const QRegularExpression digits(QStringLiteral("^\\d{3,4}$"));
                    return keep(m_found.securityCode, digits.match(value).hasMatch() ? value : QString());
                }
                }
                return false;
            }

            // Parts without a name in front: an address, a mail, a card's digits, and the one word that is left.
            void readTheRest()
            {
                static const QRegularExpression pair(
                    QStringLiteral("^(\\S+@[^\\s:/|,]+|[\\p{L}\\p{N}._-]{3,})\\s*[:/|,]\\s*(\\S+)$"), Options);
                QStringList kept;
                for (const auto& line : std::as_const(m_rest)) {
                    if (const auto match = pair.match(line);
                        match.hasMatch() && m_found.username.isEmpty() && m_found.password.isEmpty()
                        && looksSecret(match.captured(2)) && webAddress(line, true).isEmpty()) {
                        m_found.username = match.captured(1);
                        m_found.password = match.captured(2);
                        continue;
                    }
                    bool alone = false;
                    if (m_found.url.isEmpty()) {
                        m_found.url = webAddress(line, true);
                        alone = !m_found.url.isEmpty() && !line.contains(QLatin1Char(' '));
                    }
                    if (m_found.username.isEmpty() && !alone) {
                        m_found.username = firstMatch(line, mailAddress());
                        alone = !m_found.username.isEmpty() && m_found.username.size() == line.size();
                    }
                    if (m_found.cardNumber.isEmpty() && !alone) {
                        m_found.cardNumber = cardDigits(line);
                        alone = !m_found.cardNumber.isEmpty();
                        if (alone && m_found.expiry.isEmpty()) {
                            m_found.expiry = cardDate(line);
                        }
                    } else if (!m_found.cardNumber.isEmpty() && m_found.expiry.isEmpty() && !alone) {
                        m_found.expiry = cardDate(line);
                        alone = !m_found.expiry.isEmpty() && line.size() <= 9;
                    }
                    // Three or four digits alone, after a card's number: the code on its back.
                    static const QRegularExpression back(QStringLiteral("^\\d{3,4}$"));
                    if (!alone && !m_found.cardNumber.isEmpty() && m_found.securityCode.isEmpty()
                        && back.match(line).hasMatch()) {
                        m_found.securityCode = line;
                        alone = true;
                    }
                    if (!alone) {
                        kept << line;
                    }
                }
                if (m_found.password.isEmpty() && !(m_found.username.isEmpty() && m_found.url.isEmpty())) {
                    const auto secret = [](const QString& line) { return looksSecret(line); };
                    if (std::count_if(kept.cbegin(), kept.cend(), secret) == 1) {
                        const auto at = std::find_if(kept.begin(), kept.end(), secret);
                        m_found.password = *at;
                        kept.erase(at);
                    }
                }
                m_rest = kept;
            }

            void finish(qsizetype written)
            {
                auto& found = m_found;
                const bool login =
                    !found.password.isEmpty() || !found.code.isEmpty()
                    || (!found.username.isEmpty() && (!found.url.isEmpty() || written > 1 || !found.title.isEmpty()))
                    || (written == 1 && mailAddress().match(found.username).hasMatch());
                if (!found.cardNumber.isEmpty() && found.password.isEmpty()) {
                    found.kind = Kind::Card;
                    nameTheHolder();
                } else if (!found.network.isEmpty() && found.username.isEmpty() && found.url.isEmpty()) {
                    found.kind = Kind::Wifi;
                    found.title = found.network;
                } else if (login || (written > 1 && !found.url.isEmpty() && found.rest.isEmpty())) {
                    found.kind = Kind::Login;
                } else if (written > 1) {
                    const auto all = m_lines.join(QLatin1Char('\n'));
                    found = {};
                    found.kind = Kind::Note;
                    found.rest = all;
                } else {
                    found = {};
                }
                if (found.kind == Kind::Login && found.title.isEmpty() && !found.url.isEmpty()) {
                    found.title = siteName(found.url);
                }
            }

            // "Sara Khalid" on a line of its own beside a card's digits is whose card it is.
            void nameTheHolder()
            {
                static const QRegularExpression person(
                    QStringLiteral("^\\p{L}[\\p{L}.'-]*(?: \\p{L}[\\p{L}.'-]*){1,3}$"), Options);
                if (!m_found.cardHolder.isEmpty() || m_rest.size() != 1
                    || !person.match(m_rest.constFirst()).hasMatch()) {
                    return;
                }
                m_found.cardHolder = m_rest.takeFirst();
                m_found.rest.clear();
            }

            Sorted m_found;
            QStringList m_lines;
            QStringList m_rest;
        };
    } // namespace

    QString siteName(const QString& url)
    {
        const auto host = QUrl(url).host();
        auto domain = host;
#if defined(KPXC_FEATURE_NETWORK) || defined(KPXC_FEATURE_BROWSER)
        if (UrlTools::isIpAddress(host)) {
            return host;
        }
        domain = UrlTools::getBaseDomainFromUrl(url);
#endif
        if (domain.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) {
            domain.remove(0, 4);
        }
        const auto name = domain.section(QLatin1Char('.'), 0, 0);
        return name.left(1).toUpper() + name.mid(1);
    }

    Sorted sort(const QString& message)
    {
        // Longer than any message with a login in it: a whole document, which belongs in a file.
        constexpr qsizetype Longest = 20000;
        return message.size() > Longest ? Sorted{} : Reader(message).read();
    }
} // namespace Qafl::Paste
