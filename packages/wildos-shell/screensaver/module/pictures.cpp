#include "pictures.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace
{
const QString defaultWallpaper = QStringLiteral("/usr/share/wallpapers/WildOS");
const QStringList pictureSuffixes = {QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("webp")};

QString localPath(const QString &urlOrPath)
{
    QString path = urlOrPath.startsWith(QLatin1String("file:")) ? QUrl(urlOrPath).toLocalFile() : urlOrPath;
    while (path.length() > 1 && path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    return path;
}

bool isPicture(const QFileInfo &info)
{
    return info.isFile() && pictureSuffixes.contains(info.suffix().toLower());
}
}

PictureList::PictureList(QObject *parent)
    : QObject(parent)
{
    QTimer::singleShot(0, this, &PictureList::refresh);
}

void PictureList::setSource(const QString &source)
{
    if (source != m_source) {
        m_source = source;
        Q_EMIT sourceChanged();
        refresh();
    }
}

void PictureList::setFolder(const QString &folder)
{
    const QString local = localPath(folder);
    if (local != m_folder) {
        m_folder = local;
        Q_EMIT sourceChanged();
        refresh();
    }
}

void PictureList::setScreenSize(const QSize &size)
{
    if (size.isValid() && size != m_screenSize) {
        m_screenSize = size;
        Q_EMIT sourceChanged();
        refresh();
    }
}

void PictureList::refresh()
{
    QStringList found;
    if (m_source == QLatin1String("folder")) {
        found = folderPictures();
    } else if (m_source == QLatin1String("current")) {
        const QString current = pick(currentWallpaper());
        if (!current.isEmpty()) {
            found << current;
        }
    } else {
        found = wallpapers();
    }
    QStringList urls;
    urls.reserve(found.size());
    for (const QString &path : std::as_const(found)) {
        urls << QUrl::fromLocalFile(path).toString();
    }
    if (urls != m_pictures) {
        m_pictures = urls;
        Q_EMIT picturesChanged();
    }
}

// A package's contents/images holds files named by size (3840x2160.jpg);
// the smallest that still covers the screen is the one to load, so a 1080p
// screen does not decode a 4K photo.
QString PictureList::pick(const QString &path) const
{
    const QFileInfo info(path);
    if (isPicture(info)) {
        return path;
    }
    const QDir images(path + QStringLiteral("/contents/images"));
    if (!images.exists()) {
        return {};
    }
    QString best;
    qint64 bestArea = 0;
    QString largest;
    qint64 largestArea = 0;
    const QFileInfoList files = images.entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo &file : files) {
        if (!isPicture(file)) {
            continue;
        }
        const QStringList size = file.completeBaseName().split(QLatin1Char('x'));
        const qint64 w = size.value(0).toLongLong();
        const qint64 h = size.value(1).toLongLong();
        const qint64 area = w * h;
        if (area > largestArea) {
            largestArea = area;
            largest = file.absoluteFilePath();
        }
        if (w >= m_screenSize.width() && h >= m_screenSize.height() && (best.isEmpty() || area < bestArea)) {
            best = file.absoluteFilePath();
            bestArea = area;
        }
    }
    return best.isEmpty() ? largest : best;
}

// The same list as Settings > Background shows, the Loomra OS photo first.
QStringList PictureList::wallpapers() const
{
    QStringList list;
    QSet<QString> seen;
    QStringList roots = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers"), QStandardPaths::LocateDirectory);
    if (!roots.contains(QStringLiteral("/usr/share/wallpapers"))) {
        roots << QStringLiteral("/usr/share/wallpapers");
    }
    for (const QString &root : std::as_const(roots)) {
        const QFileInfoList entries = QDir(root).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &info : entries) {
            if (seen.contains(info.fileName())) {
                continue;
            }
            const QString picture = pick(info.absoluteFilePath());
            if (picture.isEmpty()) {
                continue;
            }
            seen.insert(info.fileName());
            if (info.absoluteFilePath() == defaultWallpaper) {
                list.prepend(picture);
            } else {
                list.append(picture);
            }
        }
    }
    return list;
}

// What Settings reads as the desktop's wallpaper: the first desktop's
// picture in Plasma's own file.
QString PictureList::currentWallpaper() const
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"), KConfig::SimpleConfig);
    const KConfigGroup containments(config, QStringLiteral("Containments"));
    const QStringList ids = containments.groupList();
    for (const QString &id : ids) {
        const KConfigGroup c = containments.group(id);
        if (c.readEntry("plugin") == QLatin1String("org.kde.panel")) {
            continue;
        }
        const QString image = c.group(QStringLiteral("Wallpaper")).group(QStringLiteral("org.kde.image")).group(QStringLiteral("General")).readEntry("Image");
        if (!image.isEmpty()) {
            return localPath(image);
        }
    }
    return defaultWallpaper;
}

// A folder's pictures and those in folders inside it, in a new order each
// time, as Windows' photo screen saver shows them.
QStringList PictureList::folderPictures() const
{
    QStringList list;
    if (m_folder.isEmpty()) {
        return list;
    }
    QDirIterator it(m_folder, QDir::Files | QDir::Readable, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
    while (it.hasNext() && list.size() < 2000) {
        it.next();
        if (isPicture(it.fileInfo())) {
            list << it.filePath();
        }
    }
    std::shuffle(list.begin(), list.end(), *QRandomGenerator::global());
    return list;
}
