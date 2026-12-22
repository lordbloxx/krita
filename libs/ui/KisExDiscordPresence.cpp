// SPDX-License-Identifier: GPL-2.0-or-later
#include "KisExDiscordPresence.h"

#include <QCoreApplication>
#include <QByteArray>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>
#include <QUuid>
#include <QtEndian>

namespace {
#ifdef Q_OS_WIN
class Presence final : public QObject
{
public:
    explicit Presence(QObject *parent) : QObject(parent)
    {
        m_retry.setSingleShot(true);
        connect(&m_retry, &QTimer::timeout, this, [this] { tryConnect(); });
        m_deadline.setSingleShot(true);
        connect(&m_deadline, &QTimer::timeout, this, [this] {
            m_socket.abort();
            scheduleRetry();
        });
        connect(&m_socket, &QLocalSocket::connected, this, [this] {
            if (!m_enabled) { m_socket.abort(); return; }
            m_buffer.clear();
            send(0, QJsonObject{{QStringLiteral("v"), 1},
                                {QStringLiteral("client_id"), QStringLiteral("1583592950804512930")}});
        });
        connect(&m_socket, &QLocalSocket::readyRead, this, [this] { receive(); });
        connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
            m_ready = false;
            m_deadline.stop();
            scheduleRetry();
        });
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
        connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
            m_ready = false;
            m_deadline.stop();
            scheduleRetry();
        });
#else
        connect(&m_socket, QOverload<QLocalSocket::LocalSocketError>::of(&QLocalSocket::error),
                this, [this](QLocalSocket::LocalSocketError) {
            m_ready = false;
            m_deadline.stop();
            scheduleRetry();
        });
#endif
    }

    void update(bool enabled, bool hasDocument, bool animation)
    {
        const QString state = !hasDocument ? QStringLiteral("Project gallery")
            : animation ? QStringLiteral("Animating") : QStringLiteral("Drawing");
        const bool changed = state != m_state;
        m_state = state;
        if (!enabled) {
            m_enabled = false;
            m_retry.stop();
            m_deadline.stop();
            if (m_ready) setActivity(QJsonValue(QJsonValue::Null));
            m_ready = false;
            m_socket.disconnectFromServer();
            return;
        }
        if (!m_enabled) {
            m_enabled = true;
            m_start = QDateTime::currentSecsSinceEpoch();
            m_pipe = 0;
        }
        if (m_ready && changed) publish();
        if (!m_ready && !m_retry.isActive() && m_socket.state() == QLocalSocket::UnconnectedState) tryConnect();
    }

private:
    void tryConnect()
    {
        if (!m_enabled || m_socket.state() != QLocalSocket::UnconnectedState) return;
        m_buffer.clear();
        m_ready = false;
        // QLocalSocket resolves the bare name to a Windows named pipe.
        m_deadline.start(3000);
        m_socket.connectToServer(QStringLiteral("discord-ipc-%1").arg(m_pipe));
    }
    void scheduleRetry()
    {
        if (!m_enabled || m_retry.isActive()) return;
        m_pipe = (m_pipe + 1) % 10;
        m_retry.start(m_pipe == 0 ? 15000 : 300);
    }
    void sendBytes(quint32 opcode, const QByteArray &body)
    {
        if (m_socket.state() != QLocalSocket::ConnectedState) return;
        QByteArray frame(8, '\0');
        qToLittleEndian<quint32>(opcode, reinterpret_cast<uchar *>(frame.data()));
        qToLittleEndian<quint32>(quint32(body.size()), reinterpret_cast<uchar *>(frame.data() + 4));
        frame.append(body);
        m_socket.write(frame);
    }
    void send(quint32 opcode, const QJsonObject &payload)
    {
        sendBytes(opcode, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    }
    void receive()
    {
        m_buffer.append(m_socket.readAll());
        // Bound untrusted local input, including a malformed or partial frame.
        constexpr quint32 maxBody = 256 * 1024;
        if (m_buffer.size() > int(maxBody) + 8) { m_socket.abort(); return; }
        while (m_buffer.size() >= 8) {
            const auto *data = reinterpret_cast<const uchar *>(m_buffer.constData());
            const quint32 opcode = qFromLittleEndian<quint32>(data);
            const quint32 size = qFromLittleEndian<quint32>(data + 4);
            if (size > maxBody) { m_socket.abort(); return; }
            if (m_buffer.size() < int(size) + 8) return;
            const QByteArray body = m_buffer.mid(8, int(size));
            m_buffer.remove(0, int(size) + 8);
            if (opcode == 2) { m_socket.abort(); return; }
            if (opcode == 3) { sendBytes(4, body); continue; }
            if (opcode != 1) continue;
            const QJsonObject msg = QJsonDocument::fromJson(body).object();
            if (m_enabled && msg.value(QStringLiteral("evt")).toString() == QStringLiteral("READY")) {
                m_deadline.stop();
                m_ready = true;
                publish();
            }
        }
    }
    void setActivity(const QJsonValue &activity)
    {
        send(1, QJsonObject{
            {QStringLiteral("cmd"), QStringLiteral("SET_ACTIVITY")},
            {QStringLiteral("args"), QJsonObject{
                {QStringLiteral("pid"), double(QCoreApplication::applicationPid())},
                {QStringLiteral("activity"), activity}}},
            {QStringLiteral("nonce"), QUuid::createUuid().toString(QUuid::WithoutBraces)}});
    }
    void publish()
    {
        setActivity(QJsonObject{
            {QStringLiteral("details"), QStringLiteral("KritaEX 0.7")},
            {QStringLiteral("state"), m_state},
            {QStringLiteral("timestamps"), QJsonObject{{QStringLiteral("start"), double(m_start)}}}});
    }

    QLocalSocket m_socket;
    QTimer m_retry;
    QTimer m_deadline;
    QByteArray m_buffer;
    QString m_state;
    qint64 m_start = 0;
    int m_pipe = 0;
    bool m_enabled = false;
    bool m_ready = false;
};
#endif
} // namespace

void updateKisExDiscordPresence(bool enabled, bool hasDocument, bool animation)
{
#ifdef Q_OS_WIN
    static QPointer<Presence> presence;
    if (!presence && enabled) presence = new Presence(QCoreApplication::instance());
    if (presence) presence->update(enabled, hasDocument, animation);
#else
    Q_UNUSED(enabled);
    Q_UNUSED(hasDocument);
    Q_UNUSED(animation);
#endif
}
