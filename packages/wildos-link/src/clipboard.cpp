#include "clipboard.h"

#include "packet.h"
#include "service.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

namespace
{
const QString Klipper = QStringLiteral("org.kde.klipper");
const QString KlipperPath = QStringLiteral("/klipper");
const QString KlipperInterface = QStringLiteral("org.kde.klipper.klipper");
// Long enough for any sensible copy; a bigger one is a file, which goes
// through Files instead.
constexpr int MaxText = 512 * 1024;
constexpr int SensitiveMs = 30 * 1000;
// The clipboard panel takes the change a moment after Klipper may; this
// lets it catch up before it is asked.
constexpr int SettleMs = 300;
const QString Panel = QStringLiteral("org.wildos.clipboard");
const QString PanelPath = QStringLiteral("/org/wildos/clipboard/Secrets");
const QString PanelSecrets = QStringLiteral("org.wildos.ClipboardSecrets");
const QString Server = QStringLiteral("org.freedesktop.Notifications");
const QString ServerPath = QStringLiteral("/org/freedesktop/Notifications");

QByteArray hashOf(const QString &text)
{
    return QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
}
}

Clipboard::Clipboard(Service *service)
    : QObject(service)
    , m_service(service)
    , m_expiry(new QTimer(this))
{
    m_expiry->setSingleShot(true);
    connect(m_expiry, &QTimer::timeout, this, [this] {
        // Only if the code is still what is on the clipboard.
        if (!m_sensitive.isEmpty() && current() == m_sensitive) {
            QDBusInterface(Klipper, KlipperPath, KlipperInterface).call(QStringLiteral("clearClipboardContents"));
        }
        m_sensitive.clear();
    });
    connect(service, &Service::PacketReceived, this, [this](const QString &type, const QString &id, const QString &body) {
        onPacket(type, id, body);
    });
    connect(service, &Service::PresenceChanged, this, [this](const QString &id, const QString &presence) {
        if (presence == QLatin1String("near")) {
            onNear(id);
        }
    });
    QDBusConnection::sessionBus().connect(Klipper, KlipperPath, KlipperInterface, QStringLiteral("clipboardHistoryUpdated"), this,
                                          SLOT(onLocalChange()));
}

void Clipboard::copyLocalSecret(const QString &text)
{
    m_keepHere.append(hashOf(text));
    while (m_keepHere.size() > 20) {
        m_keepHere.removeFirst();
    }
    set(text);
    m_sensitive = text;
    m_expiry->start(SensitiveMs);
}

QString Clipboard::current() const
{
    const QDBusReply<QString> reply = QDBusInterface(Klipper, KlipperPath, KlipperInterface).call(QStringLiteral("getClipboardContents"));
    return reply.isValid() ? reply.value() : QString();
}

void Clipboard::set(const QString &text)
{
    m_last = text;
    QDBusInterface(Klipper, KlipperPath, KlipperInterface).call(QDBus::NoBlock, QStringLiteral("setClipboardContents"), text);
}

void Clipboard::onLocalChange()
{
    const QString text = current();
    // What the phone just sent comes back through the history signal.
    if (text.isEmpty() || text == m_last || text.size() > MaxText) {
        return;
    }
    m_last = text;
    m_lastChanged = QDateTime::currentMSecsSinceEpoch();
    if (text != m_sensitive) {
        m_sensitive.clear();
        m_expiry->stop();
    }
    if (m_keepHere.contains(hashOf(text))) {
        return;
    }
    QTimer::singleShot(SettleMs, this, [this, text] {
        shareLocal(text);
    });
}

void Clipboard::shareLocal(const QString &text)
{
    QDBusMessage ask = QDBusMessage::createMethodCall(Panel, PanelPath, PanelSecrets, QStringLiteral("IsSecret"));
    ask << hashOf(text);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(ask, 2000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, text](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<bool> reply = *w;
        // No answer is a no: the panel runs in every session, and without
        // it nobody has checked the text's type.
        if (reply.isError() || reply.value()) {
            if (reply.isError()) {
                qInfo("wildos-link: clipboard not shared, the clipboard panel did not answer: %s", qPrintable(reply.error().message()));
            }
            return;
        }
        // Something newer may have been copied while it was checked.
        if (text != m_last) {
            return;
        }
        for (const DeviceRecord &device : m_service->store()->devices()) {
            sendAll(QStringLiteral("kdeconnect.clipboard"), device.id, 0);
        }
    });
}

void Clipboard::showCopiedOn(const QString &deviceId)
{
    const DeviceRecord *device = m_service->store()->device(deviceId);
    if (!device) {
        return;
    }
    QDBusInterface server(Server, ServerPath, Server);
    const QDBusReply<uint> reply = server.call(
        QStringLiteral("Notify"), tr("Linked devices"), m_toast, QStringLiteral("edit-paste"), tr("Copied on %1").arg(device->name), QString(),
        QStringList(),
        QVariantMap{{QStringLiteral("urgency"), QVariant::fromValue(uchar(0))},
                    {QStringLiteral("transient"), true},
                    {QStringLiteral("suppress-sound"), true},
                    {QStringLiteral("x-wildos-link"), true},
                    {QStringLiteral("desktop-entry"), QStringLiteral("org.wildos.Settings")}},
        3000);
    m_toast = reply.isValid() ? reply.value() : 0;
}

void Clipboard::sendAll(const QString &type, const QString &deviceId, qint64 timestamp)
{
    QJsonObject body{{QStringLiteral("content"), m_last}};
    if (type == QLatin1String("kdeconnect.clipboard.connect")) {
        body.insert(QStringLiteral("timestamp"), timestamp);
    }
    m_service->sendPacket(deviceId, Packet::make(type, body));
}

// On connecting, each side offers its clipboard with when it last
// changed, and the newer one wins.
void Clipboard::onNear(const QString &deviceId)
{
    if (!m_last.isEmpty() && m_lastChanged > 0) {
        sendAll(QStringLiteral("kdeconnect.clipboard.connect"), deviceId, m_lastChanged);
    }
}

void Clipboard::onPacket(const QString &type, const QString &deviceId, const QString &body)
{
    if (type != QLatin1String("kdeconnect.clipboard") && type != QLatin1String("kdeconnect.clipboard.connect")) {
        return;
    }
    const QJsonObject object = QJsonDocument::fromJson(body.toUtf8()).object();
    const QString text = object.value(QStringLiteral("content")).toString();
    if (text.isEmpty() || text.size() > MaxText || text == m_last) {
        return;
    }
    if (type == QLatin1String("kdeconnect.clipboard.connect") && object.value(QStringLiteral("timestamp")).toInteger() <= m_lastChanged) {
        return;
    }
    m_lastChanged = QDateTime::currentMSecsSinceEpoch();
    set(text);
    if (object.value(QStringLiteral("sensitive")).toBool()) {
        m_sensitive = text;
        m_keepHere.append(hashOf(text));
        m_expiry->start(SensitiveMs);
    }
    if (type == QLatin1String("kdeconnect.clipboard")) {
        showCopiedOn(deviceId);
    }
}
