#include "mirror.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>

namespace
{
const QString Service = QStringLiteral("org.wildos.Link");
const QString Path = QStringLiteral("/org/wildos/Link/Mirror");
const QString Interface = QStringLiteral("org.wildos.Link.Mirror");

QVariantList parse(const QDBusMessage &reply)
{
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    return QJsonDocument::fromJson(reply.arguments().first().toString().toUtf8()).toVariant().toList();
}
}

MirroredFolders::MirroredFolders(QObject *parent)
    : QObject(parent)
    , m_installed(QFile::exists(QStringLiteral("/usr/libexec/wildos/wildos-link")) && QFile::exists(QStringLiteral("/usr/bin/syncthing")))
{
}

QString MirroredFolders::homePath() const
{
    return QDir::homePath();
}

QDBusInterface *MirroredFolders::mirror()
{
    if (!m_installed) {
        return nullptr;
    }
    if (!m_mirror) {
        m_mirror = new QDBusInterface(Service, Path, Interface, QDBusConnection::sessionBus(), this);
        m_mirror->setTimeout(15000);
    }
    if (!m_signalConnected) {
        m_signalConnected = QDBusConnection::sessionBus().connect(Service, Path, Interface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    }
    return m_mirror;
}

void MirroredFolders::onChanged()
{
    refresh();
}

void MirroredFolders::refresh()
{
    QDBusInterface *iface = mirror();
    if (!iface) {
        return;
    }
    auto *folders = new QDBusPendingCallWatcher(iface->asyncCall(QStringLiteral("Folders")), this);
    connect(folders, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_folders = parse(w->reply());
        m_loaded = true;
        Q_EMIT changed();
    });
    auto *devices = new QDBusPendingCallWatcher(iface->asyncCall(QStringLiteral("Devices")), this);
    connect(devices, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_devices = parse(w->reply());
        Q_EMIT changed();
    });
}

QString MirroredFolders::localPath(const QUrl &folder) const
{
    return folder.isLocalFile() ? QDir::cleanPath(folder.toLocalFile()) : QDir::cleanPath(folder.toString());
}

// The same rules the daemon keeps, checked here so the dialog can say so
// before Mirror is pressed.
QString MirroredFolders::problem(const QUrl &folder, const QString &exceptId) const
{
    const QString home = QFileInfo(QDir::homePath()).canonicalFilePath();
    const QString path = QFileInfo(localPath(folder)).canonicalFilePath();
    if (path.isEmpty() || !path.startsWith(home + QLatin1Char('/'))) {
        return tr("Choose a folder in your home folder.");
    }
    const QStringList parts = path.mid(home.size() + 1).split(QLatin1Char('/'));
    if (parts.first() == QLatin1String("bin") || std::any_of(parts.cbegin(), parts.cend(), [](const QString &p) {
            return p.startsWith(QLatin1Char('.'));
        })) {
        return tr("Hidden folders and system folders can't be mirrored.");
    }
    for (const QVariant &value : m_folders) {
        const QVariantMap other = value.toMap();
        if (other.value(QStringLiteral("id")).toString() == exceptId) {
            continue;
        }
        const QString taken = other.value(QStringLiteral("path")).toString();
        if (taken == path || path.startsWith(taken + QLatin1Char('/')) || taken.startsWith(path + QLatin1Char('/'))) {
            return tr("This folder, or one inside it, is already mirrored.");
        }
    }
    return {};
}

void MirroredFolders::call(const QString &what, const QString &method, const QVariantList &args)
{
    QDBusInterface *iface = mirror();
    if (!iface) {
        Q_EMIT failed(tr("Mirrored folders isn't installed on this PC."));
        return;
    }
    auto *watcher = new QDBusPendingCallWatcher(iface->asyncCallWithArgumentList(method, args), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, what](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            const QString name = reply.errorName();
            // InvalidArgument and Denied carry words meant for people.
            if (name.endsWith(QLatin1String(".InvalidArgument")) || name.endsWith(QLatin1String(".Denied"))
                || name.endsWith(QLatin1String(".NotSupported"))) {
                Q_EMIT failed(reply.errorMessage());
            } else if (name.endsWith(QLatin1String(".UnknownDevice"))) {
                Q_EMIT failed(tr("That device isn't linked any more."));
            } else {
                Q_EMIT failed(tr("The linked devices service didn't answer. Try again."));
            }
        } else {
            Q_EMIT done(what);
        }
        refresh();
    });
}

void MirroredFolders::add(const QUrl &folder, const QStringList &devices, const QString &mode, bool trustedOnly)
{
    call(QStringLiteral("add"), QStringLiteral("Add"), {localPath(folder), devices, mode, trustedOnly});
}

void MirroredFolders::change(const QString &id, const QStringList &devices, const QString &mode, bool trustedOnly)
{
    call(QStringLiteral("change"), QStringLiteral("Change"), {id, devices, mode, trustedOnly});
}

void MirroredFolders::remove(const QString &id)
{
    call(QStringLiteral("remove"), QStringLiteral("Remove"), {id});
}

void MirroredFolders::resolve(const QString &id, const QString &copy, const QString &choice)
{
    call(QStringLiteral("resolve"), QStringLiteral("Resolve"), {id, copy, choice});
}

void MirroredFolders::openFile(const QString &path)
{
    QProcess::startDetached(QStringLiteral("xdg-open"), {QUrl::fromLocalFile(path).toString()});
}

void MirroredFolders::showFolder(const QString &path)
{
    QDBusInterface(QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
                   QStringLiteral("org.freedesktop.FileManager1"))
        .call(QDBus::NoBlock, QStringLiteral("ShowItems"), QStringList{QUrl::fromLocalFile(path).toString()}, QString());
}

QStringList MirroredFolders::foldersWith(const QString &deviceId) const
{
    QStringList names;
    for (const QVariant &value : m_folders) {
        const QVariantMap folder = value.toMap();
        for (const QVariant &device : folder.value(QStringLiteral("devices")).toList()) {
            if (device.toMap().value(QStringLiteral("id")).toString() == deviceId) {
                names.append(folder.value(QStringLiteral("name")).toString());
                break;
            }
        }
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}
