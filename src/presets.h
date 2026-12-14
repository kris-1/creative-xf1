#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include "eqmath.h"

// Nexus PEQ presets (JSON files on disk) and the SET FId 16 op 8 payload.
namespace presets {

struct PresetBand {
    double frequency;
    double gain;
    double q;
    int filter;
    // Own presets keep the device's spare bands; the official format has no
    // such field, so it is written (as false) only for a disabled band.
    bool enabled = true;
};

struct Preset {
    QString id;  // UUID, lower case, no braces
    QString name;
    QString category;
    int order = 0;
    double preamp = 0;
    QList<PresetBand> bands;
    QString path;  // the file it was read from; empty for one not saved yet
};

// The category of the user's own presets: the only ones the app writes.
QString ownCategory();
inline bool isOwn(const Preset &p) { return p.category == ownCategory(); }

// ~/.local/share/creative-xf1/presets unless CREATIVE_XF1_PRESET_DIR is set.
QString defaultDirectory();
// Reads every *.json in dir (not recursive), skips invalid files, sorts by
// category (Mine, Main, Music, Game Genre, Game Title, others), order, name.
QList<Preset> loadDirectory(const QString &dir);
void sortPresets(QList<Preset> &list);
// A fresh UUID in the form the files use (lower case, no braces).
QString newId();
// Writes the preset as <dir>/<id>.json (or to its own path) atomically and
// sets its path; false when the file could not be written.
bool save(const QString &dir, Preset *preset);
// Deletes the preset's file (a missing file counts as deleted).
bool remove(const QString &dir, const Preset &preset);
// The name cut to at most maxBytes of UTF-8, never inside a character.
QByteArray truncateUtf8(const QString &name, int maxBytes);
// Longest name an own preset sends to the speaker in its tail.
constexpr int kOwnTailNameBytes = 32;

// The preset tail: UUID with its bytes fully reversed, u8 length, UTF-8 name
// (cut to maxBytes; the speaker's own names are ASCII).
QByteArray tailFor(const QString &uuid, const QString &name, int maxBytes = 255);
QByteArray customTail();
// Inverse of tailFor(); returns false when the tail is too short.
bool parseTail(const QByteArray &tail, QString *uuid, QString *name);

// One device band as the speaker wants it in SET op 8.
QByteArray encodeBand(int index, const eq::Band &band);
// [08 00][f32 preamp][u8 n][n bands][tail]
QByteArray buildSetPayload(double preamp, const QList<eq::Band> &bands, const QByteArray &tail);
// Maps a preset onto the device's bands: its own bands first, the rest padded
// as disabled, 0 dB, peaking, Q 1.41 at the frequency the device already has.
QList<eq::Band> bandsForDevice(const Preset &preset, const QList<eq::Band> &deviceBands);

}  // namespace presets
