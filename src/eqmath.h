#pragma once

#include <QList>
#include <QVector>

// Frequency response of the speaker's parametric EQ, computed on the host so
// the UI can draw it without asking the speaker. RBJ cookbook biquads at the
// speaker's 48 kHz sample rate.
namespace eq {

constexpr double kSampleRate = 48000.0;
constexpr int kCurvePoints = 240;

// Filter codes are the speaker's own bit values.
enum Filter { Peaking = 0x01, HighPass = 0x02, LowPass = 0x04, BandPass = 0x08, AllPass = 0x10, Notch = 0x20, HighShelf = 0x40, LowShelf = 0x80 };

struct Band {
    int index = 0;
    double frequency = 1000;
    double gain = 0;
    double q = 1.41;
    int filter = Peaking;
    bool enabled = false;
};

// 240 log-spaced frequencies from 20 Hz to 20 kHz.
const QVector<double> &curveFrequencies();
// One band's magnitude in dB at f (0 for a disabled band).
double bandResponseDb(const Band &band, double f);
QVector<double> bandCurve(const Band &band);
// Preamp plus every enabled band; flat 0 when the PEQ is disabled.
QVector<double> totalCurve(double preamp, const QList<Band> &bands, bool peqEnabled);

}  // namespace eq
