// TEMPORARY STUB: static demo state so the QML side can be built while the
// real protocol backend is written. Replaced by the real implementation.

#include "backend.h"

#include <QDir>
#include <QStandardPaths>
#include <QtMath>
#include <complex>

namespace {

struct Band {
    double frequency, gain, q;
    int filter;
    bool enabled;
};

// RBJ cookbook biquad magnitude in dB at f for one band (fs = 48 kHz).
double bandDb(const Band &b, double f) {
    if (!b.enabled) return 0;
    const double fs = 48000, A = std::pow(10, b.gain / 40), w0 = 2 * M_PI * b.frequency / fs;
    const double alpha = std::sin(w0) / (2 * b.q), c = std::cos(w0);
    double b0, b1, b2, a0, a1, a2;
    if (b.filter == 0x80) {  // low shelf
        const double s = 2 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1) - (A - 1) * c + s); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - s);
        a0 = (A + 1) + (A - 1) * c + s; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - s;
    } else if (b.filter == 0x40) {  // high shelf
        const double s = 2 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1) + (A - 1) * c + s); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - s);
        a0 = (A + 1) - (A - 1) * c + s; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - s;
    } else {  // peaking
        b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A;
        a0 = 1 + alpha / A; a1 = -2 * c; a2 = 1 - alpha / A;
    }
    const std::complex<double> z = std::polar(1.0, -2 * M_PI * f / fs);
    const auto h = (b0 + b1 * z + b2 * z * z) / (a0 + a1 * z + a2 * z * z);
    return 20 * std::log10(std::abs(h));
}

}  // namespace

struct Backend::Private {
    QString state = "idle", transport, preferred = "auto";
    int volume = 15, volumeMax = 32, desktopMode = 4, source = 2;
    bool muted = false, peqEnabled = true;
    double preamp = 0;
    QString presetName = "Movies", presetId = "00000000-0000-1000-8000-000000000003";
    QList<Band> bands = {
        {31, 2.0, 0.71, 0x80, true},  {62, 3.5, 1.41, 1, true},   {125, -1.0, 1.41, 1, true},
        {250, 2.0, 1.41, 1, true},    {500, 0.0, 1.41, 1, true},  {1000, 2.0, 1.41, 1, true},
        {2000, 2.0, 1.41, 1, true},   {4000, 3.0, 1.41, 1, true}, {8000, 2.0, 1.41, 1, true},
        {16000, 0.0, 0.71, 0x40, true},
    };
    QVariantList freqs;
};

Backend::Backend(QObject *parent) : QObject(parent), d(new Private) {
    for (int i = 0; i < 240; ++i)
        d->freqs << 20.0 * std::pow(1000.0, i / 239.0);
    if (qEnvironmentVariableIsSet("CREATIVE_XF1_DEMO")) {
        d->state = "connected";
        d->transport = "usb";
    }
}
Backend::~Backend() { delete d; }

QString Backend::state() const { return d->state; }
QString Backend::problem() const { return {}; }
QString Backend::problemDetail() const { return {}; }
QString Backend::transport() const { return d->transport; }
QString Backend::preferredTransport() const { return d->preferred; }
void Backend::setPreferredTransport(const QString &t) {
    if (t == d->preferred) return;
    d->preferred = t;
    emit preferredTransportChanged();
}
bool Backend::syncing() const { return false; }
QString Backend::serial() const { return "DEMO0000000000000"; }
int Backend::source() const { return d->source; }
int Backend::volume() const { return d->volume; }
int Backend::volumeMax() const { return d->volumeMax; }
bool Backend::muted() const { return d->muted; }
int Backend::desktopMode() const { return d->desktopMode; }
bool Backend::peqEnabled() const { return d->peqEnabled; }
double Backend::preamp() const { return d->preamp; }
QVariantList Backend::bands() const {
    QVariantList out;
    for (int i = 0; i < d->bands.size(); ++i) {
        const Band &b = d->bands[i];
        out << QVariantMap{{"index", i}, {"frequency", b.frequency}, {"gain", b.gain}, {"q", b.q},
                           {"filter", b.filter}, {"enabled", b.enabled}};
    }
    return out;
}
QString Backend::presetName() const { return d->presetName; }
QString Backend::presetId() const { return d->presetId; }
QVariantMap Backend::peqLimits() const {
    return {{"preampMin", -12.0}, {"preampMax", 12.0}, {"preampStep", 0.1}, {"frequencyMin", 20.0},
            {"frequencyMax", 20000.0}, {"gainMin", -12.0}, {"gainMax", 12.0}, {"gainStep", 0.1},
            {"qMin", 0.01}, {"qMax", 10.0}, {"qStep", 0.01}, {"filters", 0xd7}, {"maxBands", 10}};
}
QVariantList Backend::curveFrequencies() const { return d->freqs; }
QVariantList Backend::curve() const {
    QVariantList out;
    for (const QVariant &f : d->freqs) {
        double db = d->preamp;
        for (const Band &b : d->bands) db += bandDb(b, f.toDouble());
        out << (d->peqEnabled ? db : 0.0);
    }
    return out;
}
QVariantList Backend::bandCurves() const {
    QVariantList out;
    for (const Band &b : d->bands) {
        QVariantList c;
        for (const QVariant &f : d->freqs) c << bandDb(b, f.toDouble());
        out << QVariant(c);
    }
    return out;
}
QVariantList Backend::presets() const {
    return {
        QVariantMap{{"id", "00000000-0000-1000-8000-000000000001"}, {"name", "Gaming"}, {"category", "Main"}, {"order", 1}, {"bandCount", 10}},
        QVariantMap{{"id", "00000000-0000-1000-8000-000000000002"}, {"name", "Music"}, {"category", "Main"}, {"order", 2}, {"bandCount", 10}},
        QVariantMap{{"id", "00000000-0000-1000-8000-000000000003"}, {"name", "Movies"}, {"category", "Main"}, {"order", 3}, {"bandCount", 10}},
        QVariantMap{{"id", "demo-acoustic"}, {"name", "Acoustic"}, {"category", "Music"}, {"order", 1}, {"bandCount", 10}},
        QVariantMap{{"id", "demo-edm"}, {"name", "EDM"}, {"category", "Music"}, {"order", 2}, {"bandCount", 10}},
        QVariantMap{{"id", "demo-fps"}, {"name", "FPS"}, {"category", "Game Genre"}, {"order", 1}, {"bandCount", 10}},
        QVariantMap{{"id", "demo-cyberpunk"}, {"name", "Cyberpunk 2077"}, {"category", "Game Title"}, {"order", 1}, {"bandCount", 8}},
    };
}
QString Backend::presetDirectory() const {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/presets";
}

void Backend::connectDevice() {
    d->state = "connected";
    d->transport = "usb";
    emit stateChanged();
}
void Backend::disconnectDevice() {
    d->state = "idle";
    d->transport.clear();
    emit stateChanged();
}
void Backend::setVolume(int level) {
    d->volume = qBound(0, level, d->volumeMax);
    emit volumeChanged();
}
void Backend::setMuted(bool muted) {
    d->muted = muted;
    emit volumeChanged();
}
void Backend::setDesktopMode(int mode) {
    d->desktopMode = mode;
    emit desktopModeChanged();
}
void Backend::setPeqEnabled(bool enabled) {
    d->peqEnabled = enabled;
    emit peqChanged();
    emit curveChanged();
}
void Backend::setBand(int index, double frequency, double gain, double q, int filter, bool enabled) {
    if (index < 0 || index >= d->bands.size()) return;
    d->bands[index] = {qBound(20.0, frequency, 20000.0), qBound(-12.0, gain, 12.0), qBound(0.01, q, 10.0), filter, enabled};
    d->presetName = "Custom";
    d->presetId = "00000000-0000-0000-0000-000000000000";
    emit peqChanged();
    emit curveChanged();
}
void Backend::setPreamp(double gain) {
    d->preamp = qBound(-12.0, gain, 12.0);
    emit peqChanged();
    emit curveChanged();
}
void Backend::applyPreset(const QString &id) {
    for (const QVariant &p : presets()) {
        const QVariantMap m = p.toMap();
        if (m["id"].toString() == id) {
            d->presetName = m["name"].toString();
            d->presetId = id;
            emit peqChanged();
        }
    }
}
void Backend::reloadPresets() { emit presetsChanged(); }
