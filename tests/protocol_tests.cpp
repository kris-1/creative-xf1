// Protocol, link, presets, EQ math and the backend against the simulated
// speaker. Nothing here touches hardware or D-Bus.

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

#include "backend.h"
#include "ctlink.h"
#include "ctprotocol.h"
#include "eqmath.h"
#include "hidtransport.h"
#include "presets.h"
#include "simulatedtransport.h"

using namespace ct;

namespace {

const QString kDataDir = QStringLiteral(TEST_DATA_DIR) + QStringLiteral("/presets");

// A transport the test drives by hand: records writes, injects replies.
class FakeTransport : public Transport {
public:
    using Transport::Transport;
    void open() override { emit opened(); }
    bool write(const QByteArray &f) override { frames << f; return true; }
    int frameLimit() const override { return limit; }
    QString kind() const override { return QStringLiteral("fake"); }
    void inject(quint16 cmd, const QByteArray &payload, quint16 seq = 0) { emit frameReceived(buildFrame(cmd, seq, payload)); }
    QList<QByteArray> frames;
    int limit = 63;
};

QByteArray ackPayload(quint16 cmd, quint16 op, quint8 status) {
    QByteArray p;
    putU16(p, cmd);
    putU16(p, op);
    p.append(char(status));
    return p;
}

QList<Packet> packetsFor(SimulatedTransport *sim, quint16 cmd, int op) {
    QList<Packet> out;
    for (const Packet &p : sim->receivedPackets())
        if (p.cmd == cmd && getU16(p.payload, 0) == op) out << p;
    return out;
}

}  // namespace

class ProtocolTests : public QObject {
    Q_OBJECT

private slots:
    // ---- framing ----------------------------------------------------------
    void initFrameMatchesTheCapture() {
        QCOMPARE(buildFrame(1, 0, QByteArray(), 0x03).toHex(' '), QByteArray("5d 03 00 01 00 00 00 00 00 b3 c7"));
        QCOMPARE(crc16(QByteArray("123456789")), quint16(0x29B1));  // CCITT-FALSE check value
    }

    void roundTripAndPadding() {
        const QByteArray payload = QByteArray::fromHex("0400aabbcc");
        const QByteArray f = buildFrame(16, 7, payload);
        Frame out;
        QVERIFY(parseFrame(f, &out));
        QCOMPARE(out.cmd, quint16(16));
        QCOMPARE(out.seq, quint16(7));
        QCOMPARE(out.flags, quint8(3));
        QCOMPARE(out.payload, payload);

        Frame padded;
        QVERIFY(parseFrame(f + QByteArray(20, '\0'), &padded));  // HID zero padding
        QCOMPARE(padded.payload, payload);

        QByteArray bad = f;
        bad[bad.size() - 1] = char(bad[bad.size() - 1] ^ 1);
        QVERIFY(!parseFrame(bad, &out));
        QVERIFY(!parseFrame(f.left(f.size() - 1), &out));
    }

    void fragmentationBothWays() {
        QByteArray payload;
        for (int i = 0; i < 190; ++i) payload.append(char(i));
        quint16 seq = 4;
        const QList<QByteArray> frames = splitIntoFrames(16, &seq, payload, 52);
        QCOMPARE(frames.size(), 4);
        QCOMPARE(seq, quint16(8));
        Reassembler r;
        Packet pkt;
        const quint8 flags[] = {1, 0, 0, 2};
        for (int i = 0; i < 4; ++i) {
            Frame f;
            QVERIFY(parseFrame(frames[i], &f));
            QCOMPARE(f.seq, quint16(4 + i));
            QCOMPARE(f.flags, flags[i]);
            QCOMPARE(r.feed(f, &pkt), i == 3);
        }
        QCOMPARE(pkt.payload, payload);

        // An orphan middle fragment is dropped.
        Frame orphan;
        QVERIFY(parseFrame(frames[1], &orphan));
        Reassembler fresh;
        QVERIFY(!fresh.feed(orphan, &pkt));
    }

    // ---- link ---------------------------------------------------------------
    void getSkipsEventsAndKeepsThem() {
        FakeTransport tr;
        CtLink link(&tr);
        QSignalSpy events(&link, &CtLink::event);
        std::optional<Reply> got;
        link.get(16, opPayload(1), [&](const Reply &r) { got = r; });
        QTRY_COMPARE(tr.frames.size(), 1);
        tr.inject(17, opPayload(2, QByteArray(1, 5)));      // unrelated event
        tr.inject(16, opPayload(4, QByteArray(3, 0)));      // same cmd, other op: event
        QVERIFY(!got);
        tr.inject(16, opPayload(1, QByteArray(1, 1)));      // the reply
        QVERIFY(got && got->ok());
        QCOMPARE(got->payload, opPayload(1, QByteArray(1, 1)));
        QCOMPARE(events.size(), 2);
    }

    void errorAckBecomesStatusError() {
        FakeTransport tr;
        CtLink link(&tr);
        std::optional<Reply> got;
        link.get(34, opPayload(8, QByteArray::fromHex("01000000")), [&](const Reply &r) { got = r; });
        QTRY_COMPARE(tr.frames.size(), 1);
        tr.inject(2, ackPayload(34, 8, 0x82));
        QVERIFY(got);
        QCOMPARE(got->error, Reply::Status);
        QCOMPARE(got->status, 0x82);
    }

    void setWaitsForItsAck() {
        FakeTransport tr;
        CtLink link(&tr);
        std::optional<Reply> got;
        link.set(17, opPayload(4, QByteArray(1, 9)), [&](const Reply &r) { got = r; });
        QTRY_COMPARE(tr.frames.size(), 1);
        tr.inject(2, ackPayload(17, 0x10, 0));  // someone else's ACK
        QVERIFY(!got);
        tr.inject(2, ackPayload(17, 4, 0));
        QVERIFY(got && got->ok());
    }

    void requestsGoOneAtATime() {
        FakeTransport tr;
        CtLink link(&tr);
        int done = 0;
        link.get(16, opPayload(1), [&](const Reply &) { ++done; });
        link.get(17, opPayload(2), [&](const Reply &) { ++done; });
        QTRY_COMPARE(tr.frames.size(), 1);
        QTest::qWait(30);
        QCOMPARE(tr.frames.size(), 1);  // the second waits for the first
        tr.inject(16, opPayload(1, QByteArray(1, 1)));
        QTRY_COMPARE(tr.frames.size(), 2);
        tr.inject(17, opPayload(2, QByteArray(1, 1)));
        QCOMPARE(done, 2);
    }

    void timeoutFailsTheRequest() {
        FakeTransport tr;
        CtLink link(&tr);
        link.setTimeoutMs(40);
        std::optional<Reply> got;
        link.get(16, opPayload(1), [&](const Reply &r) { got = r; });
        QTRY_VERIFY_WITH_TIMEOUT(got.has_value(), 1000);
        QCOMPARE(got->error, Reply::Timeout);
    }

    void initLearnsMaxPayloadAndFragmentsWrites() {
        FakeTransport tr;
        CtLink link(&tr);
        std::optional<Reply> got;
        link.init([&](const Reply &r) { got = r; });
        QTRY_COMPARE(tr.frames.size(), 1);
        QCOMPARE(tr.frames[0].toHex(' '), QByteArray("5d 03 00 01 00 00 00 00 00 b3 c7"));
        QByteArray p;
        putU16(p, 52);
        tr.inject(1, p);
        QVERIFY(got && got->ok());
        QCOMPARE(link.maxPayload(), 52);

        // A 190-byte PEQ SET becomes 4 frames with seq +1 each.
        QByteArray set = opPayload(8);
        putF32(set, 0);
        set.append(char(10));
        for (int i = 0; i < 10; ++i) set += presets::encodeBand(i, eq::Band());
        set += presets::customTail();
        QCOMPARE(set.size(), 190 - 0 + 0);  // 7 + 160 + 23
        tr.frames.clear();
        link.set(16, set, nullptr);
        QTRY_COMPARE(tr.frames.size(), 4);
        quint16 first = 0;
        for (int i = 0; i < 4; ++i) {
            Frame f;
            QVERIFY(parseFrame(tr.frames[i], &f));
            if (i == 0) first = f.seq;
            QCOMPARE(f.seq, quint16(first + i));
        }
    }

    void guardsNeverReachTheTransport() {
        FakeTransport tr;
        CtLink link(&tr);
        int refused = 0, total = 0;
        auto expectRefused = [&](bool isSet, quint16 cmd, const QByteArray &payload) {
            ++total;
            const auto cb = [&](const Reply &r) { if (r.error == Reply::Refused) ++refused; };
            if (isSet) link.set(cmd, payload, cb);
            else link.get(cmd, payload, cb);
        };
        QByteArray bitLdac, bitOther, badValue, withBit;
        putU32(bitLdac, 0x02); putU32(bitLdac, 1);
        putU32(bitOther, 0x01); putU32(bitOther, 1);
        putU32(badValue, 0x20); putU32(badValue, 3);
        expectRefused(true, 5, opPayload(1));                       // device reset
        expectRefused(false, 5, opPayload(1));
        expectRefused(true, 5, QByteArray());
        expectRefused(true, 49, opPayload(4, QByteArray::fromHex("01000000")));  // power action
        expectRefused(false, 49, opPayload(4));
        expectRefused(true, 16, opPayload(4));                      // a GET op used as SET
        expectRefused(true, 32, opPayload(4, QByteArray(4, 1)));    // not on the allowlist
        expectRefused(true, 34, opPayload(4, QByteArray(8, 1)));    // 34/4 changes LDAC
        expectRefused(true, 34, opPayload(0x20, bitLdac));          // 34/0x20 with another bit
        expectRefused(true, 34, opPayload(0x20, bitOther));
        expectRefused(true, 34, opPayload(0x20, badValue));
        expectRefused(true, 48, opPayload(4, QByteArray(4, 1)));
        expectRefused(true, 17, opPayload(0x10, QByteArray(1, 7))); // mute is 0/1
        expectRefused(true, 16, opPayload(8, QByteArray(3, 0)));    // truncated bands
        expectRefused(false, 17, opPayload(4));                     // SET op sent as GET
        expectRefused(false, 34, opPayload(0x20));
        QTRY_COMPARE(refused, total);
        QCOMPARE(tr.frames.size(), 0);

        // Positive control: allowlisted requests do go out.
        QByteArray ok;
        putU32(ok, 0x20); putU32(ok, 2);
        link.set(34, opPayload(0x20, ok), nullptr);
        link.set(17, opPayload(4, QByteArray(1, 3)), nullptr);
        link.get(16, opPayload(4), nullptr);
        QTRY_COMPARE(tr.frames.size(), 1);  // one at a time, the first is out
    }

    void refusalReasonsAreStable() {
        QVERIFY(!refusalReason(5, opPayload(1), true).isEmpty());
        QVERIFY(!refusalReason(49, opPayload(4), false).isEmpty());
        QVERIFY(refusalReason(17, opPayload(2), false).isEmpty());
        QVERIFY(refusalReason(16, opPayload(0x10), false).isEmpty());
    }

    // ---- HID discovery ------------------------------------------------------
    void hidFindDeviceReadsUevent() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        auto make = [&](const QString &name, const QByteArray &uevent) {
            QVERIFY(QDir().mkpath(root.path() + "/" + name + "/device"));
            QFile f(root.path() + "/" + name + "/device/uevent");
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(uevent);
        };
        QCOMPARE(HidTransport::findDevice(root.path()), QString());
        make(QStringLiteral("hidraw0"), "HID_ID=0003:0000046D:0000C52B\n");
        make(QStringLiteral("hidraw3"), "DRIVER=hid-generic\nHID_ID=0003:0000041E:000032B9\n");
        QCOMPARE(HidTransport::findDevice(root.path()), QStringLiteral("/dev/hidraw3"));
    }

    // ---- presets ------------------------------------------------------------
    void presetsLoadSkipInvalidAndSort() {
        const auto list = presets::loadDirectory(kDataDir);
        QStringList names;
        for (const auto &p : list) names << p.name;
        // Main by order, then Music, then Game Genre; broken and invalid files are skipped.
        QCOMPARE(names, (QStringList{"Music", "Movies", "Short", "Alpha Genre"}));
        QCOMPARE(list[1].bands.size(), 10);
        QCOMPARE(list[2].bands.size(), 4);
        QCOMPARE(list[2].preamp, -1.5);
        QCOMPARE(list[2].bands[3].filter, int(eq::HighShelf));
        QCOMPARE(list[1].bands[0].filter, int(eq::LowShelf));
    }

    void tails() {
        QCOMPARE(presets::tailFor(QStringLiteral("00000000-0000-1000-8000-000000000003"), QStringLiteral("Movies")).toHex(' '),
                 QByteArray("03 00 00 00 00 00 00 80 00 10 00 00 00 00 00 00 06 4d 6f 76 69 65 73"));
        QCOMPARE(presets::customTail().toHex(' '), QByteArray("00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 06 43 75 73 74 6f 6d"));
        QString id, name;
        QVERIFY(presets::parseTail(presets::tailFor(QStringLiteral("11111111-2222-3333-4444-555555555555"), QStringLiteral("Short")), &id, &name));
        QCOMPARE(id, QStringLiteral("11111111-2222-3333-4444-555555555555"));
        QCOMPARE(name, QStringLiteral("Short"));
    }

    void tailNamesAreCutOnACharacterBoundary() {
        const QString id = QStringLiteral("11111111-2222-3333-4444-555555555555");
        // 31 ASCII bytes + a 2-byte character: the character does not fit, so it goes whole.
        const QString name = QString(31, 'a') + QStringLiteral("ó") + QStringLiteral("tail");
        const QByteArray tail = presets::tailFor(id, name, 32);
        QCOMPARE(int(uchar(tail[16])), 31);
        QCOMPARE(tail.size(), 16 + 1 + 31);
        QString gotId, gotName;
        QVERIFY(presets::parseTail(tail, &gotId, &gotName));
        QCOMPARE(gotName, QString(31, 'a'));
        // Fits exactly: 30 + 2 bytes.
        const QByteArray fits = presets::tailFor(id, QString(30, 'a') + QStringLiteral("ó"), 32);
        QCOMPARE(int(uchar(fits[16])), 32);
        QCOMPARE(presets::truncateUtf8(QStringLiteral("żółw żółw"), 5), QStringLiteral("żó").toUtf8());
        QCOMPARE(presets::truncateUtf8(QStringLiteral("abc"), 32), QByteArray("abc"));
        QCOMPARE(presets::truncateUtf8(QStringLiteral("😀😀"), 6), QStringLiteral("😀").toUtf8());
    }

    void ownPresetsSortFirst() {
        QTemporaryDir dir;
        presets::Preset own;
        own.id = presets::newId();
        own.name = "Zzz";
        own.category = presets::ownCategory();
        own.bands = {{1000, 1, 1.41, 1}};
        QVERIFY(presets::save(dir.path(), &own));
        QVERIFY(own.path.endsWith(own.id + ".json"));
        for (const QFileInfo &fi : QDir(kDataDir).entryInfoList({"*.json"}, QDir::Files))
            QFile::copy(fi.absoluteFilePath(), dir.filePath(fi.fileName()));
        const auto list = presets::loadDirectory(dir.path());
        QCOMPARE(list.first().name, QStringLiteral("Zzz"));
        QCOMPARE(list.size(), 5);
    }

    void shortPresetIsPaddedWithDisabledBands() {
        const auto list = presets::loadDirectory(kDataDir);
        const presets::Preset *shortPreset = nullptr;
        for (const auto &p : list)
            if (p.name == "Short") shortPreset = &p;
        QVERIFY(shortPreset);
        QList<eq::Band> device;
        for (int i = 0; i < 10; ++i) {
            eq::Band b;
            b.index = i + 1;  // a device numbering from 1 must be kept as is
            b.frequency = 100.0 * (i + 1);
            b.gain = 5;
            b.enabled = true;
            device << b;
        }
        const auto mapped = presets::bandsForDevice(*shortPreset, device);
        QCOMPARE(mapped.size(), 10);
        QCOMPARE(mapped[0].index, 1);
        QCOMPARE(mapped[0].frequency, 100.0);
        QVERIFY(mapped[3].enabled);
        for (int i = 4; i < 10; ++i) {
            QVERIFY(!mapped[i].enabled);
            QCOMPARE(mapped[i].gain, 0.0);
            QCOMPARE(mapped[i].q, 1.41);
            QCOMPARE(mapped[i].filter, int(eq::Peaking));
            QCOMPARE(mapped[i].frequency, device[i].frequency);
            QCOMPARE(mapped[i].index, i + 1);
        }
        const QByteArray payload = presets::buildSetPayload(-1.5, mapped, presets::tailFor(shortPreset->id, shortPreset->name));
        QCOMPARE(payload.size(), 7 + 160 + 17 + 5);
        QCOMPARE(getU16(payload, 0), quint16(8));
        QCOMPARE(getF32(payload, 2), -1.5f);
        QCOMPARE(uchar(payload[6]), uchar(10));
        QCOMPARE(uchar(payload[7]), uchar(1));  // first band idx
    }

    // ---- EQ math ------------------------------------------------------------
    void eqMathSanity() {
        QCOMPARE(eq::curveFrequencies().size(), 240);
        QCOMPARE(eq::curveFrequencies().first(), 20.0);
        QVERIFY(qAbs(eq::curveFrequencies().last() - 20000.0) < 1e-6);

        eq::Band peak;
        peak.frequency = 1000; peak.gain = 6; peak.q = 1.41; peak.filter = eq::Peaking; peak.enabled = true;
        QVERIFY(qAbs(eq::bandResponseDb(peak, 1000) - 6.0) < 0.01);
        QVERIFY(qAbs(eq::bandResponseDb(peak, 20)) < 0.2);

        eq::Band low = peak;
        low.filter = eq::LowShelf; low.frequency = 200; low.q = 0.71;
        QVERIFY(qAbs(eq::bandResponseDb(low, 20) - 6.0) < 0.2);
        QVERIFY(qAbs(eq::bandResponseDb(low, 15000)) < 0.2);
        eq::Band high = low;
        high.filter = eq::HighShelf; high.frequency = 4000;
        QVERIFY(qAbs(eq::bandResponseDb(high, 20000) - 6.0) < 0.6);
        QVERIFY(qAbs(eq::bandResponseDb(high, 50)) < 0.2);

        eq::Band lp = peak;
        lp.filter = eq::LowPass; lp.frequency = 1000; lp.q = 0.707;
        QVERIFY(qAbs(eq::bandResponseDb(lp, 1000) + 3.0) < 0.1);
        QVERIFY(eq::bandResponseDb(lp, 10000) < -30);
        eq::Band ap = peak;
        ap.filter = eq::AllPass;
        QVERIFY(qAbs(eq::bandResponseDb(ap, 3000)) < 0.01);

        peak.enabled = false;
        QCOMPARE(eq::bandResponseDb(peak, 1000), 0.0);
        peak.enabled = true;
        const auto total = eq::totalCurve(-2.0, {peak}, true);
        QVERIFY(total.size() == 240);
        const auto flat = eq::totalCurve(-2.0, {peak}, false);
        for (double v : flat) QCOMPARE(v, 0.0);
    }
};

// ---- backend against the simulated speaker -------------------------------------

class BackendTests : public QObject {
    Q_OBJECT

    SimulatedTransport *sim = nullptr;
    Backend *backend = nullptr;
    // A copy of the test presets: edits write own presets, never into the repo.
    QTemporaryDir presetDir;

    void start() {
        QDir().mkpath(presetDir.path());
        for (const QFileInfo &fi : QDir(kDataDir).entryInfoList({"*.json"}, QDir::Files))
            QFile::copy(fi.absoluteFilePath(), presetDir.filePath(fi.fileName()));
        Backend::Options o;
        o.presetDirectory = presetDir.path();
        o.autoConnect = false;
        o.watchDevices = false;
        o.transportFactory = [this](const QString &, QObject *parent) -> Transport * {
            sim = new SimulatedTransport(parent);
            return sim;
        };
        backend = new Backend(o, this);
        backend->connectDevice();
        QTRY_COMPARE_WITH_TIMEOUT(backend->state(), QStringLiteral("connected"), 5000);
    }

private slots:
    void init() { start(); }
    void cleanup() {
        delete backend;
        backend = nullptr;
        sim = nullptr;
        for (const QFileInfo &fi : QDir(presetDir.path()).entryInfoList(QDir::Files)) QFile::remove(fi.absoluteFilePath());
    }

    // The files in the preset folder that an edit created.
    QStringList ownFiles() {
        QStringList out;
        for (const QFileInfo &fi : QDir(presetDir.path()).entryInfoList({"*.json"}, QDir::Files))
            if (!QFile::exists(kDataDir + "/" + fi.fileName())) out << fi.absoluteFilePath();
        return out;
    }
    QByteArray fileBytes(const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    QVariantMap presetEntry(const QString &id) {
        for (const QVariant &v : backend->presets())
            if (v.toMap()["id"].toString() == id) return v.toMap();
        return {};
    }
    // Waits until the quiet period has passed and the write has been acked.
    void settle() {
        QTest::qWait(200);
        QTRY_VERIFY_WITH_TIMEOUT(!backend->syncing(), 3000);
    }

    void connectFillsEveryProperty() {
        QCOMPARE(backend->problem(), QString());
        QCOMPARE(backend->transport(), QStringLiteral("usb"));
        QCOMPARE(backend->serial(), QStringLiteral("DEMO-XF1"));
        QCOMPARE(backend->source(), 2);
        QCOMPARE(backend->volumeMax(), 32);
        QCOMPARE(backend->volume(), 15);
        QVERIFY(!backend->muted());
        QCOMPARE(backend->desktopMode(), 4);
        QVERIFY(backend->peqEnabled());
        QCOMPARE(backend->bands().size(), 10);
        const QVariantMap b0 = backend->bands()[0].toMap();
        QCOMPARE(b0["index"].toInt(), 0);
        QCOMPARE(b0["frequency"].toDouble(), 31.0);
        QCOMPARE(b0["filter"].toInt(), 0x80);
        QVERIFY(b0["enabled"].toBool());
        QCOMPARE(backend->presetName(), QStringLiteral("Warm"));
        QCOMPARE(backend->presetId(), QStringLiteral("fb0e3d0e-dea0-5b52-acaa-8c56dfdb8815"));
        const QVariantMap lim = backend->peqLimits();
        QCOMPARE(lim["preampMax"].toDouble(), 12.0);
        QCOMPARE(lim["preampMin"].toDouble(), -12.0);
        QCOMPARE(lim["frequencyMin"].toDouble(), 20.0);
        QCOMPARE(lim["frequencyMax"].toDouble(), 20000.0);
        QCOMPARE(lim["qMin"].toDouble(), 0.01);
        QCOMPARE(lim["qMax"].toDouble(), 10.0);
        QCOMPARE(lim["filters"].toInt(), 0xd7);
        QCOMPARE(lim["maxBands"].toInt(), 10);
        QCOMPARE(backend->curve().size(), 240);
        QCOMPARE(backend->bandCurves().size(), 10);
        QCOMPARE(backend->curveFrequencies().size(), 240);
        QCOMPARE(backend->presets().size(), 4);
        QVERIFY(!backend->syncing());
        // The guard let only reads through during the connect sequence.
        for (const Packet &p : sim->receivedPackets()) QVERIFY(refusalReason(p.cmd, p.payload, false).isEmpty() || p.cmd == 1);
    }

    void manyEditsBecomeOneSet() {
        sim->clearRecords();
        for (int i = 1; i <= 20; ++i) backend->setBand(4, 500, 0.5 * (i % 10), 1.41, 1, true);
        QVERIFY(backend->syncing());
        QCOMPARE(backend->presetName(), QStringLiteral("My preset"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend->syncing() && !packetsFor(sim, 16, 8).isEmpty(), 3000);
        QTest::qWait(300);
        const QList<Packet> sets = packetsFor(sim, 16, 8);
        QCOMPARE(sets.size(), 1);
        QCOMPARE(sets[0].payload.size(), 7 + 160 + 26);
        // The speaker's preset is not one of the files, so the edit made "My preset".
        const QString id = backend->presetId();
        QCOMPARE(sets[0].payload.right(26), presets::tailFor(id, QStringLiteral("My preset")));
        // The write carries the last edit (i = 20 -> gain 0).
        QCOMPARE(getF32(sets[0].payload, 7 + 16 * 4 + 5), 0.0f);
        QCOMPARE(sim->peqTail(), presets::tailFor(id, QStringLiteral("My preset")));
    }

    void editingAnUnknownPresetMakesMyPreset() {
        QCOMPARE(backend->presetName(), QStringLiteral("Warm"));  // the speaker's, not in the folder
        backend->setBand(4, 500, 2, 1.41, 1, true);
        QCOMPARE(backend->presetName(), QStringLiteral("My preset"));
        const QString id = backend->presetId();
        QVERIFY(QUuid::fromString(id) != QUuid() && id != "00000000-0000-0000-0000-000000000000");
        QVERIFY(presetEntry(id)["own"].toBool());
        QCOMPARE(presetEntry(id)["category"].toString(), QStringLiteral("Mine"));
        settle();
        QCOMPARE(ownFiles().size(), 1);
        QVERIFY(ownFiles()[0].endsWith(id + ".json"));
        // Another edit updates it in place: still one file, one preset, one name.
        backend->setBand(4, 500, 3, 1.41, 1, true);
        settle();
        QCOMPARE(ownFiles().size(), 1);
        QCOMPARE(backend->presets().size(), 5);
        QCOMPARE(backend->presetId(), id);
        // It round-trips through the loader, spare bands included.
        backend->setBand(9, 16000, 0, 1.41, 1, false);
        settle();
        const auto list = presets::loadDirectory(presetDir.path());
        QCOMPARE(list.first().id, id);
        QCOMPARE(list.first().category, QStringLiteral("Mine"));
        QCOMPARE(list.first().bands.size(), 10);
        QCOMPARE(list.first().bands[4].gain, 3.0);
        QVERIFY(list.first().bands[0].enabled);
        QVERIFY(!list.first().bands[9].enabled);
    }

    void editingABundledPresetClonesIt() {
        const QString music = QStringLiteral("11111111-2222-3333-4444-555555555555");  // "Short"
        const QString original = presetDir.filePath("short.json");
        const QByteArray before = fileBytes(original);
        QVERIFY(!before.isEmpty());
        backend->applyPreset(music);
        settle();
        QCOMPARE(backend->presetName(), QStringLiteral("Short"));
        QVERIFY(ownFiles().isEmpty());  // applying alone writes nothing

        sim->clearRecords();
        backend->setBand(2, 125, 4, 1.41, 1, true);
        QCOMPARE(backend->presetName(), QStringLiteral("Short copy"));
        const QString id = backend->presetId();
        QVERIFY(id != music);
        settle();
        QCOMPARE(ownFiles().size(), 1);
        QCOMPARE(fileBytes(original), before);
        const auto list = presets::loadDirectory(presetDir.path());
        QCOMPARE(list.first().name, QStringLiteral("Short copy"));
        QCOMPARE(list.first().category, QStringLiteral("Mine"));
        QCOMPARE(list.first().bands[2].gain, 4.0);
        QCOMPARE(list.first().preamp, -1.5);
        // The speaker was told the copy's id and name.
        QCOMPARE(sim->peqTail(), presets::tailFor(id, QStringLiteral("Short copy")));

        // A second edit updates the same copy.
        backend->setBand(2, 125, 5, 1.41, 1, true);
        settle();
        QCOMPARE(ownFiles().size(), 1);
        QCOMPARE(backend->presetId(), id);
        QCOMPARE(presets::loadDirectory(presetDir.path()).first().bands[2].gain, 5.0);
        QCOMPARE(fileBytes(original), before);

        // Applying the original again and editing makes a differently named copy.
        backend->applyPreset(music);
        settle();
        backend->setPreamp(1);
        QCOMPARE(backend->presetName(), QStringLiteral("Short copy 2"));
        settle();
        QCOMPARE(ownFiles().size(), 2);
        // Own presets come first in the list.
        const QVariantList shown = backend->presets();
        QVERIFY(shown[0].toMap()["own"].toBool());
        QVERIFY(shown[1].toMap()["own"].toBool());
        QVERIFY(!shown[2].toMap()["own"].toBool());
        QCOMPARE(shown[2].toMap()["category"].toString(), QStringLiteral("Main"));
    }

    void editsAreKeptWhenAnotherPresetIsApplied() {
        backend->setBand(1, 62, 6, 1.41, 1, true);
        const QString id = backend->presetId();
        backend->applyPreset(QStringLiteral("11111111-2222-3333-4444-555555555555"));  // before the quiet period
        settle();
        QCOMPARE(ownFiles().size(), 1);
        for (const auto &p : presets::loadDirectory(presetDir.path()))
            if (p.id == id) QCOMPARE(p.bands[1].gain, 6.0);
    }

    void renameSavesAndResendsTheTail() {
        backend->setBand(4, 500, 2, 1.41, 1, true);
        const QString id = backend->presetId();
        settle();
        backend->renamePreset(id, QStringLiteral("  Bass heavy  "));
        QCOMPARE(backend->presetName(), QStringLiteral("Bass heavy"));
        QCOMPARE(presetEntry(id)["name"].toString(), QStringLiteral("Bass heavy"));
        QCOMPARE(presets::loadDirectory(presetDir.path()).first().name, QStringLiteral("Bass heavy"));
        settle();
        QCOMPARE(sim->peqTail(), presets::tailFor(id, QStringLiteral("Bass heavy")));
        // Empty names and bundled presets are refused; a taken name is made unique.
        backend->renamePreset(id, QStringLiteral("   "));
        QCOMPARE(backend->presetName(), QStringLiteral("Bass heavy"));
        backend->renamePreset(QStringLiteral("11111111-2222-3333-4444-555555555555"), QStringLiteral("Hijack"));
        QCOMPARE(presetEntry(QStringLiteral("11111111-2222-3333-4444-555555555555"))["name"].toString(), QStringLiteral("Short"));
        backend->renamePreset(id, QStringLiteral("music"));
        QCOMPARE(backend->presetName(), QStringLiteral("music 2"));
        backend->renamePreset(id, QStringLiteral("music 2"));  // its own name is not a clash
        QCOMPARE(backend->presetName(), QStringLiteral("music 2"));
        settle();
    }

    // Bypassed, the curve is flat but enabledCurve still shows the bands.
    void bypassKeepsTheEnabledCurve() {
        backend->setBand(4, 500, 6, 1.41, 1, true);
        auto peak = [](const QVariantList &c) { double m = 0; for (const QVariant &v : c) m = qMax(m, qAbs(v.toDouble())); return m; };
        QCOMPARE(backend->enabledCurve(), backend->curve());
        QVERIFY(peak(backend->curve()) > 5);
        backend->setPeqEnabled(false);
        QTRY_VERIFY(!backend->peqEnabled());
        QCOMPARE(peak(backend->curve()), 0.0);
        QVERIFY(peak(backend->enabledCurve()) > 5);
        backend->setPeqEnabled(true);
        settle();
    }

    // Choosing a preset or editing a band while bypassed turns the equalizer on.
    void presetOrEditTurnsTheEqualizerOn() {
        backend->setPeqEnabled(false);
        settle();
        QVERIFY(!backend->peqEnabled());
        backend->applyPreset(QStringLiteral("11111111-2222-3333-4444-555555555555"));
        settle();
        QVERIFY(backend->peqEnabled());
        QCOMPARE(backend->presetName(), QStringLiteral("Short"));
        backend->setPeqEnabled(false);
        settle();
        backend->setBand(4, 500, 2, 1.41, 1, true);
        settle();
        QVERIFY(backend->peqEnabled());
        // The speaker agrees, read back.
        backend->disconnectDevice();
        backend->connectDevice();
        QTRY_COMPARE(backend->state(), QStringLiteral("connected"));
        QTRY_VERIFY(backend->peqEnabled());
    }

    void deleteRemovesTheFileAndGoesCustom() {
        backend->setBand(4, 500, 2, 1.41, 1, true);
        const QString id = backend->presetId();
        settle();
        QCOMPARE(ownFiles().size(), 1);
        backend->deletePreset(QStringLiteral("11111111-2222-3333-4444-555555555555"));  // bundled: refused
        QCOMPARE(backend->presets().size(), 5);
        sim->clearRecords();
        backend->deletePreset(id);
        QVERIFY(ownFiles().isEmpty());
        QCOMPARE(backend->presets().size(), 4);
        QCOMPARE(backend->presetName(), QStringLiteral("Custom"));
        QCOMPARE(backend->presetId(), QStringLiteral("00000000-0000-0000-0000-000000000000"));
        // The speaker is told the bands are nobody's preset any more.
        settle();
        QCOMPARE(sim->peqTail(), presets::customTail());
        QCOMPARE(backend->presetName(), QStringLiteral("Custom"));
        QVERIFY(ownFiles().isEmpty());  // and no new preset came of it
        QVERIFY(QFile::exists(presetDir.filePath("short.json")));
    }

    void longNamesAreShortenedOnlyInTheTail() {
        backend->setBand(4, 500, 2, 1.41, 1, true);
        const QString id = backend->presetId();
        backend->renamePreset(id, QStringLiteral("A rather long name that does not fit the tail"));
        settle();
        QCOMPARE(sim->peqTail().size(), 17 + 32);
        // The speaker's echo carries the shortened name; the list keeps the full one.
        QTest::qWait(100);
        QCOMPARE(backend->presetId(), id);
        QCOMPARE(backend->presetName(), QStringLiteral("A rather long name that does not fit the tail"));
    }

    void editsAreClampedToTheLimits() {
        backend->setBand(2, 5, 99, 50, 0x20 /*notch: not supported*/, true);
        const QVariantMap b = backend->bands()[2].toMap();
        QCOMPARE(b["frequency"].toDouble(), 20.0);
        QCOMPARE(b["gain"].toDouble(), 12.0);
        QCOMPARE(b["q"].toDouble(), 10.0);
        QCOMPARE(b["filter"].toInt(), 1);
        backend->setPreamp(-40);
        QCOMPARE(backend->preamp(), -12.0);
        QTRY_VERIFY_WITH_TIMEOUT(!backend->syncing(), 3000);
    }

    void applyPresetSendsItsOwnTail() {
        sim->clearRecords();
        const QString id = QStringLiteral("11111111-2222-3333-4444-555555555555");
        backend->applyPreset(id);
        QCOMPARE(backend->presetName(), QStringLiteral("Short"));
        QCOMPARE(backend->presetId(), id);
        QVERIFY(backend->syncing());
        QTRY_VERIFY_WITH_TIMEOUT(!packetsFor(sim, 16, 8).isEmpty(), 3000);
        const QByteArray payload = packetsFor(sim, 16, 8)[0].payload;
        QCOMPARE(payload.right(22), presets::tailFor(id, QStringLiteral("Short")));
        QCOMPARE(getF32(payload, 2), -1.5f);
        QCOMPARE(uchar(payload[6]), uchar(10));
        // Bands 4..9 padded: disabled, at the device's frequencies.
        QCOMPARE(uchar(payload[7 + 16 * 5 + 15]), uchar(0));
        QCOMPARE(getF32(payload, 7 + 16 * 5 + 1), 1000.0f);
        QCOMPARE(uchar(payload[7 + 16 * 0 + 15]), uchar(1));
        QTRY_VERIFY_WITH_TIMEOUT(!backend->syncing(), 3000);
        // The speaker's echo (cmd 16 event) agrees with what we showed.
        QTest::qWait(50);
        QCOMPARE(backend->presetName(), QStringLiteral("Short"));
        QCOMPARE(backend->presetId(), id);
        QCOMPARE(sim->peqTail(), presets::tailFor(id, QStringLiteral("Short")));
    }

    void volumeEventArrivesAfterTheAck() {
        backend->setVolume(20);
        QCOMPARE(backend->volume(), 20);  // optimistic
        QTRY_VERIFY_WITH_TIMEOUT(!backend->syncing(), 3000);
        QTest::qWait(50);
        QCOMPARE(sim->volume(), 20);
        QCOMPARE(backend->volume(), 20);
        // A change made on the speaker itself arrives only as an event.
        sim->injectEvent(17, opPayload(2, QByteArray(1, 7)));
        QTRY_COMPARE_WITH_TIMEOUT(backend->volume(), 7, 2000);
        sim->injectEvent(17, opPayload(8, QByteArray(1, 1)));
        QTRY_VERIFY_WITH_TIMEOUT(backend->muted(), 2000);
        backend->setMuted(false);
        QTRY_VERIFY_WITH_TIMEOUT(!sim->muted() && !backend->syncing(), 3000);
        QVERIFY(!backend->muted());
    }

    void volumeIsClampedToTheRange() {
        backend->setVolume(500);
        QCOMPARE(backend->volume(), 32);
        QTRY_VERIFY_WITH_TIMEOUT(!backend->syncing(), 3000);
    }

    // Both directions, as the speaker reports them: pulling the cable sends no
    // 48 event, only playback status (50) and the volume events.
    void sourceChangeFollowsTheSpeaker() {
        sim->clearRecords();
        sim->changeSource(1);  // cable out: Bluetooth, range 0..16, level 3
        QTRY_COMPARE_WITH_TIMEOUT(backend->source(), 1, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(backend->volumeMax(), 16, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(backend->volume(), 3, 2000);
        sim->changeSource(2);  // cable in: USB, range 0..32, level 15
        QTRY_COMPARE_WITH_TIMEOUT(backend->source(), 2, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(backend->volumeMax(), 32, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(backend->volume(), 15, 2000);
        // The events are enough: the backend reads nothing back.
        QCOMPARE(packetsFor(sim, 17, 1).size() + packetsFor(sim, 17, 2).size(), 0);
    }

    void desktopModeAndPeqEnable() {
        sim->clearRecords();
        backend->setDesktopMode(2);
        QCOMPARE(backend->desktopMode(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!backend->syncing(), 3000);
        QCOMPARE(sim->desktopMode(), 2);
        const Packet p = packetsFor(sim, 34, 0x20).value(0);
        QCOMPARE(p.payload.toHex(' '), QByteArray("20 00 20 00 00 00 02 00 00 00"));
        backend->setDesktopMode(3);  // not a mode: ignored
        QCOMPARE(backend->desktopMode(), 2);

        backend->setPeqEnabled(false);
        QVERIFY(!backend->peqEnabled());
        for (const QVariant &v : backend->curve()) QCOMPARE(v.toDouble(), 0.0);
        QTRY_VERIFY_WITH_TIMEOUT(!sim->peqEnabled() && !backend->syncing(), 3000);
    }

    void disconnectGoesIdleAndReconnects() {
        sim->disconnectNow();
        QTRY_COMPARE_WITH_TIMEOUT(backend->state(), QStringLiteral("idle"), 2000);
        backend->connectDevice();
        QTRY_COMPARE_WITH_TIMEOUT(backend->state(), QStringLiteral("connected"), 5000);
    }
};

class ProblemTests : public QObject {
    Q_OBJECT
private slots:
    void failedOpenBecomesAnErrorWithItsCode() {
        Backend::Options o;
        o.presetDirectory = kDataDir;
        o.autoConnect = false;
        o.watchDevices = false;
        o.transportFactory = [](const QString &, QObject *parent) -> Transport * {
            auto *s = new SimulatedTransport(parent);
            s->setFailOpen(QStringLiteral("hidPermission"));
            return s;
        };
        Backend b(o);
        b.connectDevice();
        QCOMPARE(b.state(), QStringLiteral("connecting"));
        QTRY_COMPARE_WITH_TIMEOUT(b.state(), QStringLiteral("error"), 2000);
        QCOMPARE(b.problem(), QStringLiteral("hidPermission"));
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    int rc = 0;
    {
        ProtocolTests t;
        rc |= QTest::qExec(&t, argc, argv);
    }
    {
        BackendTests t;
        rc |= QTest::qExec(&t, argc, argv);
    }
    {
        ProblemTests t;
        rc |= QTest::qExec(&t, argc, argv);
    }
    return rc;
}

#include "protocol_tests.moc"
