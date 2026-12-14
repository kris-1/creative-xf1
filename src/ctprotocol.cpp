#include "ctprotocol.h"

#include <cstring>

namespace ct {

quint16 crc16(const QByteArray &data) {
    quint16 c = 0xFFFF;
    for (uchar x : data) {
        c ^= quint16(x) << 8;
        for (int i = 0; i < 8; ++i)
            c = (c & 0x8000) ? quint16((c << 1) ^ 0x1021) : quint16(c << 1);
    }
    return c;
}

void putU16(QByteArray &b, quint16 v) {
    b.append(char(v & 0xFF));
    b.append(char(v >> 8));
}

void putU32(QByteArray &b, quint32 v) {
    for (int i = 0; i < 4; ++i) b.append(char((v >> (8 * i)) & 0xFF));
}

void putF32(QByteArray &b, float v) {
    quint32 u;
    std::memcpy(&u, &v, 4);
    putU32(b, u);
}

quint16 getU16(const QByteArray &b, int off) {
    if (off < 0 || off + 2 > b.size()) return 0;
    return quint16(uchar(b[off]) | (uchar(b[off + 1]) << 8));
}

quint32 getU32(const QByteArray &b, int off) {
    if (off < 0 || off + 4 > b.size()) return 0;
    return quint32(uchar(b[off])) | (quint32(uchar(b[off + 1])) << 8) | (quint32(uchar(b[off + 2])) << 16) |
           (quint32(uchar(b[off + 3])) << 24);
}

float getF32(const QByteArray &b, int off) {
    const quint32 u = getU32(b, off);
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

QByteArray opPayload(quint16 op, const QByteArray &rest) {
    QByteArray b;
    putU16(b, op);
    return b + rest;
}

QByteArray buildFrame(quint16 cmd, quint16 seq, const QByteArray &payload, quint8 flags) {
    QByteArray f;
    f.append(char(0x5D));
    f.append(char(flags));
    f.append(char(0));
    putU16(f, cmd);
    putU16(f, seq);
    putU16(f, quint16(payload.size()));
    f += payload;
    putU16(f, crc16(f));
    return f;
}

bool parseFrame(const QByteArray &raw, Frame *out) {
    if (raw.size() < kOverhead || uchar(raw[0]) != 0x5D) return false;
    const int n = getU16(raw, 7);
    if (raw.size() < kOverhead + n) return false;
    if (crc16(raw.left(kHeaderSize + n)) != getU16(raw, kHeaderSize + n)) return false;
    out->flags = quint8(raw[1]);
    out->cmd = getU16(raw, 3);
    out->seq = getU16(raw, 5);
    out->payload = raw.mid(kHeaderSize, n);
    return true;
}

QList<QByteArray> splitIntoFrames(quint16 cmd, quint16 *seq, const QByteArray &payload, int maxPayload) {
    QList<QByteArray> frames;
    if (maxPayload < 1) maxPayload = 1;
    const int count = payload.isEmpty() ? 1 : (payload.size() + maxPayload - 1) / maxPayload;
    for (int i = 0; i < count; ++i) {
        const quint8 flags = quint8((i == 0 ? 0x01 : 0) | (i == count - 1 ? 0x02 : 0));
        frames << buildFrame(cmd, *seq, payload.mid(i * maxPayload, maxPayload), flags);
        *seq = quint16(*seq + 1);
    }
    return frames;
}

bool Reassembler::feed(const Frame &f, Packet *out) {
    if (f.flags & 0x01) {
        m_active = true;
        m_cmd = f.cmd;
        m_buf.clear();
    }
    if (!m_active || m_cmd != f.cmd) return false;  // orphan fragment
    m_buf += f.payload;
    if (!(f.flags & 0x02)) return false;
    out->cmd = f.cmd;
    out->payload = m_buf;
    reset();
    return true;
}

QString refusalReason(quint16 cmd, const QByteArray &payload, bool isSet) {
    const int op = payload.size() >= 2 ? getU16(payload, 0) : -1;
    if (cmd == 5) return QStringLiteral("FId 5 (device reset) is never sent");
    if (cmd == 49 && op == 4) return QStringLiteral("FId 49 op 4 (power action) is never sent");

    if (!isSet) {
        if (cmd == 1) return payload.isEmpty() ? QString() : QStringLiteral("init takes no payload");
        struct G { quint16 cmd; int op; };
        static const G allowed[] = {{3, 1},  {4, 1},  {4, 2},  {4, 4},    {16, 1}, {16, 4}, {16, 0x10}, {17, 1},
                                    {17, 2}, {17, 8}, {32, 1}, {32, 2},   {34, 1}, {34, 2}, {34, 8},    {34, 0x10},
                                    {48, 1}, {48, 2}, {49, 1}, {50, 2}};
        for (const G &g : allowed)
            if (g.cmd == cmd && g.op == op) return QString();
        return QStringLiteral("GET FId %1 op %2 is not on the allowlist").arg(cmd).arg(op);
    }

    const auto bad = [&](const char *why) {
        return QStringLiteral("SET FId %1 op %2 refused: %3").arg(cmd).arg(op).arg(QLatin1String(why));
    };
    if (cmd == 16 && op == 2) {
        if (payload.size() != 3 || uchar(payload[2]) > 1) return bad("malformed enable");
        return QString();
    }
    if (cmd == 16 && op == 8) {
        if (payload.size() < 7) return bad("truncated");
        const int n = uchar(payload[6]);
        if (n > 32 || payload.size() < 7 + 16 * n) return bad("band count does not match the length");
        return QString();
    }
    if (cmd == 17 && op == 4) {
        if (payload.size() != 3) return bad("malformed level");
        return QString();
    }
    if (cmd == 17 && op == 0x10) {
        if (payload.size() != 3 || uchar(payload[2]) > 1) return bad("malformed mute");
        return QString();
    }
    if (cmd == 34 && op == 0x20) {
        // Only the desktopMode feature bit may be written; LDAC and the like
        // can drop the audio link.
        if (payload.size() != 10 || getU32(payload, 2) != 0x20) return bad("only bit 0x20 (desktopMode) is allowed");
        const quint32 v = getU32(payload, 6);
        if (v != 1 && v != 2 && v != 4) return bad("unknown desktop mode");
        return QString();
    }
    return QStringLiteral("SET FId %1 op %2 is not on the allowlist").arg(cmd).arg(op);
}

}  // namespace ct
