/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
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

#include "proxy/MessageStream.h"

#include <QTest>

class TestQaflProxy : public QObject
{
    Q_OBJECT

private slots:
    void testOneByOne();
    void testTogether();
    void testInParts();
};

void TestQaflProxy::testOneByOne()
{
    MessageStream stream;
    const QByteArray first = R"({"action":"a"})";
    const QByteArray second = R"({"action":"b"})";
    QCOMPARE(stream.add(first), QList<QByteArray>{first});
    QVERIFY(stream.add({}).isEmpty());
    QCOMPARE(stream.add(second), QList<QByteArray>{second});
}

void TestQaflProxy::testTogether()
{
    MessageStream stream;
    const QList<QByteArray> both{R"({"action":"database-unlocked"})", R"({"a":{"b":[{}]}})"};
    QCOMPARE(stream.add(both.join("\n")), both);
}

void TestQaflProxy::testInParts()
{
    const QByteArray message = R"({"error":"a } b \" { c \\","message":")" + QByteArray(70000, 'x') + R"("})";
    for (const int part : {1, 7, 4096}) {
        MessageStream stream;
        QList<QByteArray> messages;
        const QByteArray both = message + message;
        for (int i = 0; i < both.size(); i += part) {
            messages += stream.add(both.mid(i, part));
        }
        QCOMPARE(messages, (QList<QByteArray>{message, message}));
    }
}

QTEST_GUILESS_MAIN(TestQaflProxy)
#include "TestQaflProxy.moc"
