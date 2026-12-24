#include "securitykeys.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>

#include <pwd.h>
#include <unistd.h>

namespace
{
const QString folder = QStringLiteral("/etc/wildos/security-keys");
const QString indexFile = QStringLiteral("/etc/wildos/security-keys/keys.json");
const QString helper = QStringLiteral("/usr/libexec/wildos/settings-security-keys");

QString me()
{
    const passwd *pw = getpwuid(getuid());
    return pw ? QString::fromLocal8Bit(pw->pw_name) : QString();
}
}

SecurityKeys::SecurityKeys(QObject *parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
{
    // The folder only appears with the first key, so /etc/wildos is
    // watched until then.
    m_watcher->addPath(QDir(folder).exists() ? folder : QStringLiteral("/etc/wildos"));
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (QDir(folder).exists() && !m_watcher->directories().contains(folder)) {
            m_watcher->addPath(folder);
        }
        load();
    });
    load();

    // Plugging a key in or out shows nowhere Settings can listen without
    // udev, so the add dialog looks once a second while it is open.
    m_poll = new QTimer(this);
    m_poll->setInterval(1000);
    connect(m_poll, &QTimer::timeout, this, &SecurityKeys::checkPlugged);
    checkPlugged();
}

void SecurityKeys::watch(bool on)
{
    if (on) {
        checkPlugged();
        m_poll->start();
    } else {
        m_poll->stop();
    }
}

void SecurityKeys::load()
{
    QVariantList keys;
    QFile file(indexFile);
    if (file.open(QIODevice::ReadOnly)) {
        const QString user = me();
        const QJsonArray all = QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String("keys")).toArray();
        for (const QJsonValue &value : all) {
            const QJsonObject key = value.toObject();
            if (key.value(QLatin1String("user")).toString() != user) {
                continue;
            }
            keys.append(QVariantMap{
                {QStringLiteral("id"), key.value(QLatin1String("id")).toString()},
                {QStringLiteral("name"), key.value(QLatin1String("name")).toString()},
                {QStringLiteral("added"), double(key.value(QLatin1String("added")).toInteger()) * 1000.0},
            });
        }
    }
    if (keys != m_keys) {
        m_keys = keys;
        Q_EMIT changed();
    }
}

// A FIDO key's HID report descriptor opens with the FIDO usage page,
// 0xF1D0, as security-key-turn checks at sign-in.
void SecurityKeys::checkPlugged()
{
    bool found = false;
    const QDir hidraw(QStringLiteral("/sys/class/hidraw"));
    const QStringList nodes = hidraw.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &node : nodes) {
        QFile descriptor(hidraw.filePath(node + QStringLiteral("/device/report_descriptor")));
        if (descriptor.open(QIODevice::ReadOnly) && descriptor.read(3) == QByteArray("\x06\xd0\xf1", 3)) {
            found = true;
            break;
        }
    }
    if (found != m_plugged) {
        m_plugged = found;
        Q_EMIT pluggedChanged();
    }
}

void SecurityKeys::run(const QStringList &args, const QString &busy, const QString &name)
{
    if (m_process) {
        return;
    }
    m_busy = busy;
    Q_EMIT busyChanged();
    m_process = new QProcess(this);
    auto *process = m_process;
    connect(process, &QProcess::finished, this, [this, process, args, name](int code, QProcess::ExitStatus status) {
        const QString error = QString::fromUtf8(process->readAllStandardError()).trimmed().split(QLatin1Char('\n')).last();
        const QString out = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
        process->deleteLater();
        m_process = nullptr;
        m_busy.clear();
        Q_EMIT busyChanged();
        load();
        if (status == QProcess::NormalExit && code == 0) {
            QString shown = name;
            if (args.first() == QLatin1String("add")) {
                for (const QVariant &key : std::as_const(m_keys)) {
                    if (key.toMap().value(QStringLiteral("id")).toString() == out) {
                        shown = key.toMap().value(QStringLiteral("name")).toString();
                    }
                }
            }
            Q_EMIT done(args.first() == QLatin1String("add") ? QStringLiteral("added") : QStringLiteral("removed"), shown);
        } else if (code == 126 || code == 127) {
            // pkexec: the password prompt was closed, or no agent.
            Q_EMIT failed(QString());
        } else {
            Q_EMIT failed(error.isEmpty() ? tr("Loomra OS couldn't change your security keys.") : error);
        }
    });
    process->start(QStringLiteral("pkexec"), QStringList{helper} + args);
}

void SecurityKeys::add()
{
    run({QStringLiteral("add")}, QStringLiteral("add"), QString());
}

void SecurityKeys::remove(const QString &id)
{
    QString name;
    for (const QVariant &key : std::as_const(m_keys)) {
        if (key.toMap().value(QStringLiteral("id")).toString() == id) {
            name = key.toMap().value(QStringLiteral("name")).toString();
        }
    }
    run({QStringLiteral("remove"), id}, id, name);
}

// Stops waiting for the touch. pkexec's child is root's, so the key's own
// time limit ends it; Settings just stops waiting.
void SecurityKeys::cancel()
{
    if (m_process && m_busy == QLatin1String("add")) {
        m_process->disconnect(this);
        connect(m_process, &QProcess::finished, m_process, &QObject::deleteLater);
        m_process = nullptr;
        m_busy.clear();
        Q_EMIT busyChanged();
    }
}
