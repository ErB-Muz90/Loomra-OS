// "Send to a linked device" in every Share menu (KDE apps, via Purpose):
// each chosen file goes to the linked phone or PC that is in reach,
// through org.wildos.Link's SendPayload. With more than one in reach it
// goes to a phone if one is there, as before PCs could be linked; Files
// lists each device by name in its own Send to menu instead. Listed only
// while the link is running, which it is from sign-in once anything is
// paired.

#include <KPluginFactory>
#include <Purpose/PluginBase>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

namespace
{
const QString Service = QStringLiteral("org.wildos.Link");
const QString Path = QStringLiteral("/org/wildos/Link");

QString reachableDevice()
{
    const QDBusMessage reply =
        QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("Devices")));
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
    QString phone;
    QString other;
    arg.beginArray();
    while (!arg.atEnd()) {
        QVariantMap device;
        arg >> device;
        if (!device.value(QStringLiteral("features")).toStringList().contains(QStringLiteral("share"))) {
            continue;
        }
        QString &slot = device.value(QStringLiteral("type")).toString() == QLatin1String("phone") ? phone : other;
        if (slot.isEmpty()) {
            slot = device.value(QStringLiteral("id")).toString();
        }
    }
    arg.endArray();
    return phone.isEmpty() ? other : phone;
}
}

class SendToPhoneJob : public Purpose::Job
{
    Q_OBJECT

public:
    using Purpose::Job::Job;

    void start() override
    {
        const QString phone = reachableDevice();
        if (phone.isEmpty()) {
            setError(1);
            setErrorText(tr("No linked device is in reach with Send files switched on."));
            emitResult();
            return;
        }
        int sent = 0;
        for (const QJsonValue &value : data().value(QStringLiteral("urls")).toArray()) {
            const QUrl url(value.toString());
            QFile file(url.toLocalFile());
            if (!url.isLocalFile() || !QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
                continue;
            }
            QDBusMessage call = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("SendPayload"));
            const QString body = QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("filename"), QFileInfo(file).fileName()}})
                                                       .toJson(QJsonDocument::Compact));
            call << phone << QStringLiteral("kdeconnect.share.request") << body << QVariant::fromValue(QDBusUnixFileDescriptor(file.handle()))
                 << qint64(file.size());
            if (QDBusConnection::sessionBus().call(call).type() == QDBusMessage::ReplyMessage) {
                ++sent;
            }
        }
        if (sent == 0) {
            setError(1);
            setErrorText(tr("Nothing could be sent. Only files on this computer can go to a linked device."));
        }
        emitResult();
    }
};

class SendToPhonePlugin : public Purpose::PluginBase
{
    Q_OBJECT

public:
    using Purpose::PluginBase::PluginBase;

    Purpose::Job *createJob() const override
    {
        return new SendToPhoneJob(nullptr);
    }
};

K_PLUGIN_CLASS_WITH_JSON(SendToPhonePlugin, "wildoslinkplugin.json")

#include "wildoslinkplugin.moc"
