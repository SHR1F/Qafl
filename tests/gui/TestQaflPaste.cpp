/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A pasted message and what Qafl reads in it. Every login here is made up.

#include "gui/qafl/home/QaflPaste.h"

#include <QElapsedTimer>
#include <QTest>

using namespace Qafl::Paste;

Q_DECLARE_METATYPE(Qafl::Paste::Kind)

class TestQaflPaste : public QObject
{
    Q_OBJECT

private slots:
    void logins_data()
    {
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("username");
        QTest::addColumn<QString>("password");
        QTest::addColumn<QString>("rest");

        const auto row = [](const char* name,
                            const char* message,
                            const char* url,
                            const char* user,
                            const char* password,
                            const char* rest = "") {
            QTest::newRow(name) << QString::fromUtf8(message) << QString::fromUtf8(url) << QString::fromUtf8(user)
                                << QString::fromUtf8(password) << QString::fromUtf8(rest);
        };
        row("each on its line",
            "Website: https://cedar.example/login\nUsername: sara.k\nPassword: Tr!p-4Kx9",
            "https://cedar.example/login",
            "sara.k",
            "Tr!p-4Kx9");
        row("windows line ends",
            "Site: cedar.example\r\nUser: sara\r\nPass: abc\r\n",
            "https://cedar.example",
            "sara",
            "abc");
        row("line separators of a chat",
            "User: sara\u2028Password: abc123\u2028www.cedar.example",
            "https://www.cedar.example",
            "sara",
            "abc123");
        row("in one line",
            "user: sara password: abc123 site: cedar.example",
            "https://cedar.example",
            "sara",
            "abc123");
        row("in one line with commas",
            "Email: sara@noor.example, Password: abc-123, Link: https://cedar.example/a?b=c",
            "https://cedar.example/a?b=c",
            "sara@noor.example",
            "abc-123");
        row("a sentence", "Your username is sara and your password is Tr!p4.", "", "sara", "Tr!p4");
        row("a mail",
            "Hi Sara,\nWelcome to the team.\nSign in at https://portal.cedar.example.\nEmail: sara@noor.example\n"
            "Temporary password: \"kestrel 48 lantern\"\nSee you Monday",
            "https://portal.cedar.example",
            "sara@noor.example",
            "kestrel 48 lantern",
            "Hi Sara,\nWelcome to the team.\nSee you Monday");
        row("a passphrase", "username: sara\npassword: river lantern 48 maple", "", "sara", "river lantern 48 maple");
        row("the value on the next line",
            "Email\nsara@noor.example\nPassword\nTr!p-4Kx9",
            "",
            "sara@noor.example",
            "Tr!p-4Kx9");
        row("only a space between", "username sara.k1\npassword Tr!p-4Kx9", "", "sara.k1", "Tr!p-4Kx9");
        row("without names",
            "https://cedar.example\nsara@noor.example\nTr!p-4Kx9",
            "https://cedar.example",
            "sara@noor.example",
            "Tr!p-4Kx9");
        row("a pair", "sara@noor.example:Tr!p-4Kx9", "", "sara@noor.example", "Tr!p-4Kx9");
        row("a pair with a slash", "cedar.example\nsara / Tr!p-4Kx9", "https://cedar.example", "sara", "Tr!p-4Kx9");
        row("words after the password",
            "user: sara\npassword: Tr!p-4Kx9 (change it after the first login)",
            "",
            "sara",
            "Tr!p-4Kx9",
            "(change it after the first login)");
        row("signs in the password", "user: sara\npassword: a:b=c;d,e|f", "", "sara", "a:b=c;d,e|f");
        row("a password that names itself", "user: sara\npassword: pass:word", "", "sara", "pass:word");
        row("two names for the person",
            "Username: sara\nEmail: sara@noor.example\nPassword: Tr!p-4Kx9",
            "",
            "sara",
            "Tr!p-4Kx9",
            "Email: sara@noor.example");
        row("a heading",
            "Login\nEmail: sara@noor.example\nPassword: Tr!p-4Kx9",
            "",
            "sara@noor.example",
            "Tr!p-4Kx9",
            "Login");
        row("a name with a dot",
            "Site: cedar.example\nUsername: sara.khalid\nPassword: Tr!p-4Kx9",
            "https://cedar.example",
            "sara.khalid",
            "Tr!p-4Kx9");
        row("a list",
            "- Username: sara\n- Password: Tr!p-4Kx9\n- URL: cedar.example",
            "https://cedar.example",
            "sara",
            "Tr!p-4Kx9");
        row("marks nobody sees", "Password: \u200ETr!p-4Kx9\u200F\nUser:\u00A0sara", "", "sara", "Tr!p-4Kx9");
        row("Arabic",
            "الموقع: https://cedar.example\nاسم المستخدم: sara.k\nكلمة المرور: Tr!p-4Kx9",
            "https://cedar.example",
            "sara.k",
            "Tr!p-4Kx9");
        row("Egyptian",
            "اللينك cedar.example\nاليوزر sara1\nالباسورد Tr!p-4Kx9",
            "https://cedar.example",
            "sara1",
            "Tr!p-4Kx9");
        row("an Arabic sentence",
            "الايميل: sara@noor.example وكلمة السر: Tr!p-4Kx9",
            "",
            "sara@noor.example",
            "Tr!p-4Kx9");
        row("an Arabic username", "اسم المستخدم: سارة\nكلمة السر: قمر-٤٨-بحر", "", "سارة", "قمر-٤٨-بحر");
        row("only a mail", "sara@noor.example", "", "sara@noor.example", "");
        row("only a password", "password: Tr!p-4Kx9", "", "", "Tr!p-4Kx9");
    }

    void logins()
    {
        QFETCH(QString, message);
        const auto found = sort(message);
        QCOMPARE(int(found.kind), int(Kind::Login));
        QTEST(found.url, "url");
        QTEST(found.username, "username");
        QTEST(found.password, "password");
        QTEST(found.rest, "rest");
    }

    void titles()
    {
        QCOMPARE(sort("Service: Cedar Health\nUser: sara\nPassword: a1b2c3").title, QStringLiteral("Cedar Health"));
        QCOMPARE(sort("https://accounts.cedar.co.uk/login\nUser: sara").title, QStringLiteral("Cedar"));
        QCOMPARE(siteName("https://www.cedar.com"), QStringLiteral("Cedar"));
        QCOMPARE(siteName("https://cedar.example"), QStringLiteral("Cedar"));
        QCOMPARE(siteName("https://192.168.1.1/admin"), QStringLiteral("192.168.1.1"));
    }

    void codes()
    {
        const auto address = QStringLiteral("otpauth://totp/Cedar:sara?secret=JBSWY3DPEHPK3PXPJBSW&issuer=Cedar");
        auto found = sort("User: sara\n" + address);
        QCOMPARE(int(found.kind), int(Kind::Login));
        QCOMPARE(found.code, address);
        QCOMPARE(found.username, QStringLiteral("sara"));
        found = sort("User: sara\nSetup key: jbsw y3dp ehpk 3pxp jbsw");
        QCOMPARE(found.code, QStringLiteral("jbsw y3dp ehpk 3pxp jbsw"));
        // The six digits of the moment are not a key.
        found = sort("User: sara\nPassword: a1b2c3\nOTP: 123456");
        QVERIFY(found.code.isEmpty());
        QCOMPARE(found.rest, QStringLiteral("OTP: 123456"));
    }

    void networks()
    {
        auto found = sort("Wi-Fi: Lotus Guest\nPassword: tea with mint");
        QCOMPARE(int(found.kind), int(Kind::Wifi));
        QCOMPARE(found.network, QStringLiteral("Lotus Guest"));
        QCOMPARE(found.password, QStringLiteral("tea with mint"));
        QCOMPARE(found.title, QStringLiteral("Lotus Guest"));
        found = sort(QStringLiteral("الشبكة: بيت اللوتس\nالباسورد: shay-2026"));
        QCOMPARE(int(found.kind), int(Kind::Wifi));
        QCOMPARE(found.network, QStringLiteral("بيت اللوتس"));
        QCOMPARE(found.password, QStringLiteral("shay-2026"));
        found = sort("WIFI:T:WPA;S:Lotus\\; Guest;P:tea\\:mint;;");
        QCOMPARE(int(found.kind), int(Kind::Wifi));
        QCOMPARE(found.network, QStringLiteral("Lotus; Guest"));
        QCOMPARE(found.password, QStringLiteral("tea:mint"));
        QCOMPARE(found.security, QStringLiteral("WPA"));
        QVERIFY(found.rest.isEmpty());
    }

    void cards()
    {
        auto found = sort("Name on card: Sara Khalid\nCard number: 4111 1111 1111 1111\nExpires: 8/29\nCVV: 123");
        QCOMPARE(int(found.kind), int(Kind::Card));
        QCOMPARE(found.cardNumber, QStringLiteral("4111111111111111"));
        QCOMPARE(found.cardHolder, QStringLiteral("Sara Khalid"));
        QCOMPARE(found.expiry, QStringLiteral("08/29"));
        QCOMPARE(found.securityCode, QStringLiteral("123"));
        found = sort("4111-1111-1111-1111 08/2029");
        QCOMPARE(int(found.kind), int(Kind::Card));
        QCOMPARE(found.expiry, QStringLiteral("08/29"));
        found = sort(QStringLiteral("رقم البطاقة: 4111111111111111\nتاريخ الانتهاء: 08/29"));
        QCOMPARE(int(found.kind), int(Kind::Card));
        QCOMPARE(found.expiry, QStringLiteral("08/29"));
        found = sort("Sara Khalid\n4111 1111 1111 1111\n08/29\n123");
        QCOMPARE(found.cardHolder, QStringLiteral("Sara Khalid"));
        QCOMPARE(found.expiry, QStringLiteral("08/29"));
        QCOMPARE(found.securityCode, QStringLiteral("123"));
        QVERIFY(found.rest.isEmpty());
        // One digit off, so it is a number and not a card.
        QCOMPARE(int(sort("4111 1111 1111 1112").kind), int(Kind::Nothing));
    }

    void nothingIsLost()
    {
        const auto found = sort("Gate code for the garage\nRing twice, then wait");
        QCOMPARE(int(found.kind), int(Kind::Note));
        QCOMPARE(found.rest, QStringLiteral("Gate code for the garage\nRing twice, then wait"));
    }

    // What people type while they look for a type or a site is not a message.
    void typing_data()
    {
        QTest::addColumn<QString>("text");
        for (const auto* text : {"",
                                 "card",
                                 "login",
                                 "wifi",
                                 "password",
                                 "Wi-Fi",
                                 "cedar.example",
                                 "https://cedar.example",
                                 "بطاقة",
                                 "كلمة مرور",
                                 "secure note",
                                 "api key",
                                 "user",
                                 "4111",
                                 "notes.txt",
                                 "password manager",
                                 "bank account"}) {
            QTest::newRow(text) << QString::fromUtf8(text);
        }
    }

    void typing()
    {
        QFETCH(QString, text);
        QCOMPARE(int(sort(text).kind), int(Kind::Nothing));
    }

    void longAndStrangeTextIsQuick()
    {
        const auto texts = {QString(19000, QLatin1Char('a')),
                            QStringLiteral("a-").repeated(9000),
                            QStringLiteral("1 ").repeated(9000),
                            QStringLiteral("password ").repeated(2000),
                            QStringLiteral("a.").repeated(9000),
                            QStringLiteral("user: ").repeated(3000),
                            QStringLiteral("a@").repeated(9000),
                            QStringLiteral("WIFI:").repeated(3000),
                            QStringLiteral("(").repeated(9000) + QStringLiteral("\npassword: x ("),
                            QStringLiteral("x\n").repeated(9000)};
        for (const auto& text : texts) {
            QElapsedTimer clock;
            clock.start();
            sort(text);
            QVERIFY2(clock.elapsed() < 400,
                     qPrintable(QStringLiteral("%1 ms: %2").arg(clock.elapsed()).arg(text.left(12))));
        }
    }
};

QTEST_GUILESS_MAIN(TestQaflPaste)
#include "TestQaflPaste.moc"
