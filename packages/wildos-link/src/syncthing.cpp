#include "syncthing.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTimer>
#include <QUrlQuery>

#include <csignal>
#include <sys/prctl.h>

namespace
{
// The events the folder list is drawn from. Others (every block of every
// file) would wake the daemon for nothing.
const QString Events = QStringLiteral(
    "StateChanged,FolderSummary,FolderCompletion,FolderErrors,FolderPaused,FolderResumed,"
    "DeviceConnected,DeviceDisconnected,LocalIndexUpdated,RemoteIndexUpdated,ItemFinished");

QByteArray randomKey()
{
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    QByteArray key;
    for (int i = 0; i < 40; ++i) {
        key.append(alphabet[QRandomGenerator::system()->bounded(int(sizeof(alphabet) - 1))]);
    }
    return key;
}
}

Syncthing::Syncthing(const QString &home, const QString &socket, quint16 port, QObject *parent)
    : QObject(parent)
    , m_home(home)
    , m_socket(socket)
    , m_port(port)
    , m_net(new QNetworkAccessManager(this))
    , m_restart(new QTimer(this))
{
    m_restart->setSingleShot(true);
    connect(m_restart, &QTimer::timeout, this, &Syncthing::start);
}

Syncthing::~Syncthing()
{
    m_wanted = false;
    if (m_process) {
        m_process->disconnect(this);
        m_process->terminate();
        if (!m_process->waitForFinished(5000)) {
            m_process->kill();
            m_process->waitForFinished(1000);
        }
    }
}

QString Syncthing::binary()
{
    const QString overridden = qEnvironmentVariable("WILDOS_MIRROR_SYNCTHING");
    return overridden.isEmpty() ? QStringLiteral("/usr/bin/syncthing") : overridden;
}

bool Syncthing::installed()
{
    return QFileInfo(binary()).isExecutable();
}

bool Syncthing::prepare()
{
    if (!installed()) {
        return false;
    }
    QDir().mkpath(m_home);
    QFile::setPermissions(m_home, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    if (!QFile::exists(m_home + QStringLiteral("/cert.pem"))) {
        QProcess generate;
        generate.start(binary(), {QStringLiteral("generate"), QStringLiteral("--home=") + m_home, QStringLiteral("--no-default-folder"),
                                  QStringLiteral("--skip-port-probing")});
        if (!generate.waitForFinished(60000) || generate.exitCode() != 0) {
            qWarning("wildos-link: the mirror engine could not make its keys");
            return false;
        }
        // Replaced by ours, so its first run never tries the internet.
        writeConfig();
    }
    QProcess id;
    id.start(binary(), {QStringLiteral("serve"), QStringLiteral("--home=") + m_home, QStringLiteral("--device-id")});
    if (!id.waitForFinished(30000) || id.exitCode() != 0) {
        return false;
    }
    m_deviceId = QString::fromLatin1(id.readAllStandardOutput()).trimmed();
    return m_deviceId.size() == 63;
}

// The first config, before it ever runs. Later runs keep the file (it holds
// what the database is keyed on) and the daemon puts the same options back
// through the API each time it starts.
void Syncthing::writeConfig()
{
    QFile generated(m_home + QStringLiteral("/config.xml"));
    QByteArray version = "37";
    if (generated.open(QIODevice::ReadOnly)) {
        const QByteArray head = generated.read(4096);
        const int at = head.indexOf("version=\"");
        if (at >= 0) {
            version = head.mid(at + 9, head.indexOf('"', at + 9) - at - 9);
        }
        generated.close();
    }
    QSaveFile config(m_home + QStringLiteral("/config.xml"));
    if (!config.open(QIODevice::WriteOnly)) {
        return;
    }
    config.write("<configuration version=\"" + version + "\">\n"
                 "    <gui enabled=\"true\" tls=\"false\" debugging=\"false\">\n"
                 "        <address>127.0.0.1:0</address>\n"
                 "    </gui>\n"
                 "    <options>\n"
                 "        <listenAddress>tcp://:" + QByteArray::number(m_port) + "</listenAddress>\n"
                 "        <globalAnnounceEnabled>false</globalAnnounceEnabled>\n"
                 "        <localAnnounceEnabled>false</localAnnounceEnabled>\n"
                 "        <relaysEnabled>false</relaysEnabled>\n"
                 "        <natEnabled>false</natEnabled>\n"
                 "        <startBrowser>false</startBrowser>\n"
                 "        <urAccepted>-1</urAccepted>\n"
                 "        <autoUpgradeIntervalH>0</autoUpgradeIntervalH>\n"
                 "        <crashReportingEnabled>false</crashReportingEnabled>\n"
                 "        <announceLANAddresses>false</announceLANAddresses>\n"
                 "        <stunKeepaliveStartS>0</stunKeepaliveStartS>\n"
                 "        <setLowPriority>true</setLowPriority>\n"
                 "    </options>\n"
                 "</configuration>\n");
    config.commit();
}

void Syncthing::start()
{
    m_wanted = true;
    if (m_process || !installed()) {
        return;
    }
    if (m_deviceId.isEmpty() && !prepare()) {
        return;
    }
    QFile::remove(m_socket);
    m_apiKey = randomKey();
    m_ready = false;
    m_tries = 0;
    m_lastEvent = 0;

    auto *process = new QProcess(this);
    m_process = process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    // The key goes through the environment, which only this account can
    // read, rather than the command line, which anyone can.
    env.insert(QStringLiteral("STGUIAPIKEY"), QString::fromLatin1(m_apiKey));
    env.insert(QStringLiteral("STNOUPGRADE"), QStringLiteral("1"));
    env.insert(QStringLiteral("STNORESTART"), QStringLiteral("1"));
    env.insert(QStringLiteral("STNODEFAULTFOLDER"), QStringLiteral("1"));
    // Its memory is mostly the Go heap; returning it sooner keeps an idle
    // engine small.
    env.insert(QStringLiteral("GOGC"), QStringLiteral("50"));
    process->setProcessEnvironment(env);
    process->setProgram(binary());
    process->setArguments({QStringLiteral("serve"), QStringLiteral("--home=") + m_home, QStringLiteral("--no-browser"),
                           QStringLiteral("--no-restart"), QStringLiteral("--no-upgrade"),
                           QStringLiteral("--gui-address=unix://") + m_socket, QStringLiteral("--logfile=") + m_home + QStringLiteral("/engine.log"),
                           QStringLiteral("--log-max-size=1000000"), QStringLiteral("--log-max-old-files=1")});
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    // It goes when the daemon goes, even if the daemon is killed.
    process->setChildProcessModifier([] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
    });
    connect(process, &QProcess::finished, this, [this, process] {
        process->deleteLater();
        if (m_events) {
            m_events->abort();
        }
        const bool wasReady = m_ready;
        m_ready = false;
        if (wasReady) {
            Q_EMIT stopped();
        }
        if (m_wanted) {
            qWarning("wildos-link: the mirror engine stopped; starting it again");
            m_restart->start(5000);
        }
    });
    process->start();
    waitForApi();
}

void Syncthing::stop()
{
    m_wanted = false;
    m_restart->stop();
    if (m_process) {
        // Its own shutdown, so it closes its database cleanly.
        call("POST", QStringLiteral("/rest/system/shutdown"));
        QPointer<QProcess> process = m_process;
        QTimer::singleShot(10000, this, [process] {
            if (process) {
                process->kill();
            }
        });
    }
}

qint64 Syncthing::residentKiB() const
{
    if (!m_process || m_process->processId() <= 0) {
        return 0;
    }
    QFile status(QStringLiteral("/proc/%1/status").arg(m_process->processId()));
    if (!status.open(QIODevice::ReadOnly)) {
        return 0;
    }
    for (const QByteArray &line : status.readAll().split('\n')) {
        if (line.startsWith("VmRSS:")) {
            return line.mid(6).trimmed().split(' ').value(0).toLongLong();
        }
    }
    return 0;
}

void Syncthing::waitForApi()
{
    if (!m_process || m_ready) {
        return;
    }
    call("GET", QStringLiteral("/rest/system/ping"), {}, [this](bool ok, const QJsonDocument &) {
        if (!m_process) {
            return;
        }
        if (ok) {
            m_ready = true;
            Q_EMIT ready();
            pollEvents();
            return;
        }
        if (++m_tries > 240) {
            qWarning("wildos-link: the mirror engine did not start");
            m_process->kill();
            return;
        }
        QTimer::singleShot(250, this, &Syncthing::waitForApi);
    });
}

void Syncthing::call(const QByteArray &verb, const QString &path, const QJsonDocument &body, Done done)
{
    // Qt sends a request over a local socket only for this scheme.
    QUrl url(QStringLiteral("unix+http://localhost") + path);
    QNetworkRequest request(url);
    // HTTP over the socket, which only this account can open.
    request.setAttribute(QNetworkRequest::FullLocalServerNameAttribute, m_socket);
    request.setRawHeader("X-API-Key", m_apiKey);
    request.setTransferTimeout(path.startsWith(QLatin1String("/rest/events")) ? 90000 : 30000);
    QByteArray data;
    if (!body.isNull()) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        data = body.toJson(QJsonDocument::Compact);
    }
    QNetworkReply *reply = m_net->sendCustomRequest(request, verb, data);
    if (path.startsWith(QLatin1String("/rest/events"))) {
        m_events = reply;
    }
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const bool ok = reply->error() == QNetworkReply::NoError;
        if (done) {
            done(ok, ok ? QJsonDocument::fromJson(reply->readAll()) : QJsonDocument());
        }
    });
}

void Syncthing::pollEvents()
{
    if (!m_ready) {
        return;
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("since"), QString::number(m_lastEvent));
    query.addQueryItem(QStringLiteral("timeout"), QStringLiteral("60"));
    query.addQueryItem(QStringLiteral("events"), Events);
    call("GET", QStringLiteral("/rest/events?") + query.toString(QUrl::FullyEncoded), {}, [this](bool ok, const QJsonDocument &reply) {
        if (!m_ready) {
            return;
        }
        if (!ok) {
            QTimer::singleShot(2000, this, &Syncthing::pollEvents);
            return;
        }
        for (const QJsonValue &value : reply.array()) {
            const QJsonObject entry = value.toObject();
            const qint64 id = entry.value(QStringLiteral("id")).toInteger();
            // A restarted engine counts from 1 again.
            if (id < m_lastEvent) {
                m_lastEvent = 0;
            }
            m_lastEvent = qMax(m_lastEvent, id);
            Q_EMIT event(entry.value(QStringLiteral("type")).toString(), entry.value(QStringLiteral("data")).toObject());
        }
        pollEvents();
    });
}
