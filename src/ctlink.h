#pragma once

#include <QByteArray>
#include <QObject>
#include <QQueue>
#include <QTimer>
#include <functional>

#include "ctprotocol.h"
#include "transport.h"

// The outcome of one request.
struct Reply {
    enum Error {
        None,
        Refused,  // the safety guard refused to send it
        Timeout,  // no matching reply within the timeout
        Status,   // the speaker answered with an ACK whose status is not 0
        Closed,   // the link went away
        Io,       // the transport could not write
    };
    Error error = None;
    int status = 0;      // ACK status when error == Status
    QByteArray payload;  // GET reply payload (starts with the op)
    QString detail;
    bool ok() const { return error == None; }
};

using ReplyCallback = std::function<void(const Reply &)>;

// Asynchronous request queue over a Transport: one request in flight at a
// time, replies matched like tools/xf1.py does, everything else is an event.
class CtLink : public QObject {
    Q_OBJECT
public:
    explicit CtLink(Transport *transport, QObject *parent = nullptr);

    // cmd 1: learns the speaker's maximum payload per packet.
    void init(ReplyCallback cb);
    void get(quint16 cmd, const QByteArray &payload, ReplyCallback cb);
    void set(quint16 cmd, const QByteArray &payload, ReplyCallback cb);

    // Largest payload per frame in use (after init: min(device, transport)).
    int maxPayload() const { return m_maxPayload; }
    void setTimeoutMs(int ms) { m_timer.setInterval(ms); }
    // Fails every queued and in-flight request with Closed.
    void abort(const QString &detail = QString());

signals:
    // A packet nobody was waiting for (cmd 16/17/32/34/48 notifications).
    void event(quint16 cmd, const QByteArray &payload);

private:
    struct Request {
        quint16 cmd;
        QByteArray payload;
        bool isSet;
        bool isInit;
        ReplyCallback cb;
    };

    void enqueue(Request r);
    void pump();
    void finish(const Reply &reply);
    void onFrame(const QByteArray &raw);
    void onPacket(const ct::Packet &p);
    bool matches(const ct::Packet &p) const;

    Transport *m_transport;
    ct::Reassembler m_reassembler;
    QQueue<Request> m_queue;
    bool m_busy = false;
    Request m_current{};
    int m_currentOp = -1;
    quint16 m_seq = 0;
    int m_maxPayload;
    QTimer m_timer;
};
