#include "hidtransport.h"

#include <QDir>
#include <QFile>
#include <QTimer>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace {
constexpr uchar kReportId = 2;
constexpr int kReportSize = 64;  // Report ID + 63 bytes
}

HidTransport::HidTransport(QObject *parent) : Transport(parent) {}

HidTransport::~HidTransport() {
    closeFd();
}

QString HidTransport::findDevice(const QString &sysRoot) {
    const QStringList names = QDir(sysRoot).entryList({QStringLiteral("hidraw*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &name : names) {
        QFile f(sysRoot + QLatin1Char('/') + name + QStringLiteral("/device/uevent"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        if (f.readAll().contains("HID_ID=0003:0000041E:000032B9")) return QStringLiteral("/dev/") + name;
    }
    return QString();
}

void HidTransport::open() {
    const QString path = findDevice();
    if (path.isEmpty()) {
        QTimer::singleShot(0, this, [this] { emit failed(QStringLiteral("noDevice"), QStringLiteral("no hidraw node for 041e:32b9")); });
        return;
    }
    m_fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (m_fd < 0) {
        const int err = errno;
        const QString code = (err == EACCES || err == EPERM) ? QStringLiteral("hidPermission") : QStringLiteral("io");
        const QString detail = path + QStringLiteral(": ") + QString::fromLocal8Bit(std::strerror(err));
        QTimer::singleShot(0, this, [this, code, detail] { emit failed(code, detail); });
        return;
    }
    m_notifier = std::make_unique<QSocketNotifier>(m_fd, QSocketNotifier::Read);
    connect(m_notifier.get(), &QSocketNotifier::activated, this, &HidTransport::onReadable);
    QTimer::singleShot(0, this, [this] { emit opened(); });
}

void HidTransport::closeFd() {
    m_notifier.reset();
    if (m_fd >= 0) ::close(m_fd);
    m_fd = -1;
}

bool HidTransport::write(const QByteArray &frame) {
    if (m_fd < 0 || frame.isEmpty() || uchar(frame[0]) != 0x5D || frame.size() > frameLimit()) return false;
    QByteArray report(kReportSize, '\0');
    report[0] = char(kReportId);  // the only Report ID this class ever writes
    std::memcpy(report.data() + 1, frame.constData(), size_t(frame.size()));
    const ssize_t n = ::write(m_fd, report.constData(), size_t(report.size()));
    return n == report.size();
}

void HidTransport::onReadable() {
    char buf[256];
    while (m_fd >= 0) {
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) return;
            const QString detail = QString::fromLocal8Bit(std::strerror(errno));
            // The node is gone (cable pulled) or broken; stop listening first
            // so the notifier does not spin on a dead descriptor.
            m_notifier.reset();
            emit closed(errno == ENODEV ? QString() : QStringLiteral("io"), detail);
            return;
        }
        if (n == 0) return;
        // Report 1 is Consumer Control (media keys); only Report 2 carries frames.
        if (uchar(buf[0]) != kReportId) continue;
        emit frameReceived(QByteArray(buf + 1, int(n) - 1));
    }
}
