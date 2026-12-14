#pragma once

// Backend: the speaker's state as QML sees it, and the actions QML may take.
//
// This header is the contract between the C++ side (protocol, transports,
// presets, EQ math) and the QML side (layout and interaction). Every value
// QML shows is a property with a NOTIFY signal; every change is an
// invokable. Strings shown to the user are produced in QML from the codes
// below (state, problem), so they follow the Omarchy language live.

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

class Transport;

class Backend : public QObject {
    Q_OBJECT

    // --- Connection -------------------------------------------------------
    // "idle" (not connected, nothing in progress), "connecting", "connected",
    // "error" (see problem).
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // Machine-readable reason for "error" (empty otherwise):
    // "noDevice"         neither USB nor BLE speaker found
    // "hidPermission"    /dev/hidrawN exists but can't be opened (udev rule)
    // "bluetoothOff"     adapter powered off
    // "bluetoothMissing" no BlueZ / no adapter
    // "timeout"          the speaker stopped answering
    // "io"               any other transport failure (see problemDetail)
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)
    // Technical detail for the problem (English, untranslated, may be empty).
    Q_PROPERTY(QString problemDetail READ problemDetail NOTIFY stateChanged)
    // "usb", "ble" or "" when not connected.
    Q_PROPERTY(QString transport READ transport NOTIFY stateChanged)
    // "auto" (USB when the cable is in, else BLE), "usb" or "ble".
    Q_PROPERTY(QString preferredTransport READ preferredTransport WRITE setPreferredTransport NOTIFY preferredTransportChanged)
    // True while a write is queued or in flight (for a subtle sync indicator).
    Q_PROPERTY(bool syncing READ syncing NOTIFY syncingChanged)

    // --- Device -----------------------------------------------------------
    Q_PROPERTY(QString serial READ serial NOTIFY deviceChanged)
    // Active input: 1 Bluetooth, 2 USB, 4 Aux, 0 unknown.
    Q_PROPERTY(int source READ source NOTIFY deviceChanged)

    // --- Volume (FId 17; range depends on the source: BT 0..16, USB 0..32) --
    Q_PROPERTY(int volume READ volume NOTIFY volumeChanged)
    Q_PROPERTY(int volumeMax READ volumeMax NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY volumeChanged)

    // --- Desktop mode (FId 34 bit 0x20): 1 off, 2 Mode 1, 4 Mode 2, 0 unknown
    Q_PROPERTY(int desktopMode READ desktopMode NOTIFY desktopModeChanged)

    // --- Parametric EQ (FId 16) -------------------------------------------
    Q_PROPERTY(bool peqEnabled READ peqEnabled NOTIFY peqChanged)
    Q_PROPERTY(double preamp READ preamp NOTIFY peqChanged)
    // [{ index:int, frequency:double (Hz), gain:double (dB), q:double,
    //    filter:int (1 peaking, 0x40 highShelf, 0x80 lowShelf, 4 lowPass,
    //                8 bandPass, 0x10 allPass), enabled:bool }]
    Q_PROPERTY(QVariantList bands READ bands NOTIFY peqChanged)
    // Name and UUID of the active preset: the one the speaker reports, or the
    // own preset an edit went into. "Custom" + all-zero UUID only when there
    // is none (after deleting the active own preset); an edit then makes a new
    // own preset "My preset".
    Q_PROPERTY(QString presetName READ presetName NOTIFY peqChanged)
    Q_PROPERTY(QString presetId READ presetId NOTIFY peqChanged)
    // { preampMin, preampMax, preampStep, frequencyMin, frequencyMax,
    //   gainMin, gainMax, gainStep, qMin, qMax, qStep, filters (mask), maxBands }
    Q_PROPERTY(QVariantMap peqLimits READ peqLimits NOTIFY peqChanged)

    // --- Frequency response (computed from bands + preamp) -----------------
    // Log-spaced frequencies (Hz), 20 Hz .. 20 kHz, constant.
    Q_PROPERTY(QVariantList curveFrequencies READ curveFrequencies CONSTANT)
    // Total response in dB at curveFrequencies (preamp included; flat 0 when
    // the PEQ is disabled).
    Q_PROPERTY(QVariantList curve READ curve NOTIFY curveChanged)
    // The same with the PEQ on, whatever its switch: what turning it on
    // would give, drawn while it is bypassed.
    Q_PROPERTY(QVariantList enabledCurve READ enabledCurve NOTIFY curveChanged)
    // One list per band: that band's own response in dB at curveFrequencies.
    Q_PROPERTY(QVariantList bandCurves READ bandCurves NOTIFY curveChanged)

    // --- Presets (Nexus JSON files, see README) ---------------------------
    // [{ id:string (UUID), name:string, category:string ("Mine" = the user's
    //    own presets, "Main", "Music", "Game Genre", "Game Title"), order:int,
    //    bandCount:int, own:bool (category "Mine": may be renamed/deleted) }],
    // sorted by category (Mine first) then order/name.
    Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged)
    // Where presets are read from (shown in the empty state).
    Q_PROPERTY(QString presetDirectory READ presetDirectory CONSTANT)

public:
    // Dependency injection for tests; QML never needs it.
    struct Options {
        // Creates the transport for "usb" or "ble". Empty = the real ones
        // (or the simulated one when CREATIVE_XF1_DEMO=1).
        std::function<Transport *(const QString &kind, QObject *parent)> transportFactory;
        // Empty = presets::defaultDirectory().
        QString presetDirectory;
        // Connect once right after construction (queued).
        bool autoConnect = true;
        // Watch /dev for the speaker's hidraw node appearing.
        bool watchDevices = true;
    };

    explicit Backend(QObject *parent = nullptr);
    explicit Backend(const Options &options, QObject *parent = nullptr);
    ~Backend() override;

    QString state() const;
    QString problem() const;
    QString problemDetail() const;
    QString transport() const;
    QString preferredTransport() const;
    void setPreferredTransport(const QString &transport);
    bool syncing() const;

    QString serial() const;
    int source() const;

    int volume() const;
    int volumeMax() const;
    bool muted() const;

    int desktopMode() const;

    bool peqEnabled() const;
    double preamp() const;
    QVariantList bands() const;
    QString presetName() const;
    QString presetId() const;
    QVariantMap peqLimits() const;

    QVariantList curveFrequencies() const;
    QVariantList curve() const;
    QVariantList enabledCurve() const;
    QVariantList bandCurves() const;

    QVariantList presets() const;
    QString presetDirectory() const;

    // Connects with preferredTransport; no-op while connecting/connected.
    Q_INVOKABLE void connectDevice();
    Q_INVOKABLE void disconnectDevice();

    // Each setter updates the property at once (optimistic) and writes to
    // the speaker; a failed write restores the speaker's real state.
    Q_INVOKABLE void setVolume(int level);
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setDesktopMode(int mode);
    Q_INVOKABLE void setPeqEnabled(bool enabled);

    // EQ edits are coalesced: the speaker gets one write ~120 ms after the
    // last change, so dragging a node is smooth. Values are clamped to
    // peqLimits. An edit never changes a bundled preset: the first one makes
    // an own preset ("<name> copy", or "My preset" from Custom/unknown) that
    // becomes the active one; later edits update it, and its file is written
    // after the same quiet period. The speaker gets the own preset's id and
    // name (at most 32 bytes of UTF-8) as the tail.
    Q_INVOKABLE void setBand(int index, double frequency, double gain, double q, int filter, bool enabled);
    Q_INVOKABLE void setPreamp(double gain);
    // Sends the preset's bands with its own UUID and name.
    Q_INVOKABLE void applyPreset(const QString &id);
    // Re-reads the preset directory.
    Q_INVOKABLE void reloadPresets();
    // Own presets only (others are ignored). A name is trimmed, must not be
    // empty, and is made unique. Renaming the active preset resends the PEQ so
    // the speaker stores the new name.
    Q_INVOKABLE void renamePreset(const QString &id, const QString &name);
    // Removes the file. If it was active the state becomes "Custom"; nothing
    // is sent to the speaker.
    Q_INVOKABLE void deletePreset(const QString &id);

signals:
    void stateChanged();
    void preferredTransportChanged();
    void syncingChanged();
    void deviceChanged();
    void volumeChanged();
    void desktopModeChanged();
    void peqChanged();
    void curveChanged();
    void presetsChanged();

private:
    struct Private;
    Private *d;
};
