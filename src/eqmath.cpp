#include "eqmath.h"

#include <cmath>
#include <complex>

namespace eq {

const QVector<double> &curveFrequencies() {
    static const QVector<double> freqs = [] {
        QVector<double> f(kCurvePoints);
        for (int i = 0; i < kCurvePoints; ++i) f[i] = 20.0 * std::pow(1000.0, double(i) / (kCurvePoints - 1));
        return f;
    }();
    return freqs;
}

double bandResponseDb(const Band &b, double f) {
    if (!b.enabled) return 0;
    // Keep the design finite: the cookbook breaks at 0 and at Nyquist.
    const double f0 = std::min(std::max(b.frequency, 1.0), kSampleRate / 2 * 0.999);
    const double q = std::max(b.q, 0.01);
    const double A = std::pow(10.0, b.gain / 40.0);
    const double w0 = 2 * M_PI * f0 / kSampleRate;
    const double c = std::cos(w0), s = std::sin(w0), alpha = s / (2 * q);
    double b0, b1, b2, a0, a1, a2;
    switch (b.filter) {
    case LowShelf: {
        const double k = 2 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1) - (A - 1) * c + k);
        b1 = 2 * A * ((A - 1) - (A + 1) * c);
        b2 = A * ((A + 1) - (A - 1) * c - k);
        a0 = (A + 1) + (A - 1) * c + k;
        a1 = -2 * ((A - 1) + (A + 1) * c);
        a2 = (A + 1) + (A - 1) * c - k;
        break;
    }
    case HighShelf: {
        const double k = 2 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1) + (A - 1) * c + k);
        b1 = -2 * A * ((A - 1) + (A + 1) * c);
        b2 = A * ((A + 1) + (A - 1) * c - k);
        a0 = (A + 1) - (A - 1) * c + k;
        a1 = 2 * ((A - 1) - (A + 1) * c);
        a2 = (A + 1) - (A - 1) * c - k;
        break;
    }
    case LowPass:
        b0 = (1 - c) / 2; b1 = 1 - c; b2 = (1 - c) / 2;
        a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
        break;
    case HighPass:
        b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2;
        a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
        break;
    case BandPass:  // constant 0 dB peak gain
        b0 = alpha; b1 = 0; b2 = -alpha;
        a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
        break;
    case AllPass:
        b0 = 1 - alpha; b1 = -2 * c; b2 = 1 + alpha;
        a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
        break;
    case Notch:
        b0 = 1; b1 = -2 * c; b2 = 1;
        a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
        break;
    case Peaking:
    default:
        b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A;
        a0 = 1 + alpha / A; a1 = -2 * c; a2 = 1 - alpha / A;
        break;
    }
    const std::complex<double> z = std::polar(1.0, -2 * M_PI * f / kSampleRate);
    const std::complex<double> h = (b0 + b1 * z + b2 * z * z) / (a0 + a1 * z + a2 * z * z);
    // Floor avoids -inf at a notch's exact centre.
    return 20 * std::log10(std::max(std::abs(h), 1e-6));
}

QVector<double> bandCurve(const Band &band) {
    const QVector<double> &fs = curveFrequencies();
    QVector<double> out(fs.size());
    for (int i = 0; i < fs.size(); ++i) out[i] = bandResponseDb(band, fs[i]);
    return out;
}

QVector<double> totalCurve(double preamp, const QList<Band> &bands, bool peqEnabled) {
    QVector<double> out(kCurvePoints, 0.0);
    if (!peqEnabled) return out;
    for (double &v : out) v = preamp;
    for (const Band &b : bands) {
        if (!b.enabled) continue;
        const QVector<double> c = bandCurve(b);
        for (int i = 0; i < kCurvePoints; ++i) out[i] += c[i];
    }
    return out;
}

}  // namespace eq
