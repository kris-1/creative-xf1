#include "simulatedtransport.h"

#include "presets.h"

using namespace ct;

SimulatedTransport::SimulatedTransport(QObject *parent) : Transport(parent) {
    // The factory "Movies" preset, with bands numbered from 0 like the device does.
    const double f[] = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    const double g[] = {2.0, 3.5, -1.0, 2.0, 0.0, 2.0, 2.0, 3.0, 2.0, 0.0};
    for (int i = 0; i < 10; ++i) {
        eq::Band b;
        b.index = i;
        b.frequency = f[i];
        b.gain = g[i];
        b.q = i == 0 || i == 9 ? 0.71 : 1.41;
        b.filter = i == 0 ? eq::LowShelf : i == 9 ? eq::HighShelf : eq::Peaking;
        b.enabled = true;
        m_bands.append(b);
    }
    m_tail = presets::tailFor(QStringLiteral("00000000-0000-1000-8000-000000000003"), QStringLiteral("Movies"));
    m_outTimer.setSingleShot(true);
    connect(&m_outTimer, &QTimer::timeout, this, [this] {
        if (m_outbox.isEmpty() || !m_open) return;
        emit frameReceived(m_outbox.dequeue());
        if (!m_outbox.isEmpty()) m_outTimer.start(1);
    });
}

void SimulatedTransport::open() {
    QTimer::singleShot(1, this, [this] {
        if (!m_failOpen.isEmpty()) {
            emit failed(m_failOpen, QStringLiteral("simulated failure"));
            return;
        }
        m_open = true;
        emit opened();
    });
}

void SimulatedTransport::disconnectNow() {
    m_open = false;
    m_outbox.clear();
    emit closed(QString(), QStringLiteral("simulated disconnect"));
}

bool SimulatedTransport::write(const QByteArray &frame) {
    if (!m_open) return false;
    m_frames << frame;
    Frame f;
    Packet p;
    if (parseFrame(frame, &f) && m_in.feed(f, &p)) {
        m_packets << p;
        handle(p, f.seq);
    }
    return true;
}

void SimulatedTransport::deliver(const QList<QByteArray> &frames) {
    m_outbox += frames;
    // 0-5 ms, in order, like a real link would hand them over.
    if (!m_outTimer.isActive()) m_outTimer.start(m_outbox.size() % 5);
}

void SimulatedTransport::reply(quint16 cmd, const QByteArray &payload, quint16) {
    deliver(splitIntoFrames(cmd, &m_outSeq, payload, 52));
}

void SimulatedTransport::event(quint16 cmd, const QByteArray &payload) {
    deliver(splitIntoFrames(cmd, &m_outSeq, payload, 52));
}

void SimulatedTransport::injectEvent(quint16 cmd, const QByteArray &payload) {
    event(cmd, payload);
}

void SimulatedTransport::ack(quint16 cmd, quint16 op, quint8 status, quint16 seq) {
    QByteArray p;
    putU16(p, cmd);
    putU16(p, op);
    p.append(char(status));
    reply(2, p, seq);
}

QByteArray SimulatedTransport::peqBandsPayload() const {
    return presets::buildSetPayload(m_preamp, m_bands, m_tail).replace(0, 2, opPayload(4));
}

QByteArray SimulatedTransport::capsPayload() const {
    // Layout as read from the speaker: three groups of (max, min, step) after
    // the preamp group, then the supported filters and the naming flag.
    QByteArray p = opPayload(0x10);
    const float groups[][3] = {{12, -12, 0.1f}};
    for (float v : groups[0]) putF32(p, v);
    p.append(char(10));
    const float rest[][3] = {{20000, 20, 1}, {12, -12, 0.1f}, {10, 0.01f, 0.01f}};
    for (const auto &g : rest)
        for (float v : g) putF32(p, v);
    putU16(p, 0xd7);
    putU16(p, 1);  // bit 0: preset naming supported
    return p;
}

// What the real speaker sends when its input changes (captured 2026-12-14):
// plugging the USB cable in brings a 48/2 event with the new source, then the
// range and the level remembered for that source (17/1, 17/2) and a playback
// status (50/2). Pulling the cable sends no 48 event at all: only 50/2 with
// the old source stopped, 17/1, 17/2, and 50/2 with the new source.
void SimulatedTransport::changeSource(int source) {
    const int old = m_source;
    m_source = source;
    m_level = source == 2 ? 15 : 3;
    const auto status = [](int src, bool playing) {
        QByteArray p = opPayload(2);
        putU32(p, quint32(src));
        putU16(p, 0x0f);
        putU16(p, playing ? 0x0d : 0);
        putU32(p, playing ? 48000 : 0);
        p.append(playing ? "\x00\x01\x01" : QByteArray(3, 0), 3);
        return p;
    };
    if (source == 2) {
        QByteArray p = opPayload(2);
        putU32(p, quint32(source));
        event(48, p);
    } else {
        event(50, status(old, false));
    }
    event(17, opPayload(1, QByteArray::fromHex(levelRange() == 32 ? "200001" : "100001")));
    event(17, opPayload(2, QByteArray(1, char(m_level))));
    event(50, status(source, source == 2));
}

void SimulatedTransport::handle(const Packet &p, quint16 seq) {
    const quint16 cmd = p.cmd;
    const int op = p.payload.size() >= 2 ? getU16(p.payload, 0) : -1;
    const QByteArray &pl = p.payload;

    if (cmd == 1) {
        QByteArray r;
        putU16(r, 52);
        reply(1, r, seq);
    } else if (cmd == 4 && op == 4) {
        reply(4, opPayload(4, QByteArray("DEMO-XF1")), seq);
    } else if (cmd == 48 && op == 2) {
        QByteArray b;
        putU32(b, quint32(m_source));
        reply(48, opPayload(2, b), seq);
    } else if (cmd == 17 && op == 1) {
        reply(17, opPayload(1, QByteArray::fromHex(levelRange() == 32 ? "200001" : "100001")), seq);
    } else if (cmd == 17 && op == 2) {
        reply(17, opPayload(2, QByteArray(1, char(m_level))), seq);
    } else if (cmd == 17 && op == 8) {
        reply(17, opPayload(8, QByteArray(1, char(m_muted))), seq);
    } else if (cmd == 34 && op == 0x10 && pl.size() == 6 && getU32(pl, 2) == 0x20) {
        QByteArray b;
        putU32(b, 0x20);
        putU32(b, m_desktopMode);
        reply(34, opPayload(0x10, b), seq);
    } else if (cmd == 16 && op == 1) {
        reply(16, opPayload(1, QByteArray(1, char(m_peqEnabled))), seq);
    } else if (cmd == 16 && op == 0x10) {
        reply(16, capsPayload(), seq);
    } else if (cmd == 16 && op == 4) {
        reply(16, peqBandsPayload(), seq);
    } else if (cmd == 16 && op == 2 && pl.size() == 3) {
        const bool en = pl[2] != 0;
        ack(cmd, 2, 0, seq);
        if (en != m_peqEnabled) event(16, opPayload(1, QByteArray(1, char(en))));
        m_peqEnabled = en;
    } else if (cmd == 16 && op == 8 && pl.size() >= 7) {
        const int n = uchar(pl[6]);
        const double preamp = getF32(pl, 2);
        QList<eq::Band> bands;
        for (int i = 0; i < n && 7 + 16 * (i + 1) <= pl.size(); ++i) {
            const int o = 7 + 16 * i;
            eq::Band b;
            b.index = uchar(pl[o]);
            b.frequency = getF32(pl, o + 1);
            b.gain = getF32(pl, o + 5);
            b.q = getF32(pl, o + 9);
            b.filter = getU16(pl, o + 13);
            b.enabled = pl[o + 15] != 0;
            bands << b;
        }
        const QByteArray tail = pl.mid(7 + 16 * n);
        ack(cmd, 8, 0, seq);
        const bool changed = bands.size() != m_bands.size() || preamp != m_preamp || tail != m_tail ||
                             [&] {
                                 for (int i = 0; i < bands.size(); ++i)
                                     if (qAbs(bands[i].frequency - m_bands[i].frequency) > 1e-3 || qAbs(bands[i].gain - m_bands[i].gain) > 1e-3 ||
                                         qAbs(bands[i].q - m_bands[i].q) > 1e-3 || bands[i].filter != m_bands[i].filter ||
                                         bands[i].enabled != m_bands[i].enabled)
                                         return true;
                                 return false;
                             }();
        m_preamp = preamp;
        m_bands = bands;
        m_tail = tail;
        if (changed) event(16, peqBandsPayload());
    } else if (cmd == 17 && op == 4 && pl.size() == 3) {
        m_level = qMin<int>(uchar(pl[2]), levelRange());
        ack(cmd, 4, 0, seq);
        event(17, opPayload(2, QByteArray(1, char(m_level))));
    } else if (cmd == 17 && op == 0x10 && pl.size() == 3) {
        m_muted = pl[2] != 0;
        ack(cmd, 0x10, 0, seq);
        event(17, opPayload(8, QByteArray(1, char(m_muted))));
    } else if (cmd == 34 && op == 0x20 && pl.size() == 10) {
        m_desktopMode = getU32(pl, 6);
        ack(cmd, 0x20, 0, seq);
        QByteArray a;
        putU32(a, m_desktopMode == 1 ? 0 : 1);
        event(32, opPayload(2, a));
        QByteArray b;
        putU32(b, 0x20);
        putU32(b, m_desktopMode);
        event(34, opPayload(0x10, b));
    } else if (op >= 0) {
        ack(cmd, quint16(op), 0x82, seq);  // unsupported argument
    }
}
