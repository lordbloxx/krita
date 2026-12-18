/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KIS_EX_DISCORD_PRESENCE_H
#define KIS_EX_DISCORD_PRESENCE_H

#include <QByteArray>
#include <QJsonObject>
#include <QtEndian>

// Discord's desktop IPC frame: unsigned little-endian opcode and payload length.
namespace KisExDiscordProtocol {
inline QByteArray frame(quint32 opcode, const QByteArray &payload)
{
    QByteArray result(8, '\0');
    qToLittleEndian<quint32>(opcode, reinterpret_cast<uchar *>(result.data()));
    qToLittleEndian<quint32>(quint32(payload.size()), reinterpret_cast<uchar *>(result.data() + 4));
    result.append(payload);
    return result;
}
inline QJsonObject handshake()
{
    return {{QStringLiteral("v"), 1},
            {QStringLiteral("client_id"), QStringLiteral("1583592950804512930")}};
}
inline QJsonObject activity(const QString &mode, qint64 started)
{
    return {
        {QStringLiteral("details"), mode},
        {QStringLiteral("state"), QStringLiteral("Drawing and 2D animation")},
        {QStringLiteral("timestamps"), QJsonObject{{QStringLiteral("start"), double(started)}}},
        {QStringLiteral("assets"), QJsonObject{
            {QStringLiteral("large_image"), QStringLiteral("kritaex")},
            {QStringLiteral("large_text"), QStringLiteral("KritaEX")}}}
    };
}
}
#endif
