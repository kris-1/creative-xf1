#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

// A byte pipe that carries whole CtProtocolV2 frames to and from the speaker.
//
// Problem codes (the same strings as Backend::problem): "noDevice",
// "hidPermission", "bluetoothOff", "bluetoothMissing", "io". An empty code in
// closed() means an ordinary disconnect (cable pulled, speaker off).
class Transport : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // Starts opening asynchronously; ends with opened() or failed().
    virtual void open() = 0;
    // Sends one frame; false when it could not be queued at all.
    virtual bool write(const QByteArray &frame) = 0;
    // Longest frame (header + payload + CRC) the transport can carry.
    virtual int frameLimit() const = 0;
    // "usb", "ble" or "sim".
    virtual QString kind() const = 0;

signals:
    void opened();
    void failed(const QString &problemCode, const QString &detail);
    void frameReceived(const QByteArray &frame);
    void closed(const QString &problemCode, const QString &detail);
};
