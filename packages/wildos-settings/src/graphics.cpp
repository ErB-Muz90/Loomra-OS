#include "graphics.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QVariantMap>

namespace
{
const QString helper = QStringLiteral("/usr/libexec/wildos/settings-graphics-driver");
const QString buildFile = QStringLiteral("/var/lib/wildos/graphics-driver/build");
// PCI device IDs Debian's pinned 550 driver supports (tools/drivers/make-tables.sh).
const QString debianIds = QStringLiteral("/usr/share/wildos/nvidia-supported.ids");

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}
}

Graphics::Graphics(QObject *parent)
    : QObject(parent)
{
    // The first NVIDIA display controller (PCI class 0x03xxxx, vendor 0x10de).
    const QDir pci(QStringLiteral("/sys/bus/pci/devices"));
    for (const QString &address : pci.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString path = pci.filePath(address);
        if (readFile(path + QStringLiteral("/vendor")) == "0x10de" && readFile(path + QStringLiteral("/class")).startsWith("0x03")) {
            m_device = path;
            QProcess lspci;
            lspci.start(QStringLiteral("lspci"), {QStringLiteral("-s"), address, QStringLiteral("-mm")});
            if (lspci.waitForFinished(3000)) {
                // 01:00.0 "VGA compatible controller" "NVIDIA Corporation" "GA104M [GeForce RTX 3070 Mobile]" ...
                QStringList fields;
                QRegularExpressionMatchIterator it = QRegularExpression(QStringLiteral("\"([^\"]*)\"")).globalMatch(QString::fromUtf8(lspci.readAllStandardOutput()));
                while (it.hasNext()) {
                    fields << it.next().captured(1);
                }
                // The marketing name is the part in brackets, when lspci knows it.
                if (fields.size() >= 3) {
                    const QRegularExpressionMatch bracket = QRegularExpression(QStringLiteral("\\[([^\\]]+)\\]")).match(fields.at(2));
                    m_name = bracket.hasMatch() ? bracket.captured(1) : fields.at(2);
                }
            }
            if (m_name.isEmpty()) {
                m_name = tr("NVIDIA graphics");
            }
            break;
        }
    }
    if (m_device.isEmpty()) {
        return;
    }
    // The helper keeps the list of series and which cards each drives, so
    // the page and the install can't disagree.
    QProcess series;
    series.start(helper, {QStringLiteral("series")});
    if (series.waitForFinished(3000)) {
        m_series = QString::fromUtf8(series.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    }
    const QByteArray id = readFile(m_device + QStringLiteral("/device")).mid(2);
    QFile ids(debianIds);
    if (!id.isEmpty() && ids.open(QIODevice::ReadOnly)) {
        while (!ids.atEnd()) {
            if (ids.readLine().trimmed() == id) {
                m_debianSupported = true;
                break;
            }
        }
    }
}

QString Graphics::driverInUse() const
{
    if (m_device.isEmpty()) {
        return {};
    }
    const QFileInfo link(m_device + QStringLiteral("/driver"));
    return link.exists() ? QFileInfo(link.symLinkTarget()).fileName() : QString();
}

bool Graphics::nvidiaInstalled() const
{
    return QFile::exists(QStringLiteral("/var/lib/dpkg/info/nvidia-driver.list"));
}

QString Graphics::nvidiaBuild() const
{
    if (!nvidiaInstalled()) {
        return {};
    }
    // Installed before Settings kept a note: Debian's was the only one.
    const QByteArray note = readFile(buildFile);
    return note.startsWith("nvidia") ? QStringLiteral("nvidia") : QStringLiteral("debian");
}

QString Graphics::nvidiaSeries() const
{
    if (nvidiaBuild() != QLatin1String("nvidia")) {
        return {};
    }
    return QString::fromUtf8(readFile(buildFile)).section(QLatin1Char(' '), 1, 1);
}

QString Graphics::nvidiaVersion() const
{
    if (!nvidiaInstalled()) {
        return {};
    }
    QProcess dpkg;
    dpkg.start(QStringLiteral("dpkg-query"), {QStringLiteral("-W"), QStringLiteral("-f=${Version}"), QStringLiteral("nvidia-driver")});
    if (!dpkg.waitForFinished(3000)) {
        return {};
    }
    // 620.70.10-1 or 550.163.01-6: the upstream part.
    return QString::fromUtf8(dpkg.readAllStandardOutput()).section(QLatin1Char(':'), -1).section(QLatin1Char('-'), 0, 0);
}

bool Graphics::canUseNvidiaBuild() const
{
    return !m_series.isEmpty();
}

QStringList Graphics::nvidiaSeriesList() const
{
    return m_series;
}

bool Graphics::canUseDebianBuild() const
{
    return m_debianSupported;
}

// The firmware's SecureBoot variable: four bytes of attributes, then 1 for on.
bool Graphics::secureBoot() const
{
    const QByteArray value = readFile(QStringLiteral("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c"));
    return value.size() >= 5 && value.at(4) == 1;
}

bool Graphics::restartNeeded() const
{
    const QString running = driverInUse();
    return nvidiaInstalled() ? running != QLatin1String("nvidia") : running == QLatin1String("nvidia");
}

void Graphics::useDriver(const QString &driver, const QString &series)
{
    if (m_process) {
        return;
    }
    QStringList arguments{helper, driver};
    if (driver == QLatin1String("nvidia-own")) {
        if (!m_series.contains(series)) {
            return;
        }
        arguments << series;
    } else if (driver != QLatin1String("nvidia") && driver != QLatin1String("open")) {
        return;
    }
    m_error.clear();
    m_reason.clear();
    m_step = tr("Waiting for your password");
    // The stages show from the start, all still to come, while the password
    // is asked for; the helper says the same plan once it runs.
    m_plan = driver == QLatin1String("open") ? QStringLiteral("remove") : QStringLiteral("install");
    m_stages = QList<Stage>(m_plan == QLatin1String("install") ? 5 : 2, Stage{QStringLiteral("pending"), {}, {}});
    m_stageNumber = 0;
    m_stagePercent = -1;
    m_version = driver == QLatin1String("nvidia-own") ? series : QString();
    m_log.clear();
    Q_EMIT logChanged();
    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] {
        bool logged = false;
        while (m_process->canReadLine()) {
            QString line = QString::fromUtf8(m_process->readLine());
            line.chop(line.endsWith(QLatin1Char('\n')) ? 1 : 0);
            if (line.startsWith(QLatin1String("log "))) {
                m_log += line.mid(4) + QLatin1Char('\n');
                logged = true;
            } else {
                readLine(line.trimmed());
            }
        }
        if (logged) {
            // Show details keeps the newest part: a whole install is a few
            // hundred lines, a dkms build that fails can be thousands.
            if (m_log.size() > 200000) {
                m_log = m_log.right(150000).section(QLatin1Char('\n'), 1);
            }
            Q_EMIT logChanged();
        }
        Q_EMIT changed();
    });
    connect(m_process, &QProcess::finished, this, [this](int code) {
        if (code == 126 || code == 127) {
            m_error = tr("Nothing was changed because the password was not given.");
        } else if (code == 4) {
            m_error = tr("Debian's NVIDIA driver doesn't support this graphics card, so it keeps the open driver.");
        } else if (code == 7) {
            m_error = tr("This version of NVIDIA's driver doesn't support this graphics card, so the driver was not changed.");
        } else if (code == 5) {
            m_error = tr("NVIDIA's driver could not be installed whole on this PC, so the open driver was kept.");
        } else if (code == 8) {
            // apt refused before changing anything; its own words say why,
            // and the internet is not to blame (#265).
            m_error = m_reason.isEmpty() ? tr("The package manager stopped before changing anything. Show details has what it said.")
                                         : tr("The package manager stopped before changing anything. It said: %1").arg(m_reason);
        } else if (code != 0) {
            m_error = tr("The driver could not be changed. Check the internet connection and try again.");
        }
        m_process->deleteLater();
        m_process = nullptr;
        m_step.clear();
        Q_EMIT changed();
    });
    m_process->start(QStringLiteral("pkexec"), arguments);
    Q_EMIT changed();
}

// The helper's lines (see the top of settings-graphics-driver).
void Graphics::readLine(const QString &line)
{
    const QString word = line.section(QLatin1Char(' '), 0, 0);
    const QString rest = line.section(QLatin1Char(' '), 1);
    const auto at = [this](const QString &number) -> Stage * {
        bool ok = false;
        const int n = number.toInt(&ok);
        return ok && n >= 1 && n <= m_stages.size() ? &m_stages[n - 1] : nullptr;
    };
    if (word == QLatin1String("step")) {
        m_step = rest;
    } else if (word == QLatin1String("reason")) {
        m_reason = rest;
    } else if (word == QLatin1String("code")) {
        m_code = rest;
    } else if (word == QLatin1String("plan")) {
        const int count = rest == QLatin1String("install") ? 5 : 2;
        if (m_plan != rest || m_stages.size() != count) {
            m_plan = rest;
            m_stages = QList<Stage>(count, Stage{QStringLiteral("pending"), {}, {}});
        }
    } else if (word == QLatin1String("version")) {
        m_version = rest;
    } else if (word == QLatin1String("stage")) {
        if (Stage *stage = at(rest.section(QLatin1Char(' '), 0, 0))) {
            stage->state = rest.section(QLatin1Char(' '), 1, 1);
            stage->amount.clear();
            if (stage->state == QLatin1String("active")) {
                m_stageNumber = rest.section(QLatin1Char(' '), 0, 0).toInt();
                m_stagePercent = -1;
            }
        }
    } else if (word == QLatin1String("hint")) {
        if (Stage *stage = at(rest.section(QLatin1Char(' '), 0, 0))) {
            stage->hint = rest.section(QLatin1Char(' '), 1, 1);
        }
    } else if (word == QLatin1String("progress")) {
        bool ok = false;
        const int percent = rest.toInt(&ok);
        if (ok) {
            m_stagePercent = qBound(0, percent, 100);
        }
    } else if (word == QLatin1String("bytes") || word == QLatin1String("files")) {
        if (Stage *stage = at(rest.section(QLatin1Char(' '), 0, 0))) {
            const qint64 done = rest.section(QLatin1Char(' '), 1, 1).toLongLong();
            const qint64 total = rest.section(QLatin1Char(' '), 2, 2).toLongLong();
            const QLocale locale;
            stage->amount = word == QLatin1String("bytes")
                ? tr("%1 of %2").arg(locale.formattedDataSize(done, 0, QLocale::DataSizeSIFormat),
                                     locale.formattedDataSize(total, 0, QLocale::DataSizeSIFormat))
                : tr("%1 of %2 files").arg(done).arg(total);
        }
    }
}

QVariantList Graphics::stages() const
{
    static const char *const install[] = {
        QT_TR_NOOP("Download the driver"), QT_TR_NOOP("Check the download"), QT_TR_NOOP("Build it for this PC"),
        QT_TR_NOOP("Sign it for Secure Boot"), QT_TR_NOOP("Set it to start with the PC"),
    };
    static const char *const remove[] = {
        QT_TR_NOOP("Remove NVIDIA's driver"),
        QT_TR_NOOP("Set the open driver to start with the PC"),
    };
    QVariantList list;
    for (int i = 0; i < m_stages.size(); ++i) {
        const Stage &stage = m_stages.at(i);
        const bool active = stage.state == QLatin1String("active");
        // The line under a stage: how much is done while it runs, else what
        // it is doing. Finished stages keep only what Secure Boot needed.
        QString hint;
        if (active && !stage.amount.isEmpty()) {
            hint = stage.amount;
        } else if (active || stage.hint.startsWith(QLatin1String("sb-"))) {
            if (stage.hint == QLatin1String("long")) {
                hint = tr("The long step. About 5 minutes on most PCs.");
            } else if (stage.hint == QLatin1String("replace")) {
                hint = tr("Taking out the driver installed now first.");
            } else if (stage.hint == QLatin1String("startup")) {
                hint = tr("Updating the start-up files.");
            } else if (stage.hint == QLatin1String("store")) {
                hint = tr("Updating Store apps for the new driver.");
            } else if (stage.hint == QLatin1String("sb-off")) {
                hint = tr("Not needed, Secure Boot is off.");
            } else if (stage.hint == QLatin1String("sb-trusted")) {
                hint = tr("Not needed again, this PC already trusts its key.");
            } else if (stage.hint == QLatin1String("sb-code")) {
                hint = tr("Your PC asks for a code at the next restart.");
            }
        }
        const char *title = m_plan == QLatin1String("remove") ? remove[qMin(i, 1)] : install[qMin(i, 4)];
        list.append(QVariantMap{
            {QStringLiteral("title"), tr(title)},
            {QStringLiteral("state"), stage.state},
            {QStringLiteral("hint"), hint},
        });
    }
    return list;
}

qreal Graphics::progress() const
{
    if (m_stages.isEmpty()) {
        return 0;
    }
    qreal done = 0;
    for (const Stage &stage : m_stages) {
        if (stage.state == QLatin1String("done")) {
            done += 1;
        } else if (stage.state == QLatin1String("active")) {
            done += qMax(0, m_stagePercent) / 100.0;
        }
    }
    return done / m_stages.size();
}

bool Graphics::trialFailed() const
{
    return QFile::exists(QStringLiteral("/var/lib/wildos/graphics-driver/failed"));
}

void Graphics::restart()
{
    // Plasma's own restart path first, so open apps get the chance to save.
    // Between a driver switch and the restart, newly started programs cannot
    // draw, and that includes Plasma's sign-out screen: its restart can wait
    // for ever. So the system's own restart follows 20 seconds later
    // whatever happens to the first.
    QProcess::startDetached(QStringLiteral("systemd-run"),
                            {QStringLiteral("--user"), QStringLiteral("--collect"), QStringLiteral("--on-active=20"), QStringLiteral("systemctl"),
                             QStringLiteral("reboot")});
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.Shutdown"), QStringLiteral("/Shutdown"), QStringLiteral("org.kde.Shutdown"),
                                                  QStringLiteral("logoutAndReboot"));
    QDBusConnection::sessionBus().asyncCall(message);
}

// An install still running when Settings closes carries on by itself: the
// process is let go rather than killed with this object (the helper ignores
// the closed pipe), so dpkg is never stopped halfway.
Graphics::~Graphics()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->setParent(nullptr);
        m_process = nullptr;
    }
}
