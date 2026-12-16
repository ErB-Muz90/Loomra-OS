#include "monitorcontrol.h"

#include <algorithm>
#include <cmath>

#include <QDateTime>
#include <QRegularExpression>
#include <QStandardPaths>

namespace {

constexpr int ContrastCode = 0x12;
// Looked for again on opening Display at most this often: a search makes
// every monitor answer, and takes seconds.
constexpr qint64 DetectAgainMs = 30 * 1000;

} // namespace

MonitorControl::MonitorControl(QObject *parent)
    : QObject(parent)
{
    m_writeTimer.setSingleShot(true);
    m_writeTimer.setInterval(200);
    connect(&m_writeTimer, &QTimer::timeout, this, [this] {
        for (const Monitor &monitor : std::as_const(m_monitors)) {
            if (monitor.pending >= 0 && !monitor.writing) {
                writeContrast(monitor.connector);
            }
        }
    });
}

QVariantList MonitorControl::monitors() const
{
    QVariantList list;
    for (const Monitor &monitor : m_monitors) {
        list << QVariantMap{
            {QStringLiteral("connector"), monitor.connector},
            {QStringLiteral("model"), monitor.model},
            {QStringLiteral("ddc"), monitor.ddc},
            {QStringLiteral("hasContrast"), monitor.hasContrast},
        };
    }
    return list;
}

int MonitorControl::contrast(const QString &connector) const
{
    const Monitor *monitor = find(connector);
    if (!monitor || !monitor->hasContrast || monitor->contrastMax <= 0) {
        return 0;
    }
    const int value = monitor->pending >= 0 ? monitor->pending : monitor->contrast;
    return int(std::lround(value * 100.0 / monitor->contrastMax));
}

void MonitorControl::bump()
{
    ++m_revision;
    Q_EMIT valuesChanged();
}

const MonitorControl::Monitor *MonitorControl::find(const QString &connector) const
{
    for (const Monitor &monitor : m_monitors) {
        if (monitor.connector == connector) {
            return &monitor;
        }
    }
    return nullptr;
}

MonitorControl::Monitor *MonitorControl::find(const QString &connector)
{
    for (Monitor &monitor : m_monitors) {
        if (monitor.connector == connector) {
            return &monitor;
        }
    }
    return nullptr;
}

// Display 1
//    I2C bus:          /dev/i2c-4
//    DRM connector:    card1-DP-3
//    Monitor:          DEL:DELL U2720Q:ABC123
//
// "Invalid display" is a monitor that did not answer over DDC/CI, usually
// because DDC/CI is off in its own menu. "Phantom display" is a second
// path to a monitor already listed, and is left out.
QList<MonitorControl::Monitor> MonitorControl::parseDetect(const QString &output)
{
    static const QRegularExpression busLine(QStringLiteral("^\\s*I2C bus:\\s*/dev/i2c-(\\d+)"));
    static const QRegularExpression connectorLine(QStringLiteral("^\\s*DRM[ _]connector:\\s*(?:card\\d+-)?(\\S+)"));
    static const QRegularExpression monitorLine(QStringLiteral("^\\s*Monitor:\\s*([^:]*):([^:]*):"));

    QList<Monitor> list;
    Monitor *current = nullptr;
    bool phantom = false;
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1String("Display "))) {
            list.append(Monitor{});
            current = &list.last();
            current->ddc = true;
            phantom = false;
            continue;
        }
        if (line.startsWith(QLatin1String("Invalid display"))) {
            list.append(Monitor{});
            current = &list.last();
            phantom = false;
            continue;
        }
        if (line.startsWith(QLatin1String("Phantom display"))) {
            current = nullptr;
            phantom = true;
            continue;
        }
        if (!current || phantom) {
            continue;
        }
        if (const auto match = busLine.match(line); match.hasMatch()) {
            current->bus = match.captured(1).toInt();
        } else if (const auto match = connectorLine.match(line); match.hasMatch()) {
            current->connector = match.captured(1);
        } else if (const auto match = monitorLine.match(line); match.hasMatch()) {
            current->model = match.captured(2).trimmed();
        }
    }

    // A monitor is told apart by its connector, which is how Settings names
    // screens; one ddcutil could not place is of no use here.
    list.removeIf([](const Monitor &monitor) {
        return monitor.connector.isEmpty() || monitor.bus < 0;
    });
    return list;
}

// "VCP 12 C 50 100": continuous, at 50 of 100. "VCP 12 ERR" when the monitor
// does not have it.
bool MonitorControl::parseVcp(const QString &output, int code, int *current, int *maximum)
{
    const QString hex = QString::number(code, 16).toUpper().rightJustified(2, QLatin1Char('0'));
    const QRegularExpression line(QStringLiteral("^VCP %1 C (\\d+) (\\d+)\\s*$").arg(hex), QRegularExpression::MultilineOption);
    const auto match = line.match(output);
    if (!match.hasMatch()) {
        return false;
    }
    const int max = match.captured(2).toInt();
    if (max <= 0) {
        return false;
    }
    *current = match.captured(1).toInt();
    *maximum = max;
    return true;
}

void MonitorControl::detect()
{
    if (m_detecting || (m_detected && QDateTime::currentMSecsSinceEpoch() - m_detectedAt < DetectAgainMs)) {
        return;
    }
    m_detecting = true;
    Q_EMIT changed();

    enqueue({QStringLiteral("detect"), QStringLiteral("--terse")}, 30000, [this](bool, const QString &output) {
        // ddcutil exits with an error when there is nothing to talk to (no
        // monitor answers, no I2C buses at all); that is no monitors.
        QList<Monitor> found = parseDetect(output);
        for (Monitor &monitor : found) {
            // Keep what is known of a monitor seen before until it answers.
            if (const Monitor *known = find(monitor.connector); known && known->model == monitor.model) {
                monitor.hasContrast = known->hasContrast;
                monitor.contrast = known->contrast;
                monitor.contrastMax = known->contrastMax;
            }
        }
        m_monitors = found;
        m_detecting = false;
        m_detected = true;
        m_detectedAt = QDateTime::currentMSecsSinceEpoch();
        Q_EMIT changed();
        bump();
        for (const Monitor &monitor : std::as_const(m_monitors)) {
            if (monitor.ddc) {
                readContrast(monitor.connector);
            }
        }
    });
}

void MonitorControl::readContrast(const QString &connector)
{
    const Monitor *monitor = find(connector);
    if (!monitor) {
        return;
    }
    const QStringList arguments{QStringLiteral("--bus"), QString::number(monitor->bus), QStringLiteral("getvcp"), QStringLiteral("12"), QStringLiteral("--brief")};
    enqueue(arguments, 10000, [this, connector, model = monitor->model](bool, const QString &output) {
        Monitor *monitor = find(connector);
        if (!monitor || monitor->model != model) {
            return;
        }
        int current = 0;
        int maximum = 0;
        const bool had = monitor->hasContrast;
        monitor->hasContrast = parseVcp(output, ContrastCode, &current, &maximum);
        if (monitor->hasContrast) {
            monitor->contrast = current;
            monitor->contrastMax = maximum;
        }
        if (had != monitor->hasContrast) {
            Q_EMIT changed();
        }
        bump();
    });
}

void MonitorControl::setContrast(const QString &connector, int value)
{
    Monitor *monitor = find(connector);
    if (!monitor || !monitor->hasContrast) {
        return;
    }
    monitor->pending = int(std::lround(std::clamp(value, 0, 100) / 100.0 * monitor->contrastMax));
    bump();
    if (!m_writeTimer.isActive()) {
        m_writeTimer.start();
    }
}

void MonitorControl::writeContrast(const QString &connector)
{
    Monitor *monitor = find(connector);
    if (!monitor || monitor->pending < 0) {
        return;
    }
    const int value = monitor->pending;
    monitor->writing = true;
    const QStringList arguments{QStringLiteral("--bus"), QString::number(monitor->bus), QStringLiteral("setvcp"), QStringLiteral("12"), QString::number(value), QStringLiteral("--noverify")};
    enqueue(arguments, 10000, [this, connector, value](bool ok, const QString &) {
        Monitor *monitor = find(connector);
        if (!monitor) {
            return;
        }
        monitor->writing = false;
        if (ok) {
            monitor->contrast = value;
        }
        if (monitor->pending == value) {
            monitor->pending = -1;
        } else if (monitor->pending >= 0 && !m_writeTimer.isActive()) {
            // Moved on while this one was being sent.
            m_writeTimer.start();
        }
        bump();
    });
}

void MonitorControl::enqueue(const QStringList &arguments, int timeoutMs, std::function<void(bool, const QString &)> done)
{
    m_queue.append(Job{arguments, timeoutMs, std::move(done)});
    if (!m_running) {
        runNext();
    }
}

void MonitorControl::runNext()
{
    if (m_queue.isEmpty()) {
        return;
    }
    const Job job = m_queue.takeFirst();

    const QString program = QStandardPaths::findExecutable(QStringLiteral("ddcutil"));
    if (program.isEmpty()) {
        job.done(false, QString());
        runNext();
        return;
    }

    auto *process = new QProcess(this);
    m_running = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process] {
        process->kill();
    });

    // Exactly once, whether it finished, failed to start or was killed.
    auto finish = [this, process, done = job.done](bool ok) {
        if (process->property("finished").toBool()) {
            return;
        }
        process->setProperty("finished", true);
        const QString output = QString::fromLocal8Bit(process->readAll());
        process->deleteLater();
        m_running = nullptr;
        done(ok, output);
        runNext();
    };
    connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit && code == 0);
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(false);
        }
    });

    timeout->start(job.timeoutMs);
    process->start(program, job.arguments);
}
