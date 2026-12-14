#pragma once

#include <QDBusContext>
#include <QDBusObjectPath>
#include <QMap>
#include <QQueue>
#include <QTimer>
#include <QVariantMap>

#include "transport.h"

// BLE through BlueZ over D-Bus (system bus). The device and the GATT
// characteristics are found by UUID in GetManagedObjects, never by path.
// Only the CtProtocol characteristics are touched: write 9e0976dc-...4540-...,
// notify 9e0976dc-...4440-.... The FOTA service (ff12/ff13/ff14/ff15) is never
// read, written or subscribed to.
using BleInterfaceMap = QMap<QString, QVariantMap>;
using BleObjectMap = QMap<QDBusObjectPath, BleInterfaceMap>;

class BleTransport : public Transport, protected QDBusContext {
    Q_OBJECT
public:
    explicit BleTransport(QObject *parent = nullptr);
    ~BleTransport() override;

    void open() override;
    bool write(const QByteArray &frame) override;
    int frameLimit() const override { return 253; }  // ATT MTU 256 - 3
    QString kind() const override { return QStringLiteral("ble"); }

private slots:
    void onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void onInterfacesAdded(const QDBusObjectPath &path, const BleInterfaceMap &interfaces);

private:
    enum class Phase { Idle, Scanning, Connecting, WaitServices, Subscribing, Open, Closed };

    void fail(const QString &code, const QString &detail);
    void scan();
    void discover();
    void connectDevice();
    void resolveCharacteristics();
    void startNotify();
    void pumpWrites();
    void call(const QString &path, const QString &iface, const QString &method, const QVariantList &args,
              std::function<void(bool ok, const QString &error)> done);

    Phase m_phase = Phase::Idle;
    QString m_adapter;
    QString m_device;
    QString m_txPath;
    QString m_rxPath;
    bool m_discovering = false;
    // True when this transport called Device1.Connect itself, so it also
    // disconnects on close: the speaker takes one BLE client at a time, and a
    // link left behind would lock out the phone app.
    bool m_ownsLink = false;
    bool m_triedDiscovery = false;
    QTimer m_timer;  // discovery window / connect watchdog
    QQueue<QByteArray> m_writes;
    bool m_writing = false;
};
