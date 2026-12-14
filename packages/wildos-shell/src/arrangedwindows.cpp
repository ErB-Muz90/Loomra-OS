#include "arrangedwindows.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QVariantMap>

namespace
{

const QString service = QStringLiteral("org.kde.KWin");
const QString tilingPath = QStringLiteral("/Tiling");
const QString tilingInterface = QStringLiteral("org.kde.KWin.Tiling");
const QString desktopsPath = QStringLiteral("/VirtualDesktopManager");
const QString desktopsInterface = QStringLiteral("org.kde.KWin.VirtualDesktopManager");

}

ArrangedWindows::ArrangedWindows(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(service, tilingPath, tilingInterface, QStringLiteral("layoutsChanged"), this, SLOT(update()));
    bus.connect(service, tilingPath, tilingInterface, QStringLiteral("layoutChanged"), this, SLOT(update()));
    bus.connect(service, desktopsPath, desktopsInterface, QStringLiteral("currentChanged"), this, SLOT(update()));
    bus.connect(service, desktopsPath, desktopsInterface, QStringLiteral("desktopDataChanged"), this, SLOT(update()));
    update();
}

void ArrangedWindows::setScreenName(const QString &name)
{
    if (name == m_screenName) {
        return;
    }
    m_screenName = name;
    Q_EMIT screenNameChanged();
    update();
}

QStringList ArrangedWindows::layouts() const
{
    return {QStringLiteral("MasterStack"), QStringLiteral("Columns"), QStringLiteral("CenterTile"),
            QStringLiteral("Stacked"),     QStringLiteral("Monocle"), QStringLiteral("AutoGrid"),
            QStringLiteral("Emerge")};
}

// The desktop in use and its name, then the layout it has on this screen.
void ArrangedWindows::update()
{
    auto get = QDBusMessage::createMethodCall(service, desktopsPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    get << desktopsInterface;
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(get), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *watcher;
        if (reply.isError()) {
            return;
        }
        const QVariantMap values = reply.value();
        m_desktopId = values.value(QStringLiteral("current")).toString();
        // desktops is a(uss): position, id, name.
        const QDBusArgument argument = values.value(QStringLiteral("desktops")).value<QDBusArgument>();
        argument.beginArray();
        while (!argument.atEnd()) {
            uint position = 0;
            QString id;
            QString name;
            argument.beginStructure();
            argument >> position >> id >> name;
            argument.endStructure();
            if (id == m_desktopId) {
                m_desktopName = name;
            }
        }
        argument.endArray();

        QDBusMessage call;
        if (m_screenName.isEmpty()) {
            call = QDBusMessage::createMethodCall(service, tilingPath, tilingInterface, QStringLiteral("currentLayout"));
        } else {
            call = QDBusMessage::createMethodCall(service, tilingPath, tilingInterface, QStringLiteral("layoutFor"));
            call << m_desktopId << m_screenName;
        }
        auto layoutWatcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
        connect(layoutWatcher, &QDBusPendingCallWatcher::finished, this, [this, layoutWatcher] {
            layoutWatcher->deleteLater();
            QDBusPendingReply<QString> layoutReply = *layoutWatcher;
            m_running = !layoutReply.isError();
            m_layout = m_running ? layoutReply.value() : QStringLiteral("Off");
            Q_EMIT changed();
        });
    });
}

void ArrangedWindows::setLayout(const QString &kind)
{
    QDBusMessage call;
    if (m_screenName.isEmpty() || m_desktopId.isEmpty()) {
        call = QDBusMessage::createMethodCall(service, tilingPath, tilingInterface, QStringLiteral("setLayout"));
        call << kind;
    } else {
        call = QDBusMessage::createMethodCall(service, tilingPath, tilingInterface, QStringLiteral("setLayoutFor"));
        call << m_desktopId << m_screenName << kind;
    }
    QDBusConnection::sessionBus().asyncCall(call);
}
