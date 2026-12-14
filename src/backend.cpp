// Backend: ties the transports, the protocol link, the presets and the EQ
// math together and exposes the speaker's state to QML (see backend.h).

#include "backend.h"

#include <QFileSystemWatcher>
#include <QTimer>
#include <QUuid>
#include <cmath>
#include <memory>

#include "bletransport.h"
#include "ctlink.h"
#include "ctprotocol.h"
#include "eqmath.h"
#include "hidtransport.h"
#include "presets.h"
#include "simulatedtransport.h"

using namespace ct;

namespace {

const QString kZeroUuid = QStringLiteral("00000000-0000-0000-0000-000000000000");

struct Limits {
    double preampMin = -12, preampMax = 12, preampStep = 0.1;
    double freqMin = 20, freqMax = 20000;
    double gainMin = -12, gainMax = 12, gainStep = 0.1;
    double qMin = 0.01, qMax = 10, qStep = 0.01;
    int filters = 0xd7;
    int maxBands = 10;
};

double clampTo(double v, double lo, double hi) {
    return std::min(std::max(v, lo), hi);
}

QVariantMap toMap(const Limits &l) {
    return {{QStringLiteral("preampMin"), l.preampMin}, {QStringLiteral("preampMax"), l.preampMax},
            {QStringLiteral("preampStep"), l.preampStep}, {QStringLiteral("frequencyMin"), l.freqMin},
            {QStringLiteral("frequencyMax"), l.freqMax}, {QStringLiteral("gainMin"), l.gainMin},
            {QStringLiteral("gainMax"), l.gainMax}, {QStringLiteral("gainStep"), l.gainStep},
            {QStringLiteral("qMin"), l.qMin}, {QStringLiteral("qMax"), l.qMax}, {QStringLiteral("qStep"), l.qStep},
            {QStringLiteral("filters"), l.filters}, {QStringLiteral("maxBands"), l.maxBands}};
}

// Single-precision values widen to noisy doubles (0.01f -> 0.00999999977);
// four decimals is far finer than any step the speaker uses.
double tidy(double v) {
    return std::round(v * 1e4) / 1e4;
}

struct Group {
    double min, max, step;
    bool valid() const { return std::isfinite(min) && std::isfinite(max) && std::isfinite(step) && max > min && step > 0; }
};

// The order inside a group is not confirmed (the speaker lists max before
// min), so min and max are taken order-independently.
Group readGroup(const QByteArray &p, int off) {
    const double a = tidy(getF32(p, off)), b = tidy(getF32(p, off + 4));
    return {std::min(a, b), std::max(a, b), tidy(getF32(p, off + 8))};
}

bool parseCaps(const QByteArray &p, Limits *out) {
    if (p.size() < 53) return false;
    Limits l;
    const Group pre = readGroup(p, 2);
    const Group g[3] = {readGroup(p, 15), readGroup(p, 27), readGroup(p, 39)};
    if (!pre.valid() || pre.max >= 1000 || !g[0].valid() || !g[1].valid() || !g[2].valid()) return false;
    // The three groups are frequency, gain and Q in some order; tell them
    // apart by magnitude: frequency reaches the kHz range, gain goes negative.
    int fi = -1, gi = -1, qi = -1;
    for (int i = 0; i < 3; ++i)
        if (g[i].max >= 1000) fi = i;
    if (fi < 0) return false;
    for (int i = 0; i < 3; ++i) {
        if (i == fi) continue;
        if (g[i].min < 0) gi = i;
        else qi = i;
    }
    if (gi < 0 || qi < 0) return false;
    l.preampMin = pre.min; l.preampMax = pre.max; l.preampStep = pre.step;
    l.freqMin = g[fi].min; l.freqMax = g[fi].max;
    l.gainMin = g[gi].min; l.gainMax = g[gi].max; l.gainStep = g[gi].step;
    l.qMin = g[qi].min; l.qMax = g[qi].max; l.qStep = g[qi].step;
    const int n = uchar(p[14]);
    if (n >= 1 && n <= 32) l.maxBands = n;
    if (getU16(p, 51) != 0) l.filters = getU16(p, 51);
    *out = l;
    return true;
}

QVariantMap bandToVariant(const eq::Band &b) {
    return {{QStringLiteral("index"), b.index}, {QStringLiteral("frequency"), b.frequency}, {QStringLiteral("gain"), b.gain},
            {QStringLiteral("q"), b.q}, {QStringLiteral("filter"), b.filter}, {QStringLiteral("enabled"), b.enabled}};
}

QVariantList toVariantList(const QVector<double> &v) {
    QVariantList l;
    l.reserve(v.size());
    for (double d : v) l << d;
    return l;
}

}  // namespace

struct Backend::Private {
    Backend *q;
    Options opts;
    bool demo = false;

    QString state = QStringLiteral("idle"), problem, problemDetail, transport, preferred = QStringLiteral("auto");
    bool syncing = false;
    int pendingWrites = 0;  // setters in flight (volume, mute, ...)
    int volumeWrites = 0;   // volume SETs in flight; hides stale events while dragging
    int peqInFlight = 0;

    QString serial;
    int source = 0, volume = 0, volumeMax = 0, desktopMode = 0;
    bool muted = false, peqEnabled = false;
    double preamp = 0;
    QList<eq::Band> bands;  // index = the speaker's own idx byte
    QString presetName, presetId;
    Limits limits;

    QVariantList freqs, curve, enabledCurve, bandCurves, presetList;
    QList<presets::Preset> presetData;
    QString presetDir;
    bool savePending = false;  // the active own preset has edits not yet in its file

    Transport *tr = nullptr;
    CtLink *link = nullptr;
    int generation = 0;  // bumped on teardown so late callbacks are ignored
    int timeouts = 0;

    QTimer coalesce;
    QFileSystemWatcher watcher;

    explicit Private(Backend *backend) : q(backend) {}

    // ---- state ----------------------------------------------------------
    void setState(const QString &s, const QString &p = QString(), const QString &detail = QString(), const QString &t = QString()) {
        state = s;
        problem = p;
        problemDetail = detail;
        transport = t;
        emit q->stateChanged();
    }

    void updateSyncing() {
        const bool s = coalesce.isActive() || peqInFlight > 0 || pendingWrites > 0;
        if (s == syncing) return;
        syncing = s;
        emit q->syncingChanged();
    }

    void recomputeCurves() {
        curve = toVariantList(eq::totalCurve(preamp, bands, peqEnabled));
        enabledCurve = peqEnabled ? curve : toVariantList(eq::totalCurve(preamp, bands, true));
        bandCurves.clear();
        for (const eq::Band &b : bands) bandCurves << QVariant::fromValue(toVariantList(eq::bandCurve(b)));
        emit q->curveChanged();
    }

    bool isConnected() const { return state == QLatin1String("connected") && link; }
    bool editing() const { return coalesce.isActive() || peqInFlight > 0; }

    // ---- connection -----------------------------------------------------
    QString chooseKind() const {
        if (preferred == QLatin1String("usb")) return QStringLiteral("usb");
        if (preferred == QLatin1String("ble")) return QStringLiteral("ble");
        return HidTransport::findDevice().isEmpty() ? QStringLiteral("ble") : QStringLiteral("usb");
    }

    Transport *makeTransport(const QString &kind) {
        if (opts.transportFactory) return opts.transportFactory(kind, q);
        if (demo) return new SimulatedTransport(q);
        if (kind == QLatin1String("usb")) return new HidTransport(q);
        return new BleTransport(q);
    }

    // `now` deletes the link and transport at once instead of later: the
    // destructor runs after the event loop has ended, when a deleteLater()
    // would never happen and the BLE link would be left open.
    void teardown(bool now = false) {
        ++generation;
        flushSave();  // an edit still waiting for its quiet period is kept
        coalesce.stop();
        pendingWrites = peqInFlight = volumeWrites = 0;
        timeouts = 0;
        if (link) {
            link->disconnect(q);
            link->abort();
            if (now) delete link; else link->deleteLater();
            link = nullptr;
        }
        if (tr) {
            tr->disconnect(q);
            if (now) delete tr; else tr->deleteLater();
            tr = nullptr;
        }
        updateSyncing();
    }

    void fail(const QString &code, const QString &detail) {
        teardown();
        setState(QStringLiteral("error"), code, detail);
        if (code == QLatin1String("hidPermission")) {
            // The node usually exists before udev has granted access; an ACL
            // change on it fires fileChanged, which retries without polling.
            const QString node = HidTransport::findDevice();
            if (!node.isEmpty() && !watcher.files().contains(node)) watcher.addPath(node);
        }
    }

    void connectNow() {
        if (state == QLatin1String("connecting") || state == QLatin1String("connected")) return;
        const QString kind = chooseKind();
        tr = makeTransport(kind);
        link = new CtLink(tr, q);
        setState(QStringLiteral("connecting"), QString(), QString(), kind == QLatin1String("usb") || kind == QLatin1String("ble") ? kind : QStringLiteral("usb"));
        timeouts = 0;

        QObject::connect(tr, &Transport::opened, q, [this] { startSession(); });
        QObject::connect(tr, &Transport::failed, q, [this](const QString &code, const QString &detail) { fail(code, detail); });
        QObject::connect(tr, &Transport::closed, q, [this](const QString &code, const QString &detail) {
            teardown();
            if (code.isEmpty()) setState(QStringLiteral("idle"));
            else setState(QStringLiteral("error"), code, detail);
        });
        QObject::connect(link, &CtLink::event, q, [this](quint16 cmd, const QByteArray &payload) { applyReply(cmd, payload, true); });
        tr->open();
    }

    // Sends a request; late replies of a torn-down session are dropped, and
    // two timeouts in a row end the session.
    void request(bool isSet, quint16 cmd, const QByteArray &payload, std::function<void(const Reply &)> cb = nullptr) {
        if (!link) return;
        const int gen = generation;
        auto wrapper = [this, gen, cb](const Reply &r) {
            if (gen != generation) return;
            if (r.error == Reply::Timeout) {
                if (++timeouts >= 2) {
                    fail(QStringLiteral("timeout"), r.detail);
                    return;
                }
            } else if (r.error != Reply::Closed) {
                timeouts = 0;
            }
            if (cb) cb(r);
        };
        if (isSet) link->set(cmd, payload, wrapper);
        else link->get(cmd, payload, wrapper);
    }

    void get(quint16 cmd, const QByteArray &payload, std::function<void(const Reply &)> cb = nullptr) { request(false, cmd, payload, cb); }

    // A user-visible write: tracked for `syncing`; onError re-reads the real value.
    void write(quint16 cmd, const QByteArray &payload, std::function<void()> onError, int *counter = nullptr) {
        if (!isConnected()) return;
        ++pendingWrites;
        if (counter) ++*counter;
        updateSyncing();
        request(true, cmd, payload, [this, onError, counter](const Reply &r) {
            --pendingWrites;
            if (counter) --*counter;
            if (!r.ok() && onError) onError();
            updateSyncing();
        });
    }

    struct Step {
        quint16 cmd;
        QByteArray payload;
    };

    void startSession() {
        const int gen = generation;
        link->init([this, gen](const Reply &r) {
            if (gen != generation) return;
            if (!r.ok()) {
                fail(r.error == Reply::Timeout ? QStringLiteral("timeout") : QStringLiteral("io"), r.detail.isEmpty() ? QStringLiteral("init failed") : r.detail);
                return;
            }
            auto steps = std::make_shared<QList<Step>>();
            *steps = {{4, opPayload(4)},  {48, opPayload(2)},  {17, opPayload(1)}, {17, opPayload(2)},    {17, opPayload(8)},
                      {34, opPayload(0x10, [] { QByteArray b; putU32(b, 0x20); return b; }())},
                      {16, opPayload(1)}, {16, opPayload(0x10)}, {16, opPayload(4)}};
            runStep(steps, 0);
        });
    }

    void runStep(std::shared_ptr<QList<Step>> steps, int i) {
        if (i >= steps->size()) {
            recomputeCurves();
            setState(QStringLiteral("connected"), QString(), QString(), tr ? (tr->kind() == QLatin1String("ble") ? QStringLiteral("ble") : QStringLiteral("usb")) : QString());
            return;
        }
        const Step s = steps->at(i);
        get(s.cmd, s.payload, [this, steps, i, s](const Reply &r) {
            if (r.ok()) {
                applyReply(s.cmd, r.payload, false);
            } else if (r.error == Reply::Timeout) {
                fail(QStringLiteral("timeout"), r.detail);
                return;
            } else if (r.error != Reply::Status && r.error != Reply::Refused) {
                fail(QStringLiteral("io"), r.detail);
                return;
            }  // Status: the speaker does not support this read; keep defaults.
            runStep(steps, i + 1);
        });
    }

    // ---- incoming values (read replies and events share one parser) --------
    void applyReply(quint16 cmd, const QByteArray &p, bool fromEvent) {
        if (p.size() < 2) return;
        const int op = getU16(p, 0);
        switch (cmd) {
        case 4:
            if (op == 4) {
                serial = QString::fromLatin1(p.mid(2)).trimmed();
                emit q->deviceChanged();
            }
            break;
        case 48:
        case 50:
            // The input: 48/2 answers a read and is sent when the USB cable
            // goes in; pulling it out sends only playback status 50/2, whose
            // first field is the same source. The speaker follows either with
            // 17/1 and 17/2 events for the range and the level it remembers
            // for that input, so nothing is re-read here (a read at this
            // moment can still return the old input's level).
            if (op == 2 && p.size() >= 6) {
                const int s = int(getU32(p, 2));
                if (s == 1 || s == 2 || s == 4) {
                    if (s != source) {
                        source = s;
                        emit q->deviceChanged();
                    }
                }
            }
            break;
        case 17:
            if (p.size() < 3) break;
            if (op == 1) volumeMax = uchar(p[2]);  // first byte = max (observed 0x10 BT, 0x20 USB)
            else if (op == 2) {
                if (fromEvent && volumeWrites > 0) break;  // our own drag is newer than this echo
                volume = uchar(p[2]);
            } else if (op == 8) muted = p[2] != 0;
            else break;
            emit q->volumeChanged();
            break;
        case 32:
            break;  // the binary twin of desktopMode; FId 34 carries the full value
        case 34:
            if (op == 0x10 && p.size() >= 10 && getU32(p, 2) == 0x20) {
                const quint32 v = getU32(p, 6);
                desktopMode = (v == 1 || v == 2 || v == 4) ? int(v) : 0;
                emit q->desktopModeChanged();
            }
            break;
        case 16:
            if (op == 1 && p.size() >= 3) {
                peqEnabled = p[2] != 0;
                recomputeCurves();
                emit q->peqChanged();
            } else if (op == 4) {
                if (fromEvent && editing()) break;  // do not snap a node back while it is dragged
                applyBands(p);
            } else if (op == 0x10) {
                Limits l;
                limits = parseCaps(p, &l) ? l : Limits();
                emit q->peqChanged();
            }
            break;
        default:
            break;
        }
    }

    void applyBands(const QByteArray &p) {
        if (p.size() < 7) return;
        const int n = uchar(p[6]);
        if (p.size() < 7 + 16 * n) return;
        QList<eq::Band> list;
        for (int i = 0; i < n; ++i) {
            const int o = 7 + 16 * i;
            eq::Band b;
            b.index = uchar(p[o]);
            b.frequency = tidy(getF32(p, o + 1));
            b.gain = tidy(getF32(p, o + 5));
            b.q = tidy(getF32(p, o + 9));
            b.filter = getU16(p, o + 13);
            b.enabled = p[o + 15] != 0;
            list << b;
        }
        preamp = tidy(getF32(p, 2));
        bands = list;
        QString id, name;
        if (presets::parseTail(p.mid(7 + 16 * n), &id, &name)) {
            presetId = id;
            const presets::Preset *known = find(id);
            // The tail's name may be shortened; an own preset has its full one.
            presetName = known && presets::isOwn(*known) ? known->name : name;
        } else {
            presetId.clear();
            presetName.clear();
        }
        recomputeCurves();
        emit q->peqChanged();
    }

    void refreshPeq() {
        get(16, opPayload(1), [this](const Reply &r) { if (r.ok()) applyReply(16, r.payload, false); });
        get(16, opPayload(4), [this](const Reply &r) { if (r.ok()) applyReply(16, r.payload, false); });
    }

    // ---- own presets ----------------------------------------------------
    presets::Preset *find(const QString &id) {
        for (presets::Preset &p : presetData)
            if (p.id.compare(id, Qt::CaseInsensitive) == 0) return &p;
        return nullptr;
    }

    // `base` made unique among all preset names (case-insensitively) by
    // appending " 2", " 3", ...; the preset `exceptId` does not count. Capped
    // below the loader's 255-byte limit, which would drop the file otherwise.
    QString uniqueName(const QString &base, const QString &exceptId = QString()) {
        const QString root = QString::fromUtf8(presets::truncateUtf8(base, 240));
        auto taken = [&](const QString &n) {
            for (const presets::Preset &p : presetData)
                if (p.id.compare(exceptId, Qt::CaseInsensitive) != 0 && p.name.compare(n, Qt::CaseInsensitive) == 0) return true;
            return false;
        };
        QString name = root;
        for (int i = 2; taken(name); ++i) name = root + QLatin1Char(' ') + QString::number(i);
        return name;
    }

    void rebuildList() {
        presetList.clear();
        for (const presets::Preset &p : presetData)
            presetList << QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}, {QStringLiteral("category"), p.category},
                                      {QStringLiteral("order"), p.order}, {QStringLiteral("bandCount"), int(p.bands.size())},
                                      {QStringLiteral("own"), presets::isOwn(p)}};
        emit q->presetsChanged();
    }

    // The tail the speaker stores for the active preset: an own preset's id
    // and (shortened) name, "Custom" for anything else.
    QByteArray activeTail() {
        const presets::Preset *p = find(presetId);
        return p && presets::isOwn(*p) ? presets::tailFor(p->id, p->name, presets::kOwnTailNameBytes) : presets::customTail();
    }

    // The active preset to write the edit into: itself when it is an own one,
    // else a new own preset (a copy of a bundled one, or "My preset" when the
    // state is Custom or an id the app does not know). Bundled files are
    // never touched.
    presets::Preset *ownForEdit() {
        presets::Preset *p = find(presetId);
        if (p && presets::isOwn(*p)) return p;
        presets::Preset own;
        own.id = presets::newId();
        own.name = uniqueName(p ? Backend::tr("%1 copy").arg(p->name) : Backend::tr("My preset"));
        own.category = presets::ownCategory();
        presetData.append(own);
        presets::sortPresets(presetData);
        presetId = own.id;
        presetName = own.name;
        rebuildList();
        return find(own.id);
    }

    void storeStateIn(presets::Preset *p) {
        p->preamp = preamp;
        p->bands.clear();
        for (const eq::Band &b : bands) p->bands.append({b.frequency, b.gain, b.q, b.filter, b.enabled});
    }

    // Writes the active own preset's file if edits are waiting.
    void flushSave() {
        if (!savePending) return;
        savePending = false;
        presets::Preset *p = find(presetId);
        if (p && presets::isOwn(*p) && !presets::save(presetDir, p))
            qWarning("could not save preset %s in %s", qPrintable(p->id), qPrintable(presetDir));
    }

    // ---- EQ writes ------------------------------------------------------
    void markCustom() {
        presetName = QStringLiteral("Custom");
        presetId = kZeroUuid;
    }

    // An edit never overwrites a preset it did not create: it lands in an own
    // preset, which is saved once the edits settle (same quiet period as the
    // write to the speaker, so dragging does not write a file per move).
    void editedLocally() {
        // Shaping the sound while the equalizer is bypassed means wanting
        // to hear it: switch it on (once; a drag edits many times).
        if (!peqEnabled) q->setPeqEnabled(true);
        storeStateIn(ownForEdit());
        savePending = true;
        recomputeCurves();
        emit q->peqChanged();
        coalesce.start();  // restarts the quiet period
        updateSyncing();
    }

    void flushEdit() {
        flushSave();
        if (!isConnected()) {
            updateSyncing();
            return;
        }
        ++peqInFlight;
        request(true, 16, presets::buildSetPayload(preamp, bands, activeTail()), [this](const Reply &r) {
            --peqInFlight;
            if (!r.ok()) refreshPeq();
            updateSyncing();
        });
        updateSyncing();
    }

    void reloadPresets() {
        flushSave();
        presetData = presets::loadDirectory(presetDir);
        rebuildList();
    }

    void tryHotplug() {
        if (opts.watchDevices == false) return;
        if (state != QLatin1String("idle") && state != QLatin1String("error")) return;
        if (preferred == QLatin1String("ble")) return;
        // A permission problem is retried when the node's ACL changes instead.
        if (state == QLatin1String("error") && problem == QLatin1String("hidPermission")) return;
        if (HidTransport::findDevice().isEmpty()) return;
        connectNow();
    }
};

Backend::Backend(QObject *parent) : Backend(Options(), parent) {}

Backend::Backend(const Options &options, QObject *parent) : QObject(parent), d(new Private(this)) {
    d->opts = options;
    d->demo = qEnvironmentVariable("CREATIVE_XF1_DEMO") == QLatin1String("1");
    d->presetDir = options.presetDirectory.isEmpty() ? presets::defaultDirectory() : options.presetDirectory;
    d->limits = Limits();
    for (double f : eq::curveFrequencies()) d->freqs << f;
    d->curve = toVariantList(QVector<double>(eq::kCurvePoints, 0.0));

    d->coalesce.setSingleShot(true);
    d->coalesce.setInterval(120);
    connect(&d->coalesce, &QTimer::timeout, this, [this] { d->flushEdit(); });
    d->reloadPresets();

    if (options.watchDevices && !d->demo && !options.transportFactory) {
        d->watcher.addPath(QStringLiteral("/dev"));
        connect(&d->watcher, &QFileSystemWatcher::directoryChanged, this, [this] { d->tryHotplug(); });
        connect(&d->watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
            d->watcher.removePath(path);
            if (d->state == QLatin1String("error") && d->problem == QLatin1String("hidPermission")) {
                d->setState(QStringLiteral("idle"));
                d->tryHotplug();
            }
        });
    }
    if (options.autoConnect) QMetaObject::invokeMethod(this, &Backend::connectDevice, Qt::QueuedConnection);
}

Backend::~Backend() {
    d->teardown(true);
    delete d;
}

QString Backend::state() const { return d->state; }
QString Backend::problem() const { return d->problem; }
QString Backend::problemDetail() const { return d->problemDetail; }
QString Backend::transport() const { return d->transport; }
QString Backend::preferredTransport() const { return d->preferred; }
bool Backend::syncing() const { return d->syncing; }
QString Backend::serial() const { return d->serial; }
int Backend::source() const { return d->source; }
int Backend::volume() const { return d->volume; }
int Backend::volumeMax() const { return d->volumeMax; }
bool Backend::muted() const { return d->muted; }
int Backend::desktopMode() const { return d->desktopMode; }
bool Backend::peqEnabled() const { return d->peqEnabled; }
double Backend::preamp() const { return d->preamp; }
QString Backend::presetName() const { return d->presetName; }
QString Backend::presetId() const { return d->presetId; }
QVariantMap Backend::peqLimits() const { return toMap(d->limits); }
QVariantList Backend::curveFrequencies() const { return d->freqs; }
QVariantList Backend::curve() const { return d->curve; }
QVariantList Backend::enabledCurve() const { return d->enabledCurve; }
QVariantList Backend::bandCurves() const { return d->bandCurves; }
QVariantList Backend::presets() const { return d->presetList; }
QString Backend::presetDirectory() const { return d->presetDir; }

QVariantList Backend::bands() const {
    QVariantList l;
    for (const eq::Band &b : d->bands) l << bandToVariant(b);
    return l;
}

void Backend::setPreferredTransport(const QString &transport) {
    if (transport != QLatin1String("auto") && transport != QLatin1String("usb") && transport != QLatin1String("ble")) return;
    if (transport == d->preferred) return;
    d->preferred = transport;
    emit preferredTransportChanged();
    if (d->state == QLatin1String("connecting") || d->state == QLatin1String("connected")) {
        disconnectDevice();
        QMetaObject::invokeMethod(this, &Backend::connectDevice, Qt::QueuedConnection);
    }
}

void Backend::connectDevice() {
    d->connectNow();
}

void Backend::disconnectDevice() {
    // At once, not later: a BLE transport disconnects the speaker as it is
    // deleted, and done later that would cut the link of a reconnect that
    // follows straight after.
    d->teardown(true);
    d->setState(QStringLiteral("idle"));
}

void Backend::setVolume(int level) {
    if (!d->isConnected()) return;
    level = std::max(0, d->volumeMax > 0 ? std::min(level, d->volumeMax) : level);
    d->volume = level;
    emit volumeChanged();
    d->write(17, opPayload(4, QByteArray(1, char(level))), [this] {
        d->get(17, opPayload(2), [this](const Reply &r) { if (r.ok()) d->applyReply(17, r.payload, false); });
    }, &d->volumeWrites);
}

void Backend::setMuted(bool muted) {
    if (!d->isConnected()) return;
    d->muted = muted;
    emit volumeChanged();
    d->write(17, opPayload(0x10, QByteArray(1, char(muted ? 1 : 0))), [this] {
        d->get(17, opPayload(8), [this](const Reply &r) { if (r.ok()) d->applyReply(17, r.payload, false); });
    });
}

void Backend::setDesktopMode(int mode) {
    if (!d->isConnected() || (mode != 1 && mode != 2 && mode != 4)) return;
    d->desktopMode = mode;
    emit desktopModeChanged();
    QByteArray rest;
    putU32(rest, 0x20);  // the feature bit; the only one the guard lets through
    putU32(rest, quint32(mode));
    d->write(34, opPayload(0x20, rest), [this] {
        QByteArray b;
        putU32(b, 0x20);
        d->get(34, opPayload(0x10, b), [this](const Reply &r) { if (r.ok()) d->applyReply(34, r.payload, false); });
    });
}

void Backend::setPeqEnabled(bool enabled) {
    if (!d->isConnected()) return;
    d->peqEnabled = enabled;
    d->recomputeCurves();
    emit peqChanged();
    d->write(16, opPayload(2, QByteArray(1, char(enabled ? 1 : 0))), [this] {
        d->get(16, opPayload(1), [this](const Reply &r) { if (r.ok()) d->applyReply(16, r.payload, false); });
    });
}

void Backend::setBand(int index, double frequency, double gain, double q, int filter, bool enabled) {
    if (!d->isConnected()) return;
    int pos = -1;
    for (int i = 0; i < d->bands.size(); ++i)
        if (d->bands[i].index == index) pos = i;
    if (pos < 0) return;
    const Limits &l = d->limits;
    eq::Band &b = d->bands[pos];
    b.frequency = clampTo(frequency, l.freqMin, l.freqMax);
    b.gain = clampTo(gain, l.gainMin, l.gainMax);
    b.q = clampTo(q, l.qMin, l.qMax);
    // One filter bit, and one this speaker supports; anything else keeps the old type.
    if (filter > 0 && (filter & (filter - 1)) == 0 && (filter & l.filters)) b.filter = filter;
    b.enabled = enabled;
    d->editedLocally();
}

void Backend::setPreamp(double gain) {
    if (!d->isConnected()) return;
    d->preamp = clampTo(gain, d->limits.preampMin, d->limits.preampMax);
    d->editedLocally();
}

void Backend::applyPreset(const QString &id) {
    if (!d->isConnected() || d->bands.isEmpty()) return;
    const presets::Preset *preset = d->find(id);
    if (!preset || preset->bands.size() > d->bands.size()) return;
    for (const presets::PresetBand &pb : preset->bands)
        if (!(pb.filter & d->limits.filters)) return;  // a filter this speaker cannot do

    const Limits &l = d->limits;
    presets::Preset p = *preset;
    for (presets::PresetBand &pb : p.bands) {
        pb.frequency = clampTo(pb.frequency, l.freqMin, l.freqMax);
        pb.gain = clampTo(pb.gain, l.gainMin, l.gainMax);
        pb.q = clampTo(pb.q, l.qMin, l.qMax);
    }
    // The preset replaces any edit still waiting for its quiet period; the
    // edit itself is kept in the own preset it belongs to.
    d->flushSave();
    d->coalesce.stop();
    d->bands = presets::bandsForDevice(p, d->bands);
    d->preamp = clampTo(p.preamp, l.preampMin, l.preampMax);
    d->presetName = p.name;
    d->presetId = p.id;
    d->recomputeCurves();
    emit peqChanged();

    ++d->peqInFlight;
    d->request(true, 16, presets::buildSetPayload(d->preamp, d->bands, presets::isOwn(p) ? presets::tailFor(p.id, p.name, presets::kOwnTailNameBytes) : presets::tailFor(p.id, p.name)), [this](const Reply &r) {
        --d->peqInFlight;
        if (!r.ok()) d->refreshPeq();
        d->updateSyncing();
    });
    d->updateSyncing();
    // Picking a preset means wanting to hear it.
    if (!d->peqEnabled) setPeqEnabled(true);
}

void Backend::reloadPresets() {
    d->reloadPresets();
}

void Backend::renamePreset(const QString &id, const QString &name) {
    presets::Preset *p = d->find(id);
    const QString trimmed = name.trimmed();
    if (!p || !presets::isOwn(*p) || trimmed.isEmpty()) return;
    p->name = d->uniqueName(trimmed, p->id);
    if (d->savePending && p->id == d->presetId) d->storeStateIn(p);
    d->savePending = false;
    if (!presets::save(d->presetDir, p)) qWarning("could not save preset %s in %s", qPrintable(p->id), qPrintable(d->presetDir));
    presets::sortPresets(d->presetData);
    d->rebuildList();
    if (p->id.compare(d->presetId, Qt::CaseInsensitive) == 0) {
        d->presetName = p->name;
        emit peqChanged();
        // The speaker keeps the name: send the bands again with the new tail.
        d->coalesce.start();
        d->updateSyncing();
    }
}

void Backend::deletePreset(const QString &id) {
    presets::Preset *p = d->find(id);
    if (!p || !presets::isOwn(*p)) return;
    const bool active = p->id.compare(d->presetId, Qt::CaseInsensitive) == 0;
    if (!presets::remove(d->presetDir, *p)) {
        qWarning("could not delete preset %s in %s", qPrintable(p->id), qPrintable(d->presetDir));
        return;
    }
    // p points into the list being changed: compare against a copy.
    const QString removed = p->id;
    d->presetData.removeIf([&](const presets::Preset &x) { return x.id == removed; });
    d->rebuildList();
    if (active) {
        // The bands stay as they are, but are nobody's preset now. The
        // speaker still holds the deleted preset's id and name (and its echo
        // of an earlier write may still be on its way), so the same bands go
        // to it again as Custom.
        d->savePending = false;
        d->markCustom();
        emit peqChanged();
        d->coalesce.start();
        d->updateSyncing();
    }
}
