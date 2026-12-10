#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QProcess>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

// The file sync engine behind Mirrored folders: Debian's Syncthing, run as
// a child of the daemon and never shown. Its config lives in a directory
// of its own (not ~/.config/syncthing, which a person's own Syncthing
// uses), its API answers only on a socket in the runtime directory with a
// key made fresh for each run, and everything that would reach beyond the
// local network is off: global discovery, relays, NAT traversal, STUN,
// usage and crash reports, upgrades. Local discovery is off too; the
// daemon tells it where each linked device is.
class Syncthing : public QObject
{
    Q_OBJECT

public:
    // home: Syncthing's own directory. socket: where its API listens.
    // port: the TCP port it takes connections on from other devices.
    Syncthing(const QString &home, const QString &socket, quint16 port, QObject *parent = nullptr);
    ~Syncthing() override;

    static QString binary();
    static bool installed();

    // Makes its keys and config the first time, and reads its device id.
    bool prepare();
    QString deviceId() const { return m_deviceId; }
    quint16 port() const { return m_port; }

    void start();
    void stop();
    bool running() const { return m_ready; }
    // The resident memory of the running engine in KiB, or 0.
    qint64 residentKiB() const;

    using Done = std::function<void(bool ok, const QJsonDocument &reply)>;
    // One API call. body is sent as JSON when it is not null.
    void call(const QByteArray &verb, const QString &path, const QJsonDocument &body = {}, Done done = {});

Q_SIGNALS:
    // The API answers; the engine is ready for its config.
    void ready();
    void stopped();
    // One entry from its event stream (type, data).
    void event(const QString &type, const QJsonObject &data);

private:
    void writeConfig();
    void waitForApi();
    void pollEvents();

    QString m_home;
    QString m_socket;
    quint16 m_port;
    QString m_deviceId;
    QByteArray m_apiKey;
    QPointer<QProcess> m_process;
    QNetworkAccessManager *m_net;
    QTimer *m_restart;
    QPointer<QNetworkReply> m_events;
    qint64 m_lastEvent = 0;
    int m_tries = 0;
    bool m_ready = false;
    bool m_wanted = false;
};
