#include "xboxadapter.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDir>
#include <QFile>
#include <QProcess>

namespace
{
const QString helper = QStringLiteral("/usr/libexec/wildos/settings-xbox-adapter");

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}

// The same list as settings-xbox-adapter's and xone's own.
bool isAdapter(const QString &device)
{
    if (readFile(device + QStringLiteral("/idVendor")) != "045e") {
        return false;
    }
    const QByteArray product = readFile(device + QStringLiteral("/idProduct"));
    return product == "02e6" || product == "02fe" || product == "02f9" || product == "091e";
}
}

XboxAdapter::XboxAdapter(QObject *parent)
    : QObject(parent)
{
    refresh();
}

bool XboxAdapter::present() const
{
    const QDir usb(QStringLiteral("/sys/bus/usb/devices"));
    for (const QString &name : usb.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!name.contains(QLatin1Char(':')) && isAdapter(usb.filePath(name))) {
            return true;
        }
    }
    return false;
}

bool XboxAdapter::installed() const
{
    return QFile::exists(QStringLiteral("/var/lib/dpkg/info/wildos-xone-dkms.list"));
}

// xone's adapter driver holds one of its interfaces.
bool XboxAdapter::working() const
{
    const QDir driver(QStringLiteral("/sys/bus/usb/drivers/xone-dongle"));
    for (const QString &name : driver.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        if (name.contains(QLatin1Char(':')) && isAdapter(QStringLiteral("/sys/bus/usb/devices/") + name.section(QLatin1Char(':'), 0, 0))) {
            return true;
        }
    }
    return false;
}

bool XboxAdapter::restartNeeded() const
{
    return installed() && QFile::exists(QStringLiteral("/run/wildos/xbox-adapter-restart"));
}

void XboxAdapter::refresh()
{
    const bool present = this->present();
    const bool working = this->working();
    if (present != m_present || working != m_working) {
        m_present = present;
        m_working = working;
        Q_EMIT changed();
    }
}

void XboxAdapter::install()
{
    run(QStringLiteral("install"));
}

void XboxAdapter::remove()
{
    run(QStringLiteral("remove"));
}

void XboxAdapter::run(const QString &what)
{
    if (m_process) {
        return;
    }
    m_error.clear();
    m_code.clear();
    m_removing = what == QLatin1String("remove");
    m_step = tr("Waiting for your password");
    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] {
        while (m_process->canReadLine()) {
            const QString line = QString::fromUtf8(m_process->readLine()).trimmed();
            if (line.startsWith(QLatin1String("step "))) {
                m_step = line.mid(5);
            } else if (line.startsWith(QLatin1String("code "))) {
                m_code = line.mid(5);
            }
            Q_EMIT changed();
        }
    });
    connect(m_process, &QProcess::finished, this, [this](int code) {
        if (code == 126 || code == 127) {
            m_error = tr("Nothing was changed because the password was not given.");
        } else if (code == 5) {
            m_error = tr("The driver could not be set up on this PC, so nothing was changed.");
        } else if (code == 7) {
            m_error = tr("The adapter's software could not be downloaded from Microsoft, so nothing was changed. Check the internet connection and try again.");
        } else if (code != 0) {
            m_error = m_removing ? tr("The driver could not be removed. Try again.")
                                 : tr("The driver could not be downloaded. Check the internet connection and try again.");
        }
        m_process->deleteLater();
        m_process = nullptr;
        m_step.clear();
        m_removing = false;
        m_present = present();
        m_working = working();
        Q_EMIT changed();
    });
    m_process->start(QStringLiteral("pkexec"), {helper, what});
    Q_EMIT changed();
}

void XboxAdapter::restart()
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.Shutdown"), QStringLiteral("/Shutdown"), QStringLiteral("org.kde.Shutdown"),
                                                  QStringLiteral("logoutAndReboot"));
    QDBusConnection::sessionBus().asyncCall(message);
}

// An install still running when Settings closes carries on by itself: the
// process is let go rather than killed with this object (the helper ignores
// the closed pipe), so dpkg is never stopped halfway.
XboxAdapter::~XboxAdapter()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->setParent(nullptr);
        m_process = nullptr;
    }
}
