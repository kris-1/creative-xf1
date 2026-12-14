#include "ctlink.h"

CtLink::CtLink(Transport *transport, QObject *parent)
    : QObject(parent), m_transport(transport), m_maxPayload(transport->frameLimit() - ct::kOverhead) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(3000);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        Reply r;
        r.error = Reply::Timeout;
        r.detail = QStringLiteral("no reply for FId %1").arg(m_current.cmd);
        finish(r);
    });
    connect(transport, &Transport::frameReceived, this, &CtLink::onFrame);
}

void CtLink::init(ReplyCallback cb) {
    enqueue({1, QByteArray(), false, true, std::move(cb)});
}

void CtLink::get(quint16 cmd, const QByteArray &payload, ReplyCallback cb) {
    enqueue({cmd, payload, false, false, std::move(cb)});
}

void CtLink::set(quint16 cmd, const QByteArray &payload, ReplyCallback cb) {
    enqueue({cmd, payload, true, false, std::move(cb)});
}

void CtLink::enqueue(Request r) {
    m_queue.enqueue(std::move(r));
    // Queued, so a refusal is reported asynchronously like any other error.
    QMetaObject::invokeMethod(this, &CtLink::pump, Qt::QueuedConnection);
}

void CtLink::pump() {
    while (!m_busy && !m_queue.isEmpty()) {
        m_current = m_queue.dequeue();
        m_currentOp = m_current.payload.size() >= 2 ? ct::getU16(m_current.payload, 0) : -1;
        m_busy = true;

        // The one choke point every outgoing frame passes through.
        const QString why = ct::refusalReason(m_current.cmd, m_current.payload, m_current.isSet);
        if (!why.isEmpty()) {
            Reply r;
            r.error = Reply::Refused;
            r.detail = why;
            finish(r);
            continue;
        }

        const QList<QByteArray> frames = ct::splitIntoFrames(m_current.cmd, &m_seq, m_current.payload, m_maxPayload);
        for (const QByteArray &frame : frames) {
            if (!m_transport->write(frame)) {
                Reply r;
                r.error = Reply::Io;
                r.detail = QStringLiteral("write failed");
                finish(r);
                break;
            }
        }
        if (m_busy) m_timer.start();
    }
}

void CtLink::finish(const Reply &reply) {
    m_timer.stop();
    ReplyCallback cb = std::move(m_current.cb);
    m_current = {};
    m_busy = false;
    if (cb) cb(reply);
    // The callback may have queued more work; pump() is queued by enqueue().
    // Anything already waiting is picked up here.
    if (!m_queue.isEmpty()) QMetaObject::invokeMethod(this, &CtLink::pump, Qt::QueuedConnection);
}

void CtLink::abort(const QString &detail) {
    QQueue<Request> pending;
    if (m_busy) pending.enqueue(m_current);
    pending += m_queue;
    m_queue.clear();
    m_timer.stop();
    m_busy = false;
    m_current = {};
    Reply r;
    r.error = Reply::Closed;
    r.detail = detail;
    for (Request &req : pending)
        if (req.cb) req.cb(r);
}

void CtLink::onFrame(const QByteArray &raw) {
    ct::Frame f;
    if (!ct::parseFrame(raw, &f)) return;
    ct::Packet p;
    if (m_reassembler.feed(f, &p)) onPacket(p);
}

static bool isAck(const ct::Packet &p, quint16 cmd, int op) {
    return p.cmd == 2 && p.payload.size() == 5 && ct::getU16(p.payload, 0) == cmd && int(ct::getU16(p.payload, 2)) == op;
}

bool CtLink::matches(const ct::Packet &p) const {
    if (m_current.isSet) return isAck(p, m_current.cmd, m_currentOp);
    // The op is compared only when the request has one (init has none).
    if (p.cmd == m_current.cmd && (m_currentOp < 0 || ct::getU16(p.payload, 0) == m_currentOp)) return true;
    return m_currentOp >= 0 && isAck(p, m_current.cmd, m_currentOp);
}

void CtLink::onPacket(const ct::Packet &p) {
    if (!m_busy || !matches(p)) {
        emit event(p.cmd, p.payload);
        return;
    }
    Reply r;
    if (p.cmd == 2 && m_current.cmd != 2) {
        const int status = uchar(p.payload[4]);
        if (m_current.isSet && status == 0) {
            r.payload = p.payload;
        } else {
            r.error = Reply::Status;
            r.status = status;
            r.detail = QStringLiteral("FId %1 op %2: status 0x%3").arg(m_current.cmd).arg(m_currentOp).arg(status, 2, 16, QLatin1Char('0'));
        }
    } else {
        r.payload = p.payload;
        if (m_current.isInit) m_maxPayload = qMin<int>(ct::getU16(p.payload, 0), m_transport->frameLimit() - ct::kOverhead);
    }
    finish(r);
}
