#pragma once

// CtProtocolV2 framing and the safety rules, as pure functions (no I/O).
//
// Frame (little endian): 5D | flags | 00 | cmd u16 | seq u16 | len u16 |
// payload | CRC-16/CCITT-FALSE over everything before the CRC.
// flags: bit 0 first fragment, bit 1 last fragment (0x03 = single frame).

#include <QByteArray>
#include <QList>
#include <QString>
#include <QtGlobal>

namespace ct {

constexpr int kHeaderSize = 9;
constexpr int kOverhead = 11;  // header + CRC

struct Frame {
    quint8 flags = 0;
    quint16 cmd = 0;
    quint16 seq = 0;
    QByteArray payload;
};

// A complete packet after reassembling fragments.
struct Packet {
    quint16 cmd = 0;
    QByteArray payload;
};

quint16 crc16(const QByteArray &data);
QByteArray buildFrame(quint16 cmd, quint16 seq, const QByteArray &payload, quint8 flags = 0x03);
// Trailing bytes after the CRC (HID zero padding) are ignored. Returns false
// on a bad start byte, a truncated frame or a CRC mismatch.
bool parseFrame(const QByteArray &raw, Frame *out);

// Splits a payload into frames of at most maxPayload bytes each; the sequence
// number grows by one per fragment and *seq is advanced accordingly.
QList<QByteArray> splitIntoFrames(quint16 cmd, quint16 *seq, const QByteArray &payload, int maxPayload);

// Joins fragments back into packets. A fragment without a start is dropped.
class Reassembler {
public:
    // Returns true and fills *out when this frame completed a packet.
    bool feed(const Frame &frame, Packet *out);
    void reset() { m_active = false; m_buf.clear(); }

private:
    bool m_active = false;
    quint16 m_cmd = 0;
    QByteArray m_buf;
};

// Little-endian helpers.
void putU16(QByteArray &b, quint16 v);
void putU32(QByteArray &b, quint32 v);
void putF32(QByteArray &b, float v);
quint16 getU16(const QByteArray &b, int off);
quint32 getU32(const QByteArray &b, int off);
float getF32(const QByteArray &b, int off);
// Payload starting with an op (u16), e.g. a request or a GET reply.
QByteArray opPayload(quint16 op, const QByteArray &rest = QByteArray());

// Safety guard. Returns an empty string when the request may be sent and a
// human readable reason otherwise. isSet selects the SET or the GET allowlist.
// FId 5 (device reset) and FId 49 op 4 (power action) are refused outright,
// whatever the payload; everything not on an allowlist is refused too.
QString refusalReason(quint16 cmd, const QByteArray &payload, bool isSet);

}  // namespace ct
