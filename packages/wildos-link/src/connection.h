#pragma once

#include "packet.h"

#include <QObject>
#include <QSslConfiguration>
#include <QPointer>
#include <QStringList>

class QIODevice;
class QSslSocket;
class Store;

// One TLS 1.3 session with a paired device, either way round. Each side
// shows a self-signed certificate made from its identity key; after the
// handshake the peer's key must be a paired device's, or the connection is
// dropped. The first packet each way is wildos.identity (deviceName,
// deviceType, protocolVersion, features: the modules this side has
// switched on for that peer). A kdeconnect.ping every 30 seconds keeps it
// alive; 90 seconds of silence closes it.
class Connection : public QObject
{
    Q_OBJECT

public:
    Connection(QSslSocket *socket, Store *store, const QString &deviceName, const QString &deviceType, QObject *parent = nullptr);
    // The port this side listens on, sent in wildos.identity.
    void setListenPort(quint16 port) { m_listenPort = port; }
    // The port the peer listens on, from its identity, or 0.
    quint16 peerListenPort() const { return m_peerListenPort; }
    // Server side only: a peer whose key is not paired is handed over
    // through strangerReady instead of being dropped, for a file offer
    // (offers.h). Off by default and on the phone.
    void setAcceptStrangers(bool accept) { m_acceptStrangers = accept; }
    // Hands the socket of a stream connection over to its handler; this
    // connection is finished with it.
    QSslSocket *takeSocket();
    ~Connection() override;

    // Server side: the socket is already connected; start the handshake.
    void startServer();
    // Client side: connect to host:port and start the handshake.
    void startClient(const QString &host, quint16 port);

    QString deviceId() const { return m_deviceId; }
    // This side dialled it (startClient).
    bool outgoing() const { return m_outgoing; }
    bool ready() const { return m_ready; }
    QString peerAddress() const;
    int peerProtocolVersion() const { return m_peerProtocol; }
    QStringList peerFeatures() const { return m_peerFeatures; }
    // "laptop" or "desktop" from a PC's identity, empty from a phone.
    QString peerFormFactor() const { return m_peerFormFactor; }

    bool send(const Packet &packet);
    // Streams a payload the peer asked for on this connection, then
    // closes it. The connection takes the device.
    void streamPayload(QIODevice *source, qint64 size);
    // TLS settings both kinds of socket use: TLS 1.3, this device's
    // certificate and key, and no chain checks (the peer's key is checked
    // against the paired devices instead).
    static QSslConfiguration tlsConfiguration(Store *store, const QString &deviceName);
    // Tells the peer this side's switched-on features again, after a change.
    void resendIdentity();
    void close();

Q_SIGNALS:
    // The peer is authenticated and its identity packet has arrived.
    void established();
    // A later identity packet changed what the peer has switched on.
    void featuresChanged();
    void packetReceived(const Packet &packet);
    // The peer opened this connection to fetch a payload (wildos.payload.fetch).
    void payloadRequested(qint64 packetId);
    // The peer opened this connection for a live stream (wildos.call.audio).
    void streamRequested(const Packet &packet);
    // An unpaired peer finished the TLS handshake (setAcceptStrangers);
    // nothing has been read from it yet. Take the socket or close.
    void strangerReady(const QByteArray &identityKey);
    void closed();

private:
    void onEncrypted();
    void readLines();
    void sendIdentity();
    void configure();

    QPointer<QSslSocket> m_socket;
    Store *m_store;
    QString m_deviceName;
    QString m_deviceType;
    QString m_deviceId;
    bool m_ready = false;
    bool m_identitySent = false;
    int m_peerProtocol = 0;
    QStringList m_peerFeatures;
    QString m_peerFormFactor;
    qint64 m_lastHeard = 0;
    class QTimer *m_keepAlive = nullptr;
    bool m_payload = false;
    bool m_acceptStrangers = false;
    bool m_outgoing = false;
    quint16 m_listenPort = 0;
    quint16 m_peerListenPort = 0;
    QIODevice *m_source = nullptr;
    qint64 m_remaining = 0;
    void pump();
};
