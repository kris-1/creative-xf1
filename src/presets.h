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
};

struct Preset {
    QString id;  // UUID, lower case, no braces
    QString name;
    QString category;
    int order = 0;
    double preamp = 0;
    QList<PresetBand> bands;
};

// ~/.local/share/creative-xf1/presets unless CREATIVE_XF1_PRESET_DIR is set.
QString defaultDirectory();
// Reads every *.json in dir (not recursive), skips invalid files, sorts by
// category (Main, Music, Game Genre, Game Title, others), order, name.
QList<Preset> loadDirectory(const QString &dir);

// The preset tail: UUID with its bytes fully reversed, u8 length, ASCII name.
QByteArray tailFor(const QString &uuid, const QString &name);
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
