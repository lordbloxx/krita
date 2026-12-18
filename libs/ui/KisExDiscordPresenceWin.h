/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KIS_EX_DISCORD_PRESENCE_WIN_H
#define KIS_EX_DISCORD_PRESENCE_WIN_H

#include "KisExDiscordProtocol.h"
#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>
#include <QUuid>
#include <QWidget>
#include <kconfiggroup.h>
#include <ksharedconfig.h>
#include <klocalizedstring.h>

// One optional presence per process, independent of documents and windows.
// No credentials, network request, document name, or filesystem path is sent.
class KisExDiscordPresence final : public QObject
{
public:
    static KisExDiscordPresence *instance()
    {
        static QPointer<KisExDiscordPresence> service;
        if (!service) service = new KisExDiscordPresence(qApp);
        return service.data();
    }

    QAction *action() { return &m_action; }

private:
    explicit KisExDiscordPresence(QObject *parent)
        : QObject(parent)
    {
        m_clock.start();
        m_started = QDateTime::currentSecsSinceEpoch();
        m_action.setText(i18nc("@option:check", "Discord Rich Presence"));
        m_action.setCheckable(true);
        m_action.setToolTip(i18n("Share only the current workspace and session time with Discord."));
        KConfigGroup group(KSharedConfig::openConfig(), "KritaEX Discord");
        m_action.setChecked(group.readEntry("Enabled", false));
        m_timer.setInterval(1000);
        m_socket.setReadBufferSize(128 * 1024);
        connect(&m_timer, &QTimer::timeout, this, [this] { tick(); });
        connect(&m_socket, &QLocalSocket::connected, this, [this] {
            m_ready = false;
            m_buffer.clear();
            m_lastMode.clear();
            m_deadline = m_clock.elapsed() + 5000;
            sendJson(0, KisExDiscordProtocol::handshake());
        });
        connect(&m_socket, &QLocalSocket::readyRead, this, [this] { readFrames(); });
        connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
            m_ready = false;
            m_buffer.clear();
            m_lastMode.clear();
        });
        connect(&m_action, &QAction::toggled, this, [this](bool enabled) {
            KConfigGroup config(KSharedConfig::openConfig(), "KritaEX Discord");
            config.writeEntry("Enabled", enabled);
            config.sync();
            if (enabled) {
                m_nextAttempt = 0;
                m_pipe = 0;
                m_timer.start();
                tick();
            } else {
                stop();
            }
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { stop(); });
        if (m_action.isChecked()) m_timer.start();
    }

    void stop()
    {
        m_timer.stop();
        if (m_ready && m_socket.state() == QLocalSocket::ConnectedState) {
            setActivity(QJsonValue(QJsonValue::Null));
            m_socket.flush();
        }
        m_ready = false;
        m_socket.disconnectFromServer();
        m_buffer.clear();
        m_lastMode.clear();
    }

    void sendJson(quint32 opcode, const QJsonObject &object)
    {
        m_socket.write(KisExDiscordProtocol::frame(opcode, QJsonDocument(object).toJson(QJsonDocument::Compact)));
    }

    void setActivity(const QJsonValue &activity)
    {
        sendJson(1, {
            {QStringLiteral("cmd"), QStringLiteral("SET_ACTIVITY")},
            {QStringLiteral("nonce"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {QStringLiteral("args"), QJsonObject{
                {QStringLiteral("pid"), int(QCoreApplication::applicationPid())},
                {QStringLiteral("activity"), activity}}}
        });
    }

    QString currentMode()
    {
        for (QWidget *window = QApplication::activeWindow(); window; window = window->parentWidget()) {
            if (window->property("kritaExDiscordMode").isValid()) {
                m_lastWindow = window;
                break;
            }
        }
        if (!m_lastWindow || !m_lastWindow->isVisible()) {
            m_lastWindow.clear();
            for (QWidget *window : QApplication::topLevelWidgets()) {
                if (window->isVisible() && window->property("kritaExDiscordMode").isValid()) {
                    m_lastWindow = window;
                    break;
                }
            }
        }
        return m_lastWindow ? m_lastWindow->property("kritaExDiscordMode").toString()
                            : QStringLiteral("On the home screen");
    }

    void publish()
    {
        const QString mode = currentMode();
        if (m_ready && mode != m_lastMode) {
            m_lastMode = mode;
            setActivity(KisExDiscordProtocol::activity(mode, m_started));
        }
    }

    void tick()
    {
        const qint64 now = m_clock.elapsed();
        switch (m_socket.state()) {
        case QLocalSocket::UnconnectedState:
            if (now >= m_nextAttempt) {
                const int index = m_pipe;
                m_pipe = (m_pipe + 1) % 10;
                m_nextAttempt = now + (m_pipe == 0 ? 15000 : 1000);
                m_deadline = now + 5000;
                // QLocalSocket adds the Windows named-pipe namespace itself.
                m_socket.connectToServer(QStringLiteral("discord-ipc-%1").arg(index));
            }
            break;
        case QLocalSocket::ConnectingState:
        case QLocalSocket::ConnectedState:
            if (!m_ready && now >= m_deadline) {
                m_socket.abort();
            } else if (m_ready) {
                publish();
            }
            break;
        default:
            break;
        }
    }

    void readFrames()
    {
        m_buffer.append(m_socket.readAll());
        while (m_buffer.size() >= 8) {
            const auto *data = reinterpret_cast<const uchar *>(m_buffer.constData());
            const quint32 opcode = qFromLittleEndian<quint32>(data);
            const quint32 length = qFromLittleEndian<quint32>(data + 4);
            if (length > 65536) {
                m_socket.abort();
                m_buffer.clear();
                return;
            }
            if (m_buffer.size() < int(length) + 8) return;
            const QByteArray payload = m_buffer.mid(8, int(length));
            m_buffer.remove(0, int(length) + 8);
            if (opcode == 3) {
                m_socket.write(KisExDiscordProtocol::frame(4, payload));
            } else if (opcode == 2) {
                m_socket.abort();
                m_buffer.clear();
                return;
            } else if (opcode == 1) {
                const QJsonObject reply = QJsonDocument::fromJson(payload).object();
                if (reply.value(QStringLiteral("cmd")).toString() == QStringLiteral("DISPATCH")
                    && reply.value(QStringLiteral("evt")).toString() == QStringLiteral("READY")
                    && m_action.isChecked()) {
                    m_ready = true;
                    m_pipe = 0;
                    m_nextAttempt = m_clock.elapsed() + 15000;
                    publish();
                }
            }
        }
    }

    QAction m_action;
    QLocalSocket m_socket;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QPointer<QWidget> m_lastWindow;
    QByteArray m_buffer;
    QString m_lastMode;
    qint64 m_started = 0;
    qint64 m_deadline = 0;
    qint64 m_nextAttempt = 0;
    int m_pipe = 0;
    bool m_ready = false;
};
#endif
