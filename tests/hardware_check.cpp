// A manual check against a real XF1 over USB, never run by ctest: it writes
// to the speaker (mute, desktop mode, volume, EQ on/off, one band, presets),
// verifies each write by reconnecting and reading the state back, and puts
// everything back as it found it. Build with -DXF1_HARDWARE_CHECK=ON and run
// ./build/hardware_check [usb|ble] [read|watch] (USB by default; read and
// watch write nothing).

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <cstdio>
#include <functional>

#include "backend.h"

namespace {

int failures = 0;

void wait(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

bool waitFor(const std::function<bool()> &done, int ms) {
    QElapsedTimer t;
    t.start();
    while (!done()) {
        if (t.elapsed() > ms) return false;
        wait(20);
    }
    return true;
}

void check(bool ok, const QString &what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    std::fflush(stdout);
    if (!ok) ++failures;
}

// A BLE connection can take a scan and a GATT discovery, so it gets longer.
int connectTimeout = 10000;

// Reconnects, so every value comes from a fresh read of the speaker rather
// than from the backend's optimistic copy.
bool reread(Backend &b) {
    waitFor([&] { return !b.syncing(); }, 5000);
    wait(300);
    // From inside the event loop, as the app does it: the BLE transport then
    // disconnects asynchronously and the next one waits for that.
    QEventLoop loop;
    QTimer::singleShot(0, &loop, [&] {
        b.disconnectDevice();
        b.connectDevice();
        loop.quit();
    });
    loop.exec();
    const bool ok = waitFor([&] { return b.state() == "connected"; }, connectTimeout);
    if (!ok) std::printf("      state %s problem %s %s\n", qPrintable(b.state()), qPrintable(b.problem()), qPrintable(b.problemDetail()));
    return ok;
}

QString bandsText(const QVariantList &bands) {
    QStringList out;
    for (const QVariant &v : bands) {
        const QVariantMap m = v.toMap();
        out << QString("%1:%2Hz/%3dB/q%4/f%5/%6")
                   .arg(m["index"].toInt()).arg(m["frequency"].toDouble()).arg(m["gain"].toDouble())
                   .arg(m["q"].toDouble()).arg(m["filter"].toInt()).arg(m["enabled"].toBool() ? "on" : "off");
    }
    return out.join(' ');
}

QString presetIdByName(Backend &b, const QString &name) {
    for (const QVariant &v : b.presets())
        if (v.toMap()["name"].toString() == name) return v.toMap()["id"].toString();
    return {};
}

}  // namespace

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("creative-xf1");

    Backend::Options o;
    o.autoConnect = false;
    o.watchDevices = false;
    Backend b(o);
    const QString transport = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("usb");
    if (transport != "usb" && transport != "ble") {
        std::printf("usage: hardware_check [usb|ble]\n");
        return 2;
    }
    if (transport == "ble") connectTimeout = 40000;
    b.setPreferredTransport(transport);
    b.connectDevice();
    if (!waitFor([&] { return b.state() == "connected"; }, connectTimeout)) {
        std::printf("not connected: %s %s\n", qPrintable(b.problem()), qPrintable(b.problemDetail()));
        return 2;
    }

    // What the speaker had before: restored at the end.
    const bool muted0 = b.muted();
    const int volume0 = b.volume(), mode0 = b.desktopMode();
    const bool peq0 = b.peqEnabled();
    const QString preset0 = b.presetName(), presetId0 = b.presetId(), bands0 = bandsText(b.bands());
    const double preamp0 = b.preamp();
    std::printf("transport: %s\n", qPrintable(b.transport()));
    std::printf("start: serial %s source %d volume %d/%d muted %d mode %d peq %d preset %s (%s) preamp %g\n  %s\n",
                qPrintable(b.serial()), b.source(), volume0, b.volumeMax(), muted0, mode0, peq0,
                qPrintable(preset0), qPrintable(presetId0), preamp0, qPrintable(bands0));
    std::printf("presets loaded: %d\n", int(b.presets().size()));
    // "read" as the second argument stops here: connect and read, no writes.
    if (argc > 2 && qstrcmp(argv[2], "read") == 0) return 0;
    // "watch": no writes; print what the backend sees for 120 s (for
    // plugging and pulling the USB cable while connected over BLE).
    if (argc > 2 && qstrcmp(argv[2], "watch") == 0) {
        QElapsedTimer t;
        t.start();
        const auto show = [&] {
            std::printf("%7.2fs  state %s  source %d  volume %d/%d  muted %d\n", t.elapsed() / 1000.0, qPrintable(b.state()),
                        b.source(), b.volume(), b.volumeMax(), b.muted());
            std::fflush(stdout);
        };
        QObject::connect(&b, &Backend::deviceChanged, show);
        QObject::connect(&b, &Backend::volumeChanged, show);
        QObject::connect(&b, &Backend::stateChanged, show);
        show();
        wait(120000);
        return 0;
    }

    // 1. Mute and back.
    b.setMuted(!muted0);
    check(reread(b) && b.muted() == !muted0, "mute toggled");
    if (failures) goto restore;
    b.setMuted(muted0);
    check(reread(b) && b.muted() == muted0, "mute restored");
    if (failures) goto restore;

    // 2. Volume one step down and back.
    b.setVolume(volume0 - 1);
    check(reread(b) && b.volume() == volume0 - 1, QString("volume %1 -> %2").arg(volume0).arg(volume0 - 1));
    if (failures) goto restore;
    b.setVolume(volume0);
    check(reread(b) && b.volume() == volume0, "volume restored");
    if (failures) goto restore;

    // 3. Desktop mode to another value and back.
    {
        const int other = mode0 == 2 ? 4 : 2;
        b.setDesktopMode(other);
        check(reread(b) && b.desktopMode() == other, QString("desktop mode %1 -> %2").arg(mode0).arg(other));
        if (failures) goto restore;
        b.setDesktopMode(mode0);
        check(reread(b) && b.desktopMode() == mode0, "desktop mode restored");
        if (failures) goto restore;
    }

    // 4. EQ off and on.
    b.setPeqEnabled(!peq0);
    check(reread(b) && b.peqEnabled() == !peq0, "EQ toggled");
    if (failures) goto restore;
    b.setPeqEnabled(peq0);
    check(reread(b) && b.peqEnabled() == peq0, "EQ restored");
    if (failures) goto restore;

    // 5. One band +1 dB, as a drag would (several edits, one write).
    {
        const QVariantMap band = b.bands().at(4).toMap();
        const double g = band["gain"].toDouble();
        for (int i = 1; i <= 5; ++i)
            b.setBand(4, band["frequency"].toDouble(), g + 0.2 * i, band["q"].toDouble(), band["filter"].toInt(), band["enabled"].toBool());
        const bool ok = reread(b);
        const double now = b.bands().at(4).toMap()["gain"].toDouble();
        // The edit lands in an own preset (a copy of the active one); remove it again.
        const bool own = b.presetId() != "00000000-0000-0000-0000-000000000000";
        check(ok && qAbs(now - (g + 1.0)) < 0.01 && own,
              QString("band 5 gain %1 -> %2, preset %3").arg(g).arg(now).arg(b.presetName()));
        b.deletePreset(b.presetId());
        if (failures) goto restore;
    }

    // 6. A 10-band preset.
    {
        const QString id = presetIdByName(b, "Music");
        b.applyPreset(id);
        const bool ok = reread(b);
        check(ok && b.presetName() == "Music" && b.presetId() == id, QString("preset Music: %1 (%2)").arg(b.presetName(), b.presetId()));
        if (failures) goto restore;
        std::printf("  %s\n", qPrintable(bandsText(b.bands())));
    }

    // 7. A 4-band preset: the other six bands go as disabled 0 dB.
    {
        const QString id = presetIdByName(b, "Bass Boost");
        b.applyPreset(id);
        const bool ok = reread(b);
        check(ok && b.presetName() == "Bass Boost" && b.presetId() == id, QString("preset Bass Boost (4 bands): %1 (%2), %3 bands")
                  .arg(b.presetName(), b.presetId()).arg(b.bands().size()));
        if (failures) goto restore;
        std::printf("  %s\n", qPrintable(bandsText(b.bands())));
    }

    // 8. Back to where the speaker started: every value set explicitly, also
    // after a failure part way, then checked once more.
restore:
    {
        const int failedSteps = failures;
        if (b.state() != "connected") reread(b);
        if (presetId0 != "00000000-0000-0000-0000-000000000000") b.applyPreset(presetId0);
        b.setMuted(muted0);
        b.setVolume(volume0);
        b.setDesktopMode(mode0);
        b.setPeqEnabled(peq0);
        const bool ok = reread(b);
        check(ok && b.presetName() == preset0 && bandsText(b.bands()) == bands0 && qAbs(b.preamp() - preamp0) < 0.01,
              QString("restored preset %1, bands identical").arg(b.presetName()));
        check(b.muted() == muted0 && b.volume() == volume0 && b.desktopMode() == mode0 && b.peqEnabled() == peq0,
              "mute, volume, desktop mode and EQ as at the start");
        if (failedSteps) std::printf("stopped after the first failure\n");
    }

    std::printf("%s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}
