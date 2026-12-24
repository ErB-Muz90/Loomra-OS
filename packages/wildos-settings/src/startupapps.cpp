#include "startupapps.h"

#include <KConfigGroup>
#include <KDesktopFile>
#include <KService>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QStandardPaths>

#include <algorithm>

namespace
{
QString userDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/autostart");
}

// Marks an entry this page added, so it can be taken off again.
const char addedKey[] = "X-WildOS-Added";

QStringList systemDirs()
{
    QStringList dirs;
    const QString xdg = qEnvironmentVariable("XDG_CONFIG_DIRS", QStringLiteral("/etc/xdg"));
    for (const QString &dir : xdg.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
        dirs << dir + QStringLiteral("/autostart");
    }
    return dirs;
}

// Parts of the desktop that start themselves at sign-in. They are not apps
// a person chose, and turning one off breaks the desktop, so they stay
// off the list.
bool isDesktopPart(const QString &file, const KConfigGroup &entry)
{
    static const QStringList prefixes = {
        QStringLiteral("org.kde."), QStringLiteral("at-spi"), QStringLiteral("xdg-user-dirs"), QStringLiteral("pulseaudio"),
        QStringLiteral("pipewire"), QStringLiteral("geoclue"), QStringLiteral("polkit"), QStringLiteral("gnome-keyring"),
        QStringLiteral("wildos"), QStringLiteral("org.wildos."), QStringLiteral("kaccess"), QStringLiteral("baloo"),
        QStringLiteral("gmenudbusmenuproxy"), QStringLiteral("xembedsniproxy"), QStringLiteral("pam_kwallet"), QStringLiteral("powerdevil"),
        QStringLiteral("kde"), QStringLiteral("spice-vdagent"), QStringLiteral("snap-userd"), QStringLiteral("print-applet"),
    };
    for (const QString &prefix : prefixes) {
        if (file.startsWith(prefix)) {
            return true;
        }
    }
    const QStringList only = entry.readXdgListEntry("OnlyShowIn");
    return entry.readEntry("NoDisplay", false) || only.contains(QStringLiteral("KDE"));
}
}

StartupApps::StartupApps(QObject *parent)
    : QObject(parent)
{
    reload();
}

void StartupApps::reload()
{
    // The first directory to hold a file wins, the user's own first.
    QMap<QString, QString> files;
    const QStringList dirs = QStringList{userDir()} + systemDirs();
    for (const QString &dir : dirs) {
        const auto entries = QDir(dir).entryList({QStringLiteral("*.desktop")}, QDir::Files);
        for (const QString &name : entries) {
            if (!files.contains(name)) {
                files.insert(name, dir + QLatin1Char('/') + name);
            }
        }
    }

    QVariantList apps;
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        KDesktopFile desktop(it.value());
        const KConfigGroup entry = desktop.desktopGroup();
        // Added from this page: listed even when it is one of Loomra OS's own
        // apps, which the desktop-part check would otherwise hide.
        const bool added = entry.readEntry(addedKey, false);
        if ((!added && isDesktopPart(it.key(), entry)) || entry.readEntry("Exec").isEmpty() || desktop.readName().isEmpty()) {
            continue;
        }
        const bool on = !entry.readEntry("Hidden", false) && entry.readEntry("X-GNOME-Autostart-enabled", true);
        apps.append(QVariantMap{
            {QStringLiteral("file"), it.key()},
            {QStringLiteral("name"), desktop.readName()},
            {QStringLiteral("description"), desktop.readComment()},
            {QStringLiteral("icon"), desktop.readIcon()},
            {QStringLiteral("enabled"), on},
            {QStringLiteral("added"), added},
        });
    }
    std::sort(apps.begin(), apps.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    m_apps = apps;
    Q_EMIT appsChanged();
}

void StartupApps::setEnabled(const QString &file, bool on)
{
    if (file.contains(QLatin1Char('/'))) {
        return;
    }
    const QString own = userDir() + QLatin1Char('/') + file;
    QString shipped;
    for (const QString &dir : systemDirs()) {
        if (QFile::exists(dir + QLatin1Char('/') + file)) {
            shipped = dir + QLatin1Char('/') + file;
            break;
        }
    }

    if (on && !shipped.isEmpty() && QFile::exists(own)) {
        // Our override only switched the shipped entry off; dropping it
        // brings the app's own file back exactly as it was.
        KDesktopFile override(own);
        if (override.desktopGroup().readEntry("Hidden", false)) {
            QFile::remove(own);
            reload();
            return;
        }
    }
    if (!QFile::exists(own)) {
        if (shipped.isEmpty()) {
            return;
        }
        QDir().mkpath(userDir());
        QFile::copy(shipped, own);
        QFile(own).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    }
    KDesktopFile desktop(own);
    KConfigGroup entry = desktop.desktopGroup();
    entry.writeEntry("Hidden", !on);
    if (entry.hasKey("X-GNOME-Autostart-enabled")) {
        entry.writeEntry("X-GNOME-Autostart-enabled", on);
    }
    desktop.sync();
    reload();
}

bool StartupApps::add(const QString &appId)
{
    const KService::Ptr service = KService::serviceByDesktopName(appId);
    if (!service || service->entryPath().isEmpty()) {
        return false;
    }
    QString name = QFileInfo(service->entryPath()).fileName();
    const QString own = userDir() + QLatin1Char('/') + name;
    QDir().mkpath(userDir());
    if (QFile::exists(own)) {
        // Already listed, perhaps switched off: switching it on is what
        // adding it means.
        setEnabled(name, true);
        return true;
    }
    if (!QFile::copy(service->entryPath(), own)) {
        return false;
    }
    QFile(own).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    KDesktopFile desktop(own);
    KConfigGroup entry = desktop.desktopGroup();
    entry.writeEntry(addedKey, true);
    entry.deleteEntry("Hidden");
    entry.deleteEntry("NoDisplay");
    entry.deleteEntry("OnlyShowIn");
    entry.deleteEntry("NotShowIn");
    desktop.sync();
    reload();
    return true;
}

void StartupApps::remove(const QString &file)
{
    if (file.contains(QLatin1Char('/'))) {
        return;
    }
    const QString own = userDir() + QLatin1Char('/') + file;
    if (QFile::exists(own) && KDesktopFile(own).desktopGroup().readEntry(addedKey, false)) {
        QFile::remove(own);
    }
    reload();
}
