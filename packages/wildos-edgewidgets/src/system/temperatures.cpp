#include "temperatures.h"
#include "graphics.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>

namespace
{
// Made by udev only while a cooler Loomra OS drives is plugged in
// (packages/wildos-cooler, 70-wildos-cooler.rules). Asking the service on a
// PC without one would start it for nothing.
const QString coolerDevice = QStringLiteral("/dev/wildos-cooler");

QVariantMap row(const QString &name, double degrees)
{
    return {{QStringLiteral("name"), name}, {QStringLiteral("degrees"), degrees}};
}
}

Temperatures *Temperatures::instance()
{
    static Temperatures *self = new Temperatures;
    return self;
}

Temperatures *Temperatures::create(QQmlEngine *, QJSEngine *engine)
{
    Temperatures *self = instance();
    engine->setObjectOwnership(self, QJSEngine::CppOwnership);
    return self;
}

Temperatures::Temperatures(QObject *parent)
    : SystemReading(parent)
{
}

// The graphics card's temperature is Graphics' own reading, so a PC showing
// both widgets asks the card once.
void Temperatures::start()
{
    m_drives = SysFiles::driveTemperatureFiles();
    m_liquid = -1;
    Graphics::instance()->hold();
    connect(Graphics::instance(), &Graphics::changed, this, &Temperatures::read);
}

void Temperatures::stop()
{
    disconnect(Graphics::instance(), &Graphics::changed, this, &Temperatures::read);
    Graphics::instance()->release();
}

void Temperatures::askCooler()
{
    if (m_askingCooler) {
        return;
    }
    if (!QFileInfo::exists(coolerDevice)) {
        m_liquid = -1;
        return;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("io.wildos.Cooler"), QStringLiteral("/io/wildos/Cooler"),
                                                          QStringLiteral("io.wildos.Cooler1"), QStringLiteral("Readings"));
    message.setAutoStartService(false);
    m_askingCooler = true;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 2000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        m_askingCooler = false;
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        const QVariantMap readings = reply.isError() ? QVariantMap() : reply.value();
        m_liquid = readings.contains(QStringLiteral("liquid")) ? readings.value(QStringLiteral("liquid")).toDouble() : -1;
    });
}

void Temperatures::read()
{
    // Graphics' change and the timer both land here; the timer's turn also
    // asks the cooler, whose answer shows on the next one.
    if (sender() != Graphics::instance()) {
        askCooler();
    }
    QVariantList rows;
    const QString processor = SysFiles::processorTemperatureFile();
    const double cpu = processor.isEmpty() ? -1 : SysFiles::degrees(processor);
    if (cpu > 0) {
        rows << row(tr("Processor"), cpu);
    }
    const double gpu = Graphics::instance()->temperature();
    if (gpu > 0) {
        rows << row(tr("Graphics"), gpu);
    }
    if (m_liquid > 0) {
        rows << row(tr("Liquid"), m_liquid);
    }
    int number = 0;
    for (const SysFiles::Drive &drive : std::as_const(m_drives)) {
        const double degrees = SysFiles::degrees(drive.file);
        ++number;
        if (degrees <= 0) {
            continue;
        }
        rows << row(m_drives.size() == 1 ? tr("Drive") : tr("Drive %1").arg(number), degrees);
    }
    if (rows != m_rows) {
        m_rows = rows;
        Q_EMIT changed();
    }
}
