#include "facetimecamera.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDir>
#include <QFile>
#include <QProcess>

namespace
{
const QString helper = QStringLiteral("/usr/libexec/wildos/settings-facetime-camera");

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}

// Broadcom's 14e4:1570, the only device facetimehd drives.
bool isCamera(const QString &device)
{
    return readFile(device + QStringLiteral("/vendor")) == "0x14e4" && readFile(device + QStringLiteral("/device")) == "0x1570";
}
}

FaceTimeCamera::FaceTimeCamera(QObject *parent)
    : QObject(parent)
{
    refresh();
}

bool FaceTimeCamera::present() const
{
    const QDir pci(QStringLiteral("/sys/bus/pci/devices"));
    for (const QString &name : pci.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        if (isCamera(pci.filePath(name))) {
            return true;
        }
    }
    return false;
}

bool FaceTimeCamera::installed() const
{
    return QFile::exists(QStringLiteral("/var/lib/dpkg/info/wildos-facetimehd-dkms.list"));
}

bool FaceTimeCamera::working() const
{
    const QDir driver(QStringLiteral("/sys/bus/pci/drivers/facetimehd"));
    for (const QString &name : driver.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        if (name.contains(QLatin1Char(':')) && isCamera(QStringLiteral("/sys/bus/pci/devices/") + name)) {
            return true;
        }
    }
    return false;
}

bool FaceTimeCamera::restartNeeded() const
{
    return installed() && QFile::exists(QStringLiteral("/run/wildos/facetime-camera-restart"));
}

void FaceTimeCamera::refresh()
{
    const bool present = this->present();
    const bool working = this->working();
    if (present != m_present || working != m_working) {
        m_present = present;
        m_working = working;
        Q_EMIT changed();
    }
}

void FaceTimeCamera::install()
{
    run(QStringLiteral("install"));
}

void FaceTimeCamera::remove()
{
    run(QStringLiteral("remove"));
}

void FaceTimeCamera::run(const QString &what)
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
            m_error = tr("The camera's software could not be downloaded from Apple, so nothing was changed. Check the internet connection and try again.");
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

void FaceTimeCamera::restart()
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.Shutdown"), QStringLiteral("/Shutdown"), QStringLiteral("org.kde.Shutdown"),
                                                  QStringLiteral("logoutAndReboot"));
    QDBusConnection::sessionBus().asyncCall(message);
}

// An install still running when Settings closes carries on by itself: the
// process is let go rather than killed with this object (the helper ignores
// the closed pipe), so dpkg is never stopped halfway.
FaceTimeCamera::~FaceTimeCamera()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->setParent(nullptr);
        m_process = nullptr;
    }
}
