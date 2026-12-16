#include "settings.h"

#include <KConfigGroup>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>

namespace
{
const QString groupName = QStringLiteral("ScreenSaver");
}

ScreenSaverSettings::ScreenSaverSettings(QObject *parent)
    : QObject(parent)
    , m_config(KSharedConfig::openConfig(QStringLiteral("wildosrc")))
    , m_watcher(KConfigWatcher::create(m_config))
{
    connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &changed) {
        // The saver's own groups are nested under it.
        if (changed.name() == groupName || changed.parent().name() == groupName) {
            ++m_revision;
            Q_EMIT this->changed();
        }
    });
}

QString ScreenSaverSettings::defaultSaver()
{
    return QStringLiteral("wallpapers");
}

KConfigGroup ScreenSaverSettings::group() const
{
    return m_config->group(groupName);
}

void ScreenSaverSettings::write(const char *key, const QVariant &value)
{
    KConfigGroup g = group();
    g.writeEntry(key, value, KConfig::Notify);
    m_config->sync();
    ++m_revision;
    Q_EMIT changed();
}

bool ScreenSaverSettings::enabled() const
{
    return group().readEntry("Enabled", false);
}

void ScreenSaverSettings::setEnabled(bool on)
{
    if (on != enabled()) {
        write("Enabled", on);
    }
}

QString ScreenSaverSettings::saver() const
{
    return group().readEntry("Saver", defaultSaver());
}

void ScreenSaverSettings::setSaver(const QString &saver)
{
    if (saver != this->saver()) {
        write("Saver", saver);
    }
}

int ScreenSaverSettings::startAfter() const
{
    return qBound(1, group().readEntry("StartAfter", 5), 120);
}

void ScreenSaverSettings::setStartAfter(int minutes)
{
    if (minutes != startAfter()) {
        write("StartAfter", qBound(1, minutes, 120));
    }
}

bool ScreenSaverSettings::askPassword() const
{
    return group().readEntry("AskPassword", false);
}

void ScreenSaverSettings::setAskPassword(bool on)
{
    if (on != askPassword()) {
        write("AskPassword", on);
    }
}

bool ScreenSaverSettings::onLock() const
{
    return group().readEntry("OnLock", false);
}

void ScreenSaverSettings::setOnLock(bool on)
{
    if (on != onLock()) {
        write("OnLock", on);
    }
}

QVariantMap ScreenSaverSettings::options(const QString &saver) const
{
    QVariantMap out;
    const KConfigGroup g = group().group(saver);
    const QStringList keys = g.keyList();
    for (const QString &key : keys) {
        const QString value = g.readEntry(key, QString());
        // KConfig keeps everything as text; the savers want numbers and
        // switches back as such.
        bool isNumber = false;
        const double number = value.toDouble(&isNumber);
        if (isNumber) {
            out.insert(key, number);
        } else if (value == QLatin1String("true") || value == QLatin1String("false")) {
            out.insert(key, value == QLatin1String("true"));
        } else {
            out.insert(key, value);
        }
    }
    return out;
}

void ScreenSaverSettings::setOption(const QString &saver, const QString &key, const QVariant &value)
{
    KConfigGroup g = group().group(saver);
    g.writeEntry(key.toUtf8().constData(), value, KConfig::Notify);
    m_config->sync();
    ++m_revision;
    Q_EMIT changed();
}

void ScreenSaverSettings::preview(const QString &saver)
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/WildOS/ScreenSaver"),
                                                       QStringLiteral("org.wildos.ScreenSaver"), QStringLiteral("Preview"));
    call << saver;
    QDBusConnection::sessionBus().asyncCall(call);
}
