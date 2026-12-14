#pragma once

#include <QSocketNotifier>
#include <memory>

#include "transport.h"

// USB HID over /dev/hidrawN. Only Report ID 2 is ever written (vendor page
// 0xFF01); Report ID 0xFD is never touched.
class HidTransport : public Transport {
    Q_OBJECT
public:
    explicit HidTransport(QObject *parent = nullptr);
    ~HidTransport() override;

    void open() override;
    bool write(const QByteArray &frame) override;
    int frameLimit() const override { return 63; }
    QString kind() const override { return QStringLiteral("usb"); }

    // "/dev/hidrawN" of the speaker, or an empty string. Cheap enough to call
    // from a directory-change handler. sysRoot is overridable for tests.
    static QString findDevice(const QString &sysRoot = QStringLiteral("/sys/class/hidraw"));

private:
    void onReadable();
    void closeFd();

    int m_fd = -1;
    std::unique_ptr<QSocketNotifier> m_notifier;
};
