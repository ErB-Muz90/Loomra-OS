#pragma once

#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QPointer>

class QFile;
class QIODevice;
class QSslSocket;
class QTimer;
class Service;

// Files from a PC that is not linked to this one, asked about first, like
// a stranger's AirDrop. Kept deliberately small, because it is the one
// place the daemon talks to a device it has never paired with:
//
// - It only happens on TCP 1716, which the firewall opens only on networks
//   marked Home. The sender connects with TLS 1.3 under its own identity
//   key, which this side does not know and does not keep; the key only
//   gives the TLS session, it proves nothing about who that is, and the
//   notification says so ("This device isn't linked to this PC").
// - The sender has ten seconds to send one line, and only this one:
//     -> wildos.offer {deviceName, filename, size}
//   Anything else, or anything longer, closes the connection. At most three
//   offers wait at once, one per address, and an address gets three offers
//   a minute; more are dropped unanswered.
// - The person is asked with a notification (Decline, Accept). Nothing is
//   ever accepted without them, and an offer that is not answered in two
//   minutes, or whose notification is dismissed, is declined.
//     <- wildos.offer.decline, then the connection closes, or
//     <- wildos.offer.accept
//     -> wildos.payload.start {size}, then exactly size bytes
//   The file is written beside its name in Downloads as .part and renamed
//   once whole; a size that does not match, or a minute without a byte,
//   ends it and the part file goes.
// - Nothing here ever dials the stranger.
//
// Sending is the same from the other side: offer() dials a PC that
// answered a nearby query, checks it shows the key that answer named, and
// waits for its answer.
class Offers : public QObject
{
    Q_OBJECT

public:
    explicit Offers(Service *service);

    // An unpaired peer finished its TLS handshake on the session port.
    void incoming(QSslSocket *socket, const QByteArray &identityKey);
    // Offers the file to a nearby PC. Returns a transfer id; the outcome
    // comes as finished: "sent", "declined", "expired" or "failed".
    QString offer(const QString &deviceId, const QString &deviceName, const QHostAddress &address, quint16 port, QIODevice *source,
                  qint64 size, const QString &filename);

Q_SIGNALS:
    void finished(const QString &transferId, const QString &result);

private Q_SLOTS:
    void onActionInvoked(uint id, const QString &key);
    void onClosed(uint id, uint reason);

private:
    struct Incoming {
        QPointer<QSslSocket> socket;
        QString address;
        QString deviceName;
        QString filename;
        qint64 size = 0;
        uint notification = 0;
        bool offered = false;
        bool accepted = false;
        bool started = false;
        qint64 received = 0;
        QFile *file = nullptr;
        QString path;
        QTimer *timer = nullptr;
    };

    bool allowed(const QString &address);
    void readOffer(QSslSocket *socket);
    void ask(QSslSocket *socket);
    void answer(QSslSocket *socket, bool accept);
    void receive(QSslSocket *socket);
    void endIncoming(QSslSocket *socket, bool ok);
    uint notify(const QString &title, const QString &text, const QStringList &actions, int timeout, uint replaces = 0, bool quiet = false);

    Service *m_service;
    QHash<QSslSocket *, Incoming> m_incoming;
    QHash<QString, QList<qint64>> m_recent;
    // Notifications whose Open and Show in Files open a received file.
    QHash<uint, QString> m_saved;
};
