// wildos-link-peer: a command-line fake phone that speaks Protocol v1, so
// every desktop feature can be tested without the real phone (and the
// phone side can use it in reverse with --type desktop). It runs the same
// service code as the daemon, without D-Bus.
//
//   wildos-link-peer pair <host>        pair with a device in pairing mode
//                                       (USB pairing, port 1717), accepting
//                                       the code once both screens show it
//   wildos-link-peer run [script]       connect to the paired device and
//                                       run a script, from a file or stdin
//
// Script lines (# starts a comment):
//   send <type> <json body>    send one packet
//   sendfile <type> <path> <json body>
//                              send one packet with the file as payload
//   wait <seconds>             wait, printing what arrives
//   approve yes|no             answer approval requests from now on
// Call audio the other side opens is echoed straight back. With --files DIR
// it shares that folder read-only, as Loomra OS Mobile does for phone:/.
// With --discovery-port 1718 it finds and is found by lost paired devices
// on the network as the daemon does.
// With --screen FILE it answers wildos.screen.request with that JPEG as the
// phone's screen (--screen-size WxH, default 160x346), and with
// --screen unavailable it answers as a locked phone does.
//   quit
// Everything received is printed as "<- type body"; a payload that comes
// with a packet is fetched into the peer's directory and its size printed.

#include "../src/callaudio.h"
#include "../src/crypto.h"
#include "../src/pairing.h"
#include "../src/service.h"
#include "../src/store.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTextStream>
#include <QSslSocket>
#include <QTimer>

#include <cstdio>

namespace
{
QTextStream out(stdout);

void say(const QString &text)
{
    out << text << Qt::endl;
}
}

class Runner : public QObject
{
public:
    Runner(Service *service, QIODevice *input, const QString &dir, const QString &files, const QString &screen, const QString &screenSize)
        : m_service(service)
        , m_input(input)
        , m_dir(dir)
        , m_files(files)
        , m_screen(screen)
        , m_screenSize(screenSize)
    {
        connect(service, &Service::PacketReceived, this,
                [this](const QString &type, const QString &id, const QString &body, qint64 packetId, bool hasPayload) {
                    say(QStringLiteral("<- %1 %2").arg(type, body));
                    if (type == QLatin1String("wildos.screen.request") && !m_screen.isEmpty()) {
                        answerScreen(id);
                        return;
                    }
                    if (type.startsWith(QLatin1String("wildos.files.")) && !m_files.isEmpty()) {
                        serveFiles(id, type, QJsonDocument::fromJson(body.toUtf8()).object().value(QStringLiteral("path")).toString());
                        return;
                    }
                    if (hasPayload) {
                        auto *file = new QFile(m_dir + QStringLiteral("/received-") + QString::number(packetId), this);
                        file->open(QIODevice::WriteOnly);
                        m_service->fetchPayload(id, packetId, file, [file](bool ok, const QString &error) {
                            file->close();
                            say(ok ? QStringLiteral("<- payload %1 bytes").arg(file->size()) : QStringLiteral("!! payload failed: %1").arg(error));
                            file->deleteLater();
                        });
                    }
                });
        connect(service, &Service::ApprovalRequested, this, [this](const QString &reqId, const QVariantMap &request) {
            say(QStringLiteral("<- approval %1: %2").arg(request.value(QStringLiteral("kind")).toString(),
                                                          request.value(QStringLiteral("title")).toString()));
            if (!m_answer.isEmpty()) {
                m_service->RespondApproval(reqId, m_answer);
                say(QStringLiteral("-> %1").arg(m_answer));
            }
        });
        connect(service, &Service::DeviceChanged, this, [this](const QString &id, const QVariantMap &device) {
            if (device.value(QStringLiteral("reachable")).toBool() && m_target.isEmpty()) {
                m_target = id;
                say(QStringLiteral("connected to %1").arg(device.value(QStringLiteral("name")).toString()));
                next();
            }
        });
        service->setStreamHandler([this](const QString &, const Packet &first, QSslSocket *socket) {
            say(QStringLiteral("<- stream %1").arg(first.type));
            auto *audio = new CallAudio(socket, false, this);
            audio->setEcho(true);
            connect(audio, &CallAudio::finished, this, [audio] {
                say(QStringLiteral("<- call audio ended after %1 frames").arg(audio->framesReceived()));
                audio->deleteLater();
            });
            audio->start();
        });
        connect(service, &Service::DeviceRemoved, this, [](const QString &id) {
            say(QStringLiteral("unpaired by %1").arg(id));
            QCoreApplication::exit(0);
        });
    }

private:
    // The shared folder's file for a phone:/ path, or empty if it would
    // leave the folder.
    QString local(const QString &path) const
    {
        const QString root = QDir(m_files).canonicalPath();
        const QString full = QFileInfo(root + QLatin1Char('/') + path).canonicalFilePath();
        return full == root || full.startsWith(root + QLatin1Char('/')) ? full : QString();
    }

    void answerScreen(const QString &id)
    {
        if (m_screen == QLatin1String("unavailable")) {
            m_service->sendPacket(id, Packet::make(QStringLiteral("wildos.screen"), {{QStringLiteral("unavailable"), true}}));
            say(QStringLiteral("-> wildos.screen unavailable"));
            return;
        }
        auto *file = new QFile(m_screen);
        if (!file->open(QIODevice::ReadOnly)) {
            delete file;
            say(QStringLiteral("!! cannot read %1").arg(m_screen));
            return;
        }
        const qint64 size = file->size();
        const QJsonObject body{{QStringLiteral("width"), m_screenSize.section(QLatin1Char('x'), 0, 0).toInt()},
                               {QStringLiteral("height"), m_screenSize.section(QLatin1Char('x'), 1, 1).toInt()}};
        const qint64 sent = m_service->sendWithPayload(id, Packet::make(QStringLiteral("wildos.screen"), body), file, size);
        say(sent ? QStringLiteral("-> wildos.screen with %1 bytes").arg(size) : QStringLiteral("!! wildos.screen not sent"));
    }

    void serveFiles(const QString &id, const QString &type, const QString &path)
    {
        const QString full = local(path);
        if (type == QLatin1String("wildos.files.browse")) {
            QJsonObject reply{{QStringLiteral("path"), path}};
            if (full.isEmpty() || !QFileInfo(full).isDir()) {
                reply.insert(QStringLiteral("error"), QStringLiteral("missing"));
            } else {
                QJsonArray entries;
                for (const QFileInfo &info : QDir(full).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name)) {
                    entries.append(QJsonObject{{QStringLiteral("name"), info.fileName()},
                                               {QStringLiteral("dir"), info.isDir()},
                                               {QStringLiteral("size"), info.size()},
                                               {QStringLiteral("mtime"), info.lastModified().toMSecsSinceEpoch()}});
                }
                reply.insert(QStringLiteral("entries"), entries);
            }
            m_service->sendPacket(id, Packet::make(QStringLiteral("wildos.files.listing"), reply));
        } else if (type == QLatin1String("wildos.files.fetch")) {
            auto *file = new QFile(full);
            if (full.isEmpty() || !QFileInfo(full).isFile() || !file->open(QIODevice::ReadOnly)) {
                delete file;
                m_service->sendPacket(id, Packet::make(QStringLiteral("wildos.files.file"), {{QStringLiteral("path"), path}, {QStringLiteral("error"), QStringLiteral("missing")}}));
                return;
            }
            const qint64 size = file->size();
            m_service->sendWithPayload(id, Packet::make(QStringLiteral("wildos.files.file"), {{QStringLiteral("path"), path}, {QStringLiteral("size"), size}}), file, size);
        }
    }

    void next()
    {
        while (!m_input->atEnd()) {
            const QString line = QString::fromUtf8(m_input->readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const QString verb = line.section(QLatin1Char(' '), 0, 0);
            const QString rest = line.section(QLatin1Char(' '), 1);
            if (verb == QLatin1String("send")) {
                const QString type = rest.section(QLatin1Char(' '), 0, 0);
                const QString body = rest.section(QLatin1Char(' '), 1);
                const qint64 id = m_service->Send(m_target, type, body.isEmpty() ? QStringLiteral("{}") : body);
                say(id ? QStringLiteral("-> %1").arg(type) : QStringLiteral("!! %1 not sent (feature off or not reachable)").arg(type));
            } else if (verb == QLatin1String("sendfile")) {
                const QString type = rest.section(QLatin1Char(' '), 0, 0);
                const QString path = rest.section(QLatin1Char(' '), 1, 1);
                const QString body = rest.section(QLatin1Char(' '), 2);
                auto *file = new QFile(path);
                const qint64 size = file->size();
                file->open(QIODevice::ReadOnly);
                const qint64 id = m_service->sendWithPayload(m_target, Packet::make(type, QJsonDocument::fromJson(body.toUtf8()).object()), file, size);
                say(id ? QStringLiteral("-> %1 with %2 bytes").arg(type).arg(size) : QStringLiteral("!! %1 not sent").arg(type));
            } else if (verb == QLatin1String("wait")) {
                QTimer::singleShot(int(rest.toDouble() * 1000), this, [this] {
                    next();
                });
                return;
            } else if (verb == QLatin1String("approve")) {
                m_answer = rest == QLatin1String("yes") ? QStringLiteral("approve") : QStringLiteral("deny");
            } else if (verb == QLatin1String("quit")) {
                QCoreApplication::exit(0);
                return;
            } else {
                say(QStringLiteral("!! unknown line: %1").arg(line));
            }
        }
    }

    Service *m_service;
    QIODevice *m_input;
    QString m_dir;
    QString m_files;
    QString m_screen;
    QString m_screenSize;
    QString m_target;
    QString m_answer;
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("A fake phone for testing the Loomra OS phone link"));
    parser.addHelpOption();
    const QCommandLineOption dir(QStringLiteral("dir"), QStringLiteral("Where the fake device keeps its keys."), QStringLiteral("dir"),
                                 QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos-link-peer"));
    const QCommandLineOption type(QStringLiteral("type"), QStringLiteral("phone (default) or desktop."), QStringLiteral("type"),
                                  QStringLiteral("phone"));
    const QCommandLineOption port(QStringLiteral("port"), QStringLiteral("Port to listen on (default 1726)."), QStringLiteral("port"),
                                  QStringLiteral("1726"));
    const QCommandLineOption peerPort(QStringLiteral("peer-port"), QStringLiteral("Port the other device listens on (default 1716)."),
                                      QStringLiteral("port"), QStringLiteral("1716"));
    const QCommandLineOption files(QStringLiteral("files"), QStringLiteral("A folder to share read-only, as the phone's files."),
                                   QStringLiteral("dir"));
    const QCommandLineOption screen(QStringLiteral("screen"), QStringLiteral("A JPEG to answer screen requests with, or unavailable."),
                                    QStringLiteral("file"));
    const QCommandLineOption screenSize(QStringLiteral("screen-size"), QStringLiteral("The screen picture's size (default 160x346)."),
                                        QStringLiteral("WxH"), QStringLiteral("160x346"));
    const QCommandLineOption discoveryPort(QStringLiteral("discovery-port"),
                                           QStringLiteral("UDP port to find and be found on (default 0, off; the daemon uses 1718)."),
                                           QStringLiteral("port"), QStringLiteral("0"));
    parser.addOptions({dir, type, port, peerPort, files, screen, screenSize, discoveryPort});
    parser.addPositionalArgument(QStringLiteral("command"), QStringLiteral("pair <host> or run [script]"));
    parser.process(app);
    const QStringList args = parser.positionalArguments();
    if (args.isEmpty()) {
        parser.showHelp(2);
    }

    Store store(parser.value(dir), false);
    if (!store.load()) {
        return 1;
    }
    Service service(&store, parser.value(type), quint16(parser.value(port).toUInt()));
    service.setPeerPort(quint16(parser.value(peerPort).toUInt()));
    service.setDiscoveryPort(quint16(parser.value(discoveryPort).toUInt()));

    if (args.first() == QLatin1String("pair") && args.size() == 2) {
        auto *socket = new QTcpSocket;
        auto *pairing = new Pairing(socket, true, store.identity(), service.deviceName(), service.deviceType(), &app);
        QObject::connect(pairing, &Pairing::codeReady, &app, [pairing](const QString &code, const QString &name, const QString &peerType) {
            say(QStringLiteral("code %1 with %2 (%3); accepting").arg(code, name, peerType));
            pairing->confirm(true);
        });
        QObject::connect(pairing, &Pairing::succeeded, &app, [&store](const PairedPeer &peer) {
            DeviceRecord record;
            record.id = peer.id;
            record.name = peer.name;
            record.type = peer.type;
            record.identityKey = peer.identityKey;
            record.pairSecret = peer.pairSecret;
            record.address = peer.address;
            store.add(record);
            say(QStringLiteral("paired with %1 (%2)").arg(peer.name, peer.id));
            QCoreApplication::exit(0);
        });
        QObject::connect(pairing, &Pairing::failed, &app, [](const QString &reason) {
            say(QStringLiteral("pairing failed: %1").arg(reason));
            QCoreApplication::exit(1);
        });
        QObject::connect(socket, &QTcpSocket::connected, pairing, &Pairing::start);
        // Only a failure to connect ends it here; once connected, the pairing
        // itself says how it ended (the other side closes when it is done).
        QObject::connect(socket, &QTcpSocket::errorOccurred, &app, [socket](QAbstractSocket::SocketError error) {
            if (error == QAbstractSocket::RemoteHostClosedError) {
                return;
            }
            say(QStringLiteral("could not connect: %1").arg(socket->errorString()));
            QCoreApplication::exit(1);
        });
        socket->connectToHost(args.at(1), 1717);
        return app.exec();
    }

    if (args.first() == QLatin1String("run")) {
        QFile input;
        if (args.size() > 1) {
            input.setFileName(args.at(1));
            if (!input.open(QIODevice::ReadOnly)) {
                say(QStringLiteral("cannot read %1").arg(args.at(1)));
                return 2;
            }
        } else {
            input.open(stdin, QIODevice::ReadOnly);
        }
        if (!service.start(false)) {
            return 1;
        }
        Runner runner(&service, &input, parser.value(dir), parser.value(files), parser.value(screen), parser.value(screenSize));
        return app.exec();
    }
    parser.showHelp(2);
}
