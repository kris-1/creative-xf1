#include "presets.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

#include "ctprotocol.h"

namespace presets {

QString defaultDirectory() {
    const QByteArray env = qgetenv("CREATIVE_XF1_PRESET_DIR");
    if (!env.isEmpty()) return QString::fromLocal8Bit(env);
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/presets");
}

static int filterCode(const QString &name) {
    const QString n = name.toLower();
    if (n == QLatin1String("peaking")) return eq::Peaking;
    if (n == QLatin1String("lowshelf")) return eq::LowShelf;
    if (n == QLatin1String("highshelf")) return eq::HighShelf;
    if (n == QLatin1String("lowpass")) return eq::LowPass;
    if (n == QLatin1String("highpass")) return eq::HighPass;
    if (n == QLatin1String("bandpass")) return eq::BandPass;
    if (n == QLatin1String("allpass")) return eq::AllPass;
    if (n == QLatin1String("notch")) return eq::Notch;
    return 0;
}

static const char *filterName(int filter) {
    switch (filter) {
    case eq::Peaking: return "Peaking";
    case eq::LowShelf: return "LowShelf";
    case eq::HighShelf: return "HighShelf";
    case eq::LowPass: return "LowPass";
    case eq::HighPass: return "HighPass";
    case eq::BandPass: return "BandPass";
    case eq::AllPass: return "AllPass";
    case eq::Notch: return "Notch";
    default: return "Peaking";
    }
}

QString ownCategory() {
    return QStringLiteral("Mine");
}

static bool parseFile(const QString &path, Preset *out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return false;
    const QJsonObject o = doc.object();

    const QUuid uuid = QUuid::fromString(o.value(QStringLiteral("Id")).toString());
    if (uuid.isNull()) return false;
    const QJsonArray settings = o.value(QStringLiteral("Settings")).toArray();
    if (settings.isEmpty()) return false;
    const QJsonObject s = settings.at(0).toObject();
    const QJsonArray bands = s.value(QStringLiteral("Bands")).toArray();
    if (bands.isEmpty()) return false;

    Preset p;
    p.id = uuid.toString(QUuid::WithoutBraces);
    p.name = o.value(QStringLiteral("DisplayName")).toString(o.value(QStringLiteral("Name")).toString());
    if (p.name.isEmpty() || p.name.toUtf8().size() > 255) return false;
    p.category = o.value(QStringLiteral("Category")).toString();
    p.path = path;
    p.order = o.value(QStringLiteral("Order")).toInt();
    p.preamp = s.value(QStringLiteral("PreAmp")).toDouble();
    for (const QJsonValue &v : bands) {
        const QJsonObject b = v.toObject();
        const int filter = filterCode(b.value(QStringLiteral("FilterType")).toString());
        if (!filter || !b.value(QStringLiteral("Frequency")).isDouble() || !b.value(QStringLiteral("Value")).isDouble())
            return false;
        p.bands.append({b.value(QStringLiteral("Frequency")).toDouble(), b.value(QStringLiteral("Value")).toDouble(),
                        b.value(QStringLiteral("QFactor")).toDouble(1.41), filter, b.value(QStringLiteral("Enabled")).toBool(true)});
    }
    *out = p;
    return true;
}

static int categoryRank(const QString &c) {
    static const QStringList order = {ownCategory(), QStringLiteral("Main"), QStringLiteral("Music"), QStringLiteral("Game Genre"),
                                      QStringLiteral("Game Title")};
    const int i = order.indexOf(c);
    return i < 0 ? order.size() : i;
}

void sortPresets(QList<Preset> &list) {
    std::stable_sort(list.begin(), list.end(), [](const Preset &a, const Preset &b) {
        const int ra = categoryRank(a.category), rb = categoryRank(b.category);
        if (ra != rb) return ra < rb;
        // Unknown categories keep a stable, readable order among themselves.
        if (a.category != b.category) return a.category < b.category;
        if (a.order != b.order) return a.order < b.order;
        return a.name.localeAwareCompare(b.name) < 0;
    });
}

QList<Preset> loadDirectory(const QString &dir) {
    QList<Preset> out;
    const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QFileInfo &fi : files) {
        Preset p;
        if (parseFile(fi.absoluteFilePath(), &p)) out.append(p);
    }
    sortPresets(out);
    return out;
}

QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool save(const QString &dir, Preset *p) {
    QJsonArray bands;
    for (const PresetBand &b : p->bands) {
        QJsonObject o{{QStringLiteral("Frequency"), b.frequency}, {QStringLiteral("Value"), b.gain},
                      {QStringLiteral("FilterType"), QLatin1String(filterName(b.filter))}, {QStringLiteral("QFactor"), b.q}};
        if (!b.enabled) o.insert(QStringLiteral("Enabled"), false);
        bands.append(o);
    }
    const QJsonObject settings{{QStringLiteral("Type"), QStringLiteral("Common")}, {QStringLiteral("Unit"), QStringLiteral("dB")},
                               {QStringLiteral("PreAmp"), p->preamp}, {QStringLiteral("Bands"), bands}};
    const QJsonObject root{{QStringLiteral("Version"), QStringLiteral("1.0.0.0")}, {QStringLiteral("Id"), p->id},
                           {QStringLiteral("Name"), p->name}, {QStringLiteral("DisplayName"), p->name},
                           {QStringLiteral("Category"), p->category}, {QStringLiteral("Note"), QString()},
                           {QStringLiteral("Type"), QStringLiteral("User")}, {QStringLiteral("Order"), p->order},
                           {QStringLiteral("Settings"), QJsonArray{settings}}};
    const QString path = p->path.isEmpty() ? QDir(dir).filePath(p->id + QStringLiteral(".json")) : p->path;
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    // QSaveFile writes a temp file and renames it, so a crash never leaves half a preset.
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(root).toJson());
    if (!f.commit()) return false;
    p->path = path;
    return true;
}

bool remove(const QString &dir, const Preset &p) {
    const QString path = p.path.isEmpty() ? QDir(dir).filePath(p.id + QStringLiteral(".json")) : p.path;
    return !QFileInfo::exists(path) || QFile::remove(path);
}

QByteArray truncateUtf8(const QString &name, int maxBytes) {
    const QByteArray b = name.toUtf8();
    if (b.size() <= maxBytes) return b;
    // The first dropped byte being a continuation byte means the cut is inside a character.
    int n = maxBytes;
    while (n > 0 && (uchar(b[n]) & 0xC0) == 0x80) --n;
    return b.left(n);
}

QByteArray tailFor(const QString &uuid, const QString &name, int maxBytes) {
    QByteArray id = QUuid::fromString(uuid).toRfc4122();
    if (id.size() != 16) id = QByteArray(16, '\0');
    std::reverse(id.begin(), id.end());
    const QByteArray n = truncateUtf8(name, std::min(maxBytes, 255));
    QByteArray t = id;
    t.append(char(n.size()));
    return t + n;
}

QByteArray customTail() {
    return QByteArray(16, '\0') + QByteArray("\x06" "Custom", 7);
}

bool parseTail(const QByteArray &tail, QString *uuid, QString *name) {
    if (tail.size() < 17) return false;
    QByteArray id = tail.left(16);
    std::reverse(id.begin(), id.end());
    *uuid = QUuid::fromRfc4122(id).toString(QUuid::WithoutBraces);
    const int n = uchar(tail[16]);
    *name = QString::fromUtf8(tail.mid(17, n));
    return true;
}

QByteArray encodeBand(int index, const eq::Band &b) {
    QByteArray r;
    r.append(char(index));
    ct::putF32(r, float(b.frequency));
    ct::putF32(r, float(b.gain));
    ct::putF32(r, float(b.q));
    ct::putU16(r, quint16(b.filter));
    r.append(char(b.enabled ? 1 : 0));
    return r;
}

QByteArray buildSetPayload(double preamp, const QList<eq::Band> &bands, const QByteArray &tail) {
    QByteArray p = ct::opPayload(8);
    ct::putF32(p, float(preamp));
    p.append(char(bands.size()));
    for (const eq::Band &b : bands) p += encodeBand(b.index, b);
    return p + tail;
}

QList<eq::Band> bandsForDevice(const Preset &preset, const QList<eq::Band> &deviceBands) {
    QList<eq::Band> out;
    for (int i = 0; i < deviceBands.size(); ++i) {
        eq::Band b = deviceBands[i];  // keeps the device's own idx
        if (i < preset.bands.size()) {
            const PresetBand &pb = preset.bands[i];
            b.frequency = pb.frequency;
            b.gain = pb.gain;
            b.q = pb.q;
            b.filter = pb.filter;
            b.enabled = true;
        } else {
            b.gain = 0;
            b.q = 1.41;
            b.filter = eq::Peaking;
            b.enabled = false;
        }
        out.append(b);
    }
    return out;
}

}  // namespace presets
