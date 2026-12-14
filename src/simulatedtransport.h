#pragma once

#include <QList>
#include <QQueue>
#include <QTimer>

#include "ctprotocol.h"
#include "eqmath.h"
#include "transport.h"

// A fake XF1 in memory. It speaks CtProtocolV2 like the real speaker (ACKs,
// then asynchronous events, fragmentation at 52 bytes like USB) and records
// every frame it is given. Used by the tests and by demo mode
// (CREATIVE_XF1_DEMO=1), so the UI can run and be screenshotted without
// hardware.
class SimulatedTransport : public Transport {
    Q_OBJECT
public:
    explicit SimulatedTransport(QObject *parent = nullptr);

    void open() override;
    bool write(const QByteArray &frame) override;
    int frameLimit() const override { return 63; }
    QString kind() const override { return QStringLiteral("sim"); }

    // Every raw frame written, in order, and every reassembled request packet.
    const QList<QByteArray> &writtenFrames() const { return m_frames; }
    const QList<ct::Packet> &receivedPackets() const { return m_packets; }
    void clearRecords() { m_frames.clear(); m_packets.clear(); }

    // Test and demo hooks.
    void changeSource(int source);  // 1 BT, 2 USB, 4 Aux: range, level and an event follow
    void injectEvent(quint16 cmd, const QByteArray &payload);
    void disconnectNow();
    void setFailOpen(const QString &code) { m_failOpen = code; }

    int volume() const { return m_level; }
    bool muted() const { return m_muted; }
    int source() const { return m_source; }
    int desktopMode() const { return m_desktopMode; }
    bool peqEnabled() const { return m_peqEnabled; }
    QByteArray peqTail() const { return m_tail; }
    const QList<eq::Band> &bands() const { return m_bands; }

private:
    void handle(const ct::Packet &p, quint16 seq);
    void ack(quint16 cmd, quint16 op, quint8 status, quint16 seq);
    void reply(quint16 cmd, const QByteArray &payload, quint16 seq);
    void event(quint16 cmd, const QByteArray &payload);
    void deliver(const QList<QByteArray> &frames);
    QByteArray peqBandsPayload() const;
    QByteArray capsPayload() const;
    int levelRange() const { return m_source == 2 ? 32 : 16; }

    QList<QByteArray> m_frames;
    QList<ct::Packet> m_packets;
    ct::Reassembler m_in;
    QQueue<QByteArray> m_outbox;
    QTimer m_outTimer;
    quint16 m_outSeq = 100;
    QString m_failOpen;
    bool m_open = false;

    int m_source = 2;
    int m_level = 15;
    bool m_muted = false;
    quint32 m_desktopMode = 4;
    bool m_peqEnabled = true;
    double m_preamp = 0;
    QList<eq::Band> m_bands;
    QByteArray m_tail;
};
