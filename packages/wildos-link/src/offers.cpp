#include "offers.h"

#include "connection.h"
#include "crypto.h"
#include "packet.h"
#include "service.h"
#include "share.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QSslSocket>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <memory>

namespace
{
const QString Server = QStringLiteral("org.freedesktop.Notifications");
const QString ServerPath = QStringLiteral("/org/freedesktop/Notifications");
const QString Offer = QStringLiteral("wildos.offer");
const QString Accept = QStringLiteral("wildos.offer.accept");
const QString Decline = QStringLiteral("wildos.offer.decline");
const QString Start = QStringLiteral("wildos.payload.start");
// An offer is one short line; nothing longer is read before the person says yes.
constexpr int MaxOfferLine = 4096;
constexpr int OfferWaitMs = 10 * 1000;
constexpr int AnswerMs = 2 * 60 * 1000;
constexpr int IdleMs = 60 * 1000;
constexpr int MaxWaiting = 3;
constexpr int PerAddressPerMinute = 3;
// The sender waits a little longer than the receiver asks, so the
// receiver's own expiry is what ends an unanswered offer.
constexpr int SenderWaitMs = AnswerMs + 15 * 1000;
constexpr qint64 MaxSize = qint64(1) << 40;

QString plainAddress(const QHostAddress &address)
{
    return address.protocol() == QAbstractSocket::IPv6Protocol && address.toIPv4Address() ? QHostAddress(address.toIPv4Address()).toString()
                                                                                          : address.toString();
}

QString downloads()
{
    QString directory = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return directory.isEmpty() ? QDir::homePath() : directory;
}
}

Offers::Offers(Service *service)
    : QObject(service)
    , m_service(service)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(Server, ServerPath, Server, QStringLiteral("ActionInvoked"), this, SLOT(onActionInvoked(uint, QString)));
    bus.connect(Server, ServerPath, Server, QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));
}

uint Offers::notify(const QString &title, const QString &text, const QStringList &actions, int timeout, uint replaces, bool quiet)
{
    QVariantMap hints{{QStringLiteral("desktop-entry"), QStringLiteral("org.wildos.Settings")}, {QStringLiteral("x-wildos-link"), true}};
    if (quiet) {
        hints.insert(QStringLiteral("urgency"), QVariant::fromValue(uchar(0)));
        hints.insert(QStringLiteral("suppress-sound"), true);
    }
    QDBusInterface server(Server, ServerPath, Server);
    const QDBusReply<uint> reply = server.call(QStringLiteral("Notify"), tr("Linked devices"), replaces, QStringLiteral("folder-download"), title,
                                               text.toHtmlEscaped(), actions, hints, timeout);
    return reply.isValid() ? reply.value() : 0;
}

bool Offers::allowed(const QString &address)
{
    int waiting = 0;
    for (const Incoming &in : std::as_const(m_incoming)) {
        if (!in.accepted) {
            ++waiting;
            if (in.address == address) {
                return false;
            }
        }
    }
    if (waiting >= MaxWaiting) {
        return false;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<qint64> &times = m_recent[address];
    times.removeIf([now](qint64 when) {
        return now - when > 60 * 1000;
    });
    if (times.size() >= PerAddressPerMinute) {
        return false;
    }
    times.append(now);
    if (m_recent.size() > 256) {
        m_recent.removeIf([](const auto &it) {
            return it.value().isEmpty();
        });
    }
    return true;
}

void Offers::incoming(QSslSocket *socket, const QByteArray &)
{
    const QString address = plainAddress(socket->peerAddress());
    if (!allowed(address)) {
        socket->abort();
        socket->deleteLater();
        return;
    }
    socket->setParent(this);
    Incoming in;
    in.socket = socket;
    in.address = address;
    in.timer = new QTimer(this);
    in.timer->setSingleShot(true);
    connect(in.timer, &QTimer::timeout, this, [this, socket] {
        const auto it = m_incoming.constFind(socket);
        if (it == m_incoming.cend()) {
            return;
        }
        // Unanswered in time is a no; a stalled transfer or a silent
        // sender just ends.
        if (it->offered && !it->accepted) {
            answer(socket, false);
        } else {
            endIncoming(socket, false);
        }
    });
    in.timer->start(OfferWaitMs);
    m_incoming.insert(socket, in);
    connect(socket, &QSslSocket::readyRead, this, [this, socket] {
        const auto it = m_incoming.constFind(socket);
        if (it == m_incoming.cend()) {
            return;
        }
        if (it->accepted) {
            receive(socket);
        } else if (!it->offered) {
            readOffer(socket);
        } else if (socket->bytesAvailable() > MaxOfferLine) {
            // Nothing more is expected before the answer.
            endIncoming(socket, false);
        }
    });
    connect(socket, &QSslSocket::disconnected, this, [this, socket] {
        if (m_incoming.contains(socket) && m_incoming.value(socket).accepted) {
            receive(socket);
        }
        if (m_incoming.contains(socket)) {
            endIncoming(socket, false);
        }
    });
    readOffer(socket);
}

void Offers::readOffer(QSslSocket *socket)
{
    if (!socket->canReadLine()) {
        if (socket->bytesAvailable() > MaxOfferLine) {
            endIncoming(socket, false);
        }
        return;
    }
    const QByteArray line = socket->readLine(MaxOfferLine + 1);
    const Packet packet = Packet::parse(line);
    const qint64 size = packet.body.value(QStringLiteral("size")).toInteger();
    const QString filename = Share::safeName(packet.body.value(QStringLiteral("filename")).toString(), QString());
    if (line.size() > MaxOfferLine || packet.type != Offer || filename.isEmpty() || size <= 0 || size > MaxSize) {
        endIncoming(socket, false);
        return;
    }
    Incoming &in = m_incoming[socket];
    in.offered = true;
    in.filename = filename;
    in.size = size;
    in.deviceName = packet.body.value(QStringLiteral("deviceName")).toString().simplified().left(64);
    if (in.deviceName.isEmpty()) {
        in.deviceName = tr("A nearby PC");
    }
    in.timer->start(AnswerMs);
    ask(socket);
}

void Offers::ask(QSslSocket *socket)
{
    Incoming &in = m_incoming[socket];
    if (QStorageInfo(downloads()).bytesAvailable() < in.size) {
        notify(tr("%1 tried to send you a file").arg(in.deviceName),
               tr("%1 is %2, more than this PC has room for.").arg(in.filename, QLocale::system().formattedDataSize(in.size)), {}, -1);
        answer(socket, false);
        return;
    }
    in.notification = notify(tr("%1 wants to send you a file").arg(in.deviceName),
                             tr("%1, %2. This device isn't linked to this PC.").arg(in.filename, QLocale::system().formattedDataSize(in.size)),
                             {QStringLiteral("decline"), tr("Decline"), QStringLiteral("accept"), tr("Accept")}, AnswerMs);
    if (in.notification == 0) {
        // Nobody can be asked, so the answer is no.
        answer(socket, false);
    }
}

void Offers::onActionInvoked(uint id, const QString &key)
{
    if (const QString path = m_saved.value(id); !path.isEmpty()) {
        if (key == QLatin1String("open-file")) {
            QProcess::startDetached(QStringLiteral("xdg-open"), {QUrl::fromLocalFile(path).toString()});
        } else if (key == QLatin1String("show-file")) {
            QDBusInterface(QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
                           QStringLiteral("org.freedesktop.FileManager1"))
                .call(QDBus::NoBlock, QStringLiteral("ShowItems"), QStringList{QUrl::fromLocalFile(path).toString()}, QString());
        }
        return;
    }
    for (auto it = m_incoming.begin(); it != m_incoming.end(); ++it) {
        if (it->notification == id && id != 0 && it->offered && !it->accepted) {
            QSslSocket *socket = it.key();
            it->notification = 0;
            answer(socket, key == QLatin1String("accept"));
            return;
        }
    }
}

void Offers::onClosed(uint id, uint)
{
    m_saved.remove(id);
    for (auto it = m_incoming.begin(); it != m_incoming.end(); ++it) {
        if (it->notification == id && id != 0 && !it->accepted) {
            // Dismissed without an answer is a no.
            QSslSocket *socket = it.key();
            it->notification = 0;
            answer(socket, false);
            return;
        }
    }
}

void Offers::answer(QSslSocket *socket, bool accept)
{
    const auto it = m_incoming.find(socket);
    if (it == m_incoming.end() || !socket) {
        return;
    }
    if (!accept) {
        socket->write(Packet::make(Decline).serialise());
        socket->flush();
        endIncoming(socket, false);
        return;
    }
    const QString directory = downloads();
    QDir().mkpath(directory);
    it->path = Share::freePath(directory, it->filename);
    it->file = new QFile(it->path + QStringLiteral(".part"), this);
    if (!it->file->open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        delete it->file;
        it->file = nullptr;
        socket->write(Packet::make(Decline).serialise());
        socket->flush();
        endIncoming(socket, false);
        return;
    }
    it->accepted = true;
    it->timer->start(IdleMs);
    socket->write(Packet::make(Accept).serialise());
    receive(socket);
}

void Offers::receive(QSslSocket *socket)
{
    const auto it = m_incoming.find(socket);
    if (it == m_incoming.end()) {
        return;
    }
    it->timer->start(IdleMs);
    if (!it->started) {
        if (!socket->canReadLine()) {
            if (socket->bytesAvailable() > MaxOfferLine) {
                endIncoming(socket, false);
            }
            return;
        }
        const Packet packet = Packet::parse(socket->readLine(MaxOfferLine + 1));
        if (packet.type != Start || packet.body.value(QStringLiteral("size")).toInteger() != it->size) {
            endIncoming(socket, false);
            return;
        }
        it->started = true;
    }
    while (it->received < it->size && socket->bytesAvailable() > 0) {
        const QByteArray chunk = socket->read(qMin<qint64>(it->size - it->received, 256 * 1024));
        if (it->file->write(chunk) != chunk.size()) {
            endIncoming(socket, false);
            return;
        }
        it->received += chunk.size();
    }
    if (it->received == it->size) {
        endIncoming(socket, true);
    }
}

void Offers::endIncoming(QSslSocket *socket, bool ok)
{
    const auto it = m_incoming.find(socket);
    if (it == m_incoming.end()) {
        return;
    }
    const Incoming in = it.value();
    m_incoming.erase(it);
    in.timer->deleteLater();
    if (in.notification != 0 && !in.accepted) {
        QDBusInterface(Server, ServerPath, Server).call(QDBus::NoBlock, QStringLiteral("CloseNotification"), in.notification);
    }
    if (in.socket) {
        in.socket->disconnect(this);
        if (ok) {
            in.socket->disconnectFromHost();
        } else {
            in.socket->abort();
        }
        in.socket->deleteLater();
    }
    if (!in.file) {
        return;
    }
    in.file->close();
    if (ok && QFile::rename(in.file->fileName(), in.path)) {
        Share::remember(in.path);
        const uint id = notify(tr("%1 from %2").arg(QFileInfo(in.path).fileName(), in.deviceName), tr("Saved to Downloads"),
                               {QStringLiteral("open-file"), tr("Open"), QStringLiteral("show-file"), tr("Show in Files")}, -1);
        if (id != 0) {
            m_saved.insert(id, in.path);
        }
    } else {
        in.file->remove();
        notify(tr("%1 did not arrive").arg(in.filename), tr("%1 stopped sending it.").arg(in.deviceName), {}, -1);
    }
    in.file->deleteLater();
}

QString Offers::offer(const QString &deviceId, const QString &deviceName, const QHostAddress &address, quint16 port, QIODevice *source,
                      qint64 size, const QString &filename)
{
    const QString transferId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto *socket = new QSslSocket(this);
    socket->setSslConfiguration(Connection::tlsConfiguration(m_service->store(), m_service->deviceName()));
    source->setParent(socket);
    auto *timer = new QTimer(socket);
    timer->setSingleShot(true);

    struct State {
        bool answered = false;
        bool done = false;
        qint64 remaining = 0;
        uint notification = 0;
    };
    auto state = std::make_shared<State>();
    state->remaining = size;
    state->notification = notify(tr("Waiting for %1").arg(deviceName), tr("%1 has to accept %2 there.").arg(deviceName, filename), {}, 0, 0, true);

    auto finish = [this, socket, state, transferId, deviceName, filename](const QString &result) {
        if (state->done) {
            return;
        }
        state->done = true;
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
        const QString title = result == QLatin1String("sent")       ? tr("Sent %1 to %2").arg(filename, deviceName)
            : result == QLatin1String("declined")                   ? tr("%1 declined %2").arg(deviceName, filename)
            : result == QLatin1String("expired")                    ? tr("%1 did not answer").arg(deviceName)
                                                                    : tr("%1 did not reach %2").arg(filename, deviceName);
        notify(title, result == QLatin1String("expired") ? tr("%1 was not sent.").arg(filename) : QString(), {}, 5000, state->notification, true);
        Q_EMIT finished(transferId, result);
    };
    auto pump = [socket, source, state, finish] {
        while (state->remaining > 0 && socket->bytesToWrite() < 1024 * 1024) {
            const QByteArray chunk = source->read(qMin<qint64>(state->remaining, 256 * 1024));
            if (chunk.isEmpty()) {
                finish(QStringLiteral("failed"));
                return;
            }
            state->remaining -= chunk.size();
            socket->write(chunk);
        }
    };

    connect(socket, &QSslSocket::sslErrors, socket, [socket] {
        socket->ignoreSslErrors();
    });
    connect(socket, &QSslSocket::encrypted, this, [socket, deviceId, size, filename, finish, this] {
        // The PC that answered the nearby query, not whatever now holds its address.
        if (Crypto::deviceId(Crypto::certificatePublicRaw(socket->peerCertificate())) != deviceId) {
            finish(QStringLiteral("failed"));
            return;
        }
        socket->write(Packet::make(Offer, {{QStringLiteral("deviceName"), m_service->deviceName()},
                                           {QStringLiteral("filename"), filename},
                                           {QStringLiteral("size"), size}})
                          .serialise());
    });
    connect(socket, &QSslSocket::readyRead, this, [socket, state, size, timer, pump, finish] {
        while (!state->answered && socket->canReadLine()) {
            const Packet packet = Packet::parse(socket->readLine(MaxOfferLine + 1));
            if (packet.type == Accept) {
                state->answered = true;
                timer->start(IdleMs);
                socket->write(Packet::make(Start, {{QStringLiteral("size"), size}}).serialise());
                pump();
            } else {
                finish(packet.type == Decline ? QStringLiteral("declined") : QStringLiteral("failed"));
                return;
            }
        }
    });
    connect(socket, &QSslSocket::encryptedBytesWritten, this, [state, timer, pump] {
        if (state->answered) {
            timer->start(IdleMs);
            pump();
        }
    });
    connect(socket, &QSslSocket::disconnected, this, [state, finish] {
        // The receiver closes once it has every byte.
        finish(state->answered && state->remaining == 0 ? QStringLiteral("sent") : QStringLiteral("failed"));
    });
    connect(socket, &QSslSocket::errorOccurred, this, [socket, state, finish] {
        if (socket->error() == QAbstractSocket::RemoteHostClosedError) {
            finish(state->answered && state->remaining == 0 ? QStringLiteral("sent") : QStringLiteral("failed"));
            return;
        }
        finish(QStringLiteral("failed"));
    });
    connect(timer, &QTimer::timeout, this, [state, finish] {
        finish(state->answered ? QStringLiteral("failed") : QStringLiteral("expired"));
    });
    timer->start(SenderWaitMs);
    socket->connectToHostEncrypted(address.toString(), port, QStringLiteral("wildos-link"));
    return transferId;
}
