#include "bletransport.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QThread>
#include <functional>

Q_DECLARE_METATYPE(BleInterfaceMap)
Q_DECLARE_METATYPE(BleObjectMap)

namespace {

const QString kBluez = QStringLiteral("org.bluez");
const QString kAdapterIf = QStringLiteral("org.bluez.Adapter1");
const QString kDeviceIf = QStringLiteral("org.bluez.Device1");
const QString kCharIf = QStringLiteral("org.bluez.GattCharacteristic1");
const QString kServiceUuid = QStringLiteral("9e0976dc-9dc0-4340-b836-5b4c3d1bfe19");
const QString kTxUuid = QStringLiteral("9e0976dc-9dc0-4540-b836-5b4c3d1bfe19");  // write
const QString kRxUuid = QStringLiteral("9e0976dc-9dc0-4440-b836-5b4c3d1bfe19");  // notify

bool isOurDevice(const QVariantMap &props) {
    const QStringList uuids = props.value(QStringLiteral("UUIDs")).toStringList();
    for (const QString &u : uuids)
        if (u.compare(kServiceUuid, Qt::CaseInsensitive) == 0) return true;
    if (props.value(QStringLiteral("Name")).toString() == QLatin1String("BLE MF1730")) return true;
    const QVariant md = props.value(QStringLiteral("ManufacturerData"));
    if (md.canConvert<QDBusArgument>()) {
        const auto map = qdbus_cast<QMap<quint16, QDBusVariant>>(md.value<QDBusArgument>());
        if (map.contains(0x0076)) return true;
    }
    return false;
}

// The Disconnect a closed transport sent, while BlueZ works on it (about two
// seconds on the XF1). A new transport waits for it, or it would find the
// device still connected and lose the link half way through opening.
QDBusPendingCall &pendingDisconnect() {
    static QDBusPendingCall call = QDBusPendingCall::fromCompletedCall(QDBusMessage());
    return call;
}

}  // namespace

BleTransport::BleTransport(QObject *parent) : Transport(parent) {
    qDBusRegisterMetaType<BleInterfaceMap>();
    qDBusRegisterMetaType<BleObjectMap>();
    qDBusRegisterMetaType<QMap<quint16, QDBusVariant>>();
    m_timer.setSingleShot(true);
}

BleTransport::~BleTransport() {
    if (m_discovering && !m_adapter.isEmpty()) call(m_adapter, kAdapterIf, QStringLiteral("StopDiscovery"), {}, nullptr);
    if (m_phase == Phase::Open && !m_rxPath.isEmpty()) call(m_rxPath, kCharIf, QStringLiteral("StopNotify"), {}, nullptr);
    if (m_ownsLink && !m_device.isEmpty()) {
        // A link someone else opened (bluetoothctl, another app) is left alone.
        QDBusMessage msg = QDBusMessage::createMethodCall(kBluez, m_device, kDeviceIf, QStringLiteral("Disconnect"));
        if (QThread::currentThread()->loopLevel() == 0) {
            // No event loop: the app is quitting, and an asynchronous call
            // could be lost with the process. BlueZ takes about 2 s.
            QDBusConnection::systemBus().call(msg, QDBus::Block, 5000);
        } else {
            pendingDisconnect() = QDBusConnection::systemBus().asyncCall(msg, 5000);
        }
    }
}

void BleTransport::call(const QString &path, const QString &iface, const QString &method, const QVariantList &args,
                        std::function<void(bool, const QString &)> done) {
    QDBusMessage msg = QDBusMessage::createMethodCall(kBluez, path, iface, method);
    msg.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, done] {
        const QDBusPendingReply<> r = *w;
        if (done) done(!r.isError(), r.isError() ? r.error().name() + QStringLiteral(": ") + r.error().message() : QString());
        w->deleteLater();
    });
}

void BleTransport::fail(const QString &code, const QString &detail) {
    const bool wasOpen = m_phase == Phase::Open;
    m_timer.stop();
    m_timer.disconnect(this);
    m_phase = Phase::Closed;
    if (m_discovering) {
        m_discovering = false;
        call(m_adapter, kAdapterIf, QStringLiteral("StopDiscovery"), {}, nullptr);
    }
    if (wasOpen) emit closed(code, detail);
    else emit failed(code, detail);
}

void BleTransport::open() {
    if (!pendingDisconnect().isFinished()) {
        auto *w = new QDBusPendingCallWatcher(pendingDisconnect(), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            open();
        });
        return;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        QTimer::singleShot(0, this, [this] { fail(QStringLiteral("bluetoothMissing"), QStringLiteral("no system D-Bus")); });
        return;
    }
    // One subscription each, filtered in the slots: property changes of the
    // device and of the notify characteristic, and new objects while scanning.
    bus.connect(kBluez, QString(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    bus.connect(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"),
                this, SLOT(onInterfacesAdded(QDBusObjectPath, BleInterfaceMap)));
    scan();
}

// Looks at everything BlueZ knows and decides the next step.
void BleTransport::scan() {
    QDBusMessage msg = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                      QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (m_phase == Phase::Closed || m_phase == Phase::Open) return;
        const QDBusPendingReply<BleObjectMap> reply = *w;
        if (reply.isError()) {
            fail(QStringLiteral("bluetoothMissing"), reply.error().name() + QStringLiteral(": ") + reply.error().message());
            return;
        }
        const BleObjectMap objects = reply.value();
        QString adapter, device;
        bool powered = false, connected = false, resolved = false;
        for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
            const BleInterfaceMap &ifs = it.value();
            if (adapter.isEmpty() && ifs.contains(kAdapterIf)) {
                adapter = it.key().path();
                powered = ifs[kAdapterIf].value(QStringLiteral("Powered")).toBool();
            }
            if (device.isEmpty() && ifs.contains(kDeviceIf) && isOurDevice(ifs[kDeviceIf])) {
                device = it.key().path();
                connected = ifs[kDeviceIf].value(QStringLiteral("Connected")).toBool();
                resolved = ifs[kDeviceIf].value(QStringLiteral("ServicesResolved")).toBool();
            }
        }
        if (adapter.isEmpty()) {
            fail(QStringLiteral("bluetoothMissing"), QStringLiteral("no org.bluez.Adapter1 object"));
            return;
        }
        m_adapter = adapter;
        if (!powered) {
            fail(QStringLiteral("bluetoothOff"), QStringLiteral("adapter is not powered"));
            return;
        }
        if (!device.isEmpty()) {
            m_device = device;
            if (m_discovering) {
                m_discovering = false;
                call(m_adapter, kAdapterIf, QStringLiteral("StopDiscovery"), {}, nullptr);
            }
            if (connected && resolved) {
                m_timer.stop();
                resolveCharacteristics();
            } else if (m_phase != Phase::Connecting && m_phase != Phase::WaitServices) {
                connectDevice();
            }  // else: Connect() is done and we wait for ServicesResolved
            return;
        }
        if (m_phase == Phase::Scanning) return;  // a rescan during discovery found nothing yet
        discover();
    });
}

void BleTransport::discover() {
    m_phase = Phase::Scanning;
    m_triedDiscovery = true;
    QVariantMap filter;
    filter.insert(QStringLiteral("Transport"), QStringLiteral("le"));
    call(m_adapter, kAdapterIf, QStringLiteral("SetDiscoveryFilter"), {filter}, [this](bool, const QString &) {
        call(m_adapter, kAdapterIf, QStringLiteral("StartDiscovery"), {}, [this](bool ok, const QString &err) {
            if (m_phase != Phase::Scanning) return;
            if (!ok && !err.contains(QStringLiteral("InProgress"))) {
                fail(QStringLiteral("io"), err);
                return;
            }
            m_discovering = true;
        });
    });
    // The discovery window; new devices wake us through InterfacesAdded.
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (m_phase != Phase::Scanning) return;
        fail(QStringLiteral("noDevice"), QStringLiteral("speaker not found in 12 s of LE discovery"));
    });
    m_timer.start(12000);
}

void BleTransport::connectDevice() {
    m_phase = Phase::Connecting;
    m_timer.disconnect(this);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("io"), QStringLiteral("timed out waiting for the speaker's GATT services"));
    });
    m_timer.start(30000);
    call(m_device, kDeviceIf, QStringLiteral("Connect"), {}, [this](bool ok, const QString &err) {
        if (m_phase != Phase::Connecting) return;
        if (!ok && !err.contains(QStringLiteral("AlreadyConnected"))) {
            // A cached but absent speaker fails here; for the user that is "not found".
            fail(QStringLiteral("noDevice"), err);
            return;
        }
        m_ownsLink = true;
        m_phase = Phase::WaitServices;
        // ServicesResolved may already be set; PropertiesChanged covers the rest.
        scan();
    });
}

void BleTransport::onInterfacesAdded(const QDBusObjectPath &, const BleInterfaceMap &interfaces) {
    if (m_phase == Phase::Scanning && interfaces.contains(kDeviceIf)) scan();
}

void BleTransport::onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &) {
    const QString path = message().path();
    if (interface == kDeviceIf) {
        if (m_phase == Phase::Scanning && path != m_device) {
            if (changed.contains(QStringLiteral("UUIDs")) || changed.contains(QStringLiteral("Name")) ||
                changed.contains(QStringLiteral("ManufacturerData")))
                scan();
            return;
        }
        if (path != m_device) return;
        if (changed.contains(QStringLiteral("Connected")) && !changed.value(QStringLiteral("Connected")).toBool() &&
            m_phase != Phase::Closed) {
            // Disconnect: an ordinary close, not a failure.
            const bool wasOpen = m_phase == Phase::Open;
            m_phase = Phase::Closed;
            m_timer.stop();
            if (wasOpen) emit closed(QString(), QStringLiteral("speaker disconnected"));
            else emit failed(QStringLiteral("io"), QStringLiteral("speaker disconnected"));
            return;
        }
        if (m_phase == Phase::WaitServices && changed.value(QStringLiteral("ServicesResolved")).toBool()) resolveCharacteristics();
    } else if (interface == kCharIf && path == m_rxPath && m_phase == Phase::Open && changed.contains(QStringLiteral("Value"))) {
        emit frameReceived(changed.value(QStringLiteral("Value")).toByteArray());
    }
}

void BleTransport::resolveCharacteristics() {
    if (m_phase == Phase::Subscribing || m_phase == Phase::Open) return;
    m_phase = Phase::Subscribing;
    QDBusMessage msg = QDBusMessage::createMethodCall(kBluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                      QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (m_phase != Phase::Subscribing) return;
        const QDBusPendingReply<BleObjectMap> reply = *w;
        if (reply.isError()) {
            fail(QStringLiteral("io"), reply.error().message());
            return;
        }
        const BleObjectMap objects = reply.value();
        for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
            if (!it.key().path().startsWith(m_device + QLatin1Char('/')) || !it.value().contains(kCharIf)) continue;
            const QString uuid = it.value()[kCharIf].value(QStringLiteral("UUID")).toString();
            if (uuid.compare(kTxUuid, Qt::CaseInsensitive) == 0) m_txPath = it.key().path();
            else if (uuid.compare(kRxUuid, Qt::CaseInsensitive) == 0) m_rxPath = it.key().path();
        }
        if (m_txPath.isEmpty() || m_rxPath.isEmpty()) {
            fail(QStringLiteral("io"), QStringLiteral("CtProtocol characteristics not found (GATT cache stale?)"));
            return;
        }
        startNotify();
    });
}

void BleTransport::startNotify() {
    call(m_rxPath, kCharIf, QStringLiteral("StartNotify"), {}, [this](bool ok, const QString &err) {
        if (m_phase != Phase::Subscribing) return;
        // "Already notifying" is fine: a previous session left it on.
        if (!ok && !err.contains(QStringLiteral("InProgress")) && !err.contains(QStringLiteral("Already"))) {
            fail(QStringLiteral("io"), err);
            return;
        }
        m_timer.stop();
        m_phase = Phase::Open;
        emit opened();
    });
}

bool BleTransport::write(const QByteArray &frame) {
    if (m_phase != Phase::Open || frame.isEmpty() || uchar(frame[0]) != 0x5D || frame.size() > frameLimit()) return false;
    m_writes.enqueue(frame);
    pumpWrites();
    return true;
}

// BlueZ answers a second WriteValue on the same characteristic with
// "InProgress", so frames go out one at a time.
void BleTransport::pumpWrites() {
    if (m_writing || m_writes.isEmpty() || m_phase != Phase::Open) return;
    m_writing = true;
    const QByteArray frame = m_writes.dequeue();
    QVariantMap options;
    options.insert(QStringLiteral("type"), QStringLiteral("request"));
    call(m_txPath, kCharIf, QStringLiteral("WriteValue"), {QVariant(frame), options}, [this](bool ok, const QString &err) {
        m_writing = false;
        if (!ok) {
            m_writes.clear();
            if (m_phase == Phase::Open) {
                m_phase = Phase::Closed;
                emit closed(QStringLiteral("io"), err);
            }
            return;
        }
        pumpWrites();
    });
}
