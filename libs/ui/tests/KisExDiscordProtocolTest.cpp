/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "../KisExDiscordProtocol.h"
#include <QJsonDocument>
#include <QtTest>

class KisExDiscordProtocolTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void framing()
    {
        const QByteArray payload("abc");
        QCOMPARE(KisExDiscordProtocol::frame(1, payload).toHex(), QByteArray("0100000003000000616263"));
    }

    void handshakeUsesPublicApplicationId()
    {
        const QJsonObject object = KisExDiscordProtocol::handshake();
        QCOMPARE(object.size(), 2);
        QCOMPARE(object.value(QStringLiteral("v")).toInt(), 1);
        QCOMPARE(object.value(QStringLiteral("client_id")).toString(), QStringLiteral("1583592950804512930"));
    }

    void activityContainsOnlyWorkspaceAndTime()
    {
        const QJsonObject object = KisExDiscordProtocol::activity(QStringLiteral("Drawing an illustration"), 12345);
        QCOMPARE(object.size(), 4);
        QCOMPARE(object.value(QStringLiteral("details")).toString(), QStringLiteral("Drawing an illustration"));
        QCOMPARE(object.value(QStringLiteral("timestamps")).toObject().value(QStringLiteral("start")).toInt(), 12345);
        QCOMPARE(object.value(QStringLiteral("assets")).toObject().value(QStringLiteral("large_image")).toString(),
                 QStringLiteral("kritaex"));
    }
};
QTEST_GUILESS_MAIN(KisExDiscordProtocolTest)
#include "KisExDiscordProtocolTest.moc"
